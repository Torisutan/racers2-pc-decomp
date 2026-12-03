#!/usr/bin/env python3
"""Generate the LOCK-FREE WORK LIST: open queue items that may run beside a lock holder.

WHY THIS EXISTS: under the two-agent cap there is exactly ONE slot beside the compile holder, and
choosing what fills it by "whoever was mentioned last in a report" is how a fleet idles on a list
that is days old. This joins the live queue to the ledger and to what is actually on disk, so the
choice is a lookup.

READ-ONLY BY CONSTRUCTION: it opens the queue and the ledger, writes neither, never imports a
compiler, and refuses an --out path outside docs/evidence/_audit.

A candidate is open, requires_build_lock false, kind evidence|behavior, and its target/tu names no
concrete src/ or include/ file. An item that NAMES a source file is the HOLD case: its TARGET, not
its stamp, decides whether a compile in flight can be corrupted by it, so those are listed apart and
never mixed into the table.

THE COLUMN THAT MATTERS IS `own`. index_evidence.find_packets tags a hit "name ..." when the
FILENAME names the address; every other hit is a body MENTION. 0x004270a0 carried 13 mentions with
no packet written for it, so a single count labelled "packets" reported a row that still needs an
evidence run as already evidenced, and the free slot got aimed at the wrong thing. Rows are
sorted own-first for that reason. `docs/evidence/_index.md` indexes `_audit/` ONLY, which is why
this walks the tree itself instead of reading the index.

Controls, asserted by --selftest and re-asserted on every real run:
  POSITIVE 0x004882e0 and 0x004f54a0 each have a packet whose filename names them.
  NEEDS_WORK 0x004dc9b0 is mentioned a lot but must have own=0; if it ever gains a packet the own
    column has stopped separating the two cases and NEEDS_WORK has to be re-picked. This control has
    a death record: 0x004270a0 served as it until 2026-10-20, when an evidence run for exactly that
    address COMPLETED and its packet landed -- the assertion fired, the tool refused to emit a list
    built on a spent control, and the constant moved. That is the control doing its job; a control
    that never fails is not testing anything. Re-pick from the fresh table: own=0, pkt>=5, and NOT an
    address some agent is currently writing a packet for, or it rots on the spot.
  NEGATIVE the first entry of NEGATIVES with zero hits. All are outside the image so no packet
    can legitimately be about one, and one must come back zero. Chosen from a list because a
    control literal rots as soon as it is quoted in prose: 0x00deadbe sits in 46 packets.
  COUNT    the open count is a recount of the file just read, not a remembered number.
"""
import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import index_evidence as IE

QUEUE = os.path.join(REPO, "docs", "evidence", "_audit", "ops_queue.json")
LEDGER = os.path.join(REPO, "docs", "evidence", "_audit", "status.json")
SRC_RE = re.compile(r"(src/|include/|\.cpp|\.hpp|\.h\b)", re.I)
KINDS = ("evidence", "behavior")
POSITIVE = ("0x004882e0", "0x004f54a0")
# Rotated 2026-10-20: the previous control, 0x004270a0, was spent by SUCCESS -- a packet for that
# exact address was banked, own went 0 -> 1, and the assertion correctly refused to build a list on a
# control that no longer separates the cases. Re-picked from the table the tool itself produced:
# 8 mentions, own=0, and no agent assigned to it.
NEEDS_WORK = "0x004dc9b0"
# A control literal stops being a control the moment it is quoted in prose -- 0x00deadbe is
# prose in 46 packets, and 0x7a1b0000 was contaminated the same way within an hour, by briefs
# telling agents to use it as the negative. So the negative ROTATES: the first candidate with
# zero hits is used and named in the output. Every candidate is outside the image VA range, so
# no packet can legitimately be about it.
NEGATIVES = ("0x0badf00d", "0x7a1b0000", "0xdeadbeef", "0x7fff0001", "0x1badb002")


def load(path):
    with open(path, "r", encoding="utf-8") as fh:
        return json.load(fh)


def size_of(rows, addr):
    r = rows.get(addr)
    if not r:
        return None
    raw = r.get("pc_size") or r.get("og_size")
    try:
        return int(raw, 16) if isinstance(raw, str) else int(raw or 0)
    except (TypeError, ValueError):
        return None


def own_count(hits):
    return sum(1 for h in hits if "name" in h[2])


def build():
    items = load(QUEUE)["items"]
    rows = load(LEDGER)["functions"]
    open_all = [i for i in items if i.get("status") == "open"]
    table, hold = [], []
    for it in open_all:
        if it.get("requires_build_lock") or it.get("kind") not in KINDS:
            continue
        where = "%s %s" % (it.get("target") or "", it.get("tu") or "")
        addr = it.get("addr")
        hits = IE.find_packets(REPO, addr) if addr else []
        rec = {
            "id": it["id"],
            "kind": it.get("kind"),
            "addr": addr,
            "size": size_of(rows, addr) if addr else None,
            "state": (rows.get(addr) or {}).get("state") if addr else None,
            "packets": len(hits),
            "own": own_count(hits),
            "target": (it.get("target") or "").strip(),
        }
        (hold if SRC_RE.search(where) else table).append(rec)
    table.sort(key=lambda r: (r["own"] > 0, -(r["size"] or 0), r["id"]))
    hold.sort(key=lambda r: r["id"])
    return {"open_all": len(open_all), "table": table, "hold": hold}


