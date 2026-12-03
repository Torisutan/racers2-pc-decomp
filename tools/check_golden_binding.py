#!/usr/bin/env python3
"""check_golden_binding.py -- a `.match.bytes` sidecar may bind ONLY to the golden that names it.

WHY THIS EXISTS
---------------
`docs/evidence/gate/evidence-orphan-sidecars-2026-10-19.md` (agent `boole`) measured 599
`src/**/goldens/*.match.bytes` sidecars, of which **92** are orphans: the `<x>.match` twin the sidecar
belongs to is not the `golden` / `alias_goldens` path of ANY status.json row (predicate D1). They are
BENIGN today for exactly one measured reason: every consumer builds the sidecar path as
`<row golden path> + ".bytes"`, so a path no row names is UNREACHABLE (2,132 constructible paths
INTERSECT 92 orphans = 0). The same packet quantifies the exposure if that ever changes: **7** of the
92 have a basename that IS field-named by a golden in a DIFFERENT directory, so a basename resolver
would attach e.g. the 61-byte body of `src/control/goldens/Shutdown.match.bytes` (row 0x004b7d40) to
`src/models/goldens/Shutdown.match` (row 0x004a9750, pc_size 0x20) -- a false PASS on the wrong
function in the wrong TU. This tool is the tripwire for that refactor: it gates the PRECONDITION
("resolution is path-based"), not today's benign state.

WHAT IT CHECKS
--------------
  G1 BINDING     every `*.match.bytes` under `src/` is BOUND (its twin `<x>.match` is the `golden` or
                 an `alias_goldens` path of a status.json row) or listed in the allowlist with a
                 non-empty reason. A new unbound, unallowlisted sidecar FAILS.
  G2 RATCHET     the live orphan count may not exceed `orphan_baseline` in the allowlist. Growing the
                 orphan population requires editing that number, which is a visible diff. Shrinking is
                 free (stale keys are an advisory, not a failure).
  G3 AMBIGUITY   an orphan whose basename is bound by a golden in a DIFFERENT directory is a mis-bind
                 candidate for any name-based resolver. Baseline = `ambiguous_baseline` (7 today; 1 of
                 those also crosses an ADDRESS, the other 6 are bless-time dir moves landing on the
                 same row). A NEW candidate FAILS.
  G4 RESOLUTION  `tools/audit_bytematch.py` and `tools/audit_golden_target.py` still build the sidecar
                 path by concatenating the literal ".bytes" onto a golden PATH derived from the row's
                 own `golden`/`alias_goldens` field, and `tools/verify_tu.py` still enumerates goldens
                 through an `endswith(".match")` filter. A `.bytes` path derived from
                 `basename()`/`glob()`/`listdir()`/`fnmatch()` FAILS this gate -- that is the point.
  G5 FILENAME-ADDRESS
                 an address embedded in a golden's FILENAME may name ONLY a row that binds that golden.
                 Population: the goldens named by the ledger (never a directory scan); token predicate
                 P-adopted, see filename_addr_tokens(). FAIL when the token is a live status.json
                 FUNCTION row that is not an owner of that golden -- then the filename promises one
                 body and the ledger binds another, and a thread that picks the file up by name diffs
                 the wrong function. Data anchors are excluded BY RULE (a token that is not a function
                 row claims no function, and all of them measure above .text), never by allowlist, so
                 they cannot rot into a ratchet. This axis was INVISIBLE before: the audited population
                 is `*.match.bytes` and a golden is used only as a lookup index, so no arm could see a
                 golden PATH at all, let alone an address in one.
                 Source: docs/evidence/_audit/golden-binding-cunk4e2850-2026-10-19.md. Its ONE offender,
                 src/unknown/goldens/cUnk4e2850.Submit.match (the name implies the 9,639 B row 0x004e2850,
                 REIMPLEMENTED and owning NO golden, while row 0x004e5f30 -- DONE, 0x55 B -- binds it), is
                 listed as a REASONED known offender in the allowlist. That DEMOTES it to a printed line;
                 it never deletes it. The line is emitted even under --quiet and is counted in the verdict
                 tally, and the summary still reports OFFENDER 1 (NEW 0, KNOWN-AND-PRINTED 1).
                 The exemption is justified ONLY by a hand-reproduced retail attribution, recorded in the
                 entry: the golden's first 12 bytes 8b44240c56578b7c24108bf1 occur exactly once in
                 file-backed .text and that hit is 0x004e5f30 (controls: same pattern shifted 1 byte -> 0
                 hits, mutated in 1 byte -> 0 hits), walking the golden's own length column there matches
                 23/23 unmasked hex columns over exactly 0x55 B, and at 0x004e2850 it is 0/23. RE-RUN those
                 before trusting the entry -- an exemption nobody can re-verify is a cover-up waiting.
                 Renaming the golden rewrites a ledger `golden` path (FROZEN while
                 hk-fix-pool-order-candidate-credit is open), so the real fix is STAGED, not applied:
                 docs/evidence/ledger/staged-rename-cunk4e2850-submit-golden.py.

ALLOWLIST  docs/evidence/_audit/golden_sidecar_orphans.json
----------------------------------------------------------
The 92 known orphans, one reason line each, from the packet's classes (52 STALE-DUP / 37 TRUNCATED /
3 SUPERSEDED; 19 of them also MOVE-DRIFT, 7 also MISBIND). `--bootstrap` writes it once (refuses if it
already exists); `--regen` refreshes the machine-derived evidence of EXISTING keys and REFUSES to add a
key. Admitting a new orphan therefore means editing the file by hand AND bumping `orphan_baseline` --
a checker that blesses its own exceptions is not a gate.

The same file also holds `filename_address_known_offenders` (arm G5): golden PATHS whose filename names a
live row that does not bind them, one hand-verified retail attribution each, keys in norm()-form like the
orphan keys. An entry with a NON-BLANK `reason` demotes its finding to a PRINTED advisory. Three ways it
cannot rot: a BLANK reason demotes nothing (the finding stands); a key that demotes nothing emits a RETIRE
advisory so an exemption cannot outlive the bug; and `--selftest` S6/S7 go RED if the call site stops
passing the allowlist or the map stops affecting the verdict. It is a record with teeth, not a mute.

EXIT  0 = all five gates pass.   1 = a violation (findings carry their gate id).
      2 = the guard cannot run (missing ledger/allowlist) -- never read that as a pass.

LIMITS -- what a PASS does NOT mean
  * G4 is a source-text check. It catches a `.bytes` path built from a name/dir lookup on the same
    line, a sidecar base variable assigned from such a call, and the path-concatenation disappearing.
    A resolver assembled across many lines behind an innocent helper name can still evade it. The
    packet's rule -- keep sidecar resolution path-derived from the row -- remains the real mitigation.
  * `tools/match_function_2.py` is deliberately NOT pinned: it holds no `.bytes` reference (measured
    0 lines) and it is under active edit; pinning a file another agent is editing manufactures false
    alarms.
  * Read-only by default: no compile, no sweep, no gate run, no build lock. Only --bootstrap/--regen
    write, and only to the allowlist file.
"""
import argparse
import json
import os
import re
import sys
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT_DEFAULT = os.path.dirname(TOOLS_DIR)
STATUS_REL = os.path.join("docs", "evidence", "_audit", "status.json")
ALLOW_REL = os.path.join("docs", "evidence", "_audit", "golden_sidecar_orphans.json")
EXE_REL = os.path.join("docs", "reference", "LR2", "LEGO Racers 2.exe")

