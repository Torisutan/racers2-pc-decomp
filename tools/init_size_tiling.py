# -*- coding: utf-8 -*-
"""THE EXACT-SIZE TILING: what a body WRITES, measured to the byte, against the oracle. (t1145)

WHY
---
Two of the strongest identifications in this vein were size tilings, and both were done by hand:

  t1141  0x0047e160 writes +0x000 .. +0x114, so the object ends at +0x118 -- and LR2.MAP gives
         Script Trigger Manager.cpp an FF_SOUND_INIT of exactly 0x118.
  t1144  0x0045b8c0 writes 0x0056f950 .. 0x0056f984 = 0x34 -- and CinematicDirector.cpp owns
         exactly one 0x34 object (`init`) while CinematicCamera.cpp, which the run rule would
         have chosen, owns NONE.

⭐ The lever is not "a size that matches".  It is **a size that matches EXACTLY ONE object in the
compiland, and matches NOTHING in the compilands the body could otherwise belong to.**  That is
elimination inside a closed set, with the size as the key.

HOW THE SPAN IS MEASURED
------------------------
Each store form carries its own width, so the end of the written region is known without a
decoder: `c7 05 A imm32` and `a3 A` and `89 0d A` and `d9 1d A` end at A+4, `c6 05 A imm8` at
A+1, `66 c7 05 A imm16` at A+2, and a `mov edi,A` + `mov ecx,N` + `rep movsd` ends at A+4N.

⛔ A `push imm32` OPERAND IS AN ARGUMENT, NEVER A DESTINATION (the t1073 lesson, repeated here
because this tool would otherwise stretch every span to whatever literal the body pushes).

⛔ AND A SPAN IS NOT AN OBJECT.  A body may fill two adjacent objects, or part of one.  The tool
reports the span and the candidates; it never concludes.  A tiling is evidence only when the
size is UNIQUE in one compiland and ABSENT from the alternatives.

⛔⛔ A SMALL SIZE IS NOT A TILING AT ALL -- MEASURED AT t1145
------------------------------------------------------------
The first run of this sweep returned three hits and **two were false**:

    0x004390a0  span 4  -> `pRegisterAwardDisplay` (.sdata 4)   -- the body is
                fld/fmul/fsub/fstp: a FLOAT CONSTANT, not a pointer
    0x00478bd0  span 4  -> `pRegisterLaser` (.sdata 4)          -- the body is
                fld/fadd st,st/fstp: 2*PI

Both passed "the size is unique in that compiland".  Both are nonsense, because **size 4 is 17%
of every data object the oracle names** (783 of 4607) and uniqueness inside one compiland does
not repair that -- 62 compilands own exactly one 4-byte object.

⭐ TWO FIXES, BOTH FREE:
  1. **The span must be DISCRIMINATING.**  Spans of 8 bytes or fewer are not offered at all, and
     the image-wide frequency of the size is printed beside every hit that is.
  2. **THE STORE FORM IS THE TYPE.**  A body whose only stores are `d9 1d` (fstp) writes a
     FLOAT; it cannot be a `pRegister*` pointer however well the size matches.  The kind is
     reported (FLOAT / SCALAR / BULK / MIXED) so a type clash is visible before a name is.

⭐⭐ The lesson generalises past this tool: **a key with 783 collisions is not a key.**  Ask how
rare the match is before asking whether it is unique.

  python tools/init_size_tiling.py --control
  python tools/init_size_tiling.py --unrowed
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
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

MAP = os.path.join(os.path.dirname(HERE), 'docs', 'reference', 'LR2.MAP')
LAY = H.LAY
DATA_LO, DATA_HI = 0x0053d000, 0x00703b98


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def span_of(img, t, size):
    """(lo, hi) of the .data region this body writes, or None.

    ⛔⛔ t1151: this used to be a BYTE SCAN, and a byte scan desynchronises on the first
    immediate or displacement containing an opcode byte -- `e8 5c 68 04 00` (a call) reads as a
    `push` and every instruction after it is misread.  It now delegates to
    tools/init_decode.py, which decodes from the entry point and STOPS at anything it cannot
    decode rather than guessing.  ⭐ And the span is derived from the SET of written bytes, so a
    sparse body reports its runs instead of a fabricated [min,max] interval (the t1129/t1132
    error, which this tool had quietly reintroduced).
    """
    import init_decode as _D
    s, _stop = _D.writes(img.rd(t, size))
    if not s:
        return None
    runs = _D.runs_of(s)
    return (runs[0][0], runs[-1][1]) if len(runs) == 1 else (min(s), max(s) + 1)


def span_runs(img, t, size):
    """the SET-based runs, so a caller can tell a dense object from a scattered write."""
    import init_decode as _D
    s, stop = _D.writes(img.rd(t, size))
    return _D.runs_of(s), stop


def _legacy_span_of(img, t, size):
    """the pre-t1151 byte scan, kept only so the defect stays reproducible."""
    d = img.rd(t, size)
    lo, hi = None, None
    pend_dst, pend_cnt = None, None

    def mark(a, w):
        nonlocal lo, hi
        if not (DATA_LO <= a < DATA_HI):
            return
        lo = a if lo is None else min(lo, a)
        hi = a + w if hi is None else max(hi, a + w)

    i = 0
    while i < len(d) - 1:
        b = d[i]
        if b == 0xC7 and d[i + 1] == 0x05 and i + 10 <= len(d):
            mark(struct.unpack_from('<I', d, i + 2)[0], 4); i += 10; continue
        if b == 0x66 and d[i + 1] == 0xC7 and d[i + 2] == 0x05 and i + 9 <= len(d):
            mark(struct.unpack_from('<I', d, i + 3)[0], 2); i += 9; continue
        if b == 0xC6 and d[i + 1] == 0x05 and i + 7 <= len(d):
            mark(struct.unpack_from('<I', d, i + 2)[0], 1); i += 7; continue
        if b == 0xA3 and i + 5 <= len(d):
            mark(struct.unpack_from('<I', d, i + 1)[0], 4); i += 5; continue
        if b == 0x89 and d[i + 1] in (0x05, 0x0D, 0x15, 0x1D, 0x25, 0x2D, 0x35, 0x3D) \
                and i + 6 <= len(d):
            mark(struct.unpack_from('<I', d, i + 2)[0], 4); i += 6; continue
        if b == 0xD9 and d[i + 1] == 0x1D and i + 6 <= len(d):
            mark(struct.unpack_from('<I', d, i + 2)[0], 4); i += 6; continue
        if b == 0xBF and i + 5 <= len(d):                      # mov edi, imm32
            pend_dst = struct.unpack_from('<I', d, i + 1)[0]; i += 5; continue
        if b == 0xB9 and i + 5 <= len(d):                      # mov ecx, imm32
            pend_cnt = struct.unpack_from('<I', d, i + 1)[0]; i += 5; continue
        if b == 0xF3 and d[i + 1] == 0xA5:                     # rep movsd
            if pend_dst is not None and pend_cnt:
                mark(pend_dst, 4 * pend_cnt)
            pend_dst = None; i += 2; continue
        if b == 0xB9 and i + 5 <= len(d):
            i += 5; continue
        if b == 0x68:                                          # ⛔ push: an ARGUMENT
            i += 5; continue
        i += 1
    return (lo, hi) if lo is not None else None


def load(ledger):
    img = E.Img()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    objs = collections.defaultdict(list)
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if m and m.group(3) not in ('.text', '.init', '.ctor', '.dtor'):
            objs[m.group(5).strip()].append((m.group(4).strip(), m.group(3),
                                             int(m.group(1), 16), int(m.group(2), 16)))
    rowaddr = sorted(a for a, _k, _v in LV.iter_rows(st))   # every rowed address, BOTH key spellings
    bodies = E.table_bodies(img)
    thunks = sorted(set(w for _t, w in bodies) | set(t for t, _w in bodies))

    def hard(t):
        i = bisect.bisect_right(rowaddr, t)
        a = rowaddr[i] if i < len(rowaddr) else 0x7FFFFFFF
        j = bisect.bisect_right(thunks, t)
        b = thunks[j] if j < len(thunks) else 0x7FFFFFFF
        return min(a, b)
    return img, st, objs, bodies, hard


def uniq_by_size(objs, comp, n):
    """objects of compiland `comp` whose oracle size is exactly n."""
    return [o for o in objs.get(comp, []) if o[3] == n]


MIN_SPAN = 0x9          # ⛔ t1145: 4 and 8 are 22% of all oracle objects between them.


def store_kind(img, t, size):
    """FLOAT / SCALAR / BULK / MIXED -- the store form IS the type (t1145)."""
    d = img.rd(t, size)
    k = set()
    i = 0
    while i < len(d) - 1:
        if d[i] == 0xD9 and d[i + 1] == 0x1D:
            k.add('FLOAT'); i += 6; continue
        if (d[i] == 0xC7 and d[i + 1] == 0x05) or d[i] == 0xA3 or \
                (d[i] == 0x89 and d[i + 1] in (0x05, 0x0D, 0x15, 0x1D, 0x25, 0x2D, 0x35, 0x3D)):
            k.add('SCALAR'); i += 1; continue
        if d[i] == 0xF3 and d[i + 1] == 0xA5:
            k.add('BULK'); i += 2; continue
        i += 1
    if not k:
        return '-'
    return k.pop() if len(k) == 1 else 'MIXED'


def size_freq(objs):
    f = collections.Counter()
    for lst in objs.values():
        for o in lst:
            f[o[3]] += 1
    return f


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--unrowed', action='store_true')
    ap.add_argument('--ledger', default=E.LEDGER)
    args = ap.parse_args()
    img, st, objs, bodies, hard = load(args.ledger)

    if args.control:
        out('CONTROLS (t1145) -- the two tilings that were done BY HAND must reproduce')
        cases = [(0x0047e160, 0x11d, 0x00572bf0, 0x118, 'Script Trigger Manager.cpp',
                  'FF_SOUND_INIT'),
                 (0x0045b8c0, 0x51, 0x0056f950, 0x34, 'CinematicDirector.cpp', 'init')]
        ok = True
        for t, blen, base, size, comp, nm in cases:
            sp = span_of(img, t, blen)
            good = sp == (base, base + size)
            u = uniq_by_size(objs, comp, size)
            uniq = len(u) == 1 and u[0][0] == nm
            ok = ok and good and uniq
            out('  0x%08x span %s  want 0x%08x..0x%08x   %s'
                % (t, ('0x%08x..0x%08x' % sp) if sp else 'NONE', base, base + size,
                   'PASS' if good else 'FAIL'))
            out('      %s owns exactly one 0x%x object and it is %s   %s'
                % (comp, size, nm, 'PASS' if uniq else 'FAIL'))
        # ⛔ NEGATIVE: the alternative compiland the run rule would have picked must own NONE
        alt = uniq_by_size(objs, 'CinematicCamera.cpp', 0x34)
        out('  negative: CinematicCamera.cpp owns NO 0x34 object                %s'
            % ('PASS' if not alt else 'FAIL'))
        # ⛔ NEGATIVE: a pushed literal must not stretch the span
        # ⛔⛔ t1151: this control USED to collect pushes with a byte scan and printed
        # ['0x553888', '0x78680004', '0x53e178', '0x6b90004'] -- two of which are not addresses
        # at all, but the displacement of a `call rel32` misread as a `push`.  It PASSED anyway,
        # printing its own evidence of being broken.  It now decodes.
        import init_decode as _D
        _ins, _stop = _D.decode(img.rd(0x0045b8c0, 0x51))
        pushed = [a for _o, m, a, _v in _ins if m == 'push']
        sp = span_of(img, 0x0045b8c0, 0x51)
        nop = (_stop == 0x51 and len(pushed) == 2
               and all(not (sp[0] <= p < sp[1]) for p in pushed if DATA_LO <= p < DATA_HI))
        out('  negative: the 2 DECODED pushes %s lie outside the span   %s'
            % ([hex(p) for p in pushed], 'PASS' if nop else 'FAIL'))
        return 0 if (ok and not alt and nop) else 1

    if args.unrowed:
        runs, owner, indep, name = __import__('audit_run_attribution').build(args.ledger)
        run_comp = {}
        for r in runs:
            cs = set(owner[t] for _l, _h, t in r if owner.get(t))
            if len(cs) == 1:
                for _l, _h, t in r:
                    run_comp[t] = list(cs)[0]
        freq = size_freq(objs)
        hits = 0
        for t, _w in bodies:
            if LV.ledger_has(st, t):
                continue
            size, _op = E.extent(img, t, hard(t))
            if not size:
                continue
            sp = span_of(img, t, size)
            comp = run_comp.get(t)
            if not sp or not comp:
                continue
            n = sp[1] - sp[0]
            if n < MIN_SPAN:            # ⛔ t1145: not a tiling, just a dword
                continue
            u = uniq_by_size(objs, comp, n)
            if len(u) == 1 and not any(u[0][0] in (v.get('ps2_name') or '')
                                       for v in st.values()):
                hits += 1
                out('  0x%08x  span 0x%08x..0x%08x (0x%-4x %3d image-wide)  %-9s %-28s -> %s %s'
                    % (t, sp[0], sp[1], n, freq[n], store_kind(img, t, size), comp,
                       u[0][0], u[0][1]))
        out('unrowed bodies whose span size is UNIQUE in their run compiland '
            'and >= 0x%x: %d' % (MIN_SPAN, hits))
        return 0
    return 0


if __name__ == '__main__':
    sys.exit(main())
