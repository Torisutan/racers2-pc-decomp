# -*- coding: utf-8 -*-
"""Find FORCED identifications: a TU with exactly ONE unplaced oracle symbol and ONE unrowed body.

WHY THIS EXISTS (t1303)
-----------------------
`audit_unrowed_entries.py` ranks uncovered bodies by CALL COUNT, and that ranking is actively
misleading for identification: the most-called bodies are the least identifiable ones. The top
two image-wide are a PC-only bitstream reader with NO name anywhere in LR2.MAP (t1192); 81 more
sit in the vendored DirectShow band; 425 are CRT. **CALL COUNT RANKS HELPERS, and a helper shared
by 91 sites is exactly the body the oracle is least likely to name.**

The tick prompt already names the right lever -- **RANK ALIGNMENT: N unclaimed vs N unrowed,
flush, no leftover; THE TILING IS THE CHECK.** This applies it mechanically:

    for each TU (delimited by its shared-header 2*PI markers):
        SLOTS    = uncovered 16-aligned call targets inside the wall
        UNPLACED = out-of-line oracle symbols of that compiland that no row carries
        1 and 1  ->  FORCED

A forced pair must still be CONFIRMED by reading the body (arity, caller, field use). This RANKS;
it does not convict. But a 1:1 tiling is where reading pays off, and a call-count ranking never
surfaces one.

LIMITS, STATED:
  * A wall whose rows attest no single compiland is SKIPPED, not guessed at; `--verbose` counts them.
  * `(func,multidef)` symbols are excluded from UNPLACED: a COMDAT may be emitted into any `.obj`
    or none, so its absence from a TU is not a gap (t1298).
  * The oracle's list is the PS2 build. A PC-only body has no symbol to be forced onto, and a
    PS2-inlined symbol may have no PC body -- so a 1:1 count can be two unrelated absences meeting.
    That is why the verdict is FORCED, never PROVEN.
"""
import os
import re
import sys
import json
import struct
import collections

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
sys.path.insert(0, HERE)
import map_oracle as MO          # the ONE LR2.MAP parser: rules (a)-(d), no greedy class capture
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

# `<n>] <symbol> (<kind>) found in <file>`  -- symbol is NOT \S+ (spaced filenames, t1294)
ROW = re.compile(r'^\s*\d+\]\s+(.+?)\s+\(([^()]*)\)\s+found in\s+(.+?)\s*$')
# GNU-style: <method>__<len><Class><args>  |  __ct__/__dt__/__vt__<len><Class>
MANGLED = re.compile(r'^(__ct|__dt|__vt|[A-Za-z_][A-Za-z0-9_]*)__(\d+)([A-Za-z_][A-Za-z0-9_]*)')


def mangled_key(sym):
    """(cls, meth) for an ORACLE MANGLED symbol, in the same key space audit_src_spelling uses.

    `Close__11cWheelTrackFv` -> ('cWheelTrack', 'Close');  `__ct__11cWheelTrackFv` -> (.., '__ct').
    A free function (`IsPower2__Fi`) has no class and returns (None, 'IsPower2').  Pure.
    """
    return MO.sym_key(sym)       # shared SN decoder: length prefix honoured, bad length refused


def free_key(sym):
    """(None, name) for a FREE function symbol `Name__F...`, else None. Pure."""
    m = re.match(r'^([A-Za-z_][A-Za-z0-9_]*)__F', str(sym or ''))
    return (None, m.group(1)) if m else None


def oracle_key(sym):
    return mangled_key(sym) or free_key(sym)


