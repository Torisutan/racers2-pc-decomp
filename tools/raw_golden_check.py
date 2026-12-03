#!/usr/bin/env python3
"""raw_golden_check.py - desync-immune check: v2 golden bytes == raw OG PE bytes at the ledger address.

A #match-v2 golden stores every instruction's full bytes (first column, relocated operands included).
Concatenated, they must equal the retail image bytes at [pc_addr, pc_addr + len) - read straight out
of the PE file, with neither compiler nor disassembler involved. This verifies goldens that
audit_bytematch reports as SLICE (linear-sweep desync) and catches a golden pinned to the wrong address.

Positive control: every run also compares each golden one byte OFF (pc_addr+1); that must FAIL,
otherwise the check proves nothing for that golden (reported as WEAK).

  python tools/raw_golden_check.py                 all v2 goldens referenced by the ledger
  python tools/raw_golden_check.py --pc 0x47aed0   one row
Exit 1 if any MISMATCH / LENGTH / WEAK.
"""
import argparse, os, sqlite3, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
EXE = os.path.join(ROOT, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')


class PE:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        pe, = struct.unpack_from('<I', self.d, 0x3c)
        nsec, = struct.unpack_from('<H', self.d, pe + 6)
        optsz, = struct.unpack_from('<H', self.d, pe + 20)
        self.base, = struct.unpack_from('<I', self.d, pe + 24 + 28)
        self.secs = []
        for i in range(nsec):
            o = pe + 24 + optsz + i * 40
            vsz, va, rsz, roff = struct.unpack_from('<IIII', self.d, o + 8)
            self.secs.append((self.base + va, rsz, roff))

    def read(self, va, n):
        for s, rsz, roff in self.secs:
            if s <= va and va + n <= s + rsz:
                return self.d[roff + va - s: roff + va - s + n]
        return None


def golden_insns(path):
    """[(bytes, masked)] - masked = the skeleton text carries '#' (a reloc / masked operand, whose
    bytes in an obj-blessed golden are the obj's placeholder, not the linked value)."""
    with open(path, encoding='utf-8') as f:
        lines = f.read().splitlines()
    if not lines or not lines[0].startswith('#match-v2'):
        return None
    out = []
    for ln in lines[1:]:
        if not ln.strip() or ln.startswith('#'):
            continue
        tok, _, rest = ln.partition(' ')
        text, _, ln_len = rest.rpartition('|')
        try:
            b = bytes.fromhex(tok)
            n = int(ln_len.strip()) if ln_len.strip().isdigit() else len(b)
            # dumpbin prints at most 6 bytes per line and wraps the rest: the golden keeps the
            # PREFIX, the |N column is the true instruction length.
            out.append((b, n, '#' in text))
        except ValueError:
            return []
    return out


def compare(insns, og):
    """exact on the stored prefix of unmasked insns; masked insns: same leading opcode/modrm bytes
    (prefix minus a trailing 4-byte operand, or minus the last byte for short forms)."""
    pos, exact_all, masked = 0, True, 0
    for b, n, m in insns:
        o = og[pos:pos + len(b)]
        if len(og) < pos + n:
            return False, exact_all, masked
        if o != b:
            exact_all = False
            if not m:
                return False, False, masked
            keep = len(b) - 4 if len(b) >= 5 else len(b) - 1
            if o[:keep] != b[:keep]:
                return False, False, masked
            masked += 1
        pos += n
    return True, exact_all, masked


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--pc')
    ap.add_argument('-q', '--quiet', action='store_true')
    a = ap.parse_args()
    con = sqlite3.connect(f'file:{DB}?mode=ro', uri=True)
    pe = PE(EXE)
    q = "SELECT pc, size, golden FROM fn WHERE golden IS NOT NULL AND golden!=''"
    rows = con.execute(q + (' AND pc=?' if a.pc else ''), ((int(a.pc, 16),) if a.pc else ())).fetchall()
    tally = {}
    bad = 0
    for pc, size, g in rows:
        p = os.path.join(ROOT, g)
        if not os.path.exists(p):
            v = 'NOFILE'
        else:
            ins = golden_insns(p)
            if ins is None:
                v = 'V1'          # v1 golden: no bytes stored, not checkable here
            elif not ins:
                v = 'FORMAT'
            else:
                n = sum(k for _, k, _ in ins)
                og, off = pe.read(pc, n), pe.read(pc + 1, n)
                if og is None:
                    v = 'NOIMAGE'
                else:
                    ok, exact, nmask = compare(ins, og)
                    ok_off = compare(ins, off)[0] if off else False
                    if not ok:
                        v = 'MISMATCH'
                    elif ok_off:
                        v = 'WEAK'
                    elif size and n != size:
                        v = 'LENGTH'
                    else:
                        v = 'RAW-EXACT' if exact else 'RAW-OK'   # RAW-OK: masked reloc operands only
        tally[v] = tally.get(v, 0) + 1
        if v in ('MISMATCH', 'WEAK', 'LENGTH', 'FORMAT'):
            bad += 1
        if not a.quiet and (a.pc or v not in ('RAW-OK', 'RAW-EXACT', 'V1')):
            print(f'{v:9} {pc:#010x} size={size or 0:#x} {g}')
    print('RAW GOLDEN CHECK:', dict(sorted(tally.items())))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
