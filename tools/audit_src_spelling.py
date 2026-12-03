# -*- coding: utf-8 -*-
u"""A JOIN KEY SPELLED A WAY THAT NAMES NOTHING.  (t1230)

WHY THIS EXISTS
---------------
t1229 named the next target as "the inverse sweep": t1227 asked *does one `src` span two `.obj`s?*
and found five; the opposite question is *does one `.obj` hold rows from two different `src`
files?*  Bounding `.obj`s by the CRT dynamic-initializer table (a TU's initializers come FIRST in
its `.text` contribution, t1209/t1210, so a group of table thunks starts a TU) and counting
distinct `src` per interval gave **69 of 283 non-empty intervals**.

**THAT 69 IS NOT A DEFECT COUNT.**  Its NEGATIVE control failed on the first run: the Car Builder
interval came back two-src on `BrickBuilder.cpp x2` -- the benign COMDAT stray
`compiland-attribution-strays` closed 6/6 at t1209.  Measuring the 94 minority `(src, interval)`
pairs shows the population is FOUR classes, and **no count threshold separates them** (a cut that
drops the n=2 stray also has to keep an n=3 defect and an n=7 deliberate split):

  SAME-BASENAME   two paths with the same basename.  A DEFECT **when one of them is not on disk**
                  -- then it is the other, misspelled (t1230: hud.cpp, TerrainOcclusion.cpp).
                  When BOTH exist it is two real files and the pair must be READ, not folded
                  (t1230: src/models/Models.cpp vs src/render/Models.cpp).
  PREFIX-SPLIT    one basename is a PREFIX of the other -- `FoyerCtor.cpp` beside `Foyer.cpp`,
                  `ExplosionEffects.cpp` beside `Explosion.cpp`.  OUR OWN filing convention: one
                  `.obj` deliberately kept as two files.  NOT a defect.  (5: Foyer, Explosion,
                  NPCText, RaceControl, WeaponsManager)
  SMALL STRAY     n <= 2 rows of a src whose home cluster is elsewhere.  BENIGN COMDAT -- with
                  /Gy every function is its own section and the linker may place one between two
                  sections of another `.obj`.  75 of the 94 pairs.
  CANDIDATE       everything else.  Needs READING -- t1229's four DInput.cpp bodies inside
                  Rendering.cpp's interval are here, and they are a real misfiling.

⭐⭐ t1231: **THE ORACLE ANSWERS THE COMDAT QUESTION DIRECTLY, AND THE COUNT NEVER DID.**
LR2.MAP's symbol-kind column tags a header-defined function `(func,multidef)` and an out-of-line
one `(func,global)`.  A multidef IS a COMDAT on the MSVC side, so the linker may place the copy a
TU emitted anywhere -- which is exactly the SMALL STRAY story, told by the oracle instead of by a
size threshold.  The top CANDIDATE pair was **ten** `cMobilePhysics` bodies inside `hud.cpp`'s
interval, far past any n<=2 rule, and **all ten are `(func,multidef)`**: benign COMDAT, not a
misfiling.  `--intervals` now prints the kind verdict per CANDIDATE.
⚠ It settles only what the oracle names: 49 of the 78 CANDIDATE minority bodies are PC-only and
have no oracle symbol at all, so for those the kind column is silent -- including t1229's DInput
four, which were decided by the TU MARKER.

So this tool DECIDES the two classes that are decidable and RANKS the rest; it does not pretend
the raw interval count is a finding.

AND THE SPELLING AXIS IS THE ONE THAT HID
-----------------------------------------
The SAME-BASENAME class exists because two axes of the ledger carry a spelling nothing checks:

  `src`    t1228 corrected twelve rows citing `src/carai/CarAI.cpp`, a directory that does not
           exist, and banked the rule: *a missing `src` is a PLAN unless the DIRECTORY is missing
           AND a same-named file holding the interleaved siblings exists.*  The rule is right.
           **The measurement under it was wrong**, because `os.path.exists` on Windows is
           CASE-INSENSITIVE: it answered True for `src/hud/hud.cpp` when only `src/hud/Hud.cpp`
           is there, and t1228's note that the four remaining nonexistent paths "have existing
           DIRECTORIES and no same-named file elsewhere" is false for three of them.
           **A case-insensitive filesystem answers YES to a file that is not there.**  The only
           honest test is `os.listdir` on the parent and an EXACT string compare.

  `owner`  `audit_owner_field.py` already classifies every owner against the 465 compilands
           LR2.MAP names, and it does NOT case-fold -- so a case-variant lands in PC-SIDE, the
           bucket that legitimately holds 177 rows of real PC-only source names.  Seven rows sat
           there.  **The oracle compiland set has NO case collisions at all** (asserted below),
           so a value that case-folds onto a compiland and is not one IS that compiland,
           misspelled -- and each of the seven was confirmed against LR2.MAP's own `found in`
           field before it was rewritten, not by case-folding.

  python tools/audit_src_spelling.py              # the spelling census
  python tools/audit_src_spelling.py --intervals  # the inverse sweep, four-class decomposition
  python tools/audit_src_spelling.py --control
"""
import argparse
import bisect
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
if HERE not in sys.path:
    sys.path.insert(0, HERE)

