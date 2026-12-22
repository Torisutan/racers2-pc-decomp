"""rematch_rows.py - re-prove ledger rows against their EXISTING goldens and (optionally) promote clean ones.

Built 2026-11-30 for the NO-RAW cleanup loop: a row demoted to IDENTIFIED/FLOOR-RAW keeps its golden (the
OG byte oracle). After the raw constructs in its body are replaced by modelled members/globals, this tool
re-runs match_function_2 against that golden under the row's pinned (backend, flags), and with --promote
records BYTE-OK + sets DONE -- but only when ALL of these hold:
  1. match_function_2 PASS against the stored golden (strict skeleton + byte layer),
  2. the function's own definition (located by its OG-address annotation, the same resolver
     variant_search uses) contains no asm/raw construct per audit_no_asm_raw's patterns,
  3. reloc_target_check --pc is clean (relocated operands point at the right values/globals).
The label is the row's fn_field obj_label, else derived from the golden name / --label.

  python tools/rematch_rows.py 0x401e00 0x401e90            measure only
  python tools/rematch_rows.py --src src/brick/BrickBuilder.cpp          every row of a TU that has a golden
  python tools/rematch_rows.py ... --promote --agent ID       promote the clean PASSes (then lr2db sync)
"""
import argparse, json, os, re, sqlite3, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DB = os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite")
sys.path.insert(0, HERE)
# 0x400000 itself is excluded: it is the image BASE (no code/data lives there; .text starts 0x401000) and in game code it is bit 22, e.g. the cObject::m_objControl flag `| 0x400000`.
IMG_LIT = re.compile(r"\b0x0*(?!400000\b)(?:4[0-9a-f]{5}|[56][0-9a-f]{5})\b", re.I)


def _py(args, env=None, timeout=1800):
    r = subprocess.run([sys.executable] + args, capture_output=True, text=True, cwd=ROOT, errors="replace",
                       env=dict(os.environ, **(env or {})), timeout=timeout)
    return r.returncode, (r.stdout or "") + (r.stderr or "")


def measure_many(jobs):
    return [measure(*j) for j in jobs]


def measure(row, label_override, agent):
    """Worker: match one row against its golden + raw-free check. No writes."""
    import variant_search as VS
    pc, size, state, src, golden = row[:5]
    rec = dict(pc=pc, state=state, src=src, golden=golden, verdict=None)
    try:
        rec["cfg"] = cfg = VS.config_from_db(pc)
    except SystemExit:
        rec["cands"] = []
        return rec
    label = label_of(row, label_override)
    if label and not label_override and not pin_has_no_body(cfg, label) and VS.label_contradicted(cfg, label):
        label = None   # stored label's definition is annotated with ANOTHER row's address: re-resolve
    try:
        rec["cands"] = cands = [label] if label else candidate_labels(src, pc)
    except Exception as ex:   # compile failure inside the address-first resolver
        rec.update(cands=[], abort=True, why=str(ex)[:200])
        return rec
    # Byte-identical twins (adjustor thunks, ICF-able stubs) all match the OG bytes, so the FIRST passing
    # candidate can be the wrong function -- and the raw-free check would then read the twin's definition.
    # Only a candidate whose definition is annotated with THIS row's address may stand for it.
    # (2026-11-30: 0x433490/0x4bcf20 PreparePhysics were recorded under UpdatePhysics.)
    if not label and len(cands) > 1:
        owned = [c for c in cands if VS.label_fits_source(cfg, c)]
        if len(owned) != 1:
            owned = [c for c in (owned or cands) if c in thunk_twin_by_name(pc, cands)]
        if len(owned) != 1:
            rec.update(cands=cands, ambiguous=True)
            return rec
        cands = rec["cands"] = owned
    res, used = None, None
    for lab in cands:
        mf = [os.path.join(HERE, "match_function_2.py"), "--src", src, "--func", lab, "--og-va", f"0x{pc:x}",
              "--og-size", cfg["og_size"], "--backend", cfg["backend"], "--flags", cfg["flags"],
              "--match-file", golden, "--json"]
        rc, out = _py(mf, env={"LR2_AGENT": agent})
        if "compile failed" in out:
            rec["abort"] = True
            return rec
        try:
            j = json.loads(out[out.index("{"):])
        except ValueError:
            continue
        if res is None or j.get("pass"):
            res, used = j, lab
        if j.get("pass"):
            break
    if res is None:
        return rec
    rec["verdict"] = "PASS" if res.get("pass") else "FAIL"
    rec["used"] = used
    rec["clean"], rec["why"] = body_is_clean(src, used, pc)
    return rec


