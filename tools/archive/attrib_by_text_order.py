# -*- coding: utf-8 -*-
"""ATTRIBUTE A CRT-TABLE BODY BY .text ORDER, USING THE INITIALIZER/METHOD ASYMMETRY.  (t1218)

WHY THIS EXISTS
---------------
After t1216 both x87 constant families were drained of everything the RUN-INTERNAL rule can reach.
t1217 tried the DESTINATION axis: the obvious "nearest recorded destination" rule was REFUTED by
its own control (79% -- consecutive compilands' header constants are packed 4 bytes apart), and the
sound BRACKET rule answers 1 of 51 because the unattributed bodies ARE the boundaries.

THIS IS THE THIRD AXIS, and it uses a fact the other two do not:

    ⭐ WITHIN ONE COMPILAND'S .text CONTRIBUTION, THE DYNAMIC INITIALIZERS COME FIRST AND THE
      METHODS FOLLOW.  (established t1209/t1210 on Character Builder.cpp, Car Builder.cpp,
      Car Builder Menu.cpp and Car Builder Overlays.cpp)

So a rowed row is not just "compiland X" -- it is "an INITIALIZER of X" or "a METHOD of X", and
that distinction is computable: a row is an initializer iff its address is a CRT-table body
(init_body_extent.table_bodies).  The flanking pair then reads like this:

    prev METHOD of P | B | next INIT of C      -> B is in C's initializer block      (answer C)
    prev INIT   of P | B | next INIT of P      -> B is inside P's block              (answer P)
    prev INIT   of P | B | next METHOD of P    -> B is P's last initializer          (answer P)
    prev INIT   of P | B | next INIT of C != P -> B is at the JOIN of two blocks     (ABSTAIN)
    prev METHOD of P | B | next METHOD of C    -> B could belong to an ENTIRELY UNROWED TU
                                                  between them (t1209 found two)     (ABSTAIN)

⛔⛔ THAT LAST ABSTENTION IS NOT CAUTION, IT IS t1209/t1210 SPEAKING.  A 0xf38 hole between two
known compilands turned out to hold TWO complete data-only TUs.  Answering "C" there would have
been wrong twice over.

⛔⛔ t1219 -- DO NOT TRY TO SPLIT A HOLE BY COUNTING ITS 2*PI MARKERS.  The 0x6570 hole this tool
abstains on (0x004ee6d0..0x004f4c40) holds SIXTEEN unrowed table bodies: ten lone 2*PI constants
separated by 0x530..0xec0 of code, and a contiguous six-body cluster at the tail.  It is tempting
to read the ten as ten translation units.  MEASURED AND REFUTED: over the rowed 2*PI bodies that
carry a compiland, the .text distance between CONSECUTIVE bodies OF THE SAME COMPILAND runs
0x20..0x4210, median 0x6c0, and only 6 of 17 pairs are within 0x40 --

    Secondaries.cpp 0x4210 | Render Object.cpp 0x2620 | Explosion Manager.cpp 0x1ff0
    Lightning.cpp 0x15c0   | Particles.cpp 0xf70      | Laser.cpp 0xad0

-- while consecutive markers of DIFFERENT compilands come as close as 0x60.  Separation by
kilobytes does NOT imply a TU boundary, so the marker count does not give the TU count.
⚠ The first run of that measurement was CONTAMINATED: 5 of the 22 same-compiland pairs were rows
this loop had just attributed at t1217/t1218, i.e. my own inference fed back as evidence.  Redone
without them: 17 pairs, 11 farther than 0x40 -- the refutation stands on rows banked long before.
✅ **When a control population contains your own recent conclusions, exclude them and re-measure.**

    python tools/attrib_by_text_order.py             # the unattributed bodies
    python tools/attrib_by_text_order.py --control   # leave-one-out over the rowed ones
"""
import argparse
import bisect
import collections
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import init_body_extent as E                                          # noqa: E402
import init_constfold as C                                            # noqa: E402
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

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


def flanks(addrs, info, a, drop=None):
    """nearest rowed row below and above `a`, each as (compiland, is_init)."""
    i = bisect.bisect_left(addrs, a)
    lo = hi = None
    j = i - 1
    while j >= 0:
        if addrs[j] not in (a, drop) and info[addrs[j]][0]:
            lo = addrs[j]
            break
        j -= 1
    j = i
    while j < len(addrs):
        if addrs[j] not in (a, drop) and info[addrs[j]][0]:
            hi = addrs[j]
            break
        j += 1
    return lo, hi


# t1218: THE SPAN GUARD.  The leave-one-out control validated this rule over flanking spans of
# median 0x60, p90 0xe0 and MAXIMUM 0x2630.  The unattributed bodies are not densely flanked --
# ten of them share one 0x6570-wide pair, nearly three times anything the control ever saw, and
# answering there would have put TEN separate 2*PI bodies in one compiland when the family emits
# roughly one per compiland.  Beyond the validated maximum the rule is EXTRAPOLATING, so it stops.
# ⛔ Raising this number without re-running the control is exactly the biased-sample error.
SPAN_MAX = 0x2630


