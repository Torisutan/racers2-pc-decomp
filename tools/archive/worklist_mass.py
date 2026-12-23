#!/usr/bin/env python3
"""worklist_mass.py -- rank ONE size band of the byte-mass frontier into targets vs documented floors.

WHY THIS EXISTS. Coverage reads 43.6% by function COUNT but 12.67% by MASS
(docs/evidence/_audit/coverage.json headline). The medium(129-512) band is the biggest recoverable
mass: 193 byte-matched, 247 floored, 552 still open, 162,993 approx-bytes (coverage.json
bucket_rows). This is a LEDGER SCREENING PASS: it joins the three JSON ledgers, drops what is
already banked or already floored, and ranks what is left. It does NOT decompile anything, and a
row here is a CANDIDATE, not an identification -- every row still needs an evidence run.

Reuses instead of re-implementing:
  * tools/coverage_dashboard.py -- the mass convention (TRUE bytes for covered rows, census
    entry-delta upper bound for the rest), the size buckets, the floor-class taxonomy and the
    per-TU byte/floor rollup. Band membership here therefore reproduces coverage.json exactly.
  * tools/medium_worklist.py -- the hand-maintained REJECTED ledger and the MECHANICAL byte
    screens that read the OG instruction stream: x87 arithmetic, the eObjType-by-value base ctor
    (`call 0x00401410`), construct-in-arg-slot by-value class temps, and SEH fs:[0] frames.

Sections it emits:
  A  TARGETS        -- no recorded floor verdict, not in the REJECTED ledger, and nothing that
                       MEASURES a problem. A PREDICTION (x87 arithmetic, an owner whose PC compiland
                       is unattested) is an ANNOTATION here: it ranks a row lower, it never removes
                       one. A floor class is a post-measurement verdict, so predicting one is not
                       grounds to defer -- see docs/ai/autonomous-ops.md ("a floor label is a
                       hypothesis, not a verdict") and the measured counterexample: 195 of the 2,076
                       byte-DONE rows carry x87 arithmetic.
  B  SCREENED-OUT   -- tripped a screen that measures something: the `call 0x00401410`
                       eObjType-by-value base ctor, a construct-in-arg-slot by-value class temp, an
                       SEH `fs:[0]` frame, a VENDORED row, or an `owner` that CONTRADICTS the
                       compiland LR2.MAP names for the row's own oracle symbol.
  C  FLOORED        -- a floor verdict is already written on the row (or it is a banked
                       REIMPLEMENTED row / a REJECTED address). DO NOT RE-OPEN.

Usage:
  python tools/worklist_mass.py --top 25              # sections A/B/C on stdout
  python tools/worklist_mass.py --md out.md --top 25  # same, as a markdown worklist
  python tools/worklist_mass.py --bucket small(33-128)
  python tools/worklist_mass.py --json                # machine-readable section A
  python tools/worklist_mass.py --no-screens          # ledger only (skips the OG disasm)
"""
import argparse
import json
import os
import re
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import coverage_dashboard as CD   # noqa: E402  (repo tooling, stdlib-only)
import medium_worklist as MW      # noqa: E402
import ledger_vendor as LV        # noqa: E402  (VENDORED-row predicate, stdlib-only)

COVERAGE_JSON = os.path.join(CD.AUDIT, "coverage.json")

DEFAULT_BUCKET = "medium(129-512)"
OUT_OF_BAND = 10 ** 9

# Mechanisms the dashboard taxonomy does not carry, plus the prose verdict markers that mean
# "somebody already characterised this as a floor". Order matters only in that first hit wins.
EXTRA_CLASSES = [
    ("frame-cascade", ["frame-cascade", "frame cascade", "frame-size", "cascade", "frame diff"]),
    ("branchless", ["branchless", "setne", "setl ", "sign-extension", "movzx/movsx", "concat31"]),
    ("magic-div", ["magic number", "constant division", "division by constant", "constant-div"]),
]
VERDICT_MARKERS = [
    "do not re-attempt", "do not attempt", "do-not-attempt", "not byte-matchable",
    "no byte-match", "byte-match ceiling", "unrecoverable", "hard floor", "documented floor",
    "confirmed floor", "floor tell", "floored", "not a byte candidate", "not worth",
    "dead-code floor", "rejected", "do not bless", "wrong-twin", "mis-attribut",
]
FLOOR_CLASS_NAMES = {name for name, _ in CD.FLOOR_CLASSES} | {name for name, _ in EXTRA_CLASSES}
# Prose that says out loud this body has never been compiled -- the cheapest possible diligence.
NOT_ATTEMPTED = ["not attempted", "not reconstructed", "identified only", "declared-only",
                 "no golden, no gate", "never attempted", "not yet reconstructed"]
ADDR_IN_TEXT = re.compile(r"0x00[0-9a-fA-F]{6}")


def load(path):
    with open(path, encoding="utf-8") as fh:
        return json.load(fh)


def prose(row):
    return ((row.get("match") or "") + "\n" + (row.get("notes") or "") + "\n" +
            (row.get("floor_triage") or "") + "\n" + (row.get("pc_size_note") or ""))


def int_size(row, key):
    v = str(row.get(key) or "").strip()
    if not v:
        return None
    try:
        return int(v, 16) if v.lower().startswith("0x") else int(v)
    except ValueError:
        return None


def floor_class(text):
    """Floor mechanism named in the prose, or None."""
    low = text.lower()
    for name, kws in list(CD.FLOOR_CLASSES) + EXTRA_CLASSES:
        if any(k in low for k in kws):
            return name
    return None


