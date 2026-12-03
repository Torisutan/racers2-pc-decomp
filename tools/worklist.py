#!/usr/bin/env python3
"""worklist.py -- a ready-to-reconstruct, easy->hard byte-match worklist for the LR2 decomp.

The point: STOP THE SEARCHING GAME. tu_gaps.py tells you which TU has clean surface, but you still have
to hunt each function's PC address (references_to / hex-search). This tool joins the body-correlation
BRIDGE (docs/evidence/_audit/ps2_name_proposals.json -- ps2_correlate's PS2-name<->PC-addr fingerprints)
with status.json and the PS2 oracle, drops anything already tracked, scores every remaining target
easy->hard, and prints rows you can act on directly:

    score  PC-addr    size  PS2-addr   proposed PS2 name                         owner            conf

Each row is a REAL untracked PC function with a KNOWN address + size, a strong PS2-map name/owner (the
CLASS + .cpp home are reliable; the exact METHOD can be a sibling -- confirm the body before blessing),
and the PS2 twin address so you can decompile both sides immediately.

Easy->hard score (lower = easier) = pc_size * name_category * confidence:
  * name category  -- accessors/lifecycle/containers (Get/Set/Add/Return/Init/Shutdown/End/ctor/dtor...)
    are discounted; FP/render/physics/switch names (Update/Render/Draw/Camera/Light/Matrix/SetUp/Build...)
    are penalised. It is a HEURISTIC, not a guarantee -- a small accessor can still x87/reg-alloc floor.
  * confidence     -- HIGH proposals are trusted; lower-confidence names get a penalty (name less certain).
DIVERGENT owners (PC middleware / PS2-only: render/sound/input/net) are excluded unless --include-divergent.

Usage:
  python tools/worklist.py                      # global easy->hard, proposal-backed (PC addr known)
  python tools/worklist.py --owner "Menu Box"   # one TU
  python tools/worklist.py --max-size 128 --top 40   # the quickest wins only
  python tools/worklist.py --by-owner           # rollup: proposal-backed easy targets per TU
  python tools/worklist.py --unproposed         # ALSO list oracle-missing fns with NO PC addr yet (Tier B)
  python tools/worklist.py --json               # machine-readable

WORKFLOW per row: decompile the PC fn @PC-addr (LEGO Racers 2.exe) AND the PS2 twin @PS2-addr
(SLES_504.43), confirm the body matches the proposed name (docs/ai/naming.md body-correlation), then
reconstruct + match_function_2. Promote a confirmed name to a status.json IDENTIFIED/DONE entry.
"""
import argparse, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PS2 = os.path.join(ROOT, "tools", "ps2_symbols.json")
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
PROPOSALS = os.path.join(ROOT, "docs", "evidence", "_audit", "ps2_name_proposals.json")

# Reuse tu_gaps' divergence set (PC middleware / PS2-only owners whose oracle fns don't map to matchable PC).
PC_DIVERGENT = {
    "ps2 renderer setup.cpp", "ps2 rendering.cpp", "ps2 render terrain.cpp", "ps2 inputs.cpp",
    "sound engine.cpp", "network.cpp", "videodec.c", "video.cpp", "movie.cpp",
    "ps2 memory card.cpp", "ps2 texture.cpp", "ps2 model.cpp", "pad.cpp", "ps2 lighting.cpp",
}

# name categories (matched on the bare method name, after the last '::', params dropped)
CLEAN = re.compile(r"(?i)^~|^(get|set|add|return|remove|reset|init|initialise|initialize|shutdown|end|"
                   r"destroy|clear|is|has|count|find|store|enable|disable|free|append|insert|push|pop|"
                   r"register|attach|detach|contains|empty|size|length|next|prev|first|last)")
HARD = re.compile(r"(?i)(update|render|draw|physics|collision|calculate|interpolat|matrix|quat|rotat|"
                  r"vector|camera|light|shadow|normali|setup|build|spline|particle|time|fade|scroll|"
                  r"animat|bounds|viewport|clip|project|transform|blend|lerp|solve|integrate)")
MEDIUM = re.compile(r"(?i)(select|apply|process|make|handle|manage|^do[A-Z]|dispatch|tick|step|advance)")


