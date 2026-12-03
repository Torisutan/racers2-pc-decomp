#!/usr/bin/env python
"""Which rows record an EXPLICIT HOLD, and is the address it names still open?

WHY (t1003, from t1002). t909 found 0x004f5a00, could not finish the argument, and wrote the
reason down precisely: five PC bytes against 0xb8 on PS2, so *"it needs a named mechanism before
anyone banks it. LEAD ONLY, NOT AN IDENTIFICATION."* Ninety ticks later that was enough to close
in one tick - the hold said exactly what to measure. **A hold with a named missing piece is a
work item, not a dead end**, and there is no reason they should only be found by accident.

TWO POPULATIONS, and the second is the one nobody would look for:
  * ACTIONABLE -- the hold names a PC address that NO ROW COVERS. A candidate tick.
  * CONTAINED -- the address has no row of its own but sits INSIDE an earlier row's extent, so
    it is NOT a hole. t1016: four holds read ACTIONABLE this way and all four were phantoms.
  * STALE -- the hold names an address that has SINCE BEEN ROWED. The prose now understates
    what the ledger knows, and a later reader can inherit a caution that no longer applies.
    That is a claim which does not check out, which is priority (1) work.

⛔ NOT the closed prose-only vein. That one (t965/t966, closed t976) hunted EXCLUSION VERDICTS
buried in prose that `compiland_set.py` could not see. This hunts OPEN QUESTIONS with a stated
next step. Different population, different action - do not treat a hit here as evidence that
vein reopened.

⚠ It reports; it does not judge. Prose is written by hand and a phrase match is not a reading.

Usage:
    python tools/audit_open_holds.py
    python tools/audit_open_holds.py --stale     # only holds whose target is now rowed
"""
import argparse
import json
import os
import bisect
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')

HOLD = re.compile(
    r'LEAD ONLY|NOT AN IDENTIFICATION|needs a named mechanism|before anyone banks'
    r'|recorded as a LEAD|LEAD, NOT A CLAIM|lead rather than a claim|deliberately NOT '
    r'(?:excluded|identified|claimed)|left open|UNEXPLORED|not claimed either way', re.I)
