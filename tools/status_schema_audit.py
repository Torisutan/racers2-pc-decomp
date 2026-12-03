"""Find status.json entries that audit_bytematch.py cannot verify, because of missing fields.

WHY (iter-72, found the hard way): audit_bytematch resolves each golden BY ADDRESS from the entry's
`pc_addr` / `pc_size`. An entry that has a `golden` but no pc_addr/pc_size is reported NOINFO -- "could not
be checked at all" -- which the gate counts as a FAIL, not a pass. Crucially `verify_tu` still reports such a
golden GREEN, because verify_tu compares the source against the GOLDEN while audit_bytematch compares it
against the OG SLICE. A golden can therefore be green and unverifiable at the same time, and nothing in the
normal loop surfaces that.

Reports, per problem class:
  * has a golden but no pc_addr / no pc_size  -> INVISIBLE TO THE BYTE GATE (the iter-72 defect)
  * has a golden but no `state`               -> may be skipped by state-filtered sweeps
  * pc_size missing or not parseable as hex   -> slice cannot be taken
"""
import json, os, re, sys, collections

STATUS = os.path.join(r"C:\Games\decompLR2.rep", "docs", "evidence", "_audit", "status.json")


def main():
    d = json.load(open(STATUS, encoding="utf-8"))
    fns = d.get("functions", {})
    bad = collections.defaultdict(list)
    for key, e in fns.items():
        if not isinstance(e, dict):
            continue
        has_golden = bool(e.get("golden"))
        if not has_golden:
            continue                      # no golden -> nothing for the byte gate to check
        if not e.get("pc_addr"):
            bad["no pc_addr (INVISIBLE to the byte gate)"].append(key)
        if not e.get("pc_size"):
            bad["no pc_size (slice cannot be taken)"].append(key)
        elif not re.match(r"^0x[0-9a-fA-F]+$", str(e["pc_size"])):
            bad["pc_size not hex: %r" % e["pc_size"]].append(key)
        if not e.get("state"):
            bad["no state"].append(key)

    total = sum(1 for e in fns.values() if isinstance(e, dict) and e.get("golden"))
    print("entries with a golden: %d" % total)
    if not bad:
        print("  all of them carry pc_addr + pc_size + state -- byte gate can see every one")
        return 0
    for why in sorted(bad):
        ks = bad[why]
        print("\n  %-46s %d" % (why, len(ks)))
        for k in sorted(ks)[:20]:
            print("      %s   (%s)" % (k, fns[k].get("src", "?")))
        if len(ks) > 20:
            print("      ... and %d more" % (len(ks) - 20))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
