"""check_link.py - check-only link of the whole src/ tree (owner ruling 22.12.2026).

Finds what a per-function byte match cannot: duplicate definitions, unresolved symbols, and symbols that are referenced
under one type but defined under another. The image is NEVER kept or run: without /FORCE link.exe writes none while a
symbol is unresolved, and one that does appear is deleted.

  python tools/check_link.py [--json OUT] [--backend sp5] [--jobs 5] [--all]
  python tools/check_link.py --selftest

Exit: 0 = compiled, no duplicate definitions (unresolved and type conflicts are reported, not failed);
1 = a file does not compile or a symbol is defined twice; 2 = the check itself did not run."""
import argparse, collections, glob, json, os, re, shutil, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
import build_link as B
import match_function_2 as M
import vendor_libs

SYSLIBS = ('LIBCMT', 'OLDNAMES', 'OLEAUT32', 'KERNEL32', 'USER32', 'GDI32', 'ADVAPI32', 'WINMM', 'OLE32', 'SHELL32', 'UUID')
DXLIBS = ('d3d8', 'd3dx8', 'dinput8', 'dxguid', 'dsound', 'strmiids', 'quartz')
SHFOLDER = os.path.join(M.ROOT, 'docs', 'reference', 'psdk-feb2001', 'lib', 'SHFOLDER.LIB')


def compile_all(srcs, backend, work, jobs):
    """Objects are numbered: two sources share a basename, and compile_obj names the object after the source."""
    M.toolchain_bin(backend)

    def one(it):
        i, s = it
        try:
            o = M.compile_obj(s, backend, M.DEFAULT_FLAGS, [os.path.dirname(s)], work_dir=os.path.join(work, str(i)))
        except SystemExit as e:
            return s, None, str(e)
        n = os.path.join(work, f'{i:03d}_{os.path.basename(o)}')
        os.replace(o, n)
        return s, n, None
    with ThreadPoolExecutor(jobs) as ex:
        return list(ex.map(one, enumerate(srcs)))


def defined(objs):
    """{name before '@@': {decorated definitions}}"""
    out = collections.defaultdict(set)
    for o in objs:
        syms = M.coff_obj(o)['symbols']
        for s in syms:
            if s['secnum'] > 0 and s['name'].startswith('?') and not s['name'].startswith('??_'):
                out[s['name'].split('@@')[0]].add(s['name'])
    return out


def conflict_kind(want, have):
    key = lambda n: re.sub(r'(?<=[AP])[UV](?=\w+@)', 'U', n)          # struct X and class X mangle as U and V
    if any(key(want) == key(h) for h in have):
        return 'struct/class'
    if all('@@W' in h for h in have):
        return 'only the this-adjusting thunk is defined'
    return 'type or overload'


def check(srcs, backend, jobs, libs=True):
    work = tempfile.mkdtemp(prefix='check_link_', dir=M.CACHE)
    try:
        entry = os.path.join(work, '_entry.cpp')
        with open(entry, 'w') as f:
            f.write('extern "C" void LinkTestEntry() { }\n' if libs else B.ENTRY_SRC)      # LIBCMT brings its own _fltused
        res = compile_all(list(srcs) + [entry], backend, work, jobs)
        objs = [o for _, o, _ in res if o]
        lib = [os.path.join(M.SP6_LIB, x + '.LIB') for x in SYSLIBS] + [os.path.join(M.DX8, 'lib', x + '.lib') for x in DXLIBS] + [SHFOLDER]
        # the third-party sources ATD linked, unchanged (docs/ai/third-party.md)
        lib += [x for x in map(vendor_libs.build, vendor_libs.LIBS) if x] if libs else []
        lib = [x for x in lib if os.path.exists(x)] if libs else []
        rsp, img = os.path.join(work, 'link.rsp'), os.path.join(work, 'check.exe')
        with open(rsp, 'w') as f:
            f.write('\n'.join(['/NOLOGO', '/NODEFAULTLIB', '/OUT:check.exe']
                              # the game starts at the WinMainCRTStartup of LIBCMT
                              + (['/SUBSYSTEM:WINDOWS'] if libs else ['/ENTRY:LinkTestEntry', '/SUBSYSTEM:CONSOLE'])
                              + [f'"{os.path.normpath(x)}"' for x in objs + lib]))
        binp = M.toolchain_bin(backend)
        r = M.run([os.path.join(binp, 'LINK.EXE'), '@' + rsp], cwd=work,
                  env=dict(os.environ, PATH=binp + os.pathsep + os.environ.get('PATH', ''), LIB=M.SP6_LIB))
        text = r.stdout + r.stderr
        refs, _, dups, fatals = B.parse_link_text(text)
        linked = os.path.exists(img)
        # DInputGuids.cpp defines the DirectInput GUIDs itself (INITGUID); dxguid.lib is linked for the other GUIDs and
        # brings the same ones again. Only that library clash is left out below.
        fatals = [f for f in fatals if 'LNK1120' not in f and 'LNK1169' not in f]
        defs = defined(objs)
        conf = [dict(symbol=d, kind=conflict_kind(d, defs[d.split('@@')[0]]), defined=sorted(defs[d.split('@@')[0]]),
                     refs=sorted(v)) for (_, d), v in sorted(refs.items()) if d.startswith('?') and d.split('@@')[0] in defs]
        return dict(files=len(srcs), failed=[(s, e) for s, o, e in res if not o], unresolved=[
            dict(name=u, symbol=d, refs=sorted(v)) for (u, d), v in sorted(refs.items())],
            duplicates=[dict(symbol=k, refs=sorted(v)) for k, v in sorted(dups.items())
            if v != {'dxguid.lib(dxguid.obj)'}], conflicts=conf, fatal=fatals,
            ran=linked or bool(refs or dups), text=text[-400:])
    finally:
        shutil.rmtree(work, ignore_errors=True)


