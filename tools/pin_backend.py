#!/usr/bin/env python3
"""Pin the true VC6 back-end of a TU BEFORE mining it -- a 2-function discriminator probe.

WHY: a single OG `.obj` was compiled with ONE back-end (sp5 / base / pack / pack5 / rtm). Simple
accessors match several back-ends (non-discriminating), so blessing them tells you nothing. Two
function shapes DO discriminate, in opposite directions:
  * a LOOP function      -> sp5/base/rtm rotate + spill; pack/pack5 keep the flat loop
  * a MEMBER-CALL fn     -> the this-in-ecx / call scheduling differs; pack often breaks it
The back-end where BOTH agree (highest score) is the TU's real back-end. If no single back-end wins
both, the divergence is a SOURCE-SHAPE floor, not a back-end choice -- fix the source, don't switch.

This is the lesson of Story Control.cpp (2026-07-11): the loop methods hit 100% only under pack, but
the member-call siblings byte-match sp5 and break pack -> the .obj is sp5, and the loops are sp5
loop-rotation floors. Running this probe first would have settled it in one step.

USAGE (give 2+ already-reconstructed probe functions from the TU, ideally one loop + one member-call):
  python tools/pin_backend.py --src src/story/StoryControl.cpp \
      --probe "?UnregisterGoldenBrick@cStoryManager@@QAEXPAUcGoldenBrick@@@Z:0x00411230:0x2a" \
      --probe "?HasBossBeenDefeated@cStoryManager@@QAEHH@Z:0x00411c80:0x27" \
      --inc include

Each --probe is  <dumpbin-label>:<og-va>:<og-size>  (label may contain ? and @).
Prints a back-end x probe score matrix and the recommended back-end (max of the per-back-end minimum
across probes). Wraps tools/match_function_2.py --json; changes nothing.
"""
import argparse
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
MATCHER = os.path.join(HERE, "match_function_2.py")
BACKENDS = ["sp5", "base", "pack", "pack5", "rtm"]
DEFAULT_FLAGS = "/nologo /c /O2 /Gd /Gy- /GF- /Zl"


def parse_probe(s):
    # split from the RIGHT twice so ':' inside the label (there is none, but be safe) is fine
    label, va, size = s.rsplit(":", 2)
    return label, va, size


def score(src, backend, flags, incs, label, va, size):
    cmd = [sys.executable, MATCHER, "--src", src, "--backend", backend, "--flags", flags,
           "--func", label, "--og-va", va, "--og-size", size, "--json"]
    for i in incs:
        cmd += ["--inc", i]
    p = subprocess.run(cmd, capture_output=True, text=True)
    try:
        return round(json.loads(p.stdout)["skeleton_similarity"] * 100, 1)
    except Exception:
        return None


def main():
    ap = argparse.ArgumentParser(description="Pin a TU's VC6 back-end via a discriminator probe.")
    ap.add_argument("--src", required=True)
    ap.add_argument("--probe", action="append", required=True,
                    help="<label>:<og-va>:<og-size>  (repeatable; give >=2, ideally 1 loop + 1 member-call)")
    ap.add_argument("--flags", default=DEFAULT_FLAGS)
    ap.add_argument("--inc", action="append", default=[])
    ap.add_argument("--backends", default=",".join(BACKENDS),
                    help="comma list to restrict the sweep")
    a = ap.parse_args()

    incs = a.inc or [os.path.join(REPO, "include")]
    backends = [b.strip() for b in a.backends.split(",") if b.strip()]
    probes = [parse_probe(s) for s in a.probe]
    names = [lbl.split("@")[0].lstrip("?") or lbl for lbl, _, _ in probes]

    # matrix[backend][i] = score
    matrix = {}
    for b in backends:
        matrix[b] = [score(a.src, b, a.flags, incs, lbl, va, sz) for (lbl, va, sz) in probes]

    w = max(12, max(len(n) for n in names) + 1)
    print("probe x back-end skeleton%% (src=%s)\n" % a.src)
    header = "backend".ljust(8) + "".join(n[:w - 1].rjust(w) for n in names) + "   MIN"
    print(header)
    print("-" * len(header))
    best_b, best_min = None, -1.0
    for b in backends:
        vals = matrix[b]
        mn = min([v for v in vals if v is not None], default=None)
        cells = "".join((f"{v:.1f}" if v is not None else "ERR").rjust(w) for v in vals)
        mns = f"{mn:.1f}" if mn is not None else "ERR"
        print(b.ljust(8) + cells + "   " + mns)
        if mn is not None and mn > best_min:
            best_min, best_b = mn, b

    print()
    # discriminating? does any probe separate the back-ends?
    discriminating = any(
        len({matrix[b][i] for b in backends if matrix[b][i] is not None}) > 1
        for i in range(len(probes)))
    if not discriminating:
        print("VERDICT: probes are NON-DISCRIMINATING (all back-ends score alike). Pick harder probes "
              "-- one with a loop and one with a member call -- before trusting a pin.")
    elif best_min >= 100:
        print(f"VERDICT: back-end = {best_b}  (all probes byte-match). Bless the TU under {best_b}.")
    else:
        # is there a back-end that wins every probe simultaneously?
        winners = {i: max(backends, key=lambda b: (matrix[b][i] if matrix[b][i] is not None else -1))
                   for i in range(len(probes))}
        if len(set(winners.values())) == 1:
            b = next(iter(winners.values()))
            print(f"VERDICT: best consensus = {b} (min {best_min:.1f}%). No probe byte-matches -- your "
                  f"reconstructions may be imperfect; fix source shapes, then re-probe.")
        else:
            print(f"VERDICT: SPLIT -- probes prefer different back-ends {winners} while {best_b} maximizes "
                  f"the minimum ({best_min:.1f}%). A single .obj has ONE back-end, so this is a "
                  f"SOURCE-SHAPE floor, not a back-end choice: pick the back-end the member-call probe "
                  f"prefers (calls are less source-shape-sensitive than loops) and treat the loser as a floor.")


if __name__ == "__main__":
    main()
