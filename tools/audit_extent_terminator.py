#!/usr/bin/env python
"""Does each row's pc_size actually end on a function terminator?

`audit_bytematch.py` verifies extents for byte-DONE rows only. The other ~1700 rows carry a
`pc_size` that nothing checks - and a wrong extent is documented as evidence-fabricating
(t217: a bogus `ret 0xc` read from a NEIGHBOUR was used to rule out the correct oracle name).

THE TEST: walk back over trailing 0x90/0xcc padding, then require the last real byte to end a
function - `c3` (ret), `c2 imm16` (ret n), `e9 rel32` / `eb rel8` (tail jmp), or `ff 25`
(indirect jmp thunk).

THE CONTROL IS THE POINT. The 2059 byte-DONE rows are a population whose extents are already
verified by the byte gate, so the test is calibrated on them FIRST. If DONE rows fail at any
appreciable rate the terminator model is wrong, not the ledger - and the run says so instead
of reporting the non-DONE failures as defects.

Usage:
    python tools/audit_extent_terminator.py
    python tools/audit_extent_terminator.py --list 40
"""
import argparse
import json
import os
import re
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08

SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def psz(v):
    m = SIZE.match((v or '').strip())
    return int(m.group(1), 16) if m else None


def addr_of(k):
    m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
    return int(m.group(1), 16) if m else None


# MSVC alignment fillers that are NOT 0x90: `mov edi,edi`, `lea ecx,[ecx+0]`,
# `lea esp,[esp+0]`, `xchg ax,ax`. Calibrated on the DONE control population - without
# these the control reported false failures on rows whose extent ends in filler.
NOP_TAILS = (b'\x8b\xff', b'\x8d\x49\x00', b'\x8d\x64\x24\x00', b'\x66\x90',
             b'\x8d\xa4\x24\x00\x00\x00\x00', b'\x0f\x1f\x00')


def _strip_tail(d, j, lo=TVA, hi=TVA + TLEN):
    """Walk j back over trailing padding, multi-byte NOP filler, and a jump table.

    lo/hi bound what counts as a jump-table entry. classify() passes the function's OWN extent:
    switch targets lie inside the function, and the bytes before a table (`ret` + filler, e.g.
    `c3 8d 49 00` = 0x00498dc3) can otherwise read as one more .text pointer (KeywordActor 0x0047d100)."""
    moved = True
    while moved and j >= 0:
        moved = False
        while j >= 0 and d[j] in (0x90, 0xCC):
            j -= 1
            moved = True
        for t in NOP_TAILS:
            if j + 1 >= len(t) and bytes(d[j + 1 - len(t):j + 1]) == t:
                j -= len(t)
                moved = True
                break
        # A SWITCH JUMP TABLE emitted after the body: a run of 4-byte little-endian values
        # that all land inside .text. Two or more consecutive entries is the threshold, so a
        # single coincidental dword cannot strip a real instruction.
        cnt = 0
        while j >= 3:
            w = int.from_bytes(bytes(d[j - 3:j + 1]), 'little')
            if lo <= w < hi:
                j -= 4
                cnt += 1
            else:
                break
        if cnt >= 2:
            moved = True
        elif cnt:
            j += 4 * cnt                  # not a table -- put it back
        # A SWITCH BYTE INDEX TABLE after the dword table (MSVC's two-level switch:
        # `mov cl,[eax+idx]; jmp [ecx*4+tbl]`, e.g. cEventList::KeywordActor 0x0047d100: dword
        # table 0x0047d3ec, 19-byte index table 0x0047d404). Strip k trailing bytes only when a
        # dword run of >= 2 .text pointers ends right before them AND every byte indexes into it.
        if not moved:
            for k in range(1, min(256, j + 1) + 1):
                b = d[j - k + 1:j + 1]
                e, n = j - k, 0
                while e >= 3 and lo <= int.from_bytes(bytes(d[e - 3:e + 1]), 'little') < hi:
                    e -= 4
                    n += 1
                if n >= 2 and max(b) < n:
                    j, moved = e, True
                    break
    return j


# Calls that never return end a function exactly like `ret`. Measured, not assumed:
# 0x0051b1a2 = CRT exit(code) -- its whole body is `doexit(code, 0, 0)` (0x0051b1c4), and
# FUN_004f2740 (libvorbis decoder_example shape) ends on `push 1; call 0x0051b1a2`.
NORETURN = {0x0051B1A2: 'exit'}


