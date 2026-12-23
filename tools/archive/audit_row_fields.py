#!/usr/bin/env python
"""Three cheap row-field integrity checks, each calibrated on the byte-DONE population.

1. pc_addr ALIGNMENT. This project repeatedly refutes a candidate with "not 16-aligned,
   therefore not a function start" (t969's 0x4dad62, t978's CRT bodies). That rule had never
   been measured against the ledger itself. It is now: report the rate, and treat the
   gate-verified DONE rows as the control - if THEY are routinely unaligned, the rule is
   weaker than the project has been treating it.

2. backend VOCABULARY. audit_bytematch/verify_tu compile each source once per distinct
   (backend, flags) variant recorded in status.json. A typo'd backend name would silently
   pick a wrong toolchain or fall back.

3. BUILD-RECIPE COVERAGE. A DONE row was compiled, so something must say how. A row with no
   backend of its own is still built if a SIBLING in the same src records one, because the
   sweep pools variants per source. A row with no sibling variant either has nothing in the
   ledger describing how to build it, and its golden is verified only by a default that
   happens to work.

Usage:  python tools/audit_row_fields.py
"""
import json
import os
import re
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
LEDGER = os.path.join(HERE, '..', 'docs', 'evidence', '_audit', 'status.json')
KNOWN_BACKENDS = {'base', 'sp5', 'pack', 'pack5', 'rtm'}


def addr_of(k):
    m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
    return int(m.group(1), 16) if m else None


def main():
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rc = 0

    print('(1) pc_addr ALIGNMENT')
    groups = defaultdict(list)
    for k, v in st.items():
        a = addr_of(k)
        if a is not None:
            groups['DONE' if v.get('state') == 'DONE' else 'other'].append((k, v, a))
    for grp in ('DONE', 'other'):
        rows = groups.get(grp, [])
        ok = sum(1 for _k, _v, a in rows if a % 16 == 0)
        print('   %-6s %4d rows ; 16-aligned %4d (%.2f%%)'
              % (grp, len(rows), ok, 100.0 * ok / len(rows) if rows else 0))
    bad = [(k, v, a) for g in groups.values() for k, v, a in g if a % 16]
    print('   NOT 16-aligned: %d' % len(bad))
    for k, v, a in bad:
        sys.stdout.buffer.write(('     %-16s %%16=%d state=%-13s golden=%-5s %s\n'
                                 % (k, a % 16, v.get('state'), bool(v.get('golden')),
                                    (v.get('ps2_name') or '')[:48])).encode('utf-8', 'replace'))

    print()
    print('(2) backend VOCABULARY')
    c = Counter((v.get('backend') or '').strip() or '(none)' for v in st.values())
    for b, n in c.most_common():
        flag = '' if b in KNOWN_BACKENDS or b == '(none)' else '   <-- UNKNOWN BACKEND'
        print('   %-12s %5d%s' % (b, n, flag))
        if flag:
            rc = 1

    print()
    print('(3) BUILD-RECIPE COVERAGE for byte-DONE rows')
    by_src = defaultdict(list)
    for k, v in st.items():
        s = (v.get('src') or '').strip().replace('\\', '/')
        if s:
            by_src[s].append(v)
    nb = [(k, v) for k, v in st.items()
          if v.get('state') == 'DONE' and not (v.get('backend') or '').strip()]
    orphan = []
    for k, v in nb:
        s = (v.get('src') or '').strip().replace('\\', '/')
        sib = {(x.get('backend') or '').strip() for x in by_src.get(s, [])
               if (x.get('backend') or '').strip()}
        if not sib:
            orphan.append((k, v, s))
    print('   DONE rows with no backend of their own : %d' % len(nb))
    print('   of those, with NO sibling variant either: %d' % len(orphan))
    for k, v, s in orphan:
        sys.stdout.buffer.write(('     %-16s src=%-40s %s\n'
                                 % (k, s or '(none)', (v.get('ps2_name') or '')[:44])
                                 ).encode('utf-8', 'replace'))
        rc = 1
    if nb and not orphan:
        print('   -> all are covered by per-source variant pooling.')
    return rc


if __name__ == '__main__':
    sys.exit(main())
