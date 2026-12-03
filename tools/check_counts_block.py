#!/usr/bin/env python
"""Gate: status.json["counts"] must agree with the rows actually in status.json["functions"].

Why this exists. On 2026-10-19 the coordinator measured the ledger at 6,282 rows with
REIMPLEMENTED=564 and IDENTIFIED=3,557, while the cached summary block said total_tracked=6,281,
REIMPLEMENTED=563, IDENTIFIED=3,558, and did not mention the BLOCKED state at all. A banked
function had moved state without the summary moving with it. Nothing failed.

That matters for two reasons: (1) a human or a report that quotes status.json["counts"] publishes
numbers that disagree with the ledger; (2) the drift was invisible because every existing gate
looks at form, addresses, or goldens -- none of them compares this cached block to the data it
summarises. This tool closes that gap. It is additive: it edits nothing and writes nothing.

Verdicts:
  COUNTS OK      every number in counts agrees with a fresh recount of functions.
  COUNTS STALE   one or more numbers drift. Exit 1. Names the exact field, cached value, actual.
  COUNTS MISSING the counts block or its by_state child is absent. Exit 1.
A MISSING state key in by_state is reported as stale, which is exactly the BLOCKED case above.
"""
import json,os,sys

AUD=os.path.join("docs","evidence","_audit")
LEDGER=os.environ.get("OPS_STATUS_JSON") or os.path.join(AUD,"status.json")

def size_of(v):
    try: return int((v.get("pc_size") or "0").strip(),16)
    except Exception: return 0

def main():
    st=json.load(open(LEDGER,encoding="utf-8-sig"))
    fns=st["functions"]
    actual_states={}
    for v in fns.values():
        s=v.get("state","?"); actual_states[s]=actual_states.get(s,0)+1
    c=st.get("counts")
    print("counts gate  ledger %s  rows %d  bytes %s"%(LEDGER,len(fns),
          format(sum(size_of(v) for v in fns.values()),",")))
    if not isinstance(c,dict) or not isinstance(c.get("by_state"),dict):
        print("COUNTS MISSING: no counts.by_state block to check against."); return 1
    bad=[]
    if c.get("total_tracked")!=len(fns):
        bad.append(("counts.total_tracked",c.get("total_tracked"),len(fns)))
    cached=c["by_state"]
    for s in sorted(set(list(cached)+list(actual_states))):
        if cached.get(s,0)!=actual_states.get(s,0):
            bad.append(("counts.by_state.%s"%s,cached.get(s,"ABSENT"),actual_states.get(s,0)))
    for k,v,a in bad:
        print("  STALE %-28s cached=%s actual=%s"%(k,v,a))
    if bad:
        print("COUNTS STALE -- %d field(s). Recompute from functions, do not hand-edit toward a guess."%len(bad))
        return 1
    print("COUNTS OK -- total_tracked and every by_state entry match a fresh recount.")
    return 0

if __name__=="__main__":
    sys.exit(main())
