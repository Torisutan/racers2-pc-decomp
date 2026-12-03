# -*- coding: utf-8 -*-
"""ps2_vu_usage.py -- does a PS2 function use the VECTOR UNIT (COP2)?

-------------------------------------------------------------------------------------------------
WHY THIS EXISTS
-------------------------------------------------------------------------------------------------
"This routine is PS2-only because it is vector-unit code" is a tempting exclusion, and on the PS2
it is often TRUE -- VU0 macro-mode maths has no PC counterpart. t1181 nearly used it on
scTriangle.cpp's `FastOverlap` / `FastMinAxisOverlap`, whose very names invite it.

It is also an inference from a NAME until somebody counts instructions. This counts them.

MIPS R5900 encoding, bits 31..26:
    0x12  COP2   -- the VU0 macro-mode instruction block
    0x36  LQC2   -- load  quadword to a VU register
    0x3E  SQC2   -- store quadword from a VU register

-------------------------------------------------------------------------------------------------
THE CONTROL THAT MATTERS IS THE POSITIVE ONE
-------------------------------------------------------------------------------------------------
⛔ t1181's first run reported 0.0% on all twelve target bodies AND 0.0% on its "control", which
proves nothing whatever: a detector that never fires produces exactly that. The control had been
drawn from the same population as the targets -- the disjoint-control mistake this project keeps
making (t1163, t1170).
⭐ The control that settles it is WHOLE-IMAGE: if the detector finds COP2 *somewhere*, it works.
    scan of SLES_504.43: 428512 words -> COP2 1080, LQC2 258, SQC2 129, first at 0x0020419c.
So the zeros on scTriangle.cpp are REAL: those bodies are ordinary scalar FPU code and the
"Fast" in their names does NOT mean vector unit.

(!) WHAT A NON-ZERO COUNT DOES AND DOES NOT MEAN. It means the body touches the VU, which is a
strong reason to expect no PC counterpart. It is NOT by itself a platform exclusion -- t1180's rule
still applies: say which PC thing occupies the role.

    python tools/ps2_vu_usage.py --control
    python tools/ps2_vu_usage.py 0x0022C980 0xde8
"""
import os, sys, struct

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ELF = os.path.join(ROOT, 'docs', 'reference', 'LR2', 'SLES_504.43')

COP2, LQC2, SQC2 = 0x12, 0x36, 0x3E


def segments():
    raw = open(ELF, 'rb').read()
    assert raw[:4] == b'\x7fELF', 'not an ELF'
    e_phoff = struct.unpack_from('<I', raw, 0x1C)[0]
    e_phentsize = struct.unpack_from('<H', raw, 0x2A)[0]
    e_phnum = struct.unpack_from('<H', raw, 0x2C)[0]
    segs = []
    for i in range(e_phnum):
        o = e_phoff + i * e_phentsize
        t, off, va, _pa, fsz = struct.unpack_from('<IIIII', raw, o)
        if t == 1:
            segs.append((va, off, fsz))
    return raw, segs


def read_va(raw, segs, va, n):
    """(!) filesz-bounded on purpose: the ELF reader fabricates zeros past filesz (.bss et al)."""
    for v, off, fsz in segs:
        if v <= va and va + n <= v + fsz:
            return raw[off + (va - v):off + (va - v) + n]
    return None


def count(raw, segs, va, size):
    """-> (words, cop2, lqc2, sqc2) or None if the range is not in a loadable segment."""
    b = read_va(raw, segs, va, size)
    if b is None:
        return None
    n = c = l = s = 0
    for k in range(0, len(b) - 3, 4):
        op = struct.unpack_from('<I', b, k)[0] >> 26
        n += 1
        c += op == COP2
        l += op == LQC2
        s += op == SQC2
    return n, c, l, s


def whole_image(raw, segs):
    n = c = l = s = 0
    first = None
    for va, off, fsz in segs:
        b = raw[off:off + fsz]
        for k in range(0, len(b) - 3, 4):
            op = struct.unpack_from('<I', b, k)[0] >> 26
            n += 1
            if op == COP2:
                c += 1
                first = first if first is not None else va + k
            elif op == LQC2:
                l += 1
            elif op == SQC2:
                s += 1
    return n, c, l, s, first


def run_control():
    raw, segs = segments()
    n, c, l, s, first = whole_image(raw, segs)
    fires = (c + l + s) > 0
    print('POSITIVE CONTROL (whole image) -- a detector that never fires proves nothing:')
    print('   %d words -> COP2 %d, LQC2 %d, SQC2 %d%s'
          % (n, c, l, s, (', first at 0x%08x' % first) if first else ''))
    print('   detector FIRES: %s   %s' % (fires, 'PASS' if fires else 'FAIL'))
    # negative: a body measured at t1181 as scalar must still be zero
    r = count(raw, segs, 0x0022C980, 0xde8)
    zero = r is not None and (r[1] + r[2] + r[3]) == 0
    print('NEGATIVE CONTROL -- scTriangle::FastOverlap is scalar: %s   %s'
          % (r[1:] if r else None, 'PASS' if zero else 'FAIL'))
    ok = fires and zero
    print('ALL CONTROLS %s' % ('PASS' if ok else 'FAIL'))
    return ok


def main():
    if '--control' in sys.argv:
        sys.exit(0 if run_control() else 1)
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    raw, segs = segments()
    va, size = int(sys.argv[1], 16), int(sys.argv[2], 16)
    r = count(raw, segs, va, size)
    if r is None:
        print('0x%08x +0x%x is not inside a loadable segment' % (va, size))
        return 1
    n, c, l, s = r
    print('0x%08x +0x%-6x  words %-5d  COP2 %-4d LQC2 %-4d SQC2 %-4d  -> %s'
          % (va, size, n, c, l, s, 'USES THE VU' if c + l + s else 'scalar only'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
