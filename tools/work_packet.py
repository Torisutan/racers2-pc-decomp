"""work_packet.py - deterministic WORK PACKETS for the agents (discoverer, raw-cleaner, sibling-finder,
byte-matcher): everything an agent would otherwise re-derive with tokens, gathered from the SQLite index, the
journal, the source tree and the raw-audit patterns. No LLM, no Ghidra; read-only except the packet file.

Built 04.12.2026 (user: "build agents for discovery / implementation / sibling finding ... and working packets").

  python tools/work_packet.py --tu src/minifigs/Minifigs.cpp --role raw        one packet
  python tools/work_packet.py --cpp "Minifigs.cpp" --role sibling              by compiland
  python tools/work_packet.py --queue 5 --role raw                             top-5 TUs of the raw-cleanup queue
  python tools/work_packet.py ... --stdout                                     print instead of writing

Roles: discover | raw (FLOOR-RAW rows, raw lines, address spellings, PS2 data/__sinit)  ·  sibling (unpaired PS2
functions, anchors, refuted pairs)  ·  match (IDENTIFIED rows with a usable sibling, last verdicts).
Packets go to scratch/packets/<role>/<name>.md (scratch: never exported, regenerate any time - they are a VIEW).
"""
import argparse, json, os, re, sqlite3, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DB = os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite")
JOURNAL = os.path.join(ROOT, "docs", "ai", "journal.jsonl")
OUT = os.path.join(ROOT, "scratch", "packets")
sys.path.insert(0, HERE)

ADDR_DECL = re.compile(r"//.*?\b(?:0x|DAT_)0*([4-7][0-9a-fA-F]{5})\b")
ADDR_NAME = re.compile(r"\b[A-Za-z_]\w*?([4-7][0-9a-f]{5})\b")      # g_obj5544b4, sStatic56f638, Helper_451800
DATA_LO = 0x52f000
OG_ANNOT = re.compile(r"\(OG 0x0*([0-9a-fA-F]{6})")
CAP = 40
# match keeps the verdict HISTORY: always join the latest row per pc (same as tools/state_doc.py)
LATEST = "(SELECT pc,verdict,skel_pct,reason,MAX(ts) FROM match GROUP BY pc)"


def con():
    return sqlite3.connect(f"file:{DB}?mode=ro", uri=True)


def q(c, sql, args=()):
    return c.execute(sql, args).fetchall()


