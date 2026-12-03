# -*- coding: utf-8 -*-
"""Who owns a .data/.bss address window?  (t1083)

THE QUESTION THIS ANSWERS
-------------------------
A CRT dynamic-initializer run writes a cluster of adjacent globals.  Some of those
destinations are named by the oracle through a consumer; others are read by nothing at
all, so the CONSUMER signal is silent on them.  This tool supplies the second signal:
it measures whether an address window is a single compiland's data block, by asking who
in `.text` refers into it.

VERDICT SHAPE
-------------
Every `.text` dword reference into the window comes either from a body inside the
initializer run (`--run`) or from a function the ledger already rows to `--owner`
=> the window is that compiland's block, and an unattributed object inside it belongs
to that compiland.  Any reference from a function rowed to a DIFFERENT owner refutes it.

WHAT IT IS NOT
--------------
* It is a LINEAR DWORD SCAN, not a decode.  A straddling immediate can produce a false
  hit.  That can only ADD a foreign-looking host, never remove one, so it can weaken a
  verdict but cannot fabricate one -- read any foreign hit before believing it.
* Unrowed hosts are reported as `(no rowed host)` and counted separately.  A window with
  many of those has not been measured, it has merely not been contradicted.
* It proves CONTAINMENT, not a NAME.  Which oracle symbol an object inside the block is
  still needs the oracle's per-compiland object list.
* ⛔ ITS PRECONDITION -- "a data window belongs to ONE compiland" -- FAILS FOR A CLASS'S
  STATIC MEMBERS WHEN THE CLASS IS SPLIT ACROSS SEVERAL .obj FILES (t1093).  A god
  object like cEventList has methods in Script Parsing.cpp and Script Key Value
  Pairs.cpp as well as Scripted Event List.cpp, and they all touch the same class
  statics, so a window covering those statics returns a pile of correct-but-expected
  FOREIGN hits.  A whole-span window over 0x00572de0..0x00572f80 returned 30 of them;
  narrowing to the initializer run's OWN destinations gave a clean verdict on both
  fragments.  ⭐ SCOPE THE WINDOW TO WHAT THE RUN ACTUALLY WRITES, not to the gap between
  the neighbours -- and if foreign hits appear, READ THEM: "a sibling compiland
  implementing the same class" is a different finding from "the wrong compiland".

ALWAYS PASS `--control`.  The natural control is the word immediately below (or above)
the claimed window: if the method works, that word's references come from the NEIGHBOURING
compiland.  A control that returns the same owner as the target means the boundary is not
where you think it is, and the verdict is void.

  python tools/init_block_owner.py --window 0x00578218:0x005784d0 \
      --run 0x004964e0:0x004966f1 --owner "Bonus Games Common.cpp" \
      --control 0x005781f8:0x005781fc
"""
import argparse
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')

TEXT_VA = 0x00401000


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def rng(s):
    lo, hi = s.split(':')
    return int(lo, 16), int(hi, 16)


