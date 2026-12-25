"""render_readme.py -- render the README "Progress" section from the PUBLISHED ledger dumps.

One renderer, two callers, identical output (user 06.12.2026: the README must be regenerated after every push
to the public repo, automatically):
  * tools/publish_mirror.py builds the mirror README with it before each local publish;
  * the public repo's GitHub Action (.github/workflows/readme.yml, from tools/mirror_templates/) runs it on
    every push to main and commits README.md if it changed -- so a push that did not go through
    publish_mirror (a collaborator, a manual push) still ends with a current README.

Inputs are ONLY files the mirror carries (stdlib only, no SQLite -- the DB is never published):
  docs/evidence/_db/dump/{fn,pc_func,sibling}.jsonl   the ledger tables (first line = column names)
  docs/evidence/_audit/no_asm_raw_baseline.json       raw-construct ratchet counts
  docs/evidence/_audit/readme_facts.json              what the mirror cannot derive: the PS2 function total
                                                      (the LR2.MAP symbol table is never published), the last
                                                      gate result (it lives in the private journal) and the
                                                      generation date -- written by publish_mirror.py

The section sits between <!-- STATUS:BEGIN --> and <!-- STATUS:END --> in README.md (a template's bare
<!-- STATUS --> is expanded into that pair).

  python tools/render_readme.py --in-place           re-render README.md in the current tree (CI)
  python tools/render_readme.py --root <dir> --check exit 1 if README.md is out of date
"""
import argparse
import json
import os
import sys

BEGIN, END, BARE = "<!-- STATUS:BEGIN -->", "<!-- STATUS:END -->", "<!-- STATUS -->"
DUMP = os.path.join("docs", "evidence", "_db", "dump")
RAW_BASELINE = os.path.join("docs", "evidence", "_audit", "no_asm_raw_baseline.json")
FACTS = os.path.join("docs", "evidence", "_audit", "readme_facts.json")


def rows(root, table):
    """Yield one dict per row of a dump table (line 1 = column names, then one JSON list per row)."""
    with open(os.path.join(root, DUMP, table + ".jsonl"), encoding="utf-8") as fh:
        cols = None
        for line in fh:
            line = line.strip()
            if not line:
                continue
            v = json.loads(line)
            if cols is None:
                cols = v
                continue
            yield dict(zip(cols, v))


def _bar(frac, width=30):
    n = int(round(frac * width))
    return "`" + "#" * n + "." * (width - n) + "`"


def pct(a, b):
    return f"{100.0 * a / b:.1f} %" if b else "-"


def _num(v):
    return int(v, 0) if isinstance(v, str) else v


# Pieces the compiler makes by itself, with nothing of their own to write; checked one by one against the exe 25.12.2026.
# Owner 25.12.2026: they do not count as "not yet written". One that becomes a finished row counts as before.
GENERATED = frozenset(
    [0x403430, 0x403440]                       # start-up jump and initialiser of a header constant (2 * pi)
    + list(range(0x4e5d90, 0x4e5e70, 0x10))    # 14 empty exit functions (one ret) of local static objects, passed to atexit
    + list(range(0x4f8e20, 0x4f8f20, 0x10)))   # 8 start-up jumps and 8 empty initialisers


def game_functions(root):
    """{pc: size} of the game's own functions. A function inside a VENDORED block (one ledger row covers a whole
    static library: LIBCMT, D3DX8, strmbase, ogg/vorbis) is library code, not unwritten game code. The ledger's size
    wins over Ghidra's, and a finished row that Ghidra has no function for still counts.
    Owner go 23.12.2026 on journal library-in-total."""
    ghidra = {_num(r["addr"]): r.get("size") or 0 for r in rows(root, "pc_func")}
    fn = {_num(r["pc"]): r for r in rows(root, "fn") if r.get("pc") is not None}
    blocks = [(a, a + (r.get("size") or 0)) for a, r in fn.items() if r.get("state") == "VENDORED"]
    own = {a for a in ghidra if not any(lo <= a < hi for lo, hi in blocks) and fn.get(a, {}).get("state") != "VENDORED"}
    done = {a: a + (r.get("size") or 0) for a, r in fn.items() if r.get("state") in ("DONE", "REIMPLEMENTED")}
    own = (own - GENERATED) | set(done)
    # a Ghidra start without a ledger row in the middle of a finished or written function is a piece of it, not a second
    # function (0x49a1c0 in DoRenderSample 0x499d30)
    ends = dict(done)
    ends.update((a, a + (r.get("size") or 0)) for a, r in fn.items() if r.get("src") and r.get("state") != "VENDORED")
    inside, end, done_end = set(), 0, 0
    for a in sorted(own):
        if a < end and a not in done and (a not in fn or a < done_end):
            inside.add(a)
        end = max(end, ends.get(a, 0))
        done_end = max(done_end, done.get(a, 0))
    own -= inside
    return {a: (fn.get(a, {}).get("size") or ghidra.get(a) or 0) for a in own}


