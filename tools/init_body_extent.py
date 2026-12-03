# -*- coding: utf-8 -*-
"""WHERE DOES A CRT-TABLE INITIALIZER BODY END, AND WHAT DOES IT FILL? (t1131)

WHY THIS IS A TOOL AND NOT A HABIT
-----------------------------------
⛔⛔ Three consecutive ticks read past the end of a body, three different ways:

    t1128  "stop at the first `ret` followed by 0x90 padding"  -> ran 0x442 into a body of 0x1e0
           and handed back four literals belonging to the NEXT function, every one of them
           plausible for the object being named.
    t1129  bounded by the next rowed address, then took min..max over every `.data` operand
           -> a span of 0x15d9fc, because a body also READS far-off globals.
    t1130  the analyser written to fix t1129 read a flat 0x1400 bytes BEFORE applying the
           bound -> a confident 24-operand cluster at +0x750 in a body 0xeb long.

⭐ The bug is not any one heuristic.  A body has no self-evident end, so the end must be STATED
before anything is read.  That is what this file exists to make unforgettable.

THE RULE
--------
1. HARD BOUND FIRST: a body runs at most to the next rowed address, and never past the next
   table body's thunk.
2. Inside that bound, the end is the first `ret` (0xC3 / 0xC2) followed only by 0x90 padding.
3. Only then collect absolute `.data` operands, drop the ones that point at a C string, and
   CLUSTER what is left by value (gap <= 0x40).  The largest cluster is what the body fills;
   singletons scattered across the image are reads, not writes.

THE CONTROL IS ~800 BODIES WIDE AND IT IS FREE
-----------------------------------------------
Every table body the ledger already rows carries a recorded `pc_size`.  `--control` recomputes
the extent for each and compares.  ⭐ That is a regression test nobody had to write: the rows
were banked over eighty ticks by hand, so agreement is evidence about the rule, not about the
ledger.

⛔⛔ AND THE CONTROL POPULATION IS DISJOINT FROM THE USE POPULATION (t1146)
---------------------------------------------------------------------------
Read the sentence above again: *"every table body the ledger already ROWS carries a recorded
`pc_size`"*.  The control therefore scores this rule **only on bodies that are already banked**
-- and the rule is USED on the residue, which by definition has no recorded size.  The two sets
do not overlap at all, so a ~800-wide PASS says nothing about the bodies it is actually asked
about.

Measured at t1146 by `tools/init_constfold.py`, which parses the self-delimiting `fld / ops /
fstp / ret` form and therefore knows the true size without this tool: **27 of 537 const-fold
bodies get an extent longer than their own `ret`, the worst by 0x24d bytes.**  Every one of the
27 was UNROWED.  The mechanism: after the `ret` comes a single 0x90 pad and then an unrowed
function, so no hard bound stops the walk.

⭐ THIS IS THE THIRD OVER-READ IN THIS VEIN (t1128, t1130, now t1146) AND THE FIRST TIME THE
REASON IS STRUCTURAL RATHER THAN A BUG: the check that would have caught it cannot see the
cases it would have caught.  ⛔ Do not take a length from this tool for an UNROWED body when the
body's own shape can delimit it -- `init_constfold.py` does not, and neither should anything
else.

  python tools/init_body_extent.py --addr 0x004835e0
  python tools/init_body_extent.py --control
"""
import argparse
import bisect
import collections
import json
import os
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')

TLO, THI = 0x0053d004, 0x0053dee4
DATA_LO, DATA_HI = 0x0053d000, 0x00703b98


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


class Img(object):
    def __init__(self):
        pe = open(PE, 'rb').read()
        self.pe = pe
        ph = struct.unpack_from('<I', pe, 0x3C)[0]
        n = struct.unpack_from('<H', pe, ph + 6)[0]
        osz = struct.unpack_from('<H', pe, ph + 20)[0]
        self.secs = []
        for i in range(n):
            o = ph + 24 + osz + i * 40
            nm = pe[o:o + 8].rstrip(b'\x00').decode('latin-1')
            vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
            self.secs.append((nm, 0x00400000 + va, vsz, ro, rsz))

    def rd(self, va, k):
        for nm, base, vsz, ro, rsz in self.secs:
            if base <= va < base + max(vsz, rsz):
                off = ro + (va - base)
                r = self.pe[off:off + k]
                return r + b'\x00' * (k - len(r))
        return b'\x00' * k

    def cstr(self, va, n=96):
        b = self.rd(va, n)
        i = b.find(b'\x00')
        s = b[:i if i >= 0 else n]
        return s.decode('latin-1') if s and all(32 <= c < 127 for c in s) else None


def table_bodies(img):
    bodies = []
    for a in range(TLO, THI, 4):
        w = struct.unpack('<I', img.rd(a, 4))[0]
        if not w:
            continue
        b = img.rd(w, 5)
        t = w + 5 + struct.unpack('<i', b[1:5])[0] if b[0] in (0xE8, 0xE9) else w
        bodies.append((t, w))
    return bodies


