# -*- coding: utf-8 -*-
"""ATTRIBUTE A DYNAMIC-INITIALIZER BODY TO A COMPILAND BY ITS DESTINATION.  (t1217)

WHY THIS EXISTS
---------------
`tools/header_constants.py` and `tools/init_constfold.py` attribute a CRT-table body from the
ROWED rows in its `.text` run (run-internal attribution).  After t1212-t1216 drained both families
of everything that rule can reach, the entire remainder -- 50 and 51 bodies -- is unrowed for one
reason: **no compiland from the run**.  Every one of them sits at a `.text` compiland boundary,
which is exactly where the run rule has nothing to say.

A compiland's `.data`/`.bss` objects are contiguous as well, so the DESTINATION is a second,
independent axis.  This tool asks that axis -- and, more importantly, MEASURES IT.

⛔⛔ RULE 1, NEAREST DESTINATION: **REFUTED BY ITS OWN CONTROL AT t1217.**
Take the compiland of the nearest recorded destination.  Leave-one-out over the 478 rowed
constant-fold bodies with a recorded compiland: **343 agree / 135 wrong**, and restricted to the
apparently-safe case of a neighbour within 0x10 it is **304 / 81 = 79%**.  The misses are
systematic and they name the mechanism:

    body 0x00403460 dest 0x005538b4  IS Brick Collision.cpp  nearest says Brick Modifier.cpp (d=4)
    body 0x004037a0 dest 0x005538b8  IS Brick Modifier.cpp   nearest says Brick Collision.cpp (d=4)
    body 0x00403fc0 dest 0x005538c0  IS LegoBrick Utils.cpp  nearest says Brick Modifier.cpp (d=8)

CONSECUTIVE COMPILANDS' SHARED-HEADER CONSTANTS ARE PACKED FOUR BYTES APART IN ONE POOL, so
"nearest" is a coin flip precisely at a boundary -- and the unattributed bodies ARE the boundary
population.  A 79% rule applied to 51 bodies plants ~10 wrong compilands in the ledger.
**DO NOT USE RULE 1.  It is kept here, with its control, so it is not re-invented.**

✅ RULE 2, BRACKET: the destinations are laid out in LINK ORDER, like the compilands.  Ask for the
nearest recorded destination BELOW and ABOVE.  If they name the SAME compiland, the query is
inside that compiland's run; if they disagree it is ON a boundary and the rule ABSTAINS.
Leave-one-out control: **216 answered, 216 agree, 0 wrong (100%), 262 abstained.**

⚠ AND HERE IS THE HONEST PRICE: against the bodies that actually need it, RULE 2 answers **1 of
51**.  That is not a defect of the rule, it is the shape of the problem -- an abstain-on-boundary
rule cannot help a population that is entirely boundaries.  The one it does answer,
0x00491810 -> 0x00577028, is bracketed by 0x00577010 and 0x00577030, both Lego Object Messages.cpp.

⭐ SO THE VEIN IS NOT CLOSED BY THIS TOOL.  What is closed is the idea that the destination axis
alone can close it.  A third axis is needed -- most likely the `.text` boundary rule itself (a TU's
initializers come FIRST in its contribution, t1209/t1210), which for 0x00491810 independently gives
the same answer: the previous rowed row ends Weapons Manager.cpp at 0x004917fa and the next rowed
row, 0x00491830, is Lego Object Messages.cpp's first object.

    python tools/attrib_by_dest.py                 # both rules over the unattributed bodies
    python tools/attrib_by_dest.py --control       # the leave-one-out measurements above
"""
import argparse
import bisect
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import init_constfold as C                                            # noqa: E402
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

DEST = re.compile(r'\bat (?:PC )?(0x[0-9a-fA-F]{8})\b')
COMP = re.compile(r'\(([^()]*\.cpp)\)\s*$')
LEDGER = r'C:\Games\decompLR2.rep\docs\evidence\_audit\status.json'


def out(s):
    print(s)


def comp_of(v):
    o = (v.get('owner') or '').strip()
    if not o:
        return None
    m = COMP.search(o)
    return m.group(1) if m else (o if o.endswith('.cpp') else None)


