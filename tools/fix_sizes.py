#!/usr/bin/env python3
"""fix_sizes.py - repair the pc_size values size_audit.py proves are wrong, and re-bless the goldens
those wrong sizes clipped.

THE DEFECT (found 2026-07-17, foyer TU): a pc_size measured short clips the bless window, so the
golden is blessed WITHOUT its final instruction -- and the diff still scores 100%, because
match_function bounds OUR capture to the same og_size and clips both sides identically. The ledger
reads "100% byte-match" for a window that never contained the `ret`.

SCOPE -- deliberately narrow. Only the two classes size_audit.py can PROVE are defective:
  * TRUNCATED: the last instruction captured by [addr, addr+pc_size) is not a terminator, i.e. the
    ret/jmp starts at or after the window end and is lost. True size = scan forward to the first
    terminator, stopping at padding.
  * OVERLONG: the window ends in nop/int3 alignment padding. True size = drop the trailing padding.
RAGGED sizes (the window ends mid-instruction but still CAPTURES the terminator, because
extract_va_range selects on START address) are left alone: nothing is lost and matching is unaffected.

A REJECTED APPROACH, recorded so nobody retries it: deriving true size from function_census.json
entry boundaries. Not every tracked address is a census entry, so boundary() silently returns a
far-away entry and the "true size" swallows whole neighbouring functions -- it claimed an 11-byte
cGameManager dtor was 0xcbf (854 instructions). It also disagreed with size_audit (400 vs 160
findings), which is what exposed it. If two derivations disagree, do not apply either.

Goldens are regenerated straight from the OG disassembly (a golden IS the OG skeleton; no compile).
If a re-blessed golden then FAILS verify_tu, that is the truth surfacing -- the function's tail never
matched. Always run verify_tu afterwards.

  python tools/fix_sizes.py --dry-run
  python tools/fix_sizes.py --apply
"""
from __future__ import annotations
import argparse, bisect, collections, io, json, os, shutil, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
TERMINAL = ("ret", "retn", "jmp")
PAD = ("nop", "int3", "npad")


