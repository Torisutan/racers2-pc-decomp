#!/usr/bin/env python3
"""verify_tu.py - TU-level golden regression check.

match_function_2.py verifies ONE function against ONE golden, and needs its dumpbin label.
That is the right tool while shaping a single function, but it cannot answer the question a
refactor asks: "are ALL of this TU's byte-matches still intact?"

This tool compiles each source file ONCE, disassembles every function in the resulting obj,
and checks each golden against the functions of the TU that OWNS its ledger row. A golden PASSes
only when a function compiled from the row's `src` reproduces it byte-for-byte, so no
golden->label mapping has to be MAINTAINED for a row that does not pin one, while a FOREIGN
TU can never answer for it. Resolution is OWNERSHIP-PINNED (see resolve_hit): a golden with no
row, no owning src, no pinned span, or whose owner does not answer, is a NON-PASS
(NODEFECT-free verdicts NOINFO / NOOWNER / NOMATCH / AMBIGUOUS), never a free PASS. Before this
rule the scan took the FIRST pooled function whose head matched, from ANY file in scope, so a
5-byte `jmp` trap stub in Unimplemented.cpp was satisfying the byte-DONE golden of
~scPartitionerInfo, which scPartitionerInfo.cpp owns. An ICF fold INSIDE the owning file still
legitimately answers a golden from a differently-named label; the sweep prints which label did it.

OPTIONAL ATTRIBUTION PIN (added 2026-10-18, hk-backfill-row-labels-clear-296-ambiguous): a row MAY
carry `obj_label`, the dumpbin symbol its OWN function emits, proven from the compiled object. When
it does, an AMBIGUOUS cluster is ATTRIBUTED: the golden passes only under that label, and a label no
answering function carries is `LABELMISS` -- a hard failure. The pin can therefore only ever turn
UNATTRIBUTED into ATTRIBUTED; it can never create a PASS the owner's bytes do not already support,
and it can never let a foreign TU answer. Rows without `obj_label` keep AMBIGUOUS (unverified, not
clean). Proven-label evidence: docs/evidence/_audit/label-backfill-*.md.

Usage:
  python tools/verify_tu.py --src src/partitioner/scPartitioner.cpp --inc include
  python tools/verify_tu.py --dir src/partitioner --inc include --backend base
"""
from __future__ import annotations
import argparse, collections, difflib, json, os, re, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M
import ledger_vendor as LV        # VENDORED-row predicate (stdlib-only; spec 2026-10-16)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def split_obj_funcs(lines: list[str]) -> dict[str, list]:
    """label -> instruction triples (addr, hex_bytes, text), for every real (non-$-internal)
    function in the obj. Triples feed match_function_2's normalization helpers."""
    funcs: dict[str, list] = {}
    cur = None
    for ln in lines:
        m = M.LABEL.match(ln)
        if m:
            if m.group(1).startswith("$"):
                continue
            cur = m.group(1)
            funcs.setdefault(cur, [])
            continue
        if cur is None:
            continue
        mi = M.INSN.match(ln)
        if mi:
            funcs[cur].append((int(mi.group(1), 16), mi.group(2).replace(" ", "").lower(), mi.group(3)))
    out = {}
    for k, v in funcs.items():
        while v and M.norm_insn(v[-1][2]).split(" ", 1)[0] in ("nop", "int3", "npad"):
            v.pop()
        if v:
            out[k] = v
    return out


def goldens_for(src: str) -> list[str]:
    d = os.path.join(os.path.dirname(src), "goldens")
    if not os.path.isdir(d):
        return []
    return sorted(os.path.join(d, f) for f in os.listdir(d) if f.endswith(".match"))


def read_golden(path: str):
    """Load a golden. Returns (is_v2, pairs) where pairs is [(skeleton, bytes)]; bytes is "" for v1.

    v1 = legacy skeleton-only lines (all immediates masked). v2 = `#match-v2` header then
    `<bytes> <strict-skeleton>` per line, so a v2 golden carries the OG's actual bytes."""
    raw = [ln.rstrip("\n") for ln in open(path, encoding="utf-8")]
    if raw and raw[0] == M.GOLDEN_MAGIC:
        out = []
        for ln in raw[1:]:
            if ln.strip():
                b, _, s = ln.partition(" ")
                out.append((s, b))
        return True, out
    return False, [(l, "") for l in (x.strip() for x in raw) if l]


def strict_verdict(og_pairs: list, ours_pairs: list, fix=None):
    """Mirror match_function_2.report's byte-aware verdict: align 1:1 and decide each instruction by
    BYTES (fold a differing skeleton whose bytes are identical = a reloc-render asymmetry).

    `fix` is an optional FixupCtx (see the FIXUP-TARGET block). When given AND the byte layer says
    BYTE-OK, every masked branch/call target is additionally checked against the obj's FIXUP records;
    a proven wrong target downgrades the verdict to FIXUP-BAD, and the residual tally lands on
    `fix.resid` for the caller to count. A golden that ALREADY fails the byte layer is not re-checked:
    its finding is louder, and fixup resolution assumes the rest of the body is identical.

    Returns (verdict, similarity, failing_instructions). Lives here rather than in audit_bytematch.py
    so both the TU sweep and the audit share ONE definition of "byte-identical modulo relocations"."""
    og = [p[0] for p in og_pairs]
    ours = [p[0] for p in ours_pairs]
    if len(og_pairs) != len(ours_pairs):
        return "STRICT", difflib.SequenceMatcher(None, og, ours).ratio(), None
    fails, skel_mism = [], 0
    for i, ((so, bo), (su, bu)) in enumerate(zip(og_pairs, ours_pairs)):
        if so == su:
            if "#" not in so and bo != bu:
                fails.append((i, so, bo, bu))
        elif bo and bu and bo == bu:
            pass                                   # reloc-render fold (bytes prove identity)
        else:
            skel_mism += 1
    if skel_mism:
        return "STRICT", difflib.SequenceMatcher(None, og, ours).ratio(), None
    if fails:
        return "BYTEDIFF", 1.0, fails
    if fix is not None:
        bad, resid = check_fixups(fix)
        fix.resid = resid
        if bad:
            return "FIXUP-BAD", 1.0, bad
    return "BYTE-OK", 1.0, None


def golden_key(gpath: str) -> str:
    """Identity of a golden as status.json records it: forward-slashed, lowercased PATH.

    ONE convention for both sweeps: audit_bytematch.golden_index_full() and the strict_exempt
    allowlist already key a golden by full path, and the same golden NAME recurs across TUs
    (GetObjectSize.match, Initialise.match, dtor.match, mywcslen.match, __E1.match ...). Keying
    this index by BASENAME made 26 of the 34 rows on those names read a SIBLING va/size, so the
    authoritative fallback sliced the wrong OG bytes. See
    docs/evidence/_audit/golden-basename-collisions-2026-10-16.md."""
    return gpath.replace("\\", "/").lower()


def golden_rel_key(gpath: str) -> str:
    """The same key computed from a path as a sweep holds it (possibly absolute / backslashed).

    status.json records repo-relative paths, so this agrees with golden_key() for every recorded
    golden; the probe asserts that so the two functions cannot drift apart."""
    return os.path.relpath(os.path.abspath(gpath), ROOT).replace("\\", "/").lower()


def golden_index() -> dict:
    """golden path (repo-relative, lowercased) -> {va, size, backend, flags} from status.json.

    Lets a structural miss fall back to the AUTHORITATIVE per-function check: slice the OG at
    [va, va+size) and compare our function bounded to the same size. This is what handles the cases
    the fast whole-function compare cannot: a jump-TABLE function (the golden was blessed --og-size to
    exclude the table, but the compiled obj decodes the table as trailing garbage) and a mixed-backend
    TU (the function needs a back-end other than its file's majority).
    """
    p = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
    if not os.path.exists(p):
        return {}
    d = json.load(open(p, encoding="utf-8"))
    idx = {}
    for r in d.get("functions", {}).values():
        g = r.get("golden")
        if g:
            if LV.is_vendor(r):
                print(f"  WARNING {os.path.basename(g):<44} row {r.get('pc_addr')} is state VENDORED "
                      f"but names a golden -- vendor bytes are not reconstructable. Re-state the row "
                      f"(DONE/REIMPLEMENTED, with evidence) or drop the golden.")
            # `src` is the row's OWNERSHIP: the one TU allowed to answer this golden. The sweep
            # used to ignore it and take any pooled function, which is what let a foreign TU
            # (or a trap stub) manufacture a PASS. Normalised here so the pool side, which
            # holds the path as the sweep was given it, can be compared without re-reading
            # status.json per golden.
            idx[golden_key(g)] = {"va": r.get("pc_addr"), "size": r.get("pc_size"),
                                        "backend": clean_backend(r.get("backend")),
                                        "flags": clean_flags(r.get("flags")),
                                        "src": (r.get("src") or "").replace("\\", "/").lower(),
                                        # OPTIONAL ATTRIBUTION PIN: the dumpbin symbol the owning
                                        # function emits. None (the overwhelming majority of rows)
                                        # keeps the old AMBIGUOUS-if-twinned behaviour.
                                        "label": (r.get("obj_label") or "").strip() or None}
    return idx


def src_key(path: str) -> str:
    """A src path, however the sweep was given it, in the form golden_index() stores the row's `src`."""
    return os.path.relpath(os.path.abspath(path), ROOT).replace("\\", "/").lower()


def _sized_triples(k, gpairs, triples_of, obj_of, length):
    """Our triples for candidate `k`, with a switch table that lies inside the row's own extent rendered
    as dd/db lines, exactly as audit_bytematch.py does it (JT.retile_obj bounded by pc_size). main() renders
    without a size, so it sees the rest of the section and leaves the junk decode whenever another function
    follows. Only a golden that itself pins table lines asks for this."""
    tr = triples_of[k]
    if not obj_of or k[:3] not in obj_of or not any(M.JT.is_table_line((0, "", p[0])) for p in gpairs):
        return tr
    if any(M.JT.is_table_line(t) for t in tr):
        return tr
    return M.JT.retile_obj(tr, M.coff_obj(obj_of[k[:3]]), k[3], length)


# what MSVC6 puts in front of a jump table to align it: nop, mov edi,edi, lea ecx,[ecx]
TABLE_FILLER = (b"\x90", b"\x8b\xff", b"\x8d\x49\x00")


def _code_before_table(coff, triples, label, pc, length):
    """True if the obj function `label` equals retail [pc, pc+length) outside relocation fields and
    everything it holds past `length` is PROVABLY its own switch table.

    A row's pc_size may cover the code only. reloc_target_check.resolve() then refuses the function,
    because the table follows the recorded span. The table is accepted on evidence, never on size alone:
    JT.retile_obj must render the tail as tables that this function's own dispatch instruction indexes,
    and every entry must be the one retail holds at the same place. Between code and table only the
    compiler's own alignment filler (TABLE_FILLER) may stand, again equal to retail."""
    import reloc_target_check as RT
    og = M.retail_read(pc, length)
    ext = next(((sn, st, en) for sn, st, en, name in RT.func_extents(coff) if name == label), None)
    if og is None or len(og) != length or ext is None or not triples:
        return False
    secnum, st, en = ext
    body = RT.sec_bytes(coff, secnum)[st:en].rstrip(b"\x90\xcc")
    if len(body) <= length:
        return False
    offs = [r - st for r, _si, t in coff["sections"][secnum - 1]["relocs"]
            if st <= r < st + length and t in (RT.DIR32, RT.REL32, 0x7)]
    if not RT.masked_equal(body[:length], og, offs):
        return False
    base = triples[0][0]
    for size in range(len(body), min(len(body) + 4, en - st + 1)):    # a table's last bytes may be pad-like
        tail = [t for t in M.JT.retile_obj(triples, coff, label, size) if t[0] - base >= length]
        table = [t for t in tail if M.JT.is_table_line(t)]
        if not table:
            continue
        start = table[0][0] - base
        filler, retail = body[length:start], M.retail_read(pc, size)
        if retail is None or len(retail) != size or tail[-len(table):] != table:
            return False
        if filler and (filler not in TABLE_FILLER or (pc + start) % 4):
            return False
        if filler != retail[length:start]:
            return False
        return all(int.from_bytes(retail[t[0] - base:t[0] - base + 4], "little") - pc
                   == int.from_bytes(bytes.fromhex(t[1]), "little") if t[2].startswith("dd")
                   else retail[t[0] - base] == int(t[1], 16) for t in table)
    return False


