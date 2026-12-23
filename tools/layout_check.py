"""layout_check.py - does each compiled source file have the LAYOUT of its retail .obj? (owner request 24.12.2026)

WHY. The byte gate compares one function at a time. It cannot see that the functions of a file stand in another order than in
retail, or that a file's variables have another order, size or content. This tool reads compiled objects only: it links
nothing, writes no exe and changes no source.

  python tools/layout_check.py                       summary of the whole tree (about 30 s)
  python tools/layout_check.py --file src/x/X.cpp    one file: functions against retail order, variables with addresses
  python tools/layout_check.py --sort-test [SRC ..]  sort the functions by retail address in a temporary copy, compile it and
                                                     compare every function (no SRC = every file that is out of order)
  python tools/layout_check.py --selftest
  options: --jobs N (default 6), --json OUT

HOW
  Functions  /O2 puts every function in a section of its own, aligned to 16, and the linker keeps the order of the sections. So
             alignment needs no check and the order in the source is what counts. A matched (DONE) function whose bytes fit
             exactly one function of the object is placed; the rest is counted as "not placed".
  Data       the address operands of placed functions give the retail address of each symbol. address - offset must be ONE
             value per .data/.rdata/.bss section; then initialised bytes are compared, address fields masked.
LIMITS
  Only rows of the file's main (backend, flags) variant are read. A section no matched function points into is "no address
  known", never "good". The order of .bss looks like the compiler's choice, not the declaration order: a different .bss order
  is a report, not proof of a wrong source. --sort-test proves only that the bytes survive; it is no order to edit a file.
Exit: 0 = the report ran, 1 = a selftest or --sort-test comparison failed, 2 = the check itself did not run."""
import argparse, bisect, collections, json, os, re, sqlite3, struct, sys, tempfile, time
from concurrent.futures import ProcessPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M
import reloc_target_check as R

COMDAT = 0x1000
BACKENDS = ('sp5', 'base', 'rtm', 'pack', 'pack5')
HEAD = re.compile(r'^(?![\s/#{}])[^;=]*?((?:\w+::)*~?\w+(?:\s*operator\s*\S+)?)\s*\(')


def variant(be, fl):
    """Old ledger rows carry "(unrecorded)" or nothing: those mean the defaults."""
    return (be if be in BACKENDS else 'sp5', fl if (fl or '').startswith('/') else M.DEFAULT_FLAGS)


def load(path, be, fl, inc=()):
    return M.coff_obj(open(M.compile_obj(path, be, fl, list(inc)), 'rb').read())


def rows_of(src=None):
    con = sqlite3.connect('file:%s?mode=ro' % R.DB.replace('\\', '/'), uri=True)
    out = collections.defaultdict(list)
    for s, pc, size, be, fl, state, name in con.execute(
            "select src,pc,size,backend,flags,state,ps2_name from fn where src like 'src/%' and pc is not null and size>0"):
        if (src is None or s == src) and os.path.exists(os.path.join(R.ROOT, s)):
            out[s].append((pc, size, variant(be, fl), state, name or ''))
    con.close()
    return out


def in_order(pcs):
    """Length of the longest run that already is in ascending order."""
    t = []
    for x in pcs:
        k = bisect.bisect_left(t, x)
        t[k:k + 1] = [x]
    return len(t)


# ---- reading one object -------------------------------------------------------------------------------------------------
def read_file(job):
    src, rows = job
    rows = [r for r in rows if r[3] == 'DONE']
    if not rows:
        return None
    be, fl = collections.Counter(r[2] for r in rows).most_common(1)[0][0]
    try:
        cf = load(os.path.join(R.ROOT, src), be, fl)
    except SystemExit as e:
        return dict(src=src, err=str(e)[:200] or 'compile failed')
    sec, sym = cf['sections'], {s['idx']: s for s in cf['symbols']}
    code, seen, unplaced = [], [], 0
    for pc, size, v, _st, _n in rows:
        hit = R.resolve(cf, pc, size) if v == (be, fl) else []
        if len(hit) != 1:
            unplaced += 1
            continue
        k, a, e, name = hit[0]
        code.append((k, a, pc, name))
        og, by = M.retail_read(pc, e - a), R.sec_bytes(cf, k)
        for r, si, t in sec[k - 1]['relocs']:
            if t == R.DIR32 and a <= r < e:
                q = sym[si]
                ad = (struct.unpack_from('<I', og, r - a)[0] - struct.unpack_from('<I', by, r)[0]) & 0xffffffff
                seen.append((q['name'], q['secnum'], q['value'], ad))
    data = []
    for s in sec:
        if s['chars'] & COMDAT or s['name'] not in ('.data', '.bss', '.rdata') or not s['rawsize']:
            continue
        names = sorted((q['value'], q['name']) for q in cf['symbols']
                       if q['secnum'] == s['idx'] and q['sclass'] in (2, 3) and q['name'] != s['name'])
        data.append(dict(idx=s['idx'], name=s['name'], size=s['rawsize'], syms=names,
                         hex=R.sec_bytes(cf, s['idx']).hex(), rel=[r for r, _s, _t in s['relocs']]))
    code.sort()
    return dict(src=src, code=[(pc, n) for _k, _a, pc, n in code], unplaced=unplaced, seen=seen, data=data)


