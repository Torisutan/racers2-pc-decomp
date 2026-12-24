"""coord.py - SHARED work claims across collaborators (user 04.12.2026: "we get another collaborateur ... keep track
so no double work gets done"). Claims live in the PRIVATE repo racers2-pc-decomp-ai under coord/claims/, one JSON
file per target. A git PUSH is the lock: two people claiming the same target race on the push, the loser rebases,
sees the other file and gets BUSY.

Used automatically by `lr2 claim / release / claims` for SHARED targets (cpp:..., hdr:..., 0x..., anything except the
machine-local `build` and `status`). Standalone:

  python tools/coord.py whoami                     your person id (LR2_PERSON, else scratch/lr2_person.txt, else gh login)
  python tools/coord.py set-person <name>          pin it (scratch/, local only)
  python tools/coord.py list                       every active claim of every collaborator
  python tools/coord.py claim <target> --agent A [--ttl MIN] [--purpose P]
  python tools/coord.py release <target> --agent A

Exit codes: 0 ok · 3 BUSY (someone else holds it) · 4 OFFLINE/ERROR (fail closed: the claim is NOT registered).
LR2_COORD=off disables sharing (single-person / offline work - you accept the double-work risk).
"""
import argparse, contextlib, datetime, json, os, re, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
REPO = os.environ.get("LR2_AI_REPO", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "racers2-pc-decomp-ai"))
DIR = "coord/claims"
LOCK = os.path.join(ROOT, "scratch", "ai_clone.lock")
PERSON_FILE = os.path.join(ROOT, "scratch", "lr2_person.txt")
LOCAL_ONLY = ("build", "status")
# Swarm brake (user 05.12.2026: collaborators' agent swarms flood the tree): one person may hold at most this many
# active shared claims at once, whatever harness or tool takes them. task.py adds its own, lower lease cap.
# A swarm is MANY agents, so the brake counts agents: at most AGENT_CAP distinct agents per person hold claims at
# once (a new agent waits until one finishes), and one agent holds at most CLAIM_CAP claims.
AGENT_CAP = int(os.environ.get("LR2_AGENT_CAP", "4"))
CLAIM_CAP = int(os.environ.get("LR2_CLAIM_CAP", "12"))


def shared(target):
    return os.environ.get("LR2_COORD", "on").lower() != "off" and target not in LOCAL_ONLY


