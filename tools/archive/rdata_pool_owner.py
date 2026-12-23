# -*- coding: utf-8 -*-
"""ATTRIBUTE AN .obj BY THE STRING LITERALS IN ITS OWN .rdata CONSTANT POOL. (t1115)

THE CLAIM
---------
`.rdata` is emitted per-`.obj` in link order, so the constants one compiland contributes sit
in one contiguous stretch.  Many of this game's compilands also put a DEBUG TAG STRING in
that stretch -- `"lego brick array in Car Display "`, `"cScriptTrigger"` -- and a string is
referenced by name from `.text`, so its referencer's compiland names the whole pool.

  => TAKE A CONSTANT THE .obj OWNS (e.g. the 0.5f its MF_IntoRunBlend initializer divides),
     WALK .rdata OUTWARD TO THE NEAREST STRINGS, AND READ OFF WHO REFERENCES THEM.

This is the lever that resolved t1113's Builder Common.cpp / Car Display.cpp collision, where
one-sided `.text` adjacency (measured 25% wrong at t1111) could not.  ⭐ A shared string
literal is the TOP of the evidence order; a neighbouring function is near the bottom.

THE DISTANCE IS THE WHOLE RULE, AND IT IS MEASURED
--------------------------------------------------
Controlled against the 53 `MF_IntoRunBlend` bodies whose compiland the ledger already
establishes, taking the constant each one divides:

    nearest string in EITHER direction, +-0x40 : 25 agree, 19 WRONG   (43% wrong -- unusable)
    forward only, <= 0x20                      : 27 agree,  7 WRONG
    forward only, <= 0x8                       : 26 agree,  1 WRONG
    forward only, EXACTLY +4                   : 18 agree,  0 WRONG, 35 no answer   <== the rule

⭐ Why +4: these constants are the FIRST in their compiland's pool (the shared header is
included first), so the dword after is still that `.obj`'s while anything BEFORE belongs to
the previous one.  The single miss at <=0x8 was `0x0040b490` -- forward string at +8, owned
by the NEXT compiland (Race Control.cpp) while the body is Pause Mode.cpp's.  That fixed the
threshold.  ⛔ Coverage is the price: the rule declines on 35 of 53.

⭐ t1117 WIDENED THE INPUT, NOT THE RULE: try +4 on EVERY constant any body in the `.obj`'s
initializer run reads, not only on its `MF_IntoRunTime`.  Re-controlled over the 82 runs whose
compiland the ledger establishes: **20 agree, 0 WRONG, 62 no answer**.  Coverage 18 -> 20, error
rate still zero.  ⛔ Exclude the image-wide shared constants first -- `0x0052f2d0` (1.0f) and
`0x0052f440` (PI) have 88+ referers between them and no `.obj` identity.

⚠ AND MEASURE THE RANGE YOU SCAN.  A first attempt at this capped operands at `0x0053d000`
("`.rdata` only") and silently dropped every constant these bodies read out of `.data`,
scoring 0 of 82 and looking like a refutation of the whole idea.  The measured end of `.data`
is `0x00703b98` (t1102, which was the same bug).  ⛔ A range boundary taken from a section
name is not a measurement.

WHAT IT IS NOT
--------------
⛔ +4 is a threshold FITTED ON THIS FAMILY, not a measured `.obj` boundary.  A compiland whose
pool happens to open with its predecessor's string would defeat it, and the control cannot
see that case.
⛔ A string shared by many compilands says nothing -- `"NON C OBJECT"` has eight referencers.
Strings with more than `--max-refs` referencers are ignored; letting them in is what made the
first version of this tool answer nothing at all.
⚠ The scan window and the distance limit are DIFFERENT knobs.  The window must be wide enough
to contain the WHOLE string (a 36-char path at +4 is invisible to a +-0x18 window, which is a
bug this tool had for one revision).

  python tools/rdata_pool_owner.py --addr 0x00546f84
  python tools/rdata_pool_owner.py --control
"""
import argparse
import bisect
import collections
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')

