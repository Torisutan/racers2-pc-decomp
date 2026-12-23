#!/usr/bin/env python
"""Compare a PS2 symbol's callee set with a PC candidate's, and RECONCILE the differences by
SEARCHING OUTWARD before calling them contradictions.

WHY (t991). t972 refused a five-strand candidate on one failing strand: PS2
`cControlInterface::PollInputDevices` calls `GetTime`, and the PC body at 0x004b85a0 does not.
True as stated - and not a contradiction. On PC the route is
`PollInputDevices -> GetRealTimeInputFrame -> GetRealTimePhysicsFrame -> GetTime`: the same
function, reached THREE hops out through wrappers of the same class.

⚠ AND THE FIRST VERSION OF THIS TOOL GOT THAT WRONG. It searched exactly ONE hop and printed
"ABSENT and unreachable one hop out -- a REAL divergence" about an edge that plainly exists.
A reconciler with too short a horizon does not report "I could not tell"; it manufactures the
very contradiction it was written to dissolve. Hence `--depth` (default 3) and hence the PATH is
printed - a bare "reachable" is not checkable by a reader.

Callee correspondence compares DIRECT edges, so any inlining, any wrapper chosen on one platform
and not the other, and any thin forwarder shows up as a missing callee. A missing callee that is
REACHED BY something in the other set is weak evidence of difference; a missing callee reachable
from nothing is strong. This tool separates those two cases instead of reporting a raw set diff.

⛔ It does NOT decide. A reconciled edge is an explanation, and an explanation is a hypothesis
until something independent supports it. Print it, weigh it, say which kind you had.

Usage:
    python tools/callee_corr.py --ps2 "cControlInterface::PollInputDevices(int)" --pc 0x004b85a0 --size 0x14e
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


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ps2', required=True)
    ap.add_argument('--pc', required=True)
    ap.add_argument('--size', required=True)
    ap.add_argument('--depth', type=int, default=3,
                    help='how many hops out to look for a missing callee (default 3)')
    args = ap.parse_args()

    spec = importlib.util.spec_from_file_location('verify_candidate',
                                                  os.path.join(HERE, 'verify_candidate.py'))
    vc = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vc)
    raw = open(os.path.join(REPO, 'docs', 'reference', 'LR2.MAP'), 'rb').read().decode('latin-1', 'replace')
    table = vc.map_table(raw)
    who = vc.resolver(table)
    vc.controls(table, who)
    out('controls PASS -- %d oracle symbols' % len(table))

    b = open(ELF, 'rb').read()
    ph = struct.unpack_from('<I', b, 28)[0]
    pw, pn = struct.unpack_from('<HH', b, 42)
    segs = [struct.unpack_from('<6I', b, ph + i * pw) for i in range(pn)]
    eoff, eva, efsz = [(o, v, f) for t, o, v, _p, f, _m in segs if t == 1 and f][0]
    words = struct.unpack_from('<%dI' % (efsz // 4), b, eoff)

    def ps2_callees(name):
        r = [x for x in table if x[3] == name and x[2] == '.text']
        if len(r) != 1:
            return None, None
        a, s = r[0][0], r[0][1]
        seen = []
        for i in range((a - eva) // 4, (a - eva + s) // 4):
            if (words[i] >> 26) == 3:
                t = (words[i] & 0x03FFFFFF) << 2
                o = who(t)
                nm = o[3] if o else '0x%08x' % t
                if nm not in seen:
                    seen.append(nm)
        return (a, s), seen

    src, pcallees = ps2_callees(args.ps2)
    if src is None:
        out('oracle name %r is not a unique .text symbol' % args.ps2)
        return 1
    out('\nPS2 %s  0x%08x+0x%x -- %d distinct callee(s)' % (args.ps2, src[0], src[1], len(pcallees)))
    for n in pcallees:
        out('    -> %s' % n)

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    def ka(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None

    def psz(v):
        m = SIZE.match((v.get('pc_size') or '').strip())
        return int(m.group(1), 16) if m else 0

    byname = {}
    for k, v in st.items():
        n = (v.get('ps2_name') or '').split(' [')[0].strip()
        if n:
            byname.setdefault(n, []).append((ka(k), psz(v)))
    byaddr = {}
    for k, v in st.items():
        byaddr.setdefault(ka(k), (v.get('ps2_name') or '?').split(' [')[0].strip())

    pe = open(PE, 'rb').read()

    def pc_callees(a, n):
        """Direct call targets, RANGE-FILTERED to .text -- the filter t972's ad-hoc scan omitted
        and got a negative address for."""
        if not (TVA <= a and a + n <= TVA + TLEN):
            return set()
        d = pe[TRO + (a - TVA):TRO + (a - TVA) + n]
        tg, i = set(), 0
        while i < len(d) - 4:
            if d[i] == 0xE8:
                t = a + i + 5 + struct.unpack_from('<i', d, i + 1)[0]
                if TVA <= t < TVA + TLEN:
                    tg.add(t)
                i += 5
            else:
                i += 1
        return tg

    A, N = int(args.pc, 16), int(args.size, 16)
    got = pc_callees(A, N)
    out('\nPC 0x%08x+0x%x -- %d direct .text callee(s)' % (A, N, len(got)))
    for t in sorted(got):
        out('    -> 0x%08x  %s' % (t, byaddr.get(t) or 'UNROWED'))

    out('\nRECONCILIATION -- for each PS2 callee, is its PC twin present, and if not, is it '
        'REACHED by something that is?')
    for n in pcallees:
        twins = byname.get(n, [])
        if not twins:
            out('   %-52s PC twin NOT ROWED -- cannot test' % n[:52])
            continue
        direct = [a for a, _s in twins if a in got]
        if direct:
            out('   %-52s DIRECT  (0x%08x)' % (n[:52], direct[0]))
            continue
        # REACHABILITY to --depth. One hop is not enough: at t991 the PC chain was
        # PollInputDevices -> GetRealTimeInputFrame -> GetRealTimePhysicsFrame -> GetTime, so a
        # depth-1 test reported "unreachable" about an edge that plainly exists two hops out.
        # Report the PATH, because "reachable" without the route is not checkable by a reader.
        want = {a for a, _s in twins}
        sizes = {}
        for k, v in st.items():
            if ka(k) is not None:
                sizes[ka(k)] = psz(v)
        seen, frontier, path = set(got), [(t, ['0x%08x' % t]) for t in sorted(got)], None
        for _d in range(args.depth):
            nxt = []
            for t, p in frontier:
                if t in want:
                    path = p
                    break
                for c in sorted(pc_callees(t, sizes.get(t, 0))):
                    if c in want:
                        path = p + ['0x%08x' % c]
                        break
                    if c not in seen:
                        seen.add(c)
                        nxt.append((c, p + ['0x%08x' % c]))
                if path:
                    break
            if path:
                break
            frontier = nxt
        if path:
            out('   %-52s NOT DIRECT, but REACHED via %s -- a wrapper chain, NOT a contradiction'
                % (n[:52], ' -> '.join('%s %s' % (h, (byaddr.get(int(h, 16)) or '?')[:28]) for h in path)))
        else:
            out('   %-52s ABSENT and unreachable within depth %d -- a REAL divergence'
                % (n[:52], args.depth))
    out('\nNOT DECIDED HERE: a reconciled edge is an explanation, not a measurement. Say which '
        'kind you had when you write the row.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
