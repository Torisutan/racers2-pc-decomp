#!/usr/bin/env python
"""Are two ledger rows claiming the SAME PS2 symbol? (ps2_addr collision report / opt-in gate)

WHY A SEPARATE TOOL, AND WHY THE JOIN IS CASE-FOLDED
----------------------------------------------------
`ps2_addr` is free text in the ledger: 822 of the 3,397 address-like values are NOT lowercase
(measured 2026-10-17). Every tool that PARSES the field to an int is already case-blind, but any
join that keys on the STRING is not -- and a case-sensitive join silently reports FEWER collisions.
Measured on the live ledger, three joins over the SAME rows:

    joined as written                        54 dup values / 110 rows
    + case folded                            58 dup values / 118 rows   (+4 -- what dup1 measured)
    + hex width/prefix folded too            59 dup values / 120 rows   (+1, THIS tool)

The 4 that case-folding reveals are 0x002dfa70, 0x0034b890, 0x0034ce00, 0x003528f0 (8 rows). One of
them, 0x0034ce00, is the cStoryManager::StartAdventure MIS-CLAIM: the row that must DROP its
ps2_addr is spelled `0x0034CE00` while the legitimate owner is `0x0034ce00`. Case sensitivity did
not merely under-count here, it hid the single worst finding in the population.

The 1 that only width/prefix folding reveals is 0x0035bfc0: rows 0x00478270 and 0x00478290 store
`0x0035BFC0` and `0x35bfc0` -- different case AND different width, so BOTH of the joins above miss
it. Normalising the digits (strip an optional 0x, zero-pad to 8) is therefore part of the key, not
an extra.

So this tool normalises case ON COMPARISON ONLY. It does not rewrite the ledger: the stored spelling
is left exactly as written (a bulk lowercase rewrite would churn 822 rows and destroy the very
evidence that the field is unnormalised).

EXIT CODES -- read this before wiring it into a sweep
-----------------------------------------------------
    0   clean, OR running as a REPORT (no --gate) -- collisions may still be printed
    1   --gate AND un-allowlisted collisions exist
    2   the tool itself is broken: self-test failed, ledger unreadable, bad arguments

Default mode is a REPORT and cannot go red, so wiring this in changes no existing sweep. Pass
--gate to use it as a gate; the first such run WILL be red, because the ledger currently carries
collisions (dtor pairs, adjustor-thunk pairs, and 6 mis-claims awaiting a coordinator write).

--selftest fabricates duplicates IN MEMORY (never touches the ledger) and asserts the detector
catches them -- including one whose two spellings differ only in case. If a fabricated duplicate is
not caught the tool exits 2, so a dead detector can never report a clean zero.

Usage:
    python tools/audit_ps2_addr_collisions.py
    python tools/audit_ps2_addr_collisions.py --gate [--allow FILE]
    python tools/audit_ps2_addr_collisions.py --selftest
"""
import argparse
import collections
import io as _io
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LEDGER = os.path.join(HERE, os.pardir, "docs", "evidence", "_audit", "status.json")
# Strict, on purpose: the whole value must be an address. Prose that somebody parked in this
# column ("none (pc-only inferred)") must NOT become a fake collision group -- see the packet
# ps2-addr-collision-triage-dup1-2026-10-17.md, which found 8 distinct prose values over 25 rows.
ADDR_RE = re.compile(r"^(?:0x)?([0-9A-Fa-f]{4,8})$")


def addr_value(raw):
    """The comparison key for a stored ps2_addr: case-folded hex, or None for prose/blank.

    THIS IS THE ONLY PLACE case is decided. Comparison keys go through here; stored values never do.
    """
    t = str(raw or "").strip()
    m = ADDR_RE.match(t)
    return m.group(1).lower().rjust(8, "0") if m else None


