"""fetch_repos.py - FIRST ACTION of every session and agent (user rule 04.12.2026: "always fetch the newest repo
before doing anything"). Fetches the project's GitHub repos, fast-forwards their local clones and brings upstream
changes back into THIS working tree (which is not a git repo - it is the Ghidra .rep folder).

Repos (same relative paths as the working tree):
  public mirror  C:\\Games\\racers2-pc-decomp     (LR2_MIRROR)     -> src/ include/ tools/
  private AI     C:\\Games\\racers2-pc-decomp-ai  (LR2_AI_REPO)    -> docs/ai/ AGENTS.md .claude/agents/

Safety (three-way, nothing is ever silently overwritten):
  - a file changed upstream is APPLIED only if the working-tree copy still equals the clone's OLD version
    (or already equals the new one) - i.e. nobody edited it locally since the last sync;
  - local AND upstream edits -> CONFLICT: the upstream version is written to scratch/fetch_conflicts/<path>, the
    working file is left alone, exit code 2 (stop and resolve before working);
  - a local golden whose ledger row upstream re-pointed (rename) is deleted ONLY if no row owns it and its rebuilt
    replacement is byte-identical; otherwise reported (retire_replaced_goldens);
  - upstream deletions are applied three-way safe: removed when the local file is still the common base,
    REPORTED (kept) when it was changed here; generated files (ledger dump, mirror README/LICENSE) are skipped;
  - a dirty or diverged clone is not touched (reported, exit 2).
Applied changes journal themselves (journal.py) and are followed by `lr2db sync` when ledger-relevant.

  python tools/fetch_repos.py            fetch + apply
  python tools/fetch_repos.py --dry      fetch + show what would be applied (clones not moved)
"""
import argparse, os, re, subprocess, sys  # noqa
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CONFLICTS = os.path.join(ROOT, "scratch", "fetch_conflicts")
REPOS = [
    ("mirror", os.environ.get("LR2_MIRROR", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "racers2-pc-decomp")),
     ("src/", "include/", "tools/", "docs/evidence/_db/dump/", "docs/evidence/_audit/strict_exempt.json")),
    ("ai", os.environ.get("LR2_AI_REPO", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "racers2-pc-decomp-ai")), ("docs/ai/", "AGENTS.md", ".claude/agents/", "tools/mirror_templates/", "docs/reference/psdk-feb2003/")),
]
# tools/mirror_templates/ (README/LICENSE/.gitignore/workflow source of the public mirror) is NOT in the mirror's
# tools/ (publish_mirror lays it out at the mirror's root), so it travels via the private AI repo; without it a
# collaborator's publish_mirror cannot build the README (2026-12-10: Shank-Mods/port1 held Laser claims waiting).
SKIP = {"mirror": ("tools/mirror_templates/",)}
BOOTSTRAP = {"ai": ("tools/mirror_templates/",)}   # copied in when ABSENT locally, even with no new upstream commit
# Collaboration (user 04.12.2026): files several people write are MERGED or REGENERATED, never conflicted.
JOURNAL = "docs/ai/journal.jsonl"                     # append-only -> union of lines, ordered by ts
GENERATED = ("docs/ai/STATE.md",                      # rendered by lr2db sync / state_doc
             "docs/evidence/_audit/no_asm_raw_baseline.json")   # rewritten by the ratchet
DUMP = "docs/evidence/_db/dump/"                      # ledger -> row-level three-way merge (ledger_merge.py)
sys.path.insert(0, HERE)
import user_rulings  # noqa: E402  (user rulings: never sync a revert in)


def git(repo, *args, check=True, binary=False):
    r = subprocess.run(["git", "-C", repo, *args], capture_output=True)
    if check and r.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)}: {r.stderr.decode(errors='replace').strip()}")
    return r.stdout if binary else r.stdout.decode("utf-8", errors="replace")


def blob(repo, rev, path):
    r = subprocess.run(["git", "-C", repo, "show", f"{rev}:{path}"], capture_output=True)
    return r.stdout if r.returncode == 0 else None


