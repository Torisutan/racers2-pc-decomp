#!/usr/bin/env python3
"""check_queue_addr_field.py -- a LIVE byte-match/implementation item WITHOUT a parseable `addr` is a DEFECT.

FILED BY: hk-backfill-addr-on-46-address-less-byte-match-items (worker addrfill1, 2026-10-19).

WHY THIS EXISTS (measured, not inferred). AGENTS.md says **audit BY ADDRESS, never by name**, and
`docs/ai/ops-rules-now.md` repeats it ("Never create a second `src` file for one OG .obj (audit BY
ADDRESS ...)"). Measured on the live queue 2026-10-19: **46 of 171 open `kind=="byte-match"` items
(27 %) carried no `addr` field at all**. An item with no address cannot be size-bucketed, cannot be
deduped against `tools/check_dup_addr.py`, cannot be joined to a `docs/evidence/_audit/status.json`
row, and cannot be checked for an existing golden -- which is the exact shape of a
duplicate-implementation accident. It also hides byte mass from dispatch ranking: the coordinator's
mass count could not see those 46.

WHAT IT ENFORCES. For every LIVE item (status in open/claimed/blocked) whose `kind` is `byte-match`
or `implementation` -- both are compile work by definition, see DISPATCH GATE rule 3 "`kind` beats
prose" -- the `addr` field must exist, be a string, and contain at least one canonical
`0x[0-9a-f]{8}` token. A value like `see notes` is PRESENT BUT UNPARSEABLE and is just as deficient:
a field that cannot be read is not a field. Multiple space-separated addresses are allowed because
the queue already carries legitimate tranche items (precedent: `impl-cdial-t1-batch-3`).

ID-ROUTED BATCH ROWS ARE NOT ADDRESS-LESS (measured 2026-10-21 by the coordinator). The dispatch card
mandates "multiple members go in the id, EVERY time", because the selector's `norm_addr()` collapses a
multi-address `addr` field to its LAST token -- so writing one address on a batch row is the documented
trap, not the fix. `queue_addressable_mass.py` coverage() unions `norm_addr(it["addr"])` WITH every
`00[0-9a-f]{6}` token in the id, so an item carrying >= 2 member hexes in its id DOES route real work and
is address-bearing by the selector's own predicate. Such an item lands in a third class,
`batch_id_routed`, printed in full every run, and is not regrowth. An item with one or zero member hexes
in the id and no `addr` is still a DEFECT -- the bare-in-id single-address rows the baseline already
names stay flagged, because for those the 0x form genuinely is the missing field.

IT DOES NOT EDIT ANYTHING. `ops_queue.py` is owned by another thread right now, so this is a
SWEEP-TIME guard, not an `add` hook: run it with the other guards and it fails on regrowth. Wiring
`add` itself is the follow-up once `ops_queue.py` is free.

BASELINE, NOT ALLOWLIST-AMNESIA. Backfilling is per-item work, so the items that are still
address-less TODAY are enumerated by id with a reason (`DEFICIT_BASELINE`), exactly like
`check_golden_binding.py` carries `orphan_baseline = 92` and `check_queue_lock_flag.py` prints
`queue_lock_exempt.json` in full every run. A NEW address-less item is a FAILURE even if an old one
was closed -- a bare count comparison would let one close and two arrive and read as green. Rules:
  * a baseline entry with an EMPTY reason is FATAL (a reasonless exemption is an allowlist);
  * a baseline id that is NOT IN THE QUEUE is FATAL (forces pruning, `ALLOWLIST_STALE_ID` analogue);
  * a baseline id that has SINCE ACQUIRED an address is a PRUNE_CANDIDATE advisory, never a failure
    (that is the success direction -- failing on it would punish the fill);
  * the baseline may not exceed `--max-exempt` (default 40).

ADVISORY, never fatal: a populated address that joins NO status.json row (`UNJOINED`). That can be
legitimate (a row that has not been created yet), so the guard prints the list and lets a human
decide -- but it prints it, because an unjoined address is more often a parse error.

NON-VACUITY (`--selftest`, BOTH DIRECTIONS, four arms, each asserted):
  A  synthetic live byte-match item with NO addr, not in the baseline  -> must FAIL (exit 1)
  B  the same item WITH addr 0x00402eb0                                -> must PASS (exit 0)
  C  a baseline id that is absent from the queue                       -> must FAIL
  D  a baseline entry whose reason is empty                            -> must FAIL
B is what makes A meaningful: a guard that fails everything passes nothing.

Exit codes: 0 clean | 1 findings or a fatal config error | 2 cannot read the queue (fail closed)
"""
import argparse
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AUD = os.path.join(ROOT, "docs", "evidence", "_audit")
QPATH = os.environ.get("OPS_QUEUE_PATH") or os.path.join(AUD, "ops_queue.json")
STATUS_PATH = os.environ.get("OPS_STATUS_PATH") or os.path.join(AUD, "status.json")

