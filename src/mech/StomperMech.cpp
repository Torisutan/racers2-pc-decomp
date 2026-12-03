// Stomper Mech.cpp - cLegoStomperMech. PS2 twin Stomper Mech.cpp / cLegoStomperMech. Backend base.

#include "StomperMech.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cLegoStomperMech base ctor (0x004c1ee0). Declared __stdcall (arg pushed) so MSVC does NOT emit a redundant
// `mov ecx,this` -- the ctor's `this` is already live in ecx, and the base is really thiscall.
extern "C" void __stdcall StomperBaseCtor(void *init);   // 0x004c1ee0
extern int cLegoStomperMech_vt, cLegoStomperMech_vt58;   // 0x0053423c primary, 0x005341ec secondary (@+0x58)

// cLegoStomperMech::cLegoStomperMech(sInitLegoStomperMech&)  (OG 0x00491a60, 0x40; byte-PASS; was the
// unattested placeholder "cUnk53423c" tagged only by vtable 0x0053423c -- reconciled to the LR2.MAP-attested
// cLegoStomperMech class of this TU). Base-construct, install the primary vtable, zero five state fields, then
// install the secondary (MI) vtable @+0x58.
cLegoStomperMech::cLegoStomperMech(sInitLegoStomperMech &init)
{
    StomperBaseCtor(&init);
    *(int **)this = &cLegoStomperMech_vt;
    *(int *)((char *)this + 0x2a8) = 0;
    *(int *)((char *)this + 0x2ac) = 0;
    *(int *)((char *)this + 0x2b0) = 0;
    *(int *)((char *)this + 0x314) = 0;
    *(int *)((char *)this + 0x318) = 0;
    *(int **)((char *)this + 0x58) = &cLegoStomperMech_vt58;
}

// cLegoStomperMech::GetObjectSize()  (OG 0x00491aa0; PS2 cLegoStomperMech::GetObjectSize) -- the object size.
int cLegoStomperMech::GetObjectSize()
{
    return 0x31c;
}

// cLegoStomperMech::ShutDownObject()  (OG 0x00493240, 0x1a bytes; PS2 0x002f9f50, vtable slot 7) — un-shadow the
// mech's render object (@+0x48) then run the cSkeleton base teardown.
void cLegoStomperMech::ShutDownObject()
{
    ((cRenderObject *)*(void **)((char *)this + 0x48))->SetShadowable(0, 0, 1);
    ((cSkeleton *)this)->ShutDownObject();   // cSkeleton::ShutDownObject 0x004c2280 (real base)
}

// cRegisterLegoStomperMech::MakeGameObj(int, void*)  (OG 0x004933f0, 0x25 bytes) — allocate a cLegoStomperMech
// (0x31c = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x31c.
void *cRegisterLegoStomperMech::MakeGameObj(int version, void *initData)
{
    cLegoStomperMech *obj = (cLegoStomperMech *)::operator new(0x31c);
    if (obj != 0)
        return new (obj) cLegoStomperMech(*(sInitLegoStomperMech *)initData);
    return 0;
}

#include "Maths.h"          // Vector -- the shake origin is copied by value out of a vcall
#include "CameraShaker.h"   // cEffectCameraShaker::MakeAShake 0x00470000

// The effects-manager singleton; its camera-shaker sub-object hangs at +0x68. Declared the same way
// ScriptedEvents.h and cFlare.h declare it (`char *`), so this is the same symbol, not a second one.
extern char *g_effectsManager;   // 0x0055449c  [class cEffectsManager attested, Effects Manager.cpp]

// The reference animation rate, 30 fps. Same object src/skeleton/WalkerSkeleton.cpp names -- identical
// spelling and type, so it is one symbol shared, not a duplicate.
extern float g_30_53156c;     // 0x0053156c (= 30.0f)

// Placeholder-virtual view of the MI SECONDARY base installed at +0x58 by the ctor (vtable 0x005341ec).
// Only slot 5 is vcalled here; it hands back the mech's current world position. Uniquely named so it
// cannot collide with the other per-TU secondary-base views.
struct cStomperMechSec {
    virtual void p00(); virtual void p01(); virtual void p02();
    virtual void p03(); virtual void p04();
    virtual Vector *GetPosition();   // slot 5 (vtable+0x14)
};

// Placeholder-virtual view of the per-step emitter hanging at step+0x04; only slot 13 is vcalled.
struct cStomperStepEmitter {
    virtual void p00(); virtual void p01(); virtual void p02(); virtual void p03();
    virtual void p04(); virtual void p05(); virtual void p06(); virtual void p07();
    virtual void p08(); virtual void p09(); virtual void p10(); virtual void p11();
    virtual void p12();
    virtual void Emit();             // slot 13 (vtable+0x34)
};

