"""Re-score banked REIMPLEMENTED floors against the CURRENT matcher and report what changed.

WHY THIS EXISTS (mass-pivot -> floor-retest pivot, iteration 82). Every floor in status.json was scored by
the matcher AS IT WAS ON THE DAY IT WAS BANKED. Since then this session has:
  * FIXED the zero-immediate fold's 6-byte blind spot (iteration 71) -- `mov dword ptr [reg],0` encodes as
    exactly 6 bytes, was NOT folded, and made byte-identical code look like a FAIL. Any floor containing
    such a store was scored too low, possibly by a lot.
  * added a SLICE-DESYNC warning (iteration 71) -- some floors were scored against a TRUNCATED OG.
  * discovered new levers (frame-size, twin-CFG/nesting, loop-form) that make some floors crackable.
A recorded floor is a HYPOTHESIS. This re-measures them.

Reports, per function: the score recorded in status.json's `match` text vs the score the current matcher
gives, flagging DELTA (moved), PASS (now byte-identical!) and DESYNC (untrustworthy slice).

    python tools/floor_rescore.py                 # every REIMPL floor with src+backend+flags
    python tools/floor_rescore.py --dir src/menu  # just one TU tree
    python tools/floor_rescore.py --limit 20      # first N (the sweep is slow; run it in slices)

NOTE compile_obj writes a SHARED <cache>/build/<basename>.obj, so this must NOT run concurrently with
verify_tu.py or audit_bytematch.py.
"""
import argparse
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
MATCHER = os.path.join(ROOT, "tools", "match_function_2.py")

SCORE = re.compile(r"skeleton similarity\s*:\s*([\d.]+)%")
RECORDED = re.compile(r"([\d.]+)\s*%\s*skeleton")
LABELS = re.compile(r"Labels present:\s*(.+)", re.S)


def mangled_prefixes(ps2_name):
    """Candidate MSVC-mangled prefixes for a `Class::Method(args)` oracle name.

    status.json stores no compiled symbol, so the label has to be derived. MSVC mangles a member as
    `?Method@Class@@...`, a constructor as `??0Class@@` and a destructor as `??1Class@@`. Returning
    PREFIXES (not full names) keeps this independent of the parameter encoding, which the oracle name
    does not reliably predict -- the caller then requires the prefix to select exactly ONE real label.
    """
    if not ps2_name:
        return []
    n = ps2_name.split("(")[0].strip()
    if "::" not in n:
        return ["?%s@@" % n, "_%s" % n, n]
    cls, meth = n.rsplit("::", 1)
    cls = cls.strip()
    meth = meth.strip()
    if meth == cls:
        return ["??0%s@@" % cls]
    if meth == "~" + cls:
        return ["??1%s@@" % cls]
    return ["?%s@%s@@" % (meth, cls)]


