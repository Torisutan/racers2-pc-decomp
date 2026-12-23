# -*- coding: utf-8 -*-
"""Recover the VALUES a PS2 compiland's `__sinit_<file>.cpp` writes.  (t1096)

WHY THIS EXISTS
---------------
Every initializer tick from t1060 to t1095 had to record "no PS2 value match is claimed",
because this game's PS2 `.rodata` reads as ZEROES for the compilands the loop works on --
their constants are filled in at load time, exactly as they are on PC.  The values are not
missing, they are in the LOADER: `__sinit_<file>.cpp` is ordinary MIPS code that stores
them.  Walking that code recovers them, and a PC initializer's immediates can then be
compared against the PS2 values BIT FOR BIT -- the strongest evidence class this project
has, and the one that named all five objects at t1096 after shape, size, order and
consumer had all come up silent.

HOW
---
A four-instruction interpreter is enough for this code shape:

    lui   rt, imm        ->  rt = imm << 16
    ori   rt, rs, imm    ->  rt = rs | imm
    addiu rt, rs, imm    ->  rt = rs + sign_extend(imm)
    sw    rt, imm(rs)    ->  store[rs + sign_extend(imm)] = rt

Anything else is skipped, which is safe because a skipped instruction can only leave a
register STALE, and a stale register produces a store at an address that does not match any
oracle object -- a miss, never a wrong value at a right address.  ⭐ Read the reported
address before believing a value: the walk does not model branches, delay slots, loads or
the FPU.

WHAT IT IS NOT
--------------
* It does NOT decode `swc1` (FPU stores) or values that arrive through a LOAD rather than
  an immediate; those addresses come back with value 0 and are flagged `?`.
* `$zero` (r0) reads as 0, which is correct, but so does an untracked register -- so a
  reported 0.0 is weaker evidence than a reported non-zero.  The PC side usually has the
  non-zero fields, which is what makes the comparison work.
* `jal`/`jalr` clobber the caller-saved registers (t1097).  A store of one of those after a
  call prints `?`, because the value came from the callee and this walk cannot see it.
  Without that, a leftover `this` pointer gets reported as the stored value.
* It proves the VALUE at an ADDRESS.  The oracle still supplies the NAME for that address.
* ⛔ "0 stores" MEANS "NO `sw`", NOT "DOES NOTHING" (t1097).  __sinit_CinematicGameInterfaceLR2.cpp
  reports zero stores and is still 0x3C bytes of code -- room for the String24 constructor CALL
  that builds its NoName.  Constructors are calls, and calls are not stores.

  python tools/ps2_sinit_values.py --compiland "CinematicOperator.cpp"
  python tools/ps2_sinit_values.py --compiland "CinematicOperator.cpp" --control
"""
import argparse
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
ELF = os.path.join(REPO, 'docs', 'reference', 'LR2', 'SLES_504.43')
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def segments(b):
    phoff = struct.unpack_from('<I', b, 0x1C)[0]
    pes, pn = struct.unpack_from('<HH', b, 0x2A)
    segs = []
    for i in range(pn):
        o = phoff + i * pes
        t, off, va, pa, fsz, msz, fl, al = struct.unpack_from('<8I', b, o)
        if t == 1:
            segs.append((va, off, fsz))
    return segs


def file_off(segs, va):
    for va0, off, fsz in segs:
        if va0 <= va < va0 + fsz:
            return off + va - va0
    return None


ROW = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\S+)\s+(.*?)\t\((.*?)\)\s*$')


def oracle_objects(compiland):
    """Every addressed LR2.MAP row belonging to this compiland, as (addr, size, sec, name)."""
    objs = []
    sinit = None
    for line in open(MAP, encoding='latin-1'):
        m = ROW.match(line)
        if not m:
            continue
        addr, size, sec, name, owner = m.groups()
        if owner.strip() != compiland.strip():
            continue
        a, n = int(addr, 16), int(size, 16)
        if sec == '.init' and name.startswith('__sinit_'):
            sinit = (a, n)
        elif sec != '.text':
            objs.append((a, n, sec, name))
    return sinit, sorted(objs)


GP = 0x003A9170