SIDECAR_SUFFIX = ".bytes"
# A demoted G5 known offender is printed with this prefix and main() refuses to let --quiet
# suppress it: a known artifact must be able to become KNOWN, never INVISIBLE.
KNOWN_PREFIX = "G5 KNOWN/OFFENDER "
LOOKUP = r"(?:basename|glob|iglob|rglob|fnmatch|listdir|walk)"
CONCAT_RE = re.compile(r"(\w+)\s*\+\s*[\"']\.bytes[\"']")
FORBID_LINE_RE = re.compile(LOOKUP + r"\s*\([^\n]*[\"']\.bytes|[\"']\.bytes[^\n]*" + LOOKUP + r"\s*\(")
def name_derived(ln):
    """True when a line builds/reads a sidecar from a NAME or DIRECTORY lookup rather than from the
    row's golden path. Two arms: the lookup and the `.bytes` literal collide on one line, or ANY
    literal ending `.bytes` shares the line with a lookup call (catches `.match.bytes` globs too)."""
    if FORBID_LINE_RE.search(ln):
        return True
    return bool(re.search(r"\.bytes[\"\']+", ln) and re.search(LOOKUP + r"\s*\(", ln))


ENUM_RE = re.compile(r"os\.listdir\([^)\n]*\)[^\n]*endswith\(\s*[\"']\.match[\"']\s*\)")
CONSUMERS = {"audit_bytematch.py": ("golden", "alias_goldens"),
             "audit_golden_target.py": ("golden",)}

IMG_LO, IMG_HI = 0x00400000, 0x005FFFFF
HEXRUN_RE = re.compile(r"[0-9a-fA-F]+")
TEXT_END_FALLBACK = 0x0052EA08          # .text va 0x00401000 + vsize 0x0012da08 (measured 2026-10-19)


def filename_addr_tokens(basename):
    """P-adopted: every MAXIMAL run of 6-8 hex chars in a golden BASENAME that STARTS WITH A DIGIT,
    is right-bounded by a non-alphanumeric (or the end of the name), and whose value lies inside the
    module image 0x00400000..0x005FFFFF. Returns [(token_text, value)] left to right.

    The digit-initial rule is what makes this usable rather than noise: the loose version (any 6-8 hex
    run, either case) reads 'ceffec' out of `cEffect`, 'eededf' out of `NeededFor` and 'adedad' out of
    `AdventureAd` -- 136 false hits on this corpus. And the other obvious predicate (a hex run
    delimited by non-alphanumerics on BOTH sides) cannot see the bug this arm exists to catch, because
    `cUnk4e2850.Submit.match` has no delimiter before the digits. A predicate that cannot see the bug
    is not the predicate."""
    out = []
    for m in HEXRUN_RE.finditer(basename):
        run, end = m.group(0), m.end()
        if not run[0].isdigit() or not (6 <= len(run) <= 8):
            continue
        if end < len(basename) and basename[end].isalnum():
            continue
        v = int(run, 16)
        if IMG_LO <= v <= IMG_HI:
            out.append((run.lower(), v))
    return out


def canon_addr(k):
    """Ledger row keys come in TWO forms -- 5,372 are `0x00401000` and 910 are bare `00401000`
    (measured 2026-10-19 on the 6,282-row ledger). An arm that compares a formatted address against the
    raw keys silently treats a bare-keyed row as NOT a row, which is a false PASS on 14% of the ledger.
    Canonicalise both, and never let a bare key hide a live row."""
    try:
        return "0x%08x" % int(k, 16)
    except (TypeError, ValueError):
        return None


def code_ceiling(root):
    """First address above .text, via the sanctioned retail reader's section table. It is used ONLY to
    LABEL a non-row token as a data anchor (above .text) or an in-code address (below it) -- the FAIL
    decision needs the ledger and the path alone, so a missing binary cannot silence the arm. Falls
    back to the recorded constant and says so in the verdict line."""
    sys.path.insert(0, os.path.join(root, "tools"))
    try:
        import audit_golden_target as A
        text = next(s for s in A.RetailPE(os.path.join(root, EXE_REL)).sections
                    if s["name"] == ".text")
        return text["va"] + text["vsize"], "RetailPE .text va+vsize"
    except Exception:                                       # noqa: BLE001
        return TEXT_END_FALLBACK, "recorded constant (retail reader unavailable)"


