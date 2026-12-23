#!/usr/bin/env python
"""method_alias_sweep.py -- find ONE OG function address carrying SEVERAL mangled method names.

WHY THIS EXISTS (found 2026-07-30, alias-closure iter 3)
link_gaps.py --aliases only groups DATA declarations (`extern T name;  // 0xADDR`). It is blind to the
same defect in methods: several TUs each invent their own view class for one object, and each view
re-declares the SAME OG function under its own class name. C++ mangles the class into the symbol, so
    struct cFoyerHudMgr  { void ClearAllHUDs(); };   // 0x00433090
    struct cBGHudMgr     { void ClearAllHUDs(); };   // 0x00433090
    struct cBattleHUDMgr { void ClearAllHUDs(); };   // 0x00433090
is THREE unresolved externals for ONE function. Exactly like the data case, only invisible to the
existing tool. First instance found by reading a link_gaps dump by hand, which does not scale.

Same-address, same-name-different-class is the high-confidence signal (a genuine duplicate). Same
address with DIFFERENT method names is reported separately: usually still one function that two TUs named
differently, but it needs a body/PS2 check before collapsing, so it is advisory.

Usage
  python tools/method_alias_sweep.py                    # all clusters
  python tools/method_alias_sweep.py --unresolved-only   # only ones that cost a link symbol
  python tools/method_alias_sweep.py --json out.json
"""
import argparse, collections, io, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAPS = os.path.join(ROOT, "docs", "evidence", "_audit", "link_gaps.json")

OPEN = re.compile(r"^\s*(?:struct|class)\s+(\w+)\b(?!\s*;)")
ADDR = re.compile(r"//.*?\b(0x[0-9a-fA-F]{6,8})")
# A member function declaration: optional virtual/static, a return type, NAME(args);
METH = re.compile(r"\b(?:virtual\s+|static\s+)?[\w:*&<>\s]*?\b(\w+)\s*\([^;{)]*\)\s*(?:const\s*)?;")
SKIP = {"if", "for", "while", "switch", "return", "sizeof", "operator"}
AMBIG = []    # (file, line) where methods:addresses did not pair 1:1 -- reported, never guessed at
SIZED = set()  # view classes that declare FIELDS -> load-bearing layout, NOT a safe pure-shim collapse


def scan():
    """-> {addr: set((cls, method, relpath))}"""
    out = collections.defaultdict(set)
    for base in ("include", "src"):
        for root, dirs, files in os.walk(os.path.join(ROOT, base)):
            dirs[:] = [d for d in dirs if d != "goldens"]
            for f in files:
                if not f.endswith((".h", ".cpp")):
                    continue
                p = os.path.join(root, f)
                rel = os.path.relpath(p, ROOT)
                try:
                    lines = io.open(p, encoding="utf-8", errors="replace").read().split("\n")
                except OSError:
                    continue
                cls, depth = None, 0
                for ln in lines:
                    m = OPEN.match(ln)
                    if m and "{" in ln:
                        cls, depth = m.group(1), ln.count("{") - ln.count("}")
                    elif cls is not None:
                        depth += ln.count("{") - ln.count("}")
                    if cls is not None and "//" in ln:
                        code, cmt = ln.split("//", 1)
                        # ALL addresses in the comment, not just the first. A one-liner view routinely
                        # declares several methods and lists one address EACH:
                        #   struct cChatHandlerCtl { void ClearLines(); void ClearEditLine(); };
                        #                                            // 0x00495080 / 0x00495060
                        # Taking only the first address and pinning it on every method invented duplicate
                        # "same address" rows out of thin air (self-caught 2026-07-30, before trusting the
                        # advisory output). Pair positionally when the counts agree; when they do not, the
                        # attribution is genuinely ambiguous, so record nothing and count it as skipped.
                        addrs = re.findall(r"\b(0x[0-9a-fA-F]{6,8})\b", cmt)
                        names = [mm.group(1) for mm in METH.finditer(code)
                                 if mm.group(1) not in SKIP and mm.group(1) != cls]
                        # Does this view carry a LAYOUT? A field-less view (`struct X { void Free(); };`)
                        # is a pure call-shim and safe to collapse; a view with fields is LOAD-BEARING and
                        # may not even be the canonical type. 0x004a7cc0 is an ICF-FOLD HUB where
                        # sTerrMip4Accel (0x48 bytes) shares cRenderGroup's (0x3c) dtor address legitimately,
                        # and its size drives an array stride -- collapsing it would have broken a byte
                        # match (caught by reading the code, iter 5). A SHARED ADDRESS IS NECESSARY BUT NOT
                        # SUFFICIENT EVIDENCE OF AN ALIAS; the TYPE has to agree too.
                        if re.search(r"\b(char|int|short|long|float|double|unsigned|void\s*\*)\s+\w+\s*(\[|;)",
                                     code):
                            SIZED.add(cls)
                        if names and addrs:
                            if len(addrs) == len(names):
                                pairs = zip(names, addrs)
                            elif len(addrs) == 1:
                                pairs = [(names[0], addrs[0])] if len(names) == 1 else []
                                if len(names) > 1:
                                    AMBIG.append((rel, ln.strip()[:100]))
                            else:
                                pairs = []
                                AMBIG.append((rel, ln.strip()[:100]))
                            for nm, ad in pairs:
                                out["0x%08x" % int(ad, 16)].add((cls, nm, rel))
                    if cls is not None and depth <= 0:
                        cls = None
    return out


