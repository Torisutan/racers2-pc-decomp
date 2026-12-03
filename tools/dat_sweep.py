import os, re, glob, collections, sys
sys.path.insert(0, r"C:\Games\decompLR2.rep\tools")
from collapse_view import rd
ROOT = r"C:\Games\decompLR2.rep"

def bd(l): return l[:-1] if l.endswith("\r") else l

# every `extern <type> DAT_xxxxxxxx;` style DECLARATION (not a comment mention)
decl = re.compile(r"^\s*extern\s+(.+?)\b(DAT_([0-9a-fA-F]{6,8}))\s*(?:\[[^\]]*\])?\s*;")
# and every properly-named extern with an address comment, to find the twin
named = re.compile(r"^\s*extern\s+(?:\"C\"\s+)?(.+?)\b(\w+)\s*(?:\[[^\]]*\])?\s*;\s*//\s*(0x[0-9a-fA-F]{6,8})")

dats, byaddr = [], collections.defaultdict(set)
for f in glob.glob(os.path.join(ROOT, "include", "*.h")) + glob.glob(os.path.join(ROOT, "src", "*", "*.cpp")):
    for i, raw in enumerate(rd(f)):
        l = bd(raw)
        m = decl.match(l)
        if m:
            dats.append((os.path.relpath(f, ROOT), i + 1, m.group(2), "0x%08x" % int(m.group(3), 16),
                         " ".join(m.group(1).split())))
        n = named.match(l)
        if n and not n.group(2).startswith("DAT_"):
            byaddr["0x%08x" % int(n.group(3), 16)].add((n.group(2), " ".join(n.group(1).split())))

print("DAT_ declarations in src/ + include/: %d\n" % len(dats))
print("%-34s %-16s %-12s %s" % ("WHERE", "NAME", "ADDR", "PROPER TWIN AT THAT ADDR"))
for where, ln, name, addr, ty in sorted(dats, key=lambda r: r[3]):
    twin = byaddr.get(addr)
    tw = ", ".join("%s (%s)" % (n, t) for n, t in sorted(twin)) if twin else "-- none --"
    print("%-34s %-16s %-12s %s" % (where + ":" + str(ln), name, addr, tw[:70]))
