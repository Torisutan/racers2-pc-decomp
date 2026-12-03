#!/usr/bin/env python
"""Every direct `call` target is a FUNCTION ENTRY. Which ones does the ledger not cover?

WHY (t1047). Three ticks - t1026, t1027, t1044 - concluded that
cControlInterface::SetPaused(int) was unreachable, and the last of them rested on a claim recorded
at t1027: "Ghidra defines NO function ENTRY between 0x004b86f0 and 0x004b9030". That claim was
generalised from TWO probes. SetPaused sits at 0x004b8f40, INSIDE that range, 0x30 bytes past the
address that was probed - and it is the target of four direct calls, two of them from byte-DONE
bodies.

⛔ A NEGATIVE CLAIM ABOUT A REGION NEEDS A SWEEP, NOT SAMPLES. This is that sweep, and it needs no
Ghidra call at all: an `e8 rel32` whose target lands in .text IS an entry, by construction. That is
stronger evidence than "Ghidra defined a function here", because it comes from the instruction
stream rather than from an analysis pass that can simply not have run.

TWO POPULATIONS, and the second is the interesting one:
  * UNCOVERED  - a call target with no row at that address and not inside any rowed extent. A real
                 function the ledger does not know about.
  * INTERIOR   - a call target that falls INSIDE a rowed extent but not at its start. That is an
                 anomaly worth reading: either a wrong pc_size, or a second entry point sharing a
                 body (ICF/tail-merge), or a bad decode.

⭐⭐ t1192 -- HOW MUCH OF `UNCOVERED` IS ACTUALLY WORK? MEASURED, BECAUSE t1190 NAMED THIS VEIN AS
WHERE THE REMAINING WORK LIVES ONCE `pick_residue.py` HIT ZERO. Split the uncovered set by the
function census's game-code boundary (0x005077c0):

    UNCOVERED (below the 0x00510000 CRT cut)   557
      inside the game-code region              508
      in the grey band 0x5077c0..0x510000       ~50

⛔ **BUT 81 OF THOSE 508 - ABOUT 16% - ARE VENDORED COM CODE, NOT GAME SOURCE.** The band
0x00499000..0x004a2000 holds 81 uncovered bodies carrying 161 direct call sites between them, and
contains 38 occurrences of E_POINTER, 4 of E_NOINTERFACE and 6 of E_OUTOFMEMORY. Three were read:
0x004a0530 (18 callers) is the DirectShow `GetInterface` helper verbatim - null-check the
out-pointer, publish `this`, AddRef through vtable slot 1, return S_OK - and 0x004a1120 / 0x004a10b0
(14 and 11 callers) are structural twins differing ONLY in a GUID pointer. The project already
marked four neighbouring ROWED bodies `[DirectShow baseclasses -- NOT game source]`.

⚠⚠ t1329 -- **THAT 16% IS A COUNT BY ADDRESS RANGE, AND A CONTENT TEST CAN NEITHER CONFIRM NOR
REFUTE IT.** Measured over the current 549 uncovered bodies: **80 (14.6%) lie inside the band**, but
only **32 (5.8%) contain an HRESULT error constant as an immediate**, and the two sets overlap in
only **29** -- so 51 band bodies carry no HRESULT at all and **3 HRESULT-carrying bodies lie OUTSIDE
the band** (0x004ef630, 0x004f3100, 0x00503180; all three genuinely `cmp eax,0x80004003` /
`mov eax,E_FAIL`, not coincidences).

⛔⛔⛔ THE CONTENT TEST UNDER-DETECTS **BY CONSTRUCTION**: `S_OK` is `0x00000000`, indistinguishable
from any other zero immediate, so an HRESULT scan can only ever see ERROR paths and never a success
return. 32 is therefore a LOWER BOUND, not a rival estimate.

⛔⛔ AND HRESULT PRESENCE PROVES COM *USAGE*, NOT VENDORED *PROVENANCE*. Game code that calls a COM
or DirectX API and checks the result looks identical to vendored code that implements one. Neither
signal settles provenance on its own; only reading the body does.

⭐ **SO THIS COUNT IS "BODIES THE LEDGER LACKS", NOT "WORK REMAINING", AND THE TWO ARE NOT THE SAME
NUMBER.** Before mining the top of the list, check which cluster an address belongs to. Also note
the top two uncovered bodies image-wide (0x0050dc20 with 91 callers, 0x0050da30 with 46) are a
PC-ONLY BITSTREAM READER and its sibling - `ReadBits`-shaped, masking through a table at
0x0054c120 - with NO name anywhere in LR2.MAP, in the grey band, and with zero rowed callers.

✅ t1334 -- THAT PROSE OBSERVATION IS NOW AN IDENTIFICATION AND A ROW. 0x0050dc20 is libogg's
`oggpack_read(oggpack_buffer *b, int bits)` and 0x0050da30 is `oggpack_write`. The table at
0x0054c120 is libogg's `mask[]`: exactly 33 dwords, (1<<n)-1 for n=0..32, and EXACTLY THREE .text
sites reference it (0x0050da7a, 0x0050db47, 0x0050dc35) - libogg has exactly three mask[] users
(write, look, read). The struct offsets fall out unchanged (+0 endbyte, +4 endbit, +8 buffer,
+0xc ptr, +0x10 storage) and the fifth-byte load carries the `bits>32 && b->endbit` CONJUNCTION
that no other reader has. ⭐⭐⭐ **THE ORACLE BEING SILENT WAS THE EXPECTED RESULT, NOT A DEAD END:**
LR2.MAP has 0 hits for oggpack/vorbis/ogg_/bitwise/floor0/floor1 because the PS2 build uses SPU
audio and links no such library. A PC-ONLY VENDORED LIBRARY IS ORACLE-INVISIBLE BY CONSTRUCTION,
so its absence from LR2.MAP is evidence FOR that reading, not against it.

🏁 t1335 -- libogg `bitwise.c` IS CLOSED: 0x0050da30..0x0050dcf4, four ret-bounded 16-aligned
nop-padded bodies with no gaps - `oggpack_write` (0xf4), `oggpack_look` (0xb9), `oggpack_adv`
(0x2d), `oggpack_read` (0xd5). ⭐⭐⭐ **THE THREE COMPARISON OPERATORS DISAGREE EXACTLY AS THE
LIBRARY SOURCE DOES**: the writer uses `jl` at all four guards (`bits>=8/16/24/32`) because it must
emit a byte the moment the count reaches a boundary; `look` and `read` use `jle` (`bits>8/...`)
because they need another byte only once it exceeds one. And only the writer carries the IF/ELSE
`else b->ptr[4]=0`. ⭐⭐ **A CONDITION CODE IS A DISCRIMINATOR** - two near-identical bodies that
differ by one operator at four places are not a coincidence.

⭐⭐⭐ t1335 -- AND THIS IS WHY "NEVER RANK BY CALL COUNT" IS A RULE. `oggpack_look` and
`oggpack_adv` have **ONE call site each**, against read's 91 and write's 46. They sit in the same
compiland, between two of the most-called bodies in the image, and **call-count ranking would never
have surfaced them**. They were found by BOUNDING THE NEIGHBOUR: reading write's extent forward to
read's known start left exactly 496 bytes, and the nop runs inside it partitioned them into three
bodies with no remainder. ⭐⭐ **WHEN TWO ROWED BODIES ARE CLOSE, READ THE GAP BETWEEN THEM - the
padding does the segmentation for you and the arithmetic has to close exactly.**

⛔⛔⛔ t1334 -- AND THAT BREAKS THE `CRT` CUT BELOW. The strings referenced from this band are
"noise", "codedflr", "final", "barkfloor", "barkcurve", "barklsp" - libvorbis floor0/floor1
identifiers - and they sit at 0x00510fe0..0x0051761a, i.e. ABOVE the 0x00510000 "CRT" line. 57 of
oggpack_read's 91 call sites are above that line too (0x005119b1..0x00516975). **THE CRT DOES NOT
CALL A BITSTREAM READER**, so 0x00510000 is not where the CRT starts - it is where I stopped
looking. 44 targets are excluded by construction under a label now proved wrong for them; see
VORBIS_HI.

⚠ WHAT THIS IS NOT. An uncovered entry is not automatically work: it may be CRT, compiler-emitted
(the vector constructor iterator at 0x00401020 has 81 callers), a shared fold hub, or a body the
residue screen has already accounted for as INLINED elsewhere. The verdict is a LIST TO READ, and
the excluded-by-construction cases are filtered explicitly rather than silently.

VERDICT AS MEASURED AT t1048 (re-run rather than trusting these once rows change):
    direct call targets in .text 3625 | at a rowed START 2539 | CRT 425
    UNCOVERED 586  -> 568 are 16-ALIGNED (456 of those below 0x00500000, i.e. game code)
    INTERIOR   75  ->   7 are 16-ALIGNED

⭐⭐ FILTER ON 16-ALIGNMENT, THEN CHECK THE NOISE FLOOR. MSVC entries are 16-aligned, so an unaligned
target is a false decode -- this scan is a linear 0xE8 walk, NOT a disassembler (the t1034 rule: an
opcode-frequency count is not a decode). But alignment alone is not enough: a false decode's target
is essentially RANDOM, so ~1/16 of them land aligned. Use the UNALIGNED count as the noise floor:
    expected aligned false decodes ~= unaligned / 15
    UNCOVERED: 18 unaligned -> ~1 expected, 568 observed  => essentially ALL are REAL.
    INTERIOR : 68 unaligned -> ~4.5 expected, 7 observed  => consistent with PURE NOISE.
So this sweep found **NO confirmed extent anomaly**; the ledger's extents are not contradicted. The
one spot-checked, cWeaponThunderBall::InitialiseObject 0x0048e570, matches Ghidra EXACTLY at 0x9e2.

⛔⛔ THAT LAST SENTENCE WAS REFUTED AT t1165, AND THE WAY IT WAS WRONG IS THE POINT. The noise-floor
comparison is a statement about a POPULATION; it can never license a verdict about an INDIVIDUAL
hit. "7 observed vs ~4.5 expected" is equally consistent with 7 noise and with 4 noise + 3 real,
and the text above resolved that by reading exactly ONE of the seven. t1165 read ALL FOUR that the
current ledger shows, and they split 3 / 1:

    0x00436650  FALSE  the e8 is the 2nd byte of `8b e8` = mov ebp,eax
    0x0043bb30  FALSE  the e8 is a ModRM displacement inside `c7 45 e8 00 00 00 00`
    0x00446eb0  FALSE  the e8 is inside the absolute address of `c7 05 d0 e8 56 00`
    0x0044ec20  REAL   16-aligned, preceded by `c3`, 0x2a bytes ending `ret 4`

The real one was cLegoSkeleton::cLegoSkeleton(sInitSkeleton&), swallowed by MyRamaSkel's extent
(0x0044ea40, pc_size 0x20a where the truth is 0x1e0 -- the bad extent ended at 0x0044ec4a, which is
this body's END). Rowing it also corrected a MISNAMED row: 0x00445ec0 had carried that name for
over a year and is cMechSkeleton's constructor.

⭐⭐ THE DISCRIMINATOR IS ON THE CANDIDATE SIDE, NOT THE CALLER SIDE, AND IT IS CHEAP: an MSVC entry
is 16-aligned AND preceded by a terminator (`c3` / `c2 imm16` / `e9`), optionally with 0x90/0xCC
padding between. A mid-basic-block address is not. All three false decodes had ZERO padding and a
non-terminator byte immediately before them. Checking that costs one byte lookup per hit.
⛔ Do NOT try to settle it from the caller side by asking "does this e8 decode as a real
instruction?" -- t1165 tried, searching 112 candidate starts and accepting any that landed on the
offset, and got a FALSE TRUE on 0x00435893, because a wrong start can coincide.

So: the INTERIOR population is a LIST TO READ, exactly like the uncovered one. It is small enough
to read exhaustively every time (4 hits at t1165), and reading it is now the recorded procedure.
As of t1165 the three survivors above are CONFIRMED FALSE DECODES and need no re-reading unless the
ledger's extents change around them.

⭐⭐⭐ t1318 -- THE ALIGNED SET WAS RE-READ IN FULL AND THE QUEUE IS NOW AT ZERO. The ledger has
grown since t1165, so the aligned set had grown too: 6 hits, of which 3 were t1165's and THREE WERE
UNREAD. All three are false decodes, each reproducing one of t1165's two patterns exactly:

    0x0048e710  FALSE  call site 0x0048e70b is `e8 00 00 00 00` -- the e8 is the ModRM
                       displacement of `c7 45 e8 00 00 00 00` = mov [ebp-0x18],0
    0x0048e7e0  FALSE  ditto at 0x0048e7db; same `c7 45 e8` instruction, same rel32 == 0
    0x004cc6e0  FALSE  call site 0x004cc523; the e8 is the ModRM byte of `8b e8` = mov ebp,eax

⚠ A rel32 of EXACTLY ZERO ("call the next instruction") is a free tell for this class of false
decode, and two of the three have it. None of the three is preceded by a terminator or by padding,
so all three also fail the t1165 discriminator independently.

✅ VERDICT AT t1318: 80 INTERIOR hits, 74 unaligned + 6 aligned, and ALL SIX ARE READ AND FALSE.
**NO EXTENT ANOMALY EXISTS IN THE LEDGER.** The positive control for the alignment rule is now
measured rather than assumed: of the 2571 call targets that land AT a rowed start, 2571 are
16-aligned -- 100.0%. And 6 aligned of 80 is 7.5%, against the 1-in-16 (6.25%) a random target
would give, so the aligned remainder is exactly the size the noise model predicts.
⭐ The asymmetry CONFIRMS the model rather than being explained away: a random target lands in rowed
space far more often than in a gap, so false decodes concentrate in INTERIOR - 68 vs 18 - which is
what is observed.

⛔⛔ t1054 -- THE 456 IS A FLOOR, NOT THE POPULATION, AND THIS TOOL WAS STRUCTURALLY BLIND TO THE
BIGGEST OMISSION. A DYNAMIC INITIALIZER IS NEVER THE TARGET OF A DIRECT CALL: the CRT walks a table
of pointers in `.data` (0x0053d004..0x0053dee4, see the dynamic-initializer memory) and calls them
INDIRECTLY. So every unrowed initializer was invisible here. Found by reading a 0x2648-byte gap at
0x004654a8 that the sweep showed as containing exactly ONE entry: the .data table holds 29
consecutive pointers into it. --init adds that population and reports it separately.

Usage:
    python tools/audit_unrowed_entries.py                # summary + the uncovered list
    python tools/audit_unrowed_entries.py --init         # the DYNAMIC-INITIALIZER population
    python tools/audit_unrowed_entries.py --interior     # the extent-anomaly population instead
    python tools/audit_unrowed_entries.py --near ADDR    # only entries within 0x2000 of ADDR
"""
import argparse
import bisect
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV   # single source of truth for the VENDORED row state (stdlib-only)

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
# ⛔⛔ t1334: this is NOT a proved CRT boundary. 0x00510000..VORBIS_HI is vendored libogg/libvorbis
# (proved: 57 oggpack_read call sites and every libvorbis floor string live in it). The cut is kept
# at its measured-since-t1048 value because moving it would silently change every count in this
# sweep and I have NOT proved where the CRT actually starts -- but the band is now reported apart.
CRT = 0x00510000          # everything above this is excluded by construction; see VORBIS_HI
VORBIS_HI = 0x00517000    # t1334: top of the PROVED vendored-audio span (highest evidence 0x0051761a)
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def call_targets(pe=None):
    """{target_va: [call_site_va, ...]} for every direct `e8` call inside .text.

    EXTRACTED at t1303 so `tiling_forced.py` uses THIS scan instead of its own copy.
    Duplicating it would be the t1298 defect exactly -- a rule coded in one sweep and
    not in its sibling. The body is the loop that used to sit inline in main(), moved
    verbatim; main() now calls this and the sweep's printed counts are unchanged.

    This is a LINEAR 0xE8 WALK, not a disassembler: a target that is not 16-aligned is
    almost certainly a false decode (see this module's own noise-floor measurement).
    """
    if pe is None:
        pe = open(PE, 'rb').read()
    tx = pe[TRO:TRO + TLEN]
    targets = {}
    i = 0
    while i < len(tx) - 5:
        if tx[i] == 0xE8:
            t = TVA + i + 5 + struct.unpack_from('<i', tx, i + 1)[0]
            if TVA <= t < TVA + TLEN:
                targets.setdefault(t, []).append(TVA + i)
            i += 5
        else:
            i += 1
    return targets


