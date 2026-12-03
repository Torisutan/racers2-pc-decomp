# -*- coding: utf-8 -*-
"""EVERY x87 CONSTANT-FOLDING INITIALIZER, EVALUATED. (t1146)

WHAT THIS IS
------------
MSVC6 cannot fold a file-scope `const float` whose initialiser mentions another `const float`,
so it emits a tiny CRT-table body that recomputes it at load time.  EE-gcc folds them all, so
LR2.MAP names almost none of them.  `header_constants.py` (t1119/t1120) recognised exactly two
shapes of this -- `PI+PI` and `1.0f/K` -- and banked 300-odd rows from them.

⭐ **74 of the 126 unrowed bodies at t1146 are this family**, in shapes that tool never modelled:
`0.8f*3.0f-0.8f` (0x19, 26 bodies), further `1.0f/K` (0x13, 9), more `PI+PI` (0xf, 34), and a
handful of longer chains.  So the evaluator here is general: it walks

    fld <m32>  [ fadd|fsub|fmul|fdiv <m32> | fadd st,st | fchs | ... ]*  fstp <m32>  ret

and reports the VALUE, the destination and the store's compiland.

WHAT IT DOES NOT DO
-------------------
⛔ It does not name anything.  A value plus a compiland is a row only when the ABSENCE of an
oracle name has been MEASURED, which is the same test t1137/t1138 settled and is reused here
verbatim:

  * an object is CLAIMED only if some row's `ps2_name` names it -- a mention in `evidence` is
    a record of ELIMINATION, not a claim (t1127/t1137);
  * `Name$n` beside a 1-byte `init$n+1` guard is a function-local static, initialised lazily on
    first call, never from the file-scope table (t1127);
  * a `.rodata` candidate can be ELIMINATED BY VALUE -- it is inside the ELF's filesz, so its
    word is readable (t1138).  `.bss`/`.sbss` candidates are past filesz and UNREADABLE, and a
    zero read there is fabricated by the ELF reader, so they block instead.

⚠ The compiland comes from run-internal attribution, measured at ~96% over the 51 runs that can
be scored and UNTESTED for the other 315 (t1139, t1144).  That is why a row banked from here
records the value and the owner and invents no name.

  python tools/init_constfold.py --control
  python tools/init_constfold.py                 # census + what is bankable
"""
import argparse
import bisect
import collections
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import init_body_extent as E
import header_constants as H
import audit_run_attribution as A
import ps2_sinit_fpu as S
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

MAP = H.MAP
LAY = H.LAY
TRIO = ('NoName', 'MF_IntoRunTime', 'MF_IntoRunBlend')
# fld m32=d9 05, fadd m32=d8 05, fmul=d8 0d, fsub=d8 25, fdiv=d8 35, fsubr=d8 2d, fdivr=d8 3d
BIN = {0x05: ('+', lambda a, b: a + b), 0x0D: ('*', lambda a, b: a * b),
       0x25: ('-', lambda a, b: a - b), 0x35: ('/', lambda a, b: a / b if b else None),
       0x2D: ('r-', lambda a, b: b - a), 0x3D: ('r/', lambda a, b: a and b / a)}


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def evaluate(img, t, size):
    """-> (value, expr, dest) or None."""
    # ⛔⛔ t1146: `size` is ADVISORY ONLY.  A const-fold body is self-delimiting, so the parse
    # reads a fixed window and finds its own end; taking the length from init_body_extent made
    # this tool inherit that tool's over-reads AND its `size > 0x40` rejections.
    d = img.rd(t, 0x30)
    if d[0:2] != b'\xd9\x05':
        return None

    def f32(va):
        return struct.unpack('<f', img.rd(va, 4))[0]
    a = struct.unpack_from('<I', d, 2)[0]
    val, expr = f32(a), '%.9g' % f32(a)
    i = 6
    while i < len(d) - 1:
        if d[i] == 0xDC and d[i + 1] == 0xC0:                 # fadd st,st
            val, expr = val + val, '(%s)*2' % expr
            i += 2
            continue
        if d[i] == 0xD9 and d[i + 1] == 0xE0:                 # fchs
            val, expr = -val, '-(%s)' % expr
            i += 2
            continue
        if d[i] == 0xD8 and d[i + 1] in BIN and i + 6 <= len(d):
            b = struct.unpack_from('<I', d, i + 2)[0]
            op, fn = BIN[d[i + 1]]
            r = fn(val, f32(b))
            if r is None:
                return None
            val, expr = r, '(%s) %s %.9g' % (expr, op, f32(b))
            i += 6
            continue
        if d[i] == 0xD9 and d[i + 1] == 0x1D and i + 7 <= len(d):
            dest = struct.unpack_from('<I', d, i + 2)[0]
            # ⛔⛔ t1146: this used to require the `ret` to be the LAST byte of the extent, and
            # that made the tool inherit init_body_extent's over-reads.  A const-fold body is
            # SELF-DELIMITING -- fld / ops / fstp / ret -- so the true size is i+7 and the bytes
            # after it belong to whatever follows.  The control that caught this: the 2*PI cohort
            # measured 248 where header_constants.py, which reads a fixed window and ignores the
            # extent, measures 275.  27 bodies, all UNROWED, over-read by up to 0x15c bytes.
            return (val, expr, dest, i + 7) if d[i + 6] == 0xC3 else None
        return None
    return None


