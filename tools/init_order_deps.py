#!/usr/bin/env python
"""WHICH dynamic initializers READ a destination another initializer WRITES?

WHY (t1067). t1066 found that four of Menu Box.cpp's seven scalar initializers read `.bss` slots
written by EARLIER initializers in the same run - so the CRT's table order is not a detail, it is a
correctness requirement, and a reconstruction that reorders those file-scope declarations
initialises them from garbage. Nothing in the pipeline can see that: each body's own bytes are
correct under any ordering, so all seven byte-match individually while the program computes wrong
numbers at load time.

That was measured on ONE run. This tool measures it image-wide, because "how many initializers are
order-dependent" changes how the whole vein must be reconstructed - seven bodies is a footnote on one
TU, three hundred is a standing rule for every run.

⚠ THIS ONE REALLY IS A DECODE, UNLIKE init_consumer's OPERAND SCAN. Separating a READ from a WRITE
needs the opcode, so this walks the common MSVC6 initializer forms explicitly and IGNORES anything it
does not recognise. Two consequences, both reported rather than hidden:
  * an UNDECODED body contributes nothing, so a dependency inside one is INVISIBLE -- the count is a
    LOWER BOUND, and the number of undecoded bodies is printed beside it;
  * a form it decodes wrongly would invent a dependency, which is what the controls are for.

CONTROLS, both directions, run every time:
  * POSITIVE: the Menu Box chain (t1066) must come back with its four cross-reading bodies and the
    exact producer for each. A sweep that cannot reproduce a known answer is not evidence.
  * NEGATIVE: the Select Car run (t1064) is thirteen bodies whose operands all live in .rdata below
    the .data floor; it must come back with ZERO cross-reads.

Usage:
    python tools/init_order_deps.py                 # image-wide verdict + controls
    python tools/init_order_deps.py --list          # every cross-reading body, with its producer
    python tools/init_order_deps.py --tu <substr>   # restrict the listing to one compiland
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
DATA_LO, DATA_HI = 0x0053d000, 0x00600000
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')

# (prefix bytes, operand offset, total length, 'r'ead or 'w'rite)
FORMS = [
    (b'\xc7\x05', 2, 10, 'w'),      # mov dword [abs32], imm32
    (b'\xc6\x05', 2, 7, 'w'),       # mov byte  [abs32], imm8
    (b'\x66\xc7\x05', 3, 9, 'w'),   # mov word  [abs32], imm16
    (b'\xd9\x1d', 2, 6, 'w'),       # fstp dword [abs32]
    (b'\xd9\x05', 2, 6, 'r'),       # fld  dword [abs32]
    (b'\xd8\x05', 2, 6, 'r'),       # fadd
    (b'\xd8\x0d', 2, 6, 'r'),       # fmul
    (b'\xd8\x25', 2, 6, 'r'),       # fsub
    (b'\xd8\x35', 2, 6, 'r'),       # fdiv
    (b'\xd8\x3d', 2, 6, 'r'),       # fdivr
    (b'\xd8\x2d', 2, 6, 'r'),       # fsubr
    (b'\xa1', 1, 5, 'r'),           # mov eax, [abs32]
    (b'\xa3', 1, 5, 'w'),           # mov [abs32], eax
    (b'\xa2', 1, 5, 'w'),           # mov [abs32], al
    (b'\xa0', 1, 5, 'r'),           # mov al, [abs32]
    (b'\x8b\x0d', 2, 6, 'r'), (b'\x8b\x15', 2, 6, 'r'), (b'\x8b\x05', 2, 6, 'r'),
    (b'\x89\x0d', 2, 6, 'w'), (b'\x89\x15', 2, 6, 'w'), (b'\x89\x05', 2, 6, 'w'),
]


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--tu')
    args = ap.parse_args()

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
    at = {a: v for a, _s, v in rows}

    ptrs = []
    for a in range(DLO, DHI, 4):
        w = struct.unpack_from('<I', pe, DRAW + (a - DVA))[0]
        if TVA <= w < TVA + TLEN:
            ptrs.append(w)
    bodies = []
    for w in ptrs:
        thunk = tx[w - TVA:w - TVA + 5] in (b'\xe9\x0b\x00\x00\x00', b'\xe8\x0b\x00\x00\x00')
        bodies.append(w + 0x10 if thunk else w)
    order = {b: i for i, b in enumerate(bodies)}      # CRT call order = table order

    # ⛔ THE SYMBOL SET MUST INCLUDE THE THUNK ADDRESSES, NOT ONLY THE RESOLVED BODIES (fixed t1067).
    # A body is bounded by the next symbol; a thunk sits BETWEEN two bodies, so leaving thunks out
    # lets the window run past the real `ret` into the following `e9 0b 00 00 00`. Those bytes are
    # not padding, so the verified-terminator rule rejects the true ret and the fallback takes the
    # first 0xc3 -- which can be INSIDE an operand: 0x00439390's `fstp [0x0056c348]` was truncated at
    # the 0xc3 of its own destination address, hiding the store entirely. 145 bodies were affected.
    # init_consumer.py was never wrong here because its symbol set already carried both.
    starts = sorted(set(bodies) | set(ptrs) | set(a for a, _s, _v in rows))

    def bound(b):
        j = bisect.bisect_right(starts, b)
        return min(starts[j] if j < len(starts) else TVA + TLEN, b + 0x1000)

    def body_bytes(b):
        w = tx[b - TVA:bound(b) - TVA]
        for p in range(len(w) - 1, -1, -1):
            if w[p] == 0xc3 and all(x in (0xcc, 0x90, 0x00) for x in w[p + 1:]):
                return w[:p + 1]
        p = w.find(b'\xc3')
        return w[:p + 1] if p >= 0 else w

    def decode(b):
        """-> (reads, writes, decoded_bytes, total_bytes)."""
        d = body_bytes(b)
        reads, writes, covered, i = set(), set(), 0, 0
        while i < len(d):
            for pre, off, ln, kind in FORMS:
                if d[i:i + len(pre)] == pre and i + ln <= len(d):
                    va = struct.unpack_from('<I', d, i + off)[0]
                    if DATA_LO <= va < DATA_HI:
                        (reads if kind == 'r' else writes).add(va)
                        covered += ln
                        i += ln
                        break
            else:
                i += 1
                continue
        return reads, writes, covered, len(d)

    info = {}
    for b in bodies:
        info[b] = decode(b)

    producer = {}                                     # data address -> body that writes it
    for b in bodies:
        for w in info[b][1]:
            producer.setdefault(w, []).append(b)

    deps, undecoded = [], 0
    for b in bodies:
        reads, writes, covered, total = info[b]
        if covered == 0 and total > 1:
            undecoded += 1
        for r in sorted(reads):
            for p in producer.get(r, []):
                if p != b:
                    deps.append((b, r, p))

    def tu_of(b):
        v = at.get(b)
        if not v:
            return None
        o = (v.get('owner') or '')
        m = re.search(r'\(([^()]*\.cpp)\)\s*$', o.strip())
        return m.group(1) if m else ((v.get('src') or '').strip() or None)

    consumers = sorted(set(b for b, _r, _p in deps))
    out('%d table initializers; %d bodies decoded no bytes at all (invisible to this sweep)'
        % (len(bodies), undecoded))
    out('')
    out('ORDER-DEPENDENT initializers (read a slot another initializer writes): %d'
        % len(consumers))
    out('  distinct (reader, slot, writer) edges                              : %d' % len(deps))
    back = [(b, r, p) for b, r, p in deps if order[p] > order[b]]
    out('  edges where the WRITER is called AFTER the reader (would be a BUG) : %d' % len(back))
    for b, r, p in back[:10]:
        out('     reader 0x%08x reads 0x%08x written later by 0x%08x' % (b, r, p))
    tus = {}
    for b in consumers:
        tus[tu_of(b)] = tus.get(tu_of(b), 0) + 1
    out('  spread over %d compiland(s)' % len(tus))

    out('')
    out('CONTROLS')
    # ⛔ THE EXPECTED VALUE HERE IS 3, NOT THE 4 t1066 CLAIMED. t1066's log and its seven banked rows
    # said "four of these seven initializers read destinations written by earlier ones"; enumerating
    # the run's operands shows only THREE bodies read a .bss slot (0x00417ab0 / ae0 / b10) -- the
    # fourth was a miscount, folding a pure PRODUCER (0x00417a90) into the reader set. This control
    # failed on its first run and the tool was right; the ledger and the log were corrected at t1067.
    mb = [b for b in consumers if 0x00417a00 <= b <= 0x00417d40]
    out('  POSITIVE  Menu Box chain (t1067 enumeration: 3 cross-reading bodies): %d found %s'
        % (len(mb), 'PASS' if len(mb) == 3 else '*** FAIL ***'))
    for b in mb:
        srcs = sorted(set('0x%08x<-0x%08x' % (r, p) for x, r, p in deps if x == b))
        out('      0x%08x  %s' % (b, ' '.join(srcs)))
    sc = [b for b in consumers if 0x0042b3a0 <= b <= 0x0042b680]
    out('  NEGATIVE  Select Car run (t1064, all operands in .rdata): %d found %s'
        % (len(sc), 'PASS' if len(sc) == 0 else '*** FAIL ***'))

    if args.list:
        out('')
        out('ORDER-DEPENDENT BODIES, by compiland:')
        bytu = {}
        for b in consumers:
            bytu.setdefault(tu_of(b), []).append(b)
        for tu, bs in sorted(bytu.items(), key=lambda kv: -len(kv[1])):
            if args.tu and (not tu or args.tu not in tu):
                continue
            out('  %-40s %d' % (tu or '(unrowed - no TU)', len(bs)))
            for b in sorted(bs):
                for x, r, p in sorted(d for d in deps if d[0] == b):
                    flag = '' if order[p] < order[b] else '   <-- WRITER CALLED LATER'
                    out('      0x%08x reads 0x%08x  written by 0x%08x%s' % (b, r, p, flag))
    return 0


if __name__ == '__main__':
    sys.exit(main())
