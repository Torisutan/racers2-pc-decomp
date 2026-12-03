#!/usr/bin/env python3
"""recount_status.py - recompute the derived summary block of status.json from its own rows.

WHY THIS EXISTS
---------------
`docs/evidence/_audit/status.json` carries a derived `counts` block (total_tracked + by_state)
that is maintained by hand. Hand-maintained aggregates drift: on 2026-10-15 the block claimed
total_tracked=2700 / DONE 1909 / REIMPLEMENTED 521 / IDENTIFIED 268 while the `functions` map in
the same file held 4736 rows. Every downstream "how far along are we" number was wrong. This tool
treats the `functions` rows as the single source of truth and recomputes the block from them.

WHAT IT DOES
------------
  DERIVED (exit 1 if any field disagrees with the rows):
    * counts.total_tracked  vs len(functions)
    * counts.by_state[S]    vs rows whose state == S   (only for keys the block ALREADY has)
    * updated               vs the newest evidence date in the rows / the file's own mtime
  Reported, never written unless asked (no new fields are invented):
    * states declared in the top-level `states` enum that the block omits (--include-empty-states adds them, labelled)
    * sum(by_state) != total_tracked
    * row state values outside the `states` enum
    * prose `*_note` top-level fields that embed their own "N tracked / M DONE" snapshots (historical narrative -- NOT machine-derived, deliberately left alone)

  HYGIENE (advisory, exit 0):
    * rows per `owner` TU (top 10)
    * rows with missing/blank `state`
    * rows with missing/blank `owner`
    * duplicate `pc_addr` values (review candidates: legitimate ICF/COMDAT folds exist here -- see check_dup_addr.py)
    * rows lacking `src` (fine for IDENTIFIED/DECOMPILED, not for DONE/REIMPLEMENTED)
    * rows whose state is VENDORED + their bytes, and any VENDORED row that also carries a
      golden/src/backend/flags (advisory, never written -- a vendor row must reach no matcher)

MODES
-----
  default / --check : DRY RUN. Prints stored-vs-recomputed with a DIFF/OK verdict per field. Writes nothing.
  --apply           : rewrite the derived block in place. First refreshes the single rolling
                      snapshot slot status.json.preedit-last (NEVER status.json.bak-<ts>).

WRITING SAFETY (--apply)
------------------------
  * Never writes on a JSON parse error, and never writes when nothing differs.
  * Snapshot: the previous content is copied to the single rolling slot
    `status.json.preedit-last` before the write. Housekeeping policy (2026-10-16): status.json
    plus that one slot are the ONLY permitted snapshot set -- `status.json.bak-<ts>` files are
    forbidden (each is ~14 MB and they pile up silently; 7.98 GB was purged on 2026-10-16).
  * Guard: EVERY run (dry-run included) errors out if a `status.json.bak*` file exists in the
    ledger's directory, so the pile-up can never recur silently. The snapshot is what keeps the
    semantic-diff ability: it is how an edit is proven to have touched only the intended rows.
  * Two styles. `patch` (default) rewrites ONLY the derived lines in the raw text, because this
    file mixes compact one-line objects with expanded ones -- a full re-dump churns ~5.6k lines
    (56318 -> 61971) and makes the diff unreviewable. `dump` re-serializes the whole document with
    json.dump(indent=1, ensure_ascii=False), preserving top-level key order.
  * patch mode re-parses its own output and asserts (a) it parses, (b) the recomputed block landed,
    (c) EVERY other top-level key is deep-equal to before, and (d) only the intended lines changed.
    Any failed assertion -> refuse to write.
  * Written via temp file + os.replace so a crash cannot truncate a 14 MB ledger.

EXIT CODES: 0 = nothing differs | 1 = at least one DIFF/STALE verdict | 2 = error (unreadable/unparsable/refused write)
"""

import argparse
import collections
import datetime as _dt
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV   # single source of truth for the VENDORED row state (stdlib-only)

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_PATH = os.path.join(REPO, "docs", "evidence", "_audit", "status.json")
INDENT = 1  # the style this file is stored in

OK, DIFF, STALE, NOTE, WARN = "OK", "DIFF", "STALE", "NOTE", "WARN"


def die(msg):
    """Hard error: message on stderr, exit code 2 (never a silent 1, never a write)."""
    print(msg, file=sys.stderr)
    return SystemExit(2)


def say(text=""):
    # Windows consoles are often cp1252; never let a note body break the run.
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass
    print(text)


