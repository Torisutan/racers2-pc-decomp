// Particles.cpp — cParticleManager pool + renderer registry (PC reconstruction).
// PS2 oracle: Particles.cpp. See include/Particles.h for layout/anchors. Backend: base (SP6 9782) /O2.

#include "Particles.h"
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys()->FreeMemory + ::operator delete

// The particle pool. DEFINED HERE as its single LR2.MAP owner (`gParticleManager ... found in
// Particles.cpp`, PS2 .bss 172 bytes -- zero-initialised, no user-declared ctor). Declared
// `extern` in include/Particles.h, which the effect TUs include.
cParticleManager gParticleManager;              // 0x0067a318  (LR2.MAP .bss, 0xac bytes modelled)

// cParticleManager::GetObjectSize()  (OG 0x004bd3b0; PS2 cParticleManager::GetObjectSize) -- the object size.
int cParticleManager::GetObjectSize()
{
    return 0xac;
}

// cParticleManager::UpdateObject(float)  (OG 0x004bd3c0, 0x2e; PS2 0x002c5d00, vtable slot 6) -- tick
// every registered renderer, then report "handled" by returning 1.
//
// THREE SHAPES PINNED FROM THE OG, ALL LOAD-BEARING:
//  (1) A WALKING POINTER *AND* A SEPARATE INDEX, BOTH LIVE (the 27j lever). The OG seeds
//      `lea edi,[ebx+92]` and `xor esi,esi`, then each iteration does `mov ecx,[edi]` / `inc esi` /
//      `add edi,4` / `cmp esi,eax`. An `renderers[i]` subscript would fold both into one indexed
//      addressing mode (`[ebx+esi*4+0x5c]`) and lose edi entirely.
//  (2) THE COUNT IS RE-READ EVERY ITERATION -- `mov eax,dword ptr [ebx+88]` sits INSIDE the loop body,
//      after the virtual call. Do not hoist it into a local; the call could change it, and the OG
//      reloads accordingly (the un-hoisting lever, 26a/26j/27j).
//  (3) THE `dt` PARAMETER IS DEAD. It is never read -- the OG only balances it with `ret 4`.
//
// The dispatch is `mov eax,[ecx]` / `call dword ptr [eax+4]` = VTABLE SLOT 1 on the renderer. Since
// cEffectRenderer is opaque in the header (only pointers are ever stored), the slot is reached through
// a .cpp-LOCAL placeholder-virtual view rather than by giving the shared type virtuals it must not have.
struct cEffectRendererVt {
    virtual void Slot0();          // slot 0 -- unused here, present only to place Update at +4
    virtual void Update();         // slot 1 -- `call dword ptr [eax+4]`
    virtual void Render();         // slot 2 -- `call dword ptr [eax+8]` (added 28q; appending a slot
                                   // AFTER Update cannot move Update's +4, so the byte-matched
                                   // UpdateObject above is unaffected -- the gate confirms it)
};

#include "Renderer.h"        // cRenderer spine
#include "RenderBatchVT.h"   // cRenderBatchVT -- placeholder view of cRenderer's vtable; SetBatchMode @+0x124
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

// The object hanging off gpRenderer+0x80, reached only through its vtable SLOT 1. Its class is
// unattributed, so this stays a .cpp-local placeholder view rather than an invented name.
struct sParticleBatchTargetVt { virtual void Slot0(); virtual void Slot1(); };

// cParticleManager::Render()  (OG 0x004bd3f0, 0x8e = 46 insns, no padding -- the row's size was flagged
// UNVERIFIED by the 28i sweep and is CONFIRMED here by byte accounting; vtable slot 2).
// Owner Particles.cpp, read from the row.
//
// SHAPES PINNED FROM --dump-og:
//  (1) `call dword ptr [eax+292]` is +0x124 = cRenderBatchVT::SetBatchMode, ALREADY MODELLED in
//      include/RenderBatchVT.h as slot 73. Four calls: 0 to open, a CONDITIONAL 14, then 5, then 6.
//  (2) THE TWO 10-BYTE STORES AT +1224/+1228 HOLD LITERAL 0 -- read out of the image, not assumed
//      to be relocs (the 28l lesson: a masked operand is not automatically an address).
//  (3) THE LOOP IS 28a's BYTE-MATCHED SHAPE REUSED: index and walking pointer both live
//      (`inc esi` alongside `add edi,4`), with rendererCount RE-READ at the bottom of every pass.
//  (4) ONE exit, so no epilogue question arises.
void cParticleManager::Render()
{
    cRenderer *r = gpRenderer;
    ((cRenderBatchVT *)r)->SetBatchMode(0);
    *(int *)((char *)r + 1224) = 0;
    *(int *)((char *)r + 1228) = 0;
    ((sParticleBatchTargetVt *)*(void **)((char *)r + 0x80))->Slot1();
    if (*(int *)((char *)r + 1224) != 0)
        ((cRenderBatchVT *)r)->SetBatchMode(14);
    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(5);

    cEffectRenderer **pp = renderers;
    for (int i = 0; i < rendererCount; ++i, ++pp)
        ((cEffectRendererVt *)*pp)->Render();

    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(6);
}

