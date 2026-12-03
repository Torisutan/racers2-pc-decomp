# -*- coding: utf-8 -*-
"""vci_sites.py -- index every MSVC6 `vector constructor iterator` call site in .text.

t1162 built this as a scratch script and it closed Game Control.cpp. t1163 promotes it to a tool,
after finding TWO silent defects in the scratch version.

-------------------------------------------------------------------------------------------------
WHY THIS EXISTS
-------------------------------------------------------------------------------------------------
An inlined constructor that initialises a fixed-size ARRAY member does not vanish. MSVC6 does not
open-code the loop; it delegates to the toolchain helper `vector constructor iterator` at
0x00401020, and that helper is __cdecl, so its arguments arrive as pushes:

    push <element ctor> ; push <count> ; push <element size> ; push <object> ; call 0x00401020

So the element COUNT and SIZE survive inlining as LITERAL IMMEDIATES. A PS2 loop's bounds can be
turned into an exact-value search instead of a similarity search. See t1162 in
docs/ai/phaseb-class-recon-loop.md.

-------------------------------------------------------------------------------------------------
THE TWO DEFECTS t1163 FOUND, BOTH SILENT, BOTH IN THE SAME DIRECTION (a wrong answer, not an error)
-------------------------------------------------------------------------------------------------
(1) DECODE-STOP READ AS ABSENCE. The scratch version decoded forward from the containing
    function's entry. init_decode is a CONSERVATIVE-STOP decoder: on 0x00414b00 it stops at +0x77
    while the first call site is at +0xfa. The parse then saw zero pushes and filed the site as
    "unparsed -- 0 push-imm before it", which reads as "this site pushes nothing". It stopped.
    ==> FIX: parse BACKWARDS with a self-check. Try every start offset in a 48-byte window before
    the call, decode forward from each, and keep only starts whose instruction stream lands
    EXACTLY on the call's own offset. A wrong start does not land exactly on the call. The longest
    surviving run wins, and a site with NO surviving run is reported as NO-SYNC, never as empty.

(2) THE ARGUMENT ORDER IS (ctor, count, size, obj) AND THE OBJECT IS NOT ALWAYS A REGISTER.
    The scratch version took the last THREE push-immediates as (ctor, count, size). That is right
    only when the object is pushed from a register (`lea ecx,[..] ; push ecx`), which is what a
    MEMBER array does. A STATIC array pushes the object as an immediate too, and then the last
    three immediates are (count, size, obj) -- every field shifted by one.
    ==> FIX: take the last FOUR pushes positionally, registers included.
    (!) ALL THREE of the scratch version's controls were member-array sites, so the control
    population was DISJOINT from the failure mode and the control passed 3/3 while the tool was
    wrong on static arrays. The controls below deliberately include BOTH kinds.

-------------------------------------------------------------------------------------------------
THE UNROWED-ELEMENT-CTOR VEIN: OPENED t1163, SWEPT AND CLOSED t1164 AT 0. DO NOT RESTART.
-------------------------------------------------------------------------------------------------
An address handed to the iterator as its ctor callback IS a function entry, definitionally, and it
typically has ZERO `e8` callers -- so `audit_unrowed_entries.py` can never reach it and this is the
only sweep that can. The vein was therefore worth walking once, exhaustively:

    t1163  0x004154d0  0xc   Controller Config.cpp  (6 sites; 9 x 4-byte element, two shorts)
    t1164  0x004673e0  0x22  Car Builder.cpp        (1 site; zeroes 0x28 = WheelData's record)

Both are now rowed and `--list` reports **none**. (!) The scratch version at t1162 ALSO reported
"none" -- a FALSE zero caused by the shifted-by-one parse described above. The difference is that
the current zero comes from a parse whose controls cover both object kinds. **A vein closing at 0
means nothing unless the instrument that printed the 0 has a control from the same population.**

Rowing one does NOT close the question of what else sits beside it: reading the gap around
0x004673e0 surfaced 0x00467380, a 0x52-byte record constructor with 20 callers that no sweep had
flagged, because it is an ordinary called function inside an unrowed gap.

-------------------------------------------------------------------------------------------------
CONTROLS -- run `python tools/vci_sites.py --control`
-------------------------------------------------------------------------------------------------
"""
import os, sys, json, struct, collections
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import init_decode as D

