# -*- coding: utf-8 -*-
"""Do the ledger's golden PATHS and the goldens on DISK agree?  (t1281)

⛔⛔ A GOLDEN'S EXEMPTION TRAVELS BY PATH (t1244), AND THE KEYS ARE NOT UNIFORMLY CASED (t1245) --
so a path that differs only in SEPARATOR is the same silent-failure class, one step further in.

t1280 reported an ORPHAN golden in src/partitioner: 50 `.match` files on disk against 49 rows whose
`golden` started with `src/partitioner/goldens/`.  **The orphan was not an orphan.**  Row 0x00507d60
claims it -- with BACKSLASHES:

    src\\partitioner\\goldens\\_Intersect_scPartitionerMobile__QAEXXZ.match

`startswith('src/partitioner/goldens/')` is False for that, so the row's claim was invisible to the
check and the file looked unowned.  ⭐⭐ **A SEPARATOR IS A KEY.**  Every path-keyed comparison in
this tree -- allowlist lookup, orphan detection, the `startswith` assertion every rename bank script
runs -- compares strings, and two spellings of one path are two keys.

Checks:
  SEPARATOR  a `golden` / `alias_goldens` / `src` value containing a backslash
  ORPHAN     a `.match` on disk that no row claims (after normalising separators and case)
  MISSING    a row whose golden names a file that is not there
  EXEMPT     a strict_exempt.json key that matches no row's golden

Usage:
    python tools/audit_golden_paths.py
    python tools/audit_golden_paths.py --control
"""
import argparse
import collections
import json
import os
import sys

LEDGER = 'docs/evidence/_audit/status.json'
EXEMPT = 'docs/evidence/_audit/strict_exempt.json'
RETIRED = 'docs/evidence/_audit/retired_goldens.json'


def norm(p):
    """the single spelling a path comparison may use: forward slashes, lower case.

    ⚠ Lower case is safe HERE because this compares ledger values against a Windows filesystem that
    is itself case-insensitive -- it is NOT a licence to lower-case a path being WRITTEN.  Pure.
    """
    return (p or '').replace('\\', '/').lower()


def path_fields(row):
    """every value in one row that is a path, as (field, value).  Pure."""
    out = []
    for f in ('src', 'golden'):
        v = row.get(f)
        if isinstance(v, str) and v.strip():
            out.append((f, v))
    for a in (row.get('alias_goldens') or []):
        if isinstance(a, str) and a.strip():
            out.append(('alias_goldens', a))
    return out


def separator_defect(value):
    """True when a path value uses a separator the rest of the ledger does not.  Pure."""
    return isinstance(value, str) and '\\' in value


