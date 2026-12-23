# -*- coding: utf-8 -*-
"""IS A PS2 OBJECT A FLOAT?  ASK WHICH REGISTER FILE THE CODE TOUCHES IT WITH. (t1121)

THE CLAIM
---------
A 4-byte object loaded with `lwc1` / stored with `swc1` is an FPU value; one loaded with `lw`
and stored with `sw` is an integer or a pointer.  MIPS makes this unambiguous because the two
register files have different opcodes, and the compiler cannot mix them for a scalar.

  => A CANDIDATE ORACLE OBJECT THAT THE PS2 CODE ONLY EVER TOUCHES WITH INTEGER OPCODES
     CANNOT BE THE DESTINATION OF A PC BODY THAT COMPUTES A FLOAT.

Why it matters here: `tools/header_constants.py` leaves 49 shared-header constant bodies
unbanked because their compiland owns a FREE 4-byte dynamic oracle object, so "no oracle name"
would be an unmeasured claim (nineteen such claims were found false in t1111-t1118).  Most of
those candidates are plainly integers by name -- `BrickID$1763`, `Inited$3051`,
`DefaultDetailLevel$3054`, `pNVRResource` -- but a name is a judgement.  This is the
measurement.

HOW IT READS THEM
-----------------
These objects live in `.sdata` / `.sbss`, which the EE compiler addresses `$gp`-relative, so a
scan for `lw/sw/lwc1/swc1` with `rs == $gp` and the matching 16-bit displacement finds every
access.  `$gp` is 0x003A9170 (t1096, derived from two attested symbols).  Objects outside the
small-data sections are reported as NOT-GP-ADDRESSED rather than guessed at.

⛔ ZERO ACCESSES IS NOT A VERDICT.  An object the EE compiler folded or inlined away has no
accesses at all; the tool says UNTOUCHED and declines.

  python tools/ps2_object_regclass.py --name cScrollingMenu::ASPECT_RATIO
  python tools/ps2_object_regclass.py --control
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
SMALL = ('.sdata', '.sbss')

INT_OPS = {0x20: 'lb', 0x21: 'lh', 0x23: 'lw', 0x24: 'lbu', 0x25: 'lhu',
           0x28: 'sb', 0x29: 'sh', 0x2B: 'sw'}
FPU_OPS = {0x31: 'lwc1', 0x39: 'swc1'}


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
            typ, off, vaddr, paddr, filesz, memsz = struct.unpack_from('<IIIIII', d, phoff + i * ps)
            if typ == 1:
                self.segs.append((vaddr, off, filesz, memsz))

    def rd(self, va, n):
        for vaddr, off, filesz, memsz in self.segs:
            if vaddr <= va < vaddr + memsz:
                k = va - vaddr
                if k < filesz:
                    return self.data[off + k:off + k + n]
                return b'\x00' * n
        return b''


def layout():
    objs = []
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if m:
            addr, size, sect, name, comp = m.groups()
            objs.append((name.strip(), comp.strip(), sect, int(addr, 16), int(size, 16)))
    return objs


def scan(elf, objs):
    """One pass over the loadable image: count gp-relative accesses per target address."""
    hits = collections.defaultdict(lambda: collections.Counter())
    for vaddr, off, filesz, memsz in elf.segs:
        blob = elf.data[off:off + filesz]
        for i in range(0, len(blob) - 3, 4):
            w = struct.unpack_from('<I', blob, i)[0]
            op = w >> 26
            if op not in INT_OPS and op not in FPU_OPS:
                continue
            if (w >> 21) & 31 != 28:               # rs must be $gp
                continue
            imm = w & 0xFFFF
            se = imm - 0x10000 if imm & 0x8000 else imm
            ea = (GP + se) & 0xFFFFFFFF
            hits[ea]['fpu' if op in FPU_OPS else 'int'] += 1
    return hits


def classify(hits, addr, size):
    c = collections.Counter()
    for a in range(addr, addr + max(size, 1)):
        if a in hits:
            c += hits[a]
    if not c:
        return 'UNTOUCHED', c
    if c['fpu'] and not c['int']:
        return 'FLOAT', c
    if c['int'] and not c['fpu']:
        return 'INTEGER', c
    return 'MIXED', c


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--name')
    ap.add_argument('--compiland')
    ap.add_argument('--control', action='store_true')
    args = ap.parse_args()

    elf = Elf()
    objs = layout()
    hits = scan(elf, objs)

    def report(rows):
        for name, comp, sect, addr, size in rows:
            if sect not in SMALL:
                out('  %-40s %-26s %-7s 0x%08x  NOT-GP-ADDRESSED' % (name[:40], comp, sect, addr))
                continue
            k, c = classify(hits, addr, size)
            out('  %-40s %-26s %-7s 0x%08x  %-10s %s'
                % (name[:40], comp, sect, addr, k, dict(c) or ''))

    if args.name:
        rows = [o for o in objs if o[0] == args.name]
        if not rows:
            out('no LR2.MAP object called %r' % args.name)
            return 1
        report(rows)
        return 0
    if args.compiland:
        report([o for o in objs if o[1] == args.compiland and o[2] in SMALL])
        return 0

    if args.control:
        out('CONTROLS (t1121)')
        # positive FLOAT: MF_IntoRunBlend is 1.0f/MF_IntoRunTime in all 67 compilands
        r = [o for o in objs if o[0] == 'MF_IntoRunBlend']
        ks = collections.Counter(classify(hits, o[3], o[4])[0] for o in r)
        p1 = ks['INTEGER'] == 0 and len(r) == 67
        out('  positive: MF_IntoRunBlend x%d -> %-34s %s'
            % (len(r), dict(ks), 'PASS' if p1 else 'FAIL'))
        # positive FLOAT: MF_IntoRunTime is the 0.5f partner
        r2 = [o for o in objs if o[0] == 'MF_IntoRunTime']
        ks2 = collections.Counter(classify(hits, o[3], o[4])[0] for o in r2)
        p2 = ks2['INTEGER'] == 0 and len(r2) == 67
        out('  positive: MF_IntoRunTime  x%d -> %-34s %s'
            % (len(r2), dict(ks2), 'PASS' if p2 else 'FAIL'))
        # negative: a pointer must never read FLOAT
        p3 = True
        for nm in ('pNVRResource', 'pTrianglesArray'):
            for o in [x for x in objs if x[0] == nm and x[2] in SMALL]:
                k, c = classify(hits, o[3], o[4])
                ok = k != 'FLOAT'
                p3 = p3 and ok
                out('  negative: %-22s %-26s -> %-10s %s'
                    % (nm, o[1], k, 'PASS' if ok else 'FAIL'))
        out('  (UNTOUCHED is a decline, not a verdict: the EE compiler folded that object away.)')
        return 0 if (p1 and p2 and p3) else 1

    ap.print_help()
    return 2


if __name__ == '__main__':
    sys.exit(main())
