#!/usr/bin/env python3
"""task.py - the MINIMAL agent interface: one task card in, one validated result out (built 2026-12-05).

WHY (user 05.12.2026): collaborators send agent swarms; each agent loaded ~40 KB of rules and docs, explored
freely, filled its context and "did weird stuff" (self-accepted baselines, stand-ins, edits outside its job).
Here the TOOLS do the research and the checking, the agent only writes code, and nothing lands unless submit's
validators accept it. Works for any harness (Claude, Codex, ...): enforcement is in submit, not in hooks.

  python tools/task.py next   --role match|raw|discover|sibling|verify --agent A [--tu src/x/X.cpp | "X.cpp"]
  python tools/task.py check  <id> [--label 0xPC=?Mangled@@...]              one line per row: PASS / divergence
  python tools/task.py check  <id> result.json                                discover/sibling/verify: submit's rules, dry
  python tools/task.py more   <id> asm|ps2|inline [0xPC]|header <Class>|owner <0xADDR>|callers <0xPC>|doc <topic>|ghidra <0xPC>
  python tools/task.py submit <id> <result.json>                             validate + record + release
  python tools/task.py abandon <id>                                          give the task back (no record)
  python tools/task.py owner  <0xADDR>                                       how to spell a global (no task needed)
  python tools/task.py list                                                  this machine's leases

result.json: {"task": id, "rows": {"0x00425460": {"status": "done|floor|blocked|untried", "label": "?Mangled@@..",
              "why": "floor/blocked reason"}}, "evidence": ["ps2 0x320cc0 ..."], "note": "<= 3 lines"}

WHAT SUBMIT ENFORCES: only the task's write-set changed (hashes snapshotted at lease); raw ratchet; boundary
ratchet; done rows re-proven byte-identical HERE (match: vs the OG, then golden blessed; raw: rematch_rows
--promote vs the existing golden); verify_tu on the TU; then ledger, match verdicts, journal and claim release.
Agents never write the ledger, goldens, baselines or the journal themselves. Over-budget tasks become floors.

EVIDENCE ROLES (discover / sibling / verify) live in tools/task_roles.py: same lease/card/submit contract, the
result is evidence (sibling candidates, verdicts, a discovery packet), checked against objective signals computed
from both binaries (order sandwich, shared strings, callees/globals through known pairs).

Limits (env): LR2_TASK_CAP leases per person (default 4) · LR2_TASK_BUDGET checks per task (default 12) ·
LR2_TASK_TTL lease minutes (default 120).
"""
import argparse
import datetime
import hashlib
import json
import os
import re
import sqlite3
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
TASKS = os.path.join(ROOT, 'scratch', 'tasks')
CAP = int(os.environ.get('LR2_TASK_CAP', '4'))
BUDGET = int(os.environ.get('LR2_TASK_BUDGET', '12'))
TTL = int(os.environ.get('LR2_TASK_TTL', '120'))
MAX_ROWS = 8                      # Tier-1 batch ceiling (AGENTS.md)
MAX_ROW_SIZE = 0x180              # bigger rows are single-row tasks with the listing behind `more asm`
CARD_ASM_LINES = 160
MORE_LINES = 120
BACKEND = 'sp5'
WATCH = ('src', 'include', 'tools', '.claude', 'docs/ai')
WATCH_SKIP = re.compile(r'(^|/)(goldens|__pycache__|\.venv|reccmp-master)(/|$)|journal\.jsonl$|STATE\.md$|\.pyc$')
NEVER = [
    'never edit a file outside WRITE-SET (submit rejects the whole task)',
    'never write the ledger, goldens, baselines or journal (lr2 ledger-set/match-record, --bless, --write-baseline,'
    ' journal.py): submit does that after proving the result',
    'no asm, no raw: no __asm, no hard-coded addresses, no (char*)this+N, no hand vptr stores, no pad blobs for'
    ' members you touch -- model the member in the class header',
    'never declare a global yourself: `task.py owner 0xADDR` gives its spelling; a missing one goes in the owning'
    ' header with its `// 0x00XXXXXX`',
    'statement shape comes from the PS2 twin; no construct written only to coax the compiler',
]


# ---------------------------------------------------------------- small helpers
def con():
    return sqlite3.connect(f'file:{DB}?mode=ro', uri=True)


def py(*args, quiet=True):
    r = subprocess.run([sys.executable, *args], cwd=ROOT, capture_output=True, text=True, encoding='utf-8',
                       errors='replace')
    return r.returncode, (r.stdout + r.stderr).strip()


def now():
    return datetime.datetime.now().replace(microsecond=0)


def say(s=''):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def tdir(tid):
    return os.path.join(TASKS, tid)


def load(tid):
    p = os.path.join(tdir(tid), 'lease.json')
    if not os.path.exists(p):
        raise SystemExit('no such task on this machine: %s (task.py list)' % tid)
    return json.load(open(p, encoding='utf-8'))


def save(t):
    os.makedirs(tdir(t['id']), exist_ok=True)
    json.dump(t, open(os.path.join(tdir(t['id']), 'lease.json'), 'w', encoding='utf-8'), indent=1)


def capped(lines, n, what):
    if len(lines) <= n:
        return lines
    return lines[:n] + ['... %d more line(s) cut -- `task.py more <id> %s` for the rest' % (len(lines) - n, what)]


def snapshot():
    out = {}
    for top in WATCH:
        base = os.path.join(ROOT, top)
        if os.path.isfile(base):
            out[top] = hashlib.sha1(open(base, 'rb').read()).hexdigest()
            continue
        for dp, dn, fn in os.walk(base):
            for f in fn:
                p = os.path.join(dp, f)
                rel = os.path.relpath(p, ROOT).replace('\\', '/')
                if WATCH_SKIP.search(rel):
                    continue
                try:
                    out[rel] = hashlib.sha1(open(p, 'rb').read()).hexdigest()
                except OSError:
                    pass
    for f in ('AGENTS.md',):
        p = os.path.join(ROOT, f)
        if os.path.exists(p):
            out[f] = hashlib.sha1(open(p, 'rb').read()).hexdigest()
    return out


# ---------------------------------------------------------------- knowledge the card carries
def og_listing(pc, size):
    import match_function_2 as M
    return [t for _, _, t in M.extract_va_range(M.og_disasm_cached(), pc, size)]


