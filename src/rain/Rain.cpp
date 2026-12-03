// Rain.cpp — cWorldRain (per-camera rain effect). PS2 twin Rain.cpp / cWorldRain. Backend base.
// One instance per player camera, created by cWorldRainManager. Base cEffectRenderer (abstract).

#include "Rain.h"
#include "Overlay.h"          // cOverlay::Free (0x4b2e00)
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopObjectSounds (slot 16, vtable +0x40)
#include "MemorySystem.h"     // cMemorySystem::GetMemorySys / FreeMemory
#include "Renderer.h"         // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)
extern cRenderer *gpRenderer;                  // *(cRenderer**)0x00549dfc
extern void operator delete(void *p);          // 0x004a41b0
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// cWorldRain::Shutdown()  (OG 0x0046d2d0, 0xef; PS2 Shutdown__10cWorldRainFv 0x2f3990) -- stop all sounds
// owned by this effect, free the standalone (+0x3d8) overlay and both overlays of every raindrop record
// (@+0x50, stride 0x1c), unload the two rain textures (+0x14/+0x10), tear down + free render group 1 (+0x3e0,
// clearing its +0xc first) and render group 2 (+0x3dc), unload the drop texture (+0xc) + material (+0x8), then
// free the raindrop buffer (+0x3d0) through the memory system.
void cWorldRain::Shutdown()
{
    cSoundInterface *snd = cSoundInterface::GetSoundSystem(1);
    snd->StopObjectSounds(this);
    ((cOverlay *)field3d8)->Free();
    int *p = &drops[0].b;
    int i = 0x20;
    do {
        ((cOverlay *)p[-1])->Free();
        ((cOverlay *)p[0])->Free();
        p += 7;                       // 0x1c / sizeof(int)
    } while (--i != 0);
    gpRenderer->UnloadTexture(tex14, 1);
    gpRenderer->UnloadTexture(tex10, 1);
    if (field3e0 != 0) {
        *(int *)((char *)field3e0 + 0xc) = 0;
        void *r = (void *)field3e0;
        if (r != 0) {
            ((cRenderGroup *)r)->~cRenderGroup();
            operator delete(r);
        }
        field3e0 = 0;
    }
    void *rg = (void *)field3dc;
    if (rg != 0) {
        ((cRenderGroup *)rg)->~cRenderGroup();
        operator delete(rg);
        field3dc = 0;
    }
    gpRenderer->UnloadTexture(texC, 1);
    gpRenderer->UnloadMaterial(mat8);
    if (field3d0 != 0) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory((void *)field3d0);
    }
}

// cWorldRain::cWorldRain(sInitRain*, cCamera*)  (OG 0x0046b470; PS2 __ct__10cWorldRain @0x2f0e70) --
// base-construct (installs cEffectRenderer then cWorldRain vtable), clear the 32 raindrop records, seed the
// drop count from pInit->f34, and cache the owning camera. (The PS2 ctor's `count*12 > 5000 -> 415` clamp is
// absent on PC.)
cEffectRenderer::cEffectRenderer()
{
    sRainDrop *d = drops;
    int n = 32;
    do {
        d->a = 0;
        d->b = 0;
        d++;
    } while (--n);
    field3d0 = 0;
    field3d8 = 0;
    field3dc = 0;
    field3e0 = 0;
}

cWorldRain::cWorldRain(sInitRain *pInit, cCamera *cam)
{
    field3d4 = pInit->f34;
    camera = cam;
}

// Out-of-line so the vtable (and thus the ctor's vtable-pointer stores) are emitted; not a byte-match target.
void cWorldRain::RenderDirectly(void *pView) { (void)pView; }

// cWorldRainManager::UpdateObject(float)  (OG 0x0046d6f0, slot 6; PS2 cWorldRainManager::UpdateObject @0x2f3e30)
// -- tick every per-camera child rain effect (its virtual Update, slot 1); returns 0. `dt` is unused.
int cWorldRainManager::UpdateObject(float dt)
{
    (void)dt;
    for (int i = 0; i < count; i++)
        children[i]->Update();
    return 0;
}

