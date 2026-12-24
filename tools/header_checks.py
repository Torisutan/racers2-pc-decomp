"""header_checks.py - run the size and offset checks (LR2_CHECK) of the headers and sources.

The checks are ours, not ATD's, and VC6 orders some equal-cost loads by a running symbol number. So LR2_CHECK is empty in every
build that is compared with retail, and this tool compiles the whole tree once more with /DLR2_LAYOUT_CHECKS (syntax only).
Part of the gate (audit_parallel.py).

  python tools/header_checks.py              all sources, plus every checked header that no source includes
  python tools/header_checks.py --selftest   a wrong size must fail, a right one must pass
Exit: 0 = every check holds, 1 = a check or a compile failed, 2 = nothing was checked."""
import argparse, glob, os, re, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M

INC = os.path.join(M.ROOT, 'include')
USE = re.compile(r'(?m)^\s*LR2_CHECK\(')


def read(path):
    with open(path, encoding='latin-1') as f:
        return f.read()


def syntax(path, work):
    """The error lines of one file with the checks on."""
    binp = M.toolchain_bin('sp5')
    env = dict(os.environ, PATH=binp + os.pathsep + os.environ.get('PATH', ''), INCLUDE=M._include_path([]))
    r = M.run([os.path.join(binp, 'CL.EXE'), *M.DEFAULT_FLAGS.split(), '/Zs', '/DLR2_LAYOUT_CHECKS', path], cwd=work, env=env)
    lines = [l.strip() for l in (r.stdout + r.stderr).splitlines() if re.search(r'error [A-Z]\d+', l)]
    return lines or (['exit code %d without a message' % r.returncode] if r.returncode else [])


def includes(path, seen):
    """Project headers a file pulls in, by text."""
    for name in re.findall(r'(?m)^\s*#\s*include\s+"([^"]+)"', read(path)):
        h = os.path.join(INC, name)
        if name not in seen and os.path.exists(h):
            seen.add(name)
            includes(h, seen)
    return seen


def check(srcs, jobs):
    with tempfile.TemporaryDirectory(prefix='lr2_hdrchk_') as work, ThreadPoolExecutor(jobs) as ex:
        reached = set()
        for s in srcs:
            includes(s, reached)
        checked = {os.path.basename(h) for h in glob.glob(os.path.join(INC, '*.h')) if USE.search(read(h))}
        alone = sorted(checked - reached)
        for h in alone:
            with open(os.path.join(work, h + '.cpp'), 'w') as f:
                f.write('#include "%s"\n' % h)
        files = list(srcs) + [os.path.join(work, h + '.cpp') for h in alone]
        bad = [(f, e) for f, e in zip(files, ex.map(lambda p: syntax(p, work), files)) if e]
    return len(files), sum(len(USE.findall(read(os.path.join(INC, h)))) for h in checked) + sum(len(USE.findall(read(s))) for s in srcs), bad


def selftest():
    with tempfile.TemporaryDirectory(prefix='lr2_hdrchk_') as work:
        out = []
        for size in (4, 8):
            p = os.path.join(work, 'probe%d.cpp' % size)
            with open(p, 'w') as f:
                f.write('#include "LayoutCheck.h"\nstruct probe { int value; };\nLR2_CHECK(sizeof(probe) == %d);\n' % size)
            out.append(bool(syntax(p, work)))
    ok = out == [False, True]
    print('header_checks selftest:', 'PASS' if ok else 'FAIL %s' % out)
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--jobs', type=int, default=6)
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    srcs = sorted(glob.glob(os.path.join(M.ROOT, 'src', '**', '*.cpp'), recursive=True))
    files, checks, bad = check(srcs, a.jobs)
    for f, errors in bad:
        print('CHECK-FAIL', os.path.relpath(f, M.ROOT) if f.startswith(M.ROOT) else os.path.basename(f), *errors[:3], sep='\n    ')
    if not checks:
        print('HEADER CHECKS: nothing was checked')
        return 2
    print('HEADER CHECKS: %s, %d checks in %d compiled files, %d files failed' % ('FAIL' if bad else 'PASS', checks, files, len(bad)))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
