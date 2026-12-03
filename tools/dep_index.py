#!/usr/bin/env python3
"""
RETIRED 2026-10-19: this tool refuses to regenerate docs/evidence/_audit/dep_index.json
(exit 3). It still PARSES the corpus, because that is how it measures and reports its own
coverage before refusing.
RETIRED BY: hk-retire-or-rebuild-dead-prioritizer-index
PACKET:     docs/evidence/_audit/prioritizer-retire-2026-10-19.md
Measured on the live corpus: this parser accepts 17 of 261 candidate packets (it requires
a literal "## Target" heading, which 244 packets no longer use), and of those 17 the
fields it extracts are markdown prose rather than values, 5 have no address at all, and
exactly 1 carries a callee list -- so a REBUILT index would still not be a dependency
index. The existing dep_index.json is left on disk untouched as a historical artifact.
`python tools/dep_index.py --selftest` runs the guard both-directions control.

---- original header ----
dep_index.py — Build a dependency graph from evidence packets.

Scans docs/evidence/<subsystem>/<function>.md for:
  - Direct callees
  - Dependencies (structs/globals)
  - Lifecycle status
  - Tier classification
  - Subsystem

Outputs:
  docs/evidence/_audit/dep_index.json — machine-readable dependency graph
  docs/evidence/_audit/dep_index.md   — human-readable summary

Usage:
  python tools/dep_index.py --root .
  python tools/dep_index.py --root . --subsystem MTH
  python tools/dep_index.py --root . --ready-only   # show only unblocked functions
"""

import argparse
import json
import os
import re
import sys
from pathlib import Path
from typing import Any


def parse_field(content: str, field: str) -> str:
    """Extract a single-line field value from markdown."""
    pattern = rf"^{re.escape(field)}:\s*(.+)$"
    m = re.search(pattern, content, re.MULTILINE)
    return m.group(1).strip() if m else ""


def parse_list_field(content: str, field: str) -> list[str]:
    """Extract a comma-separated or newline list field."""
    raw = parse_field(content, field)
    if not raw or raw.lower() in ("none", "n/a", "—", "-"):
        return []
    items = []
    for part in re.split(r"[,\n]", raw):
        part = part.strip().lstrip("- ").strip()
        if part and part.lower() not in ("none", "n/a", "—", "-"):
            # Strip trailing comments/annotations
            part = re.sub(r"\s*\(.*?\)\s*$", "", part).strip()
            if part:
                items.append(part)
    return items


def parse_evidence_packet(path: str) -> dict[str, Any] | None:
    """Parse a single evidence packet .md file."""
    try:
        with open(path, "r", encoding="utf-8") as f:
            content = f.read()
    except (OSError, UnicodeDecodeError):
        return None

    # Must have a Target section
    if "## Target" not in content:
        return None

    fn_name = parse_field(content, "Proposed name") or parse_field(content, "Current name")
    if not fn_name:
        # Try to get from filename
        fn_name = Path(path).stem

    addr = parse_field(content, "Address")
    tier_raw = parse_field(content, "Tier")
    tier = 1 if "1" in tier_raw else 2

    # Status
    status = parse_field(content, "Current status") or parse_field(content, "Status")
    # Clean up status: take first word-like token
    status = status.split()[0] if status else "UNKNOWN"

    # Implementation readiness
    sir = ""
    m = re.search(r"STATIC_IMPLEMENTATION_READY:\s*(YES|NO)", content)
    if m:
        sir = m.group(1)

    # Dependencies
    callees = parse_list_field(content, "Direct callees")
    callers = parse_list_field(content, "Direct callers")
    structs = parse_list_field(content, "Known") or parse_list_field(content, "Structs used")
    dep_structs = parse_list_field(content, "Dependencies (structs/globals)")

    # Confidence
    confidence = parse_field(content, "Confidence")

    # Subsystem from path
    parts = Path(path).parts
    subsystem = ""
    for i, p in enumerate(parts):
        if p == "evidence" and i + 1 < len(parts):
            subsystem = parts[i + 1]
            break

    return {
        "fn": fn_name,
        "addr": addr,
        "tier": tier,
        "status": status,
        "sir": sir,
        "confidence": confidence,
        "subsystem": subsystem,
        "callees": callees,
        "callers": callers,
        "structs": structs + dep_structs,
        "path": str(path),
    }


def build_index(root: str, subsystem_filter: str = "") -> list[dict]:
    evidence_dir = os.path.join(root, "docs", "evidence")
    if not os.path.isdir(evidence_dir):
        print(f"ERROR: {evidence_dir} not found", file=sys.stderr)
        sys.exit(1)

    entries = []
    for dirpath, _, filenames in os.walk(evidence_dir):
        # Skip audit directories
        if "_audit" in dirpath or "_index" in os.path.basename(dirpath):
            continue
        for fn in filenames:
            if not fn.endswith(".md"):
                continue
            if fn.startswith("_"):
                continue
            full = os.path.join(dirpath, fn)
            entry = parse_evidence_packet(full)
            if entry:
                if subsystem_filter and entry["subsystem"] != subsystem_filter:
                    continue
                entries.append(entry)

    return entries


def compute_readiness(entries: list[dict]) -> list[dict]:
    """Compute which functions are ready to work on (all callees are DONE/SHADOW_PASS or external)."""
    done_states = {"DONE", "SHADOW_PASS", "COMPILED", "SHADOW_READY"}
    known_fns = {e["fn"] for e in entries}

    for e in entries:
        unresolved = []
        for callee in e["callees"]:
            # External/SDK callees are always resolved
            if callee.startswith(("__", "msvcrt", "kernel32", "user32")) or callee.isupper():
                continue
            # Check if callee exists and is done
            callee_entry = next((x for x in entries if x["fn"] == callee), None)
            if callee_entry is None:
                # Unknown callee — might be external or not yet evidenced
                continue
            if callee_entry["status"] not in done_states:
                unresolved.append(callee)
        e["unresolved_callees"] = unresolved
        e["ready"] = len(unresolved) == 0

    return entries


