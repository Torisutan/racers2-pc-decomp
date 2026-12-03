// Weapon Stealth.cpp — cWeaponStealth. PS2 twin Weapon Stealth.cpp / cWeaponStealth. Backend base.

#include <math.h>   // sin -- VC6 /O2 implies /Oi, so this inlines to the OG's bare `fsin`
#include "WeaponStealth.h"

// cWeaponStealth::CalcFadeValue(a, b, t)  (OG 0x0048e360, 0x35 bytes; PS2 same name, 112B)
// A sinusoidal ease from `a` to `b` as `t` runs 0 -> 1:
//     sin((t - 0.5) * PI) * ((b - a) * 0.5) + (a + b) * 0.5
// t=0 gives sin(-PI/2) = -1 -> a;  t=1 gives sin(PI/2) = +1 -> b;  t=0.5 gives the midpoint.
//
// IDENTIFIED ON FOUR AGREEING SIGNALS, not on shape alone: the oracle's Weapon Stealth.cpp roster has
// exactly one CalcFadeValue(float,float,float); THREE float args match the `ret 0xc` (12 bytes of
// callee-popped stack); its oracle NEIGHBOURS are UpdateObject and ProcessMessage, and on PC this
// function likewise sits between UpdateObject (ends 0x0048e359) and ProcessMessage (0x0048e3a0); and
// both `e8` callers are inside UpdateObject, which is where a per-frame fade value would be wanted.
//
// THE TWO CONSTANTS ARE MEMORY OPERANDS, SO THE MATCHER MASKS THEIR ADDRESSES AND THE SCORE DOES NOT
// VERIFY THEM. Read from the PE and checked by hand: 0x0052f408 = 0.5f, 0x00533d48 = 0x40490fdb =
// 3.14159274f. Both must stay FLOAT literals -- a double would turn the OG's 32-bit `d8 25`/`d8 0d`
// operands into 64-bit `dc` forms.
float cWeaponStealth::CalcFadeValue(float a, float b, float t)
{
    return (float)sin((t - 0.5f) * 3.1415927f) * ((b - a) * 0.5f) + (a + b) * 0.5f;
}

// cWeaponStealth::~cWeaponStealth()  (OG 0x0048dbd0, 0x12 bytes) — restore both vtables (primary
// 0x00533df0 @+0, secondary 0x00533da0 @+0x58) then tail-call (jmp) the cGeneralMobile base dtor 0x004bcea0.
// The body is EMPTY on purpose: all 0x12 bytes are compiler-generated from the class shape, and MSVC
// derives ??_G (0x0048dbb0) and the adjustor{88} thunk (0x0048e460) from this one definition.
// auto_inline(off) keeps it out-of-line so ??_G emits a real masked-reloc CALL.
#pragma auto_inline(off)
cWeaponStealth::~cWeaponStealth()
{
}
#pragma auto_inline(on)

// cWeaponStealth::GetObjectSize()  (OG 0x0048db80; PS2 cWeaponStealth::GetObjectSize) -- the object size.
int cWeaponStealth::GetObjectSize()
{
    return 0x1b0;
}

// cWeaponStealth::GetTotalWeaponEffectTime()  (OG 0x0048db90; PS2 cWeaponStealth::GetTotalWeaponEffectTime) -- sum of the effect-time
// components (3 static floats). Names from SLES; addresses are relocs (masked).
float cWeaponStealth::GetTotalWeaponEffectTime()
{
    return m_FadeUpTime + m_FadeDownTime + m_StealthTime;
}

// cWeaponStealth::ShutDownObject()  (OG 0x0048dfe0, 0x30 bytes; PS2 0x00354e30, vtable slot 7) — run the
// cLegoWeapon base teardown, then stop this weapon's two stealth sound handles (@+0x1ac then +0x1a8) via the
// sound system.
void cWeaponStealth::ShutDownObject()
{
    ((cLegoWeapon *)this)->ShutDownObject();   // cLegoWeapon::ShutDownObject 0x00451be0 (PS2 0x002e7a40)
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->StopSound(*(int *)((char *)this + 0x1ac));
    ss->StopSound(*(int *)((char *)this + 0x1a8));
}

