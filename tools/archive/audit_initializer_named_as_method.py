#!/usr/bin/env python
"""Is any row that the CRT calls as a dynamic initializer NAMED as a class method?

WHY (t1079). t1078 found 0x00478830 rowed `cQuadRing::Render()` when it is a file-scope dynamic
initializer -- no `this`, in the CRT table, writing five globals. It had been assigned by a RANK
ALIGNMENT over Laser.cpp's fourteen oracle entries ("FOUR BODIES, FOUR NAMES, EXACT ORACLE ORDER"):
the tiling was flush *because* a non-member sat in the address range and got counted.

That is a testable class, not a one-off. The CRT table names ~950 addresses that are, by
construction, file-scope initializers rather than members of any class. A row at one of those
addresses carrying a `Class::Method(...)` name is a candidate for the same error.

⚠ NOT EVERY HIT IS A DEFECT, AND THE TOOL SAYS SO. Two legitimate shapes land here:
  * a REGISTRATION CTOR -- `cRegisterX::cRegisterX()` really is both a table entry and a class ctor
    (76 of them, banked t1069). A ctor whose class matches its own name is expected.
  * any other genuine class ctor or static-init member the compiler routed through the table.
So the report separates `ctor (name == class)` from `NON-CTOR METHOD`, and only the latter is the
t1078 shape.

CONTROL: 0x00478830 must NOT appear once t1078's correction is in (it is now named as an
initializer), and the 76 registration ctors must all land in the benign ctor bucket.

Usage: python tools/audit_initializer_named_as_method.py
"""
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
DLO, DHI, DVA, DRAW = 0x0053d004, 0x0053dee4, 0x0053d000, 0x13d000
METHOD = re.compile(r'^([A-Za-z_]\w*)::(~?[A-Za-z_]\w*)\s*\(')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    pe = open(PE, 'rb').read()
    tx = pe[TRO:TRO + TLEN]
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    bodies = set()
    for a in range(DLO, DHI, 4):
        w = struct.unpack_from('<I', pe, DRAW + (a - DVA))[0]
        if TVA <= w < TVA + TLEN:
            h = tx[w - TVA:w - TVA + 5]
            bodies.add(w + 0x10 if h in (b'\xe9\x0b\x00\x00\x00', b'\xe8\x0b\x00\x00\x00') else w)

    ctors, methods = [], []
    for k, v in st.items():
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        if not m:
            continue
        a = int(m.group(1), 16)
        if a not in bodies:
            continue
        nm = (v.get('ps2_name') or '').strip()
        mm = METHOD.match(nm)
        if not mm:
            continue
        cls, meth = mm.group(1), mm.group(2)
        (ctors if meth.lstrip('~') == cls else methods).append((a, cls, meth, nm, v))

    out('CRT-called initializer bodies            : %d' % len(bodies))
    out('  rowed with a Class::Method(...) name   : %d' % (len(ctors) + len(methods)))
    out('    ctor/dtor (name == class) - expected : %d' % len(ctors))
    out('    NON-CTOR METHOD - the t1078 shape    : %d' % len(methods))
    out('')
    for a, cls, meth, nm, v in sorted(methods):
        out('  0x%08x  %-52s state=%s' % (a, nm[:52], v.get('state')))
        out('        owner=%s  ps2_addr=%s' % (v.get('owner'), v.get('ps2_addr')))
    out('')
    out('CONTROLS')
    fixed = 0x00478830 in [a for a, _c, _m, _n, _v in methods]
    out('  t1078 case 0x00478830 still flagged as a method: %s  %s'
        % (fixed, '*** FAIL ***' if fixed else 'PASS (its correction is in)'))
    # ⛔ THE EXPECTED VALUE HERE WAS "70+" ON FIRST WRITING AND THAT NUMBER WAS INVENTED, NOT
    # MEASURED (the third such case this session). Measured, it was 65: t1069 established 76 BODIES
    # of the registration shape, and 11 were still rowed under descriptive prose rather than a ctor
    # name -- under-named, not wrong. t1079 renamed those 11 to their attested wrappers, so the
    # measured value is now 76 == every body of the shape. The expectation was moved BECAUSE the
    # change was deliberate and verified, not to make a red line go green.
    reg = sum(1 for _a, c, m, _n, _v in ctors if c.startswith('cRegister'))
    out('  rows named cRegisterX::cRegisterX()            : %d  %s'
        % (reg, 'PASS' if reg == 76 else '*** CHANGED -- re-measure, do not adjust ***'))
    out('     (all 76 bodies of the registration shape now carry their ctor name, t1079)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