def norm(b):
    return None if b is None else b.replace(b"\r\n", b"\n")


def union_journal(cur, newb):
    """Both sides only APPEND: keep every distinct line, stable-sorted by its ts."""
    import json
    lines = (norm(cur) or b"").decode("utf-8").splitlines()
    have = set(lines)
    lines += [l for l in norm(newb).decode("utf-8").splitlines() if l and l not in have]
    def ts(l):
        try:
            return json.loads(l).get("ts", "")
        except ValueError:
            return ""
    return ("\n".join(sorted((l for l in lines if l), key=ts)) + "\n").encode("utf-8")


def pending_path(tag):
    return os.path.join(ROOT, "scratch", f"fetch_pending_{tag}.txt")


def pending_base(tag, repo):
    """The merge base of a fetch that was stopped before its ledger rows were merged, or "". The clone moves to upstream
    before the ledger merge, so without this the next fetch says "up to date" and the next publish writes our older
    rows over the collaborator's (0x46cba0 and 0x50b090, 23.12.2026)."""
    try:
        old = open(pending_path(tag), encoding="ascii").read().strip()
    except FileNotFoundError:
        return ""
    if not re.fullmatch(r"[0-9a-f]{40}", old) or not git(repo, "rev-parse", "--verify", "--quiet", old + "^{commit}", check=False).strip():
        raise RuntimeError(f"{pending_path(tag)} names no commit of the clone: an earlier fetch was stopped; compare the ledger by hand")
    return old


def set_pending(tag, old):
    os.makedirs(os.path.dirname(pending_path(tag)), exist_ok=True)
    tmp = pending_path(tag) + ".tmp"
    with open(tmp, "w", encoding="ascii") as f:
        f.write(old)
    os.replace(tmp, pending_path(tag))


def clear_pending(tag):
    try:
        os.remove(pending_path(tag))
    except FileNotFoundError:
        pass