SMALL = 2          # rows: a minority this size inside another src's interval is benign COMDAT
GAP = 0x40         # bytes: thunks further apart than this start a new CRT-table group


def out(s=''):
    print(s)


def ledger():
    d = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))
    return d['functions']


# ---------------------------------------------------------------- the spelling classifiers
# Pure functions, so --control can feed them SYNTHETIC input.  A control that reads the live
# ledger stops firing the moment the defect it names is banked, and then it proves nothing.

def disk_verdict(path, listdir):
    """CASE-SENSITIVE existence.  `listdir(dir)` -> list of entries, or None if the dir is absent.

    os.path.exists() cannot answer this on Windows.  Verdicts:
      'exact'          the file is there, spelled this way
      'CASE MISMATCH'  a file differs from this one ONLY BY CASE -- one file, two spellings
      'NO SUCH FILE'   the directory is there, the file is not (a PLAN, for an IDENTIFIED row)
      'NO SUCH DIR'    neither is there (also a plan -- the directory gets made with the file)
    """
    d, b = os.path.split(path)
    ents = listdir(d)
    if ents is None:
        return 'NO SUCH DIR', None
    if b in ents:
        return 'exact', b
    hit = [e for e in ents if e.lower() == b.lower()]
    return ('CASE MISMATCH', hit[0]) if hit else ('NO SUCH FILE', None)


def owner_verdict(value, oracle):
    """'ORACLE' / ('CASE-VARIANT', the real spelling) / 'OTHER'.

    OTHER is not a defect -- PC-side names and prose notes live there legitimately
    (audit_owner_field.py separates those).  CASE-VARIANT is, because the oracle set has no
    case collisions, so the fold is unambiguous.
    """
    if value in oracle:
        return 'ORACLE', value
    fold = {c.lower(): c for c in oracle}
    hit = fold.get(value.lower())
    return ('CASE-VARIANT', hit) if hit else ('OTHER', None)


ORACLE_MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
# t1294: the symbol was `\S+`, which cannot match a symbol CONTAINING A SPACE.  This
# oracle's TU-local symbols embed the source filename verbatim (`__sinit_Car Builder.cpp`)
# and 357 of its 465 compiland names contain spaces, so `\S+` silently dropped 200
# addressed rows.  MEASURED before widening: all 200 are `__sinit_` infrastructure
# (100 `func,local` + 100 `object,local`) and ZERO are mangled class symbols, so no
# ownership verdict ever rested on them -- the fix is hygiene, not a correction.
# Anchor on the kind parens and let the symbol be non-greedy up to them.
try:                                    # the ONE MAP parser -- see tools/map_oracle.py
    import map_oracle as _MO
except ImportError:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import map_oracle as _MO


def _sym_key(sym):
    """(cls, meth) for an SN-mangled oracle symbol, else None.  Delegates to tools/map_oracle.py
    so rule (b) -- SN length-prefix, never greedy capture -- has exactly one implementation in
    this repo.  _MANGLED below is kept only to document what a greedy capture does.
    """
    return _MO.sym_key(sym)


