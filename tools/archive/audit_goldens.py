#!/usr/bin/env python
"""Does every byte-match claim have its golden file, and does every golden have a row?

A row with state DONE asserts "this function is byte-matched and the proof is blessed at
<golden>". That is the strongest claim in the ledger, and it rests on a file. If the file is
missing the claim is unbacked - and `audit_bytematch.py --all` is the only thing that would
notice, at ~20 minutes a run. This check is seconds.

THREE FAILURE CLASSES, kept separate because they mean different things:
  * DONE WITHOUT A GOLDEN FIELD   - the row claims a match and names no proof.
  * GOLDEN FILE MISSING           - the row names a proof that is not on disk.
  * ORPHAN GOLDEN                 - a .match file no row points at. Not a defect by itself
                                    (a re-bless renames, an ICF fold shares), but a large
                                    orphan set means blessing and rowing have drifted apart.

Usage:
    python tools/audit_goldens.py
    python tools/audit_goldens.py --list-orphans
"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list-orphans', action='store_true')
    args = ap.parse_args()

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    # every .match file actually on disk, keyed by repo-relative path with forward slashes
    on_disk = set()
    for root, _dirs, files in os.walk(os.path.join(REPO, 'src')):
        for f in files:
            if f.endswith('.match'):
                p = os.path.relpath(os.path.join(root, f), REPO).replace('\\', '/')
                on_disk.add(p)
    print('golden files on disk under src/: %d' % len(on_disk))

    # ---- CONTROLS, both directions, before any verdict is read
    sample = sorted(on_disk)[0] if on_disk else None
    assert sample and os.path.isfile(os.path.join(REPO, sample)), 'positive control failed'
    assert not os.path.isfile(os.path.join(REPO, 'src/__no_such__.match')), 'negative control failed'
    print('controls OK: a real golden resolves, a fabricated path does not')

    done_no_field, missing, referenced = [], [], set()
    states = {}
    for k, v in st.items():
        s = v.get('state')
        states[s] = states.get(s, 0) + 1
        gp = (v.get('golden') or '').strip().replace('\\', '/')
        if gp:
            referenced.add(gp)
            if not os.path.isfile(os.path.join(REPO, gp)):
                missing.append((k, s, gp, (v.get('ps2_name') or '')[:52]))
        elif s == 'DONE':
            done_no_field.append((k, (v.get('ps2_name') or '')[:52], (v.get('owner') or '')[:34]))

    orphans = sorted(on_disk - referenced)
    print()
    print('rows %d  states %s' % (len(st), states))
    print('  rows naming a golden            %d' % len(referenced))
    print('  DONE rows with NO golden field  %d' % len(done_no_field))
    print('  named goldens MISSING from disk %d   <-- unbacked byte-match claims' % len(missing))
    print('  orphan goldens (no row)         %d' % len(orphans))

    for k, s, gp, nm in missing:
        sys.stdout.buffer.write(('\n  MISSING %s [%s] %s\n     %s\n'
                                 % (k, s, nm, gp)).encode('utf-8', 'replace'))
    for k, nm, ow in done_no_field[:20]:
        sys.stdout.buffer.write(('\n  DONE-NO-GOLDEN %s %-52s (%s)\n'
                                 % (k, nm, ow)).encode('utf-8', 'replace'))
    if len(done_no_field) > 20:
        print('\n  ... %d more DONE rows with no golden field' % (len(done_no_field) - 20))
    if args.list_orphans:
        print('\n--- orphan goldens ---')
        for p in orphans:
            print('   %s' % p)

    return 1 if missing else 0


if __name__ == '__main__':
    sys.exit(main())
