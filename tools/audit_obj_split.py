# -*- coding: utf-8 -*-
"""DOES ONE ORACLE COMPILAND OCCUPY TWO SEPARATE PC `.text` RANGES?  (t1227)

WHY THIS EXISTS
---------------
t1226 found `Network.cpp`'s 34 bodies in TWO clusters 0x42000 apart -- 27 in ordinary game code and
7 inside the PC-only DirectSound/DirectShow/DirectPlay band.  A compiland's `.text` contribution is
contiguous, so two distant clusters are TWO `.obj` FILES for one oracle compiland.  That matters
because of CLAUDE.md's hard rule -- **one OG `.obj` = one `src/` file** -- so a reconstruction that
follows the ORACLE's file boundaries will not byte-match a compiland the PC build split.  The
question this tool answers is whether Network.cpp was a one-off.  IT WAS NOT.

METHOD
------
Sort every rowed address.  For a compiland C, a CLUSTER BREAK is a consecutive pair of C-rows with
at least one row of a DIFFERENT compiland strictly between them.  Two classes come out, and they
must not be confused:

  (a) SMALL STRAY -- a cluster of one or two rows far from the main body.  This is the BENIGN
      COMDAT/fold class closed at 6/6 by compiland-attribution-strays: `cBrickManager::GetObjectSize`
      sitting inside Car Builder.cpp's range is Brick Builder.cpp's row, and nothing is wrong.
      ⛔ DO NOT "FIX" THESE.

  (b) MULTI-OBJ -- two or more clusters of >= 5 rows separated by more than 0x2000.  That is a
      compiland the PC build emitted from more than one `.obj`, and it is a real constraint on
      `src/`.

⛔⛔ AND THE `src` HALF HAS A CLASS THIS TOOL MISSED FOR FOUR TICKS (t1231)
------------------------------------------------------------------------
t1227 reported "5 src files span two .obj clusters" and called the whole set an ORDERING DEBT --
one class the linker split, so function order in the file cannot match the OG.  It never asked
whether the two clusters are the SAME CLASS.  Two of the five are not:

  src/bonusgame/BonusgameAI.cpp   Menu.cpp x6          | Bonusgame AI.cpp x6
  src/car/LegoCarBricks.cpp         Lego Car Bricks.cpp x24 | Lego Mech Racer.cpp x6

⭐⭐ **MIXED-CLASS IS A DIFFERENT AND WORSE DEFECT THAN AN ORDERING DEBT.** An ordering debt is
one class in the wrong SHAPE; a MIXED-CLASS file holds two UNRELATED classes and one of the two
filings is simply WRONG.  The test is disjointness of the clusters' oracle compilands (`is_mixed`,
pure, controlled on synthetic input), not distance and not size.

⛔ A GREEN GOLDEN CANNOT SEE IT.  `src/bonusgame/BonusgameAI.cpp` defines five bodies as
`cBonusAIObject::*` that the vtable at 0x005302fc and an eight-long order-preserving run against
LR2.MAP's Menu.cpp both say are `cMenuManager::*` -- and four of them are byte-DONE.  t539 again:
a golden validates the COMPOSITION of your names, not any one of them.

⛔⛔ AND BOTH HALVES ANSWERED WITH DISTANCE WHERE THE ORACLE ANSWERS PER SYMBOL (t1234)
-------------------------------------------------------------------------------------
SMALL STRAY was a SIZE rule: one or two rows far from the main body.  t1231 measured ten
`cMobilePhysics` bodies inside `hud.cpp`'s interval -- far past that rule -- and **all ten are
`(func,multidef)` in LR2.MAP**, the tag for a header-defined function, which is exactly a COMDAT on
the MSVC side.  The linker may place a COMDAT copy in any `.obj`, so such a cluster is NOT an `.obj`
contribution at all, whatever its size.

⭐⭐ **A CLUSTER THAT IS ENTIRELY `(func,multidef)` IS COMDAT PLACEMENT, NOT A SPLIT.** It is
dropped before MULTI-OBJ / ordering-debt is decided, and reported on its own line.  Exactly one
cluster in the tree qualifies today: `Camera.cpp` / `src/camera/Camera.cpp` at
0x0042f190..0x0042f350 x10, which is why Camera.cpp had been listed as split.

⚠ THE COLUMN IS SILENT FOR PC-ONLY BODIES.  `DirectInput.cpp`, the PC/DX8 Rendering twin and
`tu_004e2850.cpp` come back UNLOOKUPABLE end to end -- no oracle symbol exists, so nothing is
dropped for them and they stay decided by distance.  `Network.cpp`, the t1227 positive control, is
`(func,global)` on both sides: a genuine two-`.obj` compiland, now said so per symbol.

⛔⛔ AND A MULTI-OBJ VERDICT CAN BE FALSE BECAUSE THE `owner` FIELD COLLAPSED TWO
COMPILANDS (t1235)
---------------------------------------------------------------------------------------
`Lighting.cpp` was reported MULTI-OBJ on three clusters. It is not one compiland in two `.obj`s --
it is **TWO COMPILANDS WEARING ONE `owner` STRING**:

    0x004becd0..0x004bf840 x12   LR2.MAP says: PS2 Lighting.cpp   (cLight x3, cAmbientLight,
                                 cPointLight, cDirectionalLight, cSpotLight::SetLightInfo)
    0x004ff980..0x005001a0 x17   LR2.MAP says: Lighting.cpp       (the cRegister* light family
                                 and cModelAndSpotLight)

**`PS2 Lighting.cpp` and `Lighting.cpp` are both in the 465-compiland set** (25 and 37 `found in`
occurrences), and both blocks open with their own shared-header 2*PI constant -- 0x004becd0 and
0x004ff980, each a CRT-table body -- so they are two TU heads, 0x41000 apart.

⭐⭐ **OWNER COLLAPSE: resolve each CLUSTER's own bodies through LR2.MAP's `found in` column;
when two clusters attest to DISJOINT compilands, the split is in the ledger's naming, not in the
linker's output.** The MULTI-OBJ verdict on such a row is FALSE until the owners are separated.

⚠ The fact had been in the tree since t966 -- `compiland_set.py` carries the comment *"PS2
Lighting.cpp carries SEVEN rowed PC bodies (cLight::CreateLight/DeleteLight/SwitchLight and the
four *Light::SetLightInfo)"* -- but in a COMMENT, never in the field every tool joins on.

⚠ Both disjointness tests ask whether SOME TWO clusters are disjoint, not whether EVERY pair is
(t1235): with three clusters, two of which agree, `all()` answered False and hid exactly this case.

⛔⛔ AND THE src HALF IS DRIVEN BY DISTANCE, SO IT CANNOT SEE AN ADJACENT MIX (t1237)
------------------------------------------------------------------------------------
"SRC FILES spanning more than one .obj cluster" needs two clusters more than 0x2000 apart.  The
`owner` field answers the same question with no distance at all: **which oracle compilands do this
file's rows claim?**  One compiland can be two `.obj`s (two files is legitimate), but one file
claiming two compilands is not -- and the bodies need not be far apart for that to be true.

Measured at t1237: **26 of 239 src files claim more than one oracle compiland.**  That is a
POPULATION, not a finding, and it splits by the oracle kind column exactly as every other sweep in
this family does:

    COMDAT 2   OUT-OF-LINE 15   UNLOOKUPABLE 9   MIXED 4     (minority (file, compiland) pairs)

Only OUT-OF-LINE is actionable: a `(func,multidef)` minority is a header inline whose copy the
linker placed here and belongs to no file in particular.

⚠ **AND THE MAJORITY IS NOT EVIDENCE IN A SMALL FILE.**  `src/shadows/Shadows.cpp` holds 2
`Renderer.cpp` rows and 1 `Shadows.cpp` row, so the "minority" is the one the FILENAME agrees with;
`src/render/Models.cpp` holds one row of each.  A pair whose majority is under 3 rows, or whose
margin is 1, is reported UNDECIDED-MAJORITY and left to a read.

⛔⛔ AND A PER-PAIR VERDICT HIDES PER-ROW DEFECTS (t1247)
-------------------------------------------------------
`--by-owner` reported ACTIONABLE 0 at t1246.  `--by-name` finds **12 actionable `(func,global)`
rows** in the same ledger, every one confirmed by hand against LR2.MAP's `found in` column.  The
twelve miss for THREE distinct reasons, and the tally was MEASURED against by_owner's own key, not
guessed from which pairs were absent (the first attempt guessed, and was wrong for six of them):

    x7  MAJORITY RULE INVERTED -- the FOREIGN compiland is the file's majority
    x3  THE `owner` FIELD IS WRONG, so the row is invisible to an OWNER-KEYED sweep
    x2  MIXED bucket set aside WHOLE

  * ⛔⛔ **`by_owner` KEYS ON `v['owner']` -- THE FIELD WE WROTE -- NOT ON THE ORACLE** (line ~374,
    `compiland(v['owner'])`).  So it cannot see a row whose `owner` is itself the error, which is
    what 0x004aa530 cObject::DeleteRenderObject, 0x004fab00 cCollisionShell::Write and 0x004e7ae0
    cObjectList::DoNetworkStoreRecall are.  Tree-wide, **263 of 2850 rows with a `src` (9.2%) carry
    an `owner` that key cannot resolve to an oracle compiland**: 57 empty, 47 unparsed, 159 naming
    something outside the 465-compiland set (mostly legitimate PC-only names such as
    DirectInput.cpp, so that 159 is a BLIND SPOT, not 159 defects).  One of the 47 is a
    `(X.cpp view)` form -- ONE row, measured, so it is not a class.
  * THE MAJORITY IS NOT THE FILE'S OWN IDENTITY.  src/lighting/Lighting.cpp's owner tally was
    (it was renamed to PS2Lighting.cpp at t1258, which is what that tally was telling us)
    `PS2 Lighting.cpp x8` and nothing else, so the file claims ONE compiland and `len(cnt) < 2`
    skips it entirely; src/random/Random.cpp is Control Generic.cpp x3 vs Random.cpp x1, so the
    majority rule calls Control Generic.cpp native and Random.cpp foreign -- backwards.
  * A pair whose rows DISAGREE on kind is bucketed MIXED and set aside WHOLE, so a `(func,global)`
    row can sit inside a MIXED pair and never reach the ACTIONABLE list -- 0x004e6610
    cLayerManager::GetLayerMask and 0x004bd710 cRenderCache::Clear were exactly that.

⭐⭐ `--by-name` ASKS THE FILE'S NAME INSTEAD: resolve the oracle compiland the FILE is named
for, then flag any row whose ATTESTED compiland differs.  No majority, no pair bucketing, and it
never reads `owner` -- one verdict per ROW, keyed on LR2.MAP at both ends.

⚠ It is silent for the 48 src files whose basename matches no oracle compiland (PC-only names,
our own splits like BrickModifier.cpp, and ambiguous ones) -- those keep needing `--by-owner`.
⚠ THE TWO SWEEPS ARE COMPLEMENTARY, NOT REDUNDANT: `--by-name` cannot judge a file whose name
resolves to nothing, `--by-owner` cannot judge a row whose `owner` is wrong.  Run BOTH.

⛔⛔ AND `--by-name`'S BLIND SPOT IS A POPULATION, NOT A REMAINDER (t1250)
---------------------------------------------------------------------------
The 48 files whose basename resolves to no oracle compiland were reported as a count and left there
for three ticks.  `--unnamed` asks what is actually in them: for each, the compilands ITS ROWS
attest.  **34 of the 48 attest exactly one**, which means the FILE is misnamed while its rows are
right -- a RENAME, with no body moving between TUs, which is a cheaper shape than every move
t1237-t1249 made.  Three buckets, because one number over this population would be a lie:

  A RENAME CANDIDATE  18 -- target compiland unclaimed by any other src file, and the named rows
                            are a thick majority.
  B TOO THIN TO JUDGE  4 -- fewer than 3 oracle-named rows, or named rows a MINORITY of the file.
  C TARGET CLAIMED    12 -- another src file already resolves to that compiland, so this is a MERGE
                            or a deliberate split, NOT a rename.

⛔⛔⛔ BUCKET B EXISTS BECAUSE UNANIMITY OVER A THIN SLICE IS NOT UNANIMITY.
`src/render/Rendering.cpp` has 58 rows of which 57 are oracle-silent; it "agrees with itself" on the
single remaining one.  The first version of this sweep printed it in the rename queue next to files
with 23/23.  [[noise-floor-cannot-judge-one-hit]]

⛔⛔ BUCKET C EXISTS BECAUSE OUR OWN DELIBERATE SPLITS LIVE THERE BY CONSTRUCTION.  Every
`*Ctor.cpp` carved out on purpose (MenuCtor, FoyerCtor, RaceControlCtor, WeaponsManagerCtor,
LayerManagerCtor, NPCTextCtor) attests its parent compiland with 1-6 rows while the parent file
still exists.  ⚠ Its two BIG members are a different and real question: CarLockData.cpp 28/28 ->
Game Data.cpp and Explosion.cpp 24/24 -> Explosion Effects.cpp are large files whose target is held
by ANOTHER large file, i.e. ONE oracle compiland spread over TWO of our src files.

⛔⛔⛔ AND BUCKET C WAS UNSOUND FOR ONE TICK: A CLAIMANT THAT IS NOT ON DISK CLAIMS
NOTHING (t1251)
-------------------------------------------------------------------------------------------
t1250's rule asked whether another src PATH resolves to the target compiland.  A `src` value is not
a file: three of the tree's distinct `src` paths name nothing on disk -- they are PLANS for rows not
yet reconstructed.  A plan cannot hold a compiland, so a target "claimed" only by one is UNCLAIMED.

✅ `rename_bucket` now takes the claimants that EXIST, and the existence test is
`audit_src_spelling.disk_verdict` -- reused, not rewritten, because `os.path.exists` is
case-insensitive on Windows and says YES to a file that is not there (t1230).  A CASE MISMATCH
counts as existing: the file IS there, under another spelling, which is a different defect that
`audit_src_spelling` already reports.

⚠ THE FIX IS ALSO THE CONFESSION: I shipped the bucket, measured the hole in the same tick,
wrote it in the log, and the tool still said CLAIMED for a whole tick.  **A limitation recorded in
prose beside a tool that still answers wrongly is the t1249 defect with better manners.**

⚠⚠ AND ITS FIRST RUN RETURNED A PLAUSIBLE ZERO: 0 of 241 files resolved, because the src
basename has its extension stripped and the oracle compiland did not, so every lookup missed.
A zero is the one answer a broken instrument always gives; the control below pins the exact case.

  python tools/audit_obj_split.py --by-owner
  python tools/audit_obj_split.py --by-name

⛔⛔ THE INVENTED-OWNER VEIN, AND THE DISCRIMINATOR THAT LOOKED RIGHT AND WAS NOT (t1253)
-----------------------------------------------------------------------------------------------
t1249 found `Collision System.cpp` (3 rows) and t1252 `Explosion.cpp` (7): `owner` values that LOOK
like compilands and are not in the 465-name set.  `--invented-owner` sizes the vein: **64 distinct
owner values do not resolve to an oracle compiland**, which is NOT 64 defects -- most are legitimate
PC-only coinages licensed by t1221/t1226 because the oracle has nothing for those bodies at all.

The first discriminator was *the owner is not a compiland AND the oracle attests EVERY row* -- we
invented a name while the oracle held a better answer.  That gave 17 values / 36 rows, and **it was
wrong for 15 of the 36**, because it never asked the KIND.

⭐⭐⭐ **A `(func,multidef)` ATTESTATION IS NOT A PLACEMENT.**  The tag means header-defined,
i.e. a COMDAT, and the linker may put a COMDAT copy in ANY `.obj` -- so `found in` records where the
PS2 linker happened to put it, which says nothing about the PC's `.obj`.  The tell is visible
without reading a single body: the twelve `cApplication` COMDATs at 0x0049a640..0x0049a740 are ONE
CONTIGUOUS PC RUN and the oracle scatters them across SEVEN compilands (Load World.cpp x6,
Visualization Objects.cpp x2, Memory.cpp, Object Control.cpp, Rigid Physics.cpp, Init Engine.cpp).
For those rows `cApplication (Application.cpp)` is an HONEST HEDGE and `Load World.cpp` would be a
false assertion.  [[oracle-multidef-kind-tag]]

    ACTIONABLE   21   (func,global)   -- out-of-line, exactly one compiland, the oracle decides
    HEDGE        15   (func,multidef) -- COMDAT placement; leave the hedge, it is more truthful

⚠ So the bar for overwriting an `owner` is the KIND COLUMN, not the presence of an attestation.
The same rule that t1231/t1234 applied to clusters applies per row here.

⭐⭐⭐ AND THE ADDRESS DECIDES WHAT THE ORACLE CANNOT (t1254)
----------------------------------------------------------------------
A COMDAT has no compiland of its own, so no attestation can place it -- but it sits in exactly ONE
PC `.obj`, and the image says which.  `--comdat-place` asks two things per row:

  * THE TU MARKER.  Each TU emits its own shared-header 2*PI constant as its FIRST initializer, so a
    rowed 2*PI body is a TU HEAD and every body above it belongs to the compiland it opens.
  * THE NEAREST NON-MULTIDEF ROWED NEIGHBOUR ON EACH SIDE.  Other COMDATs are skipped: they are the
    thing being placed, so they cannot vote.

⛔⛔⛔ A TU MARKER IS A WALL, NOT A LANDMARK (t1256).  The neighbour walk originally
skipped markers and kept going, so it could return a "neighbour" from the NEXT compiland.
0x0043c8d0 cFlareCircle::ShutDownObject was ruled NONE on a neighbour that lay past the
Collision SFX Holder.cpp marker at 0x0043c940 -- a row in a different `.obj` cannot testify about
this one.  The walk now STOPS at a marker and reports that side as bounded.

⛔⛔⛔ AND THE GAP WAS A PROXY FOR THE WRONG THING (t1256).  "Marker close, so no unrowed
marker can lie between" is an estimate; the ledger answers it outright.  If any row BETWEEN the
marker and the target attests a DIFFERENT compiland, then an unrowed marker MUST lie between, no
matter how small the gap.  0x0043c6e0's marker sits 0x4a0 below and **two** unrowed TU heads
intervene -- CDF MiniFigs.cpp rows at 0x0043c470 and cFlare.cpp rows at 0x0043c5c0 both speak from
inside that gap.  `marker_is_head()` replaces the distance heuristic with that test; the gap is
still printed, as information rather than as evidence.

⛔⛔ THE MARKER IS THE WEAKER SIGNAL AND THE TOOL SAYS SO.  Bounding a TU by the nearest marker
YOU KNOW is the next-rowed-row error (t1209/t1210) -- an UNROWED marker may lie between -- so the
GAP is printed and a wide gap is a weaker claim, not a stronger one.  Both t1254 disagreements were
the marker being wrong: 0x004a8ed0's marker lookup reached Render Object.cpp across 0x1c90 while
both adjacent neighbours said Models.cpp, and 0x004d7360's reached SplineSkeleton.cpp across 0x870
while the row sits BETWEEN two cRegisterSplineLinker bodies.  **AGREEING NEIGHBOURS ON BOTH SIDES
OUTRANK A DISTANT MARKER**; a verdict needs them, and the marker is reported beside it either way.

15 of the 16 COMDAT hedges resolved this way; the 16th (0x004abdd0) is inside the PC-only DX8
Rendering twin, where no oracle compiland exists to name and the two signals disagree -- left alone.

⛔⛔⛔ AND AN ABSENT VALUE IS THE SAME BLIND SPOT AS AN UNKEYABLE ONE (t1255)
-------------------------------------------------------------------------------------
`invented_owner()` was written at t1253 to find owners that name no compiland -- and it opened with
`if not ow: continue`.  **The tool built to catch unkeyable owners skipped ABSENT ones**, which is
the same defect in its stronger form: an empty field does not disagree with anything either.

    rows with an EMPTY `owner`: 70   ((func,global) 50 | (func,multidef) 14 | oracle-silent 6)

⚠ AND THE COUNT THAT WENT INTO THE t1254 LOG AS "the 14 empty-owner rows" WAS THE WINDOW OF ONE
TOOL, NOT THE POPULATION.  `--comdat-place` looks at multidef rows only, so it reported 14 of the
70 and I wrote the next target from its output instead of from a count.  **A LISTING IS NOT A
POPULATION -- including a listing produced by the instrument you just built.**

The 50 `(func,global)` rows are decided by the oracle outright, exactly as t1253's ACTIONABLE class
was; the 14 multidef rows need `--comdat-place`; the 6 the oracle cannot name at all stay empty.

⛔⛔⛔ `owner` ON A COMDAT ANSWERS THREE DIFFERENT QUESTIONS (t1257)
--------------------------------------------------------------------------
t1256 ended meaning to pick between two readings of `owner` on a `(func,multidef)` row and
normalise. Measured over all **288 rowed COMDATs**, the two-way split looked settled:

    AGREE (attestation == placement == owner)                       203
    owner records the ATTESTATION (differs from placement)           30
    owner records the PLACEMENT (differs from attestation)           17
    owner is NEITHER                                                  5
    no placement computable / owner does not resolve                 33

⛔⛔⛔ **AND THEN THE "NEITHER" BUCKET TURNED OUT TO BE A THIRD READING, NOT A DEFECT.**
`cLegoWheel::~cLegoWheel` carries `Lego Wheel.cpp`; `cMenuItem::Initialise` carries
`Menu Items.cpp`; `cWaveForm::~cWaveForm` carries `Waveforms.cpp`; `cNetworkControl::~cNetworkControl`
carries `Network Control.cpp`. None of those is either placement -- **they are THE CLASS'S OWN
HOME**, which is the one thing a reader actually wants from the field.

    1 PS2 ATTESTATION  LR2.MAP `found in`  -- where the PS2 linker put ITS copy
    2 PC PLACEMENT     TU marker + neighbours -- which PC `.obj` holds OUR copy
    3 CLASS HOME       the compiland the class belongs to -- often neither of the above

⭐⭐⭐ **AND t1234'S RULE CUTS BOTH WAYS: a COMDAT "is NOT an `.obj` contribution at all".**
If the PC placement is therefore not an attribution, neither is the PS2's -- `found in` is just the
other linker's placement. **For a header-defined function NEITHER PLACEMENT IS AN ATTRIBUTION**, so
normalising `owner` onto either would have replaced the only meaningful reading with a linker
artefact. NOTHING WAS NORMALISED. The 25 divergent rows are ANNOTATED instead.

⚠ Reading 3 is not always available: `cApplication`'s home would be `Application.cpp`, which is
NOT one of the 465 compilands, which is exactly why t1254 fell back to the placement for those 12.

⚠ SO: DO NOT JOIN ON `owner` FOR A `(func,multidef)` ROW. Use the kind column first; get the
placement from `--comdat-place` and the attestation from LR2.MAP, both on demand.

CONTROLS (all run by --control):
  POSITIVE  Network.cpp must come back as 27 + 7.
  NEGATIVE  Car Builder.cpp must NOT be reported as MULTI-OBJ.  It has a foreign COMDAT row inside
            its range (Brick Builder.cpp's `cBrickManager` pair at 0x00467da0), so a naive cluster
            count splits it 30/29 -- if the tool called that a split, it would call everything a
            split.
  is_comdat_placement  four synthetic cases: all-multidef -> yes; all-global -> no; one
            unlookupable body -> no (silence is not evidence); empty -> no.
  is_mixed  four synthetic cases: disjoint -> MIXED; one compiland twice -> not; a cluster with no
            compiland cannot testify; an OVERLAP (god object + stray) is not MIXED.

    python tools/audit_obj_split.py
    python tools/audit_obj_split.py --control
"""
import argparse
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
# ONE implementation of the kind column, in audit_src_spelling -- it was written there at t1231 and
# is not re-implemented here (a lesson this repo has paid for three times).
from audit_src_spelling import (oracle_kinds, kind_of, kind_verdict,
                                oracle_found_in, compiland_of)
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