import audit_no_asm_raw as _A
CHAR_ARITH = _A.PATTERNS["CHARARITH"]   # single source: the ratchet's own pattern (raw-audit-charcast)
# `_$E<n>` (04.12.2026): VC6's dynamic-initializer / atexit-teardown functions for a file-scope object with a
# ctor/dtor. Like ??_G they cannot be spelled in C++ -- the dev wrote only the global definition.
COMPILER_GENERATED = re.compile(r"\?\?_[EG]\w+@@|\?[\w]+@\w+@@W[0-9A-P]+@|_\$E\d+$")
THUNK_METHOD = re.compile(r"::(?:@\d+@)?(~?\w+)\(\)")


def thunk_twin_by_name(pc, cands):
    """Tie-break for MI adjustor-thunk twins (`@88@` UpdatePhysics / PreparePhysics / ??_E): all are
    `sub ecx,N; jmp <reloc>`, byte-identical with the reloc masked, so bytes cannot tell them apart. The row's
    ps2_name names the method the thunk forwards to; keep only candidates whose mangled label is that method's
    adjustor (`?Method@Class@@W...`, or `??_E...@@W...` for a destructor). Returns [] when it cannot decide."""
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    row = con.execute("select ps2_name from fn where pc=?", (pc,)).fetchone()
    con.close()
    name = (row and row[0]) or ""
    m = THUNK_METHOD.search(name)
    if not m or not ("@88@" in name or "adjustor" in name):
        return []
    meth = m.group(1)
    if meth.startswith("~"):
        return [c for c in cands if c.startswith("??_E") and "@@W" in c]
    return [c for c in cands if c.startswith(f"?{meth}@") and "@@W" in c]


def rows_for(pcs, src, all_rows=False):
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    q = ("select f.pc, f.size, f.state, f.src, f.golden, f.backend, f.flags, "
         "(select x.json from fn_field x where x.key=f.key and x.field='obj_label') "
         "from fn f where f.golden is not null and f.golden != '' and ")
    if all_rows:
        out = con.execute(q + "f.src is not null and f.src != '' order by f.src, f.pc").fetchall()
    elif src:
        out = con.execute(q + "f.src = ? order by f.pc", (src,)).fetchall()
    else:
        out = [r for pc in pcs for r in con.execute(q + "f.pc = ?", (pc,)).fetchall()]
    con.close()
    return out


def pin_has_no_body(cfg, label):
    """A pinned label with no written definition (compiler-generated ??_G/??_E/adjustor thunk, or an implicit /
    in-class ctor) cannot be 'contradicted' by an annotation -- label_contradicted would report it as such and
    the address resolver would then pick a byte TWIN owned by another row (0x473aa0 -> ??0cExplosionSmokingDebris,
    04.12.2026). Honour such a pin: if it is stale the label is simply absent from the obj and the match fails."""
    if COMPILER_GENERATED.match(label or ""):
        return True
    import variant_search as VS
    try:
        text = open(cfg["src"], encoding="latin-1", newline="").read()
        VS.find_definition(text, label, None, int(cfg["og_va"], 16))
    except SystemExit:
        return True
    except Exception:
        return False
    return False


def label_of(row, override):
    if override:
        return override
    lab = row[7]
    if lab:
        try:
            v = json.loads(lab)
            if isinstance(v, str) and v:
                return v
        except ValueError:
            return lab
    # golden named after the mangled label: `_Name_Class__QAE..._Z.match` -> `?Name@Class@@QAE...@Z`
    return None


def candidate_labels(src, pc):
    """Address-first: compile the TU (pinned variants) and return obj function names whose bytes equal the OG
    with relocation dwords masked -- exact (unmasked) matches first."""
    import reloc_target_check as R
    import match_function_2 as M
    import verify_tu as VT
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    size = con.execute("select size from fn where pc=?", (pc,)).fetchone()[0]
    con.close()
    names = []
    for be, fl in VT.variants_for(os.path.join(ROOT, src)):
        try:
            p = M.compile_obj(os.path.join(ROOT, src), be, fl, [])
        except SystemExit:
            continue
        coff = M.coff_obj(open(p, "rb").read())
        for h in R.resolve(coff, pc, size):
            if h[3] not in names:
                names.append(h[3])
    return names


_MACROS = None


VPTR_STORE = re.compile(r"(^|[^\w])vptr\s*=(?!=)|=\s*(\(\s*\w+\s*\**\s*\)\s*)?&\s*(vt_\w|\w*(_vt|_vtbl|_vtable|vtbl\w*|_vt[0-9a-f]+)\b)", re.I)


