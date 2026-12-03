"""selftest_va_index.py - prove match_function_2.extract_va_range's address index == the linear scan.

The index (02.12.2026) replaced a per-call regex sweep of the whole-exe listing. The linear reference costs ~1 s
per range, so this control compares a SAMPLE of the candidate ranges against the original linear scan
(_extract_va_range_linear): the first 300 ledger rows' [pc, pc+size) then every 25th candidate, drawn from
  * all ledger rows                             (what the gate actually slices)
  * 2000 random ranges over the listing's span   (incl. ranges landing mid-instruction / in gaps)
  * edge ranges: size 0, size 1, first/last instruction, a range spanning the whole listing
plus the public extract_va_range on 200 ledger rows, and fails on ANY difference (contents or order). Negative control: a deliberately off-by-one slice must
differ, so the comparison itself can fail.

  python tools/selftest_va_index.py        exit 0 = identical everywhere
"""
import os, random, sqlite3, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import match_function_2 as M


def main():
    lines = M.og_disasm_cached()
    print(f"listing: {len(lines)} lines")
    t = time.time(); M._va_index(lines); print(f"index build: {time.time() - t:.2f} s")
    con = sqlite3.connect(os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite"))
    as_int = lambda v: v if isinstance(v, int) else int(str(v), 0)
    rows = [(as_int(pc), as_int(sz)) for pc, sz in con.execute(
        "select pc, size from fn where pc is not null and size is not null and size > 0")]
    _, _, parsed, _, addrs = M._va_index(lines)
    lo_a, hi_a = addrs[0], addrs[-1]
    rnd = random.Random(1234)
    ranges = list(rows)
    ranges += [(rnd.randint(lo_a, hi_a), rnd.randint(0, 0x400)) for _ in range(2000)]
    ranges += [(lo_a, 0), (lo_a, 1), (hi_a, 1), (hi_a, 16), (lo_a, hi_a - lo_a + 16), (lo_a - 16, 32)]
    bad = 0
    t_lin = t_idx = 0.0
    for i, (va, sz) in enumerate(ranges):
        a = time.time(); ref = M._extract_va_range_linear(lines, va, sz) if i < 300 or i % 25 == 0 else None
        t_lin += time.time() - a
        a = time.time()
        _, _, p, order, ad = M._va_index(lines)
        import bisect
        lo, hi = bisect.bisect_left(ad, va), bisect.bisect_left(ad, va + sz)
        got = [(p[j][0], p[j][1].replace(" ", "").lower(), p[j][2]) for j in sorted(order[lo:hi])]
        t_idx += time.time() - a
        if ref is not None and ref != got:
            bad += 1
            if bad <= 5:
                print(f"  DIFF at 0x{va:x}+0x{sz:x}: linear {len(ref)} vs index {len(got)}")
    # the public entry point must agree too (it adds the fail()/desync handling around the same core)
    for va, sz in rows[:200]:
        ref = M._extract_va_range_linear(lines, va, sz)
        if ref and M.extract_va_range(lines, va, sz) != ref:
            bad += 1
    # negative control: shifting the range by one instruction must be detected as different
    va, sz = rows[0]
    neg = M._extract_va_range_linear(lines, va + 1, sz)
    ok_neg = neg != M.extract_va_range(lines, va, sz)
    n_checked = sum(1 for i in range(len(ranges)) if i < 300 or i % 25 == 0)
    print(f"ranges: {len(ranges)} (ledger rows {len(rows)}); linear-compared {n_checked}; diffs {bad}; "
          f"negative control {'FAILS-AS-EXPECTED' if ok_neg else 'WEAK'}")
    print(f"time: linear {t_lin:.1f} s for {n_checked}, index {t_idx:.2f} s for {len(ranges)}")
    rc = 0 if bad == 0 and ok_neg else 1
    print("VA-INDEX SELFTEST:", "OK" if rc == 0 else "FAILED")
    return rc


if __name__ == "__main__":
    sys.exit(main())
