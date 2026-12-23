# -*- coding: utf-8 -*-
"""THE 1.0f/0.5f DYNAMIC INITIALIZERS ARE MF_IntoRunBlend, ONE PER COMPILAND. (t1111)

THE CLAIM
---------
LR2.MAP gives `MF_IntoRunBlend` to exactly 67 compilands, all in `.sbss` (so all dynamically
initialised -- see tools/ps2_object_section.py), 4 bytes each; its partner `MF_IntoRunTime`
is in `.sdata` in all 67 and every one of those PS2 words reads **0.5f**.  So the blend is
`1.0f/0.5f == 2.0f` in every compiland, and the PC body that builds it is

    fld [<1.0f>] / fdiv [<0.5f>] / fstp [<dest>] / ret          (19 bytes)

Sweeping all 952 CRT-table bodies finds **69** of exactly that shape, with 69 distinct 0.5f
sources and 69 distinct destinations, against 67 oracle objects -- 2 spare.

⛔⛔ "2 SPARE, WHICH IS WHAT A PC-ONLY COMPILAND LOOKS LIKE" WAS A GUESS, AND IT IS WRONG (t1142)
------------------------------------------------------------------------------------------------
It stood unmeasured for 31 ticks.  Partition the 69 by the SECTION OF THE DIVISOR OPERAND and
they split exactly **67 / 2** with no remainder:

    67 bodies divide by an address in `.data`   -> MF_IntoRunBlend
     2 bodies divide by a pooled literal in `.rdata` -> an ordinary unnamed const float

⭐ THE MECHANISM IS THE SOURCE LINE.  `MF_IntoRunBlend = 1.0f / MF_IntoRunTime` divides by a
SIBLING GLOBAL, which MSVC6 must address in `.data` -- and those 67 `.data` divisors are 67
DISTINCT addresses, one per compiland, matching the 67 oracle objects one for one.  An ordinary
`const float K = 1.0f / 0.5f;` divides by a folded literal the linker pools into `.rodata`.
The two `.rdata`-divisor bodies are 0x004472a0 (Lego Normal Racer.cpp) and 0x0048db30 (Weapon
Stealth.cpp), banked at t1142 as unnamed constants.

⭐⭐ AND THIS VINDICATES THE TWO BANKS THIS TOOL ITSELF CALLS UNBANKABLE.  The "claimed by MORE
THAN ONE body" veto below names exactly Lego Normal Racer.cpp and Weapon Stealth.cpp -- the two
compilands owning one of those `.rdata` bodies.  Neither ever had two MF_IntoRunBlend
candidates; each had one, plus a constant that is indistinguishable until you read the operand.
The veto is kept (it is the right reflex) but it is now a FALSE POSITIVE on exactly these two.
⛔ Two bodies computing the same value are not two candidates.  READ THE OPERAND, not the result.

  => FOR ANY SUCH BODY WHOSE COMPILAND THE LEDGER ALREADY ESTABLISHES, AND WHICH IS THE ONLY
     SUCH BODY IN THAT COMPILAND, THE OBJECT IS THAT COMPILAND'S MF_IntoRunBlend.

⛔ THIS CORRECTS A FALSE ABSENCE CLAIM.  Thirteen rows said "UNNAMED ... NO ORACLE NAME", one
of them "NO ORACLE NAME EXISTS -- the compiland has no named float".  Every one of those
compilands owns an MF_IntoRunBlend.  The search those rows asserted had failed was never run.

ATTRIBUTION SIGNALS, AND WHAT EACH IS WORTH (all measured at t1111)
------------------------------------------------------------------
* LEDGER OWNER of the body's own row.  16 of the 69 bodies were rowed at t1111.
* RUN-INTERNAL ATTRIBUTION (t1112) -- the strongest, and what the tool now uses.  The 952
  table bodies cluster into 366 runs contiguous to within 0x40 bytes; a run is one `.obj`'s
  dynamic-initializer block, so ANY rowed row inside the run names the whole run.
  CONTROL: **13 agree / 0 wrong** against the 14 bodies whose compiland the ledger already
  establishes (one anchor has no other rowed row in its run and is not scored), and it
  resolved **35** more bodies in one tick.
  ⛔⛔ THAT CONTROL IS FOURTEEN BODIES, AND IT WAS QUOTED AS SETTLED FOR 27 TICKS.  Re-run at
  full scale by tools/audit_run_attribution.py (t1139): **49 agree / 2 REFUTED over the 51 runs
  holding two or more INDEPENDENTLY-attributed rows -- about 96%, not 100%.**  (Agreement among
  rows that GOT their owner from this rule is an echo of it, so those runs are excluded; that
  circularity is why the honest population is 51 and not 366.)
  ⭐ THE FAILURE MODE IS NAMEABLE: a one-body `.obj` -- almost always a `cRegisterX` registration
  constructor -- absorbed into a neighbouring run by the 0x40 threshold.  Both refutations are
  that shape (Thruster Mobile.cpp into Walker Skeleton.cpp's run at a 0x30 gap; Bonus Game
  Pickups.cpp into Bonus Games Common.cpp's at a 0x40 gap), as is the three-`.obj` run at
  0x0043c580 where cRegisterMiniFig (CDF MiniFigs.cpp) and cRegisterFlare (cFlare.cpp) sit 0x30
  apart.  ⛔ The max-gap inside a run locates the boundary in only 2 of those 4 cases -- at
  0x00491800 the Lego Object Messages.cpp / Stomper Mech.cpp boundary has the SAME 0x10 spacing
  as the bodies around it, so there is no repair here, only a measured error rate.
  ⭐ NO LEDGER ROW WAS WRONG.  The 4 rows the merges put in doubt were confirmed by a signal that
  does not use runs: the NoName / MF_IntoRunTime / MF_IntoRunBlend trio belongs to exactly 67
  compilands (closed 67/67 at t1118), and in both disputes the recorded owner owns all three
  while the intruding compiland owns none.
* BRACKETED ADJACENCY, the rowed rows on BOTH sides naming the same compiland:
  **14 agree / 0 wrong** against those ledger owners, but it resolves only 4 more bodies.
* ONE-SIDED `.text` ADJACENCY (next rowed row after the body): **5 wrong of 20**, 25%.
  ⛔ NOT bankable.  t1108's "`.text` adjacency is `.obj` membership" needs BOTH sides.
* NoName-DELIMITED `.bss` BLOCKS + a consumer inside the block: refuted at t1111 by
  Bonus Games Common.cpp / Bonus Game Pickups.cpp -- **the NoName is not always the last
  object of its compiland's run**, so the block boundaries are not trustworthy.

  python tools/mf_intorunblend.py            # census + the bankable list
  python tools/mf_intorunblend.py --control
"""
import argparse
import bisect
import collections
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

