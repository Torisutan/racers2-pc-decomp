"""Census the unowned .text for addresses that SOMETHING in the image already points at.

Unowned bytes are not unclaimable bytes. A run is claimable when the image itself names it: a
branch that targets it, a pointer slot holding it, or an immediate loaded with it. This tool
generates those candidates from the RETAIL IMAGE and the LEDGER and writes an artifact for an
adjudicator to verify -- it asserts no name and no extent.

Candidate rule (a deliberate SUPERSET): every 16-aligned address inside a free run. MSVC emits
function entries and global-init bodies at 16-aligned addresses, and the row start is the ENTRY
TARGET, not the run start -- pad_before belongs to the run, not the row. Keying on run start is
the wrong rule and silently finds nothing.

Criteria (each reported separately so its marginal yield is visible):
  rel32-call / rel32-jmp  E8/E9 whose displacement lands on the candidate
  rel8-jmp                EB rel8
  push-imm32              68 imm32
  mov-reg-imm32           B8+rd imm32
  mov-mem-imm32           C7 05 disp32 imm32
  dword@<sect>            4-byte aligned slot in .rdata/.data holding the candidate

These are byte-pattern matches, so a hit is a CANDIDATE, not a proven instruction. Nothing here is
banked; verify_stageable_rows.py is what checks a proposal.

--selftest asserts the superset property against a real adjudicated artifact (no false negatives)
and reports each criterion's marginal contribution.
"""
import argparse
import bisect
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import ledger_vendor as LV
from coverage_report import pe_sections

EXE = os.path.join(REPO, "docs", "reference", "LR2", "LEGO Racers 2.exe")
LEDGER = os.path.join(REPO, "docs", "evidence", "_audit", "status.json")
KEPLER = os.path.join(REPO, "docs", "evidence", "_audit",
                      "sub32-entry-verified-37-runs-stageable-rows-kepler8-2026-10-19.json")
PAD = (0x90, 0xCC)


def hexnum(x):
    if isinstance(x, int):
        return x
    s = str(x).strip()
    if s.lower().startswith("0x"):
        s = s[2:]
    try:
        return int(s, 16)
    except ValueError:
        return None


def load():
    raw = open(EXE, "rb").read()
    base, secs = pe_sections(EXE)
    S = {s["name"].strip("\x00"): s for s in secs}
    t = S[".text"]
    T0 = base + t["vaddr"]
    return raw, base, S, t, T0, raw[t["praw"]:t["praw"] + t["rawsize"]]


def free_runs(T0, t):
    d = json.load(open(LEDGER, encoding="utf-8"))
    spans = []
    for _a, _k, r in LV.iter_rows(d["functions"]):
        if isinstance(r, dict):
            a = hexnum(r.get("pc_addr"))
            z = hexnum(r.get("pc_size"))
            if a and z:
                spans.append((a, a + z))
    spans.sort()
    merged = []
    for a, b in spans:
        if merged and a <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], b)
        else:
            merged.append([a, b])
    T1 = T0 + t["rawsize"]
    free = []
    cur = T0
    for a, b in merged:
        if a > cur:
            free.append((cur, a))
        cur = max(cur, b)
    if cur < T1:
        free.append((cur, T1))
    free = [(a, b) for a, b in free if b > a]
    return merged, free


def owned(merged, x):
    i = bisect.bisect_right(merged, [x, 10 ** 12]) - 1
    return i >= 0 and merged[i][0] <= x < merged[i][1]


def candidates(free, merged):
    cand = set()
    for a, b in free:
        x = (a + 15) // 16 * 16
        while x < b:
            if not owned(merged, x):
                cand.add(x)
            x += 16
    return cand


def scan(tb, T0, cand, use):
    hits = {}

    def add(v, kind, site):
        if v in cand:
            hits.setdefault(v, []).append([kind, site])

    def find(pat):
        i = 0
        while True:
            i = tb.find(pat, i)
            if i < 0:
                return
            yield i
            i += 1

    if "rel32-call" in use:
        for i in find(b"\xe8"):
            if i + 5 <= len(tb):
                add(T0 + i + 5 + struct.unpack("<i", tb[i + 1:i + 5])[0], "rel32-call", T0 + i)
    if "rel32-jmp" in use:
        for i in find(b"\xe9"):
            if i + 5 <= len(tb):
                add(T0 + i + 5 + struct.unpack("<i", tb[i + 1:i + 5])[0], "rel32-jmp", T0 + i)
    if "rel8-jmp" in use:
        for i in find(b"\xeb"):
            if i + 1 < len(tb):
                add(T0 + i + 2 + struct.unpack("<b", tb[i + 1:i + 2])[0], "rel8-jmp", T0 + i)
    if "push-imm32" in use:
        for i in find(b"\x68"):
            if i + 5 <= len(tb):
                add(struct.unpack("<I", tb[i + 1:i + 5])[0], "push-imm32", T0 + i)
    if "mov-reg-imm32" in use:
        for reg in range(8):
            for i in find(bytes([0xB8 + reg])):
                if i + 5 <= len(tb):
                    add(struct.unpack("<I", tb[i + 1:i + 5])[0], "mov-reg-imm32", T0 + i)
    if "mov-mem-imm32" in use:
        for i in find(b"\xc7\x05"):
            if i + 10 <= len(tb):
                add(struct.unpack("<I", tb[i + 6:i + 10])[0], "mov-mem-imm32", T0 + i)
    if "dword" in use:
        for nm in (".rdata", ".data"):
            s = SECS[nm]
            body = RAW[s["praw"]:s["praw"] + s["rawsize"]]
            sb = BASE + s["vaddr"]
            for off in range(0, len(body) - 3, 4):
                add(struct.unpack_from("<I", body, off)[0], "dword@" + nm, sb + off)
    return hits