def gap_bodies(lo, hi, rowspans, pe_at):
    """16-aligned addresses inside a wall's UNROWED gaps that hold code, not padding.

    ⛔⛔⛔ **A SLOT LIST BUILT FROM CALL TARGETS CANNOT TILE AGAINST A SYMBOL LIST THAT
    INCLUDES NEVER-CALLED FUNCTIONS** (t1304). The first version of this tool counted SLOTS =
    uncovered *direct-call targets*, while UNPLACED counted EVERY out-of-line oracle symbol --
    including ones no `e8` ever reaches (vtable-only dispatch, or inlined at every PC call
    site). Two populations that are not comparable, and a 1:1 count between them is not a
    tiling.

    It produced a concrete false FORCED: Object Control.cpp paired its lone uncovered call
    target 0x004a3ca0 (a PC-only `GetpObjList` -> `ShutDownAllObjects` wrapper) with its lone
    unplaced symbol `DontUnlinkMe__7cObjectFv`. The real body is 0x004a2e10 -- a ONE-BYTE `ret`
    sitting in a 0x1b gap, 16-aligned, padded both sides, and the target of NO direct call.

    A gap byte of 0x90 is MSVC inter-function padding; anything else at a 16-aligned offset is
    a body start. ⚠ This RANKS: a gap can hold several bodies and only the first is seen.
    """
    out = []
    spans = sorted(rowspans)
    prev = lo
    holes = []
    for a, end in spans:
        if a >= hi:
            break
        if a > prev:
            holes.append((prev, a))
        prev = max(prev, end)
    if prev < hi:
        holes.append((prev, hi))
    for h0, h1 in holes:
        a = (h0 + 15) & ~15
        while a < h1:
            five = pe_at(a, 5)
            b = five[0] if five else None
            if b is not None and b != 0x90 and not is_boundary_thunk(five):
                out.append(a)
                break               # only the first body in each hole is claimed
            a += 16
    return out


def is_boundary_thunk(five):
    """The project's 5-byte `e9 0b 00 00 00` inter-TU jump thunk (t1306).

    It is followed by eleven 0x90 and lands on the next TU's shared-header marker; the
    dynamic-initializer work has known this shape for hundreds of ticks. It is NOT a function
    body, and counting it as a tiling SLOT inflates every wall that has one -- two of Snow.cpp's
    six 'slots' at t1305 were this pattern.  Pure.
    """
    return bool(five) and len(five) >= 5 and five[0] == 0xe9 and five[1] == 0x0b \
        and five[2] == 0 and five[3] == 0 and five[4] == 0


def fold_phantom(meth, cls, rows_by_meth, rdata_count):
    """Is this 'unplaced' oracle symbol actually PLACED, inside an ICF-FOLDED body? (t1305)

    ⛔⛔⛔ **AN ICF FOLD MAKES ONE COMPILAND'S SYMBOL PERMANENTLY UNPLACED.** MSVC folds
    two identical bodies into one address; that address can carry only ONE name in the ledger,
    so the OTHER class's symbol looks missing for ever and every tiling chases a ghost.

    Live case: `UpdateObject__17cWorldSnowManagerFf` was Snow.cpp's lone unplaced symbol across
    four ticks of tiling. Its body is 0x0046d6f0, ALREADY ROWED as
    `cWorldRainManager::UpdateObject(float)`, and references_to gives TWO .rdata hits --
    0x00532a84 and 0x00532b0c -- the latter being 0x532af4+0x18, slot 6 of cWorldSnowManager's
    OWN vtable. One body, two vtables, two classes.

    A symbol is a FOLD PHANTOM when a row exists for the SAME METHOD NAME on a DIFFERENT class
    AND that row's address is referenced MORE THAN ONCE from data. ⚠ Both conditions are
    needed: a shared method NAME alone is meaningless (`UpdateObject` is on dozens of classes),
    and a multiply-referenced address alone is just a normal virtual. Pure; the caller supplies
    the reference count.
    """
    for other_cls, addr in rows_by_meth.get(meth, ()):
        if other_cls == cls:
            continue
        if rdata_count(addr) > 1:
            return ('FOLD-PHANTOM', other_cls, addr)
    return None


def unplaced_verdict(n_slots, n_unplaced):
    """'FORCED' | 'MULTI' | 'NONE' -- the tiling shape for one TU.

    FORCED only at exactly 1:1. A 2:2 tiling is NOT forced: either body could be either symbol,
    and choosing is a coin flip dressed as a deduction (t1237's floor, applied to tilings). Pure.
    """
    if n_slots == 0 or n_unplaced == 0:
        return 'NONE'
    if n_slots == 1 and n_unplaced == 1:
        return 'FORCED'
    return 'MULTI'


