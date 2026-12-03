# -*- coding: utf-8 -*-
"""THE `owner` FIELD HOLDS THREE DIFFERENT NAMING DOMAINS AND NOTHING TELLS THEM APART. (t1143)

WHY THIS EXISTS
---------------
Three ticks running, a defect in `owner` bent a tool's verdict:

  t1140  init_consumer.py's key read only the parenthesised spelling `cSpline (Splines.cpp)` and
         dropped the BARE `AI System.cpp` -- 2001 of 4523 rows invisible, and "UNANIMOUS" meant
         unanimous among the half it could read.
  t1141  nine cTriggerManager rows carried a wrong or ABSENT owner, so the consumer signal
         predicted the wrong compiland for 0x0047e160.
  t1142  thirteen rows carried `Lego Car Bricks.cpp span (CRT dynamic-init scaffolding)` -- a
         POSITIONAL NOTE in the compiland field -- so mf_intorunblend.py reported a false
         "still unclaimed 1" for 25 ticks.

Every tool in this repo joins on `owner` to decide a compiland.  Nothing has ever checked what
is actually IN it.

WHAT IT MEASURES
----------------
Every row's `owner`, against the 465 compilands LR2.MAP names:

  ORACLE      the value resolves to a compiland LR2.MAP names -- the domain every join assumes
  PC-SIDE     a real source-file name with NO oracle counterpart (DirectInput.cpp,
              src/render/Rendering.cpp, Application.cpp, IntrusiveList.cpp).  NOT a defect --
              the PS2 build has no such object -- but a join cannot tell it from a typo.
  PROSE       a note, a span description, an uncertainty marker: `(PC platform - Windows
              Specific.cpp?)`, `(Raytracing/scAABBtree/scShape area -- TU NOT established)`.
  EMPTY       no owner recorded.

⛔⛔ AND THE TRAP THIS TOOL ALMOST FELL INTO ITSELF
---------------------------------------------------
The obvious repair is "if the string CONTAINS exactly one oracle compiland, use it".  That rule
rewrites 44 rows owned by `src/render/Rendering.cpp (PC/DX8 backend twin of PS2 Rendering.cpp)`
to **PS2 Rendering.cpp** -- the compiland the note exists to say it is NOT.

⭐ A MENTION IS NOT A CLAIM, in the owner field exactly as in ps2_name (t1127, t1137).  So the
recoverable set is narrow on purpose: the value must BEGIN with an oracle compiland (or carry
one in the standard `Class (Compiland.cpp)` head), carry no disclaimer token, AND carry no
REFUSAL wording -- `[derived: nearest preceding row]` and the `[bracket ...]` idiom are text
that refuses attestation, so "recovering" such a row MANUFACTURES one.  Both token families are
defined ONCE, in tools/map_oracle.py (OWNER_DISCLAIM + DERIVED_RE, unioned by
UNATTESTED_OWNER_RE/owner_refuses_attestation), and the GATE reads those same lists: this file
used to keep a hand-copied duplicate of the first list, the two drifted, and 27 refusal rows got
advertised here as safe cleanup (hk-fix-disclaim-bracket-blindspot, 2026-10-17).  Everything else
is reported and left alone.

⛔⛔ AND CLASSIFYING THE VALUE IS NOT CHECKING IT (t1236)
------------------------------------------------------
Everything above asks what DOMAIN an `owner` belongs to.  It never asks whether the value is RIGHT.
t1235 found a MULTI-OBJ verdict that was false because twelve rows said `Lighting.cpp` where
LR2.MAP says `PS2 Lighting.cpp` -- and every one of those twelve is ORACLE by the classifier above.

⭐⭐ **A `(func,global)` SYMBOL EXISTS IN EXACTLY ONE COMPILAND**, so for any row whose
`ps2_name` resolves to an out-of-line oracle symbol, `owner` and LR2.MAP's `found in` cannot both be
right.  `--attested` reports every disagreement.

⚠ **MULTIDEF ROWS ARE EXCLUDED, AND THAT IS NOT FUSSINESS.** For a header-defined function
`found in` names the compiland the PS2 LINKER happened to keep the copy in; the PC copy may
legitimately sit anywhere (t1234's COMDAT PLACEMENT).  Measured at t1236: 31 global disagreements
against 14 multidef ones, and the multidef set is exactly the noise this exclusion predicts.

⚠ **AND THE MAP ALONE DOES NOT SAY WHICH FIELD IS WRONG.** The row's own `ps2_name` could be the
error -- t1231 and t1233 both found precisely that, a right address under a wrong class.  So each
disagreement is corroborated by ADDRESS COMPANY: the compilands the nearest rowed neighbours' own
symbols attest.  At t1236, 30 of 31 came back with the neighbourhood agreeing with `found in`
against `owner`; the one that did not (0x004e7ae0) was left alone.

  python tools/audit_owner_field.py
  python tools/audit_owner_field.py --recoverable     # the rows a rewrite may safely touch
  python tools/audit_owner_field.py --attested        # owner vs LR2.MAP's `found in`
  python tools/audit_owner_field.py --control
  python tools/audit_owner_field.py --ledger <copy.json>   # run the gate against a COPY

EXIT CODES (HARD GATE since 2026-10-17, ops_queue hk-promote-owner-attestation-gate)
  0  every owner row that ASSERTS a compiland resolves to LR2.MAP or carries a
     [pc-only-name]/[repo-name]/[vendor] marker, AND the gate's fabricated controls behaved.
  1  a row ASSERTS an unattested compiland with no marker.  The baseline went 129 -> 86 -> 0, so a
     non-zero count is a REGRESSION, not a backlog.  Fix the row; never widen the gate.
  2  the gate is not trustworthy (its own controls, or the LR2.MAP matcher controls, are red).
     2 outranks 1: a red control run makes any count meaningless -- the retracted-107 lesson.
  EVERY mode exits with the gate verdict, including --attested and --recoverable.  A report mode
  that returned 0 while the gate was red would let the same ledger look green depending on the flag.

  THE CODE SET IS TOTAL (ops_queue hk-fix-audit-owner-field-exit-code, 2026-10-17): a run that
  could not COMPLETE also has a documented code, and it is 2 -- never 1, never negative.  Before
  this a missing/malformed ledger died in a traceback that exited 1, which is indistinguishable
  from a real GATE FAIL, and any off-contract return (the reported -1, which surfaces as 255 on
  some shells and reads as a crash) leaked straight to the harness.  run() below catches both.
  Argparse usage errors exit 2 by argparse's own convention; 2 always means NO TRUSTWORTHY
  VERDICT, never PASS.
  THE 122 MENTION-ONLY ROWS ARE NOT IN THE GATE.  A mention is not a claim; counting them would
  restore 122 permanent reds, which is exactly how a gate ends up ignored.
"""
import argparse
import collections
import json
import os
import re
import sys
import traceback

