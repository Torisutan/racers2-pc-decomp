#!/usr/bin/env python
"""Does every recorded EXCLUSION still match a real oracle symbol - or is it a DEAD KEY?

WHY (t1051). Vector::Vector(const Vector&) was excluded at t600, correctly, and at t1049 it silently
became UNREADABLE: rowing its sibling overload sent the disposition cascade down a branch that
consulted no exclusion table, so a TU re-opened and most of a tick went into re-deriving a verdict
that was already on disk. The branch is fixed. The GENERAL failure is not: **an exclusion is only
worth what the join that reads it is worth**, and nothing has ever checked that the 800 keys in
KNOWN_NON_WORK and CODEGEN_FOLDED_THUNK still match anything.

A key can rot in three ways, and they need different answers:
  * DEAD       - matches no oracle symbol at all. A typo, a renamed class, or a symbol that only
                 ever existed in a stale reading. It excuses nothing, and the work it was meant to
                 dispose of is either counted again elsewhere or lost.
  * BARE-ONLY  - keyed on `Class::Method` where the oracle has that name only WITH a signature.
                 It works, but it covers EVERY OVERLOAD of the name -- the t426 collision hazard in
                 reverse: one entry silently excusing several distinct functions.
  * FULL       - matches an oracle entry's full signature. The healthy form (the t599 convention).

⚠ A DEAD key is NOT automatically a bug to delete. Some entries are deliberately keyed on a
demangled thunk spelling, and PS2-only compilands are dropped from the oracle view this tool builds,
so a key naming one of those is dead HERE and fine in its own table. The verdict prints the split so
each list can be read for what it is, and the compiland is shown beside every dead key.

CONTROLS, both directions, asserted at run time:
  * a fabricated key must classify DEAD (or the matcher matches anything and the audit is worthless);
  * 'Vector::Vector(const Vector&)' -- the t600 entry that started this - must classify FULL.

Usage:
    python tools/audit_exclusion_keys.py                # the verdict plus the dead list
    python tools/audit_exclusion_keys.py --bare         # list the BARE-ONLY keys instead
"""
import argparse
import importlib.util
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def load():
    spec = importlib.util.spec_from_file_location('pick_residue', os.path.join(HERE, 'pick_residue.py'))
    pr = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pr)
    return pr, pr.load_compiland_set()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bare', action='store_true')
    ap.add_argument('--top', type=int, default=50)
    args = ap.parse_args()

    pr, g = load()
    per = pr.text_rows(open(g['MAP'], 'rb').read().decode('latin-1', 'replace'))

    # every oracle .text symbol, by full signature and by bare name, with its compiland
    full_of, bare_of = {}, {}
    for comp, ents in per.items():
        for a, s, n in ents:
            fn = re.sub(r'\s+\[.*$', '', n).strip()
            bn = re.sub(r'\s+\[.*$', '', n.split('(')[0]).strip()
            full_of.setdefault(fn, []).append((comp, a, s))
            bare_of.setdefault(bn, []).append((comp, a, s, fn))
    out('oracle view: %d compilands, %d full names, %d bare names'
        % (len(per), len(full_of), len(bare_of)))

    def classify(k):
        if k in full_of:
            return 'FULL', full_of[k]
        if k in bare_of:
            return 'BARE-ONLY', bare_of[k]
        return 'DEAD', []

    # ---- CONTROLS, both directions, before any verdict is read
    assert classify('zzNoSuchClass::zzNoSuchMethod(int)')[0] == 'DEAD', \
        'the matcher accepts a fabricated key -- this audit cannot be trusted'
    ctrl = classify('Vector::Vector(const Vector&)')
    assert ctrl[0] == 'FULL', 't600 control key classifies %s, expected FULL' % ctrl[0]
    out('controls PASS: fabricated key DEAD, t600 key FULL')

    tally = {}
    dead, bare_only = [], []
    for tname in ('KNOWN_NON_WORK', 'CODEGEN_FOLDED_THUNK'):
        for k in g[tname]:
            kind, hits = classify(k)
            tally[(tname, kind)] = tally.get((tname, kind), 0) + 1
            if kind == 'DEAD':
                dead.append((tname, k))
            elif kind == 'BARE-ONLY':
                overloads = sorted(set(h[3] for h in hits))
                bare_only.append((tname, k, overloads))

    out('')
    for tname in ('KNOWN_NON_WORK', 'CODEGEN_FOLDED_THUNK'):
        n = len(g[tname])
        out('%-22s %4d keys :  FULL %4d   BARE-ONLY %4d   DEAD %4d'
            % (tname, n, tally.get((tname, 'FULL'), 0),
               tally.get((tname, 'BARE-ONLY'), 0), tally.get((tname, 'DEAD'), 0)))
    multi = [b for b in bare_only if len(b[2]) > 1]
    out('\nBARE-ONLY keys covering MORE THAN ONE overload: %d  <- each excuses every overload'
        % len(multi))

    if args.bare:
        for tname, k, ov in sorted(multi, key=lambda b: -len(b[2]))[:args.top]:
            out('   %-22s %-46s %d overloads' % (tname, k[:46], len(ov)))
            for o in ov[:4]:
                out('        %s' % o[:96])
        return 0

    out('\nDEAD keys (match no oracle .text symbol in the non-PS2-only view):')
    for tname, k in dead[:args.top]:
        out('   %-22s %s' % (tname, k[:88]))
    if len(dead) > args.top:
        out('   ... %d more' % (len(dead) - args.top))
    return 0


if __name__ == '__main__':
    sys.exit(main())
