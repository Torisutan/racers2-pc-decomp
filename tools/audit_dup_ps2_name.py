#!/usr/bin/env python
"""Do two rows claim the SAME PS2 function?

Each row's ps2_name says "this PC body is the counterpart of that PS2 symbol". Two rows
carrying the same ps2_name assert that TWO different PC bodies are both the counterpart of
ONE PS2 function. That is either

  * an ICF FOLD or alias, which is legitimate and is supposed to be recorded as such
    (the ledger's convention is an alias key `0xADDR#name`, or an explicit fold note), or
  * an ATTRIBUTION ERROR - the same name pasted onto two bodies, which is exactly the shape
    that produced the invented-class and rotated-name incidents this ledger records.

`compiland_set.py` checks the OPPOSITE direction (one oracle entry, rows at a different PS2
address). Nothing checked this one.

⚠ SUFFIXES ARE MEANINGFUL AND ARE NOT STRIPPED. `[scalar deleting destructor]`,
`[@88@ MI adjustor thunk]` and `[inferred ...]` distinguish genuinely different functions
that share a base name, so two rows differing only by suffix are NOT duplicates. Stripping
them is the t967 mistake and would manufacture false hits.

Usage:
    python tools/audit_dup_ps2_name.py
    python tools/audit_dup_ps2_name.py --show-alias   # include recorded alias-key pairs
"""
import argparse
import json
import os
import re
import sys
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
LEDGER = os.path.join(HERE, '..', 'docs', 'evidence', '_audit', 'status.json')


def base_addr(k):
    m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
    return int(m.group(1), 16) if m else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--show-alias', action='store_true')
    args = ap.parse_args()

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    # CONTROLS, both directions, before any verdict.
    probe = defaultdict(list)
    probe['A'].append(1)
    probe['A'].append(2)
    probe['B'].append(3)
    assert [n for n, v in probe.items() if len(v) > 1] == ['A'], 'grouping control failed'

    by_name = defaultdict(list)
    for k, v in st.items():
        n = (v.get('ps2_name') or '').strip()
        if n:
            by_name[n].append(k)

    dups = {n: ks for n, ks in by_name.items() if len(ks) > 1}
    same_addr, diff_addr = {}, {}
    for n, ks in dups.items():
        if len({base_addr(k) for k in ks}) == 1:
            same_addr[n] = ks            # alias keys on ONE body -- the recorded convention
        else:
            diff_addr[n] = ks            # two DIFFERENT bodies claiming one PS2 symbol

    print('rows %d  distinct ps2_name values %d' % (len(st), len(by_name)))
    print('  names on more than one row              %d' % len(dups))
    print('    same PC address (recorded alias keys) %d  -- convention, not a defect' % len(same_addr))
    print('    DIFFERENT PC addresses                %d  <-- READ each' % len(diff_addr))

    for n, ks in sorted(diff_addr.items()):
        sys.stdout.buffer.write(('\n### %s\n' % n[:100]).encode('utf-8', 'replace'))
        for k in sorted(ks):
            v = st[k]
            sys.stdout.buffer.write(
                ('    %-16s state=%-13s golden=%-5s owner=%s\n'
                 % (k, v.get('state'), bool(v.get('golden')), (v.get('owner') or '')[:40])
                 ).encode('utf-8', 'replace'))
    if args.show_alias:
        print('\n--- alias-key groups (same body, several oracle names) ---')
        for n, ks in sorted(same_addr.items()):
            sys.stdout.buffer.write(('   %-70s %s\n' % (n[:70], ks)).encode('utf-8', 'replace'))
    return 1 if diff_addr else 0


if __name__ == '__main__':
    sys.exit(main())
