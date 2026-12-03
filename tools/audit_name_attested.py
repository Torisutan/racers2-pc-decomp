# -*- coding: utf-8 -*-
"""IS THE NAME ON THIS ROW A SYMBOL THE ORACLE ACTUALLY CONTAINS? (t1157)

WHY
---
t1156 found five rows named `cBonusAIObject::...` that were `cMenuManager`'s. Three were `DONE`
with byte-match goldens and had been green for weeks.  The tell was available the whole time and
nobody had looked for it: **`cBonusAIObject::cBonusAIObject` does not exist in LR2.MAP.**  That
is the second instance of the shape (the first was `cStringThing`, see the memory note).

⛔⛔ AND THE EXISTING AUDIT COULD NOT SEE IT.  `audit_inferred_names.py` (t1024) sweeps rows that
carry an `[inferred]` MARKER and asks whether the oracle in fact names them.  It is a good audit
and it found 5 false markers in 84 rows.  But the t1156 rows carried **no marker at all** -- they
asserted a bare `Class::Method()` as fact.
⭐⭐ **AN AUDIT THAT CHECKS MARKED CLAIMS CANNOT SEE UNMARKED ONES, AND THE UNMARKED ONES ARE THE
MORE DANGEROUS HALF** -- a marker is a request to be checked, and the rows that most need
checking are precisely the ones that never asked.

WHAT IT MEASURES
----------------
Every row whose `ps2_name` opens with a `Class::Method(...)` signature - i.e. ASSERTS an oracle
symbol - is looked up four ways before being reported:

  1. the exact signature in the ADDRESSED table;
  2. the same `Class::Method` under any other signature spelling;
  3. the MANGLED name-only half (`Method__NNClassFargs`), which is where a symbol the PS2
     INLINED leaves its name behind -- reusing audit_inferred_names.probe() rather than
     reimplementing the demangler;
  4. the dependency-tree lines.

⚠ Step 3 is not optional.  Checking only the addressed table reports **373** unattested rows;
adding same-name spellings gives 237; adding the mangled half gives **145**.  The first number
is 2.5x the truth and every digit of the difference is my own instrument.

THEN IT CLASSIFIES, because most of the 145 are honest:
  ctor-inferred   `cRegisterX::cRegisterX` - the oracle names no registration constructor, and
                  the vein infers them from the class by a settled convention (98 of them, t1136)
  class-invented  the CLASS is not in LR2.MAP either (cUnk4e2850, sRec, cWideText) - a deliberate
                  placeholder for an unidentified PC TU
  Fn-placeholder  `Fn<hex>` - honest by construction
  SUSPECT         a flat method name on an ORACLE-ATTESTED class: the t1156 shape

⛔ SUSPECT IS A WORKLIST, NOT A VERDICT.  Many will be real PC-only methods of a real class -
the PC has Win32/DirectX code the PS2 build has no counterpart for.  What the tool asserts is
only that **the row states as fact a name the oracle has never contained, and says nothing about
that.**  The `owner-mismatch` column carries the t1156 tell: the row's owning compiland is not
the compiland LR2.MAP gives that class.

⛔⛔ t1194 -- **THE owner-mismatch COLUMN RESOLVES class -> compiland FROM THE ADDRESSED TABLE
ALONE, AND A CLASS WHOSE METHODS ARE SPLIT ACROSS COMPILANDS THEREFORE PRODUCES A FALSE TELL.**
Its only MISMATCH was 0x004c0510, owner Textures.cpp, on the grounds that the sole `cMaterial`
symbol in the addressed table is `cMaterial::cMaterial()` in Renderer.cpp. But the `.mwcats_` /
name-only half carries `Allocate__9cMaterialFRC14cMaterialPropsi`,
`IsMaterialTheSame__9cMaterialFRC14cMaterialProps` and `SetUpdateCallback__9cMaterialFPFP9cMateriali_i`
**all tagged Textures.cpp**, and the latter two are already rowed there. The constructor lives in
one compiland and the methods in another; the owner was right and the tell was wrong.

⭐ SO: a mismatch from this column is a QUESTION, not a finding - resolve the class against ALL
THREE shapes of LR2.MAP before believing it. The same half also supplied the correct name: the row
had asserted an invented `cMaterial::Initialise(cMaterialProps*, unsigned char)` with no
`[inferred]` marker, and the attested symbol is `cMaterial::Allocate(const cMaterialProps&,int)` -
whose mangled parameter list matches the measured `ret 8` and whose body copies a 0x4c-byte props
block, marks the slot in use and zeroes a refcount. **The name-only half is where the answer was,
in exactly the way [[oracle-nontext-symbol-list]] says: inlining removes the ADDRESS, not the NAME.**

  python tools/audit_name_attested.py
  python tools/audit_name_attested.py --control
"""
import argparse
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import audit_inferred_names as A