# The exit-code contract, as constants so no return path can improvise one (hk-fix-...).
PASS, FAIL, NOT_TRUSTWORTHY = 0, 1, 2
CONTRACT = (PASS, FAIL, NOT_TRUSTWORTHY)

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import map_oracle as MO        # the ONE LR2.MAP parser (four rules + controls).  Imported BEFORE
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)
                               # DISCLAIM below because DISCLAIM is now READ FROM this module.
REPO = os.path.dirname(HERE)
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
LAY = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\S+)\s+(.*?)\s*\(([^()]*?)\s*\)\s*$')
PAREN = re.compile(r'\(([^()]*\.cpp)\)\s*$')
BARE = re.compile(r'^([^()]*\.cpp)\s*$')
HEAD = re.compile(r'^([^()\[]*\.cpp)(?=$|[\s(\[])')          # compiland at the START
CLASSHEAD = re.compile(r'^\S+\s+\(([^()]*\.cpp)\)')          # `Class (Compiland.cpp) ...`
# ⛔ any of these means the string is TALKING ABOUT a compiland, not naming its owner.
# ⛔ `\bspan\b` is in this list because READING the shortlist caught it, not because it was
# foreseen: `Lego Car Bricks.cpp span (file-scope static scaffolding)` at 0x00440608 is the SAME
# positional wording t1142 proved wrong on thirteen rows -- the body sits inside that compiland's
# .text span and belongs to another .obj.  "X.cpp span" names a PLACE, not an owner.
# ONE SHARED TOKEN LIST (hk-fix-disclaim-bracket-blindspot, 2026-10-17).  This used to be a
# HAND-COPIED DUPLICATE of map_oracle.OWNER_DISCLAIM -- the same tokens typed twice, in two files.
# Duplicates drift, and this one did: the ledger's refusal family (`[derived: ...]` and the
# `[bracket ...]` idiom) was added in map_oracle as DERIVED_RE for the promotion freeze and never
# reached this file, so this classifier kept calling refusal rows "SAFELY recoverable".  There is
# now exactly ONE list, defined in tools/map_oracle.py, and BOTH the gate
# (owner_attestation_category) and this recoverable pass read it -- `DISCLAIM is MO.OWNER_DISCLAIM`
# is asserted in --control so the alias cannot be silently re-copied.  The name survives because
# packets quote `audit_owner_field.DISCLAIM`.
DISCLAIM = MO.OWNER_DISCLAIM
# The recoverable question is stricter than the gate's prose question: it must refuse BOTH families,
# so classify() asks MO.owner_refuses_attestation() (the union constant built from the same two
# single-sourced lists) rather than DISCLAIM alone.  See classify().


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def oracle_compilands():
    """Every compiland LR2.MAP names.  Delegates to tools/map_oracle.py so all THREE halves count
    -- the addressed table, the `found in` dep-tree, and the 3,570 `.mwcats_` object-section lines.

    MEASURED here (2026-10-17): the dep-tree/.mwcats_ halves add no compiland NAME the addressed
    table lacks (465 either way), so this is hygiene, not a verdict change -- the --control
    assertion len(comps) == 465 is what proves that.  Without it, a compiland that ever appeared
    ONLY as a `.mwcats_` line would read as "not an oracle compiland" and be counted against the
    ledger, which is the silent-drop defect rule (c)-hygiene exists to prevent.
    """
    return set(MO.get_oracle(MAP).compilands())