# ⭐⭐⭐ t1336: the four libogg bitwise.c entries, rowed t1334/t1335. Used as the SEED for the
# vendored-audio membership walk below -- a MEASURED set, never an address range.
VORBIS_SEED = (0x0050DA30, 0x0050DB30, 0x0050DBF0, 0x0050DC20)
# realloc / malloc, identified by shape at t1335. They are the drain: without stopping here the
# walk empties into the statically-linked CRT and "membership" stops meaning anything.
CRT_DRAINS = (0x0051B5FA, 0x0051AB6E)


def data_only_bodies(pe, targets, starts):
    """Function entries reached ONLY through a data pointer -- THIS SWEEP'S STRUCTURAL BLIND SPOT.

    ⛔⛔⛔ t1338/t1339 -- THIS TOOL'S COUNT IS A LOWER BOUND ON THE WORK, NOT A LIST OF IT. A
    virtual method that is never also called directly is the target of no `e8`, so a linear e8 walk
    can never list it. t1338 rowed 13 such bodies (the CPosPassThru forwarders) and UNCOVERED did
    not move by one. This measures how many more there are.

    METHOD: 4-ALIGNED words in `.rdata` and `.data` that point into `.text` (a slot is 4-aligned --
    t1309), minus those already rowed, minus those the e8 sweep already sees, minus 16-unaligned
    ones, minus any falling INSIDE a rowed extent. Then split on the first byte: `e9 rel32` is a
    THUNK, not a body, so it is resolved and counted only if its target is otherwise unknown.

    POSITIVE CONTROL (t1339): the 13 vtable-only bodies rowed at t1338 are all found by the scan
    (13/13, all in .rdata) and none of them is a direct-call target.

    ⚠ A SCREEN THAT BOTH POPULATIONS PASS IS NOT A SCREEN. The obvious "is it preceded by padding?"
    test was calibrated first and DISCARDED: the predecessor byte of a known-good start is one of
    {90, cc, 00, c3} in 2583 of 2583 cases (100.0%), and the same set accepts 1389 of the 1390
    candidates (99.9%). It separates nothing. The `e9` split is what actually separates -- of 922
    thunks, 871 resolve to an ALREADY-ROWED body and are therefore aliases, not work.

    Returns (bodies, thunk_targets): both are sets of addresses.
    """
    lf = struct.unpack_from('<I', pe, 0x3c)[0]
    nsec = struct.unpack_from('<H', pe, lf + 6)[0]
    optsz = struct.unpack_from('<H', pe, lf + 20)[0]
    base = struct.unpack_from('<I', pe, lf + 24 + 28)[0]
    want = {}
    for i in range(nsec):
        so = lf + 24 + optsz + i * 40
        nm = pe[so:so + 8].rstrip(b'\0').decode('latin-1')
        vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, so + 8)
        if nm in ('.rdata', '.data'):
            want[nm] = (base + va, vsz, ro, rsz)
    ptr = set()
    for nm, (va, vsz, ro, rsz) in want.items():
        for i in range(0, min(vsz, rsz) - 4, 4):
            w = struct.unpack_from('<I', pe, ro + i)[0]
            if TVA <= w < TVA + TLEN:
                ptr.add(w)
    srt = sorted(starts)
    ext = {}
    for a in starts:
        ext[a] = starts[a] if isinstance(starts, dict) else 0
    cand = []
    for a in sorted(ptr - set(starts) - set(targets)):
        if a % 16:
            continue
        i = bisect.bisect_right(srt, a) - 1
        if i >= 0 and ext.get(srt[i]) and srt[i] < a < srt[i] + ext[srt[i]]:
            continue
        cand.append(a)
    bodies, tt = set(), set()
    for a in cand:
        if pe[TRO + (a - TVA)] == 0xE9:
            t = a + 5 + struct.unpack_from('<i', pe, TRO + (a - TVA) + 1)[0]
            if t not in starts and t not in targets:
                tt.add(t)
        else:
            bodies.add(a)
    return bodies, tt


