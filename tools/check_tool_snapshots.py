"""Gate: refuse to accept an edit to a scoped tool whose bytes were never recorded.

There is no VCS in this tree, so the only rollback path is the manifest maintained by
tools/tool_snapshot.py. A file whose CURRENT sha256 appears nowhere in that manifest cannot be
rolled back, so it is an unguarded edit and this gate fails.

Run with no args to check. --selftest proves the checker can report nonzero.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tool_snapshot as TS


def scan(scope):
    root = os.path.join(TS.REPO, scope)
    if not os.path.isdir(root):
        raise SystemExit("scope %s is not a directory under %s" % (scope, TS.REPO))
    known = TS.known_shas()
    untracked = []
    scanned = 0
    for dirpath, _dirs, files in os.walk(root):
        if "__pycache__" in dirpath:
            continue
        for f in sorted(files):
            if not f.endswith(".py"):
                continue
            p = os.path.join(dirpath, f)
            r = TS.rel(p)
            scanned += 1
            if TS.sha256_file(p) not in known.get(r, set()):
                untracked.append((r, os.path.getsize(p)))
    return scanned, sorted(untracked)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scope", action="append")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    scopes = a.scope or [TS.DEFAULT_SCOPE]
    if not os.path.exists(TS.MANIFEST):
        print("VERDICT: FAIL -- no manifest at %s; run `python tools/tool_snapshot.py baseline`"
              % TS.MANIFEST)
        return 1
    total = 0
    bad = []
    for s in scopes:
        n, u = scan(s)
        total += n
        bad += u
    print("tool snapshot gate: %d scoped .py files, %d unrecorded" % (total, len(bad)))
    for r, sz in bad:
        print("  UNRECORDED %s (%d B) -- snapshot before editing, or stamp after" % (r, sz))
    if bad:
        print("VERDICT: FAIL")
        return 1
    print("VERDICT: PASS")
    return 0


def selftest():
    import tempfile
    tmp = tempfile.mkdtemp(prefix="check_tool_snapshots_st-")
    save = (TS.REPO, TS.BACKUP_DIR, TS.MANIFEST)
    TS.REPO = tmp
    TS.BACKUP_DIR = os.path.join(tmp, "bk")
    TS.MANIFEST = os.path.join(TS.BACKUP_DIR, "manifest.jsonl")
    ok = False
    try:
        os.makedirs(os.path.join(tmp, "tools"))
        victim = os.path.join(tmp, "tools", "gated.py")
        TS._write_binary(victim, b"x = 1\n")
        TS.baseline("tools" + os.sep)
        scanned, bad = scan("tools" + os.sep)
        if bad:
            print("selftest step 1 failed: a baseline file was reported unrecorded:", bad)
            return 1
        TS.snapshot(victim, reason="selftest")
        TS.stamp(victim)
        TS._write_binary(victim, b"x = 2  # edited with no snapshot\n")
        _n, bad = scan("tools" + os.sep)
        if not bad:
            print("selftest step 2 failed: an unrecorded edit was NOT reported -- gate is blind")
            return 1
        if bad[0][0] != "tools/gated.py":
            print("selftest step 2 failed: wrong file reported:", bad)
            return 1
        TS.restore(victim, reason="selftest rollback")
        _n, bad = scan("tools" + os.sep)
        if bad:
            print("selftest step 3 failed: a rolled-back file is still reported:", bad)
            return 1
        if open(victim, "rb").read() != b"x = 1\n":
            print("selftest step 3 failed: rollback did not restore the original bytes")
            return 1
        print("SELFTEST PASS: baseline is clean, an unrecorded edit FAILS the gate, "
              "restore clears it and returns the original bytes")
        ok = True
    finally:
        TS.REPO, TS.BACKUP_DIR, TS.MANIFEST = save
        import shutil
        shutil.rmtree(tmp, ignore_errors=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