def classify(o, comps):
    """-> (domain, compiland_or_None, recoverable_bool)"""
    if not o:
        return 'EMPTY', None, False
    m = PAREN.search(o) or BARE.match(o)
    if m:
        c = m.group(1).strip()
        if c in comps:
            return 'ORACLE', c, False
        return 'PC-SIDE', None, False          # a clean .cpp the oracle does not have
    # not the canonical shape -- can the compiland still be read off the HEAD?
    # REFUSAL TEST, shared with the gate: OWNER_DISCLAIM wording AND the
    # `[derived: ...]` / `[bracket ...]` family.  A row that REFUSES attestation in its own text is
    # not a formatting victim -- recovering it would MANUFACTURE an attestation (hk-fix-disclaim-
    # bracket-blindspot; before this, 27 such rows were counted as safe cleanup here).
    if not MO.owner_refuses_attestation(o):
        for pat in (HEAD, CLASSHEAD):
            mm = pat.match(o)
            if mm and mm.group(1).strip() in comps:
                return 'PROSE', mm.group(1).strip(), True
    mentions = [c for c in comps if c in o]
    mentions = [c for c in mentions if not any(c != g and c in g for g in mentions)]
    return 'PROSE', (mentions[0] if len(mentions) == 1 else None), False


def analyse(ledger):
    comps = oracle_compilands()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for k, v in st.items():
        o = (v.get('owner') or '').strip()
        dom, c, rec = classify(o, comps)
        rows.append((k, o, dom, c, rec))
    return comps, st, rows


