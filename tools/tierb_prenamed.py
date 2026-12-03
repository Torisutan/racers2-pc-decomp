"""Find TIER B candidates whose address is ALREADY NAMED somewhere in include/ or src/.

WHY (mass-pivot iteration 54/55). Tier B rows come from the census with no PS2 name, and their documented
cost is the identify-then-body-confirm step. But a large share were ALREADY named in an earlier session
as declared-only callees while reconstructing their CALLERS — the name is sitting in a header comment and
`medium_worklist` cannot see it. Iteration 54's pick (0x004c26e0 = cSkeleton::HeadOverride, named in
include/Skeleton.h) byte-matched FIRST TRY with zero identification work.

This scans the Tier B queue and reports which addresses already appear in the tree, with the line that
mentions them, so the cheap ones can be taken first.

USAGE
    python tools/tierb_prenamed.py            # default: Tier B <= 210B
    python tools/tierb_prenamed.py --max 320  # widen the size cap
"""
import os, re, sys, subprocess

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import medium_worklist as W

SEARCH_DIRS = ('include', 'src')


def tree_lines():
    """(path, lineno, text) for every line in include/ and src/ — read once, scanned in memory."""
    out = []
    for d in SEARCH_DIRS:
        for root, _dirs, files in os.walk(d):
            if 'goldens' in root.replace('\\', '/').split('/'):
                continue
            for fn in files:
                if not fn.endswith(('.h', '.cpp')):
                    continue
                p = os.path.join(root, fn)
                try:
                    with open(p, encoding='utf-8', errors='replace') as fh:
                        for i, ln in enumerate(fh, 1):
                            out.append((p, i, ln.rstrip('\n')))
                except OSError:
                    pass
    return out


def main():
    cap = 210
    if '--max' in sys.argv:
        cap = int(sys.argv[sys.argv.index('--max') + 1])

    rows = W.wide_candidates(cap)
    rows = [r for r in rows if r['in_span'] and 129 <= r['pc_size'] <= 512]
    lines = tree_lines()

    hits, misses = [], 0
    for r in rows:
        a = int(str(r['pc_addr']), 16)
        # match 0x004c26e0 / 004c26e0 / 4c26e0, case-insensitive
        pat = re.compile(r'(?:0x0*|\b0*)%x\b' % a, re.I)
        found = [(p, i, t.strip()) for p, i, t in lines if pat.search(t)]
        if found:
            hits.append((r, found[0]))
        else:
            misses += 1

    print('%d Tier B rows (in-span, %d-%dB): %d ALREADY NAMED in the tree, %d need identification.\n'
          % (len(rows), 129, cap, len(hits), misses))
    print('%-12s %5s  %s' % ('addr', 'size', 'where it is already named'))
    for r, (p, i, t) in hits:
        print('%-12s %5d  %s:%d  %s' % (r['pc_addr'], r['pc_size'], p.replace('\\', '/'), i, t[:96]))
    if hits:
        print('\nThese cost NO identification work — screen with tools/screen_vein.py, then decompile + '
              'body-confirm against the PS2 twin as usual.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
