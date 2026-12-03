#!/usr/bin/env python
"""Do any two ledger rows claim overlapping PC extents?

Each row's `pc_size` is a CLAIM about how far its function runs, and two rows whose
[pc_addr, pc_addr+pc_size) ranges intersect cannot both be right. A wrong extent is
documented as evidence-fabricating (t217: a bogus `ret 0xc` read from a NEIGHBOUR was used
to rule out the correct oracle name), so this is a correctness check, not tidiness.

`check_dup_addr.py` compares ADDRESSES. Nothing compared EXTENTS.

HISTORY, and the reason this file exists (t968): tick 32 (2026-08-29) ran exactly this rule
BY HAND - "a row's [addr, addr+pc_size) must not contain another row's entry" - and used it
to refute 0x004401c0, which is the final `c3` of cLegoCarBrick::GetInitOrientation and not a
function at all. That verdict lived only in the refuted row's notes, so the check could not
be re-run by anyone who had not read them. Now it can.

TWO CLASSES ARE EXPECTED AND ARE NOT FAILURES:
  * FOLD ALIASES - a key of the form `0xADDR#name` deliberately shares its address with the
    primary row. That is a recorded convention.
  * MARKER ROWS - a row kept deliberately to record that an address is NOT a function
    (its ps2_name says so). 0x004401c0 is the only one today. It necessarily sits inside a
    real function's extent; that is the whole point of it.

*** WHAT THIS AUDIT CANNOT SEE, MEASURED AT t1163 -- READ THIS BEFORE QUOTING ITS PASS ***
It compares ROWS against ROWS. An extent that over-reaches into an UNROWED body overlaps
nothing, so it PASSES while being wrong. 0x00414b00 carried pc_size 0x9dc for a long time; the
body actually ends at 0x004153c5 (size 0x8c5) and the surplus 0x117 bytes contained THREE further
bodies -- 0x004153d0 (a 0xf6 record constructor with 21 callers), 0x004154d0 (a 0xc element
constructor) and 0x004154e0 (a CRT-table jmp thunk). This audit reported PASS throughout, and
correctly so: there was no second row to overlap. The old extent's end, 0x004154dc, was exactly
the last byte of the SECOND of those bodies, which is how it looked plausible.

A PASS here therefore means "no two rows contradict each other", NEVER "every extent is right".
The complementary checks that CAN see this class are the ones that find unrowed ENTRIES:
`tools/audit_unrowed_entries.py` (every e8 target is an entry) and `tools/vci_sites.py` (an
address passed to the vector constructor iterator as its ctor callback is an entry, definitionally
-- and it has ZERO e8 callers, so the e8 sweep cannot reach it either). Neither of the two bodies
rowed at t1163 was visible to the other's method; 0x004153d0 has 21 e8 callers and no VCI role,
0x004154d0 has 0 e8 callers and 6 VCI roles.

Exit status is non-zero only for a GENUINE overlap.

Usage:
    python tools/audit_pc_extents.py
    python tools/audit_pc_extents.py --show-expected
"""
import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LEDGER = os.path.join(HERE, '..', 'docs', 'evidence', '_audit', 'status.json')

MARKER = re.compile(r'NOT A FUNCTION', re.I)


def parse_hex(v):
    m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)$', (v or '').strip())
    return int(m.group(1), 16) if m else None


def key_addr(k):
    return parse_hex(k.split('#')[0])


def find_overlaps(items):
    """items: sorted (start, size, key, row). Every intersecting pair."""
    out = []
    for i in range(len(items) - 1):
        a1, s1 = items[i][0], items[i][1]
        e1 = a1 + s1
        j = i + 1
        while j < len(items) and items[j][0] < e1:
            out.append((items[i], items[j]))
            j += 1
    return out


# CONTROLS, inline and mandatory (the standing rule for every new checker): the detector
# must fire on a real overlap and must NOT fire on ranges that merely touch.
assert len(find_overlaps(sorted([(0x1000, 0x20, 'A', {}), (0x1010, 0x10, 'B', {})]))) == 1, \
    'detector misses a real overlap'
assert len(find_overlaps(sorted([(0x1000, 0x20, 'A', {}), (0x1020, 0x10, 'B', {})]))) == 0, \
    'detector fires on ranges that only touch -- end is exclusive'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--show-expected', action='store_true',
                    help='also list the fold-alias and marker-row overlaps')
    args = ap.parse_args()

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rows, nosize = [], 0
    for k, v in st.items():
        a, s = key_addr(k), parse_hex(v.get('pc_size'))
        if a is None or not s:
            nosize += 1
            continue
        rows.append((a, s, k, v))
    rows.sort()

    alias, marker, real = [], [], []
    for x, y in find_overlaps(rows):
        if key_addr(x[2]) == key_addr(y[2]):
            alias.append((x, y))
        elif MARKER.search(x[3].get('ps2_name') or '') or MARKER.search(y[3].get('ps2_name') or ''):
            marker.append((x, y))
        else:
            real.append((x, y))

    print('rows with a usable pc_addr and pc_size: %d (skipped %d)' % (len(rows), nosize))
    print('  fold-alias overlaps    %d  (recorded convention)' % len(alias))
    print('  marker-row overlaps    %d  (deliberate NOT-A-FUNCTION records)' % len(marker))
    print('  GENUINE overlaps       %d' % len(real))

    def dump(pairs, label):
        for x, y in pairs:
            a1, s1, k1, v1 = x
            a2, s2, k2, v2 = y
            sys.stdout.buffer.write(
                ('\n[%s] 0x%08x+0x%x ends 0x%08x overlaps 0x%08x by 0x%x\n'
                 '    %-16s %-56s state=%s golden=%s\n    %-16s %-56s state=%s golden=%s\n'
                 % (label, a1, s1, a1 + s1, a2, a1 + s1 - a2,
                    k1, (v1.get('ps2_name') or '?')[:56], v1.get('state'), bool(v1.get('golden')),
                    k2, (v2.get('ps2_name') or '?')[:56], v2.get('state'), bool(v2.get('golden')))
                 ).encode('utf-8', 'replace'))

    dump(real, 'GENUINE')
    if args.show_expected:
        dump(marker, 'marker')
        dump(alias, 'alias')

    if real:
        print('\nFAIL: %d genuine extent overlap(s). At least one pc_size is wrong -- '
              're-measure the terminator before trusting either row.' % len(real))
        return 1
    print('\nPASS: no genuine extent overlaps.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