LIVE = ("open", "claimed", "blocked")
KINDS = ("byte-match", "implementation")
ADDR_RE = re.compile(r"0[xX][0-9a-fA-F]{8}")
# The selector's OWN id predicate (queue_addressable_mass.py): the token `00[0-9a-f]{6}`, which matches a
# bare 004b2790 and the tail of 0x004b2790 alike. Used ONLY to recognise an id-routed batch row; it never
# satisfies the addr check itself, so a single-address item cannot dodge the guard by naming one hex.
ID_MEMBER_RE = re.compile(r"00[0-9a-fA-F]{6}")

# Measured 2026-10-19 by hk-backfill-addr-on-46-address-less-byte-match-items: the 27 items that are
# still address-less AFTER the open byte-match backfill. Every id here was READ, not guessed; the
# reason says why the address was NOT written (never "we got round to it").
DEFICIT_BASELINE = {
    # --- open byte-match the backfill deliberately left blank (no TARGET address is attested) ---
    "floor-retest-tranche": "247-function tranche; NO hex token anywhere in id/target/notes.",
    "bm-tranche-measure-451-rows-whose-definition-is-already-in-the-named-src": "worklist-owner tranche: 451 rows / 83,101 B from queue_addressable_mass class 'src named AND the definition IS in that file'. NO single address is attested for the item; the row list is re-derived from that tool, so an addr field here would be a LIE.",
    "impl-lrmsg-string24": "only tokens are retail .data LRMSG literals (0x00549050/66/68); no function address.",
    "dead-alias-ctor-shape": "subject is dead-alias plan rows 78/79/81; 0x004a3cd0 is cited as byte-neutrality PROOF at row 43.",
    "impl-carbuilder-batchA-16-init-decls": "16 body addresses live in ps2-home-carbuilder-2026-10-18.md; item names 4 precedent DONE rows + 4 excluded float slots.",
    "byte-floor-retest-t1-165rows-43253b": "165-row tier listed in floor-label-triage-floortriage1-2026-10-18.json; 0x00450300 is a precedent, 0x00476d40/0x00476dd0 are exclusions.",
    "hk-rebless-v1-p0-75-retail-attested-first": "75-row machine table (v1-p0-101-retail-value-prep-2026-10-18.json); notes name examples, not the subject.",
    "hk-rebless-v1-p1p2-118-retail-attested": "118-row machine table; the 2 addresses present are the NO-LITERAL rows the item says to SKIP.",
    "impl-reimplemented-32-no-artifact": "addr is the literal string 'see notes' -- present but UNPARSEABLE; needs the 32 addresses written into the field.",
    # --- blocked byte-match: address is spelled BARE in the id (no 0x), out of the open-only backfill scope ---
    "bm-0040a290": "blocked; address is bare-in-id 0040a290; the 2026-10-19 backfill was open-only by its own notes.",
    "bm-00428c50": "blocked; address is bare-in-id 00428c50; open-only backfill scope.",
    "bm-0042a550": "blocked; address is bare-in-id 0042a550; open-only backfill scope.",
    "bm-0042ab00": "blocked; address is bare-in-id 0042ab00; open-only backfill scope.",
    "bm-004612a0": "blocked; address is bare-in-id 004612a0; open-only backfill scope.",
    "bm-004b8040": "blocked; address is bare-in-id 004b8040; open-only backfill scope.",
    "impl-00433c50-initialiseoverlays": "blocked; address is bare-in-id 00433c50; open-only backfill scope.",
    "impl-0045d690-getobjectboundcamerapos": "blocked; address is bare-in-id 0045d690; open-only backfill scope.",
    "impl-00494670-maintainplayerdata": "blocked; address is bare-in-id 00494670; open-only backfill scope.",
    # --- implementation items: never in the 46, listed so regrowth is still visible ---
    "impl-004ea690-renderterrain": "blocked implementation item; address bare-in-id 004ea690; not in this backfill's scope.",
    "sp-mobile-physics-spine-promotion": "spine promotion, not one row; no single address to name.",
    "sp-wheel-reapply-own-region": "spine region re-apply, not one row; no single address to name.",
    # --- aggregate/DRIVER items measured REGROWTH on 2026-10-19: many rows, no single subject address ---
    "bm-brickbuilder-scoped-audit-27-rows": "27-row scoped audit of src/brick; the 11 addresses in target+notes are named examples, the subject is the whole file attribution.",
    "driver-unqueued-midband-23-tus-100kb": "DRIVER over 2,794 IDENTIFIED rows across 23 TUs; the 5 addresses in notes are first-queue examples, not the subject.",
    "impl-004dd460-cps2renderer-processandrendergeometry": "address bare-in-id 004dd460; needs the 0x form written into `addr`.",
    "impl-004e0560-cps2renderer-setrenderpipeline": "address bare-in-id 004e0560; needs the 0x form written into `addr`.",
    "impl-004e0db0-cps2renderer-renderpolygon": "address bare-in-id 004e0db0; needs the 0x form written into `addr`.",
    "impl-004eb9d0-cps2renderer-getterraingeometry": "address bare-in-id 004eb9d0; needs the 0x form written into `addr`.",
    "impl-camera-updateshot-trio-859b": "trio item; the three addresses are in the notes, not in `addr`.",
    "impl-crenderer-3-named-slot-rows-617b": "3 vtable-slot rows; addresses are in the notes/packet, not in `addr`.",
    "impl-authorize-src-collision-sctriangle-cpp": "compiland-authorization item for the 23-row ScTriangle.cpp band; the subject is the one-file rule, not one row. 0x0050cba0 appears in notes only as the ready packet that should CARRY the authorization, so writing it into addr would name an example as the subject.",
    "sp-obj-split-adjudicate-0x00448750-0x0043bcb0": "addresses are in the ID but not in the `addr` field; needs the 0x pair copied into `addr`.",
}


