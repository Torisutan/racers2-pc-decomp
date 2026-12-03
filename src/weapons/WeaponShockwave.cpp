// Weapon Shockwave.cpp — cWeaponShockwave. PS2 twin Weapon Shockwave.cpp / cWeaponShockwave. Backend base.

#include "WeaponShockwave.h"
#include "Maths.h"    // Vector — the per-vertex position handed to the vertex buffer
#include "Point.h"    // sPoint — the per-vertex texture coordinate pair
// Added 2026-10-20 for cWeaponShockwave::InitialiseObject (0x00489b60): its nine function-local
// statics are String24 and sFileName values (spine value types; the three ctors 0x004a2130 /
// 0x004a2170 / 0x004a2320 live in src/file/FileSupportGeneric.cpp).
#include "String24.h"   // String24 (24 bytes) -- the three SFXName statics + the group name fields
#include "FileName.h"   // sFileName (128 bytes) -- the three .vag path statics

// cWeaponShockwave::cWeaponShockwave(sInitLegoWeapon*)  (OG 0x00489ae0, 0x5c bytes; PS2 0x2e5510) — run the
// cLegoWeapon base ctor, then install the sub-effect field/vtable inits (particles @+0x194, ring @+0x5b4),
// the primary + cObject-sub vtables (@+0, @+0x58), and the shock mode flag (@+0x180 = 2). Body-confirmed vs
// the PS2 twin (PC omits the PS2-only +0xb0 store + empty sub-object loop).
cWeaponShockwave::cWeaponShockwave(void *init)
    : cLegoWeapon((sInitLegoWeapon *)init)
{
    // m_particles / m_ring are built by their inline ctors (field stores + vptr) -- 03.12.2026.
    char *b = (char *)this;
    *(int **)b = &vtShockwaveMain;
    *(int **)(b + 0x58) = &vtShockwaveSub58;
    *(int *)(b + 0x180) = 2;
}

// cWeaponShockwave::UseWeapon()  (OG 0x0048a260, 0x4a bytes) — set the fire state (@+0x184 = 5); if flag bit 3
// @+8 is set, clear it and set bit 25; mark active (@+0x188 = 1); zero the shock counters (@+0x6a4/6a8/6ac);
// then tail-call the sub-object's @+0x6b0 kick (vtable slot 13).
// REIMPLEMENTED NEAR-MATCH 94.4% (all 5 backends), behaviorally exact. Sole residual = a store/load schedule:
// the OG emits `mov [ecx+0x184],5` (state store) before `mov eax,[ecx+8]` (flags load), but MSVC hoists the
// flags load ahead of the store (latency-hiding for the branch) regardless of source order. Not source-controllable.
void cWeaponShockwave::UseWeapon()
{
    char *base = (char *)this;
    *(int *)(base + 0x184) = 5;
    unsigned int flags;
    if ((flags = *(unsigned int *)(base + 8)) & 8) {
        flags &= ~8;
        *(unsigned int *)(base + 8) = flags;
        if ((flags & 8) == 0) {
            flags |= 0x2000000;
            *(unsigned int *)(base + 8) = flags;
        }
    }
    *(int *)(base + 0x188) = 1;
    *(int *)(base + 0x6a4) = 0;
    *(int *)(base + 0x6a8) = 0;
    *(int *)(base + 0x6ac) = 0;
    ((cSub13V *)*(void **)(base + 0x6b0))->Slot13();
}