def raw_macros_for(src):
    """{name: kind} of asm/raw MACROS and header INLINE helpers visible in `src` -- demote_asm_raw's own
    detection (the line patterns alone miss `F(0x20c)`-style raw-offset macros), closed TRANSITIVELY over
    macros whose definition uses another raw macro (`VPTR(sym)` -> `F(0)`)."""
    global _MACROS
    import demote_asm_raw as DR
    if _MACROS is None:
        _MACROS = (DR.asm_raw_names([os.path.join(ROOT, "include"), os.path.join(ROOT, "src")]),
                   DR.header_inline_raw())
    macros, inl = _MACROS
    raw = open(os.path.join(ROOT, src), encoding="utf-8", errors="replace").read()
    local, scopes = {}, ["h:" + h for h in DR.include_closure(raw)] + [src]
    for sc in scopes:
        local.update(macros.get(sc, {}))
    for h in DR.include_closure(raw):
        local.update(inl.get(h, {}))
    # transitive closure over every #define visible in the TU and its headers
    defs = {}
    texts = [raw] + [open(os.path.join(ROOT, "include", h), encoding="utf-8", errors="replace").read()
                     for h in DR.include_closure(raw) if os.path.exists(os.path.join(ROOT, "include", h))]
    return close_raw_macros(local, texts)


def close_raw_macros(local, texts):
    """Close {name: kind} TRANSITIVELY over every #define in `texts` whose body uses a raw macro."""
    defs = {}
    for t in texts:
        t = re.sub(r"\\\n", " ", t)
        for m in re.finditer(r"^\s*#\s*define\s+(\w+)([^\n]*)$", t, re.M):
            defs[m.group(1)] = m.group(2)
    changed = True
    while changed and local:
        changed = False
        rx = re.compile(r"\b(" + "|".join(map(re.escape, local)) + r")\b")
        for name, body in defs.items():
            if name not in local and rx.search(body):
                local[name] = "RAW"
                changed = True
    return local


