# -*- coding: utf-8 -*-
"""THE SELF-NAMING INITIALIZER: `sInitCObject{int, String24(""), String24(NAME)}` + `mov ecx,RECV`.
(t1136)

WHY THIS SHAPE IS SPECIAL
-------------------------
Most literals in an initializer body are ASSET PATHS.  They work by aboutness -- the file an
object loads says what the object is FOR -- and the argument needs a closed candidate set
before it finishes (t1123, t1133, t1134).

⭐⭐ An `sInitCObject` is different in kind: it carries the name a `cObject` REGISTERS ITSELF
UNDER, so the string is not evidence about the object, it is the object's own name, written
into it at construction.  And the receiver is explicit -- `mov ecx,<addr>` immediately before
the constructor call -- so nothing is inferred from write clusters or extents either.

    push <"">          ; lea ecx,[esp+X] ; call String24::String24(const char*)
    push <NAME>        ; lea ecx,[esp+Y] ; call String24::String24(const char*)
    mov  [esp+Z], <int>                      ; the leading count
    rep movsd x2                             ; {int, String24, String24} == 0x34
    push <the descriptor>
    mov  ecx, <RECEIVER>                     ; <-- the object, stated outright
    call <its constructor>

WHAT IT REPORTS
---------------
Every table body of that shape, its receiver, its name string and its leading int, plus any
LR2.MAP object whose name matches the string with the `Global ` prefix dropped and `g`
prepended -- the convention t1135 measured on two independent cases (`'Global Pause Mode'` ->
`gPauseMode`, `'Global Overlay Manager'` -> `gOverlayManager`).

⛔ The name match is a CONVENTION, not a rule: it is checked against the oracle, and a body
whose string matches nothing is reported with its string and left unnamed.

THE VERDICT, MEASURED AT t1136
-------------------------------
🏁 **98 bodies image-wide carry this shape, and 97 of them are ALREADY ROWED.**  The bulk are the
registration constructors -- `cRegisterMiniFig::cRegisterMiniFig()` and its ~40 siblings -- whose
string is the CLASS name (`cMiniFig`, `cFlare`, `cBergAIObject`), not an object name.

⛔ **THE `Global X` -> `gX` CONVENTION FIRES EXACTLY TWICE IN THE WHOLE IMAGE**: `gPauseMode` and
`gOverlayManager`, both banked at t1135.  It is not a vein, it is two rows -- and knowing that is
worth more than re-deriving it, because the shape LOOKS like it should scale (98 instances!) and
does not.

⚠ The one unrowed body of the shape is `0x0047e160` (0x11d bytes, receiver `0x00572ca0`, pushes
`'noname'`, `'FFSND'`, `'Empty'`).  It is NOT a plain self-naming initializer: it fills two
separate objects, a 0x34 at `0x00572bf0` and a 0x68 at `0x00572ca0`, and its `.text` neighbours are
Script Parsing.cpp below and Script Trigger.cpp above, so it is not bracketed either.  Left.

  python tools/init_sinitcobject.py
  python tools/init_sinitcobject.py --control
"""
import argparse
import bisect
import collections
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import init_body_extent as E
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
LAY = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\S+)\s+(.*?)\s*\(([^()]*?)\s*\)\s*$')
STR24 = 0x004a2130


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def oracle_objects():
    o = collections.defaultdict(list)
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if m and m.group(3) not in ('.text', '.init', '.ctor', '.dtor'):
            o[m.group(4).strip()].append((m.group(5).strip(), m.group(3), int(m.group(2), 16)))
    return o


def candidates(name):
    """'Global Pause Mode' -> gPauseMode, PauseMode, gGlobalPauseMode, ..."""
    squash = name.replace(' ', '')
    outs = [squash, 'g' + squash]
    if name.lower().startswith('global '):
        rest = name[7:].replace(' ', '')
        outs += [rest, 'g' + rest, 'the' + rest]
    return outs


def scan(img, st):
    rowaddr = sorted(a for a, _k, _v in LV.iter_rows(st))   # every rowed address, BOTH key spellings
    bodies = E.table_bodies(img)
    thunks = sorted(set(w for _t, w in bodies) | set(t for t, _w in bodies))

    def hard(t):
        i = bisect.bisect_right(rowaddr, t)
        a = rowaddr[i] if i < len(rowaddr) else 0x7FFFFFFF
        j = bisect.bisect_right(thunks, t)
        b = thunks[j] if j < len(thunks) else 0x7FFFFFFF
        return min(a, b)

    found = []
    for t, _w in bodies:
        size, op = E.extent(img, t, hard(t))
        if not size or size > 0x200:
            continue
        d = img.rd(t, size)
        lits, recv, ctor, lead = [], None, None, None
        for i in range(size - 5):
            if d[i] == 0x68:
                v = struct.unpack_from('<I', d, i + 1)[0]
                s = img.cstr(v)
                if s is not None:
                    lits.append(s)
            elif d[i] == 0xB9 and i + 10 <= size and d[i + 5] == 0xE8:
                recv = struct.unpack_from('<I', d, i + 1)[0]
                ctor = t + i + 10 + struct.unpack_from('<i', d, i + 6)[0]
            elif d[i] == 0xC7 and d[i + 1] == 0x44:
                lead = struct.unpack_from('<I', d, i + 4)[0]
        named = [s for s in lits if s and len(s) >= 4 and '\\' not in s and s != 'noname']
        if recv and named:
            found.append((t, size, recv, ctor, named[-1], lead))
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=E.LEDGER)
    args = ap.parse_args()
    img = E.Img()
    st = json.loads(open(args.ledger, 'rb').read().decode('latin-1'))['functions']
    objs = oracle_objects()
    rows = scan(img, st)

    out('table bodies of the self-naming sInitCObject shape: %d' % len(rows))
    hit = 0
    for t, size, recv, ctor, name, lead in rows:
        rec = LV.ledger_get(st, t)
        match = [(c, objs[c]) for c in candidates(name) if c in objs]
        tag = 'ROWED' if rec else 'unrowed'
        out('  0x%08x %-7s size 0x%-4x recv 0x%08x int %-4s %r'
            % (t, tag, size, recv, ('%d' % lead) if lead is not None else '?', name[:40]))
        for c, where in match:
            hit += 1
            out('        -> oracle %-26s %s' % (c, where[:2]))
        if rec:
            out('        row: %s' % (rec.get('ps2_name') or '')[:76])
    out('  bodies whose name string matches an oracle object: %d' % hit)

    if args.control:
        out('')
        out('CONTROLS (t1136)')
        want = {0x004bb670: 'gPauseMode', 0x004b2d40: 'gOverlayManager'}
        ok = True
        for t, nm in want.items():
            r = [x for x in rows if x[0] == t]
            got = [c for c in candidates(r[0][4])] if r else []
            good = bool(r) and nm in got and nm in objs
            ok = ok and good
            out('  positive: 0x%08x -> %-18s %s' % (t, nm, 'PASS' if good else 'FAIL'))
        # negative: a body with only an asset path must not be reported as self-naming
        neg = [x for x in rows if '\\' in (x[4] or '')]
        out('  negative: no reported name string contains a path separator   %s'
            % ('PASS' if not neg else 'FAIL'))
        return 0 if (ok and not neg) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
