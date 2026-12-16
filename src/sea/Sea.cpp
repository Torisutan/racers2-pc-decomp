// Sea.cpp - cSea and its object-registry factory.

#include <math.h>
#include "Sea.h"
#include "MobilePhysics.h"   // cAtomPhysics::Physics30FPSRatio and Maths.h PI
#include "MathsConstants.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
extern void  operator delete(void *p);                         // 0x004a41b0
extern cRenderer *gpRenderer;                                  // *(cRenderer**)0x00549dfc

// The render group (+0x1bc) is torn down through its shared teardown helper (0x004a7cc0) before being freed.
#include "VertexBuffer.h"     // cVertexBuffer -- the +0x1c0 vertex buffer
#include "PrimitiveBuffer.h"  // cPrimitiveBuffer -- the +0x1c4 index buffer
#include "Terrain2.h"         // cTerrain2 (+0x248): m_physics, its cAtomPhysics base, m_occlusion
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// cSea::ShutDownObject()  (OG 0x004fe320, 0x89; PS2 ShutDownObject__4cSeaFv 0x36a6e0, vtable slot 7) -- tear
// down + free the render group (+0x1bc), unload the two sea textures (+0x1e0 then +0x1dc) and the material
// (+0x1d8), free the owned buffer (+0x1b4), then run the cObject base teardown.
void cSea::ShutDownObject()
{
    cRenderGroup *rg = renderGroup;
    if (rg != 0) {
        rg->~cRenderGroup();
        operator delete(rg);
        renderGroup = 0;
    }
    gpRenderer->UnloadTexture(tex1e0, 1);
    gpRenderer->UnloadTexture(tex1dc, 1);
    gpRenderer->UnloadMaterial(material);
    void *buf = buffer;
    if (buf != 0) {
        operator delete(buf);
        buffer = 0;
    }
    cObject::ShutDownObject();
}


// cSea::UpdateObject(float), PC 0x004fe3b0 / PAL 0x0036a770.
int cSea::UpdateObject(float)
{
    wavePhase += 0.02f * cAtomPhysics::Physics30FPSRatio;
    if (wavePhase > 2.0f * PI)
        wavePhase -= 2.0f * PI;

    sinAmp = initData.waveAmplitude * sinf(wavePhase);
    sinPhase075 = 0.075f * sinf(wavePhase);
    sinPhase1p015 = 0.15f * sinf(wavePhase + 1.0f);
    return 0;
}

// cSea::cSea(sInitSea *)  (PC 0x004fdd30) -- the descriptor is built empty and then replaced by the caller's.
#pragma auto_inline(off)
cSea::cSea(sInitSea *init) : cObject(9, init, 0)
{
    initData = *init;
    buffer = 0;
    m_unk1b8 = 0;
    renderGroup = 0;
    terrain = 0;
}
#pragma auto_inline(on)

// cRegisterSea::MakeGameObj(int, void*), PC 0x004ff880 / PAL 0x0036c2b0.
void *cRegisterSea::MakeGameObj(int, void *initData)
{
    return new cSea((sInitSea *)initData);
}

// PC 0x004ff8b0 / PAL 0x0036c5b0. Older sea records use the terrain as their parent.
int cRegisterSea::ConvertInitDataToNewFormat(void *data, unsigned int &, int version,
                                              unsigned int)
{
    if (version < 2) {
        sInitSea *init = (sInitSea *)data;
        init->owner = init->terrainName;
        return 1;
    }
    return 0;
}

// The vertex/index buffers at +0x1c0/+0x1c4 are the real cVertexBuffer / cPrimitiveBuffer (Sea.h; pinned by
// their vtable slot use), so no interface views are needed for them.

// TU-local VIEW of the terrain occlusion determiner -- RenderDirectly drives exactly one leg of it.
// This is a VIEW, NOT A SHADOW: the canonical struct is `cOcclusionDeterminer` in include/TerrainOcclusion.h
// (5 includers), and this file deliberately does not include it, exactly as it already views cRenderer
// through `cSeaRendererView` rather than pulling the real class in.
// DEFERRED, recorded on purpose: fold GetTerrainGridVisibility into the canonical cOcclusionDeterminer when
// Terrain Oclusion.cpp is opened, and re-gate that header's five dependent dirs then rather than now.
struct cSeaOcclusionView {
    // 0x004d42e0, `ret 8`, thiscall. IDENTIFIED THIS TICK from the call site below: it is asked about the
    // FOUR CORNERS of a cell (x = gx + (j&1), z = gz + (j>>1)) and the answers are AND-ed together, which is
    // a terrain-grid visibility query. It is also the ONLY unassigned (int,int) MEMBER in Terrain
    // Oclusion.cpp -- ExitGridCheck / InvisibleGridCheck / ProcessTerrainCell are free functions and
    // GetGridInfo takes three arguments.
    int GetTerrainGridVisibility(int gx, int gz);
};
// FlushVertexBatch's two queries are cAtomPhysics slot 6 GetRotationMat (on the terrain's m_physics,
// cObject+0x54) and slot 5 GetPosition (on the terrain's own cAtomPhysics base at +0x58), fed to
// cRenderer::SetWorldMatrix (emitted slot 12); the submit is slot 19 ProcessAndRenderGeometry.