def sync_repo(tag, repo, prefixes, dry):
    rep = {"applied": [], "conflict": [], "deleted": [], "removed": [], "same": 0, "merged": [], "regen": [], "note": "", "ruling": [],
           "dump": {}}
    if not os.path.isdir(os.path.join(repo, ".git")):
        rep["note"] = "no clone (skipped)"
        return rep, 0
    git(repo, "fetch", "--quiet", "origin")
    up = git(repo, "rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{u}", check=False).strip()
    if not up:
        rep["note"] = "branch has no upstream - not pulled (git branch -u origin/<branch>)"
        return rep, 2
    if git(repo, "status", "--porcelain").strip():
        rep["note"] = "clone has uncommitted changes - not pulled (a publish may be running; retry)"
        return rep, 2
    behind = int(git(repo, "rev-list", "--count", f"HEAD..{up}").strip() or 0)
    ahead = int(git(repo, "rev-list", "--count", f"{up}..HEAD").strip() or 0)
    unfinished = pending_base(tag, repo)
    if behind == 0 and not unfinished:
        rep["note"] = "up to date" + (f" ({ahead} local commit(s) not pushed yet)" if ahead else "")
        return rep, 0
    # A clone's own unpushed commits are DERIVED from this working tree (a publish whose push lost a race), so the
    # merge base is the true "old" state; the clone is then reset to upstream and the next publish re-adds ours.
    old = git(repo, "merge-base", "HEAD", up).strip() if ahead else git(repo, "rev-parse", "HEAD").strip()
    new = git(repo, "rev-parse", up).strip()
    if unfinished:
        old = unfinished
    elif not dry:
        set_pending(tag, old)                # cleared in main() once the ledger rows are merged too
    rc = 0
    for line in git(repo, "diff", "--name-status", "--no-renames", old, new).splitlines():
        st, path = line.split("\t", 1)
        if not path.startswith(prefixes) or path.startswith(SKIP.get(tag, ())):
            continue
        if path in GENERATED:
            rep["regen"].append(path)
            continue
        if path.startswith(DUMP):
            t = os.path.splitext(os.path.basename(path))[0]
            if st != "D":
                rep["dump"][t] = (blob(repo, old, path), blob(repo, new, path))
            continue
        dst = os.path.join(ROOT, path)
        cur = open(dst, "rb").read() if os.path.exists(dst) else None
        if user_rulings.protected(path):
            rv = user_rulings.violations_for(path, None if st == "D" else blob(repo, new, path))
            if rv:
                # a USER RULING pins this file: the incoming version breaks it -> keep ours, never apply
                rep["ruling"].append(f"{path} ({', '.join(rv)})")
                continue
        if st == "D":
            # three-way safe, exactly like an edit: delete locally only when the local copy is still the common
            # base (nobody here changed it); a locally changed file is reported, never removed (a re-added retired
            # header -- QuitState.h, 04.12.2026 -- is what never applying deletions produced)
            base = blob(repo, old, path)
            if cur is None:
                rep["same"] += 1
            elif norm(cur) == norm(base):
                rep["removed"].append(path)
                if not dry:
                    os.remove(dst)
            else:
                rep["deleted"].append(path)
            continue
        base, newb = blob(repo, old, path), blob(repo, new, path)
        if norm(cur) == norm(newb):
            rep["same"] += 1
        elif path == JOURNAL:
            rep["merged"].append(path)
            if not dry:
                open(dst, "wb").write(union_journal(cur, newb))
        elif norm(cur) == norm(base):            # untouched locally (or new file absent locally) -> safe
            rep["applied"].append(path)
            if not dry:
                os.makedirs(os.path.dirname(dst) or ".", exist_ok=True)
                open(dst, "wb").write(newb)
        else:
            rep["conflict"].append(path)
            rc = 2
            if not dry:
                c = os.path.join(CONFLICTS, tag, path)
                os.makedirs(os.path.dirname(c), exist_ok=True)
                open(c, "wb").write(newb)
    if not dry:
        git(repo, "reset", "--quiet", "--hard", up) if ahead else git(repo, "merge", "--ff-only", "--quiet", up)
    rep["note"] = (f"{behind} new commit(s) {old[:7]}..{new[:7]}" + (f" (dropped {ahead} derived local)" if ahead else "")
                   + (" [finishes a stopped fetch]" if unfinished else "") + (" [dry: clone not moved]" if dry else ""))
    return rep, rc


def bootstrap(tag, repo, dry):
    """Copy BOOTSTRAP files the clone's HEAD has but this tree lacks. The diff in sync_repo only sees commits made
    after this machine's last fetch, so a path that was skipped then (or added before this tool learned it) would
    never arrive. Only absent files are written; a local copy, changed or not, is never touched."""
    pre = BOOTSTRAP.get(tag)
    if not pre or not os.path.isdir(os.path.join(repo, ".git")):
        return []
    out = []
    for path in git(repo, "ls-tree", "-r", "--name-only", "HEAD", "--", *pre).splitlines():
        dst = os.path.join(ROOT, path)
        if os.path.exists(dst):
            continue
        out.append(path)
        if not dry:
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            open(dst, "wb").write(git(repo, "show", f"HEAD:{path}", binary=True))
    return out


def py(*args):
    r = subprocess.run([sys.executable, *args], cwd=ROOT, capture_output=True, text=True, encoding="utf-8",
                       errors="replace")
    return r.returncode, (r.stdout + r.stderr).strip()