LEDGER = r'C:\Games\decompLR2.rep\docs\evidence\_audit\status.json'
COMP = re.compile(r'\(([^()]*\.cpp)\)\s*$')
# `.c` as well as `.cpp` (t1253): the bare-name path and THIS one both had the suffix hardcoded,
# and extending only one of them is a partial correction -- a control caught it, not a reading.
PAREN = re.compile(r'\(([^()]*\.c(?:pp)?)\)\s*$')


def compiland(owner):
    """the oracle compiland an `owner` value names: bare, or the tail of `cClass (Compiland.cpp)`.

    ACCEPTS `.c` AS WELL AS `.cpp` (t1253).  197 of the 465 oracle compilands do not end in `.cpp`
    and this keyed NONE of them.  Most of those are PS2 library members (`LIBC.A memcpy.o/`,
    `LIBM.A s_sin.o/`, `crt0.s`, the VU `.dsm` microcode) with no PC counterpart at all, so the
    blind spot was mostly harmless -- but SEVEN are ordinary C sources that can hold PC bodies:
    PS2 Play Movie.c, audiodec.c, readbuf.c, strfile.c, vibuf.c, vobuf.c, videodec.c, gcc_wrapper.c.
    Writing `PS2 Play Movie.c` into an `owner` while this returned '' would have replaced one
    unresolvable value with another -- caught by an assert, not by reading.

    The archive/asm forms are deliberately still NOT keyed: there is no PC `.obj` for them, so a
    row claiming one would be a different error and should not be silently normalised.
    """
    o = (owner or '').strip()
    m = PAREN.search(o)
    if m:
        return m.group(1).strip()
    return o if (o.endswith('.cpp') or o.endswith('.c')) else ''


def is_mixed(cluster_compilands):
    """True when no two clusters share a compiland -- two UNRELATED classes in one file.

    Pure, so --control can feed it synthetic input.  A cluster with no compiland at all cannot
    testify either way, so it is ignored; fewer than two testifying clusters is never MIXED.
    """
    sets = [s for s in cluster_compilands if s]
    if len(sets) < 2:
        return False
    return any(not (a & b) for i, a in enumerate(sets) for b in sets[i + 1:])


def is_comdat_placement(kinds_per_body):
    """True when every body in the cluster is `(func,multidef)` -- a header-defined function, i.e.
    a COMDAT, which the linker may place in any `.obj`.  Such a cluster is not an `.obj`
    contribution and must not count towards MULTI-OBJ or an ordering debt.

    Pure, so --control can feed it synthetic input.  A body with NO oracle symbol makes the answer
    NO: silence is not evidence, and a PC-only body could be anything.
    """
    if not kinds_per_body:
        return False
    return kind_verdict(kinds_per_body) == 'COMDAT'


def owner_collapse(cluster_compilands):
    """True when two clusters' ORACLE-ATTESTED compilands are non-empty and disjoint.

    The rows all carry ONE `owner` string, so the tool grouped them as one compiland -- but
    LR2.MAP puts them in two.  That is not a compiland emitted from two `.obj`s; it is two
    compilands wearing one name in the ledger, and the MULTI-OBJ verdict on it is false.

    Pure, so --control can feed it synthetic input.  A cluster with no attested symbol cannot
    testify; fewer than two testifying clusters is never a collapse.
    """
    sets = [s for s in cluster_compilands if s]
    if len(sets) < 2:
        return False
    return any(not (a & b) for i, a in enumerate(sets) for b in sets[i + 1:])


BIG = 5          # rows that make a cluster substantial
FAR = 0x2000     # address distance that makes two clusters separate contributions


def out(s):
    print(s)


def comp_of(v):
    o = (v.get('owner') or '').strip()
    if not o:
        return None
    m = COMP.search(o)
    if m:
        return m.group(1)
    return o if o.endswith('.cpp') else None


def names_by_addr(ledger):
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    d = {}
    for k, v in st.items():
        if k.startswith('0x'):
            d[int(k.split('#')[0], 16)] = (v.get('ps2_name') or v.get('name') or '')
    return d


def span_kinds(lo, hi, names, maps, addrs=None):
    """the kind sets of the bodies in [lo, hi], in address order."""
    sel = addrs if addrs is not None else [a for a in names if lo <= a <= hi]
    return [kind_of(names[a], maps) for a in sorted(sel)]


def span_compilands(addrs, names, fmaps):
    """the union of the compilands LR2.MAP attests for this cluster's own bodies."""
    s = set()
    for a in addrs:
        c = compiland_of(names.get(a, ''), fmaps)
        if c:
            s |= c
    return s


def clusters(ledger):
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for _a, k, v in LV.iter_rows(st):
        c = comp_of(v)
        if c:
            rows.append((int(k.split('#')[0], 16), c))
    rows.sort()
    by = collections.defaultdict(list)
    for i, (_a, c) in enumerate(rows):
        by[c].append(i)
    res = {}
    addrs = {}
    for c, idx in by.items():
        cl = [[idx[0]]]
        for p, q in zip(idx, idx[1:]):
            if q == p + 1:
                cl[-1].append(q)
            else:
                cl.append([q])
        res[c] = [(rows[g[0]][0], rows[g[-1]][0], len(g)) for g in cl]
        # the cluster's OWN addresses -- span_kinds must not read rows of other compilands that
        # happen to lie inside the window (t1234).
        addrs[c] = [[rows[j][0] for j in g] for g in cl]
    return rows, res, addrs


def compiland_of_filename(basename, oracle):
    """the ONE oracle compiland a src file's basename names, or None.

    Space- and case-insensitive, and the EXTENSION IS STRIPPED ON BOTH SIDES -- the first version
    stripped it only from the src side and every lookup missed (0 of 241, a plausible zero).
    Returns None when the name matches no compiland or more than one; both are 'cannot say'.
    """
    def norm(s):
        return re.sub(r'[^a-z0-9]', '', (s or '').lower())
    want = norm(os.path.splitext(os.path.basename(basename))[0])
    if not want:
        return None
    hits = [c for c in oracle if norm(os.path.splitext(c)[0]) == want]
    return hits[0] if len(hits) == 1 else None


def by_name(ledger):
    """rows whose ATTESTED compiland differs from the one their FILE is named for.

    Returns (rows, named_files, unnamed_files).  One verdict per ROW: no majority is consulted, so
    a file whose foreign rows outnumber its native ones is judged the same way as any other.
    """
    from audit_src_spelling import oracle_found_in, oracle_kinds, compiland_of, kind_of
    from audit_owner_field import oracle_compilands
    oracle = oracle_compilands()
    fmaps, kmaps = oracle_found_in(), oracle_kinds()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    byfile = collections.defaultdict(list)
    for k, v in st.items():
        if not k.startswith('0x'):
            continue
        s = (v.get('src') or '').strip()
        if s:
            byfile[s].append((int(k.split('#')[0], 16), k, v))
    out_rows, named, unnamed = [], 0, []
    for src in sorted(byfile):
        own = compiland_of_filename(src, oracle)
        if not own:
            unnamed.append(src)
            continue
        named += 1
        for a, k, v in sorted(byfile[src]):
            nm = v.get('ps2_name') or v.get('name') or ''
            att = compiland_of(nm, fmaps)
            if not att or own in att:
                continue
            # UNKNOWN IS NOT GLOBAL (t1260).  This read `'multidef' if ... else 'global'`, so a
            # symbol with NO kind tag was reported ACTIONABLE.  Address-less oracle rows have no
            # kind by construction, so that shortcut would have turned an attribution the map CAN
            # make into a certainty it CANNOT.
            kind = kind_of(nm, kmaps) or set()
            klass = ('multidef' if 'multidef' in kind
                     else 'global' if 'global' in kind else 'unknown-kind')
            out_rows.append((src, own, k, sorted(att), klass, v))
    return out_rows, named, unnamed


MARKER_SPELLINGS = re.compile(r'2\s*\*\s*PI|3\.14159274f \+ 3\.14159274f|pi \+ pi', re.I)
MARKER_BODY = re.compile(r'fadd st,st|fadd st\(0\),st\(0\)|FADD ST0,ST0', re.I)


