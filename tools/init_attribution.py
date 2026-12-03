#!/usr/bin/env python
"""How many of the 850 unrowed dynamic initializers can the SANDWICH actually attribute - and how
often is it right when we can check?

WHY (t1054/t1055). The initializer table holds 952 pointers into .text and 850 of them have no row:
the largest single body of unrowed work in the image, and one that no caller-derived sweep can see
(the CRT calls them indirectly). The vein's standing rule is TWO AGREEING SIGNALS before banking,
the first being the SANDWICH - the nearest ROWED NON-INITIALIZER function on each side belongs to
the same TU. The vein memory also records the honest objection to it:

    "Its perfect validation record is SELECTION-BIASED: the validation set can only contain
     initializers in TUs that already have rowed functions, so it structurally cannot contain the
     failure mode."

That objection is about which cases can be validated. It is not a measurement. This tool makes one:

  * SANDWICH COVERAGE - of the unrowed initializers, how many even HAVE two agreeing neighbours;
  * SANDWICH ACCURACY - run the identical prediction over the initializers that ARE rowed, whose
    `src` is recorded, and count how often the prediction matches. That is a real error rate, and
    it is measured on the same instrument that will be used on the unrowed ones.

⚠ THE ACCURACY FIGURE INHERITS THE BIAS IT MEASURES. Every rowed initializer is, by construction,
in a TU that someone has already worked, so a TU with NO rowed presence cannot appear in the control.
The number below is therefore an UPPER BOUND on real-world accuracy, and it is reported as one. The
second signal (oracle owner, consumer, or `__sinit_` presence) is still required before banking.

Usage:
    python tools/init_attribution.py                 # coverage + accuracy verdict
    python tools/init_attribution.py --list --top 40 # the attributable unrowed ones, by TU
    python tools/init_attribution.py --tu <substr>   # only initializers sandwiched in that TU
"""
import argparse
import bisect
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
DLO, DHI, DVA, DRAW = 0x0053d004, 0x0053dee4, 0x0053d000, 0x13d000
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')
INIT_WORDS = re.compile(r'initiali[sz]er|initialiser run|\$E<n>|dynamic-initializer', re.I)


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--tu')
    ap.add_argument('--top', type=int, default=25)
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for k, v in st.items():
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        if not m:
            continue
        sm = SIZE.match((v.get('pc_size') or '').strip())
        rows.append((int(m.group(1), 16), int(sm.group(1), 16) if sm else 0, v))
    rows.sort(key=lambda r: r[0])
    at = {}
    for a, s, v in rows:
        at.setdefault(a, v)

    ptrs = []
    for a in range(DLO, DHI, 4):
        w = struct.unpack_from('<I', pe, DRAW + (a - DVA))[0]
        if TVA <= w < TVA + TLEN:
            ptrs.append(w)
    # the table points at a thunk; the initializer body is 0x10 further on (t1054)
    bodies = []
    for w in ptrs:
        thunk = pe[TRO + (w - TVA):TRO + (w - TVA) + 5] == b'\xe9\x0b\x00\x00\x00'
        bodies.append((w, w + 0x10 if thunk else w))
    initaddr = set()
    for w, b in bodies:
        initaddr.add(w)
        initaddr.add(b)

    # the SANDWICH consults only rowed NON-initializer functions
    def is_init_row(a, v):
        return a in initaddr or INIT_WORDS.search(v.get('ps2_name') or '')

    # ⭐⭐ THREE INSTRUMENTS, NOT ONE, BECAUSE "THE SANDWICH" IS UNDER-SPECIFIED. The rule says the
    # nearest ROWED NON-INITIALIZER function on both sides, but roughly a quarter of rows carry no
    # `src`, and what you do about those changes the answer:
    #   skip  - walk outward to the next row that HAS a src (what I wrote first);
    #   strict- if the immediately adjacent row has no src, the sandwich is UNAVAILABLE;
    #   owner - use the oracle `owner` compiland instead of `src`, which far more rows carry.
    # Each is scored against the rowed initializers below. Do not pick one by taste.
    allrows = [(a, s, v) for a, s, v in rows if not is_init_row(a, v)]
    allstarts = [a for a, _s, _v in allrows]
    skip_anchors = [r for r in allrows if (r[2].get('src') or '').strip()]
    skipstarts = [a for a, _s, _v in skip_anchors]

    def _comp(v):
        o = v.get('owner') or ''
        m = re.search(r'\(([^)]*\.cpp)\)', o)
        return (m.group(1) if m else o).strip().lower()

    def sandwich(b, mode):
        if mode == 'skip':
            j = bisect.bisect_left(skipstarts, b) - 1
            L = skip_anchors[j] if j >= 0 else None
            R = skip_anchors[j + 1] if j + 1 < len(skip_anchors) else None
            key = lambda v: (v.get('src') or '').strip()
        else:
            j = bisect.bisect_left(allstarts, b) - 1
            L = allrows[j] if j >= 0 else None
            R = allrows[j + 1] if j + 1 < len(allrows) else None
            key = (lambda v: (v.get('src') or '').strip()) if mode == 'strict' else _comp
        if not L or not R:
            return None, L, R
        ls, rs = key(L[2]), key(R[2])
        if not ls or not rs:
            return None, L, R
        return (ls if ls == rs else None), L, R

    out('%d table pointers, %d ledger rows, %d rowed non-initializer rows (%d of them carry a src)'
        % (len(ptrs), len(rows), len(allrows), len(skip_anchors)))

    # ⭐⭐ AND TEST THE GEOMETRY, NOT ONLY THE AGREEMENT. Initializers sit in RUNS at a TU boundary,
    # so demanding that both neighbours name one TU asks for something the layout mostly cannot
    # give - which is a fact about the link order, not about the initializer. `left` and `right`
    # predict from ONE side and therefore have full coverage; if one of them scores well the loop
    # gains a usable rule, and if neither does, position is simply not an attribution signal here.
    def oneside(b, side):
        j = bisect.bisect_left(skipstarts, b) - 1
        if side == 'left':
            r = skip_anchors[j] if j >= 0 else None
        else:
            r = skip_anchors[j + 1] if j + 1 < len(skip_anchors) else None
        return (r[2].get('src') or '').strip() if r else None, None, None

    stats = {m: [0, 0, 0, 0] for m in ('skip', 'strict', 'owner', 'left', 'right')}
    for w, b in bodies:
        rowed_here = at.get(b) or at.get(w)
        for m in stats:
            pred, _L, _R = (oneside(b, m) if m in ('left', 'right') else sandwich(b, m))
            if rowed_here is not None:
                rec = ((rowed_here.get('src') or '').strip() if m != 'owner'
                       else _comp(rowed_here))
                if rec:
                    stats[m][2] += 1
                    if pred == rec:
                        stats[m][3] += 1
            else:
                stats[m][0] += 1
                if pred:
                    stats[m][1] += 1
    out('')
    out('INSTRUMENT COMPARISON (coverage on the 858 unrowed | accuracy on the rowed ones):')
    for m in ('skip', 'strict', 'owner', 'left', 'right'):
        c, ag, cn, ok = stats[m]
        out('   %-7s coverage %3d/%3d (%2.0f%%)   accuracy %3d/%3d (%2.0f%%)'
            % (m, ag, c, 100.0 * ag / max(c, 1), ok, cn, 100.0 * ok / max(cn, 1)))

    cov = agree = 0
    ctrl_n = ctrl_ok = 0
    per_tu = {}
    listed = []
    for w, b in bodies:
        pred, left, right = sandwich(b, 'skip')
        rowed_here = at.get(b) or at.get(w)
        if rowed_here is not None:
            # CONTROL: the answer is on disk. Only rows that actually carry a src can be scored.
            rec = (rowed_here.get('src') or '').strip()
            if rec:
                ctrl_n += 1
                if pred == rec:
                    ctrl_ok += 1
            continue
        cov += 1
        if pred:
            agree += 1
            per_tu[pred] = per_tu.get(pred, 0) + 1
            listed.append((b, pred))
    out('')
    out('UNROWED initializers                    : %d' % cov)
    out('  with an AGREEING sandwich (one TU)    : %d  (%.0f%%)'
        % (agree, 100.0 * agree / max(cov, 1)))
    out('  neighbours disagree / no src          : %d' % (cov - agree))
    out('')
    out('CONTROL -- the same prediction on the initializers that ARE rowed:')
    out('  scored (rowed and carrying a src)     : %d' % ctrl_n)
    out('  sandwich prediction MATCHES the row   : %d  (%.0f%%)'
        % (ctrl_ok, 100.0 * ctrl_ok / max(ctrl_n, 1)))
    out('  ⚠ UPPER BOUND ONLY: every scored case is in a TU that already has rowed functions, which '
        'is exactly the population the sandwich cannot fail on.')

    # the independent third signal the vein memory records: a TU with no __sinit_ symbol in the
    # oracle has no dynamic initializers at all, so it cannot own one.
    mp = open(MAP, 'rb').read().decode('latin-1')
    # ⚠ NORMALISE BEFORE COMPARING. src paths are `src/weapons/WeaponSlizer.cpp` while the oracle
    # compiland is `Weapon Slizer.cpp`; comparing raw basenames printed "no/renamed" for almost
    # everything and would have read as evidence of absence. Spaces and case are not signal.
    def norm(s):
        return re.sub(r'[^a-z0-9.]', '', s.lower())
    sinit = set(norm(m.group(1)) for m in re.finditer(r'__sinit_([^\s(]+\.cpp)', mp))
    out('\n  oracle __sinit_ symbols: %d compilands have one' % len(sinit))

    if args.list or args.tu:
        out('')
        sel = sorted(per_tu.items(), key=lambda kv: -kv[1])
        if args.tu:
            sel = [(k, v) for k, v in sel if args.tu.lower() in k.lower()]
        out('  attributable-by-sandwich unrowed initializers, by TU (top %d):' % args.top)
        for tu, n in sel[:args.top]:
            base = norm(os.path.basename(tu))
            out('     %-46s %3d   oracle __sinit_ (normalised match): %s'
                % (tu[:46], n, 'yes' if base in sinit else 'NO -- that TU has no dynamic init at all'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
