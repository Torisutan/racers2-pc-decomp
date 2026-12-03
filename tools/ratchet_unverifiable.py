#!/usr/bin/env python3
"""Ratchet the UNVERIFIABLE golden count so it can never silently rise.

Background (2026-10-17): audit_bytematch.py computes
    bad = sum(v for k, v in counts.items() if k not in ("EXEMPT", "UNVERIF"))
so "GATE: PASS" prints while hundreds of goldens are NOT checked at all.  A golden
loses its checkability silently -- bless without a byte sidecar, a stripped length
field, a moved/renamed sidecar -- and every sweep still reports green.  This tool
turns that blind spot into a regression: the unverifiable count is compared against
a stored baseline and a RISE is a hard failure.

It never flips UNVERIF into "bad" (that would fail the byte gate for a condition
that is "unchecked", not "wrong" -- and unchecked is already reported loudly).  It
checks nothing about bytes itself; it delegates to audit_golden_target.py --all.

Usage:
    python tools/ratchet_unverifiable.py            # check vs baseline
    python tools/ratchet_unverifiable.py --rebaseline   # accept current (down) or --force
Exit codes: 0 = ok, 1 = ratchet violated, 2 = could not measure.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BASELINE = os.path.join(ROOT, "docs", "evidence", "_audit", "unverifiable_baseline.json")
SUMMARY = re.compile(
    r"SUMMARY\s+goldens=(\d+)\s+OK=(\d+)\s+FAILURES=(\d+)\s+UNVERIFIABLE=(\d+)\s*"
    r"\(v1=(\d+)\s+v2=(\d+)\)")


def measure():
    """Run the golden-target gate and parse its SUMMARY line."""
    cmd = [sys.executable, os.path.join(HERE, "audit_golden_target.py"), "--all"]
    proc = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True,
                          encoding="utf-8", errors="replace")
    out = (proc.stdout or "") + (proc.stderr or "")
    m = None
    for m in SUMMARY.finditer(out):
        pass
    if m is None:
        sys.stderr.write("could not parse a SUMMARY line; last lines:\n")
        sys.stderr.write("\n".join(out.splitlines()[-12:]) + "\n")
        return None
    return {"goldens": int(m.group(1)), "ok": int(m.group(2)),
            "failures": int(m.group(3)), "unverifiable": int(m.group(4)),
            "v1": int(m.group(5)), "v2": int(m.group(6))}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rebaseline", action="store_true",
                    help="write the current measurement as the new baseline")
    ap.add_argument("--force", action="store_true",
                    help="with --rebaseline, allow raising the baseline")
    args = ap.parse_args()

    cur = measure()
    if cur is None:
        return 2
    print("measured  goldens=%d ok=%d failures=%d unverifiable=%d (v1=%d v2=%d)"
          % (cur["goldens"], cur["ok"], cur["failures"], cur["unverifiable"],
             cur["v1"], cur["v2"]))

    if cur["failures"]:
        print("RATCHET FAIL: %d golden(s) do not match retail. Fix before anything else."
              % cur["failures"])
        return 1

    old = None
    if os.path.exists(BASELINE):
        with open(BASELINE, "r", encoding="utf-8") as fh:
            old = json.load(fh)

    if args.rebaseline:
        if old is not None and cur["unverifiable"] > old.get("unverifiable", 0) and not args.force:
            print("REFUSING to raise the baseline %d -> %d without --force."
                  % (old.get("unverifiable"), cur["unverifiable"]))
            return 1
        payload = dict(cur)
        payload["updated"] = time.strftime("%Y-%m-%dT%H:%M:%S")
        payload["note"] = ("Lower bound on how well the golden set is checkable. "
                           "unverifiable = goldens with neither a per-instruction length "
                           "field nor a .match.bytes sidecar. A rise means checkability was "
                           "lost; see docs/ai/autonomous-ops.md.")
        tmp = BASELINE + ".tmp"
        with open(tmp, "w", newline="\n", encoding="utf-8") as fh:
            json.dump(payload, fh, indent=1)
            fh.write("\n")
        os.replace(tmp, BASELINE)
        print("baseline written:", json.dumps(payload))
        return 0

    if old is None:
        print("NO BASELINE yet. Run: python tools/ratchet_unverifiable.py --rebaseline")
        return 2

    base = old.get("unverifiable", 0)
    print("baseline  %d (stored %s)" % (base, old.get("updated", "?")))
    if cur["goldens"] != old.get("goldens", cur["goldens"]):
        print("note: golden population moved %d -> %d (blesses/deletes). Re-baseline "
              "with --rebaseline once that is intentional."
              % (old.get("goldens"), cur["goldens"]))
    if cur["unverifiable"] > base:
        print("RATCHET FAIL: unverifiable rose %d -> %d (+%d). A golden lost its length "
              "field or its .match.bytes sidecar. Never fix this by re-baselining upward; "
              "restore the sidecar (bless-time artifact only -- never synthesise one from "
              "PE bytes) or bless a v2 golden which stores bytes inline."
              % (base, cur["unverifiable"], cur["unverifiable"] - base))
        return 1
    if cur["unverifiable"] < base:
        print("IMPROVED: %d -> %d. Re-baseline with --rebaseline to lock the gain in."
              % (base, cur["unverifiable"]))
    print("RATCHET OK: unverifiable %d <= baseline %d" % (cur["unverifiable"], base))
    return 0


if __name__ == "__main__":
    sys.exit(main())