def decide(info, lo, hi, guard=True):
    """-> (compiland, why) or (None, why)."""
    if lo is None or hi is None:
        return None, 'no flank'
    if guard and hi - lo > SPAN_MAX:
        return None, 'ABSTAIN flank span 0x%x exceeds the validated maximum 0x%x' % (hi - lo,
                                                                                     SPAN_MAX)
    P, pi = info[lo]
    Q, qi = info[hi]
    if P == Q:
        return P, 'BOTH-FLANKS-SAME'
    if qi and not pi:
        return Q, 'PREV-METHOD/NEXT-INIT'
    if pi and not qi:
        return P, 'PREV-INIT/NEXT-METHOD'
    if pi and qi:
        return None, 'ABSTAIN join of two initializer blocks'
    return None, 'ABSTAIN between two compilands METHODS -- an unrowed TU could sit here'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()

    rows, st = C.analyse(args.ledger)
    img = E.Img()
    # ⛔⛔ t1218: table_bodies() returns (BODY, thunk), not (thunk, body).  Taking the second
    # element put the THUNK addresses in this set, so only 21 of 4616 rowed rows classified as
    # initializers and every real initializer row read as a METHOD.  THE CONTROL STILL PASSED
    # 266/266, because the dominant decision path ("both flanks are the same compiland") never
    # consults the flag -- a control can be clean and blind at the same time.  The tell was the
    # number: 21 initializer rows in a ledger holding hundreds of them.
    inits = set(t for t, _w in E.table_bodies(img))
    out('CRT-table bodies in the image: %d' % len(inits))

    info = {}
    for _a, k, v in LV.iter_rows(st):
        a = int(k.split('#')[0], 16)
        info[a] = (comp_of(v), a in inits)
    addrs = sorted(info)
    ni = sum(1 for a in addrs if info[a][1])
    out('rowed rows: %d, of which %d are CRT-table initializers and %d are methods'
        % (len(addrs), ni, len(addrs) - ni))

    if args.control:
        out('')
        out('CONTROLS (t1218) -- leave-one-out over the ROWED constant-fold bodies')
        pop = [(r, comp_of(LV.ledger_get(st, r[0], {}))) for r in rows if r[6]]
        pop = [(r, c) for r, c in pop if c]
        out('  control population: %d rowed bodies with a recorded compiland' % len(pop))
        agree = wrong = ab = 0
        bywhy = collections.Counter()
        misses = []
        for r, c in pop:
            lo, hi = flanks(addrs, info, r[0], drop=r[0])
            g, why = decide(info, lo, hi)
            tag = why
            if g is None:
                ab += 1
                bywhy['ABSTAIN: ' + tag] += 1
            elif g == c:
                agree += 1
                bywhy['answer: ' + tag] += 1
            else:
                wrong += 1
                bywhy['WRONG: ' + tag] += 1
                if len(misses) < 10:
                    misses.append((r[0], c, g, why))
        tot = agree + wrong
        out('  ANSWERED %d : agree %d / wrong %d  (%.1f%%)   ABSTAINED %d'
            % (tot, agree, wrong, 100.0 * agree / max(tot, 1), ab))
        # t1218: HOW BIG A GAP WAS THE RULE EVER TESTED OVER?  A population of rowed bodies is
        # densely flanked; the unattributed ones are not.  If the control never saw a wide span,
        # the rule is UNVALIDATED there and must not answer.
        spans = []
        for r, c in pop:
            lo, hi = flanks(addrs, info, r[0], drop=r[0])
            g, _w = decide(info, lo, hi, guard=False)
            if g is not None and lo and hi:
                spans.append(hi - lo)
        spans.sort()
        out('  flank SPAN over the %d answered control cases: median 0x%x, p90 0x%x, max 0x%x'
            % (len(spans), spans[len(spans) // 2], spans[int(len(spans) * 0.9)], spans[-1]))
        for k2, n in bywhy.most_common():
            out('     %-62s %4d' % (k2, n))
        for b, c, g, why in misses:
            out('     MISS 0x%08x recorded %-30s said %-30s [%s]' % (b, c, g, why))
        p1 = wrong == 0 and agree > 100
        out('  answers >100 cases with ZERO errors                              %s'
            % ('PASS' if p1 else 'FAIL'))
        p2 = ab > 0
        out('  the rule does abstain, so it is not answering by default         %s'
            % ('PASS' if p2 else 'FAIL'))
        refused = sum(1 for r, c in pop
                      if decide(info, *flanks(addrs, info, r[0], drop=r[0]))[0] is None
                      and decide(info, *flanks(addrs, info, r[0], drop=r[0]),
                                 guard=False)[0] is not None)
        p3 = refused == 0
        out('  the SPAN GUARD costs nothing on validated ground (%d refused)     %s'
            % (refused, 'PASS' if p3 else 'FAIL'))
        return 0 if (p1 and p3) else 1

    nocomp = sorted(r for r in rows if not r[6] and not r[5])
    out('')
    out('BODIES WITH NO COMPILAND FROM THE RUN: %d' % len(nocomp))
    n_ans = 0
    for r in nocomp:
        lo, hi = flanks(addrs, info, r[0])
        g, why = decide(info, lo, hi)
        if g:
            n_ans += 1
            out('  0x%08x  %#-5x %-12.9g dest 0x%08x -> %-30s  [%s  prev %s / next %s]'
                % (r[0], r[1], r[2], r[4], g, why,
                   ('0x%08x %s' % (lo, 'INIT' if info[lo][1] else 'METH')) if lo else '-',
                   ('0x%08x %s' % (hi, 'INIT' if info[hi][1] else 'METH')) if hi else '-'))
        else:
            out('  0x%08x  %#-5x %-12.9g dest 0x%08x    ABSTAIN: %s'
                % (r[0], r[1], r[2], r[4], why))
    out('  ANSWERED %d of %d, ABSTAINED %d' % (n_ans, len(nocomp), len(nocomp) - n_ans))
    return 0


if __name__ == '__main__':
    sys.exit(main())
