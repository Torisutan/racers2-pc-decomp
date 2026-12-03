import json, os
SCR = os.environ["TEMP"] + r"\claude\C--Games-decompLR2-rep\033c595b-45cc-4980-aaa7-a70aef24f10b\scratchpad"
# LIVE bucketed output, not a scratchpad snapshot. v_alias / v_rank / v_split were all written against a
# captured lg.json; v_alias was repointed at iter-47 and v_rank at iter-74, and this one stayed stale until
# a sweep over every tool caught it -- fixing one sibling and not the others is how this survived ~60
# iterations. Regenerate the input with:
#   python tools/link_gaps.py --json docs/evidence/_audit/link_buckets.json
rows = json.load(open(os.path.join(r'C:\Games\decompLR2.rep', "docs", "evidence", "_audit", "link_buckets.json"),
                     encoding="utf-8"))
fns = {k.lower(): v for k, v in json.load(open(
    r"C:\Games\decompLR2.rep\docs\evidence\_audit\status.json", encoding="utf-8"))["functions"].items()}

same, rename, unknown = [], [], []
for r in rows:
    if not (r["bucket"] == "V" and r["sub"] == "alias"):
        continue
    e = fns.get((r["og_addr"] or "").lower(), {})
    ps2 = e.get("ps2_name") or ""
    real_cls = ps2.split("::")[0] if "::" in ps2 else None
    if not real_cls:
        unknown.append((r, e))
    elif real_cls == r["class"]:
        same.append((r, e))
    else:
        rename.append((r, e))

print("V-aliases %d  =>  SAME-CLASS (declared on the RIGHT class, just unwritten) %d"
      " | TRUE RENAME (wrong class name) %d | no ps2_name %d"
      % (len(same) + len(rename) + len(unknown), len(same), len(rename), len(unknown)))
print("\n--- SAME-CLASS (NOT renames; these need CODE, or are vtable-required decls) ---")
for r, e in sorted(same, key=lambda x: x[0]["class"] or ""):
    print("  %-34s %s  state=%s" % ((r["class"] or "") + "::" + (r["member"] or ""),
                                     r["og_addr"], e.get("state")))
print("\n--- TRUE RENAMES (the remaining real seam) ---")
for r, e in sorted(rename, key=lambda x: x[0]["class"] or ""):
    print("  %-34s -> %-46s %s" % ((r["class"] or "") + "::" + (r["member"] or ""),
                                    e.get("ps2_name"), e.get("src")))
