"""state_doc.py - GENERATE docs/ai/STATE.md: the one-screen project state a new session reads first.

Nothing in STATE.md is hand-written. Sources:
  * SQLite index (ledger, verdicts, siblings, claims, raw-cleanup queue per TU)
  * docs/evidence/_audit/no_asm_raw_baseline.json (raw ratchet totals)
  * newest scratch/baseline/audit_parallel_*.txt (summary lines only) + auto_pipeline_*.md
  * docs/ai/journal.jsonl (open items + recent log; written by tools/journal.py and the pipeline tools)

Regenerated automatically by: lr2db sync, journal.py writes, rematch_rows --promote, audit_parallel,
variant_batch promotions, audit_no_asm_raw --write-baseline, auto_pipeline.  Manual: python tools/state_doc.py
"""
import glob, json, os, re, sqlite3, sys, datetime

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DB = os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite")
OUT = os.path.join(ROOT, "docs", "ai", "STATE.md")
RATCHET = os.path.join(ROOT, "docs", "evidence", "_audit", "no_asm_raw_baseline.json")
BASE = os.path.join(ROOT, "scratch", "baseline")
N_LOG = 15
N_TU = 12


def _newest(pattern):
    fs = glob.glob(os.path.join(BASE, pattern))
    return max(fs, key=os.path.getmtime) if fs else None


def _gate():
    p = _newest("audit_parallel_*.txt")
    if not p:
        return ["- no gate log found"]
    keep = []
    with open(p, encoding="utf-8", errors="replace") as f:
        for ln in f:
            s = ln.strip()
            if s.startswith(("GATE:", "BYTE-OK ", "RESULT:", "FIELDS :")) or s.startswith("wall time"):
                keep.append(s)
    ts = datetime.datetime.fromtimestamp(os.path.getmtime(p)).strftime("%Y-%m-%d %H:%M")
    return [f"- last full gate: `{os.path.relpath(p, ROOT).replace(os.sep, '/')}` ({ts})"] + [f"  - {s}" for s in keep[-5:]]


def _ratchet():
    try:
        c = json.load(open(RATCHET, encoding="utf-8"))["counts"]
    except Exception as e:
        return f"unreadable ({e})"
    tot = {}
    for per in c.values():
        for k, v in per.items():
            tot[k] = tot.get(k, 0) + v
    return " · ".join(f"{k} {v}" for k, v in sorted(tot.items()))


def _doc_drift():
    """Routed paths in AGENTS.md / agents-db.md that no longer exist (keeps the doc wiring honest)."""
    bad = []
    for doc in ("AGENTS.md", os.path.join("docs", "ai", "agents-db.md")):
        try:
            txt = open(os.path.join(ROOT, doc), encoding="utf-8").read()
        except OSError:
            continue
        for p in sorted(set(re.findall(r"`((?:docs|tools|\.claude)/[\w./-]+\.(?:md|py|json|jsonl))`", txt))):
            if "<" not in p and not os.path.exists(os.path.join(ROOT, p)):
                bad.append(f"{doc}: `{p}`")
    return bad


