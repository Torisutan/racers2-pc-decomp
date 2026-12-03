#!/usr/bin/env python3
"""tu_gaps.py -- per-TU completion frontier for the LR2 decomp.

The prospect.py shape-sweep (factories / ??_G dtors / const leaves) is exhausted, but that only covered
self-anchoring SHAPES. The broader byte-matchable surface is the small/medium LOGIC methods of known
classes -- accessors, Add/Remove/Find, Reset, bookkeeping -- which no regex finds but which byte-match
once reconstructed. This tool measures that surface per canonical-home .cpp using the PS2 oracle
(ps2_symbols.json) cross-referenced against status.json:

  --survey            rank every owner .cpp by MISSING-SMALL functions (the byte-matchable frontier)
  --owner "AI System.cpp"   detailed gap for one TU: each oracle fn -> DONE / FLOOR / MISSING + size

"MISSING-SMALL" = an oracle function <= --small bytes (default 256) with no status.json entry. These are
the likely-byte-matchable methods to reconstruct next (bottom-up: smallest first, deps resolve first).
It does NOT prove matchability (some small fns floor on x87/reg-alloc, some PS2 ctors are PC-inlined) --
it points you at the richest clean-surface TU so you stop guessing where to look.

Method: match an oracle function to a status.json entry by normalized ps2_name (lowercased, spaces
stripped, params dropped). A name present in status.json (any state) counts as covered; DONE vs
REIMPLEMENTED is read from the entry.
"""
import argparse, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PS2 = os.path.join(ROOT, "tools", "ps2_symbols.json")
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")

# PS2 non-game / library owners to skip in --survey (CRT, Sony libs, boot).
SKIP_OWNER = re.compile(r"(?i)\.(s|o)$|lib|klib|crt0|^main\.cpp$|sdr_main|filestub")

# Owners whose PC build is PLATFORM-DIVERGENT from the PS2 oracle -- either PS2-only (no PC twin) or a
# different PC middleware (DX8 render / DirectSound / DirectInput / DirectShow / DirectPlay). Their oracle
# functions do NOT map to matchable PC functions; the survey flags them so you don't chase them. NOT a
# skip -- a few (e.g. render-object names) still transfer by behavior -- just a "verify twin exists" flag.
PC_DIVERGENT = {
    "ps2 renderer setup.cpp", "ps2 rendering.cpp", "ps2 render terrain.cpp", "ps2 inputs.cpp",
    "sound engine.cpp", "network.cpp", "videodec.c", "video.cpp", "movie.cpp",
    "ps2 memory card.cpp", "ps2 texture.cpp", "ps2 model.cpp", "pad.cpp",
}


def norm(name):
    """Normalize a demangled symbol for matching: drop params, lowercase, strip spaces/leading '~'."""
    if not name:
        return ""
    base = name.split("(")[0]
    return re.sub(r"\s+", "", base).lower().lstrip("~")


def load_oracle():
    d = json.load(open(PS2, encoding="utf-8", errors="replace"))
    out = {}  # owner -> list of (name, size)
    for f in d["functions"]:
        if f.get("section") != ".text":
            continue
        owner = f.get("owner") or "(none)"
        nm = f.get("name") or ""
        if nm == ".text" or not nm:
            continue
        out.setdefault(owner, []).append((nm, f.get("size", 0)))
    return out


def load_status():
    d = json.load(open(STATUS, encoding="utf-8", errors="replace"))
    covered = {}  # norm(ps2_name) -> state
    for v in d.get("functions", {}).values():
        if not isinstance(v, dict):
            continue
        n = norm(v.get("ps2_name", ""))
        if n:
            # DONE wins over REIMPLEMENTED if a name appears twice
            prev = covered.get(n)
            st = v.get("state", "")
            if prev != "DONE":
                covered[n] = st
    return covered


def gap_for(owner_fns, covered, small):
    done = floor = missing = missing_small = 0
    rows = []
    for nm, size in owner_fns:
        n = norm(nm)
        st = covered.get(n)
        if st == "DONE":
            tag = "DONE"; done += 1
        elif st in ("REIMPLEMENTED", "DECOMPILED", "IDENTIFIED"):
            tag = "FLOOR"; floor += 1
        else:
            tag = "MISSING"; missing += 1
            if size <= small:
                missing_small += 1
        rows.append((size, tag, nm))
    return rows, dict(done=done, floor=floor, missing=missing, missing_small=missing_small)


def main():
    ap = argparse.ArgumentParser(description="Per-TU completion frontier (oracle x status.json).")
    ap.add_argument("--owner", help="detailed gap for one owner .cpp (substring match)")
    ap.add_argument("--survey", action="store_true", help="rank all owners by missing-small functions")
    ap.add_argument("--small", type=int, default=256, help="max bytes to count a missing fn as 'small' (default 256)")
    ap.add_argument("--limit", type=int, default=30, help="rows to show")
    args = ap.parse_args()

    oracle = load_oracle()
    covered = load_status()

    if args.owner:
        matches = [o for o in oracle if args.owner.lower() in o.lower()]
        if not matches:
            sys.exit(f"no owner matching '{args.owner}'. Try --survey.")
        for owner in matches:
            rows, s = gap_for(oracle[owner], covered, args.small)
            print(f"== {owner} == {len(rows)} oracle fns | {s['done']} DONE, {s['floor']} FLOOR, "
                  f"{s['missing']} MISSING ({s['missing_small']} small<= {args.small}B)")
            for size, tag, nm in sorted(rows, key=lambda r: (r[1] != "MISSING", r[0])):
                mark = {"DONE": "  ", "FLOOR": "~ ", "MISSING": ">>"}[tag]
                print(f"   {mark} {size:5d}  {tag:7s} {nm}")
            print()
        return

    # survey
    ranked = []
    for owner, fns in oracle.items():
        if SKIP_OWNER.search(owner):
            continue
        _, s = gap_for(fns, covered, args.small)
        if s["missing_small"] > 0:
            ranked.append((s["missing_small"], s["missing"], s["done"], s["floor"], len(fns), owner))
    ranked.sort(reverse=True)
    print(f"TU-completion frontier -- owners by MISSING-SMALL (<= {args.small}B) oracle fns.")
    print(f"(byte-matchable-surface proxy; NOT a guarantee. Pick a container/logic TU, avoid FP/physics/render.)\n")
    print(f"  {'miss<=S':>7} {'miss':>5} {'done':>5} {'flr':>4} {'total':>5}  owner  (DIVERGENT = PC middleware/PS2-only, unlikely matchable)")
    for ms, miss, done, floor, tot, owner in ranked[:args.limit]:
        div = "  [DIVERGENT]" if owner.lower() in PC_DIVERGENT else ""
        print(f"  {ms:7d} {miss:5d} {done:5d} {floor:4d} {tot:5d}  {owner}{div}")
    print(f"\n{len(ranked)} owners have missing-small fns. Detailed: --owner \"<name>\". "
          f"Next: pick one, gap-list it, reconstruct MISSING smallest-first, PS2-confirm names, match_function_2.")


if __name__ == "__main__":
    main()