def lr2(*args):
    r = subprocess.run([sys.executable, os.path.join(HERE, "lr2.py"), *args], capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    return (r.stdout + r.stderr).rstrip()


def compilands_for_tu(c, tu):
    cpps = [r[0] for r in q(c, "select cpp from compiland where src_path=?", (tu,))]
    for (owner,) in q(c, "select distinct owner from fn where src=?", (tu,)):
        m = re.search(r"\(([^()]+\.(?:cpp|c))\)\s*$", owner or "")
        if m and m.group(1) not in cpps:
            cpps.append(m.group(1))
    return cpps


def tu_for_cpp(c, cpp):
    r = q(c, "select src_path from compiland where cpp=?", (cpp,))
    if r and r[0][0]:
        return r[0][0]
    r = q(c, "select src, count(*) n from fn where owner like ? and src!='' group by src order by n desc limit 1",
          (f"%({cpp})%",))
    return r[0][0] if r else None


def raw_queue(c, n):
    return [r[0] for r in q(c,
        "select f.src, count(*) from fn f join %s m on m.pc=f.pc "
        "where m.verdict='FLOOR-RAW' and f.state='IDENTIFIED' and f.golden is not null and f.golden!='' "
        "group by f.src order by 2 desc limit ?" % LATEST, (n,))]


def open_items(needles):
    import journal
    items = {e.get("id"): (e.get("ts", "")[:10], e.get("text", "")) for e in journal.open_items(journal.entries())}
    needles = [n.lower() for n in needles if n]
    return [(i, ts, t) for i, (ts, t) in items.items() if any(n in (i + " " + t).lower() for n in needles)]


def raw_lines(text, src_rel):
    """(line_no, kind, text) for every raw construct in the TU, using the ratchet's and rematch_rows' own patterns."""
    import audit_no_asm_raw as A
    import rematch_rows as RR
    out = []
    for i, line in enumerate(A.strip_comments(text).split("\n"), 1):
        kinds = [k for k, rx in A.PATTERNS.items()
                 if rx.search(line) and not (k == "CHARARITH" and A.PATTERNS["OFFSET"].search(line))]
        if RR.VPTR_STORE.search(line):
            kinds.append("VPTR-STORE")
        if RR.IMG_LIT.search(line) and not kinds:
            kinds.append("ADDR-LIT")
        if kinds:
            out.append((i, ",".join(kinds), line.strip()[:110]))
    return out


def enclosing_row(text, line_no, rows_by_pc):
    """Nearest `(OG 0x...` annotation at or above line_no that names a row of this TU."""
    lines = text.split("\n")[:line_no]
    for l in reversed(lines):
        for m in OG_ANNOT.finditer(l):
            pc = int(m.group(1), 16)
            if pc in rows_by_pc:
                return pc
    return None


def address_spellings(c, text, tu):
    """Every image address the TU claims (decl comments + address-suffixed names) and how the REST of the tree spells it."""
    addrs = {}
    for l in text.split("\n"):
        code = l.split("//", 1)[0]
        if not code.strip() or code.lstrip().startswith("#include"):
            continue          # prose-only comment lines cite code addresses everywhere: not identity claims
        for rx, part in ((ADDR_DECL, l), (ADDR_NAME, code)):
            for m in rx.finditer(part):
                a = int(m.group(1), 16)
                if DATA_LO <= a < 0x800000:      # data objects/vtables only (.text ends below 0x52f000)
                    addrs.setdefault(a, l.strip()[:100])
    globs = q(c, "select addr, size, name from pc_global where size is not null and size>4 order by addr")
    res = []
    for a, here in sorted(addrs.items()):
        inside = ""
        for ga, gs, gn in globs:
            if ga < a < ga + (gs or 0):
                inside = f"= {gn} + 0x{a - ga:x}"
                break
            if ga > a:
                break
        try:
            g = subprocess.run(["git", "grep", "-n", "-i", "-I", "--no-index", "-e", f"{a:x}", "--", "src", "include"],
                               cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
        except OSError:
            g = ""
        others = [l for l in g.splitlines() if not l.replace("\\", "/").startswith(tu) and "/goldens/" not in l]
        res.append((a, here, inside, others[:6], len(others)))
    return res


def ps2_data(c, cpps):
    rows = []
    for cpp in cpps:
        rows += q(c, "select printf('0x%08x',addr), size, section, kind, name, owner from ps2_symbol "
                     "where owner=? and kind not in ('func','literal') order by addr", (cpp,))
    return rows


def packet(c, role, tu=None, cpp=None):
    if cpp and not tu:
        tu = tu_for_cpp(c, cpp)
    cpps = ([cpp] if cpp else []) + [x for x in (compilands_for_tu(c, tu) if tu else []) if x != cpp]
    name = os.path.splitext(os.path.basename(tu or cpp))[0]
    L = [f"# {role} packet: `{tu or '-'}`  (compiland(s): {', '.join(cpps) or '-'})",
         "<!-- GENERATED by tools/work_packet.py - a view; regenerate, do not edit -->", ""]
    for cp in cpps:
        r = q(c, "select printf('0x%08x',pc_lo), printf('0x%08x',pc_hi), ps2_nfunc, ps2_ndata, status from compiland "
                 "where cpp=?", (cp,))
        if r:
            L.append(f"- `{cp}`: PC span {r[0][0]}..{r[0][1]} · PS2 funcs {r[0][2]} · PS2 data {r[0][3]} · status {r[0][4]}")
    cl = q(c, "select target, agent, purpose, expires from claim where target like ? or target like ? or target='build'",
           (f"%{name}%", f"%{os.path.basename(tu or '')}%"))
    L.append("- claims: " + ("; ".join(f"{t} by {a} ({p}) until {e}" for t, a, p, e in cl) if cl else "none"))
    disc = [os.path.relpath(os.path.join(dp, f), ROOT).replace("\\", "/")
            for dp, _, fs in os.walk(os.path.join(ROOT, "docs", "ai", "discovery")) for f in fs if f == f"{name}.md"]
    L.append("- discovery packet: " + (", ".join(f"`{d}`" for d in disc) if disc else "none yet"))
    oi = open_items([name] + [os.path.splitext(x)[0] for x in cpps])
    L += ["", f"## Open journal items mentioning it ({len(oi)})"] + [f"- **{i}** ({ts}): {t}" for i, ts, t in oi[:12]]

    if role in ("raw", "discover", "match") and tu:
        rows = q(c, ("select printf('0x%08x',f.pc), f.pc, f.size, f.state, coalesce(m.verdict,'-'), "
                    "case when coalesce(f.ps2,0)=0 then '-' else printf('0x%08x',f.ps2) end, coalesce(f.ps2_name,''), "
                    "(select x.json from fn_field x where x.key=f.key and x.field='obj_label'), "
                    "case when f.golden is null or f.golden='' then 'no' else 'yes' end, coalesce(m.skel_pct,''), "
                    "coalesce(m.reason,'') "
                    "from fn f left join LATEST m on m.pc=f.pc where f.src=? order by f.pc").replace("LATEST", LATEST), (tu,))
        want = {"raw": ("FLOOR-RAW", "FLOOR-NEEDS-ASM"), "discover": ("FLOOR-RAW", "FLOOR-NEEDS-ASM")}.get(role)
        if role == "match":
            sel = [r for r in rows if r[3] == "IDENTIFIED" and r[4] != "FLOOR-RAW"]
        else:
            sel = [r for r in rows if r[4] in want and r[3] != "DONE"]
        L += ["", f"## Rows ({len(sel)} of {len(rows)} in TU)",
              "| pc | size | state | verdict | ps2 twin | label | golden | skel |", "|---|---:|---|---|---|---|---|---:|"]
        for r in sel[:CAP]:
            lab = json.loads(r[7]) if r[7] else ""
            L.append(f"| {r[0]} | 0x{r[2] or 0:x} | {r[3]} | {r[4]} | {r[5]} {r[6][:40]} | `{lab[:60]}` | {r[8]} | {r[9]} |")
        # 08.12.2026: rows another decomp already byte-matches (tools/import_ext_ref.py). Reference only.
        ext = q(c, "select printf('0x%08x',f.pc), x.json from fn f join fn_field x on x.key=f.key and x.field='ext_ref' "
                   "where f.src=? order by f.pc", (tu,))
        sel_pc = {r[0] for r in sel}
        ext = [(a, json.loads(j)) for a, j in ext if a in sel_pc]
        if ext:
            L += ["", f"## External reference ({len(ext)}): matched in another decomp - READ ONLY",
                  "Use for layout/behaviour only. That code is LGPL-3.0 and not dev-form (hand vptr stores, "
                  "__fastcall dispatch tables, DecompThiscall): never copy it; write the real-class form and prove it."]
            L += [f"- {a}: {v}" for a, v in ext[:CAP]]
        text = open(os.path.join(ROOT, tu), encoding="latin-1").read()
        if role in ("raw", "discover"):
            rl = raw_lines(text, tu)
            by_pc = {r[1]: r for r in rows}
            sel_pc = {r[1] for r in sel}
            L += ["", f"## Raw lines in the TU ({len(rl)}; `*` = inside a FLOOR row's definition)"]
            for ln, k, t in rl[:80]:
                pc = enclosing_row(text, ln, by_pc)
                mark = "*" if pc in sel_pc else " "
                L.append(f"- {mark} L{ln} [{k}] {('0x%08x ' % pc) if pc else ''}`{t}`")
            sp = address_spellings(c, text, tu)
            L += ["", f"## Image addresses this TU claims ({len(sp)}) - other spellings in the tree"]
            for a, here, inside, others, n in sp[:CAP]:
                L.append(f"- **0x{a:08x}** {inside}  here: `{here}`" + (f"  · {n} other ref(s):" if n else ""))
                L += [f"    - `{o[:150]}`" for o in others]
        d = ps2_data(c, cpps)
        sinit = [x for x in d if x[4].startswith("__sinit")]
        L += ["", f"## PS2 data symbols of the compiland(s) ({len(d)}) - sizes are identity leads",
              "| addr | size | section | kind | name |", "|---|---:|---|---|---|"]
        L += [f"| {a} | 0x{s:x} | {sec} | {k} | {n} |" for a, s, sec, k, n, _ in d[:60]]
        if sinit:
            L.append(f"\n`{sinit[0][4]}` exists at {sinit[0][0]}: decompile it (program SLES_504.43) - it shows every "
                     "file-scope object's ctor/dtor. PC side: `_$E<n>` init/atexit clusters.")
    if role in ("sibling", "match"):
        for cp in cpps[:2]:
            L += ["", f"## `lr2 gaps {cp}` (unpaired PS2 functions)", "```", lr2("gaps", cp, "-n", "40"), "```",
                  f"## `lr2 sib --cpp {cp}` (anchors)", "```", lr2("sib", "--cpp", cp, "-n", "60"), "```"]
            ref = q(c, "select printf('0x%08x',pc), printf('0x%08x',ps2), ps2_name, substr(evidence,1,80) from sibling "
                       "where owner=? and confidence='refuted' limit 20", (cp,))
            if ref:
                L += ["", "## Refuted pairs (never re-propose)"] + [f"- {a} / {b} {n}: {e}" for a, b, n, e in ref]
    L += ["", "## Next step for the agent",
          {"discover": "Identify each raw line / address above (methods: .claude/agents/discoverer.md §3); write "
                       f"docs/ai/discovery/{name}.md.",
           "raw": f"De-raw the `*` lines, then `python tools/rematch_rows.py --src {tu} -j 4 --promote` "
                  "(procedure: .claude/agents/raw-cleaner.md).",
           "sibling": "Pair the unpaired PS2 functions with >=1 strong or >=2 medium signals (`lr2 sib-add`); "
                      "procedure: .claude/agents/sibling-finder.md.",
           "match": "Byte-match the rows above with a legacy/confirmed sibling; procedure: .claude/agents/byte-matcher.md."}[role]]
    return name, "\n".join(L) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tu")
    ap.add_argument("--cpp")
    ap.add_argument("--queue", type=int, help="top N TUs of the raw-cleanup queue")
    ap.add_argument("--role", default="raw", choices=["discover", "raw", "sibling", "match"])
    ap.add_argument("--stdout", action="store_true")
    a = ap.parse_args()
    c = con()
    targets = [(t, None) for t in raw_queue(c, a.queue)] if a.queue else [(a.tu.replace("\\", "/") if a.tu else None, a.cpp)]
    if not any(t or p for t, p in targets):
        ap.error("give --tu, --cpp or --queue")
    for tu, cpp in targets:
        # A src/ path given to --cpp is a TU, not a PS2 compiland name ("Explosion Manager.cpp"): treat it as
        # --tu instead of resolving nothing and writing an empty packet (04.12.2026).
        if cpp and not tu and ("/" in cpp.replace("\\", "/") or os.path.exists(os.path.join(ROOT, cpp))):
            tu, cpp = cpp.replace("\\", "/"), None
        if tu and not os.path.exists(os.path.join(ROOT, tu)):
            print(f"no such TU: {tu}")
            return 1
        if cpp and not tu and not tu_for_cpp(c, cpp):
            print(f"unknown compiland: {cpp!r} (PS2 name, e.g. \"Explosion Manager.cpp\"; for a src/ path use --tu)")
            return 1
        name, text = packet(c, a.role, tu, cpp)
        if a.stdout:
            sys.stdout.buffer.write(text.encode("utf-8"))
            continue
        d = os.path.join(OUT, a.role)
        os.makedirs(d, exist_ok=True)
        p = os.path.join(d, f"{name}.md")
        open(p, "w", encoding="utf-8").write(text)
        print(f"packet: {os.path.relpath(p, ROOT)}  ({text.count(chr(10))} lines)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
