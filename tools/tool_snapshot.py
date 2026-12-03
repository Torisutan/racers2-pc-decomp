"""Edit-rollback path for this tree, which has NO version control (git is not installed).

Every file under the guarded scope is hash-stamped in a manifest. Before an edit, `snapshot`
copies the pre-edit bytes into the backup dir. After an edit, `stamp` records the new bytes.
`tools/check_tool_snapshots.py` then fails for any scoped file whose CURRENT bytes were never
recorded, which is exactly an edit nobody could roll back.

Manifest: docs/evidence/_audit/_tool-backups/manifest.jsonl, one JSON object per line:
  event    baseline | snapshot | restore | stamp
  target   path relative to the repo root, as stored
  sha256   sha256 of the bytes AT THE TIME of the event (pre-edit bytes for snapshot)
  sha_after  snapshot only: reserved, filled by `stamp` on the next event for that target
  backup   backup filename (snapshot/restore only)
  size     bytes
  reason   free text
"""
import argparse
import hashlib
import json
import os
import shutil
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BACKUP_DIR = os.path.join(REPO, "docs", "evidence", "_audit", "_tool-backups")
MANIFEST = os.path.join(BACKUP_DIR, "manifest.jsonl")
DEFAULT_KEEP = 8
DEFAULT_SCOPE = os.path.join("tools", "")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def rel(path):
    p = os.path.abspath(path)
    if p.startswith(REPO + os.sep):
        return os.path.relpath(p, REPO).replace("\\", "/")
    return None


def _write_binary(path, data):
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC | os.O_BINARY)
    try:
        os.write(fd, data)
        os.fsync(fd)
    finally:
        os.close(fd)


