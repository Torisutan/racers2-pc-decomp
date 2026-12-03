#!/usr/bin/env python
"""whatis.py -- one-command status.json lookup for a PC address.

RUN THIS BEFORE DECODING ANY ADDRESS.

Three separate ticks (25v/25x/25y, 26a, 26r) burned themselves re-deriving functions
that status.json already recorded -- twice at DONE-and-byte-identical. The rule "read
the row first" existed and was broken anyway, because checking meant hand-writing a
json snippet each time. This makes it one command with no thinking attached.

    python tools/whatis.py 0x0045b580 0x0045b4a0
    python tools/whatis.py 45b580                  # bare hex also accepted
    python tools/whatis.py --range 0x0045b2b0 0x0045b5d0

Exit code is 1 if ANY queried address already has a row, so it can gate a script.
"""
import json
import os
import sys

STATUS = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      '..', 'docs', 'evidence', '_audit', 'status.json')


def load():
    with open(STATUS, 'rb') as fh:
        return json.loads(fh.read().decode('latin-1'))['functions']


def norm(a):
    a = a.lower().strip()
    if a.startswith('0x'):
        a = a[2:]
    return '0x%08x' % int(a, 16)


def show(addr, row):
    if row is None:
        print('%s  NO ROW' % addr)
        return False
    print('%s  %-14s %s' % (addr, row.get('state', '?'), row.get('ps2_name', '?')))
    if row.get('src'):
        print('%s  src    %s' % (' ' * 10, row['src']))
    if row.get('golden'):
        print('%s  GOLDEN %s' % (' ' * 10, row['golden']))
    for field in ('match', 'evidence', 'notes'):
        v = row.get(field)
        if v:
            print('%s  %-6s %s' % (' ' * 10, field, v[:400]))
    return True


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    fns = load()
    hit = False
    if argv[0] == '--range':
        lo, hi = int(norm(argv[1]), 16), int(norm(argv[2]), 16)
        for a in sorted(fns):
            if lo <= int(a, 16) <= hi:
                show(a, fns[a])
                hit = True
        if not hit:
            print('no rows in range')
        return 0
    for raw in argv:
        a = norm(raw)
        hit = show(a, fns.get(a)) or hit
        print('')
    return 1 if hit else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
