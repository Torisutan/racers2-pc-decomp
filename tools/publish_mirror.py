"""publish_mirror.py -- export the public subset of this working tree into the git mirror and push it.

The working tree (a Ghidra .rep folder full of retail binaries, toolchains and scratch) is NEVER a git repo.
Instead an ALLOW-LIST of paths is copied into a separate folder that is the repo
(default C:\\Games\\racers2-pc-decomp -> github.com/<owner>/racers2-pc-decomp, public, all rights reserved).
Anything not on the allow-list stays out; a deny scan then aborts on anything that must never be public.

User decisions (03.12.2026): public repo; NO goldens (they carry disassembly/bytes of the retail code);
push automatically after each successful run; commits authored by Claude; all rights reserved.

Usage:
  python tools/publish_mirror.py              # gate check, sync, scan, commit, push
  python tools/publish_mirror.py --dry-run    # list what would change, touch nothing
  python tools/publish_mirror.py --no-push    # commit locally only
  python tools/publish_mirror.py --force      # publish even if the last local gate does not cover this tree
"""
import argparse
import datetime
import fnmatch
import hashlib
import json
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MIRROR = os.environ.get("LR2_MIRROR", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "racers2-pc-decomp"))
STATE = os.path.join(ROOT, "scratch", "publish_mirror_state.json")   # local only (scratch is never exported)
JOURNAL = os.path.join(ROOT, "docs", "ai", "journal.jsonl")
TEMPLATES = os.path.join(ROOT, "tools", "mirror_templates")          # README / .gitignore / LICENSE for the repo
AUTHOR = ("Claude", "noreply@anthropic.com")
TRAILER = ("Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\n"
           "Claude-Session: https://claude.ai/code/session_013JvGwhwpixX9SvNjdbW1H8")

# ---- what goes public: (source path, recursive) ------------------------------------------------------
ALLOW = [
    "src", "include", "tools",
    "docs/evidence/_db/dump",
    "docs/evidence/_audit/strict_exempt.json",
    "docs/evidence/_audit/no_asm_raw_baseline.json",
]

# ---- excluded even inside the allow-list (glob on the forward-slash relative path) -------------------
EXCLUDE = [
    # goldens: disassembly / raw bytes of the retail code (user rule 03.12.2026)
    "src/*/goldens/*", "src/*/*/goldens/*", "*.match", "*.og.lst", "*.bytes",
    # tooling that is third-party, generated or local
    "tools/reccmp-master/*", "tools/mirror_templates/*", "tools/.venv/*", "*/__pycache__/*", ".claude/*", "*.pyc", "*.tmp*", "*.bak",
    # wholesale copies of retail-derived data (LR2.MAP symbol table, game strings)
    "tools/ps2_symbols.json", "tools/ps2_fingerprints.json",
    "docs/evidence/_db/dump/ps2_symbol.jsonl", "docs/evidence/_db/dump/ps2_ref.jsonl",
    "docs/evidence/_db/dump/xref_str.jsonl",
    # docs routed "never load" (multi-100 KB coordinator logs) + historical archive
    "docs/ai/phaseb-class-recon-loop.md", "docs/ai/coordinator-handoff.md", "docs/ai/autonomous-ops.md",
    "docs/ai/ops-rules-now.md", "docs/ai/dispatch-card.md", "docs/ai/archive/*",
]

MAX_BYTES = 5 * 1024 * 1024
DENY_NAMES = ["*.exe", "*.dll", "*.elf", "SLES_*", "*.MAP", "*.map", "*.sqlite*", "*.iso", "*.lib", "*.obj"]


def rel(p):
    return os.path.relpath(p, ROOT).replace("\\", "/")


def excluded(r):
    return any(fnmatch.fnmatch(r, g) for g in EXCLUDE)


def collect():
    out = {}
    for a in ALLOW:
        src = os.path.join(ROOT, a)
        if os.path.isfile(src):
            if not excluded(a):
                out[a] = src
            continue
        for d, dirs, files in os.walk(src):
            dirs[:] = [x for x in dirs if not excluded(rel(os.path.join(d, x)) + "/x")]
            for f in files:
                p = os.path.join(d, f)
                r = rel(p)
                if not excluded(r):
                    out[r] = p
    return out


def scan(files):
    """Abort-level problems: retail binaries, oversized files, personal paths."""
    bad = []
    user = os.environ.get("USERNAME", "")
    needles = [s.lower() for s in (os.environ.get("USERPROFILE", ""), "\\users\\" + user, "/users/" + user) if user]
    for r, p in files.items():
        name = os.path.basename(r)
        if any(fnmatch.fnmatch(name, g) for g in DENY_NAMES):
            bad.append(f"{r}: denied file type")
            continue
        size = os.path.getsize(p)
        cap = 25 * 1024 * 1024 if r.startswith("docs/evidence/_db/dump/") else MAX_BYTES   # ledger notes table
        if size > cap:
            bad.append(f"{r}: {size} bytes > {cap}")
            continue
        with open(p, "rb") as fh:
            data = fh.read()
        if data[:2] == b"MZ" or data[:4] == b"\x7fELF":
            bad.append(f"{r}: executable header")
            continue
        low = data.lower()
        for n in needles:
            if n and n.encode("utf-8", "ignore") in low:
                bad.append(f"{r}: contains a local user path")
                break
    return bad