def og_index(og_lines):
    """addr -> (mnemonic, length) + sorted addrs + raw text. Built ONCE: og_disasm_cached() re-reads a
    multi-megabyte listing per call, so calling it in a loop looks like a hang."""
    rows = []
    for ln in og_lines:
        m = M.INSN.match(ln)
        if m:
            rows.append((int(m.group(1), 16), m.group(3).split()[0].lower(), m.group(3)))
    rows.sort()
    idx, text = {}, {}
    for i, (a, mn, tx) in enumerate(rows):
        nxt = rows[i + 1][0] if i + 1 < len(rows) else a + 1
        idx[a] = (mn, max(nxt - a, 1))
        text[a] = tx
    return idx, [a for a, _, _ in rows], text


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()
    if not (a.apply or a.dry_run):
        print("pass --dry-run or --apply", file=sys.stderr)
        return 2

    d = json.load(io.open(STATUS, encoding="utf-8"), object_pairs_hook=collections.OrderedDict)
    idx, addrs, text = og_index(M.og_disasm_cached())

    fixes, suspect = [], []   # (va_s, rec, true, kind, record)
    for va_s, r in sorted(d["functions"].items()):
        try:
            va, rec = int(va_s, 16), int(str(r.get("pc_size")), 16)
        except (TypeError, ValueError):
            continue
        if va not in idx or rec <= 0:
            continue
        lo, hi = bisect.bisect_left(addrs, va), bisect.bisect_left(addrs, va + rec)
        win = addrs[lo:hi]
        if not win:
            continue
        mn = idx[win[-1]][0]

        if mn in PAD:                                  # OVERLONG: strip trailing padding
            w = list(win)
            while w and idx[w[-1]][0] in PAD:
                w.pop()
            if w:
                fixes.append((va_s, rec, w[-1] + idx[w[-1]][1] - va, "OVERLONG", r))
            continue
        if mn in TERMINAL:                             # OK or merely ragged -> leave alone
            continue

        # TRUNCATED: walk forward to the first terminator; stop at padding (never cross into the
        # next function).
        ts = None
        for x in addrs[hi:]:
            m2, l2 = idx[x]
            if m2 in TERMINAL:
                ts = (x + l2) - va
                break
            if m2 in PAD:
                break
        if not ts:
            suspect.append((va_s, rec, None, "no terminator before padding", r))
            continue
        # PRINCIPLED BOUND: what is missing is exactly ONE terminator instruction, so the byte delta
        # can only be 1..5 (ret=1, ret imm16=3, jmp rel32=5). A larger delta means the forward scan ran
        # past the function's real end -- into an inline jump TABLE (cNPCTextManager::GetNPCList is a
        # known switch-table function, +75) or into the next function. Refuse those; they need a real
        # boundary, not a scan.
        if not (1 <= ts - rec <= 5):
            suspect.append((va_s, rec, ts, f"delta {ts - rec:+d} exceeds one terminator (1..5)", r))
            continue
        fixes.append((va_s, rec, ts, "TRUNCATED", r))

    if suspect:
        print("=" * 88)
        print(f"SUSPECT — NOT auto-fixed ({len(suspect)}). The scan cannot bound these safely; they need")
        print("a real function boundary (Ghidra), not a forward scan.")
        print("=" * 88)
        for va_s, rec, ts, why, r in suspect:
            shown = hex(ts) if ts else "?"
            print(f"  {va_s}  0x{rec:x} -> {shown:<7} {why:<44} {(r.get('ps2_name') or '')[:34]}")
        print()

    print(f"{len(fixes)} sizes to repair "
          f"({sum(1 for f in fixes if f[3] == 'TRUNCATED')} truncated, "
          f"{sum(1 for f in fixes if f[3] == 'OVERLONG')} overlong)\n")

    reblessed = []
    for va_s, rec, ts, kind, r in fixes:
        delta = ts - rec
        print(f"  {kind:<9} {va_s}  0x{rec:x} -> 0x{ts:x} ({delta:+d})  {(r.get('ps2_name') or '')[:46]}")
        g = r.get("golden")
        if not g:
            continue
        gp = os.path.join(ROOT, g.replace("/", os.sep))
        if not os.path.exists(gp):
            print(f"            WARN golden missing: {g}")
            continue
        va = int(va_s, 16)
        lo, hi = bisect.bisect_left(addrs, va), bisect.bisect_left(addrs, va + ts)
        skel = M.normalize_all([text[x] for x in addrs[lo:hi]])
        old = [l for l in (x.strip() for x in io.open(gp, encoding="utf-8")) if l]
        if skel == old:
            continue
        reblessed.append((gp, skel, len(old), len(skel)))

    print(f"\n{len(reblessed)} goldens change ({', '.join(f'{o}->{n}' for _, _, o, n in reblessed[:12])}"
          f"{' ...' if len(reblessed) > 12 else ''} insns)")

    # Sanity gate: this repair adds a lost terminator (or drops padding). A golden whose instruction
    # count moves by more than a couple means the derivation is wrong again -- refuse rather than
    # corrupt 292 goldens like the census-boundary version nearly did.
    wild = [(os.path.basename(p), o, n) for p, _, o, n in reblessed if abs(n - o) > 3]
    if wild:
        print("\nREFUSING TO APPLY — these goldens change by more than 3 instructions, which this")
        print("repair should never do. Re-check the derivation:")
        for name, o, n in wild[:10]:
            print(f"    {name}: {o} -> {n}")
        return 1

    if a.apply:
        for va_s, rec, ts, kind, r in fixes:
            r["pc_size"] = hex(ts)
        for gp, skel, _, _ in reblessed:
            shutil.copy2(gp, gp + ".pre_sizefix")
            io.open(gp, "w", encoding="utf-8", newline="\n").write("\n".join(skel) + "\n")
        shutil.copy2(STATUS, STATUS + ".pre_sizefix")
        io.open(STATUS, "w", encoding="utf-8", newline="\n").write(
            json.dumps(d, ensure_ascii=False, indent=1) + "\n")
        print(f"\nAPPLIED: {len(fixes)} pc_size values, {len(reblessed)} goldens re-blessed.")
        print("Backups: *.pre_sizefix . Now run verify_tu.py on every touched module.")
    else:
        print(f"\nDRY RUN: would update {len(fixes)} pc_size values, re-bless {len(reblessed)} goldens.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
