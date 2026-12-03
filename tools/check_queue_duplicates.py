"""Report queue items that describe the SAME job, so two agents do not burn two slots on one task.

Two items are candidates for duplication when they are both live (open|claimed|blocked) and share
an address AND a kind. Address alone is not enough and kind alone is not enough: one address can
legitimately carry a body item, a naming item and a rename item, and one kind obviously carries
many addresses.

This reports, it does not decide. Declining a duplicate is a decision by a named owner and, for a
lock-requiring item, needs the build lock -- so the output is a shortlist to adjudicate.

A same-address/same-kind pair whose members declare an ORDER to each other (the later one names the
earlier in its own `blocked_by`, and the edges reach every member) is one pipeline, not two competing
jobs: it is exempt, and printed as a declared sequence so the exemption is visible, never silent.

--selftest proves it can see a duplicate, that it does not invent one, and that the sequence exemption
is real in BOTH directions (edge present => exempt and reported; edge removed => caught again).
"""
import argparse
import json
import os
import re
import shutil
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
QUEUE = os.path.join(REPO, "docs", "evidence", "_audit", "ops_queue.json")
LIVE = ("open", "claimed", "blocked")


def hexnum(x):
    s = str(x or "").strip()
    if s.lower().startswith("0x"):
        s = s[2:]
    try:
        return int(s, 16)
    except ValueError:
        return None


def items(queue):
    return queue["items"] if isinstance(queue, dict) and "items" in queue else queue


def addr_of(item):
    a = hexnum(item.get("addr"))
    if a is not None:
        return a
    m = re.search(r"0x([0-9a-fA-F]{8})", str(item.get("target", "")) + " " + str(item.get("id", "")))
    return int(m.group(1), 16) if m else None


def blocked_by_ids(item):
    """Normalise `blocked_by`, which has TWO shapes on disk: the canonical list and a legacy bare string."""
    b = item.get("blocked_by")
    if isinstance(b, (list, tuple)):
        return {str(x).strip() for x in b if str(x).strip()}
    if isinstance(b, str) and b.strip():
        return {b.strip()}
    return set()


def _live_groups(its):
    """Live items grouped by (addr, kind) -- the shared candidate predicate for both verdicts."""
    groups = {}
    for i in its:
        if i.get("status") not in LIVE:
            continue
        a = addr_of(i)
        if a is None:
            continue
        groups.setdefault((a, i.get("kind")), []).append(i)
    return groups


def is_declared_sequence(members):
    """True when a same-address/same-kind group is ONE DECLARED PIPELINE rather than competing jobs.

    WHY THIS IS NOT A WEAKENING: the exemption needs evidence already in the queue, not a guess. Every
    member but one must name another member of the SAME group in its own `blocked_by`, and following
    those edges must reach every member. Two items that merely share an address declare nothing and are
    still reported. The point is honesty of the verdict: a legitimate ordered pair used to leave the
    guard at REVIEW forever, and a permanent REVIEW trains everyone to ignore the guard -- which is how a
    real duplicate gets missed. Record the dependency with `ops_queue.py block --blocked-by ID` and the
    pair stops being noise, with the reason printed rather than hidden.
    """
    by = {m["id"]: m for m in members}
    ids = set(by)
    if len(ids) < 2:
        return False
    deps = {i: blocked_by_ids(by[i]) & ids for i in ids}
    roots = [i for i in ids if not deps[i]]
    if len(roots) != 1:
        return False
    children = {i: set() for i in ids}
    for i in ids:
        for d in deps[i]:
            children[d].add(i)
    seen = set(roots)
    stack = list(roots)
    while stack:
        c = stack.pop()
        for k in children[c]:
            if k not in seen:
                seen.add(k)
                stack.append(k)
    return seen == ids


def find_dups(its):
    return {k: sorted(m["id"] for m in members)
            for k, members in _live_groups(its).items()
            if len(members) > 1 and not is_declared_sequence(members)}


def find_sequences(its):
    """Same-address/same-kind groups the queue itself declares to be one ordered pipeline."""
    return {k: sorted(m["id"] for m in members)
            for k, members in _live_groups(its).items()
            if len(members) > 1 and is_declared_sequence(members)}