// cSea::Render()  (OG 0x004fe440, 0x35 bytes; PS2 0x36a840, vtable slot 12) -- hand the sea's batch to the
// render context, but only once the resource block @+0x248 exists.
//
// SIZE CONFIRMED: `ret` at 0x004fe474, 0x004fe475..0x004fe47f is `90` padding, next function 0x004fe480 --
// exactly 0x35.
//
// FOURTH MEMBER OF THE DrawBatch FAMILY (FlameTrail mode 4 with a trailing -1; cShootingStars mode 5 -1;
// cWeaponOilslick mode 3 with a literal 0x64). This one is mode 5 with **-3**, and the -3 is the honest
// read: the sea batches TRIANGLES, and FlushVertexBatch right below writes its primitive count as
// `indices - 3` from the same counter. The family gives the call shape and nothing else -- every immediate
// here came off the listing and is corroborated by the PS2 twin.
//
// PARKED at 38.3% skeleton / 55.3% regnorm / 100% control flow, OG 25 insns vs ours 22. THE SAME FLOOR AS
// cShootingStars::Render 0x00479a90 (39.0%), and a PREDICTION OF MINE FAILED HERE IN A USEFUL WAY.
//
// I expected this one to match BECAUSE `this` is used twice (the +0x248 guard reads it, DrawBatch takes it),
// reasoning that two uses would justify the OG's `push esi / mov esi,ecx` where cShootingStars' single use
// could not. Wrong. **Being used twice is not sufficient to force a callee-saved register -- the value must
// be live ACROSS A CALL.** Here `this` is dead the moment it is pushed as an argument, so no call crosses its
// live range and VC6 correctly parks it in EDX, a scratch register needing no save. The OG's compiler spent
// ESI on it anyway.
//
// The signature is the documented genuine floor, not an ordering defect: the OG spends THREE callee-saved
// registers (esi + ebx + edi, the latter two shrink-wrapped inside the `if`) against our two, hence 25 insns
// vs 22. It also emits a redundant `mov edx,eax` to move the device out of EAX -- the same surplus-pressure
// tell cShootingStars::Render has. Two source shapes measured (implicit `this`, and an explicit `char *t =
// (char *)this` mirroring FlushVertexBatch below) fold to byte-identical output, and a five-backend sweep
// (base/sp5/rtm/pack/pack5) is flat at 38.3%.
//
// `dev` is a LOCAL because the OG loads gpRenderer->device ONCE and then uses it four times (field1c,
// field14, the vtable and the receiver) -- the documented condition for a local to change codegen.
void cSea::Render()
{
    if (terrain) {
        sRenderContext *dev = gpRenderer->device;
        dev->DrawBatch(5, 0, this, (dev->field1c - 3) << dev->field14);
    }
}

// cSea::FlushVertexBatch()  (OG 0x004fe600, 0xfa; PS2 FlushVertexBatch__4cSeaFv 0x36aac0) --
// body-confirmed. If any indices were queued (+0x21c > 0): unlock both buffers, stamp the
// primitive block at +0x1bc with the vertex count (+0x214) and the triangle count (indices - 3),
// set the world matrix from the terrain (its physics body's rotation + its own position; 07.12.2026, was
// misread as a material/texture pair) and submit the block, then re-lock both buffers. Either way the
// counters are reset and the vertex-buffer write cursor (+0x25c) and index-buffer state (+0x244)
// are re-cached.
void cSea::FlushVertexBatch()
{
    if (indexCount > 0) {
        indexBuffer->Close(1, 0);
        vertexBuffer->Close(1);
        renderGroup->f2 = vertexCount;
        renderGroup->f0 = indexCount - 3;
        Matrix *rot = terrain->m_physics->GetRotationMat();
        gpRenderer->SetWorldMatrix(rot, terrain->GetPosition());
        gpRenderer->ProcessAndRenderGeometry(*renderGroup);
        vertexBuffer->Open(0, 0, 1, 0);
        indexBuffer->Open(0, 0, 1);
    }
    vertexCount = 0;
    indexCount = 0;
    vertexWriteCursor = vertexBuffer->GetVertexOffset(0) + vertexBuffer->GetVectorOffset();
    idxWriteCursor = indexBuffer->indexBase;
}

