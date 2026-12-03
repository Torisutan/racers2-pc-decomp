#!/usr/bin/env python
"""Characterise an ICF FOLD HUB: who calls it, how many copies exist, and which PS2 header
inline the oracle catalogue puts in the same compilands.

WHY. The t1048 uncovered-entry sweep put ~455 unrowed bodies on the table and the most-called of
them are not ordinary functions - they are header inlines that MSVC emitted once as a COMDAT and
folded for the whole image (t1049: 0x00404100 = Vector::Vector(float,float,float), 74 sites). Those
need a different identification route from a normal body, and the same three measurements every
time. This packages them.

WHAT IT MEASURES
  1. direct call sites and the COMPILANDS they sit in (via each caller's rowed `owner`);
  2. how many EXACT copies of the body exist in .text - one copy means ICF folded everything, two
     means something was not a COMDAT, and it also tells you whether a sibling copy is already
     rowed under a name that reveals the semantics (t1053: 0x005084b0 = scVoxel::scVoxel());
  3. the PS2 `.mwcats` catalogue join: for every header inline it lists, how many of THIS hub's
     caller compilands it appears in. That is the oracle-first route to a name.

⛔ THE CATALOGUE JOIN PROPOSES, IT DOES NOT PROVE, AND ITS ABSENCES MEAN NOTHING. `.mwcats` records
the compilands where the PS2 compiler EMITTED a copy, not where the inline was USED - everything MW
inlined outright is missing. So coverage of 1/14 does not refute a candidate, and coverage of 14/14
would not by itself name one either. Confirm with a body-level alignment the way t1049 did (eight
constant triples in the PS2's order), or leave the class UNDETERMINED and record the fold.

CALIBRATION, MEASURED ON THE ONE CASE WITH A KNOWN ANSWER (t1049, 0x00404100): the true symbol
`__ct__6VectorFfff` comes back at 1/2 compilands, tied with five others and ranked THIRD. So the
ranking is a shortlist, not an answer, and a candidate at rank 1 has earned nothing yet.

⭐ AND THE SEMANTICS OF THE PC SHAPE CAN BE ANCHORED BY A SIBLING COPY. If a byte-identical body is
already rowed elsewhere, its PS2 twin tells you exactly what source construct compiles to this
shape, without guessing.

Usage:
    python tools/audit_fold_hub.py --addr 0x0040b840
    python tools/audit_fold_hub.py --addr 0x00404100    # the t1049 control
"""
import argparse
import bisect
import json
import os
import re
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--addr', required=True)
    ap.add_argument('--body', type=lambda s: int(s, 0), default=0,
                    help='body length for the exact-copy scan (default: to the next 16-aligned '
                         'address, trimmed of 0x90/0xcc padding)')
    ap.add_argument('--top', type=int, default=12)
    args = ap.parse_args()
    target = int(args.addr, 16)

    pe = open(PE, 'rb').read()
    tx = pe[TRO:TRO + TLEN]
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for k, v in st.items():
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        if not m:
            continue
        sm = SIZE.match((v.get('pc_size') or '').strip())
        rows.append((int(m.group(1), 16), int(sm.group(1), 16) if sm else 0, v))
    rows.sort(key=lambda r: r[0])
    starts = [r[0] for r in rows]

    sites, i = [], 0
    while i < len(tx) - 5:
        if tx[i] == 0xE8:
            if TVA + i + 5 + struct.unpack_from('<i', tx, i + 1)[0] == target:
                sites.append(TVA + i)
            i += 5
        else:
            i += 1

    def host(a):
        j = bisect.bisect_right(starts, a) - 1
        if j < 0:
            return None, None
        r = rows[j]
        if a >= r[0] + max(r[1], 1):
            return None, r
        return r, r

    comps, named, gap = set(), [], 0
    for a in sites:
        h, _ = host(a)
        if h is None:
            gap += 1
            continue
        named.append((h[2].get('ps2_name') or '?')[:44])
        o = h[2].get('owner') or ''
        m = re.search(r'\(([^)]*\.cpp)\)', o)
        c = (m.group(1) if m else o).strip().lower()
        if c:
            comps.add(c)
    out('0x%08x : %d direct call sites, %d in unrowed gaps' % (target, len(sites), gap))
    out('   caller compilands (%d): %s' % (len(comps), ', '.join(sorted(comps))))
    for n in sorted(set(named))[:args.top]:
        out('      %s' % n)

    # ---- exact copies of the body
    j = bisect.bisect_right(starts, target) - 1
    if args.body:
        body = tx[target - TVA:target - TVA + args.body]
    else:
        # ⚠ The first version bounded the body at the next 16-ALIGNED address, which truncated the
        # t1049 control (a 25-byte body read as 16). Bound it at the first TERMINATOR instead, which
        # is right for the straight-line ctors these hubs are; --body overrides for anything else.
        w = tx[target - TVA:target - TVA + 0x40]
        e = len(w)
        for p in range(len(w) - 2):
            if w[p] == 0xC3:
                e = p + 1
                break
            if w[p] == 0xC2 and w[p + 2] == 0x00:
                e = p + 3
                break
        body = w[:e]
    hits, k = [], 0
    while True:
        p = tx.find(body, k)
        if p < 0:
            break
        hits.append(TVA + p)
        k = p + 1
    out('\n   body %d bytes: %s' % (len(body), body.hex()))
    out('   EXACT copies in .text: %d' % len(hits))
    for h in hits:
        r = LV.ledger_get(st, h)
        also = [v.get('ps2_name') for _a2, _k, v in LV.iter_rows(st) if _a2 == h]
        out('      0x%08x  %s' % (h, ' | '.join(x for x in also if x) or 'UNROWED'))

    # ---- the PS2 catalogue join
    M = open(MAP, 'rb').read().decode('latin-1')
    cat = {}
    for m in re.finditer(r'\.mwcats_(\S+)\s*\(([^)]*)\)', M):
        cat.setdefault(m.group(1), set()).add(m.group(2).strip().lower())
    # ⚠ RANK BY LIFT, NOT BY RAW COVERAGE. Sorting on coverage alone puts the cObject virtuals on
    # top of every hub in the game - they are catalogued in 100+ compilands, so they overlap any set
    # by breadth alone and say nothing. Lift = (share of THIS hub's compilands) / (share of all
    # compilands), so a symbol listed in few compilands that are mostly THESE ones ranks first.
    ncomp = max(len(cat and set().union(*cat.values())), 1)
    rank = []
    for sym, cs in cat.items():
        cov = len(comps & cs)
        if not cov:
            continue
        if cov < 2 and len(comps) > 2:
            # ⚠ AND LIFT ALONE OVER-REWARDS SINGLETONS: a symbol catalogued in exactly one
            # compiland that happens to be one of ours scores maximum lift on a single hit. Require
            # two hits before a candidate is worth printing, whenever the hub HAS more than two
            # caller compilands. Neither ranking is an answer; see the calibration note above.
            continue
        lift = (cov / max(len(comps), 1)) / (len(cs) / ncomp)
        rank.append((round(lift, 1), cov, len(cs), sym))
    rank.sort(reverse=True)
    out('\n   PS2 .mwcats header inlines sharing these compilands, BY LIFT (PROPOSES ONLY - the '
        'catalogue records what was EMITTED, not what was USED):')
    for lift, cov, n, sym in rank[:args.top]:
        out('      lift %5.1f   %2d/%-2d compilands   listed in %3d   %s'
            % (lift, cov, len(comps), n, sym))
    if not rank:
        out('      none -- the catalogue has nothing in common with these compilands')
    return 0


if __name__ == '__main__':
    sys.exit(main())