_MAPLINE = re.compile(r'^\s*\d+\]\s+(.+?)\s+\((\w+),(\w+)\)\s+found in (.+?)\s*$')
# KEPT FOR CONTRAST ONLY -- nothing calls this any more.  Its trailing class group is GREEDY, so
# on SetAxis__12cControlDataFif (LR2.MAP:1570) it yields class "cControlDataFif", which is not a
# class and scores zero.  Use _sym_key()/map_oracle.decode_mangled(), which honour the length
# prefix.  Left in place so a reader can see the exact shape of the bug behind the retracted
# 107-row claim (docs/evidence/_audit/compiland-oracle-mismatch-nos1-2026-10-17.md Sec 0).
_MANGLED_GREEDY = re.compile(r'^(__ct|__dt|__vt|[A-Za-z_][A-Za-z0-9_]*)__(\d+)([A-Za-z_][A-Za-z0-9_]*)')
_LEDGERNAME = re.compile(r'^(?:([cs][A-Za-z0-9_]+)::)?([~A-Za-z_][A-Za-z0-9_]*)')


def oracle_kinds(path=None):
    """LR2.MAP's symbol-kind column, keyed the way a ledger `ps2_name` can be looked up.

    Returns (by_class_method, by_plain_name), each value a set of kinds -- 'multidef' for a
    header-defined function (a COMDAT on the MSVC side), 'global' for an out-of-line one.
    """
    raw = open(path or ORACLE_MAP, 'rb').read().decode('latin-1')
    bycm = collections.defaultdict(set)
    byplain = collections.defaultdict(set)
    for line in raw.split('\n'):
        m = _MAPLINE.match(line)
        if not m or m.group(2) != 'func':
            continue
        sym, kind = m.group(1), m.group(3)
        mm = _k = _sym_key(sym)
        if _k:
            bycm[_k].add(kind)
        else:
            byplain[sym.split('__')[0]].add(kind)
    return bycm, byplain


# LR2.MAP's ADDRESS-LESS rows: an optional `.mwcats_` prefix, a mangled name, then `(Compiland )`.
# These name functions the PS2 INLINED -- no `.text`, so no `found in` line -- and they are still the
# oracle saying which compiland owns the symbol.
_ALESS = re.compile(r'^\s+(?:\.mwcats_)?([A-Za-z_][A-Za-z0-9_]*__[^\s()]*)\s+\(([^()]+?)\s*\)\s*$')


def oracle_found_in(path=None, addressed_only=True):
    """LR2.MAP's OWNERSHIP column -- the addressed `N] sym (func,kind) found in X` lines only.

    ⛔⛔⛔ DO NOT MERGE THE ADDRESS-LESS SECTION INTO THIS (t1260, tried and reverted in
    one tick).  That section lists an INLINED function ONCE PER COMPILAND THAT INLINED IT -- it is a
    USE list, not an ownership list.  Merged in, `cMobilePhysics::StoreOldPQ` "attests" 29
    compilands and `cClassRegistration::ConvertInitDataToName` attests 53, so any check asking *is
    my file among the attested?* starts answering YES for everything: `--by-name`'s differing rows
    fell 27 -> 11 and its multidef bucket 21 -> 3. **EVERY COUNTER IMPROVED, WHICH IS HOW THE
    MISTAKE WAS CAUGHT.**  Use `oracle_inlined_in()` for that section, and read its docstring for
    what it can and cannot answer.

    The kind column says WHAT a symbol is; this says WHICH COMPILAND OWNS it.  They answer
    different questions and a tool that needs the second must not infer it from the first.
    """
    raw = open(path or ORACLE_MAP, 'rb').read().decode('latin-1')
    bycm = collections.defaultdict(set)
    byplain = collections.defaultdict(set)
    for line in raw.split('\n'):
        m = _MAPLINE.match(line)
        if m and m.group(2) == 'func':
            sym, comp = m.group(1), m.group(4).strip()
            mm = _k = _sym_key(sym)
            if _k:
                bycm[_k].add(comp)
            else:
                byplain[sym.split('__')[0]].add(comp)
            continue
        if addressed_only:
            continue
        m = _ALESS.match(line)          # reachable only via addressed_only=False, which no caller
        if not m:                       # should use for OWNERSHIP -- see the docstring
            continue
        sym, comp = m.group(1), m.group(2).strip()
        mm = _k = _sym_key(sym)
        if _k:
            bycm[_k].add(comp)
        else:
            byplain[sym.split('__')[0]].add(comp)
    return bycm, byplain


