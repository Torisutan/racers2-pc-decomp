#!/usr/bin/env python3
"""check_dup_addr.py - address-keyed duplicate guard for the LEGO Racers 2 byte-match decomp.

WHY THIS EXISTS
---------------
A god-object's methods (e.g. cRenderer) are split across several OG `.obj`s / source files
(Rendering.cpp, Textures.cpp, Shadows.cpp, ...). A session organized by *class* rather than by
*.obj* can reconstruct the same OG function in two different `src/` files under two different
names -- and because names diverge, a name-based grep never catches it, and status.json (a dict
keyed by address) silently records only the last writer. The 2026-07-08 render/textures de-dup
(docs/ai/kickoff-textures-render-dedup.md) unwound exactly this, plus a nastier variant where the
same three DirectInput forwarders were reconstructed once in DInput.cpp and again (mislabeled) in
the render TU. The only stable identity is the **OG address**, so this tool audits BY ADDRESS.

WHAT IT CHECKS
--------------
Harvest, per `src/**/*.cpp`, every OG address that appears in a *definition marker* -- a comment
where the address is the FIRST token after `//` (`// FUN_004adfe0 -- ...`, or a trailing
`int Foo();  // FUN_004ba100`) or an inline `(OG 0x004adfe0, ...)` size marker -- attached to a
real DEFINITION (a body `{...}` or a standalone header comment; trailing `;`-declarations, i.e.
callee forward-decls, are skipped). Prose cross-references ("tail helper FUN_004ae480",
"vtable[0] = FUN_...") do not match, because other words sit between `//` and the token.

  HARD ERRORS (exit 1) -- unambiguous status.json corruption:
    * DANGLING   : a status.json `golden` path does not exist on disk.
    * SHARED-GOLD: two status.json entries point at the same `golden` file.

  ADVISORY / REVIEW (exit 0 unless --strict) -- may include legitimate COMDAT/ICF folds:
    * DUP        : one OG address is def-marked in >= 2 distinct src files. In this binary the
                   MSVC linker ICF-folds logically-distinct functions with identical bodies to one
                   address (e.g. `GetCameraMode(){return 3}` == a version-num getter), so a raw
                   cross-file hit is NOT proof of an accidental double-reconstruction -- it is a
                   review candidate. Confirm each is an intentional fold, then allowlist it.
    * MISATTRIB  : an address is def-marked in file X but status.json (matched) owns it under Y.
    * ORPHAN     : a `*.match` under src/**/goldens is referenced by no status.json entry
                   (blessed-but-untracked -- the SetAnimator/ClearAnimator symptom; actionable).
                   A golden that byte-matches an OG address ALREADY owned by another entry (an ICF
                   fold-alias -- e.g. anim GetElem folds onto specialchars GetSpecialCharIconCode)
                   cannot get its own address-keyed entry; list it in the owning entry's
                   `alias_goldens` array instead and it counts as tracked (no ORPHAN, no coverage).
    * SRC-MISSING: a matched status entry's `src` file is absent.

  ORPHAN-GOLDEN (exit 0 ALWAYS -- printed, never fatal, not even under --strict):
    * ORPHAN-GOLDEN: a `*.match` on disk that NO state=DONE row accounts for. This is the mirror of
      the coverage denominator: the byte gate and the coverage ratio both derive from DONE rows, so a
      golden outside that set is bytes that LOOK finished while nothing re-checks them. Measured
      2026-10-20 (hk-5): the corpus is 2144 goldens and 2139 DONE rows BECAUSE 5 goldens are
      ICF fold PROOFS filed under `alias_goldens` of a DONE row (their address is owned by another
      body, so they can never have their own row) -- an accounted surplus, not drift. A NEW one is
      either a fold alias that was never registered, a row regressed out of DONE, or a stale bless.
      Printed WITH the address, resolved BY PATH exactly like audit_bytematch.golden_index_full
      (row `golden` / `alias_goldens` -> `pc_addr`). Never by basename: golden filenames carry the
      function NAME only, mangled names repeat across TUs, and ICF aliases share a name, so a name
      join is not sound. A golden no row names at all prints `addr=UNRESOLVED` plus a HINT of the
      def-marked addresses in that directory -- a hint to check, never an asserted address.
    The last line always reconciles the two counts so they cannot drift silently again.

Addresses listed one-per-line in `docs/evidence/_audit/dup_allowlist.txt` (a `#` starts a comment)
suppress DUP/MISATTRIB for reviewed folds, so the review list converges to empty and a NEW
cross-file reconstruction stands out.

Run from the repo root:  python tools/check_dup_addr.py [--strict] [--json]
The AUTHORITATIVE real-time guard against accidental double-reconstruction is
`match_function_2.py --bless` (which refuses to bless an address already owned by another src);
this tool is the periodic / CI backstop. `--strict` fails on advisory findings too.
"""
from __future__ import annotations
import argparse, glob, json, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV    # single source of truth for row states (stdlib-only)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src")
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
ALLOWLIST = os.path.join(ROOT, "docs", "evidence", "_audit", "dup_allowlist.txt")
MATCHED_STATES = LV.MATCHED_STATES   # defined once in tools/ledger_vendor.py