// cWorldRainManager::ShutDownObject()  (OG 0x0046d730, slot 7; PS2 @0x2f3f10) -- shut down and delete every
// per-camera child (highest index first), then run the cObject base teardown.
void cWorldRainManager::ShutDownObject()
{
    for (int i = count - 1; i >= 0; i--) {
        children[i]->Shutdown();
        delete children[i];
    }
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cRegisterWorldRain::MakeGameObj(type, pInit)  (OG 0x0046d7a0; PS2 cRegisterWorldRain @0x2f4010) -- allocate
// and construct the rain manager from the spawn descriptor; the ctor self-registers it.
cWorldRainManager *cRegisterWorldRain::MakeGameObj(int type, void *pInit)
{
    (void)type;
    return new cWorldRainManager((sInitRain *)pInit);
}

#include "Overlay.h"   // cOverlay::SetVisibility (0x004b2e20) / SetAlpha (0x004b3050)

// The render-pass selector cWorldRain::Render compares its own pass id (+0x04) against. Repo-local name:
// the PS2 reads it gp-relative, so it carries no PS2 symbol.
extern int g_renderPass679ef0;   // 0x00679ef0

// The renderer sub-object at gpRenderer+0x7c that the rain submits itself to. Declared-only
// placeholder-virtual view: only slot 0 is ever called, and the reloc is masked.
struct sRainSubmitSink {
    virtual void Submit(int a, int b, void *effect, int c);   // slot 0
};

// cWorldRain::Render()  (OG 0x0046cad0, 0xc5; PS2 Render__10cWorldRainFv 0x2f3190) -- body-confirmed.
// Show or hide the 32 rain-drop overlay PAIRS (two overlays per entry at +0x50/+0x54, stride 0x1c): when
// this effect owns the current render pass they take the entry's own visibility (+0x68) and the effect
// submits itself to the renderer; otherwise every drop is hidden. Then the splash overlay (+0x3d8) is
// faded in over the last 50 ticks of the countdown at +0x3e4, clamped to 0xff, or hidden.
void cWorldRain::Render()
{
    char *e = (char *)this;
    int   n = 0x20;
    if (*(int *)(e + 4) != g_renderPass679ef0) {
        do {
            ((cOverlay *)*(void **)(e + 0x50))->SetVisibility(0);
            ((cOverlay *)*(void **)(e + 0x54))->SetVisibility(0);
            e += 0x1c;
            n--;
        } while (n != 0);
    } else {
        do {
            ((cOverlay *)*(void **)(e + 0x50))->SetVisibility(*(int *)(e + 0x68));
            ((cOverlay *)*(void **)(e + 0x54))->SetVisibility(*(int *)(e + 0x68));
            e += 0x1c;
            n--;
        } while (n != 0);
        (*(sRainSubmitSink **)((char *)gpRenderer + 0x7c))->Submit(4, 0, this, 1);
    }
    int t = *(int *)((char *)this + 0x3e4);
    if (t <= 0 && t > -0x32 && *(int *)((char *)this + 1000) == 1) {
        int a = t * 4 + 200;
        if (a >= 0xff)
            a = 0xff;
        ((cOverlay *)*(void **)((char *)this + 0x3d8))->SetAlpha((unsigned char)a);
        ((cOverlay *)*(void **)((char *)this + 0x3d8))->SetVisibility(1);
        return;
    }
    ((cOverlay *)*(void **)((char *)this + 0x3d8))->SetVisibility(0);
}


#include "ObjectList.h"   // cObjectList::GetpObjList (0x004a2dd0) / GetNumWorldCameras (0x004ab1c0)
                          // / GetWorldCamera (0x004ab220)

extern void *operator new(unsigned int size);              // 0x004a4190
inline void *operator new(unsigned int, void *p) { return p; }

// cWorldRainManager::InitialiseObject()  (OG 0x0046d5d0, 0x114, slot 4; PS2 0x2f3c10) -- create one
// cWorldRain per world camera (capped at 4), splitting the descriptor's total raindrop count between them
// and scaling it by the time of day, then initialise each child.
//
// SIZE 0x114 RE-DERIVED AND CONFIRMED: `ret` at 0x0046d6e3, twelve `90` bytes, next function
// (UpdateObject) at 0x0046d6f0.
//
// NOT the sInitCObject vein: `sub esp,0xc` is three 4-byte locals, no String24 constructor and no 0x34
// descriptor frame. The descriptor this passes to each child is the manager's OWN embedded sInitRain at
// +0x6c -- `lea ecx,[esi+0x6c]` -- not a stack temporary.
//
// THE PS2 TWIN CARRIES THREE THINGS THE PC DOES NOT, and each is a platform difference, not a mis-read:
//   * `f34 >>= 1` and a `if (count > 1) count = 0` single-camera clamp -- PS2-only.
//   * `(int)(x +/- 0.49999)` -- the PS2 has no round-to-nearest store, so it biases by hand. The PC's
//     `fistp` rounds to nearest in the default control word, so the bias must NOT be written here.
//
// FLOAT->INT IS THE INLINE fld/fistp IDIOM AGAIN (as in cWeaponOilslick, cTimerText::ConvertTimeToText).
// It also explains the otherwise-odd `fstp st0` at 0x0046d678: VC6 must empty the x87 stack before an
// `__asm` block, so the still-live `f` is popped and discarded there. A `__ftol` call would be wrong.
//
// THE THREE POOLED CONSTANTS WERE READ OUT OF THE IMAGE: 0x0052f2d0 = 1.0f, 0x0052fa14 = 0.15f,
// 0x0052f6e4 = 0.2f -- all three agree with the twin. Written as plain literals; VC6 pools them itself and
// emits the memory-operand `fmul`/`fsubr`/`fadd`, while the `f = 1.0f` initialiser stays an immediate
// store. No PoolConstants entry is needed.
//
// BRANCH ARMS BY FALL-THROUGH: `cmp edi,6 / jg` falls through on hour <= 6, and `cmp edi,8 / jl` falls
// through on hour >= 8, so the chain is `if (hour <= 6) ... else if (hour >= 8) ... else f stays 1.0f`.
// The else arm is `fld [ebp-4]` -- it reloads the initialiser, which is why the 1.0f store happens up at
// the top of the function rather than in the arm.
//
// COUNT IS RE-READ, NOT CACHED: the zero test, the divide and the loop condition each reload
// `[esi+0x68]`. The quotient, by contrast, IS a local -- the `fild` reads `[ebp-8]`, not `[esi+0xa0]`.
void cWorldRainManager::InitialiseObject()
{
    int   hour = *(int *)((char *)gpRenderer + 0x4d0);
    float f = 1.0f;

    cObjectList *list = cObjectList::GetpObjList();
    ((cObject *)this)->InitialiseObject();      // cObject::InitialiseObject 0x004a2f10 (non-virtual view)

    count = list->GetNumWorldCameras();
    if (count > 4)
        count = 4;
    if (count == 0)
        return;

    int n = init.f34 / count;
    init.f34 = n;

    if (hour <= 6)
        f = 1.0f - (6 - hour) * 0.15f;
    else if (hour >= 8)
        f = (hour - 8) * 0.2f + 1.0f;

    float scaled = f * (float)n;
    int   r;
    __asm { fld   scaled
            fistp r }
    init.f34 = r;

    int i = 0;
    if (count > 0) {
        cEffectChild **p = children;
        do {
            void *mem = ::operator new(0x40c);
            cWorldRain *rain = mem ? new (mem) cWorldRain(&init, (cCamera *)list->GetWorldCamera(i)) : 0;
            *p = (cEffectChild *)rain;
            ((cEffectChild *)rain)->ev0();   // slot 0 = cWorldRain::Initialise 0x0046b4d0 (PS2 slot = PC + 2)
            i++;
            p++;
        } while (i < count);
    }
}

// gRegisterWorldRain's file-scope dynamic initializer  (OG 0x0046d780, 0x1a bytes; `ret` at 0x0046d799,
// then SIX `90` before cRegisterWorldRain::MakeGameObj at 0x0046d7a0 -- the +0x20 spacing, CONFIRMED FROM
// THE BYTES.)
// ORACLE: LR2.MAP 8383 places gRegisterWorldRain in `Rain.cpp`, this TU; the .bss line at 24012 gives the
// object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// The twentieth instance of the 0x1a registration idiom and the ELEVENTH in the absolute-addressing
// encoding: `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is forward (0x0046d78f + 0x4fa71 == 0x004bd200); direction carries no meaning.
//
// The pushed literal is at 0x00547140 and READS "cWorldRain" -- note the registry registers under
// "cWorldRain" even though its factory at +0x20 builds a cWorldRainManager. Recorded, not interpreted.
// **The match cannot confirm the string: the push operand is a masked reloc. It cannot confirm WHICH
// FUNCTION this is either -- four of the five instructions are relocs (see 37m); identity rests on
// FACTORY-0x20, the oracle TU, the decoded operands and the COFF relocation table.**
//
// The runtime object address 0x005719f0 is taken from `mov ecx,<imm32>`. The stored vtable 0x00532abc is
// the REGISTRY's own; NO SLOTS WERE READ.
//
// **WHY THIS REGISTRY IS MODELLED LOCALLY INSTEAD OF BY GIVING include/Rain.h's cRegisterWorldRain the
// `: cClassRegistration` base clause, as every other registry in the tree has:** that struct declares
// `virtual cWorldRainManager *MakeGameObj(...)`. Deriving a polymorphic struct from the non-polymorphic
// cClassRegistration puts the compiler's vptr at offset 0 and displaces m_vt to +4, so `m_vt = ...` would
// store to gRegisterWorldRain+4 -- and because that operand is a masked reloc THE MATCHER WOULD STILL
// REPORT 100%. Dropping the `virtual` fixes the layout but re-mangles the already-byte-matched factory
// 0x0046d7a0, forcing a re-bless of a DONE golden. That is a deliberate retype, not a mid-tick edit, so it
// is RAISED for the user and the initialiser is written against a local base-derived type whose object
// carries the oracle-attested name.
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

extern int cRegisterWorldRain_vt;      // 0x00532abc -- slots NOT read

struct cRegisterWorldRainReg : cClassRegistration {
    cRegisterWorldRainReg();
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

inline cRegisterWorldRainReg::cRegisterWorldRainReg()
    : cClassRegistration((char *)"cWorldRain")
{
}

cRegisterWorldRainReg gRegisterWorldRain;    // 0x005719f0