def _controls():
    ok, fail = 0, []

    def eq(tag, got, want):
        if got == want:
            return 1
        fail.append('%s: got %r want %r' % (tag, got, want))
        return 0

    ok += eq('c1 1:1 is FORCED', unplaced_verdict(1, 1), 'FORCED')
    ok += eq('c2 2:2 is NOT forced', unplaced_verdict(2, 2), 'MULTI')
    ok += eq('c3 empty slots', unplaced_verdict(0, 1), 'NONE')
    ok += eq('c3b empty unplaced', unplaced_verdict(1, 0), 'NONE')
    ok += eq('c4 1:3 is not forced', unplaced_verdict(1, 3), 'MULTI')
    # the mangled decode, which is what made the first draft return zero FORCED for everything
    ok += eq('c5 method key', mangled_key('Close__11cWheelTrackFv'), ('cWheelTrack', 'Close'))
    ok += eq('c5b ctor key', mangled_key('__ct__11cWheelTrackFv'), ('cWheelTrack', '__ct'))
    ok += eq('c5c dtor key', mangled_key('__dt__16cSpotLightLinkerFv'), ('cSpotLightLinker', '__dt'))
    # catches the FIRST DRAFT'S BUG: a length prefix that does not match must not silently pass
    ok += eq('c6 bad length is rejected', mangled_key('Close__99cWheelTrackFv'), None)
    # a FREE function has no class -- `IsPower2__Fi` (t1302)
    ok += eq('c7 free function', oracle_key('IsPower2__Fi'), (None, 'IsPower2'))
    ok += eq('c7b a method is not free', free_key('Close__11cWheelTrackFv'), None)
    # fold_phantom (t1305). catches the live ghost: a symbol whose body is ICF-folded with a
    # sibling class's, so it can never be 'placed' under its own name.
    rbm = {'UpdateObject': [('cWorldRainManager', 0x46d6f0)]}
    ok += eq('c10 folded sibling is a phantom',
             fold_phantom('UpdateObject', 'cWorldSnowManager', rbm, lambda a: 2),
             ('FOLD-PHANTOM', 'cWorldRainManager', 0x46d6f0))
    # catches: calling a NORMAL virtual a fold -- one data reference is just a vtable slot
    ok += eq('c10b a single data ref is not a fold',
             fold_phantom('UpdateObject', 'cWorldSnowManager', rbm, lambda a: 1), None)
    # catches: a shared METHOD NAME alone convicting -- the same class is not a sibling
    ok += eq('c10c same class is not a sibling',
             fold_phantom('UpdateObject', 'cWorldRainManager', rbm, lambda a: 9), None)
    # catches: firing when no row carries that method at all
    ok += eq('c10d no candidate row', fold_phantom('Nope', 'cX', rbm, lambda a: 9), None)
    # ⛔⛔⛔ c10e PINS WHY THIS IS NOT WIRED (t1306). Fed a REALISTIC rows_by_meth instead of the
    # one-entry table the earlier controls used, it fires on an UNRELATED class -- because a
    # shared method name plus a multiply-referenced address are both near-universal. The earlier
    # controls could not show this: a synthetic table containing only the true answer cannot
    # exhibit over-firing. THE CONTROL ASSERTS THE DEFECT, so the predicate is not re-wired by
    # someone reading only its docstring.
    _real = {'InitialiseObject': [('cFoyerManager', 0x43a3c0), ('cWorldSnow', 0x46da20)]}
    ok += eq('c10e OVER-FIRES on a shared method name (why it is unwired)',
             fold_phantom('InitialiseObject', 'cBonusAIObject', _real, lambda a: 4)[1],
             'cFoyerManager')
    # gap_bodies (t1304). catches the exact false FORCED: a body that no direct call reaches.
    spans = [(0x1000, 0x1004), (0x1020, 0x1030)]

    def _mk(d, fill=0x90):
        return lambda a, n=1: bytes([d.get(a + i, fill) for i in range(n)])

    ok += eq('c9 a code byte in a gap is a body',
             gap_bodies(0x1000, 0x1030, spans, _mk({0x1010: 0xc3})), [0x1010])
    # catches: calling PADDING a body -- 0x90 fill must yield nothing
    ok += eq('c9b pure padding is not a body', gap_bodies(0x1000, 0x1030, spans, _mk({})), [])
    # catches: an unaligned body start being claimed (MSVC aligns entries)
    ok += eq('c9c only 16-aligned starts',
             gap_bodies(0x1000, 0x1030, spans, _mk({0x1008: 0xc3})), [])
    # catches the t1305 inflation: the 5-byte inter-TU jump thunk is NOT a body
    _thunk = {0x1010: 0xe9, 0x1011: 0x0b, 0x1012: 0, 0x1013: 0, 0x1014: 0}
    ok += eq('c9d e9-0b boundary thunk is not a body',
             gap_bodies(0x1000, 0x1030, spans, _mk(_thunk)), [])
    ok += eq('c9e is_boundary_thunk positive', is_boundary_thunk(bytes([0xe9, 0x0b, 0, 0, 0])), True)
    # catches: any e9 being called a thunk -- a real jmp rel32 is a body's first instruction
    ok += eq('c9f a different jmp is NOT the thunk',
             is_boundary_thunk(bytes([0xe9, 0x40, 0x12, 0, 0])), False)
    # LIVE CROSS-CHECK: our key space must agree with audit_src_spelling's, or every count is wrong
    # ⚠ SCOPE IT HONESTLY: audit_src_spelling's `_LEDGERNAME` only accepts a class beginning with
    # `c` or `s`, so keys outside that shape are NOT in its key space and cannot agree or disagree.
    # The first draft of this control asserted agreement over ALL keys and failed for that reason --
    # an over-broad control reporting a defect that was its own.
    try:
        from audit_src_spelling import oracle_found_in, compiland_of
        fm = oracle_found_in()
        bycm, _byplain = fm
        agree = dis = 0
        for (cls, meth), comps in bycm.items():
            if not re.match(r'^[cs][A-Za-z0-9_]+$', cls or ''):
                continue
            name = ('%s::%s()' % (cls, meth)) if meth not in ('__ct', '__dt') else (
                '%s::%s%s()' % (cls, '~' if meth == '__dt' else '', cls))
            if compiland_of(name, fm) == comps:
                agree += 1
            else:
                dis += 1
        p = agree > 100 and dis == 0
    except Exception:
        p = False
    ok += eq('c8 key space agrees with audit_src_spelling (cs-classes)', p, True)
    return ok, fail