# A definition marker: the OG address is the FIRST token right after `//` (line-start header OR
# trailing-declaration comment), or an inline `(OG 0x...` size marker. Prose refs have words
# between `//` and the token, so they do not match.
DEF_MARKERS = [
    re.compile(r"//\s*FUN_(00[0-9a-fA-F]{6})\b"),      # `// FUN_004adfe0 ...` header or trailing
    re.compile(r"\(OG\s+(?:FUN_|0x)?(00[0-9a-fA-F]{6})\b"),  # `(OG 0x004bffb0, ...)` size marker
]


def norm_addr(hex6: str) -> str:
    return "0x%08x" % int(hex6, 16)


def norm_path(p: str) -> str:
    return p.replace("\\", "/").lstrip("./").lower() if p else p


def rel(p: str) -> str:
    return os.path.relpath(p, ROOT).replace("\\", "/")


def _is_definition_line(line: str) -> bool:
    """A def marker counts as a real DEFINITION (not a forward-declaration of a callee that lives
    in another TU) when it is a standalone header comment (no code before `//`) or an inline body
    (`{` present). A trailing `;`-terminated declaration with no body is a forward-decl -> skip.
    This is what separates a genuine second reconstruction from the pervasive caller-forward-decl
    pattern (every caller annotates its callee with `// FUN_<addr>`)."""
    code = line.split("//", 1)[0]
    if "[declared-only]" in line:
        return False
    if "{" in code:                       # inline definition body
        return True
    if ";" in code:                       # forward declaration / prototype
        return False
    return True                           # standalone header comment (definition header) or sig line


def harvest_src() -> dict[str, set[str]]:
    """address -> set of src files that carry a DEFINITION marker for it (forward-decls excluded)."""
    owners: dict[str, set[str]] = {}
    for path in glob.glob(os.path.join(SRC, "**", "*.cpp"), recursive=True):
        r = rel(path)
        text = open(path, encoding="utf-8", errors="replace").read()
        for line in text.splitlines():
            if not _is_definition_line(line):
                continue
            for rx in DEF_MARKERS:
                for m in rx.finditer(line):
                    owners.setdefault(norm_addr(m.group(1)), set()).add(r)
    return owners


def load_status() -> dict:
    if not os.path.exists(STATUS):
        return {}
    return json.load(open(STATUS, encoding="utf-8")).get("functions", {})


def load_allowlist() -> set[str]:
    out: set[str] = set()
    if os.path.exists(ALLOWLIST):
        for line in open(ALLOWLIST, encoding="utf-8"):
            line = line.split("#", 1)[0].strip()
            if line:
                try:
                    out.add(norm_addr(line[2:] if line.lower().startswith("0x") else line))
                except ValueError:
                    pass
    return out


def golden_owner_index(status: dict) -> dict[str, list[dict]]:
    """norm golden PATH -> EVERY status row that names it, with that row's state and address.

    This is the join `audit_bytematch.golden_index_full` uses: a row claims a golden either as its
    own `golden` or from inside its `alias_goldens` array, and the ADDRESS is that row's `pc_addr`.
    Joined BY PATH, never by basename -- basename joins collide (2,132 constructible paths vs 92
    orphan sidecars, tools/check_golden_binding.py) and would credit the wrong function."""
    out: dict[str, list[dict]] = {}
    for key, e in status.items():
        if not isinstance(e, dict):
            continue
        claims = [("golden", e.get("golden"))]
        claims += [("alias_goldens", a) for a in (e.get("alias_goldens") or [])]
        for role, g in claims:
            if g:
                out.setdefault(norm_path(g), []).append(
                    {"row": key, "role": role, "state": e.get("state"),
                     "addr": e.get("pc_addr"), "src": e.get("src")})
    return out


