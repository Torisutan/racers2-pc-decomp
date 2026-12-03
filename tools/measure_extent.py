#!/usr/bin/env python
"""Measure a PC function's extent, and prove the rule against the gate-verified population.

t985 characterised the rule this project had been using ad hoc - "scan forward for the first
`ret` followed by padding to a 16-aligned boundary" - against the 2059 byte-DONE rows whose
pc_size the byte gate has verified. It never under-measures, but it is TOO LONG 13.02% of the
time (268 of 2059), and it produced the pc_size on the t984 row.

THE FAILURE MODE, exactly: that rule required at least ONE padding byte after the terminator.
A function whose last byte lands ON a 16-aligned boundary has no padding at all, so its real
terminator was skipped and the scan ran into the NEXT function.

THE FIX: accept a terminator when the byte after it is ALREADY 16-aligned, as well as when
padding runs from it to the next 16-aligned address.

Any change to `extent()` must be re-validated with --calibrate before it is trusted; the
whole point of this file is that the rule carries its measured error rate.

Usage:
    python tools/measure_extent.py --calibrate          # rate against all byte-DONE rows
    python tools/measure_extent.py 0x0050c410           # measure one address
"""
import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
PAD = (0x90, 0xCC)


def _scan(pe, a, limit, allow_flush):
    if not (TVA <= a < TVA + TLEN):
        return None
    o = TRO + (a - TVA)
    d = pe[o:o + limit]
    i = 0
    while i < len(d):
        if d[i] == 0xC3:
            j = i + 1
        elif d[i] == 0xC2 and i + 2 < len(d):
            j = i + 3
        elif d[i] == 0xE9 and i + 4 < len(d):
            j = i + 5
        else:
            i += 1
            continue
        if allow_flush and (a + j) % 16 == 0:
            return j
        k = j
        while k < len(d) and d[k] in PAD:
            k += 1
        if k > j and (a + k) % 16 == 0:
            return j
        i += 1
    return None


def extent(pe, a, limit=0x4000):
    """Return (size, verdict). TWO rules are run and compared, because each is wrong in a
    DIFFERENT direction and t986 measured both against the gate-verified population:

      STRICT (padding required after the terminator): never under-measures - it is a true
        UPPER BOUND - but overshoots 13.02% of the time, because a real terminator whose
        padding does not reach a 16-boundary gets skipped.
      LOOSE (also accept a terminator landing flush on a 16-boundary): exact 93.98%, but
        under-measures 4.47% by stopping at an interior ret that happens to land flush.

    When they AGREE the answer is right 99%+ of the time (see --calibrate). When they differ
    the extent is AMBIGUOUS and needs a real disassembly walk - do not quote a size.

    THE ARBITER FOR AMBIGUOUS CASES IS GHIDRA, and t987 proved it: 0x0050c410 came back
    strict=0x61b / loose=0x240, and BOTH were wrong. Ghidra's decompiler gave body_size 1404
    = 0x57C. Worse, the TU ratio band accepted the strict value at 0.698 as readily as the
    true one at 0.627 - so the band could not discriminate either. Only the disassembly did.
    Use `mcp__ghidra__inspect action=decompile` and read body_size.
    """
    strict = _scan(pe, a, limit, allow_flush=False)
    loose = _scan(pe, a, limit, allow_flush=True)
    if strict is None and loose is None:
        return None, 'no terminator within limit'
    if strict == loose:
        return strict, 'CONFIRMED (both rules agree)'
    note = ''
    if strict:
        jt = _jump_table(pe, a, strict)
        if jt:
            note = (' -- JUMP TABLE at 0x%08x (%d consecutive .text pointers) lies inside the '
                    'strict span, so BOTH rules are scanning DATA as code and BOTH are unusable '
                    'here. Go straight to Ghidra.' % jt)
    return None, ('AMBIGUOUS: strict=%s loose=%s -- needs a disassembly walk%s'
                  % (hex(strict) if strict else None, hex(loose) if loose else None, note))