def topo_sort(entries: list[dict]) -> list[dict]:
    """Sort entries so leaves (no callees) come first."""
    by_fn = {e["fn"]: e for e in entries}
    visited = set()
    order = []

    def visit(fn: str):
        if fn in visited:
            return
        visited.add(fn)
        entry = by_fn.get(fn)
        if not entry:
            return
        for callee in entry.get("callees", []):
            if callee in by_fn:
                visit(callee)
        order.append(fn)

    for e in entries:
        visit(e["fn"])

    ordered = []
    for fn in order:
        if fn in by_fn:
            ordered.append(by_fn[fn])
    # Add any missed entries
    seen = {e["fn"] for e in ordered}
    for e in entries:
        if e["fn"] not in seen:
            ordered.append(e)

    return ordered


def write_outputs(entries: list[dict], root: str):
    audit_dir = os.path.join(root, "docs", "evidence", "_audit")
    os.makedirs(audit_dir, exist_ok=True)

    # JSON
    json_path = os.path.join(audit_dir, "dep_index.json")
    with open(json_path, "w", encoding="utf-8") as f:
        json.dump(entries, f, indent=2, ensure_ascii=False)

    # Markdown summary
    md_path = os.path.join(audit_dir, "dep_index.md")
    with open(md_path, "w", encoding="utf-8") as f:
        f.write("# Dependency Index\n\n")
        f.write(f"Total functions: {len(entries)}\n\n")

        # Stats
        by_status: dict[str, int] = {}
        by_tier: dict[int, int] = {1: 0, 2: 0}
        ready_count = 0
        for e in entries:
            by_status[e["status"]] = by_status.get(e["status"], 0) + 1
            by_tier[e["tier"]] = by_tier.get(e["tier"], 0) + 1
            if e.get("ready", False):
                ready_count += 1

        f.write("## Status summary\n\n")
        f.write(f"| Status | Count |\n|---|---|\n")
        for s, c in sorted(by_status.items()):
            f.write(f"| {s} | {c} |\n")
        f.write(f"\nTier 1 (leaf): {by_tier[1]}, Tier 2 (complex): {by_tier[2]}\n")
        f.write(f"Ready to work (all callees resolved): {ready_count}\n\n")

        # By subsystem
        by_sub: dict[str, list[dict]] = {}
        for e in entries:
            by_sub.setdefault(e["subsystem"], []).append(e)

        for sub, funcs in sorted(by_sub.items()):
            f.write(f"## {sub}\n\n")
            f.write(f"| Function | Tier | Status | Ready | Unresolved |\n")
            f.write(f"|---|---|---|---|---|\n")
            for e in funcs:
                unres = ", ".join(e.get("unresolved_callees", []))
                ready_mark = "✓" if e.get("ready", False) else "✗"
                f.write(f"| {e['fn']} | {e['tier']} | {e['status']} | {ready_mark} | {unres} |\n")
            f.write("\n")

    print(f"Wrote {json_path}")
    print(f"Wrote {md_path}")
    print(f"  {len(entries)} functions indexed, {ready_count} ready")


def main():
    parser = argparse.ArgumentParser(description="Build dependency index from evidence packets")
    parser.add_argument("--root", default=".", help="Project root directory")
    parser.add_argument("--subsystem", default="", help="Filter to specific subsystem")
    parser.add_argument("--ready-only", action="store_true", help="Show only ready-to-work functions")
    parser.add_argument("--selftest", action="store_true",
                        help="Run the retirement guard's both-directions non-vacuity control")
    args = parser.parse_args()

    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import dep_index_guard

    if args.selftest:
        sys.exit(dep_index_guard.selftest(args.root))

    # RETIRED 2026-10-19: parse (to measure), then refuse to write. The verdict is computed
    # on what THIS parser would emit today, so the refusal doubles as the rebuild refutation.
    entries = build_index(args.root, args.subsystem)
    census = dep_index_guard.count_packet_candidates(args.root)
    ledger_addrs, ledger_states = dep_index_guard.load_ledger(args.root)
    verdict = dep_index_guard.coverage_verdict(entries, census["candidates"],
                                               ledger_addrs, ledger_states)
    print(dep_index_guard.refuse_text(
        verdict, "dep_index.py",
        "status.json keyed by ADDRESS (6,282 rows, each with state/ps2_name/ps2_addr) plus "
        "docs/evidence/_audit/coverage.json for progress -- neither needs a packet parser"),
        file=sys.stderr)
    print("   parser accepted %d of %d candidate packets; refused to write dep_index.json"
          % (len(entries), census["candidates"]), file=sys.stderr)
    sys.exit(3)

    # ---- everything below is RETIRED and unreachable (kept for the record) ----
    if not entries:
        print("No evidence packets found.")
        return

    entries = compute_readiness(entries)
    entries = topo_sort(entries)

    if args.ready_only:
        ready = [e for e in entries if e.get("ready", False) and e["status"] not in ("DONE", "SHADOW_PASS")]
        print(f"Ready to work ({len(ready)}/{len(entries)}):")
        for e in ready:
            print(f"  [{e['subsystem']}] {e['fn']} — Tier {e['tier']}, {e['status']}")
        return

    write_outputs(entries, args.root)


if __name__ == "__main__":
    main()
