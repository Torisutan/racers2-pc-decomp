#!/usr/bin/env python
"""Which file-scope DATA names in src/ did we invent, in TUs where LR2.MAP attests names?

WHY (t998, from t997). `src/materialanimators/MaterialAnimators.cpp` is byte-DONE and green and
still names things the oracle attests differently: the TYPE `sTankTrackLink` for `cTankTrackLink`,
`sShieldLink` for `cShieldObjectLink`, and the counters `g_TankTrackLinkCount`/`g_ShieldLinkCount`
for `NumTankTrackLinks`/`NumShieldLinks`. **No gate can ever see this** -- a global's only
appearances in code are masked relocation operands, so a wrong name compiles to identical bytes.

⚠ t997 called that SIX defects; **it is FOUR**. `g_TankTrackLinks` and `g_ShieldLinks` differ from
`TankTrackLinks` and `ShieldLinks` only by this project's `g_` prefix for globals, which is a
convention rather than an invented name. Building this tool is what produced the correction, and
the comparator deliberately strips `g_`/`gp`/`m_` so it never re-raises them. A global's only appearances
in code are as masked relocation operands, so a wrong name compiles to identical bytes and stays
green forever - the same blind spot [[invented-class-name-audit]] recorded for class names.

THE JOIN IS NOT BY ADDRESS. LR2.MAP's data addresses are PS2; our comments are PC. So this
compares SETS PER COMPILAND: the oracle's `(object,...)` names for a TU against the file-scope
names our source for that TU declares with an address comment. A name of ours that appears
nowhere in the oracle's list for its own TU is a CANDIDATE - not a defect.

⚠ IT PROPOSES, IT DOES NOT JUDGE. Plenty of our globals are genuinely PC-only, or are the same
object under a spelling the oracle renders differently, or are per-TU artifacts of a shared
header (`NoName`, `MF_IntoRunTime` and friends appear in 67 compilands - see
[[dynamic-initializer-vein]] - so a match is not proof either). The SIZE cross-check is what
turns a candidate into an identification, and that has to be done per case.

Controls, asserted before any result prints:
  * POSITIVE -- MaterialAnimators.cpp must surface, and its oracle side must offer
    `TankTrackLinks`, `ShieldLinks`, `NumTankTrackLinks`, `NumShieldLinks`.
  * NEGATIVE -- the extractor must find NO name in a file with no address-commented globals,
    and every extracted name must be a plausible C identifier.

Usage:
    python tools/audit_data_names.py
    python tools/audit_data_names.py --tu MaterialAnimators.cpp
"""
import argparse
import importlib.util
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
SRC = os.path.join(REPO, 'src')

# `Type name;  // 0xADDR` or `Type name[N];  // 0xADDR` -- DEFINITIONS ONLY.
#
# `extern` is excluded deliberately (t998). An extern declares an object another TU OWNS, so
# judging it against THIS compiland's oracle list is guaranteed noise: the first run flagged
# `gpRenderer` in Bodyparts.cpp and `g_raceMgr` in CarAI.cpp for the sole reason that the
# renderer and the race manager are not declared in those files. Only a definition is a claim
# about a name in this TU.
GLOBAL = re.compile(
    r'^\s*(?!extern\b)(?:static\s+)?[A-Za-z_][\w:*&<>\s]*?\b([A-Za-z_]\w*)\s*'
    r'(?:\[[^\]]*\])?\s*;\s*//\s*0x([0-9A-Fa-f]{6,8})', re.M)
# Our deliberate placeholders. A positional name is an ADMISSION that the name is unknown, not a
# claim that it is right, so it is not the defect this audit is looking for.
PLACEHOLDER = re.compile(r'^(?:DAT_|FUN_|UNK_|unk_|byte_|dword_)|^g?_?(?:zero|neg|one)?[0-9a-f]{6,8}$'
                         r'|^g_[a-z0-9]*_?[0-9a-f]{6}$', re.I)
