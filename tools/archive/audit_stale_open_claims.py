#!/usr/bin/env python
"""Find ledger sentences that call a symbol OPEN which is no longer open.

WHY THIS IS A CORRECTNESS CHECK, not tidiness. status.json is append-only: a row states
"X is still open", a later tick settles X on a different row, and the first sentence stays
there forever. A reader who finds the older sentence first re-opens settled work - which is
exactly what happened to cWeaponSlizer::GetTotalWeaponEffectTime (t975 found it settled on
one row and still advertised as open on another).

THE CHECK: for every oracle symbol named inside an open-claim sentence, ask the CURRENT
disposition. If the symbol is now rowed or suppressed, the sentence is STALE.

⚠ AN OPEN-CLAIM IS PROSE, SO THE EXTRACTOR IS THE WEAK PART. It only reports a hit when an
oracle symbol name appears inside a window around an open-phrase; it cannot know whether the
sentence is asserting or merely quoting. Every hit must be READ before the row is edited -
this tool locates candidates, it does not judge them.

Usage:
    python tools/audit_stale_open_claims.py
    python tools/audit_stale_open_claims.py --window 200
"""
import argparse
import importlib.util
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LEDGER = os.path.join(HERE, '..', 'docs', 'evidence', '_audit', 'status.json')

OPEN_PHRASE = re.compile(
    r'(STILL OPEN|still open|REMAINS OPEN|remains open|STAYS OPEN|stays open|'
    r'STILL UNROWED|still unrowed|remains unclaimed|stays unclaimed|is NOT excluded|'
    r'still an open question|remains an open question)', re.I)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--window', type=int, default=260,
                    help='chars each side of the open-phrase to search for a symbol name')
    args = ap.parse_args()

    spec = importlib.util.spec_from_file_location('pick_residue', os.path.join(HERE, 'pick_residue.py'))
    pr = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pr)
    g = pr.load_compiland_set()
    per = pr.text_rows(open(g['MAP'], 'rb').read().decode('latin-1', 'replace'))

    # oracle symbols, longest first so the most specific name wins inside a window
    sym = {}
    for c, e in per.items():
        for a, s, n in e:
            sym[n] = (a, s, c)
    names = sorted(sym, key=len, reverse=True)
    # a bare Class::Method prefix is what the ledger usually writes
    bare = {}
    for n in names:
        b = n.split('(')[0]
        if len(b) > 10:
            bare.setdefault(b, n)

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    stale, live_ok, unresolved = [], 0, 0
    for k, v in st.items():
        for field in ('evidence', 'notes', 'match'):
            t = v.get(field) or ''
            if not isinstance(t, str):
                continue
            for m in OPEN_PHRASE.finditer(t):
                lo = max(0, m.start() - args.window)
                win = t[lo:m.end() + args.window]
                hit = None
                for b in sorted(bare, key=len, reverse=True):
                    if b in win:
                        hit = bare[b]
                        break
                if not hit:
                    unresolved += 1
                    continue
                a, s, comp = sym[hit]
                why = pr.disposition(g, a, s, hit)
                if why:
                    live_ok += 1                    # still genuinely open -- sentence is fine
                else:
                    stale.append((k, field, hit, comp, m.group(0),
                                  t[max(0, m.start() - 150):m.end() + 200]))

    print('open-claim sentences examined: %d resolved to a symbol, %d unresolved'
          % (live_ok + len(stale), unresolved))
    print('  sentence still TRUE (symbol genuinely open) : %d' % live_ok)
    print('  sentence now STALE (symbol rowed/suppressed): %d   <-- READ each before editing'
          % len(stale))
    for k, field, hit, comp, phrase, win in stale:
        sys.stdout.buffer.write(
            ('\n### row %s [%s]  phrase %r\n    symbol : %s  (%s)  -- now DISPOSED\n    ...%s...\n'
             % (k, field, phrase, hit[:70], comp, win.replace('\n', ' '))).encode('utf-8', 'replace'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
