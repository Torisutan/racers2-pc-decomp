#!/usr/bin/env python3
"""Golden-ownership census: does every byte-identity claim have a file, and does every
file have a row that vouches for it?

WHY THIS EXISTS. The headline ("BYTE-OK 2082 ... GATE: PASS") is a claim about GOLDEN FILES,
and `audit_bytematch.py` can only re-verify a golden it can reach from a ledger row. So two
failure modes can quietly inflate the headline:
  * a row says DONE but its `golden` path is not on disk  -> nothing can ever re-check it;
  * a golden is on disk but NO row owns it                 -> a byte claim nobody vouches for,
    invisible to an address-keyed audit, and it still counts in the OK population.

THE PREDICATE, STATED BECAUSE GETTING IT WRONG IS EASY (measured 2026-10-19: a first pass that
looked only at the `golden` key reported 5 orphans; adding `alias_goldens` made it 0, and the 5
were all legitimately owned). A row owns goldens through BOTH keys:
    row["golden"]        -- its own golden           (2127 rows carry it)
    row["alias_goldens"] -- extra goldens it vouches for (ICF/COMDAT folds, adjustor thunks)
and a golden is any `src/**/goldens/*.match` whose path does NOT contain ".RETIRED".

Also recorded so nobody re-files a refuted finding: a row's `src` is an OWNING-TU attribution,
NOT a claim that the body is textually present. 242 IDENTIFIED rows name a file that mentions
neither their address nor their PS2 name and that is CORRECT (measured: src/sound/SoundEngine.cpp
carries 64 rows of which 63 are IDENTIFIED forward attributions and 1 is DONE, and the file has
exactly 1 golden). Judge presence by the `golden` key, never by grepping `src`.

Usage:  python tools/audit_golden_ownership.py [--json OUT] [--quiet]
Exit:   0 clean, 1 any violation, 2 the census itself could not run (a red guard beats a
        green one that is scanning the wrong set).
"""
from __future__ import annotations

import argparse
import glob
import json
import os
import sys

STATUS = os.path.join("docs", "evidence", "_audit", "status.json")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--json", dest="json_out", help="also write the census here")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    if not os.path.exists(STATUS):
        print("CANNOT RUN: %s not found (run from the repo root)" % STATUS)
        return 2
    with open(STATUS, "rb") as fh:
        data = json.loads(fh.read().decode("utf-8-sig"))
    rows = data.get("functions")
    if not isinstance(rows, dict) or not rows:
        print("CANNOT RUN: status.json has no non-empty `functions` mapping")
        return 2

    owned: dict[str, list[str]] = {}
    for addr, row in rows.items():
        for key in ("golden", "alias_goldens"):
            val = row.get(key)
            if val is None:
                continue
            items = val if isinstance(val, list) else [val]
            for g in items:
                if isinstance(g, str) and g.strip():
                    owned.setdefault(os.path.normpath(g), []).append(addr)

    missing = sorted(
        (addr, row["golden"])
        for addr, row in rows.items()
        if isinstance(row.get("golden"), str)
        and row["golden"].strip()
        and not os.path.exists(os.path.normpath(row["golden"]))
    )
    done_rows = [r for r in rows.values() if r.get("state") == "DONE"]
    done_no_golden = sorted(
        r.get("pc_addr", "?") for r in done_rows if not (r.get("golden") or "").strip()
    )

    on_disk = sorted(
        os.path.normpath(g)
        for g in glob.glob(os.path.join("src", "**", "goldens", "*.match"), recursive=True)
        if ".RETIRED" not in g
    )
    orphan = [g for g in on_disk if g not in owned]
    stale = sorted(g for g in owned if g not in set(on_disk))
    shared = {g: a for g, a in owned.items() if len(a) > 1}

    census = {
        "predicate": {
            "ledger": STATUS,
            "ownership_keys": ["golden", "alias_goldens"],
            "golden_glob": "src/**/goldens/*.match",
            "excludes": ".RETIRED",
            "rows": len(rows),
        },
        "rows": len(rows),
        "done_rows": len(done_rows),
        "goldens_on_disk": len(on_disk),
        "goldens_owned_by_a_row": len(owned),
        "rows_with_missing_golden": len(missing),
        "missing": [{"addr": a, "golden": g} for a, g in missing],
        "done_rows_without_golden_key": done_no_golden,
        "orphan_goldens_on_disk": orphan,
        "owned_but_absent": stale,
        "goldens_owned_by_more_than_one_row": shared,
    }
    fatal = bool(missing or done_no_golden or orphan or stale)

    if not args.quiet:
        print("GOLDEN OWNERSHIP CENSUS -- predicate: %s, keys golden+alias_goldens, .RETIRED excluded"
              % STATUS)
        print("  ledger rows                : %d" % len(rows))
        print("  DONE rows                  : %d" % len(done_rows))
        print("  goldens on disk (non-RET.) : %d" % len(on_disk))
        print("  goldens owned by a row     : %d" % len(owned))
        print("  rows whose golden is absent: %d" % len(missing))
        for a, g in missing[:10]:
            print("      MISSING %s -> %s" % (a, g))
        print("  DONE rows with no golden key: %d" % len(done_no_golden))
        for a in done_no_golden[:10]:
            print("      NOGOLDEN %s" % a)
        print("  orphan goldens (no owner)  : %d" % len(orphan))
        for g in orphan[:10]:
            print("      ORPHAN %s" % g)
        print("  owned-but-absent paths     : %d" % len(stale))
        for g in stale[:10]:
            print("      STALE %s" % g)
        print("  goldens owned by >1 row    : %d (informational: ICF/COMDAT folds are expected)"
              % len(shared))
        print("VERDICT: %s" % ("FAIL" if fatal else "PASS"))

    if args.json_out:
        blob = json.dumps(census, indent=1, ensure_ascii=False).encode("utf-8")
        tmp = args.json_out + ".tmp"
        with open(tmp, "wb") as fh:
            fh.write(blob)
        os.replace(tmp, args.json_out)
        if not args.quiet:
            print("wrote %s (%d bytes)" % (args.json_out, len(blob)))
    return 1 if fatal else 0


if __name__ == "__main__":
    sys.exit(main())
