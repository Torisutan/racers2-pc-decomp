#!/usr/bin/env python3
"""size_audit.py - validate every tracked function's pc_size against the original binary.

WHY. Found 2026-07-17 in the foyer TU: `status.json` recorded pc_size=0xb for 0x0043a410 whose TRUE
size is 0xe -- short by exactly 3, the width of `ret 4` (c2 04 00). Because match_function bounds OUR
capture to the same og_size (extract_obj_func), BOTH sides got truncated identically, the diff scored
100%, and the golden was blessed WITHOUT its final instruction. The ledger said "100% byte-match" for a
window that never contained the `ret`.

THE TEST (no guessing, no oracle needed -- pure x86 structure): a function's last instruction is always
a terminator. Slice the OG at [pc_addr, pc_addr+pc_size) and look at the last instruction:
  * not a terminator            -> TRUNCATED: the recorded size is short, the golden lost its tail
  * nop/int3 padding            -> OVERLONG: the size swept in inter-function alignment padding
  * ret/jmp/int3                -> OK

For TRUNCATED entries the true size is re-derived by scanning forward to the first terminator, so the
fix is mechanical rather than eyeballed.

  python tools/size_audit.py                 # report
  python tools/size_audit.py --json out.json
"""
from __future__ import annotations
import argparse, io, json, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M
import ledger_vendor as LV        # VENDORED-row predicate (stdlib-only; spec 2026-10-16)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")

# A function's final instruction. `jmp` covers tail-calls; int3/nop are padding, handled separately.
TERMINAL = ("ret", "retn", "jmp")
PAD = ("nop", "int3", "npad")

# Verified switch/jump-table (or Ghidra-mis-split) functions whose pc_size is CORRECT but whose window
# ends on jump-table DATA, so the "last instruction must be a terminator" heuristic cannot classify
# them. Each was checked by hand this session (2026-07-17) against Ghidra + the OG; not defects.
#   0x004a21f0 cFile::OpenFile             -- 51/51 byte-match; pc_size 0x9a = code 0x8a + 16B table
#   0x004600a0 cNPCTextManager::GetNPCList -- reg-transposition floor; embedded switch table
#   0x0045faf0 cNPCTextManager::StartNPCText -- 4 inline jump tables; floor candidate (not reconstructed)
#   0x004112b0 cStoryManager::IsBonusVortexActive -- reg-alloc floor; Ghidra mis-splits at mid-body label
VERIFIED_TABLE = {"0x004a21f0", "0x004600a0", "0x0045faf0", "0x004112b0"}