def oracle_inlined_in(path=None):
    """the ADDRESS-LESS section: {(class, method): {compilands that INLINED it}}.

    ⛔ THIS IS A USE LIST.  A function the PS2 inlined has no `.text` and no `found in` line; it
    is listed once per TU that inlined a copy, so the set is the INLINE SITES, not the owner.  29
    compilands inlined cMobilePhysics::StoreOldPQ; naming any one of them its owner would be a
    fabrication.

    ✅ WHAT IT CAN ANSWER: (1) DOES THIS NAME EXIST IN THE ORACLE AT ALL -- the question t1259 got
    wrong when it called `cRenderCache::Initialise` "our name wearing an oracle-looking shape"; and
    (2) OWNERSHIP, but ONLY when the set is a SINGLETON, i.e. exactly one compiland ever inlined it
    -- use `inlined_owner()` for that, which refuses to answer otherwise.
    """
    raw = open(path or ORACLE_MAP, 'rb').read().decode('latin-1')
    out = collections.defaultdict(set)
    for line in raw.split('\n'):
        m = _ALESS.match(line)
        if not m:
            continue
        mm = _k = _sym_key(m.group(1))
        if _k:
            out[_k].add(m.group(2).strip())
    return out


def class_homes(maps):
    """{class: {compilands the ADDRESSED table puts any of its methods in}}.  Pure over `maps`."""
    bycm, _byplain = maps
    out = collections.defaultdict(set)
    for (cls, _meth), comps in bycm.items():
        out[cls] |= set(comps)
    return out


def inlined_owner_corroborated(ps2_name, inlined, homes):
    """(compiland, why) -- a singleton inliner ACCEPTED only when the CLASS agrees.

    ⛔⛔ A SINGLETON INLINER IS NOT AUTOMATICALLY AN OWNER (t1261).  `inlined_owner()` returns
    the one TU that inlined the symbol.  That IS ownership when the function is FILE-LOCAL to that
    TU -- and it is NOT when the function is a header inline that happens to have exactly one user.
    The two are indistinguishable in the map.

    ⭐⭐⭐ THE MAP CAN STILL DECIDE IT: ask where the ADDRESSED table puts the CLASS'S OTHER
    methods.  Agreement corroborates; disagreement means the singleton is a USE SITE.  Measured over
    the 106 attributable rows: 98 corroborated, **5 USE SITES** (cMaterial::Allocate and three
    siblings are inlined in Textures.cpp while cMaterial lives in Renderer.cpp; scTriangle::
    ResetIndices is inlined in scFile Read.cpp while scTriangle lives in scTriangle.cpp), and 3 with
    no other addressed method, which cannot be corroborated either way.

    Returns (None, reason) whenever it will not answer.  Pure.
    """
    own = inlined_owner(ps2_name, inlined)
    if not own:
        return None, 'no singleton inliner'
    m = _LEDGERNAME.match((ps2_name or '').strip())
    home = homes.get(m.group(1)) if m else None
    if not home:
        return None, 'class has no addressed method -- nothing to corroborate with'
    if own in home:
        return own, 'the class is addressed in the same compiland'
    return None, ('USE SITE: inlined in %s but the class is addressed in %s'
                  % (own, ', '.join(sorted(home)[:3])))


def inlined_owner(ps2_name, inlined):
    """the ONE compiland that inlined this symbol, or None when 0 or >1 did.

    Pure.  Refusing on a non-singleton is the whole point: a use list becomes an ownership claim
    only when there is exactly one user.  ⚠ NOT ENOUGH ON ITS OWN -- see
    inlined_owner_corroborated(), which rejects the 5 rows where the singleton is a USE SITE.
    """
    m = _LEDGERNAME.match((ps2_name or '').strip())
    if not m:
        return None
    s = inlined.get((m.group(1), m.group(2)))
    return sorted(s)[0] if s and len(s) == 1 else None


def compiland_of(ps2_name, maps):
    """the compiland(s) LR2.MAP records for a demangled ledger name, or None if it has none."""
    bycm, byplain = maps
    m = _LEDGERNAME.match((ps2_name or '').strip())
    if not m:
        return None
    cls, meth = m.group(1), m.group(2)
    if cls is None:
        return byplain.get(meth) or None
    if meth.startswith('~'):
        meth = '__dt'
    elif meth == cls:
        meth = '__ct'
    return bycm.get((cls, meth)) or None