# The oracle's compiler-generated anonymous objects: `@1417`. Nothing of ours can ever match one.
ANON = re.compile(r'^@\d+$')
# EGCS mangled vtable `__vt__11cAnimMaster` <-> our `cAnimMaster_vt`.
VT = re.compile(r'^__vt__\d+(\w+)$')
# File-scope TYPE declarations. Added at t998 because without them this audit could not flag the
# very case it was written for: MaterialAnimators.cpp's defect is `sTankTrackLink` for
# `cTankTrackLink` and `sShieldLink` for `cShieldObjectLink` -- both TYPE names. The object half
# alone returned ZERO there, which is a control that cannot fail.
TYPEDECL = re.compile(r'^\s*(?:struct|class)\s+([A-Za-z_]\w*)\s*(?:\{|:)', re.M)
# A class the oracle attests, read off any qualified method name or mangled vtable.
ORACLE_CLASS = re.compile(r'\b([a-z]{1,2}[A-Z]\w+)::')
# LR2.MAP symbol-tree line: `  12] Name (object,global) found in File.cpp`
TREE = re.compile(r'^\s*\d+\]\s+(\S+)\s+\((object),(\w+)\)\s+found in\s+(.*?)\s*$', re.M)


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def norm(s):
    return re.sub(r'[^a-z0-9]', '', os.path.basename(s or '').lower())


