# -*- coding: utf-8 -*-
"""Find ONE OG address declared under SEVERAL per-TU symbol names.

WHY THIS EXISTS (t1295)
-----------------------
`include/ScratchName.h` was written to collapse FOUR per-TU views of the global at
0x00553888 into one declaration, because C++ data mangling encodes the type -- so
`const char g_x[]` and `char g_x[]` are two SYMBOLS, not two spellings of one.
It closed with the claim *"No ReverbArea CODE references it -- comment only -- so it
costs no symbol."*

A FIFTH view was created afterwards, in the very file that sentence named:

    include/ReverbArea.h:  extern String24 g_reverbDefaultName;   // 0x00553888
    src/reverb/ReverbArea.cpp:  m_name(g_reverbDefaultName.d)   [renamed-from: cReverbArea.cpp]

declared, used, and DEFINED NOWHERE IN THE TREE.  Nothing caught it for 755 ticks
because the collapse lived in a comment and nothing joined on it.

⛔ A COMMENT ASSERTING A GLOBAL ABSENCE IS A MEASUREMENT, AND IT DECAYS.
This makes that particular measurement re-runnable.

WHAT IT DOES, AND WHAT IT DOES NOT
----------------------------------
It reads `extern` declarations in include/ and src/ and takes the OG address from a
hex literal on the SAME LINE (the house convention).  It groups by address and reports
an address carrying more than one distinct declared NAME.

⚠ LIMITS, STATED RATHER THAN IMPLIED:
  * a declaration whose line carries no address is INVISIBLE here -- that is a blind
    spot, not a clean verdict (t1255).  `coverage()` reports how many externs were
    skipped for that reason, so the blind spot is sized rather than assumed.
  * agreeing views are NOT necessarily a defect: a deliberate PC/PS2 pair or a genuine
    second object at one address would look the same.  This RANKS; it does not convict.
  * it does not check whether an extern is ever DEFINED. Different question, not this one.
"""
import os
import re
import sys
import collections

ROOTS = ('include', 'src')
EXTS = ('.h', '.cpp')
# `extern <type...> <name>[...];`  -- the name is the last identifier before [ or ; or =
EXTERN = re.compile(r'^\s*extern\s+(?!"C")(.+?)\s*;')
NAME = re.compile(r'([A-Za-z_][A-Za-z0-9_]*)\s*(?:\[[^\]]*\])?\s*$')
# an OG address: 0x004xxxxx .. 0x007xxxxx, the image's range. 6 hex digits, house style.
ADDR = re.compile(r'0x00([45678][0-9a-fA-F]{5})\b')


def decl_name(decl):
    """The declared symbol name from an extern declaration's body, or None.

    `String24 g_reverbDefaultName` -> g_reverbDefaultName
    `char DAT_553888[]`            -> DAT_553888
    `cReverbHost *g_reverbState`   -> g_reverbState
    A function declaration (has parens) is NOT a data view and returns None.
    """
    d = str(decl or '').strip()
    if '(' in d or ')' in d:
        return None
    m = NAME.search(d)
    return m.group(1) if m else None


def addresses_on(line):
    """Every OG address named on this line, normalised to lowercase 0x00xxxxxx."""
    return ['0x00' + a.lower() for a in ADDR.findall(str(line or ''))]


def scan_text(text, path='<t>'):
    """[(addr, name, path, lineno)] for every addressed extern DATA declaration."""
    out = []
    for i, line in enumerate(str(text or '').split('\n'), 1):
        m = EXTERN.match(line)
        if not m:
            continue
        n = decl_name(m.group(1))
        if not n:
            continue
        for a in addresses_on(line):
            out.append((a, n, path, i))
    return out


