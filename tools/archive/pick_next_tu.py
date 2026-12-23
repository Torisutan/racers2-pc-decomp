#!/usr/bin/env python3
"""pick_next_tu.py - rank candidate byte-match TUs (unopened .objs) for the LR2 decomp.

A dense run of consecutive small UNTRACKED functions in the image is a strong proxy for a single
unmined .obj / value-class (getters, forwarders, container ops) -- historically the cleanest
byte-match veins (see the sweep-catalogue / tu-selection-lessons auto-memories). This finds them.

Method: walk the UNIVERSE in address order -- census(non-thunk) UNION every status.json ledger row
start -- and build runs of consecutive UNTRACKED fns, each <= --small bytes (a run breaks on a tracked
fn OR a big fn). Rank by (#fns, #leaf<=32). A tight run of tiny untracked fns bounded by tracked/big
code == a candidate TU cluster.

UNIVERSE (2026-10-18, hk-coverage-denominator-ledger-nonvendor): the census alone is a FROZEN 2026-07-15
enumeration whose `size` is an entry-delta, and it lists 3,055 fewer row starts than the ledger. Walking
it missed 637 BANKED rows / 40,299 B, so a run of "untracked" fns silently swallowed already-finished
code and re-proposed it as fresh work; and it could never propose the 2,402 IDENTIFIED rows / 230,752 B
the ledger knows about but nobody has built. Sizes are the measured ledger pc_size whenever a row exists.
Evidence: docs/evidence/coverage/evidence-census-denominator-2026-10-18.md.

CAVEAT: a run can straddle two adjacent .objs (e.g. a forwarder cluster followed by unrelated ctors).
ALWAYS eyeball the pick in Ghidra (listing + a string/RTTI anchor) before committing -- the run
boundary is an address heuristic, not a semantic one.

Usage:
  python tools/pick_next_tu.py                 # top 25 runs, small<=96
  python tools/pick_next_tu.py --small 128 --top 40
  python tools/pick_next_tu.py --coarse        # maximal untracked runs (any size) -- broad regions
  python tools/pick_next_tu.py --json
"""
from __future__ import annotations
import argparse, json, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV    # single source of truth for row states (stdlib-only)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AUDIT = os.path.join(ROOT, "docs", "evidence", "_audit")
CENSUS = os.path.join(AUDIT, "function_census.json")
STATUS = os.path.join(AUDIT, "status.json")
MATCHED = LV.MATCHED   # defined once in tools/ledger_vendor.py
# Every figure this tool prints names this universe, so a census denominator can never be mistaken for
# the ledger one (the census is a SIZE ENUMERATION since 2026-10-18, not a universe).
UNIVERSE = ("census non-thunk entries UNION every status.json ledger row start; size = measured pc_size "
            "where a row exists, else the census entry-delta")
BANKED = ("DONE", "REIMPLEMENTED")


def norm(a):
    return a if isinstance(a, int) else int(str(a), 16)


def _pc_size(row):
    '''Measured ledger extent as an int, or None if the row has no parseable pc_size (a hex STRING).'''
    try:
        return int(str(row.get("pc_size") or "").strip(), 16)
    except (ValueError, AttributeError):
        return None


def load():
    '''Universe = census(non-thunk) UNION every ledger row start; see the module docstring.

    Returns (fns, tracked, stats). `fns` is every address the tool may propose or break a run on, in
    address order; `tracked` is the set that BREAKS a run (banked or VENDORED); `stats` carries the
    universe name and the banked-row visibility this universe buys -- the census-blind banked rows are
    the population a census-only walk could not see, hence could not regress.
    '''
    census = json.load(open(CENSUS, encoding="utf-8"))
    status = json.load(open(STATUS, encoding="utf-8"))
    live, blocked = {}, 0
    for k, v in status["functions"].items():
        if not isinstance(v, dict):
            blocked += 1
            continue
        # split('#')[0] is defensive insurance (0 compound keys remain, retired 2026-10-18); 910 of
        # 6,281 keys lack the 0x prefix, so EVERY address goes through norm() before it is compared.
        live[norm(v.get("pc_addr") or k)] = v
    # A VENDORED row is tracked too: it is rowed on purpose, so build_runs() must not propose a run
    # of vendored entries as the next TU to mine.
    tracked = {a for a, v in live.items() if v.get("state") in MATCHED or LV.is_vendor(v)}

    fns, seen = [], set()
    census_all, census_used = set(), 0
    for f in census["functions"]:
        census_all.add(norm(f["addr"]))                 # thunks included: the census DOES list them
        if f.get("thunk"):
            continue
        a = norm(f["addr"])
        census_used += 1
        seen.add(a)
        measured = _pc_size(live.get(a) or {})
        fns.append({"addr": a, "size": measured if measured is not None else int(f["size"]),
                    "measured": measured is not None})
    added = added_mass = blocked_size = 0
    blind_banked = blind_banked_mass = 0
    banked_seen = banked_mass = 0
    largest_blind = None
    for a, lv in sorted(live.items()):
        if str(lv.get("state") or "") in BANKED:
            banked_seen += 1
            banked_mass += _pc_size(lv) or 0
        if a in seen:
            continue
        measured = _pc_size(lv)
        if measured is None:
            blocked_size += 1                            # never silently dropped: reported in stats
            continue
        seen.add(a)
        fns.append({"addr": a, "size": measured, "measured": True})
        added += 1
        added_mass += measured
        if str(lv.get("state") or "") in BANKED and a not in census_all:
            blind_banked += 1
            blind_banked_mass += measured
            if largest_blind is None or measured > largest_blind[1]:
                largest_blind = (a, measured, str(lv.get("state")), lv.get("src") or lv.get("owner"))
    fns.sort(key=lambda f: f["addr"])
    stats = {"universe": UNIVERSE, "universe_fns": len(fns),
             "census_entries_used": census_used, "ledger_rows": len(live),
             "ledger_rows_added": added, "ledger_rows_added_mass": added_mass,
             "rows_skipped_no_pc_size": blocked_size, "tracked_rows": len(tracked),
             "banked_rows_visible": banked_seen, "banked_mass_visible": banked_mass,
             "banked_census_blind_fns": blind_banked, "banked_census_blind_mass": blind_banked_mass,
             "largest_census_blind_banked": (None if largest_blind is None else
                                             {"addr": "0x%08x" % largest_blind[0],
                                              "size": largest_blind[1], "state": largest_blind[2],
                                              "src": largest_blind[3]})}
    return fns, tracked, stats


