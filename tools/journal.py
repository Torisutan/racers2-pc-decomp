"""journal.py - the project's machine-written work log + open-items list (replaces hand-written handoffs).

Store: docs/ai/journal.jsonl (append-only, one JSON object per line):
  {"ts": "2026-12-02 14:03", "kind": "log|open|close|gate|promote|ratchet", "id": "...", "text": "...", "by": "..."}
`open` entries carry an id; a later `close` with the same id resolves them. Tools call `add()` directly;
`tools/state_doc.py` renders the tail + still-open items into docs/ai/STATE.md.

  python tools/journal.py log  "text"                 free-form note
  python tools/journal.py open <id> "text"            open item (id: short slug, e.g. vptr-cMenuItem)
  python tools/journal.py close <id> ["text"]         resolve it
  python tools/journal.py ask <id> "question" [--to P] open item addressed to a person (default: the owner)
  python tools/journal.py reply <id> "answer" [--close] answer any open item (yours or a collaborator's)
  python tools/journal.py list [--open] [-n 20]
Every write regenerates STATE.md (cheap, DB read-only). Conversations are read with tools/inbox.py
(session.py start prints its unseen entries).
"""
import argparse, datetime, json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATH = os.path.join(ROOT, "docs", "ai", "journal.jsonl")
PERSON_FILE = os.path.join(ROOT, "scratch", "lr2_person.txt")
OWNER = "Torisutan"   # project owner: `ask` without --to goes here


def person() -> str:
    """The person writing (LR2_PERSON, else scratch/lr2_person.txt); '' when unknown. No network."""
    p = os.environ.get("LR2_PERSON", "").strip()
    if not p and os.path.exists(PERSON_FILE):
        p = open(PERSON_FILE, encoding="utf-8").read().strip()
    return p


def add(kind: str, text: str, id: str = "", by: str = "", regen: bool = True, **extra) -> None:
    rec = {"ts": datetime.datetime.now().strftime("%Y-%m-%d %H:%M"), "kind": kind, "text": text.strip()}
    if id:
        rec["id"] = id
    by = by or os.environ.get("LR2_AGENT", "")
    if by:
        rec["by"] = by
    who = person()
    if who:
        rec["person"] = who
    rec.update({k: v for k, v in extra.items() if v})
    with open(PATH, "a", encoding="utf-8") as f:
        f.write(json.dumps(rec, ensure_ascii=False) + "\n")
    if regen:
        try:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import state_doc
            state_doc.write()
        except Exception as e:  # never let doc generation break a tool run
            print(f"journal: STATE.md not regenerated ({e})", file=sys.stderr)


def entries() -> list:
    if not os.path.exists(PATH):
        return []
    out = []
    for ln in open(PATH, encoding="utf-8"):
        ln = ln.strip()
        if ln:
            try:
                out.append(json.loads(ln))
            except ValueError:
                pass
    return out


def open_items(es=None) -> list:
    es = entries() if es is None else es
    items = {}
    for e in es:
        if e.get("kind") == "open":
            items[e["id"]] = e
        elif e.get("kind") == "close":
            items.pop(e.get("id"), None)
    return list(items.values())


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["log", "open", "close", "ask", "reply", "list"])
    ap.add_argument("args", nargs="*")
    ap.add_argument("--open", action="store_true", help="list: open items only")
    ap.add_argument("--to", default=OWNER, help="ask: the person the question is for")
    ap.add_argument("--close", action="store_true", help="reply: also resolve the item")
    ap.add_argument("-n", type=int, default=20)
    a = ap.parse_args()
    if a.cmd == "ask":
        if len(a.args) < 2:
            ap.error("ask needs <id> <question>")
        if any(e["id"] == a.args[0] for e in open_items()):
            ap.error(f"open item {a.args[0]} already exists")
        add("open", " ".join(a.args[1:]), id=a.args[0], to=a.to)
        return 0
    if a.cmd == "reply":
        if len(a.args) < 2:
            ap.error("reply needs <id> <answer>")
        if not any(e.get("id") == a.args[0] for e in entries() if e.get("kind") == "open"):
            ap.error(f"no item {a.args[0]} to reply to")
        add("reply", " ".join(a.args[1:]), id=a.args[0], regen=not a.close)
        if a.close and any(e["id"] == a.args[0] for e in open_items()):
            add("close", "answered (see reply)", id=a.args[0])
        return 0
    if a.cmd == "log":
        if not a.args:
            ap.error("log needs text")
        add("log", " ".join(a.args))
    elif a.cmd == "open":
        if len(a.args) < 2:
            ap.error("open needs <id> <text>")
        if any(e["id"] == a.args[0] for e in open_items()):
            ap.error(f"open item {a.args[0]} already exists")
        add("open", " ".join(a.args[1:]), id=a.args[0])
    elif a.cmd == "close":
        if not a.args:
            ap.error("close needs <id>")
        if not any(e["id"] == a.args[0] for e in open_items()):
            ap.error(f"no open item {a.args[0]}")
        add("close", " ".join(a.args[1:]) or "resolved", id=a.args[0])
    else:
        es = open_items() if a.open else entries()[-a.n:]
        for e in es:
            print(f"{e['ts']} {e['kind']:7} {e.get('id', ''):24} {e['text']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
