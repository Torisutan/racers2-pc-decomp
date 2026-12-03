#!/usr/bin/env python3
"""Census the VIRTUAL call edges the e8-only callee graphs cannot see.  READ-ONLY.

Why: every call-graph tool in this repo that feeds naming (audit_unrowed_entries.call_targets,
find_pc_body.calls, medium_worklist.call_targets, verify_candidate.pc_calls) is deliberately an
`e8`-only scan or parses `call <abs>` -- correctly, and documented as such.  The consequence is
that a `call dword ptr [reg+disp]` vtable dispatch is INVISIBLE to the callee intersection that
derives names, so a class method reached only through its vtable slot looks like it calls nothing
and like nothing calls it.  This tool measures that blind spot and emits the edges.

METHOD -- and the reason this file exists instead of a byte scan.  The instruction stream is
`match_function_2.og_disasm_cached()`: dumpbin's own linear decode of .text, the SAME source the
byte-match harness compares against, so there is no second decoder to disagree with the gate.  A
hand-rolled byte pattern scan for `FF /2` is NOT acceptable here: it desynchronises across a
mis-sized operand and, worse, matches random byte pairs.  The first attempt at this measurement
produced 15 "vcalls" in CreateMenu, missed all three real ones, and emitted displacements of -0x75
and 0x57 -- displacements a vtable slot cannot have.  Those two facts are now selftest invariants.

OUTPUT: JSON to --out.  Each edge is {at, owner, owner_state, kind, reg, disp, target}.
kind is "direct" (e8/absolute), "vtable" ([reg+disp]) or "register" ([reg] / reg, no displacement).

Exit codes: 0 ok, 2 usage/internal error, 3 a selftest invariant broke.
"""
import argparse
import io as _io
import json as _json
import os as _os
import re as _re
import sys as _sys

ROOT = _os.path.dirname(_os.path.dirname(_os.path.abspath(__file__)))
sys_path_backup = None


def _import_harness():
    _sys.path.insert(0, _os.path.join(ROOT, "tools"))
    import match_function_2 as M
    return M


def load_rows(path):
    with _io.open(path, "rb") as fh:
        raw = fh.read()
    if raw[:3] == b"\xef\xbb\xbf":
        raw = raw[3:]
    doc = _json.loads(raw.decode("utf-8"))
    fns = doc["functions"]
    out = []
    for k, v in fns.items():
        try:
            a = int(k, 16)
            s = int((v.get("pc_size") or "0"), 16)
        except (TypeError, ValueError):
            continue
        if s > 0:
            out.append((a, a + s, k, v.get("state", "?"), v.get("ps2_name") or ""))
    out.sort()
    return out


def index_rows(rows):
    """Sorted (start, end, key) triples; ownership is [start, end)."""
    return [(r[0], r[1], r[2], r[3]) for r in rows]


def owner_of(idx, addr):
    lo, hi = 0, len(idx)
    while lo < hi:
        mid = (lo + hi) // 2
        if addr >= idx[mid][1]:
            lo = mid + 1
        else:
            hi = mid
    if lo < len(idx) and addr >= idx[lo][0]:
        return idx[lo][2], idx[lo][3]
    return (None, None)


# dumpbin's MSVC syntax puts a TRAILING `h` on hex displacements -- `[edx+7Ch]`, `[esi+0000023Ch]`
# -- and pads with zeros. A hex class alone cannot consume the `h`, so a pattern that forgets it
# silently matches ALMOST NOTHING (the first version of this file found 630 of 4,454 vtable sites
# and none of the three known ones). Absolute targets have NO suffix: `call 00401234`.
CALL_ABS = _re.compile(r"^call\s+([0-9A-Fa-f]{6,8})h?$", _re.I)
CALL_MEM = _re.compile(r"^call\s+([a-z]+)\s+ptr\s+\[([a-z]{2,3})(?:\+([-+]?)([0-9A-Fa-f]+)h?)?\]$", _re.I)
CALL_REG = _re.compile(r"^call\s+([a-z]{2,3})$", _re.I)


def parse_insns(M):
    for ln in M.og_disasm_cached():
        mi = M.INSN.match(ln)
        if not mi:
            continue
        yield int(mi.group(1), 16), mi.group(3).strip()