def verdict(row):
    """(floored, recorded_class, class_hint) written on THIS row.

    RECORDED means somebody already wrote a verdict: a structured floor_class/floor field, a banked
    REIMPLEMENTED state, or a prose verdict marker ("do not re-attempt", "not byte-matchable", ...).
    A HINT is a mechanism keyword in the prose with no verdict attached -- read the body before
    believing it, and rank it below the rows with no hint at all."""
    state = row.get("state")
    text = prose(row)
    low = text.lower()
    structured = row.get("floor_class") or row.get("floor")
    if isinstance(structured, str):
        structured = structured.strip() or None
    inferred = floor_class(text)
    if state == CD.FLOOR_STATE:
        return True, (structured or inferred or "unclassified"), inferred
    if structured:
        return True, structured, inferred
    if any(m in low for m in VERDICT_MARKERS):
        return True, (inferred or "verdict marker, mechanism unnamed"), inferred
    return False, None, inferred


def tu_rollup(rows):
    """owner -> byte/floor mass + backend consensus (same key + cohort rule as coverage_dashboard)."""
    tu = {}
    for r in rows:
        if not r["covered"]:
            continue
        o = r["owner"] or "(unknown owner)"
        t = tu.setdefault(o, {"fns": 0, "byte_fns": 0, "byte_mass": 0, "floor_mass": 0,
                              "backends": Counter()})
        t["fns"] += 1
        if r["state"] == CD.BYTE_STATE:
            t["byte_fns"] += 1
            t["byte_mass"] += r["mass"]
        elif r["state"] == CD.FLOOR_STATE:
            t["floor_mass"] += r["mass"]
        if r["backend"]:
            t["backends"][r["backend"]] += 1
    for t in tu.values():
        backs = t.pop("backends")
        t["backend"] = backs.most_common(1)[0][0] if backs else None
        t["cohorts"] = sorted({CD.COHORT.get(b, b) for b in backs})
    return tu


def band_bounds(bucket):
    """Bounds for a band name, DERIVED from coverage_dashboard.bucket() so the two can never drift.
    worklist_mass was born as a medium-band tool and still had 129/512 hardcoded in its size_conflict test,
    which silently dumped 37 of 46 huge rows into "wrong-band". Returns (lo, hi); hi=None means unbounded."""
    lo = hi = None
    for s in range(0, 200001):
        if CD.bucket(s) == bucket:
            if lo is None:
                lo = s
            hi = s
    if lo is None:
        raise SystemExit("band name %r matches no size coverage_dashboard.bucket() can produce" % bucket)
    return lo, (None if hi >= 200000 else hi)


def universe(bucket):
    census = load(CD.CENSUS)
    status = load(CD.STATUS)["functions"]
    live = {}
    for k, v in status.items():
        live[CD.norm(v.get("pc_addr", k.split("#")[0]))] = v
    rows = []
    seen = set()
    # The universe is census UNION ledger, not census alone. Measured 2026-10-17: the census holds 3,500
    # functions while the ledger holds 5,244 rows, so 2,054 GAME-CODE rows (253,044 B; 115 of them >=512 B
    # totalling 144,245 B) were invisible to every worklist -- including the single largest oracle-named
    # target in the ledger, 0x004409a0 cLegoCar::InitialiseObject at 0x1b04. A prioritizer that cannot see a
    # row cannot rank it, and "absent from the census" is not evidence that a rowed function is not work.
    census_addrs = {CD.norm(fn["addr"]) for fn in census["functions"]}
    for r in live.values():
        a = CD.norm(r.get("pc_addr", ""))
        if not a or a in census_addrs:
            continue
        census["functions"].append({"addr": "0x%08x" % a, "size": int_size(r, "pc_size") or 0})
    for fn in census["functions"]:
        if fn.get("thunk"):
            continue
        a = CD.norm(fn["addr"])
        if a in seen:
            continue
        seen.add(a)
        lv = live.get(a) or {}
        state = lv.get("state") or "UNKNOWN"
        covered = bool(lv) and state in CD.COVERED_STATES
        vendor = bool(lv) and LV.is_vendor(lv)   # rowed third-party bytes: not frontier work
        # Mass prefers the MEASURED ledger extent for ANY rowed function, not only covered/vendor ones.
        # IDENTIFIED is not in CD.COVERED_STATES, so the old predicate banded every open row by the census
        # entry-delta -- an upper bound, i.e. exactly the quantity this tool elsewhere calls "not a size".
        true = int_size(lv, "pc_size") if lv else None
        mass = true if true is not None else int(fn["size"])
        owner = (lv.get("owner") or "").strip() or os.path.basename(
            (lv.get("src") or "").strip()) or None
        rows.append({"addr": a, "size": int(fn["size"]), "mass": mass, "covered": covered,
                     "vendor": vendor,
                     "state": state, "row": lv, "owner": owner,
                     "backend": CD.norm_backend(lv.get("backend")),
                     "true_size": int_size(lv, "og_size") or int_size(lv, "pc_size"),
                     "og_size": (int_size(lv, "og_size") or int_size(lv, "pc_size")
                                 or int(fn["size"]))})
    band = [r for r in rows if CD.bucket(r["mass"]) == bucket]
    return rows, band, live


def src_marks():
    """Two DIFFERENT facts about a literal OG address mentioned in the source tree.

    defined  -- tools/check_dup_addr.harvest_src(): the address carries a DEFINITION marker in a
                src/**/*.cpp comment, i.e. somebody already reconstructed it there. A row that is
                still open in status.json but defined in src is a dedup/misattribution smell --
                audit by address before spending anything on it.
    declared -- the address sits on a line tagged `declared-only`: the header declaration is staged
                and the owning TU is open. That is the cheapest kind of target that exists.
    """
    import check_dup_addr as D
    defined = {}
    for a, files in D.harvest_src().items():
        defined[a.lower()] = sorted(files)
    declared = {}
    for tree in ("src", "include"):
        root = os.path.join(REPO, tree)
        for dirpath, _, names in os.walk(root):
            for n in names:
                if not n.endswith((".c", ".cpp", ".h", ".hpp", ".inl")):
                    continue
                fp = os.path.join(dirpath, n)
                try:
                    with open(fp, encoding="utf-8", errors="ignore") as fh:
                        for line in fh:
                            low = line.lower()
                            if "declared-only" not in low and "declared only" not in low:
                                continue
                            for m in ADDR_IN_TEXT.findall(line):
                                declared.setdefault(m.lower(), []).append(
                                    os.path.relpath(fp, REPO).replace(os.sep, "/"))
                except OSError:
                    continue
    return defined, declared