LEDGER = os.path.join(os.path.dirname(HERE), 'docs', 'evidence', '_audit', 'status.json')
SIG = re.compile(r'^([A-Za-z_]\w*(?:<[^>]*>)?)::(~?[A-Za-z_]\w*)\(([^()]*)\)')
FNPLACE = re.compile(r'^(?:Fn|Fwd|Get|Set)[0-9a-fA-F]{5,6}$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def analyse(ledger=LEDGER):
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    addressed, mangled = A.load()
    ocls = collections.defaultdict(set)
    for nm, hits in addressed.items():
        if '::' in nm:
            for _a, _sec, comp in hits:
                ocls[nm.split('::')[0]].add(comp)

    asserted, unattested = 0, []
    for k, v in st.items():
        n = (v.get('ps2_name') or '').strip()
        m = SIG.match(n)
        if not m:
            continue
        asserted += 1
        cls, meth = m.group(1), m.group(2)
        if m.group(0) in addressed:
            continue
        if any(s.startswith(cls + '::' + meth + '(') for s in addressed):
            continue
        ah, mh, _pre = A.probe(addressed, mangled, cls, meth)
        if ah or mh:
            continue
        unattested.append((k, cls, meth, v))

    def kind(cls, meth):
        # ⛔⛔⛔ t1205: THE CLASS TEST MUST COME FIRST. This used to check `cls == meth` before
        # `cls not in ocls`, so a CONSTRUCTOR OF AN INVENTED CLASS was filed as the harmless-
        # sounding `ctor-inferred` instead of `class-invented` - hiding the one dangerous case
        # inside the one bucket nobody needed to look at.
        if cls not in ocls:
            return 'class-invented'
        if cls == meth:
            # ⭐ AND THIS BUCKET IS NOT WORK, BY LANGUAGE RULE. A C++ constructor's name IS its
            # class name; it cannot be "unattested" in the way a method name can, because we did
            # not choose it. Once the class is attested (81 of 83 rows at t1205), such a row
            # asserts NOTHING beyond the class. t1204 reported "80 BARE ctor rows" as the honest
            # remaining work; t1205 measured that none of it was work at all.
            return 'ctor-inferred'
        if FNPLACE.match(meth):
            return 'Fn-placeholder'
        return 'SUSPECT'
    return st, ocls, asserted, unattested, kind


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()
    st, ocls, asserted, unattested, kind = analyse(args.ledger)

    buckets = collections.Counter(kind(c, m) for _k, c, m, _v in unattested)
    out('rows whose ps2_name ASSERTS a Class::Method(...) signature : %d' % asserted)
    out('  attested NOWHERE in LR2.MAP (4 lookups)                  : %d' % len(unattested))
    for b in ('ctor-inferred', 'class-invented', 'Fn-placeholder', 'SUSPECT'):
        out('     %-16s %d' % (b, buckets[b]))
    out('')
    # ⛔⛔⛔ t1204: THE LEDGER HAS SEVERAL CONVENTIONS FOR "THIS NAME IS OURS", AND EVERY AUDIT
    # HERE KNEW ONLY ONE. Measured across the rows whose Class::Method is attested nowhere:
    #     literal [inferred]  74      parenthesised + "no PS2"   77
    #     "PC-only"           67      "local;"                   15
    #     placeholder/ours     3      [TODO                       6
    # t1203 read the SUSPECT count as work and found 13 of 17 already marked. t1204 did the same
    # to `class-invented` and found ALL 53 rows asserting an unattested CLASS already disclaimed -
    # ZERO bare. A count that mixes disclaimed rows with bare ones is not a count of work, so
    # every bucket below now reports the split.
    DISCLAIMED = re.compile(
        r'inferred|no PS2|PC[- ]only|PC-side|local;|NOT game source|placeholder|\bours\b|\[TODO',
        re.I)

    def split(rows):
        d = sum(1 for r in rows if DISCLAIMED.search(r[3].get('ps2_name') or ''))
        return d, len(rows) - d

    out('')
    out('  DISCLAIMED vs BARE, per bucket (t1204 -- a bucket count is NOT a work count):')
    work_bare = 0
    for bucket in ('ctor-inferred', 'class-invented', 'Fn-placeholder', 'SUSPECT'):
        rows_b = [(k, c, m, v) for k, c, m, v in unattested if kind(c, m) == bucket]
        d, b_ = split(rows_b)
        if bucket == 'ctor-inferred':
            # ⭐ t1205: NOT A WORK BUCKET. Reaching here means the CLASS is attested (the class
            # test now runs first), and a C++ constructor's name IS its class name - we did not
            # choose it, so it cannot be an unattested assertion. Printing a "BARE" count here
            # invited the same wrong conclusion three ticks running; say what it means instead.
            out('     %-16s %3d total | NOT A WORK BUCKET: the class is attested and a ctor\'s'
                % (bucket, len(rows_b)))
            out('     %-16s     name IS its class name, so the row asserts nothing we chose.' % '')
            continue
        work_bare += b_
        out('     %-16s %3d total | %3d declare themselves OURS | %3d BARE'
            % (bucket, len(rows_b), d, b_))
    out('     %-16s BARE assertions across the work buckets: %d' % ('==>', work_bare))
    if work_bare == 0:
        out('     \U0001F3C1 t1194-t1205: NO ROW IN THIS POPULATION STILL ASSERTS AN UNVERIFIED '
            'NAME AS FACT.')

    sus = [(k, c, m, v) for k, c, m, v in unattested if kind(c, m) == 'SUSPECT']
    # ⛔⛔ t1203: SUSPECT DOES NOT MEAN "UNMARKED", AND THE RAW COUNT IS NOT THE WORK.
    # This bucket asks one question only: is the METHOD attested on an attested CLASS? A row that
    # is correctly marked `[inferred]` -- i.e. already dispositioned as ours, PC-only -- still
    # sits here, because its name still is not in the oracle. At t1203, 13 of 17 SUSPECT rows were
    # already marked and only 4 were bare. Reporting the split is the difference between a number
    # that means "work remaining" and one that does not.
    bare = [r for r in sus if 'inferred' not in ((r[3].get('ps2_name') or '').lower())]
    out('  SUSPECT -- a flat method name on an ORACLE-ATTESTED class (%d):' % len(sus))
    out('     of these, ALREADY MARKED [inferred] (dispositioned) : %d' % (len(sus) - len(bare)))
    out('     still a BARE assertion (the real work)              : %d' % len(bare))
    if not bare:
        out('     \U0001F3C1 t1194-t1203 CAMPAIGN CLOSED: every SUSPECT row is renamed or marked.')
    COMP = re.compile(r'\(([^()]*\.cpp)\)\s*$')

    def twin(name):
        """⭐ t1157: `X.cpp` and `PS2 X.cpp` (and `.c`) are the SAME translation unit under two
        platform names -- t1143's PC-SIDE domain. Without this the tell fires on three rows
        whose only fault is being named from the PC side: cVideoInterface (Play Movie.cpp vs
        `PS2 Play Movie.c`) and two cRenderer rows (src/render/Rendering.cpp vs
        `PS2 Rendering.cpp`). A tell that cries wolf on a known naming convention is noise."""
        b = os.path.basename((name or '').strip())
        for pre in ('PS2 ', 'PC '):
            if b.startswith(pre):
                b = b[len(pre):]
        return re.sub(r'\.(cpp|c)$', '', b).lower()

    mism = 0
    for k, c, m, v in sorted(sus):
        o = (v.get('owner') or '').strip()
        mo = COMP.search(o) or re.match(r'^([^()]*\.cpp)\s*$', o)
        own = mo.group(1).strip() if mo else None
        bad = bool(own) and twin(own) not in {twin(x) for x in ocls.get(c, set())}
        mism += bad
        out('     %s %-44s %-13s %s%s'
            % (k, ('%s::%s' % (c, m))[:42], v.get('state'), own or '(no compiland)',
               '   <== owner is not a compiland LR2.MAP gives this class' if bad else ''))
    out('')
    out('  of the SUSPECT rows, owner-vs-class-compiland MISMATCH: %d  (the t1156 tell)' % mism)

    if args.control:
        out('')
        out('CONTROLS (t1157)')
        addressed, mangled = A.load()
        p1 = len(addressed) == 9052 and len(mangled) > 6000
        out('  both halves of LR2.MAP are loaded                        %s  (%d / %d)'
            % ('PASS' if p1 else 'FAIL', len(addressed), len(mangled)))
        # ⭐ the case that motivated the tool: it must now be ABSENT (t1156 corrected it)
        p2 = not any(c == 'cBonusAIObject' and m == 'cBonusAIObject'
                     for _k, c, m, _v in unattested)
        out('  t1156: no row still asserts cBonusAIObject::cBonusAIObject %s'
            % ('PASS' if p2 else 'FAIL'))
        # ⛔ THE NEGATIVE THAT MATTERS: a name attested ONLY in the mangled half must NOT
        # be reported. cStartLightsManager::End is exactly that case.
        ah, mh, _p = A.probe(addressed, mangled, 'cStartLightsManager', 'End')
        p3 = not ah and mh and not any(c == 'cStartLightsManager' and m == 'End'
                                       for _k, c, m, _v in unattested)
        out('  negative: a MANGLED-ONLY name is not reported unattested  %s'
            % ('PASS' if p3 else 'FAIL'))
        # a fabricated class must be reported
        p4 = kind('NoSuchClassZZ', 'Method') == 'class-invented'
        out('  a fabricated class classifies as class-invented           %s'
            % ('PASS' if p4 else 'FAIL'))
        return 0 if (p1 and p2 and p3 and p4) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