def body_is_clean(src, label, pc):
    """True when the definition annotated with this OG address has no asm/raw construct."""
    import variant_search as VS
    import audit_no_asm_raw as A
    # USER RULING 03.12.2026 ("goal should be 1:1 the src the dev wrote"): compiler-generated functions --
    # vector/scalar deleting dtors (??_E / ??_G) and MI adjustor thunks (`?M@C@@W..`, `??_E..@@W..`) -- have
    # no source text; the dev wrote only the virtual declarations that make the compiler emit them. These
    # mangled names cannot be spelled by hand in C++, so a PASS under such a label IS the compiler's output
    # from real class declarations: raw-free. (A hand-written stand-in such as `ScalarDeletingDtor` has an
    # ordinary name and is checked like any other body -- and is itself not 1:1 with the dev's source.)
    if COMPILER_GENERATED.match(label or ""):
        return True, "compiler-generated (emitted from class declarations)"
    text = open(os.path.join(ROOT, src), encoding="latin-1", newline="").read()
    try:
        s, e = VS.find_definition(text, label, None, pc)
    except SystemExit as ex:
        return None, f"definition not found: {ex}"
    text = A.blank_approved(src, text)      # owner-approved asm blocks; offsets stay valid
    # the auditor's OWN patterns + comment stripping, so this check and the ratchet cannot drift apart
    hits = [f"{k}: {line.strip()[:100]}" for line in A.strip_comments(text[s:e]).split("\n")
            for k in A.line_kinds(line)]
    # STRICTER than the ratchet: a bare image-address literal (0x00401000..0x006fffff) used as a VALUE,
    # e.g. `*(int *)b = 0x535488;` (a vptr stored as an int) -- audit_no_asm_raw only sees casted ones.
    hits += [f"ADDR-LIT: {line.strip()[:100]}" for line in A.strip_comments(text[s:e]).split("\n")
             if IMG_LIT.search(line)]
    # USER RULING 30.11.2026: an explicit vptr store (`vptr = &vt_X;`, `x->vptr = ...`) is RAW --
    # only a compiler-emitted vptr (real virtual hierarchy) counts.
    hits += [f"VPTR-STORE: {line.strip()[:100]}" for line in A.strip_comments(text[s:e]).split("\n")
             if VPTR_STORE.search(line)]
    mac = raw_macros_for(src)
    if mac:
        mrx = re.compile(r"\b(" + "|".join(map(re.escape, mac)) + r")\s*\(")
        hits += [f"MACRO-{mac[m.group(1)]}: {line.strip()[:100]}"
                 for line in A.strip_comments(text[s:e]).split("\n")
                 if not line.lstrip().startswith("#") for m in [mrx.search(line)] if m]
    return (not hits), "; ".join(hits[:3])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pcs", nargs="*")
    ap.add_argument("--src")
    ap.add_argument("--label")
    ap.add_argument("--promote", action="store_true")
    ap.add_argument("--agent", default="rematch")
    ap.add_argument("--states", default="IDENTIFIED,REIMPLEMENTED",
                    help="ledger states eligible (DONE rows are measured but never re-promoted)")
    ap.add_argument("--all", action="store_true", help="every eligible-state row with a golden, tree-wide")
    ap.add_argument("-j", type=int, default=1, help="parallel measure workers (promotion stays serial)")
    a = ap.parse_args()
    pcs = [int(x, 16) for x in a.pcs]
    rows = rows_for(pcs, a.src, a.all)
    if not rows:
        print("no rows with a golden")
        return 1
    import variant_search as VS
    import audit_no_asm_raw as A
    # positive control: the raw-free check must flag a known-raw line, or it proves nothing
    ctl = "int v = *(int *)((char *)this + 0x1a0); *(int *)0x0056E1C8 = 1;"
    if (sum(1 for rx in A.PATTERNS.values() if rx.search(ctl)) < 2 or not IMG_LIT.search("*(int *)b = 0x535488;")
            or not VPTR_STORE.search("    vptr = &vt_cMenuItem;") or not VPTR_STORE.search("p->vtable = (void *)&vt_cPassiveForceObject;")
            or not VPTR_STORE.search("    m_vt = (int)&cRegisterSea_vt;")
            or VPTR_STORE.search("    m_vptrCount = 1;") or VPTR_STORE.search("    p = &m_vtx;")
            or not CHAR_ARITH.search("Vector *dst = (Vector *)((char *)shell->m_shape.m_spheres + index * 0x14);")
            or CHAR_ARITH.search('    : cClassRegistration((char *)"cFlare")')
            or CHAR_ARITH.search("    Foo((char *)name, n + 1);")
            # runtime-stride pools are NOT raw (owner ruling 17.12.2026, CHARARITH narrowed to literals)
            or CHAR_ARITH.search("    return (char *)base + stride * idx;")):
        print("WEAK: audit_no_asm_raw patterns no longer flag the control line -- refusing to run")
        return 2
    # macro control (09.12.2026; the old ScriptedEvents.h F()/VPTR() control was de-rawed away):
    # (a) direct detection must see the raw `#define F(o)` in a TU that still has one, and
    # (b) the transitive closure must lift a macro built on a raw one (`VPTR(s)` -> `F(0)`).
    ctl_tus = [t for t in ("src/racer/LegoRacer.cpp", "src/menu/Menu.cpp", "src/minifigs/Minifigs.cpp")
               if os.path.exists(os.path.join(ROOT, t))
               and re.search(r"^\s*#\s*define\s+F\(o\)", open(os.path.join(ROOT, t), encoding="utf-8",
                                                               errors="replace").read(), re.M)]
    ctl_mac = raw_macros_for(ctl_tus[0]) if ctl_tus else {"F": "RAW"}
    ctl_tr = close_raw_macros({"F": "RAW"}, ["#define F(o) (*(int *)((char *)this + (o)))\n"
                                             "#define VPTR(s) (F(0) = (int)&s)\n#define OK(x) (x)\n"])
    if "F" not in ctl_mac or "VPTR" not in ctl_tr or "OK" in ctl_tr:
        print(f"WEAK: raw-macro detection lost its control (saw {sorted(ctl_mac)[:8]} / {sorted(ctl_tr)}) "
              "-- refusing to run")
        return 2
    if a.all:
        # measure only rows that could be promoted: eligible state + FLOOR-RAW/NEEDS-ASM verdict or no verdict
        con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
        keep = {r[0] for r in con.execute(
            "select f.pc from fn f left join match m on m.pc=f.pc where f.state in (%s)"
            % ",".join("?" * len(a.states.split(","))), a.states.split(","))}
        con.close()
        rows = [r for r in rows if r[0] in keep]
    print(f"measuring {len(rows)} rows with -j {a.j}", flush=True)
    jobs = [(row, a.label, f"{a.agent}-w{i % a.j}") for i, row in enumerate(rows)]
    if a.j > 1:
        import concurrent.futures as CF
        # one worker per agent id so every worker has its own compile dir
        by_worker = {}
        for jb in jobs:
            by_worker.setdefault(jb[2], []).append(jb)
        with CF.ProcessPoolExecutor(a.j) as ex:
            parts = list(ex.map(measure_many, by_worker.values()))
        recs = sorted((r for p in parts for r in p), key=lambda r: r["pc"])
    else:
        recs = measure_many(jobs)
    if any(r.get("abort") for r in recs):
        bad = sorted({r["src"] for r in recs if r.get("abort")})
        print("TUs that do not compile (rows skipped):", bad)
    promoted = 0
    for rec in recs:
        pc, state, src, golden, cfg = rec["pc"], rec["state"], rec["src"], rec["golden"], rec["cfg"]
        if rec.get("abort"):
            continue
        if rec.get("ambiguous"):
            print(f"0x{pc:08x} {state:13} AMBIGUOUS    {src}  (twins, none/several address-owned: {rec['cands'][:4]})")
            continue
        if rec.get("verdict") is None:
            print(f"0x{pc:08x} {state:13} NO-RESULT    {src}  (candidates {rec['cands'][:3]})")
            continue
        verdict, clean, why, used = rec["verdict"], rec["clean"], rec["why"], rec["used"]
        line = f"0x{pc:08x} {state:13} {verdict:5} raw-free={clean} {used}"
        if clean is False:
            line += f"  [{why}]"
        if a.promote and verdict == "PASS" and clean and state in a.states.split(","):
            rc, out = _py([os.path.join(HERE, "reloc_target_check.py"), "--pc", f"0x{pc:x}", "--any-state"],
                          env={"LR2_AGENT": a.agent + "-rtc"})
            if rc != 0:
                line += "  NOT PROMOTED: reloc_target_check " + out.strip().splitlines()[-1][:100]
            else:
                lr2 = os.path.join(HERE, "lr2.py")
                _py([lr2, "match-record", "--pc", f"0x{pc:x}", "--verdict", "BYTE-OK", "--src", src,
                     "--backend", cfg["backend"], "--flags", cfg["flags"], "--skel", "100", "--cf", "100",
                     "--tool", "rematch_rows"])
                rc, out = _py([lr2, "ledger-set", f"0x{pc:x}", "--state", "DONE", "--golden", golden,
                               "--field", f"obj_label={used}",
                               "--match", f"BYTE-OK via rematch_rows {time.strftime('%Y-%m-%d')} (raw-free rewrite)"])
                if rc == 0:
                    # promote-strict-gap (owner ruling 17.12.2026): the matcher can PASS a row by closing
                    # global+addend displacements with reloc arithmetic that the gate's strict_verdict
                    # does not accept (0x438d60 GetRandomJibber, 98.8% STRICT). The gate only audits DONE
                    # rows, so the row is flipped, its TU is audited exactly as the gate does, and a
                    # failure rolls the row straight back -- a promotion can never leave the gate red.
                    rc2, out2 = _py([os.path.join(HERE, "audit_bytematch.py"), "--src", src, "--quiet"],
                                    env={"LR2_AGENT": a.agent + "-strict"})
                    if rc2 != 0:
                        tail = [l for l in out2.strip().splitlines() if f"{pc:08x}" in l.lower()] or \
                               out2.strip().splitlines()[-1:]
                        _py([lr2, "match-record", "--pc", f"0x{pc:x}", "--verdict", "STRICT", "--src", src,
                             "--backend", cfg["backend"], "--flags", cfg["flags"], "--tool", "rematch_rows"])
                        _py([lr2, "ledger-set", f"0x{pc:x}", "--state", state,
                             "--match", f"STRICT via rematch_rows {time.strftime('%Y-%m-%d')}: matcher PASS but "
                                        f"gate strict_verdict fails -- {(tail[0] if tail else '')[:100]}"])
                        line += "  NOT PROMOTED: gate strict_verdict " + (tail[0] if tail else "")[:100]
                        print(line)
                        continue
                    promoted += 1
                    line += "  -> DONE (gate strict_verdict BYTE-OK)"
                else:
                    line += "  ledger-set failed: " + out.strip()[-120:]
        print(line)
    if promoted:
        _py([os.path.join(HERE, "lr2db.py"), "sync"])
        print(f"promoted {promoted}; lr2db synced")
        import journal
        journal.add("promote", f"rematch_rows: {promoted} row(s) -> DONE (raw-free, re-proven) in "
                    f"{a.src or (' '.join(a.pcs[:8]) if a.pcs else 'tree-wide sweep')}", by=a.agent or "")
    return 0


if __name__ == "__main__":
    sys.exit(main())
