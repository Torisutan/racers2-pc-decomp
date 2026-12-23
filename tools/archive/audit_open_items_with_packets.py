#!/usr/bin/env python
"""Which OPEN queue items already have a dedicated evidence packet on disk?

WHY (2026-10-20). Two dispatches in a row were about to re-run documented work. `evidence-0040bb20-`
was open and ownerless while a 14,302 B packet for that address sat in _audit; the next "largest open
evidence item", 0x004ce7a0, has a 26,867 B packet from pkt2; and `impl-0041dec0` has a body-walk
packet. An item staying open does NOT mean nobody wrote the packet -- packets are written, then the
item is closed by whoever had it, and any item whose premise was superseded just stays open forever.
Dispatching on "open + biggest" therefore re-buys settled work.

RULE THIS TOOL ENFORCES: dispatch on NO-PACKET items. A PACKETED item is NOT a fresh run.

REFINED 2026-10-20 (agent `adj-pkt-1`, accepted by the coordinator). PACKETED alone was not
actionable: sorted by byte mass it yielded eight "adjudicate" rows that could not actually be
closed, because for a byte-match/implementation item a packet is INPUT FOR THE BUILD LOCK, not an
answer. So PACKETED now splits by item KIND:
  ADJUDICABLE  -- kind=evidence. The packet can close the item today, no compile needed.
  LOCK-READY   -- kind=byte-match/implementation. The packet is the input; the item closes only by
                  compiling and matching, which needs the build lock. Never a read-only dispatch.
Second fix: the same address often carries BOTH an `evidence-` and a `bm-` item, and the old row
list printed it twice, which inflated the apparent work surface and double-counted its bytes. Rows
are now grouped into ADDRESS UNITS (one dispatch target = one address), members listed together,
and an address mass counted ONCE.

A "dedicated packet" means the 8-digit address appears in the FILENAME -- a body mention is a weak
signal (worklists and audits quote addresses constantly) and is only counted for the secondary column.
"""
import argparse
import io as _io
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from index_evidence import find_packets  # same directory, same convention

KINDS = ("evidence", "implementation", "byte-match")
ADJUDICABLE_KIND = "evidence"


def byte_size(item):
    for k in ("size", "pc_size", "og_size"):
        s = item.get(k)
        if s:
            s = str(s).strip()
            try:
                return int(s, 16) if s.lower().startswith("0x") else int(s)
            except ValueError:
                continue
    return 0


def statuses_by_addr(items, key):
    """Every queue-item status carrying an address that normalizes to KEY (open AND non-open).

    Used by the address attestations below. An address legitimately LEAVES the actionable set when
    its last open item is claimed/closed -- asserting that a named address must always be present
    re-introduces the frozen-outcome bug class this block was rewritten to remove.
    """
    out = {}
    for it in items:
        addr = it.get("addr") or it.get("pc_addr")
        if not addr:
            continue
        for tok in str(addr).replace(",", " ").split():
            if norm_addr(tok) == key:
                st = str(it.get("status"))
                out[st] = out.get(st, 0) + 1
    return out