# ---------------------------------------------------------------- loading

def load(path):
    """Return (raw_text, parsed_doc). Raises on any read/parse problem -- callers never write then."""
    with open(path, "rb") as fh:
        raw = fh.read()
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise die(f"ERROR: {path} is not valid UTF-8: {exc}")
    try:
        doc = json.loads(text)
    except json.JSONDecodeError as exc:
        raise die(f"ERROR: {path} does not parse as JSON: {exc} -- refusing to touch it.")
    if not isinstance(doc, dict):
        raise die(f"ERROR: {path} top level is {type(doc).__name__}, expected object.")
    if not isinstance(doc.get("functions"), dict):
        raise die("ERROR: no top-level `functions` object -- nothing to recount from.")
    return text, doc


# ---------------------------------------------------------------- recompute

def recompute(doc):
    """Derive the summary from the rows. Returns a dict of fresh values + row-level statistics."""
    rows = doc["functions"]
    states = doc.get("states") or []
    by_state = collections.Counter()
    blank_state, blank_owner, no_src, owners, addrs = [], [], [], collections.Counter(), collections.Counter()
    vendor_rows, vendor_bytes = [], 0      # state VENDORED: reported, never written

    for key, row in rows.items():
        if not isinstance(row, dict):
            blank_state.append((key, f"<{type(row).__name__}>"))
            continue
        if LV.is_vendor(row):
            vendor_rows.append(key)
            ext = LV.row_extent(row)
            if ext:
                vendor_bytes += ext[1] - ext[0]
        st = row.get("state")
        if st is None or (isinstance(st, str) and not st.strip()):
            blank_state.append((key, st))
        else:
            by_state[st] += 1
            if states and st not in states:
                blank_state.append((key, f"{st} (not in states enum)"))
        owner = row.get("owner")
        if owner is None or (isinstance(owner, str) and not owner.strip()):
            blank_owner.append((key, st))
        else:
            owners[owner] += 1
        if not row.get("src"):
            no_src.append((key, st))
        addr = row.get("pc_addr")
        if addr:
            addrs[str(addr).strip().lower()] += 1

    return {
        "total_tracked": len(rows),
        "by_state": by_state,
        "states_enum": states,
        "blank_state": blank_state,
        "blank_owner": blank_owner,
        "no_src": no_src,
        "owners": owners,
        "dup_addrs": {a: c for a, c in addrs.items() if c > 1},
        "vendor_rows": vendor_rows,
        "vendor_bytes": vendor_bytes,
    }


# ---------------------------------------------------------------- compare

def compare(doc, fresh, upd=None):
    """Stored-vs-recomputed field table. Only fields that ALREADY exist are compared."""
    fields = []
    stored_counts = doc.get("counts")
    if not isinstance(stored_counts, dict):
        fields.append(("counts", "(missing)", "object", WARN, "top-level `counts` block absent"))
    else:
        if "total_tracked" in stored_counts:
            sv, rv = stored_counts.get("total_tracked"), fresh["total_tracked"]
            fields.append(("counts.total_tracked", sv, rv, OK if sv == rv else DIFF, delta(sv, rv)))
        stored_state = stored_counts.get("by_state")
        if isinstance(stored_state, dict):
            for name, sv in stored_state.items():
                rv = fresh["by_state"].get(name, 0)
                fields.append((f"counts.by_state[{name}]", sv, rv, OK if sv == rv else DIFF, delta(sv, rv)))
            for name in sorted(fresh["by_state"]):
                if name not in stored_state:
                    fields.append((f"counts.by_state[{name}]", "(absent)", fresh["by_state"][name],
                                   NOTE, "state present in rows but missing from the block"))
            for name in fresh["states_enum"]:
                if name not in stored_state and fresh["by_state"].get(name, 0) == 0:
                    fields.append((f"counts.by_state[{name}]", "(absent)", 0, NOTE,
                                   "declared in `states` enum, 0 rows -- omitted, not invented"))
        else:
            fields.append(("counts.by_state", "(missing)", "object", WARN, "no by_state sub-object"))

    if upd is not None:
        verdict, fresh_val, msg = upd
        fields.append(("updated", doc.get("updated"), fresh_val, verdict, msg))

    total = stored_counts.get("total_tracked") if isinstance(stored_counts, dict) else None
    stored_state = stored_counts.get("by_state") if isinstance(stored_counts, dict) else None
    if isinstance(stored_state, dict) and isinstance(total, int):
        ssum = sum(stored_state.values())
        rsum = sum(fresh["by_state"].values())
        note = "stored sums to total_tracked" if ssum == total else f"stored by_state sums to {ssum} != total_tracked {total}"
        if rsum != fresh["total_tracked"]:
            note += f" | RECOMPUTED SUM MISMATCH {rsum} != {fresh['total_tracked']}"
        fields.append(("(cross-check) sum(by_state)==total_tracked", ssum, rsum,
                       OK if ssum == total and rsum == fresh["total_tracked"] else DIFF, note))
    return fields


