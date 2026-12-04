"""auto_pipeline.py - one unattended command: gate -> mutation search + auto-promotion -> re-gate.

  1. lr2db sync
  2. GATE  audit_parallel.py -j N   (byte gate + reloc TARGET stage; takes the build claim itself)
           FAIL -> stop here: nothing is built on a red tree.
  3. SEARCH variant_batch.py        (--permute over the queue, cores/2 rows x 2 slots in parallel; each PASS is
           spliced, re-proven [match_function_2 PASS, verify_tu no-regression, asm/raw ratchet,
           reloc_target_check], blessed and ledgered DONE -- rolled back on any failed check)
  4. RE-GATE when step 3 promoted anything: the promoted TUs (all their goldens + reloc targets), ~1 min;
           --full-regate for the whole ~19 min gate instead.
  5. lr2db sync + dump, and a one-screen report  scratch/baseline/auto_pipeline_<date>.md
  6. SIBLINGS (before the dump): derive-calls -> sib_propagate / glob_pair / sib_static_check --write. Inserts
           only NEW `candidate` rows (verifier still confirms) and reports static-initialiser contradictions
           of confirmed/legacy pairs. --skip-siblings to skip, --siblings-only to run just sync + this + dump.

  python tools/auto_pipeline.py                       everything (gate ~20 min + search)
  python tools/auto_pipeline.py --skip-gate           a gate already passed on this tree (stage 2 skipped)
  python tools/auto_pipeline.py --verdict FLOOR-NEAR-REJECT --max-size 0x100 --limit 40 --rounds 3
  python tools/auto_pipeline.py --no-promote          search + report only
Exit: 0 green, 1 a gate failed, 2 a stage crashed.
"""
from __future__ import annotations

import argparse
import datetime
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BASE = os.path.join(ROOT, "scratch", "baseline")
CORES = os.cpu_count() or 4


def stage(name, args, log):
    t0 = time.time()
    print(f"== {name}: {' '.join(os.path.basename(x) if i == 0 else x for i, x in enumerate(args))}", flush=True)
    with open(log, "w", encoding="utf-8") as fh:
        p = subprocess.Popen([sys.executable] + args, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True, errors="replace")
        tail = []
        for line in p.stdout:
            fh.write(line)
            fh.flush()
            tail = (tail + [line.rstrip()])[-40:]
            if re.match(r"^(  shard|  targets|GATE|SUMMARY|RESOLVE|\s+PROMOTED|\s+REJECTED|\s+NEAR-RECHECK|"
                        r"0x[0-9a-f]+ .*PASS|\d+ promoted|\d+ rows queued)", line):
                print("   " + line.rstrip(), flush=True)
        rc = p.wait()
    print(f"   -> rc={rc} in {time.time() - t0:.0f}s  (log {os.path.relpath(log, ROOT)})", flush=True)
    return rc, tail


def scoped_regate(recs: list, day: str):
    """Re-gate ONLY what promotion touched: audit_bytematch --src on each promoted TU (all its goldens, strict +
    byte layer) + reloc_target_check --src on it, under the build claim. promote() edits one TU's source and
    adds one golden; nothing else changes, so this is the full gate restricted to the changed units
    (~1 min instead of ~19)."""
    srcs = sorted({r["src"] for r in recs if r.get("src")})
    if not srcs:
        return 0, ["(no promoted TUs)"]
    lr2 = os.path.join(HERE, "lr2.py")
    ok = subprocess.run([sys.executable, lr2, "claim", "build", "--agent", "auto-regate", "--ttl", "60",
                         "--purpose", "auto_pipeline scoped re-gate"], capture_output=True, text=True, cwd=ROOT)
    if "CLAIMED" not in ok.stdout:
        return 3, ["BUSY: " + ok.stdout.strip()]
    try:
        args = [os.path.join(HERE, "audit_bytematch.py"), "--quiet"]
        for s in srcs:
            args += ["--src", s]
        rc1, tail1 = stage("re-gate (promoted TUs)", args, os.path.join(BASE, f"auto_regate_{day}.log"))
        rc2 = 0
        tail2 = []
        for s in srcs:
            r, t = stage(f"targets {s}", [os.path.join(HERE, "reloc_target_check.py"), "--src", s],
                         os.path.join(BASE, f"auto_regate_targets_{day}.log"))
            rc2 = rc2 or r
            tail2 += [f"{s}: " + next((l for l in t if l.startswith("RESULT")), "?")]
    finally:
        subprocess.run([sys.executable, lr2, "release", "build", "--agent", "auto-regate"],
                       capture_output=True, cwd=ROOT)
    return (rc1 or rc2), [l for l in tail1 if l.strip()][-6:] + tail2


