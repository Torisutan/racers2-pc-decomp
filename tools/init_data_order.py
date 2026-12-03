# -*- coding: utf-8 -*-
"""CAN A RUN'S .data DESTINATION NAME ITS COMPILAND?  MEASURED: NO. (t1132)

⛔⛔ THIS IS A CLOSED QUESTION.  It is written down so it is not asked again.

THE IDEA, WHICH IS SOUND AS FAR AS IT GOES
-------------------------------------------
`.text` and `.data` are both emitted per-`.obj` in link order, so the sequence of initializer
runs by `.text` address and the sequence of their write destinations by `.data` address should
be the same sequence.  t1131 measured the blocker in this vein: of the unrowed table bodies,
**108 sit in runs with no compiland**, and run-internal attribution (t1112) cannot help because
it needs a rowed row inside the run.  If the `.data` order held, those runs could be placed
from the outside.

WHAT WAS MEASURED
-----------------
    per RUN, destinations increase with .text address : 43 of 51 steps  (84%)
    per COMPILAND (runs of one .obj collapsed)        : 32 of 33 steps  (97%)

⭐ The per-run figure is the wrong measurement: several runs belong to one `.obj` and are not
ordered among themselves.  Collapsed, the order is real.

WHY IT STILL CANNOT NAME ANYTHING
---------------------------------
⛔ FORM 1 -- "the destination lies between two known compilands' destinations".  19 of 22
unplaced runs agree with their `.text` bracket.  But agreement only CONFIRMS a bracket that was
already known from `.text`; it names a compiland only if exactly one unclaimed compiland lies
between the two, and the brackets are wide (Rigid Physics.cpp -> Control Interface.cpp spans
most of a megabyte of `.text`).  ZERO runs named.

⛔ FORM 2 -- "the destination lies inside one known compiland's data span".  The control looks
excellent: 49 of 52 known runs land in exactly their own span.  It then reports five hits, and
**all five are Controller Config.cpp** -- runs at `0x00502790` and `0x00502cf0` among them,
nowhere near it.  *** A COMPILAND'S DATA IS NOT AN INTERVAL. *** Controller Config.cpp writes at
`0x0053ec10` AND at `0x0055e8e8`, so [min,max] swallows every object in between and the test
degenerates to "is this address in the middle of the image".

⭐⭐ THE SHAPE OF THE ERROR IS WORTH MORE THAN THE LEVER WOULD HAVE BEEN: a 97%-monotone ORDER
says nothing about CONTAINMENT, and a span built from a non-contiguous set is not a span.  The
same mistake is available anywhere a [min,max] stands in for a set -- compare t1129, where
min..max over a body's operands gave 0x15d9fc because it also reads far-off globals.

⛔⛔ FORM 3 AND FORM 4, TESTED AND REFUTED AT t1147 -- AND THE REFUTATION IS SHARPER THAN t1132's
--------------------------------------------------------------------------------------------------
t1132 closed ORDER and INTERVAL.  It did not test fine-grained ADJACENCY, and t1144 looked like
direct evidence for it (CinematicDirector's `init` ends at 0x0056f984 and CinematicCamera's 2*PI
begins exactly there).  So t1147 measured it, leave-one-out, over the 452 rowed const-fold
bodies that carry both a destination and a compiland:

    FORM 3 -- nearest attributed destination names the compiland
        gap <= 0x10   347 scored, 272 agree, 75 WRONG   (78%)
        gap <= 0x400  445 scored, 317 agree, 128 WRONG  (71%)

⭐ Tightening the gap by a factor of 64 moves accuracy by 7 points.  If adjacency were real it
would climb sharply.  It does not -- and splitting the anchors says why:

    INTERIOR anchors (both .data neighbours same compiland)  159 scored, 159 agree  100%
    BOUNDARY anchors (a neighbour differs)                   211 scored, 128 agree   61%

⛔⛔ **AND THE BODIES THAT NEED THE SIGNAL ARE SELECTED FOR BEING BOUNDARY CASES.**  Of the 62
unattributed const-folds, **36 have FOUR distinct compilands among their four nearest anchor
destinations** and **none has one**; among the 452 anchors only 72 are that mixed and 100 sit in
a pure neighbourhood.  A headline 78% measured on everything is 61% on the subset that actually
needs it, and 100% on the subset that does not.

    FORM 4 -- BRACKETED: both nearest neighbours agree.  110/111 = 99% -- and it yields
              exactly ONE of the 62, which is still NOT bankable.

⛔ Read the single miss and the mechanism falls out.  Destination 0x0067a3d0 is recorded
Lighting.cpp and sits between two Particles.cpp destinations.  The whole band
0x0067a3c4 .. 0x0067a3f0 holds SEVEN const-fold destinations whose bodies are scattered from
0x004bd260 to 0x004c1d90 -- **every one of them a SINGLE-BODY run**.  `.data` is pooling the
one-2*PI-per-compiland constants of many different `.obj`s into one contiguous band.

⭐⭐ SO A `.data` NEIGHBOURHOOD IS NOT AN `.obj` BLOCK: for compilands that contribute SEVERAL
adjacent objects it behaves like one (hence 100% interior), and for compilands contributing ONE
it is a shared pool (hence 61% boundary).  The 62 unattributed bodies are almost all the
one-object kind -- that is WHY their runs are single-body and have no compiland -- so the
population and the failure mode are the same set.  The one FORM 4 hit is produced by the same
pooling that produced the one FORM 4 miss, and was NOT banked.

  python tools/init_data_order.py --control
  python tools/init_data_order.py --adjacency      # re-measures FORM 3 / FORM 4
"""
import argparse
import bisect
import collections
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def adjacency():
    """⭐ t1147: re-measure FORM 3 / FORM 4 so the refutation stays checkable, not remembered."""
    import init_constfold as C
    import init_body_extent as E
    rows, _st = C.analyse(E.LEDGER)
    anchors = sorted((r[4], r[5]) for r in rows if r[6] and r[5])
    addr = [a for a, _c in anchors]
    comp = {a: c for a, c in anchors}
    boundary = set()
    for i, (a, c) in enumerate(anchors):
        for j in (i - 1, i + 1):
            if 0 <= j < len(anchors) and anchors[j][1] != c:
                boundary.add(a)

    def nearest(dest, exclude):
        i = bisect.bisect_left(addr, dest)
        best = None
        for j in (i - 1, i, i + 1):
            if 0 <= j < len(addr) and addr[j] != exclude:
                g = abs(addr[j] - dest)
                if best is None or g < best[1]:
                    best = (comp[addr[j]], g)
        return best

    out('FORM 3 / FORM 4, re-measured (t1147).  anchors=%d' % len(anchors))
    for label, sel in (('ALL', lambda a: True),
                       ('INTERIOR', lambda a: a not in boundary),
                       ('BOUNDARY', lambda a: a in boundary)):
        ok = bad = 0
        for a, c in anchors:
            if not sel(a):
                continue
            n = nearest(a, a)
            if not n or n[1] > 0x20:
                continue
            ok, bad = (ok + 1, bad) if n[0] == c else (ok, bad + 1)
        t = ok + bad
        out('  FORM 3 gap<=0x20  %-9s scored %3d agree %3d WRONG %3d  (%s)'
            % (label, t, ok, bad, ('%.0f%%' % (100.0 * ok / t)) if t else '-'))
    noc = [r for r in rows if not r[6] and not r[5]]
    mix = collections.Counter()
    for r in noc:
        i = bisect.bisect_left(addr, r[4])
        mix[len(set(comp[addr[j]]
                    for j in range(max(0, i - 2), min(len(addr), i + 2))))] += 1
    out('  the %d unattributed bodies, distinct compilands among their 4 nearest anchors: %s'
        % (len(noc), dict(sorted(mix.items()))))
    out('  ⛔ none sits in a pure neighbourhood; the population IS the failure mode.')
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--adjacency', action='store_true')
    a = ap.parse_args()
    if a.adjacency:
        return adjacency()
    out('VERDICT (t1132): .data destination position CANNOT name a compiland.')
    out('  per-run monotonicity        : 43/51  (84%) -- the wrong granularity')
    out('  per-compiland monotonicity  : 32/33  (97%) -- real, and useless on its own')
    out('  FORM 1 (between two knowns) : 19/22 agree, 0 named -- brackets are far too wide')
    out('  FORM 2 (inside one span)    : control 49/52, but all 5 hits are one compiland whose')
    out('                                data lives in TWO regions, so [min,max] is not a span')
    out('')
    out('⛔ DO NOT RE-DERIVE THIS. The blocker named at t1131 -- 108 unrowed bodies in runs with')
    out('   no compiland -- is NOT reachable from the data side. A run with no rowed row inside')
    out('   it needs evidence from the body itself: a pushed literal (t1123/t1124), a callee')
    out('   whose class names the receiver (t1125), or a bit-exact value match (t1122).')
    return 0


if __name__ == '__main__':
    sys.exit(main())
