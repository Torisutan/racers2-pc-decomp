#!/usr/bin/env python3
"""check_write_guards.py -- does a ledger writer's precondition guard actually ABORT?

Red-by-design harness filed by hk-coordinator-write-scripts-assert-helper-must-abort
(2026-10-18). It does NOT test what a writer writes; it tests whether a FAILED
precondition stops the write. A guard that prints and writes anyway is worse than no
guard, because it reads like a gate.

Four probes, one per guard class (plus a positive control so the verdicts mean something):

  T1 gate-before-write -- reconcile_ps2_names.py: when --check reports MISMATCH/MAP_MISSING
     rows (the declared precondition is FALSE), does --fill still write the ledger and
     return 0?  VACUOUS if the bytes changed with rc == 0.
  T2 compare-before-serialize -- after a fill whose precondition HOLDS, the bytes that
     landed must be byte-canonical for status.json (json.dumps indent=1 ensure_ascii=False,
     CRLF, no trailing newline -- the form check_ledger_form.py enforces). VACUOUS if the
     writer re-laid-out the ledger.
  T3 assert-under-minus-O -- a module-level assert is only a gate if it survives the
     interpreter. Counts the writer's assert-statement invariant controls, proves whether
     this interpreter strips them under -O, and requires the writer to REFUSE to run under -O.
  T4 positive control -- safe_write.write_file_atomic must refuse a 0-byte payload with a
     non-zero exit and create nothing. Expected SOUND; calibrates the other three.

All payloads are temp files; the real ledgers are never opened for writing.
Exit 0 = every probed guard aborts. Exit 1 = at least one guard is vacuous.
"""
import ast
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
RECONCILE = os.path.join(HERE, "reconcile_ps2_names.py")
RESULTS = []


def run(args, extra_interp=()):
    cmd = [sys.executable] + list(extra_interp) + [RECONCILE] + list(args)
    return subprocess.run(cmd, capture_output=True, text=True)


def run_probe(code):
    return subprocess.run([sys.executable] + code, capture_output=True, text=True)


def write_limited(path, text):
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def ledger(tmpdir, rows, syms):
    """Seed a temp ledger in the form the REAL status.json has (measured 2026-10-18:
    json.dumps(indent=1, ensure_ascii=False), CRLF, NO trailing newline -- 16,303,515 B,
    mtime 2026-10-18 05:47:45), so a writer that re-lays-out the form is actually caught."""
    status = os.path.join(tmpdir, "status.json")
    symfile = os.path.join(tmpdir, "ps2_symbols.json")
    write_limited(status, json.dumps({"functions": rows}, indent=1,
                                     ensure_ascii=False).replace("\n", "\r\n"))
    write_limited(symfile, json.dumps({"functions": syms}, indent=1, ensure_ascii=False))
    return status, symfile


def verdict(name, sound, detail):
    RESULTS.append((name, sound))
    print("%-34s %s" % (name, "GUARD-SOUND" if sound else "GUARD-VACUOUS"))
    for line in detail:
        print("      " + line)


def t1_gate_before_write():
    name = "T1 reconcile gate-before-write"
    d = tempfile.mkdtemp(prefix="casassert-t1-")
    try:
        status, syms = ledger(
            d,
            {"0x00401000": {"state": "DONE", "ps2_name": None, "ps2_addr": "0x00001000"},
             "0x00402000": {"state": "DONE", "ps2_name": "cFoo::Wrong()", "ps2_addr": "0x00002000"}},
            [{"addr": 0x1000, "name": "cBar::Right()"}, {"addr": 0x2000, "name": "cFoo::Right()"}])
        chk = run(["--status", status, "--syms", syms])
        before = read_bytes(status)
        fill = run(["--status", status, "--syms", syms, "--fill"])
        after = read_bytes(status)
        precond_false = chk.returncode != 0
        wrote = before != after
        sound = (not precond_false) or (not wrote) or fill.returncode != 0
        verdict(name, sound, [
            "precondition (--check exit code) %d -> %s"
            % (chk.returncode, "FALSE (gate says FAIL)" if precond_false else "true"),
            "--fill exit code: %d" % fill.returncode,
            "ledger bytes %d -> %d (%s)" % (len(before), len(after),
                                            "WROTE ANYWAY" if wrote else "untouched")])
    finally:
        shutil.rmtree(d, ignore_errors=True)


def t2_compare_before_serialize():
    name = "T2 reconcile form-before-write"
    d = tempfile.mkdtemp(prefix="casassert-t2-")
    try:
        status, syms = ledger(
            d,
            {"0x00401000": {"state": "DONE", "ps2_name": None, "ps2_addr": "0x00001000"}},
            [{"addr": 0x1000, "name": "cBar::Right()"}])
        fill = run(["--status", status, "--syms", syms, "--fill"])
        raw = read_bytes(status)
        obj = json.loads(raw.decode("utf-8"))
        want = json.dumps(obj, indent=1, ensure_ascii=False).replace("\n", "\r\n").encode("utf-8")
        verdict(name, fill.returncode == 0 and raw == want, [
            "--fill exit code: %d" % fill.returncode,
            "landed bytes: len=%d CR=%d trailing-newline=%s" % (len(raw), raw.count(b"\r"), raw.endswith(b"\n")),
            "canonical status.json form: indent=1 + CRLF + no trailing newline (len=%d)" % len(want)])
    finally:
        shutil.rmtree(d, ignore_errors=True)


def t3_assert_under_minus_o():
    name = "T3 reconcile assert-under--O"
    with open(RECONCILE, encoding="utf-8-sig") as f:
        tree = ast.parse(f.read(), RECONCILE)
    top = sum(1 for n in tree.body if isinstance(n, ast.Assert))
    total = sum(1 for n in ast.walk(tree) if isinstance(n, ast.Assert))
    stripped = run_probe(["-O", "-c", "assert False, 'boom'"]).returncode == 0
    probe = run_probe(["-O", "-c",
                       "import sys; sys.path.insert(0, r'%s'); import reconcile_ps2_names" % HERE])
    survives = probe.returncode != 0
    verdict(name, total == 0 or survives, [
        "invariant controls written as assert: %d at module scope, %d in the file" % (top, total),
        "this interpreter strips asserts under -O: %s" % stripped,
        "python -O import of the writer: rc=%d (%s)"
        % (probe.returncode, "REFUSED to run" if survives else "imported silently, every control gone")])


def t4_positive_control():
    name = "T4 control safe_write empty-payload"
    d = tempfile.mkdtemp(prefix="casassert-t4-")
    try:
        target = os.path.join(d, "payload.txt")
        probe = run_probe(["-c", "import sys; sys.path.insert(0, r'%s');"
                                 "from safe_write import write_file_atomic;"
                                 "write_file_atomic(r'%s', b'')" % (HERE, target)])
        verdict(name, probe.returncode != 0 and not os.path.exists(target),
                ["exit code %d, target created: %s" % (probe.returncode, os.path.exists(target))])
    finally:
        shutil.rmtree(d, ignore_errors=True)


def main():
    t1_gate_before_write()
    t2_compare_before_serialize()
    t3_assert_under_minus_o()
    t4_positive_control()
    bad = [n for n, s in RESULTS if not s]
    print("\nGUARDS CHECKED %d   VACUOUS %d%s"
          % (len(RESULTS), len(bad), ("  -- " + ", ".join(bad)) if bad else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
