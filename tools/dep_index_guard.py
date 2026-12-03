#!/usr/bin/env python3
"""
dep_index_guard.py -- RETIREMENT GUARD for the packet-derived prioritizer (2026-10-19).

RETIRED BY: hk-retire-or-rebuild-dead-prioritizer-index
PACKET:     docs/evidence/_audit/prioritizer-retire-2026-10-19.md

Why this file exists instead of a rebuild: tools/dep_index.py cannot express the fields
it needs from the current packet corpus, and tools/prioritize.py scores progress with a
state vocabulary the ledger does not use. Both are proven in the packet above with
per-packet quotes. A guard that REFUSES is safer than a parser that guesses, because a
wrong tier here causes a policy breach (Tier 2 must never be batched).

This guard is a MEASURED predicate, not a hardcoded refusal: it takes the index entries,
the packet universe and the ledger, and returns a verdict with one named arm per check.
`--selftest` proves BOTH directions (refuses on a 1-entry index, passes on a fixture with
several real ledger-joined entries) plus one mutation per arm, so no arm is dead code and
the pass is not an accident.
"""

import json
import os
import re
import sys

# ---- thresholds (each one is justified in the retirement packet) -------------------
MIN_ENTRIES = 25              # an index this small is not a work order
MIN_PACKET_COVERAGE = 0.50    # entries must cover >= half the packet candidates
MIN_VALUE_RATE = 0.90         # fn/addr/status must be bare VALUES, not markdown prose
MIN_JOIN_RATE = 0.90          # entries must normalise AND join status.json by ADDRESS
MIN_LEDGER_STATE_RATE = 0.90  # statuses must come from the LEDGER's vocabulary
MIN_DEP_SIGNAL_RATE = 0.50    # a "dependency" index needs a non-empty callee graph

ADDR_VALUE_RE = re.compile(r"^0x[0-9a-fA-F]{8}$")
ADDR_SCRAPE_RE = re.compile(r"0x([0-9a-fA-F]{5,8})")

# Clauses of is_bare_value, each motivated by a quoted packet in the retirement packet:
#   "**" / "`"  -> markup survived into the field (cFile::OpenFile, ExtendTrail)
#   ". " / ".": -> a whole sentence landed in one field (GetBrickBounds addr)
#   "--"        -> a citation/annotation tail landed in the name (ServerStartingRace)
#   length cap  -> catch-all for the rest
MAX_VALUE_LEN = 96


def is_bare_value(s, max_len=MAX_VALUE_LEN):
    if not isinstance(s, str) or not s.strip():
        return False
    if "**" in s or "`" in s:
        return False
    if ". " in s or s.endswith("."):
        return False
    if "--" in s:
        return False
    if len(s) > max_len:
        return False
    return True


def addr_is_value(s):
    return isinstance(s, str) and bool(ADDR_VALUE_RE.match(s.strip()))


def scrape_addr(s):
    """Best-effort address from a field, for the JOIN arm only (not the VALUE arm)."""
    if not isinstance(s, str):
        return None
    m = ADDR_SCRAPE_RE.search(s)
    return "0x%08x" % int(m.group(1), 16) if m else None