def analyse(ledger):
    img = E.Img()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    objs = collections.defaultdict(list)
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if m and m.group(3) not in ('.text', '.init', '.ctor', '.dtor'):
            objs[m.group(5).strip()].append((m.group(4).strip(), m.group(3),
                                             int(m.group(1), 16), int(m.group(2), 16)))
    runs, owner, indep, _n = A.build(ledger)
    run_comp = {}
    for r in runs:
        cs = set(owner[t] for _l, _h, t in r if owner.get(t))
        if len(cs) == 1:
            for _l, _h, t in r:
                run_comp[t] = list(cs)[0]

    rowaddr = sorted(a for a, _k, _v in LV.iter_rows(st))   # every rowed address, BOTH key spellings
    bodies = E.table_bodies(img)
    thunks = sorted(set(w for _t, w in bodies) | set(t for t, _w in bodies))

    def hard(t):
        i = bisect.bisect_right(rowaddr, t)
        a = rowaddr[i] if i < len(rowaddr) else 0x7FFFFFFF
        j = bisect.bisect_right(thunks, t)
        b = thunks[j] if j < len(thunks) else 0x7FFFFFFF
        return min(a, b)

    claimed = ' || '.join((v.get('ps2_name') or '') for v in st.values())
    elf = S.Elf()

    def infile(x):
        return any(va <= x < va + fs for va, _o, fs, _m in elf.segs)

    def free4(comp, value):
        lst = objs.get(comp, [])
        guards = set(o[0][5:] for o in lst if o[0].startswith('init$') and o[3] == 1)

        def local(nm):
            mm = re.search(r'\$(\d+)$', nm)
            return bool(mm) and any(g.isdigit() and 0 < int(g) - int(mm.group(1)) <= 2
                                    for g in guards)
        free, elim = [], []
        for o in lst:
            if o[3] != 4 or o[0] in TRIO or o[0].startswith(('init$', '@')):
                continue
            if o[1] not in ('.bss', '.sbss', '.rodata') or o[0] in claimed or local(o[0]):
                continue
            if o[1] == '.rodata' and infile(o[2]):
                w = struct.unpack('<I', elf.rd(o[2], 4))[0]
                fv = struct.unpack('<f', struct.pack('<I', w))[0]
                if abs(fv - value) > 1e-6:
                    elim.append((o[0], fv))
                    continue
            free.append(o[0])
        return free, elim

    rows = []
    for t, _w in bodies:
        size, _op = E.extent(img, t, hard(t))
        ev = evaluate(img, t, size)
        if not ev:
            continue
        val, expr, dest, truesz = ev
        comp = run_comp.get(t)
        f, el = free4(comp, val) if comp else ([], [])
        rows.append((t, truesz, val, expr, dest, comp, LV.ledger_has(st, t), f, el,
                     size or 0))
    return rows, st


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=E.LEDGER)
    args = ap.parse_args()
    rows, st = analyse(args.ledger)

    unrowed = [r for r in rows if not r[6]]
    out('x87 constant-folding bodies in the CRT table: %d  (rowed %d, unrowed %d)'
        % (len(rows), len(rows) - len(unrowed), len(unrowed)))
    shapes = collections.Counter('0x%x' % r[1] for r in rows)
    out('  by body size: %s' % dict(shapes.most_common(6)))
    bank = [r for r in unrowed if r[5] and not r[7]]
    blocked = [r for r in unrowed if r[5] and r[7]]
    nocomp = [r for r in unrowed if not r[5]]
    out('  BANKABLE (compiland known, no free 4-byte candidate) : %d' % len(bank))
    out('  blocked  (a free 4-byte candidate survives)          : %d' % len(blocked))
    out('  no compiland from the run                            : %d' % len(nocomp))
    # t1215: every truncation below now SAYS it is one.  The `r[7][:3]` on the blocked line was
    # the same display cap that cost t1213/t1214 a wrong rival set in the sibling tool
    # header_constants.py -- a listing is not a population.
    sb = sorted(bank)
    for r in sb[:40]:
        out('     bank 0x%08x  %-26s = %-14.9g -> 0x%08x  %s%s'
            % (r[0], r[3][:26], r[2], r[4], r[5],
               ('   [%d eliminated by value]' % len(r[8])) if r[8] else ''))
    if len(sb) > 40:
        out('     ... and %d more BANKABLE not shown' % (len(sb) - 40))
    sk = sorted(blocked)
    for r in sk[:8]:
        out('     blocked 0x%08x %-22s %-26s %d candidate(s): %s'
            % (r[0], '%.9g' % r[2], r[5], len(r[7]), ', '.join(r[7])))
    if len(sk) > 8:
        out('     ... and %d more blocked not shown' % (len(sk) - 8))

    if args.control:
        out('')
        out('CONTROLS (t1146)')
        # the three t1142 banks must re-evaluate to the values that were recorded by hand
        want = {0x004472a0: 2.0, 0x00475c10: 0.899999976158142, 0x00488950: 12.25}
        got = {r[0]: r[2] for r in rows if r[0] in want}
        p1 = all(abs(got.get(k, 1e9) - v) < 1e-6 for k, v in want.items())
        out('  t1142\'s three hand-evaluated values reproduce      %s  %s'
            % ('PASS' if p1 else 'FAIL', {hex(k): round(v, 6) for k, v in got.items()}))
        # the family must contain the 2*PI cohort header_constants already knows
        pis = [r for r in rows if abs(r[2] - 6.2831854820251465) < 1e-6]
        p2 = len(pis) >= 275
        out('  the 2*PI cohort is inside this family             %s  (%d)'
            % ('PASS' if p2 else 'FAIL', len(pis)))
        # NEGATIVE: a body that is not a pure fold must not evaluate
        p3 = evaluate(E.Img(), 0x0045b8c0, 0x51) is None
        over = [r for r in rows if r[9] != r[1]]
        out('  negative: the sInitCObject body does not evaluate  %s'
            % ('PASS' if p3 else 'FAIL'))
        # NEGATIVE: no bankable row may have a surviving free candidate
        p4 = all(not r[7] for r in bank)
        out('  negative: no bankable row has a free candidate     %s'
            % ('PASS' if p4 else 'FAIL'))
        out('  MEASURED: bodies whose true size differs from init_body_extent: %d of %d'
            % (len(over), len(rows)))
        out('     worst over-read: 0x%x bytes' % max([r[9] - r[1] for r in over] or [0]))
        return 0 if (p1 and p2 and p3 and p4) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