def selftest():
    d = tempfile.mkdtemp(prefix='check_link_st_', dir=M.CACHE)
    try:
        def put(n, t):
            p = os.path.join(d, n)
            with open(p, 'w') as f:
                f.write(t)
            return p
        a = put('a.cpp', 'struct T { int v; };\nstruct H { static H *self(); };\nH *H::self() { return 0; }\nint twice(int x) { return x; }\nT *get(int) { static T t; return &t; }\nvoid say(const char *, ...) {}\n')
        b = put('b.cpp', 'class T;\nclass H { public: static H *self(); };\nH *h() { return H::self(); }\nT *get(int);\nvoid say(const char *);\nint gone();\nint use() { say("x"); return get(1) != 0 ? gone() : 0; }\n')
        c = put('c.cpp', 'int twice(int x) { return x; }\n')
        bad = check([a, b, c], 'sp5', 2, libs=False)
        ok = check([a], 'sp5', 1, libs=False)
        broken = check([a, put('e.cpp', 'int x = ;\n')], 'sp5', 2, libs=False)
        kinds = {x['symbol'].split('@@')[0]: x['kind'] for x in bad['conflicts']}
        T = [('duplicate definition found', len(bad['duplicates']) == 1), ('missing symbol found', any('gone' in x['symbol'] for x in bad['unresolved'])),
             ('struct/class conflict named', kinds.get('?get') == 'struct/class'), ('struct/class back-reference named', kinds.get('?self@H') == 'struct/class'), ('type conflict named', kinds.get('?say') == 'type or overload'),
             ('missing symbol is not a conflict', '?gone' not in kinds), ('clean input is clean', ok['ran'] and not (ok['duplicates'] or ok['unresolved'] or ok['failed'])),
             ('compile failure reported', len(broken['failed']) == 1)]
    finally:
        shutil.rmtree(d, ignore_errors=True)
    for n, v in T:
        print('  ok  ' if v else '  FAIL', n)
    return 0 if all(v for _, v in T) else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--json'), ap.add_argument('--backend', default='sp5'), ap.add_argument('--jobs', type=int, default=5)
    ap.add_argument('--all', action='store_true', help='list every unresolved symbol'), ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    os.makedirs(M.CACHE, exist_ok=True)
    if a.selftest:
        return selftest()
    r = check(sorted(glob.glob(os.path.join(M.ROOT, 'src', '**', '*.cpp'), recursive=True)), a.backend, a.jobs)
    if a.json:
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump(r, f, indent=1)
    if not r['ran'] or r['fatal']:
        print('CHECK LINK DID NOT RUN:', r['fatal'] or r['text'])
        return 2
    for s, e in r['failed']:
        print('  COMPILE FAIL', os.path.relpath(s, M.ROOT), (e or '')[:200])
    for x in r['duplicates']:
        print('  DUPLICATE   ', x['symbol'], 'also in', ', '.join(x['refs']))
    for x in r['conflicts']:
        print(f"  CONFLICT     [{x['kind']}] {x['symbol']}\n      defined as {' | '.join(x['defined'][:3])}\n      wanted by  {', '.join(x['refs'][:4])}")
    if a.all:
        for x in r['unresolved']:
            print('  UNRESOLVED  ', x['name'], '<-', ', '.join(x['refs'][:4]))
    bad = bool(r['failed'] or r['duplicates'])
    print(f"CHECK LINK {'FAIL' if bad else 'OK'}: {r['files']} files, {len(r['failed'])} compile failures, {len(r['duplicates'])} duplicate "
          f"definitions, {len(r['conflicts'])} type conflicts, {len(r['unresolved'])} unresolved. No image kept.")
    return int(bad)


if __name__ == '__main__':
    raise SystemExit(main())