def kind_of(ps2_name, maps):
    """the kinds LR2.MAP records for a demangled ledger name, or None if it has no oracle symbol."""
    bycm, byplain = maps
    m = _LEDGERNAME.match((ps2_name or '').strip())
    if not m:
        return None
    cls, meth = m.group(1), m.group(2)
    if cls is None:
        return byplain.get(meth) or None
    if meth.startswith('~'):
        meth = '__dt'
    elif meth == cls:
        meth = '__ct'
    return bycm.get((cls, meth)) or None


def kind_verdict(kinds_per_body):
    """COMDAT / OUT-OF-LINE / UNLOOKUPABLE / MIXED, from the kind sets of a minority's bodies."""
    named = [k for k in kinds_per_body if k]
    if not named:
        return 'UNLOOKUPABLE'
    if len(named) < len(kinds_per_body):
        return 'MIXED'
    if all('multidef' in k for k in named):
        return 'COMDAT'
    if all('multidef' not in k for k in named):
        return 'OUT-OF-LINE'
    return 'MIXED'


def minority_class(maj_src, min_src, n):
    """Classify one minority (src, interval) pair.  See the four classes in the docstring."""
    mb = os.path.basename(maj_src)
    nb = os.path.basename(min_src)
    if mb.lower() == nb.lower():
        return 'SAME-BASENAME'
    a, b = os.path.splitext(mb)[0].lower(), os.path.splitext(nb)[0].lower()
    if b.startswith(a) or a.startswith(b):
        return 'PREFIX-SPLIT'
    if n <= SMALL:
        return 'SMALL STRAY'
    return 'CANDIDATE'


# ---------------------------------------------------------------- the census
def _listdir_factory():
    cache = {}

    def listdir(d):
        full = os.path.join(REPO, d) if d else REPO
        if full not in cache:
            cache[full] = sorted(os.listdir(full)) if os.path.isdir(full) else None
        return cache[full]
    return listdir


def census():
    fns = ledger()
    listdir = _listdir_factory()
    srcs = collections.Counter()
    rowsof = collections.defaultdict(list)
    owners = collections.Counter()
    ownrows = collections.defaultdict(list)
    for k, v in fns.items():
        if not k.startswith('0x'):
            continue
        s = (v.get('src') or '').strip()
        if s:
            srcs[s] += 1
            rowsof[s].append(k)
        o = (v.get('owner') or '').strip()
        if o:
            owners[o] += 1
            ownrows[o].append(k)

    out('rows %d ; distinct src paths %d ; distinct owner values %d'
        % (len(fns), len(srcs), len(owners)))

    out()
    out('SRC -- case-sensitive on-disk verdict (os.path.exists cannot answer this on Windows)')
    bad = []
    for s in sorted(srcs):
        verdict, real = disk_verdict(s, listdir)
        if verdict != 'exact':
            bad.append((s, srcs[s], verdict, real))
    for s, n, verdict, real in bad:
        out('   %-46s %3d rows  %-14s %s' % (s, n, verdict, real or ''))
    out('   -> %d of %d distinct src paths are not spelled as they are on disk' % (len(bad), len(srcs)))
    defects = [x for x in bad if x[2] == 'CASE MISMATCH']
    out('   -> of those, %d are CASE MISMATCH (the file IS there, under another spelling) = DEFECT'
        % len(defects))
    out('      the rest name a file that is genuinely absent = a PLAN for an unimplemented row')

    out()
    out('SRC -- basenames claimed by MORE THAN ONE distinct path')
    by = collections.defaultdict(list)
    for s in srcs:
        by[os.path.basename(s).lower()].append(s)
    coll = {k: v for k, v in by.items() if len(v) > 1}
    for k in sorted(coll):
        out('   %s' % k)
        for s in sorted(coll[k]):
            verdict, real = disk_verdict(s, listdir)
            out('      %-44s %3d rows  %s' % (s, srcs[s], verdict))
    out('   -> %d basename(s).  Two paths with the same basename are only legitimate when BOTH'
        % len(coll))
    out('      exist on disk -- otherwise one of them is the other, misspelled.')

    out()
    out('OWNER -- values that case-fold onto an oracle compiland but are not one')
    import audit_owner_field as A
    oracle = A.oracle_compilands()
    fold = collections.Counter(c.lower() for c in oracle)
    assert not [k for k, n in fold.items() if n > 1], \
        'the oracle compiland set has a case collision -- the fold is no longer unambiguous'
    out('   oracle compilands %d ; case collisions among them: 0 (asserted)' % len(oracle))
    hits = []
    for o in sorted(owners):
        verdict, real = owner_verdict(o, oracle)
        if verdict == 'CASE-VARIANT':
            hits.append((o, owners[o], real))
    for o, n, real in hits:
        out('   %-34s %3d rows  ->  %-34s  keys=%s'
            % (repr(o), n, repr(real), sorted(ownrows[o])))
    out('   -> %d owner value(s) naming nothing, %d rows' % (len(hits), sum(h[1] for h in hits)))
    return bad, coll, hits