def norm(name):
    if not name:
        return ""
    return re.sub(r"\s+", "", name.split("(")[0]).lower().lstrip("~")


def method_of(ps2_name):
    """bare method name (after last '::', before params) for category scoring."""
    base = ps2_name.split("(")[0]
    return base.split("::")[-1] if "::" in base else base


def addr_int(a):
    try:
        return int(str(a), 16) if not str(a).startswith("0x") else int(str(a), 16)
    except Exception:
        return None


def load_status_names_and_addrs():
    d = json.load(open(STATUS, encoding="utf-8", errors="replace"))
    names, addrs = set(), set()
    # The dict KEY is the authoritative pc_addr (schema). Some entries are malformed -- state=DONE with a
    # golden but a NULL pc_addr/ps2_name field (e.g. the Builder Common cScrollingMenu backfill gap); keying
    # off the map key too means they're still excluded from the worklist instead of showing as stale.
    for k, v in d.get("functions", {}).items():
        if not isinstance(v, dict):
            continue
        n = norm(v.get("ps2_name", ""))
        if n:
            names.add(n)
        for a in (k, v.get("pc_addr", "")):
            ai = addr_int(a)
            if ai is not None:
                addrs.add(ai)
    return names, addrs


def load_ps2_addr_by_name():
    d = json.load(open(PS2, encoding="utf-8", errors="replace"))
    out = {}  # norm(name) -> (addr, size)   (first .text hit wins)
    for f in d["functions"]:
        if f.get("section") != ".text":
            continue
        nm = f.get("name") or ""
        if not nm or nm == ".text":
            continue
        out.setdefault(norm(nm), (f.get("addr"), f.get("size", 0)))
    return out, d


def score_row(pc_size, ps2_name, conf):
    m = method_of(ps2_name)
    # HARD keywords OVERRIDE the accessor prefix: "SetUpLights"/"ResetAnimParams"/"SetClipWindow" start with
    # Set/Reset but are FP/render/build work, so check HARD (anywhere in the name) before CLEAN (a prefix).
    if HARD.search(m):
        cat, mult = "hard", 2.2
    elif CLEAN.search(m):
        cat, mult = "clean", 0.5
    elif MEDIUM.search(m):
        cat, mult = "medium", 1.5
    else:
        cat, mult = "logic", 1.0
    cmult = {"HIGH": 1.0, "MED": 1.4, "MEDIUM": 1.4, "LOW": 2.0}.get(str(conf).upper(), 1.3)
    return pc_size * mult * cmult, cat


def build_rows(include_divergent):
    prop = json.load(open(PROPOSALS, encoding="utf-8", errors="replace"))
    kept = prop.get("kept", [])
    st_names, st_addrs = load_status_names_and_addrs()
    ps2_by_name, _ = load_ps2_addr_by_name()

    rows = []
    for p in kept:
        owner = p.get("owner") or "(none)"
        if not include_divergent and owner.lower() in PC_DIVERGENT:
            continue
        name = p.get("proposed_ps2_name", "")
        nn = norm(name)
        # drop anything already tracked (done since the sweep, by name OR by PC address)
        if nn in st_names:
            continue
        if addr_int(p.get("pc_addr", "")) in st_addrs:
            continue
        size = int(p.get("pc_size", 0) or 0)
        conf = p.get("conf", "")
        sc, cat = score_row(size, name, conf)
        ps2a, _ps2sz = ps2_by_name.get(nn, (None, None))
        rows.append(dict(score=round(sc, 1), pc_addr=p.get("pc_addr"), size=size,
                         ps2_addr=(hex(ps2a) if isinstance(ps2a, int) else "-"),
                         name=name, owner=owner, conf=conf, cat=cat,
                         margin=p.get("margin"), runner_up=p.get("runner_up")))
    rows.sort(key=lambda r: r["score"])
    return rows


