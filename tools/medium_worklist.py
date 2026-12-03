#!/usr/bin/env python
"""medium_worklist.py - the MASS-PIVOT candidate queue: unmatched MEDIUM-bucket (129-512B) functions.

Coverage reads 33% by function COUNT but only ~7.7% by MASS; 64% of the remaining mass sits in
large+huge where almost nothing has ever byte-matched. The medium bucket is the band where mass
coverage can still move (see docs/ai/kickoff-mass-pivot-loop.md).

Sources the candidate pool from docs/evidence/_audit/ps2_name_proposals.json ("kept" rows carry a PC
address AND a proposed PS2 name) and drops anything already tracked in status.json. A row is also
dropped when `owner_vs_map()` MEASURES an owner-vs-LR2.MAP conflict. Nothing else is ever dropped on
a name token or an x87 COUNT: those are predictions, so they annotate and rank, they do not hide
(see owner_vs_map and docs/evidence/_audit/scr1-screen-adjudication-2026-10-17.md).

  python tools/medium_worklist.py                 # queue, easiest-first
  python tools/medium_worklist.py --top 10
  python tools/medium_worklist.py --json
  python tools/medium_worklist.py --stats         # progress of the pivot so far

UNIVERSE for --wide (2026-10-18, hk-coverage-denominator-ledger-nonvendor): it used to walk
function_census.json alone -- a FROZEN 2026-07-15 enumeration whose `size` is an ENTRY DELTA and which
lists 3,055 fewer row starts than status.json. It could not see 637 banked rows / 40,299 B, could not
propose the 2,402 IDENTIFIED rows / 230,752 B the ledger already knows, and banded a split span by its
stale delta. --wide now walks census(non-thunk) UNION every ledger row start (the shape
tools/worklist_mass.py already used) and excludes work by STATE via tools/ledger_vendor.py -- banked
(DONE/REIMPLEMENTED/DECOMPILED) or VENDORED -- instead of "any ledger row means tracked", which is what
hid the whole IDENTIFIED frontier. Sizes are the measured pc_size wherever a row exists.

NOTE: the "clean" look of a row means NOTHING. Always decompile the PC body AND the PS2 twin before
committing to a candidate -- float division, x87 compares and branchless sign-extension idioms are
floors and are only visible in the body.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV    # single source of truth for row states (stdlib-only)

AUD = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                   "docs", "evidence", "_audit")

# Owners whose remaining functions tend to be FP / DX8 / platform-flavoured: a PRIORITY hint that
# demotes a row in the queue, NEVER a filter.
#
# !! WHY IT IS NOT A FILTER (measured 2026-10-17,
# docs/evidence/_audit/scr1-screen-adjudication-2026-10-17.md). Used as `token in string` this list
# hit the word "render" INSIDE the CLASS name `cRenderer` / `cPS2Renderer` and silently hid 12
# already-oracle-named, un-attempted rows / 12,332 B from the large-band ladder. False-positive
# control: 0x004c6fe0 `cRenderer::RenderShadowTexture` -- LR2.MAP puts its symbol in Shadows.cpp and
# its ledger owner says `cRenderer (Shadows.cpp)`, i.e. owner and oracle AGREE, yet the old filter
# still flagged it. A name token measures nothing; owner_vs_map() is the measurement.
BAD_OWNER = ("render", "sound", "audio", "input", "network", "physics", "ps2 ", "dinput",
             "camera", "particle", "wheel", "collision", "terrain", "skeleton", "maths",
             "rigid", "spline", "anim", "videodec", "waveform")

_ORACLE = None          # lazily built (AS, AO, found-in maps, kind maps, compiland set)


def oracle_maps():
    """LR2.MAP's ownership + kind columns and its compiland set, from the CANONICAL parsers.

    tools/audit_src_spelling.py owns the map's `found in` / kind columns and tools/audit_owner_field.py
    owns the classifier that knows which `owner` spellings are a CLAIM and which are only a MENTION.
    Neither is re-implemented here: a second parser is a second chance to get a regex wrong, and this
    repo has been burned by exactly that. Parsed once per process.

    !! found-in maps and kind maps are DIFFERENT objects of the SAME shape. Feeding one to the other's
    lookup returns a compiland name where a kind belongs, and it looks perfectly plausible (observed
    while writing this: `kinds=['PS2 Renderer Setup.cpp']`). owner_vs_map() never mixes them.
    """
    global _ORACLE
    if _ORACLE is None:
        import sys
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import audit_owner_field as AO    # noqa: E402  (repo tooling, stdlib-only)
        import audit_src_spelling as AS   # noqa: E402
        found = AS.oracle_found_in()      # ADDRESSED `N] sym (func,kind) found in X` rows only
        kinds = AS.oracle_kinds()         # the KIND column ('global' / 'multidef' / 'local')
        comps = set()
        for m in found:
            for vals in m.values():
                comps.update(vals)
        _ORACLE = (AS, AO, found, kinds, comps)
    return _ORACLE


def owner_vs_map(owner, ps2_name):
    """(verdict, why) -- an ACTUAL comparison of the row's owner against LR2.MAP's compiland.

    MATCH        the owner field names an oracle compiland and LR2.MAP puts this row's oracle symbol
                 in it. Owner and oracle agree.
    DIVERGENT    the owner field names an oracle compiland and LR2.MAP puts the symbol in a DIFFERENT
                 one. A `(func,global)` symbol exists in exactly one compiland, so the two cannot both
                 be right: this is a MEASUREMENT, and the only verdict here allowed to remove a row.
    UNDECIDABLE  everything else: the owner names no compiland (a vtable-slot placeholder, a prose
                 note, empty), the oracle name has no addressed symbol, or the symbol is
                 header-defined (`multidef`), where `found in` names whichever copy the PS2 linker kept
                 and the PC copy may legitimately sit elsewhere (audit_owner_field t1236).

    !! UNDECIDABLE IS NOT DIVERGENCE. It says the PC compiland still needs attestation -- a piece of
    work, not a deferral ground. Hiding a row because its owner is unproven is how unattempted mass
    goes invisible: that is the 12,332 B this screen hid.
    """
    AS, AO, found, kinds, comps = oracle_maps()
    sym_comps = AS.compiland_of(ps2_name, found)
    if not sym_comps:
        return "UNDECIDABLE", "ps2_name resolves to no addressed LR2.MAP symbol"
    sym_kinds = AS.kind_of(ps2_name, kinds) or set()
    if "multidef" in sym_kinds:
        return "UNDECIDABLE", ("symbol is header-defined (multidef): `found in` is linker chance, "
                               "not PC placement")
    domain, claimed = AO.classify((owner or "").strip(), comps)[:2]
    if domain != "ORACLE" or not claimed:
        return "UNDECIDABLE", ("owner field names no oracle compiland (domain=%s): PC compiland "
                               "unattested" % domain)
    if claimed in sym_comps:
        return "MATCH", "owner %s is where LR2.MAP puts the symbol" % claimed
    return "DIVERGENT", "owner says %s, LR2.MAP `found in` says %s" % (
        claimed, "/".join(sorted(sym_comps)))

# Addresses proven NOT worth attempting, with the reason. Loop iterations append here rather than
# silently re-picking a known-bad row.
REJECTED = {
    0x406710: "float division + float compares (cBattleManager::UpdateBattleInfo)",
    0x424c80: "branchless CONCAT31 sign-extension (cNameEntry::HighlightActiveChars)",
    0x47ff90: "FP-reciprocal floor, on the historic DO-NOT-ATTEMPT list (cEventList::SetSpeed)",
    0x45ca30: "ptmf/multi-singleton floor (cCinematicOperator::InitializeShot)",
    0x423100: "float compares + float10 return (cMenuManager::GetMaxTrackNameWidth)",
    0x47c870: "LCG random step + float arithmetic (cScriptActor::SetNextExpression)",
    0x4bbf60: "eObjType(9)-by-value base ctor - documented floor, 4 precedents (cCheckPointSupervisor ctor)",
    0x483030: "distance-squared float arithmetic + float compare (cWeaponBloodhound::AttackTarget)",
    0x47efa0: "eObjType(7)-by-value base ctor (cEventList::cEventList)",
    0x417010: "float arithmetic in the per-row loop (cLeagueTracks::SetTrackStrings)",
    0x44aec0: "FP-saturated: divide + multiply + compares (cLegoRacer::UpdateShield)",
    0x47fb70: "415B, ~16 unidentified callees, nested branches - a dedicated Tier-2 fire, not a loop iteration (cEventList::DeActivate)",
    0x43dc40: "float compare (missed by the old exact-match FP filter; reverb area test)",
    0x451540: "float compare (missed by the old exact-match FP filter; minifig shield)",
    0x437970: "eObjType(9)-by-value base ctor",
    0x44d9e0: ("TIER-B IDENTIFICATION INCONCLUSIVE. Genuine standalone fn (RET+pad+prologue) and its body "
               "is EXACTLY the 4th/last loop of PS2 cBodypartManager::TrashAllTheThingsThatNeedTrashing "
               "(0x28d9e0) -- but that PS2 fn has FOUR loops (3 texture-unload + this model-delete), so "
               "the names do NOT correspond body-for-body. Ghidra finds no callers (undisassembled or "
               "vtable-dispatched). Blessing the PS2 name here would repeat the documented wrong-twin "
               "burn. Needs the caller resolved first."),
    0x4a1990: "SEH unwind frames + DeleteCriticalSection (CRT/Win32 dtor, no PS2 twin)",
    0x49dc10: ("COM middleware: E_POINTER/CRITICAL_SECTION/__alldiv. The Tier-B neighbour heuristic "
               "attributed it to LoadWorld.cpp -- the neighbour TU is a HINT, not an attribution."),
    0x48c880: "MI secondary-base vcall (this-0x58 adjust) - the documented cThePits floor, not flat-modelable",
    0x424bb0: ("PC-ONLY EXTRACTED HELPER: a char-append pulled out of cNameEntry::Update (1728B on PS2). "
               "No entry in cNameEntry's PS2 class listing corresponds to it -- declared-only if ever "
               "needed by a caller, never bless an invented name."),
    0x45f610: ("8-entry handler-registration table (CRYSTL/SHIELD/TRACKS/PORTAL) -- no matching PS2 "
               "name found; attributed to Ascii Parser.cpp by the neighbour heuristic, which is wrong."),
    0x4e89e0: "OUT-OF-SPAN mis-attribution (Physical Surface Properties PC cluster is ~0x4bxxxx); unidentified",
    0x4ab860: "census size 160 is an entry-delta; the real function is 39 BYTES (leaf, not medium)",
    0x446380: "census size 144 is an entry-delta; the real function is 39 BYTES (leaf, not medium)",
    0x40a540: "Win32 REGISTRY code (RegCreateKeyExA/RegQueryValueExA/RegSetValueExA) - PC-only, no PS2 twin",
    0x417640: ("Ghidra reports TEN 'unreachable block' warnings - the decompile is far smaller than the "
               "real 187B body, so the analysis cannot be trusted. TELL: unreachable-block warnings mean "
               "mis-analysis; skip rather than reconstruct from a partial view."),
    0x44dec0: "inlined-strcmp SCAN LOOP - screened out by the shape rule",
    0x4c5560: "String24 name SCAN LOOP - the shape that has floored 3/3; screened out by the shape rule",
    0x445240: ("Unidentifiable: signature (this, array, count) matches NO cCarShellManager method; likely "
               "a PC-only helper extracted from InitialiseObject (460B on PS2 vs 146B here). Ghidra finds "
               "no callers to confirm. Do not bless a name."),
    0x418fd0: "branchless masks (`-(uint)(x != 0)`, `(char)~byte & 1`) in a compare chain",
    0x4b6b30: "recursive pathfinding search - AI System.cpp's documented REIMPL mass",
    0x429580: "unidentifiable: Secondaries.cpp has NO free fns in the PS2 listing and 0 args defeats the ret-form test",
    # --- "*Props struct assembled through SCRATCH STACK SLOTS" floor family (iteration 39) ---------------
    # Every overlay/text CREATION site builds a properties struct on the stack and passes it by const ref to
    # cOverlayManager::GetOverlay (0x4b33b0) / GetTextString (0x4b3470). The OG frames MORE than the struct
    # and routes the float (and cBGRA) members through 1-2 scratch dwords -- `mov [esp+N],imm; mov reg,
    # [esp+N]; mov [dst],reg` -- while ints store directly. cDemoManager::StateActive 0x00406bb0 is the
    # banked precedent (38.0%, INVARIANT on all 5 backends; the sPoint value-temp hypothesis was tested and
    # scored WORSE). Treat the whole family as floored until that floor is cracked.
    0x478bf0: ("cEffectScreenFades::ScreenFade (270B) — props-struct-through-scratch-slots floor, same as "
               "the banked cDemoManager::StateActive 0x00406bb0. Listing confirms it: `mov [esp+0xc],"
               "0x3f800000; mov ecx,[esp+0xc]; mov [esp+0x2c],ecx` roundtrips plus a cBGRA built byte-by-"
               "byte in scratch and copied out as a dword, feeding cOverlayManager::GetOverlay."),
    # --- cCarBuilderManager / cCharacterBuilderManager SetUpLights twins (iteration 39) -------------------
    0x469920: ("cCarBuilderManager::SetUpLights (263B) — RULE 5. Both `ReturnLights` twins (0x00469a30 and "
               "0x00464bb0) are already banked STRENGTH-REDUCTION floors at ~82% on ALL backends, and "
               "SetUpLights is the same shape: two parallel induction pointers over a fixed global light "
               "table walked with NEGATIVE offsets (puVar3[-0xc]..puVar3[2], stride 0xf dwords) and bounded "
               "on an absolute end address. UNTRIED ANGLE for a future floor re-test: the two-pointer lever "
               "(derive the 2nd pointer FROM the 1st rather than independently) plus the literal-address "
               "table-walk lever -- neither appears in the ReturnLights notes."),
    0x464aa0: "cCharacterBuilderManager::SetUpLights (263B) — exact twin of 0x00469920; same rule-5 reject.",
    0x444370: ("TIER B, pre-named but REJECTED on two counts. (1) Ghidra reports TWO 'Removing unreachable "
               "block' warnings — the documented dead-code floor signal (rule 7), same class as "
               "cWeaponBloodhound::DeactivateWeapon 0x482380; the body is a run of `if ((f & N) != N) "
               "f |= N;` redundant tests that our VC6 is liable to fold. (2) NAME MISMATCH: "
               "include/LegoNormalRacer.h:28 carries it as cLegoNormalRacer::DisableCar, but the PS2 name "
               "is cLegoCar::DisableCar (0x002865c0, owner Lego Car.cpp) and PC 196B vs PS2 480B is a "
               "ratio of 0.41 — resolve the owning class before anyone attempts it."),
    0x4827c0: ("cWeaponBloodhound::CheckForTargettingChange (295B) — nested SEARCH loop over the racer list "
               "with a wrap counter and an early-exit on the first match (rule 6 scan-loop reject). Screened "
               "iteration 49."),
    0x4178a0: ("cLegoCheatDetector::ActivateCheat (304B) — 14-case switch with fallthrough groups "
               "({0,1}, {5..8}, {9..0xd}), gotos into a shared tail and a shared exit block: the documented "
               "'switch monster' reject (rule 1). Screened iteration 44."),
    0x4b66f0: ("cAISupervisor::RecurseDistToSection (251B) — RECURSIVE pathfinding descent; AI System.cpp's "
               "documented REIMPL mass, same family as the already-rejected 0x4b6b30."),
    0x4648c0: ("cCharacterBuilderManager::SetUpMiniFig (403B) — exact twin of cCarBuilderManager::SetUpMiniFig "
               "0x004697a0, which is a banked reg-alloc floor (four identical source clamps compiled four "
               "different ways across seven stack slots). Rule 5; noted at iteration 30, recorded here."),
    # --- batch-draw / *::RenderDirectly vein, fully screened 2026-07-29 (iteration 38). The clean members
    # are mined out; every rejection below adds PER-PARTICLE COLOUR MODULATION to the template (float scale
    # + fistp round + branchless CONCAT byte-packing of a BGRA). See the vein table in the RESUME kickoff.
    0x43bee0: ("batch-draw + per-particle colour modulation (384B, src/award/GoldenBrick.cpp): float "
               "multiply against a LAZILY-INITIALISED lookup table, `fistp` round, saturation clamp, then "
               "branchless CONCAT13/CONCAT12/CONCAT11 byte-packing of the result into the particle's BGRA "
               "@+0x1c. FP + branchless + lazy static init = three reject classes at once."),
    0x48b2e0: "batch-draw + FP arithmetic (352B, src/weapons/WeaponShockwave.cpp)",
    0x477f20: "batch-draw + FP arithmetic (176B, src/geyser/Geyser.cpp)",
    0x475900: ("batch-draw body (~336B, src/explosion) sitting in an UNDISASSEMBLED region -- Ghidra shows "
               "raw bytes, no decompile and no xrefs, and the preceding 0x004758d0 is a 46B thin Render "
               "that Ghidra MERGED with it. Documented low-ROI trap: do not name/bless without the oracle. "
               "Needs Ghidra auto-analysis of the region first."),
    # --- cLegoMiniFig ModeInit* vein (Minifigs.cpp), walked 2026-07-29 after ModeInitDriving 0x0044f960
    # and ModeInitCarBuilder 0x004503e0 both byte-matched FIRST TRY. The remaining medium members are all
    # FP/branchless. Vein yield: 2 byte-matched of 5 medium members. PC<->PS2 addresses resolved by the
    # 12-for-12 ordered mapping between TellMiniFigAboutCarHit and MakeTheMiniFigLookSomewhereInteresting.
    0x44fec0: ("cLegoMiniFig::ModeInitBuilder (417B) — FP arithmetic + an LCG random step: two "
               "GetRandomWrapper() calls each doing `state = state*a + c`, then the results converted to "
               "float and scaled (`(float)(...) - K) * S - B`). Same reject class as "
               "cScriptActor::SetNextExpression 0x47c870."),
    0x450300: ("cLegoMiniFig::SetNextBuilderAnim (219B) — float compare on entry, a float DIVISION "
               "(anim length / speed), and a branchless bool store `flag = (idx == 0)`. FP + branchless."),
    0x450c30: ("cLegoMiniFig::ModeInitStanding (221B) — branchless bit-set-from-bool: "
               "`f = (f ^ (uint)(x != 0)) & 1 ^ f`. Documented branchless-mask reject class."),
    0x4697a0: ("REG-ALLOC FLOOR by shape. cCarBuilderManager::SetUpMiniFig applies FOUR structurally "
               "IDENTICAL bounds clamps (`if (v < lo || v >= hi) v = lo`) to four values -- and the OG "
               "compiles each one DIFFERENTLY: #1 writes the result back to a stack slot, #2 and #3 use "
               "a register diamond with a `jmp` join, #4 is inverted (jge) with the in-range value "
               "loaded from a slot. Seven stack slots for four values + four bounds, and one value is "
               "stored to TWO slots ([esp+0x34] and [esp+0x24]). Four different codegen forms for one "
               "source form is spill-decision variance, not a source shape. Its twin "
               "cCharacterBuilderManager::SetUpMiniFig 0x4648c0 (403B) is the same function, so treat "
               "that one as rejected too unless this class of floor is ever cracked."),
    0x417d40: ("DEAD-CODE FLOOR (toolchain-diff class, same as cTGABitmap::ReleaseBitmap 0x4f59c0 and "
               "cWeaponBloodhound::DeactivateWeapon 0x482380). cMenuBox::Initialise decompiles as 29 "
               "flat immediate field stores -- ideal on paper -- but the OG ALSO writes an 8-byte stack "
               "temp NINE times (`mov [esp],eax; mov [esp+4],eax` pairs, interleaved with the real "
               "stores) and never reads it. Retail VC6 emitted those dead stores; our vendored VC6 DCEs "
               "them, so ours is ~18 instructions short no matter the source. Not reproducible from "
               "clean C. NOTE: the flat-store decompile did NOT reveal this -- only the LISTING did. "
               "For a suspiciously flat candidate, check the listing before implementing."),
    0x496f00: ("TIER-2 FIRE, not a loop iteration (same call as 0x47fb70). cBonusGameManager::Begin is "
               "386B with ~12 unidentified callees, a vcall, a 0x1f-byte stack string buffer, and a "
               "function-local static with an atexit registration (the DAT_006ff500 guard bit + "
               "FUN_00519f5e(&LAB_004038d0) `_$E1` pattern). Each of those is individually solved, but "
               "together they need a dedicated evidence run."),
    0x4309c0: ("SHAPE REJECT (rule 6). cHUD::UpdateLap is a decimal DIGIT FORMATTER: two nested loops "
               "doing `n %% 10` / `n / 10` (constant-division strength reduction), a leading-zero "
               "suppression `bool` carried across iterations, and a backward digit walk Ghidra could "
               "not even resolve (`register0x00000010`). Division-by-constant magic-number sequences "
               "plus a materialised bool plus nested loops is three floor risks at once."),
    0x434bc0: ("SCREENING RULE 5 (sibling already floored on the same shape). cOverlayTextureManager::"
               "LoadTextBoxTextures is a 37-store UV-table fill whose OG materialises each REUSED "
               "constant lazily in a register at its first use (eax=3f6a0a3d, edx=3f660a3d, "
               "ecx=3edc147b, eax=3dcfae14) interleaved with the immediate stores. Its sibling in the "
               "SAME file, LoadMouseCursorTextures 0x00437380, is a banked REIMPL floor (92.9%, "
               "INVARIANT base/sp5/pack/pack5/rtm) for exactly that constant-materialisation schedule: "
               "our VC6 hoists the `mov <reg>,<const>` pair to the top. Body/order fully mapped and the "
               "PS2 twin (0x00341960, 452B) corresponds 1:1, so this is reconstructable ANY TIME the "
               "constant-schedule floor is cracked -- but it is not a byte candidate today."),
    0x470000: ("Clean 135B allocate-and-fill, but NOT in Boulder Spitter.cpp's PS2 listing -- the "
               "neighbour heuristic mis-attributed it; it starts a different .obj. Needs its real owner "
               "resolved before it can be identified."),
}


def load(name):
    with open(os.path.join(AUD, name), encoding="utf-8") as fh:
        return json.load(fh)

# --- 2026-10-18 (hk-coverage-denominator-ledger-nonvendor): the --wide universe is LEDGER-DRIVEN.
# Every figure below names the universe it used, so a census denominator can never be mistaken for the
# ledger one. Evidence: docs/evidence/coverage/evidence-census-denominator-2026-10-18.md.
UNIVERSE = ("census non-thunk entries UNION every status.json ledger row start; size = measured pc_size "
            "where a row exists, else the census entry-delta")
UNIVERSE_STATS = {}     # filled by wide_candidates(); printed verbatim by main() -- never hand-typed


def norm_addr(k):
    '''Address key -> int. 910 of 6,281 status.json keys lack the 0x prefix; split("#")[0] is kept as
    defensive insurance even though the 2 compound keys were retired 2026-10-18.'''
    return int(str(k).split("#")[0], 16)


def _pc_size(row):
    '''Measured ledger extent as an int, or None if the row has no parseable pc_size (a hex STRING).'''
    try:
        return int(str(row.get("pc_size") or "").strip(), 16)
    except (ValueError, AttributeError):
        return None


def universe_rows():
    '''Census(non-thunk) UNION every ledger row start, in address order. Returns (rows, stats).

    Each row is {"addr", "size", "measured", "row"} -- "size" is the measured pc_size whenever a ledger
    row exists (a census entry-delta is an UPPER BOUND, ~1.58x true by the census's own note), and
    "row" is that ledger row or None for a census entry the ledger does not list. `stats` reports the
    banked rows this universe can see: the census-blind ones are the population a census-only walk
    could not see, and therefore could not regress. A ledger row with no parseable pc_size is counted in
    rows_skipped_no_pc_size rather than silently dropped.
    '''
    status = load("status.json")["functions"]
    census = load("function_census.json")
    live, not_rows = {}, 0
    for k, v in status.items():
        if isinstance(v, dict):
            live[norm_addr(v.get("pc_addr") or k)] = v
        else:
            not_rows += 1
    out, seen = [], set()
    census_all, census_used = set(), 0
    for f in census["functions"]:
        census_all.add(norm_addr(f["addr"]))
        if f.get("thunk"):
            continue
        a = norm_addr(f["addr"])
        census_used += 1
        seen.add(a)
        lv = live.get(a)
        measured = _pc_size(lv or {})
        out.append({"addr": a, "size": measured if measured is not None else int(f.get("size") or 0),
                    "measured": measured is not None, "row": lv})
    added = added_mass = blocked = 0
    banked = banked_mass = blind = blind_mass = 0
    frontier = frontier_blind = 0
    largest_blind = None
    for a, lv in sorted(live.items()):
        st = str(lv.get("state") or "")
        if LV.is_covered(lv):
            banked += 1
            banked_mass += _pc_size(lv) or 0
        if st in ("IDENTIFIED", "UNKNOWN"):
            frontier += 1
        if a in seen:
            continue
        measured = _pc_size(lv)
        if measured is None:
            blocked += 1
            continue
        seen.add(a)
        out.append({"addr": a, "size": measured, "measured": True, "row": lv})
        added += 1
        added_mass += measured
        if a not in census_all:
            if st in ("DONE", "REIMPLEMENTED"):
                blind += 1
                blind_mass += measured
                if largest_blind is None or measured > largest_blind[1]:
                    largest_blind = (a, measured, st, lv.get("src") or lv.get("owner"))
            elif st in ("IDENTIFIED", "UNKNOWN"):
                frontier_blind += 1
    out.sort(key=lambda u: u["addr"])
    stats = {"universe": UNIVERSE, "universe_fns": len(out), "census_entries_used": census_used,
             "ledger_rows": len(live), "ledger_rows_added": added, "ledger_rows_added_mass": added_mass,
             "rows_skipped_no_pc_size": blocked, "status_entries_not_dicts": not_rows,
             "banked_rows_visible": banked, "banked_mass_visible": banked_mass,
             "banked_census_blind_fns": blind, "banked_census_blind_mass": blind_mass,
             "frontier_rows_visible": frontier, "frontier_census_blind_fns": frontier_blind,
             "largest_census_blind_banked": (None if largest_blind is None else
                                             {"addr": "0x%08x" % largest_blind[0],
                                              "size": largest_blind[1], "state": largest_blind[2],
                                              "src": largest_blind[3]})}
    return out, stats


def print_universe(stats):
    '''Report face for the --wide universe. Every number here is measured, never typed.'''
    print("UNIVERSE: %s" % stats["universe"])
    print("  census non-thunk entries %s + ledger row starts NO census entry lists %s (/ %s B) = %s fns"
          % (f'{stats["census_entries_used"]:,}', f'{stats["ledger_rows_added"]:,}',
             f'{stats["ledger_rows_added_mass"]:,}', f'{stats["universe_fns"]:,}'))
    print("  BANKED rows visible in this universe: %s fns / %s B, of which %s rows / %s B sit at "
          "addresses NO census entry lists (a census-only walk saw 0 of those); frontier rows visible "
          "%s, of which %s census-blind"
          % (f'{stats["banked_rows_visible"]:,}', f'{stats["banked_mass_visible"]:,}',
             f'{stats["banked_census_blind_fns"]:,}', f'{stats["banked_census_blind_mass"]:,}',
             f'{stats["frontier_rows_visible"]:,}', f'{stats["frontier_census_blind_fns"]:,}'))
    lb = stats["largest_census_blind_banked"]
    print("  largest census-blind BANKED row (regression assertion): %s"
          % ("(none)" if not lb else "%s %s 0x%x %s" % (lb["addr"], lb["state"], lb["size"], lb["src"])))
    if stats["rows_skipped_no_pc_size"] or stats["status_entries_not_dicts"]:
        print("  !! %d ledger rows skipped for NO parseable pc_size, %d status entries are not dicts -- "
              "the universe is short by exactly those"
              % (stats["rows_skipped_no_pc_size"], stats["status_entries_not_dicts"]))



def candidates():
    status = load("status.json")["functions"]
    # split('#') first: alias keys like '0x004a2360#sFileName' throw a bare int() (t1022).
    tracked = {int(a.split('#')[0], 16) for a in status}
    rows = []
    for r in load("ps2_name_proposals.json")["kept"]:
        addr = int(str(r["pc_addr"]), 16)
        size = r.get("pc_size") or 0
        if addr in tracked or addr in REJECTED or not (129 <= size <= 512):
            continue
        owner = str(r.get("owner") or "")
        name = str(r.get("proposed_ps2_name") or "")
        verdict, why_ = owner_vs_map(owner, name)
        if verdict == "DIVERGENT":
            continue        # measured owner-vs-oracle conflict -- the ONLY owner-based drop
        hint = [b for b in BAD_OWNER if b in owner.lower() or b in name.lower()]
        rows.append({"pc_addr": r["pc_addr"], "pc_size": size, "ps2_name": name,
                     "owner": owner, "conf": r.get("conf"),
                     "src_exists": _src_for(owner, status),
                     "owner_verdict": verdict, "owner_note": why_, "platform_hint": bool(hint)})
    # easiest-first: HIGH confidence, then FP/DX8-flavoured owners DEMOTED (never deleted), then an
    # already-open TU, then smallest
    rows.sort(key=lambda x: (x["conf"] != "HIGH", x["platform_hint"], not x["src_exists"],
                             x["pc_size"]))
    return rows


def _src_for(owner, status):
    """Is a src/ file already open for this owner? (an open TU means near-zero setup cost)"""
    for v in status.values():
        if v.get("owner") == owner and v.get("src"):
            return v["src"]
    return None


def stats():
    status = load("status.json")["functions"]
    done = floors = 0
    for v in status.values():
        note = (v.get("notes") or "")
        if "MASS-PIVOT" in note:
            if v.get("state") == "DONE":
                done += 1
            else:
                floors += 1
    return done, floors


# x87 mnemonics. Their PRESENCE is not automatically fatal (a bare fld/fstp pair is just a float copy
# and is byte-matchable via the float-local lever); it is x87 ARITHMETIC and COMPARES that floor.
#
# MATCHED AS PREFIXES, NOT EXACT NAMES. The first version used exact membership and therefore missed
# every popping/reversed/integer form -- fcomp, fcompp, fucompp, fmulp, faddp, fsubp, fsubr, fdivp,
# fdivr, ficom, fiadd... Two candidates it called "clean" (0x43dc40, 0x451540) both turned out to
# contain float compares. Under-rejecting is the dangerous direction: it spends a whole iteration.
FP_ARITH = ("fmul", "fdiv", "fadd", "fsub", "fcom", "fucom", "fsqrt", "fabs", "fchs", "fprem",
            "fpatan", "fsin", "fcos", "frndint", "fscale", "ftst", "fxam", "ficom", "fiadd",
            "fimul", "fisub", "fidiv", "fyl2x", "f2xm1", "fptan")


def _is_fp_arith(mnem):
    return any(mnem.startswith(p) for p in FP_ARITH)


# cObject's eObjType(int) constructor. A base ctor that takes the type tag BY VALUE is a documented
# GENUINE floor with 5+ banked precedents (0x403890, 0x496700, 0x45f9e0, 0x43b4e0 banked; 0x4bbf60,
# 0x47efa0, 0x437970, 0x46d540 rejected on sight): MSVC materialises the temp in a local and copies it,
# where the OG builds it in place in the outgoing arg slot. Detect it the same way as the FP scan
# instead of burning a decompile per candidate -- these ctors are a large slice of the medium bucket.
EOBJTYPE_CTOR = 0x00401410


def call_targets():
    """addr -> call target, for every direct `call <abs>` in the OG."""
    import sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import match_function_2 as M
    out = {}
    for ln in M.og_disasm_cached():
        mi = M.INSN.match(ln)
        if not mi:
            continue
        txt = mi.group(3).split()
        if txt[0].lower() == "call" and len(txt) > 1:
            try:
                out[int(mi.group(1), 16)] = int(txt[1], 16)
            except ValueError:
                pass
    return out


def fp_profile():
    """addr -> (n_fp_arith, n_fp_any), scanned from match_function_2's cached whole-exe disasm.

    Screening by decompiling one candidate at a time is the loop's bottleneck (7 of 7 rejected by
    hand in one iteration, all FP). This reads the OG bytes ONCE and pre-flags every candidate."""
    import sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import match_function_2 as M
    prof = {}
    for ln in M.og_disasm_cached():
        mi = M.INSN.match(ln)
        if not mi:
            continue
        mnem = mi.group(3).split()[0].lower()
        if mnem.startswith("f"):
            prof[int(mi.group(1), 16)] = (_is_fp_arith(mnem), True)
    return prof


def annotate_fp(rows):
    prof = fp_profile()
    hits = sorted(prof)
    import bisect
    for r in rows:
        lo = int(str(r["pc_addr"]), 16)
        hi = lo + r["pc_size"]
        i = bisect.bisect_left(hits, lo)
        arith = any_fp = 0
        while i < len(hits) and hits[i] < hi:
            a, b = prof[hits[i]]
            arith += a
            any_fp += b
            i += 1
        r["fp_arith"], r["fp_any"] = arith, any_fp
    return rows


def byval_ctor_sites():
    """Addresses of every `push ecx` immediately followed by `mov ecx,esp` in the OG.

    That two-instruction pair is MSVC reserving an outgoing ARGUMENT SLOT and constructing a class
    temporary IN PLACE in it, which is the signature of a CLASS-TYPE ARGUMENT PASSED BY VALUE with a
    non-trivial constructor. Every vendored VC6 backend instead builds the temp in a stack local and
    copies it into the slot, so these do not byte-match -- 6+ banked precedents.

    GENERALISED 2026-07-29 (iteration 33). This floor was previously detected only as `call 0x00401410`,
    i.e. cObject's eObjType(int) ctor specifically. cExplosionManager::Initiate 0x004741d0 hit exactly the
    same floor with a `cBGRA` temp and a completely different ctor address, proving the floor is about the
    BY-VALUE CLASS ARGUMENT, not about eObjType. Detecting the code shape catches every ctor; the old
    address check is kept as well because it also fires on the eObjType case where the pair is scheduled
    apart."""
    import sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import match_function_2 as M
    out = []
    prev_addr = None
    prev_push_ecx = False
    for ln in M.og_disasm_cached():
        mi = M.INSN.match(ln)
        if not mi:
            continue
        txt = " ".join(mi.group(3).split()).lower().replace(", ", ",")
        addr = int(mi.group(1), 16)
        if prev_push_ecx and txt == "mov ecx,esp":
            out.append(prev_addr)
        prev_push_ecx = (txt == "push ecx")
        prev_addr = addr
    return sorted(out)


def annotate_byval_ctor(rows):
    """Flag rows containing a construct-in-place-in-arg-slot sequence (see byval_ctor_sites)."""
    import bisect
    sites = byval_ctor_sites()
    for r in rows:
        lo = int(str(r["pc_addr"]), 16)
        hi = lo + r["pc_size"]
        i = bisect.bisect_left(sites, lo)
        r["byval_ctor"] = bool(i < len(sites) and sites[i] < hi)
    return rows


def seh_sites():
    """Addresses of every `fs:[0]` access in the OG -- the Win32 SEH exception-frame link.

    ADDED 2026-07-29 (iteration 62). A function that touches `fs:[0]` is inside an MSVC structured/C++
    exception frame: it pushes a handler, and the compiler threads an EH-STATE VARIABLE through the body
    (`local_4 = 5`, then `local_4._0_1_ = 2`, `1`, `0` ... as scopes close) so `__local_unwind` can run the
    right destructors. Reproducing that byte-for-byte needs the exact `/GX` setting, the exact number and
    NESTING of destructor scopes, and the exact order MSVC assigned the state numbers -- none of which the
    PS2 twin attests, because the PS2 build has no SEH at all. Treat as a hard REJECT for the mass-pivot.

    This is what let the whole 0x0049b000-0x0049d200 cluster through in iteration 62: 12 rows survived the
    FP and by-value-ctor screens, and the first two decompiles were both SEH frames with multi-vtable MI
    destructors. Rule 0b says fix the detector, so it is fixed here rather than listed as 12 REJECTEDs."""
    import sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import match_function_2 as M
    out = []
    for ln in M.og_disasm_cached():
        mi = M.INSN.match(ln)
        if not mi:
            continue
        if "fs:" in mi.group(3).lower():
            out.append(int(mi.group(1), 16))
    return sorted(out)


def annotate_seh(rows):
    """Flag rows whose OG range links a Win32 SEH frame via fs:[0] (see seh_sites)."""
    import bisect
    sites = seh_sites()
    for r in rows:
        lo = int(str(r["pc_addr"]), 16)
        hi = lo + r["pc_size"]
        i = bisect.bisect_left(sites, lo)
        r["seh"] = bool(i < len(sites) and sites[i] < hi)
    return rows


def annotate_eobjtype(rows):
    """Flag rows whose OG range contains a direct `call 0x00401410` (the eObjType-by-value base ctor).

    DETECTOR BUG FIXED 2026-07-29: this exclusion existed only inside wide_candidates(), so the Tier A
    `--fp` queue still listed eObjType ctors -- cHUD::cHUD 0x0042dfa0 (`FUN_00401410(9)` then the cObject
    base ctor) sat at the TOP of the FP-clean list and cost a screen. Rule 0b of the loop protocol says
    to fix the detector rather than append to REJECTED, so both tiers now share this scan."""
    import bisect
    calls = call_targets()
    call_at = sorted(calls)
    for r in rows:
        lo = int(str(r["pc_addr"]), 16)
        hi = lo + r["pc_size"]
        k = bisect.bisect_left(call_at, lo)
        hit = False
        while k < len(call_at) and call_at[k] < hi:
            if calls[call_at[k]] == EOBJTYPE_CTOR:
                hit = True
                break
            k += 1
        r["eobjtype"] = hit
    return rows


def wide_candidates(max_size=210):
    """TIER B: untracked medium-bucket fns with NO ps2_name proposal, FP-clean, size-ascending.

    The proposals pool covers only ~17% of the untracked medium bucket (137 of 817). Restricting the
    queue to it made the small end look exhausted when 166 FP-clean fns <=210B were simply never
    listed. These have no name yet, so each needs identifying: use ADDRESS ADJACENCY to the nearest
    tracked function to get the owning .obj/TU (one OG .obj is contiguous), then `ps2_query.py owner
    <that .cpp>` for candidate PS2 names and body-confirm against the PS2 twin before blessing."""

    # NOTE 2026-10-17 (hk-fix-worklist-divergent-owner-substring-screen): this pool is still FP-clean
    # BY DEFINITION, i.e. it hides on an x87 COUNT, which the rule the ladder now follows forbids.
    # Left alone on purpose: it is a differently-shaped, UNNAMED pool and flipping its predicate here
    # would move a denominator nobody asked about. Registered as a KNOWN remaining prediction-based
    # hide in the packet rather than quietly re-based.
    import bisect
    status = load("status.json")["functions"]
    # same alias-key strip as above (t1022)
    tracked = sorted(int(a.split('#')[0], 16) for a in status)
    by_addr = {int(a.split('#')[0], 16): v for a, v in status.items()}
    kept = {int(str(r["pc_addr"]), 16) for r in load("ps2_name_proposals.json")["kept"]}

    spans = {}
    for v in status.values():
        sp = v.get("src")
        if not sp:
            continue
        av = int(v["pc_addr"], 16)
        lo, hi = spans.get(sp, (av, av))
        spans[sp] = (min(lo, av), max(hi, av))

    prof = fp_profile()
    hits = sorted(prof)
    calls = call_targets()
    call_at = sorted(calls)

    rows = []
    universe, stats = universe_rows()
    UNIVERSE_STATS.clear()
    UNIVERSE_STATS.update(stats)

    rows = []
    for u in universe:
        a, sz, lv = u["addr"], u["size"], u["row"]
        if not (129 <= sz <= max_size) or a in kept or a in REJECTED:
            continue
        # The exclusion is by STATE, not by "a ledger row exists": LV.is_covered = banked work,
        # LV.is_vendor = third-party bookkeeping. The old `a in by_addr` called every IDENTIFIED row
        # "tracked", which is how 3,558 known-but-unbuilt rows (2,402 of them invisible to the census)
        # were hidden from the one queue whose whole job is to surface work that is not yet built.
        if lv is not None and (LV.is_covered(lv) or LV.is_vendor(lv)):
            continue
            continue
        i = bisect.bisect_left(hits, a)
        arith = 0
        while i < len(hits) and hits[i] < a + sz:
            arith += prof[hits[i]][0]
            i += 1
        if arith:
            continue
        k = bisect.bisect_left(call_at, a)
        eobj = False
        while k < len(call_at) and call_at[k] < a + sz:
            if calls[call_at[k]] == EOBJTYPE_CTOR:
                eobj = True
                break
            k += 1
        if eobj:
            continue
        j = bisect.bisect_left(tracked, a)
        nb = by_addr.get(tracked[j - 1]) if j else None
        own_src = (lv or {}).get("src")
        # Attribution: a LEDGER row already names its compiland, which beats any neighbour heuristic.
        # Only a census entry with no ledger row still needs the adjacent tracked fn to guess the TU.
        src = own_src or (nb or {}).get("src")
        attribution = "ledger" if own_src else "neighbour"
        # VALIDATE the attribution: the candidate must fall INSIDE that src's known PC address span.
        # One OG .obj is contiguous, so a candidate past the last tracked address of the TU is very
        # likely in the NEXT .obj and the neighbour is meaningless. Without this, the neighbour lands
        # on whatever happens to precede it: 0x49dc10 (COM middleware) was attributed to LoadWorld.cpp,
        # 0x470000 to Boulder Spitter.cpp, 0x4e89e0 to Physical Surface Properties.cpp -- all wrong,
        # and each cost a full screen. `in_span` False means IDENTIFY THE OWNER YOURSELF FIRST.
        span = spans.get(src)
        in_span = bool(span and span[0] <= a <= span[1])
        rows.append({"pc_addr": hex(a), "pc_size": sz, "state": (lv or {}).get("state") or "UNROWED",
                     "attribution": attribution, "neighbour_src": src, "in_span": in_span,
                     "neighbour": (lv or nb or {}).get("ps2_name")})
    rows.sort(key=lambda r: (not r["in_span"], not r["neighbour_src"], r["pc_size"]))
    return rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--stats", action="store_true")
    ap.add_argument("--fp", action="store_true",
                    help="annotate each row with its OG x87 count; FP-arithmetic rows are DEMOTED "
                         "and labelled, never hidden")
    ap.add_argument("--wide", action="store_true",
                    help="TIER B: FP-clean untracked medium fns with NO name proposal (needs identifying)")
    ap.add_argument("--max-size", type=int, default=210, help="size cap for --wide (default 210)")
    a = ap.parse_args()

    if a.wide:
        rows = wide_candidates(a.max_size)
        n_all = len(rows)
        rows = [r for r in annotate_seh(rows) if not r["seh"]]
        print_universe(UNIVERSE_STATS)

        print(f"{len(rows)} FP-clean UNNAMED medium candidates <= {a.max_size}B (Tier B); "
              f"{n_all - len(rows)} hidden as Win32 SEH frames (see seh_sites).")
        print("No PS2 name yet: identify via the nearest tracked neighbour's TU (one OG .obj is "
              "contiguous), then ps2_query that owner and BODY-confirm before blessing.\n")
        print(f"{'size':>5}  {'pc_addr':11} {'state':12} {'attrib':18}  owning / neighbour TU")
        for r in rows[:a.top]:
            flag = "OK " if r["in_span"] else "OUT"
            print(f"{r['pc_size']:5d}  {r['pc_addr']:11} {r['state']:12} {r['attribution']}/{flag} "
                  f"{r['neighbour_src'] or '-'}  <- {(r['neighbour'] or '?')[:40]}")
        return

    rows = candidates()
    if a.stats:
        d, f = stats()
        print(f"MASS-PIVOT so far: {d} byte-matched, {f} banked floors, {len(rows)} candidates left")
        return
    if a.fp:
        rows = annotate_byval_ctor(annotate_eobjtype(annotate_fp(rows)))
        # x87 is a floor-class PREDICTION, so it DEMOTES and LABELS instead of deleting: 195 of the
        # 2,076 byte-DONE rows in the ledger carry x87 arithmetic (max 42), so a nonzero count has
        # never been evidence of infeasibility. The by-value-ctor / eObjType tells DO stay a hide --
        # those are banked floors, i.e. a measurement over the OG bytes.
        clean = [r for r in rows if not (r["eobjtype"] or r["byval_ctor"])]
        hidden = len(rows) - len(clean)
        nfp = sum(1 for r in clean if r["fp_arith"])
        clean.sort(key=lambda r: (bool(r["fp_arith"]), r["pc_size"]))
        print(f"{len(rows)} candidates -> {len(clean)} after {hidden} by-value-ctor / eObjType tells "
              f"(banked floors, a measurement). {nfp} of the survivors carry x87 arithmetic: they "
              f"stay on the queue, labelled and listed last, because an x87 COUNT is a prediction.")
        print("A nonzero fp_any with zero fp_arith is fine: a bare fld/fstp is a float COPY "
              "(see the float-local lever).\n")
        print(f"{'size':>5}  {'pc_addr':11} {'x87':>4}  {'ps2_name':52}  owner vs MAP / open TU")
        for r in clean[:a.top]:
            print(f"{r['pc_size']:5d}  {r['pc_addr']:11} {r['fp_arith']:4}  {r['ps2_name'][:52]:52}  "
                  f"{r['owner_verdict']} {r['src_exists'] or '-'}")
        return
    if a.json:
        print(json.dumps(rows[:a.top], indent=2))
        return

    print(f"{len(rows)} unmatched MEDIUM-bucket (129-512B) candidates, easiest-first.")
    print("DECOMPILE the PC body AND the PS2 twin before committing -- the row tells you nothing.\n")
    print(f"{'size':>5}  {'pc_addr':11} {'conf':5} {'ps2_name':56}  owner / open TU")
    for r in rows[:a.top]:
        tu = r["src_exists"] or "(no src yet)"
        print(f"{r['pc_size']:5d}  {r['pc_addr']:11} {str(r['conf']):5} "
              f"{r['ps2_name'][:56]:56}  {r['owner'][:26]} | {tu}")


if __name__ == "__main__":
    main()