int cParticleManager::UpdateObject(float dt)
{
    cEffectRenderer **pp = renderers;
    for (int i = 0; i < rendererCount; ++i, ++pp)
        ((cEffectRendererVt *)*pp)->Update();
    return 1;
}

// cParticleManager::RegisterRenderer(cEffectRenderer*)  (OG 0x004bd480, 0x14 bytes) — append to the
// renderer array. PS2 twin cParticleManager::RegisterRenderer 0x002c5e60.
void cParticleManager::RegisterRenderer(cEffectRenderer *r)
{
    renderers[rendererCount] = r;
    rendererCount++;
}

// cParticleManager::UnregisterRenderer(cEffectRenderer*)  (OG 0x004bd4a0, 0x43 bytes) — linear
// search for `r`, then compact the array over the hole. PS2 twin 0x002c5e80.
void cParticleManager::UnregisterRenderer(cEffectRenderer *r)
{
    // FUNCTIONAL FLOOR (behaviorally exact): MSVC PEELS the first search iteration (loads renderers[0] into a
    // 3rd callee-saved reg, `mov ebx,[ecx+0x5c]`) where the OG's build did a tight `cmp [esi],edi` loop with no
    // peel. Invariant across all backends and the do-while+goto restructure (which only nudged 76->78%). Same
    // class as the WeaponsManager store-on-found search floors -- a compiler loop-peel choice, not source-steerable.
    int count = rendererCount;
    int i = 0;
    if (count > 0) {
        cEffectRenderer **pp = renderers;
        while (*pp != r) {
            i++;
            pp++;
            if (count <= i)
                return;
        }
        count--;
        rendererCount = count;
        if (i < count) {
            cEffectRenderer **q = &renderers[i];
            do {
                i++;
                *q = q[1];
                q++;
            } while (i < rendererCount);
        }
    }
}

// cParticleManager::GetParticle()  (OG 0x004bd4f0, 0x91 bytes) — pop the free-list head, link it in
// at the active-list head, and reset its fields to defaults. Returns 0 when the pool is empty.
// PS2 twin cParticleManager::GetParticle 0x002c5f00.
cParticle *cParticleManager::GetParticle()
{
    int zero = 0;
    cParticle *p = freeHead;
    if (p == (cParticle *)zero)
        return 0;
    freeHead = p->next;
    p->next = activeHead;
    p->prev = (cParticle *)zero;
    if (activeHead != (cParticle *)zero)
        activeHead->prev = p;
    activeHead = p;

    int *f = (int *)p;
    int neg = -1;
    f[7] = neg;           // +0x1c
    f[3] = neg;           // +0x0c
    int one = 0x3f800000; // 1.0f
    f[0xe] = one;         // +0x38
    f[0xf] = one;         // +0x3c
    f[0xd] = one;         // +0x34
    f[0x12] = zero;       // +0x48
    f[0] = zero;          // +0x00
    f[0x11] = zero;       // +0x44
    f[0x10] = zero;       // +0x40
    f[1] = zero;          // +0x04
    f[2] = zero;          // +0x08
    return p;
}

extern void operator delete(void *);   // engine op-delete (OG FUN_004a41b0)
extern void *operator new(unsigned int);  // engine op-new (OG FUN_004a4190)

