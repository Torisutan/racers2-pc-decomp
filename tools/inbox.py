"""inbox.py - the conversation view of the shared journal, sized for the start of every tick.

The journal (docs/ai/journal.jsonl) is merged across collaborators, so it is also the message board:
  question  = an open item addressed to you: `journal.py ask <id> "..." --to <you>`, or (older entries, before
              `ask` existed) an open item from another agent whose text names you ("needs Torisutan's call").
  answer    = `journal.py reply <id> "..."` (or a close) by someone else on an item that you opened or asked.

  python tools/inbox.py            unseen conversation entries, then marks them seen (session.py start runs this)
  python tools/inbox.py --peek     same, without marking
  python tools/inbox.py pending    every question to you that you have not replied to yet (one line each)
  python tools/inbox.py --fetch    include what collaborators pushed since your last session start (loop ticks)

Token budget: one line when nothing is new; otherwise a header + at most --max lines of <= 150 chars.
Seen-state is local: scratch/inbox_seen_<person>.json (never published).
"""
import argparse, hashlib, json, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import journal  # noqa: E402

ROOT = journal.ROOT
WIDTH = 150


def key(e) -> str:
    raw = "|".join(str(e.get(k, "")) for k in ("ts", "kind", "id", "by", "person", "text"))
    return hashlib.sha1(raw.encode("utf-8")).hexdigest()[:16]


def seen_path(me: str) -> str:
    return os.path.join(ROOT, "scratch", f"inbox_seen_{re.sub(r'[^A-Za-z0-9_-]', '_', me)}.json")


def load_seen(me: str) -> set:
    try:
        return set(json.load(open(seen_path(me), encoding="utf-8")))
    except (OSError, ValueError):
        return set()


def save_seen(me: str, seen: set) -> None:
    os.makedirs(os.path.dirname(seen_path(me)), exist_ok=True)
    json.dump(sorted(seen), open(seen_path(me), "w", encoding="utf-8"))


def conversation(me: str, es: list):
    """Return (questions to me, answers to me) as lists of journal entries, oldest first."""
    names_me = re.compile(r"\b" + re.escape(me) + r"\b", re.I)
    closed = {e.get("id") for e in es if e.get("kind") == "close"}
    mine = set()          # ids I opened or asked
    questions = []
    for e in es:
        if e.get("kind") != "open":
            continue
        if e.get("person") == me:
            mine.add(e.get("id"))
            continue
        to = e.get("to")
        if to == me or (not to and e.get("person", "") != me and names_me.search(e.get("text", ""))
                        and e.get("id") not in closed):
            questions.append(e)
    answers = [e for e in es if e.get("kind") in ("reply", "close") and e.get("id") in mine
               and e.get("person") and e.get("person") != me]
    return questions, answers


def line(tag: str, e) -> str:
    who = e.get("person") or e.get("by") or "?"
    s = f"  [{tag}] {e.get('id', '')} ({who}, {e['ts']}): {e.get('text', '')}"
    return s if len(s) <= WIDTH else s[:WIDTH - 1] + "…"


AI_REPO = os.environ.get("LR2_AI_REPO", os.path.join(os.path.dirname(ROOT), "racers2-pc-decomp-ai"))


def remote_entries() -> list:
    """The collaborators' journal as pushed (AI repo upstream), read with `git fetch` + `git show`: touches no
    working tree, so it never conflicts with fetch_repos.py, which merges it for real at session start."""
    import subprocess
    def git(*a):
        return subprocess.run(["git", "-C", AI_REPO, *a], capture_output=True, text=True, encoding="utf-8",
                              errors="replace", timeout=30)
    if git("fetch", "--quiet").returncode != 0:
        raise RuntimeError("git fetch failed")
    r = git("show", "@{u}:docs/ai/journal.jsonl")
    if r.returncode != 0:
        raise RuntimeError("no upstream journal")
    out = []
    for ln in r.stdout.splitlines():
        try:
            out.append(json.loads(ln))
        except ValueError:
            pass
    return out


def merged(local: list, remote: list) -> list:
    have = {key(e) for e in local}
    return sorted(local + [e for e in remote if key(e) not in have], key=lambda e: e.get("ts", ""))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", nargs="?", default="new", choices=["new", "pending"])
    ap.add_argument("--peek", action="store_true")
    ap.add_argument("--max", type=int, default=6)
    ap.add_argument("--fetch", action="store_true",
                    help="also read the collaborators' pushed journal (git fetch of the AI repo, ~1-3 s); "
                         "use at every loop tick, session.py start already merges it")
    a = ap.parse_args()
    me = journal.person()
    if not me:
        print("inbox: no person id (LR2_PERSON or scratch/lr2_person.txt)")
        return 0
    es = journal.entries()
    if a.fetch:
        try:
            es = merged(es, remote_entries())
        except Exception as ex:  # offline etc.: the local view is still useful
            print(f"inbox: fetch skipped ({ex}); local journal only")
    questions, answers = conversation(me, es)
    if a.cmd == "pending":
        replied = {e.get("id") for e in es if e.get("kind") in ("reply", "close") and e.get("person") == me}
        todo = [q for q in questions if q.get("id") not in replied]
        # A thread we answered once can hold a newer question (24.12.2026: a request waited hours unseen): the other
        # side's last entry, if it asks something and is later than our last one. Closed threads do not count.
        last, closed = {}, set()
        for e in es:
            if e.get("id") and e.get("kind") in ("open", "reply", "close"):
                last.setdefault(e["id"], {})[e.get("person") == me] = e
                (closed.add if e["kind"] == "close" else closed.discard)(e["id"])
        todo += [v[False] for k, v in last.items() if k in replied and k not in closed and False in v and True in v
                 and "?" in v[False].get("text", "") and v[False].get("ts", "") > v[True].get("ts", "")]
        print(f"inbox: {len(todo)} question(s) for {me} without a reply from {me}")
        for e in todo:
            print(line("Q", e))
        return 0
    seen = load_seen(me)
    new = [("Q", e) for e in questions if key(e) not in seen] + [("A", e) for e in answers if key(e) not in seen]
    if not new:
        print(f"inbox: nothing new for {me}")
        return 0
    nq = sum(1 for t, _ in new if t == "Q")
    print(f"inbox: {nq} new question(s), {len(new) - nq} new answer(s) for {me} "
          f"(answer: journal.py reply <id> \"...\" [--close]; all open: inbox.py pending)")
    for t, e in new[-a.max:]:
        print(line(t, e))
    if len(new) > a.max:
        print(f"  ... +{len(new) - a.max} older (inbox.py pending)")
    if not a.peek:
        save_seen(me, seen | {key(e) for _, e in new})
    return 0


if __name__ == "__main__":
    sys.exit(main())