CAUTION_WORDS = ("reject", "do not", "do not re", "not worth", "floor", "park", "avoid", "trap",
                 "wrong-twin", "two-tick", "not byte", "don t", "not a quick win", "no match")
CAUTION_WINDOW = 220


def doc_cautions(addrs):
    """Per-address cautions written in the prose logs (docs/*.md), NOT on the status row.

    WHY: the reconstruction loop records per-candidate verdicts in its own narrative
    (`docs/ai/phaseb-class-recon-loop.md`: "0x004028b0 AddBrickToGrid -- byte-level bounding-box
    arithmetic ... a standing reject shape"), and status.json rows do not always carry that verdict
    forward. A row that looks pristine in the ledger can therefore already have been rejected on
    the body. This is a text cross-check, so it is deliberately ADVISORY: it demotes and quotes, it
    never deletes. Windows around the address are searched for reject vocabulary; the snippet is
    returned so a human can judge it in one read.
    """
    want = {}
    for a in addrs:
        for form in ("0x%08x" % a, "0x%08X" % a, "%08x" % a, "%08X" % a):
            want.setdefault(form.lower(), []).append(a)
    hits = {}
    roots = [os.path.join(REPO, "docs"), ]
    for root in roots:
        for dirpath, dirnames, names in os.walk(root):
            dirnames[:] = [d for d in dirnames if d not in ("reference", "_audit", "evidence")]
            for n in names:
                if not n.endswith(".md"):
                    continue
                fp = os.path.join(dirpath, n)
                relp = os.path.relpath(fp, REPO).replace(os.sep, "/")
                try:
                    with open(fp, encoding="utf-8", errors="ignore") as fh:
                        txt = fh.read()
                except OSError:
                    continue
                low = txt.lower()
                for form, aa in want.items():
                    at = low.find(form)
                    while at != -1:
                        line_start = txt.rfind("\n", 0, at) + 1
                        own_line = txt[line_start:txt.find("\n", at) if
                                        txt.find("\n", at) != -1 else len(txt)]
                        win = low[max(0, at - CAUTION_WINDOW):at + CAUTION_WINDOW]
                        # A ledger table row in a kickoff doc is data, not a verdict.
                        if own_line.lstrip().startswith("|"):
                            at = low.find(form, at + 1)
                            continue
                        if any(w in win for w in CAUTION_WORDS):
                            snip = " ".join(txt[max(0, at - 110):at + 300].split())
                            line_no = txt.count("\n", 0, at) + 1
                            for a in aa:
                                hits.setdefault(a, []).append(
                                    "%s:%d ...%s..." % (relp, line_no, snip[:300]))
                        at = low.find(form, at + 1)
    return {a: v[:2] for a, v in hits.items()}


def screens(band_rows):
    """Mechanical byte tells over the OG instruction stream (match_function_2's cached disasm)."""
    rec = [{"pc_addr": "0x%08x" % r["addr"], "pc_size": r["size"]} for r in band_rows]
    MW.annotate_fp(rec)
    MW.annotate_eobjtype(rec)
    MW.annotate_byval_ctor(rec)
    MW.annotate_seh(rec)
    return {int(x["pc_addr"], 16): x for x in rec}