def die(msg):
    """A guard that cannot run must not exit 0, and must not look like a gate verdict."""
    print(msg)
    sys.exit(2)


def norm(p):
    return p.replace("\\", "/").lower()


def twin_of(sidecar):
    """`d/x.match.bytes` -> `d/x.match`, the golden path the sidecar would belong to."""
    return sidecar[:-len(SIDECAR_SUFFIX)]


def load_rows(root):
    p = os.path.join(root, STATUS_REL)
    if not os.path.exists(p):
        die("GATE: ERROR no ledger at %s" % p)
    rows = json.load(open(p, encoding="utf-8")).get("functions")
    if not isinstance(rows, dict) or not rows:
        die("GATE: ERROR %s carries no 'functions' dict" % p)
    return rows


def bound_goldens(rows):
    """golden PATH -> owning addresses, read from the row FIELDS only (never a directory scan)."""
    idx = {}
    for addr, r in rows.items():
        for key in ("golden", "alias_goldens"):
            v = r.get(key)
            if not v:
                continue
            for g in (v if isinstance(v, list) else [v]):
                if g:
                    idx.setdefault(norm(g), set()).add(addr)
    return idx


def sidecars_on_disk(root):
    found = []
    for dp, _dn, files in os.walk(os.path.join(root, "src")):
        for f in files:
            if f.lower().endswith(".match.bytes"):
                found.append(norm(os.path.relpath(os.path.join(dp, f), root)))
    return sorted(found)


def load_allowlist(path):
    if not os.path.exists(path):
        die("GATE: ERROR no allowlist at %s -- run --bootstrap (once) or pass --allowlist"
                         % path)
    doc = json.load(open(path, encoding="utf-8"))
    for k in ("orphans", "ambiguous_basename", "orphan_baseline", "ambiguous_baseline"):
        if k not in doc:
            die("GATE: ERROR allowlist %s is missing key %r" % (path, k))
    return doc


def misbind_map(orphans, bound):
    """orphan -> [(golden it would be bound to, addresses)] when its basename is field-named by a
    golden in a DIFFERENT directory. Path arithmetic only -- this is the 7-file exposure set."""
    by_base = {}
    for g, addrs in bound.items():
        by_base.setdefault(os.path.basename(g), []).append((g, sorted(addrs)))
    out = {}
    for o in orphans:
        bn, odir = os.path.basename(twin_of(o)), os.path.dirname(o)
        steals = sorted((g, a) for g, a in by_base.get(bn, []) if os.path.dirname(g) != odir)
        if steals:
            out[o] = steals
    return out


# ---------------------------------------------------------------------------- gates
def gate_binding(sidecars, bound, allow):
    orphans = [s for s in sidecars if twin_of(s) not in bound]
    findings, advisory = [], []
    for o in orphans:
        e = allow["orphans"].get(o)
        if e is None:
            findings.append("G1 %s is UNBOUND (no row's golden/alias_goldens names %s) and is NOT in "
                            "the allowlist -- a NEW orphan sidecar" % (o, twin_of(o)))
        elif not (e.get("reason") or "").strip():
            findings.append("G1 %s is allowlisted with an EMPTY reason" % o)
    on_disk = set(sidecars)
    for k in sorted(allow["orphans"]):
        if k in set(orphans):
            continue
        why = "the file is gone from disk" if k not in on_disk else "its twin is now bound by a row"
        advisory.append("allowlist key %s is no longer an orphan (%s); retire it and lower "
                        "orphan_baseline when convenient" % (k, why))
    return orphans, findings, advisory


def gate_ratchet(orphans, allow):
    live, base = len(orphans), int(allow["orphan_baseline"])
    entries = len(allow["orphans"])
    findings = []
    if live > base:
        findings.append("G2 RATCHET: %d orphan sidecars on disk > allowlist orphan_baseline %d. The "
                        "orphan population GREW -- attach or delete the new sidecar(s), or raise "
                        "orphan_baseline in %s as a deliberate, reviewed edit."
                        % (live, base, os.path.basename(ALLOW_REL)))
    if live > entries:
        findings.append("G2 %d orphans but only %d allowlist entries: at least one orphan has no entry "
                        "(G1 should fire too)" % (live, entries))
    return findings, "live orphans %d / baseline %d / entries %d" % (live, base, entries)


def gate_ambiguity(orphans, bound, allow):
    mb = misbind_map(orphans, bound)
    known = set(allow["ambiguous_basename"])
    findings = []
    for o in sorted(set(mb) - known):
        for g, addrs in mb[o]:
            own = allow["orphans"].get(o, {}).get("row")
            cross = ""
            if own and addrs and own not in addrs:
                cross = " AND A DIFFERENT ADDRESS (would bind %s instead of the real row %s)" % (
                    ",".join(addrs), own)
            findings.append("G3 NEW basename collision: %s shares its basename with the bound golden "
                            "%s in another directory%s -- any name-based resolver mis-binds it"
                            % (o, g, cross))
    addr_cross = 0
    for o, steals in mb.items():
        own = allow["orphans"].get(o, {}).get("row")
        if own and all(own not in a for _g, a in steals):
            addr_cross += 1
    return mb, findings, ("ambiguous sidecars %d (baseline %d), of which %d would land on a different "
                          "address" % (len(mb), int(allow["ambiguous_baseline"]), addr_cross))


