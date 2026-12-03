// Weapon Icespikes.cpp — cWeaponIcespikes (the ice-spikes power-up, a cLegoWeapon subclass). PS2 twin
// Weapon Icespikes.cpp / cWeaponIcespikes. Stringless class anchored by GetObjectSize = `mov eax,0x9f8; ret`
// (unique @0x485d20); primary vtable ~0x5337a0. See [[legoweapons-subsystem]].

#ifndef WEAPONICESPIKES_H
#define WEAPONICESPIKES_H

struct cLegoRacer;

#include "LegoWeapon.h"   // real base: cLegoWeapon (replaces the Base* forwarders)
struct cWeaponIcespikes : cLegoWeapon {
    // ⚠ UpdatePhysics ONLY -- deliberately NOT a pair. Secondary (cMobilePhysics) vtable 0x00533764,
    // slot 11 -> `@88@` thunk 0x00486a80 (target 0x00486a70, which also occupies PRIMARY slot 8).
    // PreparePhysics is NOT overridden: primary slot 9 = 0x00473140 and secondary slot 12 = 0x0048d9f0
    // are both INHERITED. Declaring it here would be wrong. Thunk occurs ONCE in .rdata -> unambiguous.
    virtual int UpdatePhysics();     // secondary slot 11 -> @88@ thunk 0x00486a80
    // Defined in the .cpp purely to force vtable emission -- a converted BASE alone emits nothing.
    cWeaponIcespikes(struct sInitLegoWeapon *init);
    int   GetObjectSize();             // 0x00485d20 (PS2 cWeaponIcespikes::GetObjectSize) -- return 0x9f8
    float GetTotalWeaponEffectTime();  // 0x00485d30 (PS2 cWeaponIcespikes::GetTotalWeaponEffectTime) -- return 1.0f
    // 0x00488b00 (PS2 0x3632c0)  base activate + set state @+0x184=3. **Very likely an ICF FOLD shared with
    // cWeaponOilslick::ActivateWeapon (same 0x2c on PS2, same body), which is why ps2_order_audit flags it
    // as sitting inside Oilslick's .text run -- see the .cpp. Not re-attributed.**
    void  ActivateWeapon(cLegoRacer* racer);   // 0x00488b00
    void  ShatterSpike();              // 0x00486700 (PS2 ShatterSpike__16cWeaponIcespikesFv)
    // 0x00486a20 (PS2 PreventCollisionImpulse__16cWeaponIcespikesFP14cCollisionInfo). Override of
    // cMobilePhysics slot 13 (secondary-only virtual): `this` = the +0x58 subobject.
    int   PreventCollisionImpulse(struct cCollisionInfo *info);   // 0x00486a20
    // 0x004864c0 (vtable slot 12; PS2 Render__16cWeaponIcespikesFv 0x363a40). Only while the weapon is in
    // state 4 with more than one spike left: 2..4 spikes fall back to the plain cObject::Render, 5 or more
    // draws the 16-element spike batch at +0x198 (stride 0x84).
    void  Render();
};

#endif // WEAPONICESPIKES_H
