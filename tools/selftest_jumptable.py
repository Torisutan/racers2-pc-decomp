"""Self-test for tools/jumptable.py (inline switch tables rendered as checked dd/db lines).

Controlled BOTH ways on a real DONE row, cEventList::KeywordCinematic 0x0047d420 (+0x22a: 0x1ec of code,
an 8-entry jump table, a 30-byte index table):
  POSITIVE  retail and obj renderings agree line-for-line and byte-for-byte; the pinned length is the
            full pc_size (554 B).
  NEGATIVE  (1) one jump entry redirected to another case label -> NOT BYTE-OK
            (2) one index byte changed                          -> NOT BYTE-OK
            (3) retail sliced one byte late                     -> no table rendering (no-op), NOT BYTE-OK
  IDENTITY  a function without a table (cEventList::KeywordMobile 0x0047dee0) is returned unchanged.
Run: python tools/selftest_jumptable.py   (exit 0 = all pass)
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M  # noqa: E402
import jumptable as JT        # noqa: E402
import verify_tu as V         # noqa: E402

SRC = "src/parser/ScriptParsing.cpp"
FLAGS = "/nologo /c /O2 /Gd /Gy- /GF- /Zl"
CIN = ("?KeywordCinematic@cEventList@@QAEXXZ", 0x0047D420, 0x22A)
MOB = ("?KeywordMobile@cEventList@@QAEXXZ", 0x0047DEE0, 0x13A)


def main() -> int:
    os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    obj = M.compile_obj(SRC, "sp5", FLAGS, [])
    ob = open(obj, "rb").read()
    coff = M.coff_obj(ob)
    lines = M.disasm(obj, "sp5")
    og_lines = M.og_disasm_cached()
    fails = []

    def check(name, cond):
        print(("PASS " if cond else "FAIL ") + name)
        if not cond:
            fails.append(name)

    func, va, size = CIN
    ours = JT.retile_obj(M.extract_obj_func(lines, func, size), coff, func, size)
    og = JT.retile_retail(M.extract_va_range(og_lines, va, size), va, size, M.retail_read)
    op, up = M.normalize_all(og), M.normalize_all(ours)
    check("positive: retail == obj (BYTE-OK)", V.strict_verdict(op, up)[0] == "BYTE-OK")
    check("positive: pins full pc_size", sum(int(s.rsplit("|", 1)[1]) for s, _ in op) == size)
    check("positive: table rendered (8 dd + 30 db)",
          sum(t[2].startswith("dd ") for t in og) == 8 and sum(t[2].startswith("db ") for t in og) == 30)

    i = next(k for k, t in enumerate(ours) if t[2].startswith("dd "))
    bad = list(ours)
    bad[i] = (bad[i][0], "9b000000", "dd 09Bh")                      # another case label's offset
    check("negative: redirected entry fails", V.strict_verdict(op, M.normalize_all(bad))[0] != "BYTE-OK")
    j = next(k for k, t in enumerate(ours) if t[2].startswith("db "))
    bad = list(ours)
    bad[j] = (bad[j][0], "05", "db 05h")
    check("negative: changed index byte fails", V.strict_verdict(op, M.normalize_all(bad))[0] != "BYTE-OK")
    sh = M.extract_va_range(og_lines, va + 1, size)
    check("negative: shifted slice is not re-rendered",
          JT.retile_retail(sh, va + 1, size, M.retail_read) == sh)

    func, va, size = MOB
    raw = M.extract_obj_func(lines, func, size)
    check("identity: table-less obj fn unchanged", JT.retile_obj(raw, coff, func, size) == raw)
    rog = M.extract_va_range(og_lines, va, size)
    check("identity: table-less retail fn unchanged", JT.retile_retail(rog, va, size, M.retail_read) == rog)
    print(f"{'ALL PASS' if not fails else str(len(fails)) + ' FAILED'}")
    return 1 if fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
