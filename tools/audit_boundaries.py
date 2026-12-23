#!/usr/bin/env python3
"""audit_boundaries.py - compile-free boundary ratchet for functions AND globals (built 2026-12-04).

WHY. Split and merged functions are the classic failure of a decomp ledger: a row whose pc_size stops
short (a split) or runs into its neighbour (a merge) fabricates evidence for every later reader, and
only byte-DONE rows have their extent proven by the gate. The detectors below already existed as
one-off sweeps that nobody ran; this tool runs them together, adds the global-side checks, and
RATCHETS: every finding is recorded BY IDENTITY in docs/evidence/_audit/boundaries_baseline.json, and
any finding not in the baseline fails. (Identity, not counts: fixing one item must not hide a new one.)

FUNCTION checks (ledger = status.json rows with pc_addr + pc_size):
  fn_overlap        two rows whose extents intersect (fold aliases / marker rows excluded)
                    -- detector: audit_pc_extents.find_overlaps
  fn_no_terminator  a row whose extent does not end on ret / ret imm16 / jmp  (split or overrun)
                    -- detector: audit_extent_terminator.classify, gated on its DONE control
  fn_interior_call  a 16-ALIGNED direct-call target strictly INSIDE a non-vendored row (a merge:
                    one row swallowing a second function). Only REAL call sites count: the e8 must
                    start a `call` in the cached whole-exe listing (false e8 decodes are dropped).
  fn_uncovered      a direct-call target below the CRT/vendored cut that no row covers (missing body)
  fn_data_only      a body reached only through a .rdata/.data pointer that no row covers
                    (vtable-only methods; DirectShow-installed ones excluded as vendored)
                    -- detectors: audit_unrowed_entries.call_targets / data_only_bodies

GLOBAL checks (source = `// 0x00XXXXXX` address comments on declarations in include/ and src/,
data range >= 0x0052f000, vendored dirs skipped; class qualifiers dropped, so `cX::Foo` == `Foo`):
  glob_multiname    one address declared under 2+ different names (a split identity)
  glob_multiaddr    one name declared at 2+ different addresses (a merge, or a copy-paste address)
  glob_inside_item  a claimed address strictly INSIDE a sized Ghidra data item (pc_global):
                    a member declared as its own global, or a wrong Ghidra type -- read before acting
  glob_inside_var   SPLIT VARIABLE: a claimed address strictly INSIDE one dev variable -- LR2.MAP size placed
                    at its CONFIRMED PC<->PS2 global sibling (e.g. g_raceMgr declared alone inside
                    gTheGameManager). The dev wrote one object; ours declares its members separately.
  glob_decl_overlap a declaration whose own type size (primitive / pointer / array of those) runs into
                    the next claimed global: a merge, a wrong array length, or the same split seen from
                    the other side

  glob_noaddr       an `extern` data declaration in game code with no `// 0x00XXXXXX` address comment: invisible
                    to every check above. A real exception says why: `// [no-addr: <reason>]`
  glob_cpp_extern   an `extern` data declaration inside a src/ .cpp: globals are declared ONCE, in the owning
                    header (LR2.MAP compiland); per-TU externs are how one address got several names
  glob_split_use    references (comments stripped) to a baselined split-variable / overlap name, per file: the
                    debt may shrink, never spread (identity name|file; a higher count than the baseline fails)
  glob_dup_decl     one global (same address AND name) declared in 2+ files of include/ and src/: only its
                    compiland header may declare it (header named after the defining .cpp / the LR2.MAP compiland
                    of its confirmed PS2 sibling, else the one declaring header that .cpp includes directly);
                    the definition in the owning .cpp does not count. Identity `extra-file|name`.
  glob_multiname / glob_inside_var also fail when an address already in the baseline gains a NEW name.

  python tools/audit_boundaries.py                  check vs baseline; exit 1 on any NEW finding
  python tools/audit_boundaries.py --list [CHECK]   print every current finding (optionally one check)
  python tools/audit_boundaries.py --write-baseline (re)write the baseline -- LOWERS only for glob_* checks
  python tools/audit_boundaries.py --write-baseline --accept CHECK:ID [--accept ...] --approved-by WHO --why TEXT
                                                    add a glob_* finding (user approval; journaled)
  python tools/audit_boundaries.py --selftest       detector controls only (no binary/ledger needed)
"""
import argparse
import bisect
import collections
import contextlib
import io
import json
import os
import re
import sqlite3
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

BASE = os.path.join(REPO, 'docs', 'evidence', '_audit', 'boundaries_baseline.json')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
DB = os.path.join(REPO, 'docs', 'evidence', '_db', 'lr2.sqlite')

CHECKS = ('fn_overlap', 'fn_no_terminator', 'fn_interior_call', 'fn_uncovered', 'fn_data_only',
          'glob_multiname', 'glob_multiaddr', 'glob_inside_item', 'glob_inside_var', 'glob_decl_overlap',
          'glob_noaddr', 'glob_cpp_extern', 'glob_split_use', 'glob_dup_decl')
# glob_* findings may only be ADDED to the baseline with explicit user approval (--accept ID --approved-by WHO);
# a check whose key is missing from the baseline is being introduced and is bootstrapped once.
GUARDED = tuple(k for k in CHECKS if k.startswith('glob_'))
# Checks whose identity also carries a VALUE that must not grow: names at one address, references per file.
SET_VALUED = ('glob_multiname', 'glob_inside_var')
COUNTED = ('glob_split_use',)

# ---------------------------------------------------------------- global-side source scan
DATA_LO = 0x0052f000          # first byte past .text (0x00401000 + 0x12DA08, rounded up)
EXT = ('.c', '.cpp', '.h', '.hpp', '.inl')
VENDORED_DIR = re.compile(r'(^|/)(src/crt|src/vendor[^/]*)(/|$)|ogg|vorbis', re.I)
# The address must OPEN the comment (`int x; // 0x0057...`), so prose that merely mentions an
# address in a member's comment is not a claim.
ADDR_COMMENT = re.compile(r'//\s*(?:@\s*)?(?:0x)?0*([4-7][0-9A-Fa-f]{5})\b')
DECL = re.compile(r'^\s*(?:extern\s+|static\s+)?(?:(?:const|volatile|unsigned|signed|struct|class|enum)\s+)*'
                  r'[A-Za-z_][\w:<>,]*(?:\s*\*+\s*|\s+|\s*&\s*)\**\s*([A-Za-z_][\w:]*)\s*'
                  r'(?:\[[^\]]*\]\s*)*(?:=[^;]*)?;')
# Lines DECL would misread as a declaration: a forward TYPE declaration (`struct sX;   // 0x...` names the
# type of the object at that address, it declares no variable) and a switch label followed by a plain
# assignment (`default: world = "sandy";  // 0x...` -- DECL takes `default:` as the type).
NOT_DECL = re.compile(r'^\s*(?:(?:struct|class|union|enum)\s+[A-Za-z_]\w*\s*;|(?:default|case\b[^:]*):)')


