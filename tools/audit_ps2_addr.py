#!/usr/bin/env python
"""Does every ledger row's (ps2_name, ps2_addr) pair agree with LR2.MAP?

Those two fields together ARE the row's claim about which PS2 function it corresponds to,
so a disagreeing pair is a real contradiction. t910 caught one by hand ("it was silently
claiming a different oracle symbol"); this runs the same check image-wide.

⚠ THE NORMALISER IS THE HARD PART, AND IT FAILED FIRST TIME (t967). Stripping the ledger's
` [@88@ MI adjustor thunk]` tag turns a CORRECT thunk row into a false contradiction: the
bare name then resolves to the plain destructor, which lives at a different address. All 14
"contradictions" in the first run were that, and nothing else. compiland_set.py already
knew — its own comment says bare-normalising a thunk spelling "collides with the plain
destructor and the ??_G, so the bare path could never resolve these safely". So resolve the
tag to the real `@N@__dt__<mangled>` symbol FIRST, exactly as that tool does.

Usage:
    python tools/audit_ps2_addr.py            # summary + contradictions
    python tools/audit_ps2_addr.py --list-unknown   # also list ours-name rows
"""
import argparse
import importlib.util
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROW = re.compile(r'^\s+([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\w+)\s+(.*?)\t\((.*?)\)\s*$')
THUNK_TAG = re.compile(r'^(.*?)\s*\[@(\d+)@ MI adjustor thunk\]\s*$')


def load():
    spec = importlib.util.spec_from_file_location('pick_residue', os.path.join(HERE, 'pick_residue.py'))
    pr = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pr)
    return pr, pr.load_compiland_set()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list-unknown', action='store_true')
    args = ap.parse_args()

    pr, g = load()
    map_text = open(g['MAP'], 'rb').read().decode('latin-1', 'replace')

    # EVERY section, not just .text -- a ps2_addr may legitimately name a .vtables or .init
    # symbol, and calling those "unknown" would manufacture false contradictions.
    name2addr, addr2names = {}, {}
    for ln in map_text.splitlines():
        m = ROW.match(ln)
        if not m:
            continue
        a, s, sec, n, o = m.groups()
        n = n.strip()
        a = int(a, 16)
        name2addr.setdefault(re.sub(r'\s+', '', n), set()).add(a)
        addr2names.setdefault(a, set()).add(n)

    st = json.loads(open(os.path.join(HERE, '..', 'docs', 'evidence', '_audit', 'status.json'),
                         'rb').read().decode('latin-1'))['functions']

    def expected_addrs(ps2_name):
        """The LR2.MAP addresses this ledger spelling claims, or None if the map lacks it."""
        if not ps2_name:
            return None, None
        raw = ps2_name.strip()
        m = THUNK_TAG.match(raw)
        if m:
            # A thunk row. compiland_set's demangler maps the MAP's raw `@N@__dt__7cCameraFv`
            # to this ledger spelling, so invert it over the map's own symbols rather than
            # trying to re-mangle the class name here.
            want = raw
            hits = set()
            for a2, names in addr2names.items():
                for n2 in names:
                    d = g['demangle_dtor_thunk'](n2) or g['demangle_method_thunk'](n2)
                    if d and re.sub(r'\s+', '', d) == re.sub(r'\s+', '', want):
                        hits.add(a2)
            return (hits or None), 'thunk'
        bare = re.sub(r'\s+', '', raw.split(' [')[0].strip())
        return name2addr.get(bare), 'plain'

    def parse_addr(v):
        t = (v or '').strip()
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]{4,8})$', t)
        return int(m.group(1), 16) if m else None

    agree, disagree, unknown, noaddr = [], [], [], 0
    for k, v in st.items():
        nm = v.get('ps2_name')
        ad = parse_addr(v.get('ps2_addr'))
        if not nm or ad is None:
            noaddr += 1
            continue
        exp, kind = expected_addrs(nm)
        if exp is None:
            unknown.append((k, nm, ad))
        elif ad in exp:
            agree.append(k)
        else:
            disagree.append((k, v, nm, ad, sorted(exp), kind))

    print('rows %d ; pairs checkable %d' % (len(st), len(agree) + len(disagree) + len(unknown)))
    print('  AGREE               %d' % len(agree))
    print('  DISAGREE            %d' % len(disagree))
    print('  name not in LR2.MAP %d  (ours-name rows -- a separate class, not a defect)' % len(unknown))
    print('  no name or no parseable ps2_addr %d' % noaddr)

    # t970 -- THE UNDER-COVERAGE THIS AUDIT CANNOT SEE, made visible.
    # A row whose ps2_name resolves to exactly ONE LR2.MAP symbol but which carries no
    # ps2_addr is invisible to this check AND to every other tool that joins on the PS2
    # address. Reporting the size of that class is the point: it is the denominator this
    # audit's own "AGREE" figure is quietly measured against.
    fillable = 0
    for k, v in st.items():
        nm = v.get('ps2_name')
        if not nm or parse_addr(v.get('ps2_addr')) is not None:
            continue
        if (v.get('ps2_addr') or '').strip():
            continue                      # prose, not an empty field -- leave alone (t426)
        exp, _kind = expected_addrs(nm)
        if exp and len(exp) == 1:
            fillable += 1
    print('  ---')
    print('  ORACLE-RESOLVABLE BUT ADDRESS-LESS  %d  (%.1f%% of rows)' % (fillable, 100.0 * fillable / len(st)))
    print('     Each names exactly one LR2.MAP symbol, so the oracle already knows its PS2')
    print('     address -- but the field is empty, so THIS audit and every other tool that')
    print('     joins on ps2_addr silently skips them. t970 screened all of them on the')
    print('     independent quantity (their own pc_size) and found no name-suspicion; they')
    print('     were deliberately NOT mass-filled, because an address derived from the name')
    print('     agrees with the name by construction and would look measured. See the note')
    print('     on ledger row 0x004f6dc0.')

    for k, v, nm, ad, exp, kind in sorted(disagree):
        sys.stdout.buffer.write(
            ('\n### %s  [%s]  %s\n    ps2_name %s\n    ps2_addr %s (row)  vs  %s (map)\n'
             '    at the row address: %s\n'
             % (k, kind, v.get('owner') or '', nm, hex(ad),
                ', '.join(hex(x) for x in exp),
                ', '.join(sorted(addr2names.get(ad, ['NOTHING -- not a symbol start']))))
             ).encode('utf-8', 'replace'))

    if args.list_unknown:
        print('\n--- rows whose ps2_name is not an LR2.MAP symbol ---')
        for k, nm, ad in sorted(unknown):
            sys.stdout.buffer.write(('  %-12s %-60s ps2_addr %s -> %s\n'
                                     % (k, nm[:60], hex(ad),
                                        ', '.join(sorted(addr2names.get(ad, ['(nothing)'])))
                                        )).encode('utf-8', 'replace'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
