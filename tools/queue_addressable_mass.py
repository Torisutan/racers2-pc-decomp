#!/usr/bin/env python
"""Where is the remaining byte mass, and what is actually untargeted by the queue?

Read-only. It writes nothing. It exists because a coordinator cycle published a wrong
population figure: the exclusion test was "does any 6-hex token of this address appear anywhere in
ops_queue.json", which matched PS2 addresses and UNRELATED PC addresses sitting in prose, so whole
populations silently disappeared. Coverage here is deliberately NARROW and mechanical:

  COVERED  = some queue item whose `addr` field resolves to this address, OR whose `id` contains
             this address as an 8-hex token.  A mention in prose (a caller address in a note, a PS2
             twin that happens to collide) is NOT coverage -- that was the bug.

Statuses that count as coverage are every non-declined item: an `open`, `claimed`, `done` or
`blocked` item means the queue already points at that address. `declined` does NOT, because a
declined item is an explicit decision that was already refuted several times over.

Bands and masses are reported over NON-DATA rows only: anything starting past .text end is data,
not function work (see --text-end).
"""
import argparse, hashlib, io, json, os, re, sys

DEFAULT_STATUS = os.path.join("docs", "evidence", "_audit", "status.json")
DEFAULT_QUEUE = os.path.join("docs", "evidence", "_audit", "ops_queue.json")
TEXT_END_DEFAULT = 0x0052EA08
VENDOR_MARKERS = ("vendored", "sdk", "third-party", "static libc", "ours --")
BANDS = (("<=0xff", 0, 0x100), ("0x100-0x2ff", 0x100, 0x300), ("0x300-0x5ff", 0x300, 0x600),
         ("0x600-0x7ff", 0x600, 0x800), ("0x800-0xfff", 0x800, 0x1000), ("0x1000+", 0x1000, 1 << 60))

HEX_TOK = re.compile(r"00[0-9a-f]{6}")


def norm_addr(text):
    """Normalise a row key, a pc_addr, or an --addr field to a 6-8 hex digit lower string.

    Row keys are NOT uniform: some are `0x0040c460`, some bare `0040c460`. Parsing them with two
    different parsers is how a size table and an overlap axis disagree, so there is exactly one.
    """
    if text is None:
        return None
    m = re.search(r"([0-9a-f]{6,8})$", str(text).strip().lower().replace("0x", ""))
    return m.group(1).rjust(8, "0") if m else None


def parse_size(text):
    """pc_size / og_size are STRINGS in status.json, hex with a 0x prefix. Never int(x) them raw."""
    try:
        return int(str(text or "0"), 16)
    except ValueError:
        return None


def load_status(path):
    raw = open(path, "rb").read()
    st = json.loads(raw.decode("utf-8-sig"))
    return st.get("functions") or {}


def load_items(path):
    q = json.loads(io.open(path, encoding="utf-8-sig").read())
    return q["items"] if isinstance(q, dict) and "items" in q else (q if isinstance(q, list) else [])


def coverage(items, statuses=("open", "claimed", "done", "blocked")):
    """address -> list of "id:status" for items that MECHANICALLY target that address."""
    cov = {}
    for it in items:
        if it.get("status") not in statuses:
            continue
        iid = it.get("id") or ""
        hits = set()
        a = norm_addr(it.get("addr"))
        if a:
            hits.add(a)
        for tok in HEX_TOK.findall(iid.lower()):
            hits.add(norm_addr(tok))
        for a in hits:
            if a:
                cov.setdefault(a, []).append("%s:%s" % (iid, it.get("status")))
    return cov


DEF_CACHE = {}