def resolve_hit(gpath: str, is_v2: bool, gpairs: list, pool: dict, triples_of: dict,
                src_of: dict, gidx: dict, obj_of: dict | None = None):
    """OWNERSHIP-PINNED golden resolution. Returns (key or None, verdict, why).

    The ledger row that names this golden carries `src` (the TU that owns the address), `va` and
    `size`. A golden may ONLY be satisfied by a function compiled from THAT file. Everything else
    is a NON-PASS with a name, never a silent PASS:

      NOINFO     no row names the golden, or the row pins no src / no [pc_addr, pc_size). There is
                 no owner and no address to check against, so nothing here can certify the bytes.
      NOOWNER    the owning TU contributed no function to this sweep scope. The answer may exist
                 in another file; that says nothing about the function this golden describes.
      AMBIGUOUS  >1 DISTINCT function of the owning TU answers it. The bytes are present, but the
                 row pins no label, so which function the golden actually describes is unknown --
                 if one of the twins later drifts, the other keeps this golden green.
      LABELMISS  the row DOES pin `obj_label` but no function of the owning TU that answers this
                 golden carries it. The pin and the object file disagree, so the golden is NOT
                 attributed. A stale or wrong label is a failure, never a silent pass.
      NOMATCH    the owning TU answers nothing: the reported FAIL.

    A verdict is computed against EVERY candidate, not the first match, because first-match is the
    bug this replaces: sorted() made Unimplemented.cpp answer ~scPartitionerInfo's golden before
    scPartitionerInfo.cpp was ever consulted. ICF folds INSIDE the owning file still pass --
    several keys may share one label (the same function under several build variants), and those
    collapse to a single owner, which is what `labels` below is for.
    """
    info = gidx.get(golden_rel_key(gpath))
    if not info:
        return None, "NOINFO", ("no status.json row owns this golden (ORPHAN): nothing pins its "
                                "bytes to a TU, so this sweep cannot certify it")
    own, va, size = info.get("src"), info.get("va"), info.get("size")
    if not own:
        return None, "NOINFO", ("its status.json row names no `src`: no TU owns these bytes, so no "
                                "compile can be required to reproduce them")
    if not va or not size:
        return None, "NOINFO", (f"row {own} pins no pc_addr/pc_size ({va}+{size}): there is no "
                                f"address to pin the bytes to")
    cands = [k for k in pool if src_key(src_of.get(k, "")) == own]
    if not cands:
        return None, "NOOWNER", (f"owning TU {own} compiled no function in this scope "
                                 f"({len(pool)} functions came from other TUs)")
    hits = []
    for k in cands:
        if is_v2:
            sized = _sized_triples(k, gpairs, triples_of, obj_of, int(size, 16))
            ok = strict_verdict(gpairs, M.normalize_all(sized[:len(gpairs)]))[0] == "BYTE-OK"
            if ok:
                triples_of[k] = sized              # the FIXUP check below must see the compared lines
        else:
            ok = pool[k][1] == [p[0] for p in gpairs]
        if ok:
            hits.append(k)
    pinned = info.get("label")
    if is_v2 and obj_of and not any(not pinned or k[3] == pinned for k in hits):
        # A nonzero COFF addend can print as an immediate while the golden prints an address.
        # Locate whole, byte-aligned candidates in the owning TU first. As in audit_bytematch,
        # only a relocation proof covering the differing instruction bytes can make one a hit.
        import reloc_target_check
        eligible = {k for k in cands if not pinned or k[3] == pinned}
        pc, length = int(va, 16), int(size, 16)
        for variant in sorted({k[:3] for k in eligible}):
            obj = obj_of[variant]
            coff = M.coff_obj(obj)
            named = [h[3] for h in reloc_target_check.resolve(coff, pc, length)]
            named += [k[3] for k in sorted(eligible) if k[:3] == variant and k[3] not in named
                      and _code_before_table(coff, triples_of[k], k[3], pc, length)]
            for label in named:
                key = (*variant, label)
                if key not in eligible:
                    continue
                sized = _sized_triples(key, gpairs, triples_of, obj_of, length)
                triples = sized[:len(gpairs)]
                proof = M.reloc_verify(obj, label, triples, gpairs, pc)
                if M.reloc_upgrade(gpairs, M.normalize_all(triples), proof):
                    triples_of[key] = sized
                    hits.append(key)
    labels = {k[3] for k in hits}
    if pinned:
        # The row says WHICH of its own functions these bytes are. That may only ever attribute an
        # answer the owner already gives -- it cannot add a candidate, so it cannot manufacture a
        # PASS. Anything but a hit under the named label is a hard, named failure.
        if pinned in labels:
            return ([k for k in hits if k[3] == pinned][0], "BYTE-OK",
                    f"attributed by its row's obj_label")
        some = (", ".join(sorted(lb[:34] for lb in labels)[:3]) if labels else "(nothing)")
        return None, "LABELMISS", (f"its row pins obj_label {pinned} but the answering labels of "
                                   f"{os.path.basename(own)} are ({some}): the pin and the object "
                                   f"file disagree, so these bytes are NOT attributed")
    if len(labels) == 1:
        return hits[0], "BYTE-OK", ""
    if len(labels) > 1:
        some = ", ".join(sorted(lb[:34] for lb in labels)[:3])
        return None, "AMBIGUOUS", (f"{len(labels)} functions of {os.path.basename(own)} answer it "
                                   f"({some}): the row pins no obj_label, so the golden cannot be "
                                   f"pinned to ONE function")
    return None, "FAIL", (f"v{2 if is_v2 else 1} golden: nothing compiled from the OWNING TU "
                          f"{os.path.basename(own)} is byte-identical ({len(cands)} candidates)")


def og_span_insns(og_lines, va_s, size_s):
    """How many instructions the row's OWN recorded [pc_addr, pc_addr+pc_size) decodes to, or None.

    This is the LENGTH ORACLE for the authoritative slice test: status.json records the span the
    golden claims to pin, and the OG bytes over that span say how many instructions it actually
    holds. A golden that pins FEWER instructions than its own recorded span holds is a TRUNCATED
    slice -- the residual instructions are unwatched while the ledger calls the row verified. That
    is the same class as the 354 UNVERIFIABLE goldens, so it is a FAILURE, never a skip.
    None = the row carries no addressable span at all, which also cannot be blessed as verified."""
    try:
        va, size = int(va_s, 16), int(size_s, 16)
    except (TypeError, ValueError):
        return None
    if size <= 0:
        return None
    try:
        return len(M.skels_legacy(M.extract_va_range(og_lines, va, size)))
    except SystemExit:            # extract_va_range() fail()s on an empty range
        return None


def authoritative_ok(og_lines, obj_lines, label, want, va_s, size_s):
    """(ok, why): True if our compiled `label` reproduces the trusted golden `want` under EITHER
    authoritative test -- AND the compared span is long enough to cover the row it claims to pin.

    The golden is the blessed OG skeleton (source of truth); the fast whole-function compare only
    misses on jump-TABLE and mixed-backend functions, and the two table layouts need different tests:

      (a) PREFIX  -- a function with a TRAILING table: our whole-function disassembly is
          `golden code + table-as-garbage`, so the golden is a leading run of ours. (cFile::OpenFile)
      (b) OG-SLICE -- a function with a MID-body table: slice both sides to status.json's size; the
          table decodes to the SAME masked garbage on each, so the sequences match. (cEventList::UpdateObject)

    LENGTH GATE (added 2026-10-17, hk-verify-tu-prefix-test-is-size-blind): test (a) used to compare
    NEITHER address NOR length, so a golden pinning 40 instructions of a 120-instruction function
    "passed" the check that exists to catch a wrong slice -- and a golden with no recorded span at
    all could still manufacture a PASS from (a) alone. Both are now refused BEFORE the shape tests:
    the golden's pinned instruction count must reach the instruction count its OWN row's
    [pc_addr, pc_addr+pc_size) decodes to. Test (b) cannot rescue a short golden either, because it
    bounds BOTH sides to the same recorded size and so compares the same short span the golden
    under-covers -- it never looks at `want`, so falling through would silently re-open the hole.

    why is a one-line reason for the sweep's FAIL/PASS* line: a check whose failure says nothing is
    a check nobody can act on."""
    n_og = og_span_insns(og_lines, va_s, size_s)
    if n_og is None:
        return False, (f"no measurable span (row va {va_s} size {size_s}): cannot prove the golden "
                       f"covers its own function")
    if len(want) < n_og:
        return False, (f"TRUNCATED SLICE: golden pins {len(want)} insns but its own row "
                       f"{va_s}+{size_s} decodes to {n_og} -> {n_og - len(want)} insns UNWATCHED")
    try:
        ours_full = M.skels_legacy(M.extract_obj_func(obj_lines, label))
    except SystemExit:
        return False, f"label {label} not in the obj"
    if len(ours_full) >= len(want) and ours_full[:len(want)] == want:
        return True, f"prefix {len(want)}/{n_og} insns, covers {size_s}"     # (a) prefix
    try:
        va, size = int(va_s, 16), int(size_s, 16)
        ours = M.skels_legacy(M.extract_obj_func(obj_lines, label, size))
        og = M.skels_legacy(M.extract_va_range(og_lines, va, size))
    except (TypeError, ValueError, SystemExit):
        return False, "og-slice compare unavailable"
    if ours and ours == og:
        return True, f"og-slice {len(ours)} insns at {va_s}+{size_s}"        # (b) og-slice
    return False, f"og-slice {len(ours) if ours else 0} vs {len(og)} insns differ"


# --- the slice-span CONTROL: proves the length gate above can actually go RED ------------------
# A gate that has never been observed to FAIL is not a gate (autonomous-ops, cycle AK/AL). The gate
# above exists because the OLD test stayed TRUE for a truncated slice, so this control FABRICATES
# one and requires the check to refuse it, then requires a correct slice to pass. It compiles
# nothing and reads no ledger: two synthetic dumpbin-shaped listings, so it runs anywhere.
# rc 0 = every control fired as required; rc 1 = a control could NOT fail (VACUOUS check);
# rc 2 = the control itself is broken (its own fixture does not build). Never rc 0 on a silent skip.
CTL_FILL = [
    ("cc",           "int3"),
    ("8b0d24705200", "mov         ecx,dword ptr [00527024]"),
    ("e8fbffffff",   "call        00401020"),
    ("c3",           "ret"),
]
CTL_INSN = [
    ("55",           "push        ebp"),
    ("8bec",         "mov         ebp,esp"),
    ("56",           "push        esi"),
    ("8b7508",       "mov         esi,dword ptr [ebp+8]"),
    ("8b4604",       "mov         eax,dword ptr [esi+4]"),
    ("85c0",         "test        eax,eax"),
    ("7409",         "je          00401020"),
    ("8b4e08",       "mov         ecx,dword ptr [esi+8]"),
    ("890401",       "mov         dword ptr [ecx+eax],eax"),
    ("5e",           "pop         esi"),
    ("5d",           "pop         ebp"),
    ("c20400",       "ret         4"),
]


def ctl_listing(base: int, insns: list, label: str | None = None) -> tuple[list[str], list]:
    """Render `insns` as dumpbin-shaped lines + their (addr,bytes,text) triples, from address `base`.

    dumpbin prints 8-hex-digit addresses and a space-separated byte column, which is exactly what
    match_function_2's INSN regex expects, so the fixtures drive the REAL extraction code path --
    a control that stubs out the parser proves nothing."""
    lines, trip, addr = [], [], base
    if label:
        lines.append(f"{label}:")
    for b, t in insns:
        lines.append("  %08x: %s    %s" % (addr, " ".join(b[i:i + 2] for i in range(0, len(b), 2)), t))
        trip.append((addr, b.lower(), t))
        addr += len(b) // 2
    return lines, trip


def selftest_include() -> int:
    """RED/GREEN control for the include default + the C1083 abort (hk-fail-loud-when-inc-...).

    An --inc-less run used to compile NOTHING and then report NOLABEL x54 plus a false GATE FAIL on
    src/render, i.e. a toolchain failure was being published as a verdict. Two invariants are pinned
    here, and NEITHER touches cl.exe: `compile_obj` deletes <cache>/build/<basename>.obj, which every
    build variant of that basename shares, so it must never be exercised speculatively. 0 = ok,
    2 = broken/failing.
    """
    bad = []
    dirs = M._include_path([]).split(os.pathsep)
    if dirs[0] != os.path.join(M.DX8, "include"):
        bad.append("DX8 include is no longer FIRST -- VC98 would shadow dinput.h again")
    if dirs[1] != M.SP6_INC:
        bad.append("VC98 include is no longer SECOND")
    n_repo = sum(1 for d in dirs if os.path.normcase(d) == os.path.normcase(M.REPO_INC))
    if n_repo != 1:
        bad.append("the repo include/ default appears %d times with --inc omitted (want 1)" % n_repo)
    for explicit in ("include", M.REPO_INC):
        again = M._include_path([explicit]).split(os.pathsep)
        n = sum(1 for d in again if os.path.normcase(d) == os.path.normcase(M.REPO_INC))
        if n != 1:
            bad.append("--inc %r yields %d repo-include entries (want 1: no duplicate, no loss)"
                       % (explicit, n))
    # WHY the default is safe: include/ must shadow NOTHING the SDK provides, or adding it to
    # INCLUDE could change what a TU compiles to and therefore change a verdict.
    try:
        repo = set(n.lower() for n in os.listdir(M.REPO_INC))
        sdk = set(n.lower() for n in os.listdir(M.SP6_INC))
        dx8 = set(n.lower() for n in os.listdir(os.path.join(M.DX8, "include")))
    except OSError as e:
        print("SELFTEST BROKEN (rc=2): cannot list include dirs: %r" % (e,), file=sys.stderr)
        return 2
    shadow = sorted(repo & (sdk | dx8))
    # The PSDK Feb 2003 dir (third) must hold ONLY headers VC98/DX8 lack, or it would change verdicts.
    psdk = set(n.lower() for n in os.listdir(M.PSDK_INC)) if os.path.isdir(M.PSDK_INC) else set()
    if psdk & (sdk | dx8):
        bad.append("psdk-feb2003/Include shadows VC98/DX8 header(s): %s" % ", ".join(sorted(psdk & (sdk | dx8))[:5]))
    if dirs[2] != M.PSDK_INC:
        bad.append("psdk-feb2003 include is no longer THIRD")
    if shadow:
        bad.append("include/ shadows SDK/DX8 header(s), so the new default is NOT inert: %s"
                   % ", ".join(shadow[:5]))
    if not issubclass(M.ToolchainSetupError, Exception) or issubclass(M.ToolchainSetupError, SystemExit):
        bad.append("ToolchainSetupError must be Exception but NOT SystemExit, or the per-TU "
                   "'except SystemExit' in audit_bytematch swallows it back into NOLABEL")
    fake = ("Foo.cpp\nfoo.obj : error LNK2019: unresolved external symbol\n"
            "fatal error C1083: Cannot open include file: \'SomeHeader.h\': No such file or directory")
    try:
        M._compile_failure("Foo.cpp", "base", "/O2", "INC", fake)
        bad.append("a C1083 came back without raising -- it would be counted as a verdict")
    except M.ToolchainSetupError as e:
        msg = str(e)
        if "SomeHeader.h" not in msg or "C1083" not in msg:
            bad.append("the C1083 abort does not name the missing header / the error code")
        if "NOLABEL" not in msg:
            bad.append("the C1083 abort does not tell the reader that no verdict may be recorded")
    except BaseException as e:                                   # noqa: BLE001 -- wrong type is a failure
        bad.append("a C1083 raised %s, not ToolchainSetupError" % type(e).__name__)
    try:
        M._compile_failure("Foo.cpp", "base", "/O2", "INC",
                           "Foo.cpp(12) : error C2065: \'x\' : undeclared identifier")
        bad.append("an ordinary compile error no longer exits via fail()")
    except SystemExit:
        pass   # fail() prints "compile failed: ..." then sys.exit(N); the code carries no text
    except M.ToolchainSetupError:
        bad.append("an ordinary compile error (C2065) was misclassified as a missing include")
    for b in bad:
        print("SELFTEST FAIL: " + b, file=sys.stderr)
    if bad:
        return 2
    print("SELFTEST PASS: INCLUDE order is DX8 then VC98 then --inc, the repo include/ default is "
          "present exactly once and shadows no SDK header, C1083 aborts as ToolchainSetupError "
          "(not SystemExit, so no sweep can swallow it into NOLABEL), and an ordinary compile error "
          "still exits through fail() unchanged.")
    return 0