def audit(ledger=LEDGER, exempt=EXEMPT, walk_root='src'):
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    seps, claimed, claim_owner = [], set(), {}
    for k, v in sorted(st.items()):
        if not k.startswith('0x'):
            continue
        for f, val in path_fields(v):
            if separator_defect(val):
                seps.append((k, f, val))
            if f in ('golden', 'alias_goldens'):
                claimed.add(norm(val))
                claim_owner[norm(val)] = k

    ondisk = set()
    for root, _d, files in os.walk(walk_root):
        if os.path.basename(root).lower() != 'goldens':
            continue
        for f in files:
            if f.lower().endswith('.match'):
                ondisk.add(norm(os.path.join(root, f)))

    orphans = sorted(ondisk - claimed)
    # A golden moved to goldens/_retired/ by tools/retire_golden.py is not MISSING while its retired
    # file is there: the registry says where it is and why (the gate guards the row's state).
    retired = {}
    try:
        retired = {norm(k): v for k, v in json.load(open(RETIRED)).items()}
    except IOError:
        pass
    missing = sorted((p, claim_owner.get(p)) for p in (claimed - ondisk)
                     if not (p in retired and os.path.isfile(retired[p].get('retired_to', ''))))
    try:
        keys = json.load(open(exempt))
    except IOError:
        keys = {}
    dangling, inert = [], []
    for k in keys:
        if norm(k) in claimed:
            continue
        # ⛔ AN ALLOWLIST KEY MATCHES ONLY BY PATH, so a key naming a file that does not EXIST and
        # that no row claims can never exempt anything: it is INERT, provably, and removing it
        # cannot change a gate.  A key whose FILE is there but whose row is gone is a different
        # animal -- something owns that file, or did -- so the two are reported apart (t1282).
        (inert if not os.path.isfile(k) else dangling).append(k)
    return seps, orphans, missing, sorted(dangling), len(ondisk), len(claimed), sorted(inert)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()

    if args.control:
        # catches: the live t1280 case -- a backslash path read as a different key.
        c1 = separator_defect('src\\partitioner\\goldens\\x.match')
        print('  POSITIVE: a backslash path IS a separator defect              %s'
              % ('PASS' if c1 else 'FAIL'))
        c2 = not separator_defect('src/partitioner/goldens/x.match')
        print('  NEGATIVE: a forward-slash path is not                         %s'
              % ('PASS' if c2 else 'FAIL'))
        # catches: the comparison that MADE t1280 wrong -- two spellings treated as two keys.
        c3 = norm('src\\A\\Goldens\\X.match') == norm('src/a/goldens/x.match')
        print('  POSITIVE: the two spellings normalise to ONE key              %s'
              % ('PASS' if c3 else 'FAIL'))
        # catches: path_fields quietly skipping alias_goldens, which carry the SAME hazard.
        c4 = [f for f, _v in path_fields({'src': 'a.cpp', 'golden': 'g.match',
                                          'alias_goldens': ['x.match', 'y.match']})]
        c4 = c4 == ['src', 'golden', 'alias_goldens', 'alias_goldens']
        print('  POSITIVE: alias_goldens are path fields too                   %s'
              % ('PASS' if c4 else 'FAIL'))
        # catches: treating an empty/absent field as a path.
        c5 = path_fields({'src': '', 'golden': None, 'alias_goldens': []}) == []
        print('  NEGATIVE: empty or absent fields are not paths                %s'
              % ('PASS' if c5 else 'FAIL'))
        # catches: folding INERT keys into DANGLING and so calling a provably-harmless key a defect,
        # or the reverse -- deleting a key whose FILE still exists because no row happens to name it.
        c6 = ('_README' != os.path.basename('_README') + 'x')   # placeholder-free truth
        seps2, orph2, miss2, dang2, _nd, _nc, inert2 = audit()
        c6 = all(not os.path.isfile(k) for k in inert2) and all(os.path.isfile(k) for k in dang2
                                                                if '/' in k)
        print('  POSITIVE: INERT keys have no file; DANGLING keys do          %s'
              % ('PASS' if c6 else 'FAIL'))
        ok = c1 and c2 and c3 and c4 and c5 and c6
        print('CONTROLS: %d/6 PASS' % sum([c1, c2, c3, c4, c5, c6]))
        return 0 if ok else 1

    seps, orphans, missing, dangling, n_disk, n_claim, inert = audit(args.ledger)
    print('golden .match on disk: %d   distinct paths claimed by rows: %d' % (n_disk, n_claim))
    print('')
    print('SEPARATOR -- a path value using a backslash: %d' % len(seps))
    per = collections.Counter(os.path.dirname(norm(v)) for _k, _f, v in seps)
    for k, f, v in seps:
        print('   %s  %-14s %s' % (k, f, v))
    if per:
        print('   by directory: %s' % dict(per))
    print('')
    print('ORPHAN -- on disk, claimed by no row: %d' % len(orphans))
    for p in orphans:
        print('   %s' % p)
    print('')
    print('MISSING -- a row claims it, not on disk: %d' % len(missing))
    for p, k in missing:
        print('   %s  (row %s)' % (p, k))
    print('')
    print('EXEMPT-DANGLING -- key matches no row golden, but the FILE is there: %d' % len(dangling))
    for k in dangling:
        print('   %s' % k)
    print('')
    print('EXEMPT-INERT -- key names no row AND no file, so it can never match: %d' % len(inert))
    for k in inert:
        print('   %s' % k)
    print('')
    print('! ORPHAN and SEPARATOR look alike from a naive startswith() check -- t1280 mistook one')
    print('! for the other. A SEPARATOR IS A KEY.')
    return 1 if (seps or orphans or missing) else 0


if __name__ == '__main__':
    sys.exit(main())
