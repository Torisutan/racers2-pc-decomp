// Weapon Shockwave.cpp — cWeaponShockwave. PS2 twin Weapon Shockwave.cpp / cWeaponShockwave. Stringless cLegoWeapon subclass anchored by GetObjectSize
// = `mov eax,0x6bc; ret` (unique @0x00489b40). See [[legoweapons-subsystem]].

#ifndef WEAPONSHOCKWAVE_H
#define WEAPONSHOCKWAVE_H

#include "Renderer.h"                 // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)
#include "SoundInterface.h"           // cSoundInterface::GetSoundSystem + StopSound (slot 15)
#include "RenderGroup.h"              // cRenderGroup spine (the ring's render group @+4; dtor 0x4a7cc0)
#include "Particles.h"                // gParticleManager (0x67a318) + cParticleManager::FreeParticle (0x4bd590)
extern cRenderer *gpRenderer;          // 0x00549dfc
void operator delete(void *p);        // 0x004a41b0

// cLegoWeapon base — only the non-virtual ShutDownObject teardown is needed (called qualified, direct reloc).
#include "LegoWeapon.h"   // cLegoWeapon base -- ShutDownObject 0x00451be0 (was a local cWeaponBaseSD view)   // cLegoWeapon::ShutDownObject 0x00451be0 (declared-only)
// The cLegoWeapon base ctor (0x004813c0), run first by the cWeaponShockwave ctor, now comes from
// LegoWeapon.h above. It used to be a local view -- `struct cLegoWeaponCtorV { void Ctor(void *); }` --
// which spelled a constructor as a plain method and so minted a second mangled name for it (Weapon
// Slizer.cpp had its own twin view). Collapsed 2026-07-30 by making cWeaponShockwave the cLegoWeapon
// subclass it actually is, so the base ctor is reached from the mem-init list.
//   The first attempt used placement new on `this` instead, to avoid disturbing the flat this-offset
// model below. That FAILED: VC6 null-checks the placement-new result before calling the ctor, adding a
// `test esi,esi / jz` the OG does not have (52.9% vs the recorded 94.4% baseline). An earlier phase had
// concluded placement new emits no null check -- it does; those sites only matched because their OG
// really had a null guard, which their source spelled out explicitly. Deriving emits the bare
// `call cLegoWeapon::cLegoWeapon` the OG uses. Offsets are unaffected: every member access here is a
// `(char *)this + k` cast, and cLegoWeapon is a single non-virtual base at offset 0.
extern int vtShockwaveMain;        // 0x00533b08 (primary vtable @+0)
extern int vtShockwaveSub58;       // 0x00533ab8 (cObject sub-vtable @+0x58)
extern int vtShockwaveParticles;   // 0x00533b84 (cShockwaveParticles vtable @+0x194)
extern int vtShockwaveRing;        // 0x00533b70 (cShockwaveRing vtable @+0x5b4)

// Placeholder-virtual view of an embedded shutdown-able sub-object (vtable @+0, slot 4 = Shutdown).
// Shutdown is vtable SLOT 4 (+0x10) — the OG ShutDownObject does `call [reg+0x10]` on each sub-object.
// (A prior 3-pad view put it at slot 3/+0xc: a masked off-by-one the legacy skeleton hid; found by
// tools/audit_bytematch.py.)
struct cSubShutdownV { virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void Shutdown(); };

#include "SoundEffect.h"   // cSoundEffect -- the three handles @+0x6b0 (UseWeapon tail-calls StartSound, slot 13)
#include "Maths.h"         // Vector -- cShockwaveRing::sSegment, the Render overloads

// Placeholder-virtual view of a car object as ShockThemCars sees it: only vtable slot 32 (+0x80) is called
// (the car's shock/impulse handler; name [inferred]). The 32 pad slots keep that index exact.
struct cCarShockV {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {}
    virtual void s04() {} virtual void s05() {} virtual void s06() {} virtual void s07() {}
    virtual void s08() {} virtual void s09() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {} virtual void s14() {} virtual void s15() {}
    virtual void s16() {} virtual void s17() {} virtual void s18() {} virtual void s19() {}
    virtual void s20() {} virtual void s21() {} virtual void s22() {} virtual void s23() {}
    virtual void s24() {} virtual void s25() {} virtual void s26() {} virtual void s27() {}
    virtual void s28() {} virtual void s29() {} virtual void s30() {} virtual void s31() {}
    virtual void ApplyShock(void *data, int a, int b);   // slot 32 (vtable +0x80) [inferred]
};