def load_unproposed(include_divergent, proposed_names, max_size):
    """Tier B: oracle-missing fns with NO proposal (no PC addr yet -- still need anchoring)."""
    ps2_by_name, d = load_ps2_addr_by_name()
    st_names, _ = load_status_names_and_addrs()
    rows = []
    for f in d["functions"]:
        if f.get("section") != ".text":
            continue
        nm = f.get("name") or ""
        if not nm or nm == ".text" or "::" not in nm:
            continue
        owner = f.get("owner") or "(none)"
        if not include_divergent and owner.lower() in PC_DIVERGENT:
            continue
        nn = norm(nm)
        if nn in st_names or nn in proposed_names:
            continue
        size = f.get("size", 0)
        if size == 0 or size > max_size:
            continue
        sc, cat = score_row(size, nm, "")   # no conf -> mild penalty via default
        rows.append(dict(score=round(sc, 1), pc_addr="-", size=size, ps2_addr=hex(f["addr"]),
                         name=nm, owner=owner, conf="-", cat=cat))
    rows.sort(key=lambda r: r["score"])
    return rows


def print_rows(rows, top):
    print(f"{'score':>7}  {'PC-addr':<10} {'size':>5}  {'PS2-addr':<9}  {'cat':<6} {'name':<52} owner")
    for r in rows[:top]:
        print(f"{r['score']:7.1f}  {str(r['pc_addr']):<10} {r['size']:5d}  {r['ps2_addr']:<9}  "
              f"{r['cat']:<6} {r['name'][:52]:<52} {r['owner']}")


def main():
    ap = argparse.ArgumentParser(description="Easy->hard, PS2-named, PC-addressed byte-match worklist.")
    ap.add_argument("--owner", help="filter to one owner .cpp (substring, case-insensitive)")
    ap.add_argument("--top", type=int, default=40, help="rows to show (default 40)")
    ap.add_argument("--max-size", type=int, default=100000, help="cap pc_size (focus on quick wins)")
    ap.add_argument("--include-divergent", action="store_true", help="include render/sound/input/net TUs")
    ap.add_argument("--by-owner", action="store_true", help="rollup: proposal-backed easy targets per TU")
    ap.add_argument("--unproposed", action="store_true",
                    help="ALSO list oracle-missing fns with NO PC addr yet (Tier B, need anchoring)")
    ap.add_argument("--json", action="store_true", help="machine-readable")
    args = ap.parse_args()

    rows = build_rows(args.include_divergent)
    rows = [r for r in rows if r["size"] <= args.max_size]
    if args.owner:
        rows = [r for r in rows if args.owner.lower() in r["owner"].lower()]

    if args.json:
        print(json.dumps(rows[:args.top], indent=1))
        return

    if args.by_owner:
        agg = {}
        for r in rows:
            a = agg.setdefault(r["owner"], [0, 0, 0])   # count, sum_score, min_score
            a[0] += 1; a[1] += r["score"]; a[2] = r["score"] if a[0] == 1 else min(a[2], r["score"])
        ranked = sorted(agg.items(), key=lambda kv: (-kv[1][0], kv[1][2]))
        print(f"Proposal-backed (PC-addr known) targets per TU -- {len(rows)} total, easiest-first.\n")
        print(f"  {'n':>3} {'easiest':>8}  owner")
        for owner, (n, _s, mn) in ranked[:args.top]:
            print(f"  {n:3d} {mn:8.1f}  {owner}")
        print(f"\n{len(ranked)} TUs. Detailed: --owner \"<name>\".")
        return

    scope = f" [{args.owner}]" if args.owner else ""
    print(f"Byte-match worklist{scope} -- proposal-backed (PC addr KNOWN), easy->hard. "
          f"{len(rows)} untracked targets.")
    print("Confirm each PC body vs its PS2 twin (naming.md) before blessing; CLASS+home reliable, METHOD may be a sibling.\n")
    print_rows(rows, args.top)

    if args.unproposed:
        proposed_names = {norm(r["name"]) for r in build_rows(args.include_divergent)}
        cap = args.max_size if args.max_size < 100000 else 128
        ub = load_unproposed(args.include_divergent, proposed_names, cap)
        if args.owner:
            ub = [r for r in ub if args.owner.lower() in r["owner"].lower()]
        print(f"\n--- Tier B: oracle-missing, NO PC addr yet (<= {cap}B, need anchoring via references_to/hex) ---\n")
        print_rows(ub, args.top)


if __name__ == "__main__":
    main()
