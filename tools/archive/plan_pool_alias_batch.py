"""plan_pool_alias_batch.py -- turn docs/evidence/_audit/pool-alias-backlog.json into an exact,
mechanically applicable edit plan, so a build-lock holder can close the batch in a few gated passes.

Rules (all derived from the repo's own precedent, see the COLLAPSED 2026-07-30 note at the top of
src/data/PoolConstants.cpp):
  * ONE object per OG address. Every extra TU-invented role name for the same address is collapsed
    onto a single canonical name; collapsing NEVER mints a second object.
  * class=read-only-pool-constant (.rdata 0x0052f000-0x0053d000, no LR2.MAP owner exists for an
    anonymous compiler pool scalar) -> definition goes in src/data/PoolConstants.cpp; every site keeps
    an `extern float <canonical>;` line.
  * class=UNINIT-zero-at-load / data-global-initial-value (.data, writable) -> the OG global belongs to a
    compiland, so the DEFINITION is made by rewriting the declaring line in ONE owning site (chosen as
    the alphabetically first file, so the choice is deterministic) from `extern float x;` to
    `float x = <v>;`. Other sites keep externs.
  * Canonical name: an existing definition at that address wins (no gratuitous rename); otherwise mint
    value+address naming -- `g_<value>_<addr>`, value rendered with '.' as 'pt' -- because that states
    only what is actually known (value and address), which is all a pool scalar has.
Values come from the retail image only (read_data_consts). Nothing here is inferred.

Usage: python tools/plan_pool_alias_batch.py
"""
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from read_data_consts import EXE, load_sections, read  # noqa: E402

BACKLOG = "docs/evidence/_audit/pool-alias-backlog.json"
PLAN = "docs/evidence/_audit/pool-alias-batch-plan.json"
POOL_TU = "src/data/PoolConstants.cpp"
RDATA_LO, RDATA_HI = 0x0052F000, 0x0053D000
DEF_LINE = re.compile(r"^(?:const\s+)?float\s+(\w+)\s*=\s*([^;]+);\s*//\s*(0x[0-9a-fA-F]+)")


def value_tag(v):
    """0.01 -> 'pt01'; 3.5 -> '3pt5'; 0.0 -> 'zero'. Deterministic, no invented role names."""
    s = ("%.8f" % v).rstrip("0")
    if s in ("", "0", "0."):
        return "zero"
    s = s[:-1] if s.endswith(".") else s
    neg = s.startswith("-")
    s = s.lstrip("-")
    if s.startswith("0."):
        s = "pt" + s[2:]
    else:
        s = s.replace(".", "pt")
    return ("neg" if neg else "") + s