def is_tu_marker(v):
    """True for a rowed shared-header 2*PI constant -- the first initializer every TU emits.

    ⛔⛔ UNTIL t1285 THIS TESTED `'2*PI' in name` AND MISSED 36 OF 218 MARKERS (17%).  The ledger
    spells the same constant three ways -- `2*PI`, `2 * PI` (spaced, which the literal test also
    missed), and `3.14159274f + 3.14159274f` / `pi + pi` for the TUs whose initializer is written as
    an addition.  **AN UNDER-DETECTING MARKER TEST MAKES EVERY WALL TOO WIDE**, and a too-wide wall
    silently merges two compilands, which is the exact error `A MARKER IS A WALL` exists to prevent.

    ⛔⛔⛔ AND A NAME IS NOT THE ONLY SIGNAL (t1286).  Spelling was only half the defect: this test
    reads the NAME, and **19 rowed markers have NO NAME AT ALL** -- they are byte-DONE bodies whose
    identity lives in `owner` and whose shape lives in `match`.  Those 19 are, almost exactly, the
    markers THIS LOOP PLACED: t1275's six Particles.cpp re-owners plus its control and its refusal,
    t1276's two prose-owner pairs, t1274's Scripted Events.cpp marker, t1276's three declined ones.
    ⭐⭐⭐ **THE WORK OF THE LOOP WAS INVISIBLE TO THE LOOP'S OWN INSTRUMENT, BECAUSE PLACING A MARKER
    MEANS WRITING `owner` AND THE TEST READ `name`.**  That is [[tooling-traps]]'s "an instrument
    keyed on a field WE wrote" with the sharper edge: keyed on a field that is EMPTY exactly where
    the work happened.

    So the test is now TWO signals: the NAME spellings above, OR the recorded BODY SHAPE -- a 0xf
    body whose `match`/`notes` record `fadd st,st` (the `x + x` doubling that makes 2*PI).
    ⚠ Size alone is NOT a marker: 253 rows are 0xf and some are ordinary tiny functions (t1275), so
    the shape path requires the size AND the recorded shape, never the size alone.
    """
    if MARKER_SPELLINGS.search(str(v.get('ps2_name') or v.get('name') or '')):
        return True
    if str(v.get('pc_size') or '') != '0xf':
        return False
    return bool(MARKER_BODY.search(str(v.get('match') or '') + str(v.get('notes') or '')))


def wall_for(addr, markers):
    """(lo_addr, lo_compiland, hi_addr, hi_compiland) -- the TU markers bracketing `addr`.

    `markers` is [(addr, compiland)], any order.  ⛔ THE MARKER BELOW MUST BE THE **NEAREST** ONE:
    a compiland may own SEVERAL markers (t1275 measured 218 markers over 199 owners, 16 compilands
    with 2-3), so picking "the first marker of that compiland" would widen the wall past a boundary.
    Returns None for either side that does not exist.  Pure.
    """
    below = [m for m in markers if m[0] <= addr]
    above = [m for m in markers if m[0] > addr]
    lo = max(below) if below else (None, None)
    hi = min(above) if above else (None, None)
    return (lo[0], lo[1], hi[0], hi[1])


def voting_attestations(inside_attestations, inside_kinds=None, lo_compiland=None):
    """Strip the attestations that must NOT vote on their own placement (t1298).

    ⛔⛔⛔ **A `(func,multidef)` ATTESTATION CANNOT VOTE IN A WALL.** The tag means the symbol is a
    COMDAT, so its `found in X` says which `.obj` the LINKER happened to put one copy in -- it is the
    thing being PLACED, not evidence of where the wall's TU is. Letting it vote makes it dissent
    against the very neighbours that would place it.

    ⭐⭐⭐ THIS RULE WAS ALREADY CODED -- IN THE SWEEP NEXT DOOR. `comdat_place.side()` has carried
    `if 'multidef' in kind_of(...): continue  # a COMDAT is the thing being placed; it cannot vote`
    since t1254, while `wall()` did not. One tool knew and its sibling did not, and nothing compared
    them. t1298's target (`0x00404150`, a `(func,multidef)` cObjectControl ctor) came back **SPLIT**
    for exactly this reason: the only dissenter inside its wall was the COMDAT itself, against two
    `(func,global)` attestations that agreed.

    `inside_kinds` is a parallel sequence of kind-sets (or None to keep the old behaviour, which is
    what every pre-t1298 caller wants).

    ⛔⛔ **RETURNS A LIST OF THE SAME LENGTH**, silencing a COMDAT by replacing it with `None`
    rather than dropping it. The first draft DROPPED entries, and the very first caller written
    against it -- t1298's own blast-radius script -- zipped the result back against the parallel
    ADDRESS array and silently misaligned, reporting `UNBRACKETED` where the tool said `PLACED`.
    ⭐⭐⭐ **A HELPER THAT RETURNS A SHORTENED PARALLEL ARRAY IS A TRAP**, and `wall_verdict` already
    ignores falsy entries (`spoken = [a for a in ... if a]`), so `None` is exactly equivalent for
    the consumer AND safe for every other caller.

    ⛔⛔⛔ **AN AMBIGUOUS ATTESTATION ABSTAINS; IT DOES NOT VETO** (t1299). `compiland_of` returns a
    SET, and a name the join cannot resolve to one compiland comes back with several -- e.g.
    `cRenderer::LoadMaterial` -> {Renderer.cpp, Textures.cpp}. That is a NON-ANSWER, not a dissent,
    and `wall_verdict` was reading it as one: a single unresolved name vetoed a wall whose other 21
    attested bodies agreed. Pass `lo_compiland` and a multi-valued set that CONTAINS it abstains,
    while one DISJOINT from it keeps its vote, because that is a real disagreement.  Pure.
    """
    if inside_kinds is None and lo_compiland is None:
        return list(inside_attestations)
    kinds_seq = inside_kinds if inside_kinds is not None else [None] * len(list(inside_attestations))
    out = []
    for att, kinds in zip(inside_attestations, kinds_seq):
        if att and kinds and 'multidef' in kinds and 'global' not in kinds:
            out.append(None)        # a COMDAT: placed, not placing -- silenced, not removed
        elif att and len(att) > 1 and lo_compiland is not None and lo_compiland in att:
            out.append(None)        # unresolved BUT consistent: abstain, never veto
        else:
            out.append(att)
    return out


def wall_verdict(lo_compiland, inside_attestations, bracketed=True, lo_present=True):
    """what a marker wall can say about a body inside it: (verdict, compiland).

    'PLACED'    -- the attested bodies inside the wall are UNANIMOUS, agree with the compiland the
                   lower marker opens, AND BRACKET THE TARGET (attestation both below and above it).
                   ⚠ THIS PLACES A BODY, IT DOES NOT NAME IT.

    ⛔⛔⛔ THE BRACKETING TERM IS NOT DECORATION (t1286).  Unanimity alone is satisfied by silence:
    widening the marker set at t1286 turned 0x004dfec0 from SPLIT into PLACED -> scShell.cpp, because
    the new wall's only ATTESTED bodies were scShell's, clustered at the very bottom, while every
    body NEAR the target (Rendering.cpp, tu_004e2850) is oracle-silent and casts no dissenting vote.
    **A WALL WITH ONE ATTESTED CLUSTER AT ONE END IS NOT A WALL, IT IS A GAP WITH A LABEL.**
    ⭐⭐⭐ IMPROVING AN INSTRUMENT'S INPUT MADE IT MORE CONFIDENT AND MORE WRONG -- a verdict that
    moves from DECLINE to PLACED after a fix deserves MORE scrutiny, not less.  Bracketing is what
    t1284 required BY HAND and what this function was missing.
    'SPLIT'     -- the attested bodies inside disagree with each other: the wall spans a boundary
                   the marker set cannot see, so it decides nothing.
    'MARKER-ONLY' -- nothing inside is attested; only the marker speaks, which t1254 established is
                   CORROBORATION and not a verdict on its own.
    'NO WALL'   -- no marker below.
    Pure.
    """
    if not lo_present:
        return ('NO WALL', None)
    if not lo_compiland:
        # ⛔⛔⛔ A MARKER IS A WALL WHETHER OR NOT WE CAN NAME WHAT IT OPENS (t1287).  Until this
        # tick `wall()` DROPPED every marker whose `owner` did not resolve, so the search reached
        # PAST a real boundary to the next nameable one.  0x004dc580 is exactly that: a detected
        # marker in the DECLARED PC-only twin src/render/Rendering.cpp whose `owner` is the prose
        # string t1276 declined to fix -- and dropping it widened 0x004dfec0's wall by 0x8000 and
        # pointed it at the wrong compiland entirely.  **DROPPING AN UNNAMEABLE WALL TURNS IT INTO
        # A GAP.**  Knowing WHERE a TU starts is worth keeping even when we cannot say WHAT it is.
        return ('MARKER-UNNAMED', None)
    spoken = [a for a in inside_attestations if a]
    if not spoken:
        return ('MARKER-ONLY', lo_compiland)
    first = spoken[0]
    if any(a != first for a in spoken):
        return ('SPLIT', None)
    if len(first) != 1:
        return ('SPLIT', None)
    c = sorted(first)[0]
    if c != lo_compiland:
        return ('SPLIT', None)
    if not bracketed:
        return ('UNBRACKETED', c)
    return ('PLACED', c)


def wall(ledger, addr):
    """(lo, lo_c, hi, hi_c, inside, verdict, compiland) for one address."""
    from audit_src_spelling import oracle_found_in, oracle_kinds, compiland_of, kind_of
    fmaps, kmaps = oracle_found_in(), oracle_kinds()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rows = sorted((a, k, v) for a, k, v in LV.iter_rows(st))
    # ⛔ EVERY detected marker stays in the boundary set, resolvable owner or not (t1287).
    markers = [(a, compiland(str(v.get('owner') or '')) or None) for a, _k, v in rows if is_tu_marker(v)]
    lo, lo_c, hi, hi_c = wall_for(addr, markers)
    inside = []
    if lo is not None:
        top = hi if hi is not None else max(a for a, _k, _v in rows) + 1
        for a, k, v in rows:
            if lo <= a < top:
                nm = str(v.get('ps2_name') or v.get('name') or '')
                inside.append((a, k, v, compiland_of(nm, fmaps), kind_of(nm, kmaps) or set()))
    # t1298: a COMDAT is the thing being PLACED and cannot vote -- neither on unanimity nor on
    # bracketing.  Bracketing must be computed over VOTERS, or a COMDAT could bracket itself.
    _mask = voting_attestations([x[3] for x in inside], [x[4] for x in inside], lo_c)
    voters = [(inside[i][0], _mask[i]) for i in range(len(inside)) if _mask[i]]
    below_att = any(a2 < addr for a2, _att in voters)
    above_att = any(a2 > addr for a2, _att in voters)
    use = voting_attestations([x[3] for x in inside], [x[4] for x in inside], lo_c)
    verdict, c = wall_verdict(lo_c, use, below_att and above_att, lo_present=lo is not None)
    inside = [(a, k, v, att) for a, k, v, att, _kinds in inside]
    return lo, lo_c, hi, hi_c, inside, verdict, c


def comdat_place(ledger):
    """[(addr_key, owner, verdict, why, marker, gap, below, above)] for every (func,multidef) row
    whose `owner` does not resolve to an oracle compiland."""
    from audit_src_spelling import oracle_found_in, oracle_kinds, compiland_of, kind_of
    from audit_owner_field import oracle_compilands
    oracle = oracle_compilands()
    fm, km = oracle_found_in(), oracle_kinds()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rows = sorted((a, k, v) for a, k, v in LV.iter_rows(st))
    marks = [(a, k, v) for a, k, v in rows if is_tu_marker(v)]

    def side(seq):
        """the nearest testifying neighbour, or None if a TU MARKER walls this side off first."""
        for aa, kk, vv in seq:
            if is_tu_marker(vv):
                return None       # a marker is a WALL: past it is a different .obj (t1256)
            nm = vv.get('ps2_name') or vv.get('name') or ''
            if 'multidef' in (kind_of(nm, km) or set()):
                continue          # a COMDAT is the thing being placed; it cannot vote
            at = compiland_of(nm, fm)
            if at and len(at) == 1:
                return sorted(at)[0]
            return compiland(vv.get('owner') or '') or None
        return None

    out_rows = []
    for i, (a, k, v) in enumerate(rows):
        nm = v.get('ps2_name') or v.get('name') or ''
        if 'multidef' not in (kind_of(nm, km) or set()):
            continue
        ow = (v.get('owner') or '').strip()
        c = compiland(ow)
        if c and c in oracle:
            continue
        below_m = [m for m in marks if m[0] <= a]
        mk = below_m[-1] if below_m else None
        mo = compiland(mk[2].get('owner') or '') if mk else None
        gap = (a - mk[0]) if mk else None
        b, ab = side(reversed(rows[:i])), side(rows[i + 1:])
        # what does anything BETWEEN the marker and this body attest?  A different compiland there
        # proves an unrowed marker intervenes, whatever the gap.
        btw = []
        if mk:
            for aa, kk, vv in rows:
                if not (mk[0] < aa < a):
                    continue
                nm2 = vv.get('ps2_name') or vv.get('name') or ''
                at2 = compiland_of(nm2, fm)
                btw.append(sorted(at2)[0] if at2 and len(at2) == 1
                           else (compiland(vv.get('owner') or '') or None))
        head = marker_is_head(mo, btw)
        verdict, why = comdat_verdict(b, ab, mo, gap, head)
        out_rows.append((k, ow, verdict, why, mk[1] if mk else '-', gap, b, ab))
    return out_rows


def owner_reading(owner_compiland, attestation, placement):
    """which of the three questions a COMDAT's `owner` value is answering.

    'ATTESTATION' | 'PLACEMENT' | 'BOTH' | 'OTHER' | None.  'OTHER' is NOT a defect: it is most
    often reading 3, the CLASS'S OWN HOME, which neither placement names (t1257).  Pure.
    """
    if not owner_compiland:
        return None
    if attestation and placement and owner_compiland == attestation == placement:
        return 'BOTH'
    if attestation and owner_compiland == attestation:
        return 'ATTESTATION'
    if placement and owner_compiland == placement:
        return 'PLACEMENT'
    return 'OTHER'


def marker_is_head(marker_owner, between_attestations):
    """Is the nearest rowed marker really THIS body's TU head?

    NO if any row between it and the target attests a DIFFERENT compiland -- that proves an UNROWED
    marker lies in the gap, whatever the gap's size.  This replaces t1254's distance heuristic,
    which called 0x4a0 'close enough' over two intervening TU heads.  Pure.
    """
    if not marker_owner:
        return False
    return not any(c and c != marker_owner for c in between_attestations)


def comdat_verdict(below, above, marker_owner, marker_gap, marker_head=None):
    """(verdict, confidence) for one COMDAT, from its two BOUNDED neighbours and its TU marker.

    AGREEING NEIGHBOURS ON BOTH SIDES ARE THE VERDICT.  A side bounded by a TU marker is not a
    disagreement -- it is a WALL, and one bounded side with the other agreeing with the marker's own
    compiland still decides the row.  The marker only CORROBORATES, and `marker_head` (from
    marker_is_head) says whether it is even this body's TU head.
    """
    if below and above:
        if below != above:
            return None, 'neighbours disagree'
        if marker_owner == below:
            return below, ('marker agrees (gap 0x%x)' % marker_gap)
        if marker_head:
            return None, ('neighbours say %s but the marker IS this TU head (%s) -- READ THIS ONE'
                          % (below, marker_owner))
        return below, ('marker says %s but an unrowed TU head lies between (gap 0x%x)'
                       % (marker_owner, marker_gap))
    one = below or above
    if one and marker_owner == one:
        return one, 'one side is a TU-marker wall; the other agrees with the marker'
    if one:
        return None, 'only one unbounded side (%s) and the marker says %s' % (one, marker_owner)
    return None, 'no neighbour can testify'


def owner_is_invented(owner_value, attested, kind, oracle):
    """'ACTIONABLE' | 'HEDGE' | None for one row whose `owner` names no oracle compiland.

    ACTIONABLE: the symbol is `(func,global)` -- out-of-line, so it exists in exactly ONE compiland
                and the oracle's `found in` decides the row outright.
    HEDGE:      the symbol is `(func,multidef)` -- a COMDAT the linker may place in any `.obj`, so
                the attestation records the PS2's placement and CANNOT overwrite ours.
    None:       the owner already resolves, or the oracle cannot name this symbol at all.
    """
    c = compiland(owner_value or '')
    if c and c in oracle:
        return None
    if not attested or len(attested) != 1:
        return None
    if 'multidef' in (kind or set()):
        return 'HEDGE'
    if 'global' in (kind or set()):
        return 'ACTIONABLE'
    return None