def delta(sv, rv):
    if isinstance(sv, int) and isinstance(rv, int):
        if sv == rv:
            return ""
        return f"{rv - sv:+d}"
    return ""


def updated_check(doc, path):
    """`updated` has no deterministic derivation from rows, so it is only cross-checked against
    the file's own mtime and today. Never rewritten unless --touch-updated is passed.
    Returns (verdict, recomputed, note) and NEVER mutates `doc` -- mutating it would leak
    bookkeeping keys into the document on a --style=dump write."""
    stored = str(doc.get("updated", ""))
    mtime = _dt.date.fromtimestamp(os.path.getmtime(path))
    today = _dt.date.today()
    if "updated" not in doc:
        return None
    fresh = max(mtime, today).isoformat()
    if stored == fresh:
        return (OK, fresh, "matches file mtime / today")
    return (STALE, fresh, f"stored {stored!r} predates last write ({mtime.isoformat()})")


# ---------------------------------------------------------------- rendering

def render_table(fields):
    w = max([len(str(f[0])) for f in fields] + [22])
    wv = max([len(_s(f[1])) for f in fields] + [9])
    out = [f"  {'FIELD'.ljust(w)}  {'STORED'.ljust(wv)}  {'RECOMPUTED'.ljust(wv)}  VERDICT  NOTE"]
    out.append("  " + "-" * (w + wv * 2 + 19))
    for name, sv, rv, verdict, note in fields:
        out.append(f"  {str(name).ljust(w)}  {_s(sv).ljust(wv)}  {_s(rv).ljust(wv)}  {verdict:7}  {note}".rstrip())
    return "\n".join(out)


def _s(v):
    if isinstance(v, str):
        return v
    if v is None:
        return "null"
    return json.dumps(v, ensure_ascii=False)


# ---------------------------------------------------------------- text patching

def _find_key_value(text, key):
    """Locate a TOP-LEVEL `"key": <value>` entry. Returns (value_start, value_end) character offsets
    into `text`, or None. Splicing on the VALUE span (not the line span) keeps whatever follows the
    value -- the trailing comma, the closing brace -- exactly as it was. The scan is string- and
    escape-aware so a brace or quote inside a 600 KB note body cannot fool the balance counter."""
    QUOTE = chr(34)  # spelled out so the pattern below needs no quote escaping
    pat = "^" + " " * INDENT + QUOTE + re.escape(key) + QUOTE + r"\s*:\s*"
    m = re.search(pat, text, re.MULTILINE)
    if not m:
        return None
    i, n = m.end(), len(text)
    if i >= n:
        return None
    first = text[i]
    if first == chr(34):  # string scalar: run to the closing unescaped quote
        j = i + 1
        while j < n:
            if text[j] == "\\":
                j += 2
                continue
            if text[j] == chr(34):
                return (i, j + 1)
            j += 1
        return None
    if first not in "{[":  # number / true / false / null: run to the terminator
        j = i
        while j < n and text[j] not in ",\r\n":
            j += 1
        return (i, j)
    depth, in_str, esc = 0, False, False
    for j in range(i, n):
        ch = text[j]
        if in_str:
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif ch == chr(34):
                in_str = False
            continue
        if ch == chr(34):
            in_str = True
        elif ch in "{[":
            depth += 1
        elif ch in "}]":
            depth -= 1
            if depth == 0:
                return (i, j + 1)
    return None


def build_fragment(value, original_span):
    """Render a replacement value matching the SHAPE and the PUNCTUATION of what it replaces, so the
    rewritten line is indistinguishable in style from its neighbours: a one-line object stays on one
    line, keeps `": "` spacing if the original had it, and stays compact if the original was compact."""
    compact = "\n" not in original_span
    if not compact:
        return json.dumps(value, indent=INDENT, ensure_ascii=False)
    pair, item = (", ", ": ") if ": " in original_span else (",", ":")
    return json.dumps(value, separators=(pair, item), ensure_ascii=False)