def orphan_goldens(status: dict, goldens_on_disk: list[str],
                   src_owners: dict[str, set[str]]) -> tuple[list[dict], dict]:
    """Every golden on disk that no state=DONE row accounts for, + the count reconciliation.

    ACCOUNTED = at least one row names the golden (as `golden` or `alias_goldens`) AND that row is
    state=DONE. Alias claims count: a fold proof deliberately has no row of its own (its address is
    owned by the body it folds onto) but the DONE owner row still puts its bytes under the byte gate.
    Advisory only -- the caller must never fold these into `hard` or into the --strict failure."""
    owners = golden_owner_index(status)
    findings: list[dict] = []
    for gp in goldens_on_disk:
        claims = owners.get(norm_path(gp)) or []
        if any(str(c.get("state")) == "DONE" for c in claims):
            continue
        done = [c for c in claims if str(c.get("state")) == "DONE"]
        if claims:
            # Named by a row, but that row is not DONE: a regressed claim, or an alias registered
            # against a row nobody finished.
            findings.append({"kind": "ORPHAN-GOLDEN", "golden": gp,
                             "addr": claims[0].get("addr") or "UNRESOLVED",
                             "why": "named by a row that is not state=DONE",
                             "claims": [{"row": c["row"], "state": c["state"], "role": c["role"]}
                                        for c in claims]})
        else:
            # No row names it -> no address is ASSERTABLE. Offer the directory's def-marked
            # addresses as a place to look, explicitly labelled a hint.
            d = os.path.dirname(gp)
            hint = sorted(a for a, fs in src_owners.items()
                          if any(norm_path(f).startswith(norm_path(d) + "/") for f in fs))
            findings.append({"kind": "ORPHAN-GOLDEN", "golden": gp, "addr": "UNRESOLVED",
                             "why": "no status.json row names this golden path at all",
                             "claims": [],
                             "hint_def_marked_in_dir": hint[:8],
                             "hint_note": "def-marked addresses in this goldens dir's own directory "
                                          "-- a HINT to investigate, NOT an asserted address"})
    done_rows = sum(1 for e in status.values()
                    if isinstance(e, dict) and str(e.get("state")) == "DONE")
    done_with_golden = sum(1 for e in status.values() if isinstance(e, dict)
                           and str(e.get("state")) == "DONE" and e.get("golden"))
    alias_entries = sum(len(e.get("alias_goldens") or []) for e in status.values()
                        if isinstance(e, dict))
    acct = len(goldens_on_disk) - len(findings)
    return findings, {"goldens_on_disk": len(goldens_on_disk),
                      "accounted_by_done_row": acct,
                      "unaccounted": len(findings),
                      "done_rows": done_rows,
                      "done_rows_with_own_golden": done_with_golden,
                      "alias_golden_entries_in_ledger": alias_entries,
                      "done_rows_without_golden": done_rows - done_with_golden}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--strict", action="store_true", help="advisory findings fail too (exit 1)")
    ap.add_argument("--json", action="store_true", help="emit findings as JSON")
    a = ap.parse_args()

    src_owners = harvest_src()
    status = load_status()
    allow = load_allowlist()

    hard: list[dict] = []       # status.json corruption -> always fail
    adv: list[dict] = []        # review candidates (COMDAT folds, untracked goldens) -> --strict

    # DUP: one address def-marked in >= 2 src files (may be an intentional ICF/COMDAT fold)
    for addr, files in sorted(src_owners.items()):
        if len(files) > 1 and addr not in allow:
            adv.append({"kind": "DUP", "addr": addr, "files": sorted(files)})

    # status.json cross-checks
    golden_users: dict[str, list[str]] = {}
    for addr, e in status.items():
        state = e.get("state")
        src = e.get("src")
        gold = e.get("golden")
        if gold:
            golden_users.setdefault(norm_path(gold), []).append(addr)
            if not os.path.exists(os.path.join(ROOT, gold)):
                hard.append({"kind": "DANGLING", "addr": addr, "golden": gold})
        # alias_goldens: ICF fold-alias proofs that byte-match this already-owned address. They
        # count as tracked (suppresses ORPHAN) but are NOT separate coverage (the address is one
        # entry). Still DANGLING-checked so a deleted alias golden is caught.
        for ag in (e.get("alias_goldens") or []):
            golden_users.setdefault(norm_path(ag), []).append(addr)
            if not os.path.exists(os.path.join(ROOT, ag)):
                hard.append({"kind": "DANGLING", "addr": addr, "golden": ag})
        if LV.is_vendor(e):
            for f in ("golden", "src", "backend", "flags", "match"):
                if e.get(f):
                    hard.append({"kind": "VENDOR-FIELD", "addr": addr, "field": f,
                                 "value": str(e.get(f))[:60]})
        if state in MATCHED_STATES and src:
            if not os.path.exists(os.path.join(ROOT, src)):
                adv.append({"kind": "SRC-MISSING", "addr": addr, "src": src})
            marked = src_owners.get(addr, set())
            other = {f for f in marked if norm_path(f) != norm_path(src)}
            if other and addr not in allow:
                adv.append({"kind": "MISATTRIB", "addr": addr, "status_src": src,
                            "def_marked_in": sorted(other)})

    # SHARED-GOLD: same golden path used by >1 address
    for gold, addrs in sorted(golden_users.items()):
        if len(addrs) > 1:
            hard.append({"kind": "SHARED-GOLD", "golden": gold, "addrs": sorted(addrs)})

    # The golden corpus, enumerated ONCE and reused by both golden views below. `.match.bytes`
    # sidecars are NOT goldens -- they are the byte twin of one, gated by check_golden_binding.py.
    on_disk = sorted(rel(g) for g in glob.glob(os.path.join(SRC, "**", "goldens", "*.match"),
                                               recursive=True)
                     if not g.endswith(".bytes"))

    # ORPHAN: golden files on disk not referenced by any status entry. Both sides go through
    # norm_path -- `referenced` is keyed by it, and `on_disk` carries the display (case-preserving)
    # path, so comparing them raw reports EVERY golden as untracked.
    referenced = set(golden_users.keys())
    for gp in on_disk:
        if norm_path(gp) not in referenced:
            adv.append({"kind": "ORPHAN", "golden": gp})

    # ORPHAN-GOLDEN: goldens outside the state=DONE set. PRINT-ONLY by construction -- it goes into
    # neither `hard` nor `adv`, so it cannot fail the run, not even under --strict. See the docstring.
    orph, gold_counts = orphan_goldens(status, on_disk, src_owners)

    if a.json:
        print(json.dumps({"hard": hard, "advisory": adv, "orphan_golden": orph,
                          "goldens": gold_counts}, indent=2))
    else:
        for f in hard:
            if f["kind"] == "DANGLING":
                print(f"HARD  DANGLING    {f['addr']} golden missing on disk: {f['golden']}")
            elif f["kind"] == "SHARED-GOLD":
                print(f"HARD  SHARED-GOLD {f['golden']} used by {', '.join(f['addrs'])}")
            elif f["kind"] == "VENDOR-FIELD":
                print(f"HARD  VENDOR-FIELD {f['addr']} state VENDORED but carries {f['field']}="
                      f"{f['value']} -- a vendor row must have no golden/src/backend/flags/match")
        for f in adv:
            if f["kind"] == "DUP":
                print(f"ADV   DUP         {f['addr']} def-marked in {len(f['files'])} files: "
                      f"{', '.join(f['files'])}  (ICF fold? allowlist if intentional)")
            elif f["kind"] == "MISATTRIB":
                print(f"ADV   MISATTRIB   {f['addr']} status.src={f['status_src']} but def-marked in "
                      f"{', '.join(f['def_marked_in'])}")
            elif f["kind"] == "ORPHAN":
                print(f"ADV   ORPHAN      golden not tracked in status.json: {f['golden']}")
            elif f["kind"] == "SRC-MISSING":
                print(f"ADV   SRC-MISSING {f['addr']} src not on disk: {f['src']}")
        for f in orph:
            print(f"ORPHAN-GOLDEN {f['addr']:<12} {f['golden']}  ({f['why']}) "
                  f"[advisory: never fails this tool]")
            for c in f["claims"]:
                print(f"                  claimed by row {c['row']} state={c['state']} "
                      f"as {c['role']}")
            if f.get("hint_def_marked_in_dir"):
                print(f"                  HINT (not asserted) def-marked in this dir: "
                      f"{', '.join(f['hint_def_marked_in_dir'])}")
        gc = gold_counts
        print(f"\nGOLDENS {gc['goldens_on_disk']} on disk = {gc['accounted_by_done_row']} "
              f"accounted by a state=DONE row + {gc['unaccounted']} ORPHAN-GOLDEN. Ledger: "
              f"{gc['done_rows']} DONE rows, {gc['done_rows_with_own_golden']} with their own "
              f"`golden`, {gc['alias_golden_entries_in_ledger']} `alias_goldens` fold proof(s)"
              + (f", {gc['done_rows_without_golden']} DONE row(s) WITHOUT a golden"
                 if gc["done_rows_without_golden"] else "") + ".")
        print(f"{len(hard)} hard error(s), {len(adv)} advisory finding(s), "
              f"{len(orph)} ORPHAN-GOLDEN (advisory only). "
              f"harvested {len(src_owners)} def-marked addresses across src/ "
              f"({len(allow)} allowlisted).")

    # ORPHAN-GOLDEN is deliberately absent here: an advisory that can fail a gate gets worked around.
    fail = bool(hard) or (a.strict and bool(adv))
    return 1 if fail else 0


if __name__ == "__main__":
    raise SystemExit(main())
