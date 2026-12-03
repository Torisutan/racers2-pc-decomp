#!/usr/bin/env python
"""dup_addr_decl.py -- find one OG address declared TWICE inside a single header/TU.

WHY: iter 15 found include/BonusGames.h declaring 0x004971d0 as BOTH a virtual vtable-slot
placeholder (`virtual void vslot23();`) AND a non-virtual named member (`void QuitBonus(int);`).
The virtual one was unresolved at link time while the non-virtual one was defined -- two names for
one function inside ONE file, which no gate catches (header `// 0xADDR` comments are documentation
and reloc operands are masked, so the matcher is blind).

This flags every file where the same `// 0xADDR` appears on 2+ DECLARATION lines. Comment-only
mentions (a line that is entirely a comment) are ignored, so prose references don't create noise.

USAGE
  python tools/dup_addr_decl.py            # report
  python tools/dup_addr_decl.py --min 3    # only addresses declared 3+ times in one file
"""
import argparse, collections, glob, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ADDR = re.compile(r"0x0*([0-9a-fA-F]{5,8})\b")
# a declaration line: has an identifier followed by '(' ... ')' and ends in ';'
DECL = re.compile(r"^\s*(?:virtual\s+|static\s+|extern\s+|inline\s+)*[\w:*&<>,\s]+?"
                  r"(\w+)\s*\([^;]*\)\s*(?:const\s*)?;")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--min", type=int, default=2)
    a = ap.parse_args()

    files = glob.glob(os.path.join(ROOT, "include", "*.h")) + \
            glob.glob(os.path.join(ROOT, "src", "*", "*.cpp"))
    total = 0
    for p in sorted(files):
        try:
            lines = open(p, "rb").read().decode("utf-8").split("\n")
        except Exception:
            continue
        byaddr = collections.defaultdict(list)
        for i, raw in enumerate(lines):
            l = raw[:-1] if raw.endswith("\r") else raw
            if l.lstrip().startswith("//"):
                continue                      # pure prose -- not a declaration
            code = l.split("//")[0]
            m = DECL.match(code)
            if not m:
                continue
            for am in ADDR.finditer(l):
                byaddr["0x%08x" % int(am.group(1), 16)].append((i + 1, m.group(1), l.strip()))
        for addr, hits in sorted(byaddr.items()):
            names = {n for _ln, n, _t in hits}
            if len(hits) >= a.min and len(names) > 1:
                total += 1
                print("%s  %s  declared %d times as %s" %
                      (os.path.relpath(p, ROOT), addr, len(hits), "/".join(sorted(names))))
                for ln, n, t in hits:
                    print("    %5d  %s" % (ln, t[:110]))
    print("\n%d address(es) declared under >1 name inside a single file" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main())