def sibling_stage(day: str, tools) -> list:
    """Stage 6 (03.12.2026): keep the PC<->PS2 sibling index filled. Every finder only ever INSERTS
    `candidate` rows (the unique (kind,pc,ps2) index makes re-runs idempotent and refuted triples can never
    return); promotion to `confirmed` stays with an independent verifier. Order matters: the call graph first
    (propagation reads it), then the call-graph, co-access and static-initialiser finders.
    sib_static_check also VERIFIES: rc 1 = a confirmed/legacy pair contradicts the binaries (reported, not fatal)."""
    log = lambda n: os.path.join(BASE, f"auto_sib_{n}_{day}.log")
    out = []
    for name, args in (("calls", [tools("lr2db.py"), "derive-calls"]),
                       ("propagate", [tools("sib_propagate.py"), "--write"]),
                       ("glob_pair", [tools("glob_pair.py"), "--write"]),
                       ("static", [tools("sib_static_check.py"), "--write", "-n", "20"])):
        rc, tail = stage(f"siblings: {name}", args, log(name))
        keep = [l for l in tail if re.search(r"proposals|inserted|new \(not yet|pairs scanned|confirmed globals|"
                                             r"CONFLICT #|MISKIND|fold hubs|edges", l)]
        out.append(f"- {name}: rc={rc}" + ("" if not keep else "; " + " | ".join(k.strip() for k in keep[:8])))
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--skip-gate", action="store_true")
    ap.add_argument("--no-promote", action="store_true")
    ap.add_argument("--verdict", default="FLOOR-NEAR-REJECT")
    ap.add_argument("--max-size", default="0x100")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--rounds", type=int, default=3)
    ap.add_argument("-j", type=int, default=max(1, CORES - 1), help="gate shards (default cores-1)")
    ap.add_argument("--full-regate", action="store_true",
                    help="after promotion re-run the WHOLE gate (default: only the promoted TUs, ~1 min)")
    ap.add_argument("--regate-from", help="only: scoped re-gate + sync/dump for the promotions in this variant_batch JSON")
    ap.add_argument("--skip-siblings", action="store_true", help="skip stage 6 (sibling index refresh)")
    ap.add_argument("--no-publish", action="store_true", help="skip stage 7 (publish_all: private AI repo + public mirror)")
    ap.add_argument("--siblings-only", action="store_true", help="only: sync + stage 6 + dump")
    a = ap.parse_args()
    if a.regate_from:
        recs = [r for r in json.load(open(a.regate_from, encoding="utf-8"))
                if str(r.get("promote", "")).startswith("PROMOTED")]
        _fill_src(recs)
        rc, lines = scoped_regate(recs, datetime.date.today().isoformat())
        print("\n".join(lines))
        stage("sync", [os.path.join(HERE, "lr2db.py"), "sync"], os.path.join(BASE, "auto_sync_regate.log"))
        stage("dump", [os.path.join(HERE, "lr2db.py"), "dump"], os.path.join(BASE, "auto_dump_regate.log"))
        print("RE-GATE", "PASS" if rc == 0 else f"FAIL rc={rc}")
        return 1 if rc else 0
    day = datetime.date.today().isoformat()
    os.makedirs(BASE, exist_ok=True)
    report = [f"# auto_pipeline {day}", ""]
    tools = lambda n: os.path.join(HERE, n)
    # stage 0 (user rule 04.12.2026: always fetch the newest repo before doing anything)
    rc0, tail0 = stage("fetch repos", [tools("fetch_repos.py")], os.path.join(BASE, f"auto_fetch_{day}.log"))
    print("\n".join("   " + l for l in tail0 if l.startswith(("[", "    ", "FETCH"))))
    if rc0:
        print("STOP: fetch_repos reported a conflict / blocked clone -- resolve it first")
        return 2
    if a.siblings_only:
        stage("sync", [tools("lr2db.py"), "sync"], os.path.join(BASE, f"auto_sync_{day}.log"))
        lines = sibling_stage(day, tools)
        stage("dump", [tools("lr2db.py"), "dump"], os.path.join(BASE, f"auto_dump_{day}.log"))
        print("\n".join(["## sibling index"] + lines))
        return 0

    stage("sync", [tools("lr2db.py"), "sync"], os.path.join(BASE, f"auto_sync_{day}.log"))
    if not a.skip_gate:
        rc, tail = stage("gate", [tools("audit_parallel.py"), "-j", str(a.j),
                                  "--out", os.path.join(BASE, f"audit_parallel_auto_{day}.txt")],
                         os.path.join(BASE, f"auto_gate1_{day}.log"))
        report += ["## gate (before)", "```"] + [l for l in tail if l.strip()][-14:] + ["```"]
        if rc != 0:
            report.append("**STOPPED: the gate is red; nothing was searched or promoted.**")
            open(os.path.join(BASE, f"auto_pipeline_{day}.md"), "w", encoding="utf-8").write("\n".join(report) + "\n")
            print("\n".join(report))
            return 1

    vb_out = os.path.join(BASE, f"variant_batch_{day}.json")
    args = [tools("variant_batch.py"), "--verdict", a.verdict, "--max-size", a.max_size, "--rounds", str(a.rounds),
            "--out", vb_out]
    if a.limit:
        args += ["--limit", str(a.limit)]
    if a.no_promote:
        args.append("--no-promote")
    # the resolver must be right before anything is searched or promoted under a label
    st, _t = stage("resolver selftest", [tools("variant_search.py"), "--selftest-resolve"],
                   os.path.join(BASE, f"auto_resolve_selftest_{day}.log"))
    if st != 0:
        report.append("**STOPPED: variant_search --selftest-resolve failed (label resolver regressed).**")
        open(os.path.join(BASE, f"auto_pipeline_{day}.md"), "w", encoding="utf-8").write("\n".join(report) + "\n")
        print("\n".join(report))
        return 2
    before = set()
    if os.path.exists(vb_out):
        before = {r["pc"] for r in json.load(open(vb_out, encoding="utf-8"))
                  if str(r.get("promote", "")).startswith("PROMOTED")}
    rc, tail = stage("search", args, os.path.join(BASE, f"auto_search_{day}.log"))
    if rc != 0:
        report.append(f"**variant_batch crashed (rc={rc})**")
    recs = json.load(open(vb_out, encoding="utf-8")) if os.path.exists(vb_out) else []
    # only THIS run's promotions need a re-gate (earlier ones were re-gated when they happened)
    promoted = [r for r in recs if str(r.get("promote", "")).startswith("PROMOTED") and r["pc"] not in before]
    report += ["## search", f"rows {len(recs)}  PASS {sum(r.get('final') == 0 for r in recs)}  "
               f"improved {sum(1 for r in recs if r.get('final') and r.get('base') and r['final'] < r['base'])}  "
               f"errors {sum(1 for r in recs if r.get('error'))}  promoted {len(promoted)}", ""]
    report += [f"- {r['pc']} `{r.get('func')}` {r.get('promote') or ''} ({r.get('applied')})"
               for r in recs if r.get("final") == 0]
    rechecked = [r for r in recs if r.get("near")]
    if rechecked:
        report += ["", "## NEAR re-measure under corrected labels"]
        report += [f"- {r['pc']} `{r.get('func')}`: {r['near']}" for r in rechecked]

    gate_rc = 0
    if promoted and a.full_regate:
        gate_rc, tail = stage("re-gate", [tools("audit_parallel.py"), "-j", str(a.j),
                                         "--out", os.path.join(BASE, f"audit_parallel_auto2_{day}.txt")],
                              os.path.join(BASE, f"auto_gate2_{day}.log"))
        report += ["", "## gate (after promotion)", "```"] + [l for l in tail if l.strip()][-14:] + ["```"]
    elif promoted:
        _fill_src(promoted)
        gate_rc, lines = scoped_regate(promoted, day)
        report += ["", "## scoped re-gate (promoted TUs only)", "```"] + lines + ["```"]
        if gate_rc != 0:
            report.append("**RE-GATE RED after promotion: inspect the findings above; promoted rows are listed.**")

    stage("sync", [tools("lr2db.py"), "sync"], os.path.join(BASE, f"auto_sync2_{day}.log"))
    if not a.skip_siblings:
        report += ["", "## sibling index"] + sibling_stage(day, tools)
    stage("dump", [tools("lr2db.py"), "dump"], os.path.join(BASE, f"auto_dump_{day}.log"))
    # Stage 7 (03.12.2026, user decision): publish the public subset to the GitHub mirror -- only on a green
    # re-gate; publish_mirror itself refuses unless the journal's last gate is PASS. --no-publish to skip.
    if not a.no_publish and gate_rc == 0:
        # 04.12.2026 user rule: BOTH repos auto-publish when changed -> publish_all (AI repo + gated mirror)
        prc, ptail = stage("publish", [tools("publish_all.py")], os.path.join(BASE, f"auto_publish_{day}.log"))
        report += ["", "## publish (racers2-pc-decomp-ai + racers2-pc-decomp)", "```"] + [l for l in ptail if l.strip()][-4:] + ["```"]
    path = os.path.join(BASE, f"auto_pipeline_{day}.md")
    open(path, "w", encoding="utf-8").write("\n".join(report) + "\n")
    print("\n".join(report))
    print(f"\nreport: {os.path.relpath(path, ROOT)}")
    return 1 if gate_rc else (2 if rc else 0)


def _fill_src(recs):
    import sqlite3
    con = sqlite3.connect(f"file:{os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')}?mode=ro", uri=True)
    for r in recs:
        row = con.execute("select src from fn where pc=?", (int(r["pc"], 16),)).fetchone()
        r["src"] = row[0].replace(os.sep, "/") if row and row[0] else None
    con.close()


if __name__ == "__main__":
    sys.exit(main())