# ---------------------------------------------------------------- the inverse sweep
def intervals():
    import init_body_extent as E
    img = E.Img()
    thunks = sorted(w for _b, w in E.table_bodies(img))
    bounds = [thunks[0]]
    for p, q in zip(thunks, thunks[1:]):
        if q - p > GAP:
            bounds.append(q)
    fns = ledger()
    rows = sorted((int(k.split('#')[0], 16), (v.get('src') or '').strip(),
                   (v.get('ps2_name') or v.get('name') or ''))
                  for k, v in fns.items() if k.startswith('0x'))
    rows = [r for r in rows if r[1]]
    buckets = collections.defaultdict(list)
    for a, s, nm in rows:
        buckets[bisect.bisect_right(bounds, a) - 1].append((a, s, nm))
    maps = oracle_kinds()

    out('CRT-table thunks %d -> %d boundary groups ; rows carrying a src %d'
        % (len(thunks), len(bounds), len(rows)))
    pairs = []
    for i, rs in sorted(buckets.items()):
        cnt = collections.Counter(s for _a, s, _n in rs)
        if len(cnt) < 2:
            continue
        lo = bounds[i]
        hi = bounds[i + 1] if i + 1 < len(bounds) else 0x0052f000
        maj = cnt.most_common(1)[0][0]
        for s, n in cnt.most_common()[1:]:
            kv = kind_verdict([kind_of(nm, maps) for _a, ts, nm in rs if ts == s])
            pairs.append((minority_class(maj, s, n), lo, hi, maj, cnt[maj], s, n, kv))
    multi = len({p[1] for p in pairs})
    out('intervals holding more than one src: %d of %d non-empty ; minority pairs: %d'
        % (multi, len(buckets), len(pairs)))
    out()
    tally = collections.Counter(p[0] for p in pairs)
    listdir = _listdir_factory()
    for cls in ('SAME-BASENAME', 'PREFIX-SPLIT', 'CANDIDATE', 'SMALL STRAY'):
        sel = [p for p in pairs if p[0] == cls]
        out('%-14s %3d pair(s)' % (cls, tally[cls]))
        for _c, lo, hi, maj, mn, s, n, kv in sorted(sel, key=lambda p: -p[6]):
            tail = ('   oracle kind: %s' % kv) if cls == 'CANDIDATE' else ''
            if cls == 'SAME-BASENAME':
                dm, dn = disk_verdict(maj, listdir)[0], disk_verdict(s, listdir)[0]
                tail = ('   [%s / %s] %s' % (dm, dn, 'DEFECT' if 'exact' in (dm, dn) and
                                             dm != dn else 'BOTH REAL -- READ IT'))
            out('    0x%08x..0x%08x  %-34s x%-3d  minority %-34s x%d%s'
                % (lo, hi, maj, mn, s, n, tail))
        out()
    out('A CANDIDATE whose minority is all `(func,multidef)` is COMDAT after all -- the oracle')
    out('says so directly, where the n<=2 rule could not.  UNLOOKUPABLE means PC-only: no oracle')
    out('symbol, so the kind column is silent and the TU MARKER has to decide (t1229).')
    out('SAME-BASENAME is a DEFECT when one side is not on disk; PREFIX-SPLIT is our own')
    out('filing convention; SMALL STRAY is benign COMDAT (closed 6/6 at t1209); only')
    out('CANDIDATE is work, and it is work to READ.')
    return pairs


