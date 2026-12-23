import json, os
# Reads the LIVE build_link output. It used to read a scratchpad snapshot (lg.json) captured when this tool
# was written, which silently went ~35 iterations stale and listed symbols that had already been closed --
# regenerate with: python tools/build_link.py --dir src --recursive --quiet --inc <abs include>
#                                             --json docs/evidence/_audit/link_gaps.json
# NOTE the two files are DIFFERENT formats: build_link's link_gaps.json holds raw
# {undecorated, decorated, refs}; the bucket/sub fields this tool needs are added by link_gaps.py, whose
# --json is an OUTPUT path. Never point that output at link_gaps.json -- it would clobber its own input.
GAPS = r"C:\Games\decompLR2.rep\docs\evidence\_audit\link_buckets.json"
rows = json.load(open(GAPS, encoding="utf-8"))
fns = json.load(open(r"C:\Games\decompLR2.rep\docs\evidence\_audit\status.json", encoding="utf-8")).get("functions", {})
fns = {k.lower(): v for k, v in fns.items()}

al = [r for r in rows if r["bucket"] == "V" and r["sub"] == "alias"]
im = [r for r in rows if r["bucket"] == "V" and r["sub"] == "impl"]
print("V alias=%d impl=%d" % (len(al), len(im)))
print()
print("%-12s %-4s %-46s %s" % ("ADDR", "refs", "UNRESOLVED NAME", "ALREADY IMPLEMENTED AS"))
for r in sorted(al, key=lambda x: (x["og_addr"] or "")):
    ent = fns.get((r["og_addr"] or "").lower(), {})
    print("%-12s %-4d %-46s %s  [%s]" % (r["og_addr"], r["nrefs"],
          ((r["class"] or "") + "::" + (r["member"] or ""))[:46],
          ent.get("src", "?"), ent.get("state", "?")))
