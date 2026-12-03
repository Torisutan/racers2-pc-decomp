// Collision SFX Holder.cpp - cCollisionSFXManager. PS2 twin Collision SFX Holder.cpp / cCollisionSFXManager. Backend base.

#include "CollisionSFXHolder.h"

// cCollisionSFXManager::GetObjectSize()  (OG 0x0043ca00; PS2 cCollisionSFXManager::GetObjectSize) -- the object size.
int cCollisionSFXManager::GetObjectSize()
{
    return 0xdc;
}

// cCollisionSFXManager::ShutDownObject()  (OG 0x0043cc80, 0x37 bytes; PS2 0x003699d0, vtable slot 7) — run the
// cObject base teardown, then hand every sound this holder owns back to the sound system: fetch the singleton
// (GetSoundSystem(1)) and walk the handle array @+0x5c BACKWARD (count @+0x58, last entry first), StopSound
// (vtable slot 15) on each.
void cCollisionSFXManager::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    int i = *(int *)((char *)this + 0x58) - 1;      // last index = count-1 (scratch reg, dec+js guard)
    if (i >= 0) {
        int *p = (int *)((char *)this + 0x5c + i * 4);
        int n = i + 1;                               // trip count = count (lea ebx,[eax+1])
        do {
            ss->StopSound(*p);
            p--;
            n--;
        } while (n != 0);
    }
}

// CollisionSFXHolder.h only FORWARD-declares Vector ("only ever passed by address to StartCollSFX
// below"). That comment is now known to be incomplete: StartCollSFX passes the Vector BY VALUE to the
// emitter's slot 8 (three dword pushes), so the complete type is needed HERE. Included in the .cpp so
// the header's closure is untouched.
#include "Maths.h"

// 0x00530658 = 0x3a83126f = 0.001f. TWO spellings exist in include/PoolConstants.h for this one address
// (gBuilderEps_530658 and g_thousandth530658); this TU does not include that header, so ONE of them is
// declared here -- the neutral one, which two other TUs already use.
extern float g_thousandth530658;   // 0x00530658 (= 0.001f)

// cCollisionSFXManager::CalculateImpactVolume(float)  (OG 0x0043cd30, 0x30 bytes; PS2 0x00369b50;
// LR2.MAP:2186 CalculateImpactVolume__20cCollisionSFXManagerFf) -- ramp an impact magnitude into 0..1.
// __thiscall with an UNUSED this (the body never touches ECX; `ret 4`). THE PC BUILD DOES NOT FOLD THE
// DIVISOR: 40.0f and 5.0f are loaded and FSUBs'd at runtime (PS2 folds to the literal 35.0 -- PC wins,
// so the source must NOT say / 35.0f). The only clamp is the FCOM / FNSTSW AX / TEST AH,0x41 / JNZ-skip
// over `fstp st0` + `fld 1.0f` -- exactly `if (t > 1.0f) t = 1.0f;`, with NO lower clamp.
// 0x00531118 / 0x0053111c are THIS COMPILAND'S OWN .rdata (its vtable starts at the very next dword,
// 0x00531120); values measured from the retail image. TU-local externs per the g_thousandth530658
// precedent in this file. 0x0052f2d0 is the shared pooled 1.0f (include/PoolConstants.h g_one52f2d0).
extern float g_five531118;    // 0x00531118 (= 5.0f)
extern float g_forty53111c;   // 0x0053111c (= 40.0f)
extern float g_one52f2d0;     // 0x0052f2d0 (= 1.0f)

float cCollisionSFXManager::CalculateImpactVolume(float volume)
{
    float t = (volume - g_five531118) / (g_forty53111c - g_five531118);
    if (t > g_one52f2d0)
        t = g_one52f2d0;
    return t;
}

// The objects held in the +0x5c array. TU-LOCAL placeholder-virtual VIEW: only the three slots this
// function vcalls are pinned, the rest are padding so each slot INDEX stays exact. Nothing attests the
// names. NOTE the tension with ShutDownObject above, which passes the SAME +0x5c entries to
// cSoundInterface::StopSound(int) as handles -- consistent only if the handle IS this pointer.
struct cCollSFXEmitter {
    virtual void ev0(); virtual void ev1(); virtual void ev2();
    virtual void ev3(); virtual void ev4(); virtual void ev5();
    virtual void Slot6(float a, float b);   // vtable +0x18 -- the ramp value, passed TWICE
    virtual void ev7();
    virtual void Slot8(float x, float y, float z);   // vtable +0x20 -- THREE separate floats
    virtual void ev9(); virtual void ev10(); virtual void ev11(); virtual void ev12();
    virtual void Slot13();                  // vtable +0x34 -- no arguments
};

// cCollisionSFXManager::StartCollSFX(int, Vector *, float)  (OG 0x0043ccc0, 0x6c bytes; PS2 0x00369a60)
// -- start one of the holder's collision sounds, at a position, scaled by an impact value.
//
// SHAPES PINNED FROM THE LISTING:
//  (1) TWO EARLY RETURNS, both SIGNED and both jumping to the SHARED epilogue (`jle` then `jg`), which is
//      the 41x signature for two guards rather than one `&&`. `push ebx` happens INSIDE the work block
//      and `pop ebx` just before that shared tail, so neither guard pays it.
//  (2) THE RAMP RESULT IS A NAMED LOCAL: `call` / **`fst`** (not `fstp`) into a scratch slot / `fcomp`
//      against 0.001f. That is the 42i/42m tell, and 42r confirmed it holds for a CALL RESULT too.
//      `test ah,1` is C0, so `jnz` means LESS -- the fall-through arm does the work.
//  (3) THE SCRATCH SLOT IS THE INCOMING `id` ARGUMENT SLOT (esp0+4), reused after `id` has been copied
//      into esi -- the 41b "twice-used FP local spills into an incoming arg slot" lever.
//  (4) `cSoundInterface::GetSoundSystem(1)` is called and **ITS RESULT IS DISCARDED** (eax is overwritten
//      by the next load). It is spelled exactly as ShutDownObject above spells it.
//  (5) THE ARRAY ENTRY IS RE-READ BEFORE EVERY ONE OF THE THREE CALLS -- three separate
//      `mov ecx,[edi+esi*4+0x5c]` -- so it is spelled out per call, never cached (the 42n rule).
void cCollisionSFXManager::StartCollSFX(int id, Vector *at, float volume)
{
    if (id <= 0)
        return;
    if (id > *(int *)((char *)this + 0x58))
        return;

    float t = CalculateImpactVolume(volume);
    if (t < g_thousandth530658)
        return;

    id--;
    cSoundInterface::GetSoundSystem(1);
    ((cCollSFXEmitter **)((char *)this + 0x5c))[id]->Slot8(at->x, at->y, at->z);
    ((cCollSFXEmitter **)((char *)this + 0x5c))[id]->Slot6(t, t);
    ((cCollSFXEmitter **)((char *)this + 0x5c))[id]->Slot13();
}