def golden_label(src, pc, size, golden, name):
    """The obj label of a collaborator-DONE row that pins none, or (None, why). Byte twins (`$E` thunks, 6-byte
    getters, adjustors) all answer the masked-byte resolver, and a body holding a jump table answers nothing, so
    110 DONE rows had no golden here and the gate never looked at them (22.12.2026). Decide by evidence, first
    rule that leaves exactly one label wins:
      1. the resolver's only hit;  2. the golden's file name, which bless spells from the label;
      3. the definition annotated with this row's address, then the adjustor's method (rematch_rows' rules);
      4. Class::Method of the ledger name.
    Nothing is proven here: the golden is the OG slice and the gate still compares the source against it."""
    import rematch_rows as RR
    import task as T
    import variant_search as VS
    if not src or not os.path.isfile(os.path.join(ROOT, src)):
        return None, "row has no src"
    cands = RR.candidate_labels(src, pc)
    if len(cands) == 1:
        return cands[0], ""
    pool = cands or T.obj_labels(src)
    stem = os.path.basename(golden.replace("\\", "/"))[:-len(".match")]
    hits = [c for c in pool if re.sub(r"[^A-Za-z0-9._-]", "_", c) == stem]
    if len(hits) != 1 and cands:
        try:
            cfg = VS.config_from_db(pc)
            hits = [c for c in cands if VS.label_fits_source(cfg, c)]
        except SystemExit:
            hits = []
        if len(hits) != 1:
            hits = RR.thunk_twin_by_name(pc, hits or cands)
    if len(hits) != 1:
        dtor = re.match(r"(\w+)::~\1\(\)", name or "")
        if dtor and ("scalar deleting" in name or "ScalarDeletingDtor" in stem):
            hits = [c for c in pool if c.startswith(f"??_G{dtor.group(1)}@@")]
        else:
            hits = T.label_candidates(name, pool)
    return (hits[0], "") if len(hits) == 1 else (None, "label ambiguous" if cands else "no label fits")


