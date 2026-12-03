# -*- coding: utf-8 -*-
"""WHICH OBJECTS DOES A COMPILAND'S `__sinit_` ACTUALLY WRITE?  FPU PATH INCLUDED. (t1122)

WHY
---
t1096's walker models the integer path -- `lui`/`ori`/`addiu`/`sw` (+`sb`/`sh` at t1099) --
and reports ZERO stores for a compiland whose load-time constants are FLOATS, because those
are built in the FPU and stored with `swc1`.  `__sinit_Script Actor.cpp` is nine useful
instructions and the old walker recovered nothing from it.

WHAT THIS ADDS
--------------
    lwc1  ft, off(rs)     f[ft] = <word at ea>
    mtc1  rt, fs          f[fs] = regs[rt]            (the lui/mtc1 way to get 1.0f)
    add.s/sub.s/mul.s/div.s fd, fs, ft
    swc1  ft, off(rs)     store[ea] = f[ft]

⭐⭐ THE USE IS AN ABSENCE, AND IT IS THE SHARPEST TEST IN THIS VEIN: **an object the
compiland's `__sinit_` does not write is not load-time initialised at all**, so no PC
dynamic-initializer body can be building it.  That eliminates a candidate outright, where the
register-class test (t1121) could only say "this is a float".

THE CONTROL IS 67 OBJECTS WIDE
------------------------------
Every one of the 67 compilands that include the shared header owns `MF_IntoRunBlend`, known
since t1111 to be `1.0f/0.5f == 2.0f` and known by address from LR2.MAP.  So the walk must
recover exactly 2.0f at that address, in every compiland where it recovers anything at all.
`--control` reports that count: at t1122 the walk resolves a store at 38 of the 67
addresses and the value is 2.0f in **all 38**; the other 29 are declines (a `__sinit_` the
walk cannot follow), never wrong answers.

⛔ WHAT IT IS NOT: branches, delay slots and calls are not modelled, so a compiland whose
`__sinit_` calls constructors yields nothing for those objects -- that is a DECLINE, not an
absence.  An absence claim needs the walk to have recovered SOMETHING for that compiland,
which `--control` and the per-compiland output both report.

  python tools/ps2_sinit_fpu.py --compiland "Script Actor.cpp"
  python tools/ps2_sinit_fpu.py --control
"""
import argparse
import collections
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
ELF = os.path.join(REPO, 'docs', 'reference', 'LR2', 'SLES_504.43')
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
GP = 0x003A9170
LAY = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\S+)\s+(.*?)\s*\(([^()]*?)\s*\)\s*$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


class Elf(object):
    def __init__(self):
        self.data = open(ELF, 'rb').read()
        d = self.data
        phoff = struct.unpack_from('<I', d, 0x1C)[0]
        ps = struct.unpack_from('<H', d, 0x2A)[0]
        pn = struct.unpack_from('<H', d, 0x2C)[0]
        self.segs = []
        for i in range(pn):
            typ, off, va, pa, filesz, memsz = struct.unpack_from('<IIIIII', d, phoff + i * ps)
            if typ == 1:
                self.segs.append((va, off, filesz, memsz))

    def rd(self, va, n):
        for vaddr, off, filesz, memsz in self.segs:
            if vaddr <= va < vaddr + memsz:
                k = va - vaddr
                if k < filesz:
                    return self.data[off + k:off + k + n]
                return b'\x00' * n
        return b''


def layout():
    sinit, objs = {}, collections.defaultdict(list)
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if not m:
            continue
        addr, size, sect, name, comp = m.groups()
        name, comp = name.strip(), comp.strip()
        if name.startswith('__sinit_') and sect == '.init':
            sinit[comp] = (int(addr, 16), int(size, 16))
        elif sect not in ('.text', '.init', '.ctor', '.dtor'):
            objs[comp].append((name, sect, int(addr, 16), int(size, 16)))
    return sinit, objs


def f32(b):
    return struct.unpack('<f', b)[0] if len(b) == 4 else 0.0


