#!/usr/bin/env python
"""check_packet_form.py -- OBSERVABILITY-ONLY guard for packet byte-form (BOM / CR / TAB / non-ASCII).

FILED BY: hk-packet-form-guard-bom-cr-backlog (worker PacketForm, 2026-10-20).

WHY THIS EXISTS (measured, not inferred). Every dispatch brief states the packet FORM rule -- CR 0, no
BOM, no tabs, ASCII only, LF endings -- and NOTHING checked the existing corpus. Measured here with a
compile-free os.walk over the BYTES of docs/evidence/**/*.md, 2026-10-20, reproducing the queue item's
numbers exactly: 681 .md files, 94 begin with a UTF-8 BOM (ef bb bf), 266 carry at least one CR byte.
This run adds two metrics nobody had counted: 65 files carry a TAB, 141 carry a non-ASCII byte.

THE REAL HAZARD IS NOT TIDINESS, IT IS MIXED ENDINGS. Python text mode writes CRLF on Windows, so a
packet authored that way and later APPENDED to by LF code ends up half CRLF / half LF. A reader, a diff,
or any line-based tool then sees different content than a byte-based tool does -- and
check_packet_append_only counts bytes and lines and passes straight through it. `mixed` is therefore its
own metric: a packet whose CR COUNT never changes can still go from clean-CRLF to MIXED, and that fires.

THE ONE EXCEPTION, AND WHY IT IS NARROW (added 2026-10-20 by hk-fix-check-packet-form-mixed-regrowth-policy).
Measured live the same morning: a packet baselined [bom=1 crlf=152 nonascii=3] gained mixed=1 from a
COMPLIANT append -- the appended bytes were CR 0, TAB 0, non-ASCII 0, LF endings, and CR stayed exactly
152 -- purely because a CR-free LF tail now follows a PRE-EXISTING CRLF head. That author had three
options and two are forbidden: appending CRLF to match adds 150+ NEW CR bytes (the damage this guard
exists to stop), and rewriting the head to LF rewrites 13,078 bytes its author does not own, which is the
shrink/rewrite check_packet_append_only exists to catch. So for a file whose BASELINE already had
crlf > 0, a `mixed` increase is REPORTED (advisory row MIXED-HEAD, printed every run, rc unaffected) and
is NOT a finding. A file that was PURE of CRLF at baseline keeps the old rule and stays red: there,
mixed 0 -> 1 means CRLF was JUST introduced, and it fires alongside the `crlf` count that grew with it.
WHY `mixed` WAS THE ONLY METRIC THAT NEEDED THIS: every other metric is a COUNT compared against the
per-file high-water mark, so a legacy BOM / CR / TAB / non-ASCII value that did not GROW cannot fire
while one new byte of any of them does. `mixed` was the single boolean derived from two counts, and it
was the one place the legacy-vs-new distinction got lost. That distinction is the entire value of this
tool: 94 BOMs, 266 CR files and 188 already-mixed packets are LEGACY DEBT and stay non-gating, while NEW
damage -- including NEW damage inside an already-dirty packet -- stays gating. Nothing here is advisory
except that one row, and no evidence run can lower a gate: MIXED-HEAD is keyed on the BASELINE, which an
append-only run cannot write.

IT MODIFIES NO PACKET. That is the point of this file, and the trap in the queue item: stripping a BOM
removes 3 bytes and stripping CRLF removes one byte per line, so a "cleanup" pass would make
check_packet_append_only report CONTENT LOSS on up to 266 packets. One packet
(0041b0d0-cyesno-begin-LagrangeEvi-2026-10-19.md) is ALREADY exempt with reason "KNOWN DESTRUCTION" for a
real 34-line loss; 266 false shrink reports around it is exactly how the next genuine destruction gets
ignored. So this guard only LOOKS. Selftest arm H asserts it: the sha256 of every byte under the scanned
tree is identical before and after --update and --check.

WHY --check IS NOT RED ON DAY ONE. A guard that is red at install gets ignored; a guard that is red only
on NEW damage gets obeyed. So --check fails only on:
  NEW_DIRTY  a file with no baseline entry that ALREADY has a defect (a packet authored dirty after the
             snapshot)
  REGROWTH   a baselined file whose defect count went UP since the snapshot (CRLF appended into an LF
             packet, a BOM inserted by a re-save, tabs or non-ASCII added, clean-CRLF gone MIXED)
             THE ONE EXCEPTION: a `mixed` increase on a file whose BASELINE already had crlf > 0 prints as
             MIXED-HEAD and is NOT a finding (see THE ONE EXCEPTION above). No other metric on any file,
             dirty baseline or not, is exempt -- every count metric gates on INCREASE only.
The 94/266 backlog is printed every run as BACKLOG and is NOT a finding. The baseline is a high-water
mark per file per metric, exactly like packet_sizes.json keeps the largest size ever seen: --update
RAISES marks and never lowers one (lowering is how a defect gets laundered into the truth). --tighten is
the deliberate, printed act that lowers marks after an AUTHORISED normalisation, and it refuses a mass
lowering over --max-tighten without --force.

BOOTSTRAP IS ALSO A DELIBERATE ACT. --update refuses to baseline a dirty file unless --ack-dirty gives a
reason, which is stored in the baseline beside the mark. Without it, a dirty new packet could be
blessed by whoever wrote it with one no-argument command. The seed run of this guard carried exactly one
ack (the pre-existing 2026-10-20 backlog); anything after that is a decision with a name on it.

BASELINE PLACEMENT. Every sibling manifest lives in docs/evidence/_audit/. This one does NOT, because
this run's dispatch fences docs/evidence/** as unwritable (a full-pool byte gate is reading it); it
defaults to tools/_audit/packet_form_baseline.json and prints the path every run. Move it with
`--baseline docs/evidence/_audit/packet_form_baseline.json` once that tree is free, so guard baselines
stay in one place. Nothing here is hard-wired to the location.

Exit codes: 0 clean | 1 findings, refused act, or a fatal baseline/config error | 2 cannot read the tree.
Nothing is ever rewritten as a side effect of a check. --report never fails on form at all.
"""
import argparse
import hashlib
import json
import os
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_EVID = os.environ.get("LR2_EVIDENCE_DIR") or os.path.join(REPO, "docs", "evidence")
DEFAULT_BASELINE = os.environ.get("LR2_FORM_BASELINE") or os.path.join(
    REPO, "tools", "_audit", "packet_form_baseline.json")

