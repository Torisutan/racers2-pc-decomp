#!/usr/bin/env python
"""ENUMERATE every tiny function body in .text, so an ABSENCE can be argued whole-image.

WHY (t1050). `screen_findable`'s EMPTY class was shown to be worthless as evidence of inlining:
the twins that still CALL a real header inline are a small minority, because MSVC inlines it at
most sites. So "no twin calls it" cannot close a symbol. What CAN close it is the other direction:
if the PC image contains NO BODY OF THE RIGHT SHAPE AT ALL, the symbol was not emitted.

That is an absence claim about a REGION -- the whole of .text -- and t1047 is the standing lesson
about those: A NEGATIVE CLAIM ABOUT A REGION NEEDS A SWEEP, NOT SAMPLES.

THE ENTRY SET is the union of two independently-derived populations, which is what makes it
trustworthy:
  * every rowed start in status.json, and
  * every 16-aligned direct `call` target in .text (t1048: an `e8` target IS an entry by
    construction; 16-alignment plus the noise-floor check leaves ~1 false decode in 568).
A body missed by both would have to be called only indirectly AND be unrowed.

THE BODY BOUND is [entry, next entry), trimmed of trailing 0x90/0xcc padding. That is exact for
adjacent COMDATs, which is what tiny bodies are, and it never over-reads into a neighbour.

⛔ BYTES ARE USED HERE FOR EXISTENCE AND ARITY ONLY, NEVER FOR IDENTITY. `ret imm16` is arity;
grouping identical byte strings finds ICF folds. WHICH class a body belongs to is still an ORACLE
question -- see t1049, where the 8-for-8 argument alignment did the naming and the byte scan only
established that exactly ONE copy of the body existed.

Usage:
    python tools/audit_tiny_bodies.py --ret 4                 # every body ending `ret 4`
    python tools/audit_tiny_bodies.py --ret 12 --max-size 32  # the t1049 control population
    python tools/audit_tiny_bodies.py --ret 4 --copies        # only bodies that look like a
                                                              # this <- arg dword copy, any width
"""
import argparse
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
CRT = 0x00510000
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def entries(tx, st):
    """Rowed starts UNION 16-aligned call targets. Both populations are reported."""
    rowed = set()
    for k in st:
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        if m:
            rowed.add(int(m.group(1), 16))
    called = set()
    i = 0
    while i < len(tx) - 5:
        if tx[i] == 0xE8:
            t = TVA + i + 5 + struct.unpack_from('<i', tx, i + 1)[0]
            if TVA <= t < TVA + TLEN and t % 16 == 0:
                called.add(t)
            i += 5
        else:
            i += 1
    return rowed, called


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ret', type=int, required=True, help='stack bytes freed by the terminator')
    ap.add_argument('--max-size', type=lambda s: int(s, 0), default=0x30)
    ap.add_argument('--copies', action='store_true',
                    help='keep only bodies whose stores are a straight [this+k] <- [src+k] copy')
    ap.add_argument('--top', type=int, default=60)
    ap.add_argument('--anywhere', action='store_true',
                    help='ignore the entry set: test EVERY 16-aligned offset in .text')
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    tx = pe[TRO:TRO + TLEN]
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rowed, called = entries(tx, st)
    ent = sorted(a for a in (rowed | called) if TVA <= a < TVA + TLEN)
    out('entry set: %d rowed + %d 16-aligned call targets -> %d distinct'
        % (len(rowed), len(called), len(ent)))

    term = bytes([0xC2]) + struct.pack('<H', args.ret) if args.ret else b'\xc3'

    if args.anywhere:
        # ⭐ THE ENTRY SET HAS ONE HOLE AND THIS MODE CLOSES IT: a body that is never the target of
        # a direct call and carries no row is invisible to it. The PS2 image proves that is not
        # hypothetical -- its own Vector copy ctor at 0x00209A30 has ZERO callers, an emitted COMDAT
        # nothing reaches. So for an ABSENCE claim, test every 16-aligned offset instead and let the
        # SHAPE do the filtering: straight-line dword moves, ending in the right `ret imm16`.
        found = []
        for off in range(0, TLEN - 4, 16):
            w = tx[off:off + args.max_size]
            e = w.find(term)
            if e < 0:
                continue
            w = w[:e + len(term)]
            if any(b in w for b in (0xE8, 0xC7, 0xEB, 0xE9, 0x0F)) or b'\xff\x15' in w:
                continue
            if not (w.count(b'\x89') >= 3 or b'\xf3\xa5' in w):
                continue
            if not (b'\x8b\xc1' in w or b'\x8b\xf1' in w or b'\x8b\xd1' in w
                    or b'\x8b\x44\x24' in w or b'\x8b\x4c\x24' in w):
                continue
            found.append((TVA + off, len(w)))
        out('\n--anywhere: every 16-aligned offset tested, %d shape hit(s) for `ret %d`'
            % (len(found), args.ret))
        for a, n in found:
            k = '0x%08x' % a
            v = st.get(k)
            out('   0x%08x  %2d bytes  %-46s %s'
                % (a, n, (v.get('ps2_name') or '(unnamed row)')[:46] if v else 'UNROWED',
                   'entry-set: yes' if a in rowed or a in called else 'entry-set: NO'))
        return 0

    hits = []
    for j, a in enumerate(ent[:-1]):
        n = ent[j + 1] - a
        if not (0 < n <= args.max_size):
            continue
        d = tx[a - TVA:a - TVA + n].rstrip(b'\x90').rstrip(b'\xcc')
        if not d.endswith(term):
            continue
        if args.copies:
            # a copy ctor moves dwords through a register: `8b <mod> ... 89 <mod>` pairs and
            # nothing else of substance. Reject anything holding an immediate store (c7) or a
            # call (e8), which is what separates a ctor body from a small initialiser.
            if b'\xe8' in d or b'\xc7' in d:
                continue
            if d.count(b'\x89') < 2:
                continue
        hits.append((a, len(d), d))

    out('bodies <= 0x%x ending `ret %d`%s: %d\n'
        % (args.max_size, args.ret, ' [copy-shaped]' if args.copies else '', len(hits)))
    groups = {}
    for a, n, d in hits:
        groups.setdefault(d, []).append(a)
    out('%d distinct byte strings (a repeated one means ICF did NOT fold it)' % len(groups))
    for a, n, d in sorted(hits, key=lambda h: h[1])[:args.top]:
        k = '0x%08x' % a
        v = st.get(k)
        who = (v.get('ps2_name') or '(unnamed row)')[:46] if v else 'UNROWED'
        dup = len(groups[d])
        out('   0x%08x  %2d bytes  %-46s %s' % (a, n, who, '' if dup == 1 else '[x%d copies]' % dup))
    return 0


if __name__ == '__main__':
    sys.exit(main())
