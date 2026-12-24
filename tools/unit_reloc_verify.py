#!/usr/bin/env python3
"""unit_reloc_verify.py - controls for the relocation-field verifier in match_function_2.py.

Item hk-bytematch-verify-dir32-reloc-fields-by-addend (2026-10-18). The matcher now VERIFIES a
relocating operand by arithmetic -- linked(symbol) + addend == the imm32 the OG holds at that offset --
instead of masking it. A check that cannot fail is masking with extra steps, so this file is the
proof that it can:

  CONTROL 1 (six rows)   every DIR32 field of the six adjudicated STRICT rows (packets
                         docs/evidence/gate/evidence-strict-triage-{0..5}-*-2026-10-18.md) must come
                         out CLOSED against a named base source, with ZERO FAILED fields.
  CONTROL 2 (sabotage)   +4 written into one verified DIR32 addend of the .obj (a scratch COPY of the
                         object, never the cached build) must make the verifier FAIL, loudly, on the
                         perturbed field. Without this, control 1 proves nothing.
  CONTROL 3 (js/jns)     the `js`/`jns` masking-list defect (item
                         hk-match-fn2-jcc-missing-js-jns-false-strict) must NOT be absorbed here: the
                         JCC list is still incomplete, the `js` instruction carries no verified
                         relocation field, and if it folds at all it folds by the pre-existing
                         byte-identity rule, which is a different mechanism.

  CONTROL 6 (order)   a golden's verdict must NOT depend on which goldens were adjudicated BEFORE it
                      in the same process. `reloc_verify` used to carry a module-level cache of
                      peer-PROVEN bases keyed (obj md5, symbol), so a base proven while adjudicating
                      one golden could condemn a field on a later golden of the same .obj -- proof
                      state leaking across goldens. Three goldens of src/menu_items/MenuItems.cpp
                      (SliderSize.init, cSlider.SetMessageText, cSlider.SetSliderPosition) are
                      adjudicated in four preceding-context orders and the verdict AND the field
                      fingerprint must be IDENTICAL in all four.

  CONTROL 7 (conflict)  two admissible cross-function anchors of ONE symbol whose values
                      DISAGREE must fire `base_conflict`, and two AGREING ones must not.
                      cross_bases() used to break after the first appended value, which
                      made the test unreachable (so the census printed "bases disagree
                      0" the code could not produce), and the test counted a REPEAT, i.e.
                      agreement, under a "disagree" label. Each arm catches one half.
  CONTROL 9 (identity) a masked call whose callee lives in ANOTHER compiland used to be length-verified
                       only: the strict skeleton masks the operand and the byte layer skips those bytes,
                       so the same call aimed at a DIFFERENT OG function scored a clean PASS. The
                       fixture is the measured precedent, 0x00480cd0, whose call names a function
                       defined in src/camerashaker. GREEN closes it against the callee's proven
                       identity; BLIND shows the un-extended verifier cannot see it; RED writes the
                       WRONG function's displacement into a scratch COPY of the object and requires a
                       FAILED field while the byte layer still PASSes; QUIET requires that a callee out
                       of scope stays UNRESOLVED -- the arm must never invent a target.

  CONTROL 11 (literal addend) an addend that prints as a number (`Table[i - 1]` = `[edx*4-4]`) is closed only
                       when declared address + addend is retail's dword. A wrong index, an unknown or ambiguous
                       address and a displacement without a relocation must all still FAIL.

  CONTROL 13 (local static) the whole audit on FileSupportGeneric.cpp: _$E6 (`mov ecx,FileCat+2Ch`; `jmp ??1cFile`)
                       takes 0x004a2550 although the look-alike _$E2 reads as closer. An addend off by 4, another
                       data symbol, another jump target and a wrong, unknown or ambiguous address must be refused.

  CONTROL 8 (rel32)    a REL32 callee whose signature does not locate uniquely in retail
                      must be COUNTED (sig_ambiguous + rel32_ambiguous) and must stay
                      UNRESOLVED, never FAILED. The DIR32-only increment made every
                      published "signature ambiguous N" a half-population count.

Nothing here writes to the repo: the only files created are in the system temp dir.

  python tools/unit_reloc_verify.py
  python tools/unit_reloc_verify.py --only str5
  python tools/unit_reloc_verify.py --only tables
"""
from __future__ import annotations
import argparse, contextlib, io, json, os, shutil, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M

INC = [os.path.join(M.ROOT, "include")]
FLAGS = M.DEFAULT_FLAGS
SCRATCH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")   # noqa: only for ROOT

# The six rows exactly as the packets recorded them (BY ADDRESS, never by name).
ROWS = [
    ("str0", "src/random/Random.cpp", "?GetRandomWrapper@cRandomWrapper@@SAPAU1@XZ",
     0x004b99b0, 0x5f, "base", "4 DIR32 addends 0/0/0x14/0x28/0x34 on one local static"),
    ("str1", "src/materialanimators/MaterialAnimators.cpp", "_$E51",
     0x0045ec20, 0x1f, "base", "one DIR32 addend 0x0c on g_TankTrackLinks"),
    ("str2", "src/materialanimators/MaterialAnimators.cpp",
     "?SetShieldAnimator@cGameManager@@QAEXPAUcRenderObject@@M@Z",
     0x0045e9b0, 0x29, "base", "one DIR32 addend 0x04 on g_ShieldLinks"),
    ("str3", "src/npctext/NPCText.cpp", "?DestroyNPCs@cNPCTextManager@@QAEXH@Z",
     0x004603e0, 0xbf, "sp5", "two DIR32 addends 0x40/0x04 on gNPCJibberTableRaw + a js masking gap"),
    ("str4", "src/story/StoryControl.cpp", "?GetJumpPointScript@cStoryManager@@QAEHH@Z",
     0x00411cb0, 0x86, "sp5", "three DIR32 addends 0/4/8 on g_worldAccess"),
    ("str5", "src/story/StoryControl.cpp", "?InformRaceResult@cStoryManager@@QAEXPAUcLegoRacer@@@Z",
     0x00411b10, 0x163, "sp5", "two DIR32 addends 0x10/0x40 on g_worldAccess"),
]


def compare(row):
    """Compile the row's TU, slice the OG, and run the real compare the matcher would run.

    Returns (ok, info) where info carries the verifier's field list, the counts, the verdict line and
    the index-aligned instruction pairs (so a control can point at one instruction by index)."""
    rid, rel_src, func, va, size, backend, _note = row
    src = os.path.join(M.ROOT, rel_src.replace("/", os.sep))
    obj = M.compile_obj(src, backend, FLAGS, INC)
    ours_tr = M.extract_obj_func(M.disasm(obj, backend), func, size)
    og_pairs = M.normalize_all(M.extract_va_range(M.og_disasm_cached(), va, size))
    ours_pairs = M.normalize_all(ours_tr)
    return obj, ours_tr, ours_pairs, og_pairs


def run_compare(ours_pairs, og_pairs, obj, func, triples, va):
    reloc = M.reloc_verify(obj, func, triples, og_pairs, va)
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        ok = M.report(og_pairs, ours_pairs, brief=True, reloc=reloc)
    verdict = next((ln for ln in buf.getvalue().splitlines() if ln.startswith("RESULT:")), "?")
    return ok, verdict, reloc, buf.getvalue()


