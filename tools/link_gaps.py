#!/usr/bin/env python3
"""link_gaps.py - bucket the whole-tree link's unresolved symbols and attach PS2-map evidence.

`build_link.py --recursive --json` answers "how far is the tree from linking" as one number. This
answers "what KIND of work is that number, and which of it is oracle-attested" -- which is the only
form you can act on without inventing.

Every symbol lands in exactly one bucket:

  A  Base* forwarder   a per-TU declared-only alias for a base-class method (BaseShutDownObject,
                       BaseDtor, ...). NOT real code -- a device that let a fixture byte-match in
                       isolation. Fix = real inheritance, then the call resolves to the base.
  B  vtable extern     `extern int cX_vt` standing in for a vtable so the reloc got masked. NOT real
                       code. Fix = emit a real vtable (or a declared-only placeholder virtual).
  C  global / data     a global the fixture reads at a fixed OG address but nobody defines. Fix =
                       ONE definition in the LR2.MAP owner's header. Aliases (several names, one
                       address) collapse here too -- see --aliases.
  D  missing function  genuine unwritten code. Fix = reconstruct, or stub to get closure first.
  E  other             free / extern "C" / CRT-ish symbols that fit none of the above.

EVIDENCE: every symbol is joined to tools/ps2_symbols.json (the parsed LR2.MAP). A symbol the oracle
attests carries its owner .cpp, so bucket-D work can be driven TU-by-TU the way LR2.MAP defines TUs.
A symbol the oracle does NOT attest is flagged UNATTESTED -- a name this repo invented. Those must be
renamed or justified, NEVER stubbed: stubbing cements the invention.

  python tools/link_gaps.py                          # summary + evidence split
  python tools/link_gaps.py --bucket D --by-owner    # TU-ordered reconstruction worklist
  python tools/link_gaps.py --bucket A --list        # the self-inflicted backlog, symbol by symbol
  python tools/link_gaps.py --aliases                # globals sharing one OG address under >1 name
  python tools/link_gaps.py --run                    # re-link first, then report
"""
from __future__ import annotations
import argparse, collections, json, os, re, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV    # single source of truth for row states (stdlib-only)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LINK_JSON = os.path.join(ROOT, "docs", "evidence", "_audit", "link_gaps.json")
PS2_JSON = os.path.join(ROOT, "tools", "ps2_symbols.json")

BUCKETS = {
    "A": "Base* forwarder   (self-inflicted: replace with real inheritance)",
    "B": "vtable extern     (self-inflicted: emit a real vtable)",
    "C": "global / data     (define ONCE in the LR2.MAP owner)",
    "V": "known-OG-address  (declared-only member with a `// 0xADDR`: see the alias/impl split below)",
    "D": "missing function  (reconstruct, or stub for closure)",
    "E": 'other             (free / extern "C" / CRT-ish)',
}


def is_data(dec: str) -> bool:
    """MSVC decorates data as ?name@...@@3<type><cv>; functions carry a calling-convention letter."""
    return "@@3" in dec


def qual_name(undec: str):
    """Pull `Class::Method` out of the linker's undecorated text.

    The undecorated form is a full C++ declaration, e.g.
      public: void __thiscall cX::Y(struct sZ *)
      struct cSlizerRenderer * gSlizerRenderer
    Returns (cls, member) with cls None for a non-member.
    """
    s = undec.split("(")[0].strip()            # drop the parameter list
    s = re.sub(r"\b(public|protected|private|virtual|static|const|__thiscall|__cdecl|__stdcall|"
               r"__fastcall|class|struct|union|enum|unsigned|signed)\b", " ", s)
    s = s.replace("*", " ").replace("&", " ")
    tok = [t for t in s.split() if t]
    if not tok:
        return None, undec
    ident = tok[-1]
    if "::" in ident:
        cls, _, mem = ident.rpartition("::")
        return cls, mem
    return None, ident


def bucket_of(undec: str, dec: str):
    cls, mem = qual_name(undec)
    if re.search(r"(^|\b|_)v(f?)t(able)?\d*\b|_vt\d*$|__vt", mem or "") or "_vt" in (mem or ""):
        return "B"
    if cls and re.match(r"^Base[A-Z]", mem or ""):
        return "A"
    if is_data(dec):
        return "C"
    if cls:
        return "D"
    return "E"


