#!/usr/bin/env python3
"""near_batch.py - re-measure legacy REIMPLEMENTED rows against the NEAR-OK policy (tools/accept_near.py).
User decision 27.11.2026: "run it" - rows that fail go back to open (IDENTIFIED + FLOOR verdict).

Per REIMPLEMENTED row:
  T7 first (no compile): asm/raw in the body (demote_asm_raw --states REIMPLEMENTED map) -> REJECT-ASM/RAW
  else resolve the compiled symbol label (obj_label field, else source address annotation / PS2 name ->
  qualified name -> label in the TU's .obj), then T1..T6 on the pinned backend, full 5-backend sweep only
  for borderline results (skel >= 85 and cf >= 95).
Outcomes: BYTE (byte-identical, no golden yet -> bless candidate, state kept), NEAR-OK (kept REIMPLEMENTED),
REJECT (-> IDENTIFIED), UNRESOLVED (label not found / compile failed -> state kept, reported).

  python tools/near_batch.py --measure [-j 6]      writes scratch/baseline/near_batch_results.json
  python tools/near_batch.py --apply               applies results (needs `lr2 claim status --agent main`)
"""
import argparse, collections, concurrent.futures as cf, json, os, re, sqlite3, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
OUT = os.path.join(ROOT, 'scratch', 'baseline', 'near_batch_results.json')
RAWMAP = os.path.join(ROOT, 'scratch', 'baseline', 'reimpl_asm_raw.json')
import accept_near as AN
import demote_asm_raw as D
import audit_no_asm_raw as A


def demangle_qual(lbl):
    m = re.match(r'^\?\?([01])(\w+)@@', lbl)
    if m:
        return f'{m.group(2)}::{"~" if m.group(1) == "1" else ""}{m.group(2)}'
    m = re.match(r'^\?(\w+)@(\w+)@@', lbl)
    if m:
        return f'{m.group(2)}::{m.group(1)}'
    m = re.match(r'^\?(\w+)@@', lbl)
    if m:
        return m.group(1)
    return lbl.lstrip('_')


def tail2(q):
    return '::'.join(q.replace(' ', '').split('(')[0].split('::')[-2:])


def tu_labels(src, backend, flags, env):
    """compile the TU once and list function labels (dumpbin /disasm label lines)."""
    code = ("import sys,json;sys.path.insert(0,r'%s');import match_function_2 as M\n"
            "o=M.compile_obj(r'%s',%r,%r,[]);L=M.disasm(o,%r)\n"
            "print(json.dumps([l.strip()[:-1].split(' ')[0] for l in L if l.strip().endswith(':') and not l.startswith(' ') and not l.startswith('$')]))"
            % (os.path.join(ROOT, 'tools'), os.path.join(ROOT, src), backend, flags or AN_DEFAULT_FLAGS, backend))
    r = subprocess.run([sys.executable, '-c', code], capture_output=True, text=True, cwd=ROOT, env=env)
    try:
        return json.loads(r.stdout.strip().splitlines()[-1])
    except Exception:
        return None


AN_DEFAULT_FLAGS = '/nologo /c /O2 /Gd /Gy- /GF- /Zl'


def source_quals(src):
    """{pc: qual} from the OG-address comment block above each function definition."""
    p = os.path.join(ROOT, src)
    if not os.path.exists(p):
        return {}
    raw = open(p, encoding='utf-8', errors='replace').read()
    raw_lines = raw.split('\n')
    out = {}
    for qual, start, end in D.functions_of(A.strip_comments(raw)):
        blk = [raw_lines[start - 1]] if start - 1 < len(raw_lines) else []
        j = start - 2
        while j >= 0 and j >= start - 25:
            s = raw_lines[j].strip()
            if not s or s == '}' or (s.endswith(';') and not s.startswith(('extern', '//', '/*', '*'))):
                break
            blk.append(raw_lines[j]); j -= 1
        for x in re.findall(r'\b0x(00[45][0-9A-Fa-f]{5})\b', '\n'.join(blk)):
            out.setdefault(int(x, 16), qual)
    return out


def measure_row(row, labels, quals, env):
    pc, size, src, backend, flags, ps2_name, obj_label = row
    va, sz = f'0x{pc:08x}', hex(size or 0)
    cands = [obj_label] if obj_label else []
    if not cands and labels:
        want = {tail2(q) for q in (quals.get(pc), ps2_name) if q and not q.startswith('(')}
        cands = [l for l in labels if tail2(demangle_qual(l)) in want]
    if not cands:
        return {'pc': va, 'outcome': 'UNRESOLVED', 'why': 'no label for ' + str(quals.get(pc) or ps2_name)[:60]}
    order = [backend or 'base'] + [b for b in AN.BACKENDS if b != (backend or 'base')]
    best = None
    for lbl in cands[:4]:
        for i, be in enumerate(order):
            if i > 0 and best and not (best['skel'] >= 85 and best['cf'] >= 95):
                break                                      # far from threshold: no sweep
            js, lists = AN.run_mf2(src, lbl, va, sz, be, flags if be == (backend or 'base') else None, [], env=env)
            if not js:
                continue
            if js.get('pass'):
                return {'pc': va, 'outcome': 'BYTE', 'backend': be, 'label': lbl}
            checks, m = AN.evaluate(js, lists)
            res = {'pc': va, 'backend': be, 'label': lbl, 'skel': m['skel'], 'cf': m['cf'], 'changed': m['changed'],
                   'og': m['og'], 'fails': [k for k, v in checks.items() if not v], 'comp': m['composition']}
            if best is None or len(res['fails']) < len(best['fails']) or \
                    (len(res['fails']) == len(best['fails']) and res['skel'] > best['skel']):
                best = res
            if not res['fails']:
                break
        if best and not best['fails']:
            break
    if not best:
        return {'pc': va, 'outcome': 'UNRESOLVED', 'why': 'compile/compare failed'}
    best['outcome'] = 'NEAR-OK' if not best['fails'] else 'REJECT'
    return best