// cWeaponShockwave::ShockThemCars()  (OG 0x0048a730, 0x64 bytes) — for every car in the car list (@+0x28,
// count @+0x18 of the manager @0x53e3c0) except our own car (@+0x190), invoke its shock handler (vtable slot 32)
// with our shock data (@+0x180); always bump the shock counter @+0x6ac.
// REIMPLEMENTED NEAR-MATCH 94.4% (base), behaviorally exact. Two invariant residuals (instruction-selection, not
// source-controllable across shapes): the count-copy `mov ebx,eax` schedules one slot off, and the car-array
// load picks the SIB base/index the other way (`[ecx+edi]` vs OG `[edi+ecx]` — MSVC's array-base choice). No golden.
void cWeaponShockwave::ShockThemCars()
{
    if (gpRaceData->m_numRacers > 0) {
        int count = gpRaceData->m_numRacers;
        cLegoRacer **p = gpRaceData->m_racers;
        do {
            cCarShockV *car = (cCarShockV *)*p;
            if (car != *(cCarShockV **)((char *)this + 0x190))
                car->ApplyShock(*(void **)((char *)this + 0x180), 0, 0);
            p++;
            count--;
        } while (count != 0);
    }
    (*(int *)((char *)this + 0x6ac))++;
}

// cWeaponShockwave::ShutDownObject()  (OG 0x0048a1e0, 0x74 bytes) — run the cLegoWeapon base teardown, stop
// the 3 active sound handles (@+0x6b8/+0x6b4/+0x6b0) via the sound system, free the texture (@+0x5b0), then
// shut down the two embedded sub-objects (@+0x5b4 and @+0x194, each via its vtable slot 4).
void cWeaponShockwave::ShutDownObject()
{
    ((cLegoWeapon *)this)->ShutDownObject();          // cLegoWeapon::ShutDownObject 0x451be0
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->StopSound(m_sound[2]);
    ss->StopSound(m_sound[1]);
    ss->StopSound(m_sound[0]);
    gpRenderer->UnloadTexture(m_texture, 1);
    // Both sub-effects are shut down through their VTABLE (`call [reg+0x10]`), so the source called
    // them through a pointer, not on the member object (VC6 binds a call on an object directly).
    cShockwaveRing *ring = &m_ring;
    ring->Shutdown();
    cShockwaveParticles *parts = &m_particles;
    parts->Shutdown();
}

// cWeaponShockwave::DeactivateWeapon()  (OG 0x0048a2b0, 0x39 bytes, ends 0x0048a2e9 then SEVEN `90`;
// PS2 DeactivateWeapon__16cWeaponShockwaveFv @0x002e5fc0) -- set the @+8 shutdown bit, run the cLegoWeapon
// base deactivate, then stop the particle sub-object @+0x194 through its vtable slot 4.
//
// THE FLAG BLOCK IS THE SAME REDUNDANT CONSTRUCT src/builder/BuilderCommon.cpp:cCarDisplay::DestroyCar
// already byte-matches, and it is written literally for the same reason: the OG emits
// `or al,8` / `test al,8` / `mov [esi+8],eax` / `jnz` / `or eax,0x2000000` / `mov [esi+8],eax` -- the flag is
// written and IMMEDIATELY RE-TESTED, with a second flag set on a branch that can never be taken. The inner
// test keeps its redundant mask (`mov ecx,eax` / `and ecx,8` / `cmp cl,8`), and the set
// `(*f & 0xfffffff7) | 8` folds to a bare `or al,8` because the mask is the exact complement.
//
// `mov ecx,esi` before the base call is the qualified cLegoWeapon::DeactivateWeapon (0x00481500). The final
// dispatch takes `lea ecx,[esi+0x194]` with the vtable read from `[esi+0x194]` itself -- an EMBEDDED
// sub-object, which is exactly the cSubShutdownV view ShutDownObject already uses at this offset.
void cWeaponShockwave::DeactivateWeapon()
{
    unsigned int *f = &m_objControl;                     // cObject +0x08 control word
    if ((*f & 8) != 8) {
        *f = (*f & 0xfffffff7) | 8;
        if ((*f & 8) == 0)
            *f = *f | 0x2000000;
    }
    ((cLegoWeapon *)this)->DeactivateWeapon();          // cLegoWeapon::DeactivateWeapon 0x00481500
    cShockwaveParticles *parts = &m_particles;
    parts->Shutdown();
}

