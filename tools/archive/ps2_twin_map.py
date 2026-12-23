#!/usr/bin/env python3
"""PS2 twin lookup table for the LEGO Racers 2 decomp.

Parses the PS2 link map (docs/reference/LR2.MAP) and the function ledger
(docs/evidence/_audit/status.json) and emits one JSON lookup so implementation
agents stop re-deriving the PS2 twin of a PC function every cycle.

NEVER INVENTS A MAPPING. A row is mapped only if
  (a) the row already stores a ps2_addr that exists as a code symbol in LR2.MAP
      (matched_by = status_row_has_ps2_addr), or
  (b) exactly one LR2.MAP code symbol has the row name, whitespace-normalised
      (matched_by = lr2map_exact_name), or
  (c) the row name is an SN-mangled line that demangles -- under a strict,
      fully-consuming parse -- to exactly one LR2.MAP code symbol
      (matched_by = lr2map_decorated_twin).
Anything else is matched_by = none, with the reason recorded. Near-miss
candidates on unmatched rows are hints only; they never set an address.

Output is deterministic: sorted keys, normalised addresses, no timestamps, so
re-running on unchanged inputs reproduces the file byte for byte.

Usage:
  python tools/ps2_twin_map.py                # write the default output
  python tools/ps2_twin_map.py --selftest     # totals only, write nothing
  python tools/ps2_twin_map.py --out P --map P --status P
"""

import argparse
import io
import json
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_MAP = os.path.join(REPO, "docs", "reference", "LR2.MAP")
DEFAULT_STATUS = os.path.join(REPO, "docs", "evidence", "_audit", "status.json")
DEFAULT_OUT = os.path.join(REPO, "docs", "evidence", "_audit", "ps2-twin-map.json")

# Sections that hold function bodies. Data/vtable sections are parsed but are
# never used to answer "where is the twin of this function".
CODE_SECTIONS = {".text", ".init", ".ctor"}

# Biggest REIMPLEMENTED rows: coverage of these is the point of the table.
PRIORITY_PC_ADDRS = [
    0x00420D30, 0x004A8140, 0x00412770, 0x004ADBA0, 0x00436F50, 0x004385C0,
    0x004A7D40, 0x00469C50, 0x00445640, 0x00404450, 0x00439680, 0x00444A00,
]


def HEX(v):
    return "0x%08x" % v


SYM_RE = re.compile(r"^\s*([0-9A-Fa-f]{1,8})\s+([0-9A-Fa-f]{1,8})\s+(\S+)\s+(.*)$")


def split_name_compiland(rest):
    """`sig<TAB>(Compiland.cpp)` -> (sig, compiland).  The compiland is the
    last top-level paren group at end of line; signatures hold parens too."""
    rest = rest.rstrip()
    if not rest.endswith(")"):
        return rest, ""
    open_idx = rest.rfind("(")
    inner = rest[open_idx + 1:-1]
    if "(" in inner or not inner:
        return rest, ""
    name = rest[:open_idx].rstrip()
    if not name:
        return rest, ""
    return name, inner.strip()


def load_map(path):
    """-> (symbols, errors); symbols includes data sections, flagged by code."""
    symbols, errors = [], []
    with io.open(path, "r", encoding="utf-8", errors="replace") as fh:
        for lineno, line in enumerate(fh, 1):
            m = SYM_RE.match(line.rstrip("\n"))
            if not m:
                continue
            addr_s, size_s, section, rest = m.groups()
            if not re.match(r"^[A-Za-z_@.~]", rest.lstrip()):
                continue
            name, compiland = split_name_compiland(rest)
            if not name:
                continue
            try:
                addr, size = int(addr_s, 16), int(size_s, 16)
            except ValueError:
                errors.append("line %d: unparsable addr/size" % lineno)
                continue
            symbols.append({"addr": addr, "size": size, "section": section,
                            "name": name, "compiland": compiland,
                            "code": section in CODE_SECTIONS})
    return symbols, errors


def canon(name):
    """Whitespace-free signature form used for exact name identity."""
    n = re.sub(r"\s+", "", name or "")
    return re.sub(r"\((void)?\)$", "()", n)


PRIMS = {"v": "void", "c": "char", "uc": "unsigned char", "s": "short",
         "us": "unsigned short", "i": "int", "ui": "unsigned int", "l": "long",
         "ul": "unsigned long", "ll": "long long", "ull": "unsigned long long",
         "f": "float", "d": "double", "e": "long double", "g": "bool",
         "b": "bool", "j": "unsigned int", "z": "..."}