def attested_mismatches(ledger):
    """(mismatches, tally).  A mismatch is a row whose `owner` names an oracle compiland, whose
    `ps2_name` resolves to an OUT-OF-LINE oracle symbol, and whose two compilands are disjoint.

    Each mismatch carries the ADDRESS COMPANY verdict: what the nearest rowed neighbours' own
    symbols attest.  'ATTESTED' means the neighbourhood agrees with `found in` against `owner`.
    """
    from audit_src_spelling import oracle_found_in, oracle_kinds, compiland_of, kind_of
    from audit_obj_split import compiland as comp_tail
    fmaps, kmaps = oracle_found_in(), oracle_kinds()
    comps = oracle_compilands()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    addrs = sorted(a for a, _k, _v in LV.iter_rows(st))
    byaddr = {}
    for a, _k, v in LV.iter_rows(st):
        byaddr[a] = v

    def att_of(a):
        v = byaddr[a]
        return compiland_of(v.get('ps2_name') or v.get('name') or '', fmaps)

    tally = collections.Counter()
    mism = []
    for i, a in enumerate(addrs):
        v = byaddr[a]
        own = comp_tail((v.get('owner') or '').strip())
        if not own or own not in comps:
            tally['owner not an oracle compiland'] += 1
            continue
        nm = v.get('ps2_name') or v.get('name') or ''
        att = compiland_of(nm, fmaps)
        if not att:
            tally['no attested symbol'] += 1
            continue
        if own in att:
            tally['AGREES'] += 1
            continue
        if 'multidef' in (kind_of(nm, kmaps) or set()):
            tally['MISMATCH (multidef -- excluded)'] += 1
            continue
        tally['MISMATCH (global)'] += 1
        c = collections.Counter()
        for j in range(max(0, i - 4), min(len(addrs), i + 5)):
            if addrs[j] == a:
                continue
            for x in (att_of(addrs[j]) or ()):
                c[x] += 1
        hit_att = sum(n for x, n in c.items() if x in att)
        hit_own = c.get(own, 0)
        verd = ('ATTESTED' if hit_att > hit_own else
                ('OWNER' if hit_own > hit_att else 'NEIGHBOURS SILENT'))
        mism.append((a, own, sorted(att), verd, nm))
    return mism, tally


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--recoverable', action='store_true')
    ap.add_argument('--attested', action='store_true',
                    help="owner vs the compiland LR2.MAP's `found in` gives the row's own symbol")
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()
    comps, st, rows = analyse(args.ledger)

    dom = collections.Counter(r[2] for r in rows)
    out('rows %d, oracle compilands in LR2.MAP %d' % (len(rows), len(comps)))
    for k in ('ORACLE', 'PC-SIDE', 'PROSE', 'EMPTY'):
        out('  %-9s %5d' % (k, dom[k]))
    # ---- THE GATE (coordinator policy 2026-10-17, promoted by hk-promote-owner-attestation-gate).
    # It used to print a WARNING WITH A COUNT because 129 -- then 86 -- owner rows were legitimately
    # unmarked, and a gate that is always red gets ignored.  The count is 0 now, so it fails loudly:
    # that is the only thing that stops NEW rows re-introducing unattested compiland claims.
    # It is run over the ROW DICTS, not owner-string pairs, because derived_owner_conflicts() reads
    # row["state"] -- on pairs that check could never fire (a silent no-op).  All wording, the
    # fabricated selftest and the exit code come from map_oracle.policy_verdict() so no caller can
    # re-invent a weaker (or accidentally over-broad) version.
    gate_lines, gate_exit = MO.policy_verdict(st, MO.get_oracle(MAP))
    for ln in gate_lines:
        out(ln)

    rec = [r for r in rows if r[4]]
    out('')
    out('  PROSE values whose compiland is SAFELY recoverable (head match, no disclaimer and no'
        ' derived/bracket refusal): %d rows' % len(rec))
    out('  PROSE values left alone (a mention is not a claim): %d rows'
        % (dom['PROSE'] - len(rec)))

    if args.attested:
        MO.run_controls(MO.get_oracle(MAP))   # rule (d): no contradiction count without controls
        mism, tally = attested_mismatches(args.ledger)
        out('')
        out('OWNER vs LR2.MAP `found in`, per row')
        for key, n in tally.most_common():
            out('  %-34s %d' % (key, n))
        out('')
        out('  the GLOBAL disagreements, with the ADDRESS-COMPANY verdict:')
        for a, own, att, verd, nm in mism:
            out('   0x%08x  owner %-26s -> attested %-24s  %-17s %s'
                % (a, own[:26], ', '.join(att)[:24], verd, nm[:46]))
        vc = collections.Counter(m[3] for m in mism)
        MO.guard_zero(len(mism), 'owner-vs-oracle global disagreements',
                      oracle=MO.get_oracle(MAP))
        out('  -> %d global disagreement(s): %s   [controls green: a zero here is a real zero]'
            % (len(mism), dict(vc)))
        out('  ATTESTED = the neighbourhood agrees with `found in` against `owner`; OWNER or')
        out('  NEIGHBOURS SILENT = read the row, do not fold it.')
        return gate_exit

    if args.recoverable:
        out('')
        by = collections.defaultdict(list)
        for k, o, _d, c, _r in rec:
            by[(o, c)].append(k)
        for (o, c), ks in sorted(by.items(), key=lambda x: -len(x[1])):
            out('  %3d rows  %-58s -> %s' % (len(ks), repr(o)[:56], c))
            # t1215: say when the key list is truncated.
            out('            %s%s' % (', '.join(sorted(ks)[:8]),
                                      '  ... and %d more' % (len(ks) - 8) if len(ks) > 8 else ''))
        return gate_exit

    if not args.recoverable:
        out('')
        out('  the PROSE values NOT recoverable, most common first:')
        left = collections.Counter(r[1] for r in rows if r[2] == 'PROSE' and not r[4])
        for o, n in left.most_common(8):
            out('     %3d  %s' % (n, repr(o)[:78]))
        out('')
        out('  the PC-SIDE values (real source names with no oracle counterpart):')
        pcs = collections.Counter(r[1] for r in rows if r[2] == 'PC-SIDE')
        for o, n in pcs.most_common(8):
            out('     %3d  %s' % (n, repr(o)[:78]))

    if args.control:
        out('')
        out('CONTROLS (t1143)')
        # rule (d) applied to the MAP matcher itself: positive controls on strings LR2.MAP
        # demonstrably names, negative controls on fakes.  A green run is what licenses every zero
        # this tool prints, including the "0 disagreements" line in --attested.
        green, cres = MO.run_controls(MO.get_oracle(MAP), raise_on_failure=False)
        out('  LR2.MAP matcher controls (%d positive + %d negative)                %s'
            % (sum(1 for r in cres if r['kind'] == 'positive'),
               sum(1 for r in cres if r['kind'] == 'negative'), 'PASS' if green else 'FAIL'))
        for r in [x for x in cres if not x['ok']]:
            out('     FAIL %-26s %s' % (r['id'], r['detail']))
        # the promotion freeze must fire on a fabricated derived+DONE row and stay quiet on the
        # real derived rows (all IDENTIFIED today, which is the state being protected).
        fake = {'0x00000000': {'owner': 'cFoo (Bar.cpp) [derived: nearest preceding row]',
                               'state': 'DONE'}}
        p12 = len(MO.derived_owner_conflicts(fake)) == 1
        n_der = sum(1 for v in st.values() if MO.DERIVED_RE.search(v.get('owner') or ''))
        p13 = len(MO.derived_owner_conflicts(st)) == 0
        out('  positive: a derived owner used to justify DONE is caught              %s'
            % ('PASS' if p12 else 'FAIL'))
        out('  negative: none of the %d real derived/bracket rows claims DONE        %s'
            % (n_der, 'PASS' if p13 else 'FAIL'))
        # --- hk-fix-disclaim-bracket-blindspot: the two properties that must BOTH hold.  (p16) a
        # row that refuses attestation is NOT recoverable -- every one of these heads IS an oracle
        # compiland, so without the refusal test all three would be counted as safe cleanup.
        # (p17) the gate must still be able to go RED on an assertion that carries refusal wording.
        p16 = ( DISCLAIM is MO.OWNER_DISCLAIM
                and classify('Network.cpp [bracket: Network.cpp rows on both sides of both gaps]',
                             comps)[2] is False
                and classify('Models.cpp [derived: nearest preceding row]', comps)[2] is False
                and classify('Snow.cpp [bracketed neighbourhood evidence]', comps)[2] is False
                and classify('Particles.cpp file-scope constant initialiser', comps)[2] is True
                and MO.owner_refuses_attestation('Pause.cpp bracket'))
        out('  negative: `[bracket...]`/`[derived: ...]` heads are NOT recovered     %s'
            % ('PASS' if p16 else 'FAIL -- the over-count that manufactures attestations is back'))
        _o = MO.get_oracle(MAP)
        # refusal FIRST: _PAREN_COMP is end-anchored, so this is the spelling that ASSERTS.
        c_der = MO.owner_attestation_category(
            '[derived: nearest preceding row] cGhostThing (NotARealCompiland99.cpp)',
            _o, MO.OWNER_MARKERS)
        c_brk = MO.owner_attestation_category(
            '[bracket, NOT an attestation] cGhostThing (NotARealCompiland99.cpp)',
            _o, MO.OWNER_MARKERS)
        p17 = c_der == 'claim' and c_brk == 'claim'
        out('  the refusal text does NOT excuse an ASSERTION in the gate (%s/%s)  %s'
            % (c_der, c_brk, 'PASS' if p17 else 'FAIL -- the gate has been WIDENED'))
        p1 = dom['ORACLE'] > 4000 and len(comps) == 465
        out('  the bulk of the ledger resolves to an oracle compiland   %s  (%d)'
            % ('PASS' if p1 else 'FAIL', dom['ORACLE']))
        # ⛔ THE LOAD-BEARING NEGATIVE: the DX8 backend rows must NOT be recovered as
        # `PS2 Rendering.cpp`, the compiland their own note exists to disclaim.
        dx = [r for r in rows if 'PC/DX8 backend twin' in r[1]]
        p2 = len(dx) >= 40 and not any(r[4] for r in dx) and not any(r[3] for r in dx)
        out('  negative: %d `DX8 backend twin of PS2 Rendering.cpp` rows are NOT recovered  %s'
            % (len(dx), 'PASS' if p2 else 'FAIL'))
        # both spellings of a correct owner must classify as ORACLE
        a = classify('cSpline (Splines.cpp)', comps)[0]
        b = classify('AI System.cpp', comps)[0]
        p3 = a == 'ORACLE' and b == 'ORACLE'
        out('  both canonical spellings classify as ORACLE              %s  (%s/%s)'
            % ('PASS' if p3 else 'FAIL', a, b))
        # a fabricated compiland must never classify as ORACLE
        p4 = classify('Definitely Not A Compiland.cpp', comps)[0] == 'PC-SIDE'
        out('  negative: a fabricated .cpp is not ORACLE                %s'
            % ('PASS' if p4 else 'FAIL'))
        # the t1142 shape must be recoverable, and to the RIGHT compiland
        p5 = classify('Particles.cpp file-scope constant initialiser', comps) \
            == ('PROSE', 'Particles.cpp', True)
        out('  positive: `<Compiland.cpp> <suffix>` recovers that compiland  %s'
            % ('PASS' if p5 else 'FAIL'))
        # ⛔ the second trap, found by READING the shortlist rather than by foresight
        p6 = not classify('Lego Car Bricks.cpp span (file-scope static scaffolding)', comps)[2]
        out('  negative: `<Compiland.cpp> span (...)` is NOT recovered   %s'
            % ('PASS' if p6 else 'FAIL'))
        # --- t1236: the --attested join, on the LIVE map ---
        from audit_src_spelling import oracle_found_in as _ofi, compiland_of as _cof
        _f = _ofi()
        _a = _cof('cLight::SwitchLight(unsigned int)', _f) or set()
        p7 = _a == set(['PS2 Lighting.cpp'])
        out('  attested: cLight::SwitchLight -> PS2 Lighting.cpp         %s  (%s)'
            % ('PASS' if p7 else 'FAIL', ', '.join(sorted(_a)) or 'none'))
        _b = _cof('cFoyerHotSpot::InitialiseObject()', _f) or set()
        p8 = _b == set(['Hotspots.cpp'])
        out('  attested: cFoyerHotSpot::InitialiseObject -> Hotspots.cpp %s  (%s)'
            % ('PASS' if p8 else 'FAIL', ', '.join(sorted(_b)) or 'none'))
        _c = _cof('cMenuManager::ModeInitialise(eMenuMode)', _f) or set()
        p9 = _c == set(['Menu.cpp'])
        out('  attested: an AGREEING row still resolves to its own owner %s  (%s)'
            % ('PASS' if p9 else 'FAIL', ', '.join(sorted(_c)) or 'none'))
        p10 = _cof('(MaskToCount -- PC-only DirectInput helper)', _f) is None
        out('  negative: a PC-only name attests NOTHING                  %s'
            % ('PASS' if p10 else 'FAIL'))
        # --- the GATE ITSELF is controlled: a fabricated unmarked assert must be caught and a
        # known-attested owner must pass.  A gate never observed to fail is not a gate, and a
        # broken classifier must not be able to report a green zero.
        st_ok, _st_lines, st_res = MO.attestation_selftest(MO.get_oracle(MAP))
        p14 = st_ok
        n_claim = sum(1 for r in st_res if r[2] == 'claim')
        n_att = sum(1 for r in st_res if r[2] == 'attested')
        out('  gate controls: %d fabricated ASSERT row(s) caught, %d attested row(s) passed  %s'
            % (n_claim, n_att, 'PASS' if p14 else 'FAIL -- the gate cannot be trusted'))
        for cid, owner, want, got, good, _why in st_res:
            if not good:
                out('     FAIL %-24s want=%-9s got=%-9s' % (cid, want, got))
        # the gate must also fire on a LIVE-shaped fabricated ledger, end to end
        fake_st = {'0x00000000': {'owner': 'cGhost (NotARealCompiland99.cpp)',
                                  'state': 'IDENTIFIED', 'ps2_name': ''}}
        _fl, fake_code = MO.policy_verdict(fake_st, MO.get_oracle(MAP))
        p15 = fake_code == 1
        out('  negative: a one-row ledger asserting a fake compiland exits %d      %s'
            % (1, 'PASS' if p15 else 'FAIL -- exit %d, the gate is decorative' % fake_code))
        mism, tally = attested_mismatches(args.ledger)
        # This control tests the JOIN, not the data: if the (class, method) keying broke, nearly
        # every row would 'disagree'.  An arbitrary ratio (my first try was AGREES > 100x, which
        # failed by 2 and measured nothing) is the wrong shape -- a RATE bound is the right one.
        spoke = tally['AGREES'] + len(mism)
        p11 = spoke > 2000 and len(mism) < 0.05 * spoke
        out('  the join resolves: %d of %d rows where both fields speak agree (%.1f%% disagree)  %s'
            % (tally['AGREES'], spoke, 100.0 * len(mism) / max(spoke, 1),
               'PASS' if p11 else 'FAIL'))
        controls_ok = bool(p1 and p2 and p3 and p4 and p5 and p6
                           and p7 and p8 and p9 and p10 and p11
                           and green and p12 and p13 and p14 and p15
                           and p16 and p17)
        # THE CONTRACT: a red control run means the gate is NOT TRUSTWORTHY -> 2, and 2 OUTRANKS a
        # red ledger (1).  This line used to be max(gate_exit, 0 if controls_ok else 1), which
        # returns 1 -- the comment stated the ranking, the code did not implement it.  Measured
        # with a fabricated ledger whose derived+DONE row turns the p13 control red AND whose
        # ASSERT row turns the gate red: it exited 1, so a harness testing rc == 2 never learned
        # the gate was broken.
        return gate_exit if controls_ok else NOT_TRUSTWORTHY
    return gate_exit