# Byte size of a declaration whose type is a primitive, a pointer, or an array of those. None = unknown
# (a struct by value): such a declaration is simply not used by glob_decl_overlap, never guessed.
PRIM = {'char': 1, 'bool': 1, 'BYTE': 1, 'u8': 1, 'short': 2, 'WORD': 2, 'u16': 2, 'wchar_t': 2,
        'int': 4, 'long': 4, 'float': 4, 'DWORD': 4, 'u32': 4, 'BOOL': 4, 'unsigned': 4, 'signed': 4,
        'double': 8, '__int64': 8}
SIZED = re.compile(r'^\s*(?:extern\s+|static\s+)?((?:(?:const|volatile|unsigned|signed|struct|class|enum)\s+)*'
                   r'[A-Za-z_][\w:<>,]*)\s*(\**)\s*&?\s*[A-Za-z_][\w:]*\s*((?:\[[^\]]*\]\s*)*)(?:=[^;]*)?;')


def decl_size(code):
    m = SIZED.match(code)
    if not m:
        return None
    words = m.group(1).split()
    base = 4 if m.group(2) else None
    if base is None:
        core = [w for w in words if w not in ('const', 'volatile', 'struct', 'class', 'enum')]
        if not core:
            return None
        if core[-1] in ('unsigned', 'signed'):
            base = 4
        else:
            base = PRIM.get(core[-1])
            if base is None:
                return None
    for d in re.findall(r'\[([^\]]*)\]', m.group(3)):
        d = d.strip()
        if not re.match(r'^(0x[0-9A-Fa-f]+|\d+)$', d):
            return None
        base *= int(d, 0)
    return base


FILE_STATIC = set()   # (addr, name) of file-scope `static` definitions in a .cpp (filled by scan_global_claims)


CLASS_OF = {}         # (addr, name) -> {class, or '' for a declaration outside any class} (filled by scan_global_claims)
CLASS_HEAD = re.compile(r'\b(?:struct|class|union)\s+([A-Za-z_]\w*)\s*(?::[^:;{}()][^;{}()]*)?$')


def line_classes(text):
    """The class whose member list each line of `text` starts in, '' when the innermost open brace is not a class."""
    text = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), text, flags=re.S)
    out, stack, head = [], [], ''
    for line in text.split('\n'):
        out.append(stack[-1] if stack else '')
        code = re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', '0', line).split('//', 1)[0]
        if code.lstrip().startswith('#'):
            continue
        for part in re.split(r'([{};])', code):
            if part == '{':
                m = CLASS_HEAD.search(head.strip())
                stack.append(m.group(1) if m else '')
                head = ''
            elif part == '}':
                if stack:
                    stack.pop()
                head = ''
            elif part == ';':
                head = ''
            else:
                head += ' ' + part
    return out


def different_classes(name, a, b):
    """True only if both addresses belong to a KNOWN class and share none: X::m_t and Y::m_t are two variables
    (LR2.MAP: m_FadeTime__22cDetachedBricksManager, m_FadeTime__14cWeaponNemesis). A declaration outside a class
    keeps colliding with every other one. Owner approved 23.12.2026 ("Fix the checker")."""
    ca, cb = CLASS_OF.get((a, name), {''}), CLASS_OF.get((b, name), {''})
    return '' not in ca and '' not in cb and not (ca & cb)


def scan_global_claims(files, sizes=None):
    """files: iterable of (relpath, text). -> {addr: {name: [relpath:line, ...]}}
    sizes, if a dict is passed, is filled with {addr: {name: declared byte size or None}}."""
    claims = collections.defaultdict(lambda: collections.defaultdict(list))
    for rel, text in files:
        inside = None
        for i, line in enumerate(text.split('\n'), 1):
            if '//' not in line:
                continue
            code, com = line.split('//', 1)
            m = ADDR_COMMENT.match('//' + com)
            if not m:
                continue
            a = int(m.group(1), 16)
            if a < DATA_LO or '(' in code:
                continue
            d = None if NOT_DECL.match(code) else DECL.match(code)
            if d:
                n = d.group(1).split('::')[-1]
                claims[a][n].append('%s:%d' % (rel, i))
                if inside is None:
                    inside = line_classes(text)
                owner = d.group(1).split('::')[-2] if '::' in d.group(1) else inside[i - 1]
                CLASS_OF.setdefault((a, n), set()).add(owner)
                if rel.endswith('.cpp') and code.lstrip().startswith('static '):
                    FILE_STATIC.add((a, n))
                if sizes is not None:
                    z = decl_size(code)
                    sizes.setdefault(a, {})
                    if z is not None or n not in sizes[a]:
                        sizes[a][n] = z
    return claims


def tree_files():
    for top in ('include', 'src'):
        for dp, dn, fn in os.walk(os.path.join(REPO, top)):
            dn[:] = [x for x in dn if x not in ('goldens', '__pycache__')]
            for f in fn:
                if not f.lower().endswith(EXT):
                    continue
                p = os.path.join(dp, f)
                rel = os.path.relpath(p, REPO).replace('\\', '/')
                if VENDORED_DIR.search(rel):
                    continue
                try:
                    yield rel, open(p, encoding='utf-8', errors='replace').read()
                except OSError:
                    pass


def global_findings(claims, items, variables=(), sizes=None):
    """claims from scan_global_claims; items: sorted [(addr, size, type, name)] of sized data (Ghidra);
    variables: [(pc_start, pc_extent, ps2_name)] from confirmed PC<->PS2 global siblings;
    sizes: {addr: {name: declared size}} from scan_global_claims(sizes=...)."""
    out = {'glob_multiname': {}, 'glob_multiaddr': {}, 'glob_inside_item': {},
           'glob_inside_var': {}, 'glob_decl_overlap': {}}
    by_name = collections.defaultdict(set)
    for a, names in claims.items():
        for n in names:
            by_name[n].add(a)
        if len(names) > 1:
            out['glob_multiname']['0x%08x' % a] = ', '.join(
                '%s (%s)' % (n, names[n][0]) for n in sorted(names))
    for n, addrs in by_name.items():
        # A file-scope `static` in a .cpp is compiland-local: LR2.MAP attests same-named locals in different
        # compilands (Occluded / pRayPos are `(object,local)` in both Terrain Oclusion.cpp and
        # scPartitionerStatic.cpp), so such a definition never collides with another compiland's name.
        shared = [a for a in addrs if (a, n) not in FILE_STATIC]
        if any(not different_classes(n, a, b) for a in shared for b in shared if a < b):
            out['glob_multiaddr'][n] = ', '.join(
                '0x%08x (%s)' % (a, claims[a][n][0]) for a in sorted(addrs))
    starts = [x[0] for x in items]
    for a, names in claims.items():
        i = bisect.bisect_right(starts, a) - 1
        if i >= 0 and items[i][0] < a < items[i][0] + items[i][1]:
            it = items[i]
            out['glob_inside_item']['0x%08x' % a] = '%s inside 0x%08x+0x%x %s %s' % (
                '/'.join(sorted(names)), it[0], it[1], it[2], it[3])
    # SPLIT VARIABLE: a separately declared global whose address lies inside ONE dev variable (LR2.MAP size,
    # placed at its confirmed PC sibling address) -- a member/element of it declared as its own global.
    for va, ext, vn in variables:
        for a, names in claims.items():
            if va < a < va + ext:
                out['glob_inside_var']['0x%08x' % a] = '%s is +0x%x inside %s (0x%08x, %#x B)' % (
                    '/'.join(sorted(names)), a - va, vn, va, ext)
    # OVERLAPPING DECLARATIONS: a declaration whose own type size runs over the next claimed global.
    if sizes:
        srt = sorted(claims)
        for i, a in enumerate(srt[:-1]):
            z = max((v for v in sizes.get(a, {}).values() if v), default=None)
            b = srt[i + 1]
            if z and a + z > b:
                n = max(sizes[a], key=lambda k: sizes[a][k] or 0)
                out['glob_decl_overlap']['0x%08x' % a] = '%s (%d B, %s) runs 0x%x into %s at 0x%08x' % (
                    n, z, claims[a][n][0], a + z - b, '/'.join(sorted(claims[b])), b)
    return out