def split_params(text):
    parts, depth, cur = [], 0, ""
    for ch in text:
        if ch in "(<[":
            depth += 1
        elif ch in ")>]":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        parts.append(cur)
    return [p.strip() for p in parts if p.strip()]


def decl_shape(decl):
    """Normalise one C++ declarator into (base, ptr_depth, ref, const)."""
    d = re.sub(r"\s+", " ", decl.strip()).replace(" *", "*")
    ref = False
    if d.endswith("&"):
        ref, d = True, d[:-1].strip()
    ptr = 0
    while d.endswith("*"):
        ptr, d = ptr + 1, d[:-1].strip()
    toks = d.split()
    const = "const" in toks
    words = [t for t in toks if t not in ("const", "volatile", "class", "struct", "union")]
    return (" ".join(words), ptr, ref, const)


def parse_cpp_sig(name):
    """`Cls::M(int, const V&)` -> (method, innermost class or None, arg shapes)."""
    if "(" not in name or not name.endswith(")"):
        return None
    open_idx = name.index("(")
    head, params = name[:open_idx].strip(), name[open_idx + 1:-1]
    if not head:
        return None
    if "::" in head:
        cls, method = head.rsplit("::", 1)
        cls = cls.split("::")[-1]
    else:
        cls, method = None, head
    return (method, cls, tuple(decl_shape(p) for p in split_params(params)))


class MangleError(Exception):
    pass


def _mangle_type(s, i):
    """Strict SN-mangling type reader -> (decl_shape, next_index)."""
    const, ptr, ref = False, 0, False
    while i < len(s) and s[i] in "RPCV":
        c = s[i]
        if c == "R":
            ref = True
        elif c == "P":
            ptr += 1
        elif c == "C":
            const = True
        else:
            raise MangleError("volatile")
        i += 1
    m = re.match(r"\d+", s[i:])
    if m:
        n = int(m.group(0))
        i += len(m.group(0))
        if n <= 0 or i + n > len(s):
            raise MangleError("bad class length")
        base = s[i:i + n]
        i += n
        while i < len(s) and s[i] == "A":
            m2 = re.match(r"A\d+", s[i:])
            if not m2:
                raise MangleError("array")
            ptr += 1
            i += len(m2.group(0))
        return (base, ptr, ref, const), i
    for code in ("ull", "ll", "ui", "ul", "uc", "us", "v", "c", "s", "i",
                 "l", "f", "d", "e", "g", "b", "j", "z"):
        if s.startswith(code, i):
            return (PRIMS[code], ptr, ref, const), i + len(code)
    raise MangleError("unknown type at %d" % i)


def demangle_mangled(name):
    """Strict parse of an SN mangled line -> comparable shape, else None.
    Accepts only a full-consumption parse; anything odd yields None."""
    if "(" in name:
        return None
    base, sep, rest = name.partition("__")
    if not sep or not base or not rest:
        return None
    if not re.match(r"^[A-Za-z_~][A-Za-z0-9_]*$", base):
        return None
    i, cls = 0, None
    while i < len(rest) and rest[i].isdigit():
        m = re.match(r"\d+", rest[i:])
        n = int(m.group(0))
        i += len(m.group(0))
        if i + n > len(rest):
            return None
        cls = rest[i:i + n]
        i += n
    if i >= len(rest) or rest[i] != "F":
        return None
    i += 1
    args = []
    while i < len(rest):
        if rest[i] in "VC":
            break
        shape, i = _mangle_type(rest, i)
        args.append(shape)
    if i != len(rest):
        return None
    return (base, cls, tuple(args))


def shape_key(shape):
    return "%s::%s(%s)" % (shape[1] or "-", shape[0],
                           ",".join("%s%s%s%s" % ("C" if a[3] else "", a[0],
                                                  "*" * a[1], "&" if a[2] else "")
                                    for a in shape[2]))


BAD_NAME_HINTS = (" -- ", "[", "TODO", "UNNAMED", "***")
NAME_RE = re.compile(r"^[A-Za-z_~@.][A-Za-z0-9_:.~@&*()<>, ]*$")


def is_clean_name(name):
    if not name:
        return False
    n = name.strip()
    if any(h in n for h in BAD_NAME_HINTS):
        return False
    return bool(NAME_RE.match(n))


ANNOT_RE = re.compile(r"\s*\[[^\]]*\]")
MANGLED_HINT_RE = re.compile(r"mangled\s+([A-Za-z_][A-Za-z0-9_]*__\S+)", re.I)