# Cross-kind same-address pairs. NOT duplicates -- an evidence item and a byte-match item at one
# address is normal pipeline sequencing, and the docstring above is right that kind must match before
# anything is called a duplicate. But they ARE one dispatch target: two live items at 0x004ce7a0 got
# two agents pointed at the same 2,014 B of the same function, and byte-mass sorts counted it twice.
# So they are printed as an advisory, never as a verdict, and only for the kinds an agent can be
# dispatched on -- ledger/spine/housekeeping rows sharing an address with a body item is just bookkeeping.
DISPATCH_KINDS = ("evidence", "byte-match", "implementation")


def find_twins(its):
    """Live items sharing an address across DIFFERENT dispatch kinds: {addr: {kind: [ids]}}."""
    by_addr = {}
    for i in its:
        if i.get("status") not in LIVE:
            continue
        a = addr_of(i)
        if a is None:
            continue
        by_addr.setdefault(a, {}).setdefault(i.get("kind"), []).append(i["id"])
    out = {}
    for a, kinds in by_addr.items():
        present = {k: sorted(v) for k, v in kinds.items() if k in DISPATCH_KINDS}
        if len(present) > 1:
            out[a] = present
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--queue")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    path = a.queue or QUEUE
    its = items(json.load(open(path, encoding="utf-8")))
    dups = find_dups(its)
    live = sum(1 for i in its if i.get("status") in LIVE)
    print("check_queue_duplicates: %d live items, %d duplicate group(s)" % (live, len(dups)))
    for (addr, kind), ids in sorted(dups.items()):
        print("  0x%08x kind=%s -> %s" % (addr, kind, ", ".join(sorted(ids))))
    seqs = find_sequences(its)
    if seqs:
        print("  declared SEQUENCE -- deliberately NOT counted as duplicates, because the queue itself "
              "records the order in blocked_by:")
        for (addr, kind), ids in sorted(seqs.items()):
            print("    0x%08x kind=%s -> %s" % (addr, kind, ", ".join(ids)))
    twins = find_twins(its)
    if twins:
        print("  TWIN (advisory, NOT a duplicate, does NOT fail the gate) -- %d address(es) carry live "
              "items of more than one dispatch kind. One address = one dispatch target: sending a "
              "read-only agent to the evidence twin does not close the compile twin, and byte-mass "
              "sorts must count the address once." % len(twins))
        for addr, kinds in sorted(twins.items()):
            print("    0x%08x  %s" % (addr, "  ".join("%s:%s" % (k, ",".join(v))
                                                      for k, v in sorted(kinds.items()))))
    if dups:
        print("VERDICT: REVIEW -- these pairs may be one job. Adjudicate before declining; a decline is "
              "a decision by a named owner and a lock-requiring item needs the build lock.")
        return 0
    print("VERDICT: PASS%s" % ("" if not seqs else " (no competing duplicates; %d declared sequence(s) above)" % len(seqs)))
    return 0