def gate_resolution(root):
    """G4 -- the resolution RULE itself. Text-level on purpose: it must be able to fail while a matcher
    is mid-edit, and it needs no build lock. See LIMITS in the module docstring."""
    findings, notes = [], []
    for name, need_tokens in CONSUMERS.items():
        p = os.path.join(root, "tools", name)
        if not os.path.exists(p):
            findings.append("G4 %s is missing -- the sidecar resolution rule cannot be verified" % name)
            continue
        text = open(p, encoding="utf-8", errors="replace").read()
        lines = text.splitlines()
        bases, concats = set(), 0
        for i, ln in enumerate(lines, 1):
            if ".bytes" not in ln:
                continue
            m = CONCAT_RE.search(ln)
            if m:
                concats += 1
                bases.add(m.group(1))
            if name_derived(ln):
                findings.append("G4 %s:%d sidecar path is derived from a NAME/DIRECTORY lookup, not "
                                "from the row's golden path: %s" % (name, i, ln.strip()[:140]))
        if concats < 1:
            findings.append('G4 %s no longer resolves a sidecar as `<golden path> + ".bytes"` -- the '
                            "path-based rule is gone (0 concatenations found)" % name)
        for b in sorted(bases):
            br = re.escape(b)
            assigns = [(i, l) for i, l in enumerate(lines, 1)
                       if re.match(r"^\s*" + br + r"\s*=[^=]", l)
                       or re.match(r"^\s*for\s+" + br + r"\b", l)]
            in_sig = bool(re.search(r"def\s+[\w_]+\([^)]*\b" + br + r"\b[^)]*\)", text, re.S))
            if not assigns and not in_sig:
                findings.append("G4 %s: sidecar base variable %r has no provable path-derived source "
                                "(never assigned, not a parameter)" % (name, b))
            for i, l in assigns:
                if re.search(LOOKUP + r"\s*\(", l):
                    findings.append("G4 %s:%d sidecar base %r is assigned from a name/directory "
                                    "lookup: %s" % (name, i, b, l.strip()[:140]))
        for tok in need_tokens:
            if tok not in text:
                findings.append("G4 %s no longer reads the row field %r that golden paths come from"
                                % (name, tok))
        notes.append("%s: %d path-concat sidecar resolution(s), base var(s) %s"
                     % (name, concats, ",".join(sorted(bases)) or "-"))
    vp = os.path.join(root, "tools", "verify_tu.py")
    if not os.path.exists(vp):
        findings.append("G4 tools/verify_tu.py is missing -- golden enumeration cannot be verified")
    else:
        vlines = open(vp, encoding="utf-8", errors="replace").read().splitlines()
        if not any(ENUM_RE.search(l) for l in vlines):
            findings.append('G4 verify_tu.py no longer filters golden enumeration with '
                            'endswith(".match"), so a `.match.bytes` file could be enumerated as a golden')
        for i, ln in enumerate(vlines, 1):
            if ".bytes" in ln and name_derived(ln):
                findings.append("G4 verify_tu.py:%d enumerates/derives a sidecar by name: %s"
                                % (i, ln.strip()[:140]))
    return findings, notes


def gate_filename_address(bound, rows, ceiling, ceiling_src="", allow=None):
    """G5 FILENAME-ADDRESS -- see the module docstring. Pure ledger + path arithmetic: no compile, no
    gate run, no build lock. `bound` is the golden PATH -> owning-addresses index from bound_goldens()
    and `rows` the ledger dict, so a caller can hand it a synthetic population (that is what
    --selftest does). `allow` is the parsed allowlist: a golden listed in
    `filename_address_known_offenders` with a non-blank reason has its finding MOVED to the advisory list
    under KNOWN_PREFIX -- printed, tallied, and never dropped. With allow=None the arm is unchanged, which
    is why S1..S5 still fire under --selftest and why a call site that forgets the argument is a BUG, not
    a style choice (S6 exists to catch exactly that)."""
    by_canon = {}
    for k, r in rows.items():
        c = canon_addr(k)
        if c:
            by_canon.setdefault(c, r)
    findings, advisory = [], []
    st = {"goldens_with_token": 0, "tokens": 0, "agree": 0, "data_anchor": 0,
          "in_code_non_row": 0, "offender": 0, "offender_paths": [],
          "known": 0, "known_paths": [], "stale_known": []}
    for g in sorted(bound):
        toks = filename_addr_tokens(os.path.basename(g))
        if not toks:
            continue
        st["goldens_with_token"] += 1
        owners = sorted(bound[g])
        owners_c = set(c for c in (canon_addr(o) for o in bound[g]) if c)
        for _tok, v in toks:
            st["tokens"] += 1
            a = "0x%08x" % v
            if a in owners_c:
                st["agree"] += 1
                continue
            if a not in by_canon:
                if v >= ceiling:
                    st["data_anchor"] += 1
                else:
                    st["in_code_non_row"] += 1
                    advisory.append("G5 %s embeds 0x%08x: inside .text but NOT a status.json row, so it "
                                    "claims no row at all -- UNVERIFIED by this arm, not a finding"
                                    % (g, v))
                continue
            st["offender"] += 1
            st["offender_paths"].append((g, a))
            r = by_canon[a]
            findings.append(
                "G5 FILENAME-ADDRESS: %s embeds 0x%08x, which IS a live status.json row (state %s, "
                "pc_size %s, %s), yet the row(s) whose golden/alias_goldens name this golden are [%s]. "
                "The FILENAME is the trap: audit BY ADDRESS and diff the body of [%s], not of 0x%08x."
                % (g, v, r.get("state", "?"), r.get("pc_size", "?"),
                   "it owns its own golden" if r.get("golden") else "it owns NO golden at all",
                   " ".join(owners) or "NONE", " ".join(owners) or "the binding row", v))
    # A reasoned known offender is DEMOTED, never deleted: the finding line moves into the advisory
    # list under KNOWN_PREFIX, and main() prints it even under --quiet. Blank reason = no demotion;
    # a listed key that demoted nothing says RETIRE.
    _kn = ((allow or {}).get("filename_address_known_offenders") or {})
    # "handled" = the key produced its correct outcome this run (demoted, or a BLANK-reason warning on a
    # real offender). Only a key that produced NOTHING at all is stale, or a blank reason would also be
    # told "that golden is not an offender any more", which is false exactly when it matters.
    _handled = set()
    for _kp, _e in sorted(_kn.items()):
        _gp = norm(_kp)          # bound keys are norm()-form; a mixed-case entry key would match
        if _kp != _gp:           # NOTHING, forever -- so say so instead of silently skipping it
            advisory.append("G5 known-offender key %r is not norm()-form (lowercase, forward "
                            "slashes); it is matched on its norm()-form %s instead, and if that is "
                            "not the golden path you meant, the entry is inert -- fix the key in %s"
                            % (_kp, _gp, os.path.basename(ALLOW_REL)))
        _pfx = "G5 FILENAME-ADDRESS: %s embeds" % _gp
        _mine = [x for x in findings if x.startswith(_pfx)]
        _rs = (isinstance(_e, dict) and (_e.get("reason") or "").strip()) or ""
        if not _rs:
            if _mine:
                _handled.add(_gp)
                advisory.append("G5 %s is listed as a known offender with a BLANK reason -- a reasonless "
                                "exemption demotes nothing, so the finding stands and the entry must be "
                                "completed or removed" % _gp)
            else:
                st["stale_known"].append(_gp)
                advisory.append("G5 known-offender key %s holds no reason AND flags nothing this run -- "
                                "RETIRE it" % _gp)
            continue
        for _x in _mine:
            findings.remove(_x)
            _handled.add(_gp)
            st["known"] += 1
            st["known_paths"].append(_gp)
            advisory.append(KNOWN_PREFIX + "%s -- KNOWN, reason on file in %s, printed on purpose (never "
                            "suppressed by --quiet), true row is what the binding says: %s || %s"
                            % (_gp, os.path.basename(ALLOW_REL),
                               _x[len("G5 FILENAME-ADDRESS: "):][:320], _rs[:700]))
    for _gp in sorted(set(_kn) - _handled):
        if _gp not in st["stale_known"]:
            st["stale_known"].append(_gp)
            advisory.append("G5 known-offender key %s demoted nothing this run (that golden is not an "
                            "offender any more) -- RETIRE it so an exemption cannot outlive the bug" % _gp)
    summary = ("goldens carrying an address token %d / tokens %d -- agree %d, data anchor %d, in-code "
               "non-row %d, OFFENDER %d (NEW %d, KNOWN-AND-PRINTED %d). Data anchors excluded BY RULE "
               "(token is not a function row AND sits above .text end 0x%08x via %s), never by allowlist; "
               "a KNOWN offender is demoted to a PRINTED line, never dropped."
               % (st["goldens_with_token"], st["tokens"], st["agree"], st["data_anchor"],
                  st["in_code_non_row"], st["offender"], st["offender"] - st["known"], st["known"],
                  ceiling, ceiling_src or "n/a"))
    return findings, advisory, summary, st