// cShockwaveParticles::Shutdown()  (OG 0x0048b440, 0x50 bytes) — hand every live particle (array @+4, live
// count @+0x3ec) back to gParticleManager and null its slot, then clear the count. The count is re-read each
// iteration (the free call may alias it).
void cShockwaveParticles::Shutdown()
{
    int i = 0;
    if (i < m_numParticles) {
        cParticle **p = m_particles;
        do {
            gParticleManager.FreeParticle(*p);
            *p = 0;
            i++;
            p++;
        } while (i < m_numParticles);
    }
    m_numParticles = 0;
}

// cShockwaveRing::Update()  (OG 0x0048aa00, 0xd bytes) — reset the ring's per-frame counter @+0x10 and report
// still-alive (return 1). PS2 twin Update__14cShockwaveRing (identical).
int cShockwaveRing::Update()
{
    m_counter = 0;
    return 1;
}

// cShockwaveRing::Shutdown()  (OG 0x0048ab40, 0x3e bytes) — delete the ring's render group (@+4), then free
// its texture (@+8) and material (@+0xc) through the renderer.
void cShockwaveRing::Shutdown()
{
    cRenderGroup *rg = m_renderGroup;
    if (rg)
        delete rg;                                  // dtor 0x4a7cc0 + operator delete
    gpRenderer->UnloadTexture(m_texture, 1);
    gpRenderer->UnloadMaterial(m_material);
}

// cWeaponShockwave::GetObjectSize()  (OG 0x00489b40; PS2 cWeaponShockwave::GetObjectSize) -- the object size.
int cWeaponShockwave::GetObjectSize()
{
    return 0x6bc;
}

// cWeaponShockwave::GetTotalWeaponEffectTime()  (OG 0x00489b50; PS2 cWeaponShockwave::GetTotalWeaponEffectTime) -- sum of the effect-time
// components (2 static floats). Names from SLES; addresses are relocs (masked).
float cWeaponShockwave::GetTotalWeaponEffectTime()
{
    return m_ShockBuildTime + m_ShockFireTime;
}

// ---------------------------------------------------------------------------
// TU-local views for cWeaponShockwave::InitialiseObject (OG 0x00489b60). They stay in the .cpp on
// purpose: NEITHER oracle names the 0x118 group type or the sound-system / handle slots, so they
// must not enter include/. Measurement: docs/evidence/weapons/
// implementation-00489b60-WeaponShockwaveInitialiseObject-ev489b60-1-2026-10-20.md sections 6 + 7.
// The in-repo precedent for this exact trio of views is src/weapons/WeaponNemesis.cpp.
// ---------------------------------------------------------------------------

// The 0x118-byte SFX "group" static. ORACLE-BACKED SIZE: LR2.MAP .bss rows 23998-24000 give
// SFXCharge$1754 / SFXFire$1757 / SFXRumble$1760 at 0x118 each, and this body writes exactly that
// extent (first store +0, last store +0x114, next static at +0x118). FIELD names are [inferred]:
// no oracle names the type; they are field-for-field the sibling's cNemesisSFXGroup.
struct cShockSFXGroup {
    String24 racerName;       // +0x00  <- bitwise copy of the owner name (@+0x10)
    String24 sfxName;         // +0x18  <- bitwise copy of the SFX-name static
    sFileName sfxFile;        // +0x30  <- bitwise copy of the .vag path static
    String24 altName;         // +0xB0  default-ctor'd, THEN assigned String24("Empty")
    float fC8, fCC, fD0;      // +0xC8  = 1.0f, 1.0f, 1.0f
    int iD4;                  // +0xD4  = 0
    int iD8, iDC;             // +0xD8  = 1, 1
    int iE0;                  // +0xE0  = 5
    float fE4;                // +0xE4  = 30.0f
    float fE8;                // +0xE8  = 150.0f
    int zeroEC[11];           // +0xEC .. +0x114 = 0

