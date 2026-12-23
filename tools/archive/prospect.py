#!/usr/bin/env python3
"""prospect.py -- start-of-session target finder for the LR2 decomp.

Scans `LEGO Racers 2.exe` .text for GUARANTEED-CLEAN, SELF-ANCHORING function shapes (the ones that
byte-match reliably once you have the exact size + a declared-only callee), cross-references each hit
against status.json's DONE/tracked set, and prints the UN-DONE candidates with everything you need to
reconstruct them (VA, decoded size immediate, callee VA). No Ghidra required -- reads the exe bytes
directly (PE32 file-offset<->VA mapping, same as match_function.py).

Why: picking a target used to mean exploring subsystem-by-subsystem and hoping for a clean vein. These
shapes byte-match regardless of the class NAME (size is an immediate, callee is a masked reloc), so a
hit that isn't in status.json is a near-instant byte-match win -- you only need to attribute the class.

Usage:
  python tools/prospect.py                 # all shapes, un-done only, compact
  python tools/prospect.py --shape factory # one shape
  python tools/prospect.py --all           # include already-DONE hits too
  python tools/prospect.py --limit 40      # cap per-shape listing (default 25)

Shapes (all self-anchoring = a hit is reliably a function START, not a mid-body coincidence):
  factory   cRegisterX::MakeGameObj  -- push <size>; new; test; jz; ...; call ctor; ret 8   (BYTE-CLEAN)
  sddtor    scalar-deleting dtor ??_G -- push esi; mov esi,ecx; call ~; test [esp+8],1; ...  (BYTE-CLEAN)
  objsize   GetObjectSize/const-getter -- (pad) mov eax,<imm32>; ret                          (verify anchor)
"""
import argparse, os, re, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OG_EXE = os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
DEFERS = os.path.join(ROOT, "docs", "evidence", "_audit", "prospect_defers.json")
# Game-code region (function_census_note): everything past ~0x5077c0 is CRT/import-thunk, out of scope.
GAME_LO, GAME_HI = 0x00401000, 0x005077c0


