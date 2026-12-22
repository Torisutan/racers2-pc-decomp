#!/usr/bin/env python3
"""demote_asm_raw.py - enforce the NO ASM / NO RAW rule on the ledger (user decision 27.11.2026:
"demote immediately"). Every DONE function whose body contains asm or raw constructs goes back to
IDENTIFIED; the reason is recorded as a match verdict FLOOR-NEEDS-ASM (asm) or FLOOR-RAW (raw only).
Source and golden stay untouched (the golden is still a valid byte oracle for the clean rewrite).

Detection = tools/audit_no_asm_raw.py patterns, PLUS uses of asm/raw MACROS and INLINE helpers
defined in include/ or the TU (e.g. FTOI from include/LightTable.h counts as asm where it is used).
Mapping finding -> function: brace-depth scan of each .cpp for top-level function definitions,
qualified name `Class::Method`; ledger rows of that src are matched by qualified name taken from
ps2_name AND from the golden file name. Unmapped hits are REPORTED, never silently skipped.

  python tools/demote_asm_raw.py --dry           what would be demoted + unmapped hits
  python tools/demote_asm_raw.py --apply         demote (needs `lr2 claim status`), then run lr2db sync
"""
import argparse, collections, json, os, re, sqlite3, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import audit_no_asm_raw as A

DEF_RE = re.compile(r'([A-Za-z_~][\w:<>~,\s\*&]*?)\b((?:[A-Za-z_]\w*(?:<[^<>]*>)?::)*~?[A-Za-z_]\w*|operator\s*\S+)'
                    r'\s*\(([^;{}]*)\)\s*(?:const)?\s*(?::[^{;]*)?\{')


def asm_raw_names(paths):
    """{file_or_'*': {macro: ASM|RAW}} - macros whose DEFINITION contains asm/raw. Header macros apply
    everywhere ('*'); macros defined in a .cpp are TU-local."""
    names = collections.defaultdict(dict)
    for top in paths:
        for dp, dn, fn in os.walk(top):
            dn[:] = [d for d in dn if d not in ('goldens',)]
            for f in fn:
                if not f.lower().endswith(A.EXT):
                    continue
                t = A.strip_comments(open(os.path.join(dp, f), encoding='utf-8', errors='replace').read())
                t = re.sub(r'\\\n', ' ', t)
                # header macros are keyed by header basename and apply only to TUs whose (transitive)
                # include closure contains that header; .cpp macros are TU-local
                scope = ('h:' + f) if f.lower().endswith(('.h', '.hpp', '.inl')) else \
                    os.path.relpath(os.path.join(dp, f), ROOT).replace('\\', '/')
                for m in re.finditer(r'^\s*#\s*define\s+(\w+)[^\n]*$', t, re.M):
                    body = m.group(0)
                    for k in A.line_kinds(body):
                        names[scope][m.group(1)] = 'ASM' if k == 'ASM' else 'RAW'
    return names


_INC_RE = re.compile(r'#\s*include\s*["<]([^">]+)[">]')
_inc_cache = {}


def include_closure(text):
    """basenames of every include/ header reachable from `text` (transitive, include/ only)."""
    seen, todo = set(), [os.path.basename(h) for h in _INC_RE.findall(text)]
    inc = os.path.join(ROOT, 'include')
    while todo:
        h = todo.pop()
        if h in seen:
            continue
        seen.add(h)
        p = os.path.join(inc, h)
        if h not in _inc_cache:
            try:
                _inc_cache[h] = [os.path.basename(x) for x in _INC_RE.findall(open(p, encoding='utf-8', errors='replace').read())]
            except OSError:
                _inc_cache[h] = []
        todo.extend(_inc_cache[h])
    return seen