def definition_state(src_path, name):
    """Does the named src file ACTUALLY contain a definition of this function?

    A non-empty `src` field is NOT proof. Measured 2026-10-19: rows exist whose `src` names a real
    TU in which the function is never defined, and a whole-cluster check found five such rows whose
    method appears NOWHERE under src/ or include/. Treating `src != ""` as "code exists and does not
    match yet" therefore inflated the single biggest dispatch claim in the project. Returns
    "DEFINED", "ABSENT" (file exists, no definition) or "NOFILE".
    """
    if not src_path:
        return "NOFILE"
    if not os.path.exists(src_path):
        return "NOFILE"
    key = (src_path, name or "")
    if key in DEF_CACHE:
        return DEF_CACHE[key]
    try:
        text = io.open(src_path, encoding="utf-8-sig", errors="replace").read()
    except OSError:
        DEF_CACHE[key] = "NOFILE"
        return "NOFILE"
    base = (name or "").split("(")[0].strip()
    qual = base.split("::")[-1].strip()
    if not qual:
        state = "ABSENT"
    else:
        # A definition is a qualified `Class::Method` (or bare function) at the start of a line,
        # followed by its argument list. A call site never looks like this.
        # Optional leading return type, then the name, then an argument list that does not end in ';'
        # (a declaration is not a definition). A signature split across lines reads as ABSENT, which
        # UNDER-states the already-implemented class -- the conservative direction.
        typ = r"(?:[A-Za-z_][A-Za-z0-9_:<>,*&]*\s+)?"
        qualified = re.compile(r"^\s*" + typ + r"[A-Za-z_][A-Za-z0-9_]*::" + re.escape(qual) + r"\s*\([^;]*$", re.M)
        pat = re.compile(r"^\s*" + typ + re.escape(qual) + r"\s*\([^;]*$", re.M)
        if qualified.search(text) or (qual == base and pat.search(text)):
            state = "DEFINED"
        else:
            state = "ABSENT"
    DEF_CACHE[key] = state
    return state


def classify(rows, cov, text_end):
    out = []
    for k, v in rows.items():
        if not isinstance(v, dict):
            continue
        a = norm_addr(v.get("pc_addr") or k)
        if not a:
            continue
        sz = parse_size(v.get("pc_size"))
        if sz is None:
            continue
        if int(a, 16) > text_end:
            continue
        if v.get("golden") or v.get("alias_goldens"):
            continue
        nm = (v.get("ps2_name") or "").strip()
        own = (v.get("owner") or "").strip()
        src = (v.get("src") or "").strip()
        blob = (nm + " " + own).lower()
        out.append({
            "addr": "0x" + a, "hex": a, "size": sz, "name": nm, "owner": own, "src": src,
            "state": v.get("state") or "",
            "vendored": any(b in blob for b in VENDOR_MARKERS),
            "named": bool(nm and own),
            "covered": a in cov,
            "cov_by": cov.get(a, []),
            # PINNED = every queue item that targets this address is BLOCKED, so the row is NOT
            # dispatchable and will not become dispatchable until somebody declines that item.
            # This is the trap that silently parked 64 rows / 12,087 B behind 8 superseded batch
            # rows (hk-decline-8-blocked-grabbag-rows-pinning-64-rows-12087b): blocking a row to
            # "retire" it keeps its addresses counted as targeted forever.
            "pinned": bool(cov.get(a)) and all(str(s).endswith(":blocked") for s in cov.get(a, [])),
            "def_state": definition_state(src, nm),
        })
    return out


def band_table(rows):
    agg = {b[0]: [0, 0] for b in BANDS}
    for r in rows:
        for label, lo, hi in BANDS:
            if lo <= r["size"] < hi:
                agg[label][0] += 1
                agg[label][1] += r["size"]
                break
    return agg


