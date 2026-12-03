"""audit_pool_constants.py -- verify every PoolConstants.cpp initializer against the retail image.

Pool slots are reached by ABSOLUTE ADDRESS, so the instruction-skeleton gate cannot see a wrong
VALUE: `fcomp dword ptr [0x52f3bc]` matches whether our slot holds 0.01f or 0.02f. Only the stored
dword diverges, which is a behaviour divergence. This tool closes that blind spot.

Each line of src/data/PoolConstants.cpp looks like:
    float g_pt05_52fae0 = 0.05000000074505806f;   // 0x0052fae0  (bits 0x3d4ccccd)
Three things must agree: the literal's bits, the bits written in the comment, and the retail dword
at the recorded address. Also reported: address collisions (two names, one OG slot -- the alias
pattern that mints several objects out of one anonymous compiler pool scalar).

Usage: python tools/audit_pool_constants.py [--src src/data/PoolConstants.cpp]
Exit 0 = all agree. Exit 1 = at least one VALUE/BITS mismatch.
"""
import argparse
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from read_data_consts import EXE, load_sections, read  # noqa: E402

LINE = re.compile(
    r"^(?:const\s+)?float\s+(?P<name>\w+)\s*=\s*(?P<val>[^;]+?)\s*;\s*"
    r"//\s*(?P<addr>0x[0-9a-fA-F]+)\s*\(bits\s+(?P<bits>0x[0-9a-fA-F]+)")


def bits_of(literal):
    return struct.unpack("<I", struct.pack("<f", float(literal.strip().rstrip("fF"))))[0]


# A line that looks like a pool definition but does not parse must never be skipped silently: an audit
# that quietly stops checking the line it was written to catch reports "bad 0" as if it were clean.
DEFINITION_LOOKING = re.compile(r"^(?:const\s+)?float\s+\w+\s*=")

# The same bug class is NOT float-only: an int or a string constant defined with a value that is not
# the retail dword/bytes is equally invisible to an instruction-skeleton gate. Every definition TU under
# src/data/ annotates the OG address in a trailing comment, so all of them are checkable.
INT_LINE = re.compile(
    r"^(?:const\s+)?(?:unsigned\s+)?(?:int|long|unsigned)\s+(?P<name>\w+)\s*=\s*"
    r"(?P<val>-?(?:0x)?[0-9a-fA-F]+)\s*;\s*//\s*(?P<addr>0x[0-9a-fA-F]+)"
    r"(?:\s*0x(?P<bits>[0-9a-fA-F]+))?")
CHAR_LINE = re.compile(
    r"^(?:const\s+)?(?:unsigned\s+)?char\s+(?P<name>\w+)\s*(?:\[[^\]]*\])?\s*=\s*"
    r"\"(?P<val>.*?)\"\s*;\s*//\s*(?P<addr>0x[0-9a-fA-F]+)")


def c_string(raw):
    """Decode a C string literal body to the bytes the compiler would emit (plus the NUL)."""
    out = bytearray()
    i = 0
    simple = {"n": 0x0A, "t": 0x09, "r": 0x0D, "0": 0x00, "\\": 0x5C, "\"": 0x22,
              "'": 0x27, "a": 0x07, "b": 0x08, "f": 0x0C, "v": 0x0B, "?": 0x3F}
    while i < len(raw):
        c = raw[i]
        if c != "\\":
            out += raw[i].encode("latin-1", "replace")
            i += 1
            continue
        nxt = raw[i + 1] if i + 1 < len(raw) else ""
        if nxt in simple:
            out.append(simple[nxt])
            i += 2
        elif nxt == "x":
            j = i + 2
            h = ""
            while j < len(raw) and len(h) < 2 and raw[j] in "0123456789abcdefABCDEF":
                h += raw[j]
                j += 1
            out.append(int(h, 16) if h else 0)
            i = j
        else:
            out.append(0x5C)
            i += 1
    out.append(0)
    return bytes(out)