def decl_addr_index():
    """Map 'Class::member' -> OG address, harvested from `// 0xADDR` comments on declarations.

    The fixture style declares a per-TU VIEW struct whose methods are declared-only stand-ins for a
    real function at a known OG address, e.g.
        struct cSlizerRenderer { void UnloadTexture(int,int); };   // 0x004c0ee0
    Those look like "missing functions" to the linker, but they are NOT unwritten code -- they are
    ALIASES. The fix is to point the call at the real class, not to reconstruct anything. Knowing
    which is which is the difference between a rename and a reconstruction, so it is worth the scan.
    """
    idx = {}
    struct_re = re.compile(r"\bstruct\s+(\w+)[^;{]*\{", re.M)
    memb_re = re.compile(r"(~?\w+)\s*\([^;{)]*\)\s*(?:const\s*)?;[^\n]*?//[^\n]*?(0x[0-9a-fA-F]{6,8})")
    for base in ("include", "src"):
        for root, dirs, files in os.walk(os.path.join(ROOT, base)):
            dirs[:] = [d for d in dirs if d != "goldens"]
            for f in files:
                if not f.endswith((".h", ".cpp")):
                    continue
                try:
                    txt = open(os.path.join(root, f), encoding="utf-8", errors="replace").read()
                except OSError:
                    continue
                for sm in struct_re.finditer(txt):
                    cls, start = sm.group(1), sm.end()
                    depth, i = 1, start
                    while i < len(txt) and depth:                     # find the struct's closing brace
                        depth += (txt[i] == "{") - (txt[i] == "}")
                        i += 1
                    for mm in memb_re.finditer(txt, start, i):
                        idx.setdefault(f"{cls}::{mm.group(1)}", mm.group(2).lower())
    return idx


def load_ps2():
    """name-index of the LR2.MAP oracle: 'Class::Method' -> record, and bare data name -> record."""
    if not os.path.exists(PS2_JSON):
        sys.exit(f"missing {PS2_JSON} -- run: python tools/parse_ps2_map.py")
    d = json.load(open(PS2_JSON, encoding="utf-8"))
    fns, data = {}, {}
    for r in d.get("functions", []):
        n = (r.get("name") or "").split("(")[0].strip()
        if n:
            fns.setdefault(n, r)
            if "::" in n:                       # also index the bare method for a looser check
                fns.setdefault(n.split("::")[-1] + "()", r)
    for r in d.get("data", []):
        n = (r.get("name") or "").strip()
        if n:
            data.setdefault(n, r)
    return fns, data


