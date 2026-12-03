#!/usr/bin/env python
"""check_row_dup_guard.py -- does row creation REFUSE an address that already has a row?

Red-by-design harness for hk-row-creation-refuse-duplicate-pc-addr. It exercises the
ONE sanctioned path by which a new status.json row gets staged:
    safe_append.py --json-rows  ->  docs/evidence/_audit/ledger-fixes-pending.json
(verified 2026-10-18 by AST-scanning every tools/*.py: no tool writes a row into
status.json's `functions` dict -- the only ledger writers are fix_sizes.py,
reconcile_ps2_names.py and recount_status.py, and all three mutate fields of rows
they iterate over, which cannot create a key.)

EVERY WRITE GOES TO A THROWAWAY COPY IN %TEMP%. The real status.json is copied in and
opened read-only; its sha256 is re-taken at the end and printed, so a bug that touched
the real ledger would be visible.

Cases (each gets its own copy of the pending array, so a control cannot mask a dup):
  A create at an address the ledger OWNS            -> must REFUSE, bytes unchanged
  B create at a free address (CONTROL)              -> must SUCCEED  (proves A can fail)
  C create at `<owned-addr>#sFileName`              -> must REFUSE (suffix is not a new address)
  D field-fix whose addr is shared by 2 ledger rows -> must REFUSE (ambiguous target)
  E one payload carrying 2 rows for one address     -> must REFUSE

Exit 0 = every refusal fired and the control still wrote. Exit 1 = at least one
dup was accepted (RED), or the control was refused too, which means the check
cannot fail -- printed as `VACUOUS: the check cannot fail`.
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
APPEND = os.path.join(HERE, "safe_append.py")
REAL_STATUS = os.path.join(os.path.dirname(HERE), "docs", "evidence", "_audit", "status.json")
RESULTS = []


def sha256(path):
    with open(path, "rb") as handle:
        return hashlib.sha256(handle.read()).hexdigest()


def write(path, text):
    with open(path, "w", encoding="utf-8", newline="") as handle:
        handle.write(text)


def ledger_copy(dst, extra_keys=()):
    """Copy the REAL ledger (read-only source) and optionally stage duplicate keys in the COPY."""
    rows = json.load(open(REAL_STATUS, encoding="utf-8"))
    fns = rows["functions"]
    for key, template_key in extra_keys:
        fns[key] = dict(fns[template_key])
    write(dst, json.dumps(rows, indent=1, ensure_ascii=False).replace("\n", "\r\n"))
    return dst


def fresh_pending(dirpath, name):
    path = os.path.join(dirpath, name)
    write(path, "[]\n")
    return path


def run_append(pending, payload, status, extra=()):
    payload_file = pending + ".in.json"
    write(payload_file, json.dumps(payload, indent=1, ensure_ascii=False))
    cmd = [sys.executable, APPEND, pending, "--json-rows", "--text-file", payload_file, "--no-bak"]
    if status:
        cmd += ["--status", status]
    cmd += list(extra)
    proc = subprocess.run(cmd, capture_output=True, text=True)
    return proc


def case(name, dirpath, expect_refuse, payload, status, seeds=(), must_name=()):
    pending = fresh_pending(dirpath, name + ".pending.json")
    ledger = None
    if status == "copy":
        ledger = os.path.join(dirpath, name + ".status.json")
        rows = json.load(open(REAL_STATUS, encoding="utf-8"))
        write(ledger, json.dumps(rows, indent=1, ensure_ascii=False).replace("\n", "\r\n"))
        for key, template in seeds:
            doc = json.load(open(ledger, encoding="utf-8"))
            doc["functions"][key] = dict(doc["functions"][template])
            write(ledger, json.dumps(doc, indent=1, ensure_ascii=False).replace("\n", "\r\n"))
    before = open(pending, "rb").read()
    proc = run_append(pending, payload, ledger, )
    after = open(pending, "rb").read()
    wrote = before != after
    refused = proc.returncode != 0
    usage = proc.returncode == 2
    if expect_refuse and usage:
        ok = False
    else:
        ok = (refused and not wrote) if expect_refuse else (not refused and wrote)
    detail = ["exit=%d  pending bytes %d -> %d (%s)"
              % (proc.returncode, len(before), len(after), "WROTE" if wrote else "untouched")]
    out = proc.stdout + proc.stderr
    said = [line.strip() for line in out.splitlines() if line.startswith("FAIL:")]
    if said:
        detail.append("said: " + said[0][:150])
    for token in must_name:
        if token in out:
            detail.append("names %s in the refusal: yes" % token)
        else:
            detail.append("names %s in the refusal: NO -- message does not identify the owner"
                          % token)
            ok = False
    RESULTS.append((name, ok, expect_refuse))
    if expect_refuse and usage:
        verdict = "RED -- exit 2 is a USAGE error, not a refusal"
    else:
        verdict = "OK" if ok else ("RED -- accepted the duplicate" if expect_refuse
                                   else "VACUOUS -- the guard also refused the control")
    print("%-30s expect=%-8s %s" % (name, "refuse" if expect_refuse else "write", verdict))
    for line in detail:
        print("      " + line)
    return ok


def main():
    if not os.path.isfile(REAL_STATUS):
        print("cannot find the real ledger to copy: %s" % REAL_STATUS)
        return 1
    real_before = sha256(REAL_STATUS)
    help_out = subprocess.run([sys.executable, APPEND, "--help"], capture_output=True,
                              text=True).stdout
    supports_status = "--status" in help_out
    print("safe_append supports --status (test against a COPY): %s" % supports_status)
    if not supports_status:
        print("   pre-fix helper never reads the ledger at all, so every case runs without --status")
    dirpath = tempfile.mkdtemp(prefix="rowdupguard-")
    try:
        owned = "0x004a2320"
        case("A create-on-owned-addr", dirpath, True,
             {"id": "rowguard-A", "pc_addr": owned, "state": "IDENTIFIED",
              "ps2_name": "[inferred] someNewThing()", "evidence": "x", "ts": "2026-10-18"},
             "copy" if supports_status else None, must_name=["0x004a2320"])
        case("B CONTROL create-on-free-addr", dirpath, False,
             {"id": "rowguard-B", "pc_addr": "0x00ffff00", "state": "IDENTIFIED",
              "ps2_name": "[inferred] controlNeverRowed()", "evidence": "x", "ts": "2026-10-18"},
             "copy" if supports_status else None)
        case("C create-suffixed-on-owned", dirpath, True,
             {"id": "rowguard-C", "pc_addr": owned + "#sFileName", "state": "IDENTIFIED",
              "ps2_name": "[inferred] otherIdentity()", "evidence": "x", "ts": "2026-10-18"},
             "copy" if supports_status else None, must_name=["0x004a2320"])
        case("D fix-ambiguous-address", dirpath, True,
             {"id": "rowguard-D", "addr": owned, "field": "ps2_name", "wrong": "a",
              "correct": "b", "evidence": "x", "ts": "2026-10-18"},
             "copy", seeds=[(owned + "#sFileName", owned)],
             must_name=[owned, owned + "#sFileName"])
        case("E payload-internal-dup", dirpath, True,
             [{"id": "rowguard-E1", "pc_addr": "0x004d0000", "state": "IDENTIFIED",
               "ps2_name": "x", "evidence": "x", "ts": "2026-10-18"},
              {"id": "rowguard-E2", "pc_addr": "0x004d0000#Other", "state": "IDENTIFIED",
               "ps2_name": "y", "evidence": "x", "ts": "2026-10-18"}],
             "copy" if supports_status else None)
    finally:
        shutil.rmtree(dirpath, ignore_errors=True)
    real_after = sha256(REAL_STATUS)
    print("\nreal status.json sha256 before %s" % real_before[:16])
    print("real status.json sha256 after  %s   (%s)"
          % (real_after[:16], "UNCHANGED" if real_after == real_before else "MODIFIED -- BUG"))
    bad = [n for n, ok, _ in RESULTS if not ok]
    vacuous = [n for n, ok, exp in RESULTS if not ok and not exp]
    print("\nCASES %d   FAILED %d%s" % (len(RESULTS), len(bad), ("  -- " + ", ".join(bad)) if bad else ""))
    if vacuous:
        print("VACUOUS: the check cannot fail (%s)" % ", ".join(vacuous))
    if bad:
        print("VERDICT: RED -- row creation still accepts a duplicate address")
        return 1
    print("VERDICT: GREEN -- creation refuses an owned address, control still writes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