def extent(img, t, hard):
    """(size, end_opcode) using the stated rule; hard is the exclusive upper bound.

    ⭐ A TAIL-CALL BODY HAS NO `ret` OF ITS OWN.  `mov ecx,<recv> / jmp <ctor>` (t1125) ends at
    the `jmp`, and looking for a `ret` walks into the next function -- which is exactly what the
    control caught: four rows recorded 0xa by hand, computed 0x1c or 0x10 by the first version
    of this rule.  The ledger was right and the tool was wrong.
    """
    n = max(0, hard - t)
    d = img.rd(t, n)
    for i in range(n):
        if d[i] in (0xC3, 0xC2):
            j = i + (3 if d[i] == 0xC2 else 1)
            if j >= n or all(c == 0x90 for c in d[j:min(n, j + 4)]):
                return (j, d[i])
        if d[i] == 0xE9 and i + 5 <= n:                       # jmp rel32
            tgt = t + i + 5 + struct.unpack_from('<i', d, i + 1)[0]
            if not (t <= tgt < t + n):                        # leaves the body: a tail call
                j = i + 5
                if j >= n or all(c == 0x90 for c in d[j:min(n, j + 4)]):
                    return (j, d[i])
    return (n, None)


def clusters(img, t, size):
    d = img.rd(t, size)
    vals = []
    for i in range(max(0, size - 4)):
        v = struct.unpack_from('<I', d, i)[0]
        if DATA_LO <= v < DATA_HI:
            s = img.cstr(v)
            if not (s and len(s) >= 5):
                vals.append((i, v))
    if not vals:
        return []
    uniq = sorted(set(v for _i, v in vals))
    cs, cur = [], [uniq[0]]
    for v in uniq[1:]:
        if v - cur[-1] <= 0x40:
            cur.append(v)
        else:
            cs.append(cur)
            cur = [v]
    cs.append(cur)
    offs = {v: [i for i, vv in vals if vv == v] for v in uniq}
    return sorted(((c[0], c[-1] + 4 - c[0], len(c),
                    min(min(offs[v]) for v in c), max(max(offs[v]) for v in c)) for c in cs),
                  key=lambda r: -r[2])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--addr')
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()

    img = Img()
    st = json.loads(open(args.ledger, 'rb').read().decode('latin-1'))['functions']
    rowaddr = sorted(a for a, _k, _v in LV.iter_rows(st))   # every rowed address, BOTH key spellings
    bodies = table_bodies(img)
    thunks = sorted(set(w for _t, w in bodies) | set(t for t, _w in bodies))

    def hard_bound(t):
        i = bisect.bisect_right(rowaddr, t)
        a = rowaddr[i] if i < len(rowaddr) else 0x7FFFFFFF
        j = bisect.bisect_right(thunks, t)
        b = thunks[j] if j < len(thunks) else 0x7FFFFFFF
        return min(a, b)

    if args.addr:
        t = int(args.addr, 16)
        hb = hard_bound(t)
        size, op = extent(img, t, hb)
        out('body 0x%08x   hard bound 0x%08x (0x%x bytes)   extent 0x%x, ends 0x%s'
            % (t, hb, hb - t, size, ('%02x' % op) if op else '?? no terminator'))
        for base, span, cnt, o0, o1 in clusters(img, t, size)[:6]:
            out('   cluster 0x%08x span 0x%-5x %3d operands at +0x%x..+0x%x'
                % (base, span, cnt, o0, o1))
        return 0

    if args.control:
        agree = diff = nosize = 0
        worst = []
        for t, _w in bodies:
            rec = LV.ledger_get(st, t)
            if not rec:
                continue
            try:
                want = int(str(rec.get('pc_size') or '0'), 16)
            except ValueError:
                want = 0
            if not want:
                nosize += 1
                continue
            got, _op = extent(img, t, hard_bound(t))
            if got == want:
                agree += 1
            else:
                diff += 1
                worst.append((t, want, got))
        out('CONTROLS (t1131)')
        out('  rowed table bodies with a recorded pc_size : %d' % (agree + diff))
        out('  extent reproduced exactly                  : %d' % agree)
        out('  disagreed                                  : %d' % diff)
        for t, want, got in worst[:8]:
            out('      0x%08x recorded 0x%-5x computed 0x%x' % (t, want, got))
        # ⚠ FOUR BODIES THE RULE CANNOT DO, PINNED SO A REGRESSION IS VISIBLE:
        #   0x004e8560 / 0x004e8580  a `jmp` that leaves the body but is not the terminator
        #   0x00414b00               a 0xC3 byte inside an instruction's operand, stopping early
        #   0x00406f50               ends 0xc short of the hand-recorded extent
        # The tool does NOT special-case them; it reports them, and `--control` fails if the SET
        # changes -- a new disagreement means the rule broke somewhere it used to work.
        KNOWN = {0x00406f50, 0x00414b00, 0x004e8560, 0x004e8580}
        got = set(t for t, _w, _g in worst)
        ok = (got == KNOWN)
        out('  verdict: %s -- the disagreeing set is exactly the four pinned at t1131 %s'
            % ('PASS' if ok else 'FAIL',
               '' if ok else '(new: %s, gone: %s)'
               % (sorted('0x%08x' % a for a in got - KNOWN),
                  sorted('0x%08x' % a for a in KNOWN - got))))
        # negative: no computed extent may cross the hard bound
        bad = sum(1 for t, _w in bodies if extent(img, t, hard_bound(t))[0] > hard_bound(t) - t)
        out('  negative: no computed extent crosses its hard bound   %s'
            % ('PASS' if bad == 0 else 'FAIL'))
        return 0 if (ok and bad == 0) else 1

    ap.print_help()
    return 2


if __name__ == '__main__':
    sys.exit(main())
