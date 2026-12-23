# -*- coding: utf-8 -*-
"""RE-CHECK EVERY "NO ORACLE NAME -- MEASURED" ROW AGAINST A CORRECT FREE-LIST TEST. (t1127)

WHY IT EXISTS
-------------
t1119-t1122 banked 220 shared-header-constant rows whose `ps2_name` asserts the object has NO
oracle name, each time on the same measured claim: *the compiland owns no free 4-byte object in
a dynamically-initialised section*.  "Free" was computed by searching the whole ledger row --
`ps2_name` AND `evidence` -- for the object's name.

⛔⛔ THAT TEST COUNTS A MENTION AS A CLAIM.  t1121 and t1122 write candidate names INTO evidence
in order to record that they were ELIMINATED, so from t1121 onward every object those ticks
discussed began reading as "already claimed" and vanished from the free list.
`cScrollingMenu::ICON_Y_POSITION` appears in three rows' `evidence` and in NO row's `ps2_name`.

⭐ THE CORRECT TEST: an object is claimed iff some row's **`ps2_name`** names it.  That is the
field that means "this row IS that object"; everything else is discussion.

WHAT THIS REPORTS
-----------------
For every row whose `ps2_name` carries a MEASURED-absence marker, it recomputes the compiland's
free 4-byte dynamic objects under the correct test and prints the rows whose claim no longer
holds, with the candidates that reappeared.  ⭐ Rows banked on a BIT-EXACT value match are
listed separately and are unaffected by any of this -- a value match does not consult a free
list.

  python tools/audit_measured_absence.py
  python tools/audit_measured_absence.py --control
"""
import argparse
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')

LAY = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\S+)\s+(.*?)\s*\(([^()]*?)\s*\)\s*$')
DYN = ('.bss', '.sbss', '.rodata')
OWN_P = re.compile(r'\(([^()]*\.cpp)\)\s*$')
OWN_B = re.compile(r'^([^()]*\.cpp)\s*$')
EST = re.compile(r'ESTABLISHED t\d+ = ([^\]]+?)\]')
# ⚠ t1127: this must match the RE-MEASURED wording too.  The first version required
# `MEASURED t<digits>` and the moment t1127 reworded 52 rows to `MEASURED, RE-MEASURED t1127;
# first t1119` they silently left the audit's population -- the count fell 227 -> 175 and the
# audit reported 0 failures because it had stopped looking at them.
MARK = re.compile(r'NO ORACLE NAME -- MEASURED')
FIRST = re.compile(r'first t(\d+)|MEASURED t(\d+)')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def load(ledger):
    objs = collections.defaultdict(list)
    real = set()
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if not m:
            continue
        addr, size, sect, name, comp = m.groups()
        name, comp = name.strip(), comp.strip()
        real.add(comp)
        if sect in DYN and not name.startswith('@'):
            objs[comp].append((name, sect, int(addr, 16), int(size, 16)))
    canon = {c.lower(): c for c in real}
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    return objs, canon, st


def comp_of(v, canon):
    o = v.get('owner') or ''
    m = OWN_P.search(o) or OWN_B.match(o)
    c = canon.get(m.group(1).strip().lower()) if m else None
    if not c:
        m2 = EST.search(v.get('ps2_name') or '')
        if m2:
            c = canon.get(m2.group(1).strip().lower())
    return c