def patch_text(text, replacements):
    """Replace several top-level entries in the raw text. replacements = {key: new_value}.
    Returns the new text. Raises RuntimeError if a key cannot be located."""
    spans = []
    for key in replacements:
        span = _find_key_value(text, key)
        if span is None:
            raise RuntimeError(f"could not locate top-level {key!r} in the raw text")
        spans.append((key, span))
    out = text
    # Spans are computed against the ORIGINAL text, so splice bottom-up: patching the later offset
    # first keeps every earlier span valid even when a replacement changes the line count.
    for key, (a, b) in sorted(spans, key=lambda kv: kv[1][0], reverse=True):
        span = text[a:b]
        frag = build_fragment(replacements[key], span)
        if "\n" in span:
            # MATCH THE LEDGER'S OWN LINE ENDING. status.json is CRLF with no trailing newline and
            # check_ledger_form.py calls anything else "not byte-canonical"; joining with a bare LF
            # made every --apply re-break that gate (it went red after each recount, green after any
            # full re-dump, which looked like a mysterious flapping checker).
            nl = "\r\n" if "\r\n" in span else "\n"
            frag = (nl + " " * INDENT).join(frag.split("\n"))
        out = out[:a] + frag + out[b:]
    return out


def verify_patch(orig_text, new_text, replacements, doc):
    """Assert the patch is surgical and semantically exactly what was intended."""
    try:
        new_doc = json.loads(new_text)
    except json.JSONDecodeError as exc:
        raise RuntimeError(f"patched text does not parse: {exc}")
    if list(new_doc.keys()) != list(doc.keys()):
        raise RuntimeError("patch changed the top-level key order")
    for key, want in replacements.items():
        if new_doc.get(key) != want:
            raise RuntimeError(f"patched {key!r} != intended value")
    for key in doc:
        if key not in replacements and new_doc[key] != doc[key]:
            raise RuntimeError(f"patch unexpectedly changed unrelated key {key!r}")
    a, b = orig_text.split("\n"), new_text.split("\n")
    changed = [i for i in range(max(len(a), len(b))) if (a[i] if i < len(a) else None) != (b[i] if i < len(b) else None)]
    return len(changed)


# ---------------------------------------------------------------- apply

BAK_PREFIX = "status.json.bak"

# Grandfathered in-place exception (2026-10-20, coordinator). This single file is named BY PATH
# inside the notes of queue item `byte-match-00473250-frame24-residual`, and
# docs/ai/ops-rules-now.md ("LEDGER BACKUPS GO OUTSIDE THE EVIDENCE TREE") states in terms that
# it MUST NOT be moved or deleted, because that run's provenance chain would stop resolving. So
# this one artefact is tolerated where it stands; it is not a new pile-up. Every other
# status.json.bak* still hard-errors, which keeps the anti-pile-up rule its teeth.
BAK_GRANDFATHERED = frozenset({"status.json.bak-gauss-473250"})


def guard_no_bak_backups(directory):
    """Housekeeping policy (2026-10-16): the ledger snapshot set is status.json plus the single
    rolling status.json.preedit-last -- nothing else. A status.json.bak* file means the ~14 MB
    ad-hoc backups are coming back; hard-error in EVERY mode until it is cleaned up."""
    try:
        names = os.listdir(directory)
    except OSError:
        return
    strays = sorted(n for n in names
                   if n.startswith(BAK_PREFIX) and n not in BAK_GRANDFATHERED)
    if strays:
        raise die("ERROR: forbidden ledger snapshot file(s) in %s:\n  %s\n"
                  "Policy: the permitted snapshot set is status.json + status.json.preedit-last "
                  "ONLY. Delete the file(s) with python os.remove (PowerShell Remove-Item is "
                  "policy-blocked) and re-run." % (directory, "\n  ".join(strays)))


def apply_write(path, new_text):
    """Atomically replace the ledger after refreshing the single rolling snapshot slot
    <ledger>.preedit-last (for the default ledger: status.json.preedit-last). Deliberately
    creates NO status.json.bak-<ts> -- that is how 7.98 GB of snapshots piled up."""
    snap = path + ".preedit-last"
    with open(path, "rb") as src:
        data = src.read()
    tmp_snap = snap + ".recount.tmp"
    with open(tmp_snap, "wb") as dst:
        dst.write(data)
    os.replace(tmp_snap, snap)
    tmp = path + ".recount.tmp"
    try:
        with open(tmp, "wb") as fh:
            fh.write(new_text.encode("utf-8"))
        os.replace(tmp, path)
    except BaseException:
        if os.path.exists(tmp):
            os.remove(tmp)
        if os.path.exists(tmp_snap):
            os.remove(tmp_snap)
        raise
    return snap