def header_inline_raw():
    """{header_basename: {inline_fn_name: ASM|RAW}} - inline helpers in include/ whose body has asm/raw.
    The helper name = nearest preceding `name(...) {` line (class-inline members included)."""
    out = collections.defaultdict(dict)
    inc = os.path.join(ROOT, 'include')
    for f in os.listdir(inc):
        if not f.lower().endswith(('.h', '.hpp', '.inl')) or ('include/' + f) in A.APPROVED_ASM:
            continue
        lines = A.strip_comments(open(os.path.join(inc, f), encoding='utf-8', errors='replace').read()).split('\n')
        for i, line in enumerate(lines):
            if line.lstrip().startswith('#'):
                continue                      # macros handled separately
            for k in A.line_kinds(line):
                for j in range(i, max(-1, i - 40), -1):
                    m = re.search(r'([A-Za-z_~]\w*)\s*\([^;]*\)\s*(const)?\s*(:[^;{]*)?\{', lines[j])
                    if not m and j + 1 < len(lines) and lines[j + 1].strip().startswith('{'):
                        m = re.search(r'([A-Za-z_~]\w*)\s*\([^;]*\)\s*(const)?\s*$', lines[j])
                    if m and m.group(1) not in ('if', 'for', 'while', 'switch', 'return', 'sizeof'):
                        out[f][m.group(1)] = 'ASM' if k == 'ASM' else 'RAW'
                        break
    return out


def functions_of(text):
    """[(qualname, start_line, end_line)] for top-level (depth-0) function bodies."""
    out = []
    depth, i, n = 0, 0, len(text)
    line_at = lambda pos: text.count('\n', 0, pos) + 1
    while i < n:
        c = text[i]
        if c == '{':
            if depth == 0:
                head = text[max(0, i - 400):i + 1]
                m = None
                for m in DEF_RE.finditer(head):
                    pass
                if m and m.end() == len(head):
                    qual = re.sub(r'\s+', '', m.group(2))
                    j, d = i, 0
                    while j < n:
                        if text[j] == '{':
                            d += 1
                        elif text[j] == '}':
                            d -= 1
                            if d == 0:
                                break
                        j += 1
                    out.append((qual, line_at(i), line_at(j)))
                    i = j + 1
                    continue
            depth += 1
        elif c == '}':
            depth = max(0, depth - 1)
        i += 1
    return out


def qual_from_golden(g):
    b = os.path.basename(g or '')[:-len('.match')] if g else ''
    m = re.match(r'^_(\w+?)_(\w+?)__', b)          # _Method_Class__QAE...
    if m:
        return {f'{m.group(2)}::{m.group(1)}'}
    parts = b.split('.')
    if len(parts) >= 2:
        cls, meth = parts[0], parts[1]
        if meth == 'ctor':
            meth = cls
        elif meth == 'dtor':
            meth = '~' + cls
        return {f'{cls}::{meth}'}
    return set()


