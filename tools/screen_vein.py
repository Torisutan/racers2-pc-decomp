"""Batch-screen a VEIN of PC functions through the medium_worklist floor detectors.

WHY THIS EXISTS (mass-pivot iteration 35). Kickoff step 0d says to walk the vein after any byte-match:
ps2_query the owner .cpp for same-prefix siblings, then resolve their PC addresses by ordered
correspondence between two tracked anchors. Those siblings are untracked AND unnamed, so
`medium_worklist` never lists them and its FP / by-value-ctor filters never run on them -- which meant
screening each one cost a Ghidra decompile. This reuses the cached whole-exe disasm to reject the
hopeless ones for free. On the cWaterFall vein it rejected 7 of 8 (water physics is FP-saturated) and
left exactly one candidate, which then byte-matched first try.

USAGE
    python tools/screen_vein.py 0x4ce7a0 0x4cef80 0x4cf1f0 ... 0x4cfe30

Pass the function START addresses IN ASCENDING ORDER, plus one extra address to close the last range
(the start of the next function). Each function's size is the gap to the next address, so a MISSING
boundary silently merges two functions -- if a size looks like two functions, get the real boundaries
from `mcp ghidra functions list --address_start/--address_end` first.

WARNING (2026-07-29, iteration 69): THE GAP TO THE NEXT FUNCTION ENTRY IS NOT THE BODY SIZE.
`cLegoUniqueBlocks::UniqueSeatPosTextureExists` @0x00405ed0 was REJECTED here as "6 x87 ops" because it
was screened with the 368-byte gap to Ghidra's next listed entry. Its real body is 110 bytes and contains
NO floating point at all -- the x87 lives in the unclaimed/undisassembled bytes that follow it. It then
byte-matched first try. Every verdict this tool produces is only as good as the size it is given:
**take the size from the DECOMPILER's `body_size`, not from the distance to the next entry**, whenever
the two disagree or the gap looks suspiciously large.

Verdicts are REJECTIONS ONLY, never approvals: a CANDIDATE verdict means "no cheap disqualifier found",
so still decompile it, still read the LISTING, and still body-confirm against the PS2 twin.
"""
import sys, os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import medium_worklist as W


def annotate_tracked(rows):
    """Flag rows whose address status.json ALREADY owns.

    ADDED 2026-07-29 (iteration 75) after a wasted iteration: I picked 0x00469630 straight off a Ghidra
    function list, reconstructed it, and only discovered at COMPILE TIME ("already has a body") that
    cCarBuilderManager::GoBackToScrollingMenu was long since REIMPLEMENTED -- with a body essentially
    identical to the one I had just written. My status.json neighbour query had stopped short of the
    address, and CLAUDE.md's "audit BY ADDRESS before reconstructing" step was left to memory instead of
    being mechanical. It is mechanical now: a tracked address is a REJECT here, with its state shown so an
    intentional floor RE-TEST is still an obvious, deliberate choice rather than an accident."""
    import json
    status = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                          "docs", "evidence", "_audit", "status.json")
    known = {}
    if os.path.exists(status):
        d = json.load(open(status, encoding="utf-8"))
        for a, v in d.get("functions", {}).items():
            try:
                known[int(a, 16)] = v.get("state", "?")
            except ValueError:
                pass
    for r in rows:
        r["tracked"] = known.get(int(str(r["pc_addr"]), 16))
    return rows


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    if len(args) < 2:
        print(__doc__)
        return 1
    try:
        addrs = [int(a, 16) for a in args]
    except ValueError:
        print("addresses must be hex (0x... or bare)")
        return 1
    if addrs != sorted(addrs):
        print("ERROR: addresses must be in ASCENDING order (sizes are computed as the gap to the next)")
        return 1

    rows = [{'pc_addr': hex(addrs[i]), 'pc_size': addrs[i + 1] - addrs[i]}
            for i in range(len(addrs) - 1)]
    W.annotate_fp(rows)
    W.annotate_byval_ctor(rows)
    W.annotate_seh(rows)
    annotate_tracked(rows)

    print('%-12s %6s %9s %6s %5s  %s'
          % ('addr', 'size', 'fp_arith', 'byval', 'seh', 'verdict'))
    keep = 0
    for r in rows:
        if r['tracked']:
            v = 'REJECT: status.json ALREADY OWNS this address (%s) -- audit BY ADDRESS' % r['tracked']
        elif r['fp_arith']:
            v = 'REJECT: FP arithmetic (%d x87 ops)' % r['fp_arith']
        elif r['byval_ctor']:
            v = 'REJECT: by-value class-arg ctor'
        elif r['seh']:
            v = 'REJECT: Win32 SEH frame (fs:[0]) -- EH-state machine, unattested by the PS2 twin'
        elif not (129 <= r['pc_size'] <= 512):
            v = 'skip: outside the 129-512B medium bucket'
        else:
            v = '*** CANDIDATE *** (no cheap disqualifier -- still decompile + listing + PS2 twin)'
            keep += 1
        print('%-12s %6d %9d %6s %5s  %s'
              % (r['pc_addr'], r['pc_size'], r['fp_arith'], r['byval_ctor'], r['seh'], v))
    print('\n%d of %d survived screening.' % (keep, len(rows)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