    // Inline so VC6 auto-inlines it at all three guard sites -- the image shows NO call to a group
    // ctor anywhere in the body. altName is deliberately NOT in the mem-init list: the OG
    // default-constructs it (call 0x004a2170 with ECX = group+0xB0) BEFORE the constant stores.
    cShockSFXGroup(const String24 &name, const String24 &sfx, const sFileName &file)
        : racerName(name), sfxName(sfx), sfxFile(file)
    {
        iD8 = 1;
        iDC = 1;
        fC8 = 1.0f;
        fCC = 1.0f;
        fD0 = 1.0f;
        iD4 = 0;
        iE0 = 5;
        fE4 = 30.0f;
        fE8 = 150.0f;
        zeroEC[0] = 0;  zeroEC[1] = 0;  zeroEC[2] = 0;  zeroEC[3] = 0;  zeroEC[4] = 0;
        zeroEC[5] = 0;  zeroEC[6] = 0;  zeroEC[7] = 0;  zeroEC[8] = 0;  zeroEC[9] = 0;
        zeroEC[10] = 0;
        altName = String24("Empty");
    }
};

// The sound SYSTEM, seen through the two slots this body vcalls. Same singleton as the spine
// cSoundInterface (getter 0x004af2f0); the repo convention for extra slots of that object is a
// per-TU view struct, so include/SoundInterface.h (which pins only slots 7/15/16/24) stays out of
// it. The two slot names are [inferred] positionals -- evidence gap G-SLOTNAMES.
struct cShockSoundSystem {
    virtual void vp00(); virtual void vp01(); virtual void vp02(); virtual void vp03();
    virtual void vp04(); virtual void vp05(); virtual void vp06(); virtual void vp07();
    virtual void vp08(); virtual void vp09(); virtual void vp10(); virtual void vp11();
    virtual void vp12();
    virtual void fn34(cShockSFXGroup *group, cWeaponShockwave *w, int flags);  // +0x34, result DISCARDED
    virtual void vp14(); virtual void vp15(); virtual void vp16();
    virtual int  fn44(String24 *name, cWeaponShockwave *w);                    // +0x44, returns the handle
};

// The three sound HANDLE objects stored at +0x6b0 / +0x6b4 / +0x6b8. Arity is from the PUSH COUNT at
// each site (evidence section 7). The slot set +0x08 / +0x18 / +0x1c / +0x38 is exactly the
// sibling's cNemesisSound, which is the in-repo precedent for [inferred] on this type.
struct cShockSound {
    virtual void vp00(); virtual void vp01();
    virtual void fn08(int ms);            // +0x08  = 0x140 for all three handles (measured)
    virtual void vp03(); virtual void vp04(); virtual void vp05();
    virtual void fn18(float a, float b);  // +0x18  = 1.0f, 1.0f
    virtual void fn1c(float a);           // +0x1c  = 1.0f
    virtual void vp08(); virtual void vp09(); virtual void vp10(); virtual void vp11();
    virtual void vp12(); virtual void vp13();
    virtual void fn38();                  // +0x38  no args
};

// VCALL view of the ring sub-object @+0x5b4. Only SLOT 0 is dispatched here; vtable 0x00533b70
// slot 0 = 0x0048a7a0 = cShockwaveRing::Initialise() (LR2.MAP:17550; the 2026-10-18 shok1 packet
// settled slot0 <-> PS2 word 2 for this table). The flat cShockwaveRing in the header is the
// DIRECT-CALL view the other bodies of this TU use, so a separate one-slot view is required.
struct cShockwaveRingSlot0V { virtual void Initialise(); };

#define SHOCK_FIELD(type, off) (*(type *)((char *)this + (off)))

