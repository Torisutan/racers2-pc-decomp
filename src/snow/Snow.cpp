// Snow.cpp — cWorldSnow (per-camera snow effect). PS2 twin Snow.cpp / cWorldSnow @0x26b300. Backend base.
// Sibling of cWorldRain (src/rain/Rain.cpp); shares the cEffectRenderer base. One instance per player camera.

#include "Snow.h"
#include "Overlay.h"       // cOverlay::Free (0x4b2e00)
#include "Particles.h"     // gParticleManager.FreeParticle
#include "MemorySystem.h"  // cMemorySystem::GetMemorySys / FreeMemory
#include "Renderer.h"      // cRenderer::UnloadTexture (0x4c0ee0)
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

extern cCamera *gCurrentCamera;   // 0x00679ef0 (declared per-TU; the type varies across TUs)

// cWorldSnow::Render()  (OG 0x0046e340, 0x55 = 39 insns, no padding -- the row's size was flagged
// UNVERIFIED by the 28i sweep and is CONFIRMED here by byte accounting; vtable slot 2).
// Owner "cWorldSnow (Snow.cpp)", read from the row.
//
// Snow is drawn only for the camera it belongs to. Both arms walk the SAME 15 flake overlays
// (+0x5c, stride 0x1c) calling cOverlay::SetVisibility -- byte-DONE at 0x004b2e20 and already
// declared in Overlay.h, so nothing needed inventing.
//
// SHAPES PINNED FROM --dump-og:
//  (1) THE LOOP INDUCTION IS HOISTED ABOVE THE BRANCH: `lea esi,[ebx+92]` and `mov edi,15` both
//      execute before the `jz`, because both arms need them. Declared before the `if` to match.
//  (2) DOWN-COUNTING LOOPS (`dec edi / jnz`), i.e. `do { ... } while (--i);` -- not an up-counter.
//  (3) TAIL DUPLICATION, NOT a shared epilogue: the `pop` counts at the two exits are EQUAL and all
//      three pushes precede the branch, so this is neither shrink-wrapped (28o) nor an `&&` (28m).
//      The first arm ends in `return`, so MSVC duplicates `pop edi / pop esi / pop ebx / ret`.
//  (4) THE DEPTH KEY IS THE LITERAL 1, not computed from anything.
void cWorldSnow::Render()
{
    sSnowFlake *rec = flakes;
    int i = 15;
    if (camera != gCurrentCamera) {
        do {
            ((cOverlay *)rec->a)->SetVisibility(0);
            rec++;
        } while (--i);
        return;
    }
    do {
        ((cOverlay *)rec->a)->SetVisibility(*(int *)((char *)rec + 0x14));
        rec++;
    } while (--i);
    gpRenderer->device->DrawBatch(4, 0, this, 1);
}

// cWorldSnow::Shutdown()  (OG 0x0046e5c0, 0x89; PS2 Shutdown__10cWorldSnowFv 0x26c6e0) -- free the 15 flake
// overlays (@+0x5c, stride 0x1c), return the live snow particles (+0x08 array, +0x0c count) to the manager and
// free the particle buffer, then unload the two snow textures (+0x14, +0x10).
void cWorldSnow::Shutdown()
{
    sSnowFlake *rec = flakes;
    int i = 0;
    do {
        ((cOverlay *)rec->a)->Free();
        i++;
        rec++;
    } while (i < 0xf);
    void **p = (void **)field8;
    int j = 0;
    if (fieldc > 0) {
        do {
            gParticleManager.FreeParticle((cParticle *)*p);
            j++;
            p++;
        } while (j < fieldc);
    }
    fieldc = 0;
    if (field8 != 0) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory((void *)field8);
    }
    field8 = 0;
    gpRenderer->UnloadTexture(field14, 1);
    gpRenderer->UnloadTexture(field10, 1);
}

// cEffectRenderer base subobject init (inlined into the derived ctor): install the base vtable and clear
// field8/fieldc + the 15 flake records. Being forceinline places this member-init BETWEEN the two vtable
// stores so the base store stays live (same lever as cWorldRain).
cEffectRenderer::cEffectRenderer()
{
    field8 = 0;
    fieldc = 0;
    for (int i = 0; i < 15; i++)
        flakes[i].a = 0;
}

