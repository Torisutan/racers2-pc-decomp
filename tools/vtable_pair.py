#!/usr/bin/env python
"""Pair a PS2 `__vt` against a PC vtable, slot for slot, and name what each slot resolves to.

WHY (t990). Slot correspondence is the highest-yield anchoring lever, and it needs three facts
that are easy to get wrong by hand:
  * EGCS `__vt` carries TWO LEADING HEADER WORDS, so PS2 slot N is word N+2. MSVC has none.
  * A vtable's LENGTH must be known before any slot is trusted -- LR2.MAP's address table gives
    the PS2 size outright, which is why the oracle is read first and the bytes second.
  * An ALL-ZERO PS2 vtable means the class is ABSTRACT (pure virtual slots), not that the read
    failed. Exactly 8 of 345 `.vtables` symbols are all-zero, and this tool prints that census
    as its CONTROL so a zero result can never be mistaken for a broken reader again.

The PC side is read as data. Bodies are NOT disassembled here -- Ghidra does that.

⛔ The same slot index names different methods in different layouts. Two anchor slots must agree
before a mapping is used, and this tool does not assert that for you: it prints the pairing so
you can check it against sizes, arity and the bodies.

⛔⛔ AND FOR A MULTIPLE-INHERITANCE CLASS THE INDEX MAPPING DOES NOT EXIST AT ALL (t999, measured
on cWeaponBloodhound). EGCS emits ONE unified `__vt` of 49 slots; MSVC emits SEPARATE per-base
vtables, and the one this locator finds has 46. The correspondence is REGIONAL, not global: the
trailing derived-class run matched at a uniform -2 for SIX consecutive slots -- GetObjectSize,
GetTotalWeaponEffectTime, ActivateWeapon, UseWeapon, DeactivateWeapon, GetWeaponTarget -- while
in the middle PS2 slot 11 lands on the symbol PS2 keeps at slot 33. **Six consecutive exact
matches is exactly what a correct global mapping would look like, and it was still regional.**
Tell that a class is MI: it has `@88@` adjustor thunks. For those, a slot outside the matched run
-- the DESTRUCTOR at slot 0 above all -- CANNOT be read off this pairing.

Usage:
    python tools/vtable_pair.py --ps2 "cPS2ControlInterface::__vt" --pc 0x00535f84
    python tools/vtable_pair.py --census        # just the abstract-vtable census
"""
import argparse
import importlib.util
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
ELF = os.path.join(REPO, 'docs', 'reference', 'LR2', 'SLES_504.43')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
EGCS_HEADER_WORDS = 2


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def elf_reader(b):
    sh = struct.unpack_from('<I', b, 32)[0]
    se, sn, sx = struct.unpack_from('<HHH', b, 46)
    noff = struct.unpack_from('<10I', b, sh + sx * se)[4]
    secs = []
    for i in range(sn):
        nm, ty, fl, va, off, sz = struct.unpack_from('<6I', b, sh + i * se)
        secs.append((b[noff + nm:b.index(b'\0', noff + nm)].decode(), ty, va, off, sz))

    def rd(va, n):
        for s, ty, sva, off, sz in secs:
            if sva and sva <= va < sva + sz:
                if ty == 8:            # NOBITS: .bss, no file content at all
                    return None
                return b[off + (va - sva):off + (va - sva) + n]
        return None
    return rd