# CONTROLS -- the normaliser is the whole point of the tool, so it is asserted, not trusted.
assert addr_value("0x0034CE00") == addr_value("0x0034ce00") == "0034ce00", "case must fold"
assert addr_value("34ce00") == "0034ce00", "a missing 0x prefix and short forms must join"
assert addr_value(" 0x00283F00 ") == "00283f00", "surrounding space must not defeat the join"
assert addr_value("") is None and addr_value(None) is None, "blank is not an address"
assert addr_value("none (pc-only inferred)") is None, "prose is not an address"
assert addr_value("0x00278cb0 (inlined in instance)") is None, "a mixed prose/addr is NOT silently joined"


def load_rows(path):
    return json.loads(open(path, "rb").read().decode("latin-1"))["functions"]


def group(rows):
    """-> dict casefolded-addr -> [row key, ...], counting ONLY address-like values."""
    g = collections.defaultdict(list)
    for k, v in rows.items():
        key = addr_value(v.get("ps2_addr"))
        if key is not None:
            g[key].append(k)
    return g


def spellings(rows, keys):
    return collections.Counter(str(rows[k]["ps2_addr"]).strip() for k in keys)


def join_counts(rows):
    """Duplicate counts under the three joins, so the tool can say what normalisation BUYS.

    -> (as_written_dup_keys, case_folded_dup_keys, normalised_dup_keys) all keyed by the
    NORMALISED key, so the three sets are comparable.
    """
    cs, ci, n = (collections.defaultdict(list), collections.defaultdict(list),
                 collections.defaultdict(list))
    for k, v in rows.items():
        t = str(v.get("ps2_addr") or "").strip()
        key = addr_value(t)
        if key is None:
            continue
        cs[key + "|" + t].append(k)          # as written (a case/width-exact join)
        ci[key + "|" + t.lower()].append(k)  # case folded only
        n[key].append(k)                     # fully normalised -- what this tool groups on
    return ({a.split("|")[0] for a, v in cs.items() if len(v) > 1},
            {a.split("|")[0] for a, v in ci.items() if len(v) > 1},
            {a for a, v in n.items() if len(v) > 1})


