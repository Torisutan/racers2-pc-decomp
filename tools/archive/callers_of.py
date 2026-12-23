"""List every DIRECT caller of an OG address, and show which are already reconstructed.

WHY (mass-pivot iterations 36 + 42). Veins are how this loop finds work that the worklist cannot see, and
there are two ways to trace one:
  * a SHARED CALLEE reached by a direct `call` -- this tool. `references_to` in Ghidra does the same job,
    but this reads the CACHED whole-exe disasm, so it is free, it covers regions Ghidra has not analysed,
    and it cross-references status.json in the same pass.
  * a shared callee reached by a VCALL -- xrefs and this tool both miss those; scan the disasm for
    `call dword ptr [reg+<slot>]` instead (that is how the batch-draw vein was found).

Useful anchors found so far:
    0x00519f5e  CRT atexit             -> every lazily-initialised function-local static (237 sites).
                                          The guard-byte + value-object + atexit shape byte-matched in
                                          cLegoCarBrick::GetInitOrientation 0x00440070.
    0x004a2fe0  cObject::ShutDownObject   -> derived teardowns
    0x004bcef0  cGeneralStatic::ShutDownObject
    0x004a7cc0  render-group Teardown
    0x004a9b40  cRenderObject::ShutDown

USAGE
    python tools/callers_of.py 0x519f5e            # all callers, with tracked-neighbour annotation
    python tools/callers_of.py 0x519f5e --untracked  # only sites NOT inside an already-tracked function
"""
import sys, os, bisect, json

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import medium_worklist as W

AUD = os.path.join('docs', 'evidence', '_audit', 'status.json')


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    only_untracked = '--untracked' in sys.argv
    if not args:
        print(__doc__)
        return 1
    target = int(args[0], 16)

    calls = W.call_targets()
    sites = sorted(a for a, t in calls.items() if t == target)
    print('%d direct `call 0x%08x` sites' % (len(sites), target))
    if not sites:
        return 0

    d = json.load(open(AUD, encoding='utf-8'))['functions']
    # ⛔ NOT int(a, 16). Some ledger keys carry a disambiguating suffix -- '0x004a2360#sFileName'
    # -- and a bare int() raises ValueError on the first one, killing the tool AFTER it has already
    # printed the site count. Strip at '#', exactly as ka() does everywhere else.
    # ...and sort BY THE ADDRESS ONLY. Stripping the suffix makes '0x004a2360' and
    # '0x004a2360#sFileName' collide, and a bare sorted() then falls through to comparing the two
    # dicts -- TypeError. The tie is real data (an ICF/COMDAT alias pair), not a defect to remove.
    tracked = sorted(((int(a.split('#')[0], 16), v) for a, v in d.items()), key=lambda t: t[0])
    addrs = [t[0] for t in tracked]

    shown = untracked = 0
    print('\n%-12s %-12s %-13s %s' % ('site', 'prev tracked', 'state', 'name / src'))
    for s in sites:
        i = bisect.bisect_right(addrs, s) - 1
        if i < 0:
            untracked += 1
            if not only_untracked:
                continue
            print('%-12s %s' % (hex(s), '(no preceding tracked function)'))
            shown += 1
            continue
        a, v = tracked[i]
        size = int(str(v.get('pc_size') or '0x0'), 16)
        inside = a <= s < a + size
        if not inside:
            untracked += 1
        if only_untracked and inside:
            continue
        print('%-12s %-12s %-13s %s | %s | %s'
              % (hex(s), hex(a), v.get('state'), 'INSIDE' if inside else 'after ',
                 (v.get('ps2_name') or '?')[:42], v.get('src')))
        shown += 1

    print('\n%d of %d sites are NOT inside an already-tracked function.' % (untracked, len(sites)))
    print('NOTE: a site address is a CALL SITE, not a function entry -- resolve the enclosing function '
          'from the Ghidra function list, then batch-screen with tools/screen_vein.py.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