def load_queue(path):
    with open(path, encoding="utf-8") as f:
        doc = json.load(f)
    items = doc["items"] if isinstance(doc, dict) and "items" in doc else doc
    if not isinstance(items, list):
        raise ValueError("queue is not a list and has no list under 'items'")
    return items


def norm_key(addr):
    """Same normalisation reconcile_ps2_names.norm_key() uses: 910 of the ledger keys are bare."""
    s = str(addr).strip()
    s = s[2:] if s[:2].lower() == "0x" else s
    try:
        return "0x%08x" % int(s, 16)
    except ValueError:
        return None


def ledger_keys(path):
    try:
        with open(path, encoding="utf-8") as f:
            rows = json.load(f).get("functions", {})
    except (OSError, ValueError):
        return None
    return set(k for k in (norm_key(x) for x in rows) if k)


def check(items, baseline, max_exempt=40, ledger=None):
    """Pure core so --selftest can drive it with synthetic queues. Returns a report dict."""
    fatal, regrowth, prune, advisories = [], [], [], []
    batch_routed = []
    ids = set(it.get("id") for it in items)
    for bid, reason in sorted(baseline.items()):
        if not str(reason).strip():
            fatal.append("BASELINE_NO_REASON: %r has an empty reason -- an exemption you cannot read is an allowlist" % bid)
        if bid not in ids:
            fatal.append("BASELINE_STALE_ID: %r is not in the queue -- prune it (a baseline that outlives its item absorbs the next defect)" % bid)
    if len(baseline) > max_exempt:
        fatal.append("BASELINE_TOO_LARGE: %d entries > --max-exempt %d" % (len(baseline), max_exempt))
    deficient = []
    for it in items:
        if it.get("status") not in LIVE or it.get("kind") not in KINDS:
            continue
        a = it.get("addr")
        toks = ADDR_RE.findall(a) if isinstance(a, str) else []
        if not toks:
            idhex = sorted({t.lower() for t in ID_MEMBER_RE.findall(str(it.get("id") or ""))})
            if len(idhex) >= 2:
                batch_routed.append((it.get("id"), it.get("kind"), it.get("status"), " ".join(idhex)))
                continue
            deficient.append((it.get("id"), it.get("kind"), it.get("status"),
                              "<missing>" if a is None else repr(a)))
            if it.get("id") not in baseline and it.get("id") in ids:
                regrowth.append((it.get("id"), it.get("kind"), it.get("status")))
        else:
            if it.get("id") in baseline:
                prune.append((it.get("id"), a))
            if ledger is not None:
                miss = [t for t in toks if norm_key(t) not in ledger]
                if miss:
                    advisories.append((it.get("id"), " ".join(miss)))
    return {"fatal": fatal, "regrowth": regrowth, "deficient": deficient,
            "batch_id_routed": batch_routed,
            "prune_candidates": prune, "unjoined": advisories,
            "live_checked": sum(1 for it in items
                                if it.get("status") in LIVE and it.get("kind") in KINDS)}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--max-exempt", type=int, default=40)
    ap.add_argument("--no-ledger", action="store_true", help="skip the UNJOINED advisory (no status.json read)")
    ap.add_argument("--selftest", action="store_true", help="both-directions non-vacuity control")
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()

    try:
        items = load_queue(QPATH)
    except (OSError, ValueError) as exc:
        print("QUEUE ADDR FIELD: CANNOT READ %s (%s) -- FAIL CLOSED" % (QPATH, exc))
        return 2
    ledger = None if a.no_ledger else ledger_keys(STATUS_PATH)
    r = check(items, DEFICIT_BASELINE, a.max_exempt, ledger)
    if a.json:
        print(json.dumps(r, indent=1))
    else:
        print("GUARD SWEEP member: python tools/check_queue_addr_field.py  (run it with check_dup_addr.py,"
              " check_ledger_form.py, check_row_dup_guard.py, check_write_guards.py, check_golden_binding.py)")
        print("live byte-match/implementation items checked: %d" % r["live_checked"])
        print("address-less: %d (baseline %d)" % (len(r["deficient"]), len(DEFICIT_BASELINE)))
        for i, k, s, addr in r["deficient"]:
            tag = "REGROWTH" if (i, k, s) in [x for x in r["regrowth"]] else ("baseline" if i in DEFICIT_BASELINE else "UNBASELINED")
            print("   %-8s %-9s %-9s addr=%s  %s" % (tag, k, s, addr, i))
        if r["batch_id_routed"]:
            print("BATCH_ID_ROUTED (no addr, >=2 member hexes in the id, so the selector routes them;"
                  " printed in full every run): %d" % len(r["batch_id_routed"]))
            for i, k, s, hexes in r["batch_id_routed"]:
                print("   %-9s %-9s %s  <- %s" % (k, s, i, hexes))
        print("--- baseline, printed in full every run (a reasonless or stale entry is FATAL) ---")
        for bid, reason in sorted(DEFICIT_BASELINE.items()):
            print("   %s: %s" % (bid, reason))
        if r["prune_candidates"]:
            print("PRUNE_CANDIDATE (baseline id now HAS an address -- delete the entry): %d" % len(r["prune_candidates"]))
            for i, addr in r["prune_candidates"]:
                print("   %s addr=%s" % (i, addr))
        if ledger is None:
            print("UNJOINED advisory: SKIPPED (no status.json read)")
        else:
            print("UNJOINED advisory (addr present but no status.json row): %d" % len(r["unjoined"]))
            for i, miss in r["unjoined"]:
                print("   %s -> %s" % (i, miss))
        for f in r["fatal"]:
            print("FATAL " + f)
        if r["regrowth"]:
            print("GUARD SWEEP: FAIL -- %d live byte-match/implementation item(s) added WITHOUT a parseable addr" % len(r["regrowth"]))
            return 1
        if r["fatal"]:
            print("GUARD SWEEP: FAIL -- guard configuration error (see FATAL lines)")
            return 1
        print("GUARD SWEEP: OK -- no address-less byte-match/implementation item outside the printed baseline")
        return 0