def load_rows(path):
    st = json.loads(open(path, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for k, v in st.items():
        a = k.split('#')[0]
        try:
            addr = int(a, 16)
        except ValueError:
            continue
        try:
            size = int(str(v.get('pc_size') or '0'), 16)
        except ValueError:
            size = 0
        rows.append((addr, size, v.get('owner') or '', v.get('ps2_name') or ''))
    rows.sort()
    return rows


def host_of(rows, a):
    best = None
    for addr, size, ow, nm in rows:
        if addr > a:
            break
        if size and a < addr + size:
            best = (addr, ow, nm)
    return best


def text_bounds(pe):
    ph = struct.unpack_from('<I', pe, 0x3C)[0]
    nsec = struct.unpack_from('<H', pe, ph + 6)[0]
    optsz = struct.unpack_from('<H', pe, ph + 20)[0]
    for i in range(nsec):
        o = ph + 24 + optsz + i * 40
        name = pe[o:o + 8].rstrip(b'\x00')
        vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
        if name == b'.text':
            return ro, min(rsz, vsz or rsz), 0x00400000 + va
    raise SystemExit('no .text section')


def context(pe, ro, va0, a, n=10):
    """Raw bytes around a hit, so a reader can see at a glance whether it straddles."""
    i = ro + a - va0
    return ' '.join('%02x' % x for x in pe[i - 2:i + n])


def sweep(pe, ro, size, va0, lo, hi):
    """Every .text dword in [lo, hi).  NOTHING IS FILTERED OUT -- see the module docstring.

    t1085 tried a heuristic here that excluded a hit when the NEXT byte was a call/jmp
    opcode whose target landed in .text, to suppress the 'push reg; call rel32' straddles.
    It was WRONG and was reverted the same tick: a genuine operand 0x0055e8a0 has 0xe8 as
    its SECOND byte, so `mov ecx,0x0055e8a0` matched the test and 12 hits were silently
    dropped, at least two of them real.  A filter that removes evidence has to be validated
    against the evidence it removes.  Suspicious hits are now SHOWN, with their bytes.
    """
    hits = []
    end = ro + size - 4
    i = ro
    while i < end:
        w = struct.unpack_from('<I', pe, i)[0]
        if lo <= w < hi:
            hits.append(va0 + (i - ro))
        i += 1
    return hits


def report(label, hits, rows, run, owner, verbose, pe=None, ro=0, va0=0):
    inrun = 0
    same = 0
    unrowed = []
    foreign = []
    for a in hits:
        if run and run[0] <= a < run[1]:
            inrun += 1
            tag = 'RUN'
        else:
            h = host_of(rows, a)
            if h is None:
                unrowed.append(a)
                tag = '(no rowed host)'
            elif owner and owner.lower() in (h[1] or '').lower():
                same += 1
                tag = 'row ' + h[1]
            else:
                foreign.append((a, h))
                tag = 'FOREIGN ' + (h[1] or '?')
        if verbose:
            out('    0x%08x  %s' % (a, tag))
    out('  %s: %d references -- in-run %d / rowed to owner %d / unrowed host %d / FOREIGN %d'
        % (label, len(hits), inrun, same, len(unrowed), len(foreign)))
    for a, h in foreign:
        out('    FOREIGN 0x%08x  host 0x%08x  owner %s  %s' % (a, h[0], h[1], h[2][:60]))
        if pe is not None:
            out('              bytes [-2..]: %s   <- read this before believing it'
                % context(pe, ro, va0, a))
    for a in unrowed:
        out('    unrowed host for 0x%08x' % a)
    return foreign, unrowed, same


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--window', required=True, help='LO:HI data window, hex')
    ap.add_argument('--run', help='LO:HI initializer-run body range, hex (references from '
                                  'inside the run are expected and not counted as foreign)')
    ap.add_argument('--owner', required=True, help='substring of the claimed owner field')
    ap.add_argument('--control', help='LO:HI window that should resolve to a DIFFERENT owner')
    ap.add_argument('--ledger', default=LEDGER)
    ap.add_argument('-v', '--verbose', action='store_true')
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    ro, size, va0 = text_bounds(pe)
    rows = load_rows(args.ledger)
    win = rng(args.window)
    run = rng(args.run) if args.run else None

    out('.text 0x%08x..0x%08x   ledger rows %d' % (va0, va0 + size, len(rows)))
    out('TARGET window 0x%08x..0x%08x, claimed owner %r' % (win[0], win[1], args.owner))
    foreign, unrowed, same = report('TARGET', sweep(pe, ro, size, va0, *win), rows, run,
                                    args.owner, args.verbose, pe, ro, va0)

    ok_ctl = None
    ctl_empty = False
    if args.control:
        ctl = rng(args.control)
        out('CONTROL window 0x%08x..0x%08x (expected: NOT %r)' % (ctl[0], ctl[1], args.owner))
        chits = sweep(pe, ro, size, va0, *ctl)
        cf, cu, _ = report('CONTROL', chits, rows, None, args.owner, True)
        # for the control, "foreign" means "not the claimed owner", which is what we WANT.
        # t1084: a control window with NO references at all is INCONCLUSIVE, not a failure --
        # an instrument that cannot look proves nothing in either direction, and reporting that
        # as FAIL is the same conflation the EMPTY-intersection lesson warns about.
        ctl_empty = not chits
        ok_ctl = bool(cf)
        if ctl_empty:
            out('  CONTROL INCONCLUSIVE: the control window has NO .text references at all, so it '
                'cannot discriminate. Pick a control window that something actually reads.')
        else:
            out('  CONTROL %s: the control window resolves to %s'
                % ('PASS' if ok_ctl else 'FAIL',
                   'a different owner' if ok_ctl else 'the claimed owner'))

    out('')
    if foreign:
        out('VERDICT: REFUTED -- %d reference(s) from a foreign compiland.' % len(foreign))
        return 1
    if args.control and ctl_empty:
        out('VERDICT: UNCONTROLLED -- the target window is not contradicted, but the control window '
            'was empty and therefore proved nothing. Re-run with a control that has references.')
        return 1
    if args.control and not ok_ctl:
        out('VERDICT: VOID -- the control resolved to the claimed owner too; the boundary is not '
            'where it was claimed.')
        return 1
    if unrowed:
        out('VERDICT: NOT CONTRADICTED, but %d reference(s) have no rowed host -- read those '
            'before calling the window closed.' % len(unrowed))
        return 0
    if same == 0:
        # t1094: if every hit came from inside the run itself, no foreign reference was
        # POSSIBLE and the check could not have failed.  Saying "owned" here is true and
        # worthless -- the same defect as an empty control (t1085), one step over, and it
        # passes silently because "owned" is the good-news branch.
        out('VERDICT: VACUOUS -- every reference into this window came from inside --run, so '
            'nothing outside it was ever tested. The window is NOT CONTRADICTED, but its '
            'attribution has to rest on something else (run membership, the oracle list), and '
            'the row must say so.')
        return 0
    out('VERDICT: the window is owned by %r -- every .text reference into it comes from the '
        'run or from a function rowed to that owner.' % args.owner)
    return 0


if __name__ == '__main__':
    sys.exit(main())