def marker_owner_verdict(gap, marker_src, next_src, next_attested, file_compiland):
    """the compiland a TU-MARKER belongs to, from the body that IMMEDIATELY FOLLOWS it (t1275).

    A compiland's load-time cluster sits immediately BEFORE its own functions (t1274), so the body
    after a 0xf `fld pi / fadd st,st / fstp / ret` marker names the marker's TU.  ⛔⛔ ON ITS OWN
    THAT IS A RANKER, NOT A BANKING RULE: scored against the 218 markers whose `owner` is already
    established it is **75/81 = 92.6%**, and ALL SIX misses are near-miss compiland pairs at a TU
    boundary (Secondaries/Secondary Controls, Explosion Manager/Explosion Effects, Render
    Object/Models, SplineSkeleton/SplineLinker, Object Control/Networking, scPartitioner/TGA Reader)
    -- which is exactly the shape a marker question always has.

    SO THIS DEMANDS A CONJUNCTION, and each extra term is a way to DECLINE:
      * the next rowed body is within 0x20 (a 0xf body plus its pad), and
      * it sits in the SAME `src` file as the marker, and
      * the oracle attests it to exactly ONE compiland, and
      * that compiland is the one the marker's own FILE resolves to.
    ✅ The conjunction DECLINES on all six misses above -- in every one the two `src` values differ
    or are absent -- which is a control that COULD have failed and did not.
    ⚠ Its positive control is n=1 (0x004cc810, Wheel.cpp, where the established owner already
    agrees).  **READ THE CONTROL SIZE, NOT THE RATE.**

    Returns (verdict, compiland): ('OWNER', c) or ('DECLINE: <why>', None).  Pure.
    """
    if gap is None or gap > 0x20:
        return ('DECLINE: next rowed body further than 0x20', None)
    if not marker_src or next_src != marker_src:
        return ('DECLINE: next body is in ANOTHER file', None)
    att = set(next_attested or ())
    if len(att) != 1:
        return ('DECLINE: next body oracle-silent or ambiguous', None)
    c = sorted(att)[0]
    if not file_compiland or c != file_compiland:
        return ('DECLINE: attestation disagrees with the FILE compiland', None)
    return ('OWNER', c)


def src_owner_verdict(src_compiland, owner_compiland, attested, kind):
    """does a row's OWN `src` file disagree with its OWN `owner` -- and can anything else see it?

    BOTH FIELDS ARE OURS, so this is the one attribution check that needs no oracle in order to
    FIRE.  That is precisely why nothing was running it (t1272): `--by-name` compares the ORACLE
    against the FILENAME and goes SILENT on a body the oracle cannot name, and `--by-owner` compares
    `owner` values with each other.  A row whose two own fields name two different compilands is a
    CONTRADICTION INSIDE ONE ROW, and 16 of the 21 live ones are invisible to every other mode.

    ⚠⚠ AND THE RENAME CAMPAIGN MANUFACTURES THEM.  0x004dfec0 agreed (`Lighting.cpp` / `Lighting.cpp`)
    in status.json.preedit-t1258 and disagreed the moment t1258 repointed `src` to PS2Lighting.cpp
    and left `owner` behind -- a contradiction between the two halves of a NEAR-MISS PAIR, created by
    a tick whose own gate passed, and unreported for 14 ticks.  Fixing one field is a PARTIAL
    CORRECTION (t1248) and it looks exactly like a closed one.

    Returns None when the two agree or either names nothing, else:
      'COMDAT'          -- (func,multidef): `owner` may legitimately name the CLASS HOME while the
                           body sits in another .obj.  NOT a defect (t1257).
      'ORACLE-SILENT'   -- the oracle cannot name this symbol, so NO OTHER INSTRUMENT REPORTS IT.
      'ORACLE BACKS SRC' / 'ORACLE BACKS OWNER' -- the oracle adjudicates; `--by-name` sees it too.
      'THIRD'           -- the oracle names a compiland that is NEITHER field's.

    ⚠ A verdict here NAMES A DISAGREEMENT; IT DOES NOT PICK A WINNER.  `owner` answers three
    different questions (t1257) and must never be normalised onto `src`.  Pure, so --control can
    feed it synthetic input.
    """
    if not src_compiland or not owner_compiland or src_compiland == owner_compiland:
        return None
    if 'multidef' in (kind or set()):
        return 'COMDAT'
    att = set(attested or ())
    if not att:
        return 'ORACLE-SILENT'
    if att == set([src_compiland]):
        return 'ORACLE BACKS SRC'
    if att == set([owner_compiland]):
        return 'ORACLE BACKS OWNER'
    return 'THIRD'


def src_vs_owner(ledger):
    """(rows, buckets) for every rowed function, comparing its `src` compiland against its `owner`.

    `buckets` counts the whole population so a zero in one class can be read against the others --
    a bare disagreement count is a POPULATION, not a finding (t1230).
    """
    from audit_src_spelling import oracle_found_in, oracle_kinds, compiland_of, kind_of
    from audit_owner_field import oracle_compilands
    oracle = oracle_compilands()
    fmaps, kmaps = oracle_found_in(), oracle_kinds()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rows, buckets = [], {}

    def bump(k):
        buckets[k] = buckets.get(k, 0) + 1

    for k, v in sorted(st.items()):
        if not k.startswith('0x'):
            continue
        src = (v.get('src') or '').strip()
        if not src:
            bump('no src at all')          # t1255: never `continue` past an absent field silently
            continue
        sc = compiland_of_filename(src, oracle)
        oc = compiland((v.get('owner') or '').strip())
        oc = oc if oc in oracle else None
        if sc is None and oc is None:
            bump('NEITHER field resolves')
            continue
        if sc is None:
            bump('src unresolvable, owner names one -- the --unnamed queue')
            continue
        if oc is None:
            bump('owner unresolvable, src names one -- the --invented-owner vein')
            continue
        if sc == oc:
            bump('AGREE')
            continue
        bump('DISAGREE')
        nm = v.get('ps2_name') or v.get('name') or ''
        verdict = src_owner_verdict(sc, oc, compiland_of(nm, fmaps), kind_of(nm, kmaps))
        rows.append((k, src, sc, (v.get('owner') or '').strip(), oc, verdict, nm))
    return rows, buckets


def invented_owner(ledger):
    """(actionable, hedge, unresolved_values) for rows whose `owner` names no oracle compiland."""
    from audit_src_spelling import oracle_found_in, oracle_kinds, compiland_of, kind_of
    from audit_owner_field import oracle_compilands
    oracle = oracle_compilands()
    fmaps, kmaps = oracle_found_in(), oracle_kinds()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    act, hedge, vals = [], [], set()
    for _a, k, v in LV.iter_rows(st):
        ow = (v.get('owner') or '').strip()
        # NO `if not ow: continue` HERE (t1255).  An ABSENT owner is the same blind spot as an
        # unkeyable one -- neither disagrees with anything -- and skipping it hid 70 rows from the
        # very tool written to find unkeyable owners.  compiland('') is '', which falls through to
        # the kind gate exactly like a name that resolves to nothing.
        c = compiland(ow)
        if c and c in oracle:
            continue
        if ow:
            vals.add(ow)     # an empty string is not a distinct "owner value"; counted separately
        nm = v.get('ps2_name') or v.get('name') or ''
        att = compiland_of(nm, fmaps)
        verdict = owner_is_invented(ow, att, kind_of(nm, kmaps), oracle)
        if verdict == 'ACTIONABLE':
            act.append((k, ow, sorted(att)[0], v))
        elif verdict == 'HEDGE':
            hedge.append((k, ow, sorted(att)[0], v))
    return sorted(act), sorted(hedge), vals


PC_TWIN = re.compile(r'PC[/ ]?(?:DX8|D3D8|Direct3D8)?\s*(?:backend\s+)?twin|PC-only|PC ONLY', re.I)


def declared_pc_only(owner_values, n_rows):
    """has this FILE been DECLARED a PC-only twin of an oracle compiland, rather than being one?

    ⛔⛔ "TOO THIN TO JUDGE" AND "NOTHING TO JUDGE" LOOK THE SAME IN A QUEUE, AND THE FIRST INVITES A
    RETRY FOREVER (t1277).  `src/render/Rendering.cpp` sat in bucket B at 1-of-58 named, which reads
    as unfinished business -- so t1276 proposed renaming it to `PS2 Rendering.cpp` as the next tick's
    target.  It is not unfinished: 44 of its 58 rows carry `owner` = "src/render/Rendering.cpp
    (PC/DX8 backend twin of PS2 Rendering.cpp)" and the file's own header says the same.  **The PC
    compiland is NOT the PS2 one**; no amount of further evidence can turn this into a rename, and
    the file's single oracle-attested row (0x004abdd0 cRenderer::SunIsVisibleAt, `PS2 Rendering.cpp`)
    is EXPECTED under that reading, not a defect -- the twin carries the real PS2 names for its
    high-level methods by design.

    Uses `majority_is_evidence` for the margin, so ONE stray mention of "twin" in one row's prose is
    not a declaration (t1237: a thin majority is not a verdict).  Pure.
    """
    n = sum(1 for o in owner_values if o and PC_TWIN.search(o))
    if not n:
        return False
    return majority_is_evidence(n, max(0, n_rows - n))


def rename_bucket(n_rows, n_named, target_claimed_by, target_rows_outside=(), pc_only_twin=False):
    """'CLAIMED' | 'PARTIAL' | 'THIN' | 'RENAME' for a file whose rows attest exactly ONE compiland.

    A RENAME NEEDS TWO ASSERTIONS AND THIS ENCODES BOTH (t1265, wired in t1267):

      1 NOTHING DISPLACED   -- no other src file resolves to the target      -> else CLAIMED
      2 NOTHING LEFT BEHIND -- no row attesting the target lives OUTSIDE     -> else PARTIAL

    Assertion 2 is what makes the file the WHOLE compiland rather than a piece of one, and it is not
    academic: run over the 15 bucket-A candidates at t1266 it rejected exactly one --
    `src/carbuilder/CarBuilderManager.cpp` 22/25, **the largest, the one size alone would have
    chosen**, because rows attesting Car Builder.cpp also live in src/brick/BrickBuilder.cpp.
    Renaming it would have produced a name that is a half-truth AND RESOLVES, which is worse than one
    that does not.

    ORDER MATTERS: CLAIMED first (another FILE holds the name -- a merge question, and a strict
    subset of "rows outside"), then PARTIAL, then THIN, which catches unanimity over too few named
    rows (<3) or over a MINORITY of the file (the 1-of-58 shape).

    ⚠ `target_claimed_by` MUST already be filtered to claimants that EXIST ON DISK.  A `src`
    value naming no file is a PLAN, and a plan claims nothing (t1251).  The caller does the
    filtering because the disk test needs a listdir cache; this function stays pure.
    """
    if pc_only_twin:
        return 'PC-ONLY TWIN'      # FIRST: this is not a rename question at all (t1277)
    if target_claimed_by:
        return 'CLAIMED'
    if target_rows_outside:
        return 'PARTIAL'
    if n_named < 3 or n_named * 2 < n_rows:
        return 'THIN'
    return 'RENAME'


def misfiled_rows(ledger):
    """[(src, own_compiland, key, attested)] for rows whose file RESOLVES but which attest ELSEWHERE.

    The population bucket F cannot see: `unnamed_files` only ranks files whose BASENAME fails to
    resolve, so a correctly-named file holding a misfiled body is invisible to it (t1297 said so
    explicitly and t1298 went looking).

    ⛔⛔⛔ **A `(func,multidef)` ROW IS EXCLUDED, AND THAT IS NOT A CONVENIENCE.** A COMDAT's
    `found in X` names the `.obj` the linker kept one copy in; it will never equal the compiland of
    whatever file WE put the definition in, so counting it makes every correct placement look like a
    permanent defect. t1298 moved 0x00404150 to the TU its marker wall places it in and the unweighted
    count went UP, 12 -> 13, reporting the tick's own correct answer as a new stray.
    ⭐⭐ **A METRIC THAT PUNISHES THE RIGHT ANSWER IS THE METRIC'S BUG.**

    ⚠ This finds CANDIDATES. `(func,global)` attestation makes a disagreement real, but the verdict
    still needs the wall or an equivalent -- distance alone is a tell, not a verdict (t1297).
    """
    from audit_src_spelling import oracle_found_in, oracle_kinds, compiland_of, kind_of
    from audit_owner_field import oracle_compilands
    oracle = oracle_compilands()
    fm, km = oracle_found_in(), oracle_kinds()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    byfile = collections.defaultdict(list)
    for k, v in st.items():
        if k.startswith('0x') and (v.get('src') or '').strip():
            byfile[(v.get('src') or '').strip()].append((k, v))
    out = []
    for s in sorted(byfile):
        own = compiland_of_filename(s, oracle)
        if not own:
            continue                      # bucket F's population
        for k, v in sorted(byfile[s]):
            nm = str(v.get('ps2_name') or v.get('name') or '')
            kinds = kind_of(nm, km) or set()
            if 'multidef' in kinds and 'global' not in kinds:
                continue                  # a COMDAT cannot disagree about our filing
            att = compiland_of(nm, fm)
            if att and len(att) == 1 and sorted(att)[0] != own:
                out.append((s, own, k, sorted(att)[0]))
    return out


def dissent_verdict(maj_n, min_n):
    """A file whose rows attest MORE THAN ONE compiland: is the minority actionable? (t1296)

    ⛔⛔⛔ **A UNANIMITY FILTER LETS ONE MISFILED ROW VETO A THICK-MAJORITY CANDIDATE.**
    `unnamed_files` used to drop every such file with a bare `if len(att) != 1: continue`, so it
    ranked only files whose rows already agreed.  `src/reverb/ReverbArea.cpp` (cReverbArea.cpp
    from t1296) sat at **15
    cReverbArea.cpp + 1 SpotLightLinker.cpp + 3 silent** and was INVISIBLE to the queue -- a thicker
    majority than either file in bucket A at the time.

    ⭐⭐⭐ AND THE RIGHT ANSWER IS NOT "RENAME ANYWAY". t1295 resolved that file by reading the
    MINORITY row, which turned out to be a genuinely misfiled body (a cSpotLightLinker ctor+factory
    sitting ~0xc4000 from every other body in the TU, corrected in NAME at t540 but never moved).
    Once it moved, the file became an ordinary unanimous rename.  So the minority row is the TARGET,
    and the rename is what follows -- which is why this returns DISSENT rather than RENAME.

    'DISSENT'     -- the majority is real evidence: go read the minority ROWS, they are the work.
    'NO MAJORITY' -- the split is too thin/even to call either side the file (t1237's floor).

    ⚠ This does NOT say the minority is wrong. A file can legitimately hold two compilands' bodies
    (that is bucket D's shape from the other direction). It says the disagreement is ANSWERABLE and
    names where to look.  Pure, so --control can feed it synthetic input.
    """
    return 'DISSENT' if majority_is_evidence(maj_n, min_n) else 'NO MAJORITY'


def unnamed_files(ledger):
    """(buckets, n_unnamed) for src files whose BASENAME resolves to no oracle compiland.

    NOT named `unnamed`: main() already binds a local of that name in the --by-name branch, which
    makes the bare name local to the WHOLE function and turns this call into an UnboundLocalError.


    Returns {bucket: [(src, n_rows, n_named, target, claimed_by), ...]}.  Files whose rows attest
    more than one compiland, or none, are not bucketed at all -- they are not rename questions.
    """
    from audit_src_spelling import oracle_found_in, compiland_of
    from audit_owner_field import oracle_compilands
    oracle = oracle_compilands()
    fmaps = oracle_found_in()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    byfile = collections.defaultdict(list)
    for k, v in st.items():
        if k.startswith('0x') and (v.get('src') or '').strip():
            byfile[(v.get('src') or '').strip()].append(v)
    # A CLAIMANT MUST EXIST ON DISK.  os.path.exists is case-insensitive on Windows (t1230), so the
    # verdict comes from audit_src_spelling's exact-case helper.  CASE MISMATCH counts as existing --
    # the file is there under another spelling, which is that tool's defect to report, not this one's.
    from audit_src_spelling import disk_verdict, _listdir_factory
    _ls = _listdir_factory()
    claimed = collections.defaultdict(list)
    missing_claimants = []
    for s in byfile:
        c = compiland_of_filename(s, oracle)
        if not c:
            continue
        if disk_verdict(s, _ls)[0] in ('exact', 'CASE MISMATCH'):
            claimed[c].append(s)
        else:
            missing_claimants.append((s, c))
    # where does every attested compiland's rows actually LIVE?  (assertion 2's input)
    lives_in = collections.defaultdict(set)
    for s2, vs in byfile.items():
        for v in vs:
            a = compiland_of(v.get('ps2_name') or v.get('name') or '', fmaps)
            if a and len(a) == 1:
                lives_in[sorted(a)[0]].add(s2)

    out = collections.defaultdict(list)
    names = [s for s in sorted(byfile) if compiland_of_filename(s, oracle) is None]
    for s in names:
        att = collections.Counter()
        for v in byfile[s]:
            a = compiland_of(v.get('ps2_name') or v.get('name') or '', fmaps)
            if a and len(a) == 1:
                att[sorted(a)[0]] += 1
        if not att:
            continue                    # no oracle-named row at all: not a rename question
        if len(att) > 1:
            # t1296: DO NOT DROP THESE. The old `if len(att) != 1: continue` hid every file whose
            # rows disagreed, which is where the misfiled bodies are. Rank by the majority and
            # point at the MINORITY ROWS, which are the actual work.
            top = att.most_common()
            (tgt, maj), (_c2, mn) = top[0], top[1]
            v = dissent_verdict(maj, mn)
            if v == 'DISSENT':
                minority = sorted(c for c in att if c != tgt)
                out['DISSENT'].append(
                    (s, len(byfile[s]), maj, tgt,
                     ['%s x%d' % (c, att[c]) for c in minority]))
            continue
        tgt, n_named = att.most_common(1)[0]
        who = claimed.get(tgt, [])
        outside = sorted(x for x in lives_in.get(tgt, set()) if x != s)
        twin = declared_pc_only([v.get('owner') or '' for v in byfile[s]], len(byfile[s]))
        out[rename_bucket(len(byfile[s]), n_named, who, outside, twin)].append(
            (s, len(byfile[s]), n_named, tgt, who or outside))
    return out, len(names), sorted(missing_claimants)