// cSea::RenderDirectly(void*)  (OG 0x004fe480, 0x17b; PS2 RenderDirectly__4cSeaFPv 0x36a890) -- vtable
// slot 13. Open both buffers, walk the grid array at +0x1b4, submit every cell the occlusion determiner
// does not reject, flush, then close both buffers.
//
// IDENTITY IS VTABLE-ANCHORED (tick 173): slot 13 of the cSea vtable at 0x005372b0, with the table pinned
// to the cObject layout by BOTH anchor slots (slot1 cObject::StoreSubFrameState 0x004a3010, slot18
// cObject::LinkToOcclusion 0x004a30e0) BEFORE the index was read.
//
// **The `void *` argument is NEVER READ** -- nothing in the body touches the incoming stack slot. The
// signature is still (void*) because the terminator is `ret 4` and slot 13 is RenderDirectly(void*).
//
// The occlusion determiner is fetched ONCE at the top, from the resource block at +0x248 (+0x4a84 within
// it), and kept in a callee-saved register across every call below -- which is why it is a named local
// here rather than re-read at the `if`. The null test is `cmp ebp,ebx` against the zero already in ebx.
//
// The re-read of the count `*(int *)(t + 0x1c8)` in BOTH loop conditions is deliberate and matches the
// OG: it reloads the member at the bottom of every iteration (`mov ecx,[esi+456]`) instead of hoisting it,
// so the source must put the member -- not a local -- in the condition.
void cSea::RenderDirectly(void *)
{
    // FALSIFIED 2026-09-02 (tick 174): moving these two stores ABOVE the `det` local, to try to make the
    // zero constant the earlier allocation candidate, scored 79.1% vs 79.8% and took INSERT 1 -> 5.
    // Declaration order does NOT steer which callee-saved register holds the zero here. Do not re-try.
    cSeaOcclusionView *det = (cSeaOcclusionView *)terrain->m_occlusion;

    vertexCount = 0;
    indexCount = 0;
    vertexBuffer->SetDirectAccess(1);
    indexBuffer->SetDirectAccess(1);
    vertexBuffer->Open(0, 0, 1, 0);
    indexBuffer->Open(0, 0, 1);

    vertexWriteCursor = vertexBuffer->GetVertexOffset(0) + vertexBuffer->GetVectorOffset();
    idxWriteCursor = indexBuffer->indexBase;

    // The grid pointer is read SEPARATELY IN EACH ARM because the OG reads it separately in each arm
    // (`mov ebp,[esi+436]` appears twice). FALSIFIED 2026-09-02 (tick 174): hoisting it to a single
    // declaration above the `if` scored 69.0% against 79.8% -- LOGIC 24 -> 39, INSERT 1 -> 6, and the
    // instruction count moved AWAY from the OG's 130 (128 -> 125), because the single read deletes a block
    // the OG has. Its control flow reached 100%, which is exactly the trap: THE CF GAIN WAS BOUGHT BY
    // DELETING REAL WORK. Do not re-try, and do not trust CF alone.
    if (det != 0) {
        cSeaGrid *g = buffer;
        for (int i = 0; i < gridCount; i++) {
            // `or ebx,-1` then AND of the four corner answers: any corner that reports bits 1|2 vetoes
            // the cell. The flag gate is `test al,32` on the byte at +27.
            //
            // FALSIFIED 2026-09-02 (tick 174): hoisting this to function scope as `int vis = 0;` -- to test
            // whether the OG's `xor ebx,ebx` at [#5] is a SOURCE-LEVEL zero that would claim ebx -- was
            // completely INERT: 79.8%, and byte-for-byte the same DIFF COMPOSITION (LOGIC 24 / INSERT 1 /
            // DELETE 3). VC6 folds a source zero straight into its own zero-constant web. That is the
            // POSITIVE result of the experiment: [#5] is the compiler materialising a constant, not a
            // variable, so no source placement can steer which register holds it. Do not re-try.
            int vis = -1;
            if ((g->flags & 0x20) != 0) {
                for (int j = 0; j < 4; j++)
                    vis &= det->GetTerrainGridVisibility(g->gx + (j & 1), g->gz + (j >> 1));
            }
            if ((vis & 6) == 0)
                RenderGrid(g);
            g++;
        }
    } else {
        cSeaGrid *g = buffer;
        for (int i = 0; i < gridCount; i++) {
            RenderGrid(g);
            g++;
        }
    }

    FlushVertexBatch();
    indexBuffer->Close(1, 0);
    vertexBuffer->Close(1);
    indexBuffer->SetDirectAccess(0);
    vertexBuffer->SetDirectAccess(0);
}

// cRegisterSea::cRegisterSea()  (OG 0x004ff860, 0x1a bytes; `ret` at 0x004ff879, then SIX `90` before
// MakeGameObj at 0x004ff880). ORACLE: LR2.MAP lists gRegisterSea and pRegisterSea in `Sea.cpp`, this TU.
//
// The fifth instance of the 0x1a registration idiom (cRegisterMiniFig 0x0043c590, cRegisterFlare
// 0x0043c5e0, cRegisterFlareCircle 0x0043c730, cRegisterSkeleton 0x004c2d70, cRegisterSpinner
// 0x004d7840): run the cClassRegistration base ctor with the registry name, then overwrite the base
// vtable with this class's own.
//
// The pushed literal is at 0x0054b9c4 and READS "cSea".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration that this is the right class, independent of the codegen: MakeGameObj immediately after
// pushes 0x260, the cSea object size this header already records.
extern int cRegisterSea_vt;      // 0x00537304, registration vtable identity for the relocation checker

inline cRegisterSea::cRegisterSea()
    : cClassRegistration((char *)"cSea")
{
}

cRegisterSea gRegisterSea;   // 0x006f9ac0

