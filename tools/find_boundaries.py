"""Recover FUNCTION ENTRY POINTS in a PC address range from the cached whole-exe disassembly.

WHY (mass-pivot iteration 43). Large parts of `.text` have no functions defined in the Ghidra project:
4 of 4 sampled regions holding `atexit` sites came back empty from `functions list`. Ghidra therefore
cannot decompile them and has no xrefs for them, which caps every vein-walk. But the matcher's cached
linear disassembly covers the whole section, so entries can be recovered without Ghidra.

HEURISTIC: an entry is the first instruction after a `ret`/`ret N` followed by alignment padding
(`nop`/0x90 or 0xCC). That is how MSVC lays out consecutive functions. It is a HEURISTIC, not an oracle:
 - it MISSES an entry that follows a `ret` with no padding (common when the next function happens to be
   16-byte aligned already), and
 - it can FIRE inside a function that has padding after an early `ret` (rare at /O2 but possible),
 - and it says nothing about which entries are real functions vs jump-table targets or data.
So use it to generate candidates for `tools/screen_vein.py`, and confirm any survivor by reading the
listing (check the prologue and the terminating `ret`) before creating a Ghidra function at it.

USAGE
    python tools/find_boundaries.py 0x440990 0x441400
"""
import sys, os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M


def entries_in(lo, hi):
    """Return (entry_addr, size) pairs for candidate functions overlapping [lo, hi)."""
    rows = []
    for ln in M.og_disasm_cached():
        mi = M.INSN.match(ln)
        if not mi:
            continue
        a = int(mi.group(1), 16)
        if a < lo - 0x200 or a >= hi + 0x200:
            continue
        rows.append((a, " ".join(mi.group(3).split()).lower()))
    rows.sort()

    entries, pending = [], False
    for a, txt in rows:
        op = txt.split()[0]
        if pending and op not in ('nop', 'int3', '???'):
            entries.append(a)
            pending = False
        if op == 'ret' or op.startswith('ret'):
            pending = True
        elif op in ('nop', 'int3'):
            pass
        elif op == 'jmp' and not pending:
            pass
    out = []
    for i, e in enumerate(entries):
        if not (lo <= e < hi):
            continue
        nxt = entries[i + 1] if i + 1 < len(entries) else hi
        out.append((e, nxt - e))
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    if len(args) < 2:
        print(__doc__)
        return 1
    lo, hi = int(args[0], 16), int(args[1], 16)
    rows = entries_in(lo, hi)
    print('%d candidate entries in 0x%x..0x%x  (HEURISTIC — confirm from the listing)' % (len(rows), lo, hi))
    print('%-12s %6s  %s' % ('entry', 'size', 'note'))
    for e, sz in rows:
        note = 'medium bucket' if 129 <= sz <= 512 else ('leaf' if sz < 129 else 'large')
        print('%-12s %6d  %s' % (hex(e), sz, note))
    if rows:
        print('\nscreen them:  python tools/screen_vein.py %s 0x%x'
              % (' '.join(hex(e) for e, _ in rows), rows[-1][0] + rows[-1][1]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