def digest(p):
    h = hashlib.sha1()
    with open(p, "rb") as fh:
        h.update(fh.read())
    return h.hexdigest()


def git(*args, check=True):
    return subprocess.run(["git", "-C", MIRROR, *args], check=check, capture_output=True, text=True,
                          encoding="utf-8", errors="replace")


def last_gate():
    gate = None
    with open(JOURNAL, encoding="utf-8") as fh:
        for line in fh:
            try:
                e = json.loads(line)
            except ValueError:
                continue
            if e.get("kind") == "gate":
                gate = e
    return gate


def journal_since(ts):
    out = []
    with open(JOURNAL, encoding="utf-8") as fh:
        for line in fh:
            try:
                e = json.loads(line)
            except ValueError:
                continue
            if ts and e.get("ts", "") <= ts:
                continue
            # Only tool-generated lines: journal prose (log/open/close) is internal, like docs/ai (user 03.12.2026).
            if e.get("kind") in ("promote", "gate", "ratchet"):
                out.append(e)
    return out


def publication_entries(last_ts):
    entries = journal_since(last_ts)
    checkpoint = entries[-1]["ts"] if entries else last_ts
    if not last_ts:
        # A fresh clone's journal includes promotions that other people already published.
        entries = [e for e in entries if e["kind"] == "gate"][-1:]
    return entries, checkpoint


def message(entries):
    n = sum(int(e["text"].split()[1]) for e in entries
            if e["kind"] == "promote" and e["text"].split()[1:2] and e["text"].split()[1].isdigit())
    head = (f"Sync: {n} more function(s) byte-identical" if n else "Sync: refresh sources, ledger and README progress")
    if len(head) > 72:
        head = head[:69].rsplit(" ", 1)[0] + "..."
    body = "\n".join(f"- [{e['kind']}] {e['text']}" for e in entries[-40:])
    return f"{head}\n\n{body}\n\n{TRAILER}\n"


DB = os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite")
BUILD = os.path.join(ROOT, "scratch", "mirror_build")
FACTS_REL = "docs/evidence/_audit/readme_facts.json"


def readme_facts():
    """What the mirror cannot derive from its own files (tools/render_readme.py reads it there too)."""
    import sqlite3
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    ps2_tot = con.execute("select count(*) from ps2_symbol where kind='func'").fetchone()[0]
    con.close()
    gate = last_gate()
    gate_txt = (("PASS" if "PASS" in gate["text"] else "FAIL") + f" ({gate['ts'][:10]})") if gate else "n/a"
    return {"ps2_funcs": ps2_tot, "gate": gate_txt, "generated": datetime.date.today().isoformat()}