def directshow_blind(pe, targets, starts, names):
    """Blind bodies sitting in a vtable INSTALLED by a ctor the ledger already calls DirectShow.

    ⛔⛔⛔ t1343 -- SLOT OCCUPANCY CANNOT NAME THE BIG TABLES. The rule that survived t1315/t1323/
    t1327 is "name a table by a slot whose occupant holds exactly ONE .rdata slot image-wide", and
    on the two largest blind-holding runs (220 slots / 168 blind, and 83 slots / 70 blind) the
    count of such slots is ZERO -- the shared ICF stubs dominate them, and the most-shared occupant
    in this image sits in 731 slots. Only 10 of 76 blind-holding runs carry any unique-occupancy
    anchor at all, and the 6 whose anchors agree on one class carry just ONE anchor each, which
    cannot bound a table inside an 84-slot run.

    ✅ SO KEY ON THE INSTALLER INSTEAD. A table is written into an object by a constructor, and
    that constructor is often already rowed. This is independent of what the slots contain.

    ⛔⛔ AND COUNT WITH A SET. A blind body can sit in SEVERAL tables (78 of them do, one in four
    tables), so summing per-run counts double-counts: the naive sum said 535 blind bodies in runs
    out of a population of 497. Measured by set union: 395 of 497 appear in at least one run, 123
    of those are in a DirectShow-installed one, and 102 appear in no run at all (51 of those are
    the behind-a-thunk targets, which by construction are not slot occupants).
    """
    lf = struct.unpack_from('<I', pe, 0x3c)[0]
    nsec = struct.unpack_from('<H', pe, lf + 6)[0]
    optsz = struct.unpack_from('<H', pe, lf + 20)[0]
    base = struct.unpack_from('<I', pe, lf + 24 + 28)[0]
    rv = rr = rs = None
    for i in range(nsec):
        so = lf + 24 + optsz + i * 40
        if pe[so:so + 8].rstrip(b'\0') == b'.rdata':
            vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, so + 8)
            rv, rr, rs = base + va, ro, min(vsz, rsz)
    if rv is None:
        return set()
    blind = set()
    for s in data_only_bodies(pe, targets, starts):
        blind |= s
    runs, cur, st0 = [], [], None
    for i in range(0, rs - 4, 4):
        w = struct.unpack_from('<I', pe, rr + i)[0]
        if TVA <= w < TVA + TLEN:
            if st0 is None:
                st0 = rv + i
            cur.append(w)
        else:
            if cur:
                runs.append((st0, cur))
            cur, st0 = [], None
    if cur:
        runs.append((st0, cur))
    heads = set(v for v, _ in runs)
    tx = pe[TRO:TRO + TLEN]
    refs = {}
    for i in range(0, len(tx) - 4):
        w = struct.unpack_from('<I', tx, i)
        w = w[0] if isinstance(w, tuple) else w
        if w in heads:
            refs.setdefault(w, []).append(TVA + i)
    # ⛔⛔ t1343: the host partition must include 16-ALIGNED CALL TARGETS, not just rowed starts.
    # With rowed starts alone, a vptr store inside an UNROWED body is attributed to the previous
    # ROWED body -- which here is often a DirectShow row, and the count came out 132 instead of
    # 123. The finer partition attributes such a store to an unrowed start, which names nothing
    # and is therefore correctly NOT counted.
    srt = sorted(set(starts) | set(t for t in targets if t % 16 == 0))
    out_set = set()
    for va, sl in runs:
        b = [x for x in sl if x in blind]
        if not b:
            continue
        for r in refs.get(va, ()):
            k = bisect.bisect_right(srt, r) - 1
            if k >= 0 and names.get(srt[k], '').startswith('[DirectShow baseclasses'):
                out_set.update(b)
                break
    return out_set


