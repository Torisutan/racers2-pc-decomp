#!/usr/bin/env python3
"""audit_bytematch.py - re-verify byte-DONE goldens under the STRICT skeleton + BYTE LAYER.

The v1 goldens were blessed under the old all-immediates-masked skeleton, which is blind to a wrong
struct offset / immediate (masked to '#') and never compared actual bytes. This sweep re-checks each
v1 golden LIVE against its OG slice (status.json pc_addr/pc_size) under match_function_2's strict norm
+ byte layer, so a genuinely-not-byte-identical "DONE" would surface.

Per golden (address-resolved, so sibling accessors are not confused):
  1. Slice the OG at [pc_addr, pc_addr+pc_size) and validate it against the golden's LEGACY skeleton.
     If they DISAGREE, the live whole-exe linear disasm desynced (typically through an embedded .text
     data dword before the function) -> the slice is unreliable; report SLICE and skip (the golden,
     blessed via an aligned --og-lst, is the truth; verify_tu still covers it).
  2. Among the TU's functions whose legacy skeleton equals the golden (the sibling set), resolve the
     right one as the candidate whose STRICT skeleton (byte-folded) matches the address slice.
  3. Verdict:
       BYTE-OK   strict skeleton matches (bytes identical / reloc-folded)   -> a real byte-match
       STRICT    no candidate strict-matches: a masked offset/immediate the old norm hid
       BYTEDIFF  skeleton matches but unmasked bytes differ: a hidden byte difference
       TARGET-SHORT  the golden pins FEWER bytes than the row's pc_size: blessed from a cut
                     disassembly, so it does not pin the whole function. Never allowlistable.
       TARGET-LONG   the golden pins MORE bytes than pc_size.
       UNVERIF       the golden cannot state a pinned length (v1 with no .bytes sidecar). Reported,
                     NOT gated: 395 legitimate goldens are in this class by construction.
       SLICE     live OG slice disagrees with the golden (linear-sweep desync) -> unverifiable here
       NOLABEL   no compiled function reproduces it in any of the TU's build variants
       NOINFO    the status.json entry lacks pc_addr/pc_size
       FIXUP-BAD the body's masked `jmp/call #` target provably is NOT the OG's target. The strict
                 skeleton MASKS a control-flow operand and the obj is never linked, so before this
                 verdict a golden could be satisfied by a call to the WRONG function -- that is how a
                 5-byte trap stub once passed for an unimplemented function. The obj's own /RELOCATIONS
                 records name what our instruction actually calls; verify_tu.check_fixups compares that
                 against the OG's target (see its block comment for the tiers and the residual classes).
                 A fixup that CANNOT be resolved is counted as a named FIXUP-* residual, never silently
                 passed and never gated: unresolvable is not divergence.

GATE: every verdict other than BYTE-OK fails, unless the golden is in the hand-verified allowlist.
A golden that could not be CHECKED is UNVERIFIED, not clean -- SLICE/NOLABEL/NOINFO were counted but
not gated until 2026-07-21, and that is precisely where 4 real byte bugs hid (cBonusGameManager::Build
and ::UpdateObject, then DebugHandling's LogInit and WriteErrorMessage).

Both v1 and v2 goldens are re-checked live. Each source is compiled once per DISTINCT (backend, flags)
build variant recorded for its functions in status.json, so a `pack` function inside a base TU or a
`/O2 /Oy-` function inside a default-flags TU resolves instead of reading as NOLABEL.

A row whose state is VENDORED contributes nothing here: it has no golden and no build variant, and
verify_tu.pinned_variants()/pinned_backends() ignore vendor rows, so a vendor band is never compiled
and can never gate FAIL. See docs/evidence/_audit/vendored-tool-support-spec-2026-10-16.md.

Usage:
  python tools/audit_bytematch.py --dir src/models --inc <abs include>   # one/several TUs
  python tools/audit_bytematch.py --all --inc <abs include>              # every TU with goldens
"""
from __future__ import annotations
import argparse, collections, os, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import json  # noqa: E402
import match_function_2 as M  # noqa: E402
import verify_tu as V         # split_obj_funcs / goldens_for / variants_for / strict_verdict  # noqa: E402
import safe_write as SW      # atomic, verified, NON-EMPTY writes for --gen-exempt             # noqa: E402


def golden_index_full() -> dict:
    """repo-relative golden PATH -> {va, size}. Keyed by full path (not basename) so common golden
    names that recur across TUs (GetObjectSize.match, End.match, ...) don't collide.

    A row's `alias_goldens` are indexed too, not just its `golden`. A dup-addr / ICF-fold
    adjudication RETIRES a golden by moving its path out of `golden` and into the row's
    `alias_goldens` array -- the file stays on disk as the fold proof, while the row still owns the
    address, the size and the body that must reproduce those bytes. Indexing only `golden` made
    every retired alias resolve to no va/size, so the gate called it NOINFO ("could not be checked
    at all"), which by the project rule is UNVERIFIED and therefore gate-failing: two retired
    sDirectoryName aliases held the whole byte gate at rc=1 on 2026-10-18 for that reason alone.
    An alias is checked against the SAME address and bytes as its survivor -- that is the point, it
    is what keeps the fold proof live instead of frozen at bless time. A path that is some row's
    direct `golden` always wins over another row's alias entry, so this can never re-point a live
    golden (measured 2026-10-18: zero alias/direct path collisions exist today; the ordering makes
    that structural rather than luck)."""
    p = os.path.join(M.ROOT, "docs", "evidence", "_audit", "status.json")
    if not os.path.exists(p):
        return {}
    idx = {}
    rows = list(json.load(open(p, encoding="utf-8")).get("functions", {}).values())
    # Pass 1 indexes alias_goldens, pass 2 the direct golden, so a direct golden OVERWRITES any
    # alias claim on the same path. setdefault in pass 1 keeps the first row that claimed an alias.
    for alias_pass in (True, False):
        for r in rows:
            info = {"va": r.get("pc_addr"), "size": r.get("pc_size"),
                    "src": (r.get("src") or "").replace("\\", "/").lower()}
            if alias_pass:
                for a in (r.get("alias_goldens") or []):
                    if a:
                        idx.setdefault(a.replace("\\", "/").lower(), dict(info, alias_of=r.get("golden")))
            elif r.get("golden"):
                idx[r["golden"].replace("\\", "/").lower()] = info
    return idx


# The byte-aware verdict now lives in verify_tu so the TU sweep and this audit share ONE definition.
strict_verdict = V.strict_verdict


def cand_src(k) -> str:
    """A candidate key's compiland, in the form gidx/status.json store a row's `src`."""
    return V.src_key(k[0])


