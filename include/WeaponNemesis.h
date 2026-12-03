// Weapon Nemesis.cpp — cWeaponNemesis. PS2 twin Weapon Nemesis.cpp / cWeaponNemesis. Stringless cLegoWeapon subclass anchored by GetObjectSize
// = `mov eax,0x45a8; ret` (unique @0x00486c30). See [[legoweapons-subsystem]].

#ifndef WEAPONNEMESIS_H
#define WEAPONNEMESIS_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "LegoWeapon.h"   // cLegoWeapon base -- ShutDownObject PC 0x00451be0 (5-byte tail-jump to the folded base body 0x004bcef0), PS2 0x002e7a40

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15) — ShutDownObject stops 4 sounds
extern cRenderer *gpRenderer;                               // 0x00549dfc

extern float m_FadeTime;   // 0x53383c
extern float m_GrowTime;   // 0x533838
extern float m_ReleaseTime;   // 0x533834

// **`cWeaponNemesis : cLegoWeapon`, attested 2026-08-07 from .rdata.** Primary vtable 0x00533898, anchored
// by slot 20 = 0x00486c30 = cWeaponNemesis::GetObjectSize (byte-matched); slot 4 = 0x00486c60, slot 6 =
// 0x004878b0, slot 7 = 0x00487690, slot 12 = 0x004882e0 all already rowed to this class. Secondary vtable
// 0x00533848, slot 0 = 0x0042f210 IsMobile. It had NO fields, so deriving shifts nothing.
// The sub-object at cWeaponNemesis+0x459c, seen through its vtable: DeactivateWeapon vcalls slot 14
// (PC +0x38; the PS2 twin calls +0x40 -- the documented 2-slot PS2->PC vtable shift). Placeholder-virtual
// view so the call emits `call [vtbl+0x38]` without needing the real interface layout.
struct cNemesisSub459c {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}  virtual void v5() {}  virtual void v6() {}  virtual void v7() {}
    virtual void v8() {}  virtual void v9() {}  virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {}
    virtual void Stop();                 // slot 14 (+0x38)
};

struct cWeaponNemesis : cLegoWeapon {
    // ⚠ PreparePhysics ONLY -- the MIRROR of cWeaponIcespikes, and the reason a singleton thunk must never
    // be assumed to be slot 11. Secondary slot 12 -> `@88@` thunk 0x00488890 (target 0x00487e20, which also
    // occupies PRIMARY slot 9). UpdatePhysics is NOT overridden: primary slot 8 = 0x004bcf10 and secondary
    // slot 11 = 0x00433480 are both INHERITED. Thunk occurs ONCE in .rdata -> unambiguous.
    virtual int PreparePhysics();    // secondary slot 12 -> @88@ thunk 0x00488890
    // Defined in the .cpp purely to force vtable emission -- a converted BASE alone emits nothing.
    cWeaponNemesis(struct sInitLegoWeapon *init);
    // 0x00486c60 (PS2 cWeaponNemesis::InitialiseObject() 0x002de080). Overrides cLegoWeapon's
    // slot 4 -- the pointer dword at .rdata 0x005338a8 (vtable base 0x00533898 + 0x10) is the ONLY
    // file-backed dword in the image equal to 0x00486c60, i.e. the vtable is its sole entry.
    void  InitialiseObject();           // 0x00486c60
    void  ShutDownObject();            // 0x00487690 (slot 7) base + stop 4 sounds + unload 6+16 textures
    // 0x00487860 (PS2 DeactivateWeapon__14cWeaponNemesisFv 0x002df360). RE-ATTRIBUTED 2026-08-13 (tick 13x):
    // this address was filed as `src/unknown/tu_00487860.cpp` under an invented `cUnk487860::Activate`, on
    // the premise that it was an anonymous data-table callback. It is a plain cWeaponNemesis method --
    // LR2.MAP names it, and it sits between this class's ShutDownObject (0x00487690) and UpdateObject
    // (0x004878b0). Note it HIDES cLegoWeapon::DeactivateWeapon, which the body calls through a base cast.
    void  DeactivateWeapon();          // 0x00487860
    int   GetObjectSize();              // 0x00486c30 (PS2 cWeaponNemesis::GetObjectSize) -- return 0x45a8
    float GetTotalWeaponEffectTime();   // 0x00486c40 (PS2 cWeaponNemesis::GetTotalWeaponEffectTime) sum of 3 static float(s)
};

#endif // WEAPONNEMESIS_H
