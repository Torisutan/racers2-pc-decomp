#!/usr/bin/env python3
"""
RETIRED 2026-10-19: this tool refuses to run and prints no work order (exit 3).
RETIRED BY: hk-retire-or-rebuild-dead-prioritizer-index
PACKET:     docs/evidence/_audit/prioritizer-retire-2026-10-19.md

Its input docs/evidence/_audit/dep_index.json is a 1-entry list built from a packet
format that 244 of 261 packets no longer use, so the printed "work order" was one
stale entry whose address (0x004a21f0) is DONE in the ledger. The scoring code below
is RETAINED BUT UNREACHABLE for the record; nothing may call it.
`python tools/prioritize.py --selftest` runs the guard both-directions control.

---- original header ----
prioritize.py — Suggest next-function work order from dep_index.json + status.json.

Reads the dependency index and current project status, then outputs a prioritized
work queue per subsystem: Tier 1 batches first, then Tier 2 singles, bottom-up by
callee resolution.

Usage:
  python tools/prioritize.py --root .
  python tools/prioritize.py --root . --subsystem MTH
  python tools/prioritize.py --root . --top 20
"""

import argparse
import json
import os
import sys
from collections import defaultdict
from typing import Any


DONE_STATES = {"DONE", "SHADOW_PASS"}
IMPLEMENTED_STATES = {"COMPILED", "SHADOW_READY", "IMPLEMENTED"} | DONE_STATES
WORKABLE_STATES_EXCLUDE = DONE_STATES  # Don't suggest already-done functions


def load_dep_index(root: str) -> list[dict]:
    path = os.path.join(root, "docs", "evidence", "_audit", "dep_index.json")
    if not os.path.exists(path):
        print(f"ERROR: {path} not found. Run `python tools/dep_index.py --root {root}` first.", file=sys.stderr)
        sys.exit(1)
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


def norm_confidence(entry: dict) -> str:
    """Normalize a packet's confidence to a bare token, e.g. 'HIGH for RLE...' -> 'HIGH'."""
    raw = entry.get("confidence", "").strip()
    return raw.split()[0].upper() if raw else ""


def load_status(root: str) -> dict:
    path = os.path.join(root, "docs", "evidence", "_audit", "status.json")
    if os.path.exists(path):
        with open(path, "r", encoding="utf-8") as f:
            return json.load(f)
    return {}


def score_function(entry: dict, all_entries: dict[str, dict]) -> tuple[int, int, str]:
    """
    Score a function for priority. Lower score = higher priority.
    Returns (priority_bucket, callee_depth, fn_name) for sorting.

    Priority buckets:
      0 — Tier 1, all callees resolved, HIGH confidence (batch candidate)
      1 — Tier 1, all callees resolved, other confidence
      2 — Tier 2, all callees resolved, HIGH confidence
      3 — Tier 2, all callees resolved, MEDIUM confidence
      4 — Any tier, some callees unresolved but implementable
      5 — Blocked (callee chain unresolvable or LOW confidence)
    """
    status = entry.get("status", "UNKNOWN")
    tier = entry.get("tier", 2)
    confidence = norm_confidence(entry)
    ready = entry.get("ready", False)
    sir = entry.get("sir", "")
    unresolved = entry.get("unresolved_callees", [])

    # Count callee depth (how deep in the call tree)
    depth = _callee_depth(entry["fn"], all_entries, set())

    if not ready or unresolved:
        # Has unresolved callees
        if confidence == "LOW":
            return (5, depth, entry["fn"])
        return (4, depth, entry["fn"])

    if tier == 1:
        if confidence == "HIGH":
            return (0, depth, entry["fn"])
        return (1, depth, entry["fn"])

    # Tier 2
    if confidence == "HIGH":
        return (2, depth, entry["fn"])
    if confidence == "MEDIUM":
        return (3, depth, entry["fn"])
    return (5, depth, entry["fn"])


def _callee_depth(fn: str, all_entries: dict[str, dict], visited: set) -> int:
    if fn in visited:
        return 0
    visited.add(fn)
    entry = all_entries.get(fn)
    if not entry:
        return 0
    callees = entry.get("callees", [])
    if not callees:
        return 0
    return 1 + max(
        (_callee_depth(c, all_entries, visited) for c in callees if c in all_entries),
        default=0,
    )


def find_tier1_batches(entries: list[dict]) -> list[list[dict]]:
    """Group Tier 1 ready functions by subsystem into batches of up to 8.

    Batch eligibility requires HIGH confidence (claude-core.md: 'up to 8 Tier-1
    functions ... HIGH confidence exact reference matches'). MEDIUM/LOW Tier-1
    functions are NOT batchable and fall through to the singles queue.
    """
    by_sub: dict[str, list[dict]] = defaultdict(list)
    for e in entries:
        if e.get("tier") == 1 and e.get("ready", False) and norm_confidence(e) == "HIGH":
            by_sub[e["subsystem"]].append(e)

    batches = []
    for sub, funcs in sorted(by_sub.items()):
        for i in range(0, len(funcs), 8):
            batches.append(funcs[i : i + 8])
    return batches