def selftest_slice_span() -> int:
    """RED/GREEN control for the length gate in authoritative_ok(). See CTL_INSN above."""
    VA, LABEL = 0x00401000, "?Ctl@X@@QAEXXZ"
    try:
        # the OG side is the function PLUS the sibling that follows it, so a sibling-SIZED window
        # really does decode more instructions than the golden pins.
        og_lines, _ = ctl_listing(VA, CTL_INSN + CTL_FILL)
        _, og_fn = ctl_listing(VA, CTL_INSN)
        obj_lines, _ = ctl_listing(0x00000010, CTL_INSN, LABEL)
        want_full = M.skels_legacy(og_fn)                       # the honest golden: all 12 insns
    except Exception as e:                                      # noqa: BLE001 -- fixture must be loud
        print(f"SELFTEST BROKEN (rc=2): could not build the fixture: {e!r}", file=sys.stderr)
        return 2
    if len(want_full) != len(CTL_INSN):
        print(f"SELFTEST BROKEN (rc=2): fixture normalized to {len(want_full)} insns, "
              f"expected {len(CTL_INSN)} -- the control cannot measure anything.", file=sys.stderr)
        return 2
    fn_end = og_fn[-1][0] + len(og_fn[-1][1]) // 2
    size_full = "0x%x" % (fn_end - VA)          # the row's honest size: its own code, no sibling
    va_s = "0x%08x" % VA

    # (1) GREEN: the correct golden, its own va/size -> must PASS.
    g_ok, g_why = authoritative_ok(og_lines, obj_lines, LABEL, want_full, va_s, size_full)
    # (2) RED: the SAME golden truncated to 40% of its instructions, same va, SAME recorded size
    #     -- the exact shape the old PREFIX test swallowed.
    cut = max(1, len(want_full) * 2 // 5)
    r1_ok, r1_why = authoritative_ok(og_lines, obj_lines, LABEL, want_full[:cut], va_s, size_full)
    # (3) RED: correct golden, but pinned to a SIBLING-sized span (a window 2x the function) -> the
    #     golden no longer reaches the end of the span it claims.
    r2_ok, r2_why = authoritative_ok(og_lines, obj_lines, LABEL, want_full, va_s, "0x40")
    # (4) RED: an unaddressable row (no va/size) -- (a) must not manufacture a PASS from shape alone.
    r3_ok, r3_why = authoritative_ok(og_lines, obj_lines, LABEL, want_full, None, None)
    # (5) RED: a wrong LABEL is still refused (the old test was already non-vacuous here; kept so a
    #     future change cannot quietly trade label-detection for length-detection).
    r4_ok, r4_why = authoritative_ok(og_lines, obj_lines, "?Wrong@X@@QAEXXZ", want_full, va_s, size_full)

    print("SLICE-SPAN SELFTEST (fabricated fixtures, nothing compiled)")
    print(f"  GREEN correct slice    : {'PASS' if g_ok  else 'FAIL'}   [{g_why}]")
    print(f"  RED   truncated slice  : {'PASS' if r1_ok else 'FAIL'}   [{r1_why}]")
    print(f"  RED   sibling-sized    : {'PASS' if r2_ok else 'FAIL'}   [{r2_why}]")
    print(f"  RED   no recorded span : {'PASS' if r3_ok else 'FAIL'}   [{r3_why}]")
    print(f"  RED   wrong label      : {'PASS' if r4_ok else 'FAIL'}   [{r4_why}]")
    bad = []
    if not g_ok:
        bad.append("the CORRECT slice did not pass -- the gate is broken, not stricter")
    for i, (ok, txt) in enumerate([(r1_ok, "truncated slice"), (r2_ok, "sibling-sized slice"),
                                   (r3_ok, "unaddressable row"), (r4_ok, "wrong label")], 1):
        if ok:
            bad.append(f"control {i} ({txt}) PASSED -- the check cannot fail, so it verifies nothing")
    if bad:
        for b in bad:
            print("  VACUOUS: " + b, file=sys.stderr)
        print("SELFTEST: RED NOT REACHED (rc=1)", file=sys.stderr)
        return 1
    print("SELFTEST: OK -- the length gate goes RED on a truncated slice and GREEN on a correct one")
    return 0

# --- the OWNERSHIP control: proves a golden cannot be answered by a foreign TU ------------------
# Same idiom as selftest_slice_span(): fabricated listings, nothing compiled, no ledger read, and
# rc 1 (VACUOUS) if a red case comes back a PASS. This exists because the pre-patch resolver took
# the FIRST pooled function whose head matched -- from ANY src file in scope -- and that made a
# 5-byte `jmp` trap stub answer the byte-DONE golden of scPartitionerInfo::~scPartitionerInfo().
# The stub is invisible to the BYTE layer for this class: a masked instruction (`jmp #`) is graded
# on skeleton + per-instruction LENGTH only (strict_verdict skips the byte compare when the
# skeleton holds `#`), so a jmp to the WRONG target is indistinguishable from the right one. The
# ownership pin is the only thing that can fail it, which is exactly why this control is permanent.
CTL_STUB_JMP = [("e9fbfeffff", "jmp         00400fff")]     # { Other(); } -> tail-jmp, wrong target
CTL_REAL_JMP = [("e90b000000", "jmp         004fb690")]     # the golden's own bytes/target shape
CTL_LONG_BODY = CTL_INSN + CTL_FILL                          # a body that answers NOTHING short

def _ctl_pool(items):
    """[(src, label, insns)] -> the (pool, triples_of, src_of) shape main() builds, via the REAL parser."""
    pool, triples_of, src_of = {}, {}, {}
    for src, label, insns in items:
        lines, _ = ctl_listing(0x1000, insns, label)
        for lb, tr in split_obj_funcs(lines).items():
            k = (src, "base", M.DEFAULT_FLAGS, lb)
            pool[k] = (os.path.basename(src), M.skels_legacy(tr))
            triples_of[k] = tr
            src_of[k] = src
    return pool, triples_of, src_of


def _legacy_first_match(is_v2, gpairs, pool, triples_of):
    """The PRE-PATCH rule, verbatim (old :644-651 / :666-667): first key in scan order, ANY src.

    Only used by the control, to prove the fixture is still adversarial -- if this ever FAILS to
    find a hit, the red case no longer distinguishes the two rules and the control is VACUOUS."""
    for key in pool:
        if is_v2:
            if strict_verdict(gpairs, M.normalize_all(triples_of[key][:len(gpairs)]))[0] == "BYTE-OK":
                return key
        elif pool[key][1] == [p[0] for p in gpairs]:
            return key
    return None


def selftest_crossmatch() -> int:
    """RED/GREEN control for resolve_hit(). See CTL_STUB_JMP above. 0 = every red went red."""
    OWNER = "src/partitioner/scPartitionerInfo.cpp"
    FOREIGN = "src/partitioner/Unimplemented.cpp"
    LABEL = "??1scPartitionerInfo@@QAE@XZ"
    gp = os.path.join(ROOT, "src", "partitioner", "goldens", "__1scPartitionerInfo__QAE_XZ.match")
    try:
        if os.path.exists(gp):
            is_v2, gpairs = read_golden(gp)
            gpath = gp
        else:
            is_v2, gpairs = True, [("jmp # |5", "e90b000000")]
            gpath = os.path.join(ROOT, "src/partitioner/goldens/ctl_synthetic.match")
        if not is_v2 or len(gpairs) != 1:
            print(f"SELFTEST BROKEN (rc=2): fixture golden is v{'2' if is_v2 else '1'} with "
                  f"{len(gpairs)} insns; this control needs the 1-insn v2 thunk", file=sys.stderr)
            return 2
        pool_ok, _t_ok, src_ok = _ctl_pool([(OWNER, LABEL, CTL_REAL_JMP)])
        pool_red, _t_red, src_red = _ctl_pool([(OWNER, LABEL, CTL_LONG_BODY),
                                               (FOREIGN, "Impl14TrapStub", CTL_STUB_JMP)])
    except Exception as e:                                       # fixture must be loud, never silent
        print(f"SELFTEST BROKEN (rc=2): could not build the fixture: {e!r}", file=sys.stderr)
        return 2

    gkey = golden_rel_key(gpath)
    row = {"va": "0x004fb680", "size": "0x5", "backend": None, "flags": None, "src": OWNER.lower()}
    gidx = {gkey: row}
    gidx_norow, gidx_nosrc = {}, {gkey: dict(row, src="")}

    pool_stub_only, _t_s, src_s = _ctl_pool([(FOREIGN, "Impl14TrapStub", CTL_STUB_JMP)])
    pool_owner_only, _t_o, src_o = _ctl_pool([(OWNER, "SomeOtherFn", CTL_LONG_BODY)])
    pool_twin, _t_w, src_w = _ctl_pool([(OWNER, LABEL, CTL_REAL_JMP),
                                        (OWNER, "?Twin@X@@QAEXXZ", CTL_REAL_JMP)])
    # the same function under TWO build variants is one owner, not an ambiguity
    k0 = (OWNER, "base", M.DEFAULT_FLAGS, LABEL)
    k1 = (OWNER, "sp5", M.DEFAULT_FLAGS, LABEL)      # same function, a SECOND build variant
    pool_variant = {k0: (os.path.basename(OWNER), M.skels_legacy(_t_ok[k0])),
                    k1: (os.path.basename(OWNER), M.skels_legacy(_t_ok[k0]))}
    trip_variant = {k0: _t_ok[k0], k1: _t_ok[k0]}
    src_variant = {k0: OWNER, k1: OWNER}

    cases = [
        ("GREEN owner answers",          (gpath, is_v2, gpairs, pool_ok,   _t_ok,   src_ok,   gidx)),
        ("RED   owner gutted, foreign stub answers",
                                         (gpath, is_v2, gpairs, pool_red,  _t_red,  src_red,  gidx)),
        ("RED   owner absent, only the stub is compiled",
                                         (gpath, is_v2, gpairs, pool_stub_only, _t_s, src_s, gidx)),
        ("RED   owner compiled but answers nothing",
                                         (gpath, is_v2, gpairs, pool_owner_only, _t_o, src_o, gidx)),
        ("RED   two functions of the owner answer it",
                                         (gpath, is_v2, gpairs, pool_twin, _t_w,    src_w,    gidx)),
        ("RED   golden has no ledger row",
                                         (gpath, is_v2, gpairs, pool_ok,   _t_ok,   src_ok,   gidx_norow)),
        ("RED   row names no owning src",
                                         (gpath, is_v2, gpairs, pool_ok,   _t_ok,   src_ok,   gidx_nosrc)),
        ("GREEN same function, two build variants",
                                         (gpath, is_v2, gpairs, pool_variant, trip_variant, src_variant, gidx)),
    ]
    bad, vac = [], []
    print("OWNERSHIP SELFTEST (fabricated pools, nothing compiled)")
    for title, args in cases:
        red = title.startswith("RED")
        key, verdict, why = resolve_hit(*args)
        got = "BYTE-OK" if key else verdict
        ok = (got != "BYTE-OK") if red else (got == "BYTE-OK")
        print(f"  {'OK ' if ok else 'BROKEN'} {title:<52} -> {got:<10} {why[:64]}")
        if not ok:
            bad.append(f"{title}: expected {'a NON-PASS' if red else 'BYTE-OK'}, got {got}")
    # VACUOUS GUARD: the red case must be one the OLD rule used to PASS. If it is not, this
    # control no longer measures anything and must say so instead of printing OK.
    if _legacy_first_match(is_v2, gpairs, pool_red, _t_red) is None:
        vac.append("the pre-patch first-match rule does not answer the red fixture either, so the "
                   "control cannot distinguish old from new")
    if _legacy_first_match(is_v2, gpairs, pool_stub_only, _t_s) is None:
        vac.append("the pre-patch rule does not answer the stub-only fixture either")
    for v in vac:
        print("  VACUOUS: " + v, file=sys.stderr)
    if bad or vac:
        for b in bad:
            print("  VACUOUS: " + b, file=sys.stderr)
        print("OWNERSHIP SELFTEST: FAILED (rc=1)", file=sys.stderr)
        return 1
    print("OWNERSHIP SELFTEST: OK -- a foreign TU cannot answer a golden; a missing/ambiguous owner "
          "is a NON-PASS; the old first-match rule would have PASSED both red pools")
    return 0


# --- the LABEL-PIN control: a pin may ATTRIBUTE, it may never PASS ------------------------------
# An obj_label is a LEDGER WRITE, so it gets the same permanent control the ownership pin has:
# a fixture in which trusting a pin blindly would go green, plus the anchor proving the pin (and
# nothing else) is what moved the verdict. rc 0 = every red went red; rc 1 = a red cannot fail
# (VACUOUS); rc 2 = the fixture itself is broken. Compiles nothing, reads no ledger.
def selftest_labelpin() -> int:
    """RED/GREEN control for the OPTIONAL obj_label attribution pin in resolve_hit()."""
    OWNER, FOREIGN = "src/ai/AISystem.cpp", "src/ai/CarAI.cpp"
    LA = "?GetObjectSize@cAIQuad@@QAEHXZ"          # answers the fixture golden
    LB = "?GetObjectSize@cAISection@@QAEHXZ"       # answers it TOO (the twin)
    LN = "?GetObjectSize@cKillBox@@QAEHXZ"         # the obj does not emit it at all
    twin = [("b8c0000000", "mov         eax,192"), ("c3", "ret")]
    try:
        pool_twin, trip_twin, src_twin = _ctl_pool([(OWNER, LA, twin), (OWNER, LB, twin)])
        pool_one, trip_one, src_one = _ctl_pool([(OWNER, LA, twin)])
        pool_foreign, trip_foreign, src_foreign = _ctl_pool([(FOREIGN, LA, twin),
                                                             (OWNER, LB, CTL_LONG_BODY)])
        key_a = (OWNER, "base", M.DEFAULT_FLAGS, LA)
        if key_a not in trip_twin or key_a not in trip_one:
            print("LABEL-PIN SELFTEST BROKEN (rc=2): the twin fixture did not build", file=sys.stderr)
            return 2
        # a v1 golden has EVERY immediate masked, so both twins answer it: the real AMBIGUOUS shape.
        gpairs = [(s, "") for s in M.skels_legacy(trip_twin[key_a])]
    except Exception as e:
        print(f"LABEL-PIN SELFTEST BROKEN (rc=2): could not build the fixture: {e!r}", file=sys.stderr)
        return 2
    is_v2 = False
    gpath = os.path.join(ROOT, "src", "ai", "goldens", "ctl_labelpin_synthetic.match")
    gkey = golden_rel_key(gpath)
    row = {"va": "0x004b5850", "size": "0x6", "backend": None, "flags": None,
           "src": OWNER.lower(), "label": None}
    def gidx(lb):
        return {gkey: dict(row, label=lb)}

    cases = [
        ("RED    no obj_label, two functions of the owner answer", "AMBIGUOUS",
         pool_twin, trip_twin, src_twin, gidx(None), None),
        ("GREEN  obj_label names ONE of the two answering twins", "BYTE-OK",
         pool_twin, trip_twin, src_twin, gidx(LA), LA),
        ("GREEN  obj_label names the only answering function", "BYTE-OK",
         pool_one, trip_one, src_one, gidx(LA), LA),
        ("RED    obj_label names the twin that does NOT answer", "LABELMISS",
         pool_one, trip_one, src_one, gidx(LB), None),
        ("RED    obj_label names a symbol the obj does not emit", "LABELMISS",
         pool_twin, trip_twin, src_twin, gidx(LN), None),
        ("RED    obj_label names a label that lives in a FOREIGN TU", "LABELMISS",
         pool_foreign, trip_foreign, src_foreign, gidx(LA), None),
    ]
    print("LABEL-PIN SELFTEST (fabricated pools, nothing compiled)")
    bad = []
    for title, want, pool, trips, srcs_, idx, must_label in cases:
        key, verdict, _why = resolve_hit(gpath, is_v2, gpairs, pool, trips, srcs_, idx)
        got = "BYTE-OK" if key else verdict
        ok = (got == want)
        if ok and want == "BYTE-OK" and key[3] != must_label:
            ok, got = False, f"BYTE-OK under {key[3]} (expected {must_label})"
        if ok and want != "BYTE-OK" and key is not None:
            ok, got = False, "BYTE-OK"
        print(f"  {'OK ' if ok else 'BROKEN'} {title:<58} -> {got}")
        if not ok:
            bad.append(f"{title}: expected {want}, got {got}")
    # VACUOUS GUARD: the pin must be the ONLY thing separating case 1 from case 2. If the twin pool
    # answers without a pin, or fails to answer with one, this control measures nothing.
    vac = []
    if _legacy_first_match(is_v2, gpairs, pool_twin, trip_twin) is None:
        vac.append("not even the pre-patch rule answers the twin fixture, so it tests nothing")
    for v in vac:
        print("  VACUOUS: " + v, file=sys.stderr)
    if bad or vac:
        for b in bad:
            print("  VACUOUS: " + b, file=sys.stderr)
        print("LABEL-PIN SELFTEST: FAILED (rc=1)", file=sys.stderr)
        return 1
    print("LABEL-PIN SELFTEST: OK -- a pin attributes an answer the owner already gives; a pin that "
          "names no answering function (or a foreign one) is LABELMISS, never a PASS")
    return 0


# --- the FIXUP-TARGET control: a masked branch target must be CHECKABLE, and can go RED ----------
# The hole this closes: `strict_verdict` masks a branch/call target and an unlinked obj cannot show
# its bytes, so a `jmp` to ANYWHERE used to satisfy a golden whose `jmp` went to a specific place.
# This control fabricates the object-file records (reloc table + symbol table + a synthetic address
# space) and runs the REAL check_fixups over them. Every case names the outcome it requires; a RED
# that comes back clean is VACUOUS (rc=1). And because the whole point is that the OLD comparison
# could not see this, the control re-runs the PRE-PATCH call -- strict_verdict with no fixup context
# -- on the SAME pairs and REQUIRES it to say BYTE-OK for every red. If it ever doesn't, the fixture
# no longer measures the hole and the control must stop claiming to.
class _CtlFixupCtx:
    """Duck-typed FixupCtx for the control: fabricated relocs/symbols/address space, no obj, no
    ledger, no compile. Attribute set is exactly what check_fixups touches."""

    def __init__(self, og_tr, ours_tr, relocs, syms, my_src, addr_space, matches, local, pool,
                 row_va, row_size, thunks=None, chain=None):
        self.og_tr, self.ours_tr = og_tr, ours_tr
        self._relocs, self.syms = relocs, syms
        self.my_src = my_src.lower()
        self.addr_space = addr_space          # [(start, end, row)]
        self._matches, self._local, self._pool = matches, local, pool
        self.row_va, self.row_size = row_va, row_size
        self._thunks = thunks or {}           # sym -> the symbol its single-jmp body reaches
        self._chain = chain or {}             # sym -> (escaped, [local labels reachable from it])
        self.resid = collections.Counter()

    def reloc_at(self, off):
        return self._relocs.get(off)

    def row_at(self, va):
        for a, b, r in self.addr_space:
            if a <= va < b:
                return r
        return None

    @staticmethod
    def pin(row):
        return (row.get("obj_label") or "").strip() or None

    def byte_match(self, tgt_row, sym):
        return (tgt_row.get("pc_addr"), sym) in self._matches

    def local_match(self, tgt_row):
        return tgt_row.get("pc_addr") in self._local

    def thunk_hop(self, sym):
        return self._thunks.get(sym)

    def local_chain(self, sym, depth=3):
        # Fixture tuples are written (escaped, [labels]) for readability; check_fixups consumes
        # (reach, escaped), so the swap happens HERE and nowhere else.
        esc, labels = self._chain.get(sym, (False, []))
        return list(labels), esc

    def src_match(self, tgt_row, tsrc):
        ent = self._pool.get(tgt_row.get("pc_addr"))
        if ent and ent[0].lower() == tsrc:
            return ent[1]
        return None


def selftest_fixup() -> int:
    """RED/GREEN control for check_fixups(). 0 = every red went red and the old compare was blind."""
    OWNER = "src/owner/Owner.cpp"
    STUB = "?TrapStub@X@@YAXXZ"
    REAL = "?RealTarget@Y@@YAXXZ"
    EXT = "?External@Elsewhere@@YAXXZ"
    # the golden: one 5-byte jmp at 0x00401000 whose OG target is 0x00401010 (a DIFFERENT function)
    og_tr = [(0x00401000, "e90b000000", "jmp         004fb690")]
    og_pairs = M.normalize_all(og_tr)
    ours_tr = [(0x00000000, "e9fbfeffff", "jmp         00000005")]
    ours_pairs = M.normalize_all(ours_tr)
    if "BYTE-OK" != strict_verdict(og_pairs, ours_pairs)[0]:
        print("FIXUP SELFTEST BROKEN (rc=2): the pre-patch compare does not PASS the fixture, so the "
              "fixture no longer measures the hole it claims to", file=sys.stderr)
        return 2
    tgt_row = {"pc_addr": "0x00401010", "pc_size": "0x10", "src": OWNER, "obj_label": None}
    space = [(0x00401010, 0x00401020, tgt_row)]
    func = {"func": True, "undef": False, "sect": "SECT5", "value": 0}
    undef = {"func": True, "undef": True, "sect": "UNDEF", "value": 0}
    R1 = {1: ("REL32", STUB)}

    def ctx(relocs=None, syms=None, matches=(), local=(), pool=None, addr=space, thunks=None,
            chain=None,
            og=og_tr, ours=ours_tr, my_src="src/plant/Plant.cpp", row_va=0x00401000, row_size=5):
        return _CtlFixupCtx(og, ours, relocs or {}, syms or {STUB: func, REAL: func}, my_src, addr,
                            set(matches), set(local), pool or {}, row_va, row_size, thunks, chain)

    cases = [
        ("RED  tier B / TRAP STUB: our jmp names a LOCAL function that dead-ends inside this obj, "
         "while the OG target belongs to another TU -- the incident class",
         ctx(R1, {STUB: func}), "BAD"),
        ("RESID  callee's chain ESCAPES this obj (non-inlined dtor / dyninit thunk: its own call is "
         "UNDEF) -- unprovable from an unlinked obj, so named residual, never a finding",
         ctx(R1, {STUB: func}, chain={STUB: (True, [])}), "RESID"),
        ("GREEN callee's chain reaches a function that reproduces the target row (proven THROUGH the "
         "chain, not at the call site)",
         ctx(R1, {STUB: func}, chain={STUB: (False, [REAL])},
             matches=[("0x00401010", REAL)]), "OK"),
        ("RED  tier A: the target row is byte-reproduced by ANOTHER TU in this sweep",
         ctx(R1, {STUB: func},
             pool={"0x00401010": ("src/owner/Owner.cpp", REAL)}), "BAD"),
        ("RED  tier C: no fixup, and our intra-function displacement differs from the OG's",
         ctx(None, None, og=[(0x00401000, "e901000000", "jmp 00401006")],
             ours=[(0, "e902000000", "jmp 00000007")], addr=[], row_size=10), "BAD"),
        ("RESID  no fixup anywhere AND the OG target sits outside its own recorded row: the two "
         "layouts are unrelated, so a differing displacement proves nothing",
         ctx(None, None), "RESID"),
        ("RED  THUNK CHAIN that ends at a LOCAL function which still does not reproduce the target",
         ctx(R1, {STUB: func, "?Other@Z@Z": func}, thunks={STUB: "?Other@Z@Z"}), "BAD"),
        ("RESID  THUNK CHAIN that LEAVES this obj (dyninit / non-inlined-dtor thunk -> UNDEF): "
         "unresolvable, and NOT the finding it looked like before hops were followed",
         ctx(R1, {STUB: func, EXT: undef}, thunks={STUB: EXT}), "RESID"),
        ("GREEN THUNK CHAIN whose end reproduces the target row's OG bytes (proven through the hop)",
         ctx(R1, {STUB: func, REAL: func}, thunks={STUB: REAL},
             matches=[("0x00401010", REAL)]), "OK"),
        ("RED  SHORT jcc: 2-byte `jz rel8` -- masked like a rel32 and skipped by the byte layer, so "
         "only the displacement check can see a wrong short target",
         ctx(None, None, og=[(0x00401000, "7409", "jz 0040100b")],
             ours=[(0, "740a", "jz 0000000c")], addr=[], row_size=20), "BAD"),
        ("GREEN SHORT jcc: `jz rel8` with an equal displacement to an intra-function target",
         ctx(None, None, og=[(0x00401000, "7409", "jz 0040100b")],
             ours=[(0, "7409", "jz 0000000b")], addr=[], row_size=20), "OK"),
        ("GREEN our target's bytes equal the OG slice at the target's own row",
         ctx(R1, {STUB: func}, matches=[("0x00401010", STUB)]), "OK"),
        ("GREEN the target row pins obj_label == our fixup symbol",
         ctx(R1, {STUB: func}, addr=[(0x00401010, 0x00401020,
                                      dict(tgt_row, obj_label=STUB))]), "OK"),
        ("GREEN no fixup, target inside the body, displacement equal",
         ctx(None, None, og=[(0x00401000, "e901000000", "jmp 00401006")],
             ours=[(0, "e901000000", "jmp 00000005")], addr=[], row_size=10), "OK"),
        ("RESID  UNDEF symbol (cross-TU call): named, counted, NOT proven, NOT a failure",
         ctx(R1, {STUB: undef}), "RESID"),
        ("RESID  OG target is not a tracked row (vtable / pool / import thunk)",
         ctx(R1, {STUB: func}, addr=[]), "RESID"),
        ("RESID  symbol resolves but nothing reproduces the target row (cannot prove either way)",
         ctx(R1, {STUB: func}, my_src=OWNER), "RESID"),
        ("RESID  displacement-equal but the target sits OUTSIDE the function: no fixup on either side, "
         "so neither can name the landing point (provable neither way)",
         ctx(None, None, og=[(0x00401000, "7409", "jz 0040100b")],
             ours=[(0, "7409", "jz 0000000b")], addr=[], row_size=5), "RESID"),
    ]
    print("FIXUP-TARGET SELFTEST (fabricated fixup records, nothing compiled)")
    bad, vac = [], []
    for title, c, want in cases:
        b, resid = check_fixups(c)
        got = "BAD" if b else ("RESID" if sum(resid.values()) and not any(
            k.startswith("FIXUP-OK") for k in resid) else "OK")
        ok = (got == want)
        print(f"  {'OK ' if ok else 'BROKEN'} {title:<76} -> {got:<5} {dict(resid)}")
        if not ok:
            bad.append(f"{title}: expected {want}, got {got} {dict(resid)}")
        if want == "BAD":
            if strict_verdict(og_pairs, ours_pairs)[0] != "BYTE-OK":
                vac.append(f"{title}: the pre-patch compare already refused this fixture, so the "
                           f"red case does not measure the fixup hole")
    for v in vac:
        print("  VACUOUS: " + v, file=sys.stderr)
    if bad or vac:
        for x in bad:
            print("  VACUOUS: " + x, file=sys.stderr)
        print("FIXUP-TARGET SELFTEST: FAILED (rc=1)", file=sys.stderr)
        return 1
    print("FIXUP-TARGET SELFTEST: OK -- a wrong fixup target is FIXUP-BAD (tiers A/B/C), an "
          "unresolvable one is a NAMED residual, and the pre-patch compare passed every red fixture")
    return 0


BACKENDS = ("rtm", "sp5", "base", "pack", "pack5", "sp5fe-pack")
_INC_NOTE = re.compile(r"\s*\(--inc[^)]*\)\s*$")


def clean_backend(be):
    """status.json's `backend` is mostly clean, but tolerate prose/None -> None (caller defaults)."""
    return be if be in BACKENDS else None


def clean_flags(fl):
    """status.json's `flags` is FREE TEXT in places -- "base default (/Oy)", "", None, or a real flag
    string with a trailing "(--inc <repo>/include)" note. Return a usable cl.exe flag string or None.
    Anything not starting with '/' after stripping the note is prose, not flags."""
    if not fl:
        return None
    fl = _INC_NOTE.sub("", fl).strip()
    return fl if fl.startswith("/") else None


def _status_functions() -> dict:
    p = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
    if not os.path.exists(p):
        return {}
    return json.load(open(p, encoding="utf-8")).get("functions", {})


def pinned_variants() -> dict:
    """src file -> the DISTINCT (backend, flags) BUILD VARIANTS its functions were matched under.

    status.json records backend AND flags PER FUNCTION, but this sweep historically compiled each file
    ONCE, with the file-MAJORITY backend and one global --flags. That is what hid 15 goldens in the
    2026-07 blind spot: `pack` functions sitting inside base/sp5 TUs (GetChassisIndexFromChassisName,
    ClearMenuStack, AddObjectToList) and the four cForceEffect::Apply* that need `/O2 /Oy-`. They read
    as failures/nolabel while being byte-identical.

    Fix: compile one obj per distinct variant and pool ALL of them, so a golden passes if ANY of its
    TU's real build configurations reproduces it. The file-majority variant is always tried first.
    Unusable/prose flags fall back to DEFAULT_FLAGS (see clean_flags)."""
    votes = collections.defaultdict(collections.Counter)
    for r in _status_functions().values():
        if LV.is_vendor(r):
            continue      # a VENDORED row is bookkeeping, never a build variant of a real TU
        src = r.get("src")
        if src:
            votes[src.replace("/", os.sep)][(clean_backend(r.get("backend")),
                                             clean_flags(r.get("flags")))] += 1
    out = {}
    for src, c in votes.items():
        be_votes = collections.Counter()
        for (be, _fl), n in c.items():
            if be:
                be_votes[be] += n
        default_be = be_votes.most_common(1)[0][0] if be_votes else "sp5"
        # The historical variant (file-majority backend + DEFAULT_FLAGS) is ALWAYS included, first.
        # status.json's per-function `flags` is sometimes STALE -- every function in
        # src/racer/LegoRacer.cpp records `/O1` yet all 17 goldens are byte-identical under `/O2`.
        # Trusting the record alone made 10 of them NOLABEL. Keeping the default guarantees this is a
        # pure ADDITION to what the sweep used to compile, so a variant pin can only ever gain
        # coverage, never lose it. Extra variants are safe: the strict/byte verdict is the real test,
        # and a wrong function cannot become byte-identical by compiling it another way.
        variants = [(default_be, M.DEFAULT_FLAGS)]
        for (be, fl), _n in c.most_common():
            v = (be or default_be, fl or M.DEFAULT_FLAGS)
            if v not in variants:
                variants.append(v)
        out[src] = variants
    return out


def variants_for(src: str, ROOT_=None, forced_be=None, forced_flags=None, _cache={}) -> list:
    """The (backend, flags) pairs to compile `src` under, honouring CLI overrides."""
    if "v" not in _cache:
        _cache["v"] = pinned_variants()
        _cache["b"] = pinned_backends()
    rel = os.path.relpath(os.path.abspath(src), ROOT)
    vs = _cache["v"].get(rel) or [(_cache["b"].get(rel, "sp5"), M.DEFAULT_FLAGS)]
    if forced_be:
        vs = [(forced_be, fl) for _be, fl in vs]
    if forced_flags:
        vs = [(be, forced_flags) for be, _fl in vs]
    out = []
    for v in vs:                                   # de-dup after an override collapses variants
        if v not in out:
            out.append(v)
    return out


def pinned_backends() -> dict:
    """src file -> its pinned VC6 back-end, from status.json.

    One OG .obj was built with exactly ONE back-end, and status.json records it per function. Taking
    the back-end from the command line instead produced phantom failures (maths.cpp is `pack`, and
    reported 1 fail under the default `base`). Majority-vote per file, so a stray null does not flip a
    whole TU; a genuinely mixed file is a data smell coverage_dashboard.py already flags.
    """
    votes = collections.defaultdict(collections.Counter)
    for r in _status_functions().values():
        if LV.is_vendor(r):
            continue      # a VENDORED row is bookkeeping, never a build variant of a real TU
        src, be = r.get("src"), clean_backend(r.get("backend"))
        if src and be:
            votes[src.replace("/", os.sep)][be] += 1
    return {k: v.most_common(1)[0][0] for k, v in votes.items()}


# DECLARED DATA-ONLY TUs -- source files whose LEGITIMATE shape is zero functions because they hold
# only file-scope data. The zero-function guard in main() is LOAD-BEARING (it is what catches a TU that
# should contain functions but lost them), so it is NOT loosened globally. These paths are exempted only
# because the exemption is EARNED at runtime, three ways at once -- see data_only_reason(): exact-path
# declaration, the ledger claims no function here, AND the compiled obj still carries data bytes.
# MEASURED 2026-10-17 (agent buildlock-hk2), both objs read straight out of the COFF section table:
#   src/dinput/DInputFormats.cpp  sections .drectve(42) + .rdata(4984), ZERO .text. Contents: three
#       `const DIDATAFORMAT` and their `static const DIOBJECTDATAFORMAT[]` arrays (c_dfDIKeyboard /
#       c_dfDIMouse / c_dfDIJoystick), every byte read out of 'LEGO Racers 2.exe' at the call-site
#       address (header at the OG 0x0053abfc family, rgodf was OG 0x0052cc00) -- see the file header.
#   src/dinput/DInputGuids.cpp    sections .drectve(42) + .rdata(816), ZERO .text. Contents: no source
#       declarations at all -- `#define INITGUID` + <initguid.h> + <dinput.h> emits real STORAGE for
#       every DirectInput GUID the call sites use (IID_IDirectInput8A @0x00538478, GUID_SysKeyboard
#       @0x005383c8, the five force-feedback effect GUIDs @0x00538378-0x005383b8), each one matched
#       against the retail image rather than recalled.
# Neither TU has a golden or a status.json row (measured: 0 rows name either file), so exempting them
# cannot make a golden pass that was not passing.
# ADD A PATH ONLY WITH A PACKET showing the TU emits data and owns no function -- a file at a listed
# path that gets GUTTED still goes red, because condition (3) re-reads the obj bytes every sweep.
# The two src/data files below also own no ledger functions. SP5 emits only .data/.bss:
# IntConstants.cpp defines four-byte integers (.bss 8 B, .data 68 B before the special-character
# count moved to its owning TU, 64 B after). SingletonPointers.cpp defines ten null pointers
# (.bss 40 B). Neither has a .text section. The same ledger and object-data guards apply.
DATA_ONLY_TUS = frozenset({
    "src/data/IntConstants.cpp",
    "src/data/SingletonPointers.cpp",
    "src/dinput/DInputFormats.cpp",
    "src/dinput/DInputGuids.cpp",
})

# A section name that counts as DATA. `$`-grouped variants (.rdata$zzz, .data$r) are included; `.text`,
# `.debug$*` and `.drectve` are NOT -- CL.EXE puts a 42-byte `.drectve` in EVERY obj, so counting it
# would make the proof VACUOUS (a comment-only TU would appear to "carry data").
DATA_SECTION_PREFIXES = (".rdata", ".data", ".bss")


def coff_data_bytes(obj_path: str) -> int:
    """Total bytes the COFF object carries in DATA sections. Raises nothing: an unreadable obj -> 0,
    which means "not proven", which keeps the guard armed.

    COFF object layout: 20-byte file header (NumberOfSections at +2, SizeOfOptionalHeader at +16),
    an optional header (0 bytes for a .obj), then 40 bytes per section header with Name[8] at +0 and
    SizeOfRawData at +16."""
    try:
        b = open(obj_path, "rb").read()
        nsec = struct.unpack_from("<H", b, 2)[0]
        szopt = struct.unpack_from("<H", b, 16)[0]
    except (OSError, struct.error):
        return 0
    off, total = 20 + szopt, 0
    for _ in range(nsec):
        if off + 40 > len(b):
            break
        name = b[off:off + 8].rstrip(b"\x00").decode("ascii", "replace").lower()
        if name.startswith(DATA_SECTION_PREFIXES):
            total += struct.unpack_from("<I", b, off + 16)[0]
        off += 40
    return total


def ledger_owned_srcs(_cache={}) -> frozenset:
    """Every src path the LEDGER says a function lives in (repo-relative, lowercased)."""
    if "s" not in _cache:
        _cache["s"] = frozenset(r["src"].replace("\\", "/").lower()
                                for r in _status_functions().values() if r.get("src"))
    return _cache["s"]


def data_only_reason(src: str, objs: list) -> str | None:
    """Why a ZERO-FUNCTION TU may be exempted, or None when the guard must fire.

    THREE conditions, ALL required -- together they are what stops a declaration from silently
    absorbing a TU that legitimately should have functions:
      (1) EXACT PATH declared in DATA_ONLY_TUS. No glob, no directory prefix, no pattern, so an entry
          that is already there can never absorb a NEW file; a new file has to be added by name.
      (2) the LEDGER must claim NO function in this TU. If any status.json row names this src, then
          functions are expected here, so compiling to zero of them is data loss -- exemption void.
      (3) the compiled obj must STILL carry DATA bytes. This is the anti-gutting check: a TU truncated
          to a comment stub still matches the declaration, but it emits no .rdata, so the guard re-arms
          by itself -- the exemption cannot survive the very data loss it is exempting.
    """
    key = os.path.relpath(os.path.abspath(src), ROOT).replace("\\", "/").lower()
    if key not in {p.replace("\\", "/").lower() for p in DATA_ONLY_TUS}:
        return None
    if key in ledger_owned_srcs():
        return None
    nbytes = sum(coff_data_bytes(o) for o in objs)
    if nbytes <= 0:
        return None
    return (f"{nbytes} B of obj data sections, 0 ledger rows claim a function here")


# ============================ FIXUP-TARGET VERIFICATION =========================================
# A golden body whose operand is a branch/call target is compared with the immediate MASKED: in an
# UNLINKED obj the displacement is a relocation, so its bytes cannot equal the OG's and strict_verdict
# skips the byte compare on `#`. Until today nothing checked WHERE the jump goes, which is how a
# 5-byte `jmp` stub satisfied a byte-DONE golden for a function nobody had implemented (impl14,
# impl-verify-tu-ownership-pin). This closes it with the object file's own FIXUP records:
# `dumpbin /RELOCATIONS` says which symbol each rel32 field is patched with, and the ledger row that
# owns the OG's target address says WHERE the OG jumped.
#
# VERDICTS (per fixup, rolled up into strict_verdict's verdict):
#   FIXUP-OK        proven our fixup names the target the OG names (our target's bytes equal the OG
#                   slice at the target's own address-pinned row, or the row pins obj_label == symbol).
#   FIXUP-BAD       proven it does NOT. Hard failure, both sweeps. Three tiers, all sound:
#                   A  the target row is attributed by the ledger to file B, file B was compiled in
#                      this sweep and B's OWN function reproduces the target's bytes -- yet our fixup
#                      names a function of file A;
#                   B  the target row is attributed to file B (B != our file, not VENDORED), our file
#                      holds nothing reproducing those bytes, and our fixup names a local function.
#                      A floored callee CANNOT trip this: a same-file callee resolves to
#                      tsrc == my_src, and a cross-file one arrives as an UNDEF symbol.
#                   C  our instruction carries NO fixup, so our target is inside our own body: the OG
#                      must then target inside its own span at the same displacement.
#   FIXUP-* residual (XREF / DATA / UNMATCHED / V1 / UNALIGNED): the fixup cannot be resolved from an
#                   unlinked obj -- an UNDEF symbol (cross-TU/library), an OG target that is not a
#                   tracked function (vtable/pool/import thunk), or a v1 golden that pins no bytes at
#                   all. Residuals are NAMED, COUNTED and machine-listed, never folded into a claim of
#                   verification, and they do NOT fail the gate: unresolvable is not evidence of
#                   divergence, and failing it would demand a link the project cannot perform.
# ---------------------------------------------------------------------------------------------
_RELOC_HDR = re.compile(r"^RELOCATIONS #([0-9A-Fa-f]+)\s*$")
_RELOC_ROW = re.compile(r"^\s*([0-9A-F]{8})\s+(\S+)\s+([0-9A-F]{8})\s+([0-9A-F]+)\s+(\S.*?)\s*(\(.*\))?\s*$")
_SYM_ROW = re.compile(r"^([0-9A-F]{3,8}) ([0-9A-F]{8}) (\S+)\s+(.*?)\s*\|\s+(.*)$")


def _dumpbin(obj_path: str, backend: str, switch: str) -> str:
    binp = M.toolchain_bin(backend)
    env = dict(os.environ, PATH=binp + os.pathsep + os.environ.get("PATH", ""))
    r = M.run([os.path.join(binp, "DUMPBIN.EXE"), switch, M.WX.wp(os.path.abspath(obj_path))], env=env)
    if r.returncode != 0:
        M.fail(f"dumpbin {switch} failed:\n" + (r.stdout + r.stderr).strip())
    return r.stdout


_fixup_cache: dict = {}


def obj_fixups(obj_path: str, backend: str = "base") -> dict:
    """Parse an obj's COFF fixup records. Returns {"relocs": {sect: {offset: (type, sym)}},
    "syms": {name: {"sect","value","func","undef"}}}. Section offsets are the SAME numbers dumpbin
    prints in /disasm for an object (each function is its own section, addresses start at 0), so an
    instruction's triple address IS its relocation offset -- verified against AISystem.obj 2026-10-18."""
    key = (os.path.abspath(obj_path), backend, os.path.getmtime(obj_path))
    if key in _fixup_cache:
        return _fixup_cache[key]
    relocs: dict[int, dict] = {}
    sect = None
    for ln in _dumpbin(obj_path, backend, "/RELOCATIONS").splitlines():
        m = _RELOC_HDR.match(ln)
        if m:
            sect = int(m.group(1), 16)
            relocs.setdefault(sect, {})
            continue
        m = _RELOC_ROW.match(ln)
        if m and sect is not None:
            relocs[sect][int(m.group(1), 16)] = (m.group(2), m.group(5))
    syms: dict[str, dict] = {}
    for ln in _dumpbin(obj_path, backend, "/SYMBOLS").splitlines():
        m = _SYM_ROW.match(ln)
        if not m:
            continue
        name = m.group(5).split(" (")[0].strip()
        syms[name] = {"sect": m.group(3), "value": int(m.group(2), 16),
                      "func": "()" in m.group(4), "undef": m.group(3) == "UNDEF"}
    out = {"relocs": relocs, "syms": syms}
    _fixup_cache[key] = out
    return out


def _row_address_index(_cache={}):
    """[(start, end, row)] sorted by START, over every ledger row that pins an address span.
    The sort KEY is the span alone: distinct ledger rows legitimately share one [start,end) (alias /
    dead-alias rows), and letting sorted() fall through to the row dict on a tie raises
    "'<' not supported between instances of 'dict' and 'dict'". Ties keep ledger order, so row_at()
    stays deterministic run to run. Measured on the live ledger 2026-10-18: rows DO share spans."""
    if "idx" not in _cache:
        p = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
        rows = json.load(open(p, encoding="utf-8")).get("functions", {}).values()
        idx = sorted(((int(r["pc_addr"], 16), int(r["pc_addr"], 16) + int(r["pc_size"], 16), r)
                      for r in rows if r.get("pc_addr") and r.get("pc_size")),
                     key=lambda t: (t[0], t[1]))
        _cache["idx"] = idx
    return _cache["idx"]


def row_at(va: int):
    """The ledger row whose own [pc_addr, pc_addr+pc_size) contains va, else None."""
    idx = _row_address_index()
    lo, hi = 0, len(idx)
    while lo < hi:
        mid = (lo + hi) // 2
        if idx[mid][1] <= va:
            lo = mid + 1
        else:
            hi = mid
    return idx[lo][2] if lo < len(idx) and idx[lo][0] <= va else None


CT_MASK = M.CF_TARGET_MASK


def ct_target(skel: str):
    """(mnemonic, direct?) for a golden instruction whose operand is a DIRECT branch/call target.
    Indirect (`jmp dword ptr [...]`) and non-control instructions return None -- nothing to resolve."""
    body = skel.split("|")[0].strip()
    if not body:
        return None
    mn = body.split()[0].lower()
    if mn not in CT_MASK:
        return None
    rest = body[len(mn):].strip()
    return (mn, bool(rest) and "ptr" not in rest and "[" not in rest)


def rel_disp_of(triples, i):
    """Decode the branch displacement of instruction i from ITS OWN BYTES, or None if the instruction
    carries no direct displacement. Returns (displacement, offset-of-the-displacement-field).
    Covers every form a masked `#` control target can encode as:
      E8/E9 rel32 (5 B)   call/jmp far-form
      0F 8x rel32 (6 B)   near jcc
      70-7F / E0-E3 / EB rel8 (2 B)   short jcc, loop*, jmp short
    The SHORT forms matter: their operand is masked to `#` by the strict skeleton exactly like a
    rel32, so the byte layer skips their 1-byte displacement too -- an unchecked short jump is the
    same hole in a smaller shoe. Measured on src/screenfades: 1 of the 2 masked targets is a `jz #`."""
    by = bytes.fromhex(triples[i][1]) if triples[i][1] else b""
    if len(by) == 5 and by[0] in (0xE8, 0xE9):
        return int.from_bytes(by[1:5], "little", signed=True), 1
    if len(by) == 6 and by[0] == 0x0F and 0x80 <= by[1] <= 0x8F:
        return int.from_bytes(by[2:6], "little", signed=True), 2
    if len(by) == 2 and (0x70 <= by[0] <= 0x7F or 0xE0 <= by[0] <= 0xE3):
        return int.from_bytes(by[1:2], "little", signed=True), 1
    return None


def fixup_worthy(og_tr) -> bool:
    """Does this OG slice hold at least one masked DIRECT branch/call target? If not there is nothing
    for check_fixups to resolve, and the caller skips building a FixupCtx (i.e. the two dumpbin runs
    behind it). Measured on the corpus: about half of the goldens contain none."""
    for t in og_tr:
        sk = M.norm_insn(t[2])
        ct = ct_target(sk)
        if ct and ct[1] and "#" in sk:
            return True
    return False


def golden_triples(gpairs, va):
    """A v2 golden's lines as (addr, hex_bytes, text) triples, or None if a line declares no length.
    A golden stores no addresses, but it IS a contiguous slice and every v2 line carries its own byte
    length (`|N`), so the addresses follow from the row's pc_addr. `text` is the golden's own strict
    skeleton -- which is what check_fixups reads for the mnemonic and the `#` mask -- and the bytes,
    when the line has them, are what a branch displacement is decoded from."""
    out, addr = [], va
    for skel, by in gpairs:
        head, sep, tail = skel.rpartition(" |")
        if not sep:
            return None
        try:
            ln = int(tail)
        except ValueError:
            return None
        out.append((addr, by, head))
        addr += ln
    return out


def check_fixups(ctx):
    """(bad, resid): verify every masked direct branch/call target of ONE golden against the object
    file's fixup records. The compared instruction lists come from the context (ctx.og_tr /
    ctx.ours_tr, index-aligned with the pairs strict_verdict was handed); see the block comment above
    for the verdict classes."""
    og_tr, ours_tr = ctx.og_tr, ctx.ours_tr
    bad, resid = [], collections.Counter()
    for i, og in enumerate(og_tr):
        if i >= len(ours_tr):
            break
        sk_og = M.norm_insn(og[2])
        ct = ct_target(sk_og)
        if not ct or "#" not in sk_og:
            continue
        if not ct[1]:
            resid["FIXUP-INDIRECT"] += 1
            continue
        dec = rel_disp_of(og_tr, i)
        if dec is None:
            resid["FIXUP-UNDECODABLE"] += 1
            continue
        rel, fld = dec
        t_og = og[0] + len(og[1]) // 2 + rel
        our_addr = ours_tr[i][0]
        # A fixup record belongs to OUR obj, so it is keyed by OUR displacement-field offset. The byte
        # layer has already proved the two instructions have equal length, but ask ours, not the OG's.
        d_ours = rel_disp_of(ours_tr, i)
        fx = ctx.reloc_at(our_addr + (d_ours[1] if d_ours else fld))
        if fx is None:
            # No fixup means our displacement is FINAL (the assembler resolved it in-place), so it must
            # equal the OG's byte for byte: the two instructions are index-aligned and length-equal (the
            # byte layer already proved that), so an EQUAL displacement is an equal target and a
            # DIFFERING one is a proven wrong target. No layout assumption is needed for that, which is
            # why this does NOT test "is the OG target inside the function" -- a short jump may legally
            # leave the recorded span, and calling that a divergence would be a false positive.
            if d_ours is None:
                resid["FIXUP-UNDECODABLE"] += 1
            elif not (ctx.row_va <= t_og < ctx.row_va + ctx.row_size):
                # The OG's target sits OUTSIDE its own recorded function, and with no fixup on either
                # side neither object can NAME a landing point. The two binaries do not share a layout,
                # so the displacements are not commensurable and a difference proves nothing -- calling
                # that a finding would be an unsupported FAIL. Measured: cMenuBoxManager::SwitchOnOff
                # 0x00419680, whose OG `je` lands 0x40 past its own base inside a NEIGHBOURING row.
                resid["FIXUP-OUTSIDE"] += 1
            elif d_ours[0] != rel:
                bad.append(("C", i, sk_og, f"no fixup on either side, so the displacement is final, "
                            f"and it differs: OG {rel:+d} -> 0x{t_og:08x}, ours {d_ours[0]:+d} -> "
                            f"0x{our_addr + len(ours_tr[i][1]) // 2 + d_ours[0]:08x} (obj)"))
            else:
                # Intra-function and displacement-equal: the target WAS checked, not skipped.
                resid["FIXUP-OK-intra"] += 1
            continue
        rtype, sym = fx
        # Follow pure-jmp THUNKS. VC6 emits them constantly (dyninit / static-registration `_$E*`
        # thunks, adjustor thunks, and a destructor the optimiser chose not to inline), and each hop
        # is invisible to the byte layer: `jmp X` and `call X` are indistinguishable from `jmp Y` once
        # the operand is masked. Without this, a golden whose OG body calls a cross-TU function that
        # ours reaches through one extra local hop reads as a wrong target. Measured on the first
        # global run: 2 of the 6 findings were exactly this -- `??_GcBonusVortex` calls our
        # `??1cBonusVortex`, which `jmp ??1cGeneralStatic@@UAE@XZ` (= the OG's own target row
        # 0x004a3db0), and `BonusPickups.registration_thunk` `jmp _$E6`, whose next hop is
        # `??0cClassRegistration@@QAE@PAD@Z`. Both chains LEAVE this obj, so they are XREF residuals.
        hops = 0
        while hops < 4:
            s = ctx.syms.get(sym)
            if s is None or s["undef"] or not s["func"]:
                break
            nxt = ctx.thunk_hop(sym)
            if nxt is None:
                break
            sym, hops = nxt, hops + 1
        if hops:
            # Named so the census can show it: the target was reached through a thunk chain, so the
            # verdict below rests on the chain's END, not on the symbol the call names.
            resid["FIXUP-THUNK"] += hops
        s = ctx.syms.get(sym)
        if s is None or s["undef"] or not s["func"]:
            # UNDEF = defined in another obj (cross-TU call / library): the unlinked obj cannot say
            # where it lands. A non-function symbol (string/global/vtable) is a data reference.
            resid["FIXUP-XREF" if (s and s["undef"]) else "FIXUP-DATA"] += 1
            continue
        tgt = ctx.row_at(t_og)
        if tgt is None:
            resid["FIXUP-DATA"] += 1
            continue
        if ctx.pin(tgt) == sym:
            resid["FIXUP-OK-pin"] += 1
            continue
        if ctx.byte_match(tgt, sym):
            resid["FIXUP-OK-bytes"] += 1
            continue
        tsrc = src_key(tgt.get("src") or "") if tgt.get("src") else ""
        if LV.is_vendor(tgt):
            # vendor bytes are not reconstructable, so nothing of ours CAN equal them
            resid["FIXUP-VENDOR"] += 1
        elif tsrc and tsrc != ctx.my_src:
            hit = ctx.src_match(tgt, tsrc)
            if hit:
                bad.append(("A", i, sk_og, f"OG target 0x{t_og:08x} is row {tgt.get('pc_addr')} of "
                            f"{tgt.get('src')}, byte-reproduced THERE by {hit}, but our fixup at insn "
                            f"#{i} names {sym} of {ctx.my_src}"))
            elif not ctx.local_match(tgt):
                # Before convicting, walk OUR OWN call chain from the callee. VC6 routes a great deal
                # of traffic through local hops (dyninit `_$E*` thunks, an adjustor thunk, a destructor
                # the optimiser declined to inline), and each hop is invisible once the operand is
                # masked. A chain that LEAVES this obj (any hop names an UNDEF symbol) cannot be
                # refuted without a link, so it is a named residual; a chain that dead-ends inside the
                # obj without ever reproducing the target row is the trap-stub shape, and convicts.
                # Measured on the first global run: 2 of 6 findings were escaping chains --
                # `??_GcBonusVortex` -> `??1cBonusVortex` -> `jmp ??1cGeneralStatic@@UAE@XZ` (the OG's
                # own target row 0x004a3db0), and `BonusPickups.registration_thunk` -> `_$E6` ->
                # `??0cClassRegistration@@QAE@PAD@Z`.
                reach, escaped = ctx.local_chain(sym)
                thru = next((lb for lb in reach if ctx.byte_match(tgt, lb)), None)
                if thru:
                    resid["FIXUP-OK-bytes"] += 1
                elif escaped:
                    resid["FIXUP-ESCAPED"] += 1
                else:
                    bad.append(("B", i, sk_og, f"OG target 0x{t_og:08x} is row {tgt.get('pc_addr')} of "
                                f"{tgt.get('src')}, this TU holds nothing reproducing those bytes, and "
                                f"our fixup at insn #{i} names local function {sym}, whose call chain "
                                f"dead-ends inside this obj"))
            else:
                resid["FIXUP-UNMATCHED"] += 1
        else:
            # an intra-TU target our own file does not reproduce = a floored or unimplemented callee.
            # THIS golden's bytes are still identical; the callee's fidelity is the callee's row to
            # fail on, not this one's.
            resid["FIXUP-UNMATCHED"] += 1
    return bad, resid


def _index_by_src(pool: dict) -> dict:
    """`label -> (src, triples)` regrouped as `src_key -> [(label, triples)]`. Build once per unit."""
    out: dict[str, list] = {}
    for lb, (src, tr) in pool.items():
        out.setdefault(src_key(src), []).append((lb, tr))
    return out


def _og_target_slice(og_lines, row, _cache={}):
    """Normalized OG pairs for a TARGET row's own [pc_addr, pc_size), cached by address. Shared across
    candidates: one sweep slices the same callee hundreds of times (every caller of a hot function),
    and extract_va_range + normalize_all is the expensive part of a fixup check."""
    k = (row.get("pc_addr"), row.get("pc_size"))
    if k not in _cache:
        try:
            tr = M.extract_va_range(og_lines, int(row["pc_addr"], 16), int(row["pc_size"], 16))
            _cache[k] = M.normalize_all(tr)
        except (SystemExit, ValueError, TypeError):
            _cache[k] = None
    return _cache[k]


class FixupCtx:
    """What check_fixups needs about ONE candidate function. `pool` maps label -> (src, triples)."""

    def __init__(self, fixups, label, og_lines, row, pool, pool_of, og_tr, ours_tr, by_src=None,
                 my_src_path=None):
        # `fixups` is a PRE-PARSED obj_fixups() dict, not an obj path. That is deliberate:
        # `compile_obj` writes every build variant of a file to the SAME shared
        # <cache>/build/<basename>.obj, so an obj PATH outlives its contents -- resolving one lazily
        # after a later variant recompiled it reads another compile's relocations, which turned 3 real
        # src/ai goldens into false FIXUP-BADs on the first run of this check (measured 2026-10-18).
        # Callers therefore parse the records next to the disasm taken from the same obj.
        fx = fixups
        self.relocs_by_sect = fx["relocs"]
        self.syms = fx["syms"]
        self.label = label
        # src paths arrive in mixed case (a sweep passes them as given, the ledger stores them
        # lowercased), so fold once here or every "same TU?" test below is case-sensitive.
        # `my_src_path` is the source file this candidate was ACTUALLY compiled from. Deriving the
        # owning file from pool_of[label] is wrong for a compiler-generated label that collides
        # across objs (`_$E6` / `_$E7` exist in many TUs): the first file wins the setdefault, which
        # made BonusPickups.cpp's OWN registration thunk read as a foreign function and convicted it
        # as a tier-B trap stub (measured 2026-10-18).
        self.my_src = src_key(my_src_path) if my_src_path else src_key(pool_of.get(label, ""))
        s = self.syms.get(label)
        self.sect = int(s["sect"][4:], 16) if (s and s["sect"].startswith("SECT")) else None
        self.row_va = int(row["va"], 16)
        self.row_size = int(row["size"], 16)
        self.og_lines = og_lines
        self.pool = pool                      # label -> (src, triples)
        # src_key -> [(label, triples)] over EVERY compiled function, so a question about one file
        # ("did the file that OWNS the target row reproduce its bytes?") searches that file instead of
        # the whole sweep. Build it once per unit and pass it in; deriving it here would rebuild the
        # whole index per golden.
        self.by_src = by_src if by_src is not None else _index_by_src(pool)
        self.og_tr = og_tr                    # the OG slice triples (addresses ARE VAs)
        self.ours_tr = ours_tr                # our candidate's triples, index-aligned with og_tr
        # set by strict_verdict when it runs the check; the caller counts it into its census even for a
        # candidate that ends up BYTE-OK (which is most of them).
        self.resid = collections.Counter()

    def reloc_at(self, off):
        if self.sect is None:
            return None
        return self.relocs_by_sect.get(self.sect, {}).get(off)

    def row_at(self, va):
        """The ledger row owning the OG's target address. A method (not the module function) so the
        fixup control can fabricate an address space without a ledger or a compile."""
        return row_at(va)

    @staticmethod
    def pin(row):
        return (row.get("obj_label") or "").strip() or None

    def triples_match(self, tgt_row, tr):
        """True if the compiled function `tr` reproduces the OG bytes of the target row."""
        want = _og_target_slice(self.og_lines, tgt_row)
        if not want or not tr:
            return False
        base = tr[0][0]
        got = M.normalize_all([t for t in tr if t[0] - base < int(tgt_row["pc_size"], 16)])
        return strict_verdict(want, got)[0] == "BYTE-OK"

    def byte_match(self, tgt_row, sym):
        """True if OUR function named `sym` reproduces the OG bytes of the target row."""
        ent = self.pool.get(sym)
        return ent is not None and self.triples_match(tgt_row, ent[1])

    def local_match(self, tgt_row):
        """Any function of THIS obj reproducing the target row? (a legitimate local home for it)"""
        return any(self.triples_match(tgt_row, tr) for _lb, tr in self.by_src.get(self.my_src, ()))

    def thunk_hop(self, sym):
        """The symbol `sym` reaches if -- and only if -- it is a THUNK: a function whose entire body is
        one direct `jmp`. Returns None otherwise (including for `jmp [reg+x]`, which has no named
        target). Reads the hop out of the SAME relocation table, keyed by the thunk symbol's own
        section + value, so nothing is inferred from addresses."""
        ent = self.pool.get(sym)
        if not ent or len(ent[1]) != 1:
            return None
        tr = ent[1][0]
        dec = rel_disp_of([tr], 0)
        if not dec:
            return None
        sk = M.norm_insn(tr[2])
        if not sk or sk.split()[0].lower() != "jmp" or "[" in sk:
            return None
        s = self.syms.get(sym)
        if not s or not s["sect"].startswith("SECT"):
            return None
        r = self.relocs_by_sect.get(int(s["sect"][4:], 16), {}).get(s["value"] + dec[1])
        return r[1] if r else None

    def src_match(self, tgt_row, tsrc):
        """LABEL of a compiled function the LEDGER attributes to file `tsrc` that reproduces the
        target row's OG bytes, else None. This is tier A's proof: the OWNING file does hold these
        bytes, so a fixup for this target that names a function of a DIFFERENT file cannot be a
        toolchain artifact -- it is a wrong target."""
        for lb, tr in self.by_src.get(tsrc, ()):
            if self.triples_match(tgt_row, tr):
                return lb
        return None

    def _sect_of(self, sym):
        s = self.syms.get(sym)
        return int(s["sect"][4:], 16) if (s and s["sect"].startswith("SECT")) else None

    def direct_targets(self, sym):
        """Every symbol NAMED by a direct branch/call inside the body of local function `sym`, read
        out of the SAME relocation table (each instruction's triple address IS its section offset,
        per obj_fixups). Returns None when this obj holds no body for the symbol -- "unknown", which
        is not the same as "no calls"."""
        ent = self.pool.get(sym)
        if not ent:
            return None
        sect = self._sect_of(sym)
        if sect is None:
            return None
        table = self.relocs_by_sect.get(sect, {})
        out = []
        for k in range(len(ent[1])):
            dec = rel_disp_of(ent[1], k)
            if not dec:
                continue
            ct = ct_target(M.norm_insn(ent[1][k][2]))
            if not ct or not ct[1]:
                continue
            r = table.get(ent[1][k][0] + dec[1])
            if r:
                out.append(r[1])
        return out

    def local_chain(self, sym, depth=3):
        """Walk OUR OWN call chain out of `sym`. Returns (reach, escaped):
          reach   -- labels reachable through further PURE-JMP hops (the same narrow rule thunk_hop
                     uses, so a real body with work to do is never treated as a hop), and
          escaped -- True if any body visited makes a direct call/jmp to a symbol this obj does NOT
                     define, i.e. the chain LEAVES this object file. An unlinked .obj cannot say
                     where such a chain lands, so it can neither prove nor refute the target.
        Tier B therefore convicts only a chain that is SELF-CONTAINED in this obj and still never
        reproduces the target row -- the trap-stub shape. A stub whose body calls elsewhere is
        unprovable from an unlinked obj and is named FIXUP-ESCAPED instead. That asymmetry is
        deliberate and it is the cost of a no-false-positive check; it is documented in the packet."""
        reach, cur, seen, escaped = [], sym, {sym}, False
        for _ in range(depth):
            tgts = self.direct_targets(cur)
            if tgts is None:
                break
            for t in tgts:
                s = self.syms.get(t)
                if s is None or s["undef"] or not s["func"]:
                    escaped = True
            if escaped:
                break
            nxt = self.thunk_hop(cur)
            if nxt is None or nxt in seen:
                break
            seen.add(nxt)
            reach.append(nxt)
            cur = nxt
        return reach, escaped


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", action="append", default=[])
    ap.add_argument("--dir", help="verify every .cpp in this directory")
    ap.add_argument("--backend", help="force one back-end; default = each TU's pinned back-end "
                                      "from status.json (falls back to base)")
    ap.add_argument("--flags", default=None, help="force one flag string; default = each function's "
                                                  "pinned flags from status.json (falls back to "
                                                  f"{M.DEFAULT_FLAGS!r})")
    ap.add_argument("--inc", action="append", default=[])
    ap.add_argument("--quiet", action="store_true", help="only print failures + summary")
    ap.add_argument("--selftest", action="store_true",
                    help="run the SLICE-SPAN control: fabricate a TRUNCATED slice and prove the "
                         "length-aware check goes RED, then a correct slice GREEN. 0 = both fired "
                         "as required, 1 = the check cannot fail (VACUOUS), 2 = the control itself "
                         "is broken. Compiles nothing.")
    ap.add_argument("--selftest-crossmatch", action="store_true",
                    help="run the OWNERSHIP control: fabricate a pool where a 5-byte `jmp` trap "
                         "stub in a FOREIGN TU answers a golden owned elsewhere, and prove the "
                         "pinned resolver refuses it while the pre-patch first-match rule passed. "
                         "0 = every red went red, 1 = a red could not fail (VACUOUS), 2 = the "
                         "control itself is broken. Compiles nothing.")
    ap.add_argument("--selftest-labelpin", action="store_true",
                    help="run the LABEL-PIN control: prove a row's obj_label ATTRIBUTES an answer "
                         "its owning TU already gives (AMBIGUOUS -> BYTE-OK) and that a pin naming "
                         "no answering function, an unemitted symbol, or a FOREIGN TU's label is "
                         "LABELMISS -- never a PASS. 0 = every red went red, 1 = VACUOUS, "
                         "2 = the control itself is broken. Compiles nothing.")
    ap.add_argument("--selftest-fixup", action="store_true",
                    help="run the FIXUP-TARGET control: fabricate reloc + symbol records and prove "
                         "a branch/call whose fixup target provably is NOT the OG's target is "
                         "FIXUP-BAD (tiers A/B/C), that an unresolvable target is a NAMED residual "
                         "and not a failure, and that the PRE-PATCH compare passed every red fixture "
                         "(so the control measures the hole). 0 = ok, 1 = VACUOUS, 2 = broken.")
    ap.add_argument("--selftest-include", action="store_true",
                    help="run the include-default + C1083-abort control. Compiles nothing, so it is "
                         "safe while the build lock is held. 0 = ok, 2 = failing/broken.")
    ap.add_argument("--exempt", default=os.path.join(ROOT, "docs", "evidence", "_audit", "strict_exempt.json"),
                    help="allowlist of goldens that are genuine byte-matches but cannot be strict-auto-verified "
                         "(reloc-render addends, based-global addressing, linear-sweep desync). The SAME file "
                         "audit_bytematch.py gates on; these do NOT fail here either.")
    a = ap.parse_args()

    if a.selftest:
        return selftest_slice_span()
    if a.__dict__["selftest_crossmatch"]:
        return selftest_crossmatch()
    if a.__dict__["selftest_labelpin"]:
        return selftest_labelpin()
    if a.__dict__["selftest_fixup"]:
        return selftest_fixup()
    if a.__dict__["selftest_include"]:
        return selftest_include()

    srcs = list(a.src)
    if a.dir:
        srcs += sorted(os.path.join(a.dir, f) for f in os.listdir(a.dir) if f.endswith((".cpp", ".c")))
    if not srcs:
        print("error: pass --src or --dir", file=sys.stderr)
        return 2
    # ZERO-SOURCE GUARD: abort on a missing / 0-byte TU BEFORE the OG disasm and before CL.EXE.
    # An empty TU compiles "clean", so this very tool reported a plausible "20 pass / 12 fail"
    # sweep for the truncated src/brick/BrickBuilder.cpp on 2026-10-17 -- a data loss mistaken for
    # a regression. See match_function_2.require_live_source.
    for s in srcs:
        M.require_live_source(s)

    inc = [os.path.abspath(p) for p in a.inc]

    gidx = golden_index()
    og_lines = M.og_disasm_cached()

    # A golden may be satisfied by any function in ANY of the TU's objs (ICF folds cross files).
    # Each file is compiled with ITS OWN pinned back-end, not one global choice. Keep the raw obj
    # disassembly per back-end so the authoritative fallback can re-slice with a per-function size.
    # A function's build variant is PER FUNCTION (backend AND flags), so each file is compiled once
    # per distinct variant recorded for it and every variant's functions go into the pool.
    pool: dict[tuple, tuple[str, list[str]]] = {}      # key -> (src basename, legacy skeleton)
    obj_lines_for: dict[tuple, list[str]] = {}         # key -> its obj's disasm lines
    triples_of: dict[tuple, list] = {}                 # key -> its instruction triples
    src_of: dict[tuple, str] = {}                      # key -> its full src path
    file_vars: dict[str, list] = {}                    # full src path -> variants it was compiled under
    objs_of = collections.defaultdict(list)            # full src path -> the objs it compiled to
    fx_of: dict[tuple, dict] = {}                      # (src,backend,flags) -> its obj's fixup records
    obj_of: dict[tuple, bytes] = {}                    # retain the exact bytes for each build variant
    recompiled: dict[tuple, list[str]] = {}            # (src, backend, flags) -> obj disasm
    nfuncs = collections.Counter()                     # full src path -> functions it compiled
    for s in srcs:
        file_vars[s] = variants_for(s, forced_be=a.backend, forced_flags=a.flags)
        for be, fl in file_vars[s]:
            obj = M.compile_obj(s, be, fl, inc)
            objs_of[s].append(obj)
            lines = M.disasm(obj, be)
            # EAGER on purpose: this obj is valid only until the NEXT compile of this basename (shared
            # cache path). Parse its fixup records here, beside the disasm taken from the same bytes.
            with open(obj, "rb") as fp:
                obj_of[(s, be, fl)] = fp.read()
            fx_of[(s, be, fl)] = obj_fixups(obj, be)
            fns = split_obj_funcs(lines)
            nfuncs[s] += len(fns)
            for label, insns in fns.items():
                key = (s, be, fl, label)
                pool[key] = (os.path.basename(s), M.skels_legacy(insns))
                obj_lines_for[key] = lines
                # v2 goldens pin a trailing switch table as dd/db lines (tools/jumptable.py): render ours the
                # same way from this obj's relocations. No-op for every function without such a table; the
                # legacy (v1) skeleton above keeps the raw decode, so v1 verdicts cannot move.
                triples_of[key] = M.JT.retile_obj(insns, M.coff_obj(obj_of[(s, be, fl)]), label)
                src_of[key] = s
            if not a.quiet:
                print(f"  cc {os.path.basename(s):<34} backend={be:<5} flags={fl}")

    # A TU that yields ZERO compiled functions is a FAILURE, never a pass with 0 items: an empty
    # or gutted source gives an empty obj, and a sweep that checked nothing is UNVERIFIED. The
    # 0-byte BrickBuilder.cpp of 2026-10-17 is exactly this shape.
    dead = [s for s in srcs if not nfuncs.get(s)]
    # A DECLARED data-only TU (DATA_ONLY_TUS) is the ONLY exemption, and only while data_only_reason()
    # can still prove it (see its three conditions). Anything else that compiles to zero functions
    # aborts the sweep exactly as before, BEFORE any golden is compared, with rc=2.
    gutted = []
    for s in dead:
        why = data_only_reason(s, objs_of.get(s, []))
        if why:
            print(f"  DATA-ONLY {os.path.basename(s):<30} declared data-only TU ({why}) -- 0 functions "
                  f"is this file's shape, not data loss. No golden can come from it.")
        else:
            gutted.append(s)
    if gutted:
        for s in gutted:
            print(f"error: ZERO-FUNCTION TU: {s} compiled to 0 functions -- nothing was verified. "
                  f"An empty/gutted source is a data-loss signal, not a pass.", file=sys.stderr)
        print(f"note: the only exemption is the DECLARED data-only list in tools/verify_tu.py "
              f"(DATA_ONLY_TUS): {', '.join(sorted(DATA_ONLY_TUS)) or '(empty)'}. A listed file is "
              f"exempt only while the ledger claims no function in it AND its obj still carries data.",
              file=sys.stderr)
        return 2

    def recompile(src, be, fl):
        key = (src, be, fl)
        if key not in recompiled:
            recompiled[key] = M.disasm(M.compile_obj(src, be, fl, inc), be)
        return recompiled[key]

    # Goldens that ARE byte-matches but cannot be strict-auto-verified (reloc-render addends,
    # based-global addressing, linear-sweep desync). audit_bytematch.py -- the authoritative
    # byte-accuracy gate -- has always honoured this allowlist; verify_tu did not, so an exempted
    # golden showed here as a hard FAIL. Same file, same repo-relative lowercased keys.
    exempt = {}
    if os.path.exists(a.exempt):
        exempt = {k.replace("\\", "/").lower(): v
                  for k, v in json.load(open(a.exempt, encoding="utf-8")).items()}

    def exempt_reason(gpath):
        rp = golden_rel_key(gpath)
        return exempt.get(rp)

    # OWNERSHIP SCOPE: with an explicit --src list, only goldens whose LEDGER ROW says one of
    # these files owns them are this sweep's business. goldens_for() returns EVERY golden in the
    # shared <dir>/goldens directory, so without this a sibling TU's golden could be answered --
    # and credited -- by this TU's pool. audit_bytematch.py scopes its --src units the same way.
    owner_scope = {src_key(s) for s in a.src} if (a.src and not a.dir) else None

    # FIXUP-TARGET inputs (see check_fixups): the label-keyed shapes FixupCtx wants + the per-file
    # index, and the census. v2 goldens only, and only when their answer is a real compiled function.
    pool_lbl: dict = {}                                # label -> (src, triples)
    pool_of: dict = {}                                 # label -> src
    for k, tr in triples_of.items():
        pool_lbl.setdefault(k[3], (src_of[k], tr))
        pool_of.setdefault(k[3], src_of[k])
    by_src = _index_by_src(pool_lbl)
    fx_census = collections.Counter()

    def v2_fixup_check(info, hit, gpairs):
        """(verdict or None, why) for a v2 golden answered by `hit`. None means nothing to check."""
        va_s, size_s = info.get("va"), info.get("size")
        fxv = fx_of.get(hit[:3])
        if not va_s or not size_s or fxv is None:
            return None, ""
        og_tr = golden_triples(gpairs, int(va_s, 16))
        if og_tr is None or not fixup_worthy(og_tr):
            return None, ""
        ctx = FixupCtx(fxv, hit[3], og_lines, {"va": va_s, "size": size_s},
                       pool_lbl, pool_of, og_tr, triples_of[hit][:len(gpairs)], by_src,
                       my_src_path=src_of[hit])
        bad, resid = check_fixups(ctx)
        fx_census.update(resid)
        if bad:
            tier, i, sk, why = bad[0]
            return "FIXUP-BAD", (f"[tier {tier} insn #{i}] {sk}  {why}  "
                                 f"({len(bad)} masked target(s) wrong)")
        return None, ""

    seen, npass, nfail, nfallback, nv2, nexempt, nscoped = set(), 0, 0, 0, 0, 0, 0
    vcount = collections.Counter()
    for s in srcs:
        for g in goldens_for(s):
            if g in seen:
                continue
            seen.add(g)
            name = os.path.basename(g)
            is_v2, gpairs = read_golden(g)
            info = gidx.get(golden_rel_key(g)) or {}
            if owner_scope is not None and (info.get("src") or "") not in owner_scope:
                nscoped += 1
                if not a.quiet:
                    print(f"  SKIP  {name:<44} owned by {info.get('src') or 'NO LEDGER ROW'} "
                          f"-- not a TU given to --src")
                continue
            if is_v2:
                nv2 += 1

            # OWNERSHIP-PINNED resolution: only the TU the ledger row names may answer this golden.
            hit, verdict, why = resolve_hit(g, is_v2, gpairs, pool, triples_of, src_of, gidx, obj_of)
            vcount[verdict] += 1
            if hit is not None:
                # FIXUP-TARGET check on the V2 path only. A v2 golden IS the blessed OG bytes, so it
                # carries both the `#`-masked target AND its own displacement: the target can be checked
                # here without re-slicing the exe. A v1 golden carries no bytes at all, so its fixup
                # coverage comes from audit_bytematch.py, which slices the OG live. A PROVEN wrong
                # target revokes the PASS -- the bytes matched, but they matched around the wrong call.
                fbad, fwhy = v2_fixup_check(info, hit, gpairs) if is_v2 else (None, "")
                if fbad:
                    nfail += 1
                    vcount[fbad] += 1
                    print(f"  {fbad:<8} {name:<44} {fwhy}")
                    continue
                npass += 1
                if not a.quiet:
                    print(f"  PASS  {name:<44} <- {'v2 ' if is_v2 else ''}{pool[hit][0]}:{hit[3][:52]}")
                continue

            # The pinned compare missed. ONLY a golden the owning TU simply did not match may
            # still reach the authoritative per-function slice -- that test exists for a jump-TABLE
            # function (the golden excludes the trailing table while the obj decodes it as garbage)
            # and for a mixed-backend TU. NOINFO / NOOWNER / AMBIGUOUS are OWNERSHIP findings, and no
            # slice of the OG can answer "this golden has no owner" / "its owner is not here" /
            # "two of its functions answer it"; a v2 golden needs no slice either, because a v2
            # golden IS the blessed OG bytes. Both used to fall through, which is how a v2 golden
            # could still be PASSed by a foreign function's SHAPE.
            best, score = None, 0.0
            ok, ok_why = False, ""
            want = [p[0] for p in gpairs]
            if verdict == "FAIL" and not is_v2:
                cands = [k for k in pool if src_key(src_of.get(k, "")) == (info.get("src") or "")]
                for k in cands:
                    r = difflib.SequenceMatcher(None, want, pool[k][1]).ratio()
                    if r > score:
                        best, score = k, r
                if best:
                    lines = obj_lines_for.get(best, [])
                    label = best[3]
                    # If this function needs a build variant other than any its file was compiled
                    # under, recompile THAT file (src_of[best], not the loop's `s`) and RE-FIND the
                    # best label in the recompiled obj: under the wrong back-end a function can be so
                    # different that some OTHER function is its closest structural match.
                    bsrc = src_of.get(best)
                    want_var = ((info or {}).get("backend") or best[1],
                                (info or {}).get("flags") or best[2])
                    if bsrc and want_var not in file_vars.get(bsrc, []) and not (a.backend or a.flags):
                        lines = recompile(bsrc, *want_var)
                        cand = split_obj_funcs(lines)
                        label = max(cand, key=lambda lb: difflib.SequenceMatcher(
                            None, want, M.skels_legacy(cand[lb])).ratio(), default=label)
                    ok, ok_why = authoritative_ok(og_lines, lines, label, want,
                                                 (info or {}).get("va"), (info or {}).get("size"))

            if ok:
                npass += 1
                nfallback += 1
                if not a.quiet:
                    print(f"  PASS* {name:<44} <- authoritative slice (og-size/variant) {best[3][:38]}"
                      + (f"  [{ok_why}]" if ok_why else ""))
            else:
                why_ex = exempt_reason(g)
                if why_ex:
                    nexempt += 1
                    print(f"  EXEMPT {name:<43} allowlisted ({why_ex}) [{verdict}]")
                else:
                    nfail += 1
                    print(f"  {verdict:<8} {name:<44} {why}" + (f"  [{ok_why}]" if ok_why else ""))

    tail = f", {nfallback} via authoritative slice" if nfallback else ""
    v2tail = f", {nv2} v2" if nv2 else ""
    xtail = f", {nexempt} exempt" if nexempt else ""
    stail = f", {nscoped} skipped (owned by a TU outside this scope)" if nscoped else ""
    print(f"\n{npass} pass, {nfail} fail{tail}{v2tail}{xtail}{stail}  "
          f"({len(seen)} goldens, {len(pool)} functions compiled)")
    if any(k in vcount for k in ("NOINFO", "NOOWNER", "AMBIGUOUS", "LABELMISS")):
        print("  VERDICTS: " + "  ".join(f"{k}={v}" for k, v in sorted(vcount.items()))
              + "   (NOINFO/NOOWNER/AMBIGUOUS are UNVERIFIED and LABELMISS is a pin that disagrees "
                "with the object file -- none of them is clean)")
    if fx_census:
        proven = {k: v for k, v in fx_census.items() if k.startswith("FIXUP-OK")}
        resid = {k: v for k, v in fx_census.items() if not k.startswith("FIXUP-OK")}
        print("  FIXUP-TARGET: PROVEN " + ("  ".join(f"{k}={v}" for k, v in sorted(proven.items())) or "0")
              + "   RESIDUAL " + ("  ".join(f"{k}={v}" for k, v in sorted(resid.items())) or "0")
              + "   (residual = unresolvable from the obj: named, counted, NOT verified)")
    return 1 if nfail else 0


if __name__ == "__main__":
    raise SystemExit(main())