def vendored_audio(targets, starts):
    """Bodies call-reachable from libogg bitwise.c. A LOWER BOUND on the vendored-audio set.

    ⛔⛔⛔ t1336 -- TWO INSTRUMENTS WERE REFUTED BEFORE THIS ONE. An UNBOUNDED TRANSITIVE CALLER
    closure reached `cGameManager` and spanned the whole image (294 bodies, 0x004060b0..0x0051a0d0):
    walking UP from a leaf library always ends at main(), so **A CLOSURE IS NOT A BAND**. An
    unbounded DOWNWARD closure drained into the CRT and additionally admitted non-16-aligned
    addresses (0x0051a0ed and friends), i.e. false decodes from the linear e8 walk.

    So: seed with the four bitwise.c entries, take their DIRECT callers (a game body does not call
    oggpack_read -- measured at t1336: 17 such bodies, ZERO of them rowed), then walk DOWN from
    those, 16-ALIGNED only, stopping at ROWED bodies and at CRT_DRAINS.

    ⚠ This is a LOWER BOUND, not the library. Above 0x00517000 the walk still leaks into the CRT
    through drains not listed here, so membership up there is NOT evidence of anything. It is used
    only to annotate the UNCOVERED list, which is entirely below the CRT cut.
    """
    part = sorted(set(starts) | set(t for t in targets if t % 16 == 0))

    def host(s):
        i = bisect.bisect_right(part, s) - 1
        return part[i] if i >= 0 else None

    callees = {}
    for t, sites in targets.items():
        for s in sites:
            h = host(s)
            if h is not None:
                callees.setdefault(h, set()).add(t)
    seen = set(VORBIS_SEED)
    frontier = set()
    for a in VORBIS_SEED:
        for s in targets.get(a, ()):
            h = host(s)
            if h is not None:
                seen.add(h)
                frontier.add(h)
    while frontier:
        nxt = set()
        for x in frontier:
            for c in callees.get(x, ()):
                if c % 16 == 0 and c not in seen and c not in starts and c not in CRT_DRAINS:
                    seen.add(c)
                    nxt.add(c)
        frontier = nxt
    return seen


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--interior', action='store_true')
    ap.add_argument('--init', action='store_true',
                    help='the population reached ONLY through the .data initializer table')
    ap.add_argument('--near')
    ap.add_argument('--top', type=int, default=40)
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    rows = []
    for k, v in st.items():
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        if not m:
            continue
        a = int(m.group(1), 16)
        sm = SIZE.match((v.get('pc_size') or '').strip())
        rows.append((a, int(sm.group(1), 16) if sm else 0,
                     (v.get('ps2_name') or '')[:50], v.get('state')))
    rows.sort()
    starts = set(r[0] for r in rows)

    # every e8 call target in .text, with its call sites (extracted t1303)
    targets = call_targets(pe)

    out('direct call targets inside .text: %d   ledger rows: %d' % (len(targets), len(rows)))

    def covering(a):
        lo, hi, best = 0, len(rows) - 1, None
        while lo <= hi:
            m = (lo + hi) // 2
            if rows[m][0] <= a:
                best, lo = rows[m], m + 1
            else:
                hi = m - 1
        return best if best and best[0] <= a < best[0] + max(best[1], 1) else None

    uncovered, interior = [], []
    for t in sorted(targets):
        if t in starts:
            continue
        if t >= CRT:
            continue                       # CRT, excluded by construction
        cov = covering(t)
        if cov and cov[3] == LV.VENDORED:
            continue        # rowed third-party band: an INTERIOR hit here is expected, not an extent bug
        (interior if cov else uncovered).append((t, len(targets[t]), cov))

    if args.init:
        # The .data initializer table. Bounds come from the dynamic-initializer vein (t?/memory):
        # 0x0053d004..0x0053dee4. Read it straight out of the .data section image.
        DLO, DHI, DVA, DRAW = 0x0053d004, 0x0053dee4, 0x0053d000, 0x13d000
        ptrs = []
        for a in range(DLO, DHI, 4):
            w = struct.unpack_from('<I', pe, DRAW + (a - DVA))[0]
            if TVA <= w < TVA + TLEN:
                ptrs.append((a, w))
        # PREDICATE SPLIT (2026-10-18, hk-reconcile-audit-unrowed-entries). The old bucket
        # "ROWED (at the thunk or at thunk+0x10)" SUMMED two different claims and readers
        # quoted the SUM as coverage ("94 rowed / 858 unrowed" against a fresh row-START
        # census of 33 / 913 -- the delta was this fold). They are separate facts and the
        # tool now reports them separately and NEVER sums them:
        #   ENTRY-ROWED       -- a ledger row STARTS at the pointer target itself. This is
        #                        the ONLY kind a row-START census can count.
        #   TARGET-ROWED-ONLY -- the e9 0b thunk BODY (thunk+0x10) has a row; the entry
        #                        point has NO row of its own (normal initializer shape).
        #   NEITHER           -- no row at entry or body -> INTERIOR / UNROWED below.
        # The +0x10 test is valid ONLY on the e9-0b thunk shape: for a direct pointer
        # thunk+0x10 is just the NEXT function (measured 2026-10-18: 6 direct pointers sat
        # in the old summed bucket on a meaningless +0x10 hit).
        TH = b'\xe9\x0b\x00\x00\x00'
        def is_thunk(w):
            return pe[TRO + (w - TVA):TRO + (w - TVA) + 5] == TH
        thunks = sum(1 for _a, w in ptrs if is_thunk(w))
        entry_p, target_p, neither_p = [], [], []
        for a_, w in ptrs:
            if w in starts:
                entry_p.append((a_, w))
            elif is_thunk(w) and (w + 0x10) in starts:
                target_p.append((a_, w))
            else:
                neither_p.append((a_, w))
        interior_p, uncov_p = [], []
        for a_, w in neither_p:
            (interior_p if covering(w) else uncov_p).append((a_, w))
        called_p = [(a_, w) for a_, w in ptrs if w in targets]
        out('')
        out('DYNAMIC-INITIALIZER TABLE 0x%08x..0x%08x' % (DLO, DHI))
        out('  pointers into .text          : %d  (%d e9 0b thunk shape, %d direct)'
            % (len(ptrs), thunks, len(ptrs) - thunks))
        out('  PREDICATE SPLIT (disjoint buckets; NEVER sum them into one "rowed"):')
        out('    ENTRY-ROWED       (row AT the entry)   : %d   <- the ONLY kind a census counts'
            % len(entry_p))
        out('    TARGET-ROWED-ONLY (row at thunk+0x10)  : %d   <- entry has NO row of its own'
            % len(target_p))
        out('    NEITHER           (no entry/body row)  : %d   (%d thunk + %d direct)'
            % (len(neither_p), sum(1 for _a, w in neither_p if is_thunk(w)),
               sum(1 for _a, w in neither_p if not is_thunk(w))))
        out('      INTERIOR to a rowed extent : %d   <- extent swallowed an initializer (t?/memory)'
            % len(interior_p))
        out('      UNROWED                    : %d   <- bodies no direct call can ever reach'
            % len(uncov_p))
        # Row-START census over the FAMILY ITSELF (raw .text scan of the 16-byte band shape),
        # independent of this table -- this is the population "33 rowed / 913 unrowed" was
        # measured on. Bands the table does not reference are part of the family anyway.
        BAND = TH + b'\x90' * 11
        tx = pe[TRO:TRO + TLEN]
        bands, k = [], 0
        while k <= len(tx) - 16:
            if tx[k:k + 16] == BAND:
                bands.append(TVA + k)
                k += 16
            else:
                k += 1
        bent = [x for x in bands if x in starts]
        bnone = [x for x in bands if x not in starts and covering(x) is None]
        bincov = [x for x in bands if x not in starts and covering(x)]
        tw = set(w for _a, w in ptrs if is_thunk(w))
        out('  FAMILY CENSUS (raw .text scan, 16-B bands e9 0b 00 00 00 + 11 x 90):')
        out('    bands in .text             : %d  (%d referenced by this table, %d not)'
            % (len(bands), len(tw), len(set(bands) - tw)))
        out('    ENTRY-ROWED (row-START)    : %d   <- census "rowed"' % len(bent))
        out('    unrowed by row-START       : %d = %d B'
            % (len(bands) - len(bent), (len(bands) - len(bent)) * 16))
        out('    no row covering at all     : %d = %d B   (%d INSIDE another row extent: %s)'
            % (len(bnone), len(bnone) * 16, len(bincov),
               ' '.join('0x%08x' % x for x in bincov)))
        out('  RECONCILE (the ONE place both figures live): "94 rowed / 858 unrowed" is the old')
        out('  MIXED predicate (entry + target-only) on the t1343-size ledger; the row-START')
        out('  census says 33 / 913. COVERAGE of this family = the ENTRY-ROWED numbers only.')
        out('  also a DIRECT call target    : %d   <- the overlap with the sweep above'
            % len(called_p))
        sel = interior_p if args.interior else uncov_p
        if args.near:
            n = int(args.near, 16)
            sel = [e for e in sel if abs(e[1] - n) <= 0x2000]
            out('  filtered to within 0x2000 of 0x%08x: %d' % (n, len(sel)))
        out('')
        out('  === %s, table order (first %d of %d) ==='
            % ('INTERIOR' if args.interior else 'UNROWED', min(args.top, len(sel)), len(sel)))
        for a, w in sel[:args.top]:
            cov = covering(w)
            out('     table 0x%08x -> 0x%08x%s'
                % (a, w, '  inside 0x%08x +0x%x %s' % (cov[0], cov[1], cov[2]) if cov else ''))
        return 0

    out('  at a rowed START            : %d' % sum(1 for t in targets if t in starts))
    # ⛔⛔ t1334: DO NOT REPORT THIS BUCKET AS PURE CRT. Part of it is vendored libogg/libvorbis,
    # which is excluded for a DIFFERENT reason (third-party, no PS2 counterpart) than the CRT is.
    # Collapsing the two hid the fact that the 0x00510000 line was never measured.
    ncrt = sum(1 for t in targets if t >= CRT and t not in starts)
    nvb = sum(1 for t in targets if CRT <= t < VORBIS_HI and t not in starts)
    # ✅ t1336: the %d below is no longer a guess. The set it selects by ADDRESS was checked for
    # EQUALITY against the set measured by CALL EDGE from libogg -- identical, symmetric difference
    # empty both ways. (Two counts agreeing would have proved nothing; the sets were compared.)
    out('  excluded above 0x%08x    : %d   (%d in the VENDORED AUDIO band 0x%08x..0x%08x = libogg/'
        'libvorbis, NOT CRT -- set-identical to the call-edge measurement, t1336; %d above it, '
        'plausibly CRT but UNASSERTED)'
        % (CRT, ncrt, nvb, CRT, VORBIS_HI, ncrt - nvb))
    # ⭐⭐⭐ t1318: APPLY THIS MODULE'S OWN DISCRIMINATOR IN THE OUTPUT, not only in the docstring.
    # It has said since t1048 that an unaligned target is a false decode, and printed all 80 hits
    # undifferentiated anyway -- so every reader re-derived the split by hand. Only the 16-ALIGNED
    # ones are candidates. Positive control, measured: 2571 of 2571 targets that land AT a rowed
    # start are 16-aligned (100.0%).
    ial = [e for e in interior if e[0] % 16 == 0]
    out('  INTERIOR to a rowed extent  : %d   (%d unaligned = false decodes; %d ALIGNED to read)'
        % (len(interior), len(interior) - len(ial), len(ial)))
    _ctl = [t for t in targets if t in starts]
    out('     alignment control: %d of %d targets AT a rowed start are 16-aligned'
        % (sum(1 for t in _ctl if t % 16 == 0), len(_ctl)))
    # t1339: this label used to read "real functions the ledger lacks", which is now known to be
    # false as written -- it is the ledger-lacking functions THIS INSTRUMENT CAN SEE.
    out('  UNCOVERED                   : %d   <- ledger lacks + REACHABLE BY A DIRECT CALL'
        % len(uncovered))
    # ⛔⛔⛔ t1336: THE CRT SPLIT ABOVE SAYS NOTHING ABOUT VENDORED BODIES *INSIDE* THIS QUEUE.
    # 31 of them are libogg/libvorbis sitting below the CRT cut -- 0x00503440 (10 callers) was in
    # the top 40 the same tick that found this. They are NOT game code and NOT work.
    _va = vendored_audio(targets, starts)
    _vu = [t for t, _n, _c in uncovered if t in _va]
    out('     of which VENDORED AUDIO   : %d   <- libogg/libvorbis, measured by call edge, NOT work'
        % len(_vu))
    # ⛔⛔⛔ t1339: AND THE NUMBER ABOVE IS A LOWER BOUND ON THE WORK. A virtual method never also
    # called directly is the target of no e8 and CANNOT appear in it. Measured, not estimated.
    _db, _dt = data_only_bodies(pe, targets, dict((r[0], r[1]) for r in rows))
    out('  DATA/VTABLE-ONLY bodies     : %d   <- INVISIBLE to this sweep by construction'
        % (len(_db) + len(_dt)))
    out('     (%d reached directly by a data pointer, %d behind an e9 thunk whose target is '
        'otherwise unknown)' % (len(_db), len(_dt)))
    # t1343: triage by the table's INSTALLER, since slot occupancy cannot name the big runs.
    _ds = directshow_blind(pe, targets, dict((r[0], r[1]) for r in rows),
                           dict((r[0], r[2]) for r in rows))
    out('     of which DirectShow        : %d   <- in a vtable installed by a rowed DirectShow '
        'ctor; vendored, NOT game code' % len(_ds))
    out('  => bodies the ledger lacks  : %d  (%d here + %d unreachable by e8)'
        % (len(uncovered) + len(_db) + len(_dt), len(uncovered), len(_db) + len(_dt)))
    out('')

    # --interior lists ONLY the aligned candidates; the unaligned ones are decided, not pending.
    sel = ial if args.interior else uncovered
    if args.near:
        n = int(args.near, 16)
        sel = [e for e in sel if abs(e[0] - n) <= 0x2000]
        out('filtered to within 0x2000 of 0x%08x: %d' % (n, len(sel)))
    sel.sort(key=lambda e: -e[1])
    out('=== %s, most-called first (top %d of %d) ==='
        % ('INTERIOR' if args.interior else 'UNCOVERED', min(args.top, len(sel)), len(sel)))
    for t, n, cov in sel[:args.top]:
        # t1336: TAG, don't silently drop -- an over-excluding filter hides work invisibly.
        tag = '  [vendored-audio: libogg/libvorbis, NOT game code]' if t in _va else ''
        if cov:
            out('   0x%08x  x%-4d  inside 0x%08x +0x%x  %s%s'
                % (t, n, cov[0], cov[1], cov[2], tag))
        else:
            out('   0x%08x  x%-4d%s' % (t, n, tag))
    return 0


if __name__ == '__main__':
    sys.exit(main())