def pe_reader(pe):
    e = struct.unpack_from('<I', pe, 0x3C)[0]
    nsec = struct.unpack_from('<H', pe, e + 6)[0]
    opt = struct.unpack_from('<H', pe, e + 20)[0]
    base = struct.unpack_from('<I', pe, e + 24 + 28)[0]
    secs = []
    for i in range(nsec):
        o = e + 24 + opt + i * 40
        vs, va, rs, ro = struct.unpack_from('<4I', pe, o + 8)
        secs.append((base + va, vs, ro, rs))

    def rd(va, n):
        for sva, vs, ro, rs in secs:
            if sva <= va < sva + max(vs, rs):
                return pe[ro + (va - sva):ro + (va - sva) + n]
        return b''
    return rd


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ps2', help='oracle .vtables symbol name, e.g. "cFoo::__vt"')
    ap.add_argument('--pc', help='PC vtable address, hex')
    ap.add_argument('--slots', type=int, default=0, help='PC slots to read (default: same as PS2)')
    ap.add_argument('--census', action='store_true')
    ap.add_argument('--find-pc', metavar='CLASS',
                    help='locate the PC vtable by searching .rdata for a window containing the '
                         'ROWED method addresses of this class, then use it as --pc')
    args = ap.parse_args()

    spec = importlib.util.spec_from_file_location('verify_candidate',
                                                  os.path.join(HERE, 'verify_candidate.py'))
    vc = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vc)
    raw = open(os.path.join(REPO, 'docs', 'reference', 'LR2.MAP'), 'rb').read().decode('latin-1', 'replace')
    table = vc.map_table(raw)
    who = vc.resolver(table)
    vc.controls(table, who)

    b = open(ELF, 'rb').read()
    erd = elf_reader(b)
    vts = [r for r in table if r[2] == '.vtables']
    zero = []
    for r in vts:
        d = erd(r[0], min(r[1], 4096))
        if d is None or not any(struct.unpack_from('<%dI' % (len(d) // 4), d)):
            zero.append(r)
    out('CONTROL -- %d .vtables symbols; %d are ENTIRELY ZERO (= abstract, pure-virtual slots), '
        'so a zero read is a PROPERTY, not a failed reader.' % (len(vts), len(zero)))
    if args.census:
        for r in zero:
            out('   0x%08x +0x%-4x %-46s [%s]' % (r[0], r[1], r[3][:46], r[4]))
        return 0
    st_all = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    def ka0(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None

    if args.find_pc:
        # Every rowed PC address belonging to this class, by its ps2_name qualifier.
        pref = args.find_pc + '::'
        mine = sorted({ka0(k) for k, v in st_all.items()
                       if (v.get('ps2_name') or '').startswith(pref) and ka0(k)})
        if len(mine) < 3:
            out('only %d rowed method(s) for %s -- too few to locate a vtable safely'
                % (len(mine), args.find_pc))
            return 1
        prd = pe_reader(open(PE, 'rb').read())
        RLO, RHI = 0x0052F000, 0x0053D000
        blob = prd(RLO, RHI - RLO)
        words = struct.unpack_from('<%dI' % ((RHI - RLO) // 4), blob)
        want = set(mine)
        span = max(8, (args.slots or 16))
        best = None
        for i in range(len(words) - span):
            hits = sum(1 for w in words[i:i + span] if w in want)
            if best is None or hits > best[0]:
                best = (hits, RLO + i * 4)
        out('\n%s: %d rowed methods; densest .rdata window of %d slots is 0x%08x with %d of them'
            % (args.find_pc, len(mine), span, best[1], best[0]))
        # Extend to the maximal run of consecutive .text-pointing dwords around the window.
        #
        # t999: walking back over OWNED slots only was wrong -- it stopped immediately and left the
        # start inside a FLOAT CONSTANT POOL, so the first "slots" read 0x41700000 and 0x451c4000.
        # A vtable is a contiguous run of code pointers, and the pool is what bounds it, so bound
        # the table by what a pointer IS rather than by whose pointer it is.
        TLO, THI = 0x00401000, 0x00401000 + 0x12DA08

        def iscode(w):
            return TLO <= w < THI and w % 16 == 0

        # Anchor on a slot KNOWN to be one of ours -- the window's first index can itself be a
        # float, in which case expanding from it collapses to a single slot (seen at t999).
        w0 = (best[1] - RLO) // 4
        owned = [j for j in range(w0, min(w0 + span, len(words))) if words[j] in want]
        if not owned:
            out('NO window in .rdata contains any ROWED method of %s.' % args.find_pc)
            out('That is usually NOT an absence of vtable -- it means this class OVERRIDES FEW '
                'SLOTS and none of the overrides is rowed yet, so there is nothing here to find '
                'the table BY. Seen at t1009 on cSpline: 3 overrides out of 20 slots, none rowed, '
                'and an image-wide search for its 12 rowed methods found zero hits, correctly.')
            out('FALLBACK THAT WORKS: scan .rdata for any dword pointing into the PC address '
                'range OF THE COMPILAND (the span between its rowed neighbours) -- the unrowed '
                'overrides are in there. Then check whether the run you find starts with a 4-word '
                'registration vtable before taking its first slot as slot 0.')
            return 1
        i0 = owned[0]
        while i0 > 0 and iscode(words[i0 - 1]):
            i0 -= 1
        i1 = i0
        while i1 + 1 < len(words) and iscode(words[i1 + 1]):
            i1 += 1
        start = RLO + i0 * 4
        out('table bounded by the surrounding code-pointer run: 0x%08x .. 0x%08x (%d slots)'
            % (start, RLO + i1 * 4, i1 - i0 + 1))
        out('NOT DECIDED HERE: a dense window is a LOCATION, not a proof. Confirm the table by '
            'reading its slots against the PS2 order before trusting any single slot.')
        args.pc = hex(start)

    if not (args.ps2 and args.pc):
        out(__doc__)
        return 1

    hit = [r for r in vts if r[3] == args.ps2]
    if len(hit) != 1:
        out('%d .vtables rows named %r' % (len(hit), args.ps2))
        return 1
    va, sz = hit[0][0], hit[0][1]
    n = sz // 4
    d = erd(va, sz)
    pw = struct.unpack_from('<%dI' % n, d) if d else (0,) * n
    nslots = n - EGCS_HEADER_WORDS
    out('\nPS2 %s  0x%08x size 0x%x = %d words = %d header + %d SLOTS  [%s]'
        % (args.ps2, va, sz, n, EGCS_HEADER_WORDS, nslots, hit[0][4]))
    if any(pw[:EGCS_HEADER_WORDS]):
        out('   NOTE: header words are NOT both zero (%s) -- check the convention before trusting slots.'
            % ' '.join('%08x' % x for x in pw[:EGCS_HEADER_WORDS]))

    pca = int(args.pc, 16)
    pcn = args.slots or nslots
    prd = pe_reader(open(PE, 'rb').read())
    pcw = struct.unpack_from('<%dI' % pcn, prd(pca, pcn * 4))

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    def ka(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None
    byaddr = {}
    for k, v in st.items():
        byaddr.setdefault(ka(k), (k, v))

    out('\n%-4s %-12s %-46s %-12s %s' % ('slot', 'PS2', 'PS2 symbol', 'PC', 'PC row'))
    for i in range(max(nslots, pcn)):
        p = pw[i + EGCS_HEADER_WORDS] if i + EGCS_HEADER_WORDS < n else None
        c = pcw[i] if i < pcn else None
        r = who(p) if p else None
        pn = ('ABSTRACT (0)' if p == 0 else (r[3] if r else '0x%08x ?' % p)) if p is not None else '-'
        row = byaddr.get(c)
        cn = ('UNROWED' if row is None else (row[1].get('ps2_name') or '?')) if c is not None else '-'
        out('%-4d %-12s %-46s %-12s %s'
            % (i, ('0x%08x' % p) if p is not None else '-', pn[:46],
               ('0x%08x' % c) if c is not None else '-', cn[:44]))
    out('\nNOT DECIDED HERE: two anchor slots must agree on independent grounds (size, arity, or '
        'the bodies) before this pairing is used. Ghidra reads the bodies.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
