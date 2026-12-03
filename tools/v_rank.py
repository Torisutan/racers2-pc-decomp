import json, os, re, glob, collections
ROOT = r"C:\Games\decompLR2.rep"
# Reads the LIVE bucketed output of link_gaps.py. It used to read a scratchpad snapshot (lg.json) captured
# when this tool was written -- the SAME defect fixed in v_alias.py, which was fixed there and NOT here, so
# this one kept reporting from a ~60-iteration-stale file and listed view members whose call sites had long
# since been routed to the real class. Regenerate the input with:
#   python tools/link_gaps.py --json docs/evidence/_audit/link_buckets.json
#
# CAVEAT that matters more than the staleness: a row here is a DECLARATION, not necessarily an unresolved
# SYMBOL. A declared-only member that nothing calls costs nothing -- deleting it closes zero. Check the
# candidate against link_gaps.json before treating a row as work.
rows = json.load(open(os.path.join(ROOT, "docs", "evidence", "_audit", "link_buckets.json"), encoding="utf-8"))
fns = {k.lower(): v for k, v in json.load(open(os.path.join(ROOT, "docs", "evidence", "_audit", "status.json"),
                                              encoding="utf-8"))["functions"].items()}
al = [r for r in rows if r["bucket"] == "V" and r["sub"] == "alias"]

# where is each view class declared, and is that declaration tagged [inferred]?
files = glob.glob(os.path.join(ROOT, "include", "*.h")) + glob.glob(os.path.join(ROOT, "src", "*", "*.cpp"))
text = {p: open(p, "rb").read().decode("utf-8") for p in files}
def find_decl(cls):
    rx = re.compile(r"struct\s+" + re.escape(cls) + r"\b")
    for p, t in text.items():
        m = rx.search(t)
        if m:
            # the struct body: from the match to the next "};"
            end = t.find("};", m.start())
            return os.path.relpath(p, ROOT), t[m.start():end if end > 0 else m.start() + 400]
    return None, ""

g = collections.defaultdict(list)
for r in al:
    g[r["class"]].append(r)

out = []
for cls, rs in g.items():
    loc, body = find_decl(cls)
    inferred = body.lower().count("[inferred]")
    out.append((len(rs), inferred, cls, loc, rs))
out.sort(key=lambda x: (-x[1], -x[0]))
print("remaining V-aliases: %d across %d view classes\n" % (len(al), len(g)))
print("%-3s %-4s %-30s %s" % ("n", "inf", "VIEW CLASS", "DECLARED IN"))
for n, inf, cls, loc, rs in out:
    print("%-3d %-4d %-30s %s" % (n, inf, cls, loc))
    for r in rs:
        e = fns.get((r["og_addr"] or "").lower(), {})
        print("        %s %-34s -> %s" % (r["og_addr"], r["member"], e.get("ps2_name", "?")))
