# -*- coding: utf-8 -*-
"""ctor_order_screen.py -- which constructors does the t1168 member-initializer lever apply to?

-------------------------------------------------------------------------------------------------
BACKGROUND
-------------------------------------------------------------------------------------------------
MSVC 6.0 emits a constructor as:   base ctors -> MEMBER INITIALIZERS -> vptr stores -> body.
(The member-init position was MEASURED at t1168 in a standalone two-directional probe; before that
the project believed member inits came after the vptr stores, and a floor rested on that belief.)

So for a polymorphic class the reachable orders are:
    * retail = [base call, vptr stores, ...]        -> our body shape agrees natively
    * retail = [base call, body stores, vptr]       -> NOT reachable from a ctor BODY, but exactly
                                                      what a MEMBER INITIALIZER produces. THE LEVER.
    * retail = [base call, vptr, stores, vptr]      -> interleaved; neither shape alone gives it

t1168 broke a two-year-old floor with the middle case. This screen finds every other row it could
apply to, so the vein is worked from a measured list instead of one class at a time.

-------------------------------------------------------------------------------------------------
WHAT IT MEASURES, AND WHAT IT DOES NOT
-------------------------------------------------------------------------------------------------
For each rowed constructor it decodes the body and classifies the stores that follow the FIRST
call, splitting them into VPTR stores (the stored immediate is a .rdata address) and BODY stores
(anything else). It reports the ORDER only.

(!) A LEVER-CANDIDATE VERDICT IS NOT A PREDICTION THAT THE FUNCTION WILL MATCH. It says the retail
order is the one the member-init slot produces. Everything else about the function -- register
allocation, the rest of the body, whether the class can carry a member at all -- is untested here.
The screen's job is to rank, not to promise. t1168's own class needed a raw-offset helper because
its base views model no storage; that detail is invisible to this screen.

-------------------------------------------------------------------------------------------------
CONTROLS -- python tools/ctor_order_screen.py --control
-------------------------------------------------------------------------------------------------
Drawn from the three ctors settled at t1166-t1168, deliberately covering BOTH outcomes:
    0x0044ec20 cLegoSkeleton   LEVER   (body store before the vptrs; byte-DONE only via member-init)
    0x00445ec0 cMechSkeleton   NO-BODY (byte-DONE with a plain body shape)
    0x0043e0c0 cBergSkeleton   NO-BODY (byte-DONE with a plain body shape)
A screen whose controls are all one outcome proves nothing about the other (t1163).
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
RDATA_LO, RDATA_HI = 0x0052f000, 0x0053d000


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


def is_ctor(name):
    """`X::X(` -- a constructor, not a destructor and not a method."""
    if not name or '::' not in name or '~' in name or name.startswith('('):
        return False
    cls, rest = name.split('::', 1)
    return rest.startswith(cls + '(')


def stores_after_call(pe, addr, size):
    """-> (list of ('VPTR'|'BODY', offset, disp, imm), saw_call) following the FIRST call.

    ⛔⛔ t1170 -- THIS ORIGINALLY SAW ONLY `C7` (mov r/m32, imm32) STORES, AND THAT DID NOT MERELY
    UNDERCOUNT, IT MISCLASSIFIED. t1169 recorded the gap as "the printed COUNT is a lower bound",
    reasoning that one immediate store before the vptrs is enough to reach the LEVER bucket. That
    reasoning only covers rows which HAVE an immediate store. cLegoCar::cLegoCar (0x004408a0) has
    NONE -- every one of its ~22 body stores is `89 /r` (mov r/m32, r32) -- so it was reported as
    NO-BODY-STORE when it is in fact INTERLEAVED, with 18 register stores before the two vptr
    stores and 4 more after them. t1169 then quoted that wrong bucket in its own log.
    ⭐ A blind spot that removes evidence does not shift a verdict toward caution; it can invert it.
    """
    b = pe[addr - TVA + TRO:addr - TVA + TRO + size]

    # ⭐⭐ t1171: INSTRUCTION BOUNDARIES COME FROM init_decode, THE VALIDATED DECODER (6 controls).
    # This function used to walk the bytes itself, and hand-rolling a second decoder alongside a
    # validated one produced a new gap every time it met a new function: t1170 the `89 /r` register
    # stores, t1171 the `66` operand-size prefix AND two ModRM forms (`c7 00`, `c7 07`) that the
    # hand-written C7 branch never covered -- on cWeaponSlizer that lost a VPTR store, lost a body
    # store, and MISPARSED a third into a garbage immediate, all at once.
    # Boundaries from the decoder, semantics from here. A boundary set cannot desynchronise.
    try:
        ins, stop = D.decode(b)
        bounds = [o for o, _m, _op, _i in ins]
    except Exception:
        bounds, stop = [], 0
    if stop < len(b):
        bounds = bounds + [o for o in range(stop, len(b))]   # degrade to a byte walk past the stop

    out, seen = [], False
    for i in bounds:
        if i >= len(b) - 1:
            continue
        op = b[i]
        if op == 0xE8 and i + 5 <= len(b):
            seen = True
            continue
        if op == 0x66 and i + 2 < len(b) and b[i + 1] == 0xC7:
            if seen:
                out.append(('BODY', i, None, None))   # a 16-bit store is never a vptr store
            continue
        if op == 0x89 and i + 2 <= len(b):
            # mov r/m32, r32 -- a register store. rm==4 is SIB and rm==5 with mod==0 is an
            # ABSOLUTE store to a global, neither of which is a store through `this`.
            m = b[i + 1]
            mod, rm = m >> 6, m & 7
            if mod == 3 or rm == 4 or (mod == 0 and rm == 5):
                continue
            if mod == 0:
                disp = 0
            elif mod == 1 and i + 3 <= len(b):
                disp = b[i + 2]
            elif mod == 2 and i + 6 <= len(b):
                disp = struct.unpack('<I', b[i + 2:i + 6])[0]
            else:
                continue
            if seen:
                out.append(('BODY', i, disp, None))   # a register store is never a vptr store
            continue
        if op == 0xC7 and i + 6 <= len(b):
            # a REAL ModRM read -- the hand-listed modrm bytes missed `c7 00` and `c7 07`,
            # which on cWeaponSlizer hid one vptr store and one body store (t1171).
            m = b[i + 1]
            mod, rm = m >> 6, m & 7
            if mod == 3 or rm == 4:
                continue
            if mod == 0 and rm == 5:
                continue                      # absolute store to a global, not through `this`
            if mod == 0:
                disp, off = 0, i + 2
            elif mod == 1:
                disp, off = b[i + 2], i + 3
            else:
                disp, off = struct.unpack('<I', b[i + 2:i + 6])[0], i + 6
            if off + 4 > len(b):
                continue
            imm = struct.unpack('<I', b[off:off + 4])[0]
            if seen:
                kind = 'VPTR' if RDATA_LO <= imm < RDATA_HI else 'BODY'
                out.append((kind, i, disp, imm))
            continue

    return out, seen


def classify(pe, addr, size):
    st, seen = stores_after_call(pe, addr, size)
    if not seen:
        return 'NO-BASE-CALL', st
    vp = [s for s in st if s[0] == 'VPTR']
    bd = [s for s in st if s[0] == 'BODY']
    if not vp:
        return 'NO-VPTR', st
    if not bd:
        return 'NO-BODY-STORE', st
    first_v, first_b = vp[0][1], bd[0][1]
    if first_b < first_v:
        return ('LEVER' if all(s[1] < first_v for s in bd) else 'INTERLEAVED'), st
    return 'VPTR-FIRST', st


CONTROLS = [
    (0x0044ec20, 'LEVER'),            # t1168: body store before the vptrs; DONE only via member-init
    (0x00445ec0, 'NO-BODY-STORE'),    # t1166: byte-DONE with a plain body shape
    (0x0043e0c0, 'NO-BODY-STORE'),    # t1166: ditto
    (0x00452460, 'LEVER'),            # t1169: SIX stores before the vptrs, one of them an immediate
    # ⛔ t1170 REGRESSION CONTROL. Every body store here is `89 /r`, none is an immediate, and the
    # C7-only version of this screen called it NO-BODY-STORE. If this ever reports anything but
    # INTERLEAVED again, the register-store decoding has regressed.
    (0x004408a0, 'INTERLEAVED'),
]


def run_controls():
    pe, rows = image(), ledger()
    ok = True
    print('CONTROL -- both outcomes represented')
    for a, want in CONTROLS:
        sz = int(rows[a]['pc_size'], 16)
        got, _ = classify(pe, a, sz)
        good = got == want
        ok &= good
        print('   0x%08x expect %-14s got %-14s %s   %s'
              % (a, want, got, 'PASS' if good else 'FAIL',
                 (rows[a].get('ps2_name') or '')[:40]))
    print('')
    print('CONTROL -- a NON-ctor must be rejected by is_ctor()')
    bad = [n for n in ('cLegoSkeleton::UpdatePhysics()', 'cObject::~cObject()',
                       '(sBestTime::sBestTime() [inferred] -- PC-only copy)') if is_ctor(n)]
    good = not bad
    ok &= good
    print('   rejected all 3 non-ctor names   %s %s' % ('PASS' if good else 'FAIL', bad))
    print('')
    print('ALL CONTROLS %s' % ('PASS' if ok else 'FAIL'))
    return ok


def main():
    if '--control' in sys.argv:
        sys.exit(0 if run_controls() else 1)
    pe, rows = image(), ledger()
    buckets = collections.defaultdict(list)
    for a, v in sorted(rows.items()):
        nm = v.get('ps2_name') or ''
        if not is_ctor(nm):
            continue
        try:
            sz = int((v.get('pc_size') or '0'), 16)
        except ValueError:
            continue
        if not sz:
            continue
        k, st = classify(pe, a, sz)
        buckets[k].append((a, v, st))

    print('rowed constructors screened: %d' % sum(len(x) for x in buckets.values()))
    print('')
    for k in ('LEVER', 'INTERLEAVED', 'VPTR-FIRST', 'NO-BODY-STORE', 'NO-VPTR', 'NO-BASE-CALL'):
        print('   %-14s %d' % (k, len(buckets.get(k, []))))
    print('')
    print('=== LEVER candidates that are NOT already byte-DONE ===')
    n = 0
    for a, v, st in buckets.get('LEVER', []):
        if v.get('state') == 'DONE':
            continue
        n += 1
        bd = [s for s in st if s[0] == 'BODY']
        print('  0x%08x %-6s %-13s %-46s  %d body store(s) before %d vptr'
              % (a, v.get('pc_size'), v.get('state'), (v.get('ps2_name') or '')[:46],
                 len(bd), len([s for s in st if s[0] == 'VPTR'])))
    if not n:
        print('   none')


if __name__ == '__main__':
    main()
