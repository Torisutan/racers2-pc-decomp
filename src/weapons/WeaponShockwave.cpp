// Weapon Shockwave.cpp — cWeaponShockwave. PS2 twin Weapon Shockwave.cpp / cWeaponShockwave. Backend base.

#include "WeaponShockwave.h"
#include "Maths.h"    // Vector — the per-vertex position handed to the vertex buffer
#include "Point.h"    // sPoint — the per-vertex texture coordinate pair
// Added 2026-10-20 for cWeaponShockwave::InitialiseObject (0x00489b60): its nine function-local
// statics are String24 and sFileName values (spine value types; the three ctors 0x004a2130 /
// 0x004a2170 / 0x004a2320 live in src/file/FileSupportGeneric.cpp).
#include "String24.h"   // String24 (24 bytes) -- the three SFXName statics + the group name fields
#include "FileName.h"   // sFileName (128 bytes) -- the three .vag path statics
#include "InitSoundEffect.h"  // sInitSoundEffect -- the three 0x118 SFX records (SFXCharge/SFXFire/SFXRumble)
#include "LegoRacer.h"        // cLegoRacer::m_mobile (+0x1e8) -- Render's position chain
#include "GenMobile.h"        // cGeneralMobile : cObject (m_renderObject +0x48)
#include "RenderObject.h"     // cRenderObject::m_position (+0x9c)
#include "PoolConstants.h"    // g_one52f2d0, g_half52f408, g_pt0125_531680, g_30_53156c

// cWeaponShockwave::cWeaponShockwave(sInitLegoWeapon*)  (OG 0x00489ae0, 0x5c bytes; PS2 0x2e5510) — run the
// cLegoWeapon base ctor, then install the sub-effect field/vtable inits (particles @+0x194, ring @+0x5b4),
// the primary + cObject-sub vtables (@+0, @+0x58), and the shock mode flag (@+0x180 = 2). Body-confirmed vs
// the PS2 twin (PC omits the PS2-only +0xb0 store + empty sub-object loop).
cWeaponShockwave::cWeaponShockwave(void *init)
    : cLegoWeapon((sInitLegoWeapon *)init)
{
    // m_particles / m_ring are built by their inline ctors; both derive from cEffectRenderer (PS2 0x2e5510
    // stores __vt__15cEffectRenderer then the derived vtable). The compiler installs every vptr: the hand
    // stores of vtShockwaveMain / vtShockwaveSub58 are gone (08.12.2026). Byte-identical once the sub-object
    // ctors use mem-initialiser lists (fields then vptr, the OG order).
    m_kind = 2;
}

// cWeaponShockwave::UseWeapon()  (OG 0x0048a260, 0x4a bytes) — set the fire state (@+0x184 = 5); if flag bit 3
// @+8 is set, clear it and set bit 25; mark active (@+0x188 = 1); zero the shock counters (@+0x6a4/6a8/6ac);
// then tail-call the sub-object's @+0x6b0 kick (vtable slot 13).
// REIMPLEMENTED NEAR-MATCH 94.4% (all 5 backends), behaviorally exact. Sole residual = a store/load schedule:
// the OG emits `mov [ecx+0x184],5` (state store) before `mov eax,[ecx+8]` (flags load), but MSVC hoists the
// flags load ahead of the store (latency-hiding for the branch) regardless of source order. Not source-controllable.
void cWeaponShockwave::UseWeapon()
{
    state = 5;
    unsigned int sleep = 0;
    if (m_control.sleepRender != sleep) {
        m_control.sleepRender = sleep;
        if (m_control.sleepRender == 0)
            m_objControl |= 0x2000000;
    }
    f188 = 1;
    m_f6a4 = 0;
    m_f6a8 = 0;
    m_shockCount = 0;
    m_sound[0]->StartSound();
}