// cParticleManager::InitialiseObject()  (OG 0x004bd2e0, ~0x9a bytes) — allocate the 4000-slot
// particle pool (0x68 bytes/slot), construct each slot's inner array, then thread every slot onto the
// free list (prev/next @ +0x60/+0x64) with the tail's next nulled. Name [inferred].
// FUNCTIONAL FLOOR (34.6%/CF-93, behaviorally exact, all 5 backends): whole-function register
// COLORING differs -- OG parks `prev` in ebp and `this` in ebx; MSVC assigns them otherwise. Same
// class as the LoadNPCs ebp/ebx coloring floor. Logic verified against the OG disassembly.
void cParticleManager::InitialiseObject()
{
    int prev = 0;
    ParticlePoolPreInit();
    char *pool = (char *)::operator new(0x65900);
    if (pool != 0) {
        int *p = (int *)(pool + 0x20);
        int n = 4000;
        do {
            *p = 0;
            ArrayConstruct(p + 1, 8, 2, TrivialElementCtor);
            p[0x10] = 0;
            p[0x11] = 0;
            p += 0x1a;
            n--;
        } while (n != 0);
    }
    poolBase = pool;
    activeHead = 0;
    freeHead = (cParticle *)pool;

    int cur = (int)pool;
    int n = 4000;
    do {
        *(int *)(cur + 0x60) = prev;
        *(int *)(cur + 0x64) = cur + 0x68;
        n--;
        prev = cur;
        cur = cur + 0x68;
    } while (n != 0);
    *(int *)((char *)poolBase + 0x658fc) = 0;
}


// cParticleManager::ShutDownObject()  (OG 0x004bd380, 0x29 bytes; PS2 0x002c5ca0, vtable slot 7) -- the REAL
// ShutDownObject: free the particle-pool allocation @+0x9c, then chain to the cObject base ShutDownObject.
struct cObjShutdownBase { void ShutDownObject(); };   // 0x004a2fe0 cObject::ShutDownObject (base)
void cParticleManager::ShutDownObject()
{
    if (poolBase != 0) {
        ::operator delete(poolBase);
        poolBase = 0;
    }
    ((cObjShutdownBase *)this)->ShutDownObject();
}



// cParticleManager::FreeParticle(cParticle*)  (OG 0x004bd590, 0x3e bytes) — unlink from the active
// list, push onto the free list. PS2 twin cParticleManager::FreeParticle 0x002c5fe0.
void cParticleManager::FreeParticle(cParticle *p)
{
    if (p != 0) {
        cParticle *next = p->next;
        cParticle *prev = p->prev;
        if (next != 0)
            next->prev = prev;
        if (prev != 0)
            prev->next = next;
        else
            activeHead = next;
        cParticle *fh = freeHead;
        p->prev = 0;
        p->next = fh;
        freeHead = p;
    }
}

// t1299 DEPARTURE NOTE [renamed-from]: the FOUR bodies that opened Renderer.cpp's run --
//   0x004bd5e0 InitConst67a3cc (the shared-header 2*PI constant, i.e. the TU MARKER)
//   0x004bd5f0 InitialiseRenderCache / 0x004bd6d0 FreeRenderCache / 0x004bd710 ClearRenderCache
// -- USED TO BE DEFINED HERE and now live in src/render/Renderer.cpp. The move was owed since
// t1189 and deferred there in as many words ("gets its own tick"); t1247 named it a FILING debt.
//
// WHY THEY WERE NEVER THIS TU'S: LR2.MAP attests `Clear__12cRenderCacheFv (func,global) found in
// Renderer.cpp` -- out-of-line, exactly one compiland -- and the marker wall agrees: between the
// 2*PI marker at 0x004bd5e0 and the next at 0x004becd0 there are 26 bodies, and every attested
// one says Renderer.cpp -- 22 attested, 20 of them (func,global) and 2 COMDATs, which cannot
// vote (t1298). This file's own run ENDS at 0x004bd590.
//
// THE OLD ARGUMENT FOR KEEPING THE MARKER HERE WAS CIRCULAR, AND THIS IS WHY IT IS RECORDED:
// it read "the owning .obj is settled by CONTAINMENT: this sits between two byte-DONE rows of
// this file, 0x004bd590 and 0x004bd5f0" -- but 0x004bd5f0 was itself misfiled, so the argument
// used the error as its own evidence. A containment argument is only as good as the filing of
// its endpoints, and a MARKER is a WALL: it is the boundary, never something contained by it.
//
// This note is a HISTORICAL reference, not a claim on those addresses.