def resolve_label(src, backend, flags, inc, ps2_name, cache, va, size):
    """Compile the TU once, list its labels, and pick the unique one matching the derived prefix.

    NOTE the probe MUST pass --og-va/--og-size: the matcher validates its OG source BEFORE it ever looks
    at --func, so without them it exits with "no OG source given" and never prints the label list.
    """
    key = (src, backend, flags)
    if key not in cache:
        p = subprocess.run([sys.executable, MATCHER, "--src", src, "--func", "__nope__",
                            "--og-va", va, "--og-size", size,
                            "--backend", backend, "--flags", flags, "--inc", inc],
                           capture_output=True, text=True, timeout=600)
        m = LABELS.search((p.stdout or "") + (p.stderr or ""))
        cache[key] = [s.strip() for s in m.group(1).split(",")] if m else []
    labels = cache[key]
    # An overloaded ctor/method gives several labels for one prefix (sPlayerName has three ctors). The
    # oracle name's PARAMETER LIST disambiguates the no-arg case exactly: MSVC encodes "(void)" as `@XZ`.
    noargs = bool(re.search(r"\(\s*\)\s*$", (ps2_name or "").strip()))
    for pref in mangled_prefixes(ps2_name):
        hits = [l for l in labels if l.startswith(pref)]
        if len(hits) > 1 and noargs:
            hits = [l for l in hits if l.endswith("@XZ")] or hits
        if len(hits) == 1:
            return hits[0], None
        if len(hits) > 1:
            return None, "ambiguous: %d labels match %s" % (len(hits), pref)
    return None, "no label matches %s" % (mangled_prefixes(ps2_name) or ["?"])[0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", help="only functions whose src starts with this path")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--inc", default="C:/Games/decompLR2.rep/include")
    ap.add_argument("--min-delta", type=float, default=0.05,
                    help="report a move only if it exceeds this many points")
    a = ap.parse_args()

    # status.json's `flags` is FREE TEXT in older entries ("base default", "", a trailing "(--inc ...)"
    # note). verify_tu already owns the sanitiser -- reuse it rather than re-deriving the rules here.
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import verify_tu as VT

    d = json.load(open(STATUS, encoding="utf-8"))
    rows = []
    for addr, v in d["functions"].items():
        if v.get("state") != "REIMPLEMENTED":
            continue
        src, be = v.get("src"), v.get("backend")
        fl = VT.clean_flags(v.get("flags"))
        if not (src and be and fl and v.get("pc_size")):
            continue
        if a.dir and not src.replace("\\", "/").startswith(a.dir.replace("\\", "/")):
            continue
        m = RECORDED.search(v.get("match") or "")
        rows.append((addr, v, src, be, fl, float(m.group(1)) if m else None))
    rows.sort()
    if a.limit:
        rows = rows[:a.limit]
    print(f"re-scoring {len(rows)} REIMPLEMENTED floors\n")

    moved, passed, desync, failed = [], [], [], []
    labelcache = {}
    for i, (addr, v, src, be, fl, rec) in enumerate(rows, 1):
        name = (v.get("ps2_name") or "?")[:52]
        try:
            lbl, why = resolve_label(src, be, fl, a.inc, v.get("ps2_name"), labelcache,
                                     addr, str(v["pc_size"]))
        except Exception as e:                                    # noqa: BLE001
            lbl, why = None, f"label resolve failed: {e}"
        if not lbl:
            failed.append((addr, name, why))
            continue
        cmd = [sys.executable, MATCHER, "--src", src, "--func", lbl, "--og-va", addr,
               "--og-size", str(v["pc_size"]), "--backend", be, "--flags", fl,
               "--inc", a.inc, "--brief"]
        try:
            p = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
        except Exception as e:                                    # noqa: BLE001
            failed.append((addr, name, f"matcher error: {e}"))
            continue
        out = (p.stdout or "") + (p.stderr or "")
        if "SLICE DESYNC" in out:
            desync.append((addr, name))
        sm = SCORE.search(out)
        if not sm:
            failed.append((addr, name, (out.strip().splitlines() or ["no score"])[-1][:90]))
            continue
        now = float(sm.group(1))
        if "RESULT: PASS" in out:
            passed.append((addr, name, rec, now))
        elif rec is not None and abs(now - rec) > a.min_delta:
            moved.append((addr, name, rec, now))
        print(f"  [{i}/{len(rows)}] {addr} {now:6.1f}%  (was {rec if rec is not None else '?'})  {name}")

    print("\n=== SUMMARY ===")
    print(f"now PASS (byte-identical!) : {len(passed)}")
    for addr, name, rec, now in passed:
        print(f"    {addr}  {rec} -> {now}%  {name}")
    print(f"score MOVED                : {len(moved)}")
    for addr, name, rec, now in sorted(moved, key=lambda r: -(r[3] - r[2])):
        print(f"    {addr}  {rec:6.1f} -> {now:6.1f}  ({now - rec:+.1f})  {name}")
    print(f"desynced slice (untrusted) : {len(desync)}")
    for addr, name in desync:
        print(f"    {addr}  {name}")
    print(f"could not re-score         : {len(failed)}")
    for addr, name, why in failed[:15]:
        print(f"    {addr}  {name}  -- {why}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