// cWorldSnow::cWorldSnow(sInitSnow*, cCamera*)  (OG 0x0046d830; PS2 __ct__10cWorldSnow @0x26b300) --
// base-construct, install cWorldSnow vtable, seed the (even-masked) flake count from pInit->0x34, cache
// pInit->0x38 and the owning camera.
cWorldSnow::cWorldSnow(sInitSnow *pInit, cCamera *cam)
{
    fieldc = pInit->f34 & ~1;
    field4c = pInit->f38;
    camera = cam;
}

// Out-of-line so the vtable (and the ctor's vtable-pointer stores) are emitted; not a byte-match target.
void cWorldSnow::RenderDirectly(void *pView) { (void)pView; }

// cWorldSnowManager::Render()  (OG 0x0046ead0, 0x27 bytes; PS2 `Render__18cWorldSnowManagerFv` 0x26ceb0,
// 104B) -- draw every live per-camera snow child by dispatching cEffectChild::Render (vtable slot 2,
// `call [eax+8]`) on each.
//
// **THE MANAGER'S Render, NOT THE CHILD'S.** cWorldSnow::Render 0x0046e340 is the per-camera one and is
// already rowed separately; the two were checked against each other before this was banked.
//
// WHY IT IS Render AND NOT UpdateObject: PS2 Snow.cpp orders InitialiseObject 0x26cc20 ->
// UpdateObject(float) 0x26ce40 -> Render 0x26ceb0 -> ShutDownObject 0x26cf20, so BOTH middle functions
// would fall in this PC hole -- but the hole only holds ONE function (0x27 bytes, then filler). This one
// takes NO arguments (`c3`, not `c2 04 00`), so it cannot be UpdateObject(float); and it dispatches slot 2,
// which IS Render in the effect-child family. UpdateObject lives elsewhere on the PC and is still unrowed.
//
// EXTENT: 12 bytes of 0x90 leading filler (InitialiseObject ends 0x0046eac4, entry is 0x0046ead0); ends
// `c3` at +0x26. No jump table, no x87.
//
// **THE COUNT IS RE-READ EVERY ITERATION** (`mov eax,[ebx+0x68]` inside the loop), so it is a MEMBER read
// in the loop condition -- NOT hoisted into a local. That is the inverse of the "global read >1x = a LOCAL"
// lever, and writing it as a cached local would not match. The array walk is strength-reduced to a pointer
// (edi), while the induction variable esi stays a plain int compared against the re-read count.
void cWorldSnowManager::Render()
{
    for (int i = 0; i < count; i++)
        children[i]->Render();
}

