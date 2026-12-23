#!/usr/bin/env python
"""A translation unit's PC address range, its gaps, and whether the range is TRUSTWORTHY.

WHY (t1015). t1012-t1014 closed four TUs with an argument from CAPACITY: the destructor is
0x88 or 0xb0, the compiland's non-padding gaps are all smaller than that, therefore no
out-of-line body can exist and the PC form must be the shared ??_G. That argument is only as
good as the RANGE, and a range derived from rowed rows can fail in two opposite ways:

  * TOO MANY ROWS -- t1012's Wheel query matched a substring against the wrong field and
    returned 3129 rows spanning most of .text. Caught by a row-count assertion.
  * TOO FEW ROWS -- t1015's ForceObjects.cpp has FOUR rows spanning 0x15800 bytes. The row
    count assertion passes happily. The range is just as meaningless: four scattered rows say
    nothing about where the compiland begins and ends, and every gap between them is really
    other TUs' code.

**The guard that catches BOTH is DENSITY, MEASURED OVER THE BAND** - what fraction of the span
is covered by rowed rows of ANY TU. A capacity argument over a sparse span is worthless, because
its "gaps" are unexplored space rather than holes in known coverage.

⚠ THE FIRST VERSION OF THIS CHECK DIVIDED BY src-MATCHED COVERAGE ONLY and reported densities of
0.13 to 0.23 for the four ranges t1012-t1014 used - which would have condemned four sound
exclusions on a metric measuring the wrong thing. Those spans are 92-96% covered. The src rows
only set the ENDPOINTS; every rowed row inside them fills the span, whoever owns it.

RE-VERIFIED at t1015, and the four hold - two of them on capacity alone:
    WeaponBloodhound.cpp  density 0.96  gaps 0x6c,0x1a          vs 0x88 -> CAPACITY HOLDS
    Wheel.cpp             density 0.96  gaps 0x1a,0x11          vs 0xb0 -> CAPACITY HOLDS
    WeaponShockwave.cpp   density 0.95  one 0x9c gap            -> tiled at t1012 (nine c3 stubs)
    WeaponOilslick.cpp    density 0.92  three gaps >= 0x88      -> tiled at t1013/t1014
Group B's ranges are TRUSTWORTHY too (ForceObjects 0.50, Minifigs 0.88) - they simply have TWELVE
large gaps each, so capacity cannot close them and they need a different route.

Usage:
    python tools/tu_range.py --tu WeaponOilslick.cpp --need 0x88
    python tools/tu_range.py --all-near-closure
"""
import argparse
import importlib.util
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')
MIN_ROWS = 3          # endpoints only need a few rows; DENSITY is the real guard
MIN_DENSITY = 0.50    # rows must cover at least half the span they define


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def norm(s):
    return re.sub(r'[^a-z]', '', os.path.basename(s or '').lower())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tu')
    ap.add_argument('--need', default='0')
    ap.add_argument('--all-near-closure', action='store_true')
    args = ap.parse_args()

    spec = importlib.util.spec_from_file_location('measure_extent',
                                                  os.path.join(HERE, 'measure_extent.py'))
    me = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(me)
    pe = open(PE, 'rb').read()
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    def ka(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None

    def psz(v):
        m = SIZE.match((v.get('pc_size') or '').strip())
        return int(m.group(1), 16) if m else 0

    rows = [(ka(k), psz(v), v) for k, v in st.items() if ka(k) is not None]

    def report(tu, need):
        mine = [r for r in rows if norm(r[2].get('src')) == norm(tu)]
        if not mine:
            out('%-22s NO rows with that exact src basename -- no range can be built' % tu)
            return None
        lo = min(r[0] for r in mine)
        hi = max(r[0] + r[1] for r in mine)
        span = hi - lo
        band0 = [r for r in rows if lo <= r[0] < hi]
        # DENSITY IS MEASURED OVER THE BAND, NOT OVER THE src-MATCHED ROWS (corrected t1015).
        # The capacity argument asks "is there a HOLE in the rowed coverage of this span big
        # enough to hide the body", and a hole is a hole whoever owns the rows around it. The
        # first version of this check divided by src-matched coverage only and reported density
        # 0.13-0.23 for four ranges that are in fact 90%+ covered -- it would have condemned four
        # sound exclusions. The src rows set the ENDPOINTS; every rowed row inside them fills it.
        covered = sum(r[1] for r in band0)
        density = covered / span if span else 0.0
        ok = len(mine) >= MIN_ROWS and density >= MIN_DENSITY
        out('%-22s rows=%-4d span=0x%-6x covered=0x%-6x density=%.2f  %s'
            % (tu, len(mine), span, covered, density,
               'RANGE TRUSTWORTHY' if ok else 'RANGE NOT TRUSTWORTHY -- no capacity argument'))
        if not ok:
            if len(mine) < MIN_ROWS:
                out('     too few src rows (%d < %d) to fix endpoints at all.' % (len(mine), MIN_ROWS))
            if density < MIN_DENSITY:
                out('     BAND density %.2f < %.2f: most of this span is not rowed by ANYONE, so '
                    'its "gaps" are unexplored space rather than holes in a known compiland, and '
                    'no capacity argument can be made over it.' % (density, MIN_DENSITY))
            return None
        band = sorted([r for r in rows if lo <= r[0] < hi], key=lambda x: x[0])
        prev, gaps = None, []
        for a, s, _v in band:
            if prev is not None and a > prev:
                d = pe[me.TRO + (prev - me.TVA):me.TRO + (a - me.TVA)]
                if not all(c in (0x90, 0xCC, 0x00) for c in d):
                    gaps.append((prev, a, a - prev))
            prev = max(prev or 0, a + s)
        big = [g for g in gaps if g[2] >= need] if need else []
        out('     gaps=%s' % [hex(g[2]) for g in gaps])
        if need:
            out('     need 0x%x: %d gap(s) large enough%s'
                % (need, len(big), '' if big else ' -- CAPACITY ARGUMENT HOLDS'))
            for g in big:
                out('        0x%08x..0x%08x (0x%x) must be tiled before concluding' % g)
        return gaps

    if args.all_near_closure:
        # the four TUs closed by the capacity argument at t1012-t1014, re-verified
        for tu, need in (('WeaponBloodhound.cpp', 0x88), ('WeaponShockwave.cpp', 0x88),
                         ('Wheel.cpp', 0xb0), ('WeaponOilslick.cpp', 0x88),
                         ('ForceObjects.cpp', 0x70), ('Minifigs.cpp', 0x58)):
            report(tu, need)
            out('')
        return 0
    if not args.tu:
        out(__doc__)
        return 1
    report(args.tu, int(args.need, 16))
    return 0


if __name__ == '__main__':
    sys.exit(main())