def keyspace_coverage():
    """(in_keyspace, outside) -- how many oracle class keys `_LEDGERNAME` can even parse.

    Reported rather than assumed: a class not matching `^[cs]` is invisible to the shared
    name parser, so any 'unplaced' count involving one is unreliable. A stated blind spot.
    """
    from audit_src_spelling import oracle_found_in
    bycm, _bp = oracle_found_in()
    ins = sum(1 for (c, _m) in bycm if re.match(r'^[cs][A-Za-z0-9_]+$', c or ''))
    return ins, len(bycm) - ins


def build(ledger=LEDGER, verbose=False):
    import audit_obj_split as S
    import audit_unrowed_entries as U
    from audit_src_spelling import oracle_found_in, oracle_kinds, compiland_of, kind_of

    fm, km = oracle_found_in(), oracle_kinds()
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rows = sorted((a, k, v) for a, k, v in LV.iter_rows(st))
    markers = [(a, S.compiland(str(v.get('owner') or '')) or None)
               for a, _k, v in rows if S.is_tu_marker(v)]

    # ---- the oracle's per-compiland OUT-OF-LINE symbol keys -------------------------------
    raw = open(MAP, 'rb').read().decode('latin-1')
    per = collections.defaultdict(set)
    for line in raw.splitlines():
        m = ROW.match(line)
        if not m:
            continue
        sym, kind, comp = m.group(1), m.group(2), m.group(3).strip()
        if not kind.startswith('func') or 'multidef' in kind:
            continue
        k = oracle_key(sym)
        if k:
            per[comp].add((k, sym))

    # ---- keys our rows already carry ------------------------------------------------------
    placed = collections.defaultdict(set)
    for _a, _k, v in rows:
        nm = str(v.get('ps2_name') or v.get('name') or '')
        att = compiland_of(nm, fm)
        if att and len(att) == 1:
            mm = re.match(r'^(?:([A-Za-z_][A-Za-z0-9_]*)::)?([~A-Za-z_][A-Za-z0-9_]*)', nm.strip())
            if not mm:
                continue
            cls, meth = mm.group(1), mm.group(2)
            if cls is None:
                key = (None, meth)
            else:
                if meth.startswith('~'):
                    meth = '__dt'
                elif meth == cls:
                    meth = '__ct'
                key = (cls, meth)
            placed[sorted(att)[0]].add(key)

    # ---- uncovered, 16-aligned, below the CRT cut, not interior to a rowed extent ---------
    targets = U.call_targets()
    starts = sorted(set(a for a, _k, _v in rows))
    sizes = dict((a, int(str(v.get('pc_size') or '0x0'), 16)) for a, _k, v in rows)
    sset = set(starts)
    import bisect

    def covering(a):
        i = bisect.bisect_right(starts, a) - 1
        if i < 0:
            return None
        s = starts[i]
        return s if s <= a < s + max(sizes.get(s, 0), 1) else None

    uncovered = [t for t in sorted(targets)
                 if t < U.CRT and t not in sset and t % 16 == 0 and covering(t) is None]

    walls = collections.defaultdict(list)
    for t in uncovered:
        lo, lo_c, hi, _hc = S.wall_for(t, markers)
        if lo is not None:
            walls[(lo, hi)].append(t)

    # t1304: a call-target slot list is NOT comparable to a symbol list that includes
    # never-called functions. Add the bodies hiding in each wall's UNROWED GAPS.
    pe = open(U.PE, 'rb').read()

    def pe_at(va, n=1):
        off = U.TRO + (va - U.TVA)
        return pe[off:off + n] if 0 <= off < len(pe) else None

    # PARSE the section table; never guess a file offset (t1305).
    _lf = struct.unpack_from('<I', pe, 0x3c)[0]
    _nsec = struct.unpack_from('<H', pe, _lf + 6)[0]
    _optsz = struct.unpack_from('<H', pe, _lf + 20)[0]
    _base = struct.unpack_from('<I', pe, _lf + 24 + 28)[0]
    _sec = {}
    for _i in range(_nsec):
        _o = _lf + 24 + _optsz + _i * 40
        _nm = pe[_o:_o + 8].split(bytes([0]))[0].decode()
        _vsz, _va, _rsz, _ro = struct.unpack_from('<IIII', pe, _o + 8)
        _sec[_nm] = (_base + _va, _vsz, _ro, _rsz)
    _RVA, _RVSZ, _RRAW, _RRSZ = _sec['.rdata']

    def rdata_count(addr):
        """How many 4-byte data references point at this address (i.e. vtable slots)."""
        needle = struct.pack('<I', addr)
        n, i = 0, pe.find(needle, _RRAW, _RRAW + _RRSZ)
        while i != -1:
            n += 1
            i = pe.find(needle, i + 1, _RRAW + _RRSZ)
        return n

    # every row, indexed by METHOD name -> [(class, address)]
    rows_by_meth = collections.defaultdict(list)
    for a, _k, v in rows:
        mm = re.match(r'^([A-Za-z_][A-Za-z0-9_]*)::([~A-Za-z_][A-Za-z0-9_]*)',
                      str(v.get('ps2_name') or '').strip())
        if mm:
            rows_by_meth[mm.group(2)].append((mm.group(1), a))

    spans = [(a, a + int(str(v.get('pc_size') or '0x0'), 16)) for a, _k, v in rows]
    for (lo, hi) in list(walls):
        topa = hi if hi is not None else rows[-1][0] + 1
        for g in gap_bodies(lo, topa, spans, pe_at):
            if g not in walls[(lo, hi)]:
                walls[(lo, hi)].append(g)
    for key in walls:
        walls[key] = sorted(set(walls[key]))

    out, skipped, phantoms = [], 0, []   # phantoms stays EMPTY: fold_phantom is not wired
    for (lo, hi), slots in sorted(walls.items()):
        topa = hi if hi is not None else rows[-1][0] + 1
        att = collections.Counter()
        for a, _k, v in rows:
            if lo <= a < topa:
                nm = str(v.get('ps2_name') or v.get('name') or '')
                kinds = kind_of(nm, km) or set()
                if 'multidef' in kinds and 'global' not in kinds:
                    continue
                c = compiland_of(nm, fm)
                if c and len(c) == 1:
                    att[sorted(c)[0]] += 1
        if len(att) != 1:
            skipped += 1
            continue
        comp = att.most_common(1)[0][0]
        have = placed.get(comp, set())
        # t1306: fold_phantom is DELIBERATELY NOT APPLIED HERE. Wiring it was tried and REVERTED
        # in the same tick: it fires on a shared METHOD NAME plus any multiply-referenced address,
        # and both are near-universal (111 rows carry `InitialiseObject`; every virtual sits in at
        # least one vtable and base+derived gives two). It matched `cFoyerManager` for
        # cBonusAIObject and `cLegoUniqueBlocks` for cWorldSnowManager -- not even the body the
        # fold was actually proved on. It would have HIDDEN 7 genuinely-unplaced symbols, which is
        # the dangerous direction: a false phantom removes real work silently.
        # The sound test needs the symbol's OWN class vtable to contain the candidate address,
        # which is how t1305 proved the one real case by hand. Until that is available this stays
        # a documented, controlled predicate and the count stays honest.
        un = sorted(sym for (k, sym) in per.get(comp, set()) if k not in have)
        out.append((unplaced_verdict(len(slots), len(un)), comp, lo, hi, slots, un, att[comp]))
    return out, skipped, len(uncovered), phantoms


