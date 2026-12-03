#!/usr/bin/env python3
"""spine_audit.py - measure the two defects Phase 0 found, across the whole tree.

The Partitioner pilot (2026-07-17) turned up two things in a TU that was marked COMPLETE:
  1. ONE type with SEVERAL contradictory definitions (scListPtr x3, scPartitioner x3, Vector x2).
     Every extra definition is a link error waiting to happen, and they disagreed on return types.
  2. A FABRICATED class name (scSweepAxis/X/Y) that the PS2 oracle has zero symbols for. The real
     names were scXSpanList/scZSpanList -- and the invented one even had the wrong axis (Y vs Z).

Neither is visible to the per-function match harness. This tool counts both, tree-wide, so the next
TU is picked from data instead of a hunch.

ATTESTATION is decided ONLY by the PS2 oracle (tools/ps2_symbols.json): a name counts as attested if
it appears in LR2.MAP as a class qualifier (`Name::method`) or inside a demangled parameter list
(`(scNodePtr*)`). Nothing is inferred. PC-only subsystems (DX8 render, Win32) legitimately have no PS2
twin -- those are reported separately, NOT as invented.

GATE SEMANTICS (--check), all three halves must pass or the exit code is 1:
  A. REGISTRY   -- a registered spine type defined outside its home (and its one deferred slice).
  B. DUP RATCHET-- the tree-wide duplicate set must not gain a NAME, and a listed type must not gain
                  a DEFINITION. Compared by NAME against `baseline_dup_defs`, so the gate can always
                  point at the type it is complaining about. Types the registry itself sanctions as a
                  documented second definition (`deferred_owners`) are OUT OF SCOPE -- half A calls
                  them not-a-defect, so half B must not count them; the excluded set is reported.
  C. NAMES      -- a class that DECLARES METHODS but is absent from the oracle must not be new. A real
                  class with methods appears in LR2.MAP as `Name::method`; that is how scSweepAxis was
                  caught. Compared by NAME against `naming_baseline` (today PC-only + known debt is
                  grandfathered there -- a blanket ban would be 650 false alarms).
  A baseline that is only a COUNT cannot name anything, so a registry without the named sets is
  UNVERIFIED, which is NOT clean: --check fails until it is seeded once with --update-baseline.

  python tools/spine_audit.py                    # full report (exit 0 BY DESIGN: report, not a gate)
  python tools/spine_audit.py --dups-only        # dup list only (exit 0 BY DESIGN: report, not a gate)
  python tools/spine_audit.py --check            # the gate (A + B + C)
  python tools/spine_audit.py --show-baseline    # what --update-baseline would record; writes nothing
  python tools/spine_audit.py --update-baseline  # seed once / ratchet DOWN; never records a new name
"""
from __future__ import annotations
import argparse, collections, io, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# `struct X {` / `class X : base {` -- a DEFINITION (has a brace), not a forward declaration.
DEF = re.compile(r"^\s*(?:struct|class)\s+([A-Za-z_]\w*)\s*(?::[^{;]*)?\{", re.M)
IDENT = re.compile(r"[A-Za-z_]\w*")

KEYWORDS = set("""void int float double char short long unsigned signed bool const volatile static
inline virtual struct class union enum public private protected operator new delete this true false
size_t __int64 wchar_t template typename namespace""".split())


def cpp_files(*dirs):
    for d in dirs:
        for base, _, names in os.walk(os.path.join(ROOT, d)):
            for n in names:
                if n.endswith((".h", ".hpp", ".cpp", ".c")):
                    yield os.path.join(base, n)


def rel(p):
    return os.path.relpath(p, ROOT).replace("\\", "/")


def load_oracle_vocab():
    """Every type identifier ATTESTED by LR2.MAP. Class qualifiers + demangled parameter types."""
    db = json.load(io.open(os.path.join(ROOT, "tools", "ps2_symbols.json"), encoding="utf-8"))
    vocab, owners = set(), collections.defaultdict(set)
    for rec in db["functions"] + db["data"]:
        name, owner = rec["name"], rec.get("owner") or "?"
        qual = name.split("(")[0]
        if "::" in qual:
            cls = qual.split("::")[0].strip()
            if cls:
                vocab.add(cls)
                owners[cls].add(owner)
        # parameter list: every identifier in it is a type the map attests
        if "(" in name:
            for ident in IDENT.findall(name[name.index("("):]):
                if ident not in KEYWORDS:
                    vocab.add(ident)
    return vocab, owners


