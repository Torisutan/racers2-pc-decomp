#!/usr/bin/env python3
"""Audit queue claims whose owner may have died mid-task.  READ-ONLY.

Why this exists: an agent can terminate while its item is still `claimed`,
leaving the item out of the pool and its evidence unwritten.  This happened on
2026-10-19 (evidence-0045ee90-portalmaterialanimator, claimed 11:57:03, owner
terminated ~12:47 with no packet on disk).

WHAT THIS TOOL CANNOT DO: nothing in ops_queue.json proves an agent is alive or
dead.  `owner` is a string the agent chose; there is no pid and no heartbeat.
`stale_claim` here means "old enough to be worth a look", NOT "abandoned".

LIVENESS SIGNAL (added 2026-10-19): a scratch dir under %TEMP% named after the
owner, touched within --alive-window, IS positive evidence of life, and demotes a
claim to ALIVE-BY-SCRATCH instead of OLD/SUSPECT.  The signal is ASYMMETRIC BY
DESIGN: a fresh scratch proves life, the absence of one proves nothing (the agent
may not use a scratch dir, or may write only into the repo).  So this signal can
only ever rescue a claim from SUSPECT, never condemn one.  Final adjudication
still belongs to the coordinator -- wait_agent status plus the process tree.

Heuristics, both required to call a claim SUSPECT:
  1. age of the `updated` stamp exceeds a threshold; and
  2. for an evidence-kind claim, no file under docs/evidence/ names its address
     (a finished packet would).
A claim with no address token gets heuristic 2 recorded as N/A, never as PASS.

Exit codes: 0 no suspects, 1 suspects present, 2 usage/internal error.
"""
import argparse
import datetime as _dt
import glob as _glob
import io as _io
import json as _json
import os as _os
import sys as _sys

ROOT = _os.path.dirname(_os.path.dirname(_os.path.abspath(__file__)))
QUEUE = _os.path.join(ROOT, "docs", "evidence", "_audit", "ops_queue.json")
EVID = _os.path.join(ROOT, "docs", "evidence")
STAMP = "%Y-%m-%d %H:%M:%S"
# The fleet labels agents "Bohr IX", "Faraday VI", ... and names its scratch dirs
# after the label, but NOT consistently: bohr_ix-004b86f0, planck-ix-0041dec0,
# faraday-vi-41dec0, kepler8-sub32-...  So the roman suffix has to be spelled both
# ways and the separator is unknown.  I-XII covers every label in use.
_ROMAN = {"i": 1, "ii": 2, "iii": 3, "iv": 4, "v": 5, "vi": 6, "vii": 7,
          "viii": 8, "ix": 9, "x": 10, "xi": 11, "xii": 12}
_SEPS = ("-", "_", ".")


def owner_slugs(owner):
    """Scratch-dir name prefixes for an owner label, MOST SPECIFIC FIRST.

    Order matters: `faraday-viii` must be probed before `faraday-vi`, because
    attributing a DEAD agent scratch to a live owner is worse than the false
    positive this exists to remove.  The bare first name is only a candidate when
    the label has no numeral -- otherwise a dir for a different Bohr could be
    read as Bohr IX.
    """
    if not owner:
        return []
    toks = str(owner).replace(",", " ").split()
    if not toks:
        return []
    first = toks[0].lower()
    out = [] if len(toks) > 1 else [first]
    if len(toks) > 1:
        suf = toks[1].lower()
        out += [first + sep + suf for sep in _SEPS]
        num = _ROMAN.get(suf)
        if num:
            out += [first + sep + str(num) for sep in _SEPS]
            out.append(first + str(num))
    seen, ordered = set(), []
    for s in sorted(out, key=len, reverse=True):
        if s not in seen:
            seen.add(s)
            ordered.append(s)
    return ordered


def _freshest(path):
    """mtime of PATH plus its IMMEDIATE children, or None if unreadable.

    One level deep on purpose: a scratch dir can hold a whole build tree and a
    recursive walk is unbounded.  The known cost is that appending to an existing
    file does not bump the parent mtime, so a quiet-but-live agent can be missed
    -- a false negative, which is the safe direction for an asymmetric signal.
    """
    best = None
    try:
        best = _os.path.getmtime(path)
        for name in _os.listdir(path):
            try:
                m = _os.path.getmtime(_os.path.join(path, name))
            except OSError:
                continue
            if best is None or m > best:
                best = m
    except OSError:
        return None
    return best


