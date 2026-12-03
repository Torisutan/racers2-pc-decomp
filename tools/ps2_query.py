#!/usr/bin/env python3
"""Query the PS2 symbol scaffold produced by tools/parse_ps2_map.py.

Examples:
  python tools/ps2_query.py owner Memory.cpp        # all symbols in Memory.cpp
  python tools/ps2_query.py owners cMemory          # owners matching substring (ci)
  python tools/ps2_query.py name GetMemory          # symbols whose name matches (ci)
  python tools/ps2_query.py addr 0x2002c0           # symbol covering a PS2 address
  python tools/ps2_query.py class cMemorySystem     # methods of a PS2 class
  python tools/ps2_query.py stats                   # top owners by function count

PS2 addresses are virtual (text base 0x00200000). This is the PS2 naming/layout
oracle for the PC build; it does not contain PC addresses.
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DB_PATH = os.path.join(HERE, "ps2_symbols.json")


def load():
    with open(DB_PATH, "r", encoding="utf-8") as fh:
        return json.load(fh)


def _fmt(rec, kind):
    return f"  {rec['addr']:08X} {rec['size']:6d}  {rec['section']:<7} {rec['name']}"


# LR2.MAP spells a MI adjustor DESTRUCTOR in mangled form (`@88@__dt__10cLegoWheelFv`), which carries
# no `Class::` prefix. A `class` query that matches only the `Class::` prefix therefore answers
# CONFIDENTLY AND INCOMPLETELY: it prints its own count as if it were the class surface, so the caller
# cannot tell that the adjustor dtors are missing. 41 such symbols exist, over 39 classes, and 39 of
# those classes also have `Class::` symbols -- so every one of those 39 answers was an under-report.
# The sibling adjustor-METHOD form (`cCamera::@88@UpdatePhysics()`) DOES carry the prefix and was
# always visible. This closes the mangled half. Mirrors compiland_set.demangle_dtor_thunk.
_ADJ_DTOR = re.compile(r"^@(\d+)@__dt__(\d+)([A-Za-z_]\w*)Fv$")


def class_of(name):
    """The class a symbol belongs to, or None for a free function.

    Handles BOTH spellings LR2.MAP uses for a class member: the demangled `Class::Method()` prefix, and
    the mangled adjustor-dtor form `@N@__dt__<len>ClassFv` whose class name is length-prefixed.
    """
    if "::" in name:
        return name.split("::", 1)[0]
    m = _ADJ_DTOR.match(name)
    if not m:
        return None
    ln, cls = int(m.group(2)), m.group(3)
    if len(cls) < ln:
        return None
    return cls[:ln]


# CONTROLS (mandatory inline asserts for a new parser -- the standing t528 rule). If any of these
# fails the tool refuses to run, so a dead parser can never report a confident wrong answer.
assert class_of("@88@__dt__10cLegoWheelFv") == "cLegoWheel", "the length prefix must be honoured"
assert class_of("@396@__dt__10cLegoWheelFv") == "cLegoWheel", "the @N@ offset must not change the class"
assert class_of("@88@__dt__7cCameraFv") == "cCamera"
assert class_of("cCamera::UpdatePhysics()") == "cCamera"
assert class_of("cCamera::~cCamera()") == "cCamera"
assert class_of("cCamera::@88@UpdatePhysics()") == "cCamera"
assert class_of("operator delete(void*)") is None, "a free function must have no class"
assert class_of("ENTRYPOINT") is None
assert class_of("@88@__dt__99cCameraFv") is None, "a length prefix longer than the token must be refused"
assert class_of("cCamera::~cCamera() [@88@ MI adjustor thunk]") == "cCamera"


def cmd_owner(db, arg):
    by = db["by_owner"]
    # exact, else case-insensitive exact, else error with suggestions
    key = arg
    if key not in by:
        cands = [o for o in by if o.lower() == arg.lower()]
        if cands:
            key = cands[0]
        else:
            print(f"No exact owner '{arg}'. Try: ps2_query.py owners {arg}")
            return 1
    grp = by[key]
    print(f"# {key}: {len(grp['functions'])} functions, {len(grp['data'])} data")
    print("## functions")
    for r in grp["functions"]:
        print(_fmt(r, "f"))
    if grp["data"]:
        print("## data")
        for r in grp["data"]:
            print(_fmt(r, "d"))
    return 0


def cmd_owners(db, arg):
    a = arg.lower()
    hits = sorted(o for o in db["by_owner"] if a in o.lower())
    for o in hits:
        g = db["by_owner"][o]
        print(f"  {o}  ({len(g['functions'])} func, {len(g['data'])} data)")
    print(f"# {len(hits)} owner(s)")
    return 0


def cmd_name(db, arg):
    a = arg.lower()
    hits = [r for r in db["functions"] if a in r["name"].lower()]
    hits += [r for r in db["data"] if a in r["name"].lower()]
    for r in sorted(hits, key=lambda r: r["addr"]):
        print(f"  {r['addr']:08X} {r['size']:6d}  {r['section']:<7} {r['name']}   ({r['owner']})")
    print(f"# {len(hits)} match(es)")
    return 0


def cmd_class(db, arg):
    hits = [r for r in db["functions"] if class_of(r["name"]) == arg]
    mangled = [r for r in hits if "::" not in r["name"]]
    for r in sorted(hits, key=lambda r: r["addr"]):
        note = "   <- mangled MI adjustor dtor (no Class:: prefix in LR2.MAP)" if "::" not in r["name"] else ""
        print(f"  {r['addr']:08X} {r['size']:6d}  {r['name']}   ({r['owner']}){note}")
    print(f"# {len(hits)} method(s) of {arg}"
          + (f"  [{len(hits) - len(mangled)} spelled Class::, {len(mangled)} mangled adjustor dtor]"
             if hits else ""))
    if not hits:
        ci = sorted({c for c in (class_of(r["name"]) for r in db["functions"])
                     if c and c.lower() == arg.lower()})
        if ci:
            print(f"# (no exact match; case-insensitive candidates: {', '.join(ci)})")
    return 0


def cmd_addr(db, arg):
    a = int(arg, 16) if arg.lower().startswith("0x") else int(arg, 16)
    best = None
    for r in db["functions"] + db["data"]:
        if r["addr"] <= a < r["addr"] + max(r["size"], 1):
            if best is None or r["addr"] > best["addr"]:
                best = r
    if best:
        off = a - best["addr"]
        print(f"  {best['addr']:08X}+{off:#x} {best['section']} {best['name']}   ({best['owner']})")
        return 0
    print(f"No symbol covers {a:#08x}")
    return 1


def cmd_stats(db, arg):
    rows = sorted(db["by_owner"].items(), key=lambda kv: -len(kv[1]["functions"]))
    n = int(arg) if arg else 30
    print(f"# top {n} owners by function count")
    for o, g in rows[:n]:
        print(f"  {len(g['functions']):4d}  {o}")
    print(f"# counts: {db['counts']}")
    return 0


CMDS = {
    "owner": cmd_owner, "owners": cmd_owners, "name": cmd_name,
    "class": cmd_class, "addr": cmd_addr, "stats": cmd_stats,
}


def main(argv):
    if len(argv) < 2 or argv[1] not in CMDS:
        print(__doc__)
        return 2
    db = load()
    arg = argv[2] if len(argv) > 2 else ""
    return CMDS[argv[1]](db, arg)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