def build(bucket, use_screens=True, use_src=True):
    """Assemble the sections. use_screens=False keeps it a pure ledger pass (no OG disasm)."""
    rows, band, live = universe(bucket)
    tu = tu_rollup(rows)
    open_rows = [r for r in band if not r["covered"]]
    floored_band = [r for r in band if r["state"] == CD.FLOOR_STATE]
    sc = screens(band) if use_screens else {}
    defined, declared = src_marks() if use_src else ({}, {})
    cautions = doc_cautions([r["addr"] for r in open_rows]) if use_src else {}
    rejected = {a & 0xFFFFFFFF for a in MW.REJECTED}

    _lo, _hi = band_bounds(bucket)
    targets, screened, floored, misband = [], [], [], []
    for r in open_rows:
        a, row = r["addr"], r["row"]
        s = sc.get(a, {})
        flags = []
        if s.get("eobjtype"):
            flags.append("eObjType-byval ctor (call 0x00401410)")
        if s.get("byval_ctor"):
            flags.append("by-value class temp in arg slot")
        if s.get("seh"):
            flags.append("SEH fs:[0] frame")
        annotations = []
        if s.get("fp_arith"):
            # An x87 COUNT predicts a floor class; it does not establish one. Demoted from a hide to
            # an annotation 2026-10-17 (hk-fix-worklist-divergent-owner-substring-screen). Measured
            # against the ledger the same day: 195 of its 2,076 byte-DONE rows carry x87 arithmetic
            # (max 42, at 0x00464d70) and 49 byte-DONE rows name a PS2-only compiland as owner, so
            # neither prediction has ever been a verdict.
            annotations.append("x87 arithmetic x%d -- floor-class PREDICTION, not a verdict"
                               % s["fp_arith"])
        is_floored, cls, hint = verdict(row)
        name = (row.get("ps2_name") or "").strip()
        owner = (row.get("owner") or "").strip()
        t = tu.get(owner, {})
        rec = {
            "pc_addr": "0x%08x" % a,
            "og_size": r["og_size"],
            "true_size": r["true_size"],
            "size_basis": "status" if r["true_size"] else "census-delta (upper bound)",
            # The census entry-delta is NOT a body length: a row whose measured size sits outside
            # the band is an entry-delta artifact, not recoverable medium mass (documented trap).
            "size_conflict": bool(r["true_size"]) and not (
                _lo <= r["true_size"] and (_hi is None or r["true_size"] <= _hi)),
            "census_mass": r["size"],
            "owner": owner or "(no owner row)",
            "ps2_name": name,
            "named": bool(name),
            "state": r["state"],
            "floor_class": cls,
            "class_hint": hint,
            "verdict": is_floored,
            "flags": flags,
            "annotations": annotations,
            "fp_arith": s.get("fp_arith"),
            "rejected_ledger": a in rejected,
            "defined_in": defined.get("0x%08x" % a) or [],
            "declared_in": declared.get("0x%08x" % a) or [],
            "tu_byte_fns": t.get("byte_fns", 0),
            "tu_byte_mass": t.get("byte_mass", 0),
            "tu_floor_mass": t.get("floor_mass", 0),
            "tu_backend": t.get("backend"),
            "tu_cohorts": t.get("cohorts") or [],
            "row_backend": (row.get("backend") or "").strip() or None,
            "flags_field": (row.get("flags") or "").strip() or None,
            "not_attempted": any(m in prose(row).lower() for m in NOT_ATTEMPTED),
            "src": (row.get("src") or "").strip() or None,
            "ps2_addr": (row.get("ps2_addr") or "").strip() or None,
            "doc_caution": cautions.get(a) or [],
        }
        # An ACTUAL comparison of the row's owner against the compiland LR2.MAP names for its own
        # oracle symbol. It replaced `any(token in string)` over MW.BAD_OWNER, whose token "render"
        # hit the word inside the CLASS name `cRenderer` and hid 12 already-named rows / 12,332 B;
        # the false-positive proof was 0x004c6fe0, owner `cRenderer (Shadows.cpp)`, MAP:15916
        # Shadows.cpp -- owner and oracle AGREE and the old screen still flagged it.
        # docs/evidence/_audit/scr1-screen-adjudication-2026-10-17.md
        odiv, onote = MW.owner_vs_map(owner, name)
        rec["owner_verdict"] = odiv
        rec["owner_note"] = onote
        if odiv == "DIVERGENT":
            flags.append("owner contradicts LR2.MAP: %s" % onote)
        else:
            # MATCH or UNDECIDABLE. UNDECIDABLE means the PC compiland is simply not attested: that
            # is the work to do, not a reason to hide the row.
            annotations.append("owner vs LR2.MAP %s -- %s" % (odiv, onote))
        if is_floored or a in rejected:
            floored.append(rec)
        elif rec["size_conflict"]:
            misband.append(rec)
        elif flags:
            screened.append(rec)
        elif r["vendor"]:
            # A VENDORED row is ledger bookkeeping for third-party bytes -- it must never be handed
            # to a matcher as an open target (spec 2026-10-16 W1, the TODO-2 partition site).
            flags.append("VENDORED row -- third-party bytes, never a matcher target")
            screened.append(rec)
        else:
            targets.append(rec)

    def rank(r):
        tu_good = 0 if (r["tu_byte_fns"] >= 3 and len(r["tu_cohorts"]) <= 1) else \
            1 if r["tu_byte_fns"] else 2 if r["tu_byte_fns"] == 0 and r["tu_floor_mass"] else 3
        staged = 0 if r["declared_in"] else (2 if r["defined_in"] else 1)
        return (0 if r["state"] == "IDENTIFIED" else 1, 0 if r["named"] else 1, tu_good,
                # Predictions rank a row lower instead of deleting it: an x87-heavy body first, then
                # a row whose PC compiland still needs an attestation run.
                0 if not r["fp_arith"] else 1,
                0 if r["owner_verdict"] == "MATCH" else 1,
                0 if not r["class_hint"] else 1, 0 if not r["doc_caution"] else 1,
                staged, 0 if r["not_attempted"] else 1, -r["og_size"])  # rank keys, left = primary

    targets.sort(key=rank)
    screened.sort(key=lambda r: (-r["og_size"],))
    floored.sort(key=lambda r: (r["floor_class"] or "zzz", -r["og_size"]))
    misband.sort(key=lambda r: (r["true_size"] or 0))
    return {"bucket": bucket, "band_fns": len(band), "open": open_rows, "band": band,
            "screens_ran": use_screens, "src_scan_ran": use_src,
            "floored_band": floored_band, "targets": targets, "screened": screened,
            "floored": floored, "misband": misband, "tu": tu, "headline": load(COVERAGE_JSON)["headline"],
            "bucket_row": _bucket_row(bucket)}


def _bucket_row(bucket):
    """Resolve a bucket row, failing USEFULLY. A bare IndexError here (v observed 2026-10-17) tells an
    agent nothing about the valid bucket names, so it re-guesses and burns a cycle."""
    rows = load(COVERAGE_JSON)["bucket_rows"]
    hit = [b for b in rows if b["bucket"] == bucket]
    if not hit:
        raise SystemExit("unknown --bucket %r. Valid buckets in %s: %s"
                         % (bucket, COVERAGE_JSON, ", ".join(sorted(b["bucket"] for b in rows))))
    if len(hit) > 1:
        raise SystemExit("ambiguous --bucket %r: %d matching rows" % (bucket, len(hit)))
    return hit[0]