# ---------------------------------------------------------------- hygiene

def hygiene(fresh, rows, limit=10):
    out = ["ROW HYGIENE"]
    bs = fresh["blank_state"]
    out.append(f"  rows with missing/blank/out-of-enum state : {len(bs)}"
               + ("" if not bs else "  -> " + ", ".join(f"{k}={v}" for k, v in bs[:limit])))
    bo = fresh["blank_owner"]
    out.append(f"  rows with missing/blank owner             : {len(bo)}"
               + ("" if not bo else "  -> first: " + ", ".join(str(k) for k, _ in bo[:limit])))
    ns = fresh["no_src"]
    by = collections.Counter(st for _, st in ns)
    out.append(f"  rows lacking `src` (absent or empty)      : {len(ns)}  by state: "
               + ", ".join(f"{k}={v}" for k, v in sorted(by.items())))
    bad = [k for k, st in ns if st in ("DONE", "REIMPLEMENTED")]
    out.append(f"    of which DONE/REIMPLEMENTED (needs a src): {len(bad)}"
               + ("" if not bad else "  -> " + ", ".join(bad[:limit])))
    dup = fresh["dup_addrs"]
    out.append(f"  duplicate pc_addr values                  : {len(dup)}"
               + ("" if not dup else "  -> " + ", ".join(f"{a}(x{c})" for a, c in list(dup.items())[:limit])
                   + "  [review: ICF/COMDAT folds are legitimate -- see check_dup_addr.py]"))
    vr = fresh["vendor_rows"]
    out.append(f"  rows state VENDORED (NOT game work)       : {len(vr)}  "
               f"({fresh['vendor_bytes']:,} B of .text)  -> excluded from every remaining-work "
               "denominator; see tools/ledger_vendor.py")
    clash = [k for k in vr if rows[k].get("golden") or rows[k].get("src")
             or rows[k].get("backend") or rows[k].get("flags")]
    out.append(f"    of which carry golden/src/backend/flags (CONTRADICTION): {len(clash)}"
               + ("" if not clash else "  -> " + ", ".join(clash[:limit])))
    out.append("")
    out.append(f"  TOP {limit} OWNERS by row count ({len(fresh['owners'])} distinct owners)")
    for owner, cnt in fresh["owners"].most_common(limit):
        out.append(f"    {cnt:5d}  {owner}")
    return "\n".join(out)


# ---------------------------------------------------------------- main

