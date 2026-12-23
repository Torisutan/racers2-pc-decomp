import json, re

P = r'C:\Games\decompLR2.rep\docs\evidence\_audit\status.json'
d = json.loads(open(P, 'rb').read().decode('latin-1'))
fns = d['functions']
PLAIN = re.compile(r'^0x[0-9a-f]{8}$')

DIRS = ('src/geyser/', 'src/effects/', 'src/explosion/', 'src/flare/', 'src/particles/',
        'src/firework/', 'src/award/', 'src/waterfall/')

rows = []
for a, r in fns.items():
    if not PLAIN.match(a):
        continue
    s = r.get('src') or ''
    if not s.startswith(DIRS):
        continue
    sz = r.get('pc_size')
    try:
        n = int(sz, 16) if sz else None
    except Exception:
        n = None
    rows.append((int(a, 16), n, s, r.get('state'), r.get('ps2_name') or '', bool(r.get('golden'))))

rows.sort()
print('effect-family rows: %d' % len(rows))
print()
holes = []
for i in range(len(rows) - 1):
    va, n, s, st, nm, g = rows[i]
    nva, _, ns, _, _, _ = rows[i + 1]
    if n is None or s != ns:
        continue
    end = va + n
    gap = nva - end
    if gap >= 0x20:                     # big enough to hold a real function, not just filler
        holes.append((gap, end, nva, s, nm, st, g))

holes.sort(reverse=True)
print('%-5s %-10s %-10s %-32s %s' % ('GAP', 'HOLE@', 'NEXT', 'SRC', 'PRECEDING FN'))
for gap, end, nva, s, nm, st, g in holes[:30]:
    print('%-5s 0x%08x 0x%08x %-32s %s' % (hex(gap), end, nva, s.replace('src/', ''), nm[:46]))
print()
print('total holes >=0x20: %d ; total hole bytes: 0x%x' % (len(holes), sum(h[0] for h in holes)))