VAR_EXTENTS = os.path.join(REPO, 'docs', 'evidence', '_audit', 'var_extents.json')


EXTERN = re.compile(r'^\s*extern\s+(?!"C")')
NO_ADDR_OK = re.compile(r'\[no-addr:\s*[^\]]+\]')


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), text, flags=re.S)
    return '\n'.join(l.split('//', 1)[0] for l in text.split('\n'))


def extern_findings(files):
    """glob_noaddr / glob_cpp_extern over (relpath, text): extern DATA declarations (function prototypes, which
    carry `(`, are skipped). Identity `relpath|name` -- line numbers would churn on every edit."""
    noaddr, cppext = {}, {}
    for rel, text in files:
        for i, line in enumerate(text.split('\n'), 1):
            if not EXTERN.match(line):
                continue
            code, _, com = line.partition('//')
            if '(' in code:
                continue
            d = DECL.match(code)
            if not d:
                continue
            n = d.group(1).split('::')[-1]
            key = '%s|%s' % (rel, n)
            if not ADDR_COMMENT.match('//' + com) and not NO_ADDR_OK.search(com):
                noaddr[key] = 'line %d: %s' % (i, code.strip()[:90])
            if rel.startswith('src/') and rel.endswith(('.cpp', '.c')):
                cppext[key] = 'line %d: %s' % (i, code.strip()[:90])
    return {'glob_noaddr': noaddr, 'glob_cpp_extern': cppext}


_HDR_INDEX = None


def header_index():
    """[(addr, name, header)] for every address-commented extern in include/ (the declarations that are right)."""
    global _HDR_INDEX
    if _HDR_INDEX is None:
        _HDR_INDEX = []
        for rel, text in tree_files():
            if not rel.startswith('include/'):
                continue
            for line in text.split('\n'):
                if not EXTERN.match(line):
                    continue
                code, _, com = line.partition('//')
                d, m = DECL.match(code), ADDR_COMMENT.match('//' + com)
                if d and m and '(' not in code:
                    _HDR_INDEX.append((int(m.group(1), 16), d.group(1).split('::')[-1], rel))
    return _HDR_INDEX


def header_hint(ident, val):
    """Where a .cpp extern belongs (rule 9): evidence order -- the header already declaring the name; the header
    declaring a global within 0x80 of its address; the compiland-named header of its PS2 twin's compiland."""
    rel, name = ident.split('|', 1)
    addr = None
    try:
        n = int(re.match(r'line (\d+)', val).group(1))
        line = open(os.path.join(REPO, rel), encoding='utf-8', errors='replace').read().split('\n')[n - 1]
        m = ADDR_COMMENT.search(line)
        addr = int(m.group(1), 16) if m else None
    except (AttributeError, OSError, IndexError):
        pass
    idx = header_index()
    same = sorted({h for a, nm, h in idx if nm == name})
    if same:
        return 'already declared in %s: #include it and delete this line' % ', '.join(same)
    def hdr_of(cpp):
        h = 'include/%s.h' % re.sub(r'[^A-Za-z0-9_]', '', os.path.splitext(cpp)[0])
        return h + ('' if os.path.exists(os.path.join(REPO, h)) else ' (create it)')
    if addr is not None:                    # 2. the PS2 twin of a placed variable names its compiland
        try:
            import bisect
            import task_roles
            vs = task_roles.placed_variables()
            k = bisect.bisect_right([v[0] for v in vs], addr) - 1
            if k >= 0 and vs[k][0] <= addr < vs[k][0] + vs[k][1]:
                c = task_roles.con()
                o = c.execute('SELECT owner FROM ps2_symbol WHERE addr=?', (vs[k][2],)).fetchone()
                c.close()
                if o and o[0]:
                    return 'declare it in %s (PS2 twin in compiland %s)' % (hdr_of(o[0]), o[0])
        except Exception:
            pass
    try:                                    # 3. the compiland that owns this file's rows
        import sqlite3
        c = sqlite3.connect('file:%s?mode=ro' % os.path.join(REPO, 'docs', 'evidence', '_db', 'lr2.sqlite'), uri=True)
        o = c.execute("SELECT owner, COUNT(*) n FROM fn WHERE src=? AND owner LIKE '%.cpp' AND owner NOT LIKE '%(%' "
                      "AND owner NOT LIKE '%[%' GROUP BY owner ORDER BY n DESC LIMIT 1", (rel,)).fetchone()
        c.close()
        if o:
            near = [nm for a, nm, h in header_index() if addr is not None and abs(a - addr) <= 0x40]
            return 'declare it in %s (this file\'s compiland %s; claim hdr: first)%s' % (
                hdr_of(o[0]), o[0], (' -- address neighbours: ' + ', '.join(near[:3])) if near else '')
    except Exception:
        pass
    return ('declare it once in the header of the compiland that defines it, with its // 0xADDR '
            '(`python tools/task.py owner 0xADDR`); no such header -> create it, compiland-named')


INCLUDE_RE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)


def scan_decls(files):
    """[(addr, name, relpath, is_definition)] for every address-commented data declaration. A definition is a
    non-extern claim in a .c/.cpp file (the one place the global is allowed to appear besides its header)."""
    out = []
    for rel, text in files:
        is_src = rel.endswith(('.c', '.cpp'))
        for line in text.split('\n'):
            if '//' not in line:
                continue
            code, com = line.split('//', 1)
            m = ADDR_COMMENT.match('//' + com)
            if not m:
                continue
            a = int(m.group(1), 16)
            if a < DATA_LO or '(' in code or NOT_DECL.match(code):
                continue
            d = DECL.match(code)
            if d:
                out.append((a, d.group(1).split('::')[-1], rel, is_src and not EXTERN.match(code)))
    return out


def _stem(name):
    """'PS2 Rendering.cpp' / 'src/render/Rendering.cpp' -> 'Rendering' (platform prefix, spaces, dirs dropped)."""
    s = os.path.splitext(os.path.basename(name.replace('\\', '/')))[0]
    s = re.sub(r'^PS2\s+', '', s)
    return re.sub(r'[^A-Za-z0-9_]', '', s)