def control_distinct_array_fields(src="src/legospecialchars/LegoSpecialChars.cpp"):
    """An independent table field and a unique declared base must agree before the addend can close."""
    from unittest.mock import patch

    pc, size = 0x00433680, 0x7b
    name = "?LoadTextures@cLegoSpecialCharManager@@QAEXXZ"
    row = ("icon-table", src, name, pc, size, "sp5", "")
    obj, triples, _ours, retail = compare(row)
    with open(obj, "rb") as source:
        data = source.read()
    coff = M.coff_obj(data)
    target = "?InitSpecialCharIcons@@3PAUsSCIconDef@@A"
    sites = {}
    for section in coff["sections"]:
        for rva, symbol, kind in section["relocs"]:
            if kind == M.COFF_DIR32 and coff["symbols"][symbol]["name"] == target:
                offset = section["ptrraw"] + rva
                addend = int.from_bytes(data[offset:offset + 4], "little")
                if addend in sites:
                    raise AssertionError(f"duplicate test field at addend {addend}")
                sites[addend] = offset

    def verdict(blob):
        result = M.reloc_verify(blob, name, triples, retail, pc)
        field = next(f for f in result["fields"] if f["sym"] == target)
        return field.get("status"), field.get("base_src")

    def moved(addend):
        changed = bytearray(data)
        offset = sites[addend]
        changed[offset:offset + 4] = (addend + 4).to_bytes(4, "little")
        return bytes(changed)

    if set(sites) != {0x10, 0x18}:
        raise AssertionError(f"unexpected icon table fields {set(sites)}")
    if verdict(data) != ("CLOSED", "declared-data-base"):
        raise AssertionError("the two independently located table references did not prove the base")
    if verdict(moved(0x10))[0] != "FAILED":
        raise AssertionError("a wrong addend on the target instruction passed")
    if verdict(moved(0x18))[0] != "UNRESOLVED":
        raise AssertionError("the other function contradicted the declared table base")
    with patch.object(M, "_reloc_data_claims", return_value={"InitSpecialCharIcons": {0x53fcf0, 0x53fcf4}}):
        if verdict(data)[0] != "UNRESOLVED":
            raise AssertionError("an ambiguous declaration established a table identity")
    import reloc_target_check as targets
    M._reloc_data_claims.cache_clear()
    try:
        with patch.object(targets, "DB", ""):
            if verdict(data)[0] != "UNRESOLVED":
                raise AssertionError("missing project data established a table identity")
    finally:
        M._reloc_data_claims.cache_clear()

    # The TU sweep must reach the same answer using its own variant snapshot and ownership pin.
    import verify_tu as V
    gold = os.path.join(M.ROOT, "src", "legospecialchars", "goldens", "cLegoSpecialCharManager.LoadTextures.match")
    variant = (src, "sp5", FLAGS)
    key = (*variant, name)
    index = {V.golden_rel_key(gold): dict(src=V.src_key(src), va=hex(pc), size=hex(size), label=name)}
    def attributed(blob):
        return V.resolve_hit(gold, True, retail, {key: (src, [])}, {key: triples}, {key: src},
                             index, {variant: blob})[1]
    if attributed(data) != "BYTE-OK" or attributed(moved(0x10)) != "LABELMISS":
        raise AssertionError("the TU sweep did not distinguish the original table field from the wrong one")

    # A correct array field cannot carry an independent call with a forged displacement.
    proof = M.reloc_verify(data, name, triples, retail, pc)
    calls = [f for f in proof["fields"] if f["base_src"] == "callee-independent-calls"]
    if len(calls) != 1 or any(f["status"] != "CLOSED" for f in proof["fields"]):
        raise AssertionError("the row did not prove every operand, including the external texture loader")
    section = next(s for s in coff["symbols"] if s["name"] == name and s["secnum"] > 0)["secnum"]
    offset = coff["sections"][section - 1]["ptrraw"] + calls[0]["rva"]
    changed = bytearray(data)
    changed[offset:offset + 4] = (4).to_bytes(4, "little")
    if attributed(bytes(changed)) == "BYTE-OK":
        raise AssertionError("a correct icon table field admitted a call with the wrong displacement")


# (source, label, pc, size, table, its address): each reads the table one element below its start.
LITERAL_ROWS = [
    ("src/foyer/Foyer.cpp", "?SetChallengePositions@cFoyerManager@@QAEXH@Z", 0x0043b1f0, 0x173,
     "Positions", 0x00530c7c),
    ("src/secondaries/Secondaries.cpp", "?SetRaceData@cSecondaryManager@@QAEXXZ", 0x00428650, 0x552,
     "DefaultNumberOfLapsPerTrack", 0x0053ee68),
]


def control_literal_addend(src, name, pc, size, table, address):
    """Declared address + addend == retail closes the operand; everything else leaves the literal, and the FAIL."""
    from unittest.mock import patch

    def need(truth, what):
        if not truth:
            raise AssertionError(f"{name}: {what}")

    obj = M.compile_obj(os.path.join(M.ROOT, src), "sp5", FLAGS, INC)
    with open(obj, "rb") as fh:
        data = fh.read()
    coff = M.coff_obj(data)
    sym = next((s for s in coff["symbols"] if s["name"] == name and s["secnum"] > 0), None)
    if sym is None:
        return "no body in this tree, skipped"
    retail = M.normalize_all(M.JT.retile_retail(M.extract_va_range(M.og_disasm_cached(), pc, size), pc, size,
                                                M.retail_read))
    section = coff["sections"][sym["secnum"] - 1]
    slot = [k for k, (rva, s, _t) in enumerate(section["relocs"])
            if sym["value"] <= rva < sym["value"] + size
            and coff["symbols"][s]["name"].startswith(f"?{table}@@")]
    need(len(slot) == 1, f"{len(slot)} references to {table}, expected one")
    field = section["ptrraw"] + section["relocs"][slot[0]][0]
    need(data[field:field + 4] == b"\xfc\xff\xff\xff", "the table is not read at -4")

    def run(blob, claims):
        path = os.path.join(M.CACHE, f"literal-{os.getpid()}.obj")
        with open(path, "wb") as fh:
            fh.write(blob)
        try:
            triples = M.JT.retile_obj(M.extract_obj_func(M.disasm(path, "sp5"), name, size), M.coff_obj(blob),
                                      name, size)
        finally:
            os.remove(path)
        ours = M.mask_static_reloc_literals(blob, name, triples, M.normalize_all(triples))
        with patch.object(M, "_reloc_data_claims", return_value={table: claims}):
            ok, verdict, reloc, text = run_compare(ours, retail, blob, name, triples, pc)
        state = next(((f["status"], f["base_src"]) for f in reloc["fields"]
                      if f["sym"].startswith(f"?{table}@@")), None)
        return ok, M.reloc_upgrade(retail, ours, reloc), state, text

    ok, upgrade, state, _text = run(data, {address})
    need(state == ("CLOSED", "declared-address"), f"the operand did not close: {state}")
    equal = "pass, both paths"
    if not (ok and upgrade):    # SetRaceData's registers depend on the header state; its operand must close anyway
        need(name.startswith("?SetRaceData@"), "the row does not pass")
        equal = "operand closes (the row differs elsewhere in this header state)"

    def refused(what, blob, claims, want):
        ok, upgrade, state, text = run(blob, claims)
        need(not ok and not upgrade and state == want, f"{what} was accepted: {state}")
        return text

    for addend in (-8, 4):      # the element before and one behind the right one
        blob = data[:field] + addend.to_bytes(4, "little", signed=True) + data[field + 4:]
        text = refused(f"index with addend {addend}", blob, {address}, ("UNPROVEN", None))
        need("RESULT: FAIL" in text and "!= OG imm32" in text, "the wrong index is not reported")
    refused("a declared address off by one element", data, {address + 4}, ("UNPROVEN", None))
    refused("an unknown address", data, set(), ("UNPROVEN", None))
    refused("an ambiguous address", data, {address, address + 4}, ("UNPROVEN", None))
    # The same bytes without the relocation: a plain displacement is compared literally.
    raw = bytearray(data)
    entries = [k for k in range(len(data) - 10)
               if data[k:k + 4] == section["relocs"][slot[0]][0].to_bytes(4, "little")
               and data[k + 4:k + 8] == section["relocs"][slot[0]][1].to_bytes(4, "little")
               and data[k + 8:k + 10] == b"\x06\x00"]
    need(len(entries) == 1, "relocation entry not found")
    raw[entries[0] + 8:entries[0] + 10] = b"\x00\x00"        # IMAGE_REL_I386_ABSOLUTE: no fixup
    refused("a displacement without a relocation", bytes(raw), {address}, None)
    return equal