REGISTRY = os.path.join(ROOT, "docs", "evidence", "_audit", "spine_registry.json")


def load_registry():
    if not os.path.exists(REGISTRY):
        return None
    return json.load(io.open(REGISTRY, encoding="utf-8"))


def scan_defs():
    """Every brace-bearing type definition under include/ + src/, plus which ones declare methods.

    A type that declares a METHOD is a class the oracle should know by name (LR2.MAP would carry
    `Name::method`); a plain data struct it never mentions is not evidence of anything.
    """
    defs = collections.defaultdict(list)     # type -> [file:line]
    methodful = set()
    for p in cpp_files("include", "src"):
        text = io.open(p, encoding="utf-8", errors="replace").read()
        for m in DEF.finditer(text):
            name = m.group(1)
            defs[name].append(f"{rel(p)}:{text[:m.start()].count(chr(10)) + 1}")
            body = text[m.end():m.end() + 4000]
            depth, end = 1, len(body)
            for i, ch in enumerate(body):
                depth += (ch == "{") - (ch == "}")
                if depth == 0:
                    end = i
                    break
            if re.search(r"\w+\s*\([^)]*\)\s*(?:const)?\s*[;{]", body[:end]):
                methodful.add(name)
    return defs, methodful


def deferred_types(reg):
    """name -> sanctioned second file, for types the registry itself calls documented-not-a-defect.
    Keys starting with `_` are prose comments inside the registry, not types."""
    return {k: v for k, v in (reg.get("deferred_owners") or {}).items() if not k.startswith("_")}


def run_check(defs, dups, methodful, vocab, show):
    """Gate A (registry home) + B (named dup ratchet) + C (named fabricated-name ratchet)."""
    reg = load_registry()
    if reg is None:
        print("no spine_registry.json -- nothing to check", file=sys.stderr)
        return 1
    homes, deferred = reg["homes"], deferred_types(reg)
    ok = True

    # ---- A. registry: a registered type redefined outside its home -------------
    problems = []
    for t, home in homes.items():
        for loc in defs.get(t, []):
            f = loc.rsplit(":", 1)[0]
            if f == home or f == deferred.get(t):
                continue
            problems.append(f"  {t}: defined in {loc} -- expected home {home} "
                             f"(#include it, do not redefine)")
    if problems:
        ok = False
        print("A. SPINE REGISTRY VIOLATIONS -- a unified type was redefined outside its home:")
        print("\n".join(problems))
    else:
        print("A. registry: 0 violations")

    # ---- B. dup ratchet, by NAME, over the scope the registry does NOT excuse --
    judged = {k: v for k, v in dups.items() if k not in deferred}
    exc = {k: v for k, v in dups.items() if k in deferred}
    cur = {k: len(v) for k, v in judged.items()}
    scope = (f"{len(cur)} dup types / {sum(cur.values())} defs")
    if exc:
        scope += (f"  [{len(exc)} types / {sum(len(v) for v in exc.values())} defs EXCLUDED as "
                  f"registry-sanctioned deferred owners: {', '.join(sorted(exc))}]")
    base = reg.get("baseline_dup_defs")
    if show:
        print(f"B. dup ratchet: current scope {scope}; proposed baseline set "
              f"{len(cur)} types / {sum(cur.values())} defs (NOT written)")
    if base is None:
        legacy = (f"legacy counts only: baseline_dups={reg.get('baseline_dups')}, "
                  f"baseline_defs={reg.get('baseline_defs')}")
        print(f"UNVERIFIED: DUP RATCHET UNVERIFIED -- the baseline records {legacy}, not a named "
              f"set, so it cannot name the duplicate it is complaining about.")
        print(f"   current scope: {scope}")
        print("   Seed it once with --update-baseline. UNVERIFIED is NOT clean, so this fails.")
        ok = False
    else:
        new_types = sorted(set(cur) - set(base))
        grew = sorted(k for k in set(cur) & set(base) if cur[k] > base[k])
        fixed = sorted(set(base) - set(cur))
        shrank = sorted(k for k in set(base) & set(cur) if cur[k] < base[k])
        if new_types:
            ok = False
            print("B. DUP RATCHET REGRESSED -- new duplicate type(s) not in the baseline set:")
            for t in new_types:
                print(f"  + {t}  x{cur[t]}:  " + ", ".join(judged[t]))
        if grew:
            ok = False
            print("B. DUP RATCHET REGRESSED -- an already-duplicated type gained a definition:")
            for t in grew:
                print(f"  + {t}  {base[t]} -> {cur[t]} defs:  " + ", ".join(judged[t]))
        if not (new_types or grew):
            extra = ""
            if fixed or shrank:
                extra = (f"  ({len(fixed) + len(shrank)} baselined type(s) are cleaner than the "
                         f"baseline -- --update-baseline ratchets down)")
            print(f"B. dup ratchet OK: {scope} vs baseline set {len(base)} types / "
                  f"{sum(base.values())} defs{extra}")

    # ---- C. fabricated names: methodful classes absent from the oracle ---------
    unatt_cls = sorted(k for k in defs if k not in vocab and k in methodful)
    nbase = reg.get("naming_baseline")
    if show:
        print(f"C. names: current unattested methodful classes {len(unatt_cls)}; proposed naming "
              f"baseline {len(unatt_cls)} names (NOT written)")
    if nbase is None:
        print(f"UNVERIFIED: NAMING CHECK UNVERIFIED -- no `naming_baseline` set in the registry "
              f"({len(unatt_cls)} unattested methodful classes on disk, unjudged).")
        print("   VACUOUS: the check cannot fail -- seed it once with --update-baseline.")
        ok = False
    else:
        new_names = sorted(set(unatt_cls) - set(nbase))
        if new_names:
            ok = False
            print(f"C. FABRICATED NAMES -- {len(new_names)} class(es) declare methods but the PS2 "
                  f"oracle has no `Name::method` for them, and they are not in the naming baseline:")
            for t in new_names:
                print(f"  + {t:<34} {defs[t][0]}   [NOT IN ORACLE]")
            print("   Verify each against LR2.MAP: either it is the wrong name (scSweepAxis) or it")
            print("   is genuinely PC-only (DX8/Win32) -- then --update-baseline grandfathers it.")
        else:
            print(f"C. names OK: no new unattested methodful class "
                  f"(baseline {len(nbase)} names grandfathered)")

    if ok:
        print("spine OK: registry 0 violations, dup set clean, naming set clean")
        return 0
    print("\nFix by #include-ing the canonical header / correcting the name against LR2.MAP. "
          "--update-baseline only ever SEEDS or RATCHETS DOWN; it never records a new name.")
    return 1