def _band_guard(bucket, path):
    """Refuse to write a band's worklist into a file named for a DIFFERENT band. Observed 2026-10-17:
    docs/evidence/_audit/worklist-large-2026-10-17.md contained the medium(129-512) worklist, so any agent
    that opened the file whose name promised large targets was handed 129-512B functions."""
    base = os.path.basename(path).lower()
    words = ("leaf", "small", "medium", "large", "huge")
    want = bucket.split("(")[0].strip().lower()
    seen = [w for w in words if w in base]
    if seen and want not in seen:
        raise SystemExit("refusing to write bucket %r to %r: the filename names band %s. Use a path that "
                         "matches the bucket, or drop the band word from the filename."
                         % (bucket, path, "/".join(seen)))


def why(r, d_screens=True):
    bits = []
    bits.append(r["ps2_name"].split("(")[0] if r["named"]
                else "NO ORACLE NAME -- identify by .obj adjacency first")
    if r["tu_byte_fns"]:
        bits.append("owner TU already has %d byte-matched fns / %dB%s" % (
            r["tu_byte_fns"], r["tu_byte_mass"],
            " on backend %s" % r["tu_backend"] if r["tu_backend"] else ""))
    elif r["tu_floor_mass"]:
        bits.append("owner TU known but ZERO byte mass so far (%dB floored)" % r["tu_floor_mass"])
    else:
        bits.append("no covered neighbour in this owner -- TU/backend unproven")
    if r["class_hint"]:
        bits.append("prose HINTS a %s mechanism but records NO verdict -- verify on the body"
                    % r["class_hint"])
    if r["not_attempted"]:
        bits.append("row prose says NOT ATTEMPTED (no golden, no gate)")
    if d_screens:
        if r["fp_arith"]:
            bits.append("x87 arithmetic x%d PREDICTS an x87-fp floor and is not a verdict (195 "
                        "byte-DONE rows carry x87) -- the row stays on the ladder, ranked lower"
                        % r["fp_arith"])
        else:
            bits.append("screens clean (no x87 / SEH / by-value-temp / eObjType tell)")
        bits.append("owner vs LR2.MAP: %s -- %s" % (r["owner_verdict"], r["owner_note"]))
        if r["owner_verdict"] == "UNDECIDABLE":
            bits.append("needs a PC-compiland ATTESTATION run + tools/check_dup_addr.py first: "
                        "that is work to do, not a deferral ground")
    else:
        bits.append("screens NOT RUN -- body tells unchecked")
    if r["state"] == "UNKNOWN":
        bits.append("unrowed: needs a status.json IDENTIFIED row before implementation")
    if r["declared_in"]:
        bits.append("already staged declared-only in %s" % ", ".join(r["declared_in"][:2]))
    for c in r["doc_caution"][:1]:
        bits.append("PROSE CAUTION in the logs: %s" % c)
    if r["defined_in"]:
        bits.append("WARNING this address carries a DEFINITION marker in %s while the row is still "
                    "open -- audit by address (tools/check_dup_addr.py) before spending a run"
                    % ", ".join(r["defined_in"][:2]))
    if len(r["tu_cohorts"]) > 1:
        bits.append("MIXED-cohort owner TU (backend smell)")
    return "; ".join(bits) + "."


def short_name(r, width=52):
    n = r["ps2_name"].split("(")[0].strip()
    return n if len(n) <= width else n[:width - 1] + "..."


def report(d, top):
    h, br = d["headline"], d["bucket_row"]
    print("band %s: %d fns / %dB -- byte %d (%dB) | floored %d (%dB) | open %d "
          "(%dB census-delta, %dB best-known true size)"
          % (d["bucket"], d["band_fns"], br["b_mass"] + br["f_mass"] + br["r_mass"],
             br["b_fns"], br["b_mass"], br["f_fns"], br["f_mass"],
             len(d["open"]), br["r_mass"], sum(r["og_size"] for r in d["open"])))
    print("project: byte %.2f%% of mass, behavioral %.2f%%, %d fns open overall"
          % (h["byte_mass_pct"], h["behavioral_mass_pct"], h["remaining_fns"]))
    fmt = "%3s  %-11s %6s %-26s %-46s %-11s %-14s %-6s %s"
    head = fmt % ("#", "pc_addr", "size", "owner TU", "ps2_name", "state", "floor cls",
                  "TU be", "true")
    for title, rows in (("A  TARGETS", d["targets"][:top]),
                        ("B  SCREENED-OUT (advisory)", d["screened"][:top]),
                        ("C  FLOORED (do not re-open)", d["floored"][:top]),
                        ("D  WRONG-BAND (census entry-delta only)", d["misband"][:top])):
        allrows = {"A  TARGETS": d["targets"], "B  SCREENED-OUT (advisory)": d["screened"],
                   "C  FLOORED (do not re-open)": d["floored"],
                   "D  WRONG-BAND (census entry-delta only)": d["misband"]}[title]
        print("\n== %s (%d total in section)" % (title, len(allrows)))
        print(head)
        for i, r in enumerate(rows, 1):
            print(fmt % (i, r["pc_addr"], "0x%x" % r["og_size"], r["owner"][:26],
                         short_name(r), r["state"],
                         r["floor_class"] or ("~" + r["class_hint"] if r["class_hint"] else "-"),
                         r["tu_backend"] or "-",
                         ("0x%x" % r["true_size"]) if r["true_size"] else "census"))
        if title.startswith("B"):
            for r in rows:
                print("     %s  %s" % (r["pc_addr"], ", ".join(r["flags"])))
        if title.startswith("A"):
            # Section A rows carry no hide-worthy flag, but their PREDICTIONS must still be visible:
            # an annotation that is never printed is an annotation that is never read.
            for r in rows:
                if r["annotations"]:
                    print("     %s  %s" % (r["pc_addr"], "; ".join(r["annotations"])))
    print("\ncounts: targets %d | screened %d | wrong-band %d | floored-or-rejected %d | open %d"
          % (len(d["targets"]), len(d["screened"]), len(d["misband"]), len(d["floored"]),
             len(d["open"])))
    print("floored section by class:", Counter(r["floor_class"] or "unclassified"
                                               for r in d["floored"]).most_common())


