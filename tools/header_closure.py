"""Compute the MEASURED transitive closure of a header edit: every src/*.cpp that reaches the given
headers through any chain of #include. Emits the --src argument list for audit_bytematch.py.

Usage: header_closure.py [--strict-case] BonusVortex.h GoldenBrick.h

CASE HANDLING. include/ is matched with WINDOWS FILESYSTEM SEMANTICS -- case-insensitive, resolved to
the ON-DISK name -- because that is what cl.exe does, so that is what a re-gate closure must do.
Before 2026-10-17 (hk-fix-header-closure-case-sensitivity, hc1) BOTH levels were case-SENSITIVE -- the
queue premise that only the src level was, is REFUTED by measurement: a seed of GenMobile.h /
RenderObject.h / HUD.h gained 2 extra tainted headers (BattleManager.h, BonusGames.h) only once the
HEADER graph folded case, which is only possible if it had not folded before. So a TU writing
`#include "Hud.h"` against the on-disk `HUD.h` was silently DROPPED at the src level, and headers
reaching HUD.h through `Hud.h` were dropped from the graph too: `header_closure.py Renderer.h` reported
109 TUs and omitted src/hud/HudPositions.cpp, whose :14 is literally that spelling, and
`header_closure.py HUD.h` reported 0 TUs when the real closure is 15.
An under-count here is dangerous because a tainted TU then never gets re-gated. Every case-folded
#include this tool accepts is now REPORTED at the end, so the fold is visible rather than implicit.
--strict-case restores the old case-SENSITIVE behaviour; it exists only as a negative control.

Exit codes: 0 ok, 2 no seeds given / a seed that is not an on-disk header. A bad seed used to yield a
silent 1-TU closure, which is worse than refusing.
"""
import os, re, io, sys
sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='ascii', errors='replace')

ROOT = r"C:\Games\decompLR2.rep"
INC = os.path.join(ROOT, 'include')
SRC = os.path.join(ROOT, 'src')
PAT = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)


def includes(path):
    try:
        t = open(path, 'rb').read().decode('utf-8', 'replace')
    except OSError:
        return []
    return [os.path.basename(h) for h in PAT.findall(t)]


def fold_map(hdrs):
    """lower spelling -> the on-disk name. Returns (fold, ambiguous). Two on-disk names that differ
    only by case would make every fold of that name ambiguous; on a case-insensitive volume that
    cannot happen, but the tool checks instead of assuming."""
    seen = {}
    for h in sorted(hdrs):
        seen.setdefault(h.lower(), []).append(h)
    amb = dict((k, v) for k, v in seen.items() if len(v) > 1)
    return dict((k, v[0]) for k, v in seen.items()), amb


def main(argv):
    strict = '--strict-case' in argv
    seed_arg = [a for a in argv if not a.startswith('-')]
    if not seed_arg:
        print(__doc__)
        return 2

    hdrs = {f for f in os.listdir(INC) if f.endswith('.h')}
    fold, amb = fold_map(hdrs)
    if amb:
        print('ERROR: include/ holds names differing only by case: %s'
              % '; '.join('%s -> %s' % (k, '/'.join(v)) for k, v in sorted(amb.items())))
        print('A case-insensitive match would be ambiguous. Refusing rather than guessing.')
        return 2

    folded = {}

    def record(site, spelling, canon):
        if spelling != canon:
            folded.setdefault((canon, spelling), set()).add(site)

    def resolve(spelling):
        """The on-disk header this spelling names, or None if it is not a header in include/.
        Exact case wins first, so an exact spelling is never counted as a fold."""
        if spelling in hdrs:
            return spelling
        if strict:
            return None
        return fold.get(spelling.lower())

    # Resolve the seeds against the real directory names before anything else.
    seeds = set()
    for s in seed_arg:
        b = os.path.basename(s)
        canon = resolve(b)
        if canon is None:
            print('ERROR: %s is not a header in include/ (case-insensitive match failed too)' % b)
            print('include/ has %d headers. A wrong seed silently gives a 1-TU closure -- refusing.' % len(hdrs))
            return 2
        record('seed', b, canon)
        seeds.add(canon)

    # Grow the header set: any header that includes a header already in the set joins it.
    hinc = {}
    for h in hdrs:
        s = set()
        for sp in includes(os.path.join(INC, h)):
            canon = resolve(sp)
            if canon is None:
                continue
            s.add(canon)
            record('include/' + h, sp, canon)
        hinc[h] = s

    tainted = set(seeds)
    changed = True
    while changed:
        changed = False
        for h in hdrs:
            if h not in tainted and (hinc[h] & tainted):
                tainted.add(h)
                changed = True

    srcs = []
    for dp, _, fs in os.walk(SRC):
        for f in fs:
            if not f.endswith('.cpp'):
                continue
            p = os.path.join(dp, f)
            rel = os.path.relpath(p, ROOT).replace('\\', '/')
            hit = False
            for sp in includes(p):
                canon = resolve(sp)
                if canon is None:
                    continue
                record(rel, sp, canon)
                if canon in tainted:
                    hit = True
            if hit:
                srcs.append(rel)
    srcs.sort()

    print('tainted headers (%d): %s' % (len(tainted), ' '.join(sorted(tainted))))
    print('CLOSURE: %d TUs' % len(srcs))
    print(' '.join('--src ' + s for s in srcs))
    if strict:
        print('CASE MODE: STRICT -- case-SENSITIVE (legacy behaviour; negative control only)')
    else:
        print('CASE MODE: WINDOWS -- case-INSENSITIVE, every spelling resolved to its on-disk name')
    if folded:
        sites = sum(len(v) for v in folded.values())
        print('CASE-FOLDED INCLUDES ACCEPTED: %d spelling(s) over %d site(s)' % (len(folded), sites))
        for (canon, spelling), ss in sorted(folded.items()):
            print('  %s <- "#include \"%s\""  [%d site(s)]: %s'
                  % (canon, spelling, len(ss), ' '.join(sorted(ss))))
    else:
        print('CASE-FOLDED INCLUDES ACCEPTED: 0 (every #include spelling equals its on-disk name)')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