def coverage_verdict(entries, packet_universe, ledger_addrs, ledger_states):
    """Return {'ok': bool, 'arms': [...], 'measured': {...}} -- every arm reports its own
    fraction so a refusal always says WHICH property it measured."""
    n = len(entries)
    universe = max(int(packet_universe), 1)

    bad_value = [e for e in entries
                 if not (addr_is_value(e.get("addr", ""))
                         and is_bare_value(e.get("fn", ""))
                         and is_bare_value(e.get("status", "")))]
    joined = 0
    for e in entries:
        a = scrape_addr(e.get("addr", "")) or scrape_addr(os.path.basename(e.get("path", "")))
        if a and a in ledger_addrs:
            joined += 1
    in_vocab = [e for e in entries if str(e.get("status", "")).strip().upper() in ledger_states]
    with_deps = [e for e in entries if e.get("callees")]

    measured = {
        "entries": n,
        "packet_universe": int(packet_universe),
        "ledger_rows": len(ledger_addrs),
        "value_ok": n - len(bad_value),
        "joined": joined,
        "in_ledger_vocab": len(in_vocab),
        "with_callees": len(with_deps),
    }

    def arm(name, num, den, threshold, detail):
        rate = (num / den) if den else 0.0
        return {"arm": name, "num": num, "den": den, "rate": round(rate, 4),
                "threshold": threshold, "pass": rate >= threshold, "detail": detail}

    arms = [
        arm("R1_MIN_ENTRIES", n, MIN_ENTRIES, 1.0,
            "index holds %d entries; a work order needs >= %d" % (n, MIN_ENTRIES)),
        arm("R2_PACKET_COVERAGE", n, universe, MIN_PACKET_COVERAGE,
            "index covers %d of %d packet candidates" % (n, universe)),
        arm("R3_BARE_VALUES", measured["value_ok"], n, MIN_VALUE_RATE,
            "%d/%d entries carry VALUES (not markdown/sentences) in fn/addr/status"
            % (measured["value_ok"], n)),
        arm("R4_ADDRESS_JOIN", joined, n, MIN_JOIN_RATE,
            "%d/%d entries join status.json by ADDRESS (an entry that will not join is a "
            "PARSE failure, not a missing ledger row)" % (joined, n)),
        arm("R5_LEDGER_VOCABULARY", len(in_vocab), n, MIN_LEDGER_STATE_RATE,
            "%d/%d entry statuses exist in the ledger state vocabulary" % (len(in_vocab), n)),
        arm("R6_DEPENDENCY_SIGNAL", len(with_deps), n, MIN_DEP_SIGNAL_RATE,
            "%d/%d entries carry a callee list -- the dependency graph this tool is named "
            "after" % (len(with_deps), n)),
    ]
    return {"ok": all(a["pass"] for a in arms), "arms": arms, "measured": measured}


def refuse_text(verdict, tool, replacement):
    lines = ["%s: REFUSED -- the packet-derived dependency index is RETIRED (2026-10-19)." % tool]
    for a in verdict["arms"]:
        lines.append("   %s %-22s %s  (%s)" % ("PASS" if a["pass"] else "FAIL", a["arm"],
                     "%d/%d = %.1f%% (need >= %.0f%%)" % (a["num"], a["den"], 100 * a["rate"],
                                                          100 * a["threshold"]), a["detail"]))
    lines.append("   measured: %s" % json.dumps(verdict["measured"], sort_keys=True))
    lines.append("   Refusing to recommend work from an index that does not describe the corpus.")
    lines.append("   Use instead: %s" % replacement)
    lines.append("   Evidence: docs/evidence/_audit/prioritizer-retire-2026-10-19.md")
    return "\n".join(lines)


# ---- shared helpers so callers measure the same universe ---------------------------
def count_packet_candidates(root):
    """The packet census, using dep_index.build_index()'s OWN walk so the denominator is
    the universe the parser was offered. Returns a dict -- the three numbers are different
    populations and must never be collapsed into one label:
      candidates  = .md a packet parser may read (outside _audit/_index, not _-prefixed)
      underscore  = _-prefixed .md the parser skips by rule (outside _audit)
      audit       = .md under _audit/ or an _index dir (not packets at all)
      total       = every .md under docs/evidence
    """
    ev = os.path.join(root, "docs", "evidence")
    cand = underscore = audit = total = 0
    for dp, _, fns in os.walk(ev):
        in_audit = ("_audit" in dp) or ("_index" == os.path.basename(dp))
        for f in fns:
            if not f.endswith(".md"):
                continue
            total += 1
            if in_audit:
                audit += 1
            elif f.startswith("_"):
                underscore += 1
            else:
                cand += 1
    return {"candidates": cand, "underscore": underscore, "audit": audit, "total": total}


def load_ledger(root):
    """Read-only status.json read. Returns (addr set, state set) -- the vocabulary is READ
    from the ledger, never hardcoded, so the R5 arm cannot validate a tool against itself."""
    path = os.path.join(root, "docs", "evidence", "_audit", "status.json")
    with open(path, "r", encoding="utf-8") as f:
        st = json.load(f)
    rows = st.get("functions", {})
    addrs = {k.lower() for k in rows}
    states = {str(v.get("state", "")).strip().upper() for v in rows.values()}
    return addrs, states

# ---- NON-VACUITY SELF-TEST: both directions, plus one mutation per arm -------------
def _fixture_entries(addrs, states):
    """A GOOD index: several entries, bare VALUES, REAL ledger addresses, real ledger
    statuses, a real callee graph. This is the direction that must PASS."""
    vocab = sorted(s for s in states if s)
    out = []
    for i, a in enumerate(addrs[:30]):
        out.append({"fn": "FixtureWidget%d::ComputeValue(int,char*)" % i,
                    "addr": a,
                    "status": vocab[i % len(vocab)],
                    "tier": 1 if i % 2 else 2,
                    "callees": ["ExtHelper%d" % i],
                    "path": "docs\\evidence\\fixture\\fixture-%s-ComputeValue.md" % a[2:]})
    return out


