# -*- coding: utf-8 -*-
"""Blast radius of the t1102 DATA_HI fix, plus a census of ret-only initializer bodies."""
import json
import os
import struct

os.chdir('C:/Games/decompLR2.rep')
b = open('docs/reference/LR2/LEGO Racers 2.exe', 'rb').read()
TRO, TVA = 0x1000, 0x00401000
TBL_LO, TBL_HI = 0x0053d004, 0x0053dee4

ph = struct.unpack_from('<I', b, 0x3C)[0]
nsec = struct.unpack_from('<H', b, ph + 6)[0]
optsz = struct.unpack_from('<H', b, ph + 20)[0]
secs = {}
for i in range(nsec):
    o = ph + 24 + optsz + i * 40
    nm = b[o:o + 8].rstrip(b'\x00').decode()
    vsz, va, rsz, ro = struct.unpack_from('<IIII', b, o + 8)
    secs[nm] = (0x00400000 + va, vsz, rsz, ro)
dva, dvsz, drsz, dro = secs['.data']

OLD_HI, NEW_HI = 0x00600000, dva + dvsz
LO = 0x0053d000


def rd(va, n):
    return b[TRO + va - TVA:TRO + va - TVA + n]


bodies = []
for a in range(TBL_LO, TBL_HI, 4):
    w = struct.unpack_from('<I', b, dro + a - dva)[0]
    if not (TVA <= w < 0x0052ea08):
        continue
    if rd(w, 1)[0] not in (0xE9, 0xE8):
        continue
    bodies.append(w + 0x10)
bodies = sorted(set(bodies))

st = json.loads(open('docs/evidence/_audit/status.json', 'rb').read().decode('latin-1'))['functions']
rowed = set()
for k in st:
    try:
        rowed.add(int(k.split('#')[0], 16))
    except ValueError:
        pass

# bound each body at the next body (or +0x400), scan its bytes for abs32 destinations
retonly, hidden, hidden_rows = [], [], []
for i, a in enumerate(bodies):
    end = min(bodies[i + 1] - 0x10, a + 0x400) if i + 1 < len(bodies) else a + 0x400
    n = max(1, end - a)
    d = rd(a, n)
    if d[0] == 0xC3:
        retonly.append(a)
        continue
    # first ret followed only by padding
    stop = len(d)
    for j in range(len(d) - 1, -1, -1):
        if d[j] == 0xC3 and all(x in (0x90, 0xCC) for x in d[j + 1:]):
            stop = j + 1
    seen_old = seen_new = False
    for j in range(0, max(0, stop - 4)):
        w = struct.unpack_from('<I', d, j)[0]
        if LO <= w < NEW_HI:
            seen_new = True
            if not (LO <= w < OLD_HI):
                seen_old = True
    if seen_old:
        hidden.append(a)
        if a in rowed:
            hidden_rows.append(a)

print('table bodies: %d   rowed: %d' % (len(bodies), len([a for a in bodies if a in rowed])))
print()
print('=== t1102 BLAST RADIUS: bodies with a destination ABOVE the old 0x00600000 cap')
print('  bodies affected      : %d' % len(hidden))
print('  of those ALREADY ROWED: %d  %s' % (len(hidden_rows),
                                            ['0x%08x' % a for a in hidden_rows[:8]]))
print('  still unrowed         : %d' % (len(hidden) - len(hidden_rows)))
print('  first few             : %s' % ['0x%08x' % a for a in hidden[:10]])
print()
print('=== RET-ONLY INITIALIZER BODIES (a single 0xc3)')
print('  total                 : %d' % len(retonly))
print('  rowed                 : %d' % len([a for a in retonly if a in rowed]))
print('  first few             : %s' % ['0x%08x' % a for a in retonly[:10]])