def unresolved_methods():
    """-> set of (class, method) that the linker still wants."""
    want = set()
    try:
        d = json.load(io.open(GAPS, encoding="utf-8"))
    except (OSError, ValueError):
        return None
    for e in d.get("unresolved", []):
        m = re.search(r"\b(\w+)::(~?\w+)\s*\(", e["undecorated"])
        if m:
            want.add((m.group(1), m.group(2)))
    return want


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--unresolved-only", action="store_true")
    ap.add_argument("--json")
    a = ap.parse_args()

    byaddr = scan()
    want = unresolved_methods()
    if a.unresolved_only and want is None:
        print("no link_gaps.json -- run build_link.py --json first"); return 2

    dup, advisory = {}, {}
    for addr, rows in byaddr.items():
        pairs = {(c, m) for c, m, _ in rows}
        if len(pairs) < 2:
            continue
        if a.unresolved_only:
            pairs = {p for p in pairs if p in want}
            rows = {r for r in rows if (r[0], r[1]) in pairs}
            if len(pairs) < 2:
                continue
        # same method name under >1 class == high confidence duplicate
        byname = collections.defaultdict(set)
        for c, m in pairs:
            byname[m].add(c)
        (dup if any(len(v) > 1 for v in byname.values()) else advisory)[addr] = sorted(rows)

    def emit(title, group, note):
        print("\n%s -- %d OG address(es)%s" % (title, len(group), note))
        for addr in sorted(group, key=lambda k: -len(group[k])):
            rows = group[addr]
            n = len({(c, m) for c, m, _ in rows})
            print("  %s  (%d method symbols)" % (addr, n))
            for c, m, rel in rows:
                flag = "" if want is None else ("   [unresolved]" if (c, m) in want else "   [resolved]")
                # HAS-FIELDS is the "do not collapse blindly" marker -- see the note in scan().
                # Cuts both ways, so it is reported rather than acted on: the REAL class carries fields
                # (so this often marks the canonical), but so does a DIFFERENT class that merely ICF-folded
                # onto the address (sTerrMip4Accel). Either way: never delete a field-bearing view blind.
                sized = "  <-- HAS FIELDS (real class, or a distinct ICF-folded type -- check the SIZE)" \
                        if c in SIZED else ""
                print("      %-30s %-26s %s%s%s" % (c + "::" + m, "", rel, flag, sized))

    emit("DUPLICATE METHOD SYMBOLS", dup,
         " where ONE function is declared under >1 class name (same method name) -- COLLAPSIBLE")
    emit("SAME-ADDRESS, DIFFERENT NAMES", advisory,
         " -- advisory: confirm it is one function (body/PS2) before collapsing")
    if not dup and not advisory:
        print("\nnone -- every addressed method declaration is unique.")
    if AMBIG:
        print("\nSKIPPED (ambiguous method:address pairing -- NOT counted above): %d line(s)" % len(AMBIG))
        for rel, ln in AMBIG[:12]:
            print("      %-46s %s" % (rel, ln))

    if a.json:
        with io.open(a.json, "w", encoding="utf-8") as fh:
            json.dump({"duplicates": {k: sorted(v) for k, v in dup.items()},
                       "advisory": {k: sorted(v) for k, v in advisory.items()}}, fh, indent=1)
        print("\nwrote %s" % a.json)
    return 0


if __name__ == "__main__":
    sys.exit(main())
