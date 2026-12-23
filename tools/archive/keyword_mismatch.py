"""Find types declared `struct` in one file and `class` in another.

WHY IT MATTERS (iter-59, found the hard way): MSVC encodes the class-key in decorated names -- `struct` as U,
`class` as V. A type spelled `struct X` in a header and `class X` in the TU that defines its members produces
DIFFERENT decorated names for the SAME member, so the definition never satisfies the declaration and the symbol
stays unresolved. It compiles cleanly in every TU; only the link shows it, and only as a mystery "missing"
symbol that looks like unwritten code rather than a keyword typo.

Reports every name whose class-key is not consistent across the tree, with the files on each side.
"""
import os, re, glob, collections

ROOT = r"C:\Games\decompLR2.rep"
# Definitions AND forward declarations. Excluding forward declarations was a real blind spot: `class X;` fixes
# the class-key for every decorated name formed in that TU just as firmly as a definition does, so a stray
# `class X;` beside a `struct X { ... }` still splits the symbol. The first run of this tool reported "1
# mismatch", I fixed it, and the duplicate symbol survived -- because the offending spellings were two forward
# declarations in other headers.
DECL = re.compile(r"^\s*(struct|class)\s+([A-Za-z_]\w*)\s*(?::[^;{]*)?[{;]")


def rd(p):
    with open(p, "rb") as f:
        return f.read().decode("utf-8", "replace").split("\n")


def main():
    seen = collections.defaultdict(lambda: collections.defaultdict(list))
    for p in glob.glob(os.path.join(ROOT, "include", "*.h")) + glob.glob(os.path.join(ROOT, "src", "*", "*.cpp")):
        for i, raw in enumerate(rd(p)):
            m = DECL.match(raw[:-1] if raw.endswith("\r") else raw)
            if m:
                seen[m.group(2)][m.group(1)].append("%s:%d" % (os.path.relpath(p, ROOT), i + 1))

    bad = {n: k for n, k in seen.items() if len(k) > 1}
    print("types defined in both `struct` and `class` form: %d\n" % len(bad))
    for n in sorted(bad):
        print("  %s" % n)
        for key in ("struct", "class"):
            for where in bad[n].get(key, []):
                print("      %-6s %s" % (key, where))
    if not bad:
        print("  (none -- class-keys are consistent)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