def majority_is_evidence(maj_n, min_n):
    """False when the file is too small, or the margin too thin, for 'majority' to mean anything.

    Pure, so --control can feed it synthetic input.  2 rows against 1 is not a majority verdict --
    it is two readings of a three-row file (t1237: src/shadows/Shadows.cpp, src/render/Models.cpp).
    """
    return maj_n >= 3 and (maj_n - min_n) >= 2


def internal_minority(kind_verdict_value, majority_is_ev):
    """a minority the ORACLE cannot judge but the FILE can (t1273).

    ⛔⛔ **UNLOOKUPABLE IS NOT UNJUDGEABLE.**  `--by-owner` deferred every oracle-silent minority to
    the kind column, found it empty, and said "the column cannot speak" -- so it COUNTED nine of
    these and PRINTED none.  But "this row's `owner` disagrees with its eight file-mates" is an
    INTERNAL comparison: it needs no oracle at all.  0x004dfec0 carried `owner` = `Lighting.cpp`
    while all EIGHT rows of its own file carried `PS2 Lighting.cpp`, from the tick that filled the
    field until t1273 -- a minority of ONE against EIGHT, inside one file, unreported.

    'INTERNAL' when the file-mate majority is real evidence, 'THIN' when it is not (t1237: two
    readings of a three-row file are not a majority), None when the oracle CAN speak.

    ⚠ This says a row DISAGREES WITH ITS FILE, not which side is right -- the majority describes the
    FILE, and whether the row belongs to the file is exactly what is in question.  Pure.
    """
    if kind_verdict_value != 'UNLOOKUPABLE':
        return None
    return 'INTERNAL' if majority_is_ev else 'THIN'


def by_owner(ledger):
    """src files claiming MORE THAN ONE oracle compiland, split by the oracle kind column.

    Returns a list of (src, majority, maj_n, minority, rows, kind_verdict, majority_is_evidence).
    """
    from audit_owner_field import oracle_compilands
    oracle = oracle_compilands()
    maps = oracle_kinds()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    byfile = collections.defaultdict(list)
    for k, v in st.items():
        if not k.startswith('0x'):
            continue
        src = (v.get('src') or '').strip()
        if not src:
            continue
        c = compiland((v.get('owner') or '').strip())
        if c and c in oracle:
            byfile[src].append((int(k.split('#')[0], 16), k, c, v))
    res = []
    for src in sorted(byfile):
        rows = byfile[src]
        cnt = collections.Counter(c for _a, _k, c, _v in rows)
        if len(cnt) < 2:
            continue
        maj, majn = cnt.most_common(1)[0]
        for c, n in cnt.most_common()[1:]:
            sel = sorted(r for r in rows if r[2] == c)
            kinds = [kind_of(r[3].get('ps2_name') or r[3].get('name') or '', maps) for r in sel]
            res.append((src, maj, majn, c, sel, kind_verdict(kinds),
                        majority_is_evidence(majn, n)))
    return res