def walk(elf, addr, size):
    """Return {address: (raw_word, float_value)} for every store the walk can resolve."""
    regs = {28: GP}
    f = {}
    store = {}
    for a in range(addr, addr + size, 4):
        w = struct.unpack('<I', elf.rd(a, 4))[0]
        op = w >> 26
        rs, rt = (w >> 21) & 31, (w >> 16) & 31
        imm = w & 0xFFFF
        se = imm - 0x10000 if imm & 0x8000 else imm
        if op == 0x0F:
            regs[rt] = (imm << 16) & 0xFFFFFFFF
        elif op == 0x0D:
            regs[rt] = regs.get(rs, 0) | imm
        elif op == 0x09:
            regs[rt] = (regs.get(rs, 0) + se) & 0xFFFFFFFF
        elif op == 0x31:                                   # lwc1 ft, off(rs)
            if rs in regs:
                f[rt] = struct.unpack('<I', elf.rd((regs[rs] + se) & 0xFFFFFFFF, 4) or
                                      b'\0\0\0\0')[0]
        elif op == 0x39:                                   # swc1 ft, off(rs)
            if rs in regs and rt in f:
                ea = (regs[rs] + se) & 0xFFFFFFFF
                store[ea] = f[rt]
        elif op == 0x2B:                                   # sw
            if rs in regs and rt in regs:
                store[(regs[rs] + se) & 0xFFFFFFFF] = regs[rt]
        elif op == 0x11:                                   # cop1
            fmt = rs
            ft, fs, fd, fn = rt, (w >> 11) & 31, (w >> 6) & 31, w & 0x3F
            if fmt == 4:                                   # mtc1 rt, fs
                if rt in regs:
                    f[fs] = regs[rt]
            elif fmt == 16 and fn in (0, 1, 2, 3):         # add/sub/mul/div .s
                if fs in f and ft in f:
                    x = struct.unpack('<f', struct.pack('<I', f[fs]))[0]
                    y = struct.unpack('<f', struct.pack('<I', f[ft]))[0]
                    try:
                        v = [x + y, x - y, x * y, (x / y) if y else 0.0][fn]
                    except (ZeroDivisionError, OverflowError):
                        continue
                    f[fd] = struct.unpack('<I', struct.pack('<f', v))[0]
        elif op == 0x03 or (op == 0 and (w & 0x3F) == 0x09):   # jal / jalr -> clobber
            for r in list(range(1, 16)) + [24, 25, 31]:
                regs.pop(r, None)
            for r in list(f):
                if r < 20:
                    f.pop(r, None)
    return {a: (v, struct.unpack('<f', struct.pack('<I', v))[0]) for a, v in store.items()}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--compiland')
    ap.add_argument('--control', action='store_true')
    args = ap.parse_args()
    elf = Elf()
    sinit, objs = layout()

    if args.compiland:
        c = args.compiland
        if c not in sinit:
            out('no __sinit_ for %r in LR2.MAP' % c)
            return 1
        a, n = sinit[c]
        st = walk(elf, a, n)
        out('__sinit_%s at 0x%08x, 0x%x bytes -- %d store(s) recovered' % (c, a, n, len(st)))
        named = {o[2]: o for o in objs.get(c, [])}
        for ea in sorted(st):
            w, fv = st[ea]
            o = named.get(ea)
            out('   0x%08x = 0x%08x (%.9g)   %s'
                % (ea, w, fv, ('%s [%s]' % (o[0], o[1])) if o else '(no oracle object here)'))
        out('   objects of this compiland NOT written by __sinit_:')
        for o in sorted(objs.get(c, []), key=lambda x: x[2]):
            if o[2] not in st and o[3] == 4:
                out('        %-42s %-8s 0x%08x' % (o[0][:42], o[1], o[2]))
        return 0

    if args.control:
        blend = {}
        for line in open(MAP, encoding='latin-1'):
            m = LAY.match(line.rstrip('\n'))
            if m and m.group(4).strip() == 'MF_IntoRunBlend':
                blend[m.group(5).strip()] = int(m.group(1), 16)
        got = right = nostore = 0
        for c, ea in blend.items():
            if c not in sinit:
                continue
            a, n = sinit[c]
            st = walk(elf, a, n)
            if not st:
                nostore += 1
                continue
            if ea in st:
                got += 1
                if abs(st[ea][1] - 2.0) < 1e-6:
                    right += 1
        out('CONTROLS (t1122)')
        out('  compilands with an MF_IntoRunBlend and a __sinit_   : %d'
            % sum(1 for c in blend if c in sinit))
        out('  __sinit_ walks that recovered a store at its address: %d' % got)
        # The CLAIM is `right == got` -- every store the walk resolves at an MF_IntoRunBlend
        # address is exactly 2.0f.  The `got >= 30` half is only a liveness guard so a future
        # regression that breaks the walk fails loudly; 38 is the figure measured at t1122 and
        # the guard is deliberately set below it, not fitted to it.
        out('  ... and the value is exactly 2.0f (= 1.0f/0.5f)     : %d  %s'
            % (right, 'PASS' if right == got and got >= 30 else 'FAIL'))
        out('  walks that recovered nothing at all (DECLINE)       : %d' % nostore)
        return 0 if (right == got and got >= 30) else 1

    ap.print_help()
    return 2


if __name__ == '__main__':
    sys.exit(main())