// cWeaponShockwave::ShockThemCars()  (OG 0x0048a730, 0x64 bytes) — for every car in the car list (@+0x28,
// count @+0x18 of the manager @0x53e3c0) except our own car (@+0x190), invoke its shock handler (vtable slot 32)
// with our shock data (@+0x180); always bump the shock counter @+0x6ac.
// Byte-identical 07.12.2026 as the PS2 0x2e6600 indexed loop over a cached count (the old "invariant SIB"
// residual was the hand-written pointer walk).
void cWeaponShockwave::ShockThemCars()
{
    int count = gpRaceData->m_numRacers;
    for (int i = 0; i < count; i++) {
        cCarShockV *car = (cCarShockV *)gpRaceData->m_racers[i];
        if (car != (cCarShockV *)m_target)
            car->ApplyShock((void *)m_kind, 0, 0);
    }
    m_shockCount++;
}

// cWeaponShockwave::ShutDownObject()  (OG 0x0048a1e0, 0x74 bytes) — run the cLegoWeapon base teardown, stop
// the 3 active sound handles (@+0x6b8/+0x6b4/+0x6b0) via the sound system, free the texture (@+0x5b0), then
// shut down the two embedded sub-objects (@+0x5b4 and @+0x194, each via its vtable slot 4).
void cWeaponShockwave::ShutDownObject()
{
    cLegoWeapon::ShutDownObject();          // cLegoWeapon::ShutDownObject 0x451be0
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->SfxRemoveSound(m_sound[2]);
    ss->SfxRemoveSound(m_sound[1]);
    ss->SfxRemoveSound(m_sound[0]);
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
    ((cLegoWeapon *)this)->cLegoWeapon::DeactivateWeapon();          // cLegoWeapon::DeactivateWeapon 0x00481500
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

// cWeaponShockwave::InitialiseObject()  (OG 0x00489b60, 0x5e4 bytes, 358 instructions;
// PS2 cWeaponShockwave::InitialiseObject() 0x002e55c0 / LR2.MAP:17542 "Weapon Shockwave.cpp".
// The MAP 0x8AC is the PS2 size and is NOT the PC extent -- 0x5e4 is measured from the terminator
// `ret` at 0x0048a143 + 12 NOP pad + the next 16-aligned body at 0x0048a150).
// Sole entry: .rdata vtable vtShockwaveMain 0x00533b08 slot 4.
//
// De-rawed 09.12.2026. The 0x118 SFX "groups" are sInitSoundEffect records (InitSoundEffect.h: the
// slot-13 SfxAddSound argument, PS2 SfxAddSound__18cPS2SoundInterfaceFP16sInitSoundEffectPvUi), the
// three handles are cSoundEffect* from slot 17 SfxGetSound(owner, name) -- the OG pushes the name
// first, then `this` -- and the per-handle quartet is cSoundEffect slots 6/7/2/14 (SetVol, SetPitch,
// SetFlags, StopSound). The TU-local cShockSFXGroup / cShockSoundSystem / cShockSound views are gone.
//
// SHAPE (measured; evidence packet sections 4/5/6/10):
//  (1) `sub esp,18h / push ebp / mov ebp,ecx` -- this in EBP, NO frame pointer; the one 24-byte
//      local is the String24("Empty") temp, reused by all three record ctors.
//  (2) The entry guard jumps PAST the three pushes and lands PAST the three pops -- ONE if-block.
//  (3) Nine function-local statics; MSVC 6 packs their one-time flags as bits (PS2: nine `init$` rows).
//  (4) The ring's Initialise is dispatched through its vtable (slot 0), so it is called through a
//      pointer (VC6 binds a call on a member object directly) -- as ShutDownObject does.
void cWeaponShockwave::InitialiseObject()
{
    if ((m_objControl & 0x800000) == 0) {
        cShockwaveRing *ring = &m_ring;
        ring->Initialise();

        int tex = gpRenderer->LoadTexture(
            "game data\\arctic\\textures\\snowflakes\\snowflake2.tga", 0, -1, 1, 1);
        m_texture = tex;
        m_particles.m_texture = tex;

        cSoundInterface *sound = cSoundInterface::GetSoundSystem(1);

        static String24 SFXName1("SWCharge");
        static String24 SFXName2("SWFire");
        static String24 SFXName3("SWRumble");
        static sFileName SFXFile1("Game Data\\sounds\\weapons\\swcharge.vag");
        static sFileName SFXFile2("Game Data\\sounds\\weapons\\swfire.vag");
        static sFileName SFXFile3("Game Data\\sounds\\weapons\\swrumble.vag");
        static sInitSoundEffect SFXCharge(SFXName1, SFXFile1, m_objName, 1);
        static sInitSoundEffect SFXFire(SFXName2, SFXFile2, m_objName, 1);
        static sInitSoundEffect SFXRumble(SFXName3, SFXFile3, m_objName, 1);

        sound->SfxAddSound(&SFXCharge, this, 0);
        sound->SfxAddSound(&SFXFire, this, 0);
        sound->SfxAddSound(&SFXRumble, this, 0);
        m_sound[0] = sound->SfxGetSound(this, &SFXName1);
        m_sound[1] = sound->SfxGetSound(this, &SFXName2);
        m_sound[2] = sound->SfxGetSound(this, &SFXName3);

        m_sound[0]->SetVol(1.0f, 1.0f);
        m_sound[0]->SetPitch(1.0f);
        m_sound[0]->SetFlags(0x140);
        m_sound[0]->StopSound();
        m_sound[1]->SetVol(1.0f, 1.0f);
        m_sound[1]->SetPitch(1.0f);
        m_sound[1]->SetFlags(0x140);
        m_sound[1]->StopSound();
        m_sound[2]->SetVol(1.0f, 1.0f);
        m_sound[2]->SetPitch(1.0f);
        m_sound[2]->SetFlags(0x140);
        m_sound[2]->StopSound();
    }

    cLegoWeapon::InitialiseObject();

    // Two flag read-modify-write blocks; the bit-3 block carries the never-taken 0x02000000 re-test arm
    // (the same redundant construct DeactivateWeapon byte-matches).
    unsigned int *pf = &m_objControl;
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

    m_shockCount = 0;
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

// cWeaponShockwave::Render()  (OG 0x0048a650, 0xdf = 65 insns; PS2 Render__16cWeaponShockwaveFv 0x2e64d0).
// De-rawed 09.12.2026: the three callees are PS2-named -- CalculateRingColour(float) 0x0048ada0 (ret 4,
// result in st(0)), cShockwaveRing::Render(float,float,float,int,const Vector&) 0x0048ad00 (ret 0x14) and
// cShockwaveParticles::Render(Vector&) 0x0048b2e0. The six pushes the old 3+3-arg views split are 1 + 5:
// &top, m_ringPhase[i], [radius -> CalculateRingColour], colour, height, m_ringRadius[i].
// The source position is the racer's vehicle render object: m_target->m_mobile->m_renderObject->m_position
// (+0x190 -> +0x1e8 -> +0x48 -> +0x9c).
//  - Both guards exit through `pop edi / add esp,32 / ret` (ebx/ebp/esi shrink-wrapped into the body).
//  - The pool constants are the shared .rdata floats (PoolConstants.h), read separately each time.
void cWeaponShockwave::Render()
{
    if (state != 5)
        return;
    if (f188 == 1)
        return;

    Vector pos = m_target->m_mobile->m_renderObject->m_position;
    Vector top = pos;
    top.y += g_one52f2d0;

    for (int i = 0; i < 6; i++) {
        float radius = m_ringRadius[i];
        float height = ((radius * g_pt0125_531680) * g_half52f408 + g_half52f408) * g_30_53156c;
        m_ring.Render(m_ringRadius[i], height, CalculateRingColour(radius), m_ringPhase[i], top);
    }

    m_particles.Render(pos);
}
