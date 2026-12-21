#!/usr/bin/env python3
"""session.py - the ONE entry/exit command for every session and agent, whatever model or harness runs it
(user 04.12.2026: collaborators' non-Claude agents never get the Claude Code hooks in .claude/settings.json, so the
start/end rituals now live in a plain tool any agent can run).

  python tools/session.py start --agent ID      FIRST command of a session
      1. fetch_repos.py        newest public + private repo (CONFLICT/BLOCKED -> exit 2, stop and resolve)
      2. lr2db.py sync         DB + docs/ai/STATE.md regenerated
      3. prints: who you are, the hard rules, STATE.md "Next action", every active claim, the raw-cleanup queue head
      4. records the session start (scratch/sessions/<person>__<agent>.json)

  python tools/session.py end --agent ID --log "one line: what + why"      LAST command of a session
      1. src/ or include/ changed since the last PASS gate -> runs the gate (audit_parallel -j N); RED -> exit 1,
         nothing is published, claims are kept (fix first)
      2. raw ratchet (audit_no_asm_raw): any count ABOVE the baseline -> exit 1; below -> baseline lowered
         boundary ratchet (audit_boundaries): any NEW split/merge/overlap finding -> exit 1; fixed -> baseline lowered
      3. journal.py log "<--log>"  (REQUIRED when src/ include/ tools/ changed this session)
      4. lr2db sync + dump, then publish_all.py (private AI repo; public mirror only when the gate allows)
      5. releases each claim whose files reached the mirror; a claim whose file is still unpublished is KEPT and
         reported (exit 1) -- a blocked publish must never strand edits behind a released claim

  python tools/session.py status [--agent ID]   read-only: person, claims, gate freshness, pending publish

Claude Code still runs publish_all.py from its Stop hook; running `end` as well is harmless (publish is idempotent).
Exit codes: 0 ok · 1 gate/ratchet red or missing --log · 2 fetch conflict · 3 bad usage / no person id.
"""
import argparse, datetime, json, os, re, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SESS_DIR = os.path.join(ROOT, "scratch", "sessions")
sys.path.insert(0, HERE)

HARD_RULES = """\
HARD RULES (full text: AGENTS.md, routed docs under docs/ai/):
  0. GOAL: write the source the 2001 devs wrote, 1:1 -- bytes are the proof, not the target. Real classes,
     virtuals, header inlines; compiler-generated output (vtables, ??_G, thunks) is fine, hand-written
     stand-ins for it are not. Statement shape from the PS2 twin; PS2-decompile before calling anything a
     floor; every lever needs dev-source evidence (docs/ai/claude-core.md "Dev-source fidelity").
  1. Bare "continue" = STATE.md "Next action" ladder: P1 raw-cleanup queue -> P2 spine class models (open
     items in order) -> P3 byte-match IDENTIFIED rows with a PS2 twin (smallest TUs first); plus the
     background floor re-check when due. P4 (stricter raw audit) approved 17.12.2026: its rows are in P1.
  2. NO asm, NO raw: no __asm/_emit/naked, no hard-coded addresses, no (char*)this+N, no hand vptr stores,
     no padNN blobs for members you touch. Model real classes/members in include/. Asm/raw-only = FLOOR, not DONE.
  3. Byte-identical is the proof of done; NEAR-OK only via tools/accept_near.py. Compiler: VC6 SP5 (`--backend sp5`)
     is the OG's dominant back-end; `base` = SP6 is NOT an OG compiler (docs/ai/collaboration.md).
  4. CLAIM before work: `python tools/lr2.py claim --agent ID <src/x.cpp | 0xADDR | hdr:Header.h>`.
     BUSY = someone else has it: pick other work, never work around it. Shared headers need an hdr: claim.
  5. One OG .obj = one src/ file; audit BY ADDRESS (tools/check_dup_addr.py) before adding a function.
  6. Never guess names: PS2 symbols (LR2.MAP) or [inferred]; every lever needs dev-source evidence.
  7. Never Read status.json; query with tools/lr2.py. Never hand-write handoffs: tools/journal.py.
  8. Finish with `python tools/session.py end --agent ID --log "..."` (gate, ratchet, journal, release, publish).
  9. A global is DECLARED ONCE, in its compiland's header, with `// 0xADDR` -- never `extern` in a .cpp. No such header:
     create it, compiland-named (`scDebug Output.cpp` -> include/scDebugOutput.h). `task.py owner 0xADDR` spells it.
  SUB-AGENTS / SWARMS: give them ONLY docs/ai/agent-api.md + `python tools/task.py next --role match|raw|discover|sibling|verify --agent ID`
     (one card in, one validated result out; submit proves and records). Caps: 4 agents/person, 12 claims/agent."""


