# -*- coding: utf-8 -*-
"""Report addresses cited in status.json prose that have NO row of their own.

Origin (tick 44e): TWO real functions reached by real calls turned out to have no row --
0x004bce10 (the cGeneralMobile base ctor, found in 44a) and 0x00470ad0 (the emit target of
0x004403f0, found in 44d). BOTH surfaced by accident, from bank-script guards firing on
`assert '<addr>' in fns`. This makes that check systematic.

WHAT IT IS NOT: a list of missing work. A cited address may legitimately have no row --
it can be an INTERIOR address (a padding boundary, a `ret` site, a mid-function label), a
CRT/library routine, or a data address that merely looks like code. The ranking by citation
count is the useful part: an address cited by many rows, on a round boundary, is very likely
a real function entry that the row set simply never got.

VERIFY IN GHIDRA BEFORE ACTING. 44e checked the top hit (0x004bd200, cited by 28 rows) and
found a genuine thiscall prologue installing a vptr -- a constructor. That is evidence for
ONE address; it is not evidence about the other 1240.
"""
import json, os, re, collections, sys

ROOT = r'C:\Games\decompLR2.rep'
STATUS = os.path.join(ROOT, r'docs\evidence\_audit\status.json')

d = json.loads(open(STATUS, 'rb').read().decode('latin-1'))
fns = d['functions']
ROW = re.compile(r'^0x[0-9a-f]{8}$')
rows = set(a for a in fns if ROW.match(a))
nonaddr = [a for a in fns if not ROW.match(a)]
print('keys %d   address-shaped rows %d   NON-ADDRESS keys %d %s'
      % (len(fns), len(rows), len(nonaddr), nonaddr if len(nonaddr) <= 8 else ''))

HEX = re.compile(r'0x[0-9a-fA-F]{8}')
seen = collections.defaultdict(set)
for a, r in fns.items():
    if not ROW.match(a):
        continue
    blob = str(r.get('match') or '') + ' ' + str(r.get('notes') or '')
    for h in HEX.findall(blob):
        seen[h.lower()].add(a)

missing = {h: v for h, v in seen.items() if h not in rows}
num = lambda h: int(h, 16)
# The image's .text runs ~0x00401000..0x00520000. THIS SPLIT IS A HYPOTHESIS -- both sides
# are reported so it can be checked rather than trusted.
text = sorted([h for h in missing if 0x00401000 <= num(h) < 0x00520000], key=num)
high = sorted([h for h in missing if num(h) >= 0x00520000], key=num)
low = sorted([h for h in missing if num(h) < 0x00401000], key=num)

print('distinct 8-hex tokens cited: %d   of those UNROWED: %d' % (len(seen), len(missing)))
print('  .text range 0x00401000..0x00520000 : %d' % len(text))
print('  >= 0x00520000 (likely .rdata/.data) : %d' % len(high))
print('  <  0x00401000 (likely not addresses): %d' % len(low))

topn = int(sys.argv[1]) if len(sys.argv) > 1 else 40
print('\n--- UNROWED, .text range, ranked by citing-row count (top %d) ---' % topn)
for h in sorted(text, key=lambda h: (-len(seen[h]), num(h)))[:topn]:
    cites = sorted(seen[h])
    print('  %s  cited by %2d  e.g. %s' % (h, len(cites), ', '.join(cites[:3])))