def _jump_table(pe, a, span, run=4):
    """Find a run of >= `run` consecutive dwords that all point into .text, inside [a, a+span).

    WHY (t992). A switch's jump table is emitted immediately AFTER the function that owns it,
    and its entries are perfectly valid-looking code bytes. Both extent rules walk straight
    into one. At 0x004b86f0 the real body ends `c2 08 00` (RET 8) at 0x004b8efa; the strict
    rule ran to 0x93b, deep inside the table that starts at 0x004b8f00, and reported a
    terminator of `c2 04 00` -- a RET 4 that does not exist. t972 then used that phantom arity
    to REFUTE a correct identification for twenty ticks. Detecting the table cannot fix the
    scan, but it turns a silent wrong answer into an explicit "go to Ghidra".
    """
    lo, hi = TVA, TVA + TLEN
    off = TRO + (a - TVA)
    best = 0
    start = None
    for i in range(0, span - 3, 4):
        w = int.from_bytes(pe[off + i:off + i + 4], 'little')
        if lo <= w < hi:
            if start is None:
                start = a + i
            best += 1
            if best >= run:
                return start, best
        else:
            start, best = None, 0
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('addr', nargs='?')
    ap.add_argument('--calibrate', action='store_true')
    args = ap.parse_args()
    pe = open(PE, 'rb').read()

    if args.calibrate:
        st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
        ok = short = long_ = none = amb = 0
        bad = []
        for k, v in st.items():
            if v.get('state') != 'DONE':
                continue
            m = re.match(r'^(?:0x)?([0-9A-Fa-f]{1,8})$', (v.get('pc_size') or '').strip())
            a = int(k.split('#')[0], 16)
            if not m or not (TVA <= a < TVA + TLEN):
                continue
            true = int(m.group(1), 16)
            got, kind = extent(pe, a)
            if got is None:
                none += 1
                if kind.startswith('AMBIGUOUS'):
                    amb += 1
            elif got == true:
                ok += 1
            elif got < true:
                short += 1
                bad.append(('SHORT', k, true, got, (v.get('ps2_name') or '')[:44]))
            else:
                long_ += 1
                bad.append(('LONG', k, true, got, (v.get('ps2_name') or '')[:44]))
        tot = ok + short + long_ + none
        print('CALIBRATION against %d gate-verified byte-DONE extents' % tot)
        print('   exact      %d (%.2f%%)' % (ok, 100.0 * ok / tot))
        print('   TOO SHORT  %d (%.2f%%)' % (short, 100.0 * short / tot))
        print('   too long   %d (%.2f%%)' % (long_, 100.0 * long_ / tot))
        print('   no result  %d  (of which AMBIGUOUS, both rules disagreed: %d)' % (none, amb))
        agreed = ok + short + long_
        print()
        print('   WHEN THE TWO RULES AGREE: %d rows, of which exact %d (%.2f%%)'
              % (agreed, ok, 100.0 * ok / agreed if agreed else 0))
        print('   -> agreement is the confidence signal; disagreement is reported, not guessed.')
        for lab, k, true, got, nm in bad[:12]:
            sys.stdout.buffer.write(('   %-6s %-14s true 0x%-5x got 0x%-5x  %s\n'
                                     % (lab, k, true, got, nm)).encode('utf-8', 'replace'))
        if len(bad) > 12:
            print('   ... %d more' % (len(bad) - 12))
        return 0

    if not args.addr:
        print('give an address, or --calibrate')
        return 2
    a = int(args.addr, 16)
    size, kind = extent(pe, a)
    if size is None:
        print('0x%08x: no extent (%s)' % (a, kind))
        return 1
    print('0x%08x  pc_size 0x%x  (%s)  ends 0x%08x  next 16-aligned 0x%08x'
          % (a, size, kind, a + size - 1, (a + size + 15) & ~15))
    o = TRO + (a - TVA)
    print('   last bytes: %s' % ' '.join('%02x' % c for c in pe[o + size - 8:o + size]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