SKIP_NAMES = ("_index.md",)          # precedent: check_packet_append_only skips it too
ASCII_BYTES = bytes(range(128))
BOM = b"\xef\xbb\xbf"
MAX_PRINT = 12

# A metric is a DEFECT when it is nonzero. `bytes` and `lf_lone` are context, never defects.
METRICS = ("bom", "crlf", "cr_bare", "mixed", "tab", "nonascii")
KEYS = ("bytes",) + METRICS + ("lf_lone",)


def _a(s):
    """Console-safe text: a filename holding a >0x7F byte must not kill the verdict line."""
    return str(s).encode("ascii", "backslashreplace").decode("ascii")


def packet_paths(root):
    out = []
    for dirpath, _dirs, files in os.walk(root):
        if "__pycache__" in dirpath:
            continue
        for f in sorted(files):
            if not f.endswith(".md") or f in SKIP_NAMES:
                continue
            out.append(os.path.relpath(os.path.join(dirpath, f), root).replace(os.sep, "/"))
    return sorted(out)


def measure_bytes(raw):
    cr = raw.count(b"\r")
    crlf = raw.count(b"\r\n")
    lf = raw.count(b"\n")
    return {"bytes": len(raw),
            "bom": 1 if raw.startswith(BOM) else 0,
            "crlf": crlf,
            "cr_bare": cr - crlf,
            "lf_lone": lf - crlf,
            "mixed": 1 if (crlf > 0 and (lf - crlf) > 0) else 0,
            "tab": raw.count(b"\t"),
            "nonascii": len(raw.translate(None, delete=ASCII_BYTES))}


def measure(path):
    """BYTES, never text mode: open() in text mode translates CRLF and hides the exact thing."""
    with open(path, "rb") as fh:
        return measure_bytes(fh.read())


def defects(m):
    return dict((k, m[k]) for k in METRICS if m.get(k))


def scan(root):
    files, unreadable = {}, []
    for rel in packet_paths(root):
        try:
            files[rel] = measure(os.path.join(root, rel))
        except OSError as e:
            unreadable.append((rel, e.__class__.__name__))
    return files, unreadable


def baseline_crlf(prev):
    """CRLF pairs the file ALREADY had when it was baselined -- the legacy-vs-new discriminator.

    A baseline with crlf > 0 means the packet has a CRLF head its author is FORBIDDEN to repair
    (append-only plus the no-shrink rule), so a compliant LF append necessarily makes the packet mixed
    and that is not the appending run's damage. A baseline with crlf == 0 was pure LF, so any CRLF now
    present -- and the mixed flag that comes with it -- was just introduced, and it gates.
    """
    return int(prev.get("crlf", 0) or 0)


def evaluate(files, base_files, max_stale, stale_scope=None):
    new_dirty, regrowth, mixed_head, stale, improved, clean_new = [], [], [], [], 0, 0
    for rel in sorted(files):
        m = files[rel]
        prev = base_files.get(rel)
        if prev is None:
            d = defects(m)
            if d:
                new_dirty.append((rel, m, d))
            else:
                clean_new += 1
            continue
        worse, head_mixed = {}, 0
        for k in METRICS:
            if m[k] <= int(prev.get(k, 0) or 0):
                continue
            if k == "mixed" and baseline_crlf(prev) > 0:
                head_mixed = 1
                continue
            worse[k] = m[k] - int(prev.get(k, 0) or 0)
        if head_mixed:
            mixed_head.append((rel, prev, m))
        if worse:
            regrowth.append((rel, prev, m, worse))
        elif any(m[k] < int(prev.get(k, 0) or 0) for k in METRICS):
            improved += 1
    # stale_scope (added 2026-10-21) is a "dir/" prefix or None. A run scoped with --evidence-dir can
    # only ever SEE the subtree it scanned, so baseline ids outside that subtree are not evidence that a
    # packet was deleted -- counting them produced a false STALE_BASELINE_OVERFLOW of 748 ids on every
    # scoped run. None keeps the whole-tree behaviour exactly as it was.
    for rel in sorted(base_files):
        if rel in files:
            continue
        if stale_scope and not rel.startswith(stale_scope):
            continue
        stale.append(rel)
    fatal = []
    if len(stale) > max_stale:
        fatal.append("STALE_BASELINE_OVERFLOW -- %d baseline id(s) point at files that no longer exist"
                     " (cap %d). A baseline that only ever grows is an allowlist; prune it with"
                     " --update --tighten." % (len(stale), max_stale))
    return {"new_dirty": new_dirty, "regrowth": regrowth, "mixed_head": mixed_head, "stale": stale,
            "improved": improved, "clean_new": clean_new, "fatal": fatal}


def backlog(files):
    b = dict((k, 0) for k in ("bom", "cr", "cr_bytes", "tab", "nonascii", "nonascii_text", "mixed"))
    for m in files.values():
        cr = m["crlf"] + m["cr_bare"]
        if m["bom"]:
            b["bom"] += 1
        # nonascii counts BYTES > 0x7F, which includes the 3 BOM bytes; this separates real text.
        if m["nonascii"] - (3 if m["bom"] else 0) > 0:
            b["nonascii_text"] += 1
        if cr:
            b["cr"] += 1
        b["cr_bytes"] += cr
        if m["tab"]:
            b["tab"] += 1
        if m["nonascii"]:
            b["nonascii"] += 1
        if m["mixed"]:
            b["mixed"] += 1
    return b


