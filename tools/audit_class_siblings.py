# -*- coding: utf-8 -*-
"""For a row whose method name is OURS, enumerate what the CLASS actually has. (t1195)

THE METHOD, PROVEN AT t1194 AND MECHANISED HERE. Do NOT search the oracle for the name we
invented -- that search is seeded by the wrong guess and its NO answer is the comfortable one
(t1189). Instead: take the row's CLASS, enumerate every oracle symbol belonging to it that no row
claims, and ask which of those THIS BODY could be. The row's MEASURED `ret imm16` selects among
them; then READ the body before banking.

The candidates come from LR2.MAP's `.mwcats_` / name-only half, which carries NO ADDRESSES and is
therefore invisible to `pick_residue.py` and to every other count. That half has now paid four
times: t1189 (cRenderCache::Initialise/Shutdown), t1192 (ruling a name out), t1194
(cMaterial::Allocate) and t1195 (four more).

THE BUG THIS TOOL SHIPPED WITH, AND HOW ITS CONTROL CAUGHT IT.
The mangled form is Method__<len><Class><argcodes>, e.g. Allocate__9cMaterialFRC14cMaterialPropsi.
The first parser used a GREEDY class group followed by an OPTIONAL (F.*) -- so the class group
swallowed the argument section, (F.*) never captured, and NO SYMBOL EVER PARSED AS A FUNCTION.
Filtering to functions then returned a clean, plausible and entirely false "0 of 38".
The fix: take the class BY LENGTH and treat the remainder as arguments --
    ^(__ct|__dt|__as|[A-Za-z_]\w*?)__(\d+)(.*)$   then cls = rest[:ln], args = rest[ln:]
A ZERO IS THE SHAPE OF A BROKEN INSTRUMENT. The positive control -- the t1194 symbol, which MUST
parse as a function of class cMaterial -- is what exposed it. KEEP THAT CONTROL.

AND THE FIRST VERSION FLAGGED EVERYTHING: without the args.startswith('F') filter it offered DATA
members (m_Keyword__10cEventList, __vt__8cLegoCar) as candidates for function bodies. A candidate
set containing data symbols is noise, not a lead.

THE CANDIDATE SET IS NOT A VERDICT. Arity narrows; only READING the body decides. At t1195 the
arity filter alone would have offered GetElement__14cExplosionListFv (ret 0) for a ret 4 row.

t1196 -- AND A TILING THAT CLOSES ON *COUNT AND ARITY* CAN STILL BE FALSE. cEventList presented
SIX unnamed rows against SIX unclaimed symbols, with the arity partition matching on both sides:
three ret 0 (GetFloat / GetInt / GetSecondaryKeyword) and three ret 4 (__NewEvent(cScriptedEvent*)
/ GetObject(int) / GetValue(int)). A flush 6-for-6 rank alignment, by the usual test.

It does not close. 0x0047d040 ("ReadVec3") calls GetFloat three times into out[0..2], so it takes a
FLOAT* -- while both remaining ret 4 symbols declare an INT. Same arity, incompatible declared
type. One row has no symbol; one symbol has no row.

SO: READ THE ARGUMENT CODES, NOT JUST THEIR COUNT. `Fi` and `FPf` are both one stack dword and both
give `ret 4`; they are not interchangeable. The mangled suffix is already in the candidate line -
use it. And when elimination is the ONLY remaining argument for a pairing, say so and consider not
banking: t1196 declined GetSecondaryKeyword for a body that returns an index or -1, because "get a
keyword" describes that badly.

t1197 -- TAKE THE ARITY FROM THE TERMINATOR, NEVER FROM THE DECOMPILER'S PARAMETER LIST.
0x004bb750 is `[this+0x74] = 0`. The decompiler renders it `__fastcall(param_1)` - one parameter,
`this` - which reads as `ret 0` and REFUTES UnregisterPMController(cPauseModeController*) on arity.
The bytes say `ret 4`. The function does take the controller pointer; it simply never reads it,
because unregistering only has to null the slot.

A DECOMPILER OMITS AN ARGUMENT IT CANNOT SEE USED. THE TERMINATOR DOES NOT. This column prints the
MEASURED `ret imm16` for exactly that reason - it is the number to compare against the mangled
argument codes, and a "mismatch" derived from a decompiled signature is not a mismatch at all.

t1198 -- A DECLARED-BUT-UNUSED TRAILING ARGUMENT IS A RECURRING SHAPE, NOT AN ODDITY. Two ticks,
two instances: cPauseMode::UnregisterPMController (takes the controller pointer, never reads it,
only nulls the slot) and cController::AssignObject (`mov eax,[esp+4]; mov edx,[esp+8]; two stores;
ret 0xC` - reads TWO arguments, cleans THREE). Expect it, and let the terminator settle arity every
time.

t1198 -- AND WHEN THE ARGUMENT CODES TIE TOO, ONE BODY CAN CLOSE THE SET FOR THE OTHER. The
cController ret-12 pair was AssignObject(cObject*,int,int) vs AddNewData(cControlData&,Ui,Ui):
both (pointer, 4, 4), so neither arity nor the type test separates them. AddNewData was established
on its OWN body - a reference dereferenced once and written across an inclusive `lo..hi` range
masked with 0x3fff, with an unsigned `hi > 0x3fff` overflow test, i.e. every element of
`FR12cControlDataUiUi` visible at once - which left exactly one symbol for the other row.
SAY SO WHEN ELIMINATION IS LOAD-BEARING: the second row's body (two stores) is CONSISTENT with its
name but not DISTINCTIVE, and a row should record which of the two it rests on.

t1199 -- THE ATTESTED NAME OFTEN CARRIES A FACT OUR INVENTED ONE OMITTED. THESE RENAMES ARE NOT
BOOKKEEPING. 0x004fb6e0 was "scPartitionerInfo::ComputeBounds"; the oracle calls it
CalculateBoundingSquare, and the body agrees with the oracle: centre-minus-radius and
centre-plus-radius in exactly TWO axes. "Bounds" left the dimensionality and the shape open; the
real name says 2D and says SQUARE, and that is a fact about the data structure obtained for free.
Read the new name for what it tells you, not merely as a label swap.

t1199 -- THIRD INSTANCE OF THE DECLARED-BUT-UNUSED ARGUMENT (scVoxel::Delete forwards one of its
two). It is now established enough to assume rather than re-derive.

t1202 -- ARITY-MATCHING CANDIDATES CAN ALL BE SEMANTICALLY IMPOSSIBLE. THE ARITY FILTER IS A
FILTER, NOT A VERDICT, AND A ROW IN THE "RENAMEABLE" BUCKET MAY STILL NEED A MARKER.

Two cRenderer rows had candidates of exactly matching arity and neither could be renamed:
  0x004ac040  `mov eax,[esp+4]; lea eax,[eax+eax*4]; shl eax,5; lea eax,[eax+ecx+0x38d8]; ret 4`
              -- index*0xa0 added to this+0x38d8 and returned. Candidates at ret 4:
              SetLoadingTexture, SetVideoRAMScheme, SetMirrored -- SETTERS, every one.
  0x004abef0  `lea eax,[ecx+0xc7094]; ret` -- seven bytes returning a fixed offset. Candidates at
              ret 0: UsesShadowVolumes, UseHighResolutionTextures, UnloadAllTextures,
              FilterScreen, SyncDraw -- predicates and actions.

A body that computes an address and returns it is none of those. Both got `[inferred]` markers
instead, the likeliest reading being a PC-local accessor the PS2 inlined away.

SO: after the arity filter, ask what KIND of function each candidate is - getter, setter,
predicate, action - and whether the body is that kind at all. A pure address computation is the
easiest case to spot and the one most likely to have no oracle symbol.

t1200 -- A WORD THAT LOOKS WRONG MAY NAME WHAT IS COUNTED, NOT THE MECHANISM. INVESTIGATE THE
TENSION; DO NOT RESOLVE IT FROM THE NAMES ALONE. This is the counterweight to t1196's rule that a
body reading wrong is grounds to decline - both errors are available.

0x00497d20 formats two fields and calls SetText. The candidate was UpdateScoreHUDItems, and "our
body sets TEXT, the symbol says ITEMS" looked like exactly the mismatch t1196 says to refuse. It
was not one: the format literal is "%d/%d" - a collected-out-of-total counter - so "Items" names
WHAT IS COUNTED, not a HUD widget. Reading ONE STRING dissolved the objection.

SO: when a candidate's wording jars, go to the DATA the body touches - a format string, a constant,
a field offset - before either accepting or refusing. t1196 declined GetSecondaryKeyword for a body
returning an index or -1 and was right to; t1200 would have been wrong to decline on the same
instinct. The difference is that one tension survived contact with the data and the other did not.
"""
import os, re, sys, json, struct