def judge_section(s, seen, ext):
    """(verdict, {offset: addresses}, differing bytes or None)"""
    loc = collections.defaultdict(set)
    for _n, k, v, ad in seen:
        if k == s['idx']:
            loc[v].add(ad)
    for v, n in s['syms']:
        if n in ext:
            loc[v] |= ext[n]
    delta = {ad - v for v, x in loc.items() for ad in x}
    if not delta:
        return 'no address known', loc, None
    if len(delta) > 1:
        ks = sorted(loc)
        asc = all(min(loc[a]) < min(loc[b]) for a, b in zip(ks, ks[1:]))
        return ('same order, other distances' if asc else 'other order'), loc, None
    diff = None
    if s['hex']:
        a = bytearray.fromhex(s['hex'])
        og = M.retail_read(next(iter(delta)), len(a))
        if og is not None and len(og) == len(a):
            b = bytearray(og)
            for r in s['rel']:
                a[r:r + 4] = b[r:r + 4] = b'\0' * 4
            diff = sum(x != y for x, y in zip(a, b))
    return ('fits' if len(loc) > 1 else 'fits (one symbol)'), loc, diff


def collect(jobs, src=None):
    allrows = rows_of()
    todo = sorted(allrows.items(), key=lambda x: -os.path.getsize(os.path.join(R.ROOT, x[0])))
    with ProcessPoolExecutor(jobs) as p:
        res = [r for r in p.map(read_file, todo) if r]
    ext = collections.defaultdict(set)
    for r in res:
        for n, k, _v, ad in r.get('seen', ()):
            if k == 0:
                ext[n].add(ad)
    return res, ext


def report(res, ext):
    bad = [r for r in res if 'err' in r]
    good = [r for r in res if 'err' not in r]
    n = sum(len(r['code']) for r in good)
    late = sorted(((len(r['code']) - in_order([p for p, _ in r['code']]), len(r['code']), r['src']) for r in good), reverse=True)
    print(f"FUNCTIONS: {n} placed, {sum(r['unplaced'] for r in good)} DONE rows not placed. Files in retail order "
          f"{sum(x[0] == 0 for x in late)} of {len(good)}; functions out of order {sum(x[0] for x in late)}")
    for x in late[:15]:
        if x[0]:
            print(f'  {x[0]:3} of {x[1]:3}  {x[2]}')
    two = {k: v for k, v in ext.items() if len(v) > 1}
    print(f'NAMES used by several files: {len(ext)}, at more than one address: {len(two)}')
    for k, v in list(two.items())[:10]:
        print('  ', k, sorted(map(hex, v)))
    tab, notes = collections.defaultdict(collections.Counter), []
    for r in good:
        for s in r['data']:
            v, _l, d = judge_section(s, r['seen'], ext)
            tab[s['name']][v] += 1
            if d is not None:
                tab[s['name']]['content equal' if d == 0 else 'content differs'] += 1
                if d:
                    notes.append((s['name'], r['src'], f"{d} of {s['size']} bytes differ"))
    for k in sorted(tab):
        print(f'{k}: ' + ', '.join(f'{a} {b}' for a, b in sorted(tab[k].items())))
    for x in notes:
        print('  ', *x)
    for r in bad:
        print('NOT COMPILED', r['src'], r['err'])
    return 2 if bad else 0


def show(src, res, ext):
    r = next((x for x in res if x['src'] == src), None)
    if r is None or 'err' in r:
        print('no data for', src, (r or {}).get('err', '(no DONE row)'))
        return 2
    pcs = [p for p, _ in r['code']]
    print(f"{src}: {len(pcs)} functions placed, {r['unplaced']} not placed, {len(pcs) - in_order(pcs)} out of order")
    for i, (p, n) in enumerate(r['code']):
        print(f"  {p:#010x} {'  ' if i == 0 or p > pcs[i - 1] else '<-'} {n}")
    for s in r['data']:
        v, loc, d = judge_section(s, r['seen'], ext)
        print(f"{s['name']} {s['size']} bytes: {v}" + ('' if d is None else f', {d} bytes differ'))
        for off, n in s['syms']:
            print(f"  +{off:#06x} {'/'.join(map(hex, sorted(loc.get(off, ())))) or '-':10} {n}")
    return 0