def _item(i, kind="byte-match", status="open", addr=None):
    it = {"id": i, "kind": kind, "status": status, "target": "t", "notes": "n", "owner": None}
    if addr is not None:
        it["addr"] = addr
    return it


def selftest():
    """Both directions, against DECLARED expectations written as literals.

    Every arm compares the guard's measured outcome to a hard-coded expectation, so an arm can
    actually go red. An earlier draft compared the measurement to itself (`expected` and `got`
    both derived from the same call), which is vacuous by construction -- it can never fail, and a
    control that cannot fail is the thing this project bans. Arms A..F drive the pure core;
    arms G/H run the CLI end-to-end so the EXIT CODES are covered, not just the verdict.
    """
    import subprocess
    import tempfile

    arms = []  # (name, declared-expectation, measured)
    rA = check([_item("synthetic-addressless-byte-match")], {})
    arms.append(("A synthetic live byte-match item with NO addr, not in baseline -> must FAIL",
                 True, bool(rA["regrowth"])))
    rB = check([_item("synthetic-addressed-byte-match", addr="0x00402eb0")], {})
    arms.append(("B the SAME item WITH addr 0x00402eb0 -> must PASS",
                 False, bool(rB["regrowth"] or rB["deficient"] or rB["fatal"])))
    rC = check([_item("other")], dict(DEFICIT_BASELINE, **{"ghost-item-that-does-not-exist": "seed"}))
    arms.append(("C baseline id absent from the queue -> must be FATAL",
                 True, any("BASELINE_STALE_ID" in f for f in rC["fatal"])))
    rD = check([_item("x")], {"x": "   "})
    arms.append(("D baseline entry with an empty reason -> must be FATAL",
                 True, any("BASELINE_NO_REASON" in f for f in rD["fatal"])))
    rE1 = check([_item("impl-synth", kind="implementation")], {})
    rE2 = check([_item("hk-synth", kind="housekeeping")], {})
    arms.append(("E implementation without addr fires; housekeeping without addr does not",
                 True, bool(rE1["regrowth"]) and not rE2["regrowth"]))
    rF = check([_item("junk-addr", addr="see notes")], {})
    arms.append(("F addr='see notes' is present-but-unparseable -> must FAIL like a missing field",
                 True, bool(rF["regrowth"])))
    # A baseline entry must SUPPRESS regrowth (otherwise the baseline is decoration). The queue is
    # built FROM the baseline so no stale-id fatal fires and the arm measures exactly one thing.
    rG = check([_item(i) for i in DEFICIT_BASELINE], DEFICIT_BASELINE)
    # Restated 2026-10-21 when the ID-ROUTED class was added: a baselined item now lands in EITHER
    # deficient or batch_id_routed depending on its id shape, so the arm counts BOTH classes -- but it
    # still demands that NONE of them is regrowth, which is the property that makes the baseline
    # load-bearing rather than decorative. Drop the baseline and this arm goes red.
    arms.append(("G every baselined address-less item is a finding (deficient or id-routed), NOT regrowth",
                 True, len(rG["deficient"]) + len(rG["batch_id_routed"]) == len(DEFICIT_BASELINE)
                 and not rG["regrowth"] and not rG["fatal"]))
    # THE ID-ROUTED CLASS, BOTH DIRECTIONS. A batch row that follows the card (member hexes in the id,
    # no addr) must NOT read as regrowth -- but it must still be REPORTED, or the exemption becomes an
    # allowlist. And a single-address row that merely names one hex in its id must STILL FAIL, which is
    # what keeps the new class from swallowing the defect the guard exists to catch.
    rH1 = check([_item("impl-tier1-004b2790-004b27e0-synthetic-batch")], {})
    arms.append(("H1 batch row with TWO member hexes in the id and no addr -> not regrowth, but reported",
                 True, (not rH1["regrowth"]) and len(rH1["batch_id_routed"]) == 1
                 and rH1["batch_id_routed"][0][0] == "impl-tier1-004b2790-004b27e0-synthetic-batch"))
    rH2 = check([_item("bm-004b2790-synthetic-single")], {})
    arms.append(("H2 the SAME shape with only ONE member hex in the id -> still FAILS (exemption bounded)",
                 True, bool(rH2["regrowth"]) and not rH2["batch_id_routed"]))

    # THE FILE, not its directory: `python <dir>` exits 1 on "can't find __main__", which would make
    # the expect-1 arm look like a PASS while the expect-0 arm failed. That is exactly how this arm
    # first mis-scored, and it is why the CLI arms assert an exit code rather than a printed word.
    here = os.path.abspath(__file__)
    tmp = tempfile.mkdtemp(prefix="addrfield_selftest_")
    for tag, item, expect in (
            ("H CLI: address-less fixture -> exit 1", _item("synthetic-addressless-byte-match"), 1),
            ("I CLI: addressed fixture      -> exit 0", _item("synthetic-addressed-byte-match", addr="0x00402eb0"), 0)):
        # The baseline ids are present (addressed, so they only raise the non-fatal PRUNE advisory);
        # without them every entry would trip BASELINE_STALE_ID and arm I could never reach exit 0.
        fixture = [_item(i, addr="0x00402eb0") for i in sorted(DEFICIT_BASELINE)] + [item]
        path = os.path.join(tmp, "queue_%s.json" % tag[0])
        with open(path, "w", encoding="utf-8") as f:
            json.dump({"updated": "x", "source": "selftest", "items": fixture}, f)
        env = dict(os.environ, OPS_QUEUE_PATH=path, OPS_STATUS_PATH=os.path.join(tmp, "no-such-status.json"))
        p = subprocess.run([sys.executable, here, "--no-ledger"], capture_output=True, text=True, env=env)
        arms.append((tag, expect, p.returncode))

    bad = 0
    for name, expect, got in arms:
        ok = (expect == got)
        print("CONTROL %s: %s   [expected %r, measured %r]" % ("PASS" if ok else "FAIL", name, expect, got))
        bad += 0 if ok else 1
    print("SELFTEST: %s (%d/%d arms behaved as declared)" % ("OK" if not bad else "FAILED", len(arms) - bad, len(arms)))
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