// cWorldSnowManager::ShutDownObject()  (OG 0x0046eb00, slot 7; PS2 @0x26cf20) -- shut down and delete every
// per-camera child (highest index first), then run the cObject base teardown.
void cWorldSnowManager::ShutDownObject()
{
    for (int i = count - 1; i >= 0; i--) {
        children[i]->Shutdown();
        delete children[i];
    }
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cRegisterWorldSnow::MakeGameObj(type, pInit)  (OG 0x0046eb70; PS2 cRegisterWorldSnow @0x26d030) -- allocate
// and construct the snow manager from the spawn descriptor.
cWorldSnowManager *cRegisterWorldSnow::MakeGameObj(int type, void *pInit)
{
    (void)type;
    return new cWorldSnowManager((sInitSnow *)pInit);
}

// The three .rdata float constants the detail interpolation uses. Addresses read from the OG's masked
// operands; g_one52f2d0 (= 1.0f) is the same constant already named in PoolConstants.h/BuilderCommon.h.
extern float g_one52f2d0;   // 0x0052f2d0  (= 1.0f)
extern float g_pt15000001_52fa14;     // 0x0052fa14  low-detail slope
extern float g_fifth52f6e4;     // 0x0052f6e4  high-detail slope

// THE FOUR PLACEHOLDER HELPERS THAT USED TO SIT HERE WERE ALL ALREADY-NAMED FUNCTIONS, AND THREE OF THE
// FOUR ADDRESSES ENCODED IN THEIR NAMES WERE WRONG (corrected 2026-09-03 by reading the OG call sites in
// cWorldSnowManager::InitialiseObject 0x0046e9b0 instead of trusting the names):
//   Helper472dd0()      -> `call 004A2DD0` = cObjectList::GetpObjList()      (byte-DONE; ObjectList.h)
//   Helper4ab1c0()      -> `call 004AB1C0` = cObjectList::GetNumWorldCameras()   (the ONLY right one)
//   Helper472ec0(i)     -> `call 004AB220` = cObjectList::GetWorldCamera(int)
//   Helper4fd8c0(o, p)  -> `call 0046D830` = cWorldSnow::cWorldSnow(sInitSnow*, cCamera*) -- the ctor,
//                          a byte-DONE row of THIS FILE, which makes the alloc/if/else a `new` expression.
// 0x00472dd0 is not even a function: it is MID-BODY inside cExplosionSmokingDebris (the enclosing start is
// 0x00472d60), so a call there would pop the return address into esi. The sibling cWorldRainManager::
// InitialiseObject in src/rain/Rain.cpp -- same 0x114 extent, same shape -- was already written against the
// canonical names; this one had been left on invented placeholders. Nothing is unattributed here any more.
#include "ObjectList.h"   // cObjectList::GetpObjList (0x004a2dd0) / GetNumWorldCameras (0x004ab1c0)
                          // / GetWorldCamera (0x004ab220)

extern void *operator new(unsigned int size);              // 0x004a4190
inline void *operator new(unsigned int, void *p) { return p; }

// cWorldSnowManager::InitialiseObject()  (OG 0x0046e9b0, 0x147; PS2 0x0026cc20, vtable slot 4)
// Written 28g from the decode 28f banked on the status row -- the dump was NOT re-derived.
//
// **BUILD VARIANT: /Oy- . The OG opens `push ebp` / `mov ebp,esp` / `sub esp,12`, the 26d/26g
// frame-pointer signature. This is a FLAGS axis, not a source shape -- compiled with the default
// flags the prologue can never match.**
//
// SHAPES PINNED FROM THE OG:
//  (1) THREE 4-BYTE LOCALS, and [ebp-4] IS REUSED THREE WAYS: seeded with 1.0f by an INTEGER
//      immediate store (`mov dword ptr [ebp-4],0x3f800000`), later fed to `fild` as an int, and
//      finally used as the loop's walking pointer. One slot, three types.
//  (2) THE COUNT IS STORED THEN CLAMPED, NOT CLAMPED THEN STORED: `mov [esi+104],eax` comes BEFORE
//      the `jle`, and the clamp path re-stores the literal 4. It is then RE-READ at the loop bottom.
//  (3) A THREE-ARM INTERPOLATION on the renderer's detail level (@+0x4d0), arms pinned individually:
//      detail <= 6 uses `fsubr` (K2 - n*K1); detail >= 8 uses `fadd` (n*K3 + K2, with `add edi,-8`);
//      otherwise the 1.0f default from (1) is simply left in place.
//  (4) +0xa0 IS DIVIDED BY THE COUNT FIRST (`cdq` / `idiv`), stored back, and only then scaled by the
//      interpolated factor and converted with `fistp`.
//  (5) THE LOOP walks `children` with a POINTER in [ebp-4] and a SEPARATE counter in edi.
//  (6) **A LATENT NULL DEREFERENCE IN THE OG, REPRODUCED DELIBERATELY: when the allocation fails the
//      OG sets eax to 0 and FALLS INTO the shared tail that stores it and then dispatches through it
//      (`mov [ebx],eax / mov edx,[eax] / call [edx]`). Both arms converge on that tail; only eax
//      differs. This is faithful reconstruction, not a bug to fix (rule 18).**
void cWorldSnowManager::InitialiseObject()
{
    int   detail = *(int *)((char *)gpRenderer + 0x4d0);
    float f = 1.0f;

    cObjectList *list = cObjectList::GetpObjList();
    ((cObject *)this)->InitialiseObject();      // 0x004a2f10, already byte-matched

    count = list->GetNumWorldCameras();
    if (count > 4)
        count = 4;
    if (count == 0)
        return;

    int n = *(int *)((char *)this + 0xa0) / count;
    *(int *)((char *)this + 0xa0) = n;

    if (detail <= 6)
        f = g_one52f2d0 - (float)(6 - detail) * g_pt15000001_52fa14;
    else if (detail >= 8)
        f = (float)(detail - 8) * g_fifth52f6e4 + g_one52f2d0;

    // The OG converts with `fld [ebp-8]` / `fistp [ebp-4]`; a plain `(int)` cast emits a __ftol CALL
    // instead (measured: ours carried 7 direct calls to the OG's 6 and no fistp at all). Same lever and
    // same spelling as the byte-matched Rain twin -- and it only works written DIRECTLY in the body.
    // NOTE the operand order `f * (float)n`, also copied from the twin.
    float scaled = f * (float)n;
    int   r;
    __asm { fld   scaled
            fistp r }
    *(int *)((char *)this + 0xa0) = r;

    int i = 0;
    if (count > 0) {
        cEffectChild **p = children;
        do {
            void       *mem   = ::operator new(512);
            cWorldSnow *child = mem ? new (mem) cWorldSnow((sInitSnow *)((char *)this + 0x6c),
                                                           (cCamera *)list->GetWorldCamera(i)) : 0;
            *p = (cEffectChild *)child;
            ((cEffectChild *)child)->ev0();   // slot 0, dispatched through the fresh child's vtable
            i++;
            p++;
        } while (i < count);
    }
}

// gRegisterWorldSnow's file-scope dynamic initializer  (OG 0x0046eb50, 0x1a bytes; `ret` at 0x0046eb69,
// then SIX `90` before cRegisterWorldSnow::MakeGameObj at 0x0046eb70 -- the +0x20 spacing, CONFIRMED FROM
// THE BYTES.)
// ORACLE: LR2.MAP 2127 places gRegisterWorldSnow in `Snow.cpp`, this TU; the .bss line at 23837 gives the
// object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// The twenty-first instance of the 0x1a registration idiom and the TWELFTH in the absolute-addressing
// encoding: `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is forward (0x0046eb5f + 0x4e6a1 == 0x004bd200); direction carries no meaning.
//
// The pushed literal is at 0x00547194 and READS "cWorldSnow" -- as with Rain, the registry registers under
// the effect name while its factory at +0x20 builds a cWorldSnowManager. Recorded, not interpreted.
// **The match cannot confirm the string, nor WHICH FUNCTION this is: four of the five instructions are
// masked relocs (37m). Identity rests on FACTORY-0x20, the oracle TU, the decoded operands and the COFF
// relocation table.**
//
// The runtime object address 0x00571ba0 is taken from `mov ecx,<imm32>`. The stored vtable 0x00532b44 is
// the REGISTRY's own -- distinct from the cWorldSnowManager vtable ~0x532b1c this header records. NO SLOTS
// OF EITHER WERE READ.
//
// **SAME `virtual` OBSTRUCTION AS Rain (37o), SO THE SAME LOCAL-TYPE WORKAROUND.** include/Snow.h:63
// declares `virtual cWorldSnowManager *MakeGameObj(int, void *)` on cRegisterWorldSnow. Deriving a
// polymorphic struct from the non-polymorphic cClassRegistration would put the compiler vptr at offset 0
// and displace m_vt to +4 -- a wrong store the matcher CANNOT see, because that operand is a masked reloc.
// **37o called Rain "the only registry struct with a virtual"; THIS TICK FALSIFIES THAT -- there are at
// least two, and the pattern tracks the Rain/Snow effect-manager pair rather than being a one-off.**
// Dropping the `virtual` would re-mangle the byte-matched factory 0x0046eb70 and force a golden re-bless,
// so it is RAISED rather than done here.
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

extern int cRegisterWorldSnow_vt;      // 0x00532b44 -- slots NOT read

struct cRegisterWorldSnowReg : cClassRegistration {
    cRegisterWorldSnowReg();
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

inline cRegisterWorldSnowReg::cRegisterWorldSnowReg()
    : cClassRegistration((char *)"cWorldSnow")
{
}

cRegisterWorldSnowReg gRegisterWorldSnow;    // 0x00571ba0