TLO, THI = 0x0053d004, 0x0053dee4
LAY = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\S+)\s+(.*?)\s*\(([^()]*?)\s*\)\s*$')
OWN_P = re.compile(r'\(([^()]*\.cpp)\)\s*$')
OWN_B = re.compile(r'^([^()]*\.cpp)\s*$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def sections(pe):
    ph = struct.unpack_from('<I', pe, 0x3C)[0]
    n = struct.unpack_from('<H', pe, ph + 6)[0]
    osz = struct.unpack_from('<H', pe, ph + 20)[0]
    s = []
    for i in range(n):
        o = ph + 24 + osz + i * 40
        nm = pe[o:o + 8].rstrip(b'\x00').decode('latin-1')
        vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
        s.append((nm, 0x00400000 + va, vsz, ro, rsz))
    return s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    secs = sections(pe)

    def rd(va, n):
        for nm, base, vsz, ro, rsz in secs:
            if base <= va < base + max(vsz, rsz):
                off = ro + (va - base)
                raw = pe[off:off + n]
                return raw + b'\x00' * (n - len(raw))
        return b'\x00' * n

    def f32(va):
        return struct.unpack('<f', rd(va, 4))[0]

    # --- oracle
    trio = collections.defaultdict(set)
    times = []
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if not m:
            continue
        nm = m.group(4).strip()
        if nm in ('MF_IntoRunBlend', 'MF_IntoRunTime', 'NoName'):
            trio[nm].add(m.group(5).strip())
            if nm == 'MF_IntoRunTime':
                times.append(int(m.group(1), 16))
    SET67 = trio['MF_IntoRunBlend']
    CANON = {c.lower(): c for c in SET67}

    def comp_of(owner):
        m = OWN_P.search(owner or '') or OWN_B.match(owner or '')
        if not m:
            return None
        return CANON.get(m.group(1).strip().lower(), m.group(1).strip())

    st = json.loads(open(args.ledger, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for k, v in st.items():
        a = k.split('#')[0]
        try:
            ad = int(a, 16)
        except ValueError:
            continue
        rows.append((ad, comp_of(v.get('owner')), k))
    rows.sort()
    addrs = [r[0] for r in rows]

    # --- the 69 bodies
    blends = []
    for a in range(TLO, THI, 4):
        w = struct.unpack('<I', rd(a, 4))[0]
        if not w:
            continue
        b = rd(w, 5)
        t = w + 5 + struct.unpack('<i', b[1:5])[0] if b[0] in (0xE8, 0xE9) else w
        d = rd(t, 20)
        if (d[0:2] == b'\xd9\x05' and d[6] == 0xD8 and d[7] == 0x35
                and d[12:14] == b'\xd9\x1d' and d[18] == 0xC3):
            src = struct.unpack_from('<I', d, 2)[0]
            opd = struct.unpack_from('<I', d, 8)[0]
            if f32(src) == 1.0 and f32(opd) == 0.5:
                blends.append((t, struct.unpack_from('<I', d, 14)[0], opd))

    # --- t1112: cluster ALL table bodies into tight .text runs (one .obj each)
    allb = []
    for a in range(TLO, THI, 4):
        w = struct.unpack('<I', rd(a, 4))[0]
        if not w:
            continue
        b = rd(w, 5)
        t = w + 5 + struct.unpack('<i', b[1:5])[0] if b[0] in (0xE8, 0xE9) else w
        allb.append((min(w, t), max(w, t)))
    allb.sort()
    runs, cur = [], [allb[0]]
    for lo, hi in allb[1:]:
        if lo - cur[-1][1] <= 0x40:
            cur.append((lo, hi))
        else:
            runs.append((cur[0][0], cur[-1][1] + 0x20))
            cur = [(lo, hi)]
    runs.append((cur[0][0], cur[-1][1] + 0x20))
    runlo = [r[0] for r in runs]
    rowmap = {ad: c for ad, c, _k in rows}

    def run_attr(a):
        i = bisect.bisect_right(runlo, a) - 1
        if i < 0:
            return None
        lo, hi = runs[i]
        if not (lo <= a <= hi):
            return None
        inside = set()
        for ad in addrs[bisect.bisect_left(addrs, lo):bisect.bisect_right(addrs, hi)]:
            if ad != a and rowmap.get(ad):
                inside.add(rowmap[ad])
        return list(inside)[0] if len(inside) == 1 else None

    def bracket(a, span=0x200):
        i = bisect.bisect_left(addrs, a)
        before = after = None
        for j in range(i - 1, -1, -1):
            if rows[j][1]:
                before = rows[j][1]
                break
            if a - rows[j][0] > span:
                break
        for j in range(i, len(rows)):
            if rows[j][0] == a:
                continue
            if rows[j][1]:
                after = rows[j][1]
                break
            if rows[j][0] - a > span:
                break
        return before if (before and before == after) else None

    owner = {}
    for t, dest, opd in blends:
        rec = LV.ledger_get(st, t)
        owner[t] = comp_of(rec.get('owner')) if rec else None
    per = collections.Counter(c for c in owner.values() if c)

    out('oracle: MF_IntoRunBlend in %d compilands, MF_IntoRunTime in %d, NoName in %d; same set: %s'
        % (len(trio['MF_IntoRunBlend']), len(trio['MF_IntoRunTime']), len(trio['NoName']),
           trio['MF_IntoRunBlend'] == trio['MF_IntoRunTime'] == trio['NoName']))
    out('PC bodies computing 1.0f/0.5f: %d  (distinct 0.5f sources %d, distinct dests %d)'
        % (len(blends), len(set(b[2] for b in blends)), len(set(b[1] for b in blends))))
    out('  rowed with an established compiland: %d' % sum(1 for c in owner.values() if c))
    dupes = {c: n for c, n in per.items() if n > 1}
    out('  compilands claimed by MORE THAN ONE body (excluded): %s' % (dupes or '{}'))
    out('')

    agree = wrong = 0
    misses = []
    for t, dest, opd in blends:
        p = bracket(t)
        if owner[t] and p:
            if p == owner[t]:
                agree += 1
            else:
                wrong += 1
                misses.append((t, owner[t], p))
    out('CONTROL -- bracketed adjacency vs the ledger owner: agree %d, WRONG %d' % (agree, wrong))
    for t, k, p in misses:
        out('    MISS 0x%08x ledger=%s bracket=%s' % (t, k, p))

    named = set(c for c in owner.values() if c)
    ragree = rwrong = 0
    rmiss = []
    for t, dest, opd in blends:
        p = run_attr(t)
        if owner[t] and p:
            if p == owner[t]:
                ragree += 1
            else:
                rwrong += 1
                rmiss.append((t, owner[t], p))
    out('CONTROL -- RUN-INTERNAL attribution vs the ledger owner: agree %d, WRONG %d'
        % (ragree, rwrong))
    out('  (CIRCULAR once the rows are banked BY this rule -- the honest figure is the one')
    out('   measured before the t1112 bank, 13 agree / 0 wrong.  Re-measure it against a')
    out('   backup:  --ledger docs/evidence/_audit/status.json.preedit-t1112)')
    for t, k, p in rmiss:
        out('    MISS 0x%08x ledger=%s run=%s' % (t, k, p))
    best = {t: (owner[t] or run_attr(t)) for t, _d, _o in blends}
    bcnt = collections.Counter(c for c in best.values() if c)
    out('  compilands claimed by MORE THAN ONE body (never bankable): %s'
        % sorted(c for c, n in bcnt.items() if n > 1))
    out('  of the 67 objects: NAMED %d, still unclaimed %d, bodies with no compiland %d'
        % (len(named), len(SET67 - set(best.values())),
           sum(1 for c in best.values() if not c)))

    out('')
    out('BANKABLE (ledger owner, in the 67-set, unique in its compiland):')
    n = 0
    for t, dest, opd in blends:
        c = owner[t]
        if c and c in SET67 and per[c] == 1:
            n += 1
            out('   0x%08x -> 0x%08x   MF_IntoRunTime = 0x%08x   %s' % (t, dest, opd, c))
    out('   total %d' % n)
    out('EXTRA, by bracketed adjacency only (unrowed bodies):')
    m = 0
    for t, dest, opd in blends:
        if owner[t]:
            continue
        p = bracket(t)
        if p and p in SET67 and per[p] == 0:
            others = [tt for tt, _d, _o in blends if not owner[tt] and bracket(tt) == p]
            if len(others) == 1:
                m += 1
                out('   0x%08x -> 0x%08x   MF_IntoRunTime = 0x%08x   %s' % (t, dest, opd, p))
    out('   total %d' % m)

    if args.control:
        out('')
        out('CONTROLS (t1111)')
        p1 = len(blends) == 69 and len(set(b[1] for b in blends)) == 69
        out('  shape sweep finds 69 bodies with 69 distinct destinations      %s'
            % ('PASS' if p1 else 'FAIL'))
        p2 = (trio['MF_IntoRunBlend'] == trio['MF_IntoRunTime'] == trio['NoName']
              and len(SET67) == 67)
        out('  the oracle trio covers the SAME 67 compilands                  %s'
            % ('PASS' if p2 else 'FAIL'))
        p3 = wrong == 0 and agree >= 10
        out('  bracketed adjacency: >=10 agreements and zero misses           %s'
            % ('PASS' if p3 else 'FAIL'))
        # negative: a 1.0f/0.25f body must NOT be offered
        bad = 0
        for a in range(TLO, THI, 4):
            w = struct.unpack('<I', rd(a, 4))[0]
            if not w:
                continue
            b = rd(w, 5)
            t = w + 5 + struct.unpack('<i', b[1:5])[0] if b[0] in (0xE8, 0xE9) else w
            d = rd(t, 20)
            if (d[0:2] == b'\xd9\x05' and d[6] == 0xD8 and d[7] == 0x35
                    and d[12:14] == b'\xd9\x1d' and d[18] == 0xC3):
                if f32(struct.unpack_from('<I', d, 8)[0]) == 0.25:
                    if t in owner:
                        bad += 1
        out('  negative: no 1.0f/0.25f body enters the candidate set          %s'
            % ('PASS' if bad == 0 else 'FAIL'))
        # ⭐ t1142: the 69/67 gap is not a mystery and not a PC-only compiland -- it is the
        # DIVISOR's section, and the partition must be exactly 67 .data / 2 .rdata.  This is a
        # real control because it can fail in BOTH directions: a 66/3 or 68/1 split refutes it.
        RD_LO, RD_HI, DA_LO = 0x0052f000, 0x0053d000, 0x0053d000
        divs = [struct.unpack_from('<I', rd(t, 20), 8)[0] for t, _d, _o in
                [(b[0], b[1], b[2]) for b in blends]]
        n_data = len([x for x in divs if x >= DA_LO])
        n_rd = len([x for x in divs if RD_LO <= x < RD_HI])
        p5 = n_data == 67 and n_rd == 2 and len(set(x for x in divs if x >= DA_LO)) == 67
        out('  the divisor splits 67 .data / 2 .rdata, 67 distinct .data    %s  (%d/%d)'
            % ('PASS' if p5 else 'FAIL', n_data, n_rd))
        return 0 if (p1 and p2 and p3 and bad == 0 and p5) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