def update_baseline(reg, cur, unatt_cls):
    """Seed the named sets once, or ratchet them DOWN. Refuses to record a NEW name in either set."""
    changed = False
    base = reg.get("baseline_dup_defs")
    if base is None:
        reg["baseline_dup_defs"] = dict(sorted(cur.items()))
        print(f"baseline SET RECORDED: {len(cur)} dup types / {sum(cur.values())} defs")
        changed = True
    else:
        new_types = sorted(set(cur) - set(base))
        grew = sorted(k for k in set(cur) & set(base) if cur[k] > base[k])
        if new_types or grew:
            print("REFUSED -- the tree gained duplicates; a baseline may only be seeded or lowered.")
            for t in new_types:
                print(f"  + new dup type {t} x{cur[t]}")
            for t in grew:
                print(f"  + {t} {base[t]} -> {cur[t]} defs")
            return 1
        if cur != base:
            print(f"baseline ratcheted DOWN: {len(base)} types / {sum(base.values())} defs -> "
                  f"{len(cur)} types / {sum(cur.values())} defs")
            reg["baseline_dup_defs"] = dict(sorted(cur.items()))
            changed = True
        else:
            print(f"baseline already matches the tree ({len(cur)} types / {sum(cur.values())} defs)")

    nbase = reg.get("naming_baseline")
    if nbase is None:
        reg["naming_baseline"] = sorted(unatt_cls)
        print(f"naming baseline RECORDED: {len(unatt_cls)} grandfathered unattested methodful names")
        changed = True
    else:
        new_names = sorted(set(unatt_cls) - set(nbase))
        if new_names:
            print(f"REFUSED -- {len(new_names)} new unattested methodful class name(s); adjudicate "
                  f"them against LR2.MAP first: {', '.join(new_names[:10])}")
            return 1
        if sorted(unatt_cls) != sorted(nbase):
            print(f"naming baseline ratcheted DOWN: {len(nbase)} -> {len(unatt_cls)} names")
            reg["naming_baseline"] = sorted(unatt_cls)
            changed = True
        else:
            print(f"naming baseline already matches the tree ({len(unatt_cls)} names)")

    if changed:
        reg["baseline_dups"] = len(cur)          # legacy fields kept in sync for readers
        reg["baseline_defs"] = sum(cur.values())
        json.dump(reg, io.open(REGISTRY, "w", encoding="utf-8"), indent=2)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--dups-only", action="store_true")
    ap.add_argument("--check", action="store_true",
                    help="gate: registry home + named dup ratchet + named fabricated-name ratchet")
    ap.add_argument("--update-baseline", action="store_true",
                    help="seed the named sets once, or ratchet them DOWN (never records a new name)")
    ap.add_argument("--show-baseline", action="store_true",
                    help="print what --update-baseline would record; writes nothing")
    a = ap.parse_args()

    vocab, owners = load_oracle_vocab()
    defs, methodful = scan_defs()
    dups = {k: v for k, v in defs.items() if len(v) > 1}

    if a.check or a.update_baseline or a.show_baseline:
        reg = load_registry()
        judged = {k: len(v) for k, v in dups.items() if k not in deferred_types(reg or {})}
        unatt_cls = sorted(k for k in defs if k not in vocab and k in methodful)
        if a.update_baseline:
            if reg is None:
                print("no spine_registry.json -- nothing to seed", file=sys.stderr)
                return 1
            return update_baseline(reg, judged, unatt_cls)
        return run_check(defs, dups, methodful, vocab, a.show_baseline)

    print(f"PS2 oracle vocabulary: {len(vocab)} attested type names\n")
    print("=" * 78)
    print(f"REPORT ONLY (exit 0 by design; the gate is --check)")
    print(f"DUPLICATE DEFINITIONS - {len(dups)} types defined more than once "
          f"({sum(len(v) for v in dups.values())} definitions total)")
    print("=" * 78)
    for k in sorted(dups, key=lambda k: -len(dups[k])):
        mark = "" if k in vocab else "   [NOT IN ORACLE]"
        print(f"\n  {k}  x{len(dups[k])}{mark}")
        for loc in dups[k]:
            print(f"      {loc}")
    if a.dups_only:
        print("\nREPORT ONLY: --dups-only is not a gate; it returns 0 by design. Use --check.")
        return 0

    # The oracle's vocabulary comes from FUNCTION SIGNATURES only, so a purely-internal struct that is
    # never a parameter type will not appear even if its name is genuine. Being unattested is therefore
    # NOT proof of invention for a plain data struct.
    #
    # It IS a strong signal for a type that declares METHODS: a real class with methods would appear in
    # LR2.MAP as `Name::method`. That is exactly how the fabricated scSweepAxis/X/Y were caught. So
    # split the two -- only the methodful ones are a naming-debt worklist. --check GATES this set.
    unatt = sorted(k for k in defs if k not in vocab)
    unatt_cls = [k for k in unatt if k in methodful]
    unatt_pod = [k for k in unatt if k not in methodful]

    print("\n" + "=" * 78)
    print(f"UNATTESTED **CLASSES** (declare methods) - {len(unatt_cls)}   [GATED by --check]")
    print("A real class with methods appears in LR2.MAP as `Name::method`. Absent => the name is")
    print("likely invented (how scSweepAxis was caught) OR the class is PC-only (DX8/Win32, no PS2")
    print("twin). Verify each against the oracle before trusting the name.")
    print("=" * 78)
    for k in unatt_cls:
        print(f"  {k:<36} {defs[k][0]}")

    print("\n" + "=" * 78)
    print(f"unattested plain structs (no methods) - {len(unatt_pod)}  [EXPECTED: the oracle only")
    print("attests types used in function signatures, so internal structs never show up. NOT debt.]")
    print("=" * 78)

    print("\n" + "=" * 78)
    print("SUMMARY")
    print("=" * 78)
    print(f"  types defined              : {len(defs)}")
    print(f"  defined more than once     : {len(dups)}  ({sum(len(v) for v in dups.values())} definitions) <- link blockers")
    print(f"  attested by PS2 oracle     : {len(defs) - len(unatt)}")
    print(f"  unattested, HAS METHODS    : {len(unatt_cls)}  <- naming worklist (invented or PC-only)")
    print(f"  unattested, plain struct   : {len(unatt_pod)}  (expected; not evidence of anything)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