// cWeaponShockwave::InitialiseObject()  (OG 0x00489b60, 0x5e4 bytes, 358 instructions;
// PS2 cWeaponShockwave::InitialiseObject() 0x002e55c0 / LR2.MAP:17542 "Weapon Shockwave.cpp".
// The MAP 0x8AC is the PS2 size and is NOT the PC extent -- 0x5e4 is measured from the terminator
// `ret` at 0x0048a143 + 12 NOP pad + the next 16-aligned body at 0x0048a150).
// Sole entry: .rdata vtable vtShockwaveMain 0x00533b08 slot 4 (the pointer dword at 0x00533b18 is
// the ONLY occurrence of 0x00489b60 image-wide -- there is no direct call site anywhere in .text).
//
// SHAPE (all measured; evidence packet sections 4/5/6/10):
//  (1) `sub esp,18h / push ebp / mov ebp,ecx` -- this in EBP, NO frame pointer; the one 24-byte
//      local is the String24("Empty") temp at [esp+14h], reused by all three group blocks.
//      Epilogue `pop edi / pop esi / pop ebx / ... / pop ebp / add esp,18h / ret`.
//  (2) The entry guard `test [ebp+8],800000h / jne 0048a0fe` jumps PAST the three pushes and lands
//      PAST the three pops, so both paths are balanced -- ONE if-block, not two.
//  (3) Nine function-local statics. MSVC 6 packs their one-time flags as BITS of two bytes
//      (0x575d08 bits 1..0x80, then 0x575ec8 bit 1); PS2 keeps one byte per object (nine .sbss
//      `init$` rows) -- a normal PC/PS2 codegen difference, and the COUNT agrees at nine.
//  (4) EVERY constant is an INLINE literal -- there is no .rdata pool load in this body at all.
//  (5) NO FPU instruction executes: floats move as raw dwords (push 3F800000h /
//      mov [g],3F800000h), so no __ftol and no fld/fistp lever is needed here (unlike the twin).
void cWeaponShockwave::InitialiseObject()
{
    if ((SHOCK_FIELD(unsigned int, 8) & 0x800000) == 0) {
        // 1. The embedded ring sub-object, vtable slot 0.
        ((cShockwaveRingSlot0V *)((char *)this + 0x5b4))->Initialise();

        // 2. One texture, stored TWICE (+0x5b0 and +0x584; both already attested by this TU ctor).
        int tex = gpRenderer->LoadTexture(
            "game data\\arctic\\textures\\snowflakes\\snowflake2.tga", 0, -1, 1, 1);
        SHOCK_FIELD(int, 0x5b0) = tex;
        SHOCK_FIELD(int, 0x584) = tex;

        // 3. The sound system, kept live across the whole guarded block.
        cShockSoundSystem *sound =
            (cShockSoundSystem *)cSoundInterface::GetSoundSystem(1);

        // 4. Nine once-only statics, in guard-bit order (1,2,4,8,0x10,0x20,0x40,0x80, then the next
        //    guard bytes bit 1). The group ctors three members are BITWISE copies of the statics,
        //    which is why the image shows twelve `rep movsd` and no call to a group ctor.
        static String24 SFXName1("SWCharge");
        static String24 SFXName2("SWFire");
        static String24 SFXName3("SWRumble");
        static sFileName SFXFile1("Game Data\\sounds\\weapons\\swcharge.vag");
        static sFileName SFXFile2("Game Data\\sounds\\weapons\\swfire.vag");
        static sFileName SFXFile3("Game Data\\sounds\\weapons\\swrumble.vag");
        static cShockSFXGroup SFXCharge(SHOCK_FIELD(String24, 0x10), SFXName1, SFXFile1);
        static cShockSFXGroup SFXFire(SHOCK_FIELD(String24, 0x10), SFXName2, SFXFile2);
        static cShockSFXGroup SFXRumble(SHOCK_FIELD(String24, 0x10), SFXName3, SFXFile3);

        // 5. Register each group with the sound system (result discarded), then take the handles.
        sound->fn34(&SFXCharge, this, 0);
        sound->fn34(&SFXFire, this, 0);
        sound->fn34(&SFXRumble, this, 0);
        SHOCK_FIELD(int, 0x6b0) = sound->fn44(&SFXName1, this);
        SHOCK_FIELD(int, 0x6b4) = sound->fn44(&SFXName2, this);
        SHOCK_FIELD(int, 0x6b8) = sound->fn44(&SFXName3, this);

        // 6. Per-handle quartet; every call RE-LOADS the handle (the image reloads before each vcall).
        (*(cShockSound **)((char *)this + 0x6b0))->fn18(1.0f, 1.0f);
        (*(cShockSound **)((char *)this + 0x6b0))->fn1c(1.0f);
        (*(cShockSound **)((char *)this + 0x6b0))->fn08(0x140);
        (*(cShockSound **)((char *)this + 0x6b0))->fn38();
        (*(cShockSound **)((char *)this + 0x6b4))->fn18(1.0f, 1.0f);
        (*(cShockSound **)((char *)this + 0x6b4))->fn1c(1.0f);
        (*(cShockSound **)((char *)this + 0x6b4))->fn08(0x140);
        (*(cShockSound **)((char *)this + 0x6b4))->fn38();
        (*(cShockSound **)((char *)this + 0x6b8))->fn18(1.0f, 1.0f);
        (*(cShockSound **)((char *)this + 0x6b8))->fn1c(1.0f);
        (*(cShockSound **)((char *)this + 0x6b8))->fn08(0x140);
        (*(cShockSound **)((char *)this + 0x6b8))->fn38();
    }

    // 7. The base-class initialiser runs on BOTH paths (qualified call, ECX = this).
    cLegoWeapon::InitialiseObject();

    // 8. Two flag read-modify-write blocks. The bit-3 block carries the never-taken 0x02000000
    //    re-test arm -- the same redundant construct this TU DeactivateWeapon already byte-matches,
    //    so it is written LITERALLY (write the flag, then re-test the value just written). The bit-2
    //    block is the same reload/and/cmp/or/store shape without the arm.
    unsigned int *pf = (unsigned int *)((char *)this + 8);
    unsigned int f = *pf;
    if ((f & 8) != 8) {
        f |= 8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
    f = *pf;
    if ((f & 4) != 4) {
        f |= 4;
        *pf = f;
    }

    // 9. Zero the shock counter (the same dword ShockThemCars bumps).
    SHOCK_FIELD(int, 0x6ac) = 0;
}

// ---------------------------------------------------------------------------------------------------
// The global sine lookup table. NEW TO THIS TREE — nothing in include/ or src/ referenced these three
// addresses before. InitSineTable is __cdecl (the call site pushes both args and does `add esp,8`).
extern "C" void InitSineTable(float *table, int count);   // 0x004a5e10 (PS2 InitSineTable__FPfi)
extern float g_sineTable[];                               // 0x00578cc0, 0x100 floats (PS2 `Lut` @0x484f70)
extern int   g_sineTableInit;                             // 0x005790c0 one-shot guard (PS2 iGpffff9a58)

// The lazy-init guard is emitted INLINE at every use, so it is written as an inline function here. It
// will reappear verbatim in any other trig-using function and is worth recognising on sight.
inline float SineLut(int i)
{
    if (g_sineTableInit == 0) {
        InitSineTable(g_sineTable, 0x100);
        g_sineTableInit = 1;
    }
    return g_sineTable[i];
}

// cVertexBuffer — TU-local view of the engine's vertex-buffer interface. Only the six dispatched slots
// are named; everything else is padding to hold the slot numbers. Slot numbers are offset/4 taken from
// the listing: 0x04->1, 0x08->2, 0x1c->7, 0x4c->19, 0x50->20, 0x78->30, 0x90->36.
struct cVertexBuffer {
    virtual void s0();
    virtual int  Lock(int, int, int, int);        // slot 1  — returns 1 on success
    virtual void Unlock(int);                     // slot 2
    virtual void s3(); virtual void s4(); virtual void s5(); virtual void s6();
    virtual void Begin(int mode);                 // slot 7  — also called with 0 on the way out
    virtual void s8();  virtual void s9();  virtual void s10(); virtual void s11();
    virtual void s12(); virtual void s13(); virtual void s14(); virtual void s15();
    virtual void s16(); virtual void s17(); virtual void s18();
    virtual void Reset(int);                      // slot 19
    virtual void EmitVertex();                    // slot 20
    virtual void s21(); virtual void s22(); virtual void s23(); virtual void s24();
    virtual void s25(); virtual void s26(); virtual void s27(); virtual void s28();
    virtual void s29();
    virtual void SetPosition(const Vector &p);    // slot 30
    virtual void s31(); virtual void s32(); virtual void s33(); virtual void s34();
    virtual void s35();
    virtual void SetTexCoord(int stage, const sPoint &uv);   // slot 36
};

// cShockwaveRing::FillRingVertexBuffer(vb, radius, height, mode, phase)  (OG 0x0048ab80, 0x175;
// PS2 0x2e6af0) — fill the shockwave ring's geometry: 0x21 segments around the ring, 3 vertices each.
//
// SIZE 0x175 CONFIRMED: `ret 0x14` at 0x0048acf2, eleven `90` bytes, next function at 0x0048ad00.
// **`ret 0x14` IS the argument count** — 20 bytes = five dwords, with `this` in ECX.
//
// DEAD `this`, NOT A STATIC. The call site at 0x0048a97c does `mov ecx,esi` immediately before the
// CALL, so `this` really is passed; the body simply never reads it. Declared as a normal member.
//
// FRAME 0x18 = SIX FLOATS, fully accounted for: step, uv.x, uv.y, pos.x, pos.y, pos.z (low to high).
// The running vertical position `y` did NOT get a frame slot — VC6 parked it in the (now dead) arg5
// stack slot at orig+0x14, because `phase` had already been copied into EBX.
//
// `height` IS ASSIGNED THROUGH: the opening `fst [esp+0x30]` writes height*0.5f back into arg3's OWN
// slot, so the parameter is reused as the local. Written as a plain assignment to the parameter.
//
// `fadd st0,st0` IS A DOUBLING — `height + height`, never `height * 2.0f` (the 14c/14l lever).
//
// THE SECOND LAZY-INIT BLOCK IS UNREACHABLE AND IS WRITTEN OUT ANYWAY. Both guard tests compile to
// `test eax,eax` against the SAME register: if the first test found the guard clear, the first block
// sets EAX to 1, so the second test can never fire. VC6 emitted it because the source has the inline
// guard twice. Note the two blocks differ in codegen — the first stores the guard from EAX
// (`mov eax,1; mov [guard],eax`), the second as an immediate (`mov [guard],1`).
//
// `radius` is re-read from its parameter slot at both use sites rather than cached (Rule 6: the
// per-site choice is the OG's, not a family default).
void cShockwaveRing::FillRingVertexBuffer(cVertexBuffer *vb, float radius, float height, int mode, int phase)
{
    Vector pos;
    sPoint uv;

    height = height * 0.5f;
    float step = -((height + height) * 0.5f);
    phase = phase & 0xff;

    vb->Begin(mode);
    if (vb->Lock(0, 0, 1, 0) == 1) {
        vb->Reset(0);
        uv.x = 0.0f;
        int i = 0x21;
        do {
            pos.x = SineLut(phase) * radius;
            int ci = phase + 0x40;
            if (ci > 0xff)
                ci = ci - 0x100;
            pos.z = SineLut(ci) * radius;
            uv.y = 0.0f;
            int j = 3;
            float y = height;
            do {
                pos.y = y;
                vb->SetPosition(pos);
                vb->SetTexCoord(0, uv);
                vb->EmitVertex();
                y = y + step;
                uv.y = uv.y + 0.5f;
            } while (--j);
            uv.x = uv.x + 0.25f;
            phase = (phase + 8) & 0xff;
        } while (--i);
        vb->Unlock(1);
    }
    vb->Begin(0);
}

// The three callees of cWeaponShockwave::Render, all genuinely UNROWED (checked by whatis AND by
// grepping src/ and include/). They keep the Helper<addr> convention rather than invented names.
struct sShockwaveOwnerView {                                     // receiver = `this`
    float Helper48ada0(int a, int b, const Vector *v);           // 0x0048ada0, returns a float in st(0)
};
struct sShockwaveRingView {                                      // receiver = the ring @+0x5b4
    void Helper48ad00(int a, int b, float f);                    // 0x0048ad00
};
struct sShockwaveParticlesView {                                 // receiver = the particles @+0x194
    void Helper48b2e0(const Vector *v);                          // 0x0048b2e0
};

// The four .rdata constants the segment height uses. EXTERNS, not literals: the OG reads each one
// separately, and literals would let MSVC fold `*0.5 + 0.5` and `*0.0125` together (the 28c/28u lever).
extern float g_one52f2d0;      // 0x0052f2d0 (= 1.0f)
extern float g_pt0125_531680;        // 0x00531680 (= 0.0125f)
extern float g_half52f408;     // 0x0052f408 (= 0.5f)
extern float g_30_53156c;        // 0x0053156c (= 30.0f)

// cWeaponShockwave::Render()  (OG 0x0048a650, 0xdf = 65 insns, no padding -- the row's size was flagged
// UNVERIFIED by the 28i sweep and is CONFIRMED here by byte accounting).
// Owner "Weapon Shockwave.cpp", read from the row.
//
// SHAPES PINNED FROM --dump-og:
//  (1) THE GUARD IMMEDIATES ARE imm8, NOT imm32 -- the `cmp` is the 7-byte `83 /7 ib` form, so the
//      values sit in the LAST byte. **They read 5 and 1, and this TU's own UseWeapon comment
//      independently documents `+0x184 = 5` (fire state) and `+0x188 = 1` (active)** -- two sources
//      agreeing, rather than one guess.
//  (2) BOTH GUARDS EXIT THROUGH `pop edi / add esp,32 / ret`, skipping the ebx/ebp/esi pops: those
//      three registers are SHRINK-WRAPPED into the body and never pushed on the guard paths (28o).
//  (3) TWO WHOLE-VECTOR COPIES of the same source, the second with its Y raised by 1.0f -- the
//      27v/28l/28t whole-struct-assignment lever twice over, the integer stores and float reload
//      being the 28c/28e int-register route.
//  (4) A DOWN-COUNTING 6-iteration loop (`mov ebx,6` / `dec ebx` / `jnz`) walking a 4-byte stride
//      cursor at +0x670, with the ring at +0x5b4 and the particles at +0x194 -- the latter two both
//      already documented by this TU's ctor comment.
//  (5) 0x0048ada0 RETURNS A FLOAT: its result is `fstp`-ed into a stack slot reserved by a bare
//      `push` and then passed on to the ring call.
void cWeaponShockwave::Render()
{
    if (*(int *)((char *)this + 0x184) != 5)
        return;
    if (*(int *)((char *)this + 0x188) == 1)
        return;

    const Vector *src =
        (const Vector *)(*(char **)(*(char **)(*(char **)((char *)this + 0x190) + 0x1e8) + 0x48) + 156);

    Vector a = *src;
    Vector b = *src;
    b.y = a.y + g_one52f2d0;

    int *cur = (int *)((char *)this + 0x670);
    int  n   = 6;
    do {
        a.z = ((*(float *)cur * g_pt0125_531680) * g_half52f408 + g_half52f408) * g_30_53156c;
        float f = ((sShockwaveOwnerView *)this)->Helper48ada0(cur[0], cur[6], &b);
        ((sShockwaveRingView *)((char *)this + 0x5b4))->Helper48ad00(cur[0], *(int *)&a.z, f);
        cur++;
    } while (--n);

    ((sShockwaveParticlesView *)((char *)this + 0x194))->Helper48b2e0(&a);
}