def canonical_header(decl_files, owner_cpp, compiland, texts, headers):
    """The compiland header of one global (rule 9). owner_cpp: the src .cpp that DEFINES it (None if none);
    compiland: LR2.MAP compiland of its confirmed PS2 sibling (None if none); texts: {relpath: text};
    headers: set of include/ relpaths. -> (header or None, evidence)."""
    stems = []                                 # LR2.MAP is the oracle: its compiland outranks where WE define it
    if compiland:                              # (PoolConstants.cpp etc. are project stand-ins, not dev files)
        stems.append((_stem(compiland), 'LR2.MAP compiland ' + compiland))
    if owner_cpp:
        stems.append((_stem(owner_cpp), 'defined in ' + owner_cpp))
    for st, ev in stems:                       # 1. the compiland-named header, already declaring it
        h = 'include/%s.h' % st
        if h in decl_files:
            return h, ev
    cpps = [owner_cpp] if owner_cpp else []
    if compiland:                              # the PC file of the PS2 compiland
        cpps += sorted(r for r in texts if r.startswith('src/') and r.endswith('.cpp') and _stem(r) == _stem(compiland))
    for cpp in cpps:                           # 2. the NEAREST declaring header in the compiland .cpp's includes
        seen, level, depth = {cpp}, [cpp], 0
        while level:
            depth += 1
            nxt = []
            for f in level:
                for i in INCLUDE_RE.findall(texts.get(f, '')):
                    h = 'include/' + os.path.basename(i)
                    if h in headers and h not in seen:
                        seen.add(h)
                        nxt.append(h)
            hit = sorted(h for h in nxt if h in decl_files)
            if len(hit) == 1:
                return hit[0], '%s includes it at depth %d (%s)' % (cpp, depth, stems[0][1] if stems else cpp)
            if hit:
                break                          # two declarers equally near: no evidence which one is canonical
            level = nxt
    for st, ev in stems:                       # 3. the compiland-named header (declaration to be moved there)
        h = 'include/%s.h' % st
        if h in headers:
            return h, ev + '; not declared there yet'
    return None, (stems[0][1] if stems else 'no definition, no confirmed PS2 sibling')


def dup_decl_findings(files, compilands=None, name_compilands=None):
    """glob_dup_decl: one global (same address AND name) declared in 2+ files. The only allowed declaration is
    the one in its compiland header; the definition in the owning .cpp does not count. compilands: {addr: LR2.MAP
    compiland} (confirmed siblings); name_compilands: {PS2 data name (class dropped): compiland} for names that
    occur ONCE in LR2.MAP. Identity `relpath|name` of every EXTRA declaring file."""
    files = list(files)
    texts = dict(files)
    headers = {r for r in texts if r.startswith('include/')}
    groups = collections.defaultdict(lambda: {'decl': set(), 'def': set()})
    for a, n, rel, is_def in scan_decls(files):
        groups[(a, n)]['def' if is_def else 'decl'].add(rel)
    out = {}
    for (a, n), g in groups.items():
        if len(g['decl']) < 2:
            continue
        owner_cpp = sorted(g['def'])[0] if len(g['def']) == 1 else None
        comp = (compilands or {}).get(a) or (name_compilands or {}).get(n)
        canon, ev = canonical_header(g['decl'], owner_cpp, comp, texts, headers)
        for rel in sorted(g['decl'] - {canon}):
            out['%s|%s' % (rel, n)] = '0x%08x -> %s (%s)' % (
                a, canon or 'canonical header UNKNOWN', ev)
    return {'glob_dup_decl': out}


def global_compilands():
    """{pc_addr: LR2.MAP compiland} for every confirmed data-global sibling (and placed variable start)."""
    if not os.path.exists(DB):
        return {}
    con = sqlite3.connect(DB)
    out = {pc: o for pc, o in con.execute(
        "SELECT s.pc, p.owner FROM sibling s JOIN ps2_symbol p ON p.addr = s.ps2 "
        "WHERE s.kind = 'global' AND s.confidence = 'confirmed' AND p.owner LIKE '%.cpp'")}
    con.close()
    return out


def name_compilands():
    """{name: LR2.MAP compiland} for PS2 DATA symbols whose name (class qualifier dropped) occurs exactly once in
    the MAP -- e.g. cWeaponBloodhound::m_LaunchTime -> 'Weapon Bloodhound.cpp'. Ambiguous names give nothing."""
    if not os.path.exists(DB):
        return {}
    con = sqlite3.connect(DB)
    seen = collections.defaultdict(set)
    for n, o in con.execute("SELECT name, owner FROM ps2_symbol WHERE kind = 'data' AND owner LIKE '%.cpp'"):
        seen[n.split('::')[-1]].add((n, o))
    con.close()
    return {k: next(iter(v))[1] for k, v in seen.items() if len(v) == 1}


def split_use_findings(files, debt_names):
    """glob_split_use: per (debt name, file) the number of code references (comments stripped)."""
    out = {}
    if not debt_names:
        return {'glob_split_use': out}
    pat = re.compile(r'\b(' + '|'.join(sorted(map(re.escape, debt_names), key=len, reverse=True)) + r')\b')
    for rel, text in files:
        cnt = collections.Counter(pat.findall(strip_comments(text)))
        for n, k in cnt.items():
            out['%s|%s' % (n, rel)] = '%d refs' % k
    return {'glob_split_use': out}


def debt_names(res):
    """Names a split / overlap finding is about: the separately declared member (inside_var) and the
    overrunning declaration (decl_overlap). Multiname aliases are NOT here: which alias is the debt is a
    judgement, and the canonical one must stay freely usable."""
    out = set()
    for v in res.get('glob_inside_var', {}).values():
        out.update(v.split(' is +', 1)[0].split('/'))
    for v in res.get('glob_decl_overlap', {}).values():
        out.add(v.split(' (', 1)[0])
    return {n for n in out if re.match(r'^[A-Za-z_]\w*$', n)}


# two spellings: LR2_CHECK(sizeof(X) == N) (include/LayoutCheck.h) and the older typedef char x[(sizeof(X) == N) ? 1 : -1]
SIZE_ASSERT = re.compile(r'(?:typedef\s+char\s+\w+\s*\[|\bLR2_CHECK\s*\()\s*\(?\s*sizeof\s*\(\s*([A-Za-z_]\w*)\s*\)\s*==\s*'
                         r'(0x[0-9A-Fa-f]+|\d+)\s*\)?\s*(?:\?|\)\s*;|;)')
BYVAL_DECL = re.compile(r'^\s*(?:extern\s+|static\s+)?(?:struct\s+|class\s+)?([A-Za-z_]\w*)\s+([A-Za-z_]\w*)\s*;'
                        r'\s*//\s*(?:0x)?0*([4-7][0-9A-Fa-f]{5})\b')


