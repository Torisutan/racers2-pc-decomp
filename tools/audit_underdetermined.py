# -*- coding: utf-8 -*-
"""Is ANCHORED ADJACENCY admissible in this compiland at all?  (t1186)

⛔⛔ THE CLASS THIS EXISTS FOR, measured at t1185. PC 0x0050b910 was rowed at t805 as
`scColl::AddPlaneCollision(const scTriangle*)` and is actually `scColl::AddPointCollision(const
scVertex*)`. The row cited TWO signals and they AGREED:

    ANCHORED ADJACENCY  the symbol sits right after Intersect(scSphere) on PS2, and this body
                        sits right after that function's rowed body on PC
    ARITY `ret 4`       one stack dword, "matching the declared parameter list"

⭐⭐ BOTH ARE ALSO TRUE OF THE SYMBOL IT ACTUALLY IS: AddPointCollision(const scVertex*) and
AddPlaneCollision(const scTriangle*) each declare exactly ONE parameter, and the SAME function
calls both. Neither arity nor caller identity could separate them. Two signals agreeing is not
corroboration when both fit either answer -- it is one signal, quoted twice.

## ⛔ THE FIRST VERSION OF THIS TOOL WAS USELESS, AND THAT IS THE POINT

It screened for "does a same-arity sibling exist in this compiland?" and flagged **90 of 93** rows.
A check that fires on almost everything carries no information: `ret 0` and `ret 4` cover most of
the image, so a same-arity sibling is nearly always available. That number is NOT a finding and
must never be quoted as one.

## WHAT THIS ASKS INSTEAD

Adjacency is a POSITIONAL claim, so it is only admissible where POSITION IS PRESERVED. That is
directly measurable, and it is a property OF THE COMPILAND, not of any one row:

    take every row in the compiland carrying BOTH a pc_addr and a ps2_addr
    sort by ps2_addr; count the PAIRS whose pc_addr order DISAGREES (inversions)
    0 inversions            -> order preserved; adjacency is admissible here
    any inversion           -> the compiland REORDERED between the two toolchains, and an
                               adjacency argument inside it is worth nothing, however careful

⭐ This can come out either way per compiland, which is what the sibling screen could not do. It
also uses ONLY rows that carry both addresses, so it is checkable against the ledger as it stands.

⚠ WHAT IT DOES NOT DO. It does not say a flagged row is WRONG -- an adjacency-named row in a
reordered compiland may still be right for reasons it did not write down. It says the row's stated
evidence does not establish it. AN AUDIT TELLS YOU A AND B DISAGREE, NEVER WHICH IS WRONG: every
flagged row still has to be read.
⚠ A compiland with fewer than 3 double-addressed rows cannot show an inversion and is reported
separately as UNTESTABLE, never as clean -- absence of evidence is not a pass.

## ⭐⭐ TWO REFINEMENTS MEASURED AT t1186 -- BOTH FOUND BY READING A FLAGGED ROW

The compiland verdict above was the FIRST usable version, not the right one. Reading the four
flagged `cLegoMiniFig::Mode*(float)` rows in Minifigs.cpp -- the most reordered compiland in the
image, 98 inversions -- CLEARED all four, and showed two ways this screen over-flags:

  (1) **A REORDERED COMPILAND CAN CONTAIN ORDER-PRESERVING RUNS, and usually does.** The twelve
      `cLegoMiniFig::Mode*` symbols tile PERFECTLY: PS2 0x0028F1D0..0x00290D50 maps to PC
      0x0044f960..0x00450d10 strictly increasing at every step. Minifigs.cpp's inversions come
      from elsewhere in the file. So the admissibility question belongs to the LOCAL RUN, not to
      the compiland: a row whose PS2 neighbours bracket it on the PC side too is positionally
      determined regardless of what the rest of the file does.
  (2) **A RIVAL OF PS2 SIZE <= 8 IS NOT A RIVAL.** `cLegoMiniFig::ModeNoAnimation(float)` is
      **8 bytes** -- an empty `jr ra` stub - and it was being counted as a live alternative to
      four bodies of 0x5b..0x4ee. `pick_residue.py` already excludes PS2 size <= 8 from residue
      for exactly this reason; this screen now uses the same definition rather than inventing a
      looser one.

⭐ Neither refinement was visible from the summary. Both came from reading ONE flagged family and
asking why the flag looked wrong -- which is the only thing that ever calibrates a screen.

## 🏁 THE VERDICT ON THE t796-t827 ADJACENCY CAMPAIGN -- IT SURVIVES. DO NOT RE-RUN IT AS WORK.

All 93 rows were screened at t1186 and the campaign came out SOUND. Recorded here rather than only
in the log, because a verdict that lives in prose comes back as work:

    93 rows carrying the marker
     1 known WRONG -- 0x0050b910, found and corrected at t1185 (not by this screen)
     0 arity contradictions: 92 of 93 measured `ret imm16` EXACTLY equals the declared
       parameter bytes; the 93rd ends in a tail `jmp` and has no ret to read
     5 in the refined suspect set, of which 4 were unread and ALL FOUR CHECKED OUT:
         0x004f4c50 ciCollisionSystem::ClearAll()   READ; same global->+8->list walk as PS2
                                                    0x00228200, and its callee 0x004d8110 is
                                                    already rowed AND byte-DONE as
                                                    cCollisionObject::Disable()
         0x00485fb0 cWeaponIcespikes::UseWeapon()   READ; not a destructor - sets state, calls
                                                    DropASpike, dispatches slot +0x60 on failure
         0x00486510 cWeaponIcespikes::DropASpike()  caller edge from the above + size band
         0x0045da90 cCinematicOperator::ObjectStaticRayCast(Vector&)  rival excluded on size only

⭐⭐ THE POINT OF THE CAMPAIGN RESULT: adjacency picked the RIGHT symbol 92 times out of 93. It is
a good HEURISTIC and a bad PROOF, and the distinction only matters where a same-class sibling is
available - which is what this tool now measures. The failure rate is not the interesting number;
the SHAPE of the one failure is.
"""
from __future__ import print_function
import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MAP = os.path.join(ROOT, 'docs', 'reference', 'LR2.MAP')
STATUS = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json')