def do_selftest(root):
    """G5's both-directions non-vacuity control. S1 proves the arm FIRES; S2/S3 prove it stays quiet
    on the two legitimate classes (owning-row address, data anchor); S4 proves the token predicate is
    specific rather than a match-everything scan; S5 runs it against the live population. Prints
    SELFTEST, never a GATE verdict, and writes nothing."""
    rows = load_rows(root)
    bound = bound_goldens(rows)
    ceiling, ceiling_src = code_ceiling(root)
    ctrl = []

    def note(name, ok, detail):
        ctrl.append((name, bool(ok), detail))

    g0 = sorted(bound)[0]
    a0 = sorted(bound[g0])[0]
    owners0 = set(c for c in (canon_addr(o) for o in bound[g0]) if c)
    canon_rows = {}
    for k in rows:
        c = canon_addr(k)
        if c:
            canon_rows.setdefault(c, k)
    other = next(a for a in sorted(canon_rows) if a not in owners0)
    bare = next((a for a in sorted(canon_rows) if a not in owners0 and canon_rows[a] != a), None)
    d0 = os.path.dirname(g0)

    fake = "%s/cunk%s.method.match" % (d0, other[2:])
    f1, _a1, _s1, _st1 = gate_filename_address({norm(fake): {a0}}, rows, ceiling, ceiling_src)
    note("S1 SYNTH-RED", len(f1) == 1 and other in f1[0],
         "live row %s in the name of a golden bound to %s -> %d finding(s)" % (other, a0, len(f1)))

    # S1b must FIRE too: the token names a row stored under a BARE ledger key.
    f1b, _a1b, _s1b, _st1b = ([], 0, "", {})
    if bare:
        fakeb = norm("%s/cunk%s.method.match" % (d0, bare[2:]))
        f1b = gate_filename_address({fakeb: {a0}}, rows, ceiling, ceiling_src)[0]
    note("S1b SYNTH-RED-BAREKEY", (not bare) or (len(f1b) == 1 and bare in f1b[0]),
         "token naming a row held under a bare ledger key (%s) -> %d finding(s)"
         % (bare or "no bare keys present", len(f1b)))

    good = "%s/cunk%s.method.match" % (d0, a0[2:])
    f2, _a2, _s2, _st2 = gate_filename_address({norm(good): {a0}}, rows, ceiling, ceiling_src)
    note("S2 SYNTH-GREEN-OWNER", not f2, "the OWNING row's address in the name -> %d finding(s)" % len(f2))

    data_tok = 0
    for g in sorted(bound):
        for _tok, v in filename_addr_tokens(os.path.basename(g)):
            if not LV.ledger_has(rows, v) and v > ceiling:
                data_tok = v
                break
        if data_tok:
            break
    data_tok = data_tok or (TEXT_END_FALLBACK + 0x1000)
    anchor = norm("%s/_initconst%06x.match" % (d0, data_tok))
    f3, _a3, _s3, st3 = gate_filename_address({anchor: {a0}}, rows, ceiling, ceiling_src)
    note("S3 SYNTH-GREEN-DATA", not f3 and st3["data_anchor"] == 1,
         "data anchor 0x%08x (no row, above .text) -> %d finding(s), classified data_anchor=%d"
         % (data_tok, len(f3), st3["data_anchor"]))

    neg = ["cEffectManager.match", "helper_004e2850x.match", "buf_deadbeefcafe.match",
           "x0000abcd.match"]
    pos = [v for _t, v in filename_addr_tokens("cUnk4e2850.Submit.match")]
    note("S4 PREDICATE-SPECIFIC",
         all(not filename_addr_tokens(n) for n in neg) and pos == [0x004e2850],
         "%d lookalike names rejected; the trap form alone yields [%s]"
         % (len(neg), ", ".join("0x%08x" % v for v in pos) or "nothing"))

    f5, _a5, _s5, st5 = gate_filename_address(bound, rows, ceiling, ceiling_src)
    trap = "src/unknown/goldens/cunk4e2850.submit.match"
    got = [p for p, _a in st5["offender_paths"]]
    if trap in bound:
        note("S5 REAL-CORPUS", got == [trap],
             "%d goldens, %d with a token: agree %d, data anchor %d, in-code non-row %d, offender %d -> %s"
             % (len(bound), st5["goldens_with_token"], st5["agree"], st5["data_anchor"],
                st5["in_code_non_row"], st5["offender"], got or "none"))
    else:
        note("S5 REAL-CORPUS", st5["offender"] == 0,
             "the recorded trap %s is no longer ledger-bound (renamed or rebound); population offenders "
             "%d" % (trap, st5["offender"]))

    # S6 -- THE arm against silent rot: prove the PRODUCTION call site passes the allowlist. Textbook
    # way to lose the exemption's teeth is a refactor of the argument list, which no behavioural test on
    # the function itself can see. Read our OWN source, find main()'s call sites, require the argument.
    import ast as _ast
    import inspect as _inspect
    _me = os.path.abspath(__file__)
    _tree = _ast.parse(open(_me, encoding="utf-8").read())
    _mainfn = next((n for n in _tree.body if isinstance(n, _ast.FunctionDef) and n.name == "main"), None)
    _calls = [n for n in _ast.walk(_mainfn) if isinstance(n, _ast.Call)
              and getattr(n.func, "id", None) == "gate_filename_address"] if _mainfn else []
    _wired = [n for n in _calls if len(n.args) >= 5
              or any(k.arg == "allow" for k in n.keywords)]
    _sig = "allow" in _inspect.signature(gate_filename_address).parameters
    note("S6 CALL-SITE-WIRING", bool(_calls) and bool(_wired) and _sig,
         "signature has allow=%s and %d of %d main() call site(s) pass it -- drop the argument there and "
         "this arm goes RED (%s)" % (_sig, len(_wired), len(_calls), _me))

    # S7 -- both directions with the REAL allowlist: unwired must still FIRE, wired must DEMOTE and
    # PRINT, a blank reason must NOT demote, and a stale key must demand retirement. Fails closed if the
    # allowlist cannot be read while an exemption is expected.
    _al, _ap = None, os.path.join(root, ALLOW_REL)
    if os.path.exists(_ap):
        try:
            _al = load_allowlist(_ap)
        except SystemExit:
            _al = None
    _knmap = (_al or {}).get("filename_address_known_offenders") or {}
    _trap = norm("src/unknown/goldens/cUnk4e2850.Submit.match")
    if _knmap:
        _tgt = _trap if (_trap in bound and _trap in _knmap) else sorted(_knmap)[0]
        _pop = {_tgt: bound.get(_tgt, set())}
        _wo = gate_filename_address(_pop, rows, ceiling, ceiling_src)
        _wi = gate_filename_address(_pop, rows, ceiling, ceiling_src, _al)
        _blankdoc = json.loads(json.dumps(_al))
        _blankdoc["filename_address_known_offenders"][_tgt]["reason"] = "   "
        _bl = gate_filename_address(_pop, rows, ceiling, ceiling_src, _blankdoc)
        _staledoc = json.loads(json.dumps(_al))
        _staledoc["filename_address_known_offenders"]["src/nope/goldens/gone.match"] = {
            "reason": "synthetic stale key -- must demand retirement"}
        _st = gate_filename_address(_pop, rows, ceiling, ceiling_src, _staledoc)
        note("S7 ALLOW-WIRED",
             len(_wo[0]) == len(_bl[0]) == 1 and not _wi[0] and _wi[3]["known"] >= 1
             and any(a.startswith(KNOWN_PREFIX) for a in _wi[1])
             and any("RETIRE" in a for a in _st[1]),
             "same population, four ways: allow=None -> %d finding(s); allow=real -> %d finding(s) + %d "
             "KNOWN printed; reason blanked -> %d finding(s); stale key -> RETIRE advisory %s"
             % (len(_wo[0]), len(_wi[0]), _wi[3]["known"], len(_bl[0]),
                any("RETIRE" in a for a in _st[1])))
    else:
        note("S7 ALLOW-WIRED", not _knmap and _al is not None,
             "no known-offender entries on file (nothing to demote) and the allowlist parsed -- "
             "exemption wiring is still pinned by S6")

    ok = sum(1 for c in ctrl if c[1])
    print("check_golden_binding --selftest  root=%s  (G5 both-directions control -- NOT a gate verdict)"
          % root)
    print("  ceiling above .text: 0x%08x (%s)" % (ceiling, ceiling_src))
    for name, good_ok, detail in ctrl:
        print("  %-22s %s  %s" % (name, "PASS" if good_ok else "FAIL", detail))
    print("SELFTEST: %s (%d/%d controls hold)" % ("PASS" if ok == len(ctrl) else "FAIL", ok, len(ctrl)))
    return 0 if ok == len(ctrl) else 1