def ps2_listing(ps2, size):
    """MIPS listing with jal targets and lui-formed data addresses resolved against LR2.MAP."""
    import bisect
    import capstone
    from capstone import mips as MI
    import derive_var_extents as D
    _, ps2b = D.binaries()
    c = con()
    syms = c.execute("SELECT addr, size, name FROM ps2_symbol WHERE size > 0 ORDER BY addr").fetchall()
    c.close()
    starts = [s[0] for s in syms]

    def name(a):
        k = bisect.bisect_right(starts, a) - 1
        if k >= 0 and syms[k][0] <= a < syms[k][0] + syms[k][1]:
            off = a - syms[k][0]
            return syms[k][2] + ('+0x%x' % off if off else '')
        return None

    hi, out = {}, []
    for i in ps2b.disasm(ps2, size):
        note = ''
        try:
            ops = i.operands
            if i.mnemonic == 'lui':
                hi[i.reg_name(ops[0].reg)] = (ops[1].imm & 0xffff) << 16
            elif (capstone.CS_GRP_CALL in i.groups or i.mnemonic == 'j') and ops and ops[0].type == MI.MIPS_OP_IMM:
                note = name(ops[0].imm) or ''
            else:
                for o in ops:
                    base = disp = None
                    if o.type == MI.MIPS_OP_MEM:
                        base, disp = i.reg_name(o.mem.base), o.mem.disp
                    elif i.mnemonic in ('addiu', 'ori') and o.type == MI.MIPS_OP_IMM and len(ops) == 3:
                        base, disp = i.reg_name(ops[1].reg), o.imm
                    if base == 'gp':
                        note = name(D.PS2_GP + D.sext16(disp)) or ''
                    elif base in hi:
                        note = name(hi[base] + D.sext16(disp)) or ''
        except (capstone.CsError, IndexError):
            pass
        out.append('%08x  %-8s %s%s' % (i.address, i.mnemonic, i.op_str, ('    ; ' + note) if note else ''))
    return out


_CLAIMS = None


def owner(addr):
    """How the dev source spells a global address: a declaration, a member of a variable, or nothing yet."""
    global _CLAIMS
    import audit_boundaries as AB
    if _CLAIMS is None:
        _CLAIMS = (AB.scan_global_claims(AB.tree_files()), AB.sibling_variables())
    claims, variables = _CLAIMS
    for va, ext, vn in variables:          # a member FIRST: an own declaration here is split-variable debt
        if va < addr < va + ext:
            decl = claims.get(va)
            var = sorted(decl)[0] if decl else vn.split(' [')[0]
            debt = (' (the separate declaration %s is split-variable DEBT -- do not use it in new code)'
                    % ', '.join(sorted(claims[addr]))) if addr in claims else ''
            mem = member_at(decl[var][0] if decl else None, addr - va)
            return 'MEMBER of %s at +0x%x -> spell it %s.%s%s' % (
                var + ('' if decl else ' (not declared yet)'), addr - va, var,
                mem or '<member> (model it in the class at +0x%x)' % (addr - va), debt)
    if addr in claims:
        s = ', '.join('%s (%s)' % (n, v[0]) for n, v in sorted(claims[addr].items()))
        ps2 = next((vn.split(' [')[0] for va, _, vn in variables if va == addr), None)
        if ps2 and ps2.split('::')[-1] not in claims[addr]:
            s += '  [LR2.MAP name: %s -- the declared name is not the attested one]' % ps2
        return s
    kind = literal_kind(addr)
    if kind:
        return kind
    # Inside a declared object below it (16.12.2026): an array of records or a struct by value has no
    # parsed size, so name the nearest declaration below and let the card's reader check the extent.
    note = _tree_mention(addr)
    if note:
        return 'NOT A DECLARED GLOBAL -- the tree documents this address: %s' % note
    sizes = {}
    AB.scan_global_claims(AB.tree_files(), sizes)
    below = [va for va in claims if va < addr <= va + 0x1000
             and not any(z is not None and addr >= va + z for z in sizes.get(va, {}).values())]
    if below:
        va = max(below)
        name = sorted(claims[va])[0]
        return ('INSIDE %s? the nearest declaration below is %s (%s) at -0x%x: if that object spans this address, '
                'spell it as its element/member (%s[i].field / %s.member), never as a new global'
                % (name, name, claims[va][name][0], addr - va, name, name))
    return 'UNDECLARED -- declare it in the owning header (LR2.MAP compiland of its PS2 twin) with `// 0x%08x`' % addr


def _tree_mention(addr):
    """The first src/include comment that names this address (e.g. a function-local static's PC slot)."""
    import audit_boundaries as AB
    pat = re.compile(r'0x0*%x\b' % addr, re.I)
    for rel, text in AB.tree_files():
        for i, line in enumerate(text.split('\n'), 1):
            if '//' in line and pat.search(line.split('//', 1)[1]):
                return '%s:%d: %s' % (rel, i, line.strip()[:200])
    return None


_PE_RD = None