def main(argv):
    if '--control' in argv:
        ok, fail = _controls()
        for f in fail:
            print('FAIL ' + f)
        print('controls: %d/%d %s' % (ok, ok + len(fail), 'PASS' if not fail else 'FAIL'))
        return 0 if not fail else 1
    out, skipped, n_unc, phantoms = build()
    byv = collections.Counter(r[0] for r in out)
    print('uncovered 16-aligned targets below the CRT cut   : %d' % n_unc)
    print('marker walls holding at least one                : %d' % len(out))
    print('walls with no single attested compiland (skipped): %d' % skipped)
    print('verdicts: %s' % dict(byv))
    if phantoms:
        print('FOLD PHANTOMS excluded: %d' % len(phantoms))
    print()
    print('=== FORCED: one slot, one unplaced out-of-line symbol ===')
    for v, comp, lo, hi, slots, un, nrows in sorted(out):
        if v != 'FORCED':
            continue
        print('  %-32s wall 0x%x..%s  (%d rowed)' % (comp, lo, ('0x%x' % hi) if hi else '-', nrows))
        print('      slot   0x%08x' % slots[0])
        print('      symbol %s' % un[0])
    if '--near' in argv:
        print()
        print('=== NEAR MISSES: 2 slots / 2 unplaced (NOT forced -- either could be either) ===')
        for v, comp, lo, hi, slots, un, nrows in sorted(out):
            if v == 'MULTI' and len(slots) == 2 and len(un) == 2:
                print('  %-30s slots %s  symbols %s'
                      % (comp, ['0x%x' % s for s in slots], un))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