def targets_proven(ctx) -> bool:
    """Is EVERY masked direct branch/call target of this candidate positively identified? check_fixups counts an
    unresolved target as a residual and passes it; a candidate accepted in place of a closer look-alike, or on the
    declared address of a function-local static, gets no such benefit (audit-addend-4a2550, 24.12.2026). Proven = the symbol our own fixup
    names is the one pinned for retail's target row, or its body reproduces that row's bytes."""
    if ctx is None:
        return False
    for i, og in enumerate(ctx.og_tr):
        sk = M.norm_insn(og[2])
        ct = V.ct_target(sk)
        if not ct or "#" not in sk:
            continue
        dec, ours = V.rel_disp_of(ctx.og_tr, i), V.rel_disp_of(ctx.ours_tr, i)
        if not ct[1] or dec is None or ours is None:
            return False
        fx = ctx.reloc_at(ctx.ours_tr[i][0] + ours[1])
        if fx is None:
            if ours[0] != dec[0]:
                return False
            continue
        row = ctx.row_at(og[0] + len(og[1]) // 2 + dec[0])
        if row is None or not (ctx.pin(row) == fx[1] or ctx.byte_match(row, fx[1])):
            return False
    return True


def attribute_bok(verdicts, own_src, is_alias, credited=None):
    """WHICH of our own functions, if any, does this golden's BYTE-OK actually credit?

    WHY THIS EXISTS (item hk-fix-pool-order-candidate-credit, 2026-10-19). The candidate pool is the
    whole TU DIRECTORY, so identical twins in sibling .cpp files all answer the same golden, and the
    sweep named whichever the dict yielded first: `ok = next((v for v in verdicts if v[1] ==
    "BYTE-OK"), None)`. Measured on the 2026-10-19 pool dump (2,132 census records): of 2,081 BYTE-OK
    goldens, 242 have >= 2 BYTE-OK candidates, and the pool-order pick named a SIBLING compiland in 74
    of them. "BYTE-OK" is a per-GOLDEN byte fact and stays true -- SOME compiled function reproduces
    these exact bytes at this address -- but the NAME was an artifact of enumeration order.

    Candidate identity is (label, compiland): an obj-local label like `_$E5` means nothing without its
    file, and two BUILD VARIANTS of one function are ONE candidate, not two.

    Returns (cls, credited_key_or_None, ["compiland::label", ...]) listing EVERY candidate:
      UNIQUE   one candidate answers and it is the ledger's own compiland
      OWN      >1 answer, exactly ONE from the ledger's own compiland -> credit that one
      AMBIG    >1 distinct candidates from the ledger's own compiland (twins in the same .cpp): the
               compiland is proven, the SYMBOL is not -> credit NOBODY, name every candidate
      UNOWNED  candidates answer but NONE comes from the compiland the ledger owns at this address ->
               the owner does not reproduce its own bytes: a real mis-attribution, never a silent pass
      NOSRC    the row names no `src`, so nothing can be attributed to it
      ALIAS    another row claims this golden via `alias_goldens`; its owner is that row's compiland,
               usually in another TU, so ownership is reported here, never gated as a byte failure
      NOBYTE   nothing strict-matched
    """
    seen, bok = set(), []
    for v in verdicts:
        if v[1] != "BYTE-OK":
            continue
        pair = (v[0][3], cand_src(v[0]))
        if pair in seen:
            continue
        seen.add(pair)
        bok.append((pair, v[0]))
    all_c = sorted("%s::%s" % (p[1], p[0]) for p, _k in bok)
    if not bok:
        return ("NOBYTE", credited, all_c)
    if is_alias:
        return ("ALIAS", None, all_c)
    if not own_src:
        return ("NOSRC", None, all_c)
    own = [(p, k) for p, k in bok if p[1] == own_src]
    if len(own) == 1:
        return ("UNIQUE" if len(bok) == 1 else "OWN"), own[0][1], all_c
    if len(own) > 1:
        return ("AMBIG", None, all_c)
    return ("UNOWNED", None, all_c)



HEXDIGITS = set("0123456789abcdefABCDEF")


def pinned_length(gpath: str, is_v2: bool, gpairs: list):
    """How many OG BYTES this golden actually pins, or None if the artifact cannot say.

    WHY THIS EXISTS (hk-gate-must-check-pinned-length). The strict skeleton + byte layer compares the
    golden against the OG slice INSTRUCTION SET TERMS, so a golden that stops early -- blessed while the
    disassembly was cut mid-epilogue -- simply has fewer lines and agrees with itself on every line it
    does have. It cannot see its own missing tail. `audit_golden_target.py` catches that by summing the
    per-instruction lengths against pc_size; the byte GATE could not, which is how 39 rows passed a green
    gate while their sidecars dropped the function's own `ret`/`retn` (measured 2026-10-17). This is the
    same check, moved into the gate.

    v2: EVERY line carries a declared `|<len>`, which is authoritative even on a line whose bytes field
    is masked (the golden holds no bytes there but still pins the length). Summing the *byte fields*
    instead UNDER-counts by exactly the masked lines -- measured: 496 of 1681 v2 goldens look "short"
    that way while all 1681 are in fact length-exact. Never do that here.
    v1: no per-instruction lengths at all. Only a HEX-ASCII `<golden>.bytes` sidecar states a length.
    v1 without a sidecar: genuinely unknowable -> None, which the caller reports as UNVERIF and does
    NOT gate. The 395 sidecar-less v1 goldens are unverifiable-by-construction, not failures.
    """
    if is_v2:
        total = 0
        for _skel, _bytes in gpairs:
            tail = _skel.rsplit(" |", 1)
            if len(tail) < 2:
                return None                      # carries no lengths -> not measurable
            try:
                total += int(tail[1].strip())
            except ValueError:
                return None
        return total
    sp = gpath + ".bytes"
    if not os.path.exists(sp):
        return None
    txt = "".join(open(sp, "rb").read().decode("ascii", "replace").split())
    if not txt or len(txt) % 2 or any(c not in HEXDIGITS for c in txt):
        return None                              # undecodable sidecar -> cannot state a length
    return len(txt) // 2


def all_golden_dirs() -> list:
    out = []
    for root, _dirs, files in os.walk(os.path.join(M.ROOT, "src")):
        if os.path.basename(root) == "goldens" and any(f.endswith(".match") for f in files):
            out.append(os.path.dirname(root))
    return sorted(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dir", action="append", default=[], help="TU directory (repeatable)")
    ap.add_argument("--src", action="append", default=[],
                    help="a single .cpp to gate (repeatable). Same per-golden checks as --dir, but only "
                         "this TU is compiled and only ITS goldens are examined -- for directories that "
                         "have outgrown a single command's time budget (src/bonusgame did, t291). "
                         "NOTE this gates ONE TU, not the directory: the dir's other TUs stay UNVERIFIED, "
                         "so say so rather than reporting the dir clean.")
    ap.add_argument("--all", action="store_true", help="sweep every src/**/ dir that has goldens")
    ap.add_argument("--inc", action="append", default=[])
    ap.add_argument("--flags", default=None, help="force one flag string; default = each function's "
                                                  "pinned flags from status.json")
    ap.add_argument("--quiet", action="store_true", help="suppress SLICE/AMBIG-free progress; show findings")
    ap.add_argument("--exempt", default=os.path.join(M.ROOT, "docs", "evidence", "_audit", "strict_exempt.json"),
                    help="allowlist of goldens that are genuine byte-matches but cannot be strict-auto-verified "
                         "(reloc-render addends, based-global addressing, linear-sweep desync). Default: "
                         "docs/evidence/_audit/strict_exempt.json. These do NOT fail the gate.")
    ap.add_argument("--gen-exempt", metavar="PATH",
                    help="instead of gating, WRITE every current STRICT/SLICE to PATH as a fresh allowlist "
                         "(each entry MUST be hand-verified benign before committing -- a real bug would be "
                         "auto-exempted otherwise).")
    ap.add_argument("--no-reloc-verify", dest="reloc_verify", action="store_false",
                    help="skip relocation-field verification (linked(symbol) + addend == the OG's "
                         "imm32). ON by default: it turns a masked operand into a CHECK that can "
                         "fail, and closes a STRICT diff whose bytes all lie inside a PROVEN field. "
                         "Use this only to reproduce a pre-verification verdict.")
    ap.add_argument("--attrib-json", metavar="PATH",
                    help="after gating, write the ATTRIBUTION census (per uncreditable BYTE-OK golden: "
                         "its address, the ledger compiland, the class, and EVERY byte-identical "
                         "candidate) as JSON to PATH. Opt-in: a plain gate run writes no files, and the "
                         "census NEVER affects a verdict.")
    ap.add_argument("--fixup-json", metavar="PATH",
                    help="after gating, write the FIXUP-TARGET census (proven vs named-residual counts "
                         "for masked branch/call targets) as JSON to PATH. Opt-in: a plain gate run "
                         "writes no files. The census NEVER affects the verdict.")
    ap.add_argument("--xobj-extra", action="append", default=[], metavar="SRC.CPP",
                    help="extend the relocation TARGET-IDENTITY scope with this compiland (repeatable). "
                         "A gated call into a TU OUTSIDE the gated directory can only have its target "
                         "named if that TU's definitions are in scope (0x00480cd0 calls a function that "
                         "lives in src/camerashaker). This adds definitions to the identity index ONLY: "
                         "no candidate pool entry, no golden, no ownership, so it cannot move a byte "
                         "verdict or a credit -- it can only name what an operand points at.")
    a = ap.parse_args()
    try:
        sys.stdout.reconfigure(line_buffering=True)   # stream findings so a long --all survives a kill
    except (AttributeError, ValueError):
        pass
    dirs = a.dir or (all_golden_dirs() if a.all else [])
    if not dirs and not a.src:
        print("error: pass --dir <tu> (repeatable), --src <file.cpp> (repeatable), or --all",
              file=sys.stderr)
        return 2
    # units: (display label, [source files]). --dir expands to every .cpp in the directory; --src is
    # an explicit single TU. A --dir that is really a FILE used to print "(skip missing dir)" and then
    # fall through to "GATE: PASS" with nothing checked -- see the vacuous-pass guard at the end.
    units = []
    bad_paths = []
    for d in dirs:
        if os.path.isfile(d) and d.endswith((".cpp", ".c")):
            bad_paths.append(f"{d} is a FILE -- use --src for a single TU, --dir takes a directory")
            continue
        if not os.path.isdir(d):
            bad_paths.append(f"{d} is not a directory")
            continue
        units.append((d, sorted(os.path.join(d, f) for f in os.listdir(d)
                                if f.endswith((".cpp", ".c"))), None))
    for s in a.src:
        if not os.path.isfile(s):
            bad_paths.append(f"{s} is not a file")
            continue
        # The goldens directory is SHARED across a dir's TUs, so listing it would pull in every
        # sibling's goldens and report them NOLABEL (they compile from other sources). Scope by
        # status.json OWNERSHIP instead -- the row's `src` -- which is the same by-address authority
        # the rest of this tool uses.
        units.append((s + "  [single TU -- the rest of its dir is NOT gated]", [s],
                      os.path.relpath(s, M.ROOT).replace("\\", "/").lower()))
    if bad_paths:
        # HARD ERROR, never a skip: a gate that silently drops its target still printed PASS.
        for m in bad_paths:
            print(f"error: {m}", file=sys.stderr)
        return 2
    # ZERO-SOURCE GUARD: abort BEFORE the OG disasm and before CL.EXE on a missing / 0-byte
    # source. An empty TU compiles "clean", so a truncated source used to yield a plausible
    # BYTE-OK/NOLABEL table: on 2026-10-17 the 0-byte src/brick/BrickBuilder.cpp read as a
    # 12-golden regression instead of "I could not read the input". A gate that reports findings
    # instead of a missing input hides data loss. See M.require_live_source.
    dead = []
    for _u, unit_srcs, _o in units:
        for s in unit_srcs:
            if not os.path.isfile(s):
                dead.append(f"ZERO-BYTE SOURCE: {s} does not exist -- refusing to sweep")
            elif os.path.getsize(s) == 0:
                dead.append(f"ZERO-BYTE SOURCE: {s} is 0 bytes -- source is empty "
                            f"-- refusing to sweep")
    if dead:
        for m in dead:
            print(f"error: {m}", file=sys.stderr)
        return 2
    inc = [os.path.abspath(p) for p in a.inc]
    og_lines = M.og_disasm_cached()
    gidx = golden_index_full()
    exempt = {}
    if not a.gen_exempt and os.path.exists(a.exempt):
        exempt = {k.replace("\\", "/").lower(): v for k, v in json.load(open(a.exempt, encoding="utf-8")).items()}
    gen = {}   # repo-rel golden path -> reason, when --gen-exempt
    # TARGET-IDENTITY extra scope. Every object the run builds is indexed for the callee-identity
    # resolution in match_function_2.reloc_verify (see its CalleeIndex): an operand whose symbol lives in
    # a compiland that was never built has no bytes anywhere the arbiter can read, so it stays a counted
    # residual. --xobj-extra adds named compilands to THAT index only -- never to the candidate pool, the
    # golden set, or ownership -- so it can name an operand's target but cannot create or clear a finding.
    extra_objs = []
    for xs in (a.xobj_extra or []):
        xp = os.path.abspath(xs)
        if not os.path.isfile(xp):
            print(f"error: --xobj-extra {xs} is not a file", file=sys.stderr)
            return 2
        M.require_live_source(xp)
        variants = V.variants_for(xp, forced_flags=a.flags) or [("base", M.DEFAULT_FLAGS)]
        for be, fl in variants:
            try:
                extra_objs.append(open(M.compile_obj(xp, be, fl, inc), "rb").read())
            except (SystemExit, OSError) as e:
                print(f"  identity scope: {xs} backend={be} flags={fl} yielded no object ({e})",
                      file=sys.stderr)

    n_ok = 0
    counts = collections.Counter()          # verdict -> count (STRICT/BYTEDIFF/SLICE/NOLABEL/NOINFO/EXEMPT)
    rl_census = collections.Counter()       # relocation-field arithmetic: closed / failed / unresolved
    upgraded = []                           # STRICT/BYTEDIFF rows closed by verified reloc fields
    reattributed = []                       # goldens re-attributed to the candidate whose fields close
    # FIXUP-TARGET census: how many masked branch/call targets were PROVEN right (FIXUP-OK-*) and how
    # many could not be resolved from the object file (FIXUP-XREF / FIXUP-DATA / FIXUP-UNMATCHED / ...).
    # Residuals are UNVERIFIED, not clean, and they are deliberately NOT part of `bad` -- see the block
    # comment on verify_tu.check_fixups for why an unresolvable fixup must not gate-fail.
    fx_census = collections.Counter()
    seen = set()
    attr_counts = collections.Counter()        # attribution class -> count over BYTE-OK goldens
    attr_rows = collections.defaultdict(list)  # class -> [(golden, va, ledger src, [all candidates])]
    unit_t0, unit_prev = time.time(), None
    for d, srcs, own_src in units:
        if unit_prev is not None:                  # seconds per unit: audit_parallel balances its shards on these
            print(f"UNIT-TIME {time.time() - unit_t0:.1f} {unit_prev}")
        unit_t0, unit_prev = time.time(), d
        pool = {}                                  # key (src,backend,flags,label) -> triples
        legacy = {}                                # key -> legacy skeleton
        fx_of = {}                                 # (src,backend,flags) -> that obj's fixup records
        obj_of = {}                                # (src,backend,flags) -> that obj's BYTES (COFF)
        # Compile each file once per DISTINCT (backend, flags) variant its functions were matched
        # under -- a per-function `pack` backend or a `/O2 /Oy-` flag set inside an otherwise base/sp5
        # TU used to read as NOLABEL here, which the gate merely counted. See V.pinned_variants.
        for s in srcs:
            # Re-check OUTSIDE the try/except SystemExit below: a source truncated MID-run must
            # abort the gate, not be swallowed as "(compile failed)" and counted as NOLABEL.
            M.require_live_source(s)
            for be, fl in V.variants_for(s, forced_flags=a.flags):
                try:
                    obj = M.compile_obj(s, be, fl, inc)
                    lines = M.disasm(obj, be)
                    # EAGER, and valid only until the NEXT compile of this basename: `compile_obj`
                    # writes every variant to the SAME shared <cache>/build/<basename>.obj, so an obj
                    # PATH outlives its contents. Parsing the /RELOCATIONS + /SYMBOLS records here,
                    # beside the disasm taken from the same bytes, is what keeps a candidate's triples
                    # and its relocations from two different compiles (measured: resolving them lazily
                    # by path produced 3 false FIXUP-BADs in src/ai, whose TU has 2 build variants).
                    fx_of[(s, be, fl)] = V.obj_fixups(obj, be)
                    # BYTES, never the path: `compile_obj` writes every variant of a basename into
                    # the same <cache>/build/<basename>.obj, so a path silently reads a LATER
                    # variant's relocations (3 bogus RELOC-FAILs in src/story, 2026-10-18).
                    obj_of[(s, be, fl)] = open(obj, "rb").read()
                except M.ToolchainSetupError:
                    # A missing include dir is NOT a golden verdict. Do not swallow it into NOLABEL
                    # the way an ordinary per-TU compile failure is: abort the whole sweep instead, so
                    # a run that compiled nothing can never be read as a pool re-gate.
                    print("GATE ABORTED: the toolchain could not start; no verdict from this run is "
                          "valid (see COMPILE FAILED above).", file=sys.stderr)
                    raise
                except SystemExit:
                    print(f"  (compile failed: {s}  backend={be} flags={fl})")
                    continue
                for label, tr in V.split_obj_funcs(lines).items():
                    key = (s, be, fl, label)
                    pool[key] = tr
                    legacy[key] = M.skels_legacy(tr)
        # FIXUP-TARGET inputs: the label-keyed shapes verify_tu.FixupCtx wants, plus the per-file index
        # it uses to ask "did the file that OWNS the target row reproduce those bytes?" (tier A).
        pool_lbl: dict = {}                        # label -> (src, triples)
        pool_of: dict = {}                         # label -> src
        # Sorted, not pool order: an obj-local label (`_$E5`) can exist in SEVERAL files, and which one
        # pool_of reports decides the file check_fixups credits or blames for a masked target. Iterating
        # the dict made that an artifact of compile order -- 31 goldens in the 2026-10-19 census carry a
        # label that collides across files (weapons 15, car 14, bonusgame 2).
        for key in sorted(pool, key=lambda k: (cand_src(k), str(k[1]), str(k[2]), k[3])):
            tr = pool[key]
            pool_lbl.setdefault(key[3], (key[0], tr))
            pool_of.setdefault(key[3], key[0])
        by_src = V._index_by_src(pool_lbl)         # src -> [(label, triples)]
        # A file built under several variants has one body per variant, and the maps above keep only the first
        # (`pack` before `sp5`). A call inside a candidate reaches the body of the candidate's OWN object, so its
        # context sees that variant's functions first (CarLockData.cpp 24.12.2026: a false FIXUP-BAD).
        by_var: dict = {}                          # (backend, flags) -> (label map, per-file index)
        for var in {k[1:3] for k in pool} if len({k[1:3] for k in pool}) > 1 else ():
            own = {k[3]: (k[0], tr) for k, tr in sorted(pool.items(), key=lambda kv: cand_src(kv[0]), reverse=True)
                   if k[1:3] == var}
            m = {**pool_lbl, **own}
            by_var[var] = (m, V._index_by_src(m))
        # TARGET-IDENTITY index for this unit. Built from the same BYTES the adjudication reads (never a
        # path: the shared build cache reuses one filename per basename across variants), and rebuilt per
        # unit so the index is a function of the unit being gated, not of the order units were gated in.
        unit_idx = M.CalleeIndex()
        for _k in sorted(obj_of):
            unit_idx.add_obj(obj_of[_k])
        for _eb in extra_objs:
            unit_idx.add_obj(_eb)
        if not a.quiet:
            print(f"     identity scope: {unit_idx.names()} callable symbols nameable")
        if not pool:
            # ZERO-FUNCTION UNIT: nothing compiled means nothing can be verified. Counted as a
            # finding so the gate cannot print PASS over an empty obj (the 0-byte-source shape).
            counts["ZEROFN"] += 1
            print(f"  error: ZERO-FUNCTION TU(s) under {d}: 0 functions compiled -> UNVERIFIED",
                  file=sys.stderr)
        if not a.quiet:
            print(f"  == {d}  ({len(srcs)} src, {len(pool)} fns)")
        for s in srcs:
            for g in V.goldens_for(s):
                if g in seen:
                    continue
                name = os.path.basename(g)
                rp = os.path.relpath(g, M.ROOT).replace("\\", "/").lower()
                if own_src is not None and gidx.get(rp, {}).get("src") != own_src:
                    continue          # a sibling TU's golden in the shared goldens dir -- not ours
                seen.add(g)

                def _finding(verdict, msg, detail=None):
                    """Record a non-BYTE-OK result: EXEMPT if allowlisted (never fails the gate), else
                    a live finding. EVERY verdict here means "this golden was NOT byte-verified against
                    the OG on this run", so all of them fail the gate -- NOLABEL/NOINFO/SLICE used to be
                    counted only, which is exactly how 4 real byte bugs stayed hidden through 2026-07.
                    --gen-exempt collects them to seed a fresh (hand-verified) allowlist."""
                    if a.gen_exempt:
                        gen[rp] = f"{verdict}: {msg}"
                    if rp in exempt:
                        counts["EXEMPT"] += 1
                        print(f"  EXEMPT   {name:<44} {verdict} ({exempt[rp]})")
                        return
                    counts[verdict] += 1
                    print(f"  {verdict:<8} {name:<44} {msg}")
                    for line in (detail or []):
                        print(f"            {line}")

                # v1 and v2 goldens are BOTH re-checked live against the OG slice. (v2 used to be
                # skipped here and SKIPped by verify_tu, so a v2 golden was checked by neither tool
                # after bless time -- the same hole in a new place.)
                is_v2, gpairs = V.read_golden(g)
                want = [p[0] for p in gpairs]
                info = gidx.get(rp)
                if not info or not info.get("va") or not info.get("size"):
                    _finding("NOINFO", "status.json entry has no pc_addr/pc_size -> cannot verify")
                    continue
                va, size = int(info["va"], 16), int(info["size"], 16)
                # PINNED-LENGTH CHECK. Placed BEFORE the slice compare on purpose: a truncated golden
                # otherwise surfaces as a vague SLICE and -- worse -- as an EXEMPT SLICE, which is how
                # this class stayed green. TARGET-SHORT is deliberately NOT allowlistable: a golden that
                # pins fewer bytes than its own row claims is not a rendering artifact, it is an
                # incomplete oracle. Measured on the live tree: 0 goldens trip this check today.
                pin = pinned_length(g, is_v2, gpairs)
                if pin is None:
                    # Reported, deliberately NOT gated -- see pinned_length(). UNVERIFIABLE is not
                    # "clean", and it is also not a divergence; the two must stay distinguishable or
                    # 395 legitimate v1 goldens drown every real finding.
                    counts["UNVERIF"] += 1
                    if not a.quiet:
                        print(f"  UNVERIF  {name:<44} pins no byte length (v1, no .bytes sidecar)")
                elif pin < size:
                    counts["TARGET-SHORT"] += 1
                    print(f"  TARGET-SHORT {name:<44} golden pins {pin} B but pc_size is {size} B "
                          f"(0x{size:x}) -- {size - pin} B of the function is NOT pinned. Re-bless with "
                          f"--og-size 0x{size:x}; do NOT edit pc_size and do NOT write retail bytes "
                          f"into the sidecar.")
                    # Stop here: the length verdict IS the finding. Falling through would also print a
                    # vague SLICE for the same golden and double-count one defect as two.
                    continue
                elif pin > size:
                    counts["TARGET-LONG"] += 1
                    print(f"  TARGET-LONG  {name:<44} golden pins {pin} B > pc_size {size} B "
                          f"(0x{size:x}) -- the golden holds bytes outside the recorded extent.")
                    continue
                try:
                    og_tr = M.extract_va_range(og_lines, va, size)
                    # Trailing switch tables -> checked dd/db lines (tools/jumptable.py); no-op otherwise.
                    og_tr = M.JT.retile_retail(og_tr, va, size, M.retail_read)
                except SystemExit:
                    _finding("SLICE", f"no OG instructions at {info['va']}")
                    continue
                og_pairs = M.normalize_all(og_tr)
                og_legacy = M.skels_legacy(og_tr)
                # Validate the live slice against the blessed golden. Disagreement => the whole-exe
                # linear sweep desynced here (embedded .text data); the golden is truth, so skip.
                if (og_pairs if is_v2 else og_legacy) != (gpairs if is_v2 else want):
                    _finding("SLICE", "live OG slice != golden (linear-sweep desync; use --og-lst)")
                    continue
                # Candidates come from the OG slice's own legacy skeleton, so this works for either
                # golden version. PREFIX, not equality: the OG slice is bounded by status.json's
                # pc_size while a pooled function is its WHOLE compiled body, and the two legitimately
                # differ at the tail -- pc_size may stop one instruction short (several entries exclude
                # the trailing `ret`, e.g. cCarBuilderManager::ReturnMiniFig 0x34 vs 0x35) or, for a
                # jump-table function, the obj decodes the table as trailing garbage. Extra candidates
                # are harmless: strict_verdict below is the real test.
                # A re-rendered table tail (dd/db lines) exists only on the retiled side, so candidates
                # are found by the CODE prefix; the strict verdict below still compares the whole extent.
                og_code = M.skels_legacy([t for t in og_tr if not M.JT.is_table_line(t)])
                cands = [k for k in pool if legacy[k][:len(og_code)] == og_code]
                # DETERMINISTIC CANDIDATE ORDER (hk-fix-pool-order-candidate-credit). `pool` is a dict in
                # COMPILE order, and every choice below used to inherit it: which BYTE-OK candidate is
                # named, which one the relocation loop verifies first, whose FixupCtx feeds the FIXUP
                # census, and the tie-break of the max-by-similarity below. Sort by a TOTAL key that
                # puts the compiland the ledger owns at THIS address first, then a lexicographic
                # tie-break: the credited function becomes a property of the evidence, not of order.
                _own = info.get("src") or ""
                cands.sort(key=lambda k: (0 if cand_src(k) == _own else 1,
                                          cand_src(k), str(k[1]), str(k[2]), k[3]))
                if not cands and is_v2 and a.reloc_verify:
                    # A nonzero COFF addend prints as an immediate (`[eax*4-4]`) where the OG slice prints an
                    # address, so the text filter above cannot see the function. Locate it as verify_tu.
                    # resolve_hit does: in the OWNING TU only, every byte outside a relocation field equal to
                    # retail. This only NOMINATES a candidate: strict_verdict and reloc_upgrade below still
                    # have to prove each differing operand, else the golden is a STRICT finding.
                    import reloc_target_check
                    for ok3 in sorted(k3 for k3 in obj_of if cand_src((*k3, "")) == _own):
                        for _, _, _, lbl in reloc_target_check.resolve(M.coff_obj(obj_of[ok3]), va, size):
                            if (*ok3, lbl) in pool and info.get("label") in (None, lbl):
                                cands.append((*ok3, lbl))
                if not cands:
                    _finding("NOLABEL", "golden's fn not found in any compiled build variant of the TU")
                    continue
                # Resolve by ADDRESS: the candidate whose strict skeleton matches the address slice.
                verdicts = []
                ctxs = {}                          # candidate key -> its FixupCtx (census source)
                ours_of = {}                       # candidate key -> (bounded triples, pairs)
                # Building a FixupCtx costs two dumpbin runs on the obj (cached per obj), so only pay it
                # for a golden that actually contains a masked DIRECT branch/call target.
                wants_fix = V.fixup_worthy(og_tr)
                for c in cands:
                    tr = pool[c]
                    base = tr[0][0]
                    ours_tr = [t for t in tr if t[0] - base < size]
                    if c[:3] in obj_of:            # the same table rendering from the obj's relocations
                        ours_tr = M.JT.retile_obj(ours_tr, M.coff_obj(obj_of[c[:3]]), c[3], size)
                    ours_pairs = M.normalize_all(ours_tr)
                    # check_fixups walks the RAW triples index-aligned with the compared pairs, so it is
                    # only sound when normalize_all dropped nothing on either side. If it did, the index
                    # mapping is unsafe and this golden is checked by the byte layer alone.
                    fctx = None
                    if (wants_fix and len(og_tr) == len(og_pairs) and len(ours_tr) == len(ours_pairs)
                            and c[:3] in fx_of):
                        fctx = V.FixupCtx(fx_of[c[:3]], c[3], og_lines,
                                          {"va": info["va"], "size": info["size"]},
                                          by_var.get(c[1:3], (pool_lbl,))[0], pool_of, og_tr, ours_tr,
                                          by_var.get(c[1:3], (None, by_src))[1],
                                          my_src_path=c[0])
                        ctxs[c] = fctx
                    ours_of[c] = (ours_tr, ours_pairs)
                    verdicts.append((c, *strict_verdict(og_pairs, ours_pairs, fctx)))
                # The order `verdicts` came in is the order `pool` was compiled in, and EVERY choice
                # below inherits it: `ok` (the named candidate), the order the relocation loop tries,
                # whose FixupCtx feeds the FIXUP census, and `max(verdicts, key=sim)`, which keeps the
                # FIRST equal-similarity candidate and so can even choose which verdict CLASS a failing
                # golden reports. Sort by a TOTAL key -- own compiland first, then src/backend/flags/
                # label -- so the same evidence credits the same function on every run.
                verdicts.sort(key=lambda v: (0 if cand_src(v[0]) == _own else 1,
                                             cand_src(v[0]), str(v[0][1]), str(v[0][2]), v[0][3]))
                ok = next((v for v in verdicts if v[1] == "BYTE-OK"), None)
                # RELOCATION-FIELD VERIFICATION (item hk-bytematch-verify-dir32-reloc-fields-by-addend).
                # strict_verdict() is the shared byte predicate and cannot see relocations: a masked
                # (`#`) operand is length-verified there, and a nonzero reloc ADDEND reads as a STRICT
                # diff. So the arithmetic -- linked(symbol) + addend == the OG's imm32 at that offset,
                # read out of RETAIL -- runs here, on top of it, in BOTH directions:
                #   DOWNGRADE  BYTE-OK whose field provably does NOT close  ->  RELOC-FAIL (gates).
                #              This is the new red: the old mask could not fail, which is the exact
                #              place the gate was weakest.
                #   UPGRADE    STRICT/BYTEDIFF whose differing bytes all lie inside a PROVEN field
                #              ->  BYTE-OK, closed by arithmetic rather than by a mask.
                # An allowlisted golden is still reported EXEMPT exactly as before (the allowlist check
                # happens first inside _finding), because this run must not shrink the allowlist --
                # that is a separate, dated proposal that requires a green --all first.
                if a.reloc_verify:
                    _cands = [ok] if ok else [max(verdicts, key=lambda v: v[2])]
                    if not ok:
                        # audit-addend-4a2550 (24.12.2026): the closest candidate may be a look-alike with a wrong
                        # target (FIXUP-BAD, similarity 1.0) while the right function reads as STRICT only because
                        # its addend prints as a number. So, only if the closest one does not close, look for a
                        # STRICT/BYTEDIFF candidate whose fields all close by arithmetic and whose branch targets
                        # are all proven; without one nothing changes.
                        def _closes(v):
                            return (v[1] in ("STRICT", "BYTEDIFF") and v[0][:3] in obj_of and v[0] in ours_of
                                    and M.reloc_upgrade(og_pairs, ours_of[v[0]][1], M.reloc_verify(
                                        obj_of[v[0][:3]], v[0][3], ours_of[v[0]][0], og_pairs, va,
                                        callee_index=unit_idx)))
                        if not _closes(_cands[0]):
                            _cands = [v for v in verdicts if v is not _cands[0] and _closes(v)
                                      and targets_proven(ctxs.get(v[0]))][:1] or _cands
                    if ok:
                        # Two candidates can be BYTE-OK at once: sibling WRAPPERS of identical shape
                        # whose only difference is the callee the strict skeleton MASKS (`call #`),
                        # e.g. cFile::Size -> GetFileSize vs cFile::Close -> CloseFile, and the
                        # cCamera/cBonusPickup thunk pairs. The old sweep took the first and called it
                        # verified. Verification itself is the disambiguator: try each BYTE-OK
                        # candidate and keep the first whose relocation fields CLOSE.
                        _cands = [v for v in verdicts if v[1] == "BYTE-OK"]
                    rinfo = None
                    for _ci, _cand in enumerate(_cands):
                        _key, _verdict = _cand[0], _cand[1]
                        if _key[:3] not in obj_of or _key not in ours_of:
                            # A candidate this run cannot inspect must not VETO the ones it can: skipping
                            # it is order-independent, breaking on it was not. Measured exposure 0 rows on
                            # the 2026-10-19 census (no BYTE-OK candidate lacked obj/ours triples).
                            continue
                        rinfo = M.reloc_verify(obj_of[_key[:3]], _key[3], ours_of[_key][0],
                                               og_pairs, va, callee_index=unit_idx)
                        if ok and rinfo.get("failed") and _ci + 1 < len(_cands):
                            continue
                        break
                    if rinfo is not None:
                        _c = rinfo.get("counts") or {}
                        for _k, _v in _c.items():
                            rl_census[_k] += _v
                        if (ok and len(_cands) > 1 and rinfo.get("failed")
                                and _cands.index(_cand) == len(_cands) - 1):
                            _finding("RELOC-FAIL",
                                     f"{len(rinfo['failed'])} relocating operand(s) provably not the "
                                     f"OG's <- {_key[3][:38]} (of {len(_cands)} byte-identical "
                                     f"candidates, none closes)",
                                     [f"[{f['kind']} insn #{f['insn']} rva 0x{f['rva']:x} "
                                      f"{f['sym'][:40]}] {f['why'][:150]}" for f in rinfo["failed"][:4]])
                            continue
                        if ok and rinfo.get("failed"):
                            _finding("RELOC-FAIL",
                                     f"{len(rinfo['failed'])} relocating operand(s) provably not the "
                                     f"OG's <- {_key[3][:38]}",
                                     [f"[{f['kind']} insn #{f['insn']} rva 0x{f['rva']:x} "
                                      f"{f['sym'][:40]}] {f['why'][:150]}" for f in rinfo["failed"][:4]])
                            continue
                        if len(_cands) > 1 and ok and _cands.index(_cand) > 0:
                            rl_census["reattributed"] += 1
                            reattributed.append(f"{name} -> {_key[3][:40]} "
                                                f"(was: {_cands[0][0][3][:40]})")
                        if (not ok and _verdict in ("STRICT", "BYTEDIFF")
                                and M.reloc_upgrade(og_pairs, ours_of[_key][1], rinfo)
                                # strict_verdict skips the branch targets of a row that is not BYTE-OK yet
                                and not (_key in ctxs and V.check_fixups(ctxs[_key])[0])
                                and (targets_proven(ctxs.get(_key)) or not any(
                                    f["base_src"] == "declared-local-static" for f in rinfo["fields"]))):
                            if rp in exempt:
                                print(f"  EXEMPT   {name:<44} {_verdict} ({exempt[rp]})  [RELOC: "
                                      f"{_c.get('dir32_closed', 0)} DIR32 + {_c.get('rel32_closed', 0)}"
                                      f" REL32 field(s) now VERIFIED by addend arithmetic -- the "
                                      f"exemption is no longer what carries this row]")
                            else:
                                ok = _cand
                                upgraded.append(f"{name} <- {_key[3][:40]} ({_verdict} closed by "
                                                f"{_c.get('dir32_closed', 0)} verified DIR32 field(s))")
                if ok:
                    # ATTRIBUTION (hk-fix-pool-order-candidate-credit). The byte verdict is a per-golden
                    # fact; this says whether it identifies OUR function at this address, and it names
                    # EVERY candidate instead of keeping the first the pool happened to yield.
                    acls, credited, all_c = attribute_bok(verdicts, info.get("src") or "",
                                                          bool(info.get("alias_of")), credited=ok[0])
                    attr_counts[acls] += 1
                    if acls == "UNOWNED":
                        _finding("UNOWNED",
                                 f"byte-identical ONLY in a compiland the ledger does not own at this "
                                 f"address ({info.get('src') or '(no src)'}): {len(all_c)} candidate(s) "
                                 f"-- {', '.join(all_c)[:150]}")
                        continue
                    if credited is None:
                        attr_rows[acls].append((rp, "0x%x" % va, info.get("src") or "", all_c))
                    n_ok += 1
                    fc = ctxs.get(ok[0])
                    if fc is not None:
                        fx_census.update(fc.resid)
                    continue
                # No candidate is byte-identical -> a genuine finding. Report the closest candidate.
                key, verdict, sim, fails = max(verdicts, key=lambda v: v[2])
                label = key[3]
                if verdict == "BYTEDIFF":
                    _finding("BYTEDIFF", f"{len(fails)} insn(s) <- {label[:38]}",
                             [f"[#{i}] {sk}  OG {ob} != ours {ub}" for i, sk, ob, ub in fails[:4]])
                elif verdict == "FIXUP-BAD":
                    _finding("FIXUP-BAD", f"{len(fails)} masked target(s) whose fixup provably is not the "
                                          f"OG's <- {label[:38]}",
                             [f"[tier {tier} insn #{i}] {sk}  {why}" for tier, i, sk, why in fails[:4]])
                else:
                    _finding("STRICT", f"{sim*100:5.1f}% strict-skel (legacy passed) <- {label[:38]}")

    if unit_prev is not None:
        print(f"UNIT-TIME {time.time() - unit_t0:.1f} {unit_prev}")
    if rl_census:
        print("RELOC-ADDEND fields: DIR32 closed {} / FAILED {} / UNPROVEN {} / unresolved {}   "
              "REL32 closed {} / FAILED {} / unresolved {}   "
              "(TARGET IDENTITY named {} REL32 + {} DIR32 operand(s) that had no local resolution, "
              "refused {} -- named = the symbol's own bytes locate once in retail on a ledger row start "
              "and are byte-identical there; refused = no such proof, so no assertion)   "
              "(closed = linked(symbol)+addend == retail imm32, PROVEN not masked; FAILED = a PROVEN "
              "base that does NOT close, i.e. a real divergence; UNPROVEN = the only candidate base is "
              "a cross-function anchor whose own OG-side addend is unknowable, so it is neither folded "
              "nor condemned; unresolved = no candidate at all, length-verified only)"
              .format(rl_census["dir32_closed"], rl_census["dir32_failed"],
                      rl_census["dir32_unproven"], rl_census["dir32_unresolved"],
                      rl_census["rel32_closed"], rl_census["rel32_failed"],
                      rl_census["rel32_unresolved"],
                      rl_census["rel32_identified"], rl_census["dir32_identified"],
                      rl_census["xobj_refused"]))
        if (rl_census["sig_ambiguous"] or rl_census["base_conflict"]
                or rl_census["anchor_nonidentical"] or rl_census["base_cached"]):
            # Refused anchors are reported, never folded: an anchor whose owner function is NOT the
            # OG byte-for-byte would read the OG at an offset that means something else entirely.
            print("  anchors refused (NOT counted as verified): signature ambiguous {} / "
                  "bases disagree {} / owner function not byte-identical in retail {}   "
                  "(bases reused from a peer-proven proof in the same obj: {})"
                  .format(rl_census["sig_ambiguous"], rl_census["base_conflict"],
                          rl_census["anchor_nonidentical"], rl_census["base_cached"]))
        if upgraded:
            print("  closed by arithmetic instead of by exemption: " + "; ".join(upgraded[:8])
                  + (" ..." if len(upgraded) > 8 else ""))
        if reattributed:
            print(f"  re-attributed by proven relocation fields ({rl_census['reattributed']} golden(s) "
                  f"whose byte-identical siblings differ only in a MASKED callee): "
                  + "; ".join(reattributed[:8]) + (" ..." if len(reattributed) > 8 else ""))
    if fx_census:
        proven = {k: v for k, v in fx_census.items() if k.startswith("FIXUP-OK")}
        resid = {k: v for k, v in fx_census.items() if not k.startswith("FIXUP-OK")}
        print("\nFIXUP-TARGET census (masked direct branch/call targets inside goldens that reached BYTE-OK):")
        print("  PROVEN   " + ("   ".join(f"{k} {v}" for k, v in sorted(proven.items())) or "(none)"))
        print("  RESIDUAL " + ("   ".join(f"{k} {v}" for k, v in sorted(resid.items())) or "(none)")
              + "   <- named + counted, NOT verified, NOT gate-failing (verify_tu.check_fixups)")
    if attr_counts:
        _tot = sum(attr_counts.values())
        print("\nATTRIBUTION census over the %d golden(s) that reached BYTE-OK -- which of OUR "
              "functions the credit belongs to. A BYTE-OK verdict is a per-GOLDEN byte fact and is NOT "
              "a claim that one named function produced these bytes." % _tot)
        print("  CREDITABLE  unique-candidate {}   own-compiland-settled {}   "
              "UNCREDITABLE  ambiguous-within-own-compiland {}   alias-golden {}   no-src {}   "
              "(UNOWNED rows are reported as findings and gate, so they are not in this line)".format(
                  attr_counts.get("UNIQUE", 0), attr_counts.get("OWN", 0),
                  attr_counts.get("AMBIG", 0), attr_counts.get("ALIAS", 0),
                  attr_counts.get("NOSRC", 0)))
        for _c in ("AMBIG", "ALIAS", "NOSRC"):
            if attr_rows.get(_c):
                print("  {} ({} row(s), credited NOBODY, every candidate named):".format(
                    _c, len(attr_rows[_c])))
                for _rp, _va, _ls, _all in attr_rows[_c][:12]:
                    print("    {} {}  ledger {}  <- {}".format(_va, os.path.basename(_rp)[:40], _ls,
                                                               ", ".join(_all)[:170]))
                if len(attr_rows[_c]) > 12:
                    print("    ... {} more (use --attrib-json for all)".format(len(attr_rows[_c]) - 12))
    if a.attrib_json:
        SW.write_text_atomic(a.attrib_json, json.dumps(
            {"goldens_examined": len(seen), "byte_ok": n_ok,
             "attribution_counts": {k: v for k, v in sorted(attr_counts.items())},
             "uncreditable_rows": {k: [list(r) for r in v] for k, v in sorted(attr_rows.items())}},
            indent=1))
        print(f"wrote ATTRIBUTION census -> {a.attrib_json}")
    if a.fixup_json:
        SW.write_text_atomic(a.fixup_json, json.dumps(
            {"goldens_examined": len(seen), "byte_ok": n_ok, "fixup_census": dict(sorted(fx_census.items())),
             "verdicts": {k: v for k, v in sorted(counts.items())}}, indent=1))
        print(f"wrote FIXUP-TARGET census -> {a.fixup_json}")

    if a.gen_exempt:
        # json.dumps(...) emits byte-for-byte what json.dump(...) streamed (measured: the new writer's
        # output equals json.dumps(...) encoded, so NOT ONE JSON byte changed), and write_text_atomic
        # KEEPS THE TARGET'S newline style -- the live allowlist is LF (measured 2026-10-17: 20,324 B,
        # 0 CRLF / 55 bare LF) and the old text-mode writer would have flipped it to CRLF on the next
        # regeneration. Measured all three cases: existing LF stays LF, existing CRLF stays CRLF (and
        # then equals the old writer's bytes exactly), a BRAND-NEW file is now LF where text mode made
        # it CRLF -- harmless and arguably the better default, since the reader is
        # json.load(open(path, encoding="utf-8")), which is newline-agnostic, and the live artifact is
        # LF anyway. Atomic + non-empty-verified, so a --gen-exempt run that dies mid-JSON can no
        # longer wipe the allowlist it was reading.
        SW.write_text_atomic(a.gen_exempt, json.dumps(dict(sorted(gen.items())), indent=1))
        print(f"\nwrote {len(gen)} exempt candidates -> {a.gen_exempt} (HAND-VERIFY each before committing)")
        return 0
    # EVERY non-BYTE-OK, non-EXEMPT verdict fails the gate. A golden that could not be checked is
    # UNVERIFIED, not clean -- treating NOLABEL/NOINFO/SLICE as mere counters is what let
    # cBonusGameManager::{Build,UpdateObject} and DebugHandling's {LogInit,WriteErrorMessage} sit
    # broken behind a green "GATE: PASS".
    # EXEMPT is hand-allowlisted; UNVERIF is a golden that CANNOT state a pinned length (a v1 with no
    # sidecar). Neither fails the gate. TARGET-SHORT / TARGET-LONG / STRICT / BYTEDIFF / SLICE / NOLABEL
    # / NOINFO / ZEROFN all do -- a golden whose pinned length disagrees with its own row is an
    # incomplete oracle and must never ride through as a pass.
    # RETIRED goldens (tools/retire_golden.py, owner decision 2026-12-20) sit in goldens/_retired/, which
    # the sweep above never lists. That is only sound while their row is NOT gated: a DONE/REIMPLEMENTED
    # row whose golden is retired has no live oracle, so it FAILS here (RETIRED-DONE). Scoped to the
    # directories this run audits, so a sharded gate reports each entry once.
    _reg_p = os.path.join(M.ROOT, "docs", "evidence", "_audit", "retired_goldens.json")
    if os.path.exists(_reg_p):
        _scope = [os.path.relpath(u[0], M.ROOT).replace("\\", "/").lower().rstrip("/") + "/" for u in units
                  if os.path.isdir(u[0])]
        _scope += [os.path.relpath(os.path.dirname(u), M.ROOT).replace("\\", "/").lower() + "/"
                   for u in a.src]
        _rows = json.load(open(os.path.join(M.ROOT, "docs", "evidence", "_audit", "status.json"),
                               encoding="utf-8")).get("functions", {})
        _state = {}
        for _k, _r in _rows.items():
            if _k.startswith("0x"):
                _state[int(_k, 16)] = _r.get("state")
        for _g, _e in sorted(json.load(open(_reg_p, encoding="utf-8")).items()):
            if not any(_g.startswith(s) for s in _scope):
                continue
            _st = _state.get(int(_e["pc"], 16))
            if _st in ("DONE", "REIMPLEMENTED"):
                counts["RETIRED-DONE"] += 1
                print(f"  RETIRED-DONE {_e['golden']}  row {_e['pc']} is {_st} but its golden is retired "
                      f"-> restore it (tools/retire_golden.py restore) so the gate checks it")
            else:
                print(f"  RETIRED  {_e['golden']}  (row {_e['pc']} {_st}; {_e['date']} {_e['agent']}: "
                      f"{_e['reason']})")
    bad = sum(v for k, v in counts.items() if k not in ("EXEMPT", "UNVERIF"))
    print(f"\nBYTE-OK {n_ok}   " + "   ".join(
        f"{k} {counts.get(k, 0)}" for k in ("STRICT", "BYTEDIFF", "TARGET-SHORT", "TARGET-LONG",
        "SLICE", "NOLABEL", "NOINFO", "ZEROFN", "RELOC-FAIL", "UNOWNED", "RETIRED-DONE", "UNVERIF",
        "EXEMPT")))
    # A CHECK THAT CANNOT FAIL IS NOT A CHECK. Examining zero goldens used to print "GATE: PASS" --
    # exactly the green light a mis-typed path produced (t291: `--dir <a file>` skipped its target and
    # passed). Nothing examined is UNVERIFIED, not clean.
    if not seen:
        print("GATE: FAIL - ZERO goldens were examined. Nothing was verified; this is not a pass. "
              "Check the --dir/--src paths.")
        return 2
    if bad:
        print("GATE: FAIL - {} golden(s) are NOT byte-verified against the OG. STRICT/BYTEDIFF = a real "
              "divergence (masked off-by-N or hidden byte diff). NOLABEL/NOINFO/SLICE = could not be "
              "checked at all: fix the status entry (pc_addr/pc_size, backend, flags), re-bless with "
              "--og-lst, or - only once hand-verified benign - add it to the allowlist.".format(bad))
    else:
        _uv = counts.get("UNVERIF", 0)
        print("GATE: PASS - every byte-DONE golden is byte-identical or an allowlisted "              "artifact. NOTE: %d golden(s) were UNVERIFIABLE and therefore NOT checked - "              "PASS here means no divergence was found, not that the corpus is verified. "              "ratchet: python tools/ratchet_unverifiable.py" % _uv)
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