PE = os.path.join(ROOT, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
VCI = 0x00401020
# t1163: 48 was too short. MSVC6 freely interleaves unrelated stores between the argument pushes
# and the call -- at 0x00414bfa four `mov <global>,<reg>` stores (6 bytes each) plus a 10-byte
# `mov <global>,imm32` sit in between, pushing the ctor push more than 48 bytes back. The
# positional rule (last four pushes, no intervening `call`) stays safe at a longer window; the
# exact-landing self-check is what keeps a longer window honest.
WINDOW = 112


def image():
    return open(PE, 'rb').read()


def ledger():
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rows = {}
    for _a, k, v in LV.iter_rows(st):
        try:
            rows[int(k.split('#')[0], 16)] = v
        except ValueError:
            pass
    return rows


def find_sites(pe):
    """every `call 0x00401020`. A call target is unambiguous, so this needs no decoding."""
    tx = pe[TRO:TRO + TLEN]
    out = []
    i = 0
    while True:
        j = tx.find(b'\xe8', i)
        if j < 0:
            break
        if j + 5 <= len(tx):
            d = struct.unpack('<i', tx[j + 1:j + 5])[0]
            if TVA + j + 5 + d == VCI:
                out.append(TVA + j)
        i = j + 1
    return out


def pushes_before(pe, site, window=WINDOW):
    """The pushes immediately before `site`, found by a SELF-CHECKING backward parse.

    Returns (list_of_pushes, start_addr) or (None, None) if no start synchronises onto the call.
    Each push is (addr, 'imm'|'reg', value_or_None).
    """
    best = None
    for back in range(window, 0, -1):
        s = site - back
        if s < TVA:
            continue
        d = pe[s - TVA + TRO:site - TVA + TRO + 5]
        ins, stop = D.decode(d)
        offs = [o for o, _m, _op, _im in ins]
        if back not in offs:          # must land EXACTLY on the call
            continue
        run = []
        for o, mn, op, _im in ins:
            if o >= back:
                break
            if mn == 'push':
                run.append((s + o, 'imm', op))
            elif mn == 'pushpop_r' and pe[s - TVA + TRO + o] & 0xF8 == 0x50:
                run.append((s + o, 'reg', None))
            elif mn == 'call':
                run = []              # a nested call consumed the previous args
        best = (run, s)
        break                         # longest synchronising start wins
    return best if best else (None, None)


def tuple_at(pe, site):
    """-> dict(ctor, count, size, obj, kind) or None. Order is (ctor, count, size, obj)."""
    run, _s = pushes_before(pe, site)
    if run is None:
        return None
    if len(run) < 4:
        return {'short': len(run), 'pushes': run}
    ctor, count, size, obj = run[-4:]
    return {
        'ctor': ctor[2] if ctor[1] == 'imm' else None,
        'count': count[2] if count[1] == 'imm' else None,
        'size': size[2] if size[1] == 'imm' else None,
        'obj': obj[2] if obj[1] == 'imm' else None,
        'kind': 'static' if obj[1] == 'imm' else 'member',
    }


def index(pe=None):
    pe = pe or image()
    out = {}
    for s in find_sites(pe):
        out[s] = tuple_at(pe, s)
    return out


# ---------------------------------------------------------------------------------------------
CONTROLS = [
    # (site, ctor, count, size, obj, kind)  -- BOTH kinds are represented on purpose.
    # member-array sites (object in a register) -- these are the t1162 sites
    (0x004070e9, 0x004071a0, 0x19, 0x18, None, 'member'),
    (0x004070fe, 0x004071a0, 0x19, 0x18, None, 'member'),
    (0x00493633, 0x00409190, 0x24, 0x14, None, 'member'),
    # static-array sites (object pushed as an immediate) -- the class the scratch version got
    # WRONG by one field, and the class its controls never touched.
    (0x00414cd1, 0x004154d0, 0x9, 0x4, 0x0055e93c, 'static'),
]


def run_controls():
    pe = image()
    ok = True

    print('CONTROL 1 -- known tuples, BOTH object kinds')
    for site, ctor, count, size, obj, kind in CONTROLS:
        t = tuple_at(pe, site)
        good = (t and t.get('ctor') == ctor and t.get('count') == count
                and t.get('size') == size and t.get('obj') == obj and t.get('kind') == kind)
        ok &= bool(good)
        print('   0x%08x %-7s ctor=%s count=%s size=%s obj=%s   %s'
              % (site, kind,
                 ('0x%08x' % t['ctor']) if t and t.get('ctor') else None,
                 ('0x%x' % t['count']) if t and t.get('count') is not None else None,
                 ('0x%x' % t['size']) if t and t.get('size') is not None else None,
                 ('0x%08x' % t['obj']) if t and t.get('obj') else None,
                 'PASS' if good else 'FAIL'))

    print('')
    print('CONTROL 2 -- the DECODE-STOP defect must not recur')
    # 0x00414b00 stops at +0x77; all six of its sites are past that and MUST still parse.
    six = [s for s in find_sites(pe) if 0x00414b00 <= s < 0x00414b00 + 0x9dc]
    parsed = [s for s in six if (tuple_at(pe, s) or {}).get('count') is not None]
    good = len(six) == 6 and len(parsed) == 6
    ok &= good
    print('   0x00414b00 (init_decode stops at +0x77, first site at +0xfa): '
          '%d sites, %d parsed   %s' % (len(six), len(parsed), 'PASS' if good else 'FAIL'))

    print('')
    print('CONTROL 3 -- NEGATIVE: a non-VCI call must not be parsed as a site')
    # 0x00401410 is a rowed 0xe-byte function that is NOT the iterator.
    fake = [s for s in find_sites(pe) if s == 0x00401410]
    good = not fake
    ok &= good
    print('   0x00401410 (eObjType ctor, not the iterator) is not indexed as a site   %s'
          % ('PASS' if good else 'FAIL'))

    print('')
    print('CONTROL 4 -- NEGATIVE: a start that does not land on the call is rejected')
    # Force a window of 1: no synchronising start exists, so the parse must say NO-SYNC (None),
    # never an empty push list.
    run, s = pushes_before(pe, 0x00414cd1, window=1)
    good = run is None
    ok &= good
    print('   window=1 on a known site returns NO-SYNC rather than "no pushes"   %s'
          % ('PASS' if good else 'FAIL'))

    print('')
    print('ALL CONTROLS %s' % ('PASS' if ok else 'FAIL'))
    return ok


def main():
    if '--control' in sys.argv:
        sys.exit(0 if run_controls() else 1)

    pe = image()
    rows = ledger()
    rs = sorted(rows)
    sizes = {}
    for a, v in rows.items():
        try:
            sizes[a] = int((v.get('pc_size') or '0'), 16)
        except ValueError:
            sizes[a] = 0

    idx = index(pe)
    shapes = collections.Counter()
    nosync = short = 0
    for s, t in sorted(idx.items()):
        if t is None:
            nosync += 1
            continue
        if 'short' in t:
            short += 1
            continue
        shapes[(t['count'], t['size'])] += 1

    print('vector constructor iterator (0x%08x) sites: %d   '
          '[NO-SYNC %d, fewer-than-4-pushes %d]' % (VCI, len(idx), nosync, short))
    print('')
    want = None
    for a in sys.argv[1:]:
        if a.startswith('--near='):
            want = int(a.split('=')[1], 16)
    if want is not None:
        print('sites inside 0x%08x:' % want)
        n = sizes.get(want, 0)
        for s, t in sorted(idx.items()):
            if want <= s < want + n:
                print('   0x%08x  %s' % (s, t))
        return

    print('%-18s %s' % ('(count, size)', 'sites'))
    for k, n in sorted(shapes.items(), key=lambda x: -x[1]):
        lbl = '(0x%x, 0x%x)' % k if None not in k else str(k)
        print('   %-18s %d' % (lbl, n))
    print('')
    print('element ctors that are UNROWED .text bodies:')
    seen = collections.Counter()
    for s, t in idx.items():
        if t and t.get('ctor') and t['ctor'] not in rows and 0x00401000 <= t['ctor'] < 0x0052f000:
            seen[t['ctor']] += 1
    if not seen:
        print('   none')
    for c, n in seen.most_common():
        print('   0x%08x  %d site(s)' % (c, n))


if __name__ == '__main__':
    main()