def classify(pe, a, n):
    """Return a terminator label, or None if the extent does not end a function."""
    if not (TVA <= a and a + n <= TVA + TLEN):
        return 'OUT-OF-TEXT'
    d = pe[TRO + (a - TVA):TRO + (a - TVA) + n]
    if not d:
        return None
    j = _strip_tail(d, len(d) - 1, a, a + n)
    if j < 0:
        return None                       # all padding
    if d[j] == 0xC3:
        return 'ret'
    if j >= 2 and d[j - 2] == 0xC2:
        return 'ret imm16'
    if j >= 4 and d[j - 4] == 0xE9:
        return 'jmp rel32'
    if j >= 1 and d[j - 1] == 0xEB:
        return 'jmp rel8'
    if j >= 5 and d[j - 5] == 0xFF and d[j - 4] == 0x25:
        return 'jmp [mem]'
    # FF /4 = jmp r/m32 -- an indirect TAIL CALL, e.g. `ff 60 34` = jmp [eax+0x34] through a
    # vtable slot. A genuine terminator; found in the control population as well as the test
    # population, which is why it is added rather than reported.
    for back in (1, 2, 3, 5, 6):
        i = j - back
        if i >= 0 and d[i] == 0xFF and ((d[i + 1] >> 3) & 7) == 4:
            return 'jmp r/m32'
    if j >= 4 and d[j - 4] == 0xE8:
        t = a + j + 1 + int.from_bytes(bytes(d[j - 3:j + 1]), 'little', signed=True)
        if t in NORETURN:
            return 'call ' + NORETURN[t]
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', type=int, default=25)
    args = ap.parse_args()

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    pe = open(PE, 'rb').read()

    pops = {}
    for k, v in st.items():
        a, n = addr_of(k), psz(v.get('pc_size'))
        if a is None or not n:
            continue
        lab = classify(pe, a, n)
        s = v.get('state')
        pops.setdefault('DONE' if s == 'DONE' else 'other', []).append((k, s, a, n, lab, v))

    def rate(rows):
        ok = sum(1 for r in rows if r[4] and r[4] != 'OUT-OF-TEXT')
        return ok, len(rows), (100.0 * ok / len(rows) if rows else 0.0)

    ok_d, tot_d, pct_d = rate(pops.get('DONE', []))
    ok_o, tot_o, pct_o = rate(pops.get('other', []))
    print('CONTROL POPULATION -- byte-DONE rows, extents already verified by the gate')
    print('   %d of %d end on a terminator  (%.2f%%)' % (ok_d, tot_d, pct_d))
    print('   terminator forms: %s'
          % Counter(r[4] for r in pops.get('DONE', []) if r[4]).most_common())
    if pct_d < 97.0:
        print()
        print('*** THE TERMINATOR MODEL IS WRONG, NOT THE LEDGER. The control population fails at')
        print('    %.2f%%, so failures below are NOT evidence about non-DONE rows. Fix the model.'
              % (100 - pct_d))
        return 2

    print()
    print('TEST POPULATION -- everything else (nothing verifies these extents)')
    print('   %d of %d end on a terminator  (%.2f%%)' % (ok_o, tot_o, pct_o))
    bad = [r for r in pops.get('other', []) if not r[4] or r[4] == 'OUT-OF-TEXT']
    print('   NOT ending on a terminator: %d   <-- candidates, READ before acting' % len(bad))
    print('   by state: %s' % Counter(r[1] for r in bad).most_common())

    for k, s, a, n, lab, v in bad[:args.list]:
        d = pe[TRO + (a - TVA):TRO + (a - TVA) + n] if TVA <= a < TVA + TLEN else b''
        sys.stdout.buffer.write(
            ('\n  %s [%-13s] size 0x%-5x %s\n     last bytes: %s\n'
             % (k, s, n, (v.get('ps2_name') or '')[:54],
                ' '.join('%02x' % c for c in d[-12:]))).encode('utf-8', 'replace'))
    if len(bad) > args.list:
        print('\n  ... %d more' % (len(bad) - args.list))
    return 0


if __name__ == '__main__':
    sys.exit(main())
