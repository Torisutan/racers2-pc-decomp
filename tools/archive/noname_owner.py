# -*- coding: utf-8 -*-
"""Attribute a per-compiland `NoName` String24 by WHO REFERENCES IT.  (t1109)

THE ARGUMENT
------------
LR2.MAP gives 67 compilands an object called `NoName`, one each.  Sixty-seven objects
sharing a name can only be INTERNAL LINKAGE, so a reference to one of them from a function
the ledger already rows to compiland X proves the object is X's -- no containment argument,
no address band, no counting.  That is a PRESENCE, where t1083's block-containment method
is an ABSENCE ("nothing foreign references this window"), and t1108's is the same presence
seen from an initializer rather than from ordinary code.

WHAT IT MEASURES
----------------
For every ledger row whose `ps2_name` marks it a NoName placeholder with the owning
compiland NOT ESTABLISHED, this lists every `.text` reference to its receiver other than
the initializer's own store, and names the rowed host of each.

⛔ THE HONEST HEADLINE IS THE COVERAGE, NOT THE HITS.  At t1109 exactly THREE of the sixty
unattributed receivers are referenced from anywhere else in `.text`; the other 57 are
written once and never read, which is what a placeholder overwritten at run time looks
like and is why t1073 could not place them.  This tool resolves the 3 and says so about the
57 -- it is not a way to clear the class.

⭐⭐ AND THAT WAS A CLAIM ABOUT THIS INSTRUMENT, NOT ABOUT THE OBJECTS.  t1113 placed 42 of
those 57 with NO reference at all, using t1112's RUN-INTERNAL ATTRIBUTION (`--runs`): the 952
CRT-table bodies cluster into 366 runs contiguous in `.text` to within 0x40 bytes, a run is
one `.obj`'s dynamic-initializer block, so any rowed row inside the run names every body in
it.  CONTROL: 7 agree / 0 wrong against the 9 bodies the ledger already placed.  BIJECTION:
67 oracle objects against 67 bodies, and over all 67 the rule names 53 with only ONE double
claim.  A compiland claimed twice is VETOED, never banked.

  python tools/noname_owner.py
  python tools/noname_owner.py --runs
  python tools/noname_owner.py --control
"""
import argparse
import json
import os
import re
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')

RECV = re.compile(r'->\s*(0x[0-9a-fA-F]{8})')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def text_bounds(pe):
    ph = struct.unpack_from('<I', pe, 0x3C)[0]
    nsec = struct.unpack_from('<H', pe, ph + 6)[0]
    optsz = struct.unpack_from('<H', pe, ph + 20)[0]
    for i in range(nsec):
        o = ph + 24 + optsz + i * 40
        if pe[o:o + 8].rstrip(b'\x00') == b'.text':
            vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
            return ro, min(rsz, vsz or rsz), 0x00400000 + va
    raise SystemExit('no .text')


