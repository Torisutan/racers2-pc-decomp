"""pc_size audit: find status.json entries whose recorded pc_size does not cover the whole function.

Self-verifying, no guessing: for each golden we already know is byte-identical on the recorded slice,
take our COMPILED function's instructions BEYOND that slice and check that the OG really contains the
same bytes at the same addresses. If it does, the recorded size is short by exactly that many bytes and
the true size is proven from the binary. If it does not, report UNCLEAR and leave it alone.

Also reports the opposite defect (recorded size runs PAST the end of our function).

RESUMABLE: appends one JSON line per golden to pcsize_rows.jsonl and one {"_dir": ...} marker per
finished directory, so a kill loses at most one directory. Re-running skips finished directories.
"""
import json, io, os, sys

sys.path.insert(0, 'tools')
import match_function_2 as M
import verify_tu as V

INC = ['C:/Games/decompLR2.rep/include']
HERE = os.path.dirname(os.path.abspath(__file__))
ROWS = os.path.join(HERE, 'pcsize_rows.jsonl')


def golden_index_full():
    idx = {}
    p = os.path.join(M.ROOT, 'docs', 'evidence', '_audit', 'status.json')
    for a, r in json.load(io.open(p, encoding='utf-8'))['functions'].items():
        g = r.get('golden')
        if g:
            idx[g.replace('\\', '/').lower()] = {'va': r.get('pc_addr'), 'size': r.get('pc_size'),
                                                 'key': a}
    return idx


def nbytes(triples):
    return sum(len(b) // 2 for _a, b, _t in triples)


def main():
    try:
        sys.stdout.reconfigure(line_buffering=True)
    except Exception:
        pass
    done_dirs = set()
    if os.path.exists(ROWS):
        for ln in io.open(ROWS, encoding='utf-8'):
            ln = ln.strip()
            if ln:
                r = json.loads(ln)
                if '_dir' in r:
                    done_dirs.add(r['_dir'])
    out = io.open(ROWS, 'a', encoding='utf-8')

    og_lines = M.og_disasm_cached()
    gidx = golden_index_full()
    dirs = []
    for root, _d, files in os.walk(os.path.join(M.ROOT, 'src')):
        if os.path.basename(root) == 'goldens' and any(f.endswith('.match') for f in files):
            dirs.append(os.path.dirname(root))
    dirs.sort()

    for di, d in enumerate(dirs):
        rel = os.path.relpath(d, M.ROOT).replace('\\', '/')
        if rel in done_dirs:
            continue
        print(f'[{di + 1}/{len(dirs)}] {rel}')
        srcs = sorted(os.path.join(d, f) for f in os.listdir(d) if f.endswith(('.cpp', '.c')))
        pool, legacy = {}, {}
        for s in srcs:
            for be, fl in V.variants_for(s):
                try:
                    lines = M.disasm(M.compile_obj(s, be, fl, INC), be)
                except SystemExit:
                    continue
                for label, tr in V.split_obj_funcs(lines).items():
                    key = (s, be, fl, label)
                    pool[key] = tr
                    legacy[key] = M.skels_legacy(tr)
        for s in srcs:
            for g in V.goldens_for(s):
                rp = os.path.relpath(g, M.ROOT).replace('\\', '/')
                info = gidx.get(rp.lower())
                if not info or not info.get('va') or not info.get('size'):
                    continue
                va, size = int(info['va'], 16), int(info['size'], 16)
                try:
                    slice_tr = M.extract_va_range(og_lines, va, size)
                except SystemExit:
                    continue
                og_legacy = M.skels_legacy(slice_tr)
                cands = [k for k in pool if legacy[k][:len(og_legacy)] == og_legacy]
                hit = None
                for k in cands:
                    ours = M.normalize_all(pool[k][:len(slice_tr)])
                    if V.strict_verdict(M.normalize_all(slice_tr), ours)[0] == 'BYTE-OK':
                        hit = k
                        break
                if not hit:
                    continue
                full = pool[hit]
                row = {'golden': rp, 'va': info['va'], 'cur': info['size'], 'key': info['key'],
                       'src': hit[0].replace('\\', '/'), 'backend': hit[1], 'flags': hit[2],
                       'func': hit[3]}
                if len(full) == len(slice_tr):
                    row['verdict'] = 'EXACT'
                elif len(full) < len(slice_tr):
                    row['verdict'] = 'LONG'
                    row['ours_bytes'] = hex(nbytes(full))
                else:
                    extra = full[len(slice_tr):]
                    true_size = size + nbytes(extra)
                    row['tail'] = ' ; '.join(t for _a, _b, t in extra)[:90]
                    try:
                        og_ext = M.extract_va_range(og_lines, va, true_size)
                    except SystemExit:
                        row['verdict'] = 'UNCLEAR'
                        row['why'] = 'no OG slice at extended size'
                        og_ext = None
                    if og_ext is not None:
                        if len(og_ext) != len(full):
                            row['verdict'] = 'UNCLEAR'
                            row['why'] = f'OG ext {len(og_ext)} insns vs ours {len(full)}'
                        else:
                            v = V.strict_verdict(M.normalize_all(og_ext), M.normalize_all(full))[0]
                            if v == 'BYTE-OK':
                                row['verdict'] = 'SHORT'
                                row['true'] = hex(true_size)
                            else:
                                row['verdict'] = 'UNCLEAR'
                                row['why'] = f'extended slice {v}'
                out.write(json.dumps(row) + '\n')
        out.write(json.dumps({'_dir': rel}) + '\n')
        out.flush()
    out.close()
    print('ALL DIRS DONE')


main()
