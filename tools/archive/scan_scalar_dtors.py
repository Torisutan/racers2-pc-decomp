import sys, struct, json, re
sys.path.insert(0, r'C:\Games\decompLR2.rep\tools')
import match_function_2 as M

data = open(M.OG_EXE, 'rb').read()
pe = struct.unpack_from('<I', data, 0x3c)[0]
nsec = struct.unpack_from('<H', data, pe + 6)[0]
optsz = struct.unpack_from('<H', data, pe + 20)[0]
imgbase = struct.unpack_from('<I', data, pe + 24 + 28)[0]
secs = []
off = pe + 24 + optsz
for i in range(nsec):
    nm = data[off:off + 8].rstrip(b'\0').decode('latin-1')
    vsz, va, rsz, ptr = struct.unpack_from('<IIII', data, off + 8)
    secs.append((nm, va, vsz, ptr, rsz))
    off += 40

TEXT = [s for s in secs if s[0] == '.text'][0]
_, tva, tvsz, tptr, trsz = TEXT
TVA0 = imgbase + tva
TEND = TVA0 + max(tvsz, trsz)

def va_of(o):
    return imgbase + tva + (o - tptr)

P = r'C:\Games\decompLR2.rep\docs\evidence\_audit\status.json'
d = json.loads(open(P, 'rb').read().decode('latin-1'))
fns = d['functions']
PLAIN = re.compile(r'^0x[0-9a-f]{8}$')
ROWED = set(int(a, 16) for a in fns if PLAIN.match(a))

# every dword in the image, with the section it lives in -- used to spot vtable slots
DWREF = {}
for snm, sva, vsz, ptr, rsz in secs:
    if snm not in ('.rdata', '.data'):
        continue
    for o in range(ptr, ptr + rsz - 3, 4):
        v = struct.unpack_from('<I', data, o)[0]
        if TVA0 <= v < TEND:
            DWREF.setdefault(v, []).append((snm, imgbase + sva + (o - ptr)))

FILL = (0x90, 0xcc)
TAIL = b'\xf6\x44\x24\x08\x01'     # test byte ptr [esp+8],1  -- the ??_G deleting-flag test

hits = []
p = data.find(TAIL, tptr, tptr + trsz)
while p >= 0:
    # walk BACK to the function entry: the first byte after a >=2-byte filler run
    q = p
    limit = max(tptr, p - 0x400)
    entry = None
    while q > limit:
        if data[q] in FILL and data[q - 1] in FILL:
            # skip back over the whole run, entry is just after it
            r = q
            while r < p and data[r] in FILL:
                r += 1
            entry = r
            break
        q -= 1
    if entry is not None:
        va = va_of(entry)
        hits.append((va, va in ROWED, p - entry))
    p = data.find(TAIL, p + 1, tptr + trsz)

un = [h for h in hits if not h[1]]
print('??_G deleting-flag test sites: %d total, %d at an UNROWED entry' % (len(hits), len(un)))
print()
print('%-12s %-6s %-8s %s' % ('ENTRY', 'OFFTST', 'DWREFS', 'REFS (section:addr)'))
for va, rowed, delta in sorted(un):
    refs = DWREF.get(va, [])
    print('0x%08x   +0x%-4x %-8d %s' % (va, delta, len(refs),
                                        ', '.join('%s:0x%08x' % r for r in refs[:3])))