ROW_RE = re.compile(r'^\s*([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})\s+\.text\s+(.*?)\s*\t\s*\((.*?)\)\s*$')


def out(s):
    try:
        print(s)
    except UnicodeEncodeError:
        print(s.encode('ascii', 'replace').decode('ascii'))


def load_map():
    """-> list of (ps2_addr:int, size:int, demangled:str, compiland:str) from the ADDRESSED table."""
    syms = []
    with open(MAP, 'rb') as f:
        for ln in f.read().decode('latin-1').splitlines():
            m = ROW_RE.match(ln)
            if m:
                syms.append((int(m.group(1), 16), int(m.group(2), 16), m.group(3), m.group(4)))
    return syms


def locally_ordered(rows, ps2a):
    """Do this row's NEAREST PS2 NEIGHBOURS bracket it on the PC side too?  (t1186)

    rows = [(ps2_addr, pc_addr, name)] for the compiland, ps2a = the row in question.
    -> True  the row sits inside an order-preserving RUN; adjacency is admissible for IT even
             if the compiland as a whole reordered.
       False its own neighbourhood is out of order -- the t1185 shape.
       None  no neighbour on one side, so the question cannot be asked (never a pass).
    """
    s = sorted(rows)
    idx = [i for i, r in enumerate(s) if r[0] == ps2a]
    if not idx:
        return None
    i = idx[0]
    if i == 0 or i == len(s) - 1:
        return None
    return s[i - 1][1] < s[i][1] < s[i + 1][1]


