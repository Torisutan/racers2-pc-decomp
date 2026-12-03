// Script Trigger Manager.cpp — cTriggerManager. PS2 twin Script Trigger Manager.cpp / cTriggerManager.
// Backend base.

#include "ScriptTriggerManager.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new
void operator delete(void *p);                                 // 0x004a41b0

// cTriggerManager::SetFFEffectEnabled(int)  (OG 0x0047e770, 0x42 bytes; PS2 0x002d9d80) — store the enabled flag
// (@+0x60), propagate it to the 3 trigger overlays (@+0x6c..+0x74) via cOverlay::SetVisible, then enable (vtable
// slot 13) or disable (slot 14) the force-feedback sub-object @+0x78 depending on the flag.
// REIMPLEMENTED (83.3%): the field store + overlay loop AND both tail vcalls are byte-identical (each branch emits
// `mov <reg>,[ecx]; call [<reg>+slot]` exactly as OG). The residual (re-tested 2026-07-25 via the OG listing) is an
// EPILOGUE TAIL-MERGE difference, NOT a computed-offset merge: retail VC6 DUPLICATES the `pop edi/esi/ebp/ebx; ret 4`
// epilogue into each branch (enable + disable), whereas our vendored VC6 tail-merges the two identical epilogues into
// one shared block that both branches jump to (ours 28 insns vs OG 32 — the 4 missing = the folded second epilogue).
// The epilogues are byte-identical so nothing source-side makes them differ; the `return` in the if-branch does not
// prevent the fold. Backend-invariant (all 5 = 83.3%). A toolchain-version tail-merge codegen floor.
void cTriggerManager::SetFFEffectEnabled(int enabled)
{
    *(int *)((char *)this + 0x60) = enabled;
    cOverlay **p = (cOverlay **)((char *)this + 0x6c);
    int i = 3;
    do {
        (*p)->SetVisibility(enabled);
        p++;
        i--;
    } while (i != 0);
    cTMFFSub *sub = *(cTMFFSub **)((char *)this + 0x78);
    if (enabled != 0) {
        sub->EnableEffect();
        return;
    }
    sub->DisableEffect();
}

// cTriggerManager::~cTriggerManager()  (OG 0x0047e350, 0x0b bytes) — restore the vtable (0x005331f0) @+0 then
// tail-call (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps it out-of-line so the ??_G thunk emits
// a real masked-reloc CALL to it.
extern int cTriggerManager_vt;   // 0x005331f0
#pragma auto_inline(off)
void cTriggerManager::RealDtor()
{
    *(int **)this = &cTriggerManager_vt;
    ((cObject *)this)->RealDtor();   // cObject::~ 0x004a2ed0 (real base destructor)
}
#pragma auto_inline(on)

// cTriggerManager::~cTriggerManager() [scalar deleting destructor]  (OG 0x0047e330, 0x1e bytes) — MSVC ??_G thunk
// (vtable slot 0): run ~cTriggerManager() (RealDtor 0x0047e350), then operator delete(this) iff the deleting flag
// (hidden arg bit0) is set.
void *cTriggerManager::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1) operator delete(this);
    return this;
}

// cTriggerManager::Instance()  (OG 0x0047e360, 0x47 bytes; PS2 0x002d9710) — Meyers singleton: on first call
// allocate (0x84) + construct the manager, then virtually InitialiseObject() it. The InitialiseObject() sits
// after the alloc if/else so MSVC tail-duplicates it into both branches (the p==0 branch does a latent null
// vcall that never executes in practice — matching the OG).
cTriggerManager *cTriggerManager::Instance()
{
    if (g_triggerManager == 0) {
        void *p = ::operator new(0x84);
        if (p != 0)
            g_triggerManager = new (p) cTriggerManager();
        else
            g_triggerManager = 0;
        ((cTMVtblView *)g_triggerManager)->InitialiseObject();
    }
    return g_triggerManager;
}

// cTriggerManager::Delete()  (OG 0x0047e3b0, 0x2a bytes; PS2 0x002d97d0) — static singleton teardown: if the
// instance exists, shut it down (vtable slot 7), scalar-delete it (slot 0, re-null-checked), and null the slot.
void cTriggerManager::Delete()
{
    if (g_triggerManager != 0) {
        ((cTMVtblView *)g_triggerManager)->ShutDownObject();
        if (g_triggerManager != 0)
            ((cTMVtblView *)g_triggerManager)->ScalarDtor(1);
        g_triggerManager = 0;
    }
}

// cTriggerManager::ShutDownObject()  (OG 0x0047e620, 0x57 bytes; PS2 0x002d9b90, vtable slot 7) — run the cObject
// base teardown, free the 3 trigger overlays (@+0x6c..+0x74, forward), stop every sound this manager owns, unload
// the trigger texture (@+0x80), and free the tracked particle (@+0x7c).
void cTriggerManager::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    cOverlay **p = (cOverlay **)((char *)this + 0x6c);
    int i = 3;
    do {
        (*p)->Free();
        p++;
        i--;
    } while (i != 0);
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->StopObjectSounds(this);
    gpRenderer->UnloadTexture(*(int *)((char *)this + 0x80), 1);
    gParticleManager.FreeParticle(*(cParticle **)((char *)this + 0x7c));
}

#include <math.h>
#pragma intrinsic(sin)
#include "Point.h"     // sPoint -- the 8-byte {float x, y} pair cOverlay::SetPosition takes

