"""push_ai_repo.py - publish the AI-workflow files to the PRIVATE repo racers2-pc-decomp-ai (user request 04.12.2026).

Copies docs/ai/**, AGENTS.md and .claude/agents/** from this working tree into the clone (LR2_AI_REPO, default
C:\\Games\\racers2-pc-decomp-ai), removes clone files under those paths that no longer exist here, commits and pushes.
Counterpart of fetch_repos.py: it REFUSES when the clone is behind its upstream or dirty - run fetch_repos.py first,
so an upstream edit is never overwritten. A secret scan (tokens, keys, private keys) aborts the push.

  python tools/push_ai_repo.py            copy + commit + push
  python tools/push_ai_repo.py --dry      show what would change
"""
import argparse, os, re, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
REPO = os.environ.get("LR2_AI_REPO", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "racers2-pc-decomp-ai"))
PATHS = ["docs/ai", "AGENTS.md", ".claude/agents", "tools/mirror_templates",  # templates: mirror-only, shared here
         "docs/reference/psdk-feb2003"]  # Microsoft PSDK header(s) match_function_2 needs: private only, never mirror
SECRET = re.compile(rb"gh[opsu]_[A-Za-z0-9]{20,}|sk-[A-Za-z0-9]{20,}|AKIA[0-9A-Z]{16}|BEGIN [A-Z ]*PRIVATE KEY")
TRAILER = ("Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\n"
           "Claude-Session: https://claude.ai/code/session_01TVq15jEzbfYMDm7ntxsssD")


def git(*args, check=True):
    r = subprocess.run(["git", "-C", REPO, *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if check and r.returncode:
        sys.exit(f"git {' '.join(args)}: {r.stderr.strip()}")
    return r.stdout


def files_under(base, rel):
    p = os.path.join(base, rel)
    if os.path.isfile(p):
        return {rel}
    out = set()
    for d, dn, fs in os.walk(p):
        dn[:] = [x for x in dn if x != "__pycache__"]
        out |= {os.path.relpath(os.path.join(d, f), base).replace("\\", "/") for f in fs}
    return out


def main():
    sys.path.insert(0, HERE)
    import coord
    with coord.clone_lock():          # claims (coord.py) commit to the same clone
        return _main()


def _main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dry", action="store_true")
    a = ap.parse_args()
    if not os.path.isdir(os.path.join(REPO, ".git")):
        sys.exit(f"no clone at {REPO}")
    git("fetch", "--quiet", "origin")
    if git("status", "--porcelain").strip():
        sys.exit("clone is dirty - resolve first")
    if int(git("rev-list", "--count", "HEAD..@{u}").strip() or 0):
        sys.exit("clone is BEHIND upstream - run `python tools/fetch_repos.py` first (never overwrite upstream edits)")
    src = set().union(*(files_under(ROOT, p) for p in PATHS))
    dst = set().union(*(files_under(REPO, p) for p in PATHS))
    hits = [f for f in src if SECRET.search(open(os.path.join(ROOT, f), "rb").read())]
    if hits:
        sys.exit(f"SECRET SCAN hit in {hits[:5]} - not pushed")
    changed = [f for f in sorted(src) if f not in dst or
               open(os.path.join(ROOT, f), "rb").read().replace(b"\r\n", b"\n")
               != open(os.path.join(REPO, f), "rb").read().replace(b"\r\n", b"\n")]
    gone = sorted(dst - src)
    print(f"changed/new {len(changed)}, removed {len(gone)}")
    for f in changed[:30]:
        print("  M", f)
    for f in gone[:30]:
        print("  D", f)
    if a.dry or not (changed or gone):
        return 0
    for f in changed:
        os.makedirs(os.path.dirname(os.path.join(REPO, f)) or REPO, exist_ok=True)
        shutil.copyfile(os.path.join(ROOT, f), os.path.join(REPO, f))
    for f in gone:
        os.remove(os.path.join(REPO, f))
    git("add", "-A")
    msg = f"Sync AI workflow files ({len(changed)} changed, {len(gone)} removed)\n\n{TRAILER}"
    subprocess.run(["git", "-C", REPO, "-c", "user.name=Claude", "-c", "user.email=noreply@anthropic.com",
                    "commit", "-q", "-m", msg], check=True)
    git("push", "-q", "origin", "HEAD")
    print("pushed", git("rev-parse", "--short", "HEAD").strip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