def pc_var_sizes(files=None):
    """{pc_addr: byte size} for globals declared BY VALUE with a class whose PC size the compiler itself
    pins (`typedef char _chk_X_size[(sizeof(X) == 0x94) ? 1 : -1];`). That is PC-binary evidence: the
    object at that address is exactly that big here, whatever the PS2 (MWCC, other platform layer) symbol
    measures. Measured 16.12.2026: PS2 gInput is 0x280 B, the PC cInputManager (DirectInput) 0x94 B, so
    gpSoundOutput 0x00653124 (SoundEngine.cpp's own global) read as "+0xa4 inside gInput"."""
    files = list(files) if files is not None else list(tree_files())
    sz, typ = {}, {}
    for _rel, text in files:
        for m in SIZE_ASSERT.finditer(text):
            sz[m.group(1)] = int(m.group(2), 0)
        for line in text.split('\n'):
            m = BYVAL_DECL.match(line)
            if m:
                typ.setdefault(int(m.group(3), 16), set()).add(m.group(1))
    out = {}
    for a, ts in typ.items():
        known = {sz[t] for t in ts if t in sz}
        if len(known) == 1 and len(ts) == 1:   # one type, one pinned size: anything else is not evidence
            out[a] = known.pop()
    return out


def sibling_variables(files=None):
    """[(pc_start, pc_extent, ps2_name)] for every CONFIRMED data-global sibling with a PS2 size, plus the
    variables tools/derive_var_extents.py placed by reloc voting (control-gated; tagged ` [derived]`; a confirmed
    sibling wins on the same PC start). vtables are excluded on purpose: a PS2 (MWCC) vtable has a different
    header and slot layout, so its size says nothing about the PC extent. The extent is capped at the next
    variable's PC start (ABI size drift), and at the PC type's compiler-pinned size (pc_var_sizes)."""
    if not os.path.exists(DB):
        return []
    pcsz = pc_var_sizes(files)
    con = sqlite3.connect(DB)
    rows = con.execute("SELECT s.pc, p.name, p.size FROM sibling s JOIN ps2_symbol p ON p.addr = s.ps2 "
                       "WHERE s.kind = 'global' AND s.confidence = 'confirmed' AND p.size > 0").fetchall()
    have = {r[0] for r in rows}
    if os.path.exists(VAR_EXTENTS):
        for v in json.load(open(VAR_EXTENTS, encoding='utf-8')).get('variables', []):
            if v['pc'] not in have:
                rows.append((v['pc'], v['name'] + ' [derived]', v['extent']))
    starts = sorted({r[0] for r in rows})
    out = []
    for pc, name, size in rows:
        i = bisect.bisect_right(starts, pc)
        cap = (starts[i] - pc) if i < len(starts) else size
        out.append((pc, min(size, cap, pcsz.get(pc, size)), name))
    return sorted(out)


# ---------------------------------------------------------------- function side
def function_findings(st, pe):
    import audit_pc_extents as PX
    import audit_extent_terminator as TX
    import audit_unrowed_entries as UX
    import ledger_vendor as LV

    out = {k: {} for k in CHECKS if k.startswith('fn_')}
    rows = []
    for k, v in st.items():
        a, s = PX.key_addr(k), PX.parse_hex(v.get('pc_size'))
        if a is None or not s:
            continue
        rows.append((a, s, k, v))
    rows.sort(key=lambda r: (r[0], r[1], r[2]))

    for x, y in PX.find_overlaps(rows):
        if PX.key_addr(x[2]) == PX.key_addr(y[2]):
            continue
        if PX.MARKER.search(x[3].get('ps2_name') or '') or PX.MARKER.search(y[3].get('ps2_name') or ''):
            continue
        out['fn_overlap']['%s|%s' % (x[2], y[2])] = '0x%08x+0x%x runs 0x%x into 0x%08x' % (
            x[0], x[1], x[0] + x[1] - y[0], y[0])

    ctl = [r for r in rows if r[3].get('state') == 'DONE']
    ok = sum(1 for r in ctl if TX.classify(pe, r[0], r[1]) not in (None, 'OUT-OF-TEXT'))
    if ctl and ok * 100.0 / len(ctl) < 97.0:
        raise SystemExit('audit_boundaries: terminator model fails its DONE control (%d/%d) -- '
                         'fix audit_extent_terminator, the findings would be noise' % (ok, len(ctl)))
    for a, s, k, v in rows:
        if v.get('state') in ('DONE', LV.VENDORED):
            continue                       # DONE: extent proven by the gate; VENDORED: aggregate rows (CRT, SDK data)
        if TX.classify(pe, a, s) in (None, 'OUT-OF-TEXT'):
            out['fn_no_terminator'][k] = '[%s] size 0x%x %s' % (
                v.get('state'), s, (v.get('ps2_name') or '')[:60])

    starts = {r[0]: r[1] for r in rows}
    srt = sorted(starts)
    meta = {r[0]: r for r in rows}

    def covering(t):
        i = bisect.bisect_right(srt, t) - 1
        if i >= 0 and srt[i] <= t < srt[i] + max(starts[srt[i]], 1):
            return meta[srt[i]]
        return None

    with contextlib.redirect_stdout(io.StringIO()):     # the helpers narrate; we only want sets
        targets = UX.call_targets(pe)
    # REAL CALL SITES ONLY. call_targets() is a linear 0xE8 byte walk, so an `e8` inside another
    # instruction (`8b e8` = mov ebp,eax; a `c7 45 e8 ..` ModRM byte; an absolute address) yields a
    # phantom target. A site counts only if the cached whole-exe linear-sweep listing starts a `call`
    # instruction there. Calibrated 2026-12-04 on the t1318 hand-read set: the six FALSE interior hits
    # (0x436650 0x43bb30 0x446eb0 0x48e710 0x48e7e0 0x4cc6e0) are all rejected, the REAL 0x44ec20 kept.
    real = real_call_sites()
    at_start = [t for t in targets if t in starts]
    kept = sum(1 for t in at_start if any(s in real for s in targets[t]))
    if at_start and kept * 100.0 / len(at_start) < 99.0:
        raise SystemExit('audit_boundaries: call-site filter fails its control (%d/%d targets at a rowed '
                         'start keep a real call site) -- the listing is stale or desynced' % (kept, len(at_start)))
    targets = {t: [s for s in v if s in real] for t, v in targets.items()}
    targets = {t: v for t, v in targets.items() if v}
    with contextlib.redirect_stdout(io.StringIO()):
        vend_audio = UX.vendored_audio(targets, starts)
        bodies, thunk_t = UX.data_only_bodies(pe, targets, starts)
        ds = UX.directshow_blind(pe, targets, starts, {r[0]: (r[3].get('ps2_name') or '') for r in rows})
    for t in sorted(targets):
        if t in starts or t >= UX.CRT:
            continue
        cov = covering(t)
        if cov:
            if cov[3].get('state') == LV.VENDORED or t % 16:
                continue
            out['fn_interior_call']['0x%08x' % t] = 'x%d inside %s +0x%x [%s] %s' % (
                len(targets[t]), cov[2], cov[1], cov[3].get('state'), (cov[3].get('ps2_name') or '')[:50])
        elif t not in vend_audio:
            out['fn_uncovered']['0x%08x' % t] = 'x%d direct call(s), first from 0x%08x' % (
                len(targets[t]), targets[t][0])
    for t in sorted(set(bodies) | set(thunk_t)):
        if t in ds:
            continue
        out['fn_data_only']['0x%08x' % t] = 'data pointer only' if t in bodies else 'behind an e9 thunk'
    return out