def qual_from_ps2(nm):
    if not nm or nm.startswith('('):
        return set()
    return {re.sub(r'\s+', '', nm.split('(', 1)[0])}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--dry', action='store_true'); ap.add_argument('--apply', action='store_true')
    ap.add_argument('--agent', default='main')
    ap.add_argument('--sample', type=int, default=0)
    ap.add_argument('--show-pc', help='print the demotion decision for one address')
    ap.add_argument('--states', default='DONE', help='ledger states to scan (default DONE)')
    ap.add_argument('--json-out', help='dry: write {pc: [kind, src, qual, line, text]} of all hits')
    a = ap.parse_args()
    macros = asm_raw_names([os.path.join(ROOT, 'include'), os.path.join(ROOT, 'src')])
    hdr_inline = header_inline_raw()
    print(f'header inline asm/raw helpers: {dict(hdr_inline)}')
    print(f'asm/raw header macros: { {k[2:]: v for k, v in macros.items() if k.startswith("h:")} } | TU-local in {sum(1 for k in macros if not k.startswith("h:"))} files')

    con = sqlite3.connect(DB)
    allrows = con.execute("SELECT pc, src, ps2_name, golden, state FROM fn WHERE src!='' AND src IS NOT NULL").fetchall()
    STATES = set(a.states.split(','))
    rows = [r for r in allrows if r[4] in STATES]
    by_src = collections.defaultdict(list)
    for pc, src, nm, g, st in allrows:
        by_src[src.replace('\\', '/')].append((pc, qual_from_ps2(nm) | qual_from_golden(g), st))
    reimpl = set()
    golden_by_src = collections.defaultdict(list)
    for pc, src, nm, g, st in allrows:
        golden_by_src[src.replace('\\', '/')].append((pc, st, g))

    demote = {}        # pc -> (kind, file, qual, line, text)
    unmapped = []
    for src, rlist in sorted(by_src.items()):
        p = os.path.join(ROOT, src)
        if not os.path.exists(p):
            continue
        raw = open(p, encoding='utf-8', errors='replace').read()
        text = A.blank_approved(src, A.strip_comments(raw))
        funcs = functions_of(text)
        lines = text.split('\n')
        raw_lines = raw.split('\n')
        local = {}
        for hdr in include_closure(raw):
            local.update(macros.get('h:' + hdr, {}))
            local.update(hdr_inline.get(hdr, {}))
        local.update(macros.get(src, {}))
        macro_rx = re.compile(r'\b(' + '|'.join(map(re.escape, local)) + r')\s*\(') if local else None
        macros_here = local
        hits = []
        for ln, line in enumerate(lines, 1):
            for k in A.line_kinds(line):
                hits.append((ln, 'ASM' if k == 'ASM' else 'RAW', line.strip()[:100]))
            if macro_rx:
                mm = macro_rx.search(line)
                if mm and not line.lstrip().startswith('#'):
                    hits.append((ln, macros_here[mm.group(1)], line.strip()[:100]))
        for ln, kind, txt in hits:
            enc = [f for f in funcs if f[1] <= ln <= f[2]]
            if not enc:
                continue                                  # global-scope (decls/views) - not a function body
            qual = enc[-1][0]
            # PRIMARY: the OG address annotated in the comment block right above the function
            # (`// ... (OG 0x004c5220, ...)`) - names differ too often (RealDtor vs ~cAnimMaster).
            fstart = enc[-1][1]
            # only the CONTIGUOUS comment/pragma/extern block directly above the definition (stop at a
            # blank line or code), plus the definition line itself - never the previous function's comment
            blk, j = [], fstart - 1                       # raw_lines index of the line BEFORE the def line
            blk.append(raw_lines[fstart - 1] if fstart - 1 < len(raw_lines) else '')
            j = fstart - 2
            while j >= 0 and j >= fstart - 25:
                s = raw_lines[j].strip()
                if not s or s == '}' or s.endswith(';') and not s.startswith(('extern', '//', '/*', '*')):
                    break
                blk.append(raw_lines[j])
                j -= 1
            window = '\n'.join(blk)
            ann = {int(x, 16) for x in re.findall(r'\b0x(00[45][0-9A-Fa-f]{5})\b', window)}
            # NAME FIRST. A header comment routinely cites SIBLING rows' addresses ("skips three sibling rows
            # (0x004b43d0, 0x004b44e0, ...)" above cTextString::Render), so an annotation address is only
            # trusted when it agrees with the name, or when the name finds nothing and the comment cites
            # exactly ONE row. Fixed 17.12.2026 after Render's raw line demoted Update + CalcStringWidth.
            byname = [(pc, st) for pc, quals, st in rlist if qual in quals or
                      any(q.endswith('::' + qual) or qual.endswith(q) for q in quals)]
            annc = [(pc, st) for pc, quals, st in rlist if pc in ann]
            both = [x for x in annc if x in byname]
            cand = both or byname or (annc if len(annc) == 1 else [])
            if not cand:
                # 2nd pass: method name inside a golden file name of the same TU (views / PC-only helpers
                # whose source name differs from the ledger's PS2 name)
                meth = qual.split('::')[-1].lstrip('~')
                gm = [(pc, st) for pc, st, g in golden_by_src.get(src, ())
                      if g and re.search(r'(^|[._])' + re.escape(meth) + r'([._]|$)', os.path.basename(g))]
                if len(gm) == 1:
                    cand = gm
            if not cand:
                unmapped.append((src, ln, qual, kind, txt))
                continue
            reimpl |= {pc for pc, st in cand if st == 'REIMPLEMENTED'}
            tgt = [pc for pc, st in cand if st in STATES]
            for pc in tgt:
                prev = demote.get(pc)
                if not prev or (prev[0] == 'RAW' and kind == 'ASM'):
                    demote[pc] = (kind, src, qual, ln, txt)
    n_asm = sum(1 for v in demote.values() if v[0] == 'ASM')
    print(f'DONE rows scanned: {len(rows)} | to demote: {len(demote)} (FLOOR-NEEDS-ASM {n_asm}, FLOOR-RAW {len(demote) - n_asm})')
    uq = collections.Counter((s, q) for s, _, q, _, _ in unmapped)
    print(f'REIMPLEMENTED rows with asm/raw (state unchanged, reported only): {len(reimpl)}')
    print(f'unmapped hits: {len(unmapped)} in {len(uq)} functions (body has asm/raw but NO ledger row of this src matches by name)')
    if a.dry:
        for (s, q), c in uq.most_common(15):
            print(f'  UNMAPPED {s} :: {q} ({c} hits)')
        bysrc = collections.Counter(v[1] for v in demote.values())
        for s, c in bysrc.most_common(12):
            print(f'  demote {c:4} in {s}')
    if a.json_out:
        json.dump({f'0x{pc:08x}': list(v) for pc, v in demote.items()}, open(a.json_out, 'w', encoding='utf-8'), indent=1)
        print('wrote', a.json_out)
    if a.show_pc:
        v = demote.get(int(a.show_pc, 16))
        print('  SHOW', a.show_pc, v if v else 'not demoted')
    if a.sample:
        import random
        random.seed(7)
        for pc in random.sample(sorted(demote), min(a.sample, len(demote))):
            k, s, q, ln, txt = demote[pc]
            print(f'  SAMPLE {pc:#010x} {k} {s}:{ln} {q} :: {txt}')
    if a.apply and STATES != {'DONE'}:
        raise SystemExit('--apply only for --states DONE (other states are handled by tools/near_batch.py)')
    if a.apply:
        held = con.execute("SELECT agent FROM claim WHERE target='status' AND expires > strftime('%Y-%m-%dT%H:%M:%S','now','localtime')").fetchone()
        if not held or held[0] != a.agent:
            raise SystemExit(f"REFUSED: hold the status lock first: python tools/lr2.py claim status --agent {a.agent}")
        with con:
            for pc, (kind, src, qual, ln, txt) in demote.items():
                verdict = 'FLOOR-NEEDS-ASM' if kind == 'ASM' else 'FLOOR-RAW'
                con.execute("UPDATE fn SET state='IDENTIFIED' WHERE pc=? AND state='DONE'", (pc,))
                con.execute("INSERT INTO match(pc,src,verdict,tool) VALUES(?,?,?,?)",
                            (pc, src, verdict, f'demote_asm_raw: {src}:{ln} {qual}'[:200]))
            con.execute("INSERT OR REPLACE INTO db_info VALUES('db_dirty','1')")
        json.dump({f'0x{pc:08x}': {'verdict': 'FLOOR-NEEDS-ASM' if v[0] == 'ASM' else 'FLOOR-RAW', 'src': v[1],
                                     'func': v[2], 'line': v[3], 'text': v[4]} for pc, v in sorted(demote.items())},
                  open(os.path.join(ROOT, 'docs', 'evidence', '_audit', f'demoted_asm_raw_{__import__("datetime").datetime.now():%Y-%m-%d_%H%M}.json'), 'w',
                       encoding='utf-8'), indent=1, ensure_ascii=False)
        print('applied; list written to docs/evidence/_audit/demoted_asm_raw_<date_time>.json; now run: python tools/lr2db.py sync')


if __name__ == '__main__':
    main()