def census(M, idx):
    edges = []
    stats = {"insns": 0, "direct": 0, "vtable": 0, "register": 0,
             "unowned_sites": 0, "decode_artifact": 0}
    per_fn = {}
    artifacts_by_state = {}
    for addr, txt in parse_insns(M):
        stats["insns"] += 1
        if not txt.lower().startswith("call"):
            continue
        owner, state = owner_of(idx, addr)
        m = CALL_MEM.match(txt)
        if m:
            if m.group(1).lower() != "dword":
                # fword/qword indirect is not a C++ virtual dispatch in this binary; recorded
                # rather than guessed at, and it is counted so a future reader sees the volume.
                stats["non_dword_indirect"] = stats.get("non_dword_indirect", 0) + 1
                continue
            reg, sign, disp = m.group(2), m.group(3), m.group(4)
            if disp is None:
                kind, disp_v = "register", 0
            else:
                kind = "vtable"
                disp_v = int(disp, 16)
                if sign == "-":
                    disp_v = -disp_v
            if kind == "vtable" and (disp_v < 0 or disp_v % 4):
                # A vtable slot offset is a non-negative multiple of 4, so a displacement that
                # is not CANNOT be a slot: the instruction stream is mis-decoded here. Image-wide
                # there are exactly 2 such sites and both sit in non-instruction bytes -- one in a
                # jump table read as code, one inside the tail of a byte-DONE row (see the
                # artifact note). They are RECORDED, not dropped: a mis-decode inside a DONE row is
                # itself a finding, so suppressing it would hide the one thing worth looking at.
                stats["decode_artifact"] += 1
                edges.append({"at": "0x%08x" % addr, "owner": owner, "owner_state": state,
                              "kind": "decode-artifact", "reg": reg.upper(), "disp": disp_v,
                              "target": None})
                if owner:
                    artifacts_by_state[state] = artifacts_by_state.get(state, 0) + 1
                continue
            stats[kind] += 1
            edges.append({"at": "0x%08x" % addr, "owner": owner, "owner_state": state,
                          "kind": kind, "reg": reg.upper(), "disp": disp_v, "target": None})
            if owner:
                per_fn.setdefault(owner, {"direct": 0, "virt": 0})
                per_fn[owner]["direct" if kind == "direct" else "virt"] += 1
            else:
                stats["unowned_sites"] += 1
            continue
        if CALL_REG.match(txt):
            stats["register"] += 1
            edges.append({"at": "0x%08x" % addr, "owner": owner, "owner_state": state,
                          "kind": "register", "reg": None, "disp": None, "target": None})
            if owner:
                per_fn.setdefault(owner, {"direct": 0, "virt": 0})["virt"] += 1
            else:
                stats["unowned_sites"] += 1
            continue
        m = CALL_ABS.match(txt)
        if m:
            stats["direct"] += 1
            edges.append({"at": "0x%08x" % addr, "owner": owner, "owner_state": state,
                          "kind": "direct", "reg": None, "disp": None,
                          "target": "0x%08x" % int(m.group(1), 16)})
            if owner:
                per_fn.setdefault(owner, {"direct": 0, "virt": 0})["direct"] += 1
            else:
                stats["unowned_sites"] += 1
    return edges, stats, per_fn, artifacts_by_state


# The three sites the 2026-10-19 CreateMenu walk proved by hand (Planck IX) and the coordinator
# re-verified against the retail bytes: FF 52 7C, call dword ptr [edx+7Ch].
KNOWN_VTABLE = [("0x0041e352", "EDX", 0x7C), ("0x0041e955", "EDX", 0x7C),
                ("0x0041e96f", "EDX", 0x7C)]