// PI as a NAMED constant, not a literal. 0x005331e4 lives in THIS TU's own .rdata, immediately before the
// cTriggerManager vtable at 0x005331f0 -- and writing it as the literal `3.1415927f` lets VC6 fold it into
// the adjacent `* 0.25f` and emit ONE fmul where the OG emits two. An extern cannot be folded.
extern float g_3pt14159274_5331e4;   // 0x005331e4 = 3.1415927f

// cTriggerManager::UpdateObject(float)  (OG 0x0047e680, 0xed, vtable slot 6; PS2 0x2d9c30) -- advance the
// trigger ripple. Accumulate dt into the +0x64 clock, drive a sine off it, fold the ABSOLUTE VALUE of that
// into the +0x68 phase and wrap it into [0,1), then scroll the three trigger overlays (+0x6c..+0x74) a
// third of a cycle apart. Returns 1 either way; does nothing at all while the enabled flag @+0x60 is clear.
//
// SIZE 0xed RE-DERIVED AND CONFIRMED: the last `ret 4` is at 0x0047e76a, then three `90` bytes, then
// SetFFEffectEnabled at 0x0047e770. TWO exits, both `mov eax,1; add esp,8; ret 4` -- the FIRST `ret` at
// 0x0047e75f is not the end.
//
// NOT AN x87 REJECT despite the `fsin`: it is ONE inlined instruction with no argument reduction, no FXCH
// and no stack juggling. The single `fstp st0` at 0x0047e6f7 is the 14f pattern -- the else-arm discarding
// a value the other two arms consume, not a spill.
//
// *** THE ABS IS A BIT-MASK, NOT `fabs`. *** The OG spills the sine result, ANDs off the sign bit as an
// INTEGER and reloads it (`mov eax,[t]; and eax,0x7fffffff; mov [t],eax`). The `fabs` intrinsic would emit
// the one-byte `fabs` instruction instead, so the source has to do the bit trick explicitly.
//
// *** THE TWIN PRINTED THE MULTIPLIES BACKWARDS. *** It renders the argument as `p * 0.25 * 3.1415927`;
// the listing multiplies by PI (0x005331e4 = 0x40490fdb) FIRST and 0.25 (0x0052f49c = 0x3e800000) second,
// so the source is `s * 3.1415927f * 0.25f`. Constants verified out of the image: 0x005307dc = 0.33333334f,
// 0x0052f2f0 = 0.0f, 0x0052f2d0 = 1.0f.
//
// THE PHASE VALUE STAYS IN ST0 ACROSS THE WRAP: `fcom` (no pop) and `fst` (no pop) keep it live, both
// wrapping arms consume it, and the fall-through pops it. Writing the chain as
// `a = ...; f68 = a; if (a < 0) f68 = a + 1; else if (a > 1) f68 = a - 1;` reproduces that. The LOOP's wrap
// is different -- it uses `fcomp` (pop) and RELOADS the local in the arm -- so the two must be spelled
// differently even though they read the same in the twin.
//
// BRANCH FORMS FROM THE LISTING: `test ah,1` after `fcom 0.0` = `< 0.0f`; `test ah,0x41` after `fcom 1.0`
// with the jump taken = NOT `> 1.0f`, so the arm is `> 1.0f`.
int cTriggerManager::UpdateObject(float dt)
{
    if (*(int *)((char *)this + 0x60) != 0) {
        float s = dt + *(float *)((char *)this + 0x64);
        *(float *)((char *)this + 0x64) = s;

        float t = (float)sin(s * g_3pt14159274_5331e4 * 0.25f) * 0.05f;
        int   b = *(int *)&t & 0x7fffffff;              // |t|, done on the bits

        float a = *(float *)&b + *(float *)((char *)this + 0x68);
        *(float *)((char *)this + 0x68) = a;
        if (a < 0.0f)
            *(float *)((char *)this + 0x68) = a + 1.0f;
        else if (a > 1.0f)
            *(float *)((char *)this + 0x68) = a - 1.0f;

        float v = *(float *)((char *)this + 0x68);
        cOverlay **p = (cOverlay **)((char *)this + 0x6c);
        int i = 3;
        do {
            sPoint pt;
            pt.x = 0.0f;
            pt.y = v;
            (*p)->SetPosition(pt);
            v = v + 0.33333334f;
            if (v > 1.0f)
                v = v - 1.0f;
            p++;
            i--;
        } while (i != 0);
    }
    return 1;
}

// cTriggerManager::SetFFSoundPitch(float)  (OG 0x0047e7c0, 0x10 bytes; PS2 twin inlines it) -- forward the
// pitch straight to the force-feedback sub-object @+0x78 (vtable slot 7). A pure forwarder.
//
// SIZE 0x10 DERIVED AND CONFIRMED, and it is the NO-PADDING case: `ret 4` at 0x0047e7cd ends the body at
// 0x0047e7d0, and the very next byte is a `jmp` -- with NO `90` run between. That `jmp` is still an
// incremental-link THUNK, not a tail call, because a `ret` already terminated the function. **The 13w rule
// ("a tail `jmp` with no padding before it is the last instruction") only applies when the `jmp` REPLACES
// the terminator, not when it follows one.**
void cTriggerManager::SetFFSoundPitch(float pitch)
{
    cTMFFSub *sub = *(cTMFFSub **)((char *)this + 0x78);
    sub->SetPitch(pitch);
}