extern float m_ShockBuildTime;   // 0x00533aac  (= 3.0; PS2-checked 2026-11-30)
extern float m_ShockFireTime;   // 0x00533ab0  (= 4.0)



#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)

struct cVertexBuffer;   // engine vertex-buffer interface; modelled TU-locally in WeaponShockwave.cpp

// cShockwaveRing / cShockwaveParticles -- the two sub-effects embedded in cWeaponShockwave. VIRTUAL
// LAYOUT (03.12.2026) from the vtables: PS2 cShockwaveRing::__vt 0x0039dfa0 and cShockwaveParticles::__vt
// 0x0039df80 are 8-byte CodeWarrior header + FIVE slots, Initialise / Update / Render / RenderDirectly /
// Shutdown (names from the PS2 slot targets); PC 0x00533b70 / 0x00533b84 carry the same five
// (ring: 0x48a7a0, 0x48aa00, 0x4038d0 shared stub, 0x48aa10, 0x48ab40; particles: 0x4038d0, 0x403920,
// 0x4038d0, 0x48b330, 0x48b440). The 1-arg/2-arg Initialise/Update/Render overloads are non-virtual.
// cShockwaveRing — the expanding shockwave ring (render group @+4, texture @+8, material @+0xc).
#include "EffectRenderer.h"   // cEffectRenderer -- PS2 ctor 0x2e5510 stores __vt__15cEffectRenderer, then the derived vtable
struct cShockwaveRing : cEffectRenderer {
    // Inline ctor: the cWeaponShockwave ctor 0x00489ae0 inlines it. MEM-INITIALISER list, not body stores:
    // VC6 then writes the fields BEFORE the vptr, which is the OG order (body stores give vptr first, 88.9).
    cShockwaveRing() : m_renderGroup(0), m_counter(0) {}

    virtual void Initialise();          // slot 0  0x0048a7a0
    virtual int  Update();              // slot 1  0x0048aa00 — reset the ring's counter @+0x10, return 1 (kept alive)
    virtual void Render();              // slot 2  0x004038d0 (shared empty stub)
    virtual void RenderDirectly(void *ctx);  // slot 3  0x0048aa10
    virtual void Shutdown();            // slot 4  0x0048ab40 — delete the render group + free its texture/material

    cRenderGroup *m_renderGroup;        // +0x04
    int           m_texture;            // +0x08
    int           m_material;           // +0x0c
    int           m_counter;            // +0x10  queued segments this frame; Update resets it [inferred]
    // +0x14 the queued draws. SIZE 0xbc MEASURED (09.12.2026): Render 0x0048ad00 writes record
    // `this + 0x14 + m_counter*0x1c` (lea eax,[ecx*8]; sub eax,ecx; lea esi,[edi+eax*4+0x14]) only while
    // m_counter < 6, and cWeaponShockwave::UpdateObject 0x0048a2f0 / Render 0x0048a650 address the weapon's
    // own fields from +0x670 = 0x5b4 + 0xbc on. (The old 0xf0 extent overlapped those fields.)
    struct sSegment {                   // [inferred] record name; fields from Render 0x0048ad00's stores
        Vector m_position;              // +0x00  <- *arg5
        int    m_phase;                 // +0x0c  <- arg4
        float  m_halfRadius;            // +0x10  <- arg1 * 0.5f
        float  m_radius;                // +0x14  <- arg1
        float  m_height;                // +0x18  <- arg2
    } m_segments[6];                    // +0x14

    // 0x0048ad00 (PS2 Render__14cShockwaveRingFfffiRC6Vector @0x2e6d40) -- queue one ring draw. Non-virtual
    // overload of the slot-2 Render().
    void Render(float radius, float height, float colour, int phase, const Vector &pos);

    // 0x0048ab80 (PS2 FillRingVertexBuffer__14cShockwaveRingFP13cVertexBufferffii @0x2e6af0) — fill the
    // ring geometry: 0x21 segments x 3 vertices. NOTE: a real __thiscall member (the call site at
    // 0x0048a97c sets ECX), but the body NEVER READS `this` — a dead `this`, not a static.
    void FillRingVertexBuffer(cVertexBuffer *vb, float radius, float height, int mode, int phase);
};

// cShockwaveParticles — the shockwave's particle set (particle ptr array @+4, live count @+0x3ec).
struct cParticle;
struct cShockwaveParticles : cEffectRenderer {
    // Inline ctor: the cWeaponShockwave ctor 0x00489ae0 inlines it (+0x584 = -1, +0x580 = 0, vptr).
    cShockwaveParticles() : m_numParticles(0), m_texture(-1) {}

