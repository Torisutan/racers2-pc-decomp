#!/usr/bin/env python
"""alias_value.py -- how much burn-down is an alias row ACTUALLY worth?

The alias detectors (link_gaps.py --aliases, method_alias_sweep.py) group *declarations*
that share an OG address. The burn-down metric counts *unresolved externals*, and a symbol
becomes unresolved only when something REFERENCES it. A declared-but-never-used `extern`
costs nothing, so an address carrying N declared names is worth N-1 only if all N are
actually referenced.

Found 2026-07-30 (alias closure iter 24) on 0x00530368: `vt_cOnOff` (MenuItems.h) and
`gSecVt1` (Menu.cpp) share the address, but vt_cOnOff has no users at all and never reaches
the linker. Collapsing it would have been metric-neutral -- a PHANTOM row.

Usage:
    python tools/build_link.py --dir src --recursive --inc <abs include> --quiet --json bl.json
    python tools/alias_value.py --link-json bl.json [--addr 0x00530368 ...]

Reports, per address: every declared name, whether it is REFERENCED (in the unresolved set)
or DEAD (declaration only), and the true win = max(0, referenced - 1).
"""
import argparse
import io
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Addresses are written inconsistently in this tree -- `0x00530368` in headers but `0x530368`
# in Menu.cpp. Match 5-8 hex digits and NORMALISE; an un-normalised regex silently missed the
# gSecVt1 half of 0x00530368 and reported the row as a 1-name phantom (iter 24, caught by
# re-testing against a hand-verified positive).
# The marker may also be Ghidra's `DAT_NNNNNNNN` / `PTR_DAT_NNNNNNNN` form with no `0x` at all --
# link_gaps.py learned that at iter 13 (29 declarations were invisible), but THIS tool was written
# at iter 24 and never did. That blind spot made it report `TRUE REMAINING BURN-DOWN = 0` while
# --aliases still listed 5 addresses: it saw exactly ONE of the two declarations at every one of
# them (gGameMgr, gDeviceResolver x2, gListReallocFlag, gReinitMgr are all documented DAT_-only),
# so each real row looked like a 1-name phantom. That wrong 0 is what closed the data-alias vein.
ADDR_RE = re.compile(r"(?:0x|DAT_)([0-9a-fA-F]{5,8})\b")
IDENT_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")

# Types/keywords that are never the declared name.
NOISE = set("""extern const static struct class union enum unsigned signed int char short long
float double void bool inline volatile register typedef sizeof return if else""".split())


def bare_names(link_json):
    """decorated -> bare identifier, for data symbols in the unresolved list."""
    out = {}
    d = json.load(io.open(link_json, encoding="utf-8"))
    for s in d.get("unresolved", []):
        dec = s.get("decorated", "")
        if dec.startswith("?") and "@@3" in dec:          # C++ data symbol
            name = dec[1:dec.index("@@3")]
        elif dec.startswith("_") and "@" not in dec:      # C linkage
            name = dec[1:]
        else:
            continue                                       # function symbol; not our business
        out.setdefault(name, []).append(s)
    return out


def declared_names(code):
    """The declared OBJECT name(s) on an `extern` line -- not the type names.

    Take the LAST identifier in each comma-separated declarator, which is the object in
    `extern cRenderer *gpRenderer;`, `extern char slizerBank0[]`, and every declarator of
    `extern int gSecVt1, gSecVt2, gSecVt3;`. Scraping every identifier instead reported
    type names (`cBattleView`) as declared objects.
    """
    code = code.split("extern", 1)[-1]
    code = code.split(";")[0]
    out = []
    for part in code.split(","):
        part = part.split("=")[0].split("[")[0]
        ids = [n for n in IDENT_RE.findall(part) if n not in NOISE]
        if ids:
            out.append(ids[-1])
    return out