# ---- sort test ----------------------------------------------------------------------------------------------------------
def split(text):
    """(lines, [(first, end, name)]) of the functions whose body opens and closes in column 0."""
    lines, out, i = text.split('\n'), [], 0
    while i < len(lines):
        if lines[i].rstrip() == '{':
            h = i - 1
            while h >= 0 and lines[h].strip() and not lines[h].startswith(('//', '}', '#', '*/', ' *')) \
                    and not lines[h].rstrip().endswith(';'):
                h -= 1
            h, e = h + 1, i
            while e < len(lines) and lines[e].rstrip() != '}':
                e += 1
            m = HEAD.match(lines[h]) if h < i else None
            if m and e < len(lines):
                s = h
                while s > 0 and lines[s - 1].startswith('//'):
                    s -= 1
                out.append((s, e + 1, m.group(1).replace(' ', '')))
                i = e + 1
                continue
        i += 1
    return lines, out


def functions(cf):
    """{label: (bytes without address fields, targets)}; numbers the compiler counts up ($S12, $L7) are neutral."""
    sym, out = {s['idx']: s for s in cf['symbols']}, {}
    for k, a, e, name in R.func_extents(cf):
        body, rel = bytearray(R.sec_bytes(cf, k)[a:e]), []
        for r, si, t in cf['sections'][k - 1]['relocs']:
            if a <= r < e:
                q = sym[si]['name']
                add = struct.unpack_from('<I', body, r - a)[0]
                body[r - a:r - a + 4] = b'\0' * 4
                own = q.startswith(('$', '.'))
                rel.append((r - a, t, '$' if own else re.sub(r'\$[A-Z]+\d+', '$N', q), 0 if own else add))
        out[name] = (bytes(body).rstrip(b'\x90'), tuple(rel))
    return out


def compare(a, b):
    """(functions whose code differs, whose targets differ, that are missing). $E = generated initialisers, numbered."""
    keep = [n for n in a if '$E' not in n]
    return ([n for n in keep if n in b and a[n][0] != b[n][0]],
            [n for n in keep if n in b and a[n][0] == b[n][0] and a[n][1] != b[n][1]], [n for n in keep if n not in b])


def sort_test(job):
    src, rows = job
    pcs = collections.defaultdict(list)
    for pc, _s, _v, _st, name in rows:
        pcs[name.split('(')[0].replace(' ', '')].append(pc)
    be, fl = collections.Counter(r[2] for r in rows).most_common(1)[0][0]
    path = os.path.join(R.ROOT, src)
    lines, fns = split(open(path, 'rb').read().decode('latin-1').replace('\r\n', '\n'))
    use, key, last, unknown = collections.Counter(f[2] for f in fns), [], 0, 0
    for _s, _e, n in fns:                         # a function without a clear address stays behind the one above it
        if use[n] == 1 and len(pcs.get(n, ())) == 1:
            last = pcs[n][0]
            key.append((last, 0))
        else:
            unknown += 1
            key.append((last, 1))
    order = sorted(range(len(fns)), key=lambda i: (key[i], i))
    out = dict(src=src, functions=len(fns), unknown=unknown, moved=sum(i != k for k, i in enumerate(order)))
    gaps, pos = [], 0
    for s, e, _n in fns:
        gaps.append(lines[pos:s])
        pos = e
    body = [lines[fns[i][0]:fns[i][1]] for i in order]
    text = {'plain': [x for g, z in zip(gaps, body) for x in g + z] + lines[pos:],
            'declarations first': [x for g in gaps for x in g] + [x for z in body for x in z + ['']] + lines[pos:]}
    try:
        base = functions(load(path, be, fl))
    except SystemExit:
        return dict(out, result='NOT COMPILED (unsorted)')
    with tempfile.TemporaryDirectory(prefix='layout_', ignore_cleanup_errors=True) as tmp:   # never inside src/
        for how, t in text.items():
            q = os.path.join(tmp, 'sort_' + os.path.basename(src))
            open(q, 'w', encoding='latin-1', newline='\n').write('\n'.join(t))
            try:
                new = functions(load(q, be, fl, [os.path.dirname(path)]))
            except SystemExit:
                continue
            code, target, gone = compare(base, new)
            same = not (code or target or gone)
            return dict(out, how=how, result='SAME' if same else 'DIFFERS', code=code, target=target, missing=gone)
    return dict(out, result='SORTED COPY DOES NOT COMPILE')