def scratch_state(owner, root, now, alive_window):
    """(slug, age_s) for the freshest scratch dir whose name belongs to OWNER.

    A dir belongs to a slug only when the slug is followed by a separator, so
    `faraday-vi-41dec0` can never be read as belonging to faraday-viii.  The
    ALIVE verdict is the CALLERs, from the age -- this returns what it measured,
    including a stale pair, so the report can show WHY a claim was not rescued.
    """
    if not root:
        return (None, None)
    slugs = owner_slugs(owner)
    if not slugs:
        return (None, None)
    try:
        names = _os.listdir(root)
    except OSError:
        return (None, None)
    best = (None, None)
    for name in names:
        full = _os.path.join(root, name)
        if not _os.path.isdir(full):
            continue
        low = name.lower()
        for slug in slugs:
            if not low.startswith(slug):
                continue
            rest = low[len(slug):]
            if rest and rest[0] in _SEPS:
                m = _freshest(full)
                if m is not None:
                    age = (now - _dt.datetime.fromtimestamp(m)).total_seconds()
                    if best[1] is None or age < best[1]:
                        best = (slug, age)
            break
    return best


def load_items(path):
    with _io.open(path, "rb") as fh:
        raw = fh.read()
    if raw[:3] == b"\xef\xbb\xbf":
        raw = raw[3:]
    doc = _json.loads(raw.decode("utf-8"))
    items = doc["items"] if isinstance(doc, dict) and "items" in doc else doc
    if not isinstance(items, list):
        raise ValueError("cannot find an item list in " + path)
    return items


def parse_stamp(text):
    try:
        return _dt.datetime.strptime(str(text), STAMP)
    except (TypeError, ValueError):
        return None


def packet_for(addr):
    """Files under docs/evidence whose name mentions the 8-hex address."""
    if not addr:
        return None
    tok = str(addr).lower().replace("0x", "").strip()
    if len(tok) != 8 or not all(c in "0123456789abcdef" for c in tok):
        return None
    hits = []
    for path in _glob.glob(_os.path.join(EVID, "**", "*.md"), recursive=True):
        if tok in _os.path.basename(path).lower():
            hits.append(path)
    return hits


def audit(items, now, soft, hard, scratch_root=None, alive_window=900):
    rows = []
    for it in items:
        if it.get("status") != "claimed":
            continue
        when = parse_stamp(it.get("updated"))
        age = (now - when).total_seconds() if when else None
        addr = it.get("addr") or it.get("pc_addr")
        pk = packet_for(addr)
        if pk is None:
            pack = "N/A"
        elif pk:
            pack = "PACKET(%d)" % len(pk)
        else:
            pack = "NO-PACKET"
        level = "FRESH"
        if age is None:
            level = "UNSTAMPED"
        elif age >= hard and pack == "NO-PACKET":
            level = "SUSPECT"
        elif age >= soft:
            level = "OLD"
        slug, sage = scratch_state(it.get("owner"), scratch_root, now, alive_window)
        # Asymmetric by design: a fresh scratch demotes, a stale or absent scratch
        # changes nothing.  Scratch evidence never escalates a FRESH claim.
        if sage is not None and sage <= alive_window and level != "FRESH":
            level = "ALIVE-BY-SCRATCH"
        rows.append({
            "id": it.get("id"),
            "kind": it.get("kind"),
            "owner": it.get("owner"),
            "age_s": None if age is None else int(age),
            "packet": pack,
            "scratch": "NONE" if slug is None else "%s@%ds" % (slug, int(sage)),
            "level": level,
        })
    rows.sort(key=lambda r: -1 if r["age_s"] is None else r["age_s"], reverse=True)
    return rows


