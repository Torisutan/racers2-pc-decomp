"""gate_state.py - what the last full gate on THIS machine checked, by content (no clocks).

audit_parallel.py records the SHA-1 of every src/ and include/ file it gated, plus the verdict, in
scratch/gate_state.json (local, never published). Publishing asks check(): every file must be byte-identical to the
gated copy or to the public mirror clone. A gate run on another machine, or a wrong clock, can no longer make ungated
edits look gated (2026-12-15: a PASS stamped in a time zone 7 h ahead published a half-finished tree).
Line endings are ignored (the mirror stores LF).

  python tools/gate_state.py        # print whether the tree may be published
"""
import hashlib, json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATE = os.path.join(ROOT, "scratch", "gate_state.json")
TOPS = ("src", "include")


def digest(path):
    with open(path, "rb") as fh:
        return hashlib.sha1(fh.read().replace(b"\r\n", b"\n")).hexdigest()


def snapshot(root=ROOT):
    """{relative path: content hash} of every source file under src/ and include/ (goldens are local, so left out)."""
    out = {}
    for top in TOPS:
        for d, dn, fs in os.walk(os.path.join(root, top)):
            dn[:] = [x for x in dn if x not in ("goldens", "__pycache__")]
            for f in fs:
                p = os.path.join(d, f)
                out[os.path.relpath(p, root).replace("\\", "/")] = digest(p)
    return out


def record(before, passed):
    """Store a gate verdict. `before` = snapshot() taken when the gate started: a file edited while it ran is dropped."""
    now = snapshot()
    files = {r: h for r, h in before.items() if now.get(r) == h}
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    tmp = STATE + ".tmp"
    with open(tmp, "w", encoding="utf-8") as fh:
        json.dump({"passed": bool(passed), "files": files}, fh)
    os.replace(tmp, STATE)


def check(mirror):
    """(ok, why): the last local gate passed and covers every src/include file that is not already public."""
    try:
        with open(STATE, encoding="utf-8") as fh:
            st = json.load(fh)
    except (OSError, ValueError):
        return False, "no full gate recorded on this machine - run tools/audit_parallel.py"
    if not st.get("passed"):
        return False, "the last full gate on this machine is not PASS"
    gated, now = st["files"], snapshot()
    for rel, h in sorted(now.items()):
        mp = os.path.join(mirror, rel)
        if gated.get(rel) != h and not (os.path.exists(mp) and digest(mp) == h):
            return False, f"{rel} changed after the last gate - run the gate first"
    for rel in sorted(set(gated) - set(now)):
        if os.path.exists(os.path.join(mirror, rel)):       # still public, so this deletion would be published ungated
            return False, f"{rel} was deleted after the last gate - run the gate first"
    return True, ""


if __name__ == "__main__":
    import publish_mirror
    ok, why = check(publish_mirror.MIRROR)
    print("gate covers the tree" if ok else f"NOT publishable: {why}")
    sys.exit(0 if ok else 1)
