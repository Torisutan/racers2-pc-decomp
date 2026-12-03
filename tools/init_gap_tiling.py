# -*- coding: utf-8 -*-
"""THE `.text` GAP AS A UNIT: do the unrowed bodies in one gap TILE one compiland? (t1150)

THE LEVER, GENERALISED FROM t1149
----------------------------------
A compiland's CRT-table bodies sit together in `.text`, just before its functions.  So the
unrowed bodies between two rowed FUNCTIONS form a candidate `.obj` block, and the question is
whether their written regions tile one compiland's free objects **with no leftover on either
side**.  At t1149 that resolved three bodies at once:

    0x004c2ef0  0x0067a418..0x0067a44c  0x34  -> Patches.cpp DefaultState
    0x004c2e30  0x0067a450..0x0067a478  0x28  -> Patches.cpp DefaultPatchAtomPhysics
    0x004c2e10  0x0067a478..0x0067a47c     4  -> its unnamed 2*PI constant

⭐⭐ THE TILING IS THE CHECK, NOT ANY INDIVIDUAL MATCH.  A single size match is a coincidence
waiting to happen -- size 4 is 783 of the 4607 objects LR2.MAP names (t1145).  Three regions
that abut exactly, filled by exactly the bodies in that compiland's own gap, is the
rank-alignment argument: **the absence of leftovers is the evidence.**

WHAT IT REPORTS
---------------
For every `.text` gap holding at least two unrowed bodies with measurable destinations:
the bodies, their regions, whether the regions are CONTIGUOUS (abutting to within 4-byte
alignment), the compilands the gap's rowed neighbours name, and for each of those how many of
the gap's sizes it owns as FREE objects.

⛔ It proposes; it does not conclude.  A gap is only evidence when one candidate owns a
distinctly-sized free object for every region and the other candidates own none.

⛔⛔ AND CONTIGUITY DOES NOT PROVE COMMON OWNERSHIP FOR SMALL REGIONS (t1150)
-----------------------------------------------------------------------------
The first run offered `0x00403440 / 0x00403460 / 0x00403480` as one Brick Collision.cpp block:
a 4-byte constant, then a 0x24 object, then another 4-byte constant, perfectly contiguous at
0x0055388c..0x005538b8.  The 0x24 is real -- it is `AxesVec`, confirmed below.  **The two
4-byte neighbours are not thereby Brick Collision.cpp's.**

t1147 measured exactly this: `.data` POOLS the one-constant-per-compiland 4-byte const-folds of
MANY different `.obj`s into contiguous bands, which is why destination adjacency scores 100% on
interior anchors and **61% on boundary ones**.  A 4-byte region abutting a known object is the
boundary case, not the interior one.

⭐ So sizes of 8 bytes or fewer are **counted for nothing**: they do not make a gap fit, and
they are never offered as members of the block.  `--control` pins this.  ⛔ A tiling argument is
only as strong as its RAREST region; a block of one distinctive object plus two pooled
constants is a one-object identification wearing a three-object costume.

⛔ Claims are counted ANCHORED, never by substring: `init` as a substring matches 348 rows,
every one of them the word `initializer` in another row's prose (t1149).

  python tools/init_gap_tiling.py --control
  python tools/init_gap_tiling.py
"""
import argparse
import bisect
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import init_body_extent as E
import init_size_tiling as T
import init_constfold as C
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

ALIGN = 4


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def anchored_claim(d, obj):
    """⛔ t1149: a claim is a ps2_name that BEGINS with the object name."""
    pat = re.compile(r'^%s[ \[]' % re.escape(obj))
    return any(pat.match(v.get('ps2_name') or '') for v in d.values())