# ---------------------------------------------------------------------------- allowlist writer
def classify(root, orphan_paths, mb):
    """Machine evidence per orphan: WHICH row's body it actually is (retail-occurrence attribution,
    audited BY ADDRESS), how its length relates to `pc_size`, and whether a live sidecar duplicates it.
    Uses the sanctioned retail reader. Read-only: no compiler, no gate, no build lock."""
    sys.path.insert(0, os.path.join(root, "tools"))
    try:
        import audit_golden_target as A
    except Exception as e:                                   # noqa: BLE001
        die("GATE: ERROR needs tools/audit_golden_target.py (RetailPE): %s" % e)
    pe = A.RetailPE(os.path.join(root, EXE_REL))
    text = next(s for s in pe.sections if s["name"] == ".text")
    tblob = pe.read(text["va"], text["rsize"])
    rows = load_rows(root)
    addr_at = {int(a, 16): a for a in rows}
    out = {}
    for p in orphan_paths:
        blob = A.decode_sidecar(os.path.join(root, p.replace("/", os.sep)))
        hits, occ, i = [], 0, tblob.find(blob)
        while i != -1:
            occ += 1
            va = text["va"] + i
            if va in addr_at:
                hits.append(addr_at[va])
            i = tblob.find(blob, i + 1)
        row = hits[0] if len(hits) == 1 else None
        r = rows.get(row) if row else None
        pc = int(r["pc_size"], 16) if r and r.get("pc_size") else None
        live = norm(r["golden"]) + ".bytes" if r and r.get("golden") else None
        live_abs = os.path.join(root, live.replace("/", os.sep)) if live else None
        live_exists = bool(live_abs and os.path.exists(live_abs))
        same_live = (A.decode_sidecar(live_abs) == blob) if live_exists else None
        delta = (pc - len(blob)) if pc is not None else None
        if row is None:
            cls = "UNCLASSIFIED"
        elif delta in (1, 2):
            cls = "TRUNCATED"
        elif same_live:
            cls = "STALE-DUP"
        elif live_exists:
            cls = "DUP-DIFFERS"
        else:
            cls = "SUPERSEDED"
        moved = bool(r and r.get("golden")
                     and norm(r["golden"]).rsplit("/", 1)[0] != p.rsplit("/", 1)[0])
        out[p] = dict(cls=cls, row=row, blen=len(blob), occ=occ, pc_size=pc, delta=delta,
                      live=live if live_exists else None, same=same_live, moved=moved,
                      steals=mb.get(p), state=(r or {}).get("state"))
    return out


