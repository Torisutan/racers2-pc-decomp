"""Find every tracked function whose OG slice is DESYNCED in the cached whole-exe disassembly.

WHY THIS EXISTS (mass-pivot iteration 72). The matcher slices the OG out of a LINEAR-SWEEP disassembly of
`LEGO Racers 2.exe`. Where that sweep has desynced upstream (data or a jump table decoded as code), the
preceding "instruction" SWALLOWS the first bytes of the next real function, so the slice silently starts
PART-WAY IN. The diff then reports the reconstruction's own leading instructions as spurious INSERTs and
blames CORRECT CODE. That is exactly what happened to cCarBuilderManager::End 0x00468e30 (iteration 71),
which is byte-identical yet scored a 98% FAIL.

A correct slice ALWAYS begins exactly at the function's address. So: for every function in status.json,
check whether the cache has an instruction boundary at its `pc_addr`. Anything that does not is UNSAFE to
match, bless, or diagnose from the cache -- and any FLOOR recorded against it may be an artifact.

    python tools/slice_desync_audit.py            # summary + the affected rows
    python tools/slice_desync_audit.py --all      # include untracked census addresses too
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")


def main():
    boundaries = set()
    for ln in M.og_disasm_cached():
        mi = M.INSN.match(ln)
        if mi:
            boundaries.add(int(mi.group(1), 16))
    print(f"cached disassembly: {len(boundaries)} instruction boundaries")

    d = json.load(open(STATUS, encoding="utf-8"))
    fns = d["functions"]

    bad = []
    checked = 0
    for addr, v in fns.items():
        try:
            a = int(addr, 16)
        except ValueError:
            continue
        if a not in boundaries:
            continue_scan = True
        checked += 1
        if a not in boundaries:
            bad.append((a, v.get("state", "?"), (v.get("ps2_name") or "?")[:58], v.get("src") or "-"))

    print(f"checked {checked} tracked functions -> {len(bad)} sit on a NON-BOUNDARY (desynced) address\n")
    if not bad:
        print("No desynced tracked functions. The cache is aligned everywhere status.json points.")
        return 0

    by_state = {}
    for a, st, name, src in bad:
        by_state.setdefault(st, []).append((a, name, src))
    for st in sorted(by_state):
        print(f"--- {st}: {len(by_state[st])} ---")
        for a, name, src in sorted(by_state[st]):
            print(f"  0x{a:08x}  {name:58}  {src}")
    print("\nDONE rows here have goldens built from a WRONG OG stream (or could not be blessed at all).")
    print("REIMPLEMENTED rows here may be FALSE FLOORS -- re-verify by hand before trusting the score.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
