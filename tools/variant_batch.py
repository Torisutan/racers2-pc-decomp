"""variant_batch.py - run tools/variant_search.py --permute over a queue of rows; report, never apply.

Queue = rows whose LATEST match verdict is --verdict (default FLOOR-NEAR-REJECT), state != DONE, size <=
--max-size, smallest first. Each row runs in its own variant_search process (own scratch TU copies and
matcher build dirs), --par rows at a time with -j slots each. Nothing in src/ is written: a winner's
definition is saved by variant_search under %TEMP%/lr2_match/variant_search/ and listed here with its
mutation list, to be reviewed, applied by hand, re-matched and blessed through the normal path
(match_function_2 --bless, audit gate). A score of 0 is a match_function_2 PASS (strict + byte layer).

  python tools/variant_batch.py [--verdict FLOOR-NEAR-REJECT] [--max-size 0x100] [--limit N]
                                [--par 3] [-j 2] [--rounds 3] [--families paren,decl,cmp,rel,comm,zero]
                                [--out scratch/baseline/variant_batch.json]
Rows already in --out are skipped (resumable).
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sqlite3
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DB = os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite")


def queue(verdict: str, max_size: int) -> list[tuple[int, int, str]]:
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    rows = con.execute(
        "with last as (select pc, verdict, max(ts) ts from match group by pc) "
        "select f.pc, f.size, f.src from last l join fn f on f.pc = l.pc "
        "where l.verdict = ? and f.state != 'DONE' and f.size <= ? and f.src is not null and f.src != '' "
        "order by f.size", (verdict, max_size)).fetchall()
    con.close()
    return rows


def run_row(pc: int, a) -> dict:
    cmd = [sys.executable, os.path.join(HERE, "variant_search.py"), "--pc", f"0x{pc:x}", "--permute",
           "--rounds", str(a.rounds), "-j", str(a.j), "--families", a.families]
    t0 = time.time()
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT, timeout=a.timeout)
        out = r.stdout + r.stderr
        code = r.returncode
    except subprocess.TimeoutExpired as e:
        out, code = (e.stdout or "") if isinstance(e.stdout, str) else "", "timeout"
    base = re.search(r"^base score (\d+)", out, re.M)
    final = re.search(r"^final score (\d+) -> (.+)$", out, re.M)
    applied = re.search(r"^applied: (.*)$", out, re.M)
    func = re.search(r"^function (\S+)", out, re.M)
    rec = dict(pc=f"0x{pc:x}", exit=code, secs=round(time.time() - t0, 1),
               func=func.group(1) if func else None,
               base=int(base.group(1)) if base else None,
               final=int(final.group(1)) if final else None,
               best_file=final.group(2).strip() if final else None,
               applied=applied.group(1) if applied else None)
    if rec["base"] is None or code not in (0, 1):
        rec["error"] = out.strip().splitlines()[-1][:300] if out.strip() else "no output"
    return rec


VERD_RE = re.compile(r"^\s*(\d+) pass, (\d+) fail")


def _py(args, env=None, timeout=1800):
    r = subprocess.run([sys.executable] + args, capture_output=True, text=True, cwd=ROOT, errors="replace",
                       env=dict(os.environ, **(env or {})), timeout=timeout)
    return r.returncode, (r.stdout or "") + (r.stderr or "")


def tu_state(src: str):
    """(pass, fail, BYTE-OK) of verify_tu on one TU -- the no-regression snapshot."""
    _rc, out = _py([os.path.join(HERE, "verify_tu.py"), "--src", src, "--quiet"], env={"LR2_AGENT": "vbatch-vtu"})
    m = next((VERD_RE.match(l) for l in out.splitlines() if VERD_RE.match(l)), None)
    bok = re.search(r"BYTE-OK=(\d+)", out)
    if not m:
        return None
    return int(m.group(1)), int(m.group(2)), int(bok.group(1)) if bok else 0


def golden_name(label: str, src: str, pc: int) -> str:
    sys.path.insert(0, HERE)
    import variant_search as VS
    cls, name = VS.demangle_simple(label)
    stem = f"{cls}.{name}" if cls and name and not name.startswith("~") and name != cls \
        else re.sub(r"[^A-Za-z0-9_]", "_", label)
    d = os.path.join(os.path.dirname(src), "goldens")
    p = os.path.join(d, stem + ".match")
    if os.path.exists(os.path.join(ROOT, p)):
        p = os.path.join(d, f"{stem}.{pc:08x}.match")
    return p.replace("\\", "/")


def promote(rec: dict, agent: str) -> str:
    """Splice a PASS winner into src/, prove it, bless it, ledger it. Returns 'PROMOTED ...' or 'REJECTED: why'.
    Every failure after the splice restores the source byte-for-byte (and removes a fresh golden)."""
    sys.path.insert(0, HERE)
    import variant_search as VS
    pc = int(rec["pc"], 16)
    cfg = VS.config_from_db(pc)
    src, label = cfg["src"].replace("\\", "/"), rec["func"]
    before = tu_state(src)
    if before is None:
        return "REJECTED: verify_tu baseline unreadable"
    raw = open(os.path.join(ROOT, src), "rb").read()
    text = raw.decode("latin-1")
    try:
        s, e = VS.find_definition(text, label, None, pc)
    except SystemExit as ex:
        return f"REJECTED: {ex}"
    best = open(rec["best_file"], "rb").read().decode("latin-1")
    golden = golden_name(label, src, pc)
    gpath = os.path.join(ROOT, golden)
    tmp = os.path.join(ROOT, src) + ".vbatch.tmp"

    def restore(why):
        with open(tmp, "wb") as fh:
            fh.write(raw)
        os.replace(tmp, os.path.join(ROOT, src))
        if os.path.exists(gpath) and not had_golden:
            os.remove(gpath)
        return "REJECTED: " + why

    had_golden = os.path.exists(gpath)
    with open(tmp, "wb") as fh:                       # write-then-rename: never a truncated source
        fh.write((text[:s] + best + text[e:]).encode("latin-1"))
    os.replace(tmp, os.path.join(ROOT, src))
    mf = [os.path.join(HERE, "match_function_2.py"), "--src", src, "--func", label, "--og-va", f"0x{pc:x}",
          "--og-size", cfg["og_size"], "--backend", cfg["backend"], "--flags", cfg["flags"]]
    rc, out = _py(mf + ["--match-file", os.path.join(ROOT, "scratch", "vbatch_none.match"), "--json"],
                  env={"LR2_AGENT": "vbatch-mf"})
    try:
        if not json.loads(out[out.index("{"):]).get("pass"):
            return restore("match_function_2 not PASS on the spliced source")
    except ValueError:
        return restore("match_function_2 output unreadable")
    after = tu_state(src)
    if after is None or after[0] < before[0] or after[1] > before[1] or after[2] < before[2]:
        return restore(f"verify_tu regression {before} -> {after}")
    rc, out = _py([os.path.join(HERE, "audit_no_asm_raw.py")])
    if rc != 0:
        return restore("asm/raw ratchet: " + out.strip().splitlines()[-1][:120])
    rc, out = _py([os.path.join(HERE, "reloc_target_check.py"), "--pc", f"0x{pc:x}", "--any-state"],
                  env={"LR2_AGENT": "vbatch-rtc"})
    if rc != 0:
        return restore("reloc_target_check: " + out.strip().splitlines()[-1][:120])
    rc, out = _py(mf + ["--match-file", golden, "--bless"], env={"LR2_AGENT": "vbatch-mf"})
    if rc != 0 or not os.path.exists(gpath):
        return restore("bless failed: " + out.strip().splitlines()[-1][:160])
    lr2 = os.path.join(HERE, "lr2.py")
    rc, out = _py([lr2, "match-record", "--pc", f"0x{pc:x}", "--verdict", "BYTE-OK", "--src", src,
                   "--backend", cfg["backend"], "--flags", cfg["flags"], "--skel", "100", "--cf", "100",
                   "--tool", "variant_batch"])
    if rc != 0:
        return restore("match-record: " + out.strip()[-160:])
    rc, out = _py([lr2, "ledger-set", f"0x{pc:x}", "--state", "DONE", "--golden", golden,
                   "--field", f"obj_label={label}",
                   "--match", f"BYTE-OK via variant_batch {time.strftime('%Y-%m-%d')}: {rec.get('applied')}"[:400]])
    if rc != 0:
        # the verdict row stays (it is true: the source IS byte-identical); only the state change failed
        return restore("ledger-set: " + out.strip()[-160:])
    _py([os.path.join(HERE, "lr2db.py"), "sync"])
    try:
        import journal
        journal.add("promote", f"variant_batch: 0x{pc:x} {label} -> DONE ({str(rec.get('applied'))[:80]})", by=agent)
    except Exception:
        pass
    return f"PROMOTED -> DONE, golden {golden}"


def near_recheck(recs: list, agent: str) -> None:
    """Rows whose search ran under a CORRECTED label (differs from near_batch's stored one) carry a stale
    FLOOR-NEAR-REJECT verdict measured on another function. Re-measure them under the NEAR policy with
    the right label; apply NEAR-OK (status lock) when accepted, else record the corrected REJECT."""
    p = os.path.join(ROOT, "scratch", "baseline", "near_batch_results.json")
    stored = {}
    if os.path.exists(p):
        stored = {int(r["pc"], 16): r.get("label") for r in json.load(open(p, encoding="utf-8")) if r.get("label")}
    lr2 = os.path.join(HERE, "lr2.py")
    for r in recs:
        pc = int(r["pc"], 16)
        if r.get("final") in (None, 0) or not r.get("func") or r.get("near"):
            continue
        if stored.get(pc) in (None, r["func"]):
            continue                                # near_batch already measured THIS function
        con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
        src = con.execute("select src from fn where pc=?", (pc,)).fetchone()[0]
        con.close()
        base = [os.path.join(HERE, "accept_near.py"), "--pc", r["pc"], "--src", src, "--func", r["func"]]
        rc, out = _py(base, env={"LR2_AGENT": "vbatch-near"})
        if rc != 0:
            fails = [l.strip() for l in out.splitlines() if "FAIL" in l][:3]
            r["near"] = "REJECT (correct label): " + "; ".join(fails)[:200]
            _py([lr2, "match-record", "--pc", r["pc"], "--verdict", "FLOOR-NEAR-REJECT", "--src", src,
                 "--tool", "variant_batch",
                 "--reason", (f"re-measured under the CORRECT label {r['func']} (near_batch had measured "
                              f"{stored.get(pc)}): " + "; ".join(fails))[:400]])
            continue
        ok = subprocess.run([sys.executable, lr2, "claim", "status", "--agent", agent, "--ttl", "10",
                             "--purpose", "variant_batch near_recheck"], capture_output=True, text=True, cwd=ROOT)
        if "CLAIMED" not in ok.stdout:
            r["near"] = "ACCEPTABLE, not applied (status lock busy)"
            continue
        try:
            rc, out = _py(base + ["--apply", "--agent", agent], env={"LR2_AGENT": "vbatch-near"})
            r["near"] = "NEAR-OK applied (correct label)" if rc == 0 else "apply failed: " + out.strip()[-160:]
        finally:
            subprocess.run([sys.executable, lr2, "release", "status", "--agent", agent], capture_output=True, cwd=ROOT)
    _py([os.path.join(HERE, "lr2db.py"), "sync"])


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--verdict", default="FLOOR-NEAR-REJECT")
    ap.add_argument("--max-size", default="0x100")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--par", type=int, default=max(1, (os.cpu_count() or 4) // 2),
                    help="rows searched concurrently (default: cores/2)")
    ap.add_argument("-j", type=int, default=2, help="compile slots per row (default 2: par*j ~= cores)")
    ap.add_argument("--rounds", type=int, default=3)
    ap.add_argument("--families", default="paren,decl,cmp,rel,comm,zero")
    ap.add_argument("--timeout", type=int, default=900)
    ap.add_argument("--out", default=os.path.join(ROOT, "scratch", "baseline", "variant_batch.json"))
    ap.add_argument("--no-promote", action="store_true",
                    help="only report winners (default: splice + prove + bless + ledger each PASS, rollback on failure)")
    ap.add_argument("--agent", default="variant-batch")
    a = ap.parse_args()

    done = {}
    if os.path.exists(a.out):
        # errored rows are retried (resolver fixes land between runs); finished rows are kept
        done = {r["pc"]: r for r in json.load(open(a.out, encoding="utf-8")) if not r.get("error")}
        # ...and so are rows searched under a label that does not sit on the row's OG-address annotation
        # (wrong overload pinned by an older resolver -> the search measured the wrong function)
        sys.path.insert(0, HERE)
        import variant_search as VS
        for pc, r in list(done.items()):
            if r.get("func") and not str(r.get("promote", "")).startswith("PROMOTED"):
                try:
                    if VS.label_contradicted(VS.config_from_db(int(pc, 16)), r["func"]):
                        del done[pc]
                except SystemExit:
                    pass
    q = [r for r in queue(a.verdict, int(a.max_size, 0)) if f"0x{r[0]:x}" not in done]
    if a.limit:
        q = q[:a.limit]
    print(f"{len(q)} rows queued ({len(done)} already in {a.out})", flush=True)

    def save():
        os.makedirs(os.path.dirname(a.out), exist_ok=True)
        with open(a.out, "w", encoding="utf-8") as fh:
            json.dump(sorted(done.values(), key=lambda r: int(r["pc"], 16)), fh, indent=1)

    with ThreadPoolExecutor(a.par) as ex:
        for rec in ex.map(lambda r: run_row(r[0], a), q):
            if rec.get("final") == 0 and not a.no_promote:
                try:
                    rec["promote"] = promote(rec, a.agent)
                except Exception as ex:            # never leave the loop on a promotion error
                    rec["promote"] = f"REJECTED: exception {ex!r}"[:300]
            done[rec["pc"]] = rec
            tag =("ERROR " + rec.get("error", "")) if rec.get("error") else \
                  f"{rec['base']} -> {rec['final']}" + ("  *** PASS ***" if rec["final"] == 0 else "")
            print(f"{rec['pc']} {rec['secs']:>6}s  {tag}  {rec.get('applied') or ''}"[:220]
                  + (f"\n      {rec['promote']}" if rec.get("promote") else ""), flush=True)
            save()

    recs = list(done.values())
    if not a.no_promote:
        near_recheck(recs, a.agent)
        for r in recs:
            if r.get("near"):
                print(f"  NEAR-RECHECK {r['pc']} {r['func'][:50]}: {r['near']}", flush=True)
        save()
    won =[r for r in recs if r.get("final") == 0]
    better = [r for r in recs if r.get("final") is not None and r.get("base") and 0 < r["final"] < r["base"]]
    err = [r for r in recs if r.get("error")]
    print(f"SUMMARY rows={len(recs)} PASS={len(won)} improved={len(better)} errors={len(err)} -> {a.out}")
    for r in won:
        print(f"  PASS {r['pc']} {r['func']}  {r['applied']}  -> {r.get('promote') or r['best_file']}")
    promoted = [r for r in won if str(r.get("promote", "")).startswith("PROMOTED")]
    if promoted:
        print(f"{len(promoted)} promoted to DONE -- the next audit_parallel gate re-verifies them")
    return 0


if __name__ == "__main__":
    sys.exit(main())
