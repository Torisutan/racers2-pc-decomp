# -*- coding: utf-8 -*-
"""Cross-check LR2.MAP's `found in` column against the __sinit_ SYMBOL NAME.

WHY THIS EXISTS
---------------
Every compiland-attribution tool in this tree joins on LR2.MAP's `found in <file>`
column, and nothing has ever checked that column against anything.  It is the one
input we treat as ground truth, so a systematic defect in it would be invisible.

MSVC/MW emits a static-initializer thunk named after the TRANSLATION UNIT:

    3] __sinit_CinematicGameInterfaceLR2.cpp (func,local) found in CinematicGameInterfaceLR2.cpp
       ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^                       ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
       spelled by the COMPILER into the .obj                      computed by the LINKER

Those two spellings travel by different routes, so agreement is a real positive
control on the column, and a disagreement would be a genuine finding.  This is a
check on the ORACLE, not on our ledger -- no status.json field is involved, which
is exactly what makes it worth having (t1271: an instrument keyed on a field we
wrote cannot audit that field).

LIMIT, STATED: only compilands that HAVE a static initializer carry the symbol, so
this validates a SUBSET.  `coverage()` reports how large that subset is; it is not
a tree-wide clean bill.
"""
import os
import re
import sys
import collections

MAP_DEFAULT = 'docs/reference/LR2.MAP'

# `<n>] <symbol> (<kind>) found in <file>`
#
# The symbol is NOT \S+.  This oracle's TU-local symbols embed the source filename
# verbatim, and 100+ of its filenames contain SPACES (`__sinit_Car Builder.cpp`).
# A `(\S+)` here parsed 96 of 592 __sinit_ rows and silently dropped the other 496 --
# exactly the awkward names -- while reporting a clean 96/96.  Anchor on the KIND
# parens instead and let the symbol be non-greedy up to them.
ROW = re.compile(r'^\s*\d+\]\s+(.+?)\s+\(([^()]*)\)\s+found in\s+(.+?)\s*$')
# both the thunk and its `.p`-prefixed data twin name the TU
SINIT = re.compile(r'^\.?p?__sinit_(.+)$')


def sinit_name(symbol):
    """The TU filename a __sinit_ symbol spells, or None if it is not one.

    Handles both spellings the map carries: `__sinit_X.cpp` and `.p__sinit_X.cpp`.
    """
    m = SINIT.match(str(symbol or ''))
    return m.group(1) if m else None


def parse_rows(text):
    """[(symbol, kind, found_in)] for every ADDRESSED row. Address-less rows have
    no `found in` and are correctly skipped -- they are a USE list (t1260)."""
    out = []
    for line in str(text or '').splitlines():
        m = ROW.match(line)
        if m:
            out.append((m.group(1), m.group(2), m.group(3).strip()))
    return out


def check(text):
    """AGREE/DISAGREE over every __sinit_ row.

    Returns (agree, disagree, [(symbol, spelled, found_in)]) for the disagreements.
    """
    agree, bad = 0, []
    for sym, _kind, found in parse_rows(text):
        spelled = sinit_name(sym)
        if spelled is None:
            continue
        if spelled == found:
            agree += 1
        else:
            bad.append((sym, spelled, found))
    return agree, len(bad), bad


def attested_names(text):
    """The set of compiland filenames whose spelling a __sinit_ SYMBOL confirms."""
    names = set()
    for sym, _kind, found in parse_rows(text):
        if sinit_name(sym) is not None:
            names.add(found)
    return names


def spelling_verdict(compiland, text):
    """Is this compiland's filename spelling confirmed by a symbol, not just a column?

    'SYMBOL-ATTESTED' -- a __sinit_ symbol spells this exact filename.
    'NO SINIT'        -- the TU has no static initializer; the column is all we have.
                         NOT a defect, and NOT evidence against the name (t1255: an
                         absent value is a blind spot, not a negative).
    """
    return 'SYMBOL-ATTESTED' if compiland in attested_names(text) else 'NO SINIT'


def coverage(text, all_compilands=None):
    """(n_sinit_compilands, n_compilands_total_or_None) -- state the subset size."""
    n = len(attested_names(text))
    return n, (len(all_compilands) if all_compilands is not None else None)