def load_entries():
    if not os.path.exists(MANIFEST):
        return []
    out = []
    with open(MANIFEST, "r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            line = line.strip()
            if not line:
                continue
            try:
                out.append(json.loads(line))
            except ValueError:
                continue
    return out


def append_entry(**kw):
    os.makedirs(BACKUP_DIR, exist_ok=True)
    kw.setdefault("ts", time.strftime("%Y-%m-%d %H:%M:%S"))
    with open(MANIFEST, "a", encoding="utf-8", newline="\n") as fh:
        fh.write(json.dumps(kw, sort_keys=True) + "\n")
    return kw


def known_shas(target=None):
    m = {}
    for e in load_entries():
        t = e.get("target")
        if t is None:
            continue
        m.setdefault(t, set()).add(e.get("sha256"))
    if target is not None:
        return m.get(target, set())
    return m


def prune(target_rel, keep=DEFAULT_KEEP):
    base = os.path.basename(target_rel)
    keepers = []
    for name in sorted(os.listdir(BACKUP_DIR)):
        if name.startswith(base + ".") and not name.endswith(".tmp"):
            keepers.append(name)
    keepers.sort(reverse=True)
    removed = []
    for name in keepers[keep:]:
        try:
            os.remove(os.path.join(BACKUP_DIR, name))
            removed.append(name)
        except OSError:
            pass
    return removed


def snapshot(path, reason=""):
    r = rel(path)
    if r is None:
        raise SystemExit("refusing: %s is outside the repo root %s" % (path, REPO))
    if not os.path.exists(path):
        raise SystemExit("refusing: %s does not exist -- nothing to snapshot" % r)
    os.makedirs(BACKUP_DIR, exist_ok=True)
    before = sha256_file(path)
    stamp_utc = time.strftime("%Y%m%dT%H%M%SZ", time.gmtime())
    name = os.path.basename(r) + "." + stamp_utc + ".bak"
    dest = os.path.join(BACKUP_DIR, name)
    shutil.copyfile(path, dest)
    after_copy = sha256_file(dest)
    if after_copy != before:
        os.remove(dest)
        raise SystemExit("FAILED: backup bytes differ from source for %s" % r)
    removed = prune(r)
    e = append_entry(event="snapshot", target=r, sha256=before,
                     backup=name, size=os.path.getsize(path), reason=reason)
    return e, removed


def stamp(path):
    r = rel(path)
    if r is None or not os.path.exists(path):
        raise SystemExit("refusing to stamp %s" % path)
    return append_entry(event="stamp", target=r, sha256=sha256_file(path),
                        size=os.path.getsize(path))


def newest_backup(target_rel):
    base = os.path.basename(target_rel)
    cands = [n for n in sorted(os.listdir(BACKUP_DIR))
             if n.startswith(base + ".") and n.endswith(".bak")]
    return max(cands) if cands else None


def restore(path, backup=None, reason=""):
    r = rel(path)
    if r is None:
        raise SystemExit("refusing: %s is outside the repo root" % path)
    backup = backup or newest_backup(r)
    if not backup:
        raise SystemExit("no backup exists for %s -- cannot roll back" % r)
    src = os.path.join(BACKUP_DIR, backup)
    if not os.path.exists(src):
        raise SystemExit("backup %s is missing from %s" % (backup, BACKUP_DIR))
    want = None
    for e in load_entries():
        if e.get("backup") == backup and e.get("event") == "snapshot":
            want = e.get("sha256")
    data = open(src, "rb").read()
    if want and hashlib.sha256(data).hexdigest() != want:
        raise SystemExit("refusing to restore %s: backup hash != recorded pre-edit hash" % backup)
    _write_binary(path, data)
    back = open(path, "rb").read()
    if back != data:
        raise SystemExit("FAILED: readback mismatch after restore of %s" % r)
    e = append_entry(event="restore", target=r, sha256=want or hashlib.sha256(data).hexdigest(),
                     backup=backup, size=len(data), reason=reason)
    return e


def baseline(scope=DEFAULT_SCOPE):
    os.makedirs(BACKUP_DIR, exist_ok=True)
    root = os.path.join(REPO, scope)
    n = 0
    for dirpath, _dirs, files in os.walk(root):
        for f in sorted(files):
            if not f.endswith(".py"):
                continue
            p = os.path.join(dirpath, f)
            r = rel(p)
            if r in known_shas():
                continue
            append_entry(event="baseline", target=r, sha256=sha256_file(p),
                         size=os.path.getsize(p))
            n += 1
    return n


def selftest():
    import tempfile
    tmp = tempfile.mkdtemp(prefix="tool_snapshot_selftest-")
    global REPO, BACKUP_DIR, MANIFEST
    save = (REPO, BACKUP_DIR, MANIFEST)
    REPO = tmp
    BACKUP_DIR = os.path.join(tmp, "bk")
    MANIFEST = os.path.join(BACKUP_DIR, "manifest.jsonl")
    ok = True
    try:
        os.makedirs(os.path.join(tmp, "tools"))
        f = os.path.join(tmp, "tools", "victim.py")
        _write_binary(f, b"print('original')\n")
        baseline("tools" + os.sep)
        assert known_shas("tools/victim.py"), "baseline did not record the file"
        snapshot(f, reason="selftest pre-edit")
        _write_binary(f, b"print('CORRUPTED')\n")
        stamp(f)
        ks = known_shas("tools/victim.py")
        assert hashlib.sha256(open(f, "rb").read()).hexdigest() in ks, "stamp not recorded"
        restore(f)
        cur = open(f, "rb").read()
        assert cur == b"print('original')\n", "restore did not return the original bytes"
        _write_binary(f, b"print('edited without snapshot')\n")
        ks2 = known_shas("tools/victim.py")
        assert hashlib.sha256(open(f, "rb").read()).hexdigest() not in ks2, \
            "an unrecorded edit is invisible to the gate"
        print("SELFTEST PASS: baseline records, snapshot copies, restore is byte-exact, "
              "and an unrecorded edit is invisible->visible as required")
    except AssertionError as exc:
        ok = False
        print("SELFTEST FAIL:", exc)
    finally:
        REPO, BACKUP_DIR, MANIFEST = save
        shutil.rmtree(tmp, ignore_errors=True)
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("snapshot", "stamp", "restore", "verify", "list"):
        s = sub.add_parser(name)
        s.add_argument("--path")
        if name == "snapshot":
            s.add_argument("--reason", default="")
        if name == "restore":
            s.add_argument("--backup")
            s.add_argument("--reason", default="")
    b = sub.add_parser("baseline")
    b.add_argument("--scope", default=DEFAULT_SCOPE)
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "selftest":
        return selftest()
    if a.cmd == "baseline":
        n = baseline(a.scope)
        print("baseline: %d scoped files newly hash-recorded, manifest %s" % (n, MANIFEST))
        return 0
    if not a.path:
        raise SystemExit("--path is required for %s" % a.cmd)
    if a.cmd == "snapshot":
        e, gone = snapshot(a.path, a.reason)
        print("SNAPSHOT %s -> %s (sha256 %s)" % (e["target"], e["backup"], e["sha256"][:16]))
        if gone:
            print("pruned:", ", ".join(gone))
        return 0
    if a.cmd == "stamp":
        e = stamp(a.path)
        print("STAMP %s sha256 %s" % (e["target"], e["sha256"][:16]))
        return 0
    if a.cmd == "restore":
        e = restore(a.path, a.backup, a.reason)
        print("RESTORE %s from %s (readback verified)" % (e["target"], e["backup"]))
        return 0
    if a.cmd == "verify":
        r = rel(a.path)
        ks = known_shas(r)
        cur = sha256_file(a.path)
        tracked = cur in ks
        print("%s %s tracked=%s recorded=%d" % (r, cur[:16], tracked, len(ks)))
        return 0 if tracked else 1
    r = rel(a.path)
    for e in load_entries():
        if e.get("target") == r:
            print(e.get("ts"), e.get("event"), e.get("backup"), e.get("sha256", "")[:16], e.get("reason", ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