def runs_mode(ledger):
    """t1113: attribute each NoName body by the .obj initializer run it sits in."""
    import bisect
    import collections
    pe = open(PE, 'rb').read()
    ph = struct.unpack_from('<I', pe, 0x3C)[0]
    nsec = struct.unpack_from('<H', pe, ph + 6)[0]
    optsz = struct.unpack_from('<H', pe, ph + 20)[0]
    secs = []
    for i in range(nsec):
        o = ph + 24 + optsz + i * 40
        nm = pe[o:o + 8].rstrip(b'\x00').decode('latin-1')
        vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
        secs.append((nm, 0x00400000 + va, vsz, ro, rsz))

    def rd(va, k):
        for nm, base, vsz, ro, rsz in secs:
            if base <= va < base + max(vsz, rsz):
                off = ro + (va - base)
                r = pe[off:off + k]
                return r + b'\x00' * (k - len(r))
        return b'\x00' * k

    lay = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\S+)\s+(.*?)\s*\(([^()]*?)\s*\)\s*$')
    set67 = set()
    for line in open(MAP, encoding='latin-1'):
        m = lay.match(line.rstrip('\n'))
        if m and m.group(4).strip() == 'NoName':
            set67.add(m.group(5).strip())
    canon = {c.lower(): c for c in set67}
    own_p = re.compile(r'\(([^()]*\.cpp)\)\s*$')
    own_b = re.compile(r'^([^()]*\.cpp)\s*$')

    def comp_of(o):
        m = own_p.search(o or '') or own_b.match(o or '')
        if not m:
            return None
        return canon.get(m.group(1).strip().lower(), m.group(1).strip())

    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rowmap = {}
    for k, v in st.items():
        try:
            rowmap[int(k.split('#')[0], 16)] = comp_of(v.get('owner'))
        except ValueError:
            pass
    addrs = sorted(rowmap)

    STR24, LIT = 0x004a2130, 0x0053df24
    TLO, THI = 0x0053d004, 0x0053dee4
    allb, bodies = [], []
    for a in range(TLO, THI, 4):
        w = struct.unpack('<I', rd(a, 4))[0]
        if not w:
            continue
        b = rd(w, 5)
        t = w + 5 + struct.unpack('<i', b[1:5])[0] if b[0] in (0xE8, 0xE9) else w
        allb.append((min(w, t), max(w, t)))
        d = rd(t, 16)
        if (d[0] == 0x68 and struct.unpack_from('<I', d, 1)[0] == LIT and d[5] == 0xB9
                and d[10] == 0xE8 and t + 15 + struct.unpack_from('<i', d, 11)[0] == STR24):
            bodies.append((t, struct.unpack_from('<I', d, 6)[0]))
    allb.sort()
    bodies.sort()

    runs, cur = [], [allb[0]]
    for lo, hi in allb[1:]:
        if lo - cur[-1][1] <= 0x40:
            cur.append((lo, hi))
        else:
            runs.append((cur[0][0], cur[-1][1] + 0x20))
            cur = [(lo, hi)]
    runs.append((cur[0][0], cur[-1][1] + 0x20))
    runlo = [r[0] for r in runs]

    eliminated = [0]

    def run_attr(a):
        """t1116: when a run holds rows from two compilands, KEEP ONLY THE ONES AMONG THE 67.

        LR2.MAP gives `NoName`, `MF_IntoRunTime` and `MF_IntoRunBlend` to the SAME 67
        compilands and no others, so that set is exactly the compilands which include the
        shared header.  A compiland outside it cannot own one of these bodies, so a run whose
        two candidates include only one member of the 67 is not ambiguous at all.
        """
        i = bisect.bisect_right(runlo, a) - 1
        if i < 0 or not (runs[i][0] <= a <= runs[i][1]):
            return None
        lo, hi = runs[i]
        inside = set()
        for ad in addrs[bisect.bisect_left(addrs, lo):bisect.bisect_right(addrs, hi)]:
            if ad != a and rowmap.get(ad):
                inside.add(rowmap[ad])
        if len(inside) == 1:
            return list(inside)[0]
        in67 = inside & set67
        if len(in67) == 1:
            eliminated[0] += 1
            return list(in67)[0]
        return None

    known = {t: comp_of((LV.ledger_get(st, t) or {}).get('owner')) for t, _r in bodies}
    pred = {t: run_attr(t) for t, _r in bodies}
    ag = wr = 0
    for t, _r in bodies:
        if known[t] and pred[t]:
            if known[t] == pred[t]:
                ag += 1
            else:
                wr += 1
                out('   CONTROL MISS 0x%08x ledger=%s run=%s' % (t, known[t], pred[t]))
    out('ledger: %s' % ledger)
    out('NoName bodies %d ; oracle compilands with a NoName %d' % (len(bodies), len(set67)))
    out('  compiland established in the ledger : %d' % sum(1 for t in known if known[t]))
    out('CONTROL -- run rule vs those rows      : agree %d, WRONG %d' % (ag, wr))
    out('  (CIRCULAR against the live ledger once the rows are banked by the rule; re-measure')
    out('   with --runs --ledger docs/evidence/_audit/status.json.preedit-t1113)')
    raw_named = sum(1 for t in pred if pred[t])
    raw_dist = len(set(v for v in pred.values() if v))
    out('BIJECTION -- the run rule alone over all %d bodies: names %d, %d distinct, %d double claims'
        % (len(bodies), raw_named, raw_dist, raw_named - raw_dist))
    out('  of those, %d needed the t1116 ELIMINATION: the run held two compilands and only one'
        % eliminated[0])
    out('  of them is among the 67 that include the shared header, so the other cannot own it.')
    best = {t: (known[t] or pred[t]) for t, _r in bodies}
    cnt = collections.Counter(c for c in best.values() if c)
    out('  VETOED (a compiland claimed by two bodies): %s' % sorted(c for c, n in cnt.items() if n > 1))
    out('  placed %d ; unresolved %d ; compilands unclaimed %d'
        % (sum(1 for c in best.values() if c), sum(1 for c in best.values() if not c),
           len(set67 - set(c for c in best.values() if c))))
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--runs', action='store_true',
                    help='t1113: attribute by the body\'s own .obj initializer run')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()
    if args.runs:
        return runs_mode(args.ledger)

    pe = open(PE, 'rb').read()
    ro, size, va0 = text_bounds(pe)
    st = json.loads(open(args.ledger, 'rb').read().decode('latin-1'))['functions']

    rows = []
    for k, v in st.items():
        a = k.split('#')[0]
        try:
            addr = int(a, 16)
        except ValueError:
            continue
        try:
            n = int(str(v.get('pc_size') or '0'), 16)
        except ValueError:
            n = 0
        rows.append((addr, n, v.get('ps2_name') or '', v.get('owner') or ''))
    rows.sort()

    def host(a):
        best = None
        for ad, n, nm, ow in rows:
            if ad > a:
                break
            if n and a < ad + n:
                best = (ad, nm, ow)
        return best

    # every compiland the oracle gives a NoName
    owners = set()
    for line in open(MAP, encoding='latin-1'):
        if '.rodata' in line and re.search(r'\bNoName\b', line):
            m = re.search(r'\((.*?)\)\s*$', line.strip())
            if m:
                owners.add(m.group(1).strip())

    todo = []
    for k, v in st.items():
        nm = v.get('ps2_name') or ''
        if 'NoName placeholder' in nm and 'NOT ESTABLISHED' in nm:
            m = RECV.search(nm)
            if m:
                todo.append((k, int(m.group(1), 16)))
    todo.sort()

    out('oracle compilands with a NoName: %d' % len(owners))
    out('ledger NoName rows still unattributed: %d' % len(todo))

    hits = 0
    for key, recv in todo:
        pat = struct.pack('<I', recv)
        sites = []
        i = ro
        end = ro + size - 4
        while True:
            i = pe.find(pat, i, end)
            if i < 0:
                break
            sites.append(va0 + (i - ro))
            i += 1
        own_init = int(key.split('#')[0], 16)
        outside = [s for s in sites if not (own_init <= s < own_init + 0x40)]
        if not outside:
            continue
        hits += 1
        out('  %s  receiver 0x%08x' % (key, recv))
        for s in outside:
            h = host(s)
            tag = ('0x%08x  %s | %s' % (h[0], h[1][:46], h[2][:36])) if h else '(no rowed host)'
            ok = h and any(o in (h[2] or '') for o in owners)
            out('      0x%08x  %s%s' % (s, tag, '   <== ATTRIBUTES' if ok else ''))
    out('  referenced from outside their own initializer: %d of %d' % (hits, len(todo)))
    out('  the remaining %d are written once and never read -- this tool cannot place them'
        % (len(todo) - hits))

    if args.control:
        out('')
        out('CONTROLS (t1109)')
        # positive: the two the tick resolved must still be found
        want = {0x00561b48: 'Secondaries.cpp', 0x0056eb68: 'Lego Normal Racer.cpp'}
        ok = True
        for recv, tu in want.items():
            pat = struct.pack('<I', recv)
            found = False
            i = ro
            while True:
                i = pe.find(pat, i, ro + size - 4)
                if i < 0:
                    break
                h = host(va0 + (i - ro))
                if h and tu in (h[2] or ''):
                    found = True
                i += 1
            out('  positive: 0x%08x referenced from %-22s %s'
                % (recv, tu, 'PASS' if found else 'FAIL'))
            ok = ok and found
        # negative: a receiver with no outside reference must yield nothing
        neg = [r for k, r in todo if r not in want]
        bad = 0
        for recv in neg[:20]:
            pat = struct.pack('<I', recv)
            n = 0
            i = ro
            while True:
                i = pe.find(pat, i, ro + size - 4)
                if i < 0:
                    break
                n += 1
                i += 1
            if n > 1:
                bad += 1
        out('  negative: of 20 unreferenced receivers, %d had more than one .text hit  %s'
            % (bad, 'PASS' if bad == 0 else 'FAIL'))
        return 0 if ok and bad == 0 else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
