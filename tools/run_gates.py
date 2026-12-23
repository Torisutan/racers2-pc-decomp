"""One command for the standing gate set, with a summary that fits in a coordinator's context.

Two profiles:
  --under-lock  only the gates verified safe while another agent holds the build lock
                (nothing here spawns cl/dumpbin/link/cvtres), per autonomous-ops.md
  --free        every standing gate, for when NO compile sweep can be running
Nothing here runs audit_bytematch.py or verify_tu.py; those compile into the SHARED obj and must be
run deliberately, one at a time, with the lock.

Each gate prints one line: NAME rc=N | last non-empty output line. Failures are re-listed at the end.
--only A,B runs a subset. --selftest proves a failing gate is reported as failing.
"""
import argparse
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

UNDER_LOCK = [
    ("check_ledger_form", ["tools/check_ledger_form.py"]),
    ("check_dup_addr", ["tools/check_dup_addr.py"]),
    ("map_oracle_selftest", ["tools/map_oracle.py", "selftest"]),
    ("map_oracle_policy", ["tools/map_oracle.py", "policy"]),
    ("coverage_dashboard", ["tools/coverage_dashboard.py"]),
    ("ratchet_unverifiable", ["tools/ratchet_unverifiable.py"]),
    ("audit_golden_target_all", ["tools/audit_golden_target.py", "--all"]),
    ("check_tool_snapshots", ["tools/check_tool_snapshots.py"]),
    ("check_ledger_key_forms", ["tools/check_ledger_key_forms.py"]),
    ("check_write_guards", ["tools/check_write_guards.py"]),
    ("check_row_dup_guard", ["tools/check_row_dup_guard.py"]),
    ("check_golden_binding", ["tools/check_golden_binding.py"]),
    ("check_queue_lock_flag", ["tools/check_queue_lock_flag.py"]),
    ("check_counts_block", ["tools/check_counts_block.py"]),
    ("test_ledger_vendor", ["tools/test_ledger_vendor.py"]),
    ("audit_exempt_sites", ["tools/audit_exempt_sites.py", "--scope", "all"]),
    ("audit_abandoned_claims", ["tools/audit_abandoned_claims.py"]),
    ("verify_stageable_rows", ["tools/verify_stageable_rows.py", "--selftest"]),
    ("census_entry_candidates", ["tools/census_entry_candidates.py", "--selftest"]),
    ("check_queue_duplicates", ["tools/check_queue_duplicates.py"]),
    ("coverage_report", ["tools/coverage_report.py"]),
]
FREE_EXTRA = [
    ("index_evidence_check", ["tools/index_evidence.py", "--check"]),
    # og_disasm_cached can spawn dumpbin on a cold cache, so it is NOT under-lock. Its selftest
    # is what keeps the virtual-edge census honest: it re-finds the three known 0x0041dec0
    # vtable sites, asserts the slot-alignment invariant that caught the broken byte-scan
    # version, and cross-checks its direct-call set against medium_worklist.call_targets.
    ("census_vcall_edges", ["tools/census_vcall_edges.py", "--selftest"]),
    # 2026-11-30: both compile (private build dirs), so FREE only. The resolver set guards every automated
    # promotion's label; the target check is the gate's stage 2 run standalone.
    ("variant_search_resolve", ["tools/variant_search.py", "--selftest-resolve"]),
    # 2026-12-22: compiles a probe on sp5/base/rtm (private dirs) and holds the inline plan to the compiler listing.
    ("inline_plan_selftest", ["tools/inline_plan.py", "--selftest"]),
    ("why_c2_selftest", ["tools/why_c2.py", "--selftest"]),
    ("layout_check_selftest", ["tools/layout_check.py", "--selftest"]),
    ("reloc_target_check_all", ["tools/reloc_target_check.py", "--all"]),
]


def run(name, argv, timeout=900):
    try:
        p = subprocess.run([sys.executable] + argv, cwd=REPO, capture_output=True,
                           text=True, timeout=timeout, errors="replace")
        out = (p.stdout or "") + (p.stderr or "")
        rc = p.returncode
    except subprocess.TimeoutExpired:
        return name, 124, "TIMEOUT after %ds" % timeout
    except Exception as exc:
        return name, 125, "%s: %s" % (type(exc).__name__, exc)
    last = ""
    for line in out.splitlines():
        line = line.strip()
        if line:
            last = line
    return name, rc, last[:220]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--free", action="store_true", help="include gates that need no compile sweep")
    ap.add_argument("--only")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        n, rc, last = run("deliberate-failure", ["-c", "import sys;print('boom');sys.exit(3)"])
        if rc != 3 or "boom" not in last:
            print("SELFTEST FAIL: a gate exiting 3 was not reported as rc=3 with its output "
                  "(got rc=%r last=%r) -- the runner is blind" % (rc, last))
            return 1
        n2, rc2, last2 = run("deliberate-success", ["-c", "import sys;print('fine')"])
        if rc2 != 0:
            print("SELFTEST FAIL: a clean gate reported rc=%r -- the runner false-alarms" % rc2)
            return 1
        print("SELFTEST PASS: a nonzero gate is reported nonzero, a clean gate clean")
        return 0
    plan = list(UNDER_LOCK) + (FREE_EXTRA if a.free else [])
    if a.only:
        want = {s.strip() for s in a.only.split(",")}
        plan = [e for e in plan if e[0] in want]
        missing = want - {e[0] for e in plan}
        if missing:
            print("unknown gate names:", ", ".join(sorted(missing)))
            return 2
    fails = []
    print("gates: %d (%s profile)" % (len(plan), "free" if a.free else "under-lock"))
    for name, argv in plan:
        n, rc, last = run(name, argv)
        mark = "ok " if rc == 0 else "FAIL"
        print("%s %-26s rc=%-3s %s" % (mark, n, rc, last))
        if rc != 0:
            fails.append((n, rc))
    print("SUMMARY %d gates, %d failing%s" % (len(plan), len(fails),
          (": " + ", ".join("%s(rc=%d)" % f for f in fails)) if fails else ""))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