def measure(jobs):
    con = sqlite3.connect(DB)
    rawmap = json.load(open(RAWMAP, encoding='utf-8')) if os.path.exists(RAWMAP) else {}
    rows = con.execute("""SELECT f.pc, f.size, f.src, f.backend, f.flags, f.ps2_name,
                            (SELECT json FROM fn_field x WHERE x.key=f.key AND x.field='obj_label')
                          FROM fn f WHERE f.state='REIMPLEMENTED' AND f.src!='' ORDER BY f.src, f.pc""").fetchall()
    results = []
    todo = collections.defaultdict(list)
    for r in rows:
        key = f'0x{r[0]:08x}'
        if key in rawmap:
            k = rawmap[key]
            results.append({'pc': key, 'outcome': 'REJECT', 'fails': [f'T7 {"asm" if k[0] == "ASM" else "raw"} in body'],
                            'raw': f'{k[1]}:{k[3]} {k[4]}'[:160], 'verdict': 'FLOOR-NEEDS-ASM' if k[0] == 'ASM' else 'FLOOR-RAW'})
        else:
            ol = json.loads(r[6]) if r[6] else None
            todo[r[2]].append((r[0], r[1], r[2], r[3], r[4], r[5], ol))
    print(f'{len(rows)} REIMPLEMENTED rows: T7 asm/raw rejects {len(results)}, to measure {sum(map(len, todo.values()))} in {len(todo)} TUs')

    def do_tu(i_src):
        i, (src, trows) = i_src
        env = dict(os.environ, LR2_AGENT=f'nearb-{i % jobs}')
        be0 = trows[0][3] or 'base'
        labels = tu_labels(src, be0, trows[0][4], env)
        quals = source_quals(src)
        return [measure_row(r, labels, quals, env) for r in trows]
    with cf.ThreadPoolExecutor(max_workers=jobs) as ex:
        for k, res in enumerate(ex.map(do_tu, enumerate(sorted(todo.items())))):
            results.extend(res)
            if k % 10 == 0:
                print(f'  {k}/{len(todo)} TUs done', flush=True)
    json.dump(results, open(OUT, 'w', encoding='utf-8'), indent=1)
    print('outcomes:', dict(collections.Counter(r['outcome'] for r in results)))
    print('wrote', os.path.relpath(OUT, ROOT))


def apply(agent):
    res = json.load(open(OUT, encoding='utf-8'))
    con = sqlite3.connect(DB)
    held = con.execute("SELECT agent FROM claim WHERE target='status'").fetchone()
    if not held or held[0] != agent:
        raise SystemExit(f'REFUSED: python tools/lr2.py claim status --agent {agent}')
    n = collections.Counter()
    with con:
        for r in res:
            pc = int(r['pc'], 16)
            o = r['outcome']
            if o == 'NEAR-OK':
                con.execute("INSERT INTO match(pc,backend,skel_pct,cf_pct,verdict,tool,reason) VALUES(?,?,?,?,?,?,?)",
                            (pc, r['backend'], r['skel'], r['cf'], 'NEAR-OK', 'near_batch',
                             f"NEAR-OK policy 27.11.2026 (legacy re-measure): changed {r['changed']}/{r['og']} comp {r['comp']}"))
            elif o == 'BYTE':
                con.execute("INSERT INTO match(pc,backend,verdict,tool,reason) VALUES(?,?,?,?,?)",
                            (pc, r['backend'], 'BYTE-OK', 'near_batch', f"byte-identical (label {r['label']}); no golden yet - bless candidate"))
            elif o == 'REJECT':
                v = r.get('verdict') or 'FLOOR-NEAR-REJECT'
                con.execute("INSERT INTO match(pc,backend,skel_pct,cf_pct,verdict,tool,reason) VALUES(?,?,?,?,?,?,?)",
                            (pc, r.get('backend'), r.get('skel'), r.get('cf'), v, 'near_batch',
                             ('failed: ' + ', '.join(r['fails']) + (f" | {r['raw']}" if r.get('raw') else ''))[:400]))
                con.execute("UPDATE fn SET state='IDENTIFIED' WHERE pc=? AND state='REIMPLEMENTED'", (pc,))
            n[o] += 1
        con.execute("INSERT OR REPLACE INTO db_info VALUES('db_dirty','1')")
    print('applied:', dict(n), '-> run python tools/lr2db.py sync')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--measure', action='store_true'); ap.add_argument('--apply', action='store_true')
    ap.add_argument('-j', type=int, default=6); ap.add_argument('--agent', default='main')
    a = ap.parse_args()
    if a.measure:
        measure(a.j)
    if a.apply:
        apply(a.agent)


if __name__ == '__main__':
    main()