os.chdir('C:/Games/decompLR2.rep')
sys.path.insert(0, 'tools')
import init_body_extent as E
import audit_underdetermined as U


def import_map_oracle():
    import map_oracle
    return map_oracle

img = E.Img()
raw = open('docs/reference/LR2.MAP', 'rb').read().decode('latin-1')

# every mangled name-only / .mwcats_ / dep-tree symbol, with its compiland
NAMEONLY = re.compile(r'^\t(?:\.mwcats_)?([A-Za-z_$][\w$]*)\t\((.*?)\)\s*$', re.M)
DEPTREE = re.compile(r'^\s+\d+\]\s+([A-Za-z_$][\w$]*)\s+\((\w+),(\w+)\)\s+found in (.+?)\s*$', re.M)
mangled = {}
for nm, comp in NAMEONLY.findall(raw):
    mangled.setdefault(nm, comp.strip())
for nm, k1, k2, comp in DEPTREE.findall(raw):
    mangled.setdefault(nm, comp.strip())

# class -> [(mangled, method, argcodes, compiland)]
# The decode is map_oracle's, NOT a local regex: a local one has to re-derive the SN length prefix
# every time, and the version this file used before silently dropped (i) every `__vt__` line -- the
# oracle's strongest ownership statement, e.g. LR2.MAP:333 `__vt__9cRenderer` -- and (ii) every
# `@N@` this-adjustor name, e.g. LR2.MAP:10069 `.mwcats_@88@CanBePutToSleep__4cCarFv` (Car.cpp).
# Thunks are skipped here on purpose: a candidate list is a METHOD list, and the @N@ thunk is not a
# method; they stay queryable via map_oracle.MapOracle.thunks.
MO = import_map_oracle()
O = MO.get_oracle()
by_class = {}
for nm, comp in mangled.items():
    d = MO.decode_mangled(nm)
    if d is None or not d.cls or d.adjustor:
        continue
    by_class.setdefault(d.cls, []).append((nm, d.meth, d.args, comp))

