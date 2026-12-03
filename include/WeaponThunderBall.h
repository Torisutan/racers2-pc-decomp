// Weapon ThunderBall.cpp — cWeaponThunderBall. PS2 twin Weapon ThunderBall.cpp / cWeaponThunderBall. Stringless cLegoWeapon subclass anchored by GetObjectSize
// = `mov eax,0x258; ret` (unique @0x0048e510). See [[legoweapons-subsystem]].

#ifndef WEAPONTHUNDERBALL_H
#define WEAPONTHUNDERBALL_H

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15, vtable +0x3c)
#include "Renderer.h"         // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)
extern cRenderer *gpRenderer; // 0x00549dfc
void operator delete(void *p);// 0x004a41b0

// Corrected 2026-11-30 (as WeaponCorkScrew.h): OG FLDs 0x00533e64 first; PS2 BuildTime 4.5 / FireTime 0.0.
extern float m_ThunderBuildTime;   // 0x00533e64 (4.5)
extern float m_ThunderFireTime;    // 0x00533e68 (0.0)

// cLegoWeapon base ShutDownObject (called qualified via its 0x451be0 thunk); uniquely named view to dodge dup.
#include "LegoWeapon.h"   // cLegoWeapon base -- ShutDownObject 0x00451be0 (was a local cTBWeaponBaseSD view)   // cLegoWeapon::ShutDownObject 0x00451be0
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

#include "Maths.h"            // Vector (the aim position copied into +0x218)
#include "GenMobile.h"        // cGeneralMobile spine -- the REAL base (dtor tail-jmp target 0x004bcea0)

// The per-player session/race table (see GameData.h); UseWeapon clears one slot per active racer.
// Racer count @+0x18. Each TU declares its own char* view of this global.
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)

// The object @cWeaponThunderBall+0x254 notified when the weapon is fired (placeholder-virtual view).
struct cTBFireSink {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}  virtual void v5() {}  virtual void v6() {}  virtual void v7() {}
    virtual void v8() {}  virtual void v9() {}  virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void Slot13();            // slot 13 = +0x34
};

// An EMBEDDED sub-object at (owner + 0x58) -- the OG takes its address with `lea ecx,[eax+0x58]` and
// reads its vtable from [eax+0x58], so it is a value member, not a pointer. Slot 5 returns the aim pos.
struct cTBAimSource {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual Vector *GetAimPos();                          // slot 5 = +0x14
};

// **REAL MULTIPLE INHERITANCE 2026-08-06** (was a flat method-only view; the ??_G was borrowed from the
// generic src/weapons/WeaponScalarDtor.cpp shape and re-homed here). Deriving for real is what makes MSVC
// emit the three destructor symbols retail has, including the one that cannot be hand-written:
//   ??1cWeaponThunderBall@@UAE@XZ     0x0048e550  real dtor -- vtable 0x00533ed8 @+0 + 0x00533e88 @+0x58,
//                                                 then tail-jmp ~cGeneralMobile 0x004bcea0 (from the OG bytes)
//   ??_GcWeaponThunderBall@@UAEPAXI@Z 0x0048e530  scalar deleting dtor (slot 0 of the PRIMARY vtable)
//   [adjustor{88}] thunk              0x0048fd20  `83 e9 58` SUB ECX,0x58 + `e9` JMP 0x0048e530 = LR2.MAP's
//                                                 @88@__dt__18cWeaponThunderBallFv.
// Modelled as a DIRECT cGeneralMobile subclass because that is what the codegen attests: the real dtor's
// tail-jmp goes to ~cGeneralMobile, so the intervening cLegoWeapon has no destructor of its own. The class
// holds no explicit fields (every member access is a `(char *)this + off` cast), so gaining a vptr at +0
// shifts nothing. NOTE: the `cTBAimSource` view above is the SAME +0x58 subobject this MI now names
// (cMobilePhysics); it is retained as a placeholder-virtual view because only its slot 5 is vcalled and
// cMobilePhysics's virtual slot order is unattested (see the vein memory's Phase B note).
// The 4-byte beam colour (+0x210/+0x214). Same four fields as Overlay.h's cBGRA and Explosion.h's
// cExplBGRA, but with the component ctor ActivateWeapon builds its by-value temporaries with.
struct cTBColour {
    unsigned char b, g, r, a;
    cTBColour(unsigned char b_, unsigned char g_, unsigned char r_, unsigned char a_)
    { b = b_; g = g_; r = r_; a = a_; }
};

