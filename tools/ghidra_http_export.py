#!/usr/bin/env python3
"""ghidra_http_export.py - export one Ghidra program to the LR2 index JSONL format via the local
ghidra-mcp HTTP API (127.0.0.1:8089), WITHOUT routing data through an LLM context and without
needing GHIDRA_MCP_ALLOW_SCRIPTS. Read-only against the program.

  python tools/ghidra_http_export.py --program "LEGO Racers 2.exe" --side pc  --out scratch/ghidra_export
  python tools/ghidra_http_export.py --program "SLES_504.43"       --side ps2 --out scratch/ghidra_export
  python tools/lr2db.py import-ghidra scratch/ghidra_export pc

Writes <side>_func.jsonl / _call.jsonl / _str.jsonl / _data.jsonl (same schema as
ghidra_scripts/LR2ExportIndex.java). Call edges carry no call-site address (site=null) - the
callee list endpoint does not expose it.
"""
import argparse, bisect, json, os, sys, time, urllib.parse, urllib.request

BASE = os.environ.get('GHIDRA_MCP_URL', 'http://127.0.0.1:8089/')


def get(ep, program, **kw):
    kw['program'] = program
    url = BASE + ep + '?' + urllib.parse.urlencode(kw)
    for attempt in range(4):
        try:
            with urllib.request.urlopen(url, timeout=300) as r:
                j = json.loads(r.read().decode('utf-8', 'replace'))
            if isinstance(j, dict) and 'error' in j and len(j) <= 2:
                raise RuntimeError(f'{ep}: {j["error"]}')
            return j
        except (OSError, json.JSONDecodeError) as e:
            if attempt == 3:
                raise
            time.sleep(2 * (attempt + 1))


def paged(ep, program, key, page=500, **kw):
    off = 0
    while True:
        j = get(ep, program, offset=off, limit=page, **kw)
        items = j.get(key) or []
        yield from items
        off += len(items)
        if not items or off >= j.get('total', 0):
            break


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--program', required=True)
    ap.add_argument('--side', required=True, choices=['pc', 'ps2'])
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    P, S = a.program, a.side
    w = lambda name: open(os.path.join(a.out, f'{S}_{name}.jsonl'), 'w', encoding='utf-8', newline='\n')

    # 1) function list
    funcs = [f for f in paged('find_functions', P, 'functions') if not f.get('is_external')]
    print(f'{P}: {len(funcs)} functions', file=sys.stderr)

    # 2) extents + callees, 20 per bulk call
    ranges, n_call = [], 0
    with w('func') as wf, w('call') as wc:
        for i in range(0, len(funcs), 20):
            chunk = funcs[i:i + 20]
            refs = ','.join('0x' + f['address'] for f in chunk)
            j = get('get_functions', P, functions=refs, fields='entry_point,body_start,body_end,callees')
            fm = j.get('functions', {})
            for f in chunk:
                d = fm.get('0x' + f['address']) or {}
                a0 = int(f['address'], 16)
                size = d.get('size')
                if size is None and d.get('body_end'):
                    size = int(d['body_end'], 16) - a0 + 1
                wf.write(json.dumps({'a': a0, 's': size, 'n': d.get('name', f['name']),
                                     't': 1 if f.get('is_thunk') else 0}) + '\n')
                if d.get('body_start') and d.get('body_end'):
                    ranges.append((int(d['body_start'], 16), int(d['body_end'], 16), a0))
                for c in d.get('callees') or []:
                    try:
                        wc.write(json.dumps({'f': a0, 't': int(c['address'], 16), 'at': None}) + '\n')
                        n_call += 1
                    except (KeyError, ValueError):
                        pass
            if i % 1000 == 0:
                print(f'  funcs {i}/{len(funcs)}', file=sys.stderr)
    ranges.sort()
    starts = [r[0] for r in ranges]

    def owner(addr):
        k = bisect.bisect_right(starts, addr) - 1
        return ranges[k][2] if k >= 0 and ranges[k][0] <= addr <= ranges[k][1] else None

    # 3) strings + who references them
    strs = list(paged('list_strings', P, 'strings'))
    n_str = 0
    with w('str') as ws:
        for i in range(0, len(strs), 50):
            chunk = strs[i:i + 50]
            j = get('get_xrefs_to', P, addresses=','.join('0x' + s['address'] for s in chunk), limit=200)
            res = j.get('results') or j.get('references_by_address') or j.get('xrefs') or {}
            if not res and 'references' in j and len(chunk) == 1:
                res = {'0x' + chunk[0]['address']: j}
            for s in chunk:
                ent = res.get('0x' + s['address']) or res.get(s['address']) or {}
                seen = set()
                for r in (ent.get('references') if isinstance(ent, dict) else ent) or []:
                    try:
                        fa = owner(int(r['from_address'], 16))
                    except (KeyError, ValueError):
                        continue
                    if fa is not None and fa not in seen:
                        seen.add(fa)
                        ws.write(json.dumps({'f': fa, 'sa': int(s['address'], 16),
                                             'x': (s.get('value') or '')[:300]}, ensure_ascii=False) + '\n')
                        n_str += 1

    # 4) data items (defined + xref'd undefined)
    n_data = 0
    with w('data') as wd:
        for item in paged('list_data_items_by_xrefs', P, 'data_items', filter='all', type_filter='all'):
            try:
                sz = str(item.get('size') or '').split()[0] if item.get('size') else None
                wd.write(json.dumps({'a': int(item['address'], 16), 's': int(sz) if sz and sz.isdigit() else None,
                                     'b': None, 'ty': item.get('type'), 'n': item.get('name'),
                                     'x': item.get('xref_count')}, ensure_ascii=False) + '\n')
                n_data += 1
            except (KeyError, ValueError, TypeError):
                pass
    print(json.dumps({'program': P, 'funcs': len(funcs), 'calls': n_call, 'strrefs': n_str,
                      'strings': len(strs), 'data': n_data}))


if __name__ == '__main__':
    main()
