// Weapon Bloodhound.cpp — cWeaponBloodhound. PS2 twin Weapon Bloodhound.cpp / cWeaponBloodhound. Stringless cLegoWeapon subclass anchored by GetObjectSize
// = `mov eax,0x4f0; ret` (unique @0x004819d0). See [[legoweapons-subsystem]].

#ifndef WEAPONBLOODHOUND_H
#define WEAPONBLOODHOUND_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "LegoWeapon.h"   // cLegoWeapon base -- ShutDownObject PC 0x00451be0 (5-byte tail-jump to the folded base body 0x004bcef0), PS2 0x002e7a40

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15) — ShutDownObject stops 3 sounds

struct cLegoRacer;

// ShutDownObject callees (declared-only, reloc-masked): render-obj un-shadow + the renderer texture unload.
#include "RenderObject.h"   // cRenderObject (SetShadowable 0x004aa260, PS2-attested)   // 0x004aa260 cRenderObject::SetShadowable
extern cRenderer *gpRenderer;                                           // 0x00549dfc

extern float m_LaunchTime;   // 0x53356c

// The particle/effect sub-object @cWeaponBloodhound+0x4e8 (vtable slot 14 / +0x38 stops the effect).
struct cBHEffect {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual void v5() {} virtual void v6() {} virtual void v7() {} virtual void v8() {} virtual void v9() {}
    virtual void v10() {} virtual void v11() {} virtual void v12() {} virtual void v13() {}
    virtual void Stop();   // slot 14 (+0x38)
};

#include "FlareFX.h"   // cEffectFlares::StopFlare 0x00477350 (the trail flare, g_effectsManager->flares)

struct cWeaponBloodhound : cLegoWeapon {
    // OWN DATA (03.12.2026, raw cleanup). Object size 0x4f0 (GetObjectSize). Offsets read off the PC bodies
    // (== PS2 twins); names [inferred]. The gaps are not touched by any reconstructed body yet.
    char        _pad194[0x1e8 - 0x194];   // +0x194
    int         m_flareSlot;              // +0x1e8  cEffectFlares slot of the trail flare, -1 = none
    char        _pad1ec[0x4b8 - 0x1ec];   // +0x1ec
    int         m_textures[3];            // +0x4b8..+0x4c0 tracking textures (unloaded high index first)
    char        _pad4c4[0x4cc - 0x4c4];   // +0x4c4
    cLegoRacer *m_huntTarget;             // +0x4cc  the racer being hunted (0 = none)
    char        _pad4d0[0x4e4 - 0x4d0];   // +0x4d0
    int         m_soundA;                 // +0x4e4  sound handle
    cBHEffect  *m_trail;                  // +0x4e8  trail effect/sound: Stop() on deactivate, StopSound'd
    int         m_soundB;                 // +0x4ec  sound handle

    // 0x00483460 (PS2 CollisionCallBack__17cWeaponBloodhoundFP14cCollisionInfoR16cPhysicsCollInfo). OVERRIDE
    // of the cMobilePhysics slot-15 virtual (secondary vtable 0x00533590 +0x3c): `this` = the +0x58
    // subobject. Was a TU-local `cBloodhoundCollisionIface` view until 30.11.2026.
    void CollisionCallBack(struct cCollisionInfo *info, struct cPhysicsCollInfo &coll);   // 0x00483460
    // Secondary (cMobilePhysics) vtable 0x00533590, slots 11/12 -> the `@88@` thunks 0x00483510 /
    // 0x00483520, attested by LR2.MAP as @88@UpdatePhysics__17cWeaponBloodhoundFv /
    // @88@PreparePhysics__17cWeaponBloodhoundFv. Both occur ONCE in .rdata, so the attribution is
    // unambiguous. Declared-only: the real bodies (0x004829a0 / 0x004828f0, which also occupy PRIMARY
    // slots 8/9) are not reconstructed, and each thunk's jmp operand is a masked reloc.
    virtual int UpdatePhysics();     // secondary slot 11 -> @88@ thunk 0x00483510
    virtual int PreparePhysics();    // secondary slot 12 -> @88@ thunk 0x00483520
    // Defined in the .cpp purely to force vtable emission -- a converted BASE alone emits nothing.
    cWeaponBloodhound(struct sInitLegoWeapon *init);   // oracle __ct__17cWeaponBloodhoundFP15sInitLegoWeapon
    void  ShutDownObject();            // 0x00482100 (slot 7) un-shadow + base + stop 3 sounds + unload 3 textures
    void  DeactivateWeapon();          // 0x00482380 (PS2 DeactivateWeapon__17cWeaponBloodhoundFv)
    void  ActivateWeapon(cLegoRacer *racer);      // 0x00482180 (PS2 0x322d80) base activate + cache f190->f60 @+0xf4 + targetting change
    void  CheckForTargettingChange(int a);        // 0x004827c0 (declared-only; masked reloc)
    int   AttackTarget();                         // 0x00483030 (PS2 0x3240a0)
    void  FlyTowardsPoint(struct Vector &to, int mode);   // 0x00483110 [declared-only]
    int   GetObjectSize();              // 0x004819d0 (PS2 cWeaponBloodhound::GetObjectSize) -- return 0x4f0
    float GetTotalWeaponEffectTime();   // 0x004819e0 (PS2 cWeaponBloodhound::GetTotalWeaponEffectTime) sum of 1 static float(s)
};
typedef char _chk_cWeaponBloodhound_size[(sizeof(cWeaponBloodhound) == 0x4f0) ? 1 : -1];

#endif // WEAPONBLOODHOUND_H