MD_CAVEATS = """This is a **screening pass over JSON ledgers**, not a decompile. Every row comes from
`docs/evidence/_audit/coverage.json` (band + mass), `docs/evidence/_audit/status.json` (state, owner,
oracle name, recorded floor verdict) and `docs/evidence/_audit/function_census.json` (the universe),
plus the screens that MEASURE something: byte tells from `tools/medium_worklist.py`
(`call 0x00401410` eObjType-by-value ctor, construct-in-arg-slot by-value temps, SEH `fs:[0]` frames)
read out of `match_function_2.og_disasm_cached()`, and `medium_worklist.owner_vs_map()`, which
compares the row\'s `owner` with the compiland LR2.MAP names for the row\'s own oracle symbol.
PREDICTIONS ARE NOT SCREENS: an x87 arithmetic count and an unattested PC compiland annotate a row
and rank it lower inside section A, they never move it out of the ladder. The declared-only /
already-defined status of each address comes from `tools/check_dup_addr.harvest_src()` plus a scan of
`src/` and `include/`; and every address is re-read against the reject prose in the `docs/` logs.

**NOT checked** (each of these has killed a candidate before, and none of them is visible in a ledger):
the PC body itself, the PS2 twin body, argument/return forms, whether the oracle name is the right
twin or a sibling, vtable/MultiInheritance dispatch, inlining shape, and whether the owner
attribution (often neighbour-based) is right.

**Every top-list row still needs an evidence run before implementation.** Nothing here is an
identification. Sizes marked `census-delta` are entry-delta upper bounds (~1.58x true), so the mass
numbers are for ranking, not for accounting."""


def canon(cls_text):
    """Squash a recorded floor label into the taxonomy name.

    status.json `floor_class` fields are free text on many rows ("spill placement + per-clamp phi
    materialisation under pressure; backend-invariant"), which would shred the per-class table
    into one row each. Keyword-map them, keep short labels verbatim, collapse the rest.
    """
    if not cls_text:
        return "unclassified"
    low = str(cls_text).lower()
    for name, kws in list(CD.FLOOR_CLASSES) + EXTRA_CLASSES:
        if any(k in low for k in kws):
            return name
    label = str(cls_text).replace("|", "/")
    return label if len(label) <= 26 else "named floor (prose label on the row)"



def cls_cell(r):
    if r["floor_class"]:
        return "`%s`" % canon(r["floor_class"])
    if r["class_hint"]:
        return "%s (prose hint, NO verdict)" % r["class_hint"]
    return "none recorded"


def mass(rows):
    return sum(r["og_size"] for r in rows)