def selftest():
    """Fabricate duplicates in memory; return a list of failures (empty == detector is alive)."""
    fake = {
        "0x00400000": {"ps2_addr": "0x00200000"},          # plain duplicate, same spelling
        "0x00400010": {"ps2_addr": "0x00200000"},
        "0x00400020": {"ps2_addr": "0x0034CE00"},          # duplicate spelt in DIFFERENT case
        "0x00400030": {"ps2_addr": "0x0034ce00"},
        "0x00400040": {"ps2_addr": "0x0035BFC0"},          # same addr, DIFFERENT WIDTH
        "0x00400050": {"ps2_addr": "0x35bfc0"},
        "0x00400060": {"ps2_addr": "0x00209999"},          # unique -- must not be reported
        "0x00400070": {"ps2_addr": "none (pc-only inferred)"},
        "0x00400080": {"ps2_addr": "none (pc-only inferred)"},
    }
    fails = []
    g = group(fake)
    dup = {a: ks for a, ks in g.items() if len(ks) > 1}
    if "00200000" not in dup:
        fails.append("same-spelling duplicate 0x00200000 was NOT detected")
    if "0034ce00" not in dup:
        fails.append("MIXED-CASE duplicate 0x0034CE00/0x0034ce00 was NOT detected -- case fold is dead")
    if "0035bfc0" not in dup:
        fails.append("DIFFERENT-WIDTH duplicate 0x0035BFC0/0x35bfc0 was NOT detected -- the width "
                     "fold is dead")
    if "00209999" in dup:
        fails.append("a unique address was reported as a collision")
    if "none (pc-only inferred)" in g:
        fails.append("prose was grouped as if it were an address")
    if len(dup) != 3:
        fails.append("expected exactly 3 fabricated collision groups, got %d" % len(dup))
    # And prove the case fold BUYS coverage: the same input joined case-SENSITIVELY finds only one.
    as_written = collections.Counter(str(v["ps2_addr"]).strip() for v in fake.values()
                                     if ADDR_RE.match(str(v["ps2_addr"]).strip()))
    naive_dups = sum(1 for n, c in as_written.items() if c > 1)
    if naive_dups >= len(dup):
        fails.append("self-test cannot show case folding adding coverage (%d vs %d)" % (naive_dups, len(dup)))
    return fails


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ledger", default=LEDGER)
    ap.add_argument("--gate", action="store_true",
                    help="exit 1 on un-allowlisted collisions (default: report only, exit 0)")
    ap.add_argument("--allow", help="file of case-folded ps2_addr values, one per line, that are permitted to collide")
    ap.add_argument("--selftest", action="store_true", help="fabricate duplicates and prove the detector fires")
    ap.add_argument("--list", action="store_true", help="print every collision group")
    a = ap.parse_args()

    if a.selftest:
        fails = selftest()
        if fails:
            print("SELFTEST FAILED -- the collision detector is dead, its zero is UNMEASURED:")
            for f in fails:
                print("  - " + f)
            return 2
        print("SELFTEST OK -- fabricated duplicates in all three hazard shapes (same spelling, "
              "mixed case, mixed width) were all detected; a unique addr and a prose value were not.")
        return 0

    try:
        rows = load_rows(a.ledger)
    except Exception as exc:
        print("cannot read ledger %s: %s" % (a.ledger, exc))
        return 2

    g = group(rows)
    addr_rows = sum(len(v) for v in g.values())
    dup = {k: sorted(v) for k, v in g.items() if len(v) > 1}
    cs_dup, ci_dup, n_dup = join_counts(rows)
    hidden_case = sorted(ci_dup - cs_dup)      # only case-folding reveals these
    hidden_width = sorted(n_dup - ci_dup)      # only width/prefix folding reveals these
    nonlower = sum(1 for k, v in rows.items()
                   if addr_value(v.get("ps2_addr")) is not None
                   and str(v["ps2_addr"]).strip() != str(v["ps2_addr"]).strip().lower())
    allow = set()
    if a.allow:
        for ln in open(a.allow, encoding="utf-8", errors="replace"):
            key = addr_value(ln)
            if key:
                allow.add(key)

    print("ledger rows %d ; rows with an address-like ps2_addr %d ; distinct (normalised) %d"
          % (len(rows), addr_rows, len(g)))
    print("  values not stored lowercase   %d  (stored spelling is NOT rewritten -- case folds on comparison only)"
          % nonlower)
    print("  collision values              %d  over %d rows" % (len(dup), sum(len(v) for v in dup.values())))
    print("    joined as written             %d   |  case folded  %d   |  + width/prefix folded  %d"
          % (len(cs_dup), len(ci_dup), len(n_dup)))
    print("    revealed by CASE folding only                     %d  (%s)"
          % (len(hidden_case), ", ".join("0x" + h for h in hidden_case) if hidden_case else "none"))
    print("    revealed by WIDTH/PREFIX folding only             %d  (%s)"
          % (len(hidden_width), ", ".join("0x" + h for h in hidden_width) if hidden_width else "none"))

    if a.list:
        for k in sorted(dup):
            tag = "  [hidden from a case-sensitive join]" if k in hidden_case else (
                  "  [hidden from any width-exact join]" if k in hidden_width else "")
            print("  0x%s  x%d  %s%s" % (k, len(dup[k]), " ".join(dup[k]), tag))
            for r in dup[k]:
                print("        %-11s %-62s %s" % (r, str(rows[r].get("ps2_name"))[:62],
                                                  rows[r].get("ps2_addr")))

    off = sorted(k for k in dup if k not in allow)
    print("  allowlisted %d ; UNALLOWLISTED %d" % (len(dup) - len(off), len(off)))
    if a.gate and off:
        print("GATE: FAIL -- %d ps2_addr value(s) claimed by more than one row and not allowlisted." % len(off))
        return 1
    if a.gate:
        print("GATE: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
