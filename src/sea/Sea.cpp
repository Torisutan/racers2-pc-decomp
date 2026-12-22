// Sea.cpp - cSea and its object-registry factory.

#include <math.h>
#include "Sea.h"
#include "MobilePhysics.h"   // cAtomPhysics::Physics30FPSRatio and Maths.h PI
#include "MathsConstants.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
extern void  operator delete(void *p);                         // 0x004a41b0

// The render group (+0x1bc) is torn down through its shared teardown helper (0x004a7cc0) before being freed.
#include "VertexBuffer.h"     // cVertexBuffer -- the +0x1c0 vertex buffer
#include "PrimitiveBuffer.h"  // cPrimitiveBuffer -- the +0x1c4 index buffer
#include "Terrain2.h"         // cTerrain2 (+0x248): m_physics, its cAtomPhysics base, m_occlusion
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)
#include "Renderer.h"
#include "Textures.h"          // cMaterialProps

// cSea::InitialiseObject()  (OG 0x004fde10, 0x50b bytes; PS2 0x0036a1b0, vtable slot 4) -- choose the size of the two
// meshes, cut the sea into grids, and load the material, the textures and one buffer of each kind that the grids are
// batched into. The vertex buffer gives the colour back in its own format.
void cSea::InitialiseObject()
{
    cMaterialProps props;
    cObject::InitialiseObject();

    wavePhase = 0.0f;
    threshold2 = 2.0f;
    packedColor.Convert(initData.colour);
    packedColor.a = 255;

    isHighDetail = 1;
    plainMesh.columns = 3;
    plainMesh.rows = 3;
    if (gpRenderer->m_detailLevel <= 2) {
        waveMesh.columns = 3;
        waveMesh.rows = 3;
        isHighDetail = 0;
    } else {
        waveMesh.columns = 9;
        waveMesh.rows = 9;
    }
    plainMesh.numVertices = plainMesh.columns * plainMesh.rows;
    waveMesh.numVertices = waveMesh.columns * waveMesh.rows;
    plainMesh.numIndices = (plainMesh.columns * 2 + 1) * (plainMesh.rows - 1);
    waveMesh.numIndices = (waveMesh.columns * 2 + 1) * (waveMesh.rows - 1);
    plainMesh.step = cTextureUV(1.0f / (plainMesh.columns - 1), 1.0f / (plainMesh.rows - 1));
    waveMesh.step = cTextureUV(1.0f / (waveMesh.columns - 1), 1.0f / (waveMesh.rows - 1));
    vertexCount = 0;
    vertexCapacity = waveMesh.numVertices * 16;
    indexCount = 0;
    indexCapacity = waveMesh.numIndices * 16;
    texelStep = 1.0f / 64.0f;
    CreateRequiredGrids();

    props.props.m_colour0 = sColour(0.0f, 0.0f, 0.0f, 0.0f);
    props.props.m_colour10 = sColour(0.0f, 0.0f, 0.0f, 0.0f);
    props.props.m_colour20 = sColour(0.0f, 0.0f, 0.0f, 0.0f);
    props.props.m_lightColour = sColour(0.0f, 0.0f, 0.0f, 0.0f);
    props.props.m_unknown40 = 0.0f;
    props.props.m_blendMode = 1;
    material = gpRenderer->LoadMaterial(&props, 1);
    tex1dc = tex1e0 = -1;
    tex1dc = gpRenderer->LoadTexture(initData.textureName.name, 0, -1, 1, 1);
    if (initData.secondaryTexture.name[0] != 0)
        tex1e0 = gpRenderer->LoadTexture(initData.secondaryTexture.name, 4, tex1dc, 1, 1);

    renderGroup = new cRenderGroup;
    renderGroup->SetMaterial(material);
    renderGroup->SetNumPrimitives(0);
    renderGroup->SetNumVertices(0);
    renderGroup->SetVertexBuffer(gpRenderer->CreateVertexBuffer(0xd, vertexCapacity, 1, 1));
    renderGroup->SetPrimitiveBuffer(gpRenderer->CreatePrimitiveBuffer(PRIMITIVE_TYPE_1, indexCapacity));
    renderGroup->m_textureBlends.Clear();
    renderGroup->m_textureBlends.AddBlend(0, tex1dc, 0, 3);
    if (tex1e0 != -1)
        renderGroup->m_textureBlends.AddBlend(4, tex1e0, 0, 3);
    renderGroup->SetFlag6(1);
    gpRenderer->FinaliseRenderGroup(*renderGroup);

    vertexBuffer = renderGroup->GetVertexBuffer();
    indexBuffer = renderGroup->GetPrimitiveBuffer();
    colorOffsetInVertex = vertexBuffer->GetColourOffset() - vertexBuffer->GetVectorOffset();
    texcoordOffsetInVertex = vertexBuffer->GetTextureCoordsOffset() - vertexBuffer->GetVectorOffset();
    vertexStride = vertexBuffer->GetVertexSize();
    if (vertexBuffer->Open(0, 1, 0, 0) == 1) {
        vertexBuffer->SetVertex(0);
        vertexBuffer->SetColour(packedColor);
        packedColor = *vertexBuffer->GetColour();
        vertexBuffer->Close(0);
    }
    UpdateObject(0.0f);
}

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
        renderGroup->SetNumVertices(vertexCount);
        renderGroup->SetNumPrimitives(indexCount - 3);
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

// cSea::RenderDirectly(void*)  (OG 0x004fe480, 0x17b; PS2 0x0036a890) -- open the vertex and index buffers, write every
// sea grid that the terrain's occlusion determiner does not hide (its four corner cells all hidden), and flush.
void cSea::RenderDirectly(void *)
{
    cSeaOcclusionView *det = (cSeaOcclusionView *)terrain->m_occlusion;

    vertexCount = 0;
    indexCount = 0;
    vertexBuffer->SetDirectAccess(1);
    indexBuffer->SetDirectAccess(1);
    vertexBuffer->Open(0, 0, 1, 0);
    indexBuffer->Open(0, 0, 1);
    vertexWriteCursor = vertexBuffer->GetVertexOffset(0) + vertexBuffer->GetVectorOffset();
    idxWriteCursor = indexBuffer->indexBase;

    if (det != 0) {
        cSeaGrid *g = buffer;
        for (int i = 0; i < gridCount; i++, g++) {
            int visible = 1;
            int vis = -1;
            if (g->flags & 0x20) {
                for (int j = 0; j < 4; j++)
                    vis &= det->GetTerrainGridVisibility(g->gx + (j & 1), g->gz + (j >> 1));
                if (vis & 6)
                    visible = 0;
            }
            if (visible)
                RenderGrid(g);
        }
    } else {
        int i;
        cSeaGrid *g;
        for (i = 0, g = buffer; i < gridCount; i++, g++)
            RenderGrid(g);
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

inline cRegisterSea::cRegisterSea()
    : cClassRegistration((char *)"cSea")
{
}

cRegisterSea gRegisterSea;   // 0x006f9ac0

