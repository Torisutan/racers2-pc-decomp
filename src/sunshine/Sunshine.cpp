// Sunshine.cpp — cSunFlare object-registry factory. PS2 twin Sunshine.cpp. Backend base.

#include "Sunshine.h"
#include "ObjectList.h"   // cObjectList::GetpObjList 0x004a2dd0 + GetNumWorldCameras 0x004ab1c0

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cRegisterSunFlare::MakeGameObj(int, void*)  (OG 0x46f6f0, 0x25 bytes) — allocate a cSunFlare (0x1dc) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterSunFlare::MakeGameObj by unique object size 0x1dc.
void *cRegisterSunFlare::MakeGameObj(int version, void *initData)
{
    cSunFlare *obj = (cSunFlare *)::operator new(0x1dc);
    if (obj != 0)
        return new (obj) cSunFlare(*(sInitSunFlare *)initData);
    return 0;
}

// The fade denominator the flare's per-frame step is scaled by. A .data GLOBAL, not a literal -- that is
// what stops MSVC folding `150.0f / g` at compile time, and the OG's `fld 150.0 / fdiv [global]` proves it.
extern float g_sunFlareFadeScale;   // 0x00579114

// cSunFlare::UpdateObject(float)  (OG 0x0046f0a0, 0x88; PS2 0x002f4740, vtable slot 6) -- ramp the flare's
// current alpha (@+0x6c) toward its maximum (@+0x68) while the visible flag (@+0x1d4) is set, and back down
// to zero while it is clear. Returns 0 either way.
//
// SHAPES PINNED FROM THE OG (--dump-og), ALL LOAD-BEARING:
//  (1) TAIL DUPLICATION (27t): the OG ends EACH arm in its own `xor eax,eax / pop ecx / ret 4`. Write an
//      explicit `return 0;` per arm; a single merged tail does not match.
//  (2) THE MAXIMUM IS RE-READ, NEVER CACHED (26a/26j/28a): the OG loads [ecx+104] FOUR separate times
//      (fmul, two fcomp, and the clamp's integer read). Do NOT hoist it into a `float max` local.
//  (3) `step` IS A REAL STACK TEMP: the OG's `push ecx` at insn #0 IS its 4-byte slot (22m/23v/25a), and
//      the value is spilled with `fstp [esp]` before the branch.
//  (4) ASYMMETRIC PREDICATES, pinned individually (27q's C0/C3 decode): the fade-out guard is
//      `test ah,65` (C0|C3 = below-or-equal) so it proceeds only while cur > 0, but its clamp is
//      `test ah,1` (C0 = strict <). The fade-in guard is the strict `test ah,1` while ITS clamp is the
//      `test ah,65` form. They are NOT mirror images -- do not regularise them.
//  (5) THE FALL-THROUGH ARM IS THE NOT-VISIBLE ONE (`test eax,eax / jnz` to the visible path), so the
//      flag test is written `== 0` first (24i/24o: arm order follows fall-through).
//  (6) `dt` IS DEAD -- never read, only balanced by `ret 4` (28a).
//
// The step expression is written exactly as the OG evaluates it: `fld 150.0 / fdiv g / fdivr 1.0 / fmul max`
// is `1.0f / (150.0f / g) * max`, not the algebraically equal `max * g / 150.0f`.
int cSunFlare::UpdateObject(float dt)
{
    float step = 1.0f / (150.0f / g_sunFlareFadeScale) * *(float *)((char *)this + 0x68);

    if (*(int *)((char *)this + 0x1d4) == 0) {
        if (*(float *)((char *)this + 0x6c) > 0.0f) {
            // (7) THE ONE REMAINING DIVERGENCE, and it is precisely located: the OG STORES AND POPS
            //     (fstp [ecx+108]) then RE-LOADS the member (fld [ecx+108]) before each clamp compare;
            //     ours emits the non-popping fst and compares the value still live in ST0. That is the
            //     whole LOGIC 4 -- two missing fld, one per arm -- and it is why we are 41 insns to 43.
            //     FALSIFIED 2026-09-02 (tick 191): routing it through a named float local
            //     (float v = cur - step; cur = v; if (cur < 0.0f)) is INERT -- identical 92.9% and an
            //     identical composition. VC6 keeps the value live regardless of the spelling.
            //     AND THE CORPUS HAS NO PRECEDENT: scanning every byte-DONE golden for an OG doing
            //     fstp m32 then an immediate fld of the SAME slot returns 6 functions, and in ALL SIX
            //     the slot is a STACK TEMP written by the float-to-int `__asm { fld v; fistp i }`
            //     idiom -- not one stores to a MEMBER and reloads it. So there is no attested source
            //     form to copy here; do not guess further without new evidence.
            *(float *)((char *)this + 0x6c) -= step;
            if (*(float *)((char *)this + 0x6c) < 0.0f)
                *(float *)((char *)this + 0x6c) = 0.0f;
        }
        return 0;
    }

    if (*(float *)((char *)this + 0x6c) < *(float *)((char *)this + 0x68)) {
        *(float *)((char *)this + 0x6c) += step;
        if (*(float *)((char *)this + 0x6c) > *(float *)((char *)this + 0x68))
            *(float *)((char *)this + 0x6c) = *(float *)((char *)this + 0x68);
    }
    return 0;
}

