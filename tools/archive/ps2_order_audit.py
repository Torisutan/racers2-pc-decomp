"""ps2_order_audit.py -- cross-check our PC function attributions against the PS2 twin's DEFINITION ORDER.

Why this exists (tick 38j, 2026-08-26): three byte-DONE rows in FireWorks.cpp carried ROTATED names for
months. The rotation had been applied consistently to BOTH the manager methods and the class's virtual
declarations, so every call site kept its slot index and not one byte moved -- the matcher cannot see a
consistent permutation. What caught it was that PC and PS2 emit a TU's functions in the SAME source order,
so lining up the two address orders makes a permutation show up as an INVERSION.

The test
--------
For each (our src file, PS2 owner .cpp) group, take every row whose `ps2_name` matches a PS2 `.text`
symbol, sort by PC address, and check the PS2 addresses come out ascending too. A descent means at least
one row in that group is misnamed or mis-attributed.

The artifact class you MUST exclude
-----------------------------------
Raw, the test flags 78 of 189 groups -- almost all noise of one kind. Tiny in-class-defined accessors
(GetObjectSize, GetTotalWeaponEffectTime: PS2 size 0x8..0x24) and `@88@` MI adjustor thunks are emitted at
the FRONT of the PC .obj but at the BACK of the PS2 .text. That is a real toolchain difference, not a
naming error. Dropping thunks and anything under --min-size cuts it to 28 of 147, and those survivors do
NOT share a single shape -- they need reading one at a time.

The OTHER false-positive class: ICF FOLDS (learned the hard way in 38l)
----------------------------------------------------------------------
This build links with `/Gy-`, so one .obj emits ONE contiguous `.text` run -- which makes an INTERLEAVE
between two TUs look like proof of mis-attribution. It is not. When two classes have identical method
bodies the linker FOLDS them to a single address, and that address then legitimately sits inside the other
TU's run while belonging to both. 38l's top lead (WeaponIcespikes vs WeaponOilslick, 0x00485f90 and
0x00488b00) was exactly this, and the fold had already been resolved and recorded in the row's own
`icf_fold` field months earlier.

**Before treating an interleave as mis-attribution: check the row for an `icf_fold` / `alias_goldens`
field, and check whether the address appears in BOTH classes' vtables.** A folded address has two correct
owners.

So: a flagged group is a LEAD, never a verdict. Confirm by reading bodies and by the containment/vtable
evidence before renaming anything (and remember a rename orphans the golden file -- re-bless and delete
the stale .match, or the byte gate goes red with NOINFO).

Usage
-----
    python tools/ps2_order_audit.py                    # default --min-size 0x28, --min-rows 3
    python tools/ps2_order_audit.py --min-size 0       # show the artifact class too
    python tools/ps2_order_audit.py --src src/firework # one file
"""
import argparse
import collections
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json')
PS2SYMS = os.path.join(ROOT, 'tools', 'ps2_symbols.json')


def load_ps2():
    """name -> (addr, size, owner) for .text symbols; ambiguous names are dropped."""
    raw = json.load(open(PS2SYMS))
    out, dup = {}, set()
    for r in raw['functions']:
        if r.get('section') != '.text':
            continue
        n = r.get('name')
        if n in out:
            dup.add(n)
        out[n] = (r['addr'], r.get('size') or 0, r.get('owner'))
    for n in dup:
        out.pop(n, None)
    return out


def load_rows():
    return json.loads(open(STATUS, 'rb').read().decode('latin-1'))['functions']


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--min-size', default='0x28',
                    help='drop PS2 symbols smaller than this (the inline-accessor artifact class)')
    ap.add_argument('--min-rows', type=int, default=3, help='only report groups with at least this many paired rows')
    ap.add_argument('--src', default='', help='only this src path prefix')
    ap.add_argument('--keep-thunks', action='store_true', help='do not drop @nnn@ adjustor thunks')
    args = ap.parse_args()
    minsz = int(args.min_size, 0)

    ps2 = load_ps2()
    groups = collections.defaultdict(list)
    dropped_thunk = dropped_small = unpaired = 0

    for key, r in load_rows().items():
        try:
            pc = int(key.split('#')[0], 16)
        except ValueError:
            continue
        name = (r.get('ps2_name') or '').strip()
        src = (r.get('src') or '').strip()
        if not name or not src:
            continue
        if args.src and not src.startswith(args.src):
            continue
        if name not in ps2:
            unpaired += 1
            continue
        addr, size, owner = ps2[name]
        if '@' in name and not args.keep_thunks:
            dropped_thunk += 1
            continue
        if size < minsz:
            dropped_small += 1
            continue
        groups[(src, owner)].append((pc, name, r.get('state'), addr, size))

    print('min-size 0x%x   dropped: %d thunks, %d small, %d unpaired (no PS2 .text symbol)'
          % (minsz, dropped_thunk, dropped_small, unpaired))

    checked = flagged = 0
    for (src, owner), lst in sorted(groups.items()):
        if len(lst) < args.min_rows:
            continue
        checked += 1
        lst.sort()
        descents = [i for i in range(len(lst) - 1) if lst[i][3] > lst[i + 1][3]]
        if not descents:
            continue
        flagged += 1
        print('')
        print('=' * 96)
        print('INVERSION x%d  src=%s  ps2_owner=%s  (%d paired rows)' % (len(descents), src, owner, len(lst)))
        prev = None
        for pc, name, state, addr, size in lst:
            mark = '  <<<' if prev is not None and addr < prev else ''
            print('   PC 0x%08x  PS2 %8d  sz 0x%-4x %-13s %s%s' % (pc, addr, size, state or '', name, mark))
            prev = addr

    print('')
    print('groups checked (>= %d paired rows): %d ; flagged: %d' % (args.min_rows, checked, flagged))
    print('A FLAG IS A LEAD, NOT A VERDICT -- read the bodies before renaming.')


if __name__ == '__main__':
    main()