def main():
    backlog = json.load(open(BACKLOG, encoding="utf-8"))
    buf = open(EXE, "rb").read()
    _base, secs = load_sections(buf)

    # Existing PoolConstants.cpp definitions, so an already-canonical name is never renamed.
    defined_at = {}
    with open(POOL_TU, encoding="utf-8", errors="replace") as fh:
        pool_lines = fh.read().split("\n")
    for no, line in enumerate(pool_lines, 1):
        m = DEF_LINE.match(line.strip())
        if m:
            defined_at.setdefault(int(m.group(3), 16), []).append((m.group(1), no))

    items = [i for i in backlog["items"] if i.get("in_unresolved_ledger")]
    skipped = [i for i in backlog["items"] if not i.get("in_unresolved_ledger")]

    by_addr = {}
    for it in items:
        by_addr.setdefault(int(it["addr"], 16), []).append(it)

    defs = []
    edits = []
    deferred = []
    for addr in sorted(by_addr):
        rows = sorted(by_addr[addr], key=lambda r: r["site"])
        raw = read(buf, secs, addr, 4)
        og_bits = None if raw is None else struct.unpack("<I", raw)[0]
        og_val = None if og_bits is None else struct.unpack("<f", struct.pack("<I", og_bits))[0]
        is_pool = RDATA_LO <= addr < RDATA_HI
        have = defined_at.get(addr, [])
        if have and og_bits is not None:
            # Cross-check the EXISTING definition's initializer against the retail dword: a defined slot
            # holding the wrong value is a behaviour bug owned by its own queue item, and this plan must
            # not standardise on it. Deferred, not silently rewritten.
            cur = pool_lines[have[0][1] - 1]
            m = DEF_LINE.match(cur.strip())
            lit = m.group(2).strip().rstrip("fF") if m else None
            try:
                cur_bits = struct.unpack("<I", struct.pack("<f", float(lit)))[0]
            except (TypeError, ValueError):
                cur_bits = None
            if cur_bits is not None and cur_bits != og_bits:
                deferred.append({
                    "addr": "0x%08x" % addr, "defined_name": have[0][0],
                    "defined_at": "%s:%d" % (POOL_TU, have[0][1]), "literal": m.group(2).strip(),
                    "literal_bits": "0x%08x" % cur_bits, "retail_bits": "0x%08x" % og_bits,
                    "retail_value": og_val, "aliases_deferred": [r["name"] for r in rows],
                    "note": "the definition exists but stores a value that is NOT the retail dword -- "
                            "a behaviour divergence the instruction gate cannot see. Fix the value and "
                            "the misleading name first (see queue spine-collapse-52f3bc), then re-run "
                            "this plan to pick up the aliases."})
                continue
        if have:
            canonical, def_site = have[0][0], "%s:%d" % (POOL_TU, have[0][1])
            action = "collapse-only (a definition already exists here)"
        elif is_pool:
            canonical = "g_%s_%06x" % (value_tag(og_val), addr)
            def_site = "%s:EOF" % POOL_TU
            action = "define in %s" % POOL_TU
        else:
            # A .data global is MUTABLE state, not a pool literal: naming it after a value would be a
            # lie (it is zero at load and written at runtime). So the owner keeps the name it already
            # uses and the other aliasing TUs adopt that name. No name is invented here.
            canonical = rows[0]["name"]
            def_site = rows[0]["site"]
            action = "define at its owning site (alphabetically first declarer keeps its own name)"

        init = ("0.0f" if og_val is None else
                (repr(og_val) + "f" if abs(og_val) >= 1e-4 or og_val == 0.0 else "0.0f"))
        if og_val is None:
            init = "0.0f"
        defs.append({"addr": "0x%08x" % addr, "canonical": canonical, "class":
                     ("read-only-pool-constant" if is_pool else
                      ("UNINIT-zero-at-load" if og_val is None else "data-global-initial-value")),
                     "og_bits": None if og_bits is None else "0x%08x" % og_bits,
                     "og_value": og_val, "definition_site": def_site, "initializer": init,
                     "action": action,
                     "alias_names": [r["name"] for r in rows],
                     "already_defined": [h[0] for h in have]})

        for r in rows:
            path, _, lineno = r["site"].rpartition(":")
            is_def_site = (r["site"] == def_site and not is_pool and not have)
            if r["name"] == canonical and not is_def_site:
                continue  # this site already carries the canonical name and is not the definer
            try:
                lines = open(path, encoding="utf-8", errors="replace").read().split("\n")
                old = lines[int(lineno) - 1]
            except (OSError, ValueError):
                old = None
            new = None
            if old is not None:
                if is_def_site:
                    # extern declaration -> the definition itself, in the file that owns the global.
                    new, n = re.subn(r"extern\s+(?:const\s+)?float\s+\w+\s*;",
                                     "float %s = %s;" % (canonical, init), old, count=1)
                    if n != 1:
                        new = None
                        r["skip_reason"] = "could not rewrite this extern into a definition"
                else:
                    new = old.replace(r["name"], canonical, 1)
            edits.append({"addr": "0x%08x" % addr, "file": path, "line": int(lineno),
                          "alias": r["name"], "canonical": canonical, "make_definition": is_def_site,
                          "old_line": old, "new_line": new})

    touched = sorted({e["file"] for e in edits})
    out = {"generated_by": "tools/plan_pool_alias_batch.py", "backlog": BACKLOG,
           "totals": {"addresses": len(by_addr), "names_in_plan": len(items),
                      "names_skipped_not_open": len(skipped),
                      "new_definitions": sum(1 for d in defs if not d["already_defined"]),
                      "collapse_only": sum(1 for d in defs if d["already_defined"]),
                      "extern_lines_to_rewrite": len(edits), "files_touched": len(touched)},
           "definitions": defs, "edits": edits, "files_touched": touched,
           "deferred_wrong_value_definitions": deferred}
    with open(PLAN, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(out, fh, indent=1, ensure_ascii=False)
        fh.write("\n")

    t = out["totals"]
    print("addresses %d | names %d (skipped %d not open in the ledger)"
          % (t["addresses"], t["names_in_plan"], t["names_skipped_not_open"]))
    print("new definitions %d | collapse-only onto an existing definition %d"
          % (t["new_definitions"], t["collapse_only"]))
    print("extern lines to rewrite %d across %d files" % (t["extern_lines_to_rewrite"],
                                                          t["files_touched"]))
    missing = [e for e in edits if e["old_line"] is None]
    print("edits whose recorded source line could NOT be re-read (stale line numbers): %d" % len(missing))
    for e in missing[:10]:
        print("   ", e["addr"], e["alias"], e["file"], e["line"])
    undef = [e for e in edits if e["old_line"] is not None and e["new_line"] is None]
    print("edits that could not be turned into an exact replacement (need a human): %d" % len(undef))
    for e in undef[:10]:
        print("   ", e["addr"], e["file"]+":"+str(e["line"]), repr(e["old_line"])[:90])
    bad = [e for e in edits if e["old_line"] is not None and e["alias"] not in e["old_line"]]
    print("edits where the recorded alias is absent from that line: %d" % len(bad))
    for e in bad[:10]:
        print("   ", e["addr"], e["alias"], e["file"], e["line"], repr(e["old_line"])[:90])
    if deferred:
        print("DEFERRED -- defined slot whose value is not the retail dword (fix those first):")
        for d in deferred:
            print("    %s %s = %s (bits %s) but retail is %s (%r); aliases held back: %s"
                  % (d["addr"], d["defined_name"], d["literal"], d["literal_bits"],
                     d["retail_bits"], d["retail_value"], ", ".join(d["aliases_deferred"])))
    print("wrote %s" % PLAN)


if __name__ == "__main__":
    main()