// cLegoStomperMech::UpdateObject(float)  (OG 0x00493260, 0x152; PS2 UpdateObject__16cLegoStomperMechFf
// 0x2f9f90, vtable slot 6) -- body-confirmed. Structural twin of cWalkerSkeleton::ProcessFootsteps.
//
// Run the cSkeleton base update, then (when stomping is enabled @+0x2a4) advance the stomp cycle. The
// animation is authored at a reference 30 fps, so the current anim time (+0x14 of the entry at
// skel+0x1e4 -> +0x90) is rescaled by 30/rate, where rate is the anim's own (+0x138) or 30 when there is
// no anim bound. The "cycle finished" latch (+0x314) clears once time wraps back below the recorded end
// (+0x318). On reaching the current step's trigger with the latch clear: sample the mech's position off
// the MI secondary base, advance the step index (+0x2ac), wrap it at the step count (+0x2a8) -- setting
// the latch and recording the end time -- fire the step's emitter, and shake the camera by the step's
// amount (skipped when zero).
//
// THE BY-VALUE PARAMETER IS REUSED AS SCRATCH, TWICE. The OG never keeps `dt` after the base call: it
// stores the rescaled time into [ebp+8] (`fstp dword ptr [ebp+8]`), reads it back for the latch compare
// and for the +0x318 store, and later overwrites the same slot with the shake amount (`fst dword
// ptr [ebp+8]`) before pushing it. Declaring separate locals instead costs frame and reload shape.
int cLegoStomperMech::UpdateObject(float dt)
{
    int r = ((cSkeleton *)this)->UpdateObject(dt);
    char *t = (char *)this;
    if (*(int *)(t + 0x2a4) != 0) {
        char *entry = *(char **)(*(int *)(t + 0x1e4) + 0x90);
        // The rate is an INLINE TERNARY, not a named local, and that is load-bearing. The OG's x87 push
        // order is time, rate, 30.0 (`fld [eax+20]` before the branch, then `fld` in each arm, then
        // `fld 30.0`, `fdiv st,st(1)`, `fmul st,st(2)`). Hoisting the rate into its own variable makes
        // MSVC evaluate it FIRST and multiply against memory instead, which is a different shape.
        float time = *(float *)(entry + 0x14);
        dt = time * (g_30_53156c / (*(int *)(entry + 4) != 0
                                       ? *(float *)(*(int *)(entry + 4) + 0x138) : g_30_53156c));
        if (*(int *)(t + 0x314) != 0 && dt < *(float *)(t + 0x318))
            *(int *)(t + 0x314) = 0;
        // A DEAD int conversion the OG really does emit: `fld [ebp+8]` / `fistp [ebp-4]`, whose result is
        // never read (it is the 4 bytes by which the OG's frame exceeds the Vector local). Plain C cannot
        // express it -- MSVC either routes an `(int)` cast through __ftol or, since nothing consumes the
        // value, deletes the statement outright. Inline asm is the only spelling that survives, and it is
        // the same fld/fistp pair that byte-matched cTimerText::ConvertTimeToText.
        int rounded;
        __asm {
            fld   dt
            fistp rounded
        }
        float *step = (float *)(t + 0x2b4 + *(int *)(t + 0x2ac) * 0xc);
        // `dt >= step[2]`, NOT `step[2] <= dt`: the OG loads dt first (`fld [ebp+8]` then `fcomp` the
        // table entry), so dt is the left operand. The mirrored spelling flips both the fld/fcomp operands
        // and the fnstsw mask (test ah,1/jnz vs test ah,65/jz).
        if (dt >= step[2] && *(int *)(t + 0x314) == 0) {
            Vector pos = *((cStomperMechSec *)(t + 0x58))->GetPosition();
            *(int *)(t + 0x2ac) = *(int *)(t + 0x2ac) + 1;
            // `idx >= count`, not `count <= idx`: the OG emits `cmp eax,ecx / jl`, i.e. the index is the
            // LEFT operand. The mirrored spelling gives `cmp ecx,eax / jg`.
            if (*(int *)(t + 0x2ac) >= *(int *)(t + 0x2a8)) {
                *(int *)(t + 0x2ac) = 0;
                *(int *)(t + 0x314) = 1;
                *(float *)(t + 0x318) = dt;
            }
            cStomperStepEmitter *em = *(cStomperStepEmitter **)(step + 1);
            if (em != 0)
                em->Emit();
            dt = step[0];
            if (dt != 0.0f)
                ((cEffectCameraShaker *)*(void **)(g_effectsManager + 0x68))
                    ->MakeAShake(3, pos, 0.15f, 45.0f, dt, 0);
        }
        r = 1;
    }
    return r;
}

// cRegisterLegoStomperMech::cRegisterLegoStomperMech()  (OG 0x004933d0, 0x1a bytes) -- the 0x1a
// registration idiom. DECODED OPERANDS carry the identity (4 of 5 insns are masked relocs, so the score
// validates codegen only): string 0x00549194 reads "cLegoStomperMech"; receiver 0x005773d8 is also the
// store destination; call 0x004bd200 is the shared base ctor; stored vtable 0x00534290 is the registry's.
// ATTRIBUTION: sandwiched between rowed src/mech functions, corroborated by the oracle -- the PS2 owner
// of every cLegoStomperMech symbol is "Stomper Mech.cpp", this TU.
extern int cRegisterLegoStomperMech_vt;               // 0x00534290 -- slots NOT read

inline cRegisterLegoStomperMech::cRegisterLegoStomperMech()
    : cClassRegistration((char *)"cLegoStomperMech")
{
}

cRegisterLegoStomperMech gRegisterLegoStomperMech;    // 0x005773d8