def scan_decls():
    """address -> [(name, file, line, text)] for every `extern` line carrying an address."""
    by_addr = {}
    for base in ("include", "src"):
        for r, ds, fs in os.walk(os.path.join(ROOT, base)):
            ds[:] = [x for x in ds if x != "goldens"]
            for f in sorted(fs):
                if not f.endswith((".h", ".cpp")):
                    continue
                p = os.path.join(r, f)
                rel = os.path.relpath(p, ROOT)
                for i, line in enumerate(io.open(p, encoding="utf-8", errors="replace").read().split("\n"), 1):
                    code, _, comment = line.partition("//")
                    if "extern" not in code:
                        continue
                    # `extern void Fn(char *name, int layer);` is a FUNCTION declaration --
                    # method_alias_sweep.py owns those. Scraping it here reported its PARAMETER
                    # names as declared objects (`name`, `layer`, `fmt`, `dst`...), inventing
                    # phantom rows out of thin air.
                    if "(" in code:
                        continue
                    addrs = ["0x%08x" % int(h, 16) for h in ADDR_RE.findall(line)]
                    if not addrs:
                        continue
                    names = declared_names(code)
                    # Multi-declarator line with one address per name: pair positionally.
                    # (`extern int gSecVt1, gSecVt2, gSecVt3;  // 0x530368 / 0x530350 / 0x52fafc`)
                    if len(addrs) == len(names) and len(names) > 1:
                        pairs = list(zip(names, addrs))
                    else:
                        pairs = [(n, addrs[0]) for n in names]
                    for n, a in pairs:
                        by_addr.setdefault(a.lower(), []).append((n, rel, i, line.strip()))
    return by_addr


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--link-json", required=True, help="output of build_link.py --json")
    ap.add_argument("--addr", action="append", default=[], help="limit to these addresses")
    ap.add_argument("--all", action="store_true", help="every address with >1 declared name")
    args = ap.parse_args()

    unres = bare_names(args.link_json)
    decls = scan_decls()

    def nsyms(rows):
        names = {n for n, _, _, _ in rows}
        return len({s["decorated"] for n in names if n in unres for s in unres[n]})

    # An address is interesting when it carries >1 declared NAME *or* >1 decorated SYMBOL
    # (the same-name/different-type case, which a name-only test silently drops).
    targets = [a.lower() for a in args.addr] or sorted(
        a for a, v in decls.items()
        if len({n for n, _, _, _ in v}) > 1 or nsyms(v) > 1)

    total_win = 0
    phantom = 0
    for a in targets:
        rows = decls.get(a, [])
        seen, uniq = set(), []
        for n, f, i, t in rows:
            if n not in seen:
                seen.add(n)
                uniq.append((n, f, i, t))
        if not uniq:
            print("%s  -- no declarations found" % a)
            continue
        ref = [u for u in uniq if u[0] in unres]
        dead = [u for u in uniq if u[0] not in unres]
        # Count DECORATED symbols, not bare names. One bare name can be TWO symbols when two
        # TUs give it different types (`sModelTracker gModelTracker` vs `cModelTracker
        # gModelTracker` @0x00579168) -- C++ mangles the type in, so that is a genuine
        # 2-symbol alias that a by-name grouping reports as a single name and skips.
        decorated = {s["decorated"] for u in ref for s in unres[u[0]]}
        win = max(0, len(decorated) - 1)
        total_win += win
        tag = "WIN %d" % win if win else "PHANTOM (worth 0)"
        if not win:
            phantom += 1
        print("%s  %d declared / %d referenced  -> %s" % (a, len(uniq), len(ref), tag))
        for n, f, i, _ in ref:
            for s in unres[n]:
                objs = ",".join(sorted(s.get("refs", [])))
                print("     REFERENCED  %-28s %s:%d   [%s]" % (n, f, i, objs))
                if len(unres[n]) > 1:
                    print("                 ^ %s" % s["decorated"])
        for n, f, i, _ in dead:
            print("     dead decl   %-28s %s:%d" % (n, f, i))
    print("\n%d address(es); %d phantom; TRUE REMAINING BURN-DOWN = %d symbol(s)"
          % (len(targets), phantom, total_win))


if __name__ == "__main__":
    sys.exit(main())