fns = json.loads(open('docs/evidence/_audit/status.json', 'rb').read().decode('latin-1'))['functions']
claimed_mangled = set()
claimed_plain = set()
for k, v in fns.items():
    n = (v.get('ps2_name') or '').strip()
    if not n:
        continue
    claimed_plain.add(n)
    claimed_plain.add(n.split(' [')[0].strip())

# re-mangle each claimed Class::Method to EGCS form so a name-only symbol counts as claimed
CM = re.compile(r'^([A-Za-z_]\w*)::(~?[A-Za-z_]\w*)')
for n in list(claimed_plain):
    m = CM.match(n)
    if m:
        cls, meth = m.group(1), m.group(2)
        if meth.startswith('~'):
            meth = '__dt'
        elif meth == cls:
            meth = '__ct'
        claimed_mangled.add('%s__%d%s' % (meth, len(cls), cls))


def arity(a, sz):
    b = img.rd(a, sz)
    if not b:
        return None
    i = len(b) - 1
    while i > 0:
        if b[i] in (0x90, 0xCC):
            i -= 1
        elif i >= 1 and b[i - 1] == 0x8B and b[i] == 0xFF:
            i -= 2
        elif i >= 2 and b[i - 2] == 0x8D and b[i - 1] == 0x49 and b[i] == 0x00:
            i -= 3
        else:
            break
    if b[i] == 0xC3:
        return 0
    if i >= 2 and b[i - 2] == 0xC2:
        return struct.unpack_from('<H', b, i - 1)[0]
    return None