def render_status(root, facts):
    by, tus = {}, {}
    wr_n = wr_b = 0
    for r in rows(root, "fn"):
        st, size, src = r.get("state"), r.get("size") or 0, r.get("src") or ""
        n, b = by.get(st, (0, 0))
        by[st] = (n + 1, b + size)
        if src and st not in ("DONE", "REIMPLEMENTED", "VENDORED"):
            wr_n, wr_b = wr_n + 1, wr_b + size
        if src and st != "VENDORED":
            t = tus.setdefault(src, [0, 0, 0, 0])      # rows, done rows, bytes, done bytes
            t[0] += 1
            t[2] += size
            if st == "DONE":
                t[1] += 1
                t[3] += size

    paired = set()
    for r in rows(root, "sibling"):
        if r.get("kind") == "func" and r.get("confidence") in ("confirmed", "legacy") and r.get("ps2") is not None:
            paired.add(r["ps2"])

    vend_n, vend_b = by.get("VENDORED", (0, 0))
    game = game_functions(root)
    gen = GENERATED - set(game)
    game_n, game_b = len(game), sum(game.values())
    done_n, done_b = by.get("DONE", (0, 0))
    reimpl_n, reimpl_b = by.get("REIMPLEMENTED", (0, 0))
    rest_n, rest_b = game_n - done_n - reimpl_n - wr_n, game_b - done_b - reimpl_b - wr_b

    raw = {"ASM": 0, "ADDR": 0, "OFFSET": 0}
    try:
        with open(os.path.join(root, RAW_BASELINE), encoding="utf-8") as fh:
            for c in json.load(fh)["counts"].values():
                for k, v in c.items():
                    raw[k] = raw.get(k, 0) + v
    except (OSError, ValueError, KeyError):
        pass

    ps2_tot = facts.get("ps2_funcs") or 0
    ps2_txt = (f"{len(paired):,} of {ps2_tot:,} ({pct(len(paired), ps2_tot)})" if ps2_tot
               else f"{len(paired):,}")

    L = ["## Progress",
         "",
         f"*Generated {facts.get('generated', '-')} from the project ledger by `tools/render_readme.py`.*",
         "",
         f"Byte-identical: **{pct(done_b, game_b)}** of game code bytes {_bar(done_b / game_b if game_b else 0)}  ",
         f"Byte-identical: **{pct(done_n, game_n)}** of game functions {_bar(done_n / game_n if game_n else 0)}",
         "",
         "| Stage | Functions | Code bytes |",
         "|---|---:|---:|",
         f"| Byte-identical with the original | {done_n:,} ({pct(done_n, game_n)}) | {done_b:,} ({pct(done_b, game_b)}) |",
         f"| Reimplemented, accepted near-match | {reimpl_n:,} | {reimpl_b:,} |",
         f"| Written, not yet byte-identical | {wr_n:,} | {wr_b:,} |",
         f"| Not yet written | {rest_n:,} | {rest_b:,} |",
         f"| **Game code total** | **{game_n:,}** | **{game_b:,}** |",
         "",
         f"Excluded from the totals: {vend_n} blocks of statically linked library code ({vend_b:,} bytes: C runtime, "
         f"third-party SDKs), which are not reimplemented, and {len(gen)} pieces of start-up and exit code that the "
         f"compiler generates by itself.",
         "",
         f"- Last full byte-accuracy gate: {facts.get('gate', 'n/a')}",
         f"- Remaining raw constructs to remove (inline asm / hard-coded addresses / raw offsets): "
         f"{raw['ASM']} / {raw['ADDR']} / {raw['OFFSET']:,}",
         f"- PS2 functions paired with their PC counterpart: {ps2_txt}",
         "",
         "<details><summary>Per source file</summary>",
         "",
         "| Source file | Functions byte-identical | Bytes byte-identical |",
         "|---|---:|---:|"]
    for src in sorted(tus):
        n, d, b, db = tus[src]
        L.append(f"| `{src}` | {d}/{n} | {pct(db, b)} |")
    L += ["", "</details>"]
    return "\n".join(L)


def load_facts(root):
    try:
        with open(os.path.join(root, FACTS), encoding="utf-8") as fh:
            return json.load(fh)
    except (OSError, ValueError):
        return {}


def apply(readme, section):
    """Put `section` between the markers (expanding a template's bare marker)."""
    block = f"{BEGIN}\n{section}\n{END}"
    if BEGIN in readme and END in readme:
        a = readme.index(BEGIN)
        b = readme.index(END, a) + len(END)
        return readme[:a] + block + readme[b:]
    if BARE in readme:
        return readme.replace(BARE, block)
    raise ValueError("README has no status markers (<!-- STATUS --> or STATUS:BEGIN/END)")


def render(root, template_text, facts=None):
    return apply(template_text, render_status(root, load_facts(root) if facts is None else facts))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=".", help="tree holding docs/evidence/... and README.md (default: cwd)")
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--in-place", action="store_true", help="rewrite README.md")
    g.add_argument("--check", action="store_true", help="exit 1 if README.md is out of date")
    a = ap.parse_args()
    path = os.path.join(a.root, "README.md")
    with open(path, encoding="utf-8") as fh:
        old = fh.read()
    new = render(a.root, old)
    if a.check:
        print("render_readme: " + ("up to date" if new == old else "OUT OF DATE"))
        return 0 if new == old else 1
    if new != old:
        with open(path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(new)
    print("render_readme: " + ("README.md updated" if new != old else "README.md already current"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