def reason_for(e):
    """One line, in the packet's own vocabulary. Anything unexplained says UNCLASSIFIED -- never blank."""
    row = e["row"] or "UNATTRIBUTED"
    bits = {
        "STALE-DUP": "STALE-DUP at %s: byte-identical duplicate of the row's live sidecar %s (packet "
                     "class (c); zero gate value, archive candidate)" % (row, e["live"]),
        "TRUNCATED": "TRUNCATED bless artifact of %s: %d B vs pc_size %s (%d B short), so the gate "
                     "length-rejects it (packet class (c); keep as bless history, never copy)"
                     % (row, e["blen"], e["pc_size"], e["delta"]),
        "SUPERSEDED": "SUPERSEDED v1 sidecar of %s: complete and retail-true, but the row's golden is "
                      "now v2 and carries inline bytes (packet class (c'); archive candidate)" % row,
        "DUP-DIFFERS": "DUP-DIFFERS at %s: a live sidecar exists but its bytes differ -- UNCLASSIFIED, "
                       "needs adjudication before it is trusted" % row,
        "UNCLASSIFIED": "UNCLASSIFIED: no single ledger row owns this blob by retail occurrence",
    }[e["cls"]]
    if e["occ"] > 1:
        bits += "; SHORT/AMBIGUOUS: the blob occurs %d times in .text so provenance is not provable -- " \
                "stays unattached" % e["occ"]
    if e["moved"]:
        bits += "; MOVE-DRIFT: the row's golden now lives in another directory (packet class (b))"
    if e["steals"]:
        bits += "; MISBIND RISK: basename is bound at %s" % ",".join(g for g, _a in e["steals"])
    return bits


def write_json(path, doc):
    txt = json.dumps(doc, indent=1, ensure_ascii=False) + "\n"
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        f.write(txt)
    os.replace(tmp, path)


def do_allowlist(root, out_path, bootstrap, doc):
    bound = bound_goldens(load_rows(root))
    sidecars = sidecars_on_disk(root)
    orphans = [s for s in sidecars if twin_of(s) not in bound]
    mb = misbind_map(orphans, bound)
    if bootstrap:
        if os.path.exists(out_path):
            die("GATE: ERROR --bootstrap refuses to overwrite %s -- the allowlist is "
                             "created once, then edited by hand" % out_path)
        ev = classify(root, orphans, mb)
        doc = {
            "_about": "Known orphan `.match.bytes` sidecars, allowlisted by "
                      "tools/check_golden_binding.py. Adding an entry is a HAND edit; "
                      "orphan_baseline/ambiguous_baseline are the ratchet numbers.",
            "_predicate": "orphan iff `<sidecar minus .bytes>` is not the `golden` or `alias_goldens` "
                          "path of any status.json row (predicate D1 of the source packet)",
            "_source_packet": "docs/evidence/gate/evidence-orphan-sidecars-2026-10-19.md",
            "orphan_baseline": len(orphans),
            "ambiguous_baseline": len(mb),
            "orphans": {},
            "ambiguous_basename": {},
        }
        for p in orphans:
            e = ev[p]
            doc["orphans"][p] = {"reason": reason_for(e), "class": e["cls"], "row": e["row"],
                                 "state": e["state"], "blen": e["blen"], "occ": e["occ"],
                                 "pc_size": e["pc_size"], "delta": e["delta"],
                                 "live_sidecar": e["live"], "moved": e["moved"]}
        for p, steals in sorted(mb.items()):
            g, addrs = steals[0]
            doc["ambiguous_basename"][p] = {"would_bind_to": g, "would_bind_addr": addrs,
                                            "true_row": doc["orphans"][p]["row"]}
        write_json(out_path, doc)
        print("check_golden_binding: wrote %s (%d orphans, %d ambiguous)"
              % (out_path, len(orphans), len(mb)))
        return
    ev = classify(root, [p for p in doc["orphans"] if p in set(orphans)], mb)
    for p, e in ev.items():
        doc["orphans"][p].update({"class": e["cls"], "row": e["row"], "blen": e["blen"],
                                  "occ": e["occ"], "pc_size": e["pc_size"], "delta": e["delta"],
                                  "live_sidecar": e["live"], "moved": e["moved"]})
    write_json(out_path, doc)
    missing = [o for o in orphans if o not in doc["orphans"]]
    print("check_golden_binding: --regen refreshed evidence for %d of %d keys; REFUSED to add %d new "
          "orphan(s) (hand-edit the file and raise orphan_baseline to admit one)"
          % (len(ev), len(doc["orphans"]), len(missing)))
    for m in missing:
        print("   not added: %s" % m)