def real_call_sites():
    """Addresses where the cached whole-exe dumpbin listing starts a `call` instruction."""
    import match_function_2 as M
    with contextlib.redirect_stdout(io.StringIO()):
        lines = M.og_disasm_cached()
    out = set()
    for ln in lines:
        m = M.INSN.match(ln)
        if m and m.group(3).startswith('call'):
            out.add(int(m.group(1), 16))
    return out


def sized_data_items():
    if not os.path.exists(DB):
        return []
    con = sqlite3.connect(DB)
    items = []
    for a, s, t, n in con.execute('SELECT addr, size, type, name FROM pc_global'):
        a = int(a, 16) if isinstance(a, str) else a
        if a is not None and s and s > 4 and DATA_LO <= a < 0x00700000:
            items.append((a, s, t or '', n or ''))
    return sorted(items)


def measure():
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    pe = open(PE, 'rb').read()
    res = function_findings(st, pe)
    sizes = {}
    files = list(tree_files())
    claims = scan_global_claims(files, sizes)
    res.update(global_findings(claims, sized_data_items(), sibling_variables(files), sizes))
    res.update(extern_findings(files))
    res.update(dup_decl_findings(files, global_compilands(), name_compilands()))
    return res


def add_split_use(res, base):
    """glob_split_use is measured for the debt names of the BASELINE plus the current findings, so a name keeps
    being tracked while its split is still open."""
    names = debt_names(res) | debt_names(base)
    res.update(split_use_findings(tree_files(), names))
    return res


FILE_CHECKS = ('glob_noaddr', 'glob_cpp_extern', 'glob_split_use', 'glob_dup_decl')


def held_by_others():
    """{path: 'person/agent'} for files under ANOTHER person's active shared claim (src path / hdr:X.h)."""
    try:
        import coord
        me = coord.whoami()
        return {('include/' + r['target'][4:] if r['target'].startswith('hdr:') else r['target']):
                '%s/%s' % (r['person'], r['agent']) for r in coord.list_claims(sync=False) if r['person'] != me}
    except Exception:
        return {}


def finding_path(k, ident):
    if k == 'glob_split_use':
        return ident.split('|', 1)[1]
    return ident.split('|', 1)[0]


def regressions(k, cur, old):
    """Findings of check k that are NEW relative to the baseline dict old (identity, grown name set, grown count)."""
    out = []
    for i in sorted(cur):
        if i not in old:
            out.append((i, cur[i]))
        elif k in SET_VALUED and names_of(k, cur[i]) - names_of(k, old[i]):
            out.append((i, 'NEW NAME(S) %s -- %s' % (','.join(sorted(names_of(k, cur[i]) - names_of(k, old[i]))),
                                                     cur[i])))
        elif k in COUNTED and count_of(cur[i]) > count_of(old[i]):
            out.append((i, 'grew %s -> %s' % (old[i], cur[i])))
    return out


def names_of(k, v):
    if k == 'glob_multiname':
        return {p.split(' (', 1)[0].strip() for p in re.split(r',\s*(?![^()]*\))', v)}
    return set(v.split(' is +', 1)[0].split('/'))


def count_of(v):
    m = re.match(r'(\d+)', v or '')
    return int(m.group(1)) if m else 0