def md(d, top, path):
    _band_guard(d["bucket"], path)
    h, br = d["headline"], d["bucket_row"]
    named = [r for r in d["targets"] if r["named"]]
    L = []
    L.append("# %s reconstruction target worklist" % d["bucket"])
    L.append("")
    L.append("Regenerate: `python tools/worklist_mass.py --top 25 --bucket %s --md <path>`. "
             "Read-only over the ledgers: it compiles nothing, touches no Ghidra, and writes "
             "no status.json row." % d["bucket"])
    L.append("")
    L.append("**The band.** %d functions / %dB: %d byte-matched (%dB), %d floored (%dB), %d open "
             "(%dB census-delta, %dB best-known true size). Project-wide: %.2f%% of executable mass "
             "byte-matched, %.2f%% counting behavioural floors."
             % (d["band_fns"], br["b_mass"] + br["f_mass"] + br["r_mass"], br["b_fns"], br["b_mass"],
                br["f_fns"], br["f_mass"], br["r_fns"], br["r_mass"], mass(d["open"]),
                h["byte_mass_pct"], h["behavioral_mass_pct"]))
    L.append("")
    L.append(MD_CAVEATS)
    L.append("")
    L.append("## Screening arithmetic (the %d open rows of the band)" % len(d["open"]))
    L.append("")
    L.append("| section | rows | best-known bytes | what it means |")
    L.append("|---------|------|------------------|---------------|")
    L.append("| A targets | %d | %d | open, no floor verdict, nothing measured against it "
             "(predictions are annotated and ranked, not hidden) |"
             % (len(d["targets"]), mass(d["targets"])))
    L.append("| B measured screens | %d | %d | by-value class temp in arg slot / eObjType-by-value "
             "base ctor / SEH `fs:[0]` frame / VENDORED row / owner contradicts LR2.MAP -- a tell "
             "read off the OG bytes, not a proof |" % (len(d["screened"]), mass(d["screened"])))
    L.append("| C already floored | %d | %d | a verdict is written on the row, or it is in the "
             "`medium_worklist.REJECTED` ledger |" % (len(d["floored"]), mass(d["floored"])))
    L.append("| D wrong-band | %d | %d | census entry-delta only -- the measured body is outside "
             "129-512 |" % (len(d["misband"]), mass(d["misband"])))
    L.append("")
    # A PERCENTAGE NEEDS ONE BASIS. This ratio divided section A's BEST-KNOWN bytes by
    # `coverage.json r_mass`, which is the CENSUS ENTRY-DELTA basis -- different universe, so the
    # first run after the screen fix printed 101% (312,458 / 308,752). A number over 100 is the tell
    # that numerator and denominator were measured on different populations, so the denominator is
    # now the band's own best-known open bytes, and the partition is asserted instead of assumed.
    open_best = sum(r["og_size"] for r in d["open"])
    assert mass(d["targets"]) + mass(d["screened"]) + mass(d["floored"]) + mass(d["misband"]) \
        == open_best, ("sections A+B+C+D (%d) no longer partition the band's best-known open bytes "
                       "(%d)" % (mass(d["targets"]) + mass(d["screened"]) + mass(d["floored"])
                                 + mass(d["misband"]), open_best))
    L.append("Honest headline: **%d of the band\'s %d best-known open bytes (%.0f%%) sit in rows "
             "that are both un-attempted and free of any screen that MEASURES a problem**, and %d of "
             "the %d section-A rows carry an oracle name. Section A holds %dB and section B %dB, so "
             "the band\'s open mass is dominated by %s. (For scale, `coverage.json` puts this band\'s "
             "remaining mass at %dB on the CENSUS ENTRY-DELTA basis -- ~1.58x true, which is why it "
             "is not the denominator here.) Section-A rows may still carry PREDICTIONS -- an "
             "x87-heavy body, a PC compiland nobody has attested -- and those annotate and rank a row "
             "instead of hiding it: a predicted floor class is a hypothesis, and the ladder is where "
             "the measurement happens."
             % (mass(d["targets"]), open_best, mass(d["targets"]) * 100.0 / open_best,
                len(named), len(d["targets"]), mass(d["targets"]), mass(d["screened"]),
                "section A (nothing is measured against it)"
                if mass(d["targets"]) >= mass(d["screened"])
                else "section B (a measured byte tell)", br["r_mass"]))
    L.append("")
    L.append("## A. Top %d reconstruction targets" % min(top, len(d["targets"])))
    L.append("")
    L.append("Rank keys, in order: state (IDENTIFIED before unrowed) -> oracle name present -> "
             "owner TU already byte-matched inside one back-end cohort -> x87-clean before "
             "x87-bearing -> owner agrees with LR2.MAP before an unattested PC compiland -> no "
             "mechanism hint in the row prose -> header already staged declared-only -> no caution "
             "in the prose logs -> "
             "row prose says not attempted -> size descending. A row may still show `yes` in the log-"
             "caution column: the cross-read found reject-flavoured prose nearby, so it is quoted and "
             "demoted, not deleted. No row below carries a recorded floor verdict, an entry in the "
             "`medium_worklist.REJECTED` ledger, a screen that measures something, or a census-only "
             "size that contradicts its measured size.")
    L.append("")
    L.append("| # | pc_addr | og_size | owner TU | ps2_name (oracle) | state | floor class on row | "
             "TU byte fns / backend | log caution |")
    L.append("|---|---------|---------|----------|-------------------|-------|--------------------|"
             "-----------------------|-------------|")
    for i, r in enumerate(d["targets"][:top], 1):
        L.append("| %d | `%s` | 0x%x%s | %s | %s | %s | %s | %d / %s | %s |" % (
            i, r["pc_addr"], r["og_size"],
            "" if r["size_basis"].startswith("status") else " *(census-delta)*",
            r["owner"] or "-",
            "`%s`" % short_name(r, 60) if r["named"] else "*NO ORACLE NAME*",
            r["state"], cls_cell(r), r["tu_byte_fns"], r["tu_backend"] or "unpinned",
            "yes" if r["doc_caution"] else "-"))
    L.append("")
    L.append("### Why each was chosen")
    for i, r in enumerate(d["targets"][:top], 1):
        L.append("%d. `%s` 0x%x -- %s" % (i, r["pc_addr"], r["og_size"],
                                          why(r, d["screens_ran"])))
    L.append("")
    L.append("## B. Screened out by a measurement (advisory -- a tell is not a verdict)")
    L.append("")
    L.append("%d open rows in the band trip a screen that reads something real: the OG bytes "
             "(`call 0x00401410` eObjType-by-value base ctor, a construct-in-arg-slot by-value class "
             "temp, an SEH `fs:[0]` frame), the ledger (a VENDORED row of third-party bytes), or the "
             "oracle (`owner` names a compiland while LR2.MAP puts this row\'s own symbol in a "
             "different one). Listed largest-first; NOT excluded forever, excluded from the cheap "
             "queue. The byte screens come from `tools/medium_worklist.py` and were validated here "
             "against four banked eObjType-by-value-ctor floors (0x004bbf60, 0x0047efa0, "
             "0x00437970, 0x0043b4e0) -- all four fire. An x87 COUNT is NOT in this section: it is an "
             "annotation in section A." % len(d["screened"]))
    L.append("")
    L.append("| pc_addr | og_size | owner TU | ps2_name | state | screens tripped |")
    L.append("|---------|---------|----------|----------|-------|-----------------|")
    for r in d["screened"][:30]:
        L.append("| `%s` | 0x%x | %s | %s | %s | %s |" % (
            r["pc_addr"], r["og_size"], r["owner"] or "-",
            "`%s`" % short_name(r, 46) if r["named"] else "*none*", r["state"],
            ", ".join(r["flags"])))
    L.append("")
    L.append("## C. Already floored -- do not re-open")
    L.append("")
    L.append("%d open-in-band rows carry a verdict of their own or sit in the "
             "`medium_worklist.REJECTED` ledger. Separately, %d rows in this band are already banked "
             "REIMPLEMENTED floors holding %dB -- those are covered mass, not frontier, and are not "
             "listed individually here." % (len(d["floored"]), len(d["floored_band"]),
                                            sum(x["mass"] for x in d["floored_band"])))
    L.append("")
    cnt = Counter()
    for r in d["floored"]:
        cnt[canon(r["floor_class"]) if r["floor_class"] else ("REJECTED ledger" if r["rejected_ledger"]
                                 else "verdict marker, mechanism unnamed")] += 1
    for r in d["floored_band"]:
        cnt["[banked REIMPLEMENTED] " + canon(CD.floor_class(r["row"]))] += 1
    L.append("| floor class | rows |")
    L.append("|-------------|------|")
    for k, v in cnt.most_common():
        L.append("| %s | %d |" % (k, v))
    L.append("")
    L.append("### Rows named here (top %d by size)" % min(top, len(d["floored"])))
    L.append("")
    L.append("| pc_addr | og_size | owner TU | ps2_name | state | why it is floored |")
    L.append("|---------|---------|----------|----------|-------|-------------------|")
    for r in d["floored"][:top]:
        L.append("| `%s` | 0x%x | %s | %s | %s | %s |" % (
            r["pc_addr"], r["og_size"], r["owner"] or "-",
            "`%s`" % short_name(r, 46) if r["named"] else "*none*", r["state"],
            canon(r["floor_class"]) if r["floor_class"] else ("REJECTED ledger"
                                 if r["rejected_ledger"] else "verdict marker on the row")))
    L.append("")
    L.append("## D. Wrong-band artifacts (census entry-delta only, %d rows)" % len(d["misband"]))
    L.append("")
    L.append("The census `size` is an ENTRY DELTA, not a body length, so these rows sit in the "
             "%s band by census arithmetic while their measured `pc_size` says otherwise. They "
             "are not %s mass and must not be spent on. Smallest first:"
             % (d["bucket"], d["bucket"]))
    L.append("")
    L.append("| pc_addr | measured size | census delta | owner TU | ps2_name |")
    L.append("|---------|---------------|----------------|----------|----------|")
    for r in d["misband"][:20]:
        L.append("| `%s` | %s | %d | %s | %s |" % (
            r["pc_addr"], "0x%x" % r["true_size"] if r["true_size"] else "-",
            r["census_mass"], r["owner"] or "-",
            "`%s`" % short_name(r, 40) if r["named"] else "*none*"))
    L.append("")
    L.append("## Method and limits")
    L.append("")
    L.append("- Universe and mass convention copied from `tools/coverage_dashboard.py` so the band "
             "totals reproduce `coverage.json` `bucket_rows` exactly (TRUE bytes for covered rows, "
             "census entry-delta for the rest).")
    L.append("- A row counts as FLOORED when its own `match`/`notes`/`floor_class` prose names a "
             "mechanism (reg-alloc, x87-fp, loop-rotation, scheduling, frame-cascade, inline-budget, "
             "switch-table, const-materialization, eObjType-byval ctor, ...) or carries a verdict "
             "marker (`do not re-attempt`, `not byte-matchable`, `REJECT`, `wrong-twin`, ...). A "
             "mechanism word with no verdict is reported as a HINT and stays eligible, ranked lower.")
    L.append("- Every address in section A is also cross-read against the prose logs under `docs/` "
             "(the reconstruction loop keeps its per-candidate verdicts there, and status.json rows "
             "do not always carry them forward -- `0x004028b0 AddBrickToGrid` is rejected in "
             "`docs/ai/phaseb-class-recon-loop.md` while its row is silent). A hit quotes the prose "
             "and demotes the row; it never deletes it, because the cross-read is a text match, not "
             "a proof.")
    L.append("- The `call 0x00401410` eObjType-by-value ctor reject and the generalised "
             "construct-in-arg-slot by-value-temp tell are applied mechanically over the OG "
             "instruction stream, per row range.")
    L.append("- Owner attribution is taken from the ledger as-is and then COMPARED with the oracle: "
             "`medium_worklist.owner_vs_map()` asks LR2.MAP which compiland holds this row\'s own "
             "symbol (via `audit_src_spelling.oracle_found_in` / `compiland_of` / `kind_of`, with "
             "header-defined `multidef` symbols excluded because MAP placement there is linker chance) "
             "and returns MATCH, DIVERGENT or UNDECIDABLE. Only DIVERGENT -- owner and oracle "
             "naming different compilands for the same symbol -- screens the row. UNDECIDABLE means "
             "the owner field names no compiland (a vtable-slot placeholder, a prose note, empty) and "
             "is annotated, not hidden. Many rows were rowed by neighbour or rank-alignment "
             "heuristics, so the owner column is still a lead, not a fact.")
    L.append("- An x87 arithmetic count is an ANNOTATION and a rank key, never a screen. It predicts "
             "the `x87-fp` floor class; per `docs/ai/workflow.md` a floor class is a "
             "post-measurement verdict, and 195 of the ledger\'s byte-DONE rows carry x87 arithmetic "
             "(max 42), so the prediction has no business removing a row from the ladder.")
    L.append("- Tier 1 vs Tier 2 (AGENTS.md) is NOT decided here: it needs the body. Assume Tier 2 "
             "until the evidence run says otherwise.")
    L.append("- Not checked: PC body, PS2 twin body, arity/ret form, twin correctness, vtable/MI "
             "dispatch, inlining shape, and whether `tools/check_dup_addr.py` would call any of "
             "these a fold.")
    L.append("")
    with open(path, "w", encoding="utf-8") as fh:
        fh.write("\n".join(L) + "\n")
    print("wrote %s (%d target rows)" % (path, min(top, len(d["targets"]))))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bucket", default=DEFAULT_BUCKET)
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--md", help="write the worklist as markdown to this path")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--no-screens", action="store_true",
                    help="skip the OG disasm screens (ledger only)")
    ap.add_argument("--no-src-scan", action="store_true")
    a = ap.parse_args()
    d = build(a.bucket, use_screens=not a.no_screens, use_src=not a.no_src_scan)
    if a.json:
        print(json.dumps(d["targets"][:a.top], indent=1))
    else:
        report(d, a.top)
    if a.md:
        md(d, a.top, a.md)


if __name__ == "__main__":
    main()
