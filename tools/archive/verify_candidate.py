#!/usr/bin/env python
"""Run the whole identification battery on ONE candidate (pc_addr, oracle name) and print
every leg with its evidence beside it.

WHY THIS EXISTS (t988). Each of t984-t987 re-typed the same verification by hand into a
scratch script, and at t988 one of those copies diverged: it attributed a PS2 call site by
binary-searching the oracle .text table and taking the PREDECESSOR, with no range check. The
site was 0x1a968 bytes past the table's last entry, so it silently came back as
`fmvLib::TermMovie()` -- a caller that does not exist. The durable tools were never wrong
(`callers_of.py` tests `a <= s < a+size`, `screen_findable.who` tests the same and returns
None); only the hand copy was. So the fix is to stop hand-copying.

AND IT RESOLVES THE WHOLE IMAGE, NOT JUST .text. `screen_findable.who` is .text-only, so a
caller anywhere else -- .init, .ctor, .vutext -- comes back as None and the route reads as a
dead end. LR2.MAP's address table covers 10705 symbols across 12 sections, and a caller in
.init is not an absence of evidence: at t988 the second call site resolved to
`__sinit_Splines.cpp`, the static initializer of the candidate's OWN compiland, which
CORROBORATES rather than blocks. A named non-.text caller is a finding; a None is not.

WHAT IT DOES NOT DO. It never decides. Extents come from Ghidra (measure_extent.py says so:
Ghidra is the arbiter for AMBIGUOUS), and the semantic read of the body is yours. This prints
legs; you weigh them.

Usage:
    python tools/verify_candidate.py --pc 0x004d1610 --name "cCubicSpline::CreateBasisMatrix()" --size 0x1b5
    python tools/verify_candidate.py --resolve 0x0038D9A8      # just name one PS2 address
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
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')
ROW = re.compile(r'^\s*([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})\s+(\.\S+)\s+(.*)$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def map_table(raw):
    """Every addressed symbol in LR2.MAP, ALL sections, sorted by address.

    Returns [(addr, size, section, symbol, compiland)]. The trailing "(file)" is tab- or
    space-separated depending on the row, so split it off explicitly rather than assuming.
    """
    t = []
    for ln in raw.splitlines():
        m = ROW.match(ln)
        if not m:
            continue
        a, s, sec, rest = int(m.group(1), 16), int(m.group(2), 16), m.group(3), m.group(4).strip()
        comp = ''
        if rest.endswith(')') and '(' in rest:
            i = rest.rindex('(')
            comp, rest = rest[i + 1:-1].strip(), rest[:i].strip()
        t.append((a, s, sec, rest.strip(), comp))
    t.sort()
    return t


def resolver(table):
    """addr -> containing row, RANGE-CHECKED. Never returns a predecessor that does not
    contain the address -- that is the exact t988 bug this module exists to prevent."""
    addrs = [r[0] for r in table]

    def who(x):
        lo, hi, best = 0, len(addrs) - 1, None
        while lo <= hi:
            m = (lo + hi) // 2
            if addrs[m] <= x:
                best, lo = table[m], m + 1
            else:
                hi = m - 1
        if best is None:
            return None
        return best if best[0] <= x < best[0] + max(best[1], 4) else None

    return who


def controls(table, who):
    """Both directions, asserted, before any target is read."""
    hit = [r for r in table if r[3] == 'cCubicSpline::CreateBasisMatrix()']
    assert len(hit) == 1, 'control: .text symbol not unique (%d)' % len(hit)
    a = hit[0][0]
    assert who(a) == hit[0], 'control: a symbol must resolve to itself'
    assert who(a + hit[0][1] - 1) == hit[0], 'control: last byte must resolve inside'
    ini = [r for r in table if r[3] == '__sinit_Splines.cpp' and r[2] == '.init']
    assert len(ini) == 1, 'control: .init symbol not found -- table is .text-only again'
    assert who(ini[0][0] + 8) == ini[0], 'control: a NON-.text address must resolve'
    assert who(table[-1][0] + table[-1][1] + 0x10000) is None, 'control: past the end must be None'
    gaps = [i for i in range(len(table) - 1)
            if table[i][0] + table[i][1] < table[i + 1][0] and table[i][1]]
    assert gaps, 'control: expected at least one inter-symbol gap'
    g = table[gaps[0]]
    assert who(g[0] + g[1]) is None, 'control: an address in a gap must be None, not the predecessor'
    return len(table)


def ka(k):
    m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
    return int(m.group(1), 16) if m else None


def psz(v):
    m = SIZE.match((v.get('pc_size') or '').strip())
    return int(m.group(1), 16) if m else 0


def pc_calls(pe, a, n):
    """Every direct `call rel32` target inside a PC body."""
    if not (TVA <= a and a + n <= TVA + TLEN):
        return set()
    d = pe[TRO + (a - TVA):TRO + (a - TVA) + n]
    tgt, i = set(), 0
    while i < len(d) - 4:
        if d[i] == 0xE8:
            tgt.add(a + i + 5 + struct.unpack_from('<i', d, i + 1)[0])
            i += 5
        else:
            i += 1
    return tgt


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pc')
    ap.add_argument('--name')
    ap.add_argument('--size', help='PC body size, hex. Take it from Ghidra, not a byte scan.')
    ap.add_argument('--resolve', help='just name this PS2 address and stop')
    args = ap.parse_args()

    spec = importlib.util.spec_from_file_location('pick_residue', os.path.join(HERE, 'pick_residue.py'))
    pr = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pr)
    g = pr.load_compiland_set()
    raw = open(g['MAP'], 'rb').read().decode('latin-1', 'replace')
    table = map_table(raw)
    who = resolver(table)
    n_ctl = controls(table, who)
    out('controls PASS -- %d addressed symbols across %d sections'
        % (n_ctl, len(set(r[2] for r in table))))

    if args.resolve:
        x = int(args.resolve, 16)
        r = who(x)
        out('0x%08x -> %s' % (x, 'UNRESOLVED (no symbol contains it)' if not r else
                              '%s  [%s]  %s 0x%08x+0x%x' % (r[3], r[4], r[2], r[0], r[1])))
        return 0
    if not (args.pc and args.name):
        out(__doc__)
        return 1

    A = int(args.pc, 16)
    hits = [r for r in table if r[3] == args.name and r[2] == '.text']
    if len(hits) != 1:
        out('ORACLE: %d .text rows named %r -- cannot proceed unambiguously.' % (len(hits), args.name))
        return 1
    ps2a, ps2s, _sec, _n, comp = hits[0]
    out('\noracle  %s' % args.name)
    out('        ps2 0x%08x size 0x%x   compiland %s' % (ps2a, ps2s, comp))

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rowed = {a for a in (ka(k) for k in st) if a is not None}
    out('\nLEDGER')
    out('   pc 0x%08x already rowed?   %s' % (A, A in rowed))
    out('   16-aligned?                %s' % (A % 16 == 0))
    claimed = [k for k, v in st.items() if (v.get('ps2_name') or '').split(' [')[0].strip() == args.name]
    out('   oracle name already claimed by: %s' % (claimed or 'nothing'))

    if args.size:
        n = int(args.size, 16)
        clash = [k for k, v in st.items() if ka(k) is not None and psz(v)
                 and not (ka(k) + psz(v) <= A or ka(k) >= A + n)]
        out('   extent 0x%08x..0x%08x overlaps: %s' % (A, A + n, clash or 'nothing'))
        band = sorted(psz(v) / s2 for a2, s2, sec2, n2, c2 in table
                      if c2 == comp and sec2 == '.text'
                      for k, v in st.items()
                      if (v.get('ps2_name') or '').split(' [')[0].strip() == n2 and psz(v))
        if band:
            out('   ratio  0x%x/0x%x = %.3f   %s band %.3f-%.3f (median %.3f, %d pairs)'
                % (n, ps2s, n / ps2s, comp, band[0], band[-1], band[len(band) // 2], len(band)))
            out('   IN BAND: %s' % (band[0] <= n / ps2s <= band[-1]))

    # ---- PS2 call sites, resolved across the WHOLE image
    b = open(ELF, 'rb').read()
    ph = struct.unpack_from('<I', b, 28)[0]
    pw, pn = struct.unpack_from('<HH', b, 42)
    segs = [struct.unpack_from('<6I', b, ph + i * pw) for i in range(pn)]
    off, va, fsz = [(o, v, f) for t, o, v, _p, f, _m in segs if t == 1 and f][0]
    words = struct.unpack_from('<%dI' % (fsz // 4), b, off)
    jw = 0x0C000000 | (ps2a >> 2)
    sites = [va + i * 4 for i, w in enumerate(words) if w == jw]

    pe = open(PE, 'rb').read()
    out('\nPS2 CALL SITES: %d' % len(sites))
    usable = agree = 0
    for c in sites:
        r = who(c)
        if r is None:
            out('   0x%08x  UNRESOLVED -- no symbol contains this address. NOT a caller; do not '
                'name one by predecessor lookup.' % c)
            continue
        if r[2] != '.text':
            out('   0x%08x  %s  [%s]  section %s -- no PC row exists by construction; judge it as '
                'CONTEXT (same compiland? then it corroborates), never as a blocked twin.'
                % (c, r[3], r[4], r[2]))
            continue
        twins = [(k, v) for k, v in st.items()
                 if (v.get('ps2_name') or '').split(' [')[0].strip() == r[3] and psz(v)]
        if not twins:
            out('   0x%08x  %s  [%s]  .text but NOT ROWED -- route blocked' % (c, r[3], r[4]))
            continue
        usable += 1
        does = [k for k, v in twins if A in pc_calls(pe, ka(k), psz(v))]
        agree += bool(does)
        out('   0x%08x  %s  [%s]  rows=%s  calls 0x%08x: %s'
            % (c, r[3], r[4], [k for k, _ in twins], A, does or 'NO'))
    out('\nusable rowed twins: %d ; twins that demonstrably call the address: %d' % (usable, agree))
    out('NOT DECIDED HERE: extent (Ghidra is the arbiter) and the semantic read of the body.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