def render() -> str:
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    q = lambda s, *p: con.execute(s, p).fetchall()
    ledger = dict(q("SELECT state,COUNT(*) FROM fn GROUP BY 1 ORDER BY 2 DESC"))
    verd = dict(q("SELECT verdict,COUNT(*) FROM (SELECT pc,verdict,MAX(ts) FROM match GROUP BY pc) GROUP BY 1 ORDER BY 2 DESC"))
    tot, cov = q("SELECT COUNT(*), SUM(EXISTS(SELECT 1 FROM sibling s WHERE s.ps2=p.addr AND "
                 "s.confidence IN ('legacy','confirmed'))) FROM ps2_symbol p WHERE kind='func'")[0]
    sib_open = q("SELECT kind,COUNT(*) FROM sibling WHERE confidence='candidate' GROUP BY 1")
    try:
        claims = q("SELECT target,agent,expires FROM claim WHERE expires > ?",
                   datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"))
    except sqlite3.Error:
        claims = []
    raw = q("SELECT f.src, COUNT(*), SUM(COALESCE(f.size,0)), SUM(COALESCE(f.size,0)<=0x40) FROM fn f "
            "JOIN (SELECT pc,verdict,MAX(ts) FROM match GROUP BY pc) m ON m.pc=f.pc "
            "WHERE m.verdict='FLOOR-RAW' AND f.state='IDENTIFIED' AND f.golden IS NOT NULL AND f.golden!='' "
            "GROUP BY f.src ORDER BY 2 DESC LIMIT ?", N_TU)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import journal
    es = journal.entries()
    opn = journal.open_items(es)
    log = [e for e in es if e.get("kind") not in ("open",)][-N_LOG:]
    ap = _newest("auto_pipeline_*.md")

    raw_all = q("SELECT COUNT(*) FROM fn f JOIN (SELECT pc,verdict,MAX(ts) FROM match GROUP BY pc) m ON m.pc=f.pc "
                "WHERE m.verdict='FLOOR-RAW' AND f.state='IDENTIFIED'")[0][0]
    # SHARED claims of every collaborator (tools/coord.py; read from the local clone, no network here)
    try:
        import coord
        shared = coord.list_claims(sync=False)
    except Exception:
        shared = []
    def held(src):
        stem = os.path.splitext(os.path.basename(src))[0].lower()
        for r in shared:
            if stem and stem in r["target"].lower().replace(" ", ""):
                return f"{r['person']}/{r['agent']}"
        return ""
    free = [r for r in raw if not held(r[0])]
    top = (f"`{free[0][0]}`" if free else "(every queued TU is claimed - see Collaborators)") if raw else         "(queue empty: pick any FLOOR-RAW row, `lr2 sql` on match.verdict)"

    L = ["<!-- GENERATED by tools/state_doc.py - do not edit; write via tools/journal.py -->",
         f"# Project state ({datetime.datetime.now():%Y-%m-%d %H:%M})", "",
         # User rule 04.12.2026: a bare "continue" = raw cleanup, never the FLOOR-NEAR-REJECT floor queue.
         "## Next action (a bare `continue` means THIS)",
         f"- **Raw cleanup.** Take the top TU of the raw-cleanup queue below ({top}) and de-raw its FLOOR-RAW "
         "rows to byte-identical (model real members/classes; PS2 twin statement shape; procedure: "
         "`docs/ai/agents-db.md` § Raw-cleanup loop). Byte-identical stays the goal; raw removal is the path.",
         f"- Never start a TU someone else claimed (shared claims below; `lr2 claim` refuses it anyway). "
         "Do NOT start on FLOOR-NEAR-REJECT floors unless they fall out of a raw pass in the same TU. "
         f"FLOOR-RAW rows open in total (incl. no golden yet): {raw_all}.",
         "",
         "## Numbers",
         "- ledger: " + " · ".join(f"{k} {v}" for k, v in ledger.items()),
         "- verdicts: " + " · ".join(f"{k} {v}" for k, v in verd.items()),
         f"- PS2 func coverage {cov}/{tot} ({100 * cov / max(tot, 1):.1f} %); open sibling candidates: "
         + (", ".join(f"{k} {n}" for k, n in sib_open) or "none"),
         "- raw ratchet (baseline): " + _ratchet(),
         "- claims: " + (", ".join(f"{t} by {a} until {e}" for t, a, e in claims) or "none"),
         ] + _gate() + ([f"- last auto_pipeline report: `{os.path.relpath(ap, ROOT).replace(os.sep, '/')}`"] if ap else []) + [
         "", "## Raw-cleanup queue (FLOOR-RAW, IDENTIFIED, golden present) — `rematch_rows --src <TU>`",
         "| rows | bytes | ≤0x40 | TU |", "|---:|---:|---:|---|"]
    L += [f"| {n} | {b} | {s} | `{src}`" + (f" — **claimed by {held(src)}**" if held(src) else "") + " |"
          for src, n, b, s in raw]
    L += ["", f"## Collaborators: shared claims ({len(shared)}) — `lr2 claims` / `tools/coord.py list`",
          "_As of the last pull of the private repo (this file is rendered offline). Live list: `python tools/coord.py list`"
          " -- `session.py start` prints it._"]
    L += [f"- `{r['target']}` — {r['person']}/{r['agent']} until {r['expires'][:16]} {r.get('purpose', '')}"
          for r in shared] or ["- none"]
    drift = _doc_drift()
    if drift:
        L += ["", "## DOC DRIFT (routed paths missing — fix the doc)"] + [f"- {d}" for d in drift]
    L += ["", f"## Open items ({len(opn)}) — close with `journal.py close <id>`"]
    L += [f"- **{e['id']}** ({e['ts'][:10]}): {e['text']}" for e in opn] or ["- none"]
    L += ["", f"## Recent log (last {len(log)}; full: `journal.py list -n 100`)"]
    L += [f"- {e['ts']} [{e['kind']}] {('**' + e['id'] + '** ') if e.get('id') else ''}{e['text']}" for e in log] or ["- empty"]
    return "\n".join(L) + "\n"


def write() -> str:
    txt = render()
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(txt)
    return OUT


if __name__ == "__main__":
    write()
    if "-q" not in sys.argv:
        print(open(OUT, encoding="utf-8").read())