def scan_tree(roots=ROOTS):
    rows, skipped = [], 0
    for root in roots:
        for dirpath, _d, fs in os.walk(root):
            if 'goldens' in dirpath:
                continue
            for f in fs:
                if not f.endswith(EXTS):
                    continue
                p = os.path.join(dirpath, f).replace(os.sep, '/')
                try:
                    t = open(p, 'rb').read().decode('latin-1')
                except IOError:
                    continue
                got = scan_text(t, p)
                rows.extend(got)
                for line in t.split('\n'):
                    m = EXTERN.match(line)
                    if m and decl_name(m.group(1)) and not addresses_on(line):
                        skipped += 1
    return rows, skipped


def multi_view(rows):
    """{addr: [(name, path, line)]} for addresses carrying >1 DISTINCT name."""
    by = collections.defaultdict(list)
    for a, n, p, ln in rows:
        by[a].append((n, p, ln))
    return dict((a, v) for a, v in by.items() if len(set(n for n, _p, _l in v)) > 1)


def coverage(rows, skipped):
    return len(rows), skipped


def _controls():
    ok, fail = 0, []

    def eq(tag, got, want):
        if got == want:
            return 1
        fail.append('%s: got %r want %r' % (tag, got, want))
        return 0

    # c1: the exact t1295 defect is detected
    T = ('extern String24 g_reverbDefaultName;   // 0x00553888\n'
         'extern char DAT_553888[];   // 0x00553888\n')
    mv = multi_view(scan_text(T))
    ok += eq('c1 two names one address', sorted(n for n, _p, _l in mv.get('0x00553888', [])),
             ['DAT_553888', 'g_reverbDefaultName'])
    # c2: ONE name repeated across files is NOT a defect (the same declaration, twice)
    T2 = ('extern char DAT_553888[];   // 0x00553888\n'
          'extern char DAT_553888[];   // 0x00553888\n')
    ok += eq('c2 same name twice is clean', multi_view(scan_text(T2)), {})
    # c3: a FUNCTION extern is not a data view
    ok += eq('c3 function extern ignored',
             scan_text('extern void *operator new(unsigned int size);  // 0x004a4190\n'), [])
    ok += eq('c3b decl_name rejects a function', decl_name('void *foo(int)'), None)
    # c4: an array declarator does not become the name
    ok += eq('c4 array declarator', decl_name('char DAT_553888[]'), 'DAT_553888')
    ok += eq('c4b pointer declarator', decl_name('cReverbHost *g_reverbState'), 'g_reverbState')
    # c5: an extern with NO address is COUNTED AS SKIPPED, not silently clean (t1255)
    rows = scan_text('extern int g_nameless;\n')
    ok += eq('c5 unaddressed extern is invisible', rows, [])
    # c6: a non-image address is not an OG address
    ok += eq('c6 out-of-range hex ignored', addresses_on('// 0x00001234'), [])
    ok += eq('c6b in-range hex found', addresses_on('// 0x00553888'), ['0x00553888'])
    # c7: case-insensitive address match normalises
    ok += eq('c7 case normalised', addresses_on('// 0x0055388A'), ['0x0055388a'])
    # c8: `extern "C"` is not a data declaration
    ok += eq('c8 extern C ignored', scan_text('extern "C" int x;  // 0x00553888\n'), [])
    return ok, fail


def main(argv):
    if '--control' in argv:
        ok, fail = _controls()
        for f in fail:
            print('FAIL ' + f)
        print('controls: %d/%d %s' % (ok, ok + len(fail), 'PASS' if not fail else 'FAIL'))
        return 0 if not fail else 1

    rows, skipped = scan_tree()
    mv = multi_view(rows)
    n, sk = coverage(rows, skipped)
    print('addressed extern DATA declarations scanned : %d' % n)
    print('externs with NO address on the line        : %d  (invisible to this sweep)' % sk)
    print('addresses declared under >1 distinct name  : %d' % len(mv))
    for a in sorted(mv):
        print('   %s' % a)
        for nm, p, ln in sorted(mv[a]):
            print('      %-28s %s:%d' % (nm, p, ln))
    return 1 if mv else 0


if __name__ == '__main__':
    os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    sys.exit(main(sys.argv[1:]))