def report(rows, cov):
    lines = []
    a = lambda s: lines.append(s)
    a("NON-DATA ROWS WITH NO GOLDEN: %d rows / %d bytes" % (len(rows), sum(r["size"] for r in rows)))
    a("")
    a("%-14s %6s %12s" % ("band", "rows", "bytes"))
    for label, n, b in [(k, v[0], v[1]) for k, v in band_table(rows).items()]:
        a("%-14s %6d %12d" % (label, n, b))
    groups = [
        ("VENDORED / SDK (never queue as game evidence) ", lambda r: r["vendored"]),
        ("src named AND the definition IS in that file  ", lambda r: not r["vendored"] and bool(r["src"]) and r["def_state"] == "DEFINED"),
        ("src named but the definition is ABSENT        ", lambda r: not r["vendored"] and bool(r["src"]) and r["def_state"] == "ABSENT"),
        ("src named but the FILE does not exist         ", lambda r: not r["vendored"] and bool(r["src"]) and r["def_state"] == "NOFILE"),
        ("no src, NOT named                             ", lambda r: not r["vendored"] and not r["src"] and not r["named"]),
        ("no src, named+owner                           ", lambda r: not r["vendored"] and not r["src"] and r["named"]),
    ]
    a("")
    for label, pred in groups:
        g = [r for r in rows if pred(r)]
        u = [r for r in g if not r["covered"]]
        a("%s: %5d rows / %8d bytes  -> untargeted by the queue: %5d rows / %8d bytes"
          % (label, len(g), sum(r["size"] for r in g), len(u), sum(r["size"] for r in u)))
    pinned = [r for r in rows if r.get("pinned")]
    a("")
    a("PINNED  targeted ONLY by blocked item(s), so NOTHING can dispatch them: %d rows / %d bytes"
      % (len(pinned), sum(r["size"] for r in pinned)))
    a("        blocking a superseded row does NOT retire it -- coverage() counts blocked as")
    a("        targeted, so those addresses stay parked until the row is DECLINED. Offenders:")
    who = {}
    for r in pinned:
        for s in r["cov_by"]:
            who.setdefault(str(s).split(":")[0], []).append(r["size"])
    for iid, sizes in sorted(who.items(), key=lambda kv: -sum(kv[1]))[:8]:
        a("        %-56s %3d rows / %7d bytes" % (iid[:56], len(sizes), sum(sizes)))
    return lines


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--status", default=DEFAULT_STATUS)
    ap.add_argument("--queue", default=DEFAULT_QUEUE)
    ap.add_argument("--text-end", type=lambda x: int(x, 16), default=TEXT_END_DEFAULT)
    ap.add_argument("--min-size", type=lambda x: int(x, 16), default=0x300)
    ap.add_argument("--limit", type=int, default=20)
    ap.add_argument("--emit-ids", action="store_true",
                    help="print proposed <kind>-<addr>-<method> ids for the selected --class")
    ap.add_argument("--class", dest="class_", choices=["dispatchable", "defined"], default="dispatchable",
                    help="dispatchable = no src body yet (feed an evidence run). defined = the body is "
                         "ALREADY WRITTEN but never measured, no golden (feed the build lock: measure, "
                         "gate, bless-if-clean, or name the floor). This is the cheapest remaining byte "
                         "mass and it was previously unemittable.")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args(argv)
    if a.selftest:
        return selftest()

    rows = classify(load_status(a.status), coverage(load_items(a.queue)), a.text_end)
    for line in report(rows, None):
        print(line)
    if a.class_ == "defined":
        pred = lambda r: (not r["vendored"] and bool(r["src"]) and r["def_state"] == "DEFINED"
                          and not r["covered"] and r["size"] >= a.min_size)
        id_kind = "byte-retry"
        blurb = ("BYTE-RETRY NOW (definition ALREADY EXISTS in the named src file, so the body is "
                 "written but NEVER MEASURED -- no golden): game source, >= 0x%x, untargeted")
    else:
        pred = lambda r: (not r["vendored"] and not r["src"] and r["named"]
                          and not r["covered"] and r["size"] >= a.min_size)
        id_kind = "evidence"
        blurb = ("DISPATCHABLE NOW (game source, named+owner, no src body, no golden, >= 0x%x, "
                 "untargeted)")
    pool = sorted([r for r in rows if pred(r)], key=lambda r: -r["size"])
    a_bytes = sum(r["size"] for r in pool)
    print("")
    print((blurb % a.min_size) + ": %d rows / %d bytes" % (len(pool), a_bytes))
    for r in pool[:a.limit]:
        method = r["name"].split("(")[0].split("::")[-1].strip()
        print("  %s 0x%08x | %s | %s" % (r["addr"], r["size"], method, r["owner"]))
        if a.emit_ids:
            slug = re.sub(r"[^a-z0-9]+", "-", method.lower()).strip("-")[:44]
            print("      id: %s-%s-%s" % (id_kind, r["hex"], slug))
    return 0