def main():
    parser = argparse.ArgumentParser(description="Suggest prioritized work order")
    parser.add_argument("--root", default=".", help="Project root directory")
    parser.add_argument("--subsystem", default="", help="Filter to specific subsystem")
    parser.add_argument("--top", type=int, default=30, help="Show top N suggestions")
    parser.add_argument("--selftest", action="store_true",
                        help="Run the retirement guard's both-directions non-vacuity control")
    args = parser.parse_args()

    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import dep_index_guard

    if args.selftest:
        sys.exit(dep_index_guard.selftest(args.root))

    # RETIRED 2026-10-19: refuse BEFORE emitting anything. The verdict is measured, so this
    # is not a hardcoded "always fail" -- it names which property the index fails.
    try:
        entries = load_dep_index(args.root)
    except SystemExit:
        entries = []
    ledger_addrs, ledger_states = dep_index_guard.load_ledger(args.root)
    census = dep_index_guard.count_packet_candidates(args.root)
    verdict = dep_index_guard.coverage_verdict(entries, census["candidates"],
                                               ledger_addrs, ledger_states)
    print(dep_index_guard.refuse_text(
        verdict, "prioritize.py",
        "docs/evidence/_audit/coverage.json (headline.ledger_coverage) for progress, "
        "tools/coverage_dashboard.py for the frontier, and status.json keyed by ADDRESS "
        "for per-function state"), file=sys.stderr)
    print("   packet census under docs/evidence: %d candidate packets + %d _-prefixed "
          "(skipped) + %d under _audit/ = %d .md total"
          % (census["candidates"], census["underscore"], census["audit"], census["total"]),
          file=sys.stderr)
    sys.exit(3)

    # ---- everything below is RETIRED and unreachable (kept for the record) ----
    status = load_status(args.root)

    if args.subsystem:
        entries = [e for e in entries if e.get("subsystem") == args.subsystem]

    # Filter out already-done functions
    workable = [e for e in entries if e.get("status", "UNKNOWN") not in WORKABLE_STATES_EXCLUDE]

    if not workable:
        print("All evidenced functions are DONE or SHADOW_PASS.")
        return

    # Build lookup
    all_by_fn = {e["fn"]: e for e in entries}

    # Score and sort
    scored = []
    for e in workable:
        s = score_function(e, all_by_fn)
        scored.append((s, e))
    scored.sort(key=lambda x: x[0])

    # Summary
    total = len(entries)
    done = sum(1 for e in entries if e.get("status") in DONE_STATES)
    implemented = sum(1 for e in entries if e.get("status") in IMPLEMENTED_STATES)

    print(f"Project progress: {done}/{total} DONE, {implemented}/{total} implemented")
    print(f"Workable queue: {len(workable)} functions\n")

    # Tier 1 batches
    batches = find_tier1_batches(workable)
    if batches:
        print("=== Tier 1 batch candidates ===\n")
        for i, batch in enumerate(batches, 1):
            sub = batch[0]["subsystem"]
            print(f"  Batch {i} [{sub}] ({len(batch)} functions):")
            for e in batch:
                print(f"    {e['fn']} @ {e.get('addr', '?')} — {e.get('confidence', '?')}")
        print()

    # Singles: everything not pulled into a HIGH Tier-1 batch.
    # This includes all Tier-2 plus any Tier-1 below HIGH confidence (not batchable).
    batched_fns = {e["fn"] for batch in batches for e in batch}
    singles = [(s, e) for s, e in scored if e["fn"] not in batched_fns]
    if singles:
        print(f"=== Singles, prioritized (top {min(args.top, len(singles))}) ===\n")
        bucket_names = {
            0: "T1-HIGH-READY",
            1: "T1-READY",
            2: "T2-HIGH-READY",
            3: "T2-MED-READY",
            4: "PARTIAL-DEPS",
            5: "BLOCKED",
        }
        for (bucket, depth, _), e in singles[: args.top]:
            label = bucket_names.get(bucket, "?")
            unres = ", ".join(e.get("unresolved_callees", []))
            dep_info = f" (blocked by: {unres})" if unres else ""
            tier_tag = "T1" if e.get("tier", 2) == 1 else "T2"
            print(f"  [{e['subsystem']}] {e['fn']} — {tier_tag} {label}, depth {depth}, {e.get('status', '?')}{dep_info}")

    print()


if __name__ == "__main__":
    main()