// cWeaponStealth::ActivateWeapon(cLegoRacer*)  (OG 0x0048e020, 0xd bytes, ends 0x0048e02d then THREE `90`;
// PS2 0x00354e90, size 8 -- a forwarder on both platforms) -- override the base only to forward to it.
//
// FOUR INSTRUCTIONS AND NO PROLOGUE: `mov eax,[esp+4]` reads the single argument straight off the caller's
// frame, `push eax` / `call` hands it on, and `ret 4` cleans it. ecx is NEVER TOUCHED -- the entry `this`
// flows into cLegoWeapon::ActivateWeapon unchanged, which is exactly what a call to a non-virtual base
// member from a derived member compiles to when `this` needs no adjustment (cWeaponStealth holds no
// explicit fields, so the cLegoWeapon view sits at offset 0).
void cWeaponStealth::ActivateWeapon(cLegoRacer *racer)
{
    ((cLegoWeapon *)this)->ActivateWeapon(racer);   // cLegoWeapon::ActivateWeapon 0x004814b0
}

// cWeaponStealth::UseWeapon()  (OG 0x0048e030, 0x5f bytes; PS2 0x00354ea0) — arm the stealth weapon: set the
// weapon state @+0x184 = 5, clear the fire-scratch fields @+0x188/+0x194..+0x1a4, reset the linked effect
// object (@+0x190 -> +0x70 = 0, +0xd8 |= 0x80), then tail-call the target object's (@+0x1a8) vtable slot 13.
// Body-confirmed == PS2 UseWeapon (identical stores + order; PC offsets == PS2, no ABI shift for this class).
void cWeaponStealth::UseWeapon()
{
    *(int *)((char *)this + 0x184) = 5;
    *(int *)((char *)this + 0x188) = 0;
    *(int *)(*(char **)((char *)this + 0x190) + 0x70) = 0;
    *(unsigned int *)(*(char **)((char *)this + 0x190) + 0xd8) |= 0x80;
    *(int *)((char *)this + 0x194) = 0;
    *(int *)((char *)this + 0x198) = 0;
    *(int *)((char *)this + 0x19c) = 0;
    *(int *)((char *)this + 0x1a0) = 0;
    *(int *)((char *)this + 0x1a4) = 0;
    ((cStealthTarget *)*(void **)((char *)this + 0x1a8))->Slot13();
}

// cWeaponStealth::ProcessMessage(String24&, void*)  (OG 0x0048e3a0, 0xc0 bytes; PS2 0x00355320) — while
// the weapon is armed (state@+0x184 == 5) and the message is "HitRacer", steal the hit racer's weapon:
// if the racer has one (cWeaponsManager::DoesRacerHaveAWeapon) and it can be stolen, latch it @+0x1a4,
// advance the fire state @+0x188 to 2, snapshot the effect object's time (@+0x70 -> +0x19c), flag the
// effect object (@+0x80 = 1) and notify the two linked objects. Body-confirmed vs the PS2 twin.
void cWeaponStealth::ProcessMessage(String24 &msg, void *racer)
{
    if (*(int *)((char *)this + 0x184) != 5)
        return;
    // String24::operator== inlines to the OG's delta-pointer compare (the constant is the `o` operand,
    // so `msg == LRMSG_HitRacer` puts msg in `this` and its char in CL, matching `cmp [edi+eax],cl`).
    if (!(msg == LRMSG_HitRacer))
        return;
    if (*(int *)((char *)this + 0x188) != 1)
        return;
    if (*(int *)((char *)this + 0x1a4) != 0)
        return;

    cLegoWeapon *stolen = g_weaponsManager->DoesRacerHaveAWeapon((cLegoRacer *)racer);
    if (stolen == 0)
        return;
    if (stolen->StealWeapon() == 0)
        return;

    char *effect = *(char **)((char *)this + 0x190);
    *(int *)((char *)this + 0x1a4) = (int)stolen;
    *(int *)((char *)this + 0x188) = 2;
    *(int *)((char *)this + 0x194) = 0;
    float snapshot = *(float *)(effect + 0x70);
    *(float *)((char *)this + 0x19c) = snapshot;
    *(int *)((char *)this + 0x1a0) = 0;
    *(int *)(effect + 0x80) = 1;
    ((cStealthTarget *)*(void **)((char *)this + 0x1a8))->Slot14();
    ((cStealthTarget *)*(void **)((char *)this + 0x1ac))->Slot13();
}