# t1216: store opcodes this walk does NOT model.  The address is still recoverable; the value is
# not.  Reported so a zero store count can never be read as "this __sinit writes nothing".
SKIPPED_STORES = {0x39: 'swc1', 0x3d: 'sdc1', 0x3f: 'sd', 0x2A: 'swl', 0x2E: 'swr'}
LAST_SKIPPED = {}


def walk(b, segs, lo, size, want_bytes=False):
    o0 = file_off(segs, lo)
    if o0 is None:
        raise SystemExit('__sinit address 0x%08x not in a PT_LOAD segment' % lo)
    # t1097: r28 is $gp, set once at program start and never by this code.  Recovered from
    # two independently attested gp-relative symbols: cMobilePhysics::AccelDueToGravity is
    # 0x003A1258 and PS2 ChangeGravity writes it as gp+0xffff80e8, while
    # cMobilePhysics::PhysicsDampingConst is 0x003A2830 and is written as gp+0xffff96c0.
    # Both give gp == 0x003A9170, and the pair is a two-point check, not one.
    # ⛔⛔ t1216: THE SUMMARY LINE USED TO READ "0 word stores, 0 byte/halfword stores recovered"
    # FOR A BODY THAT DOES CONTAIN A STORE.  __sinit_Lego Racer.cpp has a single `swc1` (an FPU
    # store this walk does not model) and printed as though it wrote nothing -- and "writes
    # nothing" is exactly the kind of zero a tick then leans on.  The ADDRESS of an swc1/sdc1/sd
    # is computable even when the VALUE is not (same rs + sign-extended immediate), so collect
    # them and report them.  A zero must never be readable as "no store here".
    LAST_SKIPPED.clear()
    regs, store, bytes_ = {28: GP}, {}, {}
    for i in range(0, size, 4):
        w = struct.unpack_from('<I', b, o0 + i)[0]
        op, rs, rt, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
        se = (imm ^ 0x8000) - 0x8000
        if op == 0x0F:                      # lui
            regs[rt] = imm << 16
        elif op == 0x0D:                    # ori
            regs[rt] = regs.get(rs, 0) | imm
        elif op == 0x09:                    # addiu
            regs[rt] = (regs.get(rs, 0) + se) & 0xFFFFFFFF
        elif op == 0x03 or (op == 0 and (w & 0x3F) == 0x09):   # jal / jalr
            # t1097: a call clobbers the caller-saved registers, so anything they held
            # afterwards is NOT a value this walk established.  Without this, a register
            # left over from building a constructor's `this` argument gets reported as the
            # stored value -- which is exactly how cCinematicOperator::m_pNULLCam first
            # came back holding the address of NoName.  Clobbered registers store as None.
            for r in list(range(1, 16)) + [24, 25, 31]:
                regs.pop(r, None)
        elif op == 0x2B:                    # sw
            regs[0] = 0
            store[(regs.get(rs, 0) + se) & 0xFFFFFFFF] = regs.get(rt, None)
        elif op in (0x28, 0x29):            # sb / sh  (t1099)
            # A cBGRA is four BYTES, so a colour constant is built with sb, not sw, and a
            # walk that models only sw reports the object as entirely unwritten.  That is
            # how Menu.cpp's three colour objects came back empty at first.
            regs[0] = 0
            v = regs.get(rt, None)
            n = 1 if op == 0x28 else 2
            bytes_[(regs.get(rs, 0) + se) & 0xFFFFFFFF] = (None if v is None
                                                           else v & (0xFF if n == 1 else 0xFFFF), n)
        elif op in SKIPPED_STORES:          # t1216: modelled for ADDRESS only, never for value
            LAST_SKIPPED[(regs.get(rs, 0) + se) & 0xFFFFFFFF] = SKIPPED_STORES[op]
    return (store, bytes_) if want_bytes else store