def control_local_static():
    """audit-addend-4a2550: run audit_bytematch itself on objects changed after the compile."""
    import re, struct
    from unittest.mock import patch
    import audit_bytematch as A
    src, golden = "src/file/FileSupportGeneric.cpp", "startup_4a2550.match"
    if not os.path.isfile(os.path.join(M.ROOT, "src", "file", "goldens", golden)):
        return "0x004a2550 is not recorded in this tree, skipped"

    def changed(blob, what):
        coff, b = M.coff_obj(blob), bytearray(blob)
        syms = coff["symbols"]
        me = next(x for x in syms if x["name"] == "_$E6" and x["secnum"] > 0)
        sec = coff["sections"][me["secnum"] - 1]
        if isinstance(what, int):
            at = sec["ptrraw"] + me["value"] + 1
            struct.pack_into("<i", b, at, struct.unpack_from("<i", b, at)[0] + what)
        elif what:
            rva, typ, prefix = what
            rec = struct.pack("<IIH", *next(r for r in sec["relocs"] if r[0] == me["value"] + rva and r[2] == typ))
            other = next(i for i, x in enumerate(syms) if prefix in x["name"] and x["secnum"] > 0)
            hits = [k for k in range(len(b)) if b[k:k + 10] == rec]
            if not hits:
                raise AssertionError("control 13: relocation entry not found")
            for k in hits:
                struct.pack_into("<I", b, k + 4, syms[other].get("idx", other))
        return bytes(b)

    real, claims0 = M.compile_obj, dict(M._reloc_data_claims())

    def accepted(what=0, claims=None):
        def compile_obj(*a, **k):
            path = real(*a, **k)
            out = path[:-4] + "_control13.obj"
            with open(path, "rb") as fh:
                blob = changed(fh.read(), what)
            with open(out, "wb") as fh:
                fh.write(blob)
            return out
        table = claims0 if claims is None else dict(claims0, FileCat=claims)
        text = io.StringIO()
        with patch.object(M, "compile_obj", compile_obj), patch.object(M, "_reloc_data_claims", lambda: table), \
                patch.object(sys, "argv", ["audit_bytematch.py", "--src", src]), contextlib.redirect_stdout(text):
            try:
                A.main()
            except SystemExit:
                pass
        lines = [ln for ln in text.getvalue().splitlines() if golden in ln]
        return any("closed by arithmetic" in ln and "<- _$E6" in ln for ln in lines)

    if not accepted():
        raise AssertionError("control 13: the right function is not accepted")
    for what, args in (("addend + 4", (4,)), ("addend - 4", (-4,)), ("another data symbol", ((1, 6, "pFileCat"),)),
                       ("another jump target", ((6, 20, "?GetFileCat@"),)), ("an address off by 4", (0, {0x578b14})),
                       ("an unknown address", (0, set())), ("an ambiguous address", (0, {0x578b10, 0x578b14}))):
        if accepted(*args):
            raise AssertionError(f"control 13: {what} was accepted")
    return "accepted as _$E6, seven changed versions refused"


# (src, label, pc, code size, jump table entries, index bytes): the row's size covers the code only
TABLE_ROWS = [
    ("src/secondaries/Secondaries.cpp", "?SetRaceData@cSecondaryManager@@QAEXXZ", 0x00428650, 0x552, 18, 0),
    ("src/secondaries/Secondaries.cpp", "?FindKeyboardLayoutType@cSecondaryManager@@QAEXXZ", 0x0042ab00, 0x132, 9, 43),
]


def control_switch_tables(src, name, pc, size, entries, index):
    """reloc_target_check.resolve() finds a code-only row behind which its switch tables stand, and only then."""
    from unittest.mock import patch
    import reloc_target_check as RT

    def need(truth, what):
        if not truth:
            raise AssertionError(f"{name}: {what}")

    with open(M.compile_obj(os.path.join(M.ROOT, src), "sp5", FLAGS, INC), "rb") as fh:
        coff = M.coff_obj(fh.read())
    secnum, st, en, _ = next(x for x in RT.func_extents(coff) if x[3] == name)
    sec, raw = coff["sections"][secnum - 1], coff["sections"][secnum - 1]["ptrraw"] + st
    slot = {r - st: k for k, (r, _s, _t) in enumerate(sec["relocs"]) if st <= r < en}
    table = [o for o in sorted(slot) if o >= size]
    first, end = table[0], table[-1] + 4
    need(len(table) == entries and end - first == 4 * entries, f"{len(table)} jump table entries")
    retail = M.retail_read(pc, en - st + 32)

    def found(data=(), relocs=(), og=()):
        """resolve() on a changed copy: {offset: bytes} in our body and in retail, {offset: (symbol, type)}."""
        blob, image, recs = bytearray(coff["data"]), bytearray(retail), list(sec["relocs"])
        for off, new in dict(data).items():
            blob[raw + off:raw + off + len(new)] = new
        for off, new in dict(og).items():
            image[off:off + len(new)] = new
        for off, new in dict(relocs).items():
            recs[slot[off]] = (st + off, *new)
        sections = list(coff["sections"])
        sections[secnum - 1] = dict(sec, relocs=recs)
        changed = dict(coff, data=bytes(blob), sections=sections)
        with patch.object(M, "retail_read", lambda va, n: bytes(image[va - pc:va - pc + n])):
            return name in [h[3] for h in RT.resolve(changed, pc, size)]

    def rec(off):
        return sec["relocs"][slot[off]][1:]

    def goal(off):
        return int.from_bytes(retail[off:off + 4], "little")

    def dword(value):
        return (value & 0xFFFFFFFF).to_bytes(4, "little")

    need(found(), "the honest object is not found")
    a, b = next((x, y) for x, y in zip(table, table[1:]) if goal(x) != goal(y))
    last, code = table[-1], next(o for o in range(size) if not any(k <= o < k + 4 for k in slot))
    dispatch = next(o for o in sorted(slot) if o < size and goal(o) == pc + first)
    other = next(k for k, s in enumerate(coff["symbols"]) if s and s["secnum"] not in (0, secnum) and s["secnum"] > 0)
    behind = dword(size + 1 - (goal(a) - pc))
    cases = {
        "two entries exchanged": dict(relocs={a: rec(b), b: rec(a)}),
        "our table one entry short": dict(data={last: b"\x90" * 4}, relocs={last: (0, 0)}),
        "retail's table one entry short": dict(og={last: b"\x90" * 4}),
        "an entry behind the code": dict(data={a: behind}),
        "an entry behind the code, retail's too": dict(data={a: behind}, og={a: dword(pc + size + 1)}),
        "an entry into another section": dict(relocs={a: (other, M.COFF_DIR32)}),
        "an entry without a relocation": dict(relocs={a: (rec(a)[0], 0)}),
        "an entry relocated relatively": dict(relocs={a: (rec(a)[0], M.COFF_REL32)}),
        "a changed code byte": dict(data={code: bytes([retail[code] ^ 1])}),
        "a dispatch to the second entry": dict(data={dispatch: dword(4)}),
        "a dispatch to the second entry in retail": dict(og={dispatch: dword(pc + first + 4)}),
    }
    if first > size:
        cases["changed filler before the table"] = dict(data={size: b"\xcc"})
    if index:
        need(coff["data"][raw + end:raw + end + index] == retail[end:end + index], "the index bytes")
        cases["a changed index byte"] = dict(data={end: bytes([retail[end] ^ 1])})
        cases["the last index byte changed"] = dict(data={end + index - 1: bytes([retail[end + index - 1] ^ 1])})
        cases["an index without an entry, retail's too"] = dict(data={end: bytes([entries])}, og={end: bytes([entries])})
    else:
        cases["retail's table one entry longer"] = dict(og={end: dword(goal(last))})
        cases["a byte behind the table"] = dict(data={end: b"\x01"}, og={end: b"\x01"})
    for what, change in cases.items():
        need(not found(**change), f"{what} was accepted")
    return f"found; refused: {', '.join(cases)}"