def selftest():
    M = _import_harness()
    rows = load_rows(_os.path.join(ROOT, "docs", "evidence", "_audit", "status.json"))
    idx = index_rows(rows)
    edges, stats, per_fn, artifacts = census(M, idx)
    fails = []
    if stats["insns"] < 200000:
        fails.append("instruction stream is tiny (%d) -- the parser is not matching"
                     % stats["insns"])
    by_at = {e["at"]: e for e in edges}
    for at, reg, disp in KNOWN_VTABLE:
        e = by_at.get(at)
        if e is None:
            fails.append("known vtable site %s NOT found -- parser is wrong" % at)
        elif e["kind"] != "vtable" or e["disp"] != disp or e["reg"] != reg:
            fails.append("known site %s parsed as %r" % (at, e))
    # Invariant: a vtable slot offset is a non-negative multiple of 4. Any violation is a
    # mis-decode, which is exactly how the byte-scan version betrayed itself.
    if stats.get("non_dword_indirect"):
        print("note: %d non-dword indirect call sites skipped" % stats["non_dword_indirect"])
    # The alignment rule still guards the DECODER: it is what exposed the byte-scan version of
    # this measurement. It is no longer a hard failure because 2 legitimate mis-decode sites exist
    # in non-instruction bytes -- but a sudden increase means the parser broke again.
    if stats["decode_artifact"] > 8:
        fails.append("%d mis-aligned vtable displacements (baseline 2) -- the parser likely "
                     "broke" % stats["decode_artifact"])
    if artifacts.get("DONE"):
        print("note: %d mis-decode site(s) fall inside byte-DONE rows -- worth a ledger look"
              % artifacts["DONE"])
    if stats["vtable"] < 1000:
        fails.append("only %d vtable sites in an OO codebase -- suspicious" % stats["vtable"])
    # Cross-provenance: the repo's own e8 census must be a SUBSET of this one. A disagreement
    # means one of the two is silently mis-parsing, and it is usually the new tool.
    import medium_worklist as W
    theirs = W.call_targets()
    mine = {e["at"]: e["target"] for e in edges if e["kind"] == "direct"}
    # medium_worklist keys its map by INTEGER address, this file by "0x%08x". Comparing the two
    # raw is the encoding-vs-spelling trap and reports 100%% mismatch; canonicalise first.
    theirs2 = {"0x%08x" % k: "0x%08x" % v for k, v in theirs.items()}
    missing = [a for a, t in theirs2.items() if a not in mine or mine[a] != t]
    if missing:
        fails.append("%d e8 sites from medium_worklist.call_targets are absent or differ here "
                     "(e.g. %s)" % (len(missing), missing[:3]))
    # Ownership must resolve for the overwhelming majority; a broken row index shows up here.
    unowned = stats["unowned_sites"]
    total = stats["direct"] + stats["vtable"] + stats["register"]
    if unowned * 4 > total:
        fails.append("%d/%d call sites resolve to no ledger row -- row index is broken"
                     % (unowned, total))
    for f in fails:
        print("SELFTEST FAIL: " + f)
    if fails:
        return 3
    print("SELFTEST PASS (6 invariants over %d insns / %d call edges: stream size, 3 known "
          "vtable sites, slot alignment, vtable volume, e8-subset cross-check vs "
          "medium_worklist, row-index resolution)" % (stats["insns"], total))
    print("  counts: direct=%d vtable=%d register=%d unowned_sites=%d"
          % (stats["direct"], stats["vtable"], stats["register"], unowned))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--ledger", default=_os.path.join(ROOT, "docs", "evidence", "_audit",
                                                      "status.json"))
    ap.add_argument("--out", default=_os.path.join(ROOT, "docs", "evidence", "_audit",
                                                   "vcall-edge-census.json"))
    ap.add_argument("--selftest", action="store_true")
    ns = ap.parse_args(argv)
    if ns.selftest:
        return selftest()
    try:
        M = _import_harness()
        rows = load_rows(ns.ledger)
        edges, stats, per_fn, artifacts = census(M, index_rows(rows))
    except Exception as exc:
        print("ERROR: %r" % exc, file=_sys.stderr)
        return 2
    virt_only = sorted([k for k, v in per_fn.items() if v["virt"] and not v["direct"]])
    by_state = {}
    for e in edges:
        if e["kind"] != "direct":
            by_state[e["owner_state"]] = by_state.get(e["owner_state"], 0) + 1
    doc = {
        "artifact": "vcall-edge-census.json",
        "generated_by": "tools/census_vcall_edges.py",
        "meaning": ("Call edges decoded from match_function_2.og_disasm_cached -- dumpbin's own "
                    "linear decode of .text. kind=direct is visible to the e8-only callee "
                    "graphs already in the repo; kind=vtable and kind=register are NOT, which is "
                    "the blind spot this measures. No name is asserted and no target is "
                    "resolved for a virtual site: resolving [reg+disp] needs the object type at "
                    "that point, which is per-class work against LR2.MAP, not a byte fact."),
        "instruction_stream": "match_function_2.og_disasm_cached()",
        "counts": dict(stats, edges=len(edges), functions_with_virtual=len(per_fn),
                       functions_virtual_but_no_direct=len(virt_only)),
        "decode_artifacts_by_owner_state": artifacts,
        "virtual_sites_by_owner_state": by_state,
        "functions_with_virtual_but_zero_direct": virt_only,
        "edges": edges,
    }
    with _io.open(ns.out, "wb") as fh:
        fh.write(_json.dumps(doc, indent=1).encode("ascii"))
    print("census_vcall_edges: insns=%d edges=%d direct=%d vtable=%d register=%d"
          % (stats["insns"], len(edges), stats["direct"], stats["vtable"], stats["register"]))
    print("  virtual sites by owning row state: %s" % by_state)
    print("  mis-decode sites by owning row state: %s" % artifacts)
    print("  functions with >=1 virtual call and ZERO direct calls: %d" % len(virt_only))
    print("  wrote %s" % ns.out)
    return 0


if __name__ == "__main__":
    _sys.exit(main())