# ------------------------------------------------------------------ controls
def _controls():
    """Each control names WHAT IT CATCHES (t1247). A check that cannot fail is
    not a check -- c2/c3 are the ones that prove this instrument has teeth."""
    ok, fail = 0, []

    def eq(tag, got, want):
        if got == want:
            return 1
        fail.append('%s: got %r want %r' % (tag, got, want))
        return 0

    AGREES = ('  3] __sinit_Foo.cpp (func,local) found in Foo.cpp\n'
              '  2] .p__sinit_Foo.cpp (object,local) found in Foo.cpp\n')
    # c1: the happy path parses and agrees
    ok += eq('c1 agreeing pair', check(AGREES)[:2], (2, 0))
    # c2: A DISAGREEMENT IS DETECTED -- without this the tool could only ever say 0
    DIS = '  3] __sinit_Foo.cpp (func,local) found in Bar.cpp\n'
    ok += eq('c2 disagreement caught', check(DIS)[:2], (0, 1))
    ok += eq('c2b disagreement reported', check(DIS)[2], [('__sinit_Foo.cpp', 'Foo.cpp', 'Bar.cpp')])
    # c3: a NEAR-MISS spelling must disagree, not be normalised away
    NEAR = '  3] __sinit_scPartitioner.cpp (func,local) found in scPartitionerInfo.cpp\n'
    ok += eq('c3 near-miss is a disagreement', check(NEAR)[1], 1)
    # c4: non-sinit rows are ignored, not counted as agreements
    ok += eq('c4 ordinary rows ignored', check('  5] GetFoo__3barFv (func,global) found in Baz.cpp\n')[:2], (0, 0))
    # c5: the ADDRESS-LESS section has no `found in` and must not parse (t1260)
    ok += eq('c5 address-less row skipped', parse_rows('   __sinit_Foo.cpp (func,local)\n'), [])
    # c6: the `.p` data twin is recognised as a sinit spelling
    ok += eq('c6 .p twin recognised', sinit_name('.p__sinit_Foo.cpp'), 'Foo.cpp')
    ok += eq('c6b plain twin recognised', sinit_name('__sinit_Foo.cpp'), 'Foo.cpp')
    # c7: a symbol that merely CONTAINS the substring is not a sinit symbol
    ok += eq('c7 substring is not a match', sinit_name('x__sinit_Foo.cpp'), None)
    ok += eq('c7b ordinary symbol', sinit_name('__ct__3fooFv'), None)
    # c8: spelling_verdict distinguishes attested from merely-columned
    ok += eq('c8 attested', spelling_verdict('Foo.cpp', AGREES), 'SYMBOL-ATTESTED')
    ok += eq('c8b no sinit is not a defect', spelling_verdict('Other.cpp', AGREES), 'NO SINIT')
    # c9: A FILENAME CONTAINING SPACES SURVIVES.  This control FAILED on the first
    # draft (symbol matched as `\S+`) and that failure is why the tool is correct:
    # the naive form saw 96 of 592 __sinit_ rows and called it 96/96 clean.
    SPACED = '  3] __sinit_Car Builder.cpp (func,local) found in Car Builder.cpp\n'
    ok += eq('c9 spaced filename', check(SPACED)[:2], (1, 0))
    ok += eq('c9b spaced symbol parsed whole',
             parse_rows(SPACED), [('__sinit_Car Builder.cpp', 'func,local', 'Car Builder.cpp')])
    ok += eq('c9c spaced .p twin', sinit_name('.p__sinit_Visualization Objects.cpp'),
             'Visualization Objects.cpp')
    # c9d: a spaced name must still be able to DISAGREE -- the widened regex must not
    # swallow the mismatch by over-matching the symbol into the `found in` text.
    ok += eq('c9d spaced disagreement caught',
             check('  3] __sinit_Car Builder.cpp (func,local) found in Game Data.cpp\n')[1], 1)
    # c10: a mangled symbol is never mistaken for a sinit, spaced neighbours or not
    ok += eq('c10 mangled row parses', parse_rows('  15] __dt__26cFooFv (func,multidef) found in A B.cpp\n'),
             [('__dt__26cFooFv', 'func,multidef', 'A B.cpp')])
    return ok, fail


def main(argv):
    path = MAP_DEFAULT
    if '--map' in argv:
        path = argv[argv.index('--map') + 1]
    if '--control' in argv:
        ok, fail = _controls()
        for f in fail:
            print('FAIL ' + f)
        print('controls: %d/%d %s' % (ok, ok + len(fail), 'PASS' if not fail else 'FAIL'))
        return 0 if not fail else 1

    text = open(path, 'rb').read().decode('latin-1')
    agree, ndis, bad = check(text)
    names = attested_names(text)
    print('LR2.MAP addressed rows parsed : %d' % len(parse_rows(text)))
    print('__sinit_ symbol rows          : %d' % (agree + ndis))
    print('  AGREE with `found in`       : %d' % agree)
    print('  DISAGREE                    : %d' % ndis)
    for s, spelled, found in bad:
        print('     %s  spells %r  but linker says %r' % (s, spelled, found))
    print('compilands whose FILENAME SPELLING a symbol confirms: %d' % len(names))
    if '--names' in argv:
        for n in sorted(names):
            print('   ', n)
    if '--verdict' in argv:
        c = argv[argv.index('--verdict') + 1]
        print('%s -> %s' % (c, spelling_verdict(c, text)))
    return 1 if ndis else 0


if __name__ == '__main__':
    os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    sys.exit(main(sys.argv[1:]))