// cSunFlare::ShutDownObject()  (OG 0x0046f670, 0x46 bytes; PS2 0x002f4e20, vtable slot 7) — free the 22 flare
// overlays (@+0x80.., forward) via cOverlay::Free, unload the 4 flare textures (@+0x70..+0x7c, backward) via the
// renderer, then run the cObject base teardown.
void cSunFlare::ShutDownObject()
{
    cOverlay **p = (cOverlay **)((char *)this + 0x80);
    int i = 22;
    do {
        (*p)->Free();
        p++;
        i--;
    } while (i != 0);
    int *q = (int *)((char *)this + 0x7c);
    int j = 4;
    do {
        gpRenderer->UnloadTexture(*q, 1);
        q--;
        j--;
    } while (j != 0);
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cRegisterSunFlare::cRegisterSunFlare()  (OG 0x0046f6d0, 0x1a bytes; `ret` at 0x0046f6e9, then SIX `90`
// before cRegisterSunFlare::MakeGameObj at 0x0046f6f0 -- the +0x20 spacing this vein always shows).
// ORACLE: LR2.MAP 8361 places gRegisterSunFlare in `Sunshine.cpp`, this TU.
//
// The eleventh instance of the 0x1a registration idiom, and the SECOND in the absolute-addressing
// encoding (cRegisterClouds 0x0046b2a0 was the first): `b9 <imm32>` for the receiver (5 bytes) and
// `c7 05 <abs32> <imm32>` for the vtable store (10 bytes). 5+5+5+10+1 == 0x1a, the same total as the
// `c7 06` register-form variants in cFlare/cSkyBox.
//
// The pushed literal is at 0x0054734c and READS "cSunFlare".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj at +0x20 opens `push 0x1dc`, the cSunFlare
// object size this header already recorded from the ALREADY-BYTE-MATCHED factory (0x0046f6f0, DONE).
extern int cRegisterSunFlare_vt;     // 0x00532bb0 -- slots NOT read

inline cRegisterSunFlare::cRegisterSunFlare()
    : cClassRegistration((char *)"cSunFlare")
{
}

cRegisterSunFlare gRegisterSunFlare; // 0x00571c20

// =============================================================================================
// cSunFlare::InitialiseObject()  (OG 0x0046ec10, extent 0x47b = 1147 B; vtable slot 4 of table
// 0x00532b60 -- the store `mov [esi],0x00532b60` is in the ctor at 0x0046ebdf).  LR2.MAP:17747
// gives the PS2 extent 0x548; the RETAIL PC extent is 0x47b (terminator `c3` at 0x0046f08a,
// then five 0x90 pads, next entry the 1-byte function at 0x0046f090).  --og-size MUST be 0x47b.
// Evidence: docs/evidence/sunshine/evidence-0046ec10-cSunFlare-InitialiseObject-2026-10-20-roentgen-ix.md
//
// Shape summary (every number is a MEASUREMENT from the packet or from the call-aware linear
// decode banked in this run scratch dir, never a guess):
//   * 255 instructions, 15 direct calls, ZERO indirect/virtual calls, and ff15/ff25/ff24 are all
//     zero across the extent -- no IAT reference can block byte identity here.
//   * frame `sub esp,0x8c` + push ebx/ebp/esi/edi (settled esp = entry - 156), exactly TWO branch
//     edges (the one-time-init guard `jne`, the 21-iteration `jl`).
//   * one 0x54 sOverlayProps on the frame at esp+28h, handed to cOverlayManager::GetOverlay
//     TWENTY-TWO times: 21 inside the loop (slots this+0x80..+0xd4) and one after the loop into
//     slot 21 -- which is why ShutDownObject frees 22.
//   * THREE sub-blocks of props are built through the generic array-ctor helper 0x00401020 with
//     the ICF-folded trivial element ctor 0x00409190: 2 x 8 bytes at props+0x00, +0x10 and +0x30.
//     Same idiom as cEffectScreenFades::GetOverlay (src/screenfades/ScreenFades.cpp:100), which
//     also pre-sets props+0x28/+0x2c to -1/0 while the helper arguments are still pending.
//   * the 21 flare records at this+0xd8 each get an 8-byte pair built in a stack temp and copied
//     whole, from the float table at 0x005471a0 (values below).
//   * the block at 0x0046ecd9..0x0046edd0 is a FUNCTION-LOCAL static: MSVC 6 gates the inlined
//     ctor on the ??_B guard byte (0x00571bc0, bit 0) and registers the empty dtor thunk
//     (0x0046f090, a lone `ret`) through the atexit-shaped helper 0x00519f5e, which the CALLER
//     cleans with `add esp,4`.  Measured store order: index 5, index 8, GUARD, 0,1,2,3(byte x4),
//     4,6,7,9,10(byte x4),11,12,13,14(byte x4),15,16,17,18,19(byte x4),20 -- four entries are
//     written as four BYTE stores, which is why the element has a byte view.
//
// .bss (VA >= 0x00554000) is UNREADABLE from the image, so the guard byte and the colour table
// are whatever THIS toolchain allocates -- no address and no value is invented here; the 21
// constants below are the immediate operands this very body writes.
// =============================================================================================

#include "ArrayConstruct.h"   // ArrayConstruct 0x00401020 / TrivialElementCtor 0x00409190

// sFlareColourTable -- [INFERRED] TU-local view of the 21-dword lazily-built colour table at
// .bss 0x00571bc4, with this function's ??_B guard byte in the dword below it at 0x00571bc0.
// WHY A VIEW AND NOT A SPINE TYPE: nothing else in the image references 0x00571bc4 (0 direct
// callers of this function, and the table is written only here), so there is no canonical type to
// agree with; and the atexit registration needs a USER-DECLARED destructor.  The write WIDTH is
// measured per entry: 17 dwords, and indices 3/10/14/19 as four byte stores each.
struct sFlareColourTable {
    union Entry {
        unsigned int  dw;
        unsigned char b[4];
    } e[21];
    sFlareColourTable() {              // inlined by MSVC into the ??_B-guarded block, in THIS order
        e[5].dw = 0xffc08040;          // the two stores the OG emits BEFORE the guard byte store
        e[8].dw = 0xffc08040;
        e[0].dw = 0xffffff80;
        e[1].dw = 0xffd08040;
        e[2].dw = 0xffa08040;
        e[3].b[0] = 0; e[3].b[1] = 0; e[3].b[2] = 0; e[3].b[3] = 0;
        e[4].dw = 0xffffffb0;
        e[6].dw = 0xff808020;
        e[7].dw = 0xff808020;
        e[9].dw = 0xffffffb0;
        e[10].b[0] = 0; e[10].b[1] = 0; e[10].b[2] = 0; e[10].b[3] = 0;
        e[11].dw = 0xffa08040;
        e[12].dw = 0xffd08040;
        e[13].dw = 0xff808040;
        e[14].b[0] = 0; e[14].b[1] = 0; e[14].b[2] = 0; e[14].b[3] = 0;
        e[15].dw = 0xff808040;
        e[16].dw = 0xffffffb0;
        e[17].dw = 0xff808040;
        e[18].dw = 0xff808020;
        e[19].b[0] = 0; e[19].b[1] = 0; e[19].b[2] = 0; e[19].b[3] = 0;
        e[20].dw = 0xff808040;
    }
    ~sFlareColourTable() {}            // EMPTY on purpose -> the atexit thunk is a lone `ret`
};

// Compiland-scope tables.  Both are file-backed (.data, NOT .bss) so their addresses are readable:
// 21 floats at 0x005471a0 (the per-index fade value, used for BOTH components of the record pair)
// and 21 dwords at 0x005471f4 (which of the 4 loaded textures slot 0x70+i indexes).  Both hold
// EXACTLY 21 entries -- the packet's census found no element 21 for either.  The printed decimal
// values below are the packet's rendering of the file-backed dwords; only the first float's bit
// pattern (0x3eaaaaab) is individually attested, so the exact bit patterns of the rest are
// TODO -- they are DATA outside the matched extent and cannot affect the instruction diff.
static float g_flareFade21[21] = {
    0.33333f, 0.06667f, 0.05556f, 0.0f, 0.01333f, 0.05f, 0.06667f, 0.06667f, 0.05f, 0.01333f,
    0.0f, 0.05556f, 0.06667f, 0.04f, 0.0f, 0.05f, 0.01333f, 0.04f, 0.025f, 0.0f, 0.01333f
};
static int g_flareTexSel21[21] = {
    0, 1, 2, 1, 3, 2, 1, 1, 2, 3, 1, 2, 1, 1, 1, 1, 3, 1, 1, 1, 1
};

extern cOverlayManager gOverlayMgr;   // 0x00655228 -- a STATIC OBJECT (`mov ecx,<imm>`), not a pointer

// sFlareUV -- the FOUR loop-invariant partner pairs as ONE address-taken local aggregate.
// [EXPERIMENT] Groups them so MSVC 6 keeps distinct stack slots and reloads them per iteration.
struct sFlareUV { sPoint a, b, c, d; };

void cSunFlare::InitialiseObject()
{
    // DECLARATION ORDER IS LOAD-BEARING: MSVC 6 hands out frame slots top-down in declaration
    // order, and the OG frame (entry-156 settled, `sub esp,0x8c`, no slack) is, high -> low:
    //   B(-8/-4) C(-16/-12) sp(-24/-20) A(-32/-28) props(-116..-33) col(-120..-117)
    //   t(-128/-124) cursor(-132) D(-140/-136)
    // So the four partner pairs that live ABOVE props must be declared before it.
    sOverlayProps props;
    cBGRA  col;    // opaque-black colour, built byte-wise
    sPoint t;      // the props-prologue store-reload temp
    int   *cursor; // overlay slot cursor
    sFlareUV uv;   // the four loop-invariant pairs, in ONE address-taken aggregate

    sPoint *record;  // the 21 flare records at this+0xd8
    int      i;      // loop counter

    // --- the three sub-blocks the array-ctor helper builds (measured: 2 x 8 at +0x00, +0x10, +0x30) ---
    ArrayConstruct(&props.pos, 8, 2, TrivialElementCtor);
    ArrayConstruct(&props.at10, 8, 2, TrivialElementCtor);
    *(int *)&props.pad_20_24[2] = -1;                 // props+0x28 (the colour dword), pre-set early
    *(int *)&props.pad_20_24[3] = 0;                  // props+0x2c
    ArrayConstruct((char *)&props + 0x30, 8, 2, TrivialElementCtor);

    // --- the rest of the props prologue, in the ORDER the OG emits the stores ---
    t.x = 0.0f; t.y = 0.0f;
    props.pos = t;                                    // +0x00 / +0x04
    t.x = 0.0f; t.y = 0.0f;
    props.far_corner = t;                             // +0x08 / +0x0c
    props.at10.x = 0.0f;                              // +0x10
    props.at10.y = 0.0f;                              // +0x14
    t.x = 1.0f; t.y = 1.0f;
    props.at18 = t;                                   // +0x18 / +0x1c
    props.angle40 = 0.0f;                             // +0x40
    props.i44 = 0;                                    // +0x44
    props.d48 = 0;                                    // +0x48
    *(int *)&props.pad_4c_4f = 0;                     // +0x4c
    props.layer = 0;                                  // +0x50

    cObjectList *objList = cObjectList::GetpObjList();   // 0x004a2dd0 (function-static getter)

    static sFlareColourTable colourTable;                // ??_B guard + inlined ctor + atexit(dtor)

    ((cObject *)this)->InitialiseObject();               // base upcall, cObject::InitialiseObject 0x004a2f10

    char *self = (char *)this;
    *(int *)(self + 0x70) = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\big_flare.tga", 0, -1, 1, 1);
    *(int *)(self + 0x74) = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare.tga", 0, -1, 1, 1);
    *(int *)(self + 0x78) = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare2.tga", 0, -1, 1, 1);
    *(int *)(self + 0x7c) = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare3.tga", 0, -1, 1, 1);

    // Loop-invariant partner pairs, initialised once before the loop in the measured order
    // (A, B, colour, C, D).  A/B are the position pairs, C/D the UV pairs.
    uv.a.x = 0.0f; uv.a.y = 0.0f;                            // -> props+0x00 / +0x04
    uv.b.x = 0.0f; uv.b.y = 0.0f;                            // -> props+0x08 / +0x0c
    col.b = 0; col.g = 0; col.r = 0; col.a = 0;
    uv.c.x = 0.0f; uv.c.y = 0.0f;                            // -> props+0x30 / +0x34
    uv.d.x = 1.0f; uv.d.y = 1.0f;                            // -> props+0x38 / +0x3c

    cursor  = (int *)(self + 0x80);                    // overlay slot cursor; +0x100 further on is the colour
    record  = (sPoint *)(self + 0xd8);                 // the 21 flare records
    i       = 0;

    do {
        sPoint sp;
        sp.x = g_flareFade21[i];
        sp.y = g_flareFade21[i];
        *record = sp;                                  // whole 8-byte copy out of the stack temp
        cursor[0x40] = (int)colourTable.e[i].dw;       // the colour slot, reached THROUGH the cursor

        props.pos = uv.a;                                 // +0x00 / +0x04
        props.far_corner = uv.b;                          // +0x08 / +0x0c
        props.colour28 = *(unsigned int *)&col;        // +0x28
        props.d2c = *(int *)(self + 0x70 + g_flareTexSel21[i] * 4);   // +0x2c  this->tex[texsel[i]]
        props.u_min = uv.c.x; props.v_min = uv.c.y;          // +0x30 / +0x34
        props.u_max = uv.d.x; props.v_max = uv.d.y;          // +0x38 / +0x3c
        props.angle40 = 0.0f;                          // +0x40
        props.i44 = 4;                                 // +0x44
        props.d48 = 1;                                 // +0x48

        cOverlay *ov = gOverlayMgr.GetOverlay(props);
        *cursor = (int)ov;
        ov->SetVisibility(0);
        cursor++;
        record++;
    } while (++i < 21);

    // --- the 22nd overlay (slot 21): a mostly-reset props block, i44 = 2 and d2c = -1 ---
    sPoint u;
    cBGRA col2;
    col2.b = 0; col2.g = 0; col2.r = 0; col2.a = 0;
    u.x = 0.0f; u.y = 0.0f; props.pos = u;
    u.x = 1.0f; u.y = 1.0f; props.far_corner = u;
    u.x = 0.0f; u.y = 0.0f;
    props.u_min = u.x; props.v_min = u.y;
    u.x = 1.0f; u.y = 1.0f;
    props.u_max = u.x; props.v_max = u.y;
    props.colour28 = *(unsigned int *)&col2;           // +0x28
    props.d2c = -1;                                    // +0x2c
    props.angle40 = 0.0f;                              // +0x40
    props.i44 = 2;                                     // +0x44
    props.d48 = 0;                                     // +0x48

    cOverlay *ov2 = gOverlayMgr.GetOverlay(props);
    *(int *)(self + 0x80 + i * 4) = (int)ov2;          // slot 21 -- i is STILL 21 here
    ov2->SetVisibility(0);

    *(float *)(self + 0x68)  = 1.0f;                   // fade maximum
    *(int   *)(self + 0x6c)  = 0;                      // current alpha
    *(int   *)(self + 0x1d4) = 0;                      // visible flag
    *(int   *)(self + 0x1d8) = objList->GetNumWorldCameras();   // 0x004ab1c0
}
