# -*- coding: utf-8 -*-
"""RUN-INTERNAL ATTRIBUTION, RE-CONTROLLED AT FULL SCALE. (t1139)

THE CLAIM UNDER TEST
--------------------
t1112: the 952 CRT dynamic-initializer bodies cluster into runs contiguous in `.text` to within
0x40 bytes; **a run is one `.obj`'s initializer block**, so any rowed row inside a run names the
whole run.  That rule set the `owner` of hundreds of rows.

⛔ ITS CONTROL WAS **13 agree / 0 wrong AGAINST FOURTEEN BODIES.**  Fourteen.  Every later tick
quoted "control 13 agree / 0 wrong" as though it settled the rule, and none re-measured it once
the ledger had grown enough to say more.

⛔⛔ AND THE OBVIOUS RE-TEST IS CIRCULAR
---------------------------------------
Asking "do the rowed rows in a run agree on the compiland?" proves nothing when most of those
rows GOT their owner from this very rule.  So rows are partitioned first:

  INDEPENDENT -- the row's evidence does NOT cite run-internal attribution / t1112.  Its owner
                 came from somewhere else (an oracle name, a string literal, a `src` file, a
                 bank that predates t1112).
  DERIVED     -- the row's evidence cites the rule.  Its agreement is an echo, not a test.

**Only runs holding two or more INDEPENDENT rows can falsify the rule**, and a single run whose
independent rows name two different compilands refutes it outright.

⛔⛔ AND THE UNTESTABLE 315 ARE NOT THE SAFE ONES -- t1144 FOUND A COUNTEREXAMPLE IN THEM
------------------------------------------------------------------------------------------
This audit reports 51 testable runs and says plainly that the other 315 cannot be scored.  That
is a statement about the INSTRUMENT, and it was read for five ticks as though it were a
statement about the runs.  It is not.

t1144: the run `0x0045b850..0x0045b8c0` holds three bodies.  Two are rowed, both DERIVED, both
`CinematicCamera.cpp` -- so the run is one of the 315 and nothing internal could ever disagree.
The third body, `0x0045b8c0`, is **CinematicDirector.cpp's `init`**, proved from the oracle: it
fills exactly 0x34 bytes, CinematicDirector.cpp owns exactly one 0x34 object (`init`), and
CinematicCamera.cpp owns none -- and the neighbouring 0x0056f984 (CinematicCamera.cpp's 2*PI,
banked t1138) begins exactly where the 0x34 ends, so the two tile without overlap.

⭐ The failure shape is also NEW.  Both t1139 refutations were a one-body `cRegisterX` `.obj`
absorbed at the FRONT of a run; here a single body is absorbed at the TAIL.  So "a `cRegisterX`
run-mate" is a symptom, not the diagnosis, and a run with no register constructor in it is not
thereby clean.

⭐⭐ **AN UNTESTABLE POPULATION IS NOT A CLEAN ONE.  The measured 96% applies to the 51 runs this
audit can score and to nothing else** -- for the other 315 the honest statement is "no evidence
either way", and the only way to settle one is oracle-side: a size tiling, a shared literal, a
cross-ABI value match.

WHAT IT REPORTS
---------------
  * runs, and how many hold >=2 independent rows (the testable population)
  * AGREE / REFUTE among those, and every refuting run printed in full
  * CONTRADICTIONS: a derived owner in a run whose independent rows say something else

  python tools/audit_run_attribution.py
  python tools/audit_run_attribution.py --control
"""
import argparse
import collections
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import header_constants as H

LEDGER = H.LEDGER

# ⛔ A row is DERIVED if its evidence leans on the run rule.  These are the spellings the vein
# has actually used -- measured, not guessed; --control asserts the census is non-trivial.
DERIVED = re.compile(
    r'run-internal attribution|COMES FROM THE RUN|t1112|initializer run|'
    r'cluster into runs|one \.obj each', re.I)


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def build(ledger):
    """runs of table bodies, plus each body's (owner, independent?) from the ledger."""
    pe = open(H.PE, 'rb').read()
    secs = H.sections(pe)

    def rd(va, k):
        for nm, base, vsz, ro, rsz in secs:
            if base <= va < base + max(vsz, rsz):
                off = ro + (va - base)
                r = pe[off:off + k]
                return r + b'\x00' * (k - len(r))
        return b'\x00' * k

    real = set()
    for line in open(H.MAP, encoding='latin-1'):
        m = H.LAY.match(line.rstrip('\n'))
        if m:
            real.add(m.group(5).strip())
    canon = {c.lower(): c for c in real}

    def comp_of(o):
        m = H.OWN_P.search(o or '') or H.OWN_B.match(o or '')
        return canon.get(m.group(1).strip().lower()) if m else None

    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    owner, indep, name = {}, {}, {}
    for k, v in st.items():
        try:
            a = int(k.split('#')[0], 16)
        except ValueError:
            continue
        c = comp_of(v.get('owner'))
        if not c:
            m = H.EST.search(v.get('ps2_name') or '')
            if m:
                c = canon.get(m.group(1).strip().lower())
        owner[a] = c
        indep[a] = not DERIVED.search((v.get('evidence') or '') + ' '
                                      + (v.get('ps2_name') or ''))
        name[a] = (v.get('ps2_name') or '')[:60]

    allb = []
    for a in range(H.TLO, H.THI, 4):
        w = struct.unpack('<I', rd(a, 4))[0]
        if not w:
            continue
        b = rd(w, 5)
        t = w + 5 + struct.unpack('<i', b[1:5])[0] if b[0] in (0xE8, 0xE9) else w
        allb.append((min(w, t), max(w, t), t))
    allb.sort()
    runs, cur = [], [allb[0]]
    for lo, hi, t in allb[1:]:
        if lo - cur[-1][1] <= 0x40:
            cur.append((lo, hi, t))
        else:
            runs.append(cur)
            cur = [(lo, hi, t)]
    runs.append(cur)
    return runs, owner, indep, name