def inversions(pairs):
    """pairs = [(ps2_addr, pc_addr)]. -> (n_inversions, n_comparable_pairs, [example, ...])"""
    p = sorted(pairs)
    n, tot, ex = 0, 0, []
    for i in range(len(p)):
        for j in range(i + 1, len(p)):
            tot += 1
            if p[j][1] < p[i][1]:
                n += 1
                if len(ex) < 3:
                    ex.append((p[i], p[j]))
    return n, tot, ex


def split_params(sig):
    """The top-level parameter list of a demangled signature, or None if it has no ( )."""
    i = sig.find('(')
    if i < 0:
        return None
    depth, j, start, parts = 0, i, i + 1, []
    while j < len(sig):
        c = sig[j]
        if c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
            if depth == 0:
                parts.append(sig[start:j])
                break
        elif c == ',' and depth == 1:
            parts.append(sig[start:j])
            start = j + 1
        j += 1
    parts = [p.strip() for p in parts]
    return [] if parts == [''] else parts


def arg_bytes(sig):
    """Estimated STACK bytes a __thiscall call site cleans -- `this` excluded. See the caveat."""
    ps = split_params(sig)
    if ps is None:
        return None
    return sum(8 if (re.search(r'\bdouble\b', p) and '*' not in p and '&' not in p) else 4
               for p in ps)


STUB_MAX = 8   # pick_residue.py's own threshold: a PS2 body this small is an empty stub