def selftest():
    """Pin the PREDICATE, not a count. Every arm mutates one thing and expects one named effect."""
    import tempfile
    fails = []
    rows = {
        "0x00400000": {"pc_addr": "0x00400000", "pc_size": "0x400", "ps2_name": "aFoo::Bar()", "owner": "Foo.cpp"},
        "00400100": {"pc_addr": "0x00400100", "pc_size": "0x200", "ps2_name": "aFoo::Baz()", "owner": "Foo.cpp"},
        "0x00400200": {"pc_addr": "0x00400200", "pc_size": "0x900", "ps2_name": "aFoo::Vend()",
                        "owner": "[VENDORED -- MSVC 6.0 CRT (static LIBC)]"},
        "0x00400300": {"pc_addr": "0x00400300", "pc_size": "0x400", "ps2_name": "aFoo::Done()", "owner": "Foo.cpp",
                        "golden": "g.txt"},
        "0x00400400": {"pc_addr": "0x00400400", "pc_size": "0x400", "ps2_name": "aFoo::Fold()", "owner": "Foo.cpp",
                        "alias_goldens": ["g2.txt"]},
        "0x0052FFFF": {"pc_addr": "0x0052FFFF", "pc_size": "0x400", "ps2_name": "aData::Thing()", "owner": "Data.cpp"},
        "0x00400500": {"pc_addr": "0x00400500", "pc_size": "0x400", "ps2_name": "aFoo::HasSrc()", "owner": "Foo.cpp",
                        "src": "src/foo.cpp"},
    }
    items = [
        {"id": "impl-00400000-afoo-bar", "status": "blocked", "addr": "0x00400000"},
        {"id": "hk-something", "status": "open", "notes": "mentions 0x00400100 as a CALLER only"},
        {"id": "evidence-00400100-afoo-baz", "status": "declined", "addr": "0x00400100"},
        {"id": "bm-0052ffff", "status": "open", "addr": "0x0052ffff"},
    ]
    cov = coverage(items)
    got = {r["addr"]: r for r in classify(rows, cov, TEXT_END_DEFAULT)}

    def chk(name, cond):
        if not cond:
            fails.append(name)

    chk("bare row key normalises to the same address as 0x-prefixed", "0x00400100" in got)
    chk("blocked item still COUNTS as coverage (an agent already owns that address)",
        got["0x00400000"]["covered"] is True)
    chk("PROSE mention is NOT coverage -- the defect this tool exists to stop",
        "0x00400100" in got and got["0x00400100"]["covered"] is False),
    chk("declined item is NOT coverage", got["0x00400100"]["covered"] is False)
    chk("targeted ONLY by a blocked item is PINNED", got["0x00400000"]["pinned"] is True)
    chk("an untargeted row is not pinned", got["0x00400500"]["pinned"] is False)
    cov3 = coverage(items + [{"id": "bm-00400000-open-twin", "status": "open", "addr": "0x00400000"}])
    got3 = {r["addr"]: r for r in classify(rows, cov3, TEXT_END_DEFAULT)}
    chk("one OPEN twin un-pins the row", got3["0x00400000"]["pinned"] is False)
    chk("and it still counts as covered", got3["0x00400000"]["covered"] is True)
    chk("vendored row is flagged", got["0x00400200"]["vendored"] is True)
    chk("golden row is dropped entirely", "0x00400300" not in got)
    chk("alias_goldens counts as a golden (ICF/COMDAT fold)", "0x00400400" not in got)
    chk("data row past .text end is dropped", "0x0052ffff" not in got and "0x0052FFFF" not in got)
    chk("hex-string sizes parse", got["0x00400000"]["size"] == 0x400)
    chk("has-src row is separable from no-src row", got["0x00400500"]["src"] == "src/foo.cpp")

    # Mutating one item must flip exactly one address's coverage and nothing else.
    cov2 = coverage(items + [{"id": "evidence-00400500-afoo-hassrc", "status": "open", "addr": "0x00400500"}])
    got2 = {r["addr"]: r for r in classify(rows, cov2, TEXT_END_DEFAULT)}
    flipped = [k for k in got if got[k]["covered"] != got2[k]["covered"]]
    chk("one added item flips exactly one address", flipped == ["0x00400500"])

    with tempfile.TemporaryDirectory() as td:
        real = os.path.join(td, "Real.cpp")
        io.open(real, "w", encoding="ascii").write(
            "#include \"Real.h\"\n\nint aFoo::Bar(int x)\n{\n    return x + 1;\n}\n\nvoid otherThing()\n{\n}\n")
        chk("a real definition in the named file is DEFINED", definition_state(real, "aFoo::Bar(int)") == "DEFINED")
        chk("a bare function is DEFINED", definition_state(real, "otherThing()") == "DEFINED")
        chk("a file that lacks the function is ABSENT, not DEFINED",
            definition_state(real, "aFoo::NeverThere()") == "ABSENT")
        chk("a missing file is NOFILE", definition_state(os.path.join(td, "Nope.cpp"), "aFoo::Bar()") == "NOFILE")
        chk("empty src field is NOFILE", definition_state("", "aFoo::Bar()") == "NOFILE")
        # A call site must not be mistaken for a definition.
        callsite = os.path.join(td, "Calls.cpp")
        io.open(callsite, "w", encoding="ascii").write("void f()\n{\n    int y = aFoo::Bar(3);\n    (void)y;\n}\n")
        chk("a CALL SITE is not a definition", definition_state(callsite, "aFoo::Bar(int)") == "ABSENT")

    print("SELFTEST " + ("FAIL " + repr(fails) if fails else "ALL ASSERTIONS HOLD"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