def asf(v):
    return struct.unpack('<f', struct.pack('<I', v))[0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--compiland', required=True, help='exactly as LR2.MAP spells it')
    ap.add_argument('--control', action='store_true',
                    help='also run the t1096 positive control (CinematicOperator\'s three '
                         'world vectors and two scale tables) and a negative control')
    ap.add_argument('--raw', action='store_true', help='print every store, ungrouped')
    args = ap.parse_args()

    b = open(ELF, 'rb').read()
    segs = segments(b)
    sinit, objs = oracle_objects(args.compiland)
    if not sinit:
        out('no __sinit_ symbol in LR2.MAP for %r -- check the spelling against the map'
            % args.compiland)
        return 1
    out('__sinit_%s at 0x%08x, 0x%x bytes; %d addressed data objects in the oracle'
        % (args.compiland, sinit[0], sinit[1], len(objs)))
    store, bstore = walk(b, segs, sinit[0], sinit[1], want_bytes=True)
    out('  %d word stores, %d byte/halfword stores recovered' % (len(store), len(bstore)))
    if LAST_SKIPPED:
        by = {}
        for a, k in LAST_SKIPPED.items():
            by.setdefault(k, []).append(a)
        out('  ** %d STORE(S) THIS WALK DOES NOT MODEL -- address known, VALUE NOT ESTABLISHED **'
            % len(LAST_SKIPPED))
        for k in sorted(by):
            for a in sorted(by[k]):
                # objs entries are (addr, size, sec, name)
                nm = [o for o in objs if o[0] <= a < o[0] + max(o[1], 1)]
                out('     %-5s 0x%08x   %s' % (k, a, ('%-8s %s' % (nm[0][2], nm[0][3]))
                                               if nm else '(no oracle object at this address)'))
    else:
        out('  (no unmodelled store opcodes in this body)')

    if args.raw:
        for a in sorted(store):
            v = store[a]
            out('    w 0x%08x = %s' % (a, '?? (clobbered by a call -- value NOT established)'
                                       if v is None else '0x%08x  %s' % (v, asf(v))))
        # t1100: --raw printed only the word stores, which is the same blind spot the sw-only
        # walk had at t1099 one level up -- the byte stores were recovered and then not shown.
        for a in sorted(bstore):
            v, n = bstore[a]
            out('    %s 0x%08x = %s' % ('b' if n == 1 else 'h', a,
                                        '??' if v is None else '0x%0*x' % (2 * n, v)))

    for a, n, sec, name in objs:
        vals = [k for k in sorted(store) if a <= k < a + n]
        bvals = [k for k in sorted(bstore) if a <= k < a + n]
        if not vals and not bvals:
            continue
        if bvals and not vals:
            out('  %-8s 0x%08x  0x%-5x %s   [BYTE stores]' % (sec, a, n, name))
            out('        %s' % ' '.join(
                '%02x' % bstore[k][0] if bstore.get(k) and bstore[k][0] is not None else '??'
                for k in range(a, a + n)))
            continue
        out('  %-8s 0x%08x  0x%-5x %s' % (sec, a, n, name))
        floats = []
        for k in range(a, a + n, 4):
            v = store.get(k)
            floats.append('?' if v is None else ('%g' % asf(v)))
        for i in range(0, len(floats), 12):
            out('        %s' % ' '.join(floats[i:i + 12]))

    if args.control:
        out('')
        out('CONTROLS (t1096)')
        s2 = walk(b, segs, 0x00390B50, 0x75C)
        want = {0x0038A548: 0.0, 0x0038A550: 1.0, 0x0038A558: 1.0,
                0x0038A56C: 1.0, 0x0038A5E4: 2.0, 0x0038A644: 1.7}
        ok = all(abs(asf(s2.get(k, 0)) - v) < 1e-6 for k, v in want.items())
        out('  positive: CinematicOperator world vectors + scale heights  %s'
            % ('PASS' if ok else 'FAIL'))
        # t1097 gp check: the two symbols gp was derived from must resolve to themselves.
        g1 = (GP + ((0x80e8 ^ 0x8000) - 0x8000)) & 0xFFFFFFFF
        g2 = (GP + ((0x96c0 ^ 0x8000) - 0x8000)) & 0xFFFFFFFF
        gok = (g1 == 0x003A1258 and g2 == 0x003A2830)
        out('  gp base 0x%08x resolves AccelDueToGravity and PhysicsDampingConst  %s'
            % (GP, 'PASS' if gok else 'FAIL'))
        ok = ok and gok
        s3 = walk(b, segs, 0x00390B10, 0x3C)
        out('  negative: __sinit_CinematicGameInterfaceLR2.cpp emits no sw  %s'
            % ('PASS' if len(s3) == 0 else 'FAIL (%d stores)' % len(s3)))
        return 0 if ok and not s3 else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