def load_baseline(path):
    if not os.path.exists(path):
        return None, ["NO BASELINE at %s -- run `python tools/check_packet_form.py --update --ack-dirty"
                      " <reason>` once. Refusing to read an unchecked corpus as green."
                      % _a(os.path.relpath(path, REPO))]
    try:
        obj = json.load(open(path, "r", encoding="utf-8"))
    except (ValueError, UnicodeDecodeError) as e:
        return None, ["UNREADABLE BASELINE at %s (%s) -- fail closed; do not delete it to make this pass"
                      % (_a(os.path.relpath(path, REPO)), e.__class__.__name__)]
    if not isinstance(obj, dict) or not isinstance(obj.get("files"), dict):
        return None, ["MALFORMED BASELINE at %s -- expected an object with a 'files' map"
                      % _a(os.path.relpath(path, REPO))]
    return obj, []


def build_baseline(files, old_files, tighten, ack_reason):
    merged, first_dirty = {}, []
    for rel in sorted(files):
        m = files[rel]
        base = old_files.get(rel)
        if base and not tighten:
            merged[rel] = dict((k, max(int(base.get(k, 0) or 0), int(m[k]))) for k in KEYS)
        else:
            merged[rel] = dict((k, int(m[k])) for k in KEYS)
        if base is None and defects(m):
            first_dirty.append(rel)
            merged[rel]["first_seen_dirty"] = 1
    doc = {"schema": 1,
           "written_at": time.strftime("%Y-%m-%d %H:%M:%S"),
           "written_by": "tools/check_packet_form.py --update",
           "note": "High-water FORM marks per packet (bom/crlf/cr_bare/mixed/tab/nonascii). --update"
                   " raises, never lowers; --tighten is the deliberate lowering act. This guard writes"
                   " no packet: normalising one is a separate act that must re-register the"
                   " append-only high-water marks in the same breath.",
           "files": merged}
    if ack_reason:
        doc["ack_dirty_reason"] = ack_reason
        doc["ack_dirty_at"] = doc["written_at"]
    return doc, first_dirty


def write_bytes(path, data):
    """Whole document in memory, temp file, os.replace. open(p,'w') truncates BEFORE validating."""
    tmp = path + ".tmp"
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC | os.O_BINARY, 0o644)
    try:
        os.write(fd, data)
        os.fsync(fd)
    finally:
        os.close(fd)
    os.replace(tmp, path)


def print_backlog(files, top):
    b = backlog(files)
    print("BACKLOG (counted for observability; a baselined backlog is NOT a finding):")
    print("  BOM %d file(s) | CR %d file(s) (%d CR bytes) | TAB %d | non-ASCII %d (%d beyond a BOM)"
          " | MIXED endings %d"
          % (b["bom"], b["cr"], b["cr_bytes"], b["tab"], b["nonascii"], b["nonascii_text"], b["mixed"]))
    if top > 0:
        worst = sorted(files.items(), key=lambda kv: (-(kv[1]["crlf"] + kv[1]["cr_bare"]), kv[0]))
        worst = [kv for kv in worst if (kv[1]["crlf"] + kv[1]["cr_bare"])][:top]
        if worst:
            print("  worst by CR:")
            for rel, m in worst:
                print("    %5d CR  %s%s%s" % (m["crlf"] + m["cr_bare"], _a(rel),
                                              "  [BOM]" if m["bom"] else "",
                                              "  [MIXED]" if m["mixed"] else ""))


def _fmt(d):
    return " ".join("%s=%d" % (k, d[k]) for k in METRICS if d.get(k))