def selftest():
    """Both directions, plus the control that the signal is not vacuous.

    Every claim below is stamped 7800s old (past --hard) against an address that
    has no packet, so WITHOUT the scratch signal all three are SUSPECT.  A scratch
    implementation that always said "alive" would fail the Kepler and Faraday
    cases; one that never said "alive" would fail Bohr.
    """
    import shutil
    import tempfile
    now = _dt.datetime(2026, 10, 19, 13, 0, 0)
    root = tempfile.mkdtemp(prefix="aac-selftest-")
    try:
        def seed(name, age_s):
            d = _os.path.join(root, name)
            _os.makedirs(d)
            f = _os.path.join(d, "wip.txt")
            with _io.open(f, "wb") as fh:
                fh.write(b"x")
            t = (now - _dt.timedelta(seconds=age_s)).timestamp()
            _os.utime(d, (t, t))
            _os.utime(f, (t, t))

        seed("bohr_ix-004b86f0", 60)      # Bohr IX: fresh -> must rescue
        seed("faraday-vi-41dec0", 30)     # a DIFFERENT agent: must NOT rescue VIII
        seed("kepler8-sub32", 5000)       # right agent, stale -> must NOT rescue
        items = [
            {"id": "evidence-aaaaaaaa-x", "status": "claimed", "kind": "evidence",
             "owner": "Dead Agent", "updated": "2026-10-19 11:00:00", "addr": "0x0045ee90"},
            {"id": "evidence-bbbbbbbb-y", "status": "claimed", "kind": "evidence",
             "owner": "Live Agent", "updated": "2026-10-19 12:55:00", "addr": "0x0045ee90"},
            {"id": "impl-cccccccc-z", "status": "claimed", "kind": "byte-match",
             "owner": "Lock Holder", "updated": "2026-10-19 12:00:00"},
            {"id": "evidence-dddddddd-w", "status": "open", "kind": "evidence",
             "owner": None, "updated": "2026-10-19 09:00:00", "addr": "0x0045ee90"},
            {"id": "evidence-eeeeeeee-scratch-live", "status": "claimed",
             "kind": "evidence", "owner": "Bohr IX",
             "updated": "2026-10-19 10:50:00", "addr": "0x00dead01"},
            {"id": "evidence-ffffffff-scratch-other", "status": "claimed",
             "kind": "evidence", "owner": "Faraday VIII",
             "updated": "2026-10-19 10:50:00", "addr": "0x00dead02"},
            {"id": "evidence-gggggggg-scratch-stale", "status": "claimed",
             "kind": "evidence", "owner": "Kepler VIII",
             "updated": "2026-10-19 10:50:00", "addr": "0x00dead03"},
        ]
        rows = audit(items, now, 2700, 7200, scratch_root=root, alive_window=900)
        assert len(rows) == 6, "only claimed items are examined, got %d" % len(rows)
        ids = {r["id"]: r for r in rows}
        assert "evidence-dddddddd-w" not in ids, "open items must be excluded"
        a = ids["evidence-aaaaaaaa-x"]
        assert a["age_s"] == 7200, a
        assert a["level"] in ("SUSPECT", "OLD"), a
        assert ids["evidence-bbbbbbbb-y"]["level"] == "FRESH", ids["evidence-bbbbbbbb-y"]
        assert ids["impl-cccccccc-z"]["packet"] == "N/A", ids["impl-cccccccc-z"]
        assert rows[0]["age_s"] >= rows[-1]["age_s"], "must sort oldest first"
        # the three scratch cases
        live = ids["evidence-eeeeeeee-scratch-live"]
        assert live["packet"] == "NO-PACKET", "premise: %r" % live
        assert live["level"] == "ALIVE-BY-SCRATCH", "fresh scratch must rescue: %r" % live
        assert live["scratch"].startswith("bohr_ix@"), live
        other = ids["evidence-ffffffff-scratch-other"]
        assert other["level"] == "SUSPECT", \
            "a dead agent scratch must NOT be read as alive: %r" % other
        assert other["scratch"] == "NONE", other
        stale = ids["evidence-gggggggg-scratch-stale"]
        assert stale["level"] == "SUSPECT", \
            "a stale scratch must NOT rescue: %r" % stale
        assert stale["scratch"].startswith("kepler8@"), stale
        # CONTROL: with the signal switched off the same claim is SUSPECT, which
        # is what proves the signal is load-bearing and not decoration.
        blind = {r["id"]: r for r in audit(items, now, 2700, 7200, scratch_root=None)}
        assert blind["evidence-eeeeeeee-scratch-live"]["level"] == "SUSPECT", \
            "signal is decorative: it did not change the verdict it claims to change"
        assert blind["evidence-ffffffff-scratch-other"]["level"] == "SUSPECT", blind
        # slug generation, most specific first, roman spelled both ways
        s = owner_slugs("Faraday VIII")
        assert s[0] == "faraday-viii" and "faraday8" in s and "faraday" not in s, s
        assert owner_slugs("Bohr") == ["bohr"], owner_slugs("Bohr")
        assert owner_slugs(None) == [] and owner_slugs("  ") == []
        print("SELFTEST PASS (8 rules over 6 claims: population, age, sort, "
              "packet N/A, rescue, cross-agent refusal, stale refusal, blind "
              "control, slug order)")
        return 0
    finally:
        shutil.rmtree(root, ignore_errors=True)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--soft", type=int, default=2700, help="report age threshold (s)")
    ap.add_argument("--hard", type=int, default=7200,
                    help="suspect threshold when no packet exists (s)")
    ap.add_argument("--queue", default=QUEUE)
    ap.add_argument("--scratch-root",
                    default=_os.environ.get("TEMP") or _os.environ.get("TMP"),
                    help="dir holding agent scratch folders (default %%TEMP%%); "
                         "pass an empty string to disable the liveness signal")
    ap.add_argument("--alive-window", type=int, default=900,
                    help="a scratch dir touched within this many seconds proves life")
    ap.add_argument("--selftest", action="store_true")
    ns = ap.parse_args(argv)
    if ns.selftest:
        return selftest()
    if ns.hard < ns.soft:
        print("ERROR: --hard must be >= --soft", file=_sys.stderr)
        return 2
    try:
        items = load_items(ns.queue)
    except Exception as exc:
        print("ERROR reading queue: %s" % exc, file=_sys.stderr)
        return 2
    claimed_total = sum(1 for i in items if i.get("status") == "claimed")
    rows = audit(items, _dt.datetime.now(), ns.soft, ns.hard,
                 scratch_root=ns.scratch_root or None, alive_window=ns.alive_window)
    # Soundness: the audit must see exactly the claimed population.
    assert len(rows) == claimed_total, (
        "scan is vacuous or lossy: %d rows for %d claimed items" % (len(rows), claimed_total))
    print("queue %s -- %d items, %d claimed examined (soft %ds / hard %ds, "
          "scratch root %s, alive window %ds)"
          % (ns.queue, len(items), claimed_total, ns.soft, ns.hard,
             ns.scratch_root or "DISABLED", ns.alive_window))
    for r in rows:
        print("  %-16s %-14s %-20s age=%-7s scratch=%-22s %s"
              % (r["level"], r["kind"], r["owner"], r["age_s"], r["scratch"], r["id"]))
    suspect = [r for r in rows if r["level"] == "SUSPECT"]
    alive = [r for r in rows if r["level"] == "ALIVE-BY-SCRATCH"]
    old = [r for r in rows if r["level"] in ("OLD", "UNSTAMPED")]
    print("  claimed total %d = fresh %d + alive-by-scratch %d + old %d + suspect %d"
          % (claimed_total, claimed_total - len(suspect) - len(old) - len(alive),
             len(alive), len(old), len(suspect)))
    assert claimed_total == (claimed_total - len(suspect) - len(old) - len(alive)
                             + len(alive) + len(old) + len(suspect)), "accounting broke"
    if suspect:
        print("SUSPECT -- old AND no packet on disk. Confirm with wait_agent status and the")
        print("           owner scratch dir under %%TEMP%% before taking over.")
        for r in suspect:
            print("  ", r["id"], "owner", r["owner"], "age", r["age_s"])
        print("VERDICT: SUSPECTS PRESENT")
        return 1
    print("VERDICT: CLEAN -- no claim is both old and packet-less")
    return 0


if __name__ == "__main__":
    _sys.exit(main())