def build(marker):
    syms = load_map()
    comp_of, name_of = {}, {}
    for a, sz, nm, comp in syms:
        comp_of[nm] = comp
        name_of[a] = nm

    txt = open(STATUS, 'rb').read().decode('latin-1')
    fns = json.loads(txt)['functions']

    # compiland -> [(ps2_addr, pc_addr, name)] for rows carrying BOTH addresses
    per = {}
    flagged_rows = []
    for k, v in fns.items():
        nm = (v.get('ps2_name') or '').strip()
        pa, p2 = v.get('pc_addr'), v.get('ps2_addr')
        if not nm or not pa or not p2:
            continue
        comp = comp_of.get(nm)
        if not comp:
            continue
        try:
            per.setdefault(comp, []).append((int(str(p2), 16), int(str(pa), 16), nm))
        except ValueError:
            continue
    for k, v in fns.items():
        blob = (v.get('evidence') or '') + (v.get('notes') or '')
        if marker in blob:
            nm = (v.get('ps2_name') or '').strip()
            flagged_rows.append((v.get('pc_addr') or k, nm, comp_of.get(nm)))
    return per, flagged_rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--marker', default='ANCHORED ADJACENCY')
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--top', type=int, default=0)
    args = ap.parse_args()

    per, flagged_rows = build(args.marker)

    verdict = {}
    for comp, rows in per.items():
        pairs = [(a, b) for a, b, _n in rows]
        n, tot, ex = inversions(pairs)
        if len(pairs) < 3:
            verdict[comp] = ('UNTESTABLE', n, tot, len(pairs), ex)
        elif n == 0:
            verdict[comp] = ('ORDER-PRESERVED', n, tot, len(pairs), ex)
        else:
            verdict[comp] = ('REORDERED', n, tot, len(pairs), ex)

    pres = [c for c, v in verdict.items() if v[0] == 'ORDER-PRESERVED']
    reor = [c for c, v in verdict.items() if v[0] == 'REORDERED']
    unte = [c for c, v in verdict.items() if v[0] == 'UNTESTABLE']

    out('IS ADJACENCY ADMISSIBLE?  compilands judged by PC-vs-PS2 ORDER INVERSIONS')
    out('  compilands with >=3 double-addressed rows   %d' % (len(pres) + len(reor)))
    out('    ORDER-PRESERVED (adjacency admissible)    %d' % len(pres))
    out('    REORDERED       (adjacency worthless)     %d' % len(reor))
    out('  UNTESTABLE (<3 such rows; NOT a pass)       %d' % len(unte))
    out('')

    bad = [(pc, nm, comp) for (pc, nm, comp) in flagged_rows
           if comp and verdict.get(comp, ('UNTESTABLE',))[0] == 'REORDERED']
    good = [(pc, nm, comp) for (pc, nm, comp) in flagged_rows
            if comp and verdict.get(comp, ('UNTESTABLE',))[0] == 'ORDER-PRESERVED']
    unk = [(pc, nm, comp) for (pc, nm, comp) in flagged_rows
           if not comp or verdict.get(comp, ('UNTESTABLE',))[0] == 'UNTESTABLE']

    out('ROWS NAMED BY %r  (%d total)' % (args.marker, len(flagged_rows)))
    out('  in a REORDERED compiland  -- the cited evidence does not establish them   %d' % len(bad))
    out('  in an ORDER-PRESERVED compiland -- adjacency was legitimate               %d' % len(good))
    out('  compiland untestable or name not in the addressed table                   %d' % len(unk))
    out('')

    if args.top:
        by_comp = {}
        for pc, nm, comp in bad:
            by_comp.setdefault(comp, []).append((pc, nm))
        for comp in sorted(by_comp, key=lambda c: -verdict[c][1])[:args.top]:
            st, n, tot, cnt, ex = verdict[comp]
            out('%-42s %d inversions of %d pairs over %d rows' % (comp, n, tot, cnt))
            for (a, b) in ex:
                out('      PS2 0x%08X -> PC 0x%08X  BUT  PS2 0x%08X -> PC 0x%08X'
                    % (a[0], a[1], b[0], b[1]))
            for pc, nm in by_comp[comp][:8]:
                out('      row %-12s %s' % (pc, nm[:70]))
            out('')

    # ---- the REFINED suspect set: local disorder + a rival that is actually a rival ----
    syms2 = load_map()
    by_comp2, comp_of2, size_of = {}, {}, {}
    for a, sz, nm, comp in syms2:
        by_comp2.setdefault(comp, []).append((a, sz, nm))
        comp_of2[nm] = comp
        size_of[nm] = sz
    fns2 = json.loads(open(STATUS, 'rb').read().decode('latin-1'))['functions']
    rowed = set()
    ps2_of = {}
    for v in fns2.values():
        n = (v.get('ps2_name') or '').strip()
        if n:
            rowed.add(n)
            if v.get('ps2_addr'):
                try:
                    ps2_of[n] = int(str(v['ps2_addr']), 16)
                except ValueError:
                    pass

    suspects, cleared_local, cleared_stub = [], [], []
    for pc, nm, comp in flagged_rows:
        if not comp or nm not in ps2_of:
            continue
        ab = arg_bytes(nm)
        if ab is None:
            continue
        cls = nm.split('::')[0] if '::' in nm else None
        rivals = [(sa, ssz, snm) for (sa, ssz, snm) in by_comp2.get(comp, [])
                  if snm != nm and snm not in rowed and arg_bytes(snm) == ab
                  and ssz > STUB_MAX and cls and snm.startswith(cls + '::')]
        if not rivals:
            cleared_stub.append((pc, nm))
            continue
        lo = locally_ordered(per.get(comp, []), ps2_of[nm])
        if lo is True:
            cleared_local.append((pc, nm))
        else:
            suspects.append((pc, nm, comp, ab, rivals, lo))

    out('REFINED SUSPECT SET  (local disorder AND a same-class, non-stub, unrowed rival)')
    out('  cleared: no real rival (stub <=%d bytes, or none same-class)   %d'
        % (STUB_MAX, len(cleared_stub)))
    out('  cleared: sits inside an ORDER-PRESERVING RUN                   %d' % len(cleared_local))
    out('  SUSPECT -- must be read                                        %d' % len(suspects))
    out('')
    for (pc, nm, comp, ab, rivals, lo) in sorted(suspects)[:args.top or 12]:
        out('  %-12s ret %-3d %-52s [%s]' % (pc, ab, nm[:52], comp))
        for sa, ssz, snm in rivals[:3]:
            out('        rival UNROWED 0x%08X 0x%-5x %s' % (sa, ssz, snm[:60]))
    out('')

    if args.control:
        out('CONTROLS')
        # ⭐ POSITIVE for the REFINED set: the row that was actually wrong must SURVIVE both
        # refinements. A refinement that clears the one known failure has been tuned too far.
        p5 = any(s[0] == '0x0050b910' for s in suspects)
        out('  refined set still contains the t1185 case 0x0050b910              %s'
            % ('PASS' if p5 else 'FAIL'))
        # ⛔ NEGATIVE, from the SAME population: the four cLegoMiniFig::Mode*(float) rows read
        # at t1186 must be CLEARED -- they tile perfectly with their PS2 neighbours. If they
        # still flag, the local-order test does nothing.
        modes = ['0x00450720', '0x00450070', '0x0044fac0', '0x004504a0']
        still = [m for m in modes if any(s[0] == m for s in suspects)]
        p6 = not still
        out('  the four cLegoMiniFig::Mode* rows are cleared                     %s  %s'
            % ('PASS' if p6 else 'FAIL', still))
        # ⛔ NEGATIVE: locally_ordered must answer None at a run's edge, never True.
        rr = [(1, 10, 'a'), (2, 20, 'b'), (3, 30, 'c')]
        p7 = (locally_ordered(rr, 2) is True and locally_ordered(rr, 1) is None
              and locally_ordered([(1, 10, 'a'), (2, 5, 'b'), (3, 30, 'c')], 2) is False)
        out('  locally_ordered: True inside / None at edge / False on a swap     %s'
            % ('PASS' if p7 else 'FAIL'))
        out('')
        out('CONTROLS (compiland-level order measure)')
        # ⭐ POSITIVE: the compiland that produced the t1185 error must come back REORDERED.
        # If the measure cannot see the one reordering known to have caused a wrong row, it
        # is measuring nothing.
        v = verdict.get('scTriangle.cpp')
        p1 = bool(v) and v[0] == 'REORDERED'
        out('  scTriangle.cpp (where the t1185 row went wrong) is REORDERED      %s  (%s)'
            % ('PASS' if p1 else 'FAIL', v[0] if v else 'absent'))
        # ⛔ NEGATIVE: the verdict must be able to come out the OTHER way, or it is not a
        # measurement. At least one compiland with >=3 rows must be ORDER-PRESERVED.
        p2 = len(pres) > 0
        out('  at least one compiland IS order-preserved (%d)                    %s'
            % (len(pres), 'PASS' if p2 else 'FAIL'))
        # ⛔ NEGATIVE: the inversion counter itself, on hand-built input, both directions.
        p3 = (inversions([(1, 10), (2, 20), (3, 30)])[0] == 0
              and inversions([(1, 30), (2, 20), (3, 10)])[0] == 3
              and inversions([(1, 10), (2, 30), (3, 20)])[0] == 1)
        out('  inversions(): 0 / 3 / 1 on sorted, reversed and one-swap input    %s'
            % ('PASS' if p3 else 'FAIL'))
        # ⛔ NEGATIVE: a 2-row compiland must be UNTESTABLE, never ORDER-PRESERVED -- two rows
        # cannot disagree, and reporting that as clean is the absence-of-evidence trap.
        small = [c for c in unte if len(per[c]) == 2]
        p4 = all(verdict[c][0] == 'UNTESTABLE' for c in small) and len(unte) > 0
        out('  a compiland too small to invert is UNTESTABLE, not clean          %s'
            % ('PASS' if p4 else 'FAIL'))
        return 0 if (p1 and p2 and p3 and p4) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