def run(root, baseline_path, mode, update, tighten, force, ack_dirty, max_stale, max_tighten, top,
        baseline_root=None):
    if not os.path.isdir(root):
        print("VERDICT: FAIL -- evidence tree %s is not a directory (rc 2: cannot read the tree)" % _a(root))
        return 2
    files, unreadable = scan(root)
    # SCOPED-RUN KEYING (measured 2026-10-21 by the coordinator). Baseline ids are stored relative to the
    # DEFAULT evidence root, but scan() keys its marks relative to whatever root it was handed. So a run
    # scoped with --evidence-dir docs/evidence/<tu> matched NOTHING against the baseline: every id looked
    # stale (a false STALE_BASELINE_OVERFLOW), and regrowth-vs-baseline silently checked nothing -- a
    # scoped run that prints a confident VERDICT while measuring nothing is the vacuous-control failure
    # this project bans. Re-key every mark relative to the baseline's own root, and scope the stale set to
    # the subtree that was actually scanned.
    # The baseline's root is the root its ids are relative to. A run is SCOPED only when it scanned a
    # subtree INSIDE that root -- a caller that brings its own baseline (the selftest, or any subtree
    # baseline) keys marks to its own scan root and is deliberately left unscoped.
    broot = os.path.abspath(baseline_root or DEFAULT_EVID)
    aroot = os.path.abspath(root)
    try:
        inside = os.path.commonpath([aroot, broot]) == broot
    except ValueError:      # different drives on Windows
        inside = False
    scoped = inside and aroot != broot
    stale_scope = None
    if scoped:
        # Normalise to "/" the way packet_paths() keys the unscoped scan, or a Windows backslash key would
        # match no baseline id at all -- which is the same silent-nothing failure this fix exists to end.
        files = {os.path.relpath(os.path.join(aroot, rel), broot).replace(os.sep, "/"): m
                 for rel, m in files.items()}
        stale_scope = os.path.relpath(aroot, broot).replace(os.sep, "/") + "/"
    if not files:
        print("VERDICT: FAIL -- 0 packets found under %s: the guard cannot be exercised, so it refuses"
              " to report clean (rc 2)" % _a(root))
        return 2
    print("check_packet_form: %d packet(s) scanned under %s (skips %s)"
          % (len(files), _a(os.path.relpath(root, REPO)), ",".join(SKIP_NAMES)))
    if unreadable:
        print("  UNREADABLE (a finding, never skipped silently): %d" % len(unreadable))
        for rel, why in unreadable[:MAX_PRINT]:
            print("    %s  %s" % (_a(rel), why))
    if scoped and (update or tighten):
        # build_baseline() writes the merged dict from the SCANNED files only, so a scoped --update would
        # rewrite the baseline with just the subtree and silently DROP every other entry (748 -> ~15).
        # Refusing is cheaper than discovering that after the fact.
        print("REFUSING --update/--tighten from a SCOPED run: --evidence-dir %s scanned a subtree, and the"
              " baseline is whole-tree. Run --update without --evidence-dir." % _a(root))
        print("VERDICT: FAIL -- scoped write refused, baseline left UNCHANGED")
        return 1
    obj, fatal = load_baseline(baseline_path)
    print("baseline: %s" % _a(os.path.relpath(baseline_path, REPO)))
    base_files = (obj or {}).get("files", {})

    if mode == "report":
        # Report is observability, never a gate. A missing baseline is an ADVISORY here and still exits
        # 0; fail-closed belongs to --check, which is what a gate script runs.
        for f in fatal:
            print("  ADVISORY " + f)
        print_backlog(files, top)
        r = evaluate(files, base_files, max_stale, stale_scope)
        print("  baselined %d | never-seen %d (clean %d / dirty %d) | improved since snapshot %d"
              % (len(base_files), len(r["new_dirty"]) + r["clean_new"], r["clean_new"],
                 len(r["new_dirty"]), r["improved"]))
        print("  MIXED-HEAD since baseline, already-CRLF packets (advisory): %d" % len(r["mixed_head"]))
        print("VERDICT: PASS -- report mode is observability only and never gates (use --check for that)")
        return 0

    if fatal and not update:
        for f in fatal:
            print("  " + f)
        print_backlog(files, top)
        print("VERDICT: FAIL -- %s" % fatal[0].split(" -- ")[0])
        return 1
    r = evaluate(files, base_files, max_stale, stale_scope)
    print_backlog(files, top)
    print("  baselined %d | never-seen %d (clean %d / dirty %d) | improved since snapshot %d"
          % (len(base_files), len(r["new_dirty"]) + r["clean_new"], r["clean_new"],
             len(r["new_dirty"]), r["improved"]))

    if update or tighten:
        if tighten:
            n_lower = sum(1 for rel in files if rel in base_files
                          and any(int(files[rel][k]) < int(base_files[rel].get(k, 0) or 0)
                                  for k in METRICS))
            if n_lower > max_tighten and not force:
                print("REFUSING to tighten: %d mark(s) would come DOWN (cap --max-tighten %d). A mass"
                      " lowering IS a corpus normalisation: do it deliberately, re-registering the"
                      " append-only high-water marks in the same act, then pass --force."
                      % (n_lower, max_tighten))
                print("VERDICT: FAIL -- refusing to launder %d form mark(s)" % n_lower)
                return 1
            print("  TIGHTEN: lowering %d mark(s) to current (a deliberate act, printed here)" % n_lower)
        if r["new_dirty"] and not ack_dirty:
            print("REFUSING to baseline %d dirty packet(s): --update may not bless a defect. Fix the"
                  " packet (append-only, so a fix must not shrink it) or pass --ack-dirty with a reason,"
                  " which is then stored in the baseline beside the mark." % len(r["new_dirty"]))
            for rel, m, d in r["new_dirty"][:MAX_PRINT]:
                print("    %s  %s" % (_a(rel), _fmt(d)))
            print("VERDICT: FAIL -- --update refused; baseline left UNCHANGED")
            return 1
        doc, first_dirty = build_baseline(files, base_files, tighten, ack_dirty)
        text = json.dumps(doc, indent=1, sort_keys=True, ensure_ascii=True) + "\n"
        write_bytes(baseline_path, text.encode("ascii", "backslashreplace"))
        print("baseline %s -> %d entries (marks RAISED only%s)"
              % ("created" if obj is None else "updated", len(doc["files"]),
                 " / TIGHTENED" if tighten else ""))
        if first_dirty:
            print("  BASELINED-DIRTY (grandfathered by --ack-dirty, reason stored): %d" % len(first_dirty))
        if r["new_dirty"]:
            print("  NEW_DIRTY suppressed by this --update: %d. The next --check will NOT complain about"
                  " them; re-baselining is not a fix." % len(r["new_dirty"]))
        r["new_dirty"] = []

    for rel, m, d in r["new_dirty"][:MAX_PRINT]:
        print("  NEW_DIRTY  %s  %s" % (_a(rel), _fmt(d)))
    if len(r["new_dirty"]) > MAX_PRINT:
        print("    ... %d more" % (len(r["new_dirty"]) - MAX_PRINT))
    for rel, prev, m, worse in r["regrowth"][:MAX_PRINT]:
        print("  REGROWTH   %s  was [%s] -> now [%s]  (grew: %s)"
              % (_a(rel), _fmt(prev), _fmt(m), _fmt(worse)))
    if len(r["regrowth"]) > MAX_PRINT:
        print("    ... %d more" % (len(r["regrowth"]) - MAX_PRINT))
    if r["mixed_head"]:
        print("  MIXED-HEAD (advisory, NOT a finding): %d packet(s) whose BASELINE already had CRLF went"
              " mixed because a CR-free LF tail was appended after a pre-existing CRLF head. The CR count"
              " did not move and repairing that head is forbidden by append-only, so an LF append is the"
              " legal act; the row is printed because mixed endings remain real information for a reader."
              % len(r["mixed_head"]))
        for rel, prev, m in r["mixed_head"][:MAX_PRINT]:
            print("    %s  was [%s] -> now [%s]  (crlf %d -> %d: UNCHANGED head)"
                  % (_a(rel), _fmt(prev), _fmt(m), baseline_crlf(prev), m["crlf"]))
        if len(r["mixed_head"]) > MAX_PRINT:
            print("    ... %d more" % (len(r["mixed_head"]) - MAX_PRINT))
    if r["stale"]:
        print("  STALE (baseline id has no file -- advisory, prune with --update --tighten): %d"
              % len(r["stale"]))
        for rel in r["stale"][:4]:
            print("    %s" % _a(rel))
    for f in r["fatal"]:
        print("  FATAL " + f)
    if unreadable:
        print("VERDICT: FAIL -- %d packet(s) could not be read" % len(unreadable))
        return 1
    if r["fatal"]:
        print("VERDICT: FAIL -- the baseline needs pruning")
        return 1
    if r["new_dirty"] or r["regrowth"]:
        print("VERDICT: FAIL -- %d packet(s) newly authored dirty, %d packet(s) GREW a form defect since"
              " the baseline. The pre-existing BOM/CR backlog is NOT why this failed: the lines above"
              " are. Write packets CR-free, BOM-free, tab-free and ASCII; append with LF, and never"
              " 'repair' a pre-existing BOM/CRLF to do it -- that is the one thing an append-only run must"
              " NOT touch, which is why MIXED-HEAD rows above are advisory."
              % (len(r["new_dirty"]), len(r["regrowth"])))
        return 1
    print("VERDICT: PASS -- no packet acquired a BOM, CR, tab or non-ASCII byte since the baseline")
    return 0