def run(tool, *args, timeout=1800, show=True):
    r = subprocess.run([sys.executable, os.path.join(HERE, tool), *args], cwd=ROOT, capture_output=True,
                       text=True, encoding="utf-8", errors="replace", timeout=timeout)
    out = (r.stdout + r.stderr).strip()
    if show and out:
        print(out)
    return r.returncode, out


def person():
    import coord
    try:
        return coord.whoami()
    except Exception:
        rc, out = run("coord.py", "whoami", show=False)
        if rc == 0 and out:
            return out.splitlines()[-1].strip()
        return None


def sess_path(who, agent):
    safe = lambda s: re.sub(r"[^A-Za-z0-9_.-]+", "_", s)
    return os.path.join(SESS_DIR, f"{safe(who)}__{safe(agent)}.json")


def changed_since(ts, tops=("src", "include", "tools")):
    hits = []
    for top in tops:
        for d, dn, fs in os.walk(os.path.join(ROOT, top)):
            dn[:] = [x for x in dn if x not in ("goldens", "__pycache__", ".venv", "reccmp-master")]
            for f in fs:
                p = os.path.join(d, f)
                if os.path.getmtime(p) > ts:
                    hits.append(os.path.relpath(p, ROOT).replace("\\", "/"))
    return hits


def my_claims(who, agent):
    """[(target, holder)] of active shared claims held by who/agent (agent None = any of this person's agents)."""
    rc, out = run("coord.py", "list", show=False)
    res = []
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2 and "/" in parts[1]:
            p, a = parts[1].split("/", 1)
            if p == who and (agent is None or a == agent):
                res.append((parts[0], a))
    # Machine-local claims (`build`, `status`) never reach coord.py, so they used to outlive the session and
    # block the next gate until they expired (2026-12-04). They live only in this machine's DB claim table.
    try:
        import sqlite3
        con = sqlite3.connect(os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite"))
        for t, ag in con.execute("SELECT target, agent FROM claim WHERE target IN ('build', 'status')"):
            if agent is None or ag == agent:
                res.append((t, ag))
    except Exception:
        pass
    return res


def ratchet_lowered(out):
    """True when a game-code total is below the stored baseline total for its kind (none can be above: the
    caller only gets here when audit_no_asm_raw exited 0)."""
    import ast
    m = re.search(r"game code (\{[^}]*\})", out)
    bp = os.path.join(ROOT, "docs", "evidence", "_audit", "no_asm_raw_baseline.json")
    if not m or not os.path.exists(bp):
        return False
    cur = ast.literal_eval(m.group(1))
    base = {}
    for kinds in json.load(open(bp, encoding="utf-8")).get("counts", {}).values():
        for k, n in kinds.items():
            base[k] = base.get(k, 0) + n
    return any(cur.get(k, 0) < base.get(k, 0) for k in set(cur) | set(base))


def state_section(title):
    p = os.path.join(ROOT, "docs", "ai", "STATE.md")
    if not os.path.exists(p):
        return ""
    txt = open(p, encoding="utf-8").read()
    m = re.search(r"^## " + re.escape(title) + r".*?$(.*?)(?=^## |\Z)", txt, re.S | re.M)
    return (m.group(0).strip() if m else "")


def cmd_start(a):
    rc, out = run("fetch_repos.py")
    if rc == 2 or "CONFLICT" in out or "BLOCKED" in out:
        print("\nSESSION START STOPPED: fetch conflict - resolve scratch/fetch_conflicts/ before any other work.")
        return 2
    # Pull the shared claims FIRST (coord.py list syncs the private clone): state_doc.py reads that clone offline,
    # so without this STATE.md can show "(0)" while a collaborator holds claims pushed since the last pull.
    rc, live_claims = run("coord.py", "list", show=False)
    run("lr2db.py", "sync")
    who = person()
    if not who:
        print("no person id: `python tools/coord.py set-person <name>` (or set LR2_PERSON), then start again.")
        return 3
    os.makedirs(SESS_DIR, exist_ok=True)
    json.dump({"person": who, "agent": a.agent, "start": time.time(),
               "start_iso": datetime.datetime.now().strftime("%Y-%m-%d %H:%M")},
              open(sess_path(who, a.agent), "w", encoding="utf-8"))
    print(f"\n== session start: {who}/{a.agent} ==\n")
    print(HARD_RULES)
    print("\n## Active claims of ALL collaborators (live, just pulled) — never work on these")
    print(live_claims if (rc == 0 and live_claims.strip()) else ("- none" if rc == 0 else
          f"- COULD NOT READ shared claims (coord.py exit {rc}) - treat every queued TU as possibly taken; "
          "`lr2 claim` will still refuse a BUSY target"))
    # Conversations with collaborators (questions to this person, answers to their items): only unseen entries,
    # capped, one line when nothing is new. Answer with `journal.py reply <id> "..." [--close]`.
    rc_in, inbox = run("inbox.py", show=False)
    print("\n" + (inbox.strip() if rc_in == 0 and inbox.strip() else f"inbox: could not read (exit {rc_in})"))
    for sec in ("Next action", "Raw-cleanup queue", "Match queue"):
        s = state_section(sec)
        if s:
            lines = s.splitlines()
            print("\n" + "\n".join(lines[:10]) + ("\n  ..." if len(lines) > 10 else ""))
    print("\nFull handoff: docs/ai/STATE.md. Work packet: python tools/work_packet.py --tu <src/x.cpp> --role raw")
    return 0


def cmd_status(a):
    import publish_all
    who = person() or "?"
    print(f"person: {who}")
    claims = my_claims(who, a.agent)
    print("your claims: " + (", ".join(f"{t} ({ag})" for t, ag in claims) if claims else "none"))
    ok, why = publish_all.gate_ok()
    print("gate: " + ("fresh PASS" if ok else f"NOT fresh - {why}"))
    if a.agent:
        sp = sess_path(who, a.agent)
        if os.path.exists(sp):
            s = json.load(open(sp, encoding="utf-8"))
            ch = changed_since(s["start"])
            print(f"session since {s['start_iso']}: {len(ch)} changed file(s) under src/include/tools")
        else:
            print("no recorded session start for this agent (run `session.py start --agent ...`)")
    return 0


def cmd_end(a):
    import publish_all
    who = person()
    if not who:
        print("no person id: `python tools/coord.py set-person <name>`.")
        return 3
    sp = sess_path(who, a.agent)
    start = json.load(open(sp, encoding="utf-8"))["start"] if os.path.exists(sp) else None
    changed = changed_since(start) if start else []
    if start is None:
        print("note: no recorded session start for this agent - treating the session as unknown-scope.")
    if changed and not a.log:
        print(f"{len(changed)} file(s) under src/include/tools changed this session (e.g. {changed[0]}):")
        print('  --log "one line: what + why" is REQUIRED. Nothing done.')
        return 1

    # 1. gate, when code changed after the last PASS
    ok, why = publish_all.gate_ok()
    if not ok:
        if a.no_gate:
            print(f"gate NOT run (--no-gate): {why}. The public mirror will not publish.")
        else:
            print(f"gate needed: {why}\nrunning tools/audit_parallel.py -j {a.jobs} ...")
            rc, out = run("audit_parallel.py", "-j", str(a.jobs), show=False)
            tail = "\n".join(out.splitlines()[-4:])
            print(tail)
            if rc != 0 or "GATE: PASS" not in out:
                print("\nSESSION END STOPPED: gate is RED. Fix it (claims kept, nothing published).")
                return 1

    # 2. raw ratchet
    rc, out = run("audit_no_asm_raw.py", show=False)
    print(out.splitlines()[-1] if out else "ratchet: no output")
    if rc != 0:
        print("\nSESSION END STOPPED: raw/asm count went UP vs the baseline (audit_no_asm_raw.py --list).")
        return 1
    if ratchet_lowered(out) or a.lower_ratchet:
        run("audit_no_asm_raw.py", "--write-baseline")

    # 2b. boundary ratchet (split / merged / overlapping functions, split / merged globals, extern hygiene,
    # split-variable debt spread) - compile-free. The dev-variable extents are re-derived first (reloc vote over
    # every PC<->PS2 function pair, control-gated; a refused run keeps the previous var_extents.json).
    rc, out = run("derive_var_extents.py", show=False)
    print(next((l for l in out.splitlines() if l.startswith(("written", "REFUSED"))), "var extents: no output"))
    rc, out = run("audit_boundaries.py", show=False)
    print("\n".join(l for l in out.splitlines() if l.startswith(("BOUNDARIES", "  NEW"))) or "boundaries: no output")
    if rc != 0:
        print("\nSESSION END STOPPED: new boundary finding(s) (audit_boundaries.py --list). Fix the extent / global "
              "identity (a split member -> reach it through its variable: `var.member`; an extern -> the owning "
              "header, with its `// 0x00XXXXXX`). glob_* findings are admitted only by the USER "
              "(--accept CHECK:ID --approved-by --why); do not accept them yourself.")
        return 1
    if "  fixed " in out:
        run("audit_boundaries.py", "--write-baseline", show=False)

    # 3. journal
    if a.log:
        run("journal.py", "log", a.log)

    # 4. sync, dump, publish -- BEFORE any claim is released
    run("lr2db.py", "sync")
    run("lr2db.py", "dump", show=False)
    rc, out = run("publish_all.py")

    # 5. release only what reached the mirror. Releasing first (the pre-2026-12-04 order) let a blocked publish
    #    strand a person's edits on their machine while the claim was already gone, so the next claimant
    #    started from the stale mirror copy. A claim whose file is still pending stays held and is reported.
    kept = release_published(my_claims(who, None if a.all_agents else a.agent), unpublished_paths())
    if kept:
        print("\nCLAIMS KEPT - their files are NOT in the public mirror yet (publish blocked: see above):")
        for target, ag, stuck in kept:
            print(f"  {target} ({ag}): {', '.join(stuck[:4])}")
        print("Fix the publish block (usually: gate not PASS or not run), then `session.py end` again.")
    run("lr2db.py", "sync")
    run("lr2db.py", "dump", show=False)
    run("publish_all.py")                  # carries the released claims' dump; a no-op when nothing changed
    if os.path.exists(sp) and not kept:
        os.remove(sp)
    print(f"\n== session end: {who}/{a.agent} ==")
    return 1 if kept else 0


def release_published(claims, pending):
    """Release every (target, agent) claim whose files are all published; return [(target, agent, stuck)] kept."""
    kept = []
    for target, ag in claims:
        stuck = sorted(f for f in claim_files(target) if f in pending)
        if stuck:
            kept.append((target, ag, stuck))
        else:
            run("lr2.py", "release", "--agent", ag, target)
    return kept


def unpublished_paths():
    """Allow-listed paths whose working-tree copy still differs from the public mirror (publish_mirror --dry-run)."""
    rc, out = run("publish_mirror.py", "--dry-run", show=False)
    return {m.group(1) for m in re.finditer(r"^\s+[+~-]\s+(\S+)\s*$", out or "", re.M)}


def claim_files(target):
    """Files a claim target covers: src/x.cpp | cpp:Name.cpp | hdr:X.h | 0xADDR (-> its ledger row's src)."""
    t = target.strip()
    if t.startswith(("src/", "include/")):
        return {t}
    if t.startswith("hdr:"):
        return {"include/" + t[4:]}
    if t.startswith("cpp:"):
        name = t[4:].lower()
        hits = set()
        for d, dn, fs in os.walk(os.path.join(ROOT, "src")):
            for f in fs:
                if f.lower() == name:
                    hits.add(os.path.relpath(os.path.join(d, f), ROOT).replace("\\", "/"))
        return hits
    if re.match(r"^(0x)?[0-9a-fA-F]{6,8}$", t):
        rc, out = run("lr2.py", "fn", t, show=False)
        m = re.search(r"\|\s*(src/\S+)\s*\|", out or "")
        return {m.group(1)} if m else set()
    return set()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("start"); s.add_argument("--agent", required=True)
    e = sub.add_parser("end"); e.add_argument("--agent", required=True)
    e.add_argument("--log", help="one journal line: what + why (required if code changed)")
    e.add_argument("--jobs", "-j", type=int, default=7)
    e.add_argument("--no-gate", action="store_true", help="skip the gate (public mirror then stays unpublished)")
    e.add_argument("--lower-ratchet", action="store_true", help="rewrite the raw baseline (only after a cleanup)")
    e.add_argument("--all-agents", action="store_true", help="release claims of ALL your agents, not just --agent")
    t = sub.add_parser("status"); t.add_argument("--agent")
    a = ap.parse_args()
    return {"start": cmd_start, "end": cmd_end, "status": cmd_status}[a.cmd](a)


if __name__ == "__main__":
    # The Windows console is cp1252: printing the STATE.md "Next action" lines ("≤", "→") crashed start
    # after its fetch/sync, so the session never saw its next action or claims (17.12.2026).
    for _s in (sys.stdout, sys.stderr):
        if hasattr(_s, "reconfigure"):
            _s.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