OWN_P = re.compile(r'\(([^()]*\.cpp)\)\s*$')
OWN_B = re.compile(r'^([^()]*\.cpp)\s*$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def comp_of(owner):
    m = OWN_P.search(owner or '') or OWN_B.match(owner or '')
    return m.group(1).strip() if m else None


class Image(object):
    def __init__(self):
        self.pe = open(PE, 'rb').read()
        pe = self.pe
        ph = struct.unpack_from('<I', pe, 0x3C)[0]
        n = struct.unpack_from('<H', pe, ph + 6)[0]
        osz = struct.unpack_from('<H', pe, ph + 20)[0]
        self.secs = []
        for i in range(n):
            o = ph + 24 + osz + i * 40
            nm = pe[o:o + 8].rstrip(b'\x00').decode('latin-1')
            vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
            self.secs.append((nm, 0x00400000 + va, vsz, ro, rsz))
        t = [s for s in self.secs if s[0] == '.text'][0]
        self.tva, self.tro = t[1], t[3]
        self.tsz = min(t[4], t[2] or t[4])

    def rd(self, va, k):
        for nm, base, vsz, ro, rsz in self.secs:
            if base <= va < base + max(vsz, rsz):
                off = ro + (va - base)
                r = self.pe[off:off + k]
                return r + b'\x00' * (k - len(r))
        return b'\x00' * k

    def refs(self, tgt):
        pat = struct.pack('<I', tgt)
        i, o = self.tro, []
        while True:
            i = self.pe.find(pat, i, self.tro + self.tsz - 4)
            if i < 0:
                break
            o.append(self.tva + (i - self.tro))
            i += 1
        return o


def strings_near(img, addr, window):
    """(string_addr, text, distance) for NUL-terminated printable runs near `addr`.

    ⚠ A trailing printable byte of the PRECEDING constant merges into the run -- 0.5f is
    `00 00 00 3f` and 0x3f is '?', which is exactly how the first version of this tool missed
    the string it was built from.  So every 4-aligned offset inside the head of a run is
    offered as a candidate start, and the caller keeps whichever one `.text` actually
    references.
    """
    lo, hi = addr - window, addr + window
    blob = img.rd(lo, hi - lo)
    found = []
    i = 0
    while i < len(blob):
        if 32 <= blob[i] < 127:
            j = i
            while j < len(blob) and 32 <= blob[j] < 127:
                j += 1
            if j < len(blob) and blob[j] == 0 and j - i >= 6:
                for k in range(i, min(i + 8, j)):
                    sa = lo + k
                    if k == i or sa % 4 == 0:
                        found.append((sa, blob[k:j].decode('latin-1'), sa - addr))
            i = j + 1
        else:
            i += 1
    found.sort(key=lambda r: abs(r[2]))
    return found


def owners_for(img, rows, addrs, addr, window=0x80, limit=8, max_refs=3):
    """Compilands referencing a string near `addr`, nearest first.

    ⛔ Only strings with at most `max_refs` `.text` referencers count.  A widely shared
    literal ("NON C OBJECT" has eight) says nothing about which `.obj` owns the pool, and
    letting it in is what made the first version's controls fail.
    """
    hits = []
    for sa, text, dist in strings_near(img, addr, window):
        if len(hits) >= limit:
            break
        sites = img.refs(sa)
        if not sites or len(sites) > max_refs:
            continue
        for site in sites:
            i = bisect.bisect_right(addrs, site) - 1
            c = None
            if i >= 0:
                ad, n, comp = rows[i]
                if n and site < ad + n:
                    c = comp
            hits.append((abs(dist), sa, text, site, c))
    hits.sort()
    return hits


def load_rows(ledger):
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for k, v in st.items():
        a = k.split('#')[0]
        try:
            ad = int(a, 16)
        except ValueError:
            continue
        try:
            n = int(str(v.get('pc_size') or '0'), 16)
        except ValueError:
            n = 0
        rows.append((ad, n, comp_of(v.get('owner'))))
    rows.sort()
    return rows, [r[0] for r in rows]


def verdict(img, rows, addrs, addr, window=0x200, fwd=4):
    """ONLY the string at exactly `addr + fwd` decides.  Everything else is context.

    ⛔ Taking every compiland in the window was the first version's mistake: a +-0x40 window
    already spans two or three `.obj` pools.  Taking the nearest in EITHER direction was the
    second: backwards crosses into the previous `.obj`, and that scored 19 wrong in 44.
    """
    hits = owners_for(img, rows, addrs, addr, window)
    at = [h for h in hits if h[1] - addr == fwd]
    comps = set(c for _d, _s, _t, _site, c in at if c)
    return (list(comps)[0] if len(comps) == 1 else None), hits


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--addr', help='a constant the .obj owns, e.g. 0x00546f84')
    ap.add_argument('--window', default='0x200')
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()

    img = Image()
    rows, addrs = load_rows(args.ledger)
    win = int(args.window, 16)

    if args.addr:
        a = int(args.addr, 16)
        v, hits = verdict(img, rows, addrs, a, win)
        out('constant 0x%08x, +/-0x%x of .rdata' % (a, win))
        for dist, sa, text, site, c in hits:
            out('   %+5d  0x%08x %-40r  referenced 0x%08x by %s'
                % (sa - a, sa, text[:40], site, c or '(no rowed host)'))
        out('VERDICT: %s' % (v or 'SPLIT or EMPTY -- not an answer'))
        return 0 if v else 1

    if args.control:
        out('CONTROLS (t1115)')
        # positive: the t1114 case that the lever was built from
        v, _h = verdict(img, rows, addrs, 0x00546f84, win)
        p1 = v == 'Car Display.cpp'
        out('  positive: 0x00546f84 -> %-28s %s' % (v, 'PASS' if p1 else 'FAIL'))
        # positive: an independent compiland, a long path string at +4
        v2, _h = verdict(img, rows, addrs, 0x00548dfc, win)
        p2 = v2 == 'Weapon Stealth.cpp'
        out('  positive: 0x00548dfc -> %-28s %s' % (v2, 'PASS' if p2 else 'FAIL'))
        # negative: the shared 1.0f belongs to no single .obj and must NOT produce a verdict
        v3, _h = verdict(img, rows, addrs, 0x0052f2d0, win)
        p3 = v3 is None
        out('  negative: 0x0052f2d0, the shared 1.0f -> %-14s %s'
            % (v3 or 'no answer', 'PASS' if p3 else 'FAIL'))
        # negative: the +8 case that fixed the threshold must still decline
        v4, _h = verdict(img, rows, addrs, 0x0053e954, win)
        p4 = v4 is None
        out('  negative: 0x0053e954 (Pause Mode.cpp; its neighbour\'s string sits at +8)')
        out('            -> %-14s %s' % (v4 or 'no answer', 'PASS' if p4 else 'FAIL'))
        return 0 if (p1 and p2 and p3 and p4) else 1

    ap.print_help()
    return 2


if __name__ == '__main__':
    sys.exit(main())