DIRTY = BOM + b"alpha\r\nbeta\tgamma \xc3\xa9\r\n"
CLEAN = b"alpha\nbeta\n"
CRLFONLY = b"one\r\ntwo\r\n"
MIXEDNOW = b"one\r\ntwo\n"

# Legacy-vs-new fixtures, added by hk-fix-check-packet-form-mixed-regrowth-policy (2026-10-20).
# LEGACY_CRLF models the observed packet: a BOM and a CRLF body, NOT yet mixed. LEGACY_PLUS_LF is that
# same packet after the ONLY legal append -- LF endings, CR count unchanged -- which is what the guard
# wrongly called REGROWTH. LEGACY_PLUS_TEXT adds a NEW non-ASCII byte to the same legacy packet (new
# damage in a dirty file must still gate). LEGACY_PLUS_CRLF is forbidden option (a): NEW CR bytes.
# PURE_PLUS_CRLF is CRLF introduced into a packet that was PURE LF at baseline -- real damage, stays red.
LEGACY_CRLF = BOM + b"one\r\ntwo\r\n"
LEGACY_PLUS_LF = LEGACY_CRLF + b"tail\n"
LEGACY_PLUS_TEXT = LEGACY_CRLF + b"tail \xc3\xa9\n"
LEGACY_PLUS_CRLF = LEGACY_CRLF + b"tail\r\nmore\r\n"
PURE_PLUS_CRLF = CLEAN + b"tail\r\n"