def selftest():
    bad = []

    def check(name, ok):
        print(('ok   ' if ok else 'FAIL ') + name)
        bad.extend([] if ok else [name])
    check('order: 3 of 4 in order', in_order([1, 3, 2, 4]) == 3 and in_order([1, 2, 3]) == 3 and in_order([]) == 0)
    A = 'extern int g; extern int h;\nint k = 7;\n// first\nint one()\n{\n    return g + 5;\n}\nint two(int a)\n{\n    return a * h;\n}\n'
    _l, f = split(A)
    check('split: two functions, comment kept with its function', [x[2] for x in f] == ['one', 'two'] and f[0][0] == 2)
    swapped = 'extern int g; extern int h;\nint k = 7;\nint two(int a)\n{\n    return a * h;\n}\nint one()\n{\n    return g + 5;\n}\n'
    with tempfile.TemporaryDirectory(prefix='layout_', ignore_cleanup_errors=True) as tmp:
        def build(name, text):
            q = os.path.join(tmp, name + '.cpp')
            open(q, 'w', newline='\n').write(text)
            cf = load(q, 'sp5', M.DEFAULT_FLAGS)
            return cf, functions(cf)
        ca, a = build('lt_a', A)
        _c, b = build('lt_b', swapped)
        check('every function is its own 16-aligned section',
              all(ca['sections'][k - 1]['chars'] & 0xF00000 == 0x500000 for k in ca['funcs_by_sec']) and len(ca['funcs_by_sec']) == 2)
        check('sorted copy with the same code: equal', compare(a, b) == ([], [], []))
        check('changed constant is found', len(compare(a, build('lt_c', A.replace('+ 5', '+ 6'))[1])[0]) == 1)
        check('changed target is found', len(compare(a, build('lt_d', A.replace('a * h', 'a * g'))[1])[1]) == 1)
        check('missing function is found', len(compare(a, build('lt_e', A[:A.index('int two')])[1])[2]) == 1)
    va = M.retail_section('.rdata')[0]
    og = M.retail_read(va, 8)
    sec = dict(idx=1, name='.rdata', size=8, syms=[(0, 'x'), (4, 'y')], hex=og.hex(), rel=[])
    check('data that fits', judge_section(sec, [('x', 1, 0, va), ('y', 1, 4, va + 4)], {})[::2] == ('fits', 0))
    check('changed data byte is found', judge_section(dict(sec, hex=(bytes([og[0] ^ 1]) + og[1:]).hex()), [('x', 1, 0, va)], {})[2] == 1)
    check('swapped variables are found', judge_section(sec, [('x', 1, 0, va + 4), ('y', 1, 4, va)], {})[0] == 'other order')
    check('nothing known is never "fits"', judge_section(sec, [], {})[0] == 'no address known')
    print('selftest', 'FAILED' if bad else 'OK')
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--file')
    ap.add_argument('--sort-test', nargs='*', metavar='SRC')
    ap.add_argument('--selftest', action='store_true')
    ap.add_argument('--jobs', type=int, default=6)
    ap.add_argument('--json')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    t = time.time()
    clean = lambda s: os.path.relpath(os.path.abspath(s), R.ROOT).replace('\\', '/')
    if a.sort_test:
        todo = [clean(s) for s in a.sort_test]
    else:
        res, ext = collect(a.jobs)
        if a.sort_test is None:
            if a.json:
                json.dump(res, open(a.json, 'w'))
            rc = show(clean(a.file), res, ext) if a.file else report(res, ext)
            print(f'{len(res)} files, {time.time() - t:.0f} s')
            return rc
        todo = [r['src'] for r in res if 'err' not in r and in_order([p for p, _ in r['code']]) < len(r['code'])]
    rows = rows_of()
    miss = [s for s in todo if s not in rows]
    if miss:
        print('no ledger rows for', *miss)
        return 2
    with ProcessPoolExecutor(a.jobs) as p:
        out = list(p.map(sort_test, [(s, rows[s]) for s in sorted(todo, key=lambda s: -os.path.getsize(os.path.join(R.ROOT, s)))]))
    if a.json:
        json.dump(out, open(a.json, 'w'))
    for r in sorted(out, key=lambda r: (r['result'], r['src'])):
        more = '' if r['result'] != 'DIFFERS' else f": code {len(r['code'])}, targets {len(r['target'])}, missing {len(r['missing'])} {(r['code'] + r['target'] + r['missing'])[:2]}"
        print(f"{r['result']:28} {r['src']}  moved {r['moved']} of {r['functions']}, no clear address {r['unknown']}{more}")
    print('SORT TEST', dict(collections.Counter(r['result'] for r in out)), f'{time.time() - t:.0f} s')
    return 0 if all(r['result'] == 'SAME' for r in out) else 1


if __name__ == '__main__':
    sys.exit(main())