# ---------------------------------------------------------------- controls
def control():
    ok = True

    def chk(label, cond, detail=''):
        global_ok.append(cond)
        out('  %-62s %s  %s' % (label, 'PASS' if cond else 'FAIL', detail))
    global_ok = []

    # -- disk_verdict, on SYNTHETIC dirs, so banking t1230's fixes cannot silence these
    fake = {'src/hud': ['Hud.cpp'], 'src/effects': ['CarSmoke.cpp'], 'src/x': []}

    def L(d):
        return fake.get(d)
    chk('POSITIVE: src/hud/hud.cpp beside Hud.cpp is CASE MISMATCH',
        disk_verdict('src/hud/hud.cpp', L) == ('CASE MISMATCH', 'Hud.cpp'))
    # --- t1260: the address-less section is a USE list; inlined_owner refuses on non-singletons ---
    INL = {('cRenderCache', 'Initialise'): set(['Renderer.cpp']),
           ('cMobilePhysics', 'StoreOldPQ'): set(['Camera.cpp', 'hud.cpp', 'Lego Car.cpp'])}
    chk('POSITIVE: a SINGLE inliner yields an owner (cRenderCache::Initialise)',
        inlined_owner('cRenderCache::Initialise(int,int,int,int)', INL) == 'Renderer.cpp')
    chk('NEGATIVE: THREE inliners yield NOTHING -- a use list is not an owner',
        inlined_owner('cMobilePhysics::StoreOldPQ()', INL) is None)
    chk('NEGATIVE: a name absent from the inline list yields nothing',
        inlined_owner('cNotAThing::Nope()', INL) is None)
    # --- t1261: the CLASS corroboration a singleton inliner needs ---
    HOMES = {'cRenderCache': set(['Renderer.cpp']), 'cMaterial': set(['Renderer.cpp'])}
    chk('POSITIVE: singleton + class addressed in the SAME compiland is accepted',
        inlined_owner_corroborated('cRenderCache::Initialise(int,int,int,int)', INL, HOMES)[0]
        == 'Renderer.cpp')
    chk('NEGATIVE: a USE SITE is REJECTED -- inlined in Textures, class in Renderer',
        inlined_owner_corroborated('cMaterial::Allocate(x)',
                                   {('cMaterial', 'Allocate'): set(['Textures.cpp'])},
                                   HOMES)[0] is None)
    chk('NEGATIVE: a class with NO addressed method cannot be corroborated',
        inlined_owner_corroborated('scTest::GetObj0() const',
                                   {('scTest', 'GetObj0'): set(['scPartitionerMobile.cpp'])},
                                   HOMES)[0] is None)
    chk('POSITIVE: class_homes collapses the addressed table per class',
        class_homes(({('cX', 'a'): set(['A.cpp']), ('cX', 'b'): set(['B.cpp'])}, {}))['cX']
        == set(['A.cpp', 'B.cpp']))
    chk('NEGATIVE: oracle_found_in stays ADDRESSED-ONLY by default (t1260 revert)',
        ('cRenderCache', 'Initialise') not in oracle_found_in()[0])
    chk('POSITIVE: and the real map DOES carry that name in its inline list',
        inlined_owner('cRenderCache::Initialise(int,int,int,int)', oracle_inlined_in())
        == 'Renderer.cpp')

    chk('NEGATIVE: src/effects/ExplosionEffects.cpp is NO SUCH FILE, not a case hit',
        disk_verdict('src/effects/ExplosionEffects.cpp', L)[0] == 'NO SUCH FILE')
    chk('NEGATIVE: a dir that is not there is NO SUCH DIR, not NO SUCH FILE',
        disk_verdict('src/nope/A.cpp', L)[0] == 'NO SUCH DIR')
    chk('NEGATIVE: an exact spelling is exact',
        disk_verdict('src/hud/Hud.cpp', L)[0] == 'exact')

    # -- owner_verdict, on a SYNTHETIC oracle set
    orc = set(['MagnaTrack.cpp', 'foyer.cpp', 'Dust Puffs.cpp'])
    chk('POSITIVE: owner magnatrack.cpp folds onto MagnaTrack.cpp',
        owner_verdict('magnatrack.cpp', orc) == ('CASE-VARIANT', 'MagnaTrack.cpp'))
    chk('POSITIVE: owner Foyer.cpp folds onto foyer.cpp (the fold runs BOTH ways)',
        owner_verdict('Foyer.cpp', orc) == ('CASE-VARIANT', 'foyer.cpp'))
    chk('NEGATIVE: a real PC-side name is OTHER, not a case variant',
        owner_verdict('DirectInput.cpp', orc)[0] == 'OTHER')
    chk('NEGATIVE: an exact oracle spelling is ORACLE',
        owner_verdict('foyer.cpp', orc)[0] == 'ORACLE')

    # -- kind_verdict, on SYNTHETIC kind sets
    chk('POSITIVE: an all-multidef minority is COMDAT (the cMobilePhysics ten)',
        kind_verdict([{'multidef'}] * 10) == 'COMDAT')
    chk('NEGATIVE: an all-global minority is OUT-OF-LINE, not COMDAT',
        kind_verdict([{'global'}, {'global'}]) == 'OUT-OF-LINE')
    chk('NEGATIVE: PC-only bodies with no oracle symbol are UNLOOKUPABLE',
        kind_verdict([None, None, None, None]) == 'UNLOOKUPABLE')
    chk('NEGATIVE: one unlookupable body makes it MIXED, not COMDAT',
        kind_verdict([{'multidef'}, None]) == 'MIXED')
    fmaps = oracle_found_in()
    chk('LIVE: compiland_of -- cLight::SwitchLight is found in PS2 Lighting.cpp',
        (compiland_of('cLight::SwitchLight(unsigned int)', fmaps) or set())
        == set(['PS2 Lighting.cpp']))
    chk('LIVE: compiland_of -- cModelAndSpotLight::ShutDownObject is found in Lighting.cpp',
        (compiland_of('cModelAndSpotLight::ShutDownObject()', fmaps) or set())
        == set(['Lighting.cpp']))
    chk('NEGATIVE: compiland_of is None for a PC-only name',
        compiland_of('(MaskToCount -- PC-only DirectInput helper)', fmaps) is None)
    chk('LIVE: kind_of reads the map -- cMobilePhysics::StoreOldPQ is multidef',
        (kind_of('cMobilePhysics::StoreOldPQ()', oracle_kinds()) or set()) == set(['multidef']))

    # -- the LIVE oracle set must stay collision-free, or the fold above is unsound
    import audit_owner_field as A
    orl = A.oracle_compilands()
    f = collections.Counter(c.lower() for c in orl)
    chk('LIVE: the %d oracle compilands have no case collision' % len(orl),
        not [k for k, n in f.items() if n > 1])

    # -- minority_class, the four-class decomposition, on SYNTHETIC pairs
    chk('POSITIVE: DInput.cpp x4 inside Rendering.cpp is a CANDIDATE (t1229 read it: real)',
        minority_class('src/render/Rendering.cpp', 'src/dinput/DInput.cpp', 4) == 'CANDIDATE')
    chk('NEGATIVE: BrickBuilder.cpp x2 inside CarBuilderManager.cpp is a SMALL STRAY',
        minority_class('src/carbuilder/CarBuilderManager.cpp',
                       'src/builder/BrickBuilder.cpp', 2) == 'SMALL STRAY')
    chk('POSITIVE: hud.cpp inside Hud.cpp is SAME-BASENAME (a defect, not a stray)',
        minority_class('src/hud/Hud.cpp', 'src/hud/hud.cpp', 3) == 'SAME-BASENAME')
    chk('NEGATIVE: FoyerCtor.cpp inside Foyer.cpp is PREFIX-SPLIT, our own convention',
        minority_class('src/foyer/Foyer.cpp', 'src/foyer/FoyerCtor.cpp', 7) == 'PREFIX-SPLIT')
    chk('NEGATIVE: ExplosionEffects.cpp inside Explosion.cpp is PREFIX-SPLIT too',
        minority_class('src/explosion/Explosion.cpp',
                       'src/effects/ExplosionEffects.cpp', 7) == 'PREFIX-SPLIT')
    chk('NEGATIVE: a SAME-BASENAME pair is a defect at n=1 too (count is not the test)',
        minority_class('src/terrain/TerrainOcclusion.cpp',
                       'src/terrainocclusion/TerrainOcclusion.cpp', 1) == 'SAME-BASENAME')

    ok = all(global_ok)
    out()
    out('CONTROLS: %d/%d PASS' % (sum(1 for b in global_ok if b), len(global_ok)))
    return ok


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--intervals', action='store_true', help='the inverse sweep')
    ap.add_argument('--control', action='store_true')
    a = ap.parse_args()
    if a.control:
        sys.exit(0 if control() else 1)
    if a.intervals:
        intervals()
        return
    census()


if __name__ == '__main__':
    main()