@contextlib.contextmanager
def clone_lock(timeout=300):
    """One writer on the AI clone at a time (claims, push_ai_repo, fetch_repos all take it)."""
    os.makedirs(os.path.dirname(LOCK), exist_ok=True)
    t0 = time.time()
    while True:
        try:
            fd = os.open(LOCK, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            os.write(fd, str(os.getpid()).encode())
            os.close(fd)
            break
        except FileExistsError:
            try:
                stale = time.time() - os.path.getmtime(LOCK) > 600
            except FileNotFoundError:
                # The holder released after O_EXCL failed; retry acquisition.
                continue
            if stale:
                try:
                    os.remove(LOCK)      # stale (crashed holder)
                except FileNotFoundError:
                    # Another waiter recovered it first.
                    continue
                continue
            if time.time() - t0 > timeout:
                raise RuntimeError("AI clone lock busy (scratch/ai_clone.lock)")
            time.sleep(0.5)
    try:
        yield
    finally:
        try:
            os.remove(LOCK)
        except OSError:
            pass


def git(*args, check=True):
    r = subprocess.run(["git", "-C", REPO, *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if check and r.returncode:
        raise RuntimeError(f"git {' '.join(args)}: {r.stderr.strip()[:300]}")
    return r


def whoami():
    p = os.environ.get("LR2_PERSON", "").strip()
    if p:
        return p
    if os.path.exists(PERSON_FILE):
        p = open(PERSON_FILE, encoding="utf-8").read().strip()
        if p:
            return p
    r = subprocess.run(["gh", "api", "user", "--jq", ".login"], capture_output=True, text=True)
    p = r.stdout.strip()
    if p:
        os.makedirs(os.path.dirname(PERSON_FILE), exist_ok=True)
        open(PERSON_FILE, "w", encoding="utf-8").write(p)
        return p
    raise RuntimeError("no person id: set LR2_PERSON or `coord.py set-person <name>`")


def now():
    """UTC, without a zone. Collaborators sit in different time zones: a local time in a shared record was hours off for the other side."""
    return datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0, tzinfo=None)


def expires_utc(rec):
    """Records marked "utc" hold UTC; older ones hold the writer's local time, read as ours, as before."""
    t = datetime.datetime.fromisoformat(rec["expires"])
    return t if rec.get("utc") else t.astimezone(datetime.timezone.utc).replace(tzinfo=None)


def until(rec):
    """The end of a claim in this machine's local time, for messages."""
    return expires_utc(rec).replace(tzinfo=datetime.timezone.utc).astimezone().replace(tzinfo=None).isoformat()


def slug(target):
    return re.sub(r"[^A-Za-z0-9._-]", "_", target) + ".json"


def _sync():
    """Bring the clone to upstream. Local unpushed commits on a clone are DERIVED (failed pushes) -> safe to drop."""
    git("fetch", "--quiet", "origin")
    git("reset", "--quiet", "--hard", "@{u}")


def _read(path):
    p = os.path.join(REPO, path)
    if not os.path.exists(p):
        return None
    try:
        return json.load(open(p, encoding="utf-8"))
    except ValueError:
        return None


def active(rec):
    return rec and expires_utc(rec) > now()


def _commit_push(msg):
    git("add", "-A", DIR)
    if not git("status", "--porcelain", DIR).stdout.strip():
        return True
    git("-c", "user.name=lr2-coord", "-c", "user.email=noreply@anthropic.com", "commit", "-q", "-m", msg)
    return git("push", "-q", "origin", "HEAD", check=False).returncode == 0


def claim(target, agent, purpose="", ttl=90):
    me = whoami()
    path = f"{DIR}/{slug(target)}"
    with clone_lock():
        for attempt in range(4):
            _sync()
            cur = _read(path)
            if active(cur) and (cur["person"], cur["agent"]) != (me, agent):
                return 3, f"BUSY {target} held by {cur['person']}/{cur['agent']} until {until(cur)} ({cur.get('purpose', '')})"
            if not active(cur):
                d = os.path.join(REPO, DIR)
                mine = [r for r in (_read(f"{DIR}/{f}") for f in (os.listdir(d) if os.path.isdir(d) else []))
                        if active(r) and r["person"] == me]
                agents = {r["agent"] for r in mine}
                if agent not in agents and len(agents) >= AGENT_CAP:
                    return 3, (f"CAP {me} already runs {len(agents)} agents with claims ({', '.join(sorted(agents))}; "
                               f"LR2_AGENT_CAP={AGENT_CAP}): a new agent waits until one finishes")
                held = sum(1 for r in mine if r["agent"] == agent)
                if held >= CLAIM_CAP:
                    return 3, (f"CAP {me}/{agent} already holds {held} claims (LR2_CLAIM_CAP={CLAIM_CAP}): "
                               f"finish and release work before claiming {target}")
            rec = {"target": target, "person": me, "agent": agent, "purpose": purpose,
                   "ts": now().isoformat(), "expires": (now() + datetime.timedelta(minutes=ttl)).isoformat(), "utc": True}
            os.makedirs(os.path.join(REPO, DIR), exist_ok=True)
            json.dump(rec, open(os.path.join(REPO, path), "w", encoding="utf-8"), indent=1)
            if _commit_push(f"claim {target} ({me}/{agent})"):
                return 0, f"SHARED-CLAIMED {target} by {me}/{agent} until {until(rec)}"
            time.sleep(1 + attempt)          # lost the push race: re-sync and re-check
    return 4, f"ERROR could not register shared claim for {target} (push kept failing)"


def release(target, agent):
    me = whoami()
    path = f"{DIR}/{slug(target)}"
    with clone_lock():
        for attempt in range(4):
            _sync()
            cur = _read(path)
            if not cur or (cur["person"], cur["agent"]) != (me, agent):
                return 0, "SHARED NOT HELD"
            os.remove(os.path.join(REPO, path))
            if _commit_push(f"release {target} ({me}/{agent})"):
                return 0, "SHARED-RELEASED"
            time.sleep(1 + attempt)
    return 4, f"ERROR could not release shared claim {target}"


def list_claims(sync=True):
    with clone_lock():
        if sync:
            _sync()
        d = os.path.join(REPO, DIR)
        recs = [_read(f"{DIR}/{f}") for f in (sorted(os.listdir(d)) if os.path.isdir(d) else [])]
    return [r for r in recs if active(r)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest="cmd", required=True)
    sp.add_parser("whoami")
    s = sp.add_parser("set-person"); s.add_argument("name")
    sp.add_parser("list")
    s = sp.add_parser("claim"); s.add_argument("target"); s.add_argument("--agent", required=True)
    s.add_argument("--ttl", type=int, default=90); s.add_argument("--purpose", default="")
    s = sp.add_parser("release"); s.add_argument("target"); s.add_argument("--agent", required=True)
    a = ap.parse_args()
    try:
        if a.cmd == "whoami":
            print(whoami())
        elif a.cmd == "set-person":
            os.makedirs(os.path.dirname(PERSON_FILE), exist_ok=True)
            open(PERSON_FILE, "w", encoding="utf-8").write(a.name.strip())
            print("person =", a.name.strip())
        elif a.cmd == "list":
            for r in list_claims():
                print(f"{r['target']}  {r['person']}/{r['agent']}  until {until(r)}  {r.get('purpose', '')}")
        elif a.cmd == "claim":
            rc, msg = claim(a.target, a.agent, a.purpose, a.ttl)
            print(msg)
            return rc
        elif a.cmd == "release":
            rc, msg = release(a.target, a.agent)
            print(msg)
            return rc
    except RuntimeError as e:
        print(f"OFFLINE/ERROR {e}")
        return 4
    return 0


if __name__ == "__main__":
    sys.exit(main())