# the SUSPECT list, taken from the audit itself
import subprocess
# t-hk: this used to be `out = subprocess.run(...).stdout`, which SHADOWED the file's `out()` print
# helper with a string.  The very next branch to use it is the ">6 candidates, ALL are listed" note
# that t1201 added on purpose, so the tool died with `TypeError: str object is not callable`
# precisely on the wide-candidate case that lesson exists to serve -- and a crash on the widest
# class is a silent-truncation bug wearing a different hat.  MEASURED: 0x004abef0 (cRenderer)
# reproduced it before this line was renamed.
audit_out = subprocess.run([sys.executable, 'tools/audit_name_attested.py'],
                           capture_output=True, text=True, errors='replace').stdout
rows = []
for ln in audit_out.splitlines():
    m = re.match(r'\s+(0x[0-9a-f]{8}) (\S+)\s+(\w+)\s', ln)
    if m and '::' in m.group(2):
        rows.append((m.group(1), m.group(2), m.group(3)))

print('SUSPECT rows paired against their class\'s UNCLAIMED oracle symbols  (%d rows)' % len(rows))
hits = 0
for pc, cm, state in rows:
    cls = cm.split('::')[0]
    v = fns.get(pc)
    if not v:
        continue
    try:
        sz = int(str(v.get('pc_size') or '0'), 16)
    except ValueError:
        sz = 0
    ar = arity(int(pc, 16), sz)
    cand = [(nm, meth, args, comp) for (nm, meth, args, comp) in by_class.get(cls, [])
            if ('%s__%d%s' % (meth, len(cls), cls)) not in claimed_mangled and args.startswith('F')]
    if not cand:
        continue
    hits += 1
    print('')
    print('%s  ret %-4s %-44s [%s]' % (pc, ar if ar is not None else '--', cm[:44], state))
    # __vt__ is the oracle's strongest statement about a class, so say whether it exists and which
    # compiland may ASSERT it (multidef vtables name nothing -- rule (c)).
    vt = 'yes' if O.has_vtable(cls) else 'NO'
    vtname = '__vt__%d%s' % (len(cls), cls)
    who = sorted(O.tu_of(vtname))
    print('      %s: %s%s' % (vtname, vt,
                                    ('  asserted by ' + ', '.join(who)) if who else
                                    '  (no global vtable line -- multidef names no TU)'))
    # ⛔⛔ t1201: THIS LIST USED TO BE CAPPED AT SIX, SILENTLY, AND IT COST A WRONG VERDICT.
    # t1196 declared the cEventList tiling broken because ReadVec3 takes a float* while the two
    # remaining candidates it could see declared int. GetVector__10cEventListFR6Vector -- the
    # right answer, `ret 4` -- was the SEVENTH candidate and was never printed. A truncated
    # listing that does not say it is truncated is indistinguishable from a complete one.
    if len(cand) > 6:
        # t-hk: this line said `out(...)`, but THIS file has no out() helper -- `out` was the
        # subprocess stdout string above, so the call raised TypeError: 'str' object is not
        # callable.  The branch it dies in is the ">6 candidates, ALL are listed" note t1201 added
        # on purpose, so the tool crashed precisely on the wide-candidate case that note exists to
        # serve: a crash on the widest class is silent truncation wearing a different hat.
        # MEASURED: 0x004abef0 (cRenderer) reproduced it before this fix.
        print('      (%d candidates; ALL are listed below -- do not reason from a partial set)'
              % len(cand))
    for nm, meth, args, comp in cand:
        print('      UNCLAIMED  %-52s (%s)' % (nm[:52], comp[:22]))
print('')
print('SUSPECT rows whose class still has UNCLAIMED oracle symbols: %d of %d' % (hits, len(rows)))