// 03.12.2026 (raw cleanup): now on its REAL cLegoWeapon base (cLegoWeapon : cGeneralMobileFadable has no
// dtor of its own, so the dtor still tail-jmps ~cGeneralMobile). Own data +0x194..+0x257, object size
// 0x258 (GetObjectSize). Offsets read off the PC bodies (== PS2 twins); names [inferred].
struct cWeaponThunderBall : cLegoWeapon {
    char          _pad194[0x19c - 0x194];   // +0x194
    int           m_i19c;          // +0x19c  zeroed by UseWeapon. TODO
    float         m_radius;        // +0x1a0  blast radius (2.0f on activate; cull + hit sphere)
    char          _pad1a4[0x1a8 - 0x1a4];   // +0x1a4
    float         m_buildTimer;    // +0x1a8  1.2f on fire
    int           m_i1ac;          // +0x1ac  zeroed on fire. TODO
    int           m_stage;         // +0x1b0  0 idle, 2 on fire
    int           m_i1b4;          // +0x1b4  2 on fire. TODO
    int           m_i1b8;          // +0x1b8  zeroed on activate. TODO
    int           m_hit[8];        // +0x1bc  per-racer "already shocked this discharge" (gpRaceData order)
    cRenderGroup *m_renderGroup;   // +0x1dc  effect render group (ShutDownObject deletes it)
    char          _pad1e0[0x1e4 - 0x1e0];   // +0x1e0
    int           m_material;      // +0x1e4
    int           m_texture2;      // +0x1e8
    int           m_texture1;      // +0x1ec
    char          _pad1f0[0x210 - 0x1f0];   // +0x1f0
    cTBColour     m_colourA;       // +0x210
    cTBColour     m_colourB;       // +0x214
    Vector        m_centre;        // +0x218  ball centre (snapshotted from the owner's mobile on fire)
    char          _pad224[0x24c - 0x224];   // +0x224
    int           m_soundA;        // +0x24c  sound handle
    int           m_soundB;        // +0x250  sound handle
    cTBFireSink  *m_fireSink;      // +0x254  looping fire sound/effect: slot 13 on fire, StopSound'd on shutdown

    virtual ~cWeaponThunderBall();      // 0x0048e550 (+ ??_G 0x0048e530 + adjustor thunk 0x0048fd20)
    void  ShutDownObject();             // 0x0048efc0 (slot 7 teardown)
    void  UseWeapon();                  // 0x0048f0d0 (PS2 cWeaponThunderBall::UseWeapon)
    // 0x0048f060, 0x63 bytes. ORACLE-ATTESTED: ActivateWeapon__18cWeaponThunderBallFP10cLegoRacer
    // (PS2 0x003016c0). Base activate, then seed the two beam colours @+0x210/+0x214, the 2.0f @+0x1a0
    // and two zeroed counters.
    void  ActivateWeapon(cLegoRacer *racer);   // 0x0048f060
    // 0x0048f190, 0x34 bytes. ORACLE-ATTESTED in LR2.MAP under Weapon ThunderBall.cpp. Raise the bit-3
    // hide/sleep flag @+8 with the literal never-taken re-test and its dead 0x2000000 follow-up (the
    // BrickBuilder idiom), run the cLegoWeapon base deactivate, then clear the counter @+0x1b0.
    void  DeactivateWeapon();                  // 0x0048f190
    int   GetObjectSize();              // 0x0048e510 (PS2 GetObjectSize; ICF fold w/ cKillSphereSupervisor) return 0x258
    float GetTotalWeaponEffectTime();   // 0x0048e520 (PS2 GetTotalWeaponEffectTime) m_ThunderBuildTime + m_ThunderFireTime
    int   RadiusCollisionCheck(int stage, int damage);   // 0x0048f710 (PS2 0x302050)
    void  Render();                     // 0x0048fbf0 (PS2 Render__18cWeaponThunderBallFv 0x302670)
};
typedef char _chk_cWeaponThunderBall_size[(sizeof(cWeaponThunderBall) == 0x258) ? 1 : -1];

#endif // WEAPONTHUNDERBALL_H