ADDR = re.compile(r'0x00[45][0-9a-fA-F]{5}')
# .text only. The first run counted .rdata/.data addresses named in a hold (vtables, string
# pools, globals) as "still unrowed functions": the actionable list read 38 and is 17 once
# data addresses are dropped. A data address is not an unrowed body (t1003).
TEXT_LO, TEXT_HI = 0x00401000, 0x00401000 + 0x12DA08


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--stale', action='store_true')
    ap.add_argument('--show', type=int, default=30)
    args = ap.parse_args()

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    def ka(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None

    rowed = {a for a in (ka(k) for k in st) if a is not None}

    # Row EXTENTS. An address can be unrowed as a KEY and still be COVERED by a row that starts
    # earlier -- the trap that manufactured phantom work at 0x0049a818 (alignment pad at the head of
    # a run) and at four hold-named addresses on 2026-10-20. Only an address NO row covers is a hole.
    spans = []
    for k, v in st.items():
        a = ka(k)
        s = str(v.get('pc_size') or '')
        if a is None or not s:
            continue
        try:
            s = int(s, 16) if s.lower().startswith('0x') else int(s)
        except ValueError:
            continue
        if s > 0:
            spans.append((a, a + s))
    spans.sort()
    starts = [a for a, _ in spans]

    def covering(a):
        """A row span (lo, hi) with lo < a < hi, or None if no earlier row covers a."""
        i = bisect.bisect_left(starts, a) - 1
        steps = 0
        while i >= 0 and steps < 512:
            lo, hi = spans[i]
            if lo < a < hi:
                return (lo, hi)
            if hi < a and a - hi > 0x4000:
                break
            i -= 1
            steps += 1
        return None

    rows = []
    for k, v in sorted(st.items()):
        txt = (v.get('evidence') or '') + ' ' + (v.get('notes') or '')
        if not HOLD.search(txt):
            continue
        # addresses named in the hold's own sentence, not anywhere in the row
        named = set()
        for m in HOLD.finditer(txt):
            lo = max(0, m.start() - 400)
            hi = min(len(txt), m.end() + 400)
            for a in ADDR.findall(txt[lo:hi]):
                x = int(a, 16)
                if x != ka(k) and TEXT_LO <= x < TEXT_HI and x % 16 == 0:
                    named.add(x)
        if not named:
            continue
        uncov = sorted(a for a in named if a not in rowed)
        cont = sorted(a for a in uncov if covering(a))
        openx = [a for a in uncov if a not in cont]
        donex = sorted(a for a in named if a in rowed)
        rows.append((k, v, openx, donex, cont))

    # CONTROLS, both directions, on a case whose answer is known.
    t909 = [r for r in rows if r[0] == '0x004bfb50']
    assert t909, 'POSITIVE CONTROL FAILED: the t909 row records a hold and was not detected'
    assert 0x004f5a00 in t909[0][3], \
        'CONTROL FAILED: 0x004f5a00 was rowed at t1002, so that hold must read STALE'
    # NEGATIVE CONTROL. It must test the SAME text the selector reads -- the first version checked
    # only `evidence` while the selector reads `evidence + notes`, so it fired on a row whose hold
    # is recorded in `notes`. The assertion was right and the control was wrong (t1003).
    noise = [r for r in rows
             if not HOLD.search((st[r[0]].get('evidence') or '') + ' ' + (st[r[0]].get('notes') or ''))]
    assert not noise, 'NEGATIVE CONTROL FAILED: a row without a hold phrase was included'
    assert not HOLD.search('this row is a plain identification with a measured ratio'), \
        'NEGATIVE CONTROL FAILED: the hold pattern matches ordinary prose'
    # NEGATIVE CONTROL 2. These four are unrowed KEYS that sit INSIDE an earlier row's extent. They
    # must classify CONTAINED. Before this check they were reported ACTIONABLE four times in a row
    # and each one was a candidate phantom item (t1016).
    for ph, host in ((0x0042ad70, 0x0042acae), (0x0040b330, 0x0040b2c0),
                     (0x004d82a0, 0x004d81b0), (0x00507000, 0x00506e60)):
        c = covering(ph)
        assert c and c[0] == host, ('PHANTOM CONTROL FAILED: 0x%08x should be covered by 0x%08x, got %r'
                                    % (ph, host, c))
    for a in (0x00446630, 0x004af16a):
        assert covering(a) is None, ('HOLE CONTROL FAILED: 0x%08x is a measured hole, must not read '
                                     'contained' % a)
    out('controls PASS -- the t909 hold is detected and correctly reads STALE now that '
        '0x004f5a00 is rowed; the 4 contained phantoms and the 2 real holes classify correctly.')

    act = [r for r in rows if r[2]]
    cont = [r for r in rows if r[4]]
    stale = [r for r in rows if r[3] and not r[2]]
    out('\n%d rows record an explicit hold that NAMES an address.' % len(rows))
    out('   ACTIONABLE (NO row covers the named address): %d' % len(act))
    out('   CONTAINED  (address sits INSIDE a row extent): %d  <- NOT holes, read the covering row'
        % len(cont))
    out('   STALE      (every named address now ROWED)   : %d' % len(stale))

    show = stale if args.stale else act
    out('\n%s:' % ('STALE holds' if args.stale else 'ACTIONABLE holds'))
    for k, v, openx, donex in show[:args.show]:
        out('  %-12s %-9s %-42s open=%s'
            % (k, v.get('state'), (v.get('ps2_name') or '?')[:42],
               ', '.join('0x%08x' % a for a in (donex if args.stale else openx)[:4])))
    if not args.stale and cont:
        out('\nCONTAINED (a hold names these, but a row already covers them):')
        for k, v, openx, donex, c in cont[:args.show]:
            cov = covering(c[0])
            out('  %-12s %-9s %-42s contained=%s in %s'
                % (k, v.get('state'), (v.get('ps2_name') or '?')[:42],
                   ', '.join('0x%08x' % a for a in c[:3]),
                   '0x%08x..0x%08x' % cov if cov else '?'))
    out('\nNOT A VERDICT. A phrase match is not a reading -- open the row before acting on it.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