def attest(cls, mem, bucket, fns, data):
    """Return (owner, how) if the oracle attests this symbol, else (None, '')."""
    if bucket in ("C",):
        r = data.get(mem)
        if r:
            return r.get("owner"), "data"
        r = fns.get(mem)                        # a few 'globals' are really thunks
        return (r.get("owner"), "func") if r else (None, "")
    if cls:
        r = fns.get(f"{cls}::{mem}")
        if r:
            return r.get("owner"), "exact"
        # class attested at all? (method may simply be one the map does not list separately)
        for k, v in fns.items():
            if k.startswith(cls + "::"):
                return v.get("owner"), "class-only"
    r = fns.get(mem)
    return (r.get("owner"), "name") if r else (None, "")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--json-in", default=LINK_JSON, help="build_link --json output")
    ap.add_argument("--run", action="store_true", help="re-run the whole-tree link first")
    ap.add_argument("--inc", default=os.path.join(ROOT, "include"))
    ap.add_argument("--bucket", help="filter to one bucket letter (A/B/C/D/E)")
    ap.add_argument("--owner", help="filter to one LR2.MAP owner .cpp (substring, ci)")
    ap.add_argument("--by-owner", action="store_true", help="group by LR2.MAP owner, biggest first")
    ap.add_argument("--list", action="store_true", help="list every matching symbol")
    ap.add_argument("--unattested", action="store_true", help="only symbols the oracle does NOT attest")
    ap.add_argument("--aliases", action="store_true",
                    help="report src/ globals that share one OG address under different names")
    ap.add_argument("--limit", type=int, default=40)
    ap.add_argument("--json", metavar="PATH", help="write the bucketed+attested rows")
    a = ap.parse_args()

    if a.run:
        cmd = [sys.executable, os.path.join(ROOT, "tools", "build_link.py"),
               "--dir", os.path.join(ROOT, "src"), "--recursive", "--quiet",
               "--inc", os.path.abspath(a.inc), "--json", a.json_in]
        subprocess.run(cmd, cwd=ROOT)

    if a.aliases:
        return report_aliases(a)

    if not os.path.exists(a.json_in):
        sys.exit(f"missing {a.json_in} -- run with --run, or:\n"
                 f"  python tools/build_link.py --dir src --recursive --inc <abs include> "
                 f"--json {a.json_in}")
    link = json.load(open(a.json_in, encoding="utf-8"))
    if link.get("ok"):
        print("LINK OK -- symbol closure complete, nothing to bucket.")
        return 0
    fns, data = load_ps2()
    addrs = decl_addr_index()
    # status.json tells us whether that OG address is ALREADY implemented somewhere in src/. If it is,
    # the unresolved symbol is a second NAME for existing code (a rename). If it is not, the address is
    # merely known and the function still has to be written. Both look identical to the linker; only
    # this join separates them, and the distinction is the difference between an edit and a day's work.
    st = {}
    sp = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
    if os.path.exists(sp):
        for k, v in json.load(open(sp, encoding="utf-8")).get("functions", {}).items():
            st[k.lower()] = v
            st[LV.ledger_key(st, k) or k.lower()] = v

    rows = []
    for u in link["unresolved"]:
        undec, dec = u["undecorated"], u["decorated"]
        b = bucket_of(undec, dec)
        cls, mem = qual_name(undec)
        owner, how = attest(cls, mem, b, fns, data)
        og = addrs.get(f"{cls}::{mem}") if cls else None
        # A declared-only member carrying an OG address is not "unknown" work -- re-bucket so the
        # reconstruction worklist (D) is not inflated by it.
        sub = ""
        if b == "D" and og:
            b = "V"
            ent = st.get(int(og, 16))
            sub = ("vendor" if LV.is_vendor(ent)
                   else "alias" if (ent and ent.get("src")) else "impl")
        rows.append({"bucket": b, "sub": sub, "class": cls, "member": mem, "undecorated": undec,
                     "decorated": dec, "owner": owner, "evidence": how, "og_addr": og,
                     "refs": u["refs"], "nrefs": len(u["refs"])})

    if a.json:
        with open(a.json, "w", encoding="utf-8") as fh:
            json.dump(rows, fh, indent=1)
        print(f"wrote {a.json} ({len(rows)} rows)")

    sel = rows
    if a.bucket:
        sel = [r for r in sel if r["bucket"] == a.bucket.upper()]
    if a.owner:
        sel = [r for r in sel if (r["owner"] or "").lower().find(a.owner.lower()) >= 0]
    if a.unattested:
        sel = [r for r in sel if not r["owner"]]

    nrefs = sum(r["nrefs"] for r in rows)
    print(f"LINK CLOSURE -- {len(rows)} unresolved symbols ({nrefs} reference sites) "
          f"over {link.get('srcs', '?')} TUs\n")
    for k in sorted(BUCKETS):
        grp = [r for r in rows if r["bucket"] == k]
        if not grp:
            continue
        att = sum(1 for r in grp if r["owner"])
        print(f"  {k}  {len(grp):5d}  {BUCKETS[k]}")
        print(f"          attested {att} / oracle-UNATTESTED {len(grp) - att}")
        if k == "V":
            al = sum(1 for r in grp if r["sub"] == "alias")
            vd = sum(1 for r in grp if r["sub"] == "vendor")
            print(f"          -> {al} ALIAS (address already implemented in src/ = a rename) / "
                  f"{vd} VENDOR (rowed third-party bytes, NOT work) / "
                  f"{len(grp) - al - vd} address known but NOT yet implemented (real work)")
    print()

    if a.by_owner:
        by = collections.Counter(r["owner"] or "(UNATTESTED - invented name)" for r in sel)
        print(f"{'count':>6}  owner .cpp   [bucket {a.bucket or 'ALL'}]")
        for own, n in by.most_common(a.limit):
            print(f"{n:6d}  {own}")
        print(f"\n{len(by)} owners. Detailed: --owner \"<name>\" --list")
        return 0

    if a.list:
        for r in sel[:a.limit]:
            own = r["owner"] or "UNATTESTED"
            print(f"  [{r['bucket']}] {own:<28} {r['undecorated'][:96]}")
        if len(sel) > a.limit:
            print(f"  ... {len(sel) - a.limit} more (--limit)")
        return 0

    print("Next: --bucket D --by-owner   (TU-ordered reconstruction worklist)")
    print("      --bucket A --list      (the self-inflicted backlog)")
    print("      --unattested --list    (invented names -- rename or justify, NEVER stub)")
    return 0


