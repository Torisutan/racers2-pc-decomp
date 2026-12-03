#!/usr/bin/env python
"""What ARE the remaining unrowed dynamic initializers, by SHAPE?

WHY (t1075). The vein has been worked a TU at a time, and the last three ticks showed that FAMILIES
pay far better: 31 registration ctors (t1069), 63 NoName placeholders (t1073), 13 LRMSG_ message
names (t1074). Picking off four-body compilands one per tick cannot reach 633 remaining bodies.

So: classify every unrowed initializer by what its body DOES, and report the mass in each class with
a worked example. The point is target SELECTION - which shape is the next bulk-nameable family - not
a verdict about any individual body.

CLASSES are decided by the opcodes actually present, in this order:
  ctor-with-literal   one push imm32 + one call, ending in ret -- the t1073/t1074 shape; the pushed
                      string usually NAMES the object, which is what made those ticks work
  registration-ctor   the t296 0x1a shape (push/mov ecx/call/mov [dst],vt/ret) -- CLOSED at t1069
  multi-ctor-run      several push+call pairs in one body (an ARRAY of objects built in a loop-free run)
  x87-expression      fld/fmul/fsub/fdiv/fstp only -- a computed float const; nameable only by role
  imm-stores          mov [abs32],imm only -- a POD written out directly
  byte-stores         mov byte [abs32],imm -- colours and small structs
  call-only           a call with no literal -- the writes happen inside the callee (invisible here)
  other               anything left, reported rather than hidden

⚠ THIS IS A CLASSIFIER, NOT A DECODER. It recognises the forms the vein has actually met; a body it
cannot place lands in `other`, and `other` is printed with examples so the blind spot stays visible.

CONTROL: the three already-worked families must land in their own classes with the counts those
ticks recorded -- registration-ctor 76 (all rowed), ctor-with-literal 86, of which the 67 NoName and
13 LRMSG_ bodies are now rowed.

Usage:
    python tools/init_shape_census.py
    python tools/init_shape_census.py --class ctor-with-literal --top 40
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
FPU2 = (b'\xd9\x05', b'\xd9\x1d', b'\xd8\x05', b'\xd8\x0d', b'\xd8\x25', b'\xd8\x35',
        b'\xd8\x3d', b'\xd8\x2d')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--class', dest='cls')
    ap.add_argument('--top', type=int, default=25)
    ap.add_argument('--ledger', default=LEDGER,
                    help='ledger to score rowed-ness against (default: the live status.json). '
                         'Point it at a status.json.preedit-<tick> backup to measure a tick delta '
                         'instead of quoting a remembered number.')
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    tx = pe[TRO:TRO + TLEN]
    secs = []
    ph = struct.unpack_from('<I', pe, 0x3C)[0]
    nsec = struct.unpack_from('<H', pe, ph + 6)[0]
    optsz = struct.unpack_from('<H', pe, ph + 20)[0]
    for i in range(nsec):
        o = ph + 24 + optsz + i * 40
        vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
        secs.append((0x00400000 + va, rsz, ro))

    def cstr(va):
        for s, rsz, ro in secs:
            if s <= va < s + rsz:
                b = pe[ro + va - s:ro + va - s + 72].split(b'\x00')[0]
                try:
                    t = b.decode('ascii')
                except UnicodeDecodeError:
                    return None
                return t if t and all(32 <= ord(c) < 127 for c in t) else None

    st = json.loads(open(args.ledger, 'rb').read().decode('latin-1'))['functions']
    if args.ledger != LEDGER:
        out('ledger: %s' % args.ledger)
    rows = []
    for k, v in st.items():
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        if not m:
            continue
        sm = SIZE.match((v.get('pc_size') or '').strip())
        rows.append((int(m.group(1), 16), int(sm.group(1), 16) if sm else 0, v))
    rows.sort(key=lambda r: r[0])
    rowed_at = set(a for a, _n, _v in rows)

    ptrs, bodies = [], []
    for a in range(DLO, DHI, 4):
        w = struct.unpack_from('<I', pe, DRAW + (a - DVA))[0]
        if TVA <= w < TVA + TLEN:
            ptrs.append(w)
            h = tx[w - TVA:w - TVA + 5]
            bodies.append(w + 0x10 if h in (b'\xe9\x0b\x00\x00\x00', b'\xe8\x0b\x00\x00\x00') else w)
    starts = sorted(set(bodies) | set(ptrs) | rowed_at)

    def body_bytes(b):
        j = bisect.bisect_right(starts, b)
        hi = min(starts[j] if j < len(starts) else TVA + TLEN, b + 0x1000)
        w = tx[b - TVA:hi - TVA]
        for p in range(len(w) - 1, -1, -1):
            if w[p] == 0xc3 and all(x in (0xcc, 0x90, 0x00) for x in w[p + 1:]):
                return w[:p + 1]
        p = w.find(b'\xc3')
        return w[:p + 1] if p >= 0 else w

    def walk(d):
        """⛔ A BYTE-SCAN CLASSIFIER MISCOUNTS WHENEVER AN OPERAND CONTAINS AN OPCODE BYTE.
        The first version of this file counted every 0x68/0xb9/0xe8 anywhere in the body, and the
        registration-ctor control came back 61 against the 76 that family is known to contain: a
        vtable or string address holding one of those bytes invented an extra push or call. So the
        body is WALKED positionally, advancing by real instruction lengths, and anything the walker
        cannot place is counted -- a body that does not decode cleanly is reported rather than
        classified on a guess."""
        pushes, calls, fpu, c705, c605, recv, vtst, unknown = [], 0, 0, 0, 0, [], [], 0
        i = 0
        while i < len(d):
            o = d[i]
            two = d[i:i + 2]
            if o == 0xc3:
                break
            if o == 0x68 and i + 5 <= len(d):
                pushes.append(struct.unpack_from('<I', d, i + 1)[0]); i += 5
            elif o == 0x6a and i + 2 <= len(d):
                i += 2
            elif o == 0xb9 and i + 5 <= len(d):
                recv.append(struct.unpack_from('<I', d, i + 1)[0]); i += 5
            elif o == 0xe8 and i + 5 <= len(d):
                calls += 1; i += 5
            elif two == b'\xc7\x05' and i + 10 <= len(d):
                c705 += 1; vtst.append(struct.unpack_from('<I', d, i + 2)[0]); i += 10
            elif two == b'\xc6\x05' and i + 7 <= len(d):
                c605 += 1; i += 7
            elif two in FPU2 and i + 6 <= len(d):
                fpu += 1; i += 6
            elif two == b'\xdc\xc0':
                i += 2
            elif o in (0xa0, 0xa1, 0xa2, 0xa3) and i + 5 <= len(d):
                i += 5
            elif two in (b'\x8b\x0d', b'\x8b\x15', b'\x8b\x05',
                         b'\x89\x0d', b'\x89\x15', b'\x89\x05') and i + 6 <= len(d):
                i += 6
            elif o == 0xb0 and i + 2 <= len(d):
                i += 2
            else:
                unknown += 1; i += 1
        return pushes, calls, fpu, c705, c605, recv, vtst, unknown

    def classify(d):
        pushes, calls, fpu, c705, c605, recv, vtst, unknown = walk(d)
        if unknown:
            return 'undecoded', pushes
        # The t296 self-check, length-independent: one push, one call, one `c7 05 <dst> <vt>`, and
        # dst == the `mov ecx` receiver. recv/vtst come from the WALKER above -- an earlier revision
        # recomputed them here by byte-scanning and silently shadowed the walker's values, which is
        # what kept the control at 69 against the known 76 even after the walker was correct.
        if calls == 1 and len(pushes) == 1 and len(recv) == 1 and vtst and recv[0] in vtst:
            return 'registration-ctor', pushes
        if calls == 1 and len(pushes) >= 1:
            return 'ctor-with-literal', pushes
        if calls > 1:
            return 'multi-ctor-run', pushes
        if calls == 1:
            return 'call-only', pushes
        if fpu and not c705 and not c605:
            return 'x87-expression', pushes
        if c705 and not fpu:
            return 'imm-stores', pushes
        if c605:
            return 'byte-stores', pushes
        return 'other', pushes

    buckets = {}
    for b in bodies:
        d = body_bytes(b)
        if len(d) <= 1:
            continue
        cls, pushes = classify(d)
        lit = None
        for p in pushes:
            s = cstr(p)
            if s:
                lit = s
                break
        buckets.setdefault(cls, []).append((b, len(d), b in rowed_at, lit))

    out('%d table initializers classified' % sum(len(v) for v in buckets.values()))
    out('')
    out('%-20s %6s %7s %8s   %s' % ('class', 'total', 'rowed', 'UNROWED', 'example (unrowed)'))
    for cls, items in sorted(buckets.items(), key=lambda kv: -sum(1 for x in kv[1] if not x[2])):
        un = [x for x in items if not x[2]]
        ex = ''
        if un:
            b, n, _r, lit = un[0]
            ex = '0x%08x len=0x%-4x %s' % (b, n, (repr(lit) if lit else ''))
        out('%-20s %6d %7d %8d   %s' % (cls, len(items), len(items) - len(un), len(un), ex))

    out('')
    out('CONTROLS (families already worked)')
    reg = buckets.get('registration-ctor', [])
    lit = buckets.get('ctor-with-literal', [])
    out('  registration-ctor total %d, unrowed %d  %s'
        % (len(reg), sum(1 for x in reg if not x[2]),
           'PASS' if len(reg) == 76 and not any(not x[2] for x in reg) else '*** CHECK ***'))
    out('  ctor-with-literal total %d, unrowed %d  (t1073 swept 67 NoName, t1074 13 LRMSG_)'
        % (len(lit), sum(1 for x in lit if not x[2])))

    if args.cls:
        out('')
        un = [x for x in buckets.get(args.cls, []) if not x[2]]
        out('UNROWED in class %r: %d' % (args.cls, len(un)))
        for b, n, _r, l in sorted(un)[:args.top]:
            out('   0x%08x len=0x%-4x %s' % (b, n, repr(l) if l else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main())