def selftest():
    import copy
    its = items(json.load(open(QUEUE, encoding="utf-8")))
    base_dups = find_dups(its)
    # negative control: an item whose address no other live item shares must not gain a partner
    solo = copy.deepcopy([i for i in its if i.get("status") == "open"])[:1]
    if not solo:
        print("SELFTEST FAIL: no open item to build a control from")
        return 1
    one = find_dups(solo)
    if one:
        print("SELFTEST FAIL: a single item was reported as a duplicate group: %s" % one)
        return 1
    # positive control: clone one live item under a new id -- it MUST appear in a group
    live = [i for i in its if i.get("status") == "open" and addr_of(i) is not None]
    if not live:
        print("SELFTEST FAIL: no live item carries an address, so the tool cannot be exercised")
        return 1
    src = live[0]
    twin = copy.deepcopy(src)
    twin["id"] = src["id"] + "--synthetic-twin"
    twin["status"] = "open"
    twin["owner"] = None
    f = find_dups(list(its) + [twin])
    # A same-kind clone must not CHANGE the twin report. Asserting "no twin at this address" is wrong:
    # 0x00402eb0 legitimately already carries a byte-match and an evidence item, so a genuine twin is
    # already reported there. The invariant is a DELTA of zero, not absence.
    def shape(g):
        # addresses and, per address, the KINDS reported. Membership under a kind is allowed to grow
        # -- a clone really does join its kind's list -- but which addresses look twinned, and which
        # kinds make them look twinned, must not move when the clone shares a kind that is already there.
        return {a: frozenset(k) for a, k in g.items()}
    before = shape(find_twins(its))
    after = shape(find_twins(list(its) + [twin]))
    if before != after:
        print("SELFTEST FAIL: a SAME-KIND clone changed which addresses/kinds read as twins -- "
              "kind must gate the advisory")
        return 1
    hit = any(src["id"] in v and twin["id"] in v for v in f.values())
    if not hit:
        print("SELFTEST FAIL: a verbatim duplicate was NOT reported -- the checker is blind")
        return 1
    # cross-kind control: the same item under a different dispatch kind MUST read as a twin and
    # still must NOT read as a duplicate -- that distinction is the whole point of this checker.
    xk = copy.deepcopy(src)
    xk["id"] = src["id"] + "--synthetic-crosskind"
    xk["status"] = "open"
    # Pick a kind NOT already live at that address. Flipping to "evidence" blindly made this control
    # collide with a real evidence item already sitting there, and the checker correctly reported a
    # DUPLICATE -- which was the checker being right and the control being wrong. A cross-kind control
    # is only a cross-kind control if the kind is new to the address.
    here = set()
    for i in its:
        if i.get("status") in LIVE and addr_of(i) == addr_of(src):
            here.add(i.get("kind"))
    fresh = [k for k in DISPATCH_KINDS if k not in here]
    if not fresh:
        print("SELFTEST SKIP: every dispatch kind is already live at 0x%08x, so no clean cross-kind "
              "control can be built there" % addr_of(src))
        xk = None
    else:
        xk["kind"] = fresh[0]
    merged = list(its) + ([xk] if xk else [])
    if xk is None:
        xt, fd = {}, {}
    else:
        xt = find_twins(merged)
        fd = find_dups(merged)
    if xk is not None and (addr_of(src) not in xt or xk["id"] not in xt[addr_of(src)].get(xk["kind"], [])):
        print("SELFTEST FAIL: a CROSS-KIND clone at 0x%08x was not reported as a twin -- the "
              "advisory is blind" % addr_of(src))
        return 1
    if xk is not None and any(xk["id"] in v for v in fd.values()):
        print("SELFTEST FAIL: a cross-kind pair was called a DUPLICATE -- kind matching is mandatory")
        return 1
    # and the twin must be invisible once it is declined
    twin["status"] = "declined"
    f2 = find_dups(list(its) + [twin])
    if any(twin["id"] in v for v in f2.values()):
        print("SELFTEST FAIL: a declined item still counts as live work")
        return 1
    # and a declared dependency between the two must exempt the pair -- while the SAME pair, with the
    # edge removed, must be reported again. Without the second half this control only proves the
    # exemption is permissive, which is exactly how a guard gets quietly weakened.
    twin["status"] = "open"
    twin["blocked_by"] = [src["id"]]
    f3 = find_dups(list(its) + [twin])
    still = any(src["id"] in v and twin["id"] in v for v in f3.values())
    if still:
        print("SELFTEST FAIL: a declared blocked_by sequence was still reported as a duplicate")
        return 1
    sq = find_sequences(list(its) + [twin])
    if not any(src["id"] in v and twin["id"] in v for v in sq.values()):
        print("SELFTEST FAIL: a declared sequence was exempted but not reported as a sequence -- "
              "the exemption would then be invisible to a reviewer")
        return 1
    del twin["blocked_by"]
    if not any(src["id"] in v and twin["id"] in v for v in find_dups(list(its) + [twin]).values()):
        print("SELFTEST FAIL: the pair stayed exempt after its dependency edge was removed")
        return 1
    print("SELFTEST PASS: a verbatim duplicate is caught, a lone item is not invented into a group, "
          "a declined item leaves the live universe, and a declared blocked_by sequence is exempt "
          "AND reported while the same pair without the edge is still caught. Twin advisory: a "
          "same-kind clone moves no address/kind in the twin report, and a cross-kind clone is "
          "reported as a TWIN but never as a DUPLICATE. "
          "Real queue has %d duplicate group(s) and %d twin address(es): %s"
          % (len(base_dups), len(find_twins(its)), sorted(base_dups)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