def int_bits(value):
    v = int(value, 16) if value.lower().startswith("0x") else int(value)
    return struct.pack("<i", v & 0xFFFFFFFF if v >= 0 else v + 0x100000000).hex()


def scan_definitions(path):
    """Return (rows, skipped) where rows are (lineno, kind, name, addr, literal, claim_bits)."""
    rows, skipped = [], []
    with open(path, encoding="utf-8", errors="replace") as fh:
        lines = fh.read().split("\n")
    for no, line in enumerate(lines, 1):
        s = line.strip()
        if not s or s.startswith("//"):
            continue
        m = LINE.match(s)
        if m:
            rows.append((no, "float", m.group("name"), int(m.group("addr"), 16),
                         m.group("val"), int(m.group("bits"), 16)))
            continue
        m = CHAR_LINE.match(s)
        if m:
            rows.append((no, "string", m.group("name"), int(m.group("addr"), 16), m.group("val"), None))
            continue
        m = INT_LINE.match(s)
        if m:
            bits = int(m.group("bits"), 16) if m.group("bits") else None
            rows.append((no, "int", m.group("name"), int(m.group("addr"), 16), m.group("val"), bits))
            continue
        if DEFINITION_LOOKING.match(s) or INT_LINE.match(s[:40]) or re.match(
                r"^(?:const\s+)?(?:unsigned\s+)?char\s+\w+", s):
            skipped.append((no, s))
    return rows, skipped


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default="src/data/PoolConstants.cpp")
    ap.add_argument("--externs", action="store_true",
                    help="also scan a source tree for extern float decls whose name nobody defines")
    ap.add_argument("--tree", default="src", help="tree to scan with --externs")
    ap.add_argument("--data-dir", metavar="DIR",
                    help="audit EVERY .cpp in DIR (default single --src file); use src/data to cover "
                         "the float, int and string definition TUs in one run")
    ap.add_argument("--emit", metavar="PATH",
                    help="with --externs, write the batch file (JSON) a definition run can consume")
    ap.add_argument("--ledger", default="docs/evidence/_audit/link_buckets_1015g_b.json",
                    help="unresolved-link ledger used to confirm a name is actually open")
    args = ap.parse_args()

    buf = open(EXE, "rb").read()
    _base, secs = load_sections(buf)

    paths = ([os.path.join(args.data_dir, f) for f in sorted(os.listdir(args.data_dir))
              if f.endswith(".cpp")] if args.data_dir else [args.src])
    rows, skipped = [], []
    for path in paths:
        got, miss = scan_definitions(path)
        rows += [g + (path,) for g in got]
        skipped += [(no, s, path) for no, s in miss]
    if skipped:
        print("UNPARSED DEFINITIONS -- %d line(s) look like pool definitions but did not match the"
              " expected '<type> <name> = <value>; // 0xADDR (bits 0x...)' form. They were NOT audited,"
              " so the counts below are NOT a clean bill of health:" % len(skipped))
        for no, s, path in skipped:
            print("    %s:%d %s" % (path.replace(os.sep, "/"), no, s[:140]))

    by_addr = {}
    bad = 0
    uninit_ok = []
    kinds = {}
    for no, kind, name, addr, literal, claim_bits, path in rows:
        kinds[kind] = kinds.get(kind, 0) + 1
        want = c_string(literal) if kind == "string" else None
        n = len(want) if want is not None else 4
        raw = read(buf, secs, addr, n)
        by_addr.setdefault(addr, []).append(name)
        if raw is None:
            # Past the raw-backed end of .data the image stores NOTHING: the global is zero at load and
            # written at runtime. Defining it as zero is correct; claiming a constant is fabrication.
            claim_zero = (want == b"\x00") if kind == "string" else (
                (bits_of(literal) == 0) if kind == "float" else
                ((int(literal, 16) if literal.lower().startswith("0x") else int(literal)) & 0xFFFFFFFF) == 0)
            if claim_zero:
                uninit_ok.append("%s:%d %s @0x%08x" % (path.replace(os.sep, "/"), no, name, addr))
                continue
            bad += 1
            print("FABRICATED %s:%d %s @0x%08x [%s] -- the image stores NO value here (zero at load, "
                  "written at runtime), but this definition claims %r"
                  % (path.replace(os.sep, "/"), no, name, addr, kind, literal))
            continue
        og = struct.unpack("<I", raw)[0] if len(raw) == 4 else None
        problems = []
        if kind != "string" and len(raw) != 4:
            problems.append("read %d bytes for a 4-byte definition (tool bug)" % len(raw))
        if kind == "float":
            val_bits = bits_of(literal)
            if claim_bits is not None and val_bits != claim_bits:
                problems.append("literal bits 0x%08x != comment bits 0x%08x" % (val_bits, claim_bits))
            if claim_bits is not None and claim_bits != og:
                problems.append("comment bits 0x%08x != retail 0x%08x" % (claim_bits, og))
            if val_bits != og:
                problems.append("VALUE WRONG: literal 0x%08x (%r) vs retail 0x%08x (%r)"
                                % (val_bits, struct.unpack("<f", struct.pack("<I", val_bits))[0],
                                   og, struct.unpack("<f", struct.pack("<I", og))[0]))
        elif kind == "int":
            got = int(literal, 16) if literal.lower().startswith("0x") else int(literal)
            got &= 0xFFFFFFFF
            if claim_bits is not None and got != claim_bits:
                problems.append("literal 0x%08x != comment bits 0x%08x" % (got, claim_bits))
            if got != og:
                problems.append("VALUE WRONG: literal %d (0x%08x) vs retail %d (0x%08x)"
                                % (struct.unpack("<i", struct.pack("<I", got))[0], got,
                                   struct.unpack("<i", struct.pack("<I", og))[0], og))
        else:
            if want != raw:
                at = next((i for i in range(min(len(want), len(raw))) if want[i] != raw[i]),
                          min(len(want), len(raw)))
                problems.append("VALUE WRONG: literal %r (%s) vs retail %r, first difference at +%d"
                                % (literal, want.hex(), raw, at))
        if problems:
            bad += 1
            print("MISMATCH %s:%d %s @0x%08x [%s]"
                  % (path.replace(os.sep, "/"), no, name, addr, kind))
            for q in problems:
                print("    -", q)

    dupes = {a: n for a, n in by_addr.items() if len(n) > 1}
    print("checked %d definitions %s in %d file(s) under %s"
          % (len(rows), sorted(kinds.items()), len(paths),
             args.data_dir or os.path.dirname(args.src)))
    print("bad %d%s" % (bad, "  (plus %d UNPARSED line(s) above)" % len(skipped) if skipped else ""))
    if dupes:
        print("ADDRESS ALIASES (one OG slot, several objects):")
        for a, n in sorted(dupes.items()):
            print("    0x%08x: %s" % (a, ", ".join(n)))
    else:
        print("address aliases in these files: none")
    if uninit_ok:
        print("zero-at-load globals defined as 0 (correct, %d): %s"
              % (len(uninit_ok), ", ".join(uninit_ok)))

    if not args.externs:
        return 1 if (bad or skipped) else 0

    # Mode 2: the alias backlog across the whole tree. The OG has ONE anonymous pool scalar at an
    # address; TUs invent one `extern float <role>` name each, and every name that nobody defines is an
    # unresolved external. Report each address whose declared names outnumber its definitions.
    EXT = re.compile(r"extern\s+(?:const\s+)?float\s+(?P<name>\w+)\s*;[^\n]*?"
                     r"(?P<addr>0x[0-9a-fA-F]{6,8})")
    decls = {}
    for root, dirs, files in os.walk(args.tree):
        dirs[:] = [d for d in dirs if d not in ("build", "__pycache__")]
        for fn in files:
            if not fn.endswith((".cpp", ".h")):
                continue
            path = os.path.join(root, fn)
            try:
                lines = open(path, encoding="utf-8", errors="replace").read().split("\n")
            except OSError:
                continue
            for no, line in enumerate(lines, 1):
                m = EXT.search(line)
                if m:
                    decls.setdefault(int(m.group("addr"), 16), []).append(
                        (m.group("name"), "%s:%d" % (path.replace(os.sep, "/"), no)))
    defined = {}
    # rows are the 7-tuples scan_definitions() produces plus the path -- (no, kind, name, addr, literal,
    # claim_bits, path) -- and addr is ALREADY an int, so the old 2-tuple unpack raised
    # "ValueError: too many values to unpack (expected 2, got 7)" and --externs could never run (filed by
    # implnet8-1 2026-10-21, reproduced by the coordinator the same day).
    for _no, _kind, name, addr, _literal, _claim_bits, _path in rows:
        defined.setdefault(addr, []).append(name)

    gaps = []
    for addr, names in sorted(decls.items()):
        uniq = {}
        for nm, loc in names:
            uniq.setdefault(nm, loc)
        have = set(defined.get(addr, []))
        missing = [(nm, loc) for nm, loc in sorted(uniq.items()) if nm not in have]
        if missing:
            gaps.append((addr, sorted(have), missing))
    print("")
    print("=== EXTERN ALIAS BACKLOG (tree: %s) ===" % args.tree)
    print("addresses with extern names: %d ; with an undefined name: %d ; undefined names: %d"
          % (len(decls), len(gaps), sum(len(g[2]) for g in gaps)))
    ledger_names = set()
    if os.path.exists(args.ledger):
        blob = open(args.ledger, encoding="utf-8", errors="replace").read()
        for nm in (n for addr, have, miss in gaps for n, _loc in miss):
            if ('"%s"' % nm) in blob or ("?%s@@" % nm) in blob:
                ledger_names.add(nm)

    batch = []
    for addr, have, missing in gaps:
        raw = read(buf, secs, addr, 4)
        og = struct.unpack("<I", raw)[0] if raw else None
        for nm, loc in missing:
            entry = {"name": nm, "addr": "0x%08x" % addr, "site": loc,
                     "already_defined_at_addr": have,
                     "in_unresolved_ledger": nm in ledger_names,
                     "og_bits": None if og is None else "0x%08x" % og,
                     "og_value": None if og is None else repr(
                         struct.unpack("<f", struct.pack("<I", og))[0]),
                     "class": ("UNINIT-zero-at-load" if og is None
                               else ("read-only-pool-constant" if addr < 0x0053d000
                                     else "data-global-initial-value"))}
            batch.append(entry)
            print("0x%08x %-28s defined=%s og=%s %s" % (
                addr, nm, ",".join(have) or "-", entry["og_bits"] or "UNINIT", entry["class"]))

    by_class = {}
    for e in batch:
        by_class.setdefault(e["class"], [0, 0])
        by_class[e["class"]][0] += 1
        if e["in_unresolved_ledger"]:
            by_class[e["class"]][1] += 1
    print("batch: %d undefined names, %d confirmed open in %s"
          % (len(batch), sum(1 for e in batch if e["in_unresolved_ledger"]),
             os.path.basename(args.ledger)))
    for k, (n, m) in sorted(by_class.items()):
        print("    %-24s %3d names, %3d confirmed open" % (k, n, m))

    if args.emit:
        import json as _json
        with open(args.emit, "w", encoding="utf-8", newline="\n") as fh:
            _json.dump({"generated_by": "tools/audit_pool_constants.py --externs --emit",
                        "ledger": args.ledger, "totals": by_class, "items": batch},
                       fh, indent=1, ensure_ascii=False)
            fh.write("\n")
        print("wrote %s" % args.emit)
    return 1 if (bad or skipped) else 0


if __name__ == "__main__":
    sys.exit(main())