def _w(path, data):
    if os.path.dirname(path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
    write_bytes(path, data)


def _tree_sha(root):
    h = hashlib.sha256()
    for dirpath, _d, files in os.walk(root):
        for f in sorted(files):
            p = os.path.join(dirpath, f)
            h.update(os.path.relpath(p, root).replace(os.sep, "/").encode("utf-8", "replace"))
            h.update(open(p, "rb").read())
    return h.hexdigest()


def selftest():
    """Every arm compares a measurement to a DECLARED literal, so an arm can actually go red."""
    import subprocess
    import tempfile
    import shutil

    tmp = tempfile.mkdtemp(prefix="packetform_selftest_")
    arms = []
    try:
        m = measure_bytes(DIRTY)
        arms.append(("A POSITIVE CONTROL: BOM+CR+TAB+non-ASCII fixture measures EVERY defect"
                     " (bom 1, crlf 2, cr_bare 0, mixed 0, tab 1, nonascii 5 -- and note the BOM's OWN"
                     " three bytes ef bb bf are themselves non-ASCII, so a BOM alone scores nonascii=3)",
                     {"bom": 1, "crlf": 2, "cr_bare": 0, "lf_lone": 0, "mixed": 0, "tab": 1,
                      "nonascii": 5},
                     dict((k, m[k]) for k in ("bom", "crlf", "cr_bare", "lf_lone", "mixed", "tab",
                                              "nonascii"))))
        arms.append(("B NEGATIVE CONTROL: a clean LF/ASCII file has ZERO defects",
                     {}, defects(measure_bytes(CLEAN))))
        arms.append(("C core: a dirty file with NO baseline entry -> NEW_DIRTY fires",
                     1, len(evaluate({"d.md": measure_bytes(DIRTY)}, {}, 25)["new_dirty"])))
        both = evaluate({"d.md": measure_bytes(DIRTY)}, {"d.md": measure_bytes(DIRTY)}, 25)
        arms.append(("D the SAME dirty file, baselined with its own counts -> zero findings, so the"
                     " 94/266 backlog cannot make --check red on day one",
                     [], both["new_dirty"] + both["regrowth"]))
        grew = dict(measure_bytes(CLEAN))
        grew["crlf"] += 1
        grew["bytes"] += 1
        arms.append(("E a baselined CLEAN packet that grew a CRLF -> REGROWTH names crlf",
                     ["crlf"], sorted(evaluate({"c.md": grew}, {"c.md": measure_bytes(CLEAN)},
                                               25)["regrowth"][0][3])))
        # Arm F RE-DECLARED 2026-10-20 by hk-fix-check-packet-form-mixed-regrowth-policy. Its ORIGINAL
        # expectation -- "mixed 0 -> 1 alone must fire" -- IS the false positive that item was filed for:
        # the baseline CRLFONLY has crlf > 0, so the CRLF head is legacy debt an append-only run may not
        # repair. The OBSERVATION stands (mixed moves even though the CR count never does); only the
        # GATE moved, to an advisory row. Arms U/W/Z below are firing controls, so this is not a neuter.
        def grew(res):
            """The metrics the FIRST regrowth row blames, or [] when nothing fired -- so a neutered
            guard reports CONTROL FAIL on an arm instead of crashing on an empty list."""
            return sorted(res["regrowth"][0][3]) if res["regrowth"] else []

        fnew = evaluate({"m.md": measure_bytes(LEGACY_PLUS_LF)}, {"m.md": measure_bytes(LEGACY_CRLF)}, 25)
        arms.append(("F CENTRAL HAZARD, RE-DECLARED: a CRLF packet appended to with LF -- the CR count is"
                     " UNCHANGED and mixed goes 0 -> 1. It is still REPORTED (mixed_head) but is NOT"
                     " REGROWTH, because the baseline already had crlf > 0 and repairing that head is"
                     " forbidden to an append-only run. [The original arm declared regrowth==['mixed']"
                     " here; that declared expectation WAS the false positive, reproduced live on"
                     " textbox/evidence-00438940-CopyOverText-2026-10-16.md.]",
                     ([], ["m.md"], []),
                     ([x[0] for x in fnew["regrowth"]], [x[0] for x in fnew["mixed_head"]],
                      [x[0] for x in fnew["new_dirty"]])))
        anew = evaluate({"p.md": measure_bytes(PURE_PLUS_CRLF)}, {"p.md": measure_bytes(CLEAN)}, 25)
        arms.append(("U CASE 1, FIRING CONTROL: a PURE-LF baseline that gained a CRLF still REGROWTHs, on"
                     " crlf AND mixed -- the legacy exemption applies ONLY to a baseline that already had"
                     " CRLF, and this arm goes red the moment the exemption is widened past that",
                     (["crlf", "mixed"], 0),
                     (grew(anew), len(anew["mixed_head"]))))
        bnew = evaluate({"fresh.md": measure_bytes(LEGACY_PLUS_LF)}, {}, 25)
        arms.append(("V THE EXEMPTION IS NOT REACHABLE BY AN EVIDENCE RUN: a fresh, NEVER-BASELINED mixed"
                     " packet is still NEW_DIRTY and still gates -- there is no legacy head to blame, so"
                     " writing a new packet with mixed endings is still a finding",
                     ["bom", "crlf", "mixed", "nonascii"], sorted(bnew["new_dirty"][0][2])))
        cnew = evaluate({"q.md": measure_bytes(LEGACY_PLUS_CRLF)}, {"q.md": measure_bytes(LEGACY_CRLF)}, 25)
        arms.append(("W CASE 3, FIRING CONTROL: the SAME already-CRLF baseline appended to WITH CRLF gains"
                     " NEW CR bytes -> REGROWTH names crlf. The exemption is for `mixed`, NOT for CRLF,"
                     " so option (a) stays red",
                     (["crlf"], []),
                     (grew(cnew), [x[0] for x in cnew["mixed_head"]])))
        d1 = evaluate({"n.md": measure_bytes(LEGACY_PLUS_TEXT)}, {"n.md": measure_bytes(LEGACY_CRLF)}, 25)
        d2 = evaluate({"b.md": measure_bytes(BOM + CLEAN)}, {"b.md": measure_bytes(CLEAN)}, 25)
        arms.append(("X AUDIT OF bom/nonascii AGAINST THE SAME LEGACY-VS-NEW RULE: a packet baselined"
                     " BOM+CRLF+3 non-ASCII bytes that grew NEW non-ASCII still REGROWTHs on nonascii, and"
                     " a baselined CLEAN packet that gained a BOM still REGROWTHs on bom (and on the 3"
                     " non-ASCII bytes a BOM is made of). Those metrics were already count-compared, so"
                     " they needed no change -- this arm is what proves no count metric got watered down",
                     (["nonascii"], ["bom", "nonascii"]),
                     (grew(d1), grew(d2))))
        better = dict(measure_bytes(DIRTY))
        better["crlf"], better["bytes"] = 0, len(DIRTY) - 2
        r = evaluate({"d.md": better}, {"d.md": measure_bytes(DIRTY)}, 25)
        arms.append(("G a baselined packet that got CLEANER is IMPROVED, never a finding",
                     (0, 1), (len(r["regrowth"]), r["improved"])))
        r2 = evaluate({"here.md": measure_bytes(CLEAN)}, {"gone.md": measure_bytes(CLEAN)}, 25)
        r3 = evaluate({"here.md": measure_bytes(CLEAN)}, {"gone.md": measure_bytes(CLEAN)}, 0)
        arms.append(("H a baseline id whose file is gone is advisory at cap 25, FATAL at cap 0",
                     (1, 0, 1), (len(r2["stale"]), len(r2["fatal"]), len(r3["fatal"]))))

        ev = os.path.join(tmp, "evidence")
        bl = os.path.join(tmp, "baseline.json")
        _w(os.path.join(ev, "sub", "clean-packet.md"), CLEAN)
        _w(os.path.join(ev, "dirty-new.md"), DIRTY)
        here = os.path.abspath(__file__)

        def cli(*extra):
            p = subprocess.run([sys.executable, here, "--evidence-dir", ev, "--baseline", bl]
                               + list(extra), capture_output=True, text=True)
            return p.returncode, (p.stdout or "") + (p.stderr or "")

        rc, out = cli("--check")
        arms.append(("I CLI fail-closed: no baseline file yet -> exit 1, never silently green",
                     (1, True), (rc, "NO BASELINE" in out)))
        rc, out = cli("--report")
        arms.append(("I2 --report is observability even with NO baseline at all -> exit 0 + PASS"
                     " (fail-closed belongs to the gate, not to the report)",
                     (0, True), (rc, "VERDICT: PASS" in out)))
        rc, out = cli("--update")
        arms.append(("J --update may not BLESS a defect: dirty new packet, no --ack-dirty -> exit 1 and"
                     " the baseline is still absent",
                     (1, True, False), (rc, "REFUSING to baseline" in out, os.path.exists(bl))))
        sha_before = _tree_sha(ev)
        rc, out = cli("--update", "--ack-dirty", "selftest seed")
        arms.append(("K --update --ack-dirty seeds the baseline -> exit 0 + VERDICT: PASS",
                     (0, True), (rc, "VERDICT: PASS" in out)))
        rc, out = cli("--check")
        arms.append(("L after the seed, the dirty backlog is grandfathered -> exit 0 + PASS"
                     " (the guard is not red on day one)",
                     (0, True), (rc, "VERDICT: PASS" in out)))
        arms.append(("M OBSERVABILITY-ONLY: the sha256 of every byte under the tree is identical before"
                     " and after --update/--check -- this guard writes NO packet",
                     sha_before, _tree_sha(ev)))
        _w(os.path.join(ev, "sub", "clean-packet.md"), MIXEDNOW)
        rc, out = cli("--check")
        arms.append(("N FIRING POSITIVE CONTROL, end to end: an LF packet that gained a CR since the"
                     " baseline -> exit 1 + REGROWTH + VERDICT: FAIL",
                     (1, True, True), (rc, "REGROWTH" in out, "VERDICT: FAIL" in out)))
        _w(os.path.join(ev, "sub", "clean-packet.md"), MIXEDNOW + b"\xc3\xa9 tail\n")
        rc, out = cli("--report")
        arms.append(("O --report never gates: the same damaged tree -> exit 0 + VERDICT: PASS",
                     (0, True), (rc, "VERDICT: PASS" in out)))
        _w(os.path.join(ev, "sub", "clean-packet.md"), CLEAN)
        rc, out = cli("--check")
        arms.append(("P the repaired packet passes again -> exit 0 (the guard does not stay stuck red)",
                     (0, True), (rc, "VERDICT: PASS" in out)))
        _w(os.path.join(ev, "sub", "clean-packet.md"), DIRTY)
        _w(os.path.join(ev, "dirty-new.md"), CLEAN)
        rc, out = cli("--check")
        arms.append(("Q the raise-only baseline is LOAD-BEARING: a packet whose marks still say dirty"
                     " but whose form is clean PASSES, while a packet that grew defects FAILS -> exit 1"
                     " with REGROWTH, not NEW_DIRTY",
                     (1, True, False), (rc, "REGROWTH" in out, "NEW_DIRTY" in out)))
        rc, out = cli("--update", "--tighten", "--max-tighten", "0")
        arms.append(("R a mass lowering is refused without --force -> exit 1 + REFUSING",
                     (1, True), (rc, "REFUSING to tighten" in out)))
        rc, out = cli("--update", "--tighten", "--max-tighten", "0", "--force")
        arms.append(("S --tighten --force comes down deliberately and prints TIGHTEN; the run still"
                     " reports the regrowth it SAW (exit 1) because lowering a mark must never launder"
                     " a finding away in the same breath -- arm T proves the NEXT run is clean",
                     (1, True), (rc, "TIGHTEN" in out)))
        rc, out = cli("--check")
        arms.append(("T after a deliberate --tighten the re-registered tree passes -> exit 0",
                     0, rc))

        # CASE 2 END TO END, in its own tree so it cannot disturb the ev/bl state machine above. This is
        # the exact shape of the live false positive: seed a BOM+CRLF packet, then append LF to it.
        ev2 = os.path.join(tmp, "evidence2")
        bl2 = os.path.join(tmp, "baseline2.json")
        _w(os.path.join(ev2, "legacy-crlf-packet.md"), LEGACY_CRLF)

        def cli2(*extra):
            p = subprocess.run([sys.executable, here, "--evidence-dir", ev2, "--baseline", bl2]
                               + list(extra), capture_output=True, text=True)
            return p.returncode, (p.stdout or "") + (p.stderr or "")

        rc, out = cli2("--update", "--ack-dirty", "selftest legacy-CRLF seed")
        rc, out = cli2("--check")
        arms.append(("Y0 seed sanity: the un-appended legacy BOM+CRLF packet passes -- a baselined legacy"
                     " head is not a finding on its own", 0, rc))
        _w(os.path.join(ev2, "legacy-crlf-packet.md"), LEGACY_PLUS_LF)
        rc, out = cli2("--check")
        arms.append(("Y CASE 2 END TO END (the observed false positive): a packet baselined BOM+CRLF gets"
                     " a COMPLIANT append -- CR 0, TAB 0, non-ASCII 0, LF endings, CR count UNCHANGED --"
                     " so mixed goes 0 -> 1. Must exit 0 + PASS, and the row must be REPORTED as"
                     " MIXED-HEAD rather than REGROWTH",
                     (0, True, False, True),
                     (rc, "VERDICT: PASS" in out, "REGROWTH" in out, "MIXED-HEAD" in out)))
        _w(os.path.join(ev2, "legacy-crlf-packet.md"), LEGACY_CRLF + b"more\r\n")
        rc, out = cli2("--check")
        arms.append(("Z CASE 3 END TO END, THE FIRING CONTROL: the same already-CRLF packet appended to"
                     " WITH CRLF gains NEW CR bytes -> exit 1 + REGROWTH + VERDICT: FAIL. If the mixed"
                     " exemption is ever widened into a blanket exemption for dirty packets, this arm goes"
                     " red and --check cannot be satisfied by an already-dirty packet at all",
                     (1, True, True), (rc, "REGROWTH" in out, "VERDICT: FAIL" in out)))

        # SCOPED RUNS (measured 2026-10-21 by the coordinator). --evidence-dir on a subtree used to match
        # NOTHING against a whole-tree baseline: every baseline id looked stale (a false
        # STALE_BASELINE_OVERFLOW, 748 ids on the real tree) and the REGROWTH check silently measured
        # nothing while still printing a VERDICT. Self-contained tree, so these arms cannot inherit state.
        ev2 = os.path.join(tmp, "evid2")
        bl2 = os.path.join(tmp, "baseline2.json")
        _w(os.path.join(ev2, "alpha", "grown.md"), CLEAN)
        _w(os.path.join(ev2, "beta", "other.md"), CLEAN)
        _seed = {"schema": 1, "files": {"alpha/grown.md": dict((k, 0) for k in KEYS),
                                        "beta/other.md": dict((k, 0) for k in KEYS)}}
        _w(bl2, json.dumps(_seed).encode("ascii"))
        bl2_bytes = open(bl2, "rb").read()

        def cli2(root, *extra):
            q = subprocess.run([sys.executable, here, "--evidence-dir", root, "--baseline", bl2,
                                "--baseline-root", ev2] + list(extra), capture_output=True, text=True)
            return q.returncode, (q.stdout or "") + (q.stderr or "")

        _w(os.path.join(ev2, "alpha", "grown.md"), MIXEDNOW)      # gained CR since the seed
        rc, out = cli2(os.path.join(ev2, "alpha"), "--check", "--max-stale", "0")
        arms.append(("SC1 SCOPED FIRING CONTROL: a packet that gained CR INSIDE the subtree is matched"
                     " against the whole-tree baseline -> exit 1 + REGROWTH + FAIL (before the keying fix"
                     " a scoped run could not fire at all)",
                     (1, True, True), (rc, "REGROWTH" in out, "VERDICT: FAIL" in out)))
        arms.append(("SC2 the SAME scoped run must NOT call the out-of-scope baseline id stale, even at"
                     " --max-stale 0: a subtree scan cannot see that file, so it is not evidence of a"
                     " deleted packet (this is the false overflow every scoped run used to hit)",
                     False, "STALE_BASELINE_OVERFLOW" in out))
        os.remove(os.path.join(ev2, "alpha", "grown.md"))         # deleted INSIDE the scope now
        _w(os.path.join(ev2, "alpha", "keeper.md"), CLEAN)        # keeps the subtree non-empty
        rc, out = cli2(os.path.join(ev2, "alpha"), "--check", "--max-stale", "0")
        arms.append(("SC3 THE OTHER DIRECTION: a baseline id deleted INSIDE the scanned subtree still"
                     " fires STALE_BASELINE_OVERFLOW at --max-stale 0 -- scoping narrows the stale set,"
                     " it does not disable it",
                     (1, True), (rc, "STALE_BASELINE_OVERFLOW" in out)))
        rc, out = cli2(os.path.join(ev2, "alpha"), "--update", "--ack-dirty", "selftest scoped write")
        arms.append(("SC4 scoped --update is REFUSED: build_baseline() merges only what was scanned, so a"
                     " subtree --update would silently DROP every other baseline entry -> exit 1 and the"
                     " baseline bytes are UNCHANGED",
                     (1, True), (rc, open(bl2, "rb").read() == bl2_bytes)))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    bad = 0
    for name, expect, got in arms:
        ok = (expect == got)
        print("CONTROL %s: %s   [expected %r, measured %r]"
              % ("PASS" if ok else "FAIL", name, expect, got))
        bad += 0 if ok else 1
    print("SELFTEST: %s (%d/%d arms behaved as declared)"
          % ("OK" if not bad else "FAILED", len(arms) - bad, len(arms)))
    return 0 if not bad else 1


def main():
    ap = argparse.ArgumentParser(description="Read-only packet byte-form guard (BOM/CR/TAB/non-ASCII).")
    ap.add_argument("--check", action="store_true", help="gate on NEW dirty / GROWN packets only (default)")
    ap.add_argument("--report", action="store_true", help="observability only, never fails on form")
    ap.add_argument("--update", action="store_true", help="write the baseline; raises marks, never lowers")
    ap.add_argument("--tighten", action="store_true", help="deliberate: lower marks to current")
    ap.add_argument("--force", action="store_true", help="with --tighten, allow lowering over --max-tighten")
    ap.add_argument("--ack-dirty", help=("reason for baselining a file that is ALREADY dirty; required by --update when"
                       " a never-seen packet has a defect; it is stored in the baseline beside the mark"))
    ap.add_argument("--max-stale", type=int, default=25,
                    help="baseline ids with no file before FAIL (default 25)")
    ap.add_argument("--max-tighten", type=int, default=400,
                    help="marks one --tighten may lower without --force (default 400)")
    ap.add_argument("--top", type=int, default=5, help="worst-by-CR rows to print (0 to suppress)")
    ap.add_argument("--evidence-dir", default=DEFAULT_EVID)
    ap.add_argument("--baseline-root", default=DEFAULT_EVID,
                    help=("the directory the baseline's ids are relative to (default: the evidence root)."
                          " Pass it when the baseline was written against a different root; a scan of a"
                          " subtree INSIDE this root is treated as scoped and its marks are re-keyed."))
    ap.add_argument("--baseline", default=DEFAULT_BASELINE)
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    return run(a.evidence_dir, a.baseline, "report" if a.report else "check", a.update, a.tighten,
               a.force, a.ack_dirty, a.max_stale, a.max_tighten, a.top, a.baseline_root)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except SystemExit:
        raise
    except Exception as e:
        print("VERDICT: FAIL -- check_packet_form crashed: %s: %s (a tool bug, not a packet finding;"
              " report it, do not delete the baseline)" % (e.__class__.__name__, e))
        sys.exit(1)