def _pe_read(va, n):
    """Raw bytes of the OG exe at a VA ('' outside the image)."""
    global _PE_RD
    if _PE_RD is None:
        import struct
        with open(os.path.join(ROOT, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe'), 'rb') as f:
            pe = f.read()
        e = struct.unpack_from('<I', pe, 0x3C)[0]
        nsec, opt = struct.unpack_from('<H', pe, e + 6)[0], struct.unpack_from('<H', pe, e + 20)[0]
        base = struct.unpack_from('<I', pe, e + 52)[0]
        secs = [struct.unpack_from('<4I', pe, e + 24 + opt + i * 40 + 8) for i in range(nsec)]

        def rd(v, k):
            for vs, sva, rs, ro in secs:
                if base + sva <= v < base + sva + min(vs, rs):
                    return pe[ro + v - base - sva:ro + v - base - sva + k]
            return b''
        _PE_RD = rd
    return _PE_RD(va, n)


def literal_kind(addr):
    """An address that is NOT a global to declare (16.12.2026: agents blocked rows on 'UNDECLARED' string
    literals and vtables). String -> write the literal inline; vtable -> compiler-generated by the class."""
    c = con()
    vt = c.execute("SELECT ps2_name FROM sibling WHERE pc = ? AND kind = 'vtable' AND confidence = 'confirmed'",
                   (addr,)).fetchone()
    if vt:
        cls = vt[0].split('::')[0]
        return ('VTABLE of %s -- compiler-generated, NEVER declare or store it: model %s as a real class with its '
                'virtuals (include/), and a ctor of it emits this table and the vptr stores' % (cls, cls))
    if _pe_read(addr, 4) == b'\xdb\x0f\x49\x40':
        return ('PI -- write `PI` (include/Maths.h): a const float with internal linkage, so every TU gets its own '
                '.rdata copy, exactly like the OG\'s per-compiland pi slots; never declare this address')
    g = c.execute("SELECT type FROM pc_global WHERE addr = ?", (addr,)).fetchone()
    if g and g[0] == 'string':
        raw = _pe_read(addr, 512).split(b'\0')[0]
        txt = raw.decode('latin-1').encode('unicode_escape').decode('ascii').replace('"', '\\"')
        return ('STRING LITERAL "%s" -- write it inline in the source exactly like this, never declare it '
                '(the reloc check compares the bytes)' % txt)
    return None


def member_at(where, off):
    """where = 'path:line' of the variable's declaration -> the member its class models at +off, if any."""
    if not where:
        return None
    path, _, ln = where.rpartition(':')
    try:
        line = open(os.path.join(ROOT, path), encoding='utf-8', errors='replace').read().split('\n')[int(ln) - 1]
    except (OSError, ValueError, IndexError):
        return None
    m = re.match(r'^\s*(?:extern\s+|static\s+)?(?:(?:const|volatile|struct|class)\s+)*([A-Za-z_]\w*)', line)
    _, block = header_block(m.group(1)) if m else (None, [])
    pat = re.compile(r'([A-Za-z_]\w*)\s*(?:\[[^\]]*\])*\s*;\s*//\s*\+0x0*%x\b' % off, re.I)
    for l in block:
        mm = pat.search(l)
        if mm:
            return mm.group(1)
    return None


ADDR_TOK = re.compile(r'\b0*([4-7][0-9A-Fa-f]{5})h?\b')


def pc_globals(listing):
    out = []
    for a in sorted({int(m, 16) for l in listing if not l.lstrip().startswith(('call', 'j'))
                     for m in ADDR_TOK.findall(l) if 0x0052f000 <= int(m, 16) < 0x00704000}):
        out.append('0x%08x  %s' % (a, owner(a)))
    return out


def pc_calls(listing):
    """Direct call/jmp targets outside the function -> ledger name, state and where it is written."""
    tg = sorted({int(m, 16) for l in listing if l.lstrip().startswith(('call', 'jmp'))
                 for m in ADDR_TOK.findall(l) if int(m, 16) < 0x0052f000})
    c = con()
    out = []
    for a in tg:
        r = c.execute("SELECT state, ps2_name, src FROM fn WHERE pc = ?", (a,)).fetchone()
        out.append('0x%08x  %s' % (a, ('%s [%s]%s' % (r[1] or '(unnamed)', r[0], (' in ' + r[2]) if r[2] else ''))
                                   if r else '(no ledger row)'))
    c.close()
    return out


def class_of(ps2_name):
    m = re.match(r'^([A-Za-z_]\w*)::', ps2_name or '')
    return m.group(1) if m else None


def header_block(cls):
    if not cls:
        return None, []
    pat = re.compile(r'^\s*(struct|class)\s+%s\b[^;]*$' % re.escape(cls))
    for dp, _, fn in os.walk(os.path.join(ROOT, 'include')):
        for f in sorted(fn):
            if not f.endswith('.h'):
                continue
            p = os.path.join(dp, f)
            lines = open(p, encoding='utf-8', errors='replace').read().split('\n')
            for i, l in enumerate(lines):
                if pat.match(l):
                    j = i
                    while j < len(lines) and not lines[j].startswith('};'):
                        j += 1
                    rel = os.path.relpath(p, ROOT).replace('\\', '/')
                    return rel, ['%s:%d' % (rel, i + 1)] + lines[i:j + 1]
    return None, []


def doc_section(topic):
    """The ONE section of the routed docs whose heading matches topic (never a whole doc)."""
    best = None
    for f in sorted(os.listdir(os.path.join(ROOT, 'docs', 'ai'))):
        if not f.endswith('.md'):
            continue
        lines = open(os.path.join(ROOT, 'docs', 'ai', f), encoding='utf-8', errors='replace').read().split('\n')
        for i, l in enumerate(lines):
            if l.startswith('#') and topic.lower() in l.lower():
                lvl = len(l) - len(l.lstrip('#'))
                j = i + 1
                while j < len(lines) and not (lines[j].startswith('#') and len(lines[j]) - len(lines[j].lstrip('#')) <= lvl):
                    j += 1
                best = ['docs/ai/%s:%d' % (f, i + 1)] + lines[i:j]
                break
        if best:
            break
    return best or ['no docs/ai heading matches %r' % topic]


# ---------------------------------------------------------------- picking work
def tu_src_for(c, owner_cpp):
    r = c.execute("SELECT src, count(*) n FROM fn WHERE owner = ? AND src LIKE 'src/%' GROUP BY src ORDER BY n DESC",
                  (owner_cpp,)).fetchone()
    return r[0] if r else None


def candidates(role, tu=None):
    """[(tu_src, [row dicts])] in priority order, unclaimed rows only."""
    c = con()
    # latest verdict per row -- the same query STATE.md's raw-cleanup queue uses (SQLite bare-column MAX)
    done_verdicts = {r[0]: r[1] for r in c.execute("SELECT pc, verdict, MAX(ts) FROM match GROUP BY pc")}
    groups = {}
    if role == 'match':
        rows = c.execute(
            "SELECT f.pc, f.size, f.ps2, coalesce(p.name, f.ps2_name), f.owner, f.src, p.size FROM fn f "
            "LEFT JOIN ps2_symbol p ON p.addr = f.ps2 AND p.kind = 'func' "
            "WHERE f.state = 'IDENTIFIED' AND f.ps2 IS NOT NULL AND (f.golden IS NULL OR f.golden = '') "
            "AND f.size > 0 ORDER BY f.size").fetchall()
        deferred = {}
        for pc, size, ps2, name, own, src, ps2size in rows:
            v = done_verdicts.get(pc)
            if v not in (None, '', 'REQUEUE', 'UNTRIED'):   # measured/blocked before: not fresh work
                continue                        # (lead re-opens a wrongly blocked row: match-record --verdict REQUEUE)
            if ps2size is not None and ps2size <= 8 and size > 0x10:
                continue                        # PS2 twin is a stub (jr ra): no statement shape -> not a swarm card
            s = src if (src or '').startswith('src/') else tu_src_for(c, own)
            if not s or not os.path.exists(os.path.join(ROOT, s)):
                continue                        # needs a new TU: discoverer work, not a minimal task
            # an UNTRIED row (an agent passed on it) goes to the back: offered only when no fresh row is left,
            # so the agent that just passed does not get it straight back
            (deferred if v == 'UNTRIED' else groups).setdefault(s, []).append(
                {'pc': pc, 'size': size, 'ps2': ps2, 'name': name or ''})
        if not groups:
            groups = deferred
    elif role == 'raw':
        rows = c.execute(
            "SELECT f.pc, f.size, f.ps2, coalesce(p.name, f.ps2_name), f.src FROM fn f "
            "LEFT JOIN ps2_symbol p ON p.addr = f.ps2 AND p.kind = 'func' "
            "WHERE f.state = 'IDENTIFIED' AND f.golden != '' AND f.src LIKE 'src/%'").fetchall()
        for pc, size, ps2, name, s in rows:
            if done_verdicts.get(pc) == 'FLOOR-RAW':
                groups.setdefault(s, []).append({'pc': pc, 'size': size, 'ps2': ps2, 'name': name or ''})
    c.close()
    out = []
    for s, rs in groups.items():
        if tu and s != tu:
            continue
        rs.sort(key=lambda r: r['size'])
        big = [r for r in rs if r['size'] > MAX_ROW_SIZE]
        small = [r for r in rs if r['size'] <= MAX_ROW_SIZE][:MAX_ROWS]
        out.append((s, small or big[:1]))
    out.sort(key=lambda g: (sum(r['size'] for r in g[1]) / len(g[1]), g[0]))
    return out


def my_leases():
    """This person's OPEN task leases. A submitted/abandoned task (closed.json written) keeps its file claims until
    its edits reach the mirror -- that still blocks other edits to those files -- but it is no longer open work, so
    it does not count toward LR2_TASK_CAP (otherwise every agent stalls after one card until the next publish)."""
    import coord
    me = coord.whoami()
    out = []
    for r in coord.list_claims():
        purpose = str(r.get('purpose', ''))
        if r['person'] != me or not purpose.startswith('task:'):
            continue
        if os.path.exists(os.path.join(TASKS, purpose[5:], 'closed.json')):
            continue
        out.append(r)
    return out


# ---------------------------------------------------------------- commands
def cmd_next(a):
    import coord
    if coord.shared('x'):
        held = my_leases()
        tasks = {r['purpose'] for r in held}   # one task claims several files (.cpp + hdr:): count tasks
        if len(tasks) >= CAP:
            say('CAP: %d open task(s) already held by %s (LR2_TASK_CAP=%d) -- finish or abandon one first:' % (
                len(tasks), coord.whoami(), CAP))
            for r in held:
                say('  %s  %s' % (r['target'], r['purpose']))
            return 3
    if a.role in EVIDENCE_ROLES:
        return next_evidence(a)
    for tu, rows in candidates(a.role, a.tu):
        tid = '%s-%s-%s-%s' % (a.role, os.path.splitext(os.path.basename(tu))[0], now().strftime('%m%d%H%M%S'),
                               re.sub(r'\W', '', a.agent))
        rc, msg = py(os.path.join(HERE, 'lr2.py'), 'claim', tu, '--agent', a.agent, '--ttl', str(TTL),
                     '--purpose', 'task:%s' % tid)
        if rc != 0:
            continue                             # BUSY: someone else's TU
        write = [tu]
        # 17.12.2026: the header of EVERY row's class, not just rows[0]'s. A task mixing classes (cRenderTerrain
        # in the .cpp + three cTerrain2/cRenderObject rows) used to get no header at all, so every row needing
        # a member was unworkable. The card still shows the first class that has a header.
        hblock, hdrs = [], []
        for r in rows:
            h, hb = header_block(class_of(r['name']))
            if h and h not in hdrs:
                hdrs.append(h)
                hblock = hblock or hb
        for hdr in hdrs:
            rc, _ = py(os.path.join(HERE, 'lr2.py'), 'claim', 'hdr:' + os.path.basename(hdr), '--agent', a.agent,
                       '--ttl', str(TTL), '--purpose', 'task:%s' % tid)
            if rc == 0:
                write.append(hdr)
        t = {'id': tid, 'role': a.role, 'agent': a.agent, 'tu': tu, 'rows': rows, 'write': write,
             'claims': [tu] + ['hdr:' + os.path.basename(h) for h in write[1:]],
             'leased': now().isoformat(), 'checks': 0, 'more': [], 'snapshot': snapshot(),
             'verify_fail_before': verify_failures(tu)[0]}   # pre-existing verify_tu failures are not the task's
        save(t)
        card = render_card(t, hblock)
        open(os.path.join(tdir(tid), 'card.md'), 'w', encoding='utf-8').write('\n'.join(card) + '\n')
        say('\n'.join(card))
        return 0
    say('NO TASK: nothing unclaimed for role %s%s' % (a.role, (' in ' + a.tu) if a.tu else ''))
    return 1


def render_card(t, hblock):
    L = ['# TASK %s' % t['id'],
         'role %s · TU `%s` · %d row(s) · budget %d checks · lease %d min' % (
             t['role'], t['tu'], len(t['rows']), BUDGET, TTL),
         '', '## WRITE-SET (nothing else may change)'] + ['- `%s`' % w for w in t['write']]
    if len(t['write']) == 1:
        L.append('- (class header busy or not found: model members only if you can without it -> else status blocked)')
    L += ['', '## NEVER'] + ['- ' + n for n in NEVER]
    if t['role'] == 'match':
        L += ['', '## JOB', 'Write each row below in the TU as the 2001 dev wrote it (PS2 twin = statement shape) until '
              '`task.py check %s` says PASS. Backend %s. Rows that will not match after honest attempts: status floor '
              'with the first divergence as why.' % (t['id'], BACKEND)]
    else:
        L += ['', '## JOB', 'Each row below is byte-proven but still uses a raw construct (FLOOR-RAW). Replace the raw '
              'construct with what the dev wrote (real member / global / class) WITHOUT changing the bytes: '
              '`task.py check %s` re-proves against the stored golden and reports remaining raw lines.' % t['id']]
    L += ['', '## ROWS']
    asm_budget = CARD_ASM_LINES
    for r in t['rows']:
        L.append('### 0x%08x  size 0x%x  PS2 0x%08x  %s' % (r['pc'], r['size'], r['ps2'] or 0, r['name']))
        if t['role'] == 'match':
            og = og_listing(r['pc'], r['size'])
            if len(og) <= asm_budget:
                L += ['OG (PC, dumpbin):', '```'] + og + ['```']
                asm_budget -= len(og)
            else:
                L.append('OG listing: %d lines -> `task.py more %s asm`' % (len(og), t['id']))
            if r['ps2']:
                p2 = ps2_listing(r['ps2'], ps2_size(r['ps2']))
                if len(p2) <= asm_budget:
                    L += ['PS2 twin (MIPS, names resolved; decompile with `more ... ghidra`):', '```'] + p2 + ['```']
                    asm_budget -= len(p2)
                else:
                    L.append('PS2 listing: %d lines -> `task.py more %s ps2`' % (len(p2), t['id']))
            g = pc_globals(og)
            if g:
                L += ['Globals it touches (spell them like this):'] + ['- ' + x for x in g]
            k = [x for x in pc_calls(og) if int(x.split()[0], 16) not in range(r['pc'], r['pc'] + r['size'])]
            if k:
                L += ['Calls:'] + ['- ' + x for x in k]
    if hblock:
        L += ['', '## CLASS (from include/)', '```'] + capped(hblock, 70, 'header ' + (class_of(t['rows'][0]['name']) or '')) + ['```']
    L += ['', '## OUTPUT', 'Write result.json, then `python tools/task.py submit %s result.json`:' % t['id'],
          '```json', json.dumps({'task': t['id'], 'rows': {('0x%08x' % r['pc']): {
              'status': 'done|floor|blocked|untried', 'label': '(optional obj label)', 'why': '(floor/blocked only)'}
              for r in t['rows'][:2]}, 'evidence': ['ps2 0x... <twin>'], 'note': '<= 3 lines'}, indent=1), '```',
          'More context only if you need it: `task.py more %s asm|ps2|inline|header <C>|owner <0x..>|callers <0x..>|'
          'doc <topic>|ghidra <0x..>` (logged).' % t['id']]
    return L


def ps2_size(ps2):
    c = con()
    r = c.execute("SELECT size FROM ps2_symbol WHERE addr = ? AND kind = 'func'", (ps2,)).fetchone()
    c.close()
    return r[0] if r else 0x40


def obj_labels(src):
    import match_function_2 as M
    obj = M.compile_obj(os.path.join(ROOT, src), BACKEND, '/nologo /c /O2 /Gd /Gy- /GF- /Zl', [])
    lines = M.disasm(obj, BACKEND)
    return sorted({M.LABEL.match(l).group(1) for l in lines if M.LABEL.match(l)
                   and not M.LABEL.match(l).group(1).startswith('$')})


def label_candidates(name, labels):
    op = re.match(r'^([A-Za-z_]\w*)::operator ?([^\s\w(]+|\(\))\s*\(', name or '')
    if op:                                  # `C::operator *=(...)` is mangled ??XC@@ (22.12.2026: read as "no function")
        from variant_search import OPERATORS
        code = next((k for k, v in OPERATORS.items() if v == op.group(2)), None)
        return [l for l in labels if code and l.startswith('??%s%s@@' % (code, op.group(1)))]
    m = re.match(r'^(?:([A-Za-z_]\w*)::)?(~?[A-Za-z_]\w*)\s*\(', name or '')
    if not m:
        return []
    cls, meth = m.group(1), m.group(2)
    if cls and meth == cls:
        pre = ['??0%s@@' % cls]
    elif cls and meth == '~' + cls:
        pre = ['??1%s@@' % cls]
    elif cls:
        pre = ['?%s@%s@@' % (meth, cls)]
    else:
        pre = ['?%s@@' % meth, '_%s' % meth]
    return [l for l in labels if any(l.startswith(p) for p in pre)]


def og_lst_args(pc):
    # A linear-sweep DESYNC at this address (match_function_2 warns "OG SLICE DESYNC") is fixed by an aligned
    # listing from tools/og_reslice.py in scratch/og_lst/<pc>.lst -- fetch_repos.py already re-blesses through
    # it. Without this the check/submit compared against a slice missing its first instruction (17.12.2026,
    # cControllerConfig::HighlightOption 0x00416700: byte-identical, reported as a FAIL).
    lst = os.path.join(ROOT, 'scratch', 'og_lst', '%08x.lst' % pc)
    return ['--og-lst', lst] if os.path.exists(lst) else []


def match_row(src, label, r):
    rc, out = py(os.path.join(HERE, 'match_function_2.py'), '--src', src, '--func', label, '--og-va',
                 '0x%x' % r['pc'], '--og-size', '0x%x' % r['size'], '--backend', BACKEND, '--json',
                 *og_lst_args(r['pc']))
    try:
        j = json.loads(out[out.index('{'):])
    except ValueError:
        return {'pass': False, 'err': out.splitlines()[-1][:160] if out else 'no output'}
    return j


def check_rows(t, overrides):
    out = {}
    if t['role'] == 'raw':
        rc, txt = py(os.path.join(HERE, 'rematch_rows.py'), *['0x%x' % r['pc'] for r in t['rows']])
        for r in t['rows']:
            line = next((l for l in txt.splitlines() if ('%08x' % r['pc']) in l.lower()), 'no output for this row')
            # proven = matcher PASS AND the body is raw-free. Testing for the absence of "RAW" (the old form)
            # rejected every row, since rematch_rows always prints `raw-free=True|False` (fixed 17.12.2026).
            out[r['pc']] = ((' PASS ' in line and 'raw-free=True' in line), line.strip()[:200])
        return out
    try:
        labels = obj_labels(t['tu'])
    except SystemExit as e:
        return {r['pc']: (False, 'COMPILE FAILED: %s' % str(e)[:300]) for r in t['rows']}
    for r in t['rows']:
        cands = [overrides[r['pc']]] if r['pc'] in overrides else label_candidates(r['name'], labels)
        if not cands:
            out[r['pc']] = (False, 'no function for %s in the obj yet (or pass --label 0x%x=<obj label>)' % (r['name'], r['pc']))
            continue
        best = None
        for lab in cands:
            j = match_row(t['tu'], lab, r)
            if j.get('pass'):
                best = (lab, j)
                break
            if best is None or j.get('skeleton_similarity', 0) > best[1].get('skeleton_similarity', 0):
                best = (lab, j)
        lab, j = best
        r['label'] = lab
        if j.get('pass'):
            out[r['pc']] = (True, 'PASS %s' % lab)
        elif 'err' in j:
            out[r['pc']] = (False, 'ERROR %s' % j['err'])
        else:
            fd = j.get('first_divergence') or {}
            out[r['pc']] = (False, 'FAIL %s skel %.1f%% cf %.1f%% | first: OG `%s` ours `%s` (%s)' % (
                lab, j.get('skeleton_similarity', 0), j.get('controlflow_similarity', 0),
                (fd.get('og') or '')[:60], (fd.get('ours') or '')[:60], fd.get('type', '')))
    return out


EVIDENCE_ROLES = ('sibling', 'verify', 'discover')


def next_evidence(a):
    """discover / sibling / verify: the work is evidence, not code (tools/task_roles.py)."""
    import task_roles as R
    T = sys.modules[__name__]
    for target, data in R.candidates(a.role, a.agent, a.tu):
        tid = '%s-%s-%s-%s' % (a.role, re.sub(r'\W', '', os.path.splitext(os.path.basename(
            data.get('cpp') or data.get('tu') or 'batch'))[0]), now().strftime('%m%d%H%M%S'), re.sub(r'\W', '', a.agent))
        claims = []
        if a.role == 'verify':                   # claim each pair's PC side; drop the busy ones
            items = []
            for it in data['items']:
                rc, _ = py(os.path.join(HERE, 'lr2.py'), 'claim', '0x%08x' % it['pc'], '--agent', a.agent, '--ttl',
                           str(TTL), '--purpose', 'task:%s' % tid)
                if rc == 0:
                    items.append(it)
                    claims.append('0x%08x' % it['pc'])
            if not items:
                continue
            data['items'] = items
        else:
            tg = target if a.role == 'sibling' else 'cpp:%s#discover' % os.path.basename(data['tu'])
            rc, _ = py(os.path.join(HERE, 'lr2.py'), 'claim', tg, '--agent', a.agent, '--ttl', str(TTL),
                       '--purpose', 'task:%s' % tid)
            if rc != 0:
                continue
            claims.append(tg)
        t = dict(data, id=tid, role=a.role, agent=a.agent, claims=claims, leased=now().isoformat(), checks=0, more=[],
                 rows=[], write=[data['packet']] if a.role == 'discover' else [], snapshot=snapshot(),
                 tu=data.get('tu') or data.get('cpp') or '%d candidate(s)' % len(data.get('items', [])))
        card = R.card(t, T)                      # also stores computed evidence / span in t
        save(t)
        open(os.path.join(tdir(tid), 'card.md'), 'w', encoding='utf-8').write('\n'.join(card) + '\n')
        say('\n'.join(card))
        return 0
    say('NO TASK: nothing unclaimed for role %s%s' % (a.role, (' in ' + a.tu) if a.tu else ''))
    return 1


def load_result(path):
    try:
        return json.load(open(path, encoding='utf-8')), None
    except (OSError, ValueError, TypeError) as e:
        return None, 'result.json unreadable: %s' % e


def cmd_check(a):
    t = load(a.id)
    if t['role'] in EVIDENCE_ROLES:
        import task_roles as R
        t['checks'] += 1
        res, err = load_result(a.result)
        if err:
            say(err + ' (check <id> result.json)')
            return 1
        bad, rep = R.validate(t, res)
        save(t)
        say('\n'.join(rep) or '(nothing to check)')
        say(('WOULD BE REJECTED:\n- ' + '\n- '.join(bad)) if bad else 'OK -> submit')
        return 0
    t['checks'] += 1
    over = {}
    for spec in a.label or []:
        k, _, v = spec.partition('=')
        over[int(k, 16)] = v
    res = check_rows(t, over)
    for r in t['rows']:
        ok, line = res[r['pc']]
        r['last_check'] = line
        say('0x%08x  %s' % (r['pc'], line))
    left = BUDGET - t['checks']
    save(t)
    if all(ok for ok, _ in res.values()):
        say('ALL PASS -> submit with status done')
    elif left <= 0:
        say('BUDGET EXHAUSTED (%d checks): submit now; non-passing rows become floor with the last divergence' % BUDGET)
    else:
        say('%d check(s) left' % left)
    return 0


def cmd_more(a):
    t = load(a.id)
    what, arg = a.what, (a.arg or '')
    if t['role'] in EVIDENCE_ROLES and what in ('asm', 'ps2'):
        import task_roles as R
        if not re.match(r'^0x[0-9a-fA-F]+$', arg):
            say('more %s needs an address: more %s %s 0x...' % (what, t['id'], what))
            return 1
        c = con()
        x = int(arg, 16)
        L = og_listing(x, R.fsize_pc(c, x)) if what == 'asm' else ps2_listing(x, R.fsize_ps2(c, x))
        c.close()
    elif what == 'asm':
        L = []
        for r in t['rows']:
            L += ['### 0x%08x' % r['pc']] + og_listing(r['pc'], r['size'])
    elif what == 'ps2':
        L = []
        for r in t['rows']:
            if r['ps2']:
                L += ['### ps2 0x%08x %s' % (r['ps2'], r['name'])] + ps2_listing(r['ps2'], ps2_size(r['ps2']))
    elif what == 'header':
        L = header_block(arg or class_of(t['rows'][0]['name']))[1] or ['no struct/class %s in include/' % arg]
    elif what == 'owner':
        L = [owner(int(arg, 16))]
    elif what == 'callers':
        c = con()
        L = ['0x%08x calls it (site 0x%08x)' % (x, s or 0) for x, s in c.execute(
            "SELECT caller, site FROM call_edge WHERE side='pc' AND callee=?", (int(arg, 16),))] or ['no callers known']
        c.close()
    elif what == 'doc':
        L = doc_section(arg)
    elif what == 'inline':                  # VC6's inline budget in the task's rows (tools/inline_plan.py)
        if not (t['tu'] or '').endswith('.cpp') or not os.path.exists(os.path.join(ROOT, t['tu'])):
            say('more inline needs a source file to compile; this task has none yet')
            return 1
        L = []
        for pc in [int(arg, 16)] if arg else [r['pc'] for r in t['rows']]:
            rc, out = py(os.path.join(HERE, 'inline_plan.py'), '--pc', '0x%08x' % pc, '--src', t['tu'])
            L += ['### 0x%08x' % pc] + out.strip().splitlines()
    elif what == 'ghidra':
        L = ['Ghidra MCP (if your harness has it): force_decompile(address=%s, program="SLES_504.43") for the PS2 twin,'
             ' disassemble_function(address=..., program="LEGO Racers 2.exe") for PC. Read only.' % arg]
    else:
        L = ['unknown: asm|ps2|inline [0xPC]|header <Class>|owner <0xADDR>|callers <0xPC>|doc <topic>|ghidra <0xPC>']
    L = capped(L, MORE_LINES * (3 if what in ('asm', 'ps2') else 1), what)
    t['more'].append({'what': what, 'arg': arg, 'lines': len(L)})
    save(t)
    say('\n'.join(L))
    return 0


VT_LINE = re.compile(r'^\s+([A-Z][A-Z-]+)\s+(\S+\.match)\b')


def verify_failures(tu):
    """Golden names verify_tu does not report BYTE-OK for in this TU (its verdict line per golden)."""
    py(os.path.join(HERE, 'lr2db.py'), 'sync')          # verify_tu reads the status.json view
    rc, out = py(os.path.join(HERE, 'verify_tu.py'), '--src', tu)
    return sorted({m.group(2) for m in map(VT_LINE.match, out.splitlines())
                   if m and m.group(1) not in ('BYTE-OK', 'PASS', 'SKIP')}), out


def release(t):
    """Release every claim of the task; retried (a shared release can lose a push race). Returns the ones that
    are STILL held, so the caller never reports a release that did not happen."""
    import time
    left = []
    for c in t['claims']:
        for attempt in range(3):
            rc, out = py(os.path.join(HERE, 'lr2.py'), 'release', c, '--agent', t['agent'])
            if rc == 0 and 'ERROR' not in out:
                break
            time.sleep(2 + attempt * 3)
        else:
            left.append(c)
    return left


def not_ours(paths, t):
    """Changes that are provably someone else's: (a) a file under another agent's ACTIVE shared claim
    (src path or hdr:<X.h> -> include/X.h), (b) a file now byte-identical to the public mirror clone's copy,
    i.e. it arrived through a sync (fetch / publish), not through this task's edits."""
    keep = set()
    try:
        import coord
        me = coord.whoami()
        for r in coord.list_claims(sync=False):
            if (r['person'], r['agent']) == (me, t['agent']):
                continue
            tg = r['target']
            keep.add('include/' + tg[4:] if tg.startswith('hdr:') else tg)
    except Exception:
        pass
    mirror = os.environ.get('LR2_MIRROR', os.path.join(os.path.dirname(ROOT), 'racers2-pc-decomp'))
    out = set()
    for p in paths:
        if p in keep:
            out.add(p)
            continue
        mp, lp = os.path.join(mirror, p), os.path.join(ROOT, p)
        try:
            if os.path.exists(mp) and os.path.exists(lp) and open(mp, 'rb').read() == open(lp, 'rb').read():
                out.add(p)
        except OSError:
            pass
    return out


def other_write_sets(me):
    out = set()
    if os.path.isdir(TASKS):
        for d in os.listdir(TASKS):
            p = os.path.join(TASKS, d, 'lease.json')
            if d != me and os.path.exists(p) and not os.path.exists(os.path.join(TASKS, d, 'closed.json')):
                out.update(json.load(open(p, encoding='utf-8'))['write'])
    return out


def cmd_submit(a):
    t = load(a.id)
    if os.path.exists(os.path.join(tdir(t['id']), 'closed.json')):
        say('REJECTED: task already closed')
        return 1
    try:
        res = json.load(open(a.result, encoding='utf-8'))
    except (OSError, ValueError) as e:
        say('REJECTED: result.json unreadable: %s' % e)
        return 1
    if t['role'] in EVIDENCE_ROLES:
        return submit_evidence(t, res)
    rows = {int(k, 16): v for k, v in (res.get('rows') or {}).items()}
    want = {r['pc'] for r in t['rows']}
    if res.get('task') != t['id'] or set(rows) - want:
        say('REJECTED: result.json must name task %s and only its rows (%s)' % (
            t['id'], ', '.join('0x%08x' % p for p in sorted(want))))
        return 1
    note = ' '.join(str(res.get('note', '')).split())[:300]
    # 1. write-set
    after = snapshot()
    changed = sorted(p for p in set(after) | set(t['snapshot']) if after.get(p) != t['snapshot'].get(p))
    foreign = [p for p in changed if p not in t['write'] and p not in other_write_sets(t['id'])]
    foreign = [p for p in foreign if p not in not_ours(foreign, t)]
    if foreign:
        say('REJECTED: changed outside WRITE-SET: %s -- revert them, then submit again' % ', '.join(foreign[:8]))
        return 1
    # 2. ratchets (whole tree; they only fail on a rise)
    for tool in ('audit_no_asm_raw.py', 'audit_boundaries.py'):
        rc, out = py(os.path.join(HERE, tool))
        if rc != 0:
            say('REJECTED: %s failed:\n%s' % (tool, '\n'.join(l for l in out.splitlines()
                                                             if 'NEW' in l or 'FAIL' in l or 'fix:' in l or 'rose' in l.lower())[:1200]))
            return 1
    # 3. no EXISTING golden of the TU regressed -- checked BEFORE anything is written, so a rejection leaves no trace
    fails, out = verify_failures(t['tu'])
    if 'verify_fail_before' in t:
        new = [g for g in fails if g not in t['verify_fail_before']]
    else:                                   # lease from before this field: only the task's own goldens count
        mine = {os.path.basename(str(r.get('golden', ''))) for r in t['rows']} | {
            re.sub(r'[^A-Za-z0-9._-]', '_', r.get('label', '')) + '.match' for r in t['rows']}
        new = [g for g in fails if g in mine]
    if new:
        say('REJECTED: verify_tu regressed golden(s) in %s: %s' % (t['tu'], ', '.join(new)))
        return 1
    # 4. prove + record each row (over budget: anything not proven is a floor)
    checks = check_rows(t, {p: v['label'] for p, v in rows.items() if v.get('label')})
    bad = ['0x%08x: %s' % (r['pc'], checks[r['pc']][1]) for r in t['rows']
           if rows.get(r['pc'], {}).get('status') == 'done' and not checks[r['pc']][0]]
    if bad:                                 # every claim is validated before the first write
        say('REJECTED: claimed done but does not prove: ' + ' | '.join(bad))
        return 1
    summary = []
    for r in t['rows']:
        v = rows.get(r['pc'], {'status': 'floor', 'why': 'not reported'})
        ok, line = checks[r['pc']]
        pc = '0x%08x' % r['pc']
        if ok and t['role'] == 'match':
            lab = r['label']
            rc, out = py(os.path.join(HERE, 'match_function_2.py'), '--src', t['tu'], '--func', lab, '--og-va', pc,
                         '--og-size', '0x%x' % r['size'], '--backend', BACKEND, '--brief', '--bless',
                         *og_lst_args(r['pc']))
            gm = re.search(r'blessed golden v2 .*-> (\S+)', out)
            if rc != 0 or not gm:
                say('REJECTED: bless failed for %s: %s' % (pc, out.splitlines()[-1] if out else ''))
                return 1
            golden = gm.group(1).replace('\\', '/')
            py(os.path.join(HERE, 'lr2.py'), 'match-record', '--pc', pc, '--verdict', 'BYTE-OK', '--src', t['tu'],
               '--backend', BACKEND, '--skel', '100', '--cf', '100', '--tool', 'task.py')
            py(os.path.join(HERE, 'lr2.py'), 'ledger-set', pc, '--state', 'DONE', '--src', t['tu'], '--backend',
               BACKEND, '--golden', golden)
            summary.append('%s DONE' % pc)
        elif ok and t['role'] == 'raw':
            rc, out = py(os.path.join(HERE, 'rematch_rows.py'), pc, '--promote', '--agent', t['agent'])
            summary.append('%s %s' % (pc, 'DONE' if rc == 0 else 'promote refused'))
        elif v.get('status') == 'untried':
            # UNTRIED: stays queued, but behind every fresh row (candidates() defers it)
            py(os.path.join(HERE, 'lr2.py'), 'match-record', '--pc', pc, '--verdict', 'UNTRIED', '--src', t['tu'],
               '--tool', 'task.py', '--reason', str(v.get('why', ''))[:200])
            summary.append('%s untried (deferred in the queue)' % pc)
        elif v.get('status') == 'blocked':
            # record it, or candidates() hands the same row straight back out (it skips any measured row)
            py(os.path.join(HERE, 'lr2.py'), 'match-record', '--pc', pc, '--verdict', 'BLOCKED', '--src', t['tu'],
               '--tool', 'task.py', '--reason', str(v.get('why', ''))[:200])
            summary.append('%s blocked (%s)' % (pc, str(v.get('why', ''))[:80]))
        elif t['role'] == 'match' and 'FAIL' in line:
            m = re.search(r'skel ([\d.]+)% cf ([\d.]+)%', line)
            py(os.path.join(HERE, 'lr2.py'), 'match-record', '--pc', pc, '--verdict', 'FLOOR-NEAR-REJECT', '--src',
               t['tu'], '--backend', BACKEND, '--skel', m.group(1) if m else '0', '--cf', m.group(2) if m else '0',
               '--tool', 'task.py')
            summary.append('%s floor (%s)' % (pc, str(v.get('why') or line)[:80]))
        else:
            # unmeasurable floor (no obj function etc.): record it anyway, or candidates() re-issues the row
            py(os.path.join(HERE, 'lr2.py'), 'match-record', '--pc', pc, '--verdict', 'BLOCKED', '--src', t['tu'],
               '--tool', 'task.py', '--reason', ('unmeasured: %s | %s' % (line, v.get('why', '')))[:200])
            summary.append('%s blocked, unmeasured (%s)' % (pc, line[:80]))
    py(os.path.join(HERE, 'lr2db.py'), 'sync')
    more = sum(m['lines'] for m in t['more'])
    py(os.path.join(HERE, 'journal.py'), 'log', 'task %s: %s | checks %d, more %d call(s)/%d lines | %s' % (
        t['id'], '; '.join(summary), t['checks'], len(t['more']), more, note))
    left = release(t)
    json.dump({'closed': now().isoformat(), 'summary': summary}, open(os.path.join(tdir(t['id']), 'closed.json'), 'w'))
    say('ACCEPTED: ' + '; '.join(summary))
    if left:
        say('WARNING: claim(s) still held, release by hand: ' + ', '.join(
            'python tools/lr2.py release %s --agent %s' % (c, t['agent']) for c in left))
    say('(the gate runs at session end; publishing is automatic)')
    return 0


def submit_evidence(t, res):
    import task_roles as R
    after = snapshot()
    changed = sorted(p for p in set(after) | set(t['snapshot']) if after.get(p) != t['snapshot'].get(p))
    foreign = [p for p in changed if p not in t['write'] and p not in other_write_sets(t['id'])]
    foreign = [p for p in foreign if p not in not_ours(foreign, t)]
    if foreign:
        say('REJECTED: changed outside WRITE-SET: %s -- revert them, then submit again' % ', '.join(foreign[:8]))
        return 1
    bad, rep = R.validate(t, res)            # everything is validated before the first write
    if bad:
        say('REJECTED:\n- ' + '\n- '.join(bad))
        return 1
    summary = R.record(t, res, sys.modules[__name__]) or ['nothing proposed']
    py(os.path.join(HERE, 'lr2db.py'), 'sync')
    note = ' '.join(str(res.get('note', '')).split())[:300]
    py(os.path.join(HERE, 'journal.py'), 'log', 'task %s: %s | checks %d, more %d call(s) | %s' % (
        t['id'], '; '.join(summary)[:600], t['checks'], len(t['more']), note))
    left = release(t)
    json.dump({'closed': now().isoformat(), 'summary': summary}, open(os.path.join(tdir(t['id']), 'closed.json'), 'w'))
    say('ACCEPTED: ' + '; '.join(summary))
    if left:
        say('WARNING: claim(s) still held, release by hand: ' + ', '.join(
            'python tools/lr2.py release %s --agent %s' % (c, t['agent']) for c in left))
    return 0


def cmd_abandon(a):
    t = load(a.id)
    left = release(t)
    json.dump({'closed': now().isoformat(), 'summary': ['abandoned']}, open(os.path.join(tdir(t['id']), 'closed.json'), 'w'))
    say('ABANDONED %s (edits in the write-set are NOT reverted)%s' % (
        t['id'], ('; still held: ' + ', '.join(left)) if left else '; claims released'))
    return 0


def cmd_list(a):
    if not os.path.isdir(TASKS):
        say('no tasks')
        return 0
    for d in sorted(os.listdir(TASKS)):
        p = os.path.join(TASKS, d, 'lease.json')
        if os.path.exists(p):
            t = json.load(open(p, encoding='utf-8'))
            st = 'closed' if os.path.exists(os.path.join(TASKS, d, 'closed.json')) else 'OPEN'
            say('%-6s %s  %s  checks %d  more %d' % (st, d, t['tu'], t['checks'], len(t['more'])))
    return 0


def cmd_owner(a):
    say(owner(int(a.addr, 16)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest='cmd', required=True)
    p = sp.add_parser('next')
    p.add_argument('--role', choices=('match', 'raw') + EVIDENCE_ROLES, required=True)
    p.add_argument('--agent', required=True)
    p.add_argument('--tu')
    p = sp.add_parser('check')
    p.add_argument('id')
    p.add_argument('result', nargs='?', help='result.json (discover/sibling/verify)')
    p.add_argument('--label', action='append')
    p = sp.add_parser('more')
    p.add_argument('id')
    p.add_argument('what')
    p.add_argument('arg', nargs='?')
    p = sp.add_parser('submit')
    p.add_argument('id')
    p.add_argument('result')
    p = sp.add_parser('abandon')
    p.add_argument('id')
    sp.add_parser('list')
    p = sp.add_parser('owner')
    p.add_argument('addr')
    a = ap.parse_args()
    return {'next': cmd_next, 'check': cmd_check, 'more': cmd_more, 'submit': cmd_submit, 'abandon': cmd_abandon,
            'list': cmd_list, 'owner': cmd_owner}[a.cmd](a)


if __name__ == '__main__':
    sys.exit(main())