def strip_annotations(raw):
    """`Foo(int) [inferred]` -> ('Foo(int)', mangled-hint or None).  Bracketed
    spans in a ledger name are repo prose, but a `[mangled X]` hint is data."""
    m = MANGLED_HINT_RE.search(raw or "")
    plain = re.sub(r"\s+", " ", ANNOT_RE.sub(" ", raw or "")).strip()
    return plain, (m.group(1) if m else None)


def row_name(row):
    """Best name for a ledger row: oracle-ish ps2_name, else the local name."""
    return row_name_info(row)[0]


def row_name_info(row):
    """-> (name or None, mangled hint or None, raw string the name came from)."""
    for key in ("ps2_name", "name"):
        v = row.get(key)
        if not isinstance(v, str):
            continue
        if is_clean_name(v):
            return v.strip(), None, v.strip()
        plain, hint = strip_annotations(v)
        if is_clean_name(plain):
            return plain, hint, v.strip()
    return None, None, None


def to_int(value):
    if isinstance(value, bool):
        return None
    if isinstance(value, int):
        return value
    if isinstance(value, str):
        s = value.strip()
        try:
            return int(s, 16) if s.lower().startswith("0x") else int(s, 0)
        except ValueError:
            return None
    return None


def build(map_path, status_path):
    symbols, map_errors = load_map(map_path)
    code = [s for s in symbols if s["code"]]

    by_addr, by_canon, by_shape, by_method = {}, {}, {}, {}
    for s in code:
        by_addr.setdefault(s["addr"], []).append(s)
        by_canon.setdefault(canon(s["name"]), []).append(s)
        shape = parse_cpp_sig(s["name"])
        if shape:
            by_shape.setdefault(shape_key(shape), []).append(s)
        by_method.setdefault(s["name"].split("(")[0].split("::")[-1].strip(), []).append(s)

    with io.open(status_path, "r", encoding="utf-8") as fh:
        funcs = json.load(fh).get("functions", {})

    entries, aliases, issues, unmapped, per_row = {}, {}, [], [], {}
    collisions = set()
    totals = {"rows_scanned": len(funcs), "rows_without_usable_name": 0,
              "rows_keyed": 0,
              "matched_by": {"status_row_has_ps2_addr": 0, "lr2map_exact_name": 0,
                             "lr2map_decorated_twin": 0, "none": 0},
              "unmatched_reason": {"stored_addr_not_in_map": 0, "ambiguous_name": 0,
                                   "ambiguous_demangled": 0, "no_map_symbol": 0},
              "ps2_addr_verify": {"ok": 0, "name_differs": 0, "not_in_map": 0,
                                  "zero_size_in_map": 0},
              "rows_keyed_from_annotated_name": 0, "duplicate_pc_addr_rows": 0,
              "map_all_symbols": len(symbols), "map_code_symbols": len(code)}

    row_owner = {}
    for addr_key, row in sorted(funcs.items()):
        pc = to_int(row.get("pc_addr", addr_key))
        pc_size = to_int(row.get("og_size"))
        if pc_size is None:
            pc_size = to_int(row.get("pc_size")) or 0
        name, mangled_hint, raw_name = row_name_info(row)
        if not name:
            totals["rows_without_usable_name"] += 1
            continue
        totals["rows_keyed"] += 1

        rec = {"pc_addr": HEX(pc) if pc is not None else None, "pc_size": pc_size,
               "name": name, "state": row.get("state"), "ps2_addr": None,
               "ps2_size": None, "compiland": None, "matched_by": "none", "why": None}
        if raw_name != name:
            rec["raw_name"] = raw_name
            totals["rows_keyed_from_annotated_name"] += 1

        stored = to_int(row.get("ps2_addr"))
        if stored:
            hits = by_addr.get(stored, [])
            if not hits:
                totals["ps2_addr_verify"]["not_in_map"] += 1
                totals["unmatched_reason"]["stored_addr_not_in_map"] += 1
                rec["why"] = "stored ps2_addr %s has no code symbol in LR2.MAP" % HEX(stored)
                issues.append({"pc_addr": rec["pc_addr"], "stored_ps2_addr": HEX(stored),
                               "issue": "not_in_map", "name": name})
            else:
                best = [h for h in hits if h["size"] > 0] or hits
                best = best[0]
                rec["ps2_addr"] = HEX(best["addr"])
                rec["ps2_size"] = best["size"]
                rec["compiland"] = best["compiland"]
                rec["matched_by"] = "status_row_has_ps2_addr"
                if best["size"] == 0:
                    totals["ps2_addr_verify"]["zero_size_in_map"] += 1
                    rec["size_note"] = "LR2.MAP lists size 0 here (label only)"
                if canon(best["name"]) != canon(name):
                    totals["ps2_addr_verify"]["name_differs"] += 1
                    rec["map_name"] = best["name"]
                    rec["verify"] = "name_differs"
                    issues.append({"pc_addr": rec["pc_addr"], "stored_ps2_addr": HEX(stored),
                                   "issue": "name_differs", "name": name,
                                   "map_name": best["name"], "map_compiland": best["compiland"]})
                else:
                    rec["verify"] = "ok"
                    totals["ps2_addr_verify"]["ok"] += 1
                if len(hits) > 1:
                    rec["note"] = "%d symbols share this address in LR2.MAP" % len(hits)

        if rec["matched_by"] == "none":
            hits = by_canon.get(canon(name), [])
            if len(hits) == 1:
                hit = hits[0]
                rec.update(ps2_addr=HEX(hit["addr"]), ps2_size=hit["size"],
                           compiland=hit["compiland"], matched_by="lr2map_exact_name", why=None)
            elif len(hits) > 1:
                totals["unmatched_reason"]["ambiguous_name"] += 1
                rec["why"] = "name matches %d LR2.MAP code symbols" % len(hits)
                rec["candidates"] = sorted("%s %s" % (HEX(h["addr"]), h["compiland"]) for h in hits)

        decorated = name if ("__" in name and "(" not in name) else mangled_hint
        if rec["matched_by"] == "none" and decorated:
            shape = demangle_mangled(decorated)
            if shape:
                key = shape_key(shape)
                rec["demangled"] = key
                if decorated != name:
                    rec["decorated_source"] = decorated
                hits = by_shape.get(key, [])
                if len(hits) == 1:
                    hit = hits[0]
                    rec.update(ps2_addr=HEX(hit["addr"]), ps2_size=hit["size"],
                               compiland=hit["compiland"],
                               matched_by="lr2map_decorated_twin", why=None)
                elif len(hits) > 1:
                    totals["unmatched_reason"]["ambiguous_demangled"] += 1
                    rec["why"] = "demangled form matches %d LR2.MAP code symbols" % len(hits)
                    rec["candidates"] = sorted("%s %s" % (HEX(h["addr"]), h["compiland"]) for h in hits)

        if rec["matched_by"] == "none":
            if not rec["why"]:
                rec["why"] = "no LR2.MAP code symbol has this name"
                totals["unmatched_reason"]["no_map_symbol"] += 1
            method = name.split("(")[0].split("::")[-1].strip()
            if len(method) >= 4:
                near = sorted(set("%s %s (%s)" % (HEX(h["addr"]), h["name"], h["compiland"])
                                  for h in by_method.get(method, [])))
                if near:
                    rec["near"] = near[:4]
            unmapped.append(rec)
        totals["matched_by"][rec["matched_by"]] += 1

        if pc is not None:
            slot = HEX(pc)
            if slot in per_row:
                # the ledger holds more than one row for one address (e.g. a
                # `0x...#sFileName` data row beside its function); keep the
                # first by ledger key and cross-reference the other.
                totals["duplicate_pc_addr_rows"] += 1
                rec["shares_pc_addr_with"] = row_owner[slot]
            else:
                per_row[slot] = rec
                row_owner[slot] = addr_key
        if name in entries:
            prev = entries[name]
            collisions.add(name)
            pair = sorted([rec, prev], key=lambda r: (-(r["pc_size"] or 0), r["pc_addr"] or ""))
            keep, drop = pair[0], pair[1]
            keep.setdefault("other_pc_addrs", []).append(
                {"pc_addr": drop["pc_addr"], "pc_size": drop["pc_size"],
                 "ps2_addr": drop["ps2_addr"], "ps2_size": drop["ps2_size"],
                 "matched_by": drop["matched_by"]})
            entries[name] = keep
        else:
            entries[name] = rec

        for key in ("name", "ps2_name"):
            v = row.get(key)
            if not isinstance(v, str):
                continue
            plain, _ = strip_annotations(v)
            if is_clean_name(plain) and plain != name:
                aliases.setdefault(plain, name)

    # by_pc_addr is built from the per-row records, so a name shared by many PC
    # rows (script handlers, folded dtors) can never hide one row's own twin.
    by_pc = {addr: {"name": rec["name"], "ps2_addr": rec["ps2_addr"],
                    "ps2_size": rec["ps2_size"], "matched_by": rec["matched_by"]}
             for addr, rec in per_row.items()}

    ps2_groups = {}
    for addr, rec in sorted(per_row.items()):
        if rec["ps2_addr"]:
            g = ps2_groups.setdefault(rec["ps2_addr"], {"ps2_size": rec["ps2_size"],
                                                        "pc_addrs": set(), "names": set(),
                                                        "matched_by": set()})
            g["pc_addrs"].add(addr)
            g["names"].add(rec["name"])
            g["matched_by"].add(rec["matched_by"])
    by_ps2 = {a: {"ps2_size": g["ps2_size"], "pc_addr": sorted(g["pc_addrs"]),
                  "names": sorted(g["names"]), "matched_by": sorted(g["matched_by"])}
              for a, g in ps2_groups.items()}

    mapped_bytes = sum(r["pc_size"] or 0 for r in entries.values() if r["matched_by"] != "none")
    unmapped_bytes = sum(r["pc_size"] or 0 for r in entries.values() if r["matched_by"] == "none")

    priority = []
    for a in PRIORITY_PC_ADDRS:
        row = funcs.get(HEX(a)) or {}
        nm = row_name(row)
        rec = entries.get(nm or "", {})
        size = to_int(row.get("og_size"))
        if size is None:
            size = to_int(row.get("pc_size")) or 0
        priority.append({"pc_addr": HEX(a), "pc_size": size, "state": row.get("state"),
                         "name": nm, "keyed": bool(rec),
                         "matched_by": rec.get("matched_by", "row-not-keyed"),
                         "ps2_addr": rec.get("ps2_addr"), "ps2_size": rec.get("ps2_size"),
                         "compiland": rec.get("compiland"), "why": rec.get("why")})

    totals.update(entries=len(entries), name_collisions=len(collisions),
                  mapped_bytes_keyed=mapped_bytes, unmapped_bytes_keyed=unmapped_bytes,
                  keyed_rows_total_bytes=mapped_bytes + unmapped_bytes,
                  unmapped_rows=len(unmapped))

    return {"schema": 1, "generated_by": "tools/ps2_twin_map.py", "deterministic": True,
            "inputs": {"lr2_map": "docs/reference/LR2.MAP",
                       "status": "docs/evidence/_audit/status.json"},
            "legend": {"indexes": {
                "entries": "keyed by the ledger name; entries[name].other_pc_addrs lists the other PC rows that share this name",
                "by_pc_addr": "keyed by PC address -- the authoritative per-row answer, use this one when a name is shared",
                "by_ps2_addr": "keyed by PS2 address -- reverse lookup, lists every PC row claiming that twin",
                "aliases": "secondary ledger name -> entries key"},
                "matched_by": {
                "status_row_has_ps2_addr": "row stores ps2_addr; address found as a code symbol in LR2.MAP",
                "lr2map_exact_name": "exactly one LR2.MAP code symbol has the row name (whitespace-insensitive)",
                "lr2map_decorated_twin": "row name is SN-mangled; strict full-consumption demangle matched exactly one LR2.MAP symbol",
                "none": "unmapped, NOT guessed; see why / candidates / near"},
                "verify": "cross-check of the row name vs the LR2.MAP name at the stored ps2_addr",
                "near": "hint only: LR2.MAP symbols using the same method name -- never a mapping",
                "sizes": "decimal bytes; ps2_size is the LR2.MAP size (authoritative), never a Ghidra extent",
                "aliases": "secondary row name -> primary key in entries"},
            "totals": totals, "entries": entries, "aliases": aliases,
            "by_pc_addr": by_pc, "by_ps2_addr": by_ps2,
            "unmapped_by_size": sorted(
                ({"name": r["name"], "pc_addr": r["pc_addr"], "pc_size": r["pc_size"],
                  "state": r["state"], "why": r["why"]} for r in unmapped),
                key=lambda r: (-(r["pc_size"] or 0), r["pc_addr"] or "")),
            "priority_rows": priority,
            "ps2_addr_inconsistencies": sorted(issues, key=lambda i: (i["pc_addr"] or "", i["issue"])),
            "map_parse_errors": map_errors}


def main(argv=None):
    ap = argparse.ArgumentParser(description="Build the PC->PS2 twin lookup table.")
    ap.add_argument("--map", default=DEFAULT_MAP)
    ap.add_argument("--status", default=DEFAULT_STATUS)
    ap.add_argument("--out", default=DEFAULT_OUT)
    ap.add_argument("--selftest", action="store_true", help="print totals, write nothing")
    args = ap.parse_args(argv)

    out = build(args.map, args.status)
    text = json.dumps(out, indent=1, ensure_ascii=False, sort_keys=True) + "\n"
    if args.selftest:
        print(json.dumps(out["totals"], indent=1, sort_keys=True))
        return 0
    with io.open(args.out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)
    print("wrote %s (%d bytes)" % (os.path.relpath(args.out, REPO),
                                   len(text.encode("utf-8"))))
    print(json.dumps(out["totals"], indent=1, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
