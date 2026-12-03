#!/usr/bin/env python3
"""Parse the LEGO Racers 2 PS2 CodeWarrior link map (docs/reference/LR2.MAP)
into a queryable PS2 symbol scaffold.

The map has three regions:
  1. Reference/link tree   "<indent><depth>] <mangled> (type,scope) found in <owner>"
     -> link/reference order + symbol -> owning source/object. Names are cfront-mangled.
  2. Unreferenced symbols  "\t<mangled>\t(<owner> )"  (incl. ".mwcats_" duplicates)
  3. Address/layout table  "  <ADDR8> <SIZE8> <section>   <demangled-name>\t(<owner>)"
     -> PS2 virtual address + size + output section + LINKER-DEMANGLED name + owner.

Region 3 is the primary oracle: it is already demangled and carries addresses+sizes.
We make it the core artifact (functions[]/data[]), index it by owning .cpp, and keep
the reference tree as a secondary link-locality hint. No custom demangler is needed
because the linker already demangled region 3.

Output: tools/ps2_symbols.json   (consumed by tools/ps2_query.py)

This tool only reads docs/reference/LR2.MAP and writes the JSON. No guessing.
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MAP_PATH = os.path.join(ROOT, "docs", "reference", "LR2.MAP")
OUT_PATH = os.path.join(HERE, "ps2_symbols.json")

# Region 3: "  0048F330 00000024 .bss    RotationMatrix2$1943\t(Material Animators.cpp)"
# Name may itself contain "(...)" (function args), so anchor the owner as the final
# parenthesised group at end-of-line (it never contains nested parens).
RE_ADDR = re.compile(
    r"^\s+([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})\s+(\S+)\s+(.*?)\s*\(([^()]*)\)\s*$"
)
# Region 1: "    3] GetMemory__13cMemorySystemFUiPc (func,global) found in Memory.cpp"
# Some early lines lack the "(type,scope)" group, so make it optional.
RE_TREE = re.compile(
    r"^(\s*)(\d+)\]\s+(.+?)(?:\s+\((\w+),(\w+)\))?\s+found in\s+(.+?)\s*$"
)
# Region 2: "\t.mwcats_EnterFunction__13cMemorySystemFv\t(Memory.cpp )"
RE_UNREF = re.compile(r"^\t(\S.*?)\t\((.*?)\s*\)\s*$")

# Output sections that hold executable code on this PS2 build.
CODE_SECTIONS = {".text", ".main", ".init", ".fini", ".vutext"}


def _norm_owner(owner: str) -> str:
    return owner.strip().rstrip("/").strip()


def main() -> int:
    if not os.path.isfile(MAP_PATH):
        print(f"ERROR: map not found: {MAP_PATH}", file=sys.stderr)
        return 2

    functions = []          # region 3, code sections
    data = []               # region 3, non-code sections
    tree = []               # region 1
    unref = []              # region 2
    region3_total = 0
    region3_unmatched = []  # lines that look like region 3 but failed to parse
    skipped_markers = 0

    with open(MAP_PATH, "r", encoding="latin-1") as fh:
        for lineno, raw in enumerate(fh, 1):
            line = raw.rstrip("\n")
            if not line.strip():
                continue
            if line.startswith("#"):
                skipped_markers += 1
                continue

            # Region 1: reference/link tree.
            m = RE_TREE.match(line)
            if m:
                indent, depth, sym, typ, scope, owner = m.groups()
                tree.append({
                    "depth": int(depth),
                    "mangled": sym.strip(),
                    "type": typ,
                    "scope": scope,
                    "owner": _norm_owner(owner),
                    "line": lineno,
                })
                continue

            # Region 3: address/layout table (two leading 8-hex tokens).
            m = RE_ADDR.match(line)
            if m:
                region3_total += 1
                addr, size, section, name, owner = m.groups()
                rec = {
                    "addr": int(addr, 16),
                    "size": int(size, 16),
                    "section": section,
                    "name": name.strip(),
                    "owner": _norm_owner(owner),
                    "line": lineno,
                }
                if section in CODE_SECTIONS:
                    functions.append(rec)
                else:
                    data.append(rec)
                continue

            # Region 2: unreferenced symbols.
            m = RE_UNREF.match(line)
            if m:
                sym, owner = m.groups()
                unref.append({
                    "mangled": sym.strip(),
                    "owner": _norm_owner(owner),
                    "line": lineno,
                })
                continue

            # Anything that begins with two hex tokens AND carries a trailing
            # "(owner)" but didn't parse is a real parser gap worth reporting.
            # (The "# Memory map:" segment-summary rows have three hex columns and
            # no owner parens; those are not symbols and are intentionally skipped.)
            if re.match(r"^\s+[0-9A-Fa-f]{8}\s+[0-9A-Fa-f]{8}\s", line) and line.rstrip().endswith(")"):
                region3_total += 1
                region3_unmatched.append({"line": lineno, "text": line})

    # by_owner index over region-3 symbols (the naming oracle).
    by_owner = {}
    for rec in functions:
        by_owner.setdefault(rec["owner"], {"functions": [], "data": []})["functions"].append(rec)
    for rec in data:
        by_owner.setdefault(rec["owner"], {"functions": [], "data": []})["data"].append(rec)
    for owner in by_owner:
        by_owner[owner]["functions"].sort(key=lambda r: r["addr"])
        by_owner[owner]["data"].sort(key=lambda r: r["addr"])

    functions.sort(key=lambda r: r["addr"])
    data.sort(key=lambda r: r["addr"])

    # Owners that are game source (.cpp / .c), as opposed to library members (.a/.lib/.s/.dsm).
    def is_source(owner: str) -> bool:
        low = owner.lower()
        return (low.endswith(".cpp") or low.endswith(".c")) and ".a " not in low and ".lib " not in low

    source_owners = sorted({r["owner"] for r in functions if is_source(r["owner"])})

    out = {
        "source": "docs/reference/LR2.MAP",
        "note": "PS2 CodeWarrior link map. Region-3 names are linker-demangled; "
                "addresses are PS2 virtual addresses (text base 0x00200000). "
                "Use as the naming/ownership oracle for the PC build.",
        "counts": {
            "functions": len(functions),
            "data": len(data),
            "reference_tree_entries": len(tree),
            "unreferenced": len(unref),
            "owners_total": len(by_owner),
            "source_owners": len(source_owners),
            "region3_total_lines": region3_total,
            "region3_unmatched": len(region3_unmatched),
        },
        "source_owners": source_owners,
        "functions": functions,
        "data": data,
        "reference_tree": tree,
        "unreferenced": unref,
        "by_owner": by_owner,
        "region3_unmatched": region3_unmatched,
    }

    with open(OUT_PATH, "w", encoding="utf-8") as fh:
        json.dump(out, fh, indent=1)

    c = out["counts"]
    print(f"Parsed {MAP_PATH}")
    print(f"  functions (code):      {c['functions']}")
    print(f"  data symbols:          {c['data']}")
    print(f"  reference-tree entries:{c['reference_tree_entries']}")
    print(f"  unreferenced symbols:  {c['unreferenced']}")
    print(f"  distinct owners:       {c['owners_total']}  (source .cpp/.c: {c['source_owners']})")
    print(f"  region-3 lines:        {c['region3_total_lines']}  unmatched: {c['region3_unmatched']}")
    if region3_unmatched:
        print("  WARNING: unmatched region-3 lines (first 5):")
        for u in region3_unmatched[:5]:
            print(f"    {u['line']}: {u['text']!r}")
    print(f"Wrote {OUT_PATH}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
