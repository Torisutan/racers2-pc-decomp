"""publish_all.py - AUTO-PUBLISH both GitHub repos whenever something changed (user rule 04.12.2026: "Both repo should
always publish if something's changed. Automatically"). Wired as the project Stop / SubagentStop hook
(.claude/settings.json) and as the last stage of auto_pipeline; safe to run any time by hand.

  1. cheap local check (no network): does the public mirror's allow-list differ (publish_mirror --dry-run) and do the
     AI files differ from the private clone? Nothing changed -> exit at once (silent).
  2. fetch_repos.py first (user rule: fetch the newest repo before doing anything). Conflict -> publish NOTHING.
  3. private AI repo  -> push_ai_repo.py (secret scan; refuses when behind).
  4. public mirror    -> publish_mirror.py, but ONLY when the last journal gate is PASS **and** no src/ or include/
     file was modified after that gate (ungated code never goes public; tools/dump-only changes publish at once).
Never raises in --hook mode: prints one JSON line ({"systemMessage": ...}) only when it did or blocked something.
A lock file (scratch/publish_all.lock) keeps parallel hook runs (several subagents stopping) from colliding.
"""
import argparse, datetime, json, os, re, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
LOCK = os.path.join(ROOT, "scratch", "publish_all.lock")
LOG = os.path.join(ROOT, "scratch", "publish_all.log")
sys.path.insert(0, HERE)


def run(tool, *args, timeout=900):
    r = subprocess.run([sys.executable, os.path.join(HERE, tool), *args], cwd=ROOT, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=timeout)
    return r.returncode, (r.stdout + r.stderr).strip()


def mirror_pending():
    rc, out = run("publish_mirror.py", "--dry-run")
    m = re.search(r"\+(\d+) ~(\d+) -(\d+)", out)
    return (sum(map(int, m.groups())) if m else -1), out


def ai_pending():
    import push_ai_repo as P
    if not os.path.isdir(os.path.join(P.REPO, ".git")):
        return 0
    src = set().union(*(P.files_under(ROOT, p) for p in P.PATHS))
    dst = set().union(*(P.files_under(P.REPO, p) for p in P.PATHS))
    rd = lambda b, f: open(os.path.join(b, f), "rb").read().replace(b"\r\n", b"\n")
    return len(dst - src) + sum(1 for f in src if f not in dst or rd(ROOT, f) != rd(P.REPO, f))


def gate_ok():
    """(ok, why): last journal gate PASS and no src/include edit after it."""
    import user_rulings
    bad = user_rulings.check()
    if bad:
        return False, f"user ruling {bad[0][0]} violated ({bad[0][1]} lacks {bad[0][2]!r}) - restore it (tools/user_rulings.py)"
    import journal
    gates = [e for e in journal.entries() if e.get("kind") == "gate"]
    if not gates or "PASS" not in gates[-1].get("text", ""):
        return False, "last gate is not PASS"
    ts = datetime.datetime.strptime(gates[-1]["ts"][:16], "%Y-%m-%d %H:%M").timestamp() + 60
    import publish_mirror
    for top in ("src", "include"):
        for d, dn, fs in os.walk(os.path.join(ROOT, top)):
            dn[:] = [x for x in dn if x not in ("goldens", "__pycache__")]
            for f in fs:
                p = os.path.join(d, f)
                if os.path.getmtime(p) > ts:
                    rel = os.path.relpath(p, ROOT).replace("\\", "/")
                    # A file byte-identical to the mirror clone is PUBLISHED state (gated by whoever pushed it):
                    # fetch_repos rewrites fetched files, so their mtime alone used to block every publish
                    # after a fetch (2026-12-04: a collaborator's CheckPoint.cpp held back this tree's tools).
                    mp = os.path.join(publish_mirror.MIRROR, rel)
                    if os.path.exists(mp) and open(mp, "rb").read() == open(p, "rb").read():
                        continue
                    return False, f"{rel} changed after the last gate ({gates[-1]['ts']}) - run the gate first"
    rc, out = run("audit_boundaries.py")
    if rc != 0:
        return False, "audit_boundaries: new split/merge/overlap finding(s) - " + (out.strip().splitlines() or ["?"])[-1][:120]
    return True, ""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hook", action="store_true", help="hook mode: never fail, one JSON line or nothing")
    a = ap.parse_args()
    os.makedirs(os.path.dirname(LOCK), exist_ok=True)
    try:
        if os.path.exists(LOCK) and time.time() - os.path.getmtime(LOCK) > 1200:
            os.remove(LOCK)                       # stale lock from a crashed run
        fd = os.open(LOCK, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
        os.close(fd)
    except FileExistsError:
        return 0                                  # another run is publishing right now
    msgs, blocked = [], False
    try:
        nm, _ = mirror_pending()
        na = ai_pending()
        if nm == 0 and na == 0:
            return 0
        rc, out = run("fetch_repos.py")
        if rc != 0:
            msgs.append("auto-publish BLOCKED: fetch_repos reports a conflict - " + out.splitlines()[-1])
            blocked = True
            return 0
        if na:
            rc, out = run("push_ai_repo.py")
            if rc != 0:                       # a collaborator pushed first: pull their work in, retry once
                run("fetch_repos.py")
                rc, out = run("push_ai_repo.py")
            msgs.append(("AI repo: " + out.splitlines()[-1]) if rc == 0 else f"AI repo push FAILED: {out[-200:]}")
            blocked |= rc != 0
        if nm:
            ok, why = gate_ok()
            if not ok:
                msgs.append(f"mirror: {nm} change(s) waiting - {why}")
            else:
                rc, out = run("publish_mirror.py")
                if rc != 0 and "push" in out.lower():   # lost a push race: fetch (merges theirs), retry once
                    run("fetch_repos.py")
                    rc, out = run("publish_mirror.py")
                last = [l for l in out.splitlines() if l.startswith("publish_mirror:")][-2:]
                msgs.append(("mirror: " + " / ".join(last)) if rc == 0 else f"mirror publish FAILED: {out[-200:]}")
                blocked |= rc != 0
    except Exception as e:                        # hook mode must never break a turn
        msgs.append(f"auto-publish error: {e}")
        blocked = True
        if not a.hook:
            raise
    finally:
        try:
            os.remove(LOCK)
        except OSError:
            pass
        if msgs:
            with open(LOG, "a", encoding="utf-8") as fh:
                fh.write(datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S ") + " | ".join(msgs) + "\n")
            if a.hook:
                print(json.dumps({"systemMessage": "publish_all: " + " | ".join(msgs)}))
            else:
                print("\n".join(msgs))
    return 0 if a.hook else (1 if blocked else 0)


if __name__ == "__main__":
    sys.exit(main())