def report_aliases(a) -> int:
    """Globals declared at the same OG address under different names, across src/ and include/.

    The fixture style let every TU invent its own name for one singleton, so the same address can
    carry several. Each extra name is an extra unresolvable symbol AND a hygiene defect.
    """
    pat = re.compile(r"//\s*(0x[0-9a-fA-F]{6,8})")
    # Capture the declared TYPE too. C++ data mangling ENCODES THE TYPE, so one name declared under two
    # types is TWO SYMBOLS -- grouping by name alone hid that (found 2026-07-30: g_controlInterface was
    # `cControlInterface *` in 3 TUs and `char *` in ObjectControl.cpp, reported as if already unified).
    # The address may be ANYWHERE in the trailing comment, not glued to `//`. Requiring `//` then immediately
    # the address hid three real defects (2026-07-30): 0x00554480's third name (`// pointer @0x00554480`), the
    # `const float g_pauseTimeEpsilon` third symbol on 0x0052f2f0, and a DUPLICATE DEFINITION of gpRenderer
    # (`// @0x00549dfc`). One `@` or one word before the number was enough to make a symbol invisible.
    # The address marker may be `0xNNNNNNNN` **or Ghidra's `DAT_NNNNNNNN` form** -- 29 declarations in this
    # tree carry ONLY the DAT_ form and were invisible (found 2026-07-30 iter 13, via
    # `extern cMenuMgrView *gMenuMgr;  // DAT_005544a8`, a 5th name on an address being collapsed in that very
    # iteration). That is the 7th distinct way this report has under-counted; see the header comment.
    decl = re.compile(r"\bextern\s+(?:\"C\"\s+)?([^;\n]*?)\b(\w+)\s*(?:\[[^\]]*\])?\s*;\s*//[^\n]*?"
                      r"(?:0x|DAT_)([0-9a-fA-F]{6,8})")
    # A DEFINITION of a global at an OG address: `T *name;` / `T name;` at file scope with NO `extern`. Two of
    # these on one address means the standalone build allocates two objects where the OG has one -- resolves
    # cleanly, so the burn-down metric never notices, but it is a runtime correctness bug.
    # Pointer stars are their OWN group: `cRenderer *gpRenderer;` has NO space after the `*`, so folding the
    # stars into the type group and then demanding `\s+` matched nothing and the detector reported zero
    # duplicates on a tree that had one (self-caught immediately -- I knew gpRenderer/g_texMgr were both
    # definitions, and a sweep that confirms "all clean" against a known-positive is a broken sweep).
    defn = re.compile(r"^(?!\s*(?:extern|typedef|return|struct|class|union|enum|static|const)\b)\s*"
                      r"([A-Za-z_][\w:]*)\s+((?:\*\s*)*)(\w+)\s*(?:\[[^\]]*\])?\s*(?:=[^;\n]*)?;"
                      r"\s*//[^\n]*?(0x[0-9a-fA-F]{6,8})", re.M)
    byaddr = collections.defaultdict(set)
    defs = collections.defaultdict(set)   # addr -> {(name, type, file)} for DEFINITIONS
    for base in ("include", "src"):
        for root, dirs, files in os.walk(os.path.join(ROOT, base)):
            dirs[:] = [d for d in dirs if d != "goldens"]
            for f in files:
                if not f.endswith((".h", ".cpp")):
                    continue
                p = os.path.join(root, f)
                try:
                    txt = open(p, encoding="utf-8", errors="replace").read()
                except OSError:
                    continue
                # SCAN LINE BY LINE, code-part and comment-part SEPARATELY. Running one regex over the whole
                # text let it match declarations that live INSIDE a `//` comment -- and this phase's own
                # history comments QUOTE the old declaration verbatim, e.g. iter 3 left
                #   //   extern sScreenFadeHost *g_screenFadeHost;   // 0x005544a0
                # in ScriptedEventList.cpp, which the report then re-listed as a LIVE alias on an address that
                # had been closed 10 iterations earlier (found iter 14). Documenting a collapse must not
                # manufacture a phantom alias. It also stops multi-line/multi-declarator mis-parses
                # (`const float PI = 3.` \ `int gSecVt1, gSecVt2,`) from inventing addresses.
                # Keep only lines whose CODE part (before `//`) actually contains `extern`; the full line is
                # retained so the trailing comment still supplies the address.
                live = [ln for ln in txt.split("\n") if "extern" in ln.split("//")[0]]
                for m in decl.finditer("\n".join(live)):
                    # NORMALISE the address numerically. Keying on the literal text made `0x549dfc` and
                    # `0x00549dfc` two different buckets, so aliases written without leading zeros never
                    # merged and the report UNDER-COUNTED (found 2026-07-30: 0x549dfc was listed twice,
                    # 6 names + 4 names, for one address).
                    # Normalise the type: collapse whitespace AND pointer spacing, else
                    # `cRaceManager *` and `cRaceManager*` count as two different symbols and the
                    # report invents a phantom duplicate (found 2026-07-30 -- three identical-looking
                    # rows were flagged "3 names / 4 symbols").
                    ty = " ".join(m.group(1).split()) or "?"
                    ty = re.sub(r"\s*\*\s*", " *", ty).strip()
                    byaddr["0x%08x" % int(m.group(3), 16)].add(
                        (m.group(2), ty, os.path.relpath(p, ROOT)))
                if p.endswith(".cpp"):          # only a .cpp can carry a definition
                    for m in defn.finditer(txt):
                        ty = (m.group(1) + (" " + m.group(2).replace(" ", "") if m.group(2) else "")).strip()
                        defs["0x%08x" % int(m.group(4), 16)].add(
                            (m.group(3), ty, os.path.relpath(p, ROOT)))
    # A duplicate is a distinct (name, type) pair: same name + different type is still two symbols.
    multi = {k: v for k, v in byaddr.items() if len({(n, t) for n, t, _ in v}) > 1}
    print(f"ALIASED GLOBALS -- {len(multi)} OG addresses carry more than one (name, type)\n")
    for addr in sorted(multi, key=lambda k: -len(multi[k])):
        rows = sorted(multi[addr])
        nn, nt = len({n for n, _t, _p in rows}), len({(n, t) for n, t, _p in rows})
        extra = "  <-- SAME NAME, >1 TYPE" if nt > nn else ""
        print(f"  {addr}  ({nn} names / {nt} symbols){extra}")
        for n, t, p in rows:
            print(f"      {n:<28} {t:<26} {p}")
    if not multi:
        print("  none -- every extern'd OG address has a single name.")

    # DUPLICATE DEFINITIONS are a separate and worse defect: they LINK, so the burn-down metric never sees
    # them, but the standalone build then holds two objects where the OG holds one and the TUs cannot see
    # each other's writes. Found 2026-07-30: gpRenderer (Rendering.cpp) + g_texMgr (Textures.cpp) @0x00549dfc.
    dupdef = {a: v for a, v in defs.items() if len({(n, t) for n, t, _ in v}) > 1}
    print(f"\nDUPLICATE DEFINITIONS -- {len(dupdef)} OG address(es) DEFINED under more than one name")
    print("  (these LINK, so they never show up in the unresolved count -- but the OG has ONE object here)")
    for addr in sorted(dupdef, key=lambda k: -len(dupdef[k])):
        print(f"  {addr}  ({len({(n, t) for n, t, _ in dupdef[addr]})} definitions)")
        for n, t, p in sorted(dupdef[addr]):
            print(f"      {n:<28} {t:<26} {p}")
    if not dupdef:
        print("  none -- every OG address is defined at most once.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