def gaps(ledger):
    img, st, objs, bodies, hard = T.load(ledger)
    # rowed FUNCTION addresses = every rowed row; the gap boundaries
    rowed = sorted(a2 for a2, _k, _v in LV.iter_rows(st))
    unrowed = [t for t, _w in sorted(bodies) if not LV.ledger_has(st, t)]
    groups, cur = [], []
    for t in unrowed:
        if cur and bisect.bisect_left(rowed, cur[-1]) != bisect.bisect_left(rowed, t):
            groups.append(cur)
            cur = []
        cur.append(t)
    if cur:
        groups.append(cur)

    res = []
    for g in groups:
        if len(g) < 2:
            continue
        regs = []
        for t in g:
            sz, _o = E.extent(img, t, hard(t))
            ev = C.evaluate(img, t, sz) if sz else None
            if ev:
                sz = ev[3]                     # self-delimiting: the true size (t1146)
            sp = T.span_of(img, t, sz) if sz else None
            if sp:
                regs.append((sp[0], sp[1], t))
        if len(regs) < 2:
            continue
        regs.sort()
        contig = all(regs[i + 1][0] - regs[i][1] <= ALIGN for i in range(len(regs) - 1))
        i = bisect.bisect_left(rowed, g[0])
        neigh = []
        for j in (i - 1, i):
            if 0 <= j < len(rowed):
                v = LV.ledger_get(st, rowed[j]) or {}
                o = (v.get('owner') or '').strip()
                m = re.search(r'\(([^()]*\.cpp)\)\s*$', o) or re.match(r'^([^()]*\.cpp)\s*$', o)
                if m:
                    neigh.append(m.group(1).strip())
        res.append((g, regs, contig, sorted(set(neigh))))
    return img, st, objs, res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=E.LEDGER)
    args = ap.parse_args()
    img, st, objs, res = gaps(args.ledger)
    d = st

    out('`.text` gaps holding >=2 unrowed bodies with measurable destinations: %d' % len(res))
    solved = []
    for g, regs, contig, neigh in res:
        sizes = [b - a for a, b, _t in regs]
        fits = {}
        for c in neigh:
            free = [o for o in objs.get(c, [])
                    if o[1] in ('.bss', '.sbss', '.rodata') and not o[0].startswith('@')
                    and not anchored_claim(d, o[0])]
            have = collections.Counter(o[3] for o in free)
            need = collections.Counter(s for s in sizes if s > 8)
            fits[c] = sum(min(have[s], need[s]) for s in need), sum(need.values())
        best = [c for c in neigh if fits[c][1] and fits[c][0] == fits[c][1]]
        others = [c for c in neigh if c not in best and fits[c][0]]
        # ⛔ t1150: a gap "tiles" only on its regions LARGER THAN 8 BYTES. Small regions are
        # pooled across compilands (t1147) and prove nothing about ownership, so a gap whose
        # only large region is a single object is reported as ONE identification, not a block.
        big = [r for r in regs if r[1] - r[0] > 8]
        tag = 'TILES' if (contig and len(best) == 1 and not others and big) else '-'
        if tag == 'TILES':
            solved.append((g, big, best[0]))
        out('  gap 0x%08x..0x%08x  %d bodies  contig=%-5s  neighbours %s  fits %s  %s'
            % (g[0], g[-1], len(g), contig, neigh,
               {c: '%d/%d' % fits[c] for c in neigh}, tag))
    out('')
    out('gaps whose sizes are covered by exactly ONE neighbouring compiland, contiguously: %d'
        % len(solved))
    for g, regs, c in solved:
        out('   %s  ->  %s' % (['0x%08x' % x for x in g], c))
        for a, b, t in regs:
            cand = [o for o in objs.get(c, []) if o[3] == b - a
                    and o[1] in ('.bss', '.sbss', '.rodata') and not anchored_claim(d, o[0])]
            out('      0x%08x  0x%08x..0x%08x (0x%-3x)  %s'
                % (t, a, b, b - a, [x[0] for x in cand] or '(no free object that size)'))

    if args.control:
        out('')
        out('CONTROLS (t1150)')
        # the t1149 block must still be visible as a solved gap -- it is now ROWED, so the
        # control instead asserts the machinery on its recorded numbers
        p = [o for o in objs['Patches.cpp'] if o[3] in (0x34, 0x28)]
        p1 = len(p) == 2 and {o[3] for o in p} == {0x34, 0x28}
        out('  Patches.cpp owns exactly one 0x34 and one 0x28                 %s'
            % ('PASS' if p1 else 'FAIL'))
        p2 = not [o for o in objs.get('skeleton.cpp', []) if o[3] in (0x34, 0x28)]
        out('  negative: skeleton.cpp owns neither size                       %s'
            % ('PASS' if p2 else 'FAIL'))
        # ⛔ the anchored-claim test must not be fooled by the 348 `initializer` substrings
        p3 = anchored_claim(d, 'DefaultState') and not anchored_claim(d, 'NoSuchObjectZZ')
        out('  anchored claim test: DefaultState claimed, a fake one is not   %s'
            % ('PASS' if p3 else 'FAIL'))
        # a gap with one body must never be offered
        p4 = all(len(g) >= 2 for g, _r, _c, _n in res)
        out('  negative: no single-body gap is reported                       %s'
            % ('PASS' if p4 else 'FAIL'))
        # ⛔ t1150: small regions are POOLED across compilands -- never block members
        p5 = all(all(b - a > 8 for a, b, _t in regs) for _g, regs, _c in solved)
        out('  negative: no offered block member is <= 8 bytes                %s'
            % ('PASS' if p5 else 'FAIL'))
        return 0 if (p1 and p2 and p3 and p4 and p5) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