def build_readme(facts):
    """README = template + progress section, rendered by the SAME code the mirror's GitHub Action runs
    (tools/render_readme.py, from the published dumps), so CI only commits when a push skipped this."""
    import render_readme
    if not os.path.isfile(os.path.join(TEMPLATES, "README.md")):
        sys.exit("publish_mirror: tools/mirror_templates/README.md missing - it arrives via the private AI repo: "
                 "run `python tools/fetch_repos.py`")
    tpl = open(os.path.join(TEMPLATES, "README.md"), encoding="utf-8").read()
    out = os.path.join(BUILD, "README.md")
    os.makedirs(BUILD, exist_ok=True)
    with open(out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(render_readme.render(ROOT, tpl, facts))
    return out


def write_facts(facts):
    out = os.path.join(BUILD, "readme_facts.json")
    os.makedirs(BUILD, exist_ok=True)
    with open(out, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(facts, fh, indent=1, sort_keys=True)
        fh.write("\n")
    return out


def has_workflow_scope():
    """GitHub refuses a push that adds/changes .github/workflows/* unless the token has the `workflow` scope
    (git here authenticates through `gh auth git-credential`, so gh's token is the one that counts). If a
    workflow file is already PUSHED it stays: only adding or changing one needs the scope (a changed template
    then fails the push loudly, which is the right signal)."""
    if git("cat-file", "-e", "origin/main:.github/workflows/readme.yml", check=False).returncode == 0:
        return True
    try:
        r = subprocess.run(["gh", "auth", "status", "-h", "github.com"], capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return "'workflow'" in (r.stdout + r.stderr)


def bot_readme_only(ahead):
    """True when every upstream commit we lack is the README Action's: author github-actions[bot], README.md only."""
    for h in ahead:
        who = git("log", "-1", "--format=%an", h).stdout.strip()
        changed = [x for x in git("show", "--name-only", "--format=", h).stdout.split() if x]
        if who != "github-actions[bot]" or changed != ["README.md"]:
            return False
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--no-push", action="store_true")
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()

    import gate_state
    ok, why = gate_state.check(MIRROR)
    if not a.force and not a.dry_run and not ok:
        sys.exit(f"publish_mirror: {why}; --force to override")
    pend = os.path.join(ROOT, "scratch", "fetch_pending_mirror.txt")
    if not a.dry_run and os.path.exists(pend):                # no --force: our ledger still lacks upstream's rows
        sys.exit("publish_mirror: an earlier fetch was stopped before its ledger rows were merged; publishing now would write "
                 "older rows over a collaborator's. fix: python tools/fetch_repos.py")

    # The README is rendered from the dumps, so they must be the ledger as it is NOW (the Stop-hook path does
    # not run session end's dump). <1 s.
    subprocess.run([sys.executable, os.path.join(ROOT, "tools", "lr2db.py"), "dump"], check=True,
                   capture_output=True)
    files = collect()
    can_workflow = has_workflow_scope()
    if os.path.isdir(TEMPLATES):                              # mirror-only README / .gitignore / LICENSE /
        for d, _dirs, fs in os.walk(TEMPLATES):               # .github/workflows/readme.yml
            for f in fs:
                p = os.path.join(d, f)
                r = os.path.relpath(p, TEMPLATES).replace("\\", "/")
                if r.startswith(".github/workflows/") and not can_workflow:
                    continue
                files[r] = p
    if not can_workflow:
        print("publish_mirror: NOTE .github/workflows/ held back -- the GitHub token lacks the `workflow` scope "
              "(GitHub rejects the whole push otherwise). Grant it once: gh auth refresh -h github.com -s workflow")
    facts = readme_facts()
    files[FACTS_REL] = write_facts(facts)                     # what CI cannot derive (PS2 total, gate, date)
    files["README.md"] = build_readme(facts)                  # generated: template + live progress section
    bad = scan(files)
    if bad:
        print("publish_mirror: ABORT, deny scan hit:")
        for b in bad[:50]:
            print("  " + b)
        sys.exit(1)

    os.makedirs(MIRROR, exist_ok=True)
    present = set()
    for d, dirs, fs in os.walk(MIRROR):
        dirs[:] = [x for x in dirs if x != ".git"]
        for f in fs:
            present.add(os.path.relpath(os.path.join(d, f), MIRROR).replace("\\", "/"))
    add = [r for r in files if r not in present]
    upd = [r for r in files if r in present and digest(files[r]) != digest(os.path.join(MIRROR, r))]
    rem = sorted(present - set(files))
    print(f"publish_mirror: {len(files)} files ({sum(os.path.getsize(p) for p in files.values()) / 1048576:.1f} MB);"
          f" +{len(add)} ~{len(upd)} -{len(rem)}")
    if a.dry_run:
        for tag, lst in (("+", add), ("~", upd), ("-", rem)):
            for r in sorted(lst)[:400]:
                print(f"  {tag} {r}")
        return

    for r in add + upd:
        dst = os.path.join(MIRROR, r)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(files[r], dst)
    for r in rem:
        os.remove(os.path.join(MIRROR, r))

    if not os.path.isdir(os.path.join(MIRROR, ".git")):
        git("init", "-b", "main")
    git("config", "user.name", AUTHOR[0])
    git("config", "user.email", AUTHOR[1])
    git("config", "core.autocrlf", "false")
    git("add", "-A")
    if not git("status", "--porcelain").stdout.strip():
        print("publish_mirror: nothing to commit")
    else:
        st = json.load(open(STATE)) if os.path.exists(STATE) else {}
        entries, checkpoint = publication_entries(st.get("last_ts", ""))
        r = subprocess.run(["git", "-C", MIRROR, "commit", "-q", "-F", "-"], input=message(entries),
                           capture_output=True, text=True, encoding="utf-8")
        if r.returncode != 0 and "nothing to commit" not in r.stdout + r.stderr:
            sys.exit("publish_mirror: commit failed: " + r.stderr.strip())
        os.makedirs(os.path.dirname(STATE), exist_ok=True)
        json.dump({"last_ts": checkpoint,
                   "published": datetime.datetime.now().strftime("%Y-%m-%d %H:%M")}, open(STATE, "w"))
        print("publish_mirror: committed " + git("log", "-1", "--format=%h %s").stdout.strip())

    if a.no_push:
        return
    if not git("remote", check=False).stdout.strip():
        print("publish_mirror: no remote configured -- create it once with "
              "`gh repo create racers2-pc-decomp --public --source <mirror> --push`")
        return
    r = git("push", "-u", "origin", "main", check=False)
    if r.returncode != 0:
        # The mirror's README Action may have committed README.md since our last fetch. Replay our commit on
        # top of it ONLY when that is all upstream has (anything else is a collaborator: fetch_repos first).
        git("fetch", "origin", "main", check=False)
        ahead = git("rev-list", "HEAD..origin/main", check=False).stdout.split()
        if ahead and bot_readme_only(ahead):
            rb = git("rebase", "-X", "theirs", "origin/main", check=False)   # theirs = our replayed commit
            if rb.returncode == 0:
                r = git("push", "-u", "origin", "main", check=False)
            else:
                git("rebase", "--abort", check=False)
    print("publish_mirror: push " + ("OK" if r.returncode == 0 else "FAILED: " + r.stderr.strip()[-300:]))


if __name__ == "__main__":
    main()