HEADER = [
    "# LOCK-FREE WORK LIST -- open items runnable while another agent holds the build lock",
    "",
    "Generated by `tools/worklist_lockfree.py` (read-only: it opens the queue and the ledger and writes",
    "neither). Population measured from the file it just read.",
    "",
    "A candidate is open, `requires_build_lock` false, kind evidence|behavior, and names no concrete",
    "`src/`/`include/` file. `own` = packets whose FILENAME names the address; `pkt` = every packet",
    "that mentions it. **A row with own=0 has no packet written for it no matter how big pkt is, and",
    "that is the row the free slot should take.** `_index.md` indexes `_audit/` ONLY, so a compiland-",
    "folder packet is invisible there and this tool walks the tree itself.",
    "",
    "| body | own | pkt | kind | item | row state | what it is |",
    "|---|---|---|---|---|---|---|",
]


def render(d):
    o = list(HEADER)
    o[5] = o[5] + " %d open items, %d lock-free candidates, %d on HOLD." % (
        d["open_all"], len(d["table"]), len(d["hold"]))
    for r in d["table"]:
        t = r["target"]
        if len(t) > 72:
            t = t[:72] + "..."
        o.append("| %s | %d | %d | %s | `%s` | %s | %s |" % (
            "0x%x" % r["size"] if r["size"] else "-", r["own"], r["packets"], r["kind"],
            r["id"], r["state"] or "-", t or "-"))
    o += ["", "## HOLD -- lock-free by flag, but must NOT run while a compile is in flight", "",
          "These name a concrete source file. The mid-run freeze is decided by an item's TARGET, not its",
          "stamp; dispatching one beside a builder is how a corpus gets corrupted. Release only when no",
          "builder is running.", ""]
    o += ["- `%s` (%s)" % (r["id"], r["kind"]) for r in d["hold"]] or ["- (none)"]
    o.append("")
    return "\n".join(o)


def controls():
    bad = []
    for a in POSITIVE:
        n = own_count(IE.find_packets(REPO, a))
        if n < 1:
            bad.append("positive %s has %d filename-named packets, expected >= 1" % (a, n))
    hits = IE.find_packets(REPO, NEEDS_WORK)
    if own_count(hits):
        bad.append("%s unexpectedly HAS a dedicated packet -- own can no longer separate the cases, "
                   "re-pick NEEDS_WORK" % NEEDS_WORK)
    neg_addr, neg = None, None
    for cand in NEGATIVES:
        cnt = len(IE.find_packets(REPO, cand))
        if cnt == 0:
            neg_addr, neg = cand, 0
            break
    if neg_addr is None:
        bad.append("every negative candidate is quoted somewhere -- add a fresh one to NEGATIVES")
    return bad, len(hits), neg, neg_addr


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", help="write the markdown here; must be under docs/evidence/_audit")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--top", type=int, default=40, help="cap the table (0 = no cap)")
    a = ap.parse_args()
    bad, nw_mentions, neg, neg_addr = controls()
    d = build()
    if a.selftest:
        recount = sum(1 for i in load(QUEUE)["items"] if i.get("status") == "open")
        if recount != d["open_all"]:
            bad.append("open count %d != recount %d" % (d["open_all"], recount))
        md = render(d)
        if "\r" in md or "\t" in md:
            bad.append("rendered markdown carries CR or TAB")
        if not d["table"]:
            bad.append("table is empty -- the queue is exhausted or the join is broken")
        if any(r["own"] > 0 for r in d["table"][:1] + d["table"][1:2]):
            bad.append("sort is wrong: an own>0 row is at the head")
        print("SELFTEST: %s" % ("PASS" if not bad else "FAIL"))
        for b in bad:
            print("  " + b)
        print("  positives %s each have a named packet" % (POSITIVE,))
        print("  NEEDS_WORK %s: %d mentions, own=0" % (NEEDS_WORK, nw_mentions))
        print("  negative %s -> %d hits (rotating; earlier candidates are already quoted)" % (neg_addr, neg))
        print("  open=%d candidates=%d hold=%d" % (d["open_all"], len(d["table"]), len(d["hold"])))
        return 1 if bad else 0
    for b in bad:
        print("CONTROL FAILURE: " + b)
        return 2
    rows = d["table"] if a.top <= 0 else d["table"][:a.top]
    d2 = dict(d)
    d2["table"] = rows
    md = render(d2)
    if a.out:
        rel = os.path.relpath(os.path.abspath(a.out), os.path.join(REPO, "docs", "evidence", "_audit"))
        if rel.startswith(".."):
            print("REFUSED: --out must be under docs/evidence/_audit, got %s" % a.out)
            return 2
        with open(a.out, "wb") as fh:
            fh.write((md + "\n").encode("ascii"))
        got = open(a.out, "rb").read()
        print("wrote %s (%d B, CR %d, TAB %d)" % (a.out, len(got), got.count(b"\r"), got.count(b"\t")))
    else:
        sys.stdout.write(md + "\n")
    print("open=%d candidates=%d hold=%d shown=%d" % (d["open_all"], len(d["table"]), len(d["hold"]), len(rows)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
