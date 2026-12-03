// Weapon Stealth.cpp — cWeaponStealth. PS2 twin Weapon Stealth.cpp / cWeaponStealth. Stringless cLegoWeapon subclass anchored by GetObjectSize
// = `mov eax,0x1b0; ret` (unique @0x0048db80). See [[legoweapons-subsystem]].

#ifndef WEAPONSTEALTH_H
#define WEAPONSTEALTH_H

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15) — ShutDownObject stops 2 sounds
#include "String24.h"         // String24 + its inlined operator== (the ProcessMessage name compare)
#include "LegoWeapon.h"       // cLegoWeapon::StealWeapon (0x00481540)
#include "WeaponsManager.h"   // g_weaponsManager @0x005544a4 + DoesRacerHaveAWeapon
#include "GenMobile.h"        // cGeneralMobile spine -- the REAL base (dtor tail-jmp target 0x004bcea0)

// The engine message name cWeaponStealth::ProcessMessage reacts to (PS2 symbol LRMSG_HitRacer). A
// String24 global populated at runtime, so the image bytes are zero.
extern String24 LRMSG_HitRacer;   // 0x00577030

extern float m_FadeUpTime;   // 0x533d60
extern float m_FadeDownTime;   // 0x533d5c
extern float m_StealthTime;   // 0x533d58

// The object @cWeaponStealth+0x1a8 whose vtable slot 13 (+0x34) UseWeapon tail-calls (placeholder-virtual view).
struct cStealthTarget {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}  virtual void v5() {}  virtual void v6() {}  virtual void v7() {}
    virtual void v8() {}  virtual void v9() {}  virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void Slot13();   // slot 13 = +0x34
    virtual void Slot14();                       // slot 14 = +0x38 (PS2 +0x40; PS2 slot = PC + 8)
};

// **REAL MULTIPLE INHERITANCE 2026-08-06** (was a flat method-only view; the ??_G was borrowed from the
// generic src/weapons/WeaponScalarDtor.cpp shape and re-homed here). Deriving for real is what makes MSVC
// emit the three destructor symbols retail has, including the one that cannot be hand-written:
//   ??1cWeaponStealth@@UAE@XZ     0x0048dbd0  real dtor -- vtable 0x00533df0 @+0 + 0x00533da0 @+0x58, then
//                                             tail-jmp ~cGeneralMobile 0x004bcea0 (read from the OG bytes)
//   ??_GcWeaponStealth@@UAEPAXI@Z 0x0048dbb0  scalar deleting dtor (slot 0 of the PRIMARY vtable)
//   [adjustor{88}] thunk          0x0048e460  `83 e9 58` SUB ECX,0x58 + `e9` JMP 0x0048dbb0 -- slot 0 of the
//                                             SECONDARY vtable = LR2.MAP's @88@__dt__14cWeaponStealthFv.
// Modelled as a DIRECT cGeneralMobile subclass because that is what the codegen attests: the real dtor's
// tail-jmp goes to ~cGeneralMobile, so any intervening cLegoWeapon has no destructor of its own. The class
// holds no explicit fields (every member access is a `(char *)this + off` cast), so gaining a vptr at +0
// shifts nothing.
struct cWeaponStealth : cLegoWeapon {
    // OWN DATA (03.12.2026, raw cleanup). Object size 0x1b0 (GetObjectSize). Offsets identical on PS2
    // (UseWeapon/ProcessMessage twins). Names [inferred].
    int             m_stealPhase;     // +0x194  zeroed by UseWeapon and on a successful steal
    int             m_i198;           // +0x198  zeroed by UseWeapon. TODO role
    float           m_stealTime;      // +0x19c  owner racer's m_f70 snapshot at steal time
    int             m_i1a0;           // +0x1a0  zeroed by UseWeapon / steal. TODO role
    cLegoWeapon    *m_stolen;         // +0x1a4  the weapon latched by ProcessMessage (0 = none yet)
    cStealthTarget *m_fxA;            // +0x1a8  sound/effect handle: slot 13 on arm, 14 on steal; StopSound'd
    cStealthTarget *m_fxB;            // +0x1ac  sound/effect handle: slot 13 on steal; StopSound'd

    virtual ~cWeaponStealth();   // 0x0048dbd0 (+ ??_G 0x0048dbb0 + adjustor thunk 0x0048e460)
    int   GetObjectSize();              // 0x0048db80 (PS2 cWeaponStealth::GetObjectSize) -- return 0x1b0
    float GetTotalWeaponEffectTime();   // 0x0048db90 (PS2 cWeaponStealth::GetTotalWeaponEffectTime) sum of 3 static float(s)
    void  ShutDownObject();             // 0x0048dfe0, 0x34 (slot 7) base teardown + stop the 2 stealth sounds (@+0x1ac/+0x1a8)
    // 0x0048e020, 0xd bytes. ORACLE-ATTESTED: cWeaponStealth::ActivateWeapon(cLegoRacer*) (PS2 0x00354e90,
    // size 8 -- a forwarder there too). Overrides the base only to forward to it unchanged.
    void  ActivateWeapon(cLegoRacer *racer);
    void  UseWeapon();                  // 0x0048e030 (PS2 0x354ea0) arm: state@+0x184=5, zero scratch, poke effect obj @+0x190, vcall @+0x1a8
    void  ProcessMessage(String24 &msg, void *racer);   // 0x0048e3a0 (PS2 0x00355320)
    // 0x0048e360, 0x35 bytes (PS2 cWeaponStealth::CalcFadeValue(float,float,float), 112B). Dead-this:
    // `this` never reaches ecx use; the three floats are read straight off the stack and it ends `ret 0xc`.
    float CalcFadeValue(float a, float b, float t);
};
typedef char _chk_cWeaponStealth_size[(sizeof(cWeaponStealth) == 0x1b0) ? 1 : -1];

#endif // WEAPONSTEALTH_H