def run_switch_tables(failures):
    print("\n== CONTROL 12: a row whose size covers the code only is found if its own switch tables follow")
    for row in TABLE_ROWS:
        try:
            print(f"   0x{row[2]:08x} {control_switch_tables(*row)}")
        except (AssertionError, KeyError, StopIteration, SystemExit) as exc:
            failures.append(f"control 12: {exc!r}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--only", help="run one row id (str0..str5) plus the controls that need it, or `tables` (control 12)")
    a = ap.parse_args()

    failures = []
    if a.only == "tables":
        run_switch_tables(failures)
        print("\n" + ("\n".join(failures) or "CONTROL 12: OK"))
        return 1 if failures else 0
    print("== CONTROL 1: the six adjudicated STRICT rows must VERIFY with zero FAILED fields")
    print(f"{'row':6} {'address':11} {'DIR32 closed/total':19} {'REL32':13} {'FAILED':6} verdict")
    got = {}
    for row in ROWS:
        rid, _src, func, va, size, backend, note = row
        if a.only and a.only != rid:
            continue
        obj, ours_tr, ours_pairs, og_pairs = compare(row)
        ok, verdict, reloc, _txt = run_compare(ours_pairs, og_pairs, obj, func, ours_tr, va)
        got[rid] = (row, obj, ours_tr, ours_pairs, og_pairs, reloc)
        c = reloc["counts"]
        if reloc.get("note") not in (None, "ok"):
            failures.append(f"{rid}: verifier did not run -- {reloc['note']}")
        if c["dir32_failed"] or c["rel32_failed"]:
            failures.append(f"{rid}: {c['dir32_failed'] + c['rel32_failed']} FAILED field(s)")
            for f in reloc["failed"]:
                print(f"       {f['kind']} insn #{f['insn']} {f['sym'][:40]}: {f['why']}")
        nonzero = [f for f in reloc["fields"] if f["kind"] == "DIR32" and f["addend"]]
        if rid == "str3":
            # The two original table operands are the subject of this fixture. A later source
            # recovery also exposed the game manager member. Verify that operand with the gate's
            # data-identity check, including the control that moves its claimed base four bytes.
            import reloc_target_check as targets
            game = "?gTheGameManager@@3UcGameManager@@A"
            table = [f for f in nonzero if f["sym"].startswith("?gNPCJibberTableRaw@@")]
            if sorted(f["addend"] for f in table) != [4, 0x40]:
                failures.append("str3: missing one of the two Jibber table fields")
            objdata = M.coff_obj(obj)
            locations = [hit for hit in targets.resolve(objdata, va, size) if hit[3] == func]
            claims = targets.build_claims()
            checks = []
            if len(locations) == 1:
                for shift in (0, 4):
                    fields = targets.check_fields(objdata, locations[0], va, claims, move_claim=shift)
                    checks.append([(f["addend"], f["status"]) for f in fields if f["sym"] == game])
            if checks != [[(0x90, "ID-CONFIRMED")], [(0x90, "ID-CONFLICT")]]:
                failures.append(f"str3: game manager member identity or negative control failed: {checks}")
            nonzero = [f for f in nonzero if f["sym"] != game]
        bad = [f for f in nonzero if f["status"] != "CLOSED"]
        if bad:
            failures.append(f"{rid}: nonzero-addend field not closed: "
                            + ", ".join(f"rva 0x{f['rva']:x} add 0x{f['addend']:x} ({f['why'] or f['status']})"
                                        for f in bad))
        print(f"{rid:6} {hex(va):11} {c['dir32_closed']:>3}/{c['dir32']:<15} "
              f"{c['rel32_closed']:>2}/{c['rel32']:<10} {c['dir32_failed'] + c['rel32_failed']:<6} "
              f"{verdict.split('(')[0].strip()}   [{note}]")
        srcs = {}
        for f in reloc["fields"]:
            if f["status"] == "CLOSED":
                srcs[f["base_src"]] = srcs.get(f["base_src"], 0) + 1
        print(f"       base sources: {srcs or '(none)'}")

    print("\n== CONTROL 2: sabotage a verified addend (+4 written into a scratch COPY of the .obj)")
    target = got.get(a.only) if a.only else got.get("str5")
    if target is None:
        failures.append("control 2 had no row to sabotage")
    else:
        row, obj, ours_tr, ours_pairs, og_pairs, reloc = target
        pick = next((f for f in reloc["fields"]
                     if f["kind"] == "DIR32" and f["status"] == "CLOSED" and f["addend"]), None)
        if pick is None:
            failures.append("control 2: no CLOSED nonzero-addend DIR32 field to sabotage")
        else:
            sabotage = os.path.join(os.path.abspath(os.path.join(M.CACHE, f"sabotage-{row[0]}.obj")))
            shutil.copy2(obj, sabotage)
            with open(sabotage, "r+b") as fh:
                coff = M.coff_obj(obj)
                sec = coff["sections"][next(s for s in coff["symbols"]
                                            if s["name"] == row[2] and s["secnum"] > 0)["secnum"] - 1]
                at = sec["ptrraw"] + pick["rva"]
                fh.seek(at)
                old = int.from_bytes(fh.read(4), "little")
                fh.seek(at)
                fh.write((old + 4).to_bytes(4, "little"))
            bad_tr = M.extract_obj_func(M.disasm(sabotage, row[5]), row[2], row[4])
            sb_ok, sb_verdict, sb_reloc, _ = run_compare(ours_pairs, og_pairs, sabotage, row[2],
                                                         bad_tr, row[3])
            nfail = sb_reloc["counts"]["dir32_failed"] + sb_reloc["counts"]["rel32_failed"]
            print(f"       row {row[0]}: addend at rva 0x{pick['rva']:x} 0x{old:x} -> 0x{old + 4:x} "
                  f"on {pick['sym'][:44]}")
            print(f"       verifier: {nfail} FAILED field(s); note: {sb_reloc.get('note')}; "
                  f"counts: {dict((k, v) for k, v in sb_reloc['counts'].items() if k.endswith('dir32') or k.endswith('_failed'))}; "
                  f"verdict: {sb_verdict[:80]}")
            for f in sb_reloc["failed"][:3]:
                print(f"         {f['kind']} insn #{f['insn']}: {f['why'][:120]}")
            if sb_ok:
                failures.append("control 2: SABOTAGED addend still PASSED -- the check is a mask")
            if not nfail:
                failures.append("control 2: sabotage produced no FAILED field")
            os.remove(sabotage)

    print("\n== CONTROL 3: the js/jns masking-list defect stays SEPARATE")
    jsrow = got.get("str3") or (got.get(a.only) if a.only == "str3" else None)
    if "js" in M.JCC or "jns" in M.JCC:
        failures.append("control 3: JCC now carries js/jns -- this change must not fix the mask list")
    else:
        print("       JCC list untouched: js absent =", "js" not in M.JCC,
              " jns absent =", "jns" not in M.JCC)
    if jsrow is None:
        print("       (str3 not run this invocation -- js-index assertions skipped)")
    else:
        row, obj, ours_tr, ours_pairs, og_pairs, reloc = jsrow
        js_idx = [i for i, (s, _b) in enumerate(ours_pairs) if s.split(" ")[0] in ("js", "jns")]
        closed_js = [i for i in js_idx if i in reloc["closed_by_insn"]]
        print(f"       DestroyNPCs: {len(js_idx)} `js`-form instruction(s) at indices {js_idx}; "
              f"verified reloc fields on them: {closed_js}")
        if closed_js:
            failures.append("control 3: a js/jns instruction was credited as reloc-verified")
        og_js = [i for i, (s, _b) in enumerate(og_pairs) if s.split(" ")[0] in ("js", "jns")]
        folded = [i for i in js_idx if i in og_js and og_pairs[i][1] and og_pairs[i][1] == ours_pairs[i][1]]
        print(f"       js pairs that are BYTE-identical (pre-existing render-fold, NOT this change): {folded}")
        try:
            q = json.load(open(os.path.join(M.ROOT, "docs", "evidence", "_audit", "ops_queue.json"),
                               encoding="utf-8"))
            items = q["items"] if isinstance(q, dict) and "items" in q else q
            st = next((it.get("status") for it in (items if isinstance(items, list) else items.values())
                       if it.get("id") == "hk-match-fn2-jcc-missing-js-jns-false-strict"), "?")
            print(f"       queue item hk-match-fn2-jcc-missing-js-jns-false-strict status: {st}"
                  "   <- still open, unaffected by this change")
            if st not in ("open", "claimed"):
                failures.append(f"control 3: the js/jns item is '{st}', it must stay open")
        except (OSError, ValueError, StopIteration) as e:
            print(f"       (queue status unreadable: {e})")

    # ---- CONTROL 4: the obj a variant is read from must be the variant being adjudicated ----
    # `compile_obj` writes EVERY build variant of a basename to the same
    # <cache>/build/<basename>.obj, so an obj PATH outlives its contents. The byte GATE hit this on
    # 2026-10-18: reading relocs by path made the sp5-correct row of a 2-variant TU read the PACK
    # obj's relocations and report 3 bogus RELOC-FAILs in src/story. reloc_verify therefore takes
    # BYTES, and this control proves the difference is load-bearing rather than theoretical.
    print()
    print("== CONTROL 4: obj-path aliasing must not leak another variant's relocations")
    try:
        import verify_tu as V
        al_src = os.path.join(M.ROOT, "src", "story", "StoryControl.cpp")
        al_fn = "?GetUpgradeValue@cCarUpgradeAwards@@QBEMH@Z"
        al_va, al_size = 0x00410f70, 0x43
        variants = V.variants_for("src/story/StoryControl.cpp", forced_flags=None)
        byts, paths = {}, []
        for be, fl in variants:
            o = M.compile_obj(al_src, be, fl, INC)
            paths.append(o)
            byts[be] = (open(o, "rb").read(),
                        M.extract_obj_func(M.disasm(o, be), al_fn, al_size))
        if len(set(paths)) == 1 and len(byts) > 1:
            print(f"       {len(byts)} variants share ONE path: {os.path.basename(paths[0])}"
                  "  <- the aliasing the gate must survive")
            og = M.normalize_all(M.extract_va_range(M.og_disasm_cached(), al_va, al_size))
            base_be = next(be for be in byts if be != "pack") if "pack" in byts else next(iter(byts))
            b_bytes, tr = byts[base_be]
            ri_bytes = M.reloc_verify(b_bytes, al_fn, tr, og, al_va)
            ri_path = M.reloc_verify(paths[0], al_fn, tr, og, al_va)   # path now holds the LAST variant

            def sig(ri):
                return sorted({(f["rva"], f["sym"]) for f in ri["fields"]})

            sb, sp = sig(ri_bytes), sig(ri_path)
            print(f"       {base_be} BYTES  : fields {sb}")
            print(f"       aliased PATH : fields {sp}")
            if sb == sp:
                failures.append("control 4: the aliased PATH reported the SAME relocation fields as the "
                                "variant's own bytes -- either the cache no longer aliases or this TU "
                                "no longer differs; re-check before trusting the guard")
            if ri_bytes["failed"]:
                failures.append("control 4: the correct variant's bytes reported FAILED fields")
            print("       -> BYTES are variant-exact; the PATH is whatever compiled last, and the "
                  "two reads disagree on WHICH symbol each field relocates -- that is the whole "
                  "difference between verifying a row and verifying someone else's row")
        else:
            print(f"       (this TU has {len(set(paths))} distinct obj paths for {len(byts)} "
                  "variants -- aliasing not exercised)")
    except SystemExit as e:
        failures.append(f"control 4 aborted: {e}")

    # ---- CONTROL 5: an anchor in a NOT-byte-identical function must be REFUSED, never folded ----
    # GetJibberMask has exactly one DIR32 field (&gNPCInfoTable, OG disp 0x00543730). Its only
    # addend-0 sibling site lives in cNPCTextManager::LoadNPCs, a NEAR-MATCH function (65.1% skeleton,
    # 34-byte size shortfall) whose signature still locates uniquely in retail -- but whose offsets
    # past the divergence mean something else. That anchor once produced base 0xff52018b and a FALSE
    # RELOC-FAIL on an honest row. Refusing must cost verification, never manufacture a failure.
    print()
    print("== CONTROL 5: an anchor whose owner function is not byte-identical in retail is REFUSED")
    try:
        jm = ("jm", "src/npctext/NPCText.cpp", "?GetJibberMask@cNPCTextManager@@QAEHH@Z",
              0x00460130, 0x53, "sp5", "the one DIR32 whose only anchor sits in near-match LoadNPCs")
        obj, tr, ours, og = compare(jm)
        ri = M.reloc_verify(open(obj, "rb").read(), jm[2], tr, og, jm[3])
        cc = ri["counts"]
        print(f"       DIR32 fields {cc['dir32']} closed {cc['dir32_closed']} "
              f"unresolved {cc['dir32_unresolved']} FAILED {len(ri['failed'])}; "
              f"anchors refused for non-identical owner: {cc['anchor_nonidentical']}")
        okv, verdict, _r, _b = run_compare(ours, og, open(obj, "rb").read(), jm[2], tr, jm[3])
        print(f"       row verdict: {verdict[:76]}")
        if ri["failed"]:
            failures.append("control 5: a refused anchor still produced a FAILED field (a false "
                            "RELOC-FAIL on an honest row)")
        if cc["dir32_closed"]:
            failures.append("control 5: the field was FOLDED as verified on an unproven anchor")
        if not cc["anchor_nonidentical"]:
            failures.append("control 5: the near-match anchor was not even considered -- the row "
                            "shape changed, re-check this control")
        if not okv:
            failures.append("control 5: the row no longer reaches BYTE-OK")
    except SystemExit as e:
        failures.append(f"control 5 aborted: {e}")

    # ---- CONTROL 6: no golden's verdict may depend on the ORDER it was adjudicated in ----
    # Measured 2026-10-19 (docs/evidence/gate/evidence-masked-call-wrapper-ambiguity-2026-10-19.md and
    # evidence-proven-bases-order-independence-2026-10-19.md): inserting extra M.reloc_verify() calls,
    # with NO change to src/ or include/, flipped cSlider.SetMessageText from BYTE-OK to RELOC-FAIL.
    # The carrier was `match_function_2._proven_bases`, a module-level dict of peer-PROVEN bases keyed
    # (obj md5, symbol): a base proven by one golden of a .obj was reused as a FAIL-capable base by a
    # LATER golden of the same .obj. Whether a row was condemned therefore depended on sweep order,
    # which is fatal for a tool whose whole claim is that a PASS is a proof. The fix scopes a proven
    # base to the adjudication that proved it: key (obj md5, func, symbol).
    print()
    print("== CONTROL 6: a verdict must not depend on which goldens were adjudicated before it")
    C6 = ("src/menu_items/MenuItems.cpp",
          ("init", None, 0x0041a2d0, 0x15),                       # PROVES linked(?SliderSize)
          ("msg", "?SetMessageText@cSlider@@QAEXXZ", 0x0041ac50, 0x7e),   # THE TARGET row
          ("pos", "?SetSliderPosition@cSlider@@QAEXXZ", 0x0041a7c0, 0x41))  # same obj, same symbol
    try:
        c6_src = os.path.join(M.ROOT, C6[0].replace("/", os.sep))
        c6_obj = M.compile_obj(c6_src, "base", FLAGS, INC)
        c6_byts = open(c6_obj, "rb").read()      # BYTES, not the path: see CONTROL 4
        c6_ogd = M.og_disasm_cached()

        def c6_run(entry):
            _tag, fn, va, size = entry
            if fn is None:
                # The ordinal changes when VC6 sees other dynamic initializers in a header.
                import reloc_target_check as targets
                labels = [name for _, _, _, name in targets.resolve(M.coff_obj(c6_byts), va, size)
                          if name.startswith("_$E")]
                if len(labels) != 1:
                    raise SystemExit(f"cannot identify the MenuItems initializer at {va:#x}: {labels}")
                fn = labels[0]
            tr = M.extract_obj_func(M.disasm(c6_obj, "base"), fn, size)
            og = M.normalize_all(M.extract_va_range(c6_ogd, va, size))
            ok, verdict, ri, _t = run_compare(M.normalize_all(tr), og, c6_byts, fn, tr, va)
            return ok, verdict, ri

        def c6_fp(ri):
            """Verdict fingerprint: field count, every counter, and every field's own state."""
            return (len(ri["fields"]),
                    tuple(sorted(ri["counts"].items())),
                    tuple(sorted((f["rva"], f["sym"], f["addend"], f["base_src"] or "-", f["status"])
                                 for f in ri["fields"])))

        c6_arms = []
        # ARM A -- FRESH: nothing from this .obj has been adjudicated in this process yet.
        ok, verdict, ri = c6_run(C6[2])
        c6_arms.append(("A  fresh (nothing from this obj adjudicated)", ok, verdict, c6_fp(ri)))
        # ARM B -- after a PASSING golden of the same obj that PROVES a base for the same symbol.
        c6_run(C6[1])
        ok, verdict, ri = c6_run(C6[2])
        c6_arms.append(("B  after SliderSize.init (proves the base)", ok, verdict, c6_fp(ri)))
        # ARM C -- after a FAILING adjudication (pre-fix, ARM B's verdict IS the failing one).
        _f_ok, _f_verdict, _f_ri = c6_run(C6[2])
        ok, verdict, ri = c6_run(C6[2])
        c6_arms.append(("C  after a FAILING adjudication of the same row", ok, verdict, c6_fp(ri)))
        # ARM D -- after the other two goldens of the same obj, in the order the sweep walks them.
        c6_run(C6[1])
        c6_run(C6[3])
        ok, verdict, ri = c6_run(C6[2])
        c6_arms.append(("D  after init + SetSliderPosition (dir order)", ok, verdict, c6_fp(ri)))

        base_ok, base_verdict, base_fp = c6_arms[0][1], c6_arms[0][2], c6_arms[0][3]
        for tag, ok, verdict, fp in c6_arms:
            cc = dict(fp[1])
            print("       %-46s %-12s fields=%d  DIR32 closed/failed/unproven/unresolved "
                  "%d/%d/%d/%d   REL32 closed/failed %d/%d   base_cached=%d"
                  % (tag, verdict.split("(")[0].strip(), fp[0],
                     cc["dir32_closed"], cc["dir32_failed"], cc["dir32_unproven"],
                     cc["dir32_unresolved"], cc["rel32_closed"], cc["rel32_failed"],
                     cc["base_cached"]))
            if fp != base_fp:
                diff = [x for x in zip(base_fp[2], fp[2]) if x[0] != x[1]]
                failures.append(f"control 6: ARM {tag} field fingerprint != fresh: {diff[:4]}")
            if ok != base_ok or verdict != base_verdict:
                failures.append(f"control 6: ARM {tag} verdict `{verdict.strip()}` != fresh "
                                f"`{base_verdict.strip()}` -- proof state crossed an adjudication")
        if base_fp[0] == 0:
            failures.append("control 6: the target row carries NO relocation fields -- the control is "
                            "vacuous, pick a row that actually has a DIR32/REL32 field")
        print(f"       (pre-fix this control FAILS on ARM B/C/D: the same row read FAILED "
              f"at rva 0x4a once another golden of the obj had proven the base)")
    except SystemExit as e:
        failures.append(f"control 6 aborted: {e}")

    # ---- CONTROL 7: DISAGREEING cross-function anchors MUST fire base_conflict ----
    # (item hk-fix-cross-bases-break-and-rel32-counter) cross_bases() used to `break` right after the
    # first appended anchor value, which made its own `im in out` test UNREACHABLE: `out` is empty the
    # first time that test runs, so `conflicts` could never leave 0 and neither could the reported
    # `base_conflict` -- the census line printed a reassuring "bases disagree 0" that the code was
    # structurally incapable of producing. A detector that cannot fire is worse than no detector: it
    # manufactures confidence. The test was also INVERTED: `im in out` counts a REPEATED value, which
    # is AGREEMENT, while the printed label is "bases disagree" -- so with the break merely deleted the
    # counter would flag corroboration and stay silent about a real disagreement. The AGREING-value arm
    # below is what catches that inversion; the DISAGREEING arm is what catches the break.
    # Two anchors of ONE symbol DO disagree in this very obj (measured
    # 2026-10-19, docs/evidence/gate/evidence-setmessagetext-base-adjudication-2026-10-19.md sec 5
    # CONTROL 5: ?g_half52f408@@3MA reads 0x0056120c at one site and 0x0052f408 at another), so the
    # break also threw away the only CORRECT base whenever the first site was the poisoned one.
    #   REAL in this control: the obj, the symbol, and its off-function addend-0 anchor sites.
    #   FABRICATED: the two retail VALUES read at those sites -- two distinct dwords chosen so that
    #   neither closes the field. They are fabricated because the control tests the DETECTOR, not this
    #   row's data, and two admissible disagreeing sites must be testable on demand. The non-vacuity
    #   arm feeds the SAME value to both sites: if base_conflict fired there, the detector would be
    #   noise rather than a disagreement test.
    print()
    print("== CONTROL 7: two disagreeing cross-function anchors MUST fire base_conflict")
    C7 = ("src/menu_items/MenuItems.cpp", "?SetMessageText@cSlider@@QAEXXZ", 0x0041ac50, 0x7e,
          "?g_half52f408@@3MA")
    try:
        c7_src = os.path.join(M.ROOT, C7[0].replace("/", os.sep))
        c7_obj = M.compile_obj(c7_src, "base", FLAGS, INC)
        c7_byts = open(c7_obj, "rb").read()
        c7_tr = M.extract_obj_func(M.disasm(c7_obj, "base"), C7[1], C7[3])
        c7_og = M.normalize_all(M.extract_va_range(M.og_disasm_cached(), C7[2], C7[3]))

        def c7_anchors():
            """The DISTINCT (section, owner-function) pairs holding an addend-0 DIR32 site of the
            symbol OUTSIDE the row -- real facts read out of the obj. Keyed by BOTH because this obj
            is /Gy-pooled: one function per section, so every owner value is 0 and a value-only key
            would collapse two genuinely different anchor functions into one."""
            cf = M.coff_obj(c7_byts)
            fs = next(x for x in cf["symbols"] if x["name"] == C7[1] and x["secnum"] > 0)
            sec7, val7 = M._sym_function(cf, fs)
            sites, keys = [], []
            for s in cf["sections"]:
                fvals = [v for v, _ in cf["funcs_by_sec"].get(s["idx"], [])]
                for rva, si, rt in s["relocs"]:
                    if rt != M.COFF_DIR32 or cf["symbols"][si]["name"] != C7[4]:
                        continue
                    add = int.from_bytes(cf["data"][s["ptrraw"] + rva:s["ptrraw"] + rva + 4], "little")
                    own = max([v for v in fvals if v <= rva], default=None)
                    if add or own is None:
                        continue
                    if s["idx"] == sec7["idx"] and val7 <= rva < val7 + s["rawsize"]:
                        continue                       # in-row: that is a PEER site, not an anchor
                    sites.append((s["idx"], rva, own))
                    if (s["idx"], own) not in keys:
                        keys.append((s["idx"], own))
            return sites, keys

        c7_sites, c7_keys = c7_anchors()
        FLOOR, reads7 = 0x7F000000, []

        def c7_run(values):
            """Adjudicate the row with EVERY one of those sites made admissible, reading `values`."""
            fake = {k: FLOOR + 0x1000 * i for i, k in enumerate(c7_keys)}
            craft = {}
            for i, (s_idx, rva, own) in enumerate(c7_sites):
                craft[fake[(s_idx, own)] + (rva - own)] = values[i % len(values)]
            keep = (M.locate_in_retail, M.row_start_at, M.func_identical_in_retail, M.retail_read)

            def _loc(coff, sec, value):
                for (s_idx, own), fva in fake.items():
                    if sec["idx"] == s_idx and value == own:
                        return fva, 1
                return keep[0](coff, sec, value)

            def _row(va):
                return {"_fake": 1} if va >= FLOOR else keep[1](va)

            def _ident(coff, sec, value, va, upto=None):
                if va is not None and va >= FLOOR:
                    return True
                return keep[2](coff, sec, value, va, upto)

            def _read(va, n):
                if va in craft:
                    reads7.append(va)
                    return craft[va].to_bytes(4, "little")
                return keep[3](va, n)

            M.locate_in_retail, M.row_start_at = _loc, _row
            M.func_identical_in_retail, M.retail_read = _ident, _read
            try:
                return M.reloc_verify(c7_byts, C7[1], c7_tr, c7_og, C7[2])
            finally:
                (M.locate_in_retail, M.row_start_at, M.func_identical_in_retail,
                 M.retail_read) = keep

        if len(c7_keys) < 2:
            failures.append(f"control 7: only {len(c7_keys)} admissible (section,owner) anchor(s) "
                            f"for {C7[4]} -- the control is VACUOUS, pick a symbol with >=2")
        ri7 = c7_run([0x0052f408, 0x0052f41c])
        cc7 = ri7["counts"]
        print(f"       DISAGREEING anchors: sites read {len(reads7)}/{len(c7_sites)}  "
              f"base_conflict={cc7['base_conflict']}  dir32 closed/unproven/unresolved "
              f"{cc7['dir32_closed']}/{cc7['dir32_unproven']}/{cc7['dir32_unresolved']}")
        if len(reads7) != len(c7_sites):
            failures.append(f"control 7: cross_bases read {len(reads7)} of {len(c7_sites)} admissible "
                            f"anchor sites -- it stops early, so a later disagreement is invisible")
        if cc7["base_conflict"] < 1:
            failures.append("control 7: two admissible anchors DISAGREED and base_conflict stayed 0 "
                            "-- the detector cannot fire (this is the defect)")
        reads7.clear()
        ri7b = c7_run([0x0052f408])
        print(f"       AGREING anchors (non-vacuity): sites read {len(reads7)}/{len(c7_sites)}  "
              f"base_conflict={ri7b['counts']['base_conflict']}  (must be 0)")
        if ri7b["counts"]["base_conflict"] != 0:
            failures.append("control 7: base_conflict fired on AGREEMENT -- the detector is noise, "
                            "not a disagreement test")
    except SystemExit as e:
        failures.append(f"control 7 aborted: {e}")

    # ---- CONTROL 8: a NON-UNIQUE REL32 callee locate MUST be COUNTED ----
    # `sig_ambiguous` had exactly ONE increment site, inside the `if kind == "DIR32":` branch, so every
    # "signature ambiguous N" figure ever published was DIR32-only while the census line reads as
    # global: a REL32 field whose callee signature does not locate uniquely in retail was dropped
    # silently into rel32_unresolved. The row here is one of the six adjudicated STRICT rows and it
    # CLOSES three REL32 fields by callee signature, so forcing ONE of those callees to locate twice
    # must cost exactly those fields and add exactly that many to the counter. The control is
    # field-exact, not "some number moved". Refusal must cost verification, never manufacture a FAILED.
    print()
    print("== CONTROL 8: a non-unique REL32 callee locate IS counted (not silently dropped)")
    C8 = ("src/story/StoryControl.cpp", "?GetJumpPointScript@cStoryManager@@QAEHH@Z",
          0x00411cb0, 0x86, "sp5")
    try:
        c8_src = os.path.join(M.ROOT, C8[0].replace("/", os.sep))
        c8_obj = M.compile_obj(c8_src, C8[4], FLAGS, INC)
        c8_byts = open(c8_obj, "rb").read()
        c8_tr = M.extract_obj_func(M.disasm(c8_obj, C8[4]), C8[1], C8[3])
        c8_og = M.normalize_all(M.extract_va_range(M.og_disasm_cached(), C8[2], C8[3]))
        cf8 = M.coff_obj(c8_byts)
        f8 = next(x for x in cf8["symbols"] if x["name"] == C8[1] and x["secnum"] > 0)
        sec8, val8 = M._sym_function(cf8, f8)
        base8 = M.reloc_verify(c8_byts, C8[1], c8_tr, c8_og, C8[2])
        n0 = base8["counts"].get("rel32_ambiguous")
        n0v = 0 if n0 is None else n0
        print(f"       unpatched: sig_ambiguous={base8['counts']['sig_ambiguous']} "
              f"rel32_ambiguous={'KEY ABSENT' if n0 is None else n0} "
              f"rel32={base8['counts']['rel32']} closed={base8['counts']['rel32_closed']}")
        if n0 is None:
            failures.append("control 8: reloc_verify's counts carry NO rel32_ambiguous key -- REL32 "
                            "ambiguity is not counted anywhere (this is the defect)")
        target = None
        for rva, si, rt in sec8["relocs"]:
            if rt != M.COFF_REL32 or not (val8 <= rva < val8 + sec8["rawsize"]):
                continue
            s2, v2 = M._sym_function(cf8, cf8["symbols"][si])
            if s2 is None or not (s2["chars"] & 0x20000000):
                continue
            lva, nhits = M.locate_in_retail(cf8, s2, v2)
            rowed = M.row_start_at(lva) is not None
            ident = M.func_identical_in_retail(cf8, s2, v2, lva) is True
            if nhits == 1 and rowed and ident:
                nm = cf8["symbols"][si]["name"]
                kt = sum(1 for r2, s3, t2 in sec8["relocs"]
                         if t2 == M.COFF_REL32 and val8 <= r2 < val8 + sec8["rawsize"]
                         and cf8["symbols"][s3]["name"] == nm)
                target = (s2, v2, nm, kt)
                break
        if target is None:
            failures.append("control 8: no REL32 callee of this row locates uniquely in retail, so "
                            "forcing one non-unique could not move anything -- pick a row that closes "
                            "at least one REL32 field by callee signature")
        else:
            s2t, v2t, nmt, kt = target
            keep8 = M.locate_in_retail

            def _loc8(coff, sec, value):
                if sec["idx"] == s2t["idx"] and value == v2t:
                    return None, 2      # this callee now locates TWICE: no base is knowable
                return keep8(coff, sec, value)

            M.locate_in_retail = _loc8
            try:
                ri8 = M.reloc_verify(c8_byts, C8[1], c8_tr, c8_og, C8[2])
            finally:
                M.locate_in_retail = keep8
            cc8 = ri8["counts"]
            got = cc8.get("rel32_ambiguous")
            print(f"       callee {nmt[:40]} forced NON-UNIQUE over k={kt} field(s): "
                  f"sig_ambiguous {base8['counts']['sig_ambiguous']} -> {cc8['sig_ambiguous']}, "
                  f"rel32_ambiguous {n0v} -> {'KEY ABSENT' if got is None else got}, "
                  f"rel32_closed {base8['counts']['rel32_closed']} -> {cc8['rel32_closed']}")
            if (got or 0) != n0v + kt:
                failures.append(f"control 8: forcing {kt} REL32 field(s) non-unique left "
                                f"rel32_ambiguous at {got}, expected {n0v + kt} -- the population is "
                                "still uncounted or miscounted")
            if cc8["sig_ambiguous"] != base8["counts"]["sig_ambiguous"] + kt:
                failures.append("control 8: the pooled sig_ambiguous did not move by the same k, so "
                                "the census line still counts only the DIR32 path")
            if cc8["rel32_closed"] != base8["counts"]["rel32_closed"] - kt:
                failures.append("control 8: the fields that lost their anchor were not the k expected "
                                "ones -- the patched locate did not hit the callee it claims to hit")
            bad = [f for f in ri8["fields"] if f["kind"] == "REL32" and f["status"] == "FAILED"]
            if bad:
                failures.append("control 8: an unprovable REL32 locate produced a FAILED field -- "
                                "refusing must cost verification, never manufacture a failure")
    except SystemExit as e:
        failures.append(f"control 8 aborted: {e}")

    # ---- CONTROL 9: a relocation operand's TARGET must be an ASSERTED fact ----------------------
    # The precedent is 0x00480cd0 cCameraShakeEvent::Execute (src/events2/ScriptedEvents.cpp, 0x1a B):
    # its single call names cEffectCameraShaker::StartGlobalShake at 0x0046ff90, which is DEFINED IN
    # ANOTHER COMPILAND (src/camerashaker/CameraShaker.cpp). The strict skeleton masks the operand and the
    # byte layer then skips those bytes, so the historic incident -- the same call site aimed at
    # cEventList::SetSpeed at 0x0047ff90 -- scored a clean PASS. Four things are required of the arm:
    #   GREEN   the real object's operand CLOSES against the callee's proven identity, and says so;
    #   BLIND   the same field with no identity scope is UNRESOLVED, and the byte layer PASSes the honest
    #           pairs -- if either stops being true the fixture no longer measures the hole it claims;
    #   RED     writing the WRONG function's displacement into a scratch COPY of the object (the incident,
    #           at object level) must produce a FAILED field while the byte layer STILL PASSes it. That
    #           asymmetry is the entire point: only the identity arm can see it;
    #   QUIET   an identity that is out of scope must stay UNRESOLVED with no FAILED field -- the arm may
    #           never condemn an operand it cannot name.
    print("\n== CONTROL 9: a masked operand's TARGET becomes an asserted fact (0x00480cd0)")
    try:
        import struct as _struct
        C9_OG, C9_SIZE = 0x00480cd0, 0x1a
        C9_FUNC = "?Execute@cCameraShakeEvent@@UAEXXZ"
        C9_RIGHT, C9_WRONG = 0x0046ff90, 0x0047ff90
        o9c = M.compile_obj(os.path.join(M.ROOT, "src", "events2", "ScriptedEvents.cpp"),
                            "base", FLAGS, INC)
        o9k = M.compile_obj(os.path.join(M.ROOT, "src", "camerashaker", "CameraShaker.cpp"),
                            "base", FLAGS, INC)
        b9c = open(o9c, "rb").read()
        b9k = open(o9k, "rb").read()
        og9 = M.normalize_all(M.extract_va_range(M.og_disasm_cached(), C9_OG, C9_SIZE))
        tr9 = M.extract_obj_func(M.disasm(o9c, "base"), C9_FUNC, C9_SIZE)
        idx9 = M.CalleeIndex()
        idx9.add_obj(b9c)
        idx9.add_obj(b9k)

        def run9(obj, triples, index):
            return M.reloc_verify(obj, C9_FUNC, triples, og9, C9_OG, callee_index=index)

        def rel9(ri):
            return [f for f in ri["fields"] if f["kind"] == "REL32"]

        def byte_ok9(triples):
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                ok = M.report(og9, M.normalize_all(triples), brief=True)
            return ok

        g9 = rel9(run9(b9c, tr9, idx9))
        if len(g9) != 1:
            failures.append(f"control 9: the 0x1a body has {len(g9)} REL32 operand(s), expected exactly 1")
        elif g9[0]["status"] != "CLOSED" or g9[0]["base"] != C9_RIGHT:
            failures.append("control 9 GREEN: the real operand did not close on 0x%08x (status %s, base %s)"
                            % (C9_RIGHT, g9[0]["status"], g9[0].get("base")))
        elif g9[0].get("base_src") != "callee-obj-signature":
            failures.append("control 9 GREEN: it closed by %s, not by the callee-identity arm, so the "
                            "control is not testing what it claims" % g9[0].get("base_src"))
        else:
            print("   GREEN   operand target PROVEN 0x%08x via %s (identity of the named symbol)"
                  % (g9[0]["base"], g9[0]["base_src"]))
        blind9 = rel9(run9(b9c, tr9, None))[0] if len(rel9(run9(b9c, tr9, None))) == 1 else None
        if blind9 is None or blind9["status"] != "UNRESOLVED":
            failures.append("control 9 BLIND: with no identity scope the field is %s -- the fixture no "
                            "longer measures the hole this arm exists to close"
                            % (None if blind9 is None else blind9["status"]))
        if not byte_ok9(tr9):
            failures.append("control 9 BLIND: the byte layer does not PASS the honest pairs, so the "
                            "control cannot show that the mask -- not the bytes -- was the hole")
        c9 = M.coff_obj(b9c)
        s9, v9 = M._sym_function(c9, next(s for s in c9["symbols"]
                                          if s["name"] == C9_FUNC and s["secnum"] > 0))
        d9, planted9 = bytearray(b9c), 0
        for rva9, _si9, t9 in s9["relocs"]:
            if t9 == M.COFF_REL32 and v9 <= rva9 < v9 + C9_SIZE:
                _struct.pack_into("<i", d9, s9["ptrraw"] + rva9,
                                  C9_WRONG - (C9_OG + (rva9 - v9) + 4))
                planted9 += 1
        if planted9 != 1:
            failures.append(f"control 9 RED: planted {planted9} relocation field(s), expected 1")
        else:
            tmp9 = os.path.join(os.environ["TEMP"], "lr2_c9_tampered.obj")
            with open(tmp9, "wb") as fh:
                fh.write(bytes(d9))
            tr9b = M.extract_obj_func(M.disasm(tmp9, "base"), C9_FUNC, C9_SIZE)
            r9b = run9(bytes(d9), tr9b, idx9)
            bad9 = [f for f in rel9(r9b) if f["status"] == "FAILED"]
            if not bad9:
                failures.append("control 9 RED: an operand rewritten to reach the WRONG OG function "
                                "produced no FAILED field -- the wrong-callee class is still invisible")
            elif not byte_ok9(tr9b):
                failures.append("control 9 RED: the byte layer itself already rejects the tampered "
                                "object, so this fixture cannot credit the identity arm")
            else:
                print("   RED     wrong target FAILED while the byte layer still PASSes the same object")
                print("           %s" % bad9[0]["why"][:160])
            q9 = run9(b9c, tr9, M.CalleeIndex())
            if q9["failed"]:
                failures.append("control 9 QUIET: an operand whose callee is out of scope produced a "
                                "FAILED field -- the arm asserted a target it never proved")
            else:
                print("   QUIET   callee out of scope -> %s, no failure (no invented target)"
                      % rel9(q9)[0]["status"])
    except SystemExit as e:
        failures.append(f"control 9 aborted: {e}")

    print("\n== CONTROL 10: distinct icon table fields establish a declared DIR32 base")
    try:
        control_distinct_array_fields()
        print("   Correct target confirmed, wrong addend rejected, unsupported identities unresolved.")
    except (AssertionError, KeyError, StopIteration, SystemExit) as exc:
        failures.append(f"control 10: {exc}")

    print("\n== CONTROL 11: an addend printed as a number closes only at the declared address")
    lines = [M.norm_insn(t) for t in ("mov eax,dword ptr [esi-4]", "mov eax,dword ptr [esi-8]",
                                      "mov eax,dword ptr [esi+530C78h]")]
    if len(set(lines)) != 3 or not lines[0].endswith("[esi-4]"):
        failures.append(f"control 11: plain negative displacements are not literal: {lines}")
    for row in LITERAL_ROWS:
        try:
            print(f"   0x{row[2]:08x} {control_literal_addend(*row)}")
        except (AssertionError, KeyError, StopIteration, SystemExit) as exc:
            failures.append(f"control 11: {exc}")

    run_switch_tables(failures)

    try:
        print(f"   0x004a2550 {control_local_static()}")
    except (AssertionError, KeyError, StopIteration) as exc:
        failures.append(f"control 13: {exc}")

    print()
    if failures:
        print("UNIT CONTROLS: FAILED")
        for f in failures:
            print("  -", f)
        return 1
    print("UNIT CONTROLS: OK -- six rows close by arithmetic; a perturbed addend FAILS; js/jns "
          "untouched; obj-path aliasing cannot leak a variant; a near-match anchor is refused; "
          "no verdict depends on adjudication ORDER; disagreeing cross-function anchors fire "
          "base_conflict; a non-unique REL32 locate is counted; a cross-compiland call target is "
          "PROVEN, the same call aimed at the wrong OG function FAILS while the byte layer still "
          "PASSes it, and an out-of-scope callee is never condemned")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