# ---------------------------------------------------------------------------- reporting
def main():
    ap = argparse.ArgumentParser(
        description="Guard: a `.match.bytes` sidecar may bind only to the golden PATH that names it "
                    "(G1..G5; see the module docstring).",
        formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=ROOT_DEFAULT, help="tree to audit (default: this repo)")
    ap.add_argument("--allowlist", default=None, help="default: <root>/%s" % ALLOW_REL.replace("\\", "/"))
    ap.add_argument("--json", action="store_true", help="emit the verdict as JSON")
    ap.add_argument("--selftest", action="store_true", help="run G5's both-directions non-vacuity "
                                                            "control and exit (writes nothing)")
    ap.add_argument("--quiet", action="store_true", help="skip advisory lines")
    ap.add_argument("--bootstrap", action="store_true", help="write a NEW allowlist from the current "
                                                             "orphan set (refuses if one exists)")
    ap.add_argument("--regen", action="store_true", help="refresh evidence of EXISTING keys only")
    a = ap.parse_args()
    root = os.path.abspath(a.root)
    allow_path = os.path.abspath(a.allowlist or os.path.join(root, ALLOW_REL))

    if a.selftest:
        return do_selftest(root)

    if a.bootstrap or a.regen:
        do_allowlist(root, allow_path, a.bootstrap,
                     None if a.bootstrap else load_allowlist(allow_path))

    doc = load_allowlist(allow_path)
    rows = load_rows(root)
    bound = bound_goldens(rows)
    sidecars = sidecars_on_disk(root)
    orphans, f1, adv = gate_binding(sidecars, bound, doc)
    f2, s2 = gate_ratchet(orphans, doc)
    mb, f3, s3 = gate_ambiguity(orphans, bound, doc)
    f4, n4 = gate_resolution(root)
    ceiling, ceiling_src = code_ceiling(root)
    f5, a5, s5, st5 = gate_filename_address(bound, rows, ceiling, ceiling_src, doc)
    advisories = adv + a5
    # A KNOWN offender is a finding that was adjudicated, not one that was dismissed: it prints even
    # under --quiet, and it is counted in the tally. Ordinary advisories stay quiet-suppressible.
    known_lines = [x for x in advisories if x.startswith(KNOWN_PREFIX)]
    other_lines = [x for x in advisories if not x.startswith(KNOWN_PREFIX)]

    constructible = set(g + SIDECAR_SUFFIX for g in bound)
    reach = ("constructible sidecar paths %d, of which on disk %d, intersecting the orphans %d"
             % (len(constructible), len(constructible & set(sidecars)),
                len(constructible & set(orphans))))
    findings = f1 + f2 + f3 + f4 + f5
    gates = [("G1", "BINDING", f1, "orphan sidecars %d, offenders %d" % (len(orphans), len(f1))),
             ("G2", "RATCHET", f2, s2),
             ("G3", "AMBIGUITY", f3, s3),
             ("G4", "RESOLUTION", f4, "; ".join(n4)),
             ("G5", "FILENAME-ADDRESS", f5, s5)]

    if a.json:
        print(json.dumps({"root": root, "population": {"goldens_named_by_ledger": len(bound),
                        "sidecars_on_disk": len(sidecars), "bound": len(sidecars) - len(orphans),
                        "orphans": len(orphans), "ambiguous": len(mb),
                        "filename_address": st5}, "reachability": reach,
                          "gates": [{"id": g, "name": n, "ok": not f, "summary": s, "findings": f}
                                    for g, n, f, s in gates],
                          "advisories": advisories,
                          "known_offenders_printed": len(known_lines),
                          "advisories_total": len(advisories),
                          "verdict": "FAIL" if findings else "PASS"}, indent=1))
        return 1 if findings else 0

    out = ["check_golden_binding  root=%s" % root,
           "  population: goldens named by the ledger %d | sidecars on disk %d | bound %d | orphans %d"
           % (len(bound), len(sidecars), len(sidecars) - len(orphans), len(orphans)),
           "  reachability (informational -- this is why the orphans are benign today): %s" % reach]
    for gid, name, f, summary in gates:
        out.append("  %s %-5s %s  %s" % (gid, "FAIL" if f else "PASS", name, summary))
        for line in f:
            out.append("      ! %s" % line)
    for line in known_lines:
        out.append("      * %s" % line)
    if not a.quiet:
        for line in other_lines:
            out.append("      - %s" % line)
    out.append("GATE: %s (%d finding(s), %d advisory/ies%s)"
               % ("FAIL" if findings else "PASS", len(findings), len(advisories),
                  ", %d known offender(s) PRINTED" % len(known_lines) if known_lines else ""))
    print("\n".join(out))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