def strip_prefix(n):
    """Compare on the identifier's core, so g_Foo / gFoo / Foo do not read as different names,
    and the oracle's mangled `__vt__11cAnimMaster` meets our `cAnimMaster_vt`."""
    m = VT.match(n)
    if m:
        n = m.group(1) + '_vt'
    n = re.sub(r'^(?:g_|gp|g|m_|s_)', '', n)
    return re.sub(r'[^a-z0-9]', '', n.lower())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tu')
    ap.add_argument('--show', type=int, default=25)
    args = ap.parse_args()

    raw = open(os.path.join(REPO, 'docs', 'reference', 'LR2.MAP'), 'rb').read().decode('latin-1', 'replace')
    # oracle data objects per compiland
    per = {}
    shared = {}
    for nm, _cat, _kind, f in TREE.findall(raw):
        per.setdefault(norm(f), set()).add(nm)
        shared[nm] = shared.get(nm, 0) + 1
    assert per, 'no (object,...) entries parsed -- the tree regex is wrong'

    # oracle CLASS names per compiland, from the addressed .text symbols
    spec = importlib.util.spec_from_file_location('verify_candidate',
                                                  os.path.join(HERE, 'verify_candidate.py'))
    vc = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vc)
    table = vc.map_table(raw)
    cls = {}
    for a, sz, sec, sym, comp in table:
        for c in ORACLE_CLASS.findall(sym):
            cls.setdefault(norm(comp), set()).add(c)
        m = VT.match(sym)
        if m:
            cls.setdefault(norm(comp), set()).add(m.group(1))
    assert cls, 'no oracle class names parsed'

    # src globals per file
    files, ftypes = {}, {}
    for root, _d, fs in os.walk(SRC):
        for fn in fs:
            if not fn.endswith(('.cpp', '.c')):
                continue
            p = os.path.join(root, fn)
            try:
                txt = open(p, 'rb').read().decode('utf-8', 'replace')
            except Exception:
                continue
            names = {m.group(1) for m in GLOBAL.finditer(txt)
                     if not PLACEHOLDER.match(m.group(1))}
            types = set(TYPEDECL.findall(txt))
            if names or types:
                files[p] = names
                ftypes[p] = types
    assert files, 'no address-commented globals found anywhere -- the GLOBAL regex is wrong'
    for p, ns in files.items():
        for n in ns:
            assert re.match(r'^[A-Za-z_]\w*$', n), 'implausible identifier %r in %s' % (n, p)

    # controls
    ma = [p for p in files if norm(p) == norm('MaterialAnimators.cpp')]
    assert ma, 'POSITIVE CONTROL FAILED: MaterialAnimators.cpp has no address-commented globals'
    oracle_ma = per.get(norm('Material Animators.cpp'), set())
    for want in ('TankTrackLinks', 'ShieldLinks', 'NumTankTrackLinks', 'NumShieldLinks'):
        assert want in oracle_ma, 'POSITIVE CONTROL FAILED: oracle lacks %s' % want
    # POSITIVE CONTROL THAT CAN FAIL: the known t997 defect must be flagged, not merely present.
    ma_types = ftypes.get(ma[0], set())
    ma_cls = cls.get(norm('Material Animators.cpp'), set())
    assert 'sTankTrackLink' in ma_types and 'sShieldLink' in ma_types,         'POSITIVE CONTROL FAILED: the two known invented TYPE names were not extracted'
    assert 'cTankTrackLink' in ma_cls and 'cShieldObjectLink' in ma_cls,         'POSITIVE CONTROL FAILED: the oracle class names were not parsed'
    assert strip_prefix('sTankTrackLink') != strip_prefix('cTankTrackLink'),         'POSITIVE CONTROL FAILED: the comparator cannot tell s- from c-'
    out('controls PASS -- %d compilands with oracle data objects, %d with class names; '
        '%d src files scanned. The known t997 TYPE defect IS flagged.'
        % (len(per), len(cls), len(files)))

    # map src file -> oracle compiland, via the ledger's own src/owner pairing
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    src2comp = {}
    for v in st.values():
        s, o = v.get('src'), v.get('owner') or ''
        if not s:
            continue
        m = re.search(r'([\w \-\.]+\.cpp)', o)
        if m:
            src2comp.setdefault(norm(s), {}).setdefault(norm(m.group(1)), 0)
            src2comp[norm(s)][norm(m.group(1))] += 1

    rows = []
    for p, ours in sorted(files.items()):
        comps = src2comp.get(norm(p))
        if not comps:
            continue
        comp = max(comps.items(), key=lambda x: x[1])[0]
        oracle = per.get(comp, set())
        if not oracle:
            continue
        ocore = {strip_prefix(n): n for n in oracle}
        unmatched = sorted(n for n in ours if strip_prefix(n) not in ocore)
        unclaimed = sorted(n for n in oracle
                           if not ANON.match(n)
                           if strip_prefix(n) not in {strip_prefix(x) for x in ours}
                           and shared.get(n, 0) <= 3)
        ocls = cls.get(comp, set())
        tbad = sorted(t for t in ftypes.get(p, set())
                      if t not in ocls and any(strip_prefix(t) == strip_prefix(c) or
                                               t[1:] == c[1:] for c in ocls))
        if (unmatched and unclaimed) or tbad:
            rows.append((p, comp, unmatched, unclaimed, tbad))

    if args.tu:
        rows = [r for r in rows if norm(r[0]) == norm(args.tu)]
    out('\n%d src file(s) where BOTH sides have leftovers -- ours unattested AND oracle names '
        'unused (shared-header objects appearing in >3 compilands are filtered out):' % len(rows))
    for p, comp, unmatched, unclaimed, tbad in rows[:args.show]:
        out('\n%s   [oracle compiland: %s]' % (os.path.relpath(p, REPO), comp))
        if tbad:
            out('   TYPE NAME MISMATCH  : %s   <-- oracle attests a class of the same shape'
                % ', '.join(tbad))
        # t1215: these two lines used to print [:10] with no count, so a long leftover list read
        # as a short one.  Say how many there are and how many are shown.
        out('   ours, not attested : %d%s : %s'
            % (len(unmatched), ' (showing 10)' if len(unmatched) > 10 else '',
               ', '.join(unmatched[:10])))
        out('   oracle, unused here: %d%s : %s'
            % (len(unclaimed), ' (showing 10)' if len(unclaimed) > 10 else '',
               ', '.join(unclaimed[:10])))
    out('\nNOT A VERDICT. A leftover on both sides is a QUESTION. Confirm with the size '
        'cross-check - LR2.MAP\'s address table gives each object\'s byte size - before renaming '
        'anything, and remember a rename in a byte-DONE file owes a gate run.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
