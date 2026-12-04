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
  - upstream deletions are REPORTED, never applied; generated files (ledger dump, mirror README/LICENSE) are skipped;
  - a dirty or diverged clone is not touched (reported, exit 2).
Applied changes journal themselves (journal.py) and are followed by `lr2db sync` when ledger-relevant.

  python tools/fetch_repos.py            fetch + apply
  python tools/fetch_repos.py --dry      fetch + show what would be applied (clones not moved)
"""
import argparse, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CONFLICTS = os.path.join(ROOT, "scratch", "fetch_conflicts")
REPOS = [
    ("mirror", os.environ.get("LR2_MIRROR", r"C:\Games\racers2-pc-decomp"), ("src/", "include/", "tools/")),
    ("ai", os.environ.get("LR2_AI_REPO", r"C:\Games\racers2-pc-decomp-ai"), ("docs/ai/", "AGENTS.md", ".claude/agents/")),
]
SKIP = ("tools/mirror_templates/",)   # mirror-only / generated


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


def sync_repo(tag, repo, prefixes, dry):
    rep = {"applied": [], "conflict": [], "deleted": [], "same": 0, "note": ""}
    if not os.path.isdir(os.path.join(repo, ".git")):
        rep["note"] = "no clone (skipped)"
        return rep, 0
    git(repo, "fetch", "--quiet", "origin")
    up = git(repo, "rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{u}", check=False).strip()
    if not up:
        rep["note"] = "branch has no upstream - not pulled (git branch -u origin/<branch>)"
        return rep, 2
    if git(repo, "status", "--porcelain").strip():
        rep["note"] = "clone has uncommitted changes - not pulled (commit/stash them first)"
        return rep, 2
    behind = int(git(repo, "rev-list", "--count", f"HEAD..{up}").strip() or 0)
    ahead = int(git(repo, "rev-list", "--count", f"{up}..HEAD").strip() or 0)
    if behind == 0:
        rep["note"] = "up to date" + (f" ({ahead} local commit(s) not pushed)" if ahead else "")
        return rep, 0
    if ahead:
        rep["note"] = f"DIVERGED ({ahead} ahead, {behind} behind) - not touched"
        return rep, 2
    old = git(repo, "rev-parse", "HEAD").strip()
    new = git(repo, "rev-parse", up).strip()
    rc = 0
    for line in git(repo, "diff", "--name-status", "--no-renames", old, new).splitlines():
        st, path = line.split("\t", 1)
        if not path.startswith(prefixes) or path.startswith(SKIP):
            continue
        dst = os.path.join(ROOT, path)
        cur = open(dst, "rb").read() if os.path.exists(dst) else None
        if st == "D":
            rep["deleted"].append(path)
            continue
        base, newb = blob(repo, old, path), blob(repo, new, path)
        if norm(cur) == norm(newb):
            rep["same"] += 1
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
        git(repo, "merge", "--ff-only", "--quiet", up)
    rep["note"] = f"{behind} new commit(s) {old[:7]}..{new[:7]}" + (" [dry: clone not moved]" if dry else "")
    return rep, rc


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dry", action="store_true")
    a = ap.parse_args()
    worst, applied = 0, []
    for tag, repo, prefixes in REPOS:
        try:
            rep, rc = sync_repo(tag, repo, prefixes, a.dry)
        except (RuntimeError, OSError) as e:
            print(f"[{tag}] ERROR {e}")
            worst = max(worst, 2)
            continue
        worst = max(worst, rc)
        print(f"[{tag}] {rep['note']} | applied {len(rep['applied'])} | unchanged {rep['same']} | "
              f"conflicts {len(rep['conflict'])} | upstream deletions {len(rep['deleted'])}")
        for p in rep["applied"]:
            print(f"    applied   {p}")
        for p in rep["conflict"]:
            print(f"    CONFLICT  {p}  (upstream copy: scratch/fetch_conflicts/{tag}/{p})")
        for p in rep["deleted"]:
            print(f"    deleted upstream (NOT applied, review): {p}")
        applied += [f"{tag}:{p}" for p in rep["applied"]]
    if applied and not a.dry:
        sys.path.insert(0, HERE)
        import journal
        journal.add("log", f"fetch_repos: applied {len(applied)} upstream file(s): " + ", ".join(applied[:12])
                    + (" ..." if len(applied) > 12 else ""), by="fetch_repos")
    print("FETCH: " + ("CONFLICT/BLOCKED - resolve before working" if worst else "OK"))
    return worst


if __name__ == "__main__":
    sys.exit(main())