def claimed_names(st):
    """⭐ A claim lives in ps2_name and nowhere else."""
    return ' || '.join((v.get('ps2_name') or '') for v in st.values())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()
    objs, canon, st = load(args.ledger)

    strict = claimed_names(st)
    loose = strict + ' || ' + ' || '.join((v.get('evidence') or '') for v in st.values())

    # ⛔ t1127: the bare-`ret` rows (t1125) carry a MEASURED-absence marker too, but their claim is
    # "this body stores nothing, so there is no object" -- it never consults a free list and is
    # untouched by the defect this audit is about.  Keep the two kinds apart.
    rows = [(k, v) for k, v in sorted(st.items())
            if MARK.search(v.get('ps2_name') or '')
            and 'NO OBJECT AT ALL' not in (v.get('ps2_name') or '')]
    def firsttick(nm):
        m = FIRST.search(nm)
        return (m.group(1) or m.group(2)) if m else '?'
    byt = collections.Counter(firsttick(v['ps2_name']) for _k, v in rows)
    out('rows asserting a MEASURED absence: %d   %s'
        % (len(rows), dict(sorted(byt.items()))))

    still, broken = [], []
    for k, v in rows:
        c = comp_of(v, canon)
        if not c:
            continue
        # ⭐ t1127: `Name$n` sitting beside a 1-byte `init$n+1` guard in .sbss is a FUNCTION-LOCAL
        # static -- initialised lazily on first call, never from the file-scope CRT table -- so it
        # is not a candidate for any table body.
        gnums = set(o[0][5:] for o in objs.get(c, []) if o[0].startswith('init$') and o[3] == 1)

        def local_static(nm):
            m = re.search(r'\$(\d+)$', nm)
            return bool(m) and any(g.isdigit() and 0 < int(g) - int(m.group(1)) <= 2
                                   for g in gnums)

        free_strict = [o[0] for o in objs.get(c, [])
                       if o[3] == 4 and o[0] not in strict and not local_static(o[0])]
        free_loose = [o[0] for o in objs.get(c, []) if o[3] == 4 and o[0] not in loose]
        # ⭐ t1127: a row may legitimately have free candidates PROVIDED IT ACCOUNTS FOR EACH ONE
        # in its own evidence.  The defect being audited is a candidate that is SILENTLY absent,
        # not one that is named and eliminated.  So the invariant is: every free candidate appears
        # in this row's evidence.
        mine = v.get('evidence') or ''
        unhandled = [n for n in free_strict if n not in mine]
        if unhandled:
            broken.append((k, c, unhandled, free_loose))
        else:
            still.append((k, c))
    out('  every free candidate is named and eliminated in the row    : %d' % len(still))
    out('  A FREE CANDIDATE THE ROW NEVER MENTIONS (the defect)       : %d' % len(broken))
    bycomp = collections.Counter(b[1] for b in broken)
    # t1215: this used to print `cands[:4]` -- a display cap -- AND only the FIRST broken row's
    # candidate list while claiming it for all n rows.  Both made the report readable as a
    # population it is not.  Print every row's own list, in full.
    for c, n in bycomp.most_common():
        out('      %-34s %3d row(s)' % (c, n))
        for k, bc, cands, _loose in [b for b in broken if b[1] == c]:
            out('          %s  %d unnamed candidate(s): %s' % (k, len(cands), ', '.join(cands)))

    if args.control:
        out('')
        out('CONTROLS (t1127)')
        # the bug must be demonstrable: at least one object claimed by NO ps2_name but present
        # in some evidence field
        ghosts = [o[0] for c in objs for o in objs[c]
                  if o[0] not in strict and o[0] in loose]
        p1 = len(ghosts) > 0
        out('  the loose test counts >=1 object as claimed that no ps2_name names  %s  (%d)'
            % ('PASS' if p1 else 'FAIL', len(ghosts)))
        out('      e.g. %s' % sorted(set(ghosts))[:4])
        # a name that IS claimed must be seen by both tests
        p2 = ('MF_IntoRunBlend' in strict and 'NoName' in strict)
        out('  a genuinely claimed name is visible to the strict test            %s'
            % ('PASS' if p2 else 'FAIL'))
        # and the strict test must be a SUBSET relation: anything strict-claimed is loose-claimed
        p3 = all((o[0] in loose) for c in objs for o in objs[c] if o[0] in strict)
        out('  strict-claimed implies loose-claimed (the bug is one-directional) %s'
            % ('PASS' if p3 else 'FAIL'))
        return 0 if (p1 and p2 and p3) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
