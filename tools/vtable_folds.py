# -*- coding: utf-8 -*-
"""Find ICF FOLDS by vtable anchoring: one body serving two classes.

⛔⛔ t1308 CORRECTS THIS FILE'S ORIGINAL CLAIM OF "TWO COMPILANDS". The first three folds found
were each split across two `.cpp` files, and that coincidence got written up as the mechanism. It
is not: `0x004718c0` serves `cExplosionFireball::Shutdown` AND `cExplosionHotFragments::Shutdown`,
and BOTH are `(func,global) found in Explosion Effects.cpp` -- ONE compiland supplying both copies.
A FOLD NEEDS TWO SYMBOLS WITH IDENTICAL CODE, NOT TWO COMPILANDS. Nothing in the code ever
depended on the compiland count; only the prose did, which is exactly how such a claim survives.


WHY (t1305-t1307)
-----------------
Twice now a compiland's "one unplaced oracle symbol" turned out to be a FOLD PHANTOM: the body
exists, is already rowed under a SIBLING class's name, and sits in a different compiland's
marker wall.

    0x0046d6f0  cWorldRainManager::UpdateObject  == cWorldSnowManager::UpdateObject   (t1305)
    0x00455d60  cCarAIObject::InitialiseObject   == cBonusAIObject::InitialiseObject  (t1306)

Both were proved the same way, BY HAND: find the class's own vtable via two rowed+attested
anchors, read the slot, and check the body's `.rdata` reference count. t1306 tried to shortcut
that with "same method name + >1 data reference" and it fired on an arbitrary unrelated class
every time -- 111 rows carry `InitialiseObject`, and every virtual is in at least one vtable.

⛔⛔⛔ **THE FALSE-POSITIVE THIS TOOL MUST AVOID IS INHERITANCE, NOT COINCIDENCE.** If C derives
from D and does not override `meth`, C's vtable slot legitimately holds `D::meth` -- one body,
two vtables, and NOT a fold. The discriminator is the ORACLE:

    slot of C holds a body rowed as D::meth
        oracle lists meth for BOTH C and D  ->  FOLD      (each compiland emitted its own)
        oracle lists meth for D only        ->  INHERITED (C never had one)
        oracle lists neither / only C       ->  UNKNOWN   (decline)

That is exactly the shape of the two proven cases: Snow and Rain each list their own
`UpdateObject__17cWorld*ManagerFf`; BonusAI and CarAI each list their own `InitialiseObject`.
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
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
sys.path.insert(0, HERE)
import map_oracle as MO          # the ONE LR2.MAP parser: rules (a)-(d), no greedy class capture

LEDGERNAME = re.compile(r'^([A-Za-z_][A-Za-z0-9_]*)::([~A-Za-z_][A-Za-z0-9_]*)')
ORACLE = re.compile(r'^\s*\d+\]\s+(.+?)\s+\(([^()]*)\)\s+found in\s+(.+?)\s*$')
MANGLED = re.compile(r'^(__ct|__dt|__vt|[A-Za-z_][A-Za-z0-9_]*)__(\d+)([A-Za-z_][A-Za-z0-9_]*)')


def fold_slot_verdict(c_has_symbol, d_has_symbol):
    """'FOLD' | 'INHERITED' | 'UNKNOWN' for a vtable slot of C holding a body rowed as D::meth.

    ⛔ INHERITANCE IS THE FALSE POSITIVE TO BEAT. C not overriding `meth` puts D's body in C's
    slot legitimately; that is one body in two vtables and it is NOT a fold. Only when the
    oracle records the method for BOTH classes did each compiland emit its own copy, which is
    what the PC linker then merged.  Pure.
    """
    if c_has_symbol and d_has_symbol:
        return 'FOLD'
    if d_has_symbol and not c_has_symbol:
        return 'INHERITED'
    return 'UNKNOWN'


MAX_DELTA = 0x80


def same_slot_class_anchor(refs, class_at, want=None, max_delta=MAX_DELTA):
    """Name the TWO vtables referencing one body, by a NEIGHBOURING SLOT that differs between them.

    ⛔⛔⛔ t1307 REFUTED TWO EARLIER VERSIONS OF THIS, IN ONE TICK:

    1. "the .rdata cluster holding >=2 of the class's own rowed bodies" is NOT that class's vtable.
       A DERIVED table inherits most of the base's bodies, so the cluster lands on a SIBLING --
       `cMenuItem`'s came out as 0x530200..0x530264, i.e. cDial's + cSlider's + cYesNo's merged.
       18 of its 47 hits named a body with ONE .rdata reference, which a fold cannot have.
    2. "slot 0 is the class's own scalar-deleting dtor, so the dtor NAMES the table" -- FALSE HERE.
       On the t1305 PROVED fold, both Rain's and Snow's tables carry `cObject::__dt` at the same
       slot: the dtor is INHERITED, and neither manager has one of its own. The identity anchor was
       absent for the very case it had to explain, so the rule silently dropped a proven fold.

    ⭐⭐⭐ WHAT ACTUALLY DISCRIMINATES IS A SLOT WHOSE OCCUPANT DIFFERS BETWEEN THE TWO TABLES.
    On the Rain/Snow fold the anchor is delta -0x08: `cWorldRainManager::InitialiseObject` in one,
    `cWorldSnowManager::InitialiseObject` in the other. Two DIFFERENT classes' own bodies at a
    COMMON delta names both tables at once and proves the body sits at the SAME SLOT INDEX in each
    -- which is what one overridden virtual requires. An INHERITED slot holds the same address in
    both tables and so cannot anchor, which is exactly the behaviour wanted.

    `refs` are the .rdata addresses holding the body; `class_at(va)` gives the class of the body
    rowed at the word stored at `va`; `want`, if given, is the set of two classes the anchor must
    name (pass the oracle's two attesting classes so the geometry and the oracle must AGREE).
    Pure given the callback.
    """
    for i in range(len(refs)):
        for j in range(i + 1, len(refs)):
            for delta in range(-max_delta, max_delta + 1, 4):
                if delta == 0 or refs[i] + delta < 0 or refs[j] + delta < 0:
                    continue
                ca = class_at(refs[i] + delta)
                cb = class_at(refs[j] + delta)
                if not ca or not cb or ca == cb:
                    continue
                if want is not None and set([ca, cb]) != set(want):
                    continue
                return (ca, cb, delta)
    return None


def adjustor_adjustment(first16):
    """(adjustment, jmp_delta) if these bytes are an MI adjustor thunk, else None.

    ⭐⭐⭐ t1314: THE `@N@` IN A MANGLED ADJUSTOR NAME IS THE `this` ADJUSTMENT IN **DECIMAL**.
    `@88@__dt__6cWheelFv` is `sub ecx,0x58` (88); `@396@__dt__10cLegoWheelFv` is `sub ecx,0x18c`
    (396). Measured over every ledger row carrying an `@N@` marker: **44 of 44 decode as
    `sub ecx,imm ; jmp rel32`, and 44 of 44 have imm == N. Zero disagree.**

    That makes the oracle's thunk names self-checking against the bytes, and it is why a thunk can
    be told from the body it adjusts to WITHOUT trusting its name. Pure.
    """
    b = first16
    if len(b) < 8:
        return None
    if b[0] == 0x83 and b[1] == 0xe9:            # sub ecx, imm8
        imm, off = b[2], 3
    elif b[0] == 0x81 and b[1] == 0xe9:          # sub ecx, imm32
        imm, off = struct.unpack_from('<I', b, 2)[0], 6
    else:
        return None
    if len(b) < off + 5 or b[off] != 0xe9:
        return None
    return imm, struct.unpack_from('<i', b, off + 1)[0]


def table_run_bounds(va, rdw, is_text, lo_limit, hi_limit):
    """(start, end_exclusive) of the maximal contiguous run of .text pointers containing `va`.

    ⛔⛔⛔ t1323: A WINDOW IS NOT A TABLE. Three ticks of table-content tests used a fixed +/-
    window and counted the NEIGHBOURS as occupants -- t1322 concluded "GAME" from nine entries that
    all lay beyond the region's end. Clip to the run before tallying anything.

    ⚠ t1324: "the run is bounded by a non-pointer word" is TRUE BY CONSTRUCTION of a maximal run
    and carries NO information. The informative part is measured instead: over the 175 runs of >=4
    slots in this image, **97 (55.4%) are immediately FOLLOWED by the float PI (0x40490fdb)**
    against a background rate of 277 PI words in 14336 `.rdata` words = 1.9%. Only 15 (8.6%) are
    PRECEDED by it, and just 11 are bracketed by it on both sides.

    ⛔⛔ AND PI IS **NOT** THE `.text` COMPILAND MARKER. That marker is 2*PI (0x40c90fdb), which
    occurs **ZERO** times in `.rdata`. t1323 called them the same constant; they are not, and the
    end-of-run association belongs to PI alone. So PI CORROBORATES an end boundary and can never be
    required -- the run definition does the work. Pure given the two callbacks.

    ⛔⛔⛔ t1327 -- **A RUN IS NOT A TABLE EITHER. CLIPPING IS NECESSARY AND NOT SUFFICIENT.** Both
    `.rdata` slots of `0x0049a6b0` clip to the SAME run, 0x00534994..0x00534ac0 (76 slots), with the
    body at index 2 and index 40: cApplication's vtable and cLegoRacer2Application's sit BACK TO
    BACK with no separator. A class tally over that clipped run returns cApplication 18, cTexture
    18, cLegoRacer2Application 13 -- IDENTICAL whichever slot you start from, and naming either
    table from it is impossible.

    ⭐⭐⭐ SO CLIPPING ONLY STOPS A READ RUNNING PAST THE POINTER ARRAY; IT DOES NOT SEPARATE TABLES.
    Only the DIFFERING SLOTS do that -- and only when their occupants are bodies holding exactly one
    `.rdata` slot image-wide, which can belong to no other table.
    """
    s = va
    while s - 4 >= lo_limit and is_text(rdw(s - 4)):
        s -= 4
    e = va
    while e < hi_limit and is_text(rdw(e)):
        e += 4
    return s, e


def stack_adjustor(first16):
    """(adjustment, jmp_delta) for `sub dword ptr [esp+4], imm ; jmp rel32`, else None.

    ⭐⭐⭐ t1319: THERE ARE **TWO** ADJUSTOR-THUNK ENCODINGS IN THIS IMAGE, AND THE DIFFERENCE IS THE
    CALLING CONVENTION. `adjustor_adjustment()` above decodes `sub ecx,N` -- `this` in ecx, i.e.
    __thiscall, which is how the game's C++ is compiled. This one decodes `sub [esp+4],N` -- `this`
    passed ON THE STACK, i.e. __stdcall, which is how COM interface methods are declared.

    ⚠ t1314's "44 of 44" was CORRECTLY SCOPED, not wrong: all 44 ledger rows carrying an `@N@`
    marker use the ecx form and NONE uses this one. The stack form was simply invisible to that
    measurement because no such body was rowed.

    ⭐⭐ THE ENCODING IS THEREFORE A CHEAP POSITIVE MARKER FOR VENDORED COM CODE. Measured over all
    16-aligned positions in `.text`: **15 stack adjustors, and ALL 15 lie inside the documented
    DirectShow band 0x00499000..0x004a2000 -- as do all 15 of their jump targets. Zero outside.**
    The band's independent marker corroborates: it carries 38 E_POINTER, 4 E_NOINTERFACE and 6
    E_OUTOFMEMORY HRESULT constants (as 32-bit immediates -- the literal strings are not in the
    image at all). Pure.
    """
    b = first16
    if len(b) < 10:
        return None
    if b[0:4] == bytes([0x83, 0x6c, 0x24, 0x04]):          # sub dword ptr [esp+4], imm8
        imm, off = b[4], 5
    elif b[0:4] == bytes([0x81, 0x6c, 0x24, 0x04]):        # sub dword ptr [esp+4], imm32
        imm, off = struct.unpack_from('<I', b, 4)[0], 8
    else:
        return None
    if len(b) < off + 5 or b[off] != 0xe9:
        return None
    return imm, struct.unpack_from('<i', b, off + 1)[0]


def delta_multiplicity_rank(n_sharing):
    """How suspicious is a fold whose two slots are `n_sharing` bodies' worth of one table pair?

    ⛔⛔⛔ t1310: `len(refs) == 2` IS SATISFIED WHOLESALE BY ORDINARY INHERITANCE. A derived class's
    vtable repeats the base's slots verbatim, so every non-overridden base method sits in exactly
    two tables. Measured over the 127 two-slot bodies: **39 share slot-delta 0xb8 and 27 share
    0x6b4** -- two base/derived table pairs alone account for 66 of them. (Checked directly: the
    0x6b4 pair agrees slot-for-slot up to the divergence point, after which one side is float
    data.) The reference COUNT was never the discriminator; the ANCHOR is, because an inherited
    slot holds the SAME address in both tables and therefore cannot name two different classes.

    ⚠ THIS RANKS, IT DOES NOT DECIDE, and the tool does not filter on it. The populations OVERLAP:
    confirmed folds sit at multiplicities 1,2,2,2,2,2,2,2,3 while inheritance pairs run 3,3,3,4,4,
    6,27,39. A multiplicity of 3 is in both, so no threshold separates them and none is applied --
    it is reported so a reader knows which hits stand on thinner ground.
    """
    if n_sharing >= 6:
        return 'CROWDED'          # a table pair this busy is an inheritance relationship
    if n_sharing >= 3:
        return 'AMBIGUOUS'        # genuinely overlapping: confirmed folds live here too
    return 'IDIOSYNCRATIC'


def anchor_deltas(refs, class_at, want, max_delta=MAX_DELTA):
    """Every DISTINCT slot delta at which the two tables are named as exactly the pair `want`.

    ⭐ The standing vtable rule is ASSERT TWO ANCHOR SLOTS: one slot whose occupants differ can be
    coincidence, two independent ones cannot. Pure given `class_at`.
    """
    out = set()
    for i in range(len(refs)):
        for j in range(i + 1, len(refs)):
            for d in range(-max_delta, max_delta + 1, 4):
                if d == 0 or refs[i] + d < 0 or refs[j] + d < 0:
                    continue
                ca, cb = class_at(refs[i] + d), class_at(refs[j] + d)
                if ca and cb and ca != cb and set([ca, cb]) == set(want):
                    out.add(d)
    return out


def sections(pe):
    lf = struct.unpack_from('<I', pe, 0x3c)[0]
    ns = struct.unpack_from('<H', pe, lf + 6)[0]
    osz = struct.unpack_from('<H', pe, lf + 20)[0]
    base = struct.unpack_from('<I', pe, lf + 24 + 28)[0]
    out = {}
    for i in range(ns):
        o = lf + 24 + osz + i * 40
        nm = pe[o:o + 8].split(bytes([0]))[0].decode()
        vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
        out[nm] = (base + va, vsz, ro, rsz)
    return out


def oracle_methods():
    """{class: set(method)} for every oracle FUNCTION symbol, plus {(cls,meth): compiland}.

    ⛔⛔⛔ t1312 CORRECTS THIS: it used to drop `(func,multidef)` entirely. That filter was
    borrowed from the PLACEMENT question -- a COMDAT may sit in ANY `.obj`, so its "found in X" is
    not an attribution -- and applied to an ATTESTATION question, where it does not belong.

    ⭐⭐⭐ A MULTIDEF SYMBOL STILL PROVES THE CLASS HAS THAT METHOD. `GetObjectSize__14cLegoBergRacerFv`
    being a COMDAT says the linker may see several copies of it; it does not stop the symbol from
    naming cLegoBergRacer's own GetObjectSize, which is ALL `fold_slot_verdict` needs. And COMDAT
    dedup merges IDENTICAL SYMBOL NAMES -- `...BergRacerFv` and `...MechRacerFv` are different
    names, so one address serving both is still ICF, not COMDAT folding.

    Measured cost of the old filter: ALL 22 of the `body_class_unattested` rows were multidef, and
    admitting them adds 12 folds (10 -> 22), e.g. 0x00445f30 `mov eax,0x228; ret` serving
    cLegoMechRacer AND cLegoBergRacer in the two tables t1311 proved the identity of.

    ⚠ The compiland is still returned WITH ITS KIND so no caller can mistake a multidef "found in"
    for a placement.
    """
    raw = open(MAP, 'rb').read().decode('latin-1')
    per = collections.defaultdict(set)
    comp = {}
    for line in raw.splitlines():
        m = ORACLE.match(line)
        if not m:
            continue
        sym, kind, c = m.group(1), m.group(2), m.group(3).strip()
        if not kind.startswith('func'):
            continue
        if 'multidef' in kind:
            c = c + ' [COMDAT: attests, does NOT place]'
        k = MO.sym_key(sym)      # SN length-prefix decode, shared with every other MAP tool
        if not k:
            continue
        per[k[0]].add(k[1])
        comp[k] = c
    return per, comp


def build():
    pe = open(PE, 'rb').read()
    sec = sections(pe)
    RVA, RVSZ, RRAW, RRSZ = sec['.rdata']
    TVA, TVSZ, TRAW, TRSZ = sec['.text']
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    # address -> (class, method) for every rowed body we have a demangled name for
    owner = {}
    by_class = collections.defaultdict(list)
    for k, v in st.items():
        if not k.startswith('0x'):
            continue
        a = int(k.split('#')[0], 16)
        m = LEDGERNAME.match(str(v.get('ps2_name') or '').strip())
        if not m:
            continue
        cls, meth = m.group(1), m.group(2)
        if meth.startswith('~'):
            meth = '__dt'
        elif meth == cls:
            meth = '__ct'
        owner[a] = (cls, meth)
        by_class[cls].append(a)

    def refs(addr):
        """The 4-ALIGNED .rdata words holding `addr`.

        ⛔⛔ t1309: this used a raw byte scan at EVERY offset, so an unaligned coincidence counted
        as a vtable slot. Measured over all 3523 rowed bodies: **33 unaligned hits on 5 bodies**,
        and **one that changes a verdict** -- `0x00437a00 cTextBox::__dt` scans as 2 references but
        has only 1 real slot, which is exactly the `len(refs) == 2` discriminator this tool turns
        on. No current fold was affected (all 9 are 4-aligned, and none was lost), but a defect
        sitting ON the discriminator is not made safe by the sample that happened to miss it.
        """
        nd = struct.pack('<I', addr)
        out, i = [], pe.find(nd, RRAW, RRAW + RRSZ)
        while i != -1:
            if (i - RRAW) % 4 == 0:            # a vtable slot is word-aligned; bytes may coincide
                out.append(RVA + (i - RRAW))
            i = pe.find(nd, i + 1, RRAW + RRSZ)
        return out

    def rdw(va):
        return struct.unpack_from('<I', pe, RRAW + (va - RVA))[0]

    per, comp = oracle_methods()

    def class_at(va):
        """The class of the body rowed at the word stored in .rdata at `va`, else None."""
        if not (RVA <= va < RVA + RRSZ - 4):
            return None
        cd = owner.get(rdw(va))
        return cd[0] if cd else None

    # which classes the oracle attests each method for -- the ORACLE PROPOSES, geometry disposes
    by_meth = collections.defaultdict(set)
    for cls, ms in per.items():
        for m in ms:
            by_meth[m].add(cls)

    # how many DISTINCT .text bodies share each slot-pair delta -- see delta_multiplicity_rank
    wordcnt = collections.Counter()
    for off in range(RRAW, RRAW + RRSZ - 4, 4):
        w = struct.unpack_from('<I', pe, off)[0]
        if TVA <= w < TVA + TVSZ:
            wordcnt[w] += 1
    deltapop = collections.Counter()
    for w, n in wordcnt.items():
        if n == 2:
            s = refs(w)
            if len(s) == 2:
                deltapop[s[1] - s[0]] += 1

    out = []
    stats = collections.Counter()
    for a, (d_cls, d_meth) in sorted(owner.items()):
        rr = refs(a)
        if len(rr) < 2:
            stats['under2refs'] += 1              # cannot sit in two vtables at all
            continue
        # ⛔⛔⛔ t1307: A BODY IN MANY VTABLES IS A BASE-CLASS BODY, NOT A FOLD, and with many
        # references the anchor search finds SOME pair naming any two classes -- `cObject::Render`
        # has 92 references and 184 anchors, `cObject::StoreSubFrameState` 141 and 117. That is
        # combinatorial abundance wearing evidence's clothes, the same defect t1306 was refuted for.
        # A fold of exactly two classes' own overrides sits in EXACTLY TWO tables -- which is what
        # BOTH hand-proved folds do. Above two, inheritance is in play and this tool DECLINES.
        if len(rr) > 2:
            stats['over2refs_declined'] += 1
            continue
        if d_meth not in per.get(d_cls, ()):
            stats['body_class_unattested'] += 1   # decline: the oracle does not place this body
            continue
        cands = by_meth.get(d_meth, set()) - set([d_cls])
        if not cands:
            stats['no_second_attestation'] += 1   # INHERITED/UNKNOWN by fold_slot_verdict
            continue
        hit = None
        for cls in sorted(cands):
            # ⭐ TWO ANCHOR SLOTS, the standing vtable rule -- one shared slot can be coincidence.
            deltas = anchor_deltas(rr, class_at, (cls, d_cls))
            if len(deltas) >= 2:
                hit = (cls, sorted(deltas)[0], len(deltas))
                break
        if not hit:
            stats['under2anchors'] += 1           # oracle allows it; the tables do not show it
            continue
        cls, delta, nanch = hit
        v = fold_slot_verdict(d_meth in per.get(cls, ()), d_meth in per.get(d_cls, ()))
        stats[v] += 1
        if v == 'FOLD':
            sd = rr[1] - rr[0]
            out.append((cls, d_cls, d_meth, a, delta, nanch,
                        comp.get((cls, d_meth)), comp.get((d_cls, d_meth)),
                        deltapop[sd], delta_multiplicity_rank(deltapop[sd])))
    return out, stats


def _controls():
    ok, fail = 0, []

    def eq(tag, got, want):
        if got == want:
            return 1
        fail.append('%s: got %r want %r' % (tag, got, want))
        return 0

    # c1: the two proven cases -- both classes carry the symbol
    ok += eq('c1 both classes have it -> FOLD', fold_slot_verdict(True, True), 'FOLD')
    # c2: ⛔ THE FALSE POSITIVE TO BEAT. C does not override; D's body is in C's slot legitimately.
    ok += eq('c2 only the OTHER class has it -> INHERITED', fold_slot_verdict(False, True),
             'INHERITED')
    # c3: declining rather than guessing when the oracle is silent on the body's own class
    ok += eq('c3 neither -> UNKNOWN', fold_slot_verdict(False, False), 'UNKNOWN')
    ok += eq('c3b only ours -> UNKNOWN', fold_slot_verdict(True, False), 'UNKNOWN')
    # c4: the oracle parse -- a length-prefixed class name, and a bad length rejected
    per, comp = oracle_methods()
    ok += eq('c4 Snow manager has UpdateObject', 'UpdateObject' in per.get('cWorldSnowManager', ()),
             True)
    ok += eq('c4b Rain manager has it too', 'UpdateObject' in per.get('cWorldRainManager', ()), True)
    ok += eq('c4c BonusAI has InitialiseObject',
             'InitialiseObject' in per.get('cBonusAIObject', ()), True)
    ok += eq('c4d CarAI has it too', 'InitialiseObject' in per.get('cCarAIObject', ()), True)
    # c5: cObject::ShutDownObject is inherited by many classes that have NO symbol of their own --
    # the live inheritance case this tool must not call a fold.
    ok += eq('c5 cObject owns ShutDownObject', 'ShutDownObject' in per.get('cObject', ()), True)

    # ---- same_slot_class_anchor. Injected class map, so these are pure.
    # The t1305 PROVED fold's real geometry: delta -0x08 holds each manager's OWN InitialiseObject.
    RS = {0x532a7c: 'cWorldRainManager', 0x532b04: 'cWorldSnowManager'}
    ok += eq('c6 a slot differing between the two tables names both',
             same_slot_class_anchor([0x532a84, 0x532b0c], lambda va: RS.get(va)),
             ('cWorldRainManager', 'cWorldSnowManager', -8))
    # c7: ⛔ ONE reference can never be a fold -- the 18/47 the cluster version wrongly emitted.
    ok += eq('c7 a single reference yields nothing',
             same_slot_class_anchor([0x532a84], lambda va: RS.get(va)), None)
    # c8: ⛔ DIFFERENT SLOT INDEX is not one overridden virtual: shift one ref and the common delta
    # that names both classes is gone.
    ok += eq('c8 different slot index -> declines',
             same_slot_class_anchor([0x532a84, 0x532b10], lambda va: RS.get(va)), None)
    # c9: ⛔⛔ AN INHERITED SLOT HOLDS THE SAME BODY IN BOTH TABLES, so it names ONE class and
    # cannot anchor. This is the inheritance false-positive, in the geometry rather than the oracle.
    ok += eq('c9 same class at both anchors -> declines',
             same_slot_class_anchor([0x532a84, 0x532b0c],
                                    lambda va: 'cObject' if va in RS else None), None)
    # c10: ⛔⛔⛔ PINS THE REFUTED DTOR RULE. Both Rain's and Snow's tables carry `cObject::__dt`;
    # neither manager has a dtor of its own. A rule anchored on "slot 0 is the class's own dtor"
    # therefore DROPS a fold that was PROVED BY HAND -- assert the shape so nobody restores it.
    ok += eq('c10 an inherited cObject dtor cannot name either table',
             same_slot_class_anchor([0x532a84, 0x532b0c],
                                    lambda va: 'cObject' if va in (0x532a6c, 0x532af4) else None),
             None)
    # c11: `want` makes the oracle and the geometry agree on the SAME two classes, not just any two.
    ok += eq('c11 want= rejects an anchor naming other classes',
             same_slot_class_anchor([0x532a84, 0x532b0c], lambda va: RS.get(va),
                                    want=('cWorldRainManager', 'cFoyerManager')), None)
    ok += eq('c11b want= accepts the right pair in either order',
             same_slot_class_anchor([0x532a84, 0x532b0c], lambda va: RS.get(va),
                                    want=('cWorldSnowManager', 'cWorldRainManager'))[2], -8)
    # c13: ⛔⛔ t1308 -- A FOLD DOES NOT REQUIRE TWO COMPILANDS. Both Explosion Effects.cpp symbols
    # are (func,global) in ONE file. Asserted against the live oracle so the corrected mechanism
    # cannot quietly revert to the "two compilands" wording the first three samples suggested.
    ok += eq('c13 both Explosion Shutdown symbols attested, same compiland',
             (comp.get(('cExplosionFireball', 'Shutdown')),
              comp.get(('cExplosionHotFragments', 'Shutdown'))),
             ('Explosion Effects.cpp', 'Explosion Effects.cpp'))
    # c14: ⛔⛔ t1309 -- A VTABLE SLOT IS 4-ALIGNED; A BYTE SEQUENCE NEED NOT BE. Asserted against
    # the live image: 0x00437a00 (cTextBox scalar dtor) byte-scans as TWO .rdata hits but has ONE
    # slot -- 0x0053474c holds the float 250.0 (0x437a0000), which read one byte late spells the
    # address. Since the fold rule turns on len(refs)==2, this pins the alignment filter in place.
    pe_ = open(PE, 'rb').read()
    sec_ = sections(pe_)
    rva_, _vsz, rraw_, rrsz_ = sec_['.rdata']
    nd_ = struct.pack('<I', 0x00437a00)
    hits_, i_ = [], pe_.find(nd_, rraw_, rraw_ + rrsz_)
    while i_ != -1:
        hits_.append(rva_ + (i_ - rraw_))
        i_ = pe_.find(nd_, i_ + 1, rraw_ + rrsz_)
    ok += eq('c14 byte scan finds 2 hits for cTextBox dtor', hits_, [0x530a10, 0x53474d])
    ok += eq('c14b only one is 4-aligned', [h for h in hits_ if h % 4 == 0], [0x530a10])
    ok += eq('c14c the unaligned hit is the float 250.0 read one byte late',
             struct.unpack_from('<I', pe_, rraw_ + (0x53474c - rva_))[0], 0x437a0000)
    # c15: ⚠ t1310 -- the multiplicity RANKS and must NOT be treated as a verdict. Pin the OVERLAP:
    # 3 is a value both confirmed folds and inheritance pairs take, so AMBIGUOUS must not read as
    # a rejection, and nothing in build() may filter on it.
    ok += eq('c15 a crowded table pair', delta_multiplicity_rank(39), 'CROWDED')
    ok += eq('c15b the overlap value is AMBIGUOUS, not a rejection',
             delta_multiplicity_rank(3), 'AMBIGUOUS')
    ok += eq('c15c a lone pair', delta_multiplicity_rank(1), 'IDIOSYNCRATIC')
    ok += eq('c15d two bodies -- where most confirmed folds sit',
             delta_multiplicity_rank(2), 'IDIOSYNCRATIC')
    # c16: ⛔⛔⛔ t1312 -- MULTIDEF ATTESTS EVEN THOUGH IT DOES NOT PLACE. Pin both halves: the
    # symbol IS admitted, and its compiland string carries the COMDAT warning so no caller can
    # read it as an attribution. Dropping these cost 12 folds and all 22 unattested rows.
    ok += eq('c16 a multidef method IS attested to its class',
             'GetObjectSize' in per.get('cLegoBergRacer', ()), True)
    ok += eq('c16b and so is the sibling', 'GetObjectSize' in per.get('cLegoMechRacer', ()), True)
    ok += eq('c16c its compiland is marked NON-PLACING',
             '[COMDAT: attests, does NOT place]' in str(comp.get(('cLegoBergRacer',
                                                                  'GetObjectSize'))), True)
    ok += eq('c16d a (func,global) compiland carries NO such marker',
             '[COMDAT' in str(comp.get(('cLegoBergRacer', 'SetOrientation'))), False)
    # c17: ⭐⭐⭐ t1314 -- @N@ IS THE DECIMAL this-ADJUSTMENT. Asserted against the LIVE ledger over
    # every row carrying an @N@ marker, so a regression in either the decoder or the naming shows up.
    import re as _re
    _st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    _pe = open(PE, 'rb').read()
    _s = sections(_pe)
    _tva, _tvsz, _traw, _trsz = _s['.text']
    _pat = _re.compile(r'@(\d+)@')
    _tot = _ok = 0
    for _k, _v in _st.items():
        if not _k.startswith('0x'):
            continue
        _m = _pat.search(str(_v.get('ps2_name') or ''))
        if not _m:
            continue
        _a = int(_k.split('#')[0], 16)
        if not (_tva <= _a < _tva + _tvsz):
            continue
        _tot += 1
        _r = adjustor_adjustment(_pe[_traw + (_a - _tva):_traw + (_a - _tva) + 16])
        if _r and _r[0] == int(_m.group(1)):
            _ok += 1
    ok += eq('c17 every @N@ row is a sub ecx,N thunk with N in DECIMAL', (_ok, _tot), (44, 44))
    # c17b: the two shapes, decoded by hand
    ok += eq('c17b imm8 form', adjustor_adjustment(bytes([0x83, 0xe9, 0x58, 0xe9,
                                                          0x28, 0xe9, 0xff, 0xff]))[0], 0x58)
    ok += eq('c17c imm32 form', adjustor_adjustment(bytes([0x81, 0xe9, 0x8c, 0x01, 0x00, 0x00,
                                                           0xe9, 0x15, 0xe9, 0xff, 0xff]))[0],
             0x18c)
    ok += eq('c17d a non-thunk body is rejected',
             adjustor_adjustment(bytes([0x56, 0x8b, 0xf1, 0x85, 0xf6, 0x74, 0x08, 0x8d])), None)
    # c18: ⭐⭐⭐ t1319 -- the SECOND adjustor encoding, and its confinement to the COM band.
    # Asserted against the live image so the __thiscall/__stdcall marker cannot silently rot.
    _s = sections(_pe_ := open(PE, 'rb').read())
    _tva, _tvsz, _traw, _trsz = _s['.text']
    _LO, _HI = 0x00499000, 0x004a2000
    _hits, _k = [], 0
    while _k < _tvsz - 16:
        _b = _pe_[_traw + _k: _traw + _k + 16]
        _r = stack_adjustor(_b)
        if _r:
            _off = 5 if _b[0] == 0x83 else 8
            _hits.append((_tva + _k, _tva + _k + _off + 5 + _r[1]))
        _k += 16
    ok += eq('c18 stack adjustors image-wide', len(_hits), 15)
    ok += eq('c18b every one is inside the DirectShow band',
             sum(1 for a, _t in _hits if _LO <= a < _HI), 15)
    ok += eq('c18c and so is every jump target',
             sum(1 for _a, t in _hits if _LO <= t < _HI), 15)
    ok += eq('c18d the two encodings are disjoint -- no body decodes as both',
             sum(1 for a, _t in _hits
                 if adjustor_adjustment(_pe_[_traw + (a - _tva):_traw + (a - _tva) + 16])), 0)
    ok += eq('c18e imm8 form', stack_adjustor(bytes([0x83, 0x6c, 0x24, 0x04, 0x04,
                                                     0xe9, 0, 0, 0, 0]))[0], 4)
    ok += eq('c18f imm32 form', stack_adjustor(bytes([0x81, 0x6c, 0x24, 0x04, 0xbc, 0, 0, 0,
                                                      0xe9, 0, 0, 0, 0]))[0], 0xbc)
    ok += eq('c18g a sub ecx thunk is NOT a stack adjustor',
             stack_adjustor(bytes([0x83, 0xe9, 0x58, 0xe9, 0x28, 0xe9, 0xff, 0xff, 0, 0])), None)
    # c19: ⛔⛔⛔ t1323/t1324 -- clip to the RUN, and pin what PI does and does not mean.
    _pe2 = open(PE, 'rb').read()
    _s2 = sections(_pe2)
    _rva, _rvsz, _rraw, _rrsz = _s2['.rdata']
    _tva, _tvsz, _traw, _trsz = _s2['.text']

    def _rdw(va):
        return struct.unpack_from('<I', _pe2, _rraw + (va - _rva))[0]

    def _istext(x):
        return _tva <= x < _tva + _tvsz

    _PI, _TWOPI = 0x40490fdb, 0x40c90fdb
    ok += eq('c19 the t1323 region clips to its real run',
             table_run_bounds(0x534814, _rdw, _istext, _rva, _rva + _rrsz - 4),
             (0x534814, 0x534960))
    ok += eq('c19b and PI sits on BOTH sides of that one',
             (_rdw(0x534810), _rdw(0x534960)), (_PI, _PI))
    # ⛔ the .text compiland marker is 2*PI and it is ABSENT from .rdata -- they are NOT the same
    # constant, which is exactly what t1323 got wrong.
    ok += eq('c19c 2*PI never appears in .rdata at all',
             _pe2.count(struct.pack('<I', _TWOPI), _rraw, _rraw + _rrsz), 0)
    ok += eq('c19d PI does, many times',
             _pe2.count(struct.pack('<I', _PI), _rraw, _rraw + _rrsz), 277)
    # c20: ⛔⛔⛔ t1327 -- A RUN MAY HOLD SEVERAL TABLES. Pin the case that proves clipping is not
    # sufficient, so nobody re-reads table_run_bounds() as "this returns one vtable".
    ok += eq('c20 both slots of 0x0049a6b0 clip to the SAME run',
             table_run_bounds(0x53499c, _rdw, _istext, _rva, _rva + _rrsz - 4),
             table_run_bounds(0x534a34, _rdw, _istext, _rva, _rva + _rrsz - 4))
    ok += eq('c20b and that run holds 76 slots, i.e. two vtables back to back',
             (lambda r: (r[1] - r[0]) // 4)(
                 table_run_bounds(0x53499c, _rdw, _istext, _rva, _rva + _rrsz - 4)), 76)
    # c12: delta 0 is the body itself and can never be its own anchor.
    ok += eq('c12 delta 0 is excluded',
             same_slot_class_anchor([0x100, 0x200],
                                    lambda va: {0x100: 'cA', 0x200: 'cB'}.get(va)), None)
    return ok, fail


def main(argv):
    if '--control' in argv:
        ok, fail = _controls()
        for f in fail:
            print('FAIL ' + f)
        print('controls: %d/%d %s' % (ok, ok + len(fail), 'PASS' if not fail else 'FAIL'))
        return 0 if not fail else 1
    folds, stats = build()
    print('screened rows: %s' % dict(stats))
    print('FOLD bodies found: %d' % len(folds))
    print()
    for cls, d_cls, meth, a, delta, nanch, c_comp, d_comp, npop, rank in sorted(folds):
        print('  0x%08x  %s::%s' % (a, d_cls, meth))
        print('      ALSO serves %s::%s   (exactly 2 .rdata refs, %d anchor slots)'
              % (cls, meth, nanch))
        print('      compilands: %s  |  %s' % (c_comp, d_comp))
        print('      slot-pair shared by %d bodies -> %s%s'
              % (npop, rank, '   <- stands on thinner ground' if rank != 'IDIOSYNCRATIC' else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