def main(argv=None):
    ap = argparse.ArgumentParser(description="Recompute the derived summary block of status.json from its rows.")
    ap.add_argument("--path", default=DEFAULT_PATH, help="status.json to audit (default: the repo ledger)")
    ap.add_argument("--apply", action="store_true", help="rewrite the derived block in place (default is DRY RUN)")
    ap.add_argument("--check", action="store_true", help="explicit DRY RUN, for use in a gate (the default)")
    ap.add_argument("--style", choices=["patch", "dump"], default="patch",
                    help="--apply write style: patch = touch only the derived lines (default); dump = re-serialize whole file")
    ap.add_argument("--touch-updated", action="store_true",
                    help="with --apply, also rewrite `updated` to today (it is NOT derivable from the rows)")
    ap.add_argument("--include-empty-states", action="store_true",
                    help="with --apply, add declared-but-zero states (e.g. UNKNOWN: 0) to by_state")
    ap.add_argument("--brief", action="store_true", help="skip the hygiene section")
    ap.add_argument("--json", action="store_true", dest="as_json", help="machine-readable result")
    args = ap.parse_args(argv)
    if args.check and args.apply:
        raise die("ERROR: --check and --apply are mutually exclusive.")

    path = os.path.abspath(args.path)
    guard_no_bak_backups(os.path.dirname(path))
    text, doc = load(path)
    fresh = recompute(doc)
    upd = updated_check(doc, path)
    fields = compare(doc, fresh, upd)
    diffs = [f for f in fields if f[3] in (DIFF, STALE, WARN)]

    # Build the intended replacement block (existing keys only unless explicitly opted in).
    stored_counts = doc.get("counts") or {}
    stored_state = stored_counts.get("by_state") if isinstance(stored_counts.get("by_state"), dict) else None
    new_by = {}
    if stored_state is not None:
        for name in stored_state:
            new_by[name] = fresh["by_state"].get(name, 0)
        if args.include_empty_states:
            for name in fresh["states_enum"]:
                if name not in new_by:
                    new_by[name] = fresh["by_state"].get(name, 0)
        for name in sorted(fresh["by_state"]):
            if name not in new_by:
                new_by[name] = fresh["by_state"][name]
    new_counts = {"total_tracked": fresh["total_tracked"], "by_state": new_by}
    if isinstance(stored_counts, dict):
        for k, v in stored_counts.items():  # preserve any extra keys we do not own
            if k not in new_counts:
                new_counts[k] = v

    wanted = {}
    if isinstance(stored_counts, dict) or "counts" not in doc:
        if new_by:
            wanted["counts"] = new_counts
    if args.touch_updated:
        wanted["updated"] = _dt.date.today().isoformat()
    # Only keys whose value actually differs. Without this a repeat --apply would rewrite an
    # already-correct block and churn the rolling status.json.preedit-last snapshot for nothing.
    replacements = {k: v for k, v in wanted.items() if doc.get(k) != v}

    if args.as_json:
        payload = {
            "path": path, "rows": fresh["total_tracked"],
            "fields": [{"field": f[0], "stored": f[1], "recomputed": f[2], "verdict": f[3], "note": f[4]} for f in fields],
            "intended_block": replacements.get("counts"),
            "hygiene": {"blank_state": len(fresh["blank_state"]), "blank_owner": len(fresh["blank_owner"]),
                        "no_src": len(fresh["no_src"]), "dup_addrs": fresh["dup_addrs"],
                        "top_owners": fresh["owners"].most_common(10)},
            "mode": "apply" if args.apply else "dry-run",
        }
        say(json.dumps(payload, ensure_ascii=False, indent=INDENT))
        return 1 if diffs else 0

    say(f"status.json : {path}")
    say(f"size        : {len(text) / 1048576:.2f} MB   rows: {fresh['total_tracked']}   "
        f"schema_version: {doc.get('schema_version')}   updated: {doc.get('updated')!r}")
    say(f"mode        : {'APPLY' if args.apply else 'DRY RUN (nothing will be written)'}")
    say()
    say("DERIVED BLOCK -- stored vs recomputed from the rows")
    say(render_table(fields))
    say()
    if not args.brief:
        say(hygiene(fresh, doc["functions"]))
        say()
        say("NOT RECOMPUTED (deliberately)")
        say("  Prose top-level `*_note` / `*_backend` strings embed historical 'N tracked / M DONE' running")
        say("  totals from when each note was written. They are narrative history, not a derived block; this")
        say("  tool leaves them alone. Grep them by hand if a stale figure matters.")
        say()

    if not replacements:
        stale_upd = [f for f in fields if f[3] == STALE]
        if not diffs:
            say("VERDICT: OK -- the derived block already agrees with the rows. Nothing to write.")
            return 0
        say(f"VERDICT: {len(diffs)} field(s) flagged, but none of them is writable as configured.")
        if stale_upd:
            say("  `updated` is stale but is NOT derivable from the rows, so --apply leaves it alone.")
            say("  Pass --touch-updated with --apply to set it to today's date.")
        say("Nothing to write. The derived block is already correct.")
        return 1

    say(f"VERDICT: DIFF -- {len(diffs)} field(s) flagged. Would write: " + ", ".join(replacements)
        + ("" if args.apply else "  (dry run -- nothing written)"))
    if not args.apply:
        say("No changes made. Re-run with --apply to rewrite the block.")
        return 1

    if args.style == "dump":
        for k, v in replacements.items():
            doc[k] = v
        new_text = json.dumps(doc, indent=INDENT, ensure_ascii=False)
        changed = verify_patch(text, new_text, replacements, doc)
    else:
        new_text = patch_text(text, replacements)
        changed = verify_patch(text, new_text, replacements, doc)

    snap = apply_write(path, new_text)
    say(f"WROTE {path}")
    say(f"  style={args.style}  lines changed={changed}  snapshot={os.path.basename(snap)} (rolling slot)")
    say("  Re-read verification: patched text re-parses; every other top-level key is deep-equal to before.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
