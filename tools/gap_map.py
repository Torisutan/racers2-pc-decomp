"""Gap map: dump every rowed address in [LO, HI) WITH its extent and print the unaccounted-for holes.

    python tools/gap_map.py 0x00495000 0x00499500

**THE SPAN IS THE PARAMETER THAT MATTERS.** t302 re-ran the map over a WIDER range than t297 had used
and immediately found four large holes (778 / 568 / 362 / 252 bytes) that had never been on the list --
nothing had changed, the earlier map was simply too narrow. A short span hides holes SILENTLY rather
than reporting them, so widen deliberately and re-run after every few banked rows.

Rows whose pc_size is missing/unparseable are listed separately: with an unknown extent every hole after
them is an UPPER BOUND, not a measurement.

WARNING: a jump table is data that looks like a hole (e.g. 0x004988bc, 0x00496418, 0x00496127).
Confirm a hole is code before treating it as a target.
"""
import json, io, os, sys

sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='ascii', errors='replace')

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
P = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json')

# Recorded DATA ISLANDS (docs/evidence/_audit/text_data_islands.json). The docstring above says a
# jump table is data that looks like a hole -- this is what stops every one of them having to be
# re-discovered by hand: a RESOLVED island is annotated and subtracted from the unexplained total.
# Presentation only: a registry entry can never make a check pass, and status=unresolved entries are
# annotated but NOT subtracted, because their extent is not trusted.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import audit_jump_tables as AJT
ISLANDS_RESOLVED = AJT.load_islands()[0]
ISLANDS_ALL = AJT.load_islands(AJT.ISLANDS, resolved_only=False)[0]

if len(sys.argv) != 3:
    print(__doc__)
    sys.exit(2)
LO = int(sys.argv[1], 16)
HI = int(sys.argv[2], 16)
assert LO < HI, 'empty range'

d = json.loads(open(P, 'rb').read().decode('latin-1'))
rows = []
for k, v in d['functions'].items():
    try:
        a = int(k.split('#')[0], 16)
    except ValueError:
        continue
    if not (LO <= a < HI):
        continue
    sz = str(v.get('pc_size') or '0')
    try:
        n = int(sz, 16) if sz.startswith('0x') else int(sz)
    except ValueError:
        n = 0
    rows.append((a, n, v.get('state'), (v.get('ps2_name') or '')[:60]))
rows.sort()
assert rows, 'no rows in range -- WRONG RANGE OR WRONG KEY FORMAT'

print('rowed functions in [%08x, %08x): %d' % (LO, HI, len(rows)))
nosize = [r for r in rows if r[1] == 0]
print('rows with NO usable pc_size (holes below are UPPER BOUNDS): %d' % len(nosize))
for a, n, st, nm in nosize:
    print('   !! 0x%08x  size=?  %-14s %s' % (a, st, nm))

holes = []
cur = LO
for a, n, st, nm in rows:
    if a > cur:
        holes.append((cur, a - cur))
    cur = max(cur, a + n)
if cur < HI:
    holes.append((cur, HI - cur))

def _hit(islands, s, n):
    """(overlapping bytes, labels) for islands inside hole [s, s+n)."""
    tot, labels = 0, []
    for lo, hi, e in islands:
        o = min(hi, s + n) - max(lo, s)
        if o > 0:
            tot += o
            labels.append('%s %s+0x%x owner %s' % (e['kind'], e['start'], e['bytes'],
                                                   e.get('owner') or '?'))
    return tot, labels


print('\nHOLES (start, bytes), largest first:')
isl_tot = isl_holes = 0
for s, n in sorted(holes, key=lambda h: -h[1]):
    if n < 8:
        continue
    prev = [r for r in rows if r[0] + r[1] <= s]
    nxt = [r for r in rows if r[0] >= s + n]
    p = prev[-1] if prev else None
    q = nxt[0] if nxt else None
    ov, labels = _hit(ISLANDS_RESOLVED, s, n)
    uov, ulabels = _hit([(a, b, e) for a, b, e in ISLANDS_ALL
                         if e.get('status') not in AJT.ISLAND_RESOLVED], s, n)
    isl_tot += ov
    isl_holes += 1 if ov else 0
    print('  0x%08x  %5d bytes   after %s   before %s%s%s' % (
        s, n,
        ('0x%08x %s' % (p[0], p[3][:34])) if p else '(start)',
        ('0x%08x %s' % (q[0], q[3][:34])) if q else '(end)',
        ('   [RECORDED ISLAND: %s]' % '; '.join(labels)) if labels else '',
        ('   [unresolved candidate %s -- extent NOT trusted, still work]'
         % '; '.join(ulabels)) if ulabels else ''))
tot = sum(n for s, n in holes if n >= 8)
print('\ntotal hole bytes (>=8): %d' % tot)
print('  RECORDED data islands: %d B in %d holes -- DATA, not a code target '
      '(docs/evidence/_audit/text_data_islands.json; check with '
      'tools/audit_jump_tables.py --verify-islands)' % (isl_tot, isl_holes))
print('  UNEXPLAINED remainder: %d B' % (tot - isl_tot))