def classify(spans, names=None, maps=None, addrlists=None):
    """(multi, big, stray, comdat).  A cluster of >= BIG rows that is ENTIRELY (func,multidef) is
    COMDAT PLACEMENT: it is pulled out of `big` before MULTI-OBJ is decided."""
    own = dict(zip([tuple(s) for s in spans], addrlists)) if addrlists else {}
    big = sorted([s for s in spans if s[2] >= BIG])
    comdat = []
    if names is not None:
        keep = []
        for s in big:
            ks = span_kinds(s[0], s[1], names, maps, own.get(tuple(s)))
            if is_comdat_placement(ks):
                comdat.append(s)
            else:
                keep.append(s)
        big = keep
    multi = len(big) >= 2 and any(b[0] - a[1] > FAR for a, b in zip(big, big[1:]))
    stray = [s for s in spans if s[2] < BIG]
    return multi, big, stray, comdat


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--comdat-place', action='store_true', dest='comdat_place',
                    help="place each unresolved (func,multidef) row by TU marker + neighbours")
    ap.add_argument('--invented-owner', action='store_true', dest='invented_owner',
                    help="rows whose `owner` names no oracle compiland, split by the KIND column")
    ap.add_argument('--unnamed', action='store_true',
                    help="src files whose basename resolves to no oracle compiland, bucketed")
    ap.add_argument('--by-name', action='store_true', dest='by_name',
                    help="rows whose attested compiland differs from the one their FILE is named for")
    ap.add_argument('--by-owner', action='store_true', dest='by_owner',
                    help='src files claiming more than one oracle compiland (no distance rule)')
    ap.add_argument('--src-vs-owner', action='store_true', dest='src_vs_owner',
                    help="rows whose OWN `src` file and OWN `owner` name different compilands")
    ap.add_argument('--wall', help='PC address: the TU markers bracketing it, and what they decide')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()
    if args.comdat_place:
        rs = comdat_place(args.ledger)
        ok = [r for r in rs if r[2]]
        out('unresolved (func,multidef) rows: %d ; placed by address: %d' % (len(rs), len(ok)))
        out('')
        for k, ow, verdict, why, mk, gap, b, ab in rs:
            out('%s  owner=%s' % (k, ow[:46]))
            out('     verdict : %s' % (verdict or 'NONE -- ' + why))
            if verdict:
                out('     why     : %s' % why)
            out('     marker  : %s gap 0x%s ; neighbours %s | %s'
                % (mk, ('%x' % gap) if gap is not None else '?', b, ab))
        return 0

    if args.wall:
        target = int(args.wall, 16)
        lo, lo_c, hi, hi_c, inside, verdict, c = wall(args.ledger, target)
        out('target 0x%08x' % target)
        out('   marker BELOW : %s -> opens %s' % ('0x%08x' % lo if lo is not None else '(none)', lo_c))
        out('   marker ABOVE : %s -> opens %s' % ('0x%08x' % hi if hi is not None else '(none)', hi_c))
        out('   bodies inside the wall: %d' % len(inside))
        for a, k, v, att in inside:
            mark = '  <== TARGET' if a == target else ''
            out('      %s %-13s att=%-22s src=%-30s %s%s'
                % (k, v.get('state'), str(sorted(att) if att else '-')[:22],
                   str(v.get('src') or '-')[:30],
                   str(v.get('ps2_name') or v.get('name') or '(unnamed)')[:30], mark))
        out('')
        out('   VERDICT: %s%s' % (verdict, (' -> ' + c) if c else ''))
        out('')
        out('! PLACED places a body, it does NOT name it.  SPLIT means the wall spans a boundary the')
        out('! marker set cannot see.  MARKER-ONLY is CORROBORATION, never a verdict on its own.')
        return 0

    if args.src_vs_owner:
        rows, buckets = src_vs_owner(args.ledger)
        out('every rowed function, its `src` compiland vs its own `owner`:')
        for kk in sorted(buckets, key=lambda x: -buckets[x]):
            out('   %-58s %5d' % (kk, buckets[kk]))
        out('')
        order = ['ORACLE-SILENT', 'ORACLE BACKS OWNER', 'ORACLE BACKS SRC', 'THIRD', 'COMDAT']
        for cls in order:
            sel = [r for r in rows if r[5] == cls]
            if not sel:
                continue
            tag = {'ORACLE-SILENT': 'NO OTHER INSTRUMENT SEES THESE -- both fields are ours and '
                                    'the oracle cannot adjudicate',
                   'ORACLE BACKS OWNER': 'the oracle backs `owner`, so `src` is wrong '
                                         '(--by-name sees these too)',
                   'ORACLE BACKS SRC': 'the oracle backs `src`, so `owner` is wrong',
                   'THIRD': 'the oracle names a compiland that is NEITHER field.s',
                   'COMDAT': '(func,multidef) -- NOT a defect: `owner` may name the CLASS HOME '
                             'while the body sits elsewhere (t1257)'}[cls]
            out('%s: %d -- %s' % (cls, len(sel), tag))
            for k, src, sc, ow, oc, _v, nm in sel:
                out('     %s  %s' % (k, (nm or '(unnamed body)')[:56]))
                out('          src   %-42s -> %s' % (src, sc))
                out('          owner %-42s -> %s' % (ow[:42], oc))
            out('')
        out('⚠ A ROW HERE IS A DISAGREEMENT, NOT A WINNER. `owner` answers three questions '
            '(t1257); resolve each row on its own evidence and never normalise one field onto the '
            'other.'.replace(u'⚠', '!'))
        return 0

    if args.invented_owner:
        act, hedge, vals = invented_owner(args.ledger)
        empty = sum(1 for k, ow, tgt, v in act + hedge if not ow)
        out('distinct `owner` values that resolve to NO oracle compiland: %d' % len(vals))
        out('   plus rows whose `owner` is EMPTY, which is the same blind spot: %d listed below'
            % empty)
        out('   (that is a POPULATION, not a defect count -- most are licensed PC-only coinages)')
        out('')
        out('ACTIONABLE -- (func,global), so the oracle decides the row outright: %d' % len(act))
        for k, ow, tgt, v in act:
            out('     %s  %-44s -> %-28s %s'
                % (k, ow[:44], tgt, (v.get('ps2_name') or v.get('name') or '?')[:38]))
        out('')
        out('HEDGE -- (func,multidef): a COMDAT placement, the attestation CANNOT overwrite ours: %d'
            % len(hedge))
        for k, ow, tgt, v in hedge:
            out('     %s  %-44s (ps2 put a copy in %s)' % (k, ow[:44], tgt))
        return 0

    if args.unnamed:
        b, n, missing = unnamed_files(args.ledger)
        tot = sum(len(v) for v in b.values())
        out('src files whose basename resolves to NO oracle compiland: %d' % n)
        out('   of those whose rows attest exactly ONE compiland: %d' % tot)
        out('')
        TITLES = [('RENAME', 'A RENAME CANDIDATE -- BOTH assertions pass: target unclaimed, no row '
                             'of it outside, named rows a thick majority'),
                  ('THIN', 'B TOO THIN TO JUDGE -- <3 named rows, or named rows a MINORITY'),
                  ('CLAIMED', 'C TARGET ALREADY CLAIMED -- a MERGE or a deliberate split'),
                  ('PARTIAL', 'D THE FILE IS ONLY PART OF THE COMPILAND -- rows of the target live '
                              'OUTSIDE it, so the name would be a half-truth that RESOLVES'),
                  ('PC-ONLY TWIN', 'E NOT A RENAME QUESTION AT ALL -- the file is DECLARED a PC-only '
                                   'twin of the target, so no evidence can ever make it that '
                                   'compiland. Its oracle-named rows are EXPECTED, not defects'),
                  ('DISSENT', 'F A THICK MAJORITY WITH A DISSENTING MINORITY -- these were INVISIBLE '
                              'before t1296 (the sweep dropped any file whose rows attested >1 '
                              'compiland). READ THE MINORITY ROWS: they are the work, not the '
                              'rename. Once the misfiled row moves, the file becomes an ordinary '
                              'unanimous candidate')]
        for key, title in TITLES:
            rs = b.get(key, [])
            out('%s: %d' % (title, len(rs)))
            for s, nr, nn, tgt, who in sorted(rs, key=lambda r: -r[2]):
                extra = ('  already: ' + ', '.join(who)) if who else ''
                out('     %-42s %2d/%-2d named  -> %s%s' % (s, nn, nr, tgt, extra))
            out('')
        out('src paths that resolve to a compiland but are NOT ON DISK (they claim nothing): %d'
            % len(missing))
        for s, c in missing:
            out('     %-42s would claim %s' % (s, c))
        return 0

    if args.by_name:
        rws, named, unnamed = by_name(args.ledger)
        g = [r for r in rws if r[4] == 'global']
        m = [r for r in rws if r[4] == 'multidef']
        u = [r for r in rws if r[4] == 'unknown-kind']
        out('src files whose NAME resolves to exactly one oracle compiland: %d' % named)
        out('src files whose name does NOT (PC-only, our own splits, or ambiguous): %d' % len(unnamed))
        out('')
        out('rows whose ATTESTED compiland differs from the compiland their FILE is named for: %d'
            % len(rws))
        out('   (func,global)   %d   <- ACTIONABLE, per ROW' % len(g))
        out('   (func,multidef) %d   <- placed COMDAT copies, not a filing defect' % len(m))
        out('   NO KIND TAG    %d   <- attributed by the ADDRESS-LESS section, which carries no'
            % len(u))
        out('                        kind: attributable but NOT classifiable. NOT actionable.')
        out('')
        for src, own, k, att, _kind, v in sorted(g, key=lambda r: (r[1], r[2])):
            out('   %s  %-13s g=%-5s %-40s file=%-22s -> %s'
                % (k, v.get('state'), bool(v.get('golden')),
                   (v.get('ps2_name') or v.get('name') or '?')[:40], own[:22], ', '.join(att)))
        out('')
        # ASCII ONLY IN PRINTED OUTPUT: this console is cp1252, so a non-ASCII character raises
        # UnicodeEncodeError inside out().  Docstrings may carry them; print lines may not.
        out('  (!) SILENT for the %d unnamed files -- use --by-owner for those.' % len(unnamed))
        return 0

    if args.by_owner:
        r = by_owner(args.ledger)
        files = sorted({x[0] for x in r})
        tal = collections.Counter(x[5] for x in r)
        out('src files claiming MORE THAN ONE oracle compiland: %d' % len(files))
        out('  minority (file, compiland) pairs by oracle kind: %s' % dict(tal))
        out('')
        out('  ACTIONABLE -- an OUT-OF-LINE body compiled into another compiland\'s file:')
        n = 0
        for src, maj, majn, c, sel, kv, ok in r:
            if kv != 'OUT-OF-LINE':
                continue
            tag = '' if ok else '   <-- UNDECIDED-MAJORITY (%d vs %d): READ, do not fold' \
                % (majn, len(sel))
            out('   %-42s majority %s x%d%s' % (src[:42], maj[:26], majn, tag))
            for a, k, _c, v in sel:
                n += 1
                out('        %s %-13s golden=%-5s %-26s %s'
                    % (k, v.get('state'), bool(v.get('golden')), c[:26],
                       (v.get('ps2_name') or v.get('name') or '?')[:46]))
        out('   -> %d row(s)' % n)
        out('')
        out('  MINORITY OF ITS OWN FILE -- the oracle is SILENT, so the kind column cannot judge')
        out('  it, but disagreeing with N file-mates NEEDS NO ORACLE (t1273):')
        m = 0
        for src, maj, majn, c, sel, kv, ok in r:
            if internal_minority(kv, ok) != 'INTERNAL':
                continue
            out('   %-42s majority %s x%d' % (src[:42], maj[:26], majn))
            for a, k, _c, v in sel:
                m += 1
                out('        %s %-13s golden=%-5s owner=%-24s %s'
                    % (k, v.get('state'), bool(v.get('golden')), c[:24],
                       (v.get('ps2_name') or v.get('name') or '(unnamed body)')[:40]))
        out('   -> %d row(s) disagreeing with a majority that IS evidence' % m)
        thin = sum(1 for x in r if internal_minority(x[5], x[6]) == 'THIN')
        out('   (%d more oracle-silent minorities sit in files too small or too split to judge)' % thin)
        out('')
        out('  A (func,multidef) minority is a header inline the linker placed here and is NOT a')
        out('  filing defect.  ! A MINORITY-OF-ITS-FILE row is a DISAGREEMENT, NOT A VERDICT: the')
        out('  majority describes the FILE, and whether the row belongs to the file is the question.')
        return 0
    rows, res, caddrs = clusters(args.ledger)
    names = names_by_addr(args.ledger)
    maps = oracle_kinds()
    fmaps = oracle_found_in()
    out('rows carrying a compiland: %d over %d compilands' % (len(rows), len(res)))

    multi, strayonly, comdatonly = [], 0, []
    for c, spans in res.items():
        if len(spans) == 1:
            continue
        m, big, stray, comdat = classify(spans, names, maps, caddrs[c])
        if m:
            multi.append((c, big, stray, comdat))
        else:
            strayonly += 1
            if comdat:
                comdatonly.append((c, comdat))
    out('  compilands in ONE cluster                                 : %d'
        % sum(1 for s in res.values() if len(s) == 1))
    out('  compilands split only by SMALL STRAYS (benign COMDAT)     : %d' % strayonly)
    out('  MULTI-OBJ: >=2 clusters of >=%d rows, >0x%x apart          : %d'
        % (BIG, FAR, len(multi)))
    multi.sort(key=lambda x: -sum(n for _l, _h, n in x[1]))
    ncollapse = 0
    for c, big, stray, comdat in multi:
        own = dict(zip([tuple(s) for s in res[c]], caddrs[c]))
        cl = [span_compilands(own[tuple(s)], names, fmaps) for s in big]
        collapsed = owner_collapse(cl)
        if collapsed:
            ncollapse += 1
        out('   %-40s %s%s%s'
            % (c, ' | '.join('0x%08x..0x%08x x%d' % s for s in big),
               ('   + %d stray row(s)' % sum(s[2] for s in stray)) if stray else '',
               '   <-- OWNER COLLAPSE' if collapsed else ''))
        if collapsed:
            for s, cs in zip(big, cl):
                out('        0x%08x..0x%08x x%-3d LR2.MAP says: %s'
                    % (s[0], s[1], s[2], ', '.join(sorted(cs)) or '(no attested symbol)'))
            out('        Two compilands wearing ONE `owner` string -- not one compiland in two '
                '.objs. The MULTI-OBJ verdict on this row is FALSE until the owners are split.')
        for s in comdat:
            out('        + COMDAT PLACEMENT 0x%08x..0x%08x x%d (all (func,multidef); '
                'not an .obj contribution)' % s)
    if comdatonly:
        out('  NOT MULTI-OBJ after all -- the extra cluster is COMDAT PLACEMENT: %d'
            % len(comdatonly))
        for c, comdat in comdatonly:
            out('   %-40s %s' % (c, ' | '.join('0x%08x..0x%08x x%d' % s for s in comdat)))

    # --- the ACTIONABLE half: cluster by `src`, which is what one-.obj-one-src is about ---
    st = json.loads(open(args.ledger, 'rb').read().decode('latin-1'))['functions']
    srows = []
    for k, v in st.items():
        if not k.startswith('0x'):
            continue
        sp = (v.get('src') or '').strip()
        if sp:
            srows.append((int(k.split('#')[0], 16), sp, bool(v.get('golden')),
                          (v.get('owner') or '').strip()))
    srows.sort()
    sby = collections.defaultdict(list)
    for i, (_a, sp, _g, _o) in enumerate(srows):
        sby[sp].append(i)
    out('')
    out('SRC FILES spanning more than one .obj cluster  (rows with a src: %d over %d files)'
        % (len(srows), len(sby)))
    nbad = 0
    nmixed = 0
    ncomdat = 0
    mixedfiles = []
    comdatsrc = []
    for sp, idx in sorted(sby.items()):
        cl = [[idx[0]]]
        for p2, q in zip(idx, idx[1:]):
            if q == p2 + 1:
                cl[-1].append(q)
            else:
                cl.append([q])
        spans = [(srows[g[0]][0], srows[g[-1]][0], len(g), sum(1 for j in g if srows[j][2]))
                 for g in cl]
        cmps = [set(compiland(srows[j][3]) for j in g if compiland(srows[j][3])) for g in cl]
        kinds = [[kind_of(names.get(srows[j][0], ''), maps) for j in g] for g in cl]
        allbig = [(x, c, kk) for x, c, kk in zip(spans, cmps, kinds) if x[2] >= BIG]
        scomdat = [x for x, _c, kk in allbig if is_comdat_placement(kk)]
        keep = [(x, c) for x, c, kk in allbig if not is_comdat_placement(kk)]
        big = sorted([x for x, _c in keep])
        cmps = [c for _x, c in sorted(keep)]
        if len(big) >= 2 and any(b[0] - a[1] > FAR for a, b in zip(big, big[1:])):
            nbad += 1
            sets = cmps
            mixed = is_mixed(sets)
            if mixed:
                nmixed += 1
                mixedfiles.append(sp)
            out('   %-44s %s   %s' % (sp[:44],
                                      ' | '.join('0x%08x..0x%08x x%d (g%d)' % x for x in big),
                                      'MIXED-CLASS' if mixed else 'ordering debt'))
            for x, c in sorted(zip(big, [s for s in sets]), key=lambda z: z[0][0]):
                out('        0x%08x..0x%08x x%-3d  %s' % (x[0], x[1], x[2], ', '.join(sorted(c))))
            for x in scomdat:
                out('        + COMDAT PLACEMENT 0x%08x..0x%08x x%d (all (func,multidef))' % x[:3])
        elif scomdat:
            ncomdat += 1
            comdatsrc.append((sp, scomdat))
    out('   %d such file(s), of which %d MIXED-CLASS.' % (nbad, nmixed))
    if comdatsrc:
        out('   NOT split after all -- the extra cluster is COMDAT PLACEMENT: %d file(s)' % ncomdat)
        for sp, cc in comdatsrc:
            out('   %-44s %s' % (sp[:44], ' | '.join('0x%08x..0x%08x x%d' % x[:3] for x in cc)))
        out('   A cluster of bodies that are ALL (func,multidef) is a block of COMDAT copies the')
        out('   linker placed here, not a second .obj contribution -- so the file is not split and')
        out('   its FUNCTION ORDER can still match the OG.')
    out('   ordering debt: the clusters share an oracle compiland, so this is ONE class the linker '
        'split across two .objs -- EVERY GOLDEN STILL PASSES (verify_tu matches by CONTENT, '
        'audit_bytematch BY ADDRESS) but FUNCTION ORDER in the file cannot match the OG.')
    out('   MIXED-CLASS: the clusters name DISJOINT oracle compilands, so the file holds two '
        'UNRELATED classes and one of the two filings is simply WRONG.  A different, worse defect '
        '-- and a green golden cannot see it (t539: a golden validates the COMPOSITION of your '
        'names, not any one).  %s' % (mixedfiles or 'none'))

    if not args.control:
        return 0
    out('')
    out('CONTROLS (t1227)')
    nw = res.get('Network.cpp')
    big = sorted([s for s in nw if s[2] >= 2]) if nw else []
    p1 = bool(nw) and [s[2] for s in big] == [27, 7]
    out('  POSITIVE: Network.cpp comes back as 27 + 7                 %s  (%s)'
        % ('PASS' if p1 else 'FAIL', [s[2] for s in big] if big else None))
    cb = res.get('Car Builder.cpp')
    p2 = cb is not None and not classify(cb, names, maps, caddrs['Car Builder.cpp'])[0]
    out('  NEGATIVE: Car Builder.cpp is NOT called MULTI-OBJ          %s  (raw clusters %s)'
        % ('PASS' if p2 else 'FAIL', [s[2] for s in cb] if cb else None))
    p3 = strayonly > 0
    out('  the SMALL-STRAY class is non-empty, so the filter does work %s  (%d)'
        % ('PASS' if p3 else 'FAIL', strayonly))
    # is_mixed on SYNTHETIC input -- a control that reads the live ledger stops firing the moment
    # the defect it names is repaired, and then it proves nothing (t1230).
    p4 = is_mixed([{'Menu.cpp'}, {'Bonusgame AI.cpp'}])
    out('  POSITIVE: two disjoint compilands are MIXED-CLASS           %s' % ('PASS' if p4 else 'FAIL'))
    p5 = not is_mixed([{'Camera.cpp'}, {'Camera.cpp'}])
    out('  NEGATIVE: one compiland split in two is NOT MIXED-CLASS     %s' % ('PASS' if p5 else 'FAIL'))
    p6 = not is_mixed([{'Menu.cpp'}, set()])
    out('  NEGATIVE: a cluster with no compiland cannot testify        %s' % ('PASS' if p6 else 'FAIL'))
    p7 = not is_mixed([{'A.cpp', 'B.cpp'}, {'B.cpp'}])
    out('  NEGATIVE: an OVERLAP (god object + stray) is not MIXED      %s' % ('PASS' if p7 else 'FAIL'))
    # is_comdat_placement, on SYNTHETIC kind sets
    p8 = is_comdat_placement([{'multidef'}] * 10)
    out('  POSITIVE: an all-multidef cluster is COMDAT PLACEMENT       %s' % ('PASS' if p8 else 'FAIL'))
    p9 = not is_comdat_placement([{'global'}, {'global'}])
    out('  NEGATIVE: an all-global cluster is a real .obj contribution %s' % ('PASS' if p9 else 'FAIL'))
    p10 = not is_comdat_placement([{'multidef'}, None])
    out('  NEGATIVE: one body with no oracle symbol -> NOT comdat      %s' % ('PASS' if p10 else 'FAIL'))
    p11 = not is_comdat_placement([])
    out('  NEGATIVE: an empty cluster is not COMDAT PLACEMENT          %s' % ('PASS' if p11 else 'FAIL'))
    # owner_collapse, on SYNTHETIC attested-compiland sets
    p12 = owner_collapse([{'PS2 Lighting.cpp'}, {'Lighting.cpp'}])
    out('  POSITIVE: two disjoint ATTESTED compilands are an OWNER COLLAPSE %s'
        % ('PASS' if p12 else 'FAIL'))
    p13 = not owner_collapse([{'Network.cpp'}, {'Network.cpp'}])
    out('  NEGATIVE: one attested compiland twice is a real two-.obj split %s'
        % ('PASS' if p13 else 'FAIL'))
    p14 = not owner_collapse([{'Lighting.cpp'}, set()])
    out('  NEGATIVE: a cluster with no attested symbol cannot testify   %s'
        % ('PASS' if p14 else 'FAIL'))
    # --- t1247: compiland_of_filename, on a SYNTHETIC oracle set ---
    ORC = set(['AI System.cpp', 'scFile Write.cpp', 'Lighting.cpp', 'PS2 Lighting.cpp',
               'Dust Puffs.cpp'])
    p20 = compiland_of_filename('src/ai/AISystem.cpp', ORC) == 'AI System.cpp'
    out('  POSITIVE: AISystem.cpp names AI System.cpp (spaces ignored)     %s'
        % ('PASS' if p20 else 'FAIL'))
    p21 = compiland_of_filename('src/scfilewrite/scFileWrite.cpp', ORC) == 'scFile Write.cpp'
    out('  POSITIVE: scFileWrite.cpp names scFile Write.cpp (case ignored) %s'
        % ('PASS' if p21 else 'FAIL'))
    p22 = compiland_of_filename('src/lighting/Lighting.cpp', ORC) == 'Lighting.cpp'
    out('  POSITIVE: the EXTENSION is stripped on BOTH sides               %s  (the t1247 zero)'
        % ('PASS' if p22 else 'FAIL'))
    p23 = compiland_of_filename('src/battle/BattleManager.cpp', ORC) is None
    out('  NEGATIVE: a name matching no compiland says nothing             %s'
        % ('PASS' if p23 else 'FAIL'))
    p24 = compiland_of_filename('src/x/PS2Lighting.cpp', ORC) == 'PS2 Lighting.cpp'
    out('  POSITIVE: PS2Lighting.cpp names PS2 Lighting.cpp, not Lighting  %s'
        % ('PASS' if p24 else 'FAIL'))
    p25 = compiland_of_filename('src/x/x.cpp', set(['x.cpp', 'X.cpp'])) is None
    out('  NEGATIVE: an AMBIGUOUS name says nothing rather than guessing   %s'
        % ('PASS' if p25 else 'FAIL'))
    # t1247: by_owner keys rows on compiland(v['owner']).  Pin what that key CANNOT resolve, so the
    # blind spot the docstring quotes stays a measured claim rather than a remembered one.
    p26 = compiland('cObject (AI System.cpp view)') == ''
    out('  NEGATIVE: the `(X.cpp view)` owner form keys to NOTHING          %s  (by_owner blind spot)'
        % ('PASS' if p26 else 'FAIL'))
    p27 = compiland('cObjectList (Object Control.cpp)') == 'Object Control.cpp'
    out('  POSITIVE: the ordinary `cClass (X.cpp)` owner form DOES key      %s'
        % ('PASS' if p27 else 'FAIL'))
    # --- t1250: rename_bucket, pure, on synthetic numbers ---
    # t1255: an EMPTY owner must reach the same gate as an unkeyable one.
    ORC3 = set(['Game Control.cpp'])
    p50 = owner_is_invented('', ['Game Control.cpp'], set(['global']), ORC3) == 'ACTIONABLE'
    out('  POSITIVE: an EMPTY owner over a (func,global) row is ACTIONABLE %s  (70 rows were hidden)'
        % ('PASS' if p50 else 'FAIL'))
    p51 = owner_is_invented('', ['Game Control.cpp'], set(['multidef']), ORC3) == 'HEDGE'
    out('  POSITIVE: an EMPTY owner over a COMDAT is still only a HEDGE    %s'
        % ('PASS' if p51 else 'FAIL'))
    p52 = owner_is_invented('', [], set(), ORC3) is None
    out('  NEGATIVE: an EMPTY owner the oracle cannot name stays empty     %s'
        % ('PASS' if p52 else 'FAIL'))

    # --- t1254: comdat_verdict, pure, on synthetic neighbours ---
    p45 = comdat_verdict('Load World.cpp', 'Load World.cpp', 'Load World.cpp', 0x40, True)[0] \
        == 'Load World.cpp'
    out('  POSITIVE: both neighbours + the marker agree -> a verdict       %s'
        % ('PASS' if p45 else 'FAIL'))
    p46 = comdat_verdict('Models.cpp', 'Models.cpp', 'Render Object.cpp', 0x1c90, False)[0] \
        == 'Models.cpp'
    out('  POSITIVE: agreeing neighbours beat a marker that is NOT the head %s  (0x004a8ed0)'
        % ('PASS' if p46 else 'FAIL'))
    p47 = comdat_verdict('A.cpp', 'B.cpp', 'A.cpp', 0x10, True)[0] is None
    out('  NEGATIVE: neighbours that DISAGREE decide nothing               %s'
        % ('PASS' if p47 else 'FAIL'))
    p49 = 'READ THIS ONE' in comdat_verdict('A.cpp', 'A.cpp', 'B.cpp', 0x20, True)[1]
    out('  POSITIVE: a marker that IS the head and disagrees is flagged    %s'
        % ('PASS' if p49 else 'FAIL'))
    # --- t1257: owner_reading, pure ---
    p59 = owner_reading('A.cpp', 'A.cpp', 'A.cpp') == 'BOTH'
    out('  POSITIVE: all three agreeing is BOTH, not a convention signal  %s  (203 rows)'
        % ('PASS' if p59 else 'FAIL'))
    p60 = owner_reading('Lego Car.cpp', 'Lego Car.cpp', 'Lego Mech Racer.cpp') == 'ATTESTATION'
    out('  POSITIVE: owner == found-in only -> ATTESTATION                %s  (0x00445f10)'
        % ('PASS' if p60 else 'FAIL'))
    p61 = owner_reading('Load World.cpp', 'Memory.cpp', 'Load World.cpp') == 'PLACEMENT'
    out('  POSITIVE: owner == the PC .obj only -> PLACEMENT               %s  (0x0049a6f0)'
        % ('PASS' if p61 else 'FAIL'))
    p62 = owner_reading('Lego Wheel.cpp', 'Lego Car.cpp', 'Lego Wheel.cpp') == 'PLACEMENT'
    out('  BOUNDARY: CLASS HOME is only distinguishable when it is NEITHER %s'
        % ('PASS' if p62 else 'FAIL'))
    p63 = owner_reading('Waveforms.cpp', 'Laser.cpp', 'Sound Engine.cpp') == 'OTHER'
    out('  POSITIVE: neither placement -> OTHER, usually the CLASS HOME   %s  (0x0047aed0)'
        % ('PASS' if p63 else 'FAIL'))
    p64 = owner_reading(None, 'A.cpp', 'A.cpp') is None
    out('  NEGATIVE: an unresolvable owner answers no question at all     %s'
        % ('PASS' if p64 else 'FAIL'))

    # t1256: a TU marker is a WALL, so a bounded side is not a disagreement
    p53 = comdat_verdict('cFlare.cpp', None, 'cFlare.cpp', 0x380, True)[0] == 'cFlare.cpp'
    out('  POSITIVE: one side walled by a marker, other agrees -> verdict  %s  (0x0043c8d0)'
        % ('PASS' if p53 else 'FAIL'))
    p54 = comdat_verdict('A.cpp', None, 'B.cpp', 0x10, True)[0] is None
    out('  NEGATIVE: one walled side and a DISAGREEING marker decides none %s'
        % ('PASS' if p54 else 'FAIL'))
    p55 = comdat_verdict(None, None, 'A.cpp', 0x10, True)[0] is None
    out('  NEGATIVE: walled on BOTH sides, nothing can testify             %s'
        % ('PASS' if p55 else 'FAIL'))
    # t1256: marker_is_head -- an intervening foreign attestation proves an unrowed head
    p56 = marker_is_head('Hotspots.cpp', ['CDF MiniFigs.cpp', 'cFlare.cpp']) is False
    out('  POSITIVE: a foreign attestation IN the gap unseats the marker   %s  (0x0043c6e0)'
        % ('PASS' if p56 else 'FAIL'))
    p57 = marker_is_head('A.cpp', ['A.cpp', None, 'A.cpp']) is True
    out('  NEGATIVE: same-compiland and unnamed rows do NOT unseat it      %s'
        % ('PASS' if p57 else 'FAIL'))
    p58 = marker_is_head(None, []) is False
    out('  NEGATIVE: no marker at all is not a head                        %s'
        % ('PASS' if p58 else 'FAIL'))

    # t1253: compiland() must key a .c compiland, and must NOT key an archive member.
    p42 = compiland('PS2 Play Movie.c') == 'PS2 Play Movie.c'
    out('  POSITIVE: a `.c` compiland keys to itself                       %s  (197 were invisible)'
        % ('PASS' if p42 else 'FAIL'))
    p43 = compiland('LIBC.A memcpy.o/') == '' and compiland('crt0.s') == ''
    out('  NEGATIVE: PS2 archive members and .s stay UNKEYED               %s'
        % ('PASS' if p43 else 'FAIL'))
    p44 = compiland('cVideoInterface (PS2 Play Movie.c)') == 'PS2 Play Movie.c'
    out('  POSITIVE: the `cClass (X.c)` form keys too                      %s'
        % ('PASS' if p44 else 'FAIL'))

    # --- t1253: owner_is_invented, pure, on a synthetic oracle set ---
    ORC2 = set(['Load World.cpp', 'Explosion Effects.cpp'])
    p37 = owner_is_invented('Explosions.cpp', ['Explosion Effects.cpp'], set(['global']), ORC2) \
        == 'ACTIONABLE'
    out('  POSITIVE: an invented owner over a (func,global) row is ACTIONABLE %s'
        % ('PASS' if p37 else 'FAIL'))
    p38 = owner_is_invented('cApplication (Application.cpp)', ['Load World.cpp'],
                            set(['multidef']), ORC2) == 'HEDGE'
    out('  NEGATIVE: a (func,multidef) attestation is a PLACEMENT, not a fix %s'
        % ('PASS' if p38 else 'FAIL'))
    p39 = owner_is_invented('Load World.cpp', ['Explosion Effects.cpp'], set(['global']), ORC2) is None
    out('  NEGATIVE: an owner that ALREADY resolves is not in the vein     %s'
        % ('PASS' if p39 else 'FAIL'))
    p40 = owner_is_invented('DirectInput.cpp', [], set(), ORC2) is None
    out('  NEGATIVE: a PC-only coinage the oracle cannot name is LICENSED  %s'
        % ('PASS' if p40 else 'FAIL'))
    p41 = owner_is_invented('x.cpp', ['A.cpp', 'B.cpp'], set(['global']), ORC2) is None
    out('  NEGATIVE: an AMBIGUOUS attestation decides nothing              %s'
        % ('PASS' if p41 else 'FAIL'))

    # t1251: the claimant list reaching rename_bucket must already be disk-filtered.  These pin the
    # CONTRACT (an empty list is unclaimed) plus the real helper's behaviour on a synthetic tree.
    _ents = {'src/effects': [], 'src/menu': ['Menu.cpp'], 'src/gone': None}
    _ls2 = lambda d: _ents.get(d, [])
    from audit_src_spelling import disk_verdict as _dv
    p33 = _dv('src/effects/ExplosionEffects.cpp', _ls2)[0] == 'NO SUCH FILE'
    out('  POSITIVE: a src path whose dir exists but file does not = PLAN %s'
        % ('PASS' if p33 else 'FAIL'))
    p34 = _dv('src/menu/Menu.cpp', _ls2)[0] == 'exact'
    out('  POSITIVE: a real claimant reads back as exact                  %s'
        % ('PASS' if p34 else 'FAIL'))
    p35 = _dv('src/gone/Gone.cpp', _ls2)[0] == 'NO SUCH DIR'
    out('  POSITIVE: a missing DIRECTORY is a plan too                    %s'
        % ('PASS' if p35 else 'FAIL'))
    p36 = rename_bucket(24, 24, []) == 'RENAME' and rename_bucket(24, 24, ['x']) == 'CLAIMED'
    out('  CONTRACT: dropping a non-existent claimant flips CLAIMED->RENAME %s'
        % ('PASS' if p36 else 'FAIL'))
    # --- t1267: assertion 2 -- rows of the target living OUTSIDE the file ---
    p65 = rename_bucket(25, 22, [], ['src/brick/BrickBuilder.cpp']) == 'PARTIAL'
    out('  POSITIVE: rows of the target OUTSIDE the file -> PARTIAL        %s  (CarBuilderManager)'
        % ('PASS' if p65 else 'FAIL'))
    p66 = rename_bucket(22, 17, [], []) == 'RENAME'
    out('  POSITIVE: none outside and unclaimed is still a RENAME          %s  (PartitionerList)'
        % ('PASS' if p66 else 'FAIL'))
    p67 = rename_bucket(9, 9, ['src/x/X.cpp'], ['src/y/Y.cpp']) == 'CLAIMED'
    out('  BOUNDARY: CLAIMED outranks PARTIAL -- a claimant IS an outsider %s'
        % ('PASS' if p67 else 'FAIL'))
    p68 = rename_bucket(58, 1, [], ['src/z/Z.cpp']) == 'PARTIAL'
    out('  BOUNDARY: PARTIAL outranks THIN -- wrong SCOPE beats thin count %s'
        % ('PASS' if p68 else 'FAIL'))
    p69 = rename_bucket(23, 23, []) == 'RENAME'
    out('  NEGATIVE: the default keeps the pre-t1267 answer for 3 args     %s'
        % ('PASS' if p69 else 'FAIL'))
    p28 = rename_bucket(23, 23, []) == 'RENAME'
    out('  POSITIVE: 23 of 23 named, target unclaimed, is a RENAME          %s'
        % ('PASS' if p28 else 'FAIL'))
    p29 = rename_bucket(58, 1, []) == 'THIN'
    out('  NEGATIVE: 1 named of 58 is TOO THIN, not a rename                %s  (src/render)'
        % ('PASS' if p29 else 'FAIL'))
    p30 = rename_bucket(1, 1, ['src/menu/Menu.cpp']) == 'CLAIMED'
    out('  NEGATIVE: a CLAIMED target outranks the thinness test            %s  (our own splits)'
        % ('PASS' if p30 else 'FAIL'))
    p31 = rename_bucket(2, 2, []) == 'THIN'
    out('  NEGATIVE: 2 named rows is below the floor even if unanimous      %s'
        % ('PASS' if p31 else 'FAIL'))
    p32 = rename_bucket(9, 5, []) == 'RENAME' and rename_bucket(9, 4, []) == 'THIN'
    out('  BOUNDARY: the MINORITY test is strict -- 5/9 renames, 4/9 thin   %s'
        % ('PASS' if p32 else 'FAIL'))
    p16 = majority_is_evidence(25, 1)
    out('  POSITIVE: 25 vs 1 is a majority worth reading as one            %s'
        % ('PASS' if p16 else 'FAIL'))
    p17 = not majority_is_evidence(2, 1)
    out('  NEGATIVE: 2 vs 1 is NOT a majority verdict                      %s'
        % ('PASS' if p17 else 'FAIL'))
    p18 = not majority_is_evidence(1, 1)
    out('  NEGATIVE: 1 vs 1 has no majority at all                         %s'
        % ('PASS' if p18 else 'FAIL'))
    p19 = not majority_is_evidence(3, 2)
    out('  NEGATIVE: a margin of one is not a majority either              %s'
        % ('PASS' if p19 else 'FAIL'))
    p15b = owner_collapse([{'PS2 L.cpp'}, {'L.cpp'}, {'L.cpp'}])
    out('  POSITIVE: 3 clusters, ONE of them foreign, is still a collapse %s'
        % ('PASS' if p15b else 'FAIL'))
    p15c = is_mixed([{'A.cpp'}, {'A.cpp'}, {'B.cpp'}])
    out('  POSITIVE: 3 clusters, ONE foreign, is still MIXED-CLASS      %s'
        % ('PASS' if p15c else 'FAIL'))
    p15 = not owner_collapse([set(), set()])
    out('  NEGATIVE: two PC-only clusters cannot testify either         %s'
        % ('PASS' if p15 else 'FAIL'))
    # src_owner_verdict on SYNTHETIC input (t1272).  Each control names the breakage it catches
    # (t1236); all five would have been silent before this tick because nothing compared the fields.
    # catches: a rename that repoints `src` and leaves `owner` on the near-miss twin (t1258 did).
    p70 = src_owner_verdict('PS2 Lighting.cpp', 'Lighting.cpp', None, None) == 'ORACLE-SILENT'
    out('  POSITIVE: near-miss twins in one row, oracle silent          %s' % ('PASS' if p70 else 'FAIL'))
    # catches: a classifier that calls every disagreement a defect, ignoring the COMDAT reading.
    p71 = src_owner_verdict('A.cpp', 'B.cpp', set(['B.cpp']), set(['multidef'])) == 'COMDAT'
    out('  NEGATIVE: a multidef disagreement is NOT a defect (t1257)    %s' % ('PASS' if p71 else 'FAIL'))
    # catches: firing on rows where only one field resolves -- those belong to OTHER modes.
    p72 = (src_owner_verdict(None, 'B.cpp', None, None) is None
           and src_owner_verdict('A.cpp', None, None, None) is None
           and src_owner_verdict('A.cpp', 'A.cpp', None, None) is None)
    out('  NEGATIVE: agreement or a missing side is not a disagreement  %s' % ('PASS' if p72 else 'FAIL'))
    # catches: reporting a disagreement the ORACLE already adjudicates as if it were invisible.
    p73 = (src_owner_verdict('A.cpp', 'B.cpp', set(['B.cpp']), set(['global'])) == 'ORACLE BACKS OWNER'
           and src_owner_verdict('A.cpp', 'B.cpp', set(['A.cpp']), set(['global'])) == 'ORACLE BACKS SRC')
    out('  POSITIVE: the oracle adjudicates when it can name the symbol %s' % ('PASS' if p73 else 'FAIL'))
    # catches: collapsing a three-way disagreement into "one of the two fields is right".
    p74 = src_owner_verdict('A.cpp', 'B.cpp', set(['C.cpp']), set(['global'])) == 'THIRD'
    out('  POSITIVE: an attestation naming NEITHER field is its own class %s' % ('PASS' if p74 else 'FAIL'))
    # catches: the t1244 shape -- an empty attestation set read as "the oracle agrees with src".
    p75 = src_owner_verdict('A.cpp', 'B.cpp', set(), set(['global'])) == 'ORACLE-SILENT'
    out('  NEGATIVE: an EMPTY attestation is SILENCE, not agreement     %s' % ('PASS' if p75 else 'FAIL'))
    # internal_minority on SYNTHETIC input (t1273).
    # catches: the live defect -- an oracle-silent minority of 1 against 8, counted and never shown.
    p76 = internal_minority('UNLOOKUPABLE', majority_is_evidence(8, 1)) == 'INTERNAL'
    out('  POSITIVE: 1 against 8 file-mates is judgeable without the oracle %s' % ('PASS' if p76 else 'FAIL'))
    # catches: promoting a 2-vs-1 three-row file into a verdict (t1237).
    p77 = internal_minority('UNLOOKUPABLE', majority_is_evidence(2, 1)) == 'THIN'
    out('  NEGATIVE: 2 against 1 is THIN, not an internal minority      %s' % ('PASS' if p77 else 'FAIL'))
    # catches: stealing rows the KIND column can already judge, or re-judging a COMDAT (t1257).
    p78 = (internal_minority('OUT-OF-LINE', True) is None
           and internal_minority('COMDAT', True) is None)
    out('  NEGATIVE: a minority the oracle CAN judge is not this class  %s' % ('PASS' if p78 else 'FAIL'))
    # voting_attestations on SYNTHETIC input (t1298). The defect was LIVE and the rule already
    # existed in comdat_place.side() -- one sweep knew it, its sibling did not.
    A1, B1 = set(['A.cpp']), set(['B.cpp'])
    GLOB, MULTI = set(['global']), set(['multidef'])
    # catches: the exact live shape -- a COMDAT dissenting against the neighbours that place it.
    p110 = voting_attestations([A1, B1, A1], [GLOB, MULTI, GLOB]) == [A1, None, A1]
    out('  POSITIVE: a (func,multidef) attestation does not vote         %s' % ('PASS' if p110 else 'FAIL'))
    # catches: the trap that actually bit -- a SHORTENED parallel array misaligns every caller
    # that zips the result back against addresses (t1298's own blast script did exactly this).
    p110b = (len(voting_attestations([A1, B1, A1], [GLOB, MULTI, GLOB])) == 3
             and len(voting_attestations([B1, B1], [MULTI, MULTI])) == 2)
    out('  BOUNDARY: length is PRESERVED; a COMDAT is silenced, not cut %s' % ('PASS' if p110b else 'FAIL'))
    # catches: silently dropping a GLOBAL attestation, which would invent unanimity from nothing.
    p111 = voting_attestations([A1, B1, A1], [GLOB, GLOB, GLOB]) == [A1, B1, A1]
    out('  NEGATIVE: a real (func,global) dissent is NEVER dropped       %s' % ('PASS' if p111 else 'FAIL'))
    # catches: the compat hole -- no kinds supplied must mean the pre-t1298 behaviour, unchanged.
    p112 = voting_attestations([A1, B1], None) == [A1, B1]
    out('  BOUNDARY: without kinds the old behaviour is preserved        %s' % ('PASS' if p112 else 'FAIL'))
    # catches: a symbol carrying BOTH tags being treated as a pure COMDAT and silenced.
    p113 = voting_attestations([B1], [set(['multidef', 'global'])]) == [B1]
    out('  BOUNDARY: multidef+global still votes (not a pure COMDAT)     %s' % ('PASS' if p113 else 'FAIL'))
    # voting_attestations' AMBIGUITY rule (t1299). catches the live defect: ONE unresolved name
    # (`cRenderer::LoadMaterial` -> {Renderer.cpp, Textures.cpp}) vetoed a wall whose other 21
    # attested bodies agreed, because a multi-valued set was read as a DISSENT rather than a
    # NON-ANSWER.
    AMB = set(['A.cpp', 'B.cpp'])
    p120 = voting_attestations([A1, AMB, A1], None, 'A.cpp') == [A1, None, A1]
    out('  POSITIVE: an ambiguous set CONTAINING the candidate abstains %s' % ('PASS' if p120 else 'FAIL'))
    # catches: silencing a genuine disagreement by calling it "ambiguous" -- a set DISJOINT from the
    # candidate is a real dissent and must keep its vote.
    p121 = voting_attestations([A1, set(['B.cpp', 'C.cpp'])], None, 'A.cpp') == [A1, set(['B.cpp', 'C.cpp'])]
    out('  NEGATIVE: an ambiguous set DISJOINT from it still dissents  %s' % ('PASS' if p121 else 'FAIL'))
    # catches: the abstain rule firing when no candidate is supplied (every pre-t1299 caller).
    p122 = voting_attestations([A1, AMB], None, None) == [A1, AMB]
    out('  BOUNDARY: without a candidate, ambiguity is left alone      %s' % ('PASS' if p122 else 'FAIL'))
    # catches: the whole point -- 21 agreeing + 1 unresolved is not a SPLIT.
    p123 = (wall_verdict('A.cpp', [A1, AMB, A1]) == ('SPLIT', None)
            and wall_verdict('A.cpp', voting_attestations([A1, AMB, A1], None, 'A.cpp'))
            == ('PLACED', 'A.cpp'))
    out('  POSITIVE: one unresolved name no longer vetoes a wall       %s' % ('PASS' if p123 else 'FAIL'))
    # catches: turning a wall that should stay SPLIT into a PLACED once COMDATs are stripped --
    # stripping must not manufacture a verdict out of an all-COMDAT wall.
    p114 = wall_verdict('A.cpp', voting_attestations([B1, B1], [MULTI, MULTI])) == ('MARKER-ONLY', 'A.cpp')
    out('  BOUNDARY: an ALL-COMDAT wall falls back to MARKER-ONLY        %s' % ('PASS' if p114 else 'FAIL'))
    # catches: the whole point -- the live case becomes PLACED once the COMDAT stops voting.
    p115 = (wall_verdict('A.cpp', [A1, B1, A1]) == ('SPLIT', None)
            and wall_verdict('A.cpp', voting_attestations([A1, B1, A1], [GLOB, MULTI, GLOB]))
            == ('PLACED', 'A.cpp'))
    out('  POSITIVE: SPLIT -> PLACED once the COMDAT stops voting        %s' % ('PASS' if p115 else 'FAIL'))
    # misfiled_rows' exclusion predicate, stated as an INVARIANT over the live ledger (t1298):
    # every row the weighted sweep drops must be a pure COMDAT, and the weighted set must be a
    # strict subset of the unweighted one.  catches: an exclusion that quietly drops real dissent.
    try:
        # ⛔ NO LOCAL `from ... import oracle_kinds` HERE. main() is one long function, so a local
        # import binds the name for the WHOLE of it and every earlier use becomes an
        # UnboundLocalError -- the trap unnamed_files' docstring already records. Both names are
        # imported at module scope; use them.
        _km = oracle_kinds()
        _w = set(k for _s, _o, k, _a in misfiled_rows(LEDGER))
        _st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
        _bad = []
        for _k in _w:
            _nm = str(_st[_k].get('ps2_name') or _st[_k].get('name') or '')
            _ki = kind_of(_nm, _km) or set()
            if 'multidef' in _ki and 'global' not in _ki:
                _bad.append(_k)
        p116 = not _bad
    except Exception as _e:
        p116 = False
    out('  INVARIANT: no pure COMDAT survives the misfiled sweep         %s' % ('PASS' if p116 else 'FAIL'))
    # dissent_verdict on SYNTHETIC input (t1296).  The defect these catch was LIVE for the whole
    # campaign: `unnamed_files` dropped any file whose rows attested >1 compiland, so a file could
    # be vetoed out of the queue entirely by a SINGLE misfiled row.
    # catches: the exact live shape -- src/reverb/ReverbArea.cpp, 15 vs 1, invisible until t1296.
    p100 = dissent_verdict(15, 1) == 'DISSENT'
    out('  POSITIVE: 15 against 1 is a DISSENT, not an invisible file   %s' % ('PASS' if p100 else 'FAIL'))
    # catches: promoting an even or near-even split into "the majority is the file" (t1237's floor).
    p101 = (dissent_verdict(2, 1) == 'NO MAJORITY' and dissent_verdict(3, 2) == 'NO MAJORITY'
            and dissent_verdict(2, 2) == 'NO MAJORITY')
    out('  NEGATIVE: 2v1, 3v2 and 2v2 are NOT majorities                %s' % ('PASS' if p101 else 'FAIL'))
    # catches: a DISSENT silently graduating to RENAME -- the minority row is the work, not the
    # rename, and a verdict that said RENAME here would skip reading it (t1295's whole finding).
    p102 = dissent_verdict(15, 1) != 'RENAME' and rename_bucket(16, 15, [], []) == 'RENAME'
    out('  BOUNDARY: DISSENT is its own verdict, never RENAME           %s' % ('PASS' if p102 else 'FAIL'))
    # catches: the floor moving -- dissent must use the SAME majority rule as internal_minority.
    p103 = all(dissent_verdict(a, b) == ('DISSENT' if majority_is_evidence(a, b) else 'NO MAJORITY')
               for a, b in ((15, 1), (3, 1), (3, 2), (2, 1), (8, 1), (4, 2), (5, 3)))
    out('  BOUNDARY: one majority rule, shared with internal_minority   %s' % ('PASS' if p103 else 'FAIL'))
    # marker_owner_verdict on SYNTHETIC input (t1275).  The four DECLINE terms are the whole point:
    # the bare after-side rule is 92.6% and every miss is a near-miss pair at a TU boundary.
    A, B = 'src/x/A.cpp', 'A.cpp'
    p79 = marker_owner_verdict(0x10, A, A, set([B]), B) == ('OWNER', B)
    out('  POSITIVE: same file, +0x10, oracle agrees with the FILE        %s' % ('PASS' if p79 else 'FAIL'))
    # catches: the exact shape of all six live misses -- the next body is in a DIFFERENT file.
    p80 = marker_owner_verdict(0x10, A, 'src/y/B.cpp', set([B]), B)[0].startswith('DECLINE')
    out('  NEGATIVE: next body in ANOTHER file -> DECLINE                 %s' % ('PASS' if p80 else 'FAIL'))
    # catches: a marker with no src at all being read as agreeing with its neighbour.
    p81 = marker_owner_verdict(0x10, '', '', set([B]), B)[0].startswith('DECLINE')
    out('  NEGATIVE: a marker with NO src cannot satisfy the conjunction  %s' % ('PASS' if p81 else 'FAIL'))
    # catches: reaching past a gap big enough to hide another body (the t1275 0x10 proximity guard).
    p82 = marker_owner_verdict(0xe0, A, A, set([B]), B)[0].startswith('DECLINE')
    out('  NEGATIVE: a distant next body -> DECLINE (proximity guard)     %s' % ('PASS' if p82 else 'FAIL'))
    # catches: an EMPTY attestation read as agreement -- the t1244 shape, third place it can bite.
    p83 = (marker_owner_verdict(0x10, A, A, set(), B)[0].startswith('DECLINE')
           and marker_owner_verdict(0x10, A, A, set([B, 'C.cpp']), B)[0].startswith('DECLINE'))
    out('  NEGATIVE: silent or ambiguous attestation -> DECLINE           %s' % ('PASS' if p83 else 'FAIL'))
    # catches: banking a row where the oracle and the FILENAME point at DIFFERENT compilands.
    p84 = marker_owner_verdict(0x10, A, A, set(['Other.cpp']), B)[0].startswith('DECLINE')
    out('  NEGATIVE: oracle disagreeing with the FILE -> DECLINE          %s' % ('PASS' if p84 else 'FAIL'))
    # is_tu_marker SPELLINGS (t1285).  The literal `'2*PI' in name` test missed 36 of 218 markers.
    # catches: the live defect -- an under-detecting marker test makes every wall TOO WIDE.
    p90 = all(is_tu_marker({'name': n}) for n in (
        'UNNAMED shared-header constant 2*PI at PC 0x1',
        'UNNAMED load-time float constant 2 * PI = 6.28318548f',
        'UNNAMED load-time float constant 3.14159274f + 3.14159274f = 6.28318548f',
        'pi + pi'))
    out('  POSITIVE: all THREE marker spellings are recognised            %s' % ('PASS' if p90 else 'FAIL'))
    # catches: widening the test until ordinary bodies count as markers.
    p91 = not any(is_tu_marker({'name': n}) for n in (
        'cLegoWheel::PreventCollisionImpulse(cCollisionInfo*)', '', 'UNNAMED float 0.25f'))
    out('  NEGATIVE: an ordinary body is not a marker                     %s' % ('PASS' if p91 else 'FAIL'))
    # THE SHAPE SIGNAL (t1286).  19 rowed markers have NO NAME -- they are the ones this loop
    # PLACED, whose identity went into `owner` while the test read `name`.
    p99 = is_tu_marker({'name': '', 'pc_size': '0xf',
                        'match': '100% (byte-identical). 4 v 4 insns ... fadd st,st ...'})
    out('  POSITIVE: an UNNAMED 0xf body with the fadd shape IS a marker  %s' % ('PASS' if p99 else 'FAIL'))
    # catches: promoting SIZE alone -- 253 rows are 0xf and some are ordinary tiny functions.
    p100 = not is_tu_marker({'name': '', 'pc_size': '0xf', 'match': 'ordinary leaf, mov eax/ret'})
    out('  NEGATIVE: 0xf SIZE alone is not a marker                       %s' % ('PASS' if p100 else 'FAIL'))
    # catches: accepting the shape at any size, which would swallow bigger bodies that happen to
    # mention the instruction in their prose.
    p101 = not is_tu_marker({'name': '', 'pc_size': '0x42', 'match': 'uses fadd st,st internally'})
    out('  NEGATIVE: the shape at the WRONG SIZE is not a marker          %s' % ('PASS' if p101 else 'FAIL'))
    # wall_for: THE MARKER BELOW MUST BE THE NEAREST.  A compiland owning several markers is the
    # case t1275 measured and the one that would silently widen a wall past a real boundary.
    MK = [(0x1000, 'A.cpp'), (0x2000, 'A.cpp'), (0x2500, 'A.cpp'), (0x3000, 'B.cpp')]
    p92 = wall_for(0x2600, MK) == (0x2500, 'A.cpp', 0x3000, 'B.cpp')
    out('  POSITIVE: the NEAREST marker below wins, not the first         %s' % ('PASS' if p92 else 'FAIL'))
    p93 = wall_for(0x0500, MK) == (None, None, 0x1000, 'A.cpp')
    out('  NEGATIVE: below every marker -> no wall                        %s' % ('PASS' if p93 else 'FAIL'))
    # wall_verdict
    # catches THE t1286 REGRESSION: unanimity is satisfied by SILENCE, so a wall whose only attested
    # bodies sit at one end must NOT place a target at the other.  This is the term that turned
    # 0x004dfec0 from a correct SPLIT into a confident, wrong PLACED.
    p102 = wall_verdict('A.cpp', [set(['A.cpp']), None, None], bracketed=False)[0] == 'UNBRACKETED'
    out('  NEGATIVE: attestation only at ONE END does not place a target %s' % ('PASS' if p102 else 'FAIL'))
    p103 = wall_verdict('A.cpp', [set(['A.cpp'])], bracketed=True)[0] == 'PLACED'
    out('  POSITIVE: bracketed unanimous attestation still places        %s' % ('PASS' if p103 else 'FAIL'))
    p94 = wall_verdict('A.cpp', [set(['A.cpp']), None, set(['A.cpp'])]) == ('PLACED', 'A.cpp')
    out('  POSITIVE: unanimous attestation inside places the body         %s' % ('PASS' if p94 else 'FAIL'))
    # catches: calling a wall that spans a boundary a placement -- the whole hazard of a wide wall.
    p95 = wall_verdict('A.cpp', [set(['A.cpp']), set(['B.cpp'])])[0] == 'SPLIT'
    out('  NEGATIVE: a wall whose bodies disagree decides NOTHING         %s' % ('PASS' if p95 else 'FAIL'))
    # catches: promoting the marker alone to a verdict -- t1254 says it CORROBORATES.
    p96 = wall_verdict('A.cpp', [None, None])[0] == 'MARKER-ONLY'
    out('  NEGATIVE: nothing attested inside -> MARKER-ONLY, not PLACED   %s' % ('PASS' if p96 else 'FAIL'))
    # catches: trusting the marker over the bodies when they disagree.
    p97 = wall_verdict('A.cpp', [set(['B.cpp']), set(['B.cpp'])])[0] == 'SPLIT'
    out('  NEGATIVE: bodies unanimous AGAINST the marker -> SPLIT         %s' % ('PASS' if p97 else 'FAIL'))
    p98 = wall_verdict(None, [set(['A.cpp'])], lo_present=False)[0] == 'NO WALL'
    out('  NEGATIVE: no marker below -> NO WALL                           %s' % ('PASS' if p98 else 'FAIL'))
    # catches THE t1287 DEFECT: a marker whose owner does not resolve was DROPPED from the boundary
    # set, so the wall reached PAST a real boundary to the next nameable marker.
    p104 = wall_verdict(None, [set(['A.cpp'])], lo_present=True)[0] == 'MARKER-UNNAMED'
    out('  POSITIVE: a marker we cannot NAME is still a WALL              %s' % ('PASS' if p104 else 'FAIL'))
    p105 = wall_verdict(None, [set(['A.cpp'])], lo_present=True)[0] != 'NO WALL'
    out('  NEGATIVE: an unnameable marker is NOT "no wall"                %s' % ('PASS' if p105 else 'FAIL'))
    # catches: an unnameable marker being allowed to PLACE a body by borrowing the bodies' verdict.
    p106 = wall_verdict(None, [set(['A.cpp']), set(['A.cpp'])], lo_present=True)[1] is None
    out('  NEGATIVE: MARKER-UNNAMED names no compiland, even if unanimous %s' % ('PASS' if p106 else 'FAIL'))
    # declared_pc_only / the PC-ONLY TWIN bucket (t1277), on SYNTHETIC input.
    TW = 'src/render/Rendering.cpp (PC/DX8 backend twin of PS2 Rendering.cpp)'
    # catches: the live case -- a file the queue kept offering as a rename for the wrong reason.
    p85 = declared_pc_only([TW] * 44 + [''] * 14, 58)
    out('  POSITIVE: 44 of 58 rows declaring a PC twin IS a declaration  %s' % ('PASS' if p85 else 'FAIL'))
    # catches: one stray mention of "twin" in one row's prose being read as a file-level declaration.
    p86 = not declared_pc_only([TW] + [''] * 57, 58)
    out('  NEGATIVE: ONE row saying "twin" is not a declaration          %s' % ('PASS' if p86 else 'FAIL'))
    p87 = not declared_pc_only([''] * 58, 58)
    out('  NEGATIVE: no declaration at all -> False                      %s' % ('PASS' if p87 else 'FAIL'))
    # catches: the bucket ORDER -- a declared twin must not be reported as a RENAME CANDIDATE even
    # when every other term would pass, which is exactly the shape that produced the t1276 hand-off.
    p88 = rename_bucket(58, 40, [], (), True) == 'PC-ONLY TWIN'
    out('  POSITIVE: a declared twin outranks RENAME in the bucket order %s' % ('PASS' if p88 else 'FAIL'))
    p89 = rename_bucket(58, 40, [], (), False) == 'RENAME'
    out('  NEGATIVE: without the declaration the same file IS a rename   %s' % ('PASS' if p89 else 'FAIL'))
    ok = (p1 and p2 and p3 and p4 and p5 and p6 and p7 and p8 and p9 and p10 and p11
          and p12 and p13 and p14 and p15 and p15b and p15c
          and p16 and p17 and p18 and p19
          and p20 and p21 and p22 and p23 and p24 and p25
          and p26 and p27
          and p28 and p29 and p30 and p31 and p32
          and p33 and p34 and p35 and p36
          and p37 and p38 and p39 and p40 and p41
          and p42 and p43 and p44
          and p45 and p46 and p47 and p49
          and p53 and p54 and p55 and p56 and p57 and p58
          and p59 and p60 and p61 and p62 and p63 and p64
          and p50 and p51 and p52
          and p65 and p66 and p67 and p68 and p69
          and p70 and p71 and p72 and p73 and p74 and p75
          and p76 and p77 and p78
          and p79 and p80 and p81 and p82 and p83 and p84
          and p85 and p86 and p87 and p88 and p89
          and p90 and p91 and p92 and p93 and p94 and p95 and p96 and p97 and p98
          and p99 and p100 and p101 and p102 and p103
          and p104 and p105 and p106)
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
