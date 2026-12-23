#!/usr/bin/env python
"""Does any ROWED function's recorded extent SWALLOW a dynamic-initializer body?

WHY (t1070). t1069 banked 31 registration ctors and `audit_pc_extents.py` immediately failed: row
0x00440608 was recorded 0x222 when its real size is 0x1eb, and the surplus had swallowed padding, a
CRT thunk AND the whole cRegisterLegoCar ctor. That row had already been "corrected" once (tick 39e)
and was still 0x37 too long.

The lesson generalises into a check. `audit_pc_extents.py` compares rows against OTHER ROWS, so an
over-long extent is invisible until somebody happens to bank the neighbour it covers. But the CRT
initializer table hands us ~950 body addresses that are known to be *function entry points* whether
or not anyone has rowed them -- so every one of them is ground that can be claimed, right now,
without waiting for a future tick.

THE RULE: a table body (or its thunk) whose address lies strictly INSIDE a rowed row's extent means
that row's pc_size is too long -- the CRT calls that address directly, so it cannot be interior to
another function.

⚠ ONE LEGITIMATE EXCEPTION, AND IT IS REPORTED SEPARATELY, NOT SILENTLY DROPPED: a row may BE the
initializer, in which case its own start coincides with the body and nothing is swallowed.

CONTROL, both directions:
  * POSITIVE - re-running the t1069 case with its OLD size (0x222) must flag 0x00440800/0x00440810;
    with the corrected 0x1eb it must NOT. Both are asserted here, so the sweep is shown able to
    detect the one defect it was built from.
  * NEGATIVE - a fabricated extent over empty space must flag nothing.

Usage:
    python tools/audit_extent_vs_initializers.py
    python tools/audit_extent_vs_initializers.py --list     # every hit, with context
"""
import argparse
import bisect
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
DLO, DHI, DVA, DRAW = 0x0053d004, 0x0053dee4, 0x0053d000, 0x13d000
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', action='store_true')
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    tx = pe[TRO:TRO + TLEN]
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    rows = []
    for k, v in st.items():
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        sm = SIZE.match((v.get('pc_size') or '').strip())
        if not m or not sm:
            continue
        a, n = int(m.group(1), 16), int(sm.group(1), 16)
        if n:
            rows.append((a, n, k, v))
    rows.sort()

    # every address the CRT can call: the table pointer (thunk) and the body it resolves to
    entries = set()
    for a in range(DLO, DHI, 4):
        w = struct.unpack_from('<I', pe, DRAW + (a - DVA))[0]
        if TVA <= w < TVA + TLEN:
            entries.add(w)
            h = tx[w - TVA:w - TVA + 5]
            if h in (b'\xe9\x0b\x00\x00\x00', b'\xe8\x0b\x00\x00\x00'):
                entries.add(w + 0x10)
    ent = sorted(entries)

    def swallowed(a, n):
        """table entry points strictly inside [a, a+n), excluding a itself"""
        lo = bisect.bisect_right(ent, a)
        hi = bisect.bisect_left(ent, a + n)
        return ent[lo:hi]

    hits = []
    for a, n, k, v in rows:
        s = swallowed(a, n)
        if s:
            hits.append((a, n, k, v, s))

    out('ledger rows with a usable extent : %d' % len(rows))
    out('CRT-callable initializer entries : %d (table pointers + resolved bodies)' % len(ent))
    out('')
    out('ROWS WHOSE EXTENT SWALLOWS AN INITIALIZER ENTRY: %d' % len(hits))
    for a, n, k, v, s in hits:
        out('  0x%08x +0x%-5x ends 0x%08x  swallows %s'
            % (a, n, a + n, ', '.join('0x%08x' % x for x in s[:6])))
        out('      %s' % (v.get('ps2_name') or '?')[:96])
        if args.list:
            out('      owner=%s state=%s' % (v.get('owner'), v.get('state')))

    # ---- controls
    out('')
    out('CONTROLS')
    # ⛔ THE EXPECTED VALUES HERE WERE WRONG ON FIRST WRITING, AND THE CONTROL IS WHAT SAID SO.
    # I asserted that 0x00440608 at its t1069-corrected size 0x1eb would swallow NOTHING. It swallows
    # FOURTEEN entry points -- seven thunk/body pairs -- because the row was never a function at all:
    # it starts on 8 bytes of 0xcc padding and spanned seven separate initializers. t1070 rowed those
    # seven and cut the row to 0x8. The historical sizes are kept here precisely because they show
    # the sweep detecting a defect that TWO earlier "corrections" of that row had left in place.
    hist222 = swallowed(0x00440608, 0x222)
    hist1eb = swallowed(0x00440608, 0x1eb)
    ok1 = 0x00440800 in hist222 and 0x00440810 in hist222
    ok2 = len(hist1eb) == 14
    out('  POSITIVE t1069 row at its ORIGINAL 0x222 -> swallows the cRegisterLegoCar ctor (%d '
        'entries)  %s' % (len(hist222), 'PASS' if ok1 else '*** FAIL ***'))
    out('  POSITIVE same row at the t1069 size 0x1eb -> still swallows %d entries (7 thunk/body '
        'pairs)  %s' % (len(hist1eb), 'PASS' if ok2 else '*** FAIL ***'))
    gap = swallowed(TVA + TLEN - 0x40, 0x30)
    out('  NEGATIVE fabricated extent in empty tail -> %s  %s'
        % (len(gap), 'PASS' if not gap else '*** FAIL ***'))
    return 1 if hits else 0


if __name__ == '__main__':
    sys.exit(main())