def analyse(ledger):
    runs, owner, indep, name = build(ledger)
    testable, agree, refute, contra = [], [], [], []
    for r in runs:
        ts = [t for _l, _h, t in r]
        ind = [(t, owner[t]) for t in ts if owner.get(t) and indep.get(t)]
        der = [(t, owner[t]) for t in ts if owner.get(t) and not indep.get(t)]
        cs = set(c for _t, c in ind)
        if len(ind) >= 2:
            testable.append(r)
            (agree if len(cs) == 1 else refute).append((r, ind))
        if len(cs) == 1:
            bad = [(t, c) for t, c in der if c != list(cs)[0]]
            if bad:
                contra.append((r, list(cs)[0], bad))
    return runs, owner, indep, name, testable, agree, refute, contra


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()
    runs, owner, indep, name, testable, agree, refute, contra = analyse(args.ledger)

    bodies = sum(len(r) for r in runs)
    rowed = [t for r in runs for _l, _h, t in r if owner.get(t)]
    ind = [t for t in rowed if indep.get(t)]
    out('CRT-table bodies %d in %d runs; rowed with a compiland %d (INDEPENDENT %d, derived %d)'
        % (bodies, len(runs), len(rowed), len(ind), len(rowed) - len(ind)))
    out('')
    out('THE TESTABLE POPULATION -- runs holding >=2 INDEPENDENT rows: %d' % len(testable))
    out('  (t1112 controlled this rule on FOURTEEN bodies; agreement among DERIVED rows is an')
    out('   echo of the rule, not a test of it, so those runs are excluded outright.)')
    out('  AGREE  -- all independent rows name one compiland : %d' % len(agree))
    out('  REFUTE -- independent rows name two or more       : %d' % len(refute))
    for r, ind2 in refute:
        out('    RUN 0x%08x..0x%08x (%d bodies)' % (r[0][0], r[-1][1], len(r)))
        for t, c in sorted(ind2):
            out('       0x%08x  %-34s %s' % (t, c, name.get(t, '')))
    out('')
    out('CONTRADICTIONS -- a DERIVED owner in a run whose independent rows say otherwise: %d'
        % len(contra))
    for r, c, bad in contra:
        out('    RUN 0x%08x..0x%08x independent=%s' % (r[0][0], r[-1][1], c))
        for t, b in bad:
            out('       0x%08x derived=%-30s %s' % (t, b, name.get(t, '')))

    if args.control:
        out('')
        out('CONTROLS (t1139)')
        p1 = len(runs) > 300 and bodies > 900
        out('  census reproduces the t1112 shape (>900 bodies, >300 runs)      %s  (%d/%d)'
            % ('PASS' if p1 else 'FAIL', bodies, len(runs)))
        # the partition must be non-trivial in BOTH directions, or it is not a partition
        p2 = len(ind) >= 20 and (len(rowed) - len(ind)) >= 20
        out('  the independent/derived split is non-trivial both ways          %s  (%d/%d)'
            % ('PASS' if p2 else 'FAIL', len(ind), len(rowed) - len(ind)))
        # NEGATIVE: a deliberately corrupted owner must show up as a refutation.
        r0 = testable[0] if testable else None
        fake = False
        if r0:
            ts = [t for _l, _h, t in r0 if owner.get(t) and indep.get(t)]
            save = owner[ts[0]]
            owner[ts[0]] = 'DEFINITELY NOT A COMPILAND.cpp'
            cs = set(owner[t] for t in ts)
            fake = len(cs) > 1
            owner[ts[0]] = save
        out('  negative: corrupting one independent owner REFUTES its run      %s'
            % ('PASS' if fake else 'FAIL'))
        # the testable population must be materially larger than t1112's fourteen
        p4 = len(testable) > 14
        out('  the re-test is larger than the t1112 control it replaces        %s  (%d runs)'
            % ('PASS' if p4 else 'FAIL', len(testable)))
        return 0 if (p1 and p2 and fake and p4) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