RAW = BASE = SECS = None
ALL = {"rel32-call", "rel32-jmp", "rel8-jmp", "push-imm32", "mov-reg-imm32", "mov-mem-imm32", "dword"}


def census(use=ALL):
    global RAW, BASE, SECS
    raw, base, S, t, T0, tb = load()
    RAW, BASE, SECS = raw, base, S
    merged, free = free_runs(T0, t)
    cand = candidates(free, merged)
    hits = scan(tb, T0, cand, use)
    return cand, hits, free, merged, T0, t


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--criteria")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    use = ALL if not a.criteria else {s.strip() for s in a.criteria.split(",")}
    cand, hits, free, merged, T0, t = census(use)
    runmap = {}
    for x in hits:
        for fa, fb in free:
            if fa <= x < fb:
                runmap[x] = (fa, fb)
                break
    runs = {}
    for x, (fa, fb) in runmap.items():
        runs.setdefault((fa, fb), []).append(x)
    tot = sum(b - a for a, b in runs)
    print("census_entry_candidates: candidates=%d with-sites=%d in %d free runs (%d B of unowned text)"
          % (len(cand), len(hits), len(runs), tot))
    from collections import Counter
    print("criterion sites:", dict(Counter(k for v in hits.values() for k, _ in v)))
    if a.out:
        art = {
            "artifact": os.path.basename(a.out),
            "generated_by": "tools/census_entry_candidates.py",
            "provenance": {"image": os.path.relpath(EXE, REPO), "ledger": os.path.relpath(LEDGER, REPO),
                           "criteria": sorted(use)},
            "meaning": "CANDIDATES ONLY. A candidate is an unowned 16-aligned address that something in the "
                       "retail image refers to by immediate or pointer. No name is asserted and no extent "
                       "is claimed; a byte-pattern hit is not a proven instruction.",
            "candidate_rule": "every 16-aligned unowned address inside a free run (superset; row start is the "
                              "entry target, leading pad belongs to the run)",
            "counts": {"candidates": len(cand), "with_sites": len(hits), "free_runs_touched": len(runs),
                       "free_run_bytes": tot},
            "candidates": [{"pc_addr": "0x%08x" % x,
                            "free_run": "0x%08x..0x%08x" % runmap[x],
                            "free_run_size": runmap[x][1] - runmap[x][0],
                            "pad_before_in_run": x - runmap[x][0],
                            "sites": [["%s@0x%08x" % (k, s)] for k, s in v],
                            "first_bytes": RAW[t["praw"] + (x - T0):t["praw"] + (x - T0) + 8].hex()}
                           for x, v in sorted(hits.items())],
        }
        with open(a.out, "w", encoding="utf-8", newline="\n") as fh:
            json.dump(art, fh, indent=1)
        print("wrote", a.out, os.path.getsize(a.out), "bytes")
    return 0


def selftest():
    cand, hits, free, merged, T0, t = census(ALL)
    fails = []
    print("candidates=%d with-sites=%d" % (len(cand), len(hits)))
    if not cand:
        fails.append("candidate set is empty -- the free-run inversion is broken")
    if not hits:
        fails.append("zero sites at all -- the scanner cannot be believed")
    if os.path.exists(KEPLER):
        art = json.load(open(KEPLER, encoding="utf-8"))
        known = {hexnum(r["pc_addr"]) for r in art["rows"]}
        miss_c = sorted(hex(x) for x in known - cand)
        miss_h = sorted(hex(x) for x in known - set(hits))
        print("superset check: %d/%d adjudicated rows inside the candidate set" % (len(known) - len(miss_c), len(known)))
        if miss_c:
            fails.append("FALSE NEGATIVE in the candidate rule, %s missing: %s" % (len(miss_c), miss_c[:8]))
        if miss_h:
            fails.append("%d adjudicated rows found by NO criterion, the criteria are incomplete: %s"
                         % (len(miss_h), miss_h[:8]))
    else:
        fails.append("no reference artifact present, the superset property is UNTESTED")
    marginal = {}
    for crit in ALL:
        _c, h, _f, _m, _T, _t = census(ALL - {crit})
        marginal[crit] = len(hits) - len(h)
    print("marginal yield per criterion (candidates that only it finds):", marginal)
    zero = [k for k, v in marginal.items() if v == 0]
    print("criteria adding nothing on this input:", zero or "none")
    if fails:
        print("SELFTEST FAIL:")
        for f in fails:
            print("  " + f)
        return 1
    print("SELFTEST PASS: candidate rule contains every already-adjudicated row (0 false negatives) "
          "and every criterion is measured for marginal yield")
    return 0


if __name__ == "__main__":
    sys.exit(main())