def build_runs(fns, tracked, small, coarse, min_len):
    runs, cur = [], []
    for f in fns:
        a, s = norm(f["addr"]), int(f["size"])
        broke = a in tracked or (not coarse and s > small)
        if broke:
            if len(cur) >= min_len:
                runs.append(cur)
            cur = []
        else:
            cur.append((a, s))
    if len(cur) >= min_len:
        runs.append(cur)
    return runs


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--small", type=int, default=96, help="max fn size in a tight run (default 96)")
    ap.add_argument("--coarse", action="store_true", help="maximal untracked runs, ignore size cap")
    ap.add_argument("--min-len", type=int, default=4, help="min fns in a run (default 4)")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()

    fns, tracked, stats = load()
    runs = build_runs(fns, tracked, a.small, a.coarse, a.min_len)
    scored = []
    for run in runs:
        leaf = sum(1 for _, s in run if s <= 32)
        tot = sum(s for _, s in run)
        scored.append({"start": "0x%08x" % run[0][0], "end": "0x%08x" % run[-1][0],
                       "n": len(run), "leaf": leaf, "bytes": tot,
                       "sizes": [s for _, s in run]})
    scored.sort(key=lambda r: (r["n"], r["leaf"]), reverse=True)
    scored = scored[:a.top]

    print("UNIVERSE: %s" % stats["universe"])
    print("  census non-thunk entries %s + ledger row starts NO census entry lists %s (/ %s B) = %s fns "
          "| tracked (banked or VENDORED -- these BREAK a run): %s"
          % (f'{stats["census_entries_used"]:,}', f'{stats["ledger_rows_added"]:,}',
             f'{stats["ledger_rows_added_mass"]:,}', f'{stats["universe_fns"]:,}',
             f'{stats["tracked_rows"]:,}'))
    print("  BANKED rows visible in this universe: %s fns / %s B, of which %s rows / %s B sit at "
          "addresses NO census entry lists -- a census-only walk saw 0 of those, so it could not see its "
          "own regressions"
          % (f'{stats["banked_rows_visible"]:,}', f'{stats["banked_mass_visible"]:,}',
             f'{stats["banked_census_blind_fns"]:,}', f'{stats["banked_census_blind_mass"]:,}'))
    _lb = stats["largest_census_blind_banked"]
    print("  largest census-blind BANKED row (regression assertion): %s"
          % ("(none)" if not _lb else "%s %s 0x%x %s"
             % (_lb["addr"], _lb["state"], _lb["size"], _lb["src"])))
    if stats["rows_skipped_no_pc_size"]:
        print("  !! %d ledger rows were skipped for NO parseable pc_size -- the universe is short by "
              "exactly those rows" % stats["rows_skipped_no_pc_size"])

    if a.json:
        print(json.dumps(scored, indent=1))
        return
    print(f"{'START':12} {'END':12} {'n':>3} {'leaf':>4} {'bytes':>6}  sizes")
    for r in scored:
        print(f"{r['start']:12} {r['end']:12} {r['n']:3d} {r['leaf']:4d} {r['bytes']:6d}  "
              f"{r['sizes'] if not a.coarse else ''}")


if __name__ == "__main__":
    main()