# ---------------------------------------------------------------- controls
def selftest():
    import audit_extent_terminator as TX
    # global split / merge / inside-item must fire, and plain claims must not
    files = [('a.h', 'extern int g_foo;   // 0x00579140\nstatic float k; // 0x0052fa14\n'
                     'int c::Bar;  // 0x00560000\n'),
             ('b.cpp', 'int PhysicsFPS;   // 0x00579140  the real name\nint k; // 0x0052fa18\n'
                       'void F(); // 0x00579140 a function, not a claim\n'
                       '    int capacity; // +0x08 member, not a claim\n'
                       '    int stride;   // read by the getter at 0x00579140 -- prose, not a claim\n'
                       'int Bar; // 0x00560000 same name via qualifier\n'
                       'struct sFwd;   // 0x00579140 a type forward decl, not a claim\n'
                       '    default: world = "sandy";   // 0x00579140 a label + assignment, not a claim\n')]
    c = scan_global_claims(files)
    assert set(c[0x579140]) == {'g_foo', 'PhysicsFPS'}, c[0x579140]
    assert set(c[0x560000]) == {'Bar'}, 'class qualifier must be dropped'
    f = global_findings(c, [(0x0052fa10, 0x10, 'float[4]', 'tbl')])
    assert list(f['glob_multiname']) == ['0x00579140'], f['glob_multiname']
    assert set(f['glob_multiaddr']) == {'k'}, f['glob_multiaddr']
    assert set(f['glob_inside_item']) == {'0x0052fa14', '0x0052fa18'}, f['glob_inside_item']
    assert not global_findings(c, [(0x0052fa14, 4, 'float', 'k')])['glob_inside_item'], \
        'an item that STARTS at the claim is not "inside"'
    # split variable: a member declared alone inside a sibling-sized variable fires; the variable's own
    # start and the first byte past it do not
    f = global_findings(c, [], [(0x00560000, 0x10, 'gMgr'), (0x00579130, 0x20, 'gPhys')])
    assert set(f['glob_inside_var']) == {'0x00579140'}, f['glob_inside_var']
    f = global_findings(c, [], [(0x0055fff8, 0x10, 'gMgr')])
    assert set(f['glob_inside_var']) == {'0x00560000'}, f['glob_inside_var']
    assert not global_findings(c, [], [(0x00560000, 0x10, 'gMgr')])['glob_inside_var'], 'start is not inside'
    assert not global_findings(c, [], [(0x0055fff0, 0x10, 'gMgr')])['glob_inside_var'], 'end is exclusive'
    # equal names in two classes are two variables; the same class twice, or a free global beside a member, is not
    def multi(*src):
        return set(global_findings(scan_global_claims([('q%d.h' % k, s) for k, s in enumerate(src)]), [])['glob_multiaddr'])
    A = 'struct cQa : cBase {\n    void F() { int x; }\n    static const float m_q%s;   // 0x0057%s\n};\n'
    assert multi(A % ('1', '1000'), 'struct cQb\n{\n    static const float m_q1;   // 0x00571004\n};\n') == set()
    assert multi(A % ('2', '1010'), 'const float cQb::m_q2 = 1.0f;   // 0x00571014\n') == set()
    assert multi(A % ('3', '1020'), 'const float cQa::m_q3 = 1.0f;   // 0x00571024\n') == {'m_q3'}, 'same class twice'
    assert multi(A % ('4', '1030'), 'extern float m_q4;   // 0x00571034\n') == {'m_q4'}, 'a free global still collides'
    assert multi(A % ('5', '1040') + 'extern float m_q5;   // 0x00571044\n') == {'m_q5'}, 'after the class body'
    # PC-pinned size: a by-value global of a class with a sizeof assert gets that extent; ambiguity is not evidence
    pz = pc_var_sizes([('m.h', 'struct cM { int a[37]; };\n'
                                'typedef char _chk_cM_size[(sizeof(cM) == 0x94) ? 1 : -1];\n'
                                'cM  g_m;   // 0x00653080\n'
                                'extern cM *gp;   // 0x00653200\n'
                                'cN  g_n;   // 0x00653300\n')])
    assert pz == {0x00653080: 0x94}, pz
    assert pc_var_sizes([('m.h', 'LR2_CHECK(sizeof(cM) == 0x94);\ncM  g_m;   // 0x00653080\n')]) == pz
    assert pc_var_sizes([('m.h', 'LR2_CHECK(sizeof(cM) == 0x94 + 4);\ncM  g_m;   // 0x00653080\n')]) == {}
    # declared sizes and their overlap
    assert decl_size('extern float g_x[4];') == 16 and decl_size('extern cFoo *gp;') == 4
    assert decl_size('extern cFoo gObj;') is None, 'a by-value struct size must never be guessed'
    assert decl_size('static unsigned char t[2][0x3];') == 6
    sz = {}
    c2 = scan_global_claims([('c.h', 'extern float g_v[4];  // 0x00570000\nextern int g_n;  // 0x0057000c\n'
                                     'extern int g_m;  // 0x00570010\n')], sz)
    f = global_findings(c2, [], (), sz)
    assert list(f['glob_decl_overlap']) == ['0x00570000'], f['glob_decl_overlap']
    sz[0x00570000]['g_v'] = 12
    assert not global_findings(c2, [], (), sz)['glob_decl_overlap'], 'touching declarations do not overlap'
    # A2/A3: extern data without an address / inside a .cpp; prototypes, extern "C" and justified exceptions pass
    ef = extern_findings([
        ('src/x/A.cpp', 'extern int g_a;  // 0x00560000\nextern float g_b;\nextern void F(int);\n'
                        'extern "C" int g_c;\nextern int g_d;  // [no-addr: PS2-only]\n'),
        ('include/A.h', 'extern int g_e;\nextern cFoo *gpFoo;   // 0x00560010\n')])
    assert set(ef['glob_noaddr']) == {'src/x/A.cpp|g_b', 'include/A.h|g_e'}, ef['glob_noaddr']
    assert set(ef['glob_cpp_extern']) == {'src/x/A.cpp|g_a', 'src/x/A.cpp|g_b', 'src/x/A.cpp|g_d'}, ef['glob_cpp_extern']
    # glob_dup_decl: a second header extern fires; the compiland header + the owning .cpp definition does not;
    # the canonical header is found by the PS2 compiland (Rendering.cpp includes Renderer.h) without a definition
    ren = ('include/Renderer.h', 'struct cRenderer;\nextern cRenderer *gpRenderer;   // 0x00549dfc\n')
    cpp = ('src/render/Rendering.cpp', '#include "Renderer.h"\ncRenderer *gpRenderer;   // 0x00549dfc\n')
    hud = ('include/Hud.h', 'extern cRenderer *gpRenderer;   // 0x00549dfc\nextern int g_other;  // 0x00549e00\n')
    dd = dup_decl_findings([ren, cpp, hud])['glob_dup_decl']
    assert set(dd) == {'include/Hud.h|gpRenderer'} and 'include/Renderer.h' in dd['include/Hud.h|gpRenderer'], dd
    assert not dup_decl_findings([ren, cpp])['glob_dup_decl'], 'canonical header + .cpp definition is not a dup'
    dd = dup_decl_findings([ren, hud, (cpp[0], '#include "Renderer.h"\n')], {0x00549dfc: 'PS2 Rendering.cpp'})
    assert set(dd['glob_dup_decl']) == {'include/Hud.h|gpRenderer'}, dd
    dd = dup_decl_findings([ren, hud, ('src/x/X.cpp', 'extern cRenderer *gpRenderer;   // 0x00549dfc\n'), cpp])
    assert set(dd['glob_dup_decl']) == {'include/Hud.h|gpRenderer', 'src/x/X.cpp|gpRenderer'}, dd
    # a compiland-named header that does NOT declare the global loses to the declaring header the .cpp includes
    dd = dup_decl_findings([ren, cpp, hud, ('include/Rendering.h', 'extern float g_pi;  // 0x00536ba8\n')])
    assert set(dd['glob_dup_decl']) == {'include/Hud.h|gpRenderer'}, dd
    # ... also when the .cpp reaches it only through another header (Rendering.cpp -> PS2Renderer.h -> Renderer.h)
    dd = dup_decl_findings([ren, hud, ('include/PS2Renderer.h', '#include "Renderer.h"\n'),
                            ('src/render/Rendering.cpp', '#include "PS2Renderer.h"\ncRenderer *gpRenderer;  // 0x00549dfc\n'),
                            ('include/Rendering.h', 'extern float g_pi;  // 0x00536ba8\n')])
    assert set(dd['glob_dup_decl']) == {'include/Hud.h|gpRenderer'}, dd
    # the LR2.MAP compiland outranks a project stand-in definer: cWeaponBloodhound::m_LaunchTime is Weapon
    # Bloodhound.cpp's, so PoolConstants.h is the extra declaration even though PoolConstants.cpp defines it
    pool = [('include/PoolConstants.h', 'extern float m_LaunchTime;   // 0x0053356c\n'),
            ('src/data/PoolConstants.cpp', '#include "PoolConstants.h"\nfloat m_LaunchTime = 1.2f;   // 0x0053356c\n'),
            ('include/WeaponBloodhound.h', 'extern float m_LaunchTime;   // 0x0053356c\n')]
    dd = dup_decl_findings(pool, {}, {'m_LaunchTime': 'Weapon Bloodhound.cpp'})['glob_dup_decl']
    assert set(dd) == {'include/PoolConstants.h|m_LaunchTime'}, dd
    assert set(dup_decl_findings(pool)['glob_dup_decl']) == {'include/WeaponBloodhound.h|m_LaunchTime'}
    assert not dup_decl_findings([ren, ('include/W.h', 'extern cR *gpR2;  // 0x00549dfc\n')])['glob_dup_decl'], \
        'another NAME at the address is glob_multiname, not a dup'
    # A4: split-use counts code only; a grown count / a new alias at a baselined address regress
    su = split_use_findings([('src/y.cpp', 'g_hud->x = 1; // g_hud in a comment\n/* g_hud */ g_hud2 = g_hud;\n')],
                            {'g_hud'})['glob_split_use']
    assert su == {'g_hud|src/y.cpp': '2 refs'}, su
    assert regressions('glob_split_use', {'g_hud|a': '3 refs'}, {'g_hud|a': '2 refs'})
    assert not regressions('glob_split_use', {'g_hud|a': '1 refs'}, {'g_hud|a': '2 refs'})
    assert regressions('glob_multiname', {'0x1': 'a (x.h:1), b (y.cpp:2)'}, {'0x1': 'a (x.h:1)'})
    assert not regressions('glob_multiname', {'0x1': 'a (x.h:9)'}, {'0x1': 'a (x.h:1), b (y.cpp:2)'})
    assert regressions('glob_inside_var', {'0x2': 'g_a/g_b is +0x4 inside V'}, {'0x2': 'g_a is +0x4 inside V'})
    assert debt_names({'glob_inside_var': {'0x2': 'g_a/g_b is +0x4 inside V (0x1, 0x8 B)'},
                       'glob_decl_overlap': {'0x3': 'g_c (48 B, m.cpp:1) runs 0x1c into X at 0x4'}}) == {'g_a', 'g_b', 'g_c'}
    # terminator model: a ret-ending body passes, a body cut mid-instruction fails
    TVA, TRO = TX.TVA, TX.TRO
    pe = bytearray(TRO + 0x40)
    pe[TRO:TRO + 8] = b'\x55\x8b\xec\x33\xc0\x5d\xc3\x90'     # push ebp; mov ebp,esp; xor; pop; ret; nop
    assert TX.classify(bytes(pe), TVA, 8) == 'ret'
    assert TX.classify(bytes(pe), TVA, 4) is None, 'a split (extent ends mid-body) must be caught'
    # two-level switch tail (KeywordActor 0x0047d100 shape): ret, `8d 49 00` filler, a dword jump
    # table into the function, then a byte index table. The filler+ret must NOT be eaten as a 3rd entry.
    body = b'\x55\x8b\xec\x5d\xc3' + b'\x8d\x49\x00'
    tbl = (TVA + 1).to_bytes(4, 'little') + (TVA + 2).to_bytes(4, 'little')
    sw = body + tbl + bytes([0, 1, 1, 0, 1])
    pe2 = bytearray(TRO + 0x40)
    pe2[TRO:TRO + len(sw)] = sw
    assert TX.classify(bytes(pe2), TVA, len(sw)) == 'ret', 'switch byte index table must be stripped'
    pe2[TRO + len(sw) - 1] = 7                  # an index past the table is not an index table
    assert TX.classify(bytes(pe2), TVA, len(sw)) is None, 'a byte >= table size must not be stripped'
    # a call to CRT exit() ends a function (0x004f2740 shape: push 1; call 0x0051b1a2)
    a = 0x004f2988 - 2
    pe3 = bytearray(TRO + 0x10)
    rel = (0x0051B1A2 - (a + 7)).to_bytes(4, 'little', signed=True)
    pe3[TRO:TRO + 7] = b'\x6a\x01\xe8' + rel
    assert TX.classify(bytes(pe3[:TRO]) + b'\0' * (a - TVA) + bytes(pe3[TRO:TRO + 7]), a, 7) == 'call exit'
    # overlap detector (its own inline asserts run on import as well)
    import audit_pc_extents as PX
    assert len(PX.find_overlaps([(0x10, 0x20, 'A', {}), (0x20, 8, 'B', {})])) == 1
    print('selftest: PASS (global split/merge/inside, terminator, overlap controls)')
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--list', nargs='?', const='all', metavar='CHECK')
    ap.add_argument('--write-baseline', action='store_true')
    ap.add_argument('--accept', action='append', default=[], metavar='CHECK:ID',
                    help='with --write-baseline: admit this NEW glob_* finding (needs --approved-by and --why)')
    ap.add_argument('--approved-by', default='')
    ap.add_argument('--why', default='')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    selftest_quiet = io.StringIO()
    with contextlib.redirect_stdout(selftest_quiet):
        selftest()                        # controls first, every run: a blind detector passes everything
    res = measure()
    base = json.load(open(BASE)) if os.path.exists(BASE) else {}
    add_split_use(res, base)

    def w(s):
        sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))

    new_total = 0
    newmap = {}
    others = held_by_others()
    w('BOUNDARIES: ' + '  '.join('%s %d' % (k, len(res[k])) for k in CHECKS))
    for k in CHECKS:
        old = base.get(k, {})
        new = regressions(k, res[k], old) if k in base else []
        if k in FILE_CHECKS:
            # a NEW finding in a file another PERSON holds under an active claim is theirs: reported, not counted
            # here, and never baselined -- their own session end (same tool) fails on it until they fix it
            theirs = [(i, v) for i, v in new if finding_path(k, i) in others]
            for i, v in theirs:
                w('  THEIRS %-15s %s  %s  (held by %s: fails THEIR session end, not this one)' % (
                    k, i, v, others[finding_path(k, i)]))
            new = [(i, v) for i, v in new if finding_path(k, i) not in others]
        if k not in base:
            w('  (check %s not in the baseline yet: %d finding(s) -- bootstrapped by the next --write-baseline)'
              % (k, len(res[k])))
        newmap[k] = new
        gone = sorted(set(old) - set(res[k]))
        new_total += len(new)
        for i, v in new:
            w('  NEW  %-17s %s  %s' % (k, i, v))
            if k == 'glob_cpp_extern':
                w('       fix: ' + header_hint(i, v))
        if gone:
            w('  fixed %-16s %d (lowered automatically at session end)' % (k, len(gone)))
        if a.list in ('all', k):
            for i in sorted(res[k]):
                w('  %-17s %s  %s' % (k, i, res[k][i]))
    if a.write_baseline:
        accepted = {}
        for spec in a.accept:
            k, _, i = spec.partition(':')
            accepted.setdefault(k, set()).add(i)
        if a.accept and not (a.approved_by and a.why):
            w('REFUSED: --accept needs --approved-by WHO and --why TEXT (user approval, journaled)')
            return 1
        out, held = {}, []
        for k in CHECKS:
            if k in GUARDED and k in base:
                # guarded: (baseline ∩ current) + explicitly accepted. Nothing else ever enters -- not a regression,
                # not another person's in-flight finding.
                ok_new = accepted.get(k, set())
                regressed = {i for i, _ in regressions(k, res[k], base[k])}
                cur = {}
                for i, v in res[k].items():
                    if i in ok_new:
                        cur[i] = v
                    elif i in base[k]:
                        cur[i] = base[k][i] if i in regressed else v   # keep the approved value if it grew
                        if i in regressed:
                            held.append('%s:%s' % (k, i))
                    else:
                        held.append('%s:%s' % (k, i))
                out[k] = cur
            else:
                out[k] = res[k]                      # fn_* checks, and a glob_* check being introduced
        os.makedirs(os.path.dirname(BASE), exist_ok=True)
        with open(BASE, 'w', encoding='utf-8', newline='\n') as f:
            json.dump(out, f, indent=1, sort_keys=True)
            f.write('\n')
        w('baseline written: ' + os.path.relpath(BASE, REPO))
        for h in held:
            w('  NOT admitted (glob_* baselines only go down without --accept + --approved-by): ' + h)
        try:
            import journal
            intro = [k for k in CHECKS if k not in base]
            journal.add('ratchet', 'boundaries baseline written: ' +
                        ' · '.join('%s %d' % (k, len(out[k])) for k in CHECKS) +
                        (' | introduced: %s' % ', '.join(intro) if intro else '') +
                        (' | ACCEPTED by %s (%s): %s' % (a.approved_by, a.why, ', '.join(a.accept)) if a.accept else ''))
        except Exception:
            pass
        return 1 if held else 0
    if new_total:
        w('BOUNDARIES FAIL: %d new finding(s) -- a row extent or a global identity regressed. Fix it. Admitting a '
          'glob_* finding needs the USER: --write-baseline --accept CHECK:ID --approved-by WHO --why TEXT.' % new_total)
        return 1
    w('BOUNDARIES PASS (no new split/merge/overlap findings)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
