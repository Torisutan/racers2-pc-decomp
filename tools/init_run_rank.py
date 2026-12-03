# -*- coding: utf-8 -*-
"""Rank the remaining UNROWED initializer bodies by contiguous run, biggest first.

Target selection only: the consumer-backed ranking (init_consumer --list) is down to
sixteen TUs with one body each, so the signal it sorts by is exhausted.  A contiguous
per-.obj run is the unit a tick actually closes, so rank by that instead.
"""
import json
import os
import struct

os.chdir('C:/Games/decompLR2.rep')
PE = 'docs/reference/LR2/LEGO Racers 2.exe'
b = open(PE, 'rb').read()
TRO, TVA = 0x1000, 0x00401000


def rd(va, n):
    return b[TRO + va - TVA:TRO + va - TVA + n]


TBL_LO, TBL_HI = 0x0053d004, 0x0053dee4
# .data raw offset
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
bodies = []
for a in range(TBL_LO, TBL_HI, 4):
    w = struct.unpack_from('<I', b, dro + a - dva)[0]
    if not (TVA <= w < 0x0052ea08):
        continue
    thunk = rd(w, 5)
    if thunk[0] not in (0xE9, 0xE8):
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

runs = []
cur = []
for i, a in enumerate(bodies):
    if cur and a - cur[-1] > 0x400:
        runs.append(cur)
        cur = []
    cur.append(a)
if cur:
    runs.append(cur)

scored = []
for r in runs:
    un = [a for a in r if a not in rowed]
    if un:
        scored.append((len(un), len(r), r[0], r[-1], un))
scored.sort(reverse=True)

print('table pointers %d -> %d distinct bodies; %d runs (gap > 0x400)'
      % ((TBL_HI - TBL_LO) // 4, len(bodies), len(runs)))
print('total unrowed bodies: %d' % sum(s[0] for s in scored))
print()
print('%-6s %-6s %-12s %-12s' % ('unrow', 'total', 'run start', 'run end'))
for n, tot, lo, hi, un in scored[:20]:
    print('%-6d %-6d 0x%08x   0x%08x   first unrowed 0x%08x' % (n, tot, lo, hi, un[0]))