def build(st):
    """destination address -> compiland, from every rowed row whose ps2_name records one."""
    tab = {}
    for v in st.values():
        c = comp_of(v)
        if not c:
            continue
        m = DEST.search(v.get('ps2_name') or '')
        if m:
            tab.setdefault(int(m.group(1), 16), c)
    return tab


def nearest(tab, keys, dest, drop=None):
    best = None
    i = bisect.bisect_left(keys, dest)
    for j in (i - 2, i - 1, i, i + 1):
        if 0 <= j < len(keys) and keys[j] != drop:
            d = abs(keys[j] - dest)
            if best is None or d < best[0]:
                best = (d, tab[keys[j]], keys[j])
    return best


def brackets(tab, keys, dest, drop=None):
    lo = hi = None
    i = bisect.bisect_left(keys, dest)
    j = i - 1
    while j >= 0:
        if keys[j] not in (drop, dest):
            lo = keys[j]
            break
        j -= 1
    j = i
    while j < len(keys):
        if keys[j] not in (drop, dest):
            hi = keys[j]
            break
        j += 1
    if lo is None or hi is None:
        return None
    return (tab[lo], lo, hi) if tab[lo] == tab[hi] else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()

    rows, st = C.analyse(args.ledger)
    tab = build(st)
    keys = sorted(tab)
    out('destination -> compiland table: %d entries, from rowed rows that record one' % len(tab))

    nocomp = sorted(r for r in rows if not r[6] and not r[5])
    out('\nBODIES WITH NO COMPILAND FROM THE RUN: %d' % len(nocomp))
    answered = []
    for r in nocomp:
        g = brackets(tab, keys, r[4])
        if g is None:
            out('  0x%08x  %#-5x %-12.9g dest 0x%08x   ABSTAIN (flanking destinations disagree)'
                % (r[0], r[1], r[2], r[4]))
        else:
            answered.append((r, g))
            out('  0x%08x  %#-5x %-12.9g dest 0x%08x -> %-32s [bracketed by 0x%08x and 0x%08x]'
                % (r[0], r[1], r[2], r[4], g[0], g[1], g[2]))
    out('  ANSWERED %d, ABSTAINED %d  -- an abstain-on-boundary rule cannot close a population '
        'that IS the boundaries' % (len(answered), len(nocomp) - len(answered)))

    if not args.control:
        return 0

    out('')
    out('CONTROLS (t1217) -- leave-one-out over the ROWED constant-fold bodies')
    pop = []
    for r in rows:
        if not r[6]:
            continue
        c = comp_of(LV.ledger_get(st, r[0], {}))
        if c:
            pop.append((r, c))
    out('  control population: %d rowed bodies with a recorded compiland' % len(pop))

    a = w = 0
    near = [0, 0]
    for r, c in pop:
        g = nearest(tab, keys, r[4], drop=r[4])
        if g is None:
            continue
        (a, w) = (a + 1, w) if g[1] == c else (a, w + 1)
        if g[0] <= 0x10:
            near[0 if g[1] == c else 1] += 1
    out('  RULE 1 nearest : agree %d / wrong %d      %s' % (a, w, 'REFUTED' if w else 'clean'))
    out('  RULE 1 at d<=0x10 only: agree %d / wrong %d  (%.1f%%)  <- still REFUTED'
        % (near[0], near[1], 100.0 * near[0] / max(sum(near), 1)))

    a = w = ab = 0
    for r, c in pop:
        g = brackets(tab, keys, r[4], drop=r[4])
        if g is None:
            ab += 1
        elif g[0] == c:
            a += 1
        else:
            w += 1
    out('  RULE 2 bracket : answered %d -- agree %d / wrong %d (%.1f%%), abstained %d'
        % (a + w, a, w, 100.0 * a / max(a + w, 1), ab))
    p1 = w == 0 and a > 100
    out('  bracket answers >100 cases with ZERO errors                       %s'
        % ('PASS' if p1 else 'FAIL'))
    p2 = near[1] > 0
    out('  negative: the nearest rule DOES fail, so the control can fire     %s  (%d misses)'
        % ('PASS' if p2 else 'FAIL', near[1]))
    p3 = ab > a
    out('  the bracket rule abstains more often than it answers              %s'
        % ('PASS' if p3 else 'FAIL'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