def load_text_section():
    """Return (text_bytes, text_vaddr) for the exe's .text section."""
    if not os.path.exists(OG_EXE):
        sys.exit(f"OG exe not found at {OG_EXE}")
    data = open(OG_EXE, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        sys.exit("bad PE signature in OG exe")
    _, nsec, _, _, _, optsz, _ = struct.unpack_from("<HHIIIHH", data, pe + 4)
    imgbase = struct.unpack_from("<I", data, pe + 24 + 28)[0]
    secoff = pe + 24 + optsz
    for i in range(nsec):
        name, vsize, vaddr, rawsz, rawptr = struct.unpack_from("<8sIIII", data, secoff + i * 40)
        if name.rstrip(b"\0") == b".text":
            return data[rawptr:rawptr + rawsz], imgbase + vaddr
    sys.exit("no .text section found")


def load_done_and_tracked():
    """Return (done_set, tracked_set) of int VAs from status.json (tolerant of non-utf8 bytes)."""
    import json
    done, tracked = set(), set()
    try:
        d = json.load(open(STATUS, encoding="utf-8", errors="replace"))
    except Exception as e:
        print(f"  (warn: could not read status.json: {e})", file=sys.stderr)
        return done, tracked
    for k, v in d.get("functions", {}).items():
        try:
            va = int(k, 16)
        except ValueError:
            continue
        tracked.add(va)
        if isinstance(v, dict) and v.get("state") == "DONE":
            done.add(va)
    return done, tracked


def load_defers():
    """Return {int_va: reason} of prospect hits blocked from a confident match (no PS2 identity etc.)."""
    import json
    out = {}
    if not os.path.exists(DEFERS):
        return out
    try:
        d = json.load(open(DEFERS, encoding="utf-8"))
    except Exception as e:
        print(f"  (warn: could not read prospect_defers.json: {e})", file=sys.stderr)
        return out
    for k, reason in d.get("defers", {}).items():
        try:
            out[int(k, 16)] = reason
        except ValueError:
            continue
    return out


def rel32(text, off, next_off_va, tbase):
    """Decode a rel32 CALL/JMP target VA. off = position of the rel32 dword; next_off_va = VA after it."""
    rel = struct.unpack_from("<i", text, off)[0]
    return next_off_va + rel


# Each shape: (name, compiled regex over raw bytes, extractor(m, va_of_match)->dict of decoded fields)
def build_shapes():
    shapes = {}

    # factory: 68 <size32> E8 <newrel> 83 C4 04 85 C0 74 0F 8B 4C 24 08 51 8B C8 E8 <ctorrel> C2 08 00
    fac_re = re.compile(
        rb"\x68(....)\xe8....\x83\xc4\x04\x85\xc0\x74\x0f\x8b\x4c\x24\x08\x51\x8b\xc8\xe8(....)\xc2\x08\x00",
        re.DOTALL)

    def fac_ex(m, va, tbase, mstart):
        size = struct.unpack("<I", m.group(1))[0]
        ctor_rel_off = m.start(2)
        ctor_va = va + (m.start(2) - mstart) + 4 + struct.unpack("<i", m.group(2))[0]
        return {"size": f"0x{size:x}", "ctor": f"0x{ctor_va:08x}"}
    shapes["factory"] = (fac_re, fac_ex, "cRegisterX::MakeGameObj (new(size)+ctor) -- BYTE-CLEAN template")

    # sddtor (scalar deleting dtor ??_G): 56 8B F1 E8 <dtorrel> F6 44 24 08 01 74 09 56 E8 <delrel> 83 C4 04 8B C6 5E C2 04 00
    sd_re = re.compile(
        rb"\x56\x8b\xf1\xe8(....)\xf6\x44\x24\x08\x01\x74\x09\x56\xe8(....)\x83\xc4\x04\x8b\xc6\x5e\xc2\x04\x00",
        re.DOTALL)

    def sd_ex(m, va, tbase, mstart):
        dtor_va = va + (m.start(1) - mstart) + 4 + struct.unpack("<i", m.group(1))[0]
        return {"realdtor": f"0x{dtor_va:08x}"}
    shapes["sddtor"] = (sd_re, sd_ex, "scalar-deleting dtor ??_G -- BYTE-CLEAN (declared-only RealDtor)")

    # objsize: (pad 90/CC) B8 <imm32> C3   -- const-returning leaf (GetObjectSize etc). Anchor on preceding pad.
    os_re = re.compile(rb"[\x90\xcc]\xb8(....)\xc3", re.DOTALL)

    def os_ex(m, va, tbase, mstart):
        # match starts at the pad byte; the function starts one byte in (the B8).
        val = struct.unpack("<I", m.group(1))[0]
        return {"returns": f"0x{val:x}", "_va_adjust": 1}
    shapes["objsize"] = (os_re, os_ex, "const-return leaf `mov eax,imm;ret` (GetObjectSize/getter) -- verify anchor")

    return shapes


def main():
    ap = argparse.ArgumentParser(description="Find un-done guaranteed-clean byte-match targets in the OG exe.")
    ap.add_argument("--shape", choices=["factory", "sddtor", "objsize"], help="only this shape")
    ap.add_argument("--all", action="store_true", help="also show already-DONE / tracked hits")
    ap.add_argument("--defers", action="store_true", help="also list DEFER hits (blocked from a confident match) with reasons")
    ap.add_argument("--limit", type=int, default=25, help="max un-done listed per shape (default 25)")
    args = ap.parse_args()

    text, tbase = load_text_section()
    done, tracked = load_done_and_tracked()
    defers = load_defers()
    shapes = build_shapes()
    if args.shape:
        shapes = {args.shape: shapes[args.shape]}

    print(f"prospect: .text @0x{tbase:08x} (+0x{len(text):x}) | status.json: {len(done)} DONE, "
          f"{len(tracked)} tracked | {len(defers)} deferred | game region 0x{GAME_LO:x}-0x{GAME_HI:x}\n")

    grand_new = 0
    for name, (rx, ex, desc) in shapes.items():
        rows = []
        for m in rx.finditer(text):
            mstart = m.start()
            va = tbase + mstart
            fields = ex(m, va, tbase, mstart)
            va += fields.pop("_va_adjust", 0)
            if not (GAME_LO <= va < GAME_HI):
                continue
            if va in done:
                state = "DONE"
            elif va in defers:
                state = "DEFER"
            elif va in tracked:
                state = "tracked"
            else:
                state = "NEW"
            rows.append((va, state, fields))
        new = [r for r in rows if r[1] == "NEW"]
        deferred = [r for r in rows if r[1] == "DEFER"]
        grand_new += len(new)
        print(f"== {name} == {desc}")
        print(f"   {len(rows)} hits | {len(new)} NEW (actionable) | {len(deferred)} DEFER | "
              f"{sum(1 for r in rows if r[1]=='DONE')} done | {sum(1 for r in rows if r[1]=='tracked')} tracked")
        show = rows if args.all else (new + deferred if args.defers else new)
        for va, state, fields in show[:args.limit]:
            fs = "  ".join(f"{k}={v}" for k, v in fields.items())
            if state == "NEW":
                tag = ""
            elif state == "DEFER":
                tag = f"  [DEFER: {defers.get(va,'')[:110]}]"
            else:
                tag = f"  [{state}]"
            print(f"     0x{va:08x}  {fs}{tag}")
        if not args.all and not args.defers and len(new) > args.limit:
            print(f"     ... +{len(new) - args.limit} more (raise --limit)")
        print()

    print(f"TOTAL NEW (actionable) clean candidates: {grand_new}. "
          f"Each byte-matches once you supply the exact size + a declared-only callee; then CONFIRM the class "
          f"via the PS2 oracle (never guess) and match_function_2 --bless. `--defers` lists blocked hits + why.")
    print("  CAVEAT: a NEW hit may be an ICF fold-alias of an already-matched body (identical bytes) -- "
          "check_dup_addr.py / --bless will flag it; record as an alias_golden, don't double-count.")


if __name__ == "__main__":
    main()