def og_index():
    """addr -> (mnemonic, length). Length from the next instruction's address."""
    rows = []
    for ln in M.og_disasm_cached():
        m = M.INSN.match(ln)
        if m:
            rows.append((int(m.group(1), 16), m.group(3).split()[0].lower()))
    rows.sort()
    idx = {}
    for i, (a, mn) in enumerate(rows):
        nxt = rows[i + 1][0] if i + 1 < len(rows) else a + 1
        idx[a] = (mn, max(nxt - a, 1))
    return idx, [a for a, _ in rows]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--json")
    a = ap.parse_args()

    d = json.load(io.open(STATUS, encoding="utf-8"))
    idx, addrs = og_index()
    print(f"OG disassembly: {len(addrs)} instructions indexed\n")

    trunc, over, ragged, ok, skip = [], [], [], 0, []
    for va_s, r in sorted(d["functions"].items()):
        if va_s in VERIFIED_TABLE:
            ok += 1                      # correct size, verified; heuristic just can't read a table
            continue
        if LV.is_vendor(r):
            skip.append((va_s, "VENDORED band -- a library extent, not a function extent"))
            continue
        try:
            va = int(va_s, 16)
            size = int(str(r.get("pc_size")), 16)
        except (TypeError, ValueError):
            skip.append((va_s, "unparseable pc_addr/pc_size"))
            continue
        if size <= 0 or va not in idx:
            skip.append((va_s, "no OG instruction at pc_addr (thunk/data?)"))
            continue

        window = [x for x in addrs if va <= x < va + size]
        if not window:
            skip.append((va_s, "empty window"))
            continue
        last = window[-1]
        mn, ln = idx[last]

        # The capture rule that actually matters: extract_va_range() selects instructions whose START
        # address falls in [va, va+size). So a size landing mid-instruction still captures that
        # instruction whole -- harmless. The ONLY real defect is when the last captured instruction
        # is not a terminator, i.e. the `ret`/`jmp` starts at or after va+size and is lost.
        if mn in TERMINAL:
            if last + ln != va + size:
                ragged.append((va_s, r, size, last + ln - va))   # cosmetic: size != true end
            ok += 1
            continue
        if mn in PAD:
            over.append((va_s, r, size, mn))
            continue

        # TRUNCATED: walk forward to the first terminator and re-derive the true size
        true_size = None
        for x in addrs:
            if x < va + size:
                continue
            m2, l2 = idx[x]
            if m2 in TERMINAL:
                true_size = (x + l2) - va
                break
            if m2 in PAD:
                break
        trunc.append((va_s, r, size, mn, true_size))

    print("=" * 90)
    print(f"TRUNCATED — recorded pc_size ends mid-function ({len(trunc)})")
    print("The golden was blessed without its tail; the diff still scored 100% because BOTH sides")
    print("were clipped to the same short window.")
    print("=" * 90)
    for va_s, r, size, mn, true_size in trunc:
        g = "golden" if r.get("golden") else "  --  "
        ts = f"0x{true_size:x}" if true_size else "?"
        delta = f"+{true_size - size}" if true_size else "?"
        print(f"  {va_s}  {g}  {r.get('state','?'):<13} size=0x{size:<4x} -> {ts:<6} ({delta:>3})  "
              f"last={mn:<6} {(r.get('ps2_name') or '')[:44]}")

    print("\n" + "=" * 90)
    print(f"OVERLONG — recorded pc_size sweeps in trailing padding ({len(over)})")
    print("=" * 90)
    for va_s, r, size, mn in over:
        print(f"  {va_s}  size=0x{size:<4x} last={mn:<5} {(r.get('ps2_name') or '')[:52]}")

    print("\n" + "=" * 90)
    print(f"RAGGED (cosmetic) — pc_size does not land on the instruction end, but the terminator IS")
    print(f"captured, so nothing was lost. Matching is unaffected. ({len(ragged)})")
    print("=" * 90)
    for va_s, r, size, true_size in ragged[:8]:
        print(f"  {va_s}  size=0x{size:x} -> true 0x{true_size:x}  {(r.get('ps2_name') or '')[:50]}")
    if len(ragged) > 8:
        print(f"  ... and {len(ragged) - 8} more")

    print("\n" + "=" * 90)
    print("SUMMARY")
    print("=" * 90)
    print(f"  tracked functions : {len(d['functions'])}")
    print(f"  size OK           : {ok}")
    print(f"  TRUNCATED         : {len(trunc)}   <- REAL: terminator lost, golden blessed without its tail")
    print(f"  ragged (cosmetic) : {len(ragged)}   (size off, but terminator still captured — harmless)")
    print(f"  OVERLONG (padding): {len(over)}")
    print(f"  skipped           : {len(skip)}   (no OG insn at addr: thunks/data/ICF aliases)")

    if a.json:
        io.open(a.json, "w", encoding="utf-8").write(json.dumps({
            "truncated": [{"addr": v, "recorded": s, "true": t, "last": m,
                           "golden": r.get("golden"), "src": r.get("src"),
                           "ps2_name": r.get("ps2_name")} for v, r, s, m, t in trunc],
            "overlong": [{"addr": v, "recorded": s, "last": m} for v, r, s, m in over],
        }, indent=1))
        print(f"\nwrote {a.json}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