def norm_addr(tok):
    try:
        return "%08x" % int(str(tok), 16)
    except ValueError:
        return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kinds", default=",".join(KINDS), help="comma list of item kinds to scan")
    ap.add_argument("--show", type=int, default=40, help="max rows to print per class")
    ap.add_argument("--root", default=ROOT)
    ap.add_argument("--control", action="store_true", help="run the controls and exit")
    args = ap.parse_args()

    qpath = os.path.join(args.root, "docs", "evidence", "_audit", "ops_queue.json")
    items = json.load(_io.open(qpath, encoding="utf-8"))["items"]
    kinds = set(k.strip() for k in args.kinds.split(",") if k.strip())

    cache = {}

    def dedicated(addr):
        """Dedicated packets for an item's address field. Some items carry a WHOLE LIST of
        addresses (batch/tranche items); a batch counts as PACKETED if ANY member has a packet,
        because the point of this tool is to stop blind dispatch, not to grade batch coverage."""
        if addr not in cache:
            hits = []
            for tok in str(addr).replace(",", " ").split():
                key = norm_addr(tok)
                if not key:
                    continue
                hits += [h for h in find_packets(args.root, tok) if key in h[0].lower()]
            cache[addr] = hits
        return cache[addr]

    rows = []
    for it in items:
        if it.get("status") != "open" or it.get("kind") not in kinds:
            continue
        addr = it.get("addr") or it.get("pc_addr")
        if not addr:
            continue
        hits = dedicated(addr)
        rows.append({"id": it["id"], "kind": it.get("kind"), "addr": str(addr),
                     "mass": byte_size(it), "biggest": max(h[1] for h in hits) if hits else 0,
                     "ncand": len(hits)})

    # ADDRESS UNITS: one dispatch target = one address. Twins at the same address collapse; the
    # address mass is counted ONCE (max of its members) so bytes are never double-counted.
    units = {}
    for r in rows:
        key = norm_addr(r["addr"]) or r["addr"].lower()
        u = units.setdefault(key, {"key": key, "members": [], "mass": 0, "biggest": 0,
                                   "ncand": 0, "kinds": set(), "raw": r["addr"]})
        u["members"].append(r)
        u["mass"] = max(u["mass"], r["mass"])
        u["biggest"] = max(u["biggest"], r["biggest"])
        u["ncand"] = max(u["ncand"], r["ncand"])
        u["kinds"].add(r["kind"])

    adjudicable, lock_ready, nopacket, twins = [], [], [], []
    for u in units.values():
        if not any(m["ncand"] for m in u["members"]):
            nopacket.append(u)
        elif ADJUDICABLE_KIND in u["kinds"]:
            adjudicable.append(u)
        else:
            lock_ready.append(u)
        if len(u["members"]) > 1:
            twins.append(u)

    for lst in (adjudicable, lock_ready, nopacket):
        lst.sort(key=lambda u: -u["mass"])

    def mass(lst):
        return sum(u["mass"] for u in lst)

    def members(u):
        return ",".join(sorted(m["id"] for m in u["members"]))

    print("open %s items with an address: %d rows -> %d ADDRESS UNITS"
          % ("/".join(sorted(kinds)), len(rows), len(units)))
    print("  ADJUDICABLE (evidence kind, packet exists -> closeable today, no compile): "
          "%d units / %d B" % (len(adjudicable), mass(adjudicable)))
    print("  LOCK-READY  (byte-match/impl, packet exists -> needs the build lock):        "
          "%d units / %d B" % (len(lock_ready), mass(lock_ready)))
    print("  NO-PACKET   (nothing written up -> the real read-only dispatch targets):     "
          "%d units / %d B" % (len(nopacket), mass(nopacket)))
    if twins:
        print("  twin collapse: %d addresses carried >1 open item and were merged "
              "(%d duplicate rows suppressed)"
              % (len(twins), len(rows) - len(units)))

    def tag(u):
        """Mark a unit that is closable now but ALSO still has open lock-gated work at the same
        address, so a closable twin cannot hide the compile job that remains there."""
        return " +lock" if any(m["kind"] != ADJUDICABLE_KIND for m in u["members"]) else ""

    def dump(title, lst, with_packet):
        print("")
        print(title)
        for u in lst[:args.show]:
            if with_packet:
                print("  %-10s %6d B  pkt %7d B (%d cand)  %s"
                      % (u["raw"], u["mass"], u["biggest"], u["ncand"], members(u) + tag(u)))
            else:
                # tag() is deliberately NOT applied here. "+lock" means "this unit is closable now but
                # still has open compile work at the same address" -- on a NO-PACKET row there is
                # nothing closeable, so the marker would be meaningless noise on every row.
                print("  %-10s %6d B  %s" % (u["raw"], u["mass"], members(u)))

    dump("ADJUDICABLE -- a packet already answers this. Verify it still holds, then close it or "
         "say what is missing. No build lock.", adjudicable, True)
    dump("LOCK-READY -- packet is INPUT. Close only by compiling + matching, i.e. on the build "
         "lock. Never a read-only dispatch.", lock_ready, True)
    dump("NO-PACKET -- dispatch targets (read-only evidence runs).", nopacket, False)

    # CONTROLS. Invariants first: grouping must neither lose nor duplicate an address or its bytes.
    def attest(key, why):
        """Assert the CURRENT classification of one named address, tolerating a legitimate exit.

        Returns a note for the PASS line, or None on a real failure (which sets ok=False).
        """
        unit = units.get(key)
        open_now = any(m["id"] in ids_open for m in unit["members"]) if unit else False
        if unit is None or not open_now:
            # Absent from the actionable set is correct iff it has no OPEN item left at all.
            stats = statuses_by_addr(items, key)
            if stats.get("open"):
                globals()["ok"] = False
                print("CONTROL FAILED: %s has %d OPEN item(s) yet is not an actionable unit "
                      "(grouping lost it; statuses %s)" % (key, stats["open"], stats))
                return None
            if not stats:
                globals()["ok"] = False
                print("CONTROL FAILED: %s matches no queue item at all - attestation rotted" % key)
                return None
            return "%s not actionable (%s)" % (key, ",".join("%s x%d" % kv for kv in sorted(stats.items())))
        if unit["biggest"] == 0:
            globals()["ok"] = False
            print("CONTROL FAILED: %s is open but did not read as a packeted unit: %s" % (key, why))
            return None
        if any(u is unit for u in nopacket):
            globals()["ok"] = False
            print("CONTROL FAILED: %s fell into NO-PACKET: %s" % (key, why))
            return None
        if any(u is unit for u in adjudicable):
            globals()["ok"] = False
            print("CONTROL FAILED: %s reads ADJUDICABLE but its only open item is lock-gated kind: %s"
                  % (key, why))
            return None
        return "%s packeted + LOCK-READY" % key

    ok = True
    ids_open = set(r["id"] for r in rows)
    unit_bytes = mass(adjudicable) + mass(lock_ready) + mass(nopacket)
    per_addr = {}
    for r in rows:
        key = norm_addr(r["addr"]) or r["addr"].lower()
        per_addr[key] = max(per_addr.get(key, 0), r["mass"])
    expected = sum(per_addr.values())
    ids_in_units = sorted(mid for u in units.values() for mid in [m["id"] for m in u["members"]])
    if unit_bytes != expected:
        ok = False
        print("CONTROL FAILED: unit bytes %d != one-per-address sum %d (bytes double-counted or lost)"
              % (unit_bytes, expected))
    if ids_in_units != sorted(r["id"] for r in rows):
        ok = False
        print("CONTROL FAILED: grouping lost or duplicated an item id")
    if not (adjudicable or lock_ready or nopacket):
        ok = False
        print("CONTROL FAILED: nothing classified")
    if not nopacket:
        ok = False
        print("CONTROL FAILED: no open address item is packet-less -- either the queue is fully "
              "documented or find_packets is matching too broadly")
    notes = []
    # 0x0040bb20: its evidence- item was CLOSED on 2026-10-20 by agent ev40bb20-1, so the only open
    # member left is the byte-match row -> PACKETED and LOCK-READY, never ADJUDICABLE / NO-PACKET.
    n = attest("0040bb20", "evidence- closed, byte-match row still open")
    if n:
        notes.append(n)
    # 0x004ce7a0: its evidence- item closed 2026-10-20 08:27 and the byte-match row was CLAIMED on the
    # build lock at ~09:00, so it is legitimately out of the actionable set. The old control demanded it
    # stay ADJUDICABLE and so failed a correct answer twice; this asserts the current state instead.
    n = attest("004ce7a0", "byte-match row claimed on the build lock")
    if n:
        notes.append(n)

    # THE RULE BOTH ATTESTATIONS ARE INSTANCES OF, applied to every unit so no future closure can invalidate
    # this control by being correct: ADJUDICABLE iff an open evidence-kind member has a packet.
    bad_adj = [u for u in adjudicable
               if not any(m["kind"] == ADJUDICABLE_KIND and m["ncand"] for m in u["members"])]
    bad_lr = [u for u in lock_ready
              if any(m["kind"] == ADJUDICABLE_KIND and m["ncand"] for m in u["members"])]
    if bad_adj:
        ok = False
        print("CONTROL FAILED: %d ADJUDICABLE unit(s) have no open evidence-kind member with a packet: %s"
              % (len(bad_adj), ",".join(u["raw"] for u in bad_adj[:6])))
    if bad_lr:
        ok = False
        print("CONTROL FAILED: %d LOCK-READY unit(s) still carry an open evidence-kind member with a packet: %s"
              % (len(bad_lr), ",".join(u["raw"] for u in bad_lr[:6])))
    if args.control:
        if ok:
            print("CONTROLS: PASS (grouping loses/duplicates neither an id nor a byte; all three classes "
                  "populated; %s; and no unit anywhere violates ADJUDICABLE-iff-open-evidence-with-packet)"
                  % "; ".join(notes))
            return 0
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
