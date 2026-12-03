#!/usr/bin/env python
"""Guard the APPEND-ONLY rule on evidence packets, by measurement rather than good intentions.

WHY THIS EXISTS. On 2026-10-19 a banked packet was silently destroyed: it measured 176 lines at 22:37 and 108
lines later, with two TODO items deleted out of the middle of a numbered list (the gap in the numbering is the
proof). The project has NO VERSION CONTROL, so a destroyed packet is gone for good and every later agent that
trusted it inherited a hole. The rules say a correction is APPENDED as a CORRECTIONS section. Nothing enforced
that, so a rewrite looked exactly like an edit.

HOW IT WORKS. A manifest records the LARGEST size ever seen per packet. Growth is normal -- packets gain sections
and CORRECTIONS. SHRINKAGE is the signal: banked content was removed. The guard baselines a packet the first time
it is seen and FAILS on any later file smaller than its high-water mark.

It cannot tell a destruction from an authorised trim, and does not try to. An authorised rewrite is recorded in
docs/evidence/_audit/packet_shrink_exempt.json with a reason naming who decided and why -- the same shape as
strict_exempt.json, where an unverified exemption is worse than the bug it hides. The manifest KEEPS the old
high-water mark, so a finding stays red until it is fixed or exempted and cannot be walked past once.

--update baselines new packets and RAISES high-water marks. It never lowers one: lowering is how a destruction
gets laundered into looking like the truth. With a shrink present it refuses unless --ack-shrink gives a reason,
which is written into the manifest beside the demotion.

--selftest proves it detects a shrink AND does not invent one.
"""
import argparse
import glob
import hashlib
import json
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EVID = os.path.join(REPO, "docs", "evidence")
MANIFEST = os.path.join(EVID, "_audit", "packet_sizes.json")
EXEMPT = os.path.join(EVID, "_audit", "packet_shrink_exempt.json")


def packets():
    out = []
    for p in glob.glob(os.path.join(EVID, "**", "*.md"), recursive=True):
        if os.path.basename(p) == "_index.md":
            continue
        out.append(os.path.relpath(p, REPO).replace(os.sep, "/"))
    return sorted(out)


def stat(rel):
    p = os.path.join(REPO, rel)
    raw = open(p, "rb").read()
    lines = raw.count(b"\n") + (0 if (raw.endswith(b"\n") or not raw) else 1)
    return {"bytes": len(raw), "lines": lines, "sha256": hashlib.sha256(raw).hexdigest()[:16]}


def load(path, default):
    if not os.path.exists(path):
        return default
    try:
        return json.load(open(path, encoding="utf-8"))
    except ValueError:
        return default


def exempt_map():
    e = load(EXEMPT, {})
    rows = e.get("exempt", e) if isinstance(e, dict) else e
    out = {}
    if isinstance(rows, list):
        for r in rows:
            if isinstance(r, dict) and r.get("path"):
                out[r["path"]] = str(r.get("reason", "(no reason recorded)"))
    elif isinstance(rows, dict):
        for k, v in rows.items():
            if isinstance(v, str):
                out[k] = v
    return out


def check(manifest, exempt):
    shrinks, new, grew = [], [], 0
    for rel in packets():
        s = stat(rel)
        prev = manifest.get(rel)
        if not prev:
            new.append((rel, s))
            continue
        hi, hil = int(prev.get("bytes", 0)), int(prev.get("lines", 0))
        if s["bytes"] < hi or s["lines"] < hil:
            shrinks.append((rel, hi, hil, s, exempt.get(rel)))
        elif s["bytes"] > hi:
            grew += 1
    return shrinks, new, grew


def selftest():
    files = packets()
    if not files:
        print("SELFTEST FAIL: no packets found, so the tool cannot be exercised")
        return 1
    t = files[0]
    s = stat(t)
    if check({t: dict(s)}, {})[0]:
        print("SELFTEST FAIL: an untouched file was reported as shrunk -- the checker invents findings")
        return 1
    hi = {"bytes": s["bytes"] + 1000, "lines": s["lines"] + 40, "sha256": "deadbeef"}
    if not any(r == t for r, *_ in check({t: hi}, {})[0]):
        print("SELFTEST FAIL: a 1000-byte shrink was NOT detected -- the checker is blind")
        return 1
    ex = check({t: hi}, {t: "authorised by the coordinator for the selftest"})[0]
    if not any(r == t and why for r, _, _, _, why in ex):
        print("SELFTEST FAIL: an exempted shrink was not marked exempt -- exemptions would be invisible")
        return 1
    print("SELFTEST PASS: an untouched packet is clean, a shrunk one is caught, and an exempted one is still")
    print("               reported, so an exemption is visible and never silent.")
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--update", action="store_true", help="baseline new packets, raise high-water marks")
    ap.add_argument("--ack-shrink", help="reason for accepting a shrink during --update; stored in the manifest")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    manifest = load(MANIFEST, {})
    if not isinstance(manifest, dict):
        manifest = {}
    shrinks, new, grew = check(manifest, exempt_map())
    print("check_packet_append_only: %d file(s), %d baselined" % (len(packets()), len(manifest)))
    if new:
        print("  UNBASELINED (never seen, not a finding): %d -- run --update" % len(new))
        for rel, s in new[:4]:
            print("    %s  %d B / %d lines" % (rel, s["bytes"], s["lines"]))
        if len(new) > 4:
            print("    ... %d more" % (len(new) - 4))
    if grew:
        print("  grown since baseline (normal, appended): %d" % grew)
    unexempted = [s for s in shrinks if not s[4]]
    for rel, hi, hil, s, why in shrinks[:12]:
        print("  %s %s: high-water %d B / %d lines -> now %d B / %d lines (%d B, %d lines gone)%s" % (
            "EXEMPT" if why else "SHRUNK", rel, hi, hil, s["bytes"], s["lines"],
            hi - s["bytes"], hil - s["lines"], ("  reason: " + why[:60]) if why else ""))
    if len(shrinks) > 12:
        print("  ... %d more" % (len(shrinks) - 12))
    if a.update:
        if unexempted and not a.ack_shrink:
            print("REFUSING to update: %d unexempted shrink(s). Lowering a high-water mark launders a destroyed"
                  " packet into looking like the truth. Restore the content, add the path to"
                  " packet_shrink_exempt.json with a reason, or pass --ack-shrink with one." % len(unexempted))
            return 1
        for rel, s in new:
            manifest[rel] = dict(s)
        for rel, hi, hil, s, why in shrinks:
            if a.ack_shrink and not why:
                manifest[rel] = dict(s)
                manifest[rel]["demoted_at"] = "ack-shrink: " + a.ack_shrink
        for rel in packets():
            s = stat(rel)
            prev = manifest.get(rel)
            if prev and s["bytes"] >= int(prev.get("bytes", 0)) and s["lines"] >= int(prev.get("lines", 0)):
                manifest[rel] = dict(s)
        json.dump(manifest, open(MANIFEST, "w", encoding="utf-8"), indent=1, sort_keys=True)
        print("manifest updated -> %s (%d entries)" % (os.path.relpath(MANIFEST, REPO), len(manifest)))
    if unexempted:
        print("VERDICT: FAIL -- %d packet(s) SMALLER than their high-water mark. Packets are APPEND-ONLY: a"
              " correction is APPENDED as a CORRECTIONS section, never spliced over banked text. There is no VCS,"
              " so a destruction here is unrecoverable." % len(unexempted))
        return 1
    print("VERDICT: PASS -- no packet has lost content since it was banked")
    return 0


if __name__ == "__main__":
    sys.exit(main())