def run():
    # main() PLUS the exit-code contract guard.  Every process exit goes through here.
    #
    # WHY A GUARD AND NOT JUST FIXED RETURNS: every report mode takes its code from
    # map_oracle.policy_verdict(), so the tool could still leave with a code a harness cannot
    # read, in two ways that are the SAME defect as the reported -1.  (a) An uncaught exception
    # -- a missing or malformed ledger, or a MAP control that RAISES out of MO.guard_zero in
    # --attested -- exited 1, which means GATE FAIL.  (b) An unexpected return value left the
    # process with whatever it was.  A run that produced NO verdict is neither FAIL nor a crash:
    # it is NOT TRUSTWORTHY, so it exits 2 and says why.  RED STAYS REACHABLE: a red ledger still
    # returns 1 and a red control set still returns 2, both proven against fabricated ledgers
    # (2026-10-17, see the --control comment and docs/ai/autonomous-ops.md).
    try:
        code = main()
    except (KeyboardInterrupt, SystemExit):
        raise                    # Ctrl-C and argparse's usage-error 2 belong to the caller
    except BaseException:        # unusable ledger, dead parser, internal fault
        traceback.print_exc()
        out('NO VERDICT -- the gate could not run to completion, so it is NOT TRUSTWORTHY.  '
            'Exit %d (never %d: a crash must not be readable as GATE FAIL).'
            % (NOT_TRUSTWORTHY, FAIL))
        return NOT_TRUSTWORTHY
    if code not in CONTRACT:
        out('OFF-CONTRACT VERDICT %r from main() -- the documented set is %s.  A code outside it '
            '(a negative one surfaces as 255 and reads as a crash) can be trusted as neither '
            'PASS nor FAIL, so reporting NOT TRUSTWORTHY.  Exit %d'
            % (code, '/'.join(str(c) for c in CONTRACT), NOT_TRUSTWORTHY))
        return NOT_TRUSTWORTHY
    return code


if __name__ == '__main__':
    sys.exit(run())