    virtual void Initialise();          // slot 0  0x004038d0 (shared stub)
    virtual int  Update();              // slot 1  0x00403920 (shared stub)
    virtual void Render();              // slot 2  0x004038d0 (shared stub)
    virtual void RenderDirectly(void *ctx);  // slot 3  0x0048b330
    virtual void Shutdown();            // slot 4  0x0048b440 — free all live particles back to gParticleManager, zero count

    cParticle *m_particles[250];        // +0x004  COUNT [inferred]: fills exactly to the live count @+0x3ec
    int        m_numParticles;          // +0x3ec
    int        m_texture;               // +0x3f0  ctor -1; InitialiseObject stores the weapon texture here too
    char       _pad3f4[0x41c - 0x3f4];  // +0x3f4  (Initialise/Update state; not yet reconstructed)

    // 0x0048b2e0 (PS2 Render__19cShockwaveParticlesFR6Vector @0x2e7610) -- non-virtual overload.
    void Render(Vector &pos);
};
typedef char _chk_shock_ring[(sizeof(cShockwaveRing) == 0xbc) ? 1 : -1];
typedef char _chk_shock_parts[(sizeof(cShockwaveParticles) == 0x41c) ? 1 : -1];

struct cWeaponShockwave : cLegoWeapon {
    cWeaponShockwave(void *init);       // 0x00489ae0 (ctor: base ctor + vtables + field inits)
    int   GetObjectSize();              // 0x00489b40 (PS2 cWeaponShockwave::GetObjectSize) -- return 0x6bc
    float GetTotalWeaponEffectTime();   // 0x00489b50 (PS2 cWeaponShockwave::GetTotalWeaponEffectTime) sum of 2 static float(s)
    // 0x00489b60, 0x5e4 bytes (PS2 cWeaponShockwave::InitialiseObject() 0x002e55c0 / LR2.MAP:17542).
    // vtable vtShockwaveMain slot 4. Sole initialiser of the three shock SFX groups.
    void  InitialiseObject();           // 0x00489b60
    void  ShutDownObject();             // 0x0048a1e0 — base teardown + stop 3 sounds + free texture + 2 sub-objects
    void  ShockThemCars();              // 0x0048a730 — shock every car except our own; bump the shock counter @+0x6ac
    void  UseWeapon();                  // 0x0048a260 — enter the fire state (5), fix flags @+8, reset counters, kick sub-object
    // 0x0048a2b0, 0x39 bytes. ORACLE-ATTESTED: DeactivateWeapon__16cWeaponShockwaveFv (PS2 0x002e5fc0).
    // Set the @+8 shutdown bit, run the cLegoWeapon base deactivate, then stop the particle sub-object @+0x194.
    void  DeactivateWeapon();           // 0x0048a2b0
    void  Render();                     // 0x0048a650 — draw the six ring segments, then the particle sub-effect
    // 0x0048ada0 (PS2 CalculateRingColour__16cWeaponShockwaveFf @0x2e6e10); result comes back in st(0).
    float CalculateRingColour(float radius);

    // ---- data (03.12.2026; offsets from the ctor 0x00489ae0 / InitialiseObject / ShutDownObject) ----
    cShockwaveParticles m_particles;    // +0x194
    int                 m_texture;      // +0x5b0  the shared shock texture (also copied to m_particles.m_texture)
    cShockwaveRing      m_ring;         // +0x5b4
    // +0x670..+0x6a3 (09.12.2026): read by UpdateObject 0x0048a2f0 and Render 0x0048a650 straight off `this`.
    float               m_ringRadius[6];// +0x670  Render passes [i] as ring radius + CalculateRingColour input [inferred]
    int                 m_ringPhase[6]; // +0x688  Render passes [i] as the ring's int phase arg [inferred]
    float               m_f6a0;         // +0x6a0  UpdateObject float state (fsub/fld/fstp)
    float               m_f6a4;         // +0x6a4  UpdateObject float accumulator (fadd/fst); UseWeapon zeroes it
    float               m_f6a8;         // +0x6a8  UpdateObject float accumulator (fadd/fst); UseWeapon zeroes it
    int                 m_shockCount;   // +0x6ac  UseWeapon zeroes, ShockThemCars bumps, UpdateObject reads [inferred]
    cSoundEffect       *m_sound[3];     // +0x6b0  SfxGetSound handles (InitialiseObject), removed in ShutDownObject
};
typedef char _chk_shockwave_size[(sizeof(cWeaponShockwave) == 0x6bc) ? 1 : -1];

#endif // WEAPONSHOCKWAVE_H
