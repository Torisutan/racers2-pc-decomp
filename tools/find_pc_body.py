#!/usr/bin/env python
"""Caller-side search for the PC body of an oracle symbol.

THE METHOD (t791, and the shape used by t907/t911/t912/t930/t969): if a PS2 function is
called by PS2 functions that are already rowed, its PC counterpart must be called by EVERY
one of their PC bodies. So the INTERSECTION of those bodies' UNROWED callees contains it.

  * a SINGLETON intersection is a candidate -- verify it on its own properties (arity,
    extent, size ratio, what it calls) before claiming anything;
  * an EMPTY intersection is evidence the symbol was INLINED or never emitted;
  * callers whose PC twin is NOT rowed make the intersection unusable -- they are reported,
    not silently dropped, because that is the difference between "no candidate" and
    "could not look".

⛔ THE GENERATOR ONLY PROPOSES. A singleton is not an identification. Nothing here reads
bytes for identity.

Usage:
    python tools/find_pc_body.py "cControlInterface::cControlInterface()"
    python tools/find_pc_body.py --addr 0x00202530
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
ADDR = re.compile(r'^(?:0x)?([0-9A-Fa-f]{4,8})$')
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def phex(v, rx):
    m = rx.match((v or '').strip())
    return int(m.group(1), 16) if m else None


def load():
    spec = importlib.util.spec_from_file_location('pick_residue', os.path.join(HERE, 'pick_residue.py'))
    pr = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pr)
    return pr, pr.load_compiland_set()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('name', nargs='?')
    ap.add_argument('--addr')
    args = ap.parse_args()

    pr, g = load()
    per = pr.text_rows(open(g['MAP'], 'rb').read().decode('latin-1', 'replace'))
    owner = sorted((int(a, 16), s, n, c) for c, e in per.items() for a, s, n in e)

    def who(x):
        lo, hi, best = 0, len(owner) - 1, None
        while lo <= hi:
            m = (lo + hi) // 2
            if owner[m][0] <= x:
                best, lo = owner[m], m + 1
            else:
                hi = m - 1
        return best if best and best[0] <= x < best[0] + max(best[1], 4) else None

    target = None
    if args.addr:
        target = int(args.addr, 16)
    else:
        hits = [o for o in owner if o[2] == args.name]
        if len(hits) != 1:
            print('name resolves to %d oracle symbols -- give --addr' % len(hits))
            for o in hits:
                print('   0x%08x 0x%x (%s)' % (o[0], o[1], o[3]))
            return 2
        target = hits[0][0]
    t = who(target)
    if t is None:
        # --addr is a PS2 address (it is looked up in the LR2.MAP table below). Passing a PC
        # address used to fall straight through to t[0] and die with a TypeError, which reads
        # like a broken tool rather than a wrong argument. Say which it is.
        print('0x%08x is not inside any LR2.MAP symbol.' % target)
        print('--addr takes a PS2 address (text base 0x00200000), not a PC one.')
        return 2
    sys.stdout.buffer.write(('TARGET 0x%08x 0x%x  %s  (%s)\n'
                             % (t[0], t[1], t[2], t[3])).encode('utf-8', 'replace'))

    b = open(ELF, 'rb').read()
    e_phoff = struct.unpack_from('<I', b, 28)[0]
    e_ps = struct.unpack_from('<H', b, 42)[0]
    e_pn = struct.unpack_from('<H', b, 44)[0]
    segs = [struct.unpack_from('<6I', b, e_phoff + i * e_ps) for i in range(e_pn)]
    segs = [(o, v, f) for ty, o, v, _p, f, _m in segs if ty == 1 and f]
    off, va, fsz = segs[0]
    words = struct.unpack_from('<%dI' % (fsz // 4), b, off)
    jw = 0x0C000000 | (target >> 2)
    jal = [va + i * 4 for i, w in enumerate(words) if w == jw]
    dw = [va + i * 4 for i, w in enumerate(words) if w == target]
    print('PS2: %d jal callers, %d data-word references%s'
          % (len(jal), len(dw), '  (VIRTUAL -- a direct-call test is NOT complete)' if dw else ''))

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    def ka(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None

    rowaddrs = set(a for a in (ka(k) for k in st) if a is not None)
    byname = {}
    for k, v in st.items():
        n = (v.get('ps2_name') or '').split(' [')[0].strip()
        if n:
            byname.setdefault(n, []).append((k, v))
    pe = open(PE, 'rb').read()

    def calls(a, s):
        o = TRO + (a - TVA)
        d = pe[o:o + s]
        out, i = [], 0
        while i < len(d) - 4:
            if d[i] == 0xE8:
                out.append(a + i + 5 + struct.unpack_from('<i', d, i + 1)[0])
                i += 5
            else:
                i += 1
        return out

    sets, unusable = [], []
    print('\nPS2 callers and their PC twins:')
    seen = set()
    for c in jal:
        o = who(c)
        nm = o[2] if o else '?'
        if nm in seen:
            continue
        seen.add(nm)
        rows = byname.get(nm, [])
        usable = None
        for k, v in rows:
            a, s = ka(k), phex(v.get('pc_size'), SIZE)
            if a and s:
                un = sorted(set(x for x in calls(a, s)
                                if x not in rowaddrs and TVA <= x < TVA + TLEN))
                usable = (k, s, un)
                sets.append(set(un))
        if usable:
            sys.stdout.buffer.write(('   %-56s -> PC %s size 0x%-4x unrowed callees %s\n'
                                     % (nm[:56], usable[0], usable[1],
                                        [hex(x) for x in usable[2]])).encode('utf-8', 'replace'))
        else:
            unusable.append(nm)
            sys.stdout.buffer.write(('   %-56s -> NO PC ROW  (intersection unusable)\n'
                                     % nm[:56]).encode('utf-8', 'replace'))

    print()
    if unusable:
        print('%d caller(s) have no PC row -- "no candidate" would NOT mean "no body".' % len(unusable))
    if not sets:
        print('NO USABLE CALLER TWIN. Cannot look from this side.')
        return 0
    inter, union = set.intersection(*sets), set.union(*sets)
    print('union of unrowed callees        : %s' % [hex(x) for x in sorted(union)])
    print('INTERSECTION (candidate set)    : %s' % [hex(x) for x in sorted(inter)])
    if not inter:
        print('-> EMPTY: no single out-of-line body is called by every usable twin.')
    for c in sorted(inter):
        o = TRO + (c - TVA)
        print('   %s head: %s' % (hex(c), ' '.join('%02x' % x for x in pe[o:o + 28])))
    print('\nReminder: a singleton PROPOSES. Verify arity, extent, ratio and callees before claiming.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