def selftest(root):
    import copy
    ledger_addrs, ledger_states = load_ledger(root)
    addrs = sorted(a for a in ledger_addrs if re.match(r"^0x[0-9a-f]{8}$", a))
    if len(addrs) < 40:
        print("SELFTEST ABORT: fixture needs >= 40 real ledger addresses, got %d" % len(addrs))
        return 2
    good = _fixture_entries(addrs, ledger_states)
    uni = len(good)

    real_idx_path = os.path.join(root, "docs", "evidence", "_audit", "dep_index.json")
    dead = []
    if os.path.exists(real_idx_path):
        with open(real_idx_path, "r", encoding="utf-8") as f:
            dead = json.load(f)

    results = []

    def check(label, entries, universe, expect_ok, want_arm=None, only_arm=False):
        v = coverage_verdict(entries, universe, ledger_addrs, ledger_states)
        failing = {a["arm"] for a in v["arms"] if not a["pass"]}
        if expect_ok:
            ok = v["ok"]
            detail = "expected PASS, got %s" % ("PASS" if v["ok"] else "FAIL " + str(sorted(failing)))
        elif want_arm and only_arm:
            ok = (not v["ok"]) and failing == {want_arm}
            detail = "expected ONLY %s to fail, got %s" % (want_arm, sorted(failing) or "PASS")
        elif want_arm:
            ok = (not v["ok"]) and want_arm in failing
            detail = "expected %s to fail, got %s" % (want_arm, sorted(failing) or "PASS")
        else:
            ok = not v["ok"]
            detail = "expected FAIL, got %s" % ("PASS" if v["ok"] else sorted(failing))
        results.append((label, ok, detail, v))
        return v

    # direction 1: a 1-entry index must REFUSE (real artifact, then a synthetic minimum)
    if dead:
        check("DIR1 real dep_index.json (%d entry)" % len(dead), dead, uni, expect_ok=False,
              want_arm="R1_MIN_ENTRIES")
    check("DIR1 synthetic 1-entry index", good[:1], 1, expect_ok=False, want_arm="R1_MIN_ENTRIES")
    # direction 2: several well-formed entries must PASS
    check("DIR2 fixture, %d joined entries" % len(good), good, uni, expect_ok=True)

    # one mutation per arm, so no arm is decoration
    m = copy.deepcopy(good); m = m[:1]
    check("MUT R1 entries=1", m, uni, expect_ok=False, want_arm="R1_MIN_ENTRIES")
    check("MUT R2 25 entries vs 200 packets", copy.deepcopy(good)[:25], 200, expect_ok=False,
          want_arm="R2_PACKET_COVERAGE", only_arm=True)
    m = copy.deepcopy(good)
    for e in m:
        e["addr"] = "**%s** (PC), size **0x9a (154 bytes incl. the jump table)**." % e["addr"]
    check("MUT R3 markdown addr", m, uni, expect_ok=False, want_arm="R3_BARE_VALUES")
    m = copy.deepcopy(good)
    for e in m:
        e["addr"] = "0xdeadbeef"          # a bare VALUE that is not in the ledger
    check("MUT R4 unjoinable address", m, uni, expect_ok=False, want_arm="R4_ADDRESS_JOIN",
          only_arm=True)
    m = copy.deepcopy(good)
    for e in m:
        e["status"] = "byte-matched"      # prose status, still a bare value
    check("MUT R5 non-ledger status", m, uni, expect_ok=False, want_arm="R5_LEDGER_VOCABULARY",
          only_arm=True)
    m = copy.deepcopy(good)
    for e in m:
        e["callees"] = []
    check("MUT R6 empty callee graph", m, uni, expect_ok=False, want_arm="R6_DEPENDENCY_SIGNAL",
          only_arm=True)

    print("NON-VACUITY CONTROL (guard both directions + one mutation per arm)")
    allok = True
    for label, ok, detail, v in results:
        allok = allok and ok
        print("  %-4s %-34s %s" % ("OK" if ok else "BAD", label, detail))
    v = coverage_verdict(good, uni, ledger_addrs, ledger_states)
    print("  passing fixture arms: " + ", ".join(
        "%s=%d/%d" % (a["arm"], a["num"], a["den"]) for a in v["arms"]))
    print("SELFTEST %s" % ("PASS" if allok else "FAIL"))
    return 0 if allok else 1