def regen_goldens(missing):
    """Rebuild goldens of collaborator-DONE rows from THIS machine's exe (a v2 golden is the OG slice)."""
    import sqlite3, json
    out = []
    if not missing:
        return out
    # SLICE DESYNC (fixed 2026-12-09): the bless below slices the OG from the whole-exe LINEAR-SWEEP listing.
    # Where that sweep desynced (a jump table/data decoded as code just before the function) no instruction
    # starts at pc, the slice begins 1-5 bytes in, and the rebuilt golden comes out TARGET-SHORT (14 rows on a
    # collaborator machine: cCarBuilderManager::End 0x468e30, cWeaponIcespikes::Render 0x4864c0, ...). The
    # owner blessed those via og_reslice.py --og-lst (or holds v1 goldens the gate validates desync-tolerantly);
    # do the same here: re-decode such a function from its exact start and bless from that listing.
    import match_function_2 as M
    import og_reslice
    starts = set(M._va_index(M.og_disasm_cached())[4])
    con = sqlite3.connect(os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite"))
    jobs = []                                       # (slot in out, pc, golden, how, match_function_2 args)
    for pc, size, state, src, golden in missing:
        lab = con.execute("SELECT json FROM fn_field WHERE key=(SELECT key FROM fn WHERE pc=?) AND field='obj_label'",
                          (pc,)).fetchone()
        label = json.loads(lab[0]) if lab else None
        why = ""
        if not label:
            name = con.execute("SELECT ps2_name FROM fn WHERE pc=?", (pc,)).fetchone()
            label, why = golden_label(src, pc, size, golden, name and name[0])
        if not label:
            out.append(f"0x{pc:08x} golden NOT rebuilt ({why}) -> {golden}")
            continue
        og_lst, how = [], ""
        if pc not in starts:
            lst = os.path.join(ROOT, "scratch", "og_lst", f"{pc:08x}.lst")
            os.makedirs(os.path.dirname(lst), exist_ok=True)
            try:
                body = og_reslice.reslice(pc, size)
            except SystemExit:
                out.append(f"0x{pc:08x} golden NOT rebuilt (sweep desync, og_reslice failed) -> {golden}")
                continue
            with open(lst, "w", encoding="utf-8") as f:
                f.write("\n".join(body) + "\n")
            og_lst, how = ["--og-lst", lst], " (resliced: sweep desync)"
        jobs.append((len(out), pc, golden, how,
                     [os.path.join(HERE, "match_function_2.py"), "--src", src, "--func", label, "--og-va", f"0x{pc:x}",
                      "--og-size", f"0x{size:x}", *og_lst, "--match-file", golden, "--bless", "--brief"]))
        out.append(None)
    con.close()
    # A bless compiles nothing and writes only its own golden (atomically), so the runs are independent. One at a
    # time took ~1.1 s each: a 1241-golden fetch blocked session start for over 20 minutes (22.12.2026).
    with ThreadPoolExecutor(max_workers=min(6, os.cpu_count() or 1)) as ex:
        for (slot, pc, golden, how, _), (rc, _o) in zip(jobs, ex.map(lambda j: py(*j[4]), jobs)):
            ok = rc == 0 and os.path.exists(os.path.join(ROOT, golden))
            out[slot] = f"0x{pc:08x} golden {'rebuilt' if ok else 'FAILED'}{how} -> {golden}"
    return out


def golden_paths():
    """{pc: golden path} for every ledger row that names a golden."""
    import sqlite3
    con = sqlite3.connect(os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite"))
    try:
        return {pc: g for pc, g in con.execute("SELECT pc, golden FROM fn WHERE golden IS NOT NULL AND golden!=''")}
    finally:
        con.close()


def retire_replaced_goldens(before, after):
    """Goldens are not shared: each machine rebuilds them from the ledger (regen_goldens). When upstream re-points a
    row's golden (a rename, e.g. 0x4c1680 cTimerText.SetColour -> SetBlankTime), the old local file is left behind
    owned by no row, and the gate fails it (NOINFO). Delete it ONLY on evidence: the row's golden path changed
    upstream, no row references the old path any more, the replacement exists locally and is byte-identical to
    the old file (same OG slice). Anything short of that is reported for review, never deleted."""
    out, owned = [], set(after.values())
    for pc, old in sorted(before.items()):
        new = after.get(pc)
        if not new or new == old or old in owned:
            continue
        op, np_ = os.path.join(ROOT, old), os.path.join(ROOT, new)
        if not os.path.exists(op):
            continue
        if os.path.exists(np_) and norm(open(op, "rb").read()) == norm(open(np_, "rb").read()):
            os.remove(op)
            out.append(f"0x{pc:08x} retired stale golden {old} (identical to its replacement {new})")
        else:
            out.append(f"0x{pc:08x} stale golden NOT retired (replacement missing or differs, review): {old} -> {new}")
    return out


def missing_goldens():
    """DONE rows whose named golden does not exist on this machine."""
    import sqlite3
    con = sqlite3.connect(os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite"))
    try:
        return [r for r in con.execute("SELECT pc,size,state,src,golden FROM fn WHERE state='DONE' AND golden!=''")
                if r[4] and not os.path.exists(os.path.join(ROOT, r[4]))]
    finally:
        con.close()


def golden_code_bytes(path):
    """The retail code bytes a golden pins, as hex: the first field of every v2 line, or the .bytes sidecar of a v1
    golden. None if it stores none (a plain v1 skeleton) or a line is not a byte line (jump-table rows)."""
    lines = open(path, encoding="utf-8", errors="replace").read().split("\n")
    if lines[0].strip() == "#match-v2":
        toks = [ln.split()[0].lower() for ln in lines[1:] if ln.strip()]
        ok = toks and all(len(x) % 2 == 0 and not set(x) - set("0123456789abcdef") for x in toks)
        return "".join(toks) if ok else None
    if os.path.exists(path + ".bytes"):
        return open(path + ".bytes", encoding="utf-8").read().strip().lower() or None
    return None


def golden_v2_insns(path):
    """[(stored hex, full length in hex digits)] of a v2 golden, or None. The listing keeps at most the first six bytes
    of an instruction, so a longer one stores a prefix and its real length is the |N column."""
    lines = open(path, encoding="utf-8", errors="replace").read().split("\n")
    if lines[0].strip() != "#match-v2":
        return None
    out = []
    for ln in lines[1:]:
        if ln.strip():
            m = re.match(r"([0-9a-fA-F]+)\s.*\|(\d+)\s*$", ln)
            if not m:
                return None
            out.append((m.group(1).lower(), int(m.group(2)) * 2))
    return out or None


def v2_pins_code(insns, code):
    """True if `code` (the whole function as hex) has exactly these instructions: every stored prefix, every length."""
    pos = 0
    for stored, n in insns:
        if len(stored) > n or code[pos:pos + len(stored)] != stored:
            return False
        pos += n
    return pos == len(code)


def retire_orphan_goldens():
    """Every-fetch sweep (05.12.2026): retire_replaced_goldens only sees rows re-pointed in THIS fetch, so an orphan
    whose replacement did not exist yet, or that was re-pointed in an earlier fetch, stayed (gate NOINFO:
    _IsSphereInside_cCullingPlanes, _Helper43ff70_sBrickIdFlagsView). Delete a golden ONLY if no row owns its path
    AND it is identical to a golden some row does own AND it is not a registered exemption: intentional ICF
    fold-ALIAS goldens are unowned and identical to their fold target BY DESIGN (strict_exempt.json; deleting them
    was caught on first run and reverted). What remains is exactly what the gate fails as NOINFO."""
    import glob
    import json
    owned = {g.replace("\\", "/") for g in golden_paths().values()}
    ex = os.path.join(ROOT, "docs", "evidence", "_audit", "strict_exempt.json")
    exempt = {k.lower() for k in json.load(open(ex, encoding="utf-8"))} if os.path.exists(ex) else set()
    by_content, by_code = {}, {}   # by_code: a v1 orphan and its v2 replacement differ as text, not in the bytes they pin
    for g in owned:
        p = os.path.join(ROOT, g)
        if os.path.exists(p):
            by_content.setdefault(norm(open(p, "rb").read()), g)
            code = golden_code_bytes(p)
            if code:
                by_code.setdefault(code, g)
    out = []
    for p in sorted(glob.glob(os.path.join(ROOT, "src", "**", "goldens", "*.match"), recursive=True)):
        rel = os.path.relpath(p, ROOT).replace("\\", "/")
        if rel in owned or rel.lower() in exempt:
            continue
        twin = by_content.get(norm(open(p, "rb").read())) or by_code.get(golden_code_bytes(p))
        if not twin and os.path.exists(p + ".bytes"):
            code = golden_code_bytes(p)
            for g in sorted(owned):
                if os.path.dirname(g) == os.path.dirname(rel) and os.path.exists(os.path.join(ROOT, g)):
                    insns = golden_v2_insns(os.path.join(ROOT, g))
                    if code and insns and v2_pins_code(insns, code):
                        twin = g
                        break
        if twin:
            os.remove(p)
            if os.path.exists(p + ".bytes"):
                os.remove(p + ".bytes")
            out.append(f"retired orphan golden {rel} (no row owns it; identical to {twin})")
    return out


RAW_BASELINE = "docs/evidence/_audit/no_asm_raw_baseline.json"


def adopt_upstream_raw_baseline(repo, dry):
    """The raw ratchet baseline is GENERATED locally and never synced (GENERATED above), so a collaborator's raise
    that came WITH their code (vzVertexPack::Build stride walk, Waterfalls.cpp: CHARARITH 1->2 / 0->2, 17.12.2026)
    never arrived and every local submit failed the ratchet on code nobody here wrote. Every fetch: for each file
    whose local copy is byte-identical to the mirror's HEAD, RAISE a local count to the mirror baseline's value.
    Raise only: the mirror baseline omits counts this tree legitimately has (VisualizationObjects.cpp ASM 21), and
    lowering is the local ratchet's own job (--write-baseline). A file changed here keeps the strict local count."""
    import json
    if not os.path.isdir(os.path.join(repo, ".git")):
        return []
    upb = blob(repo, "HEAD", RAW_BASELINE)
    path = os.path.join(ROOT, RAW_BASELINE)
    if upb is None or not os.path.exists(path):
        return []
    up = json.loads(upb.decode("utf-8")).get("counts", {})
    doc = json.load(open(path, encoding="utf-8"))
    local = doc.setdefault("counts", {})
    out = []
    for rel, kinds in sorted(up.items()):
        if not rel.startswith(("src/", "include/")):
            continue
        dst = os.path.join(ROOT, rel)
        if not os.path.exists(dst) or norm(open(dst, "rb").read()) != norm(blob(repo, "HEAD", rel)):
            continue
        have = local.setdefault(rel, {})
        for k, v in sorted(kinds.items()):
            if v > have.get(k, 0):
                out.append(f"{rel} {k} {have.get(k, 0)}->{v}")
                have[k] = v
        if not have:
            del local[rel]
    if out and not dry:
        json.dump(doc, open(path, "w", encoding="utf-8"), indent=1, sort_keys=True)
    return out


PENDING = os.path.join(CONFLICTS, "pending.json")


def file_id(path):
    import hashlib
    return hashlib.sha256(norm(open(path, "rb").read())).hexdigest() if os.path.exists(path) else "absent"


def pending_conflicts(new, resolved=(), dry=False, root=None, store=None):
    """Conflicts that nobody has resolved yet: {"tag/path": id of the local file when the conflict was found}.
    A conflict used to be reported by ONE fetch only; the next publish then overwrote the upstream version
    (include/Fonts.h, 22.12.2026). It now blocks every fetch until the local file is edited (the merge) or named with
    --resolved (the local version is already right)."""
    import json
    root, store = root or ROOT, store or PENDING
    old = json.load(open(store, encoding="utf-8")) if os.path.exists(store) else {}
    keep = {k: v for k, v in old.items() if k not in resolved and file_id(os.path.join(root, k.split("/", 1)[1])) == v}
    for k in new:
        keep[k] = file_id(os.path.join(root, k.split("/", 1)[1]))
    if keep != old and not dry:
        os.makedirs(os.path.dirname(store), exist_ok=True)
        json.dump(keep, open(store, "w", encoding="utf-8"), indent=1, sort_keys=True)
    return keep


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dry", action="store_true")
    ap.add_argument("--regen-goldens", action="store_true",
                    help="only: rebuild every DONE row's missing golden from this machine's exe (collaborator setup)")
    ap.add_argument("--resolved", action="append", default=[], metavar="TAG/PATH",
                    help="the local file already holds both sides of this pending conflict")
    a = ap.parse_args()
    if a.regen_goldens:
        import sqlite3
        con = sqlite3.connect(os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite"))
        miss = [r for r in con.execute("SELECT pc,size,state,src,golden FROM fn WHERE state='DONE' AND golden!=''")
                if r[4] and not os.path.exists(os.path.join(ROOT, r[4]))]
        con.close()
        print(f"{len(miss)} DONE row(s) without a local golden")
        res = regen_goldens(miss)
        for r in res:
            print(r)
        return 1 if any("FAILED" in r or "NOT rebuilt" in r for r in res) else 0
    import coord
    worst, applied, notes, need_sync = 0, [], [], False
    conflicts = []
    for tag, repo, prefixes in REPOS:
        try:
            if tag == "ai":
                with coord.clone_lock():
                    rep, rc = sync_repo(tag, repo, prefixes, a.dry)
            else:
                rep, rc = sync_repo(tag, repo, prefixes, a.dry)
        except (RuntimeError, OSError) as e:
            print(f"[{tag}] ERROR {e}")
            worst = max(worst, 2)
            continue
        worst = max(worst, rc)
        try:
            rep["applied"] += bootstrap(tag, repo, a.dry)
        except (RuntimeError, OSError) as e:
            print(f"[{tag}] bootstrap ERROR {e}")
        print(f"[{tag}] {rep['note']} | applied {len(rep['applied'])} | merged {len(rep['merged'])} | "
              f"unchanged {rep['same']} | conflicts {len(rep['conflict'])} | deleted {len(rep['removed'])} | "
              f"deletions kept (changed here) {len(rep['deleted'])}")
        for p in rep["applied"]:
            print(f"    applied   {p}")
        for p in rep["merged"]:
            print(f"    merged    {p}  (union of both sides' lines)")
        for p in rep["regen"]:
            print(f"    regen     {p}  (generated locally, upstream copy ignored)")
        conflicts += [f"{tag}/{p}" for p in rep["conflict"]]
        for p in rep["conflict"]:
            print(f"    CONFLICT  {p}  (upstream copy: scratch/fetch_conflicts/{tag}/{p})")
        for p in rep.get("ruling", []):
            print(f"    RULING-KEPT {p}  (incoming version violates a user ruling - local kept; tools/user_rulings.py)")
        for p in rep["removed"]:
            print(f"    deleted   {p}  (deleted upstream, unchanged here)")
        for p in rep["deleted"]:
            print(f"    deleted upstream but CHANGED here (kept, review): {p}")
        applied += [f"{tag}:{p}" for p in rep["applied"] + rep["merged"]] + [f"{tag}:-{p}" for p in rep["removed"]]
        need_sync |= bool(rep["applied"] or rep["merged"] or rep["regen"] or rep["removed"])
        if rep["dump"] and not a.dry:
            import ledger_merge
            py(os.path.join(HERE, "lr2db.py"), "sync")            # flush status.json edits into the DB first
            before = golden_paths()
            res, missing = ledger_merge.merge(rep["dump"])
            for t, r in res.items():
                line = f"    ledger    {t}: applied {r['applied']} row(s), conflicts {len(r['conflicts'])}"
                print(line + (f" {r['conflicts'][:5]}" if r["conflicts"] else ""))
                if r["conflicts"]:
                    worst = max(worst, 2)
                applied += [f"ledger:{t}+{r['applied']}"] if r["applied"] else []
            if missing:                                                # the bless guard reads status.json: export the merged
                py(os.path.join(HERE, "lr2db.py"), "sync")            # owners first, or a row moved to a new file is refused
            for m in regen_goldens(missing):
                print("    " + m)
                notes.append(m)
            for m in retire_replaced_goldens(before, golden_paths()):
                print("    " + m)
                notes.append(m)
            need_sync = True
        if not a.dry and rc != 2 or (not a.dry and rep["conflict"]):
            clear_pending(tag)
    if not a.dry:                                                  # every fetch: heal local goldens on evidence
        for m in regen_goldens(missing_goldens()) + retire_orphan_goldens():
            print("    " + m)
            notes.append(m)
    mirror = next(r for t, r, _ in REPOS if t == "mirror")         # every fetch: upstream ratchet raises
    try:
        raised = adopt_upstream_raw_baseline(mirror, a.dry)
    except (RuntimeError, OSError, ValueError) as e:
        print(f"[mirror] raw-baseline adopt ERROR {e}")
        raised = []
    for m in raised:
        print(f"    raw-baseline {m}  (upstream raise, file identical to mirror)")
    if raised and not a.dry:
        import journal
        journal.add("ratchet", "raw baseline: adopted upstream raise(s): " + ", ".join(raised), by="fetch_repos")
    if need_sync and not a.dry:
        py(os.path.join(HERE, "lr2db.py"), "sync")                # export status.json + re-render STATE.md
    if applied and not a.dry:
        import journal
        journal.add("log", f"fetch_repos: applied {len(applied)} upstream change(s): " + ", ".join(applied[:12])
                    + (" ..." if len(applied) > 12 else ""), by="fetch_repos")
    for k in sorted(set(pending_conflicts(conflicts, a.resolved, a.dry)) - set(conflicts)):
        print(f"    CONFLICT  {k} still unresolved: merge scratch/fetch_conflicts/{k} into the local file, "
              f"or run fetch_repos.py --resolved {k} if it already holds both sides")
        worst = max(worst, 2)
    print("FETCH: " + ("CONFLICT/BLOCKED - resolve before working" if worst else "OK"))
    return worst


if __name__ == "__main__":
    sys.exit(main())
