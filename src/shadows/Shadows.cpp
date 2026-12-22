// Shadows.cpp — cRenderer's projected-terrain-shadow surface of LR2.MAP's Shadows.cpp .obj (PC /
// Direct3D8 reconstruction). PS2 oracle: Shadows.cpp (LR2.MAP, class cRenderer). Byte-match target,
// base (SP6) backend.
//
// ⛔⛔ CORRECTED AT t1238. This header used to say: "Opened 2026-07-08 by the render/textures
// de-dup: AddTerrainToShadowList was reconstructed in src/render/PCRendering.cpp as a naming-session
// byproduct but belongs to the Shadows.cpp .obj, not Rendering.cpp. Moved here so one OG .obj maps
// to one src file." **THE ORACLE SAYS RENDERER.CPP**, so that move fixed one one-.obj-one-src
// violation by creating another:
//
//     AddTerrainToShadowList__9cRendererFP9cTerrain2       (func,global) found in Renderer.cpp
//     RemoveTerrainFromShadowList__9cRendererFP9cTerrain2  (func,global) found in Renderer.cpp
//     PS2 .text 0x2F7620 / 0x2F7650 -- inside Renderer.cpp's block, NOT Shadows.cpp's
//     (Shadows.cpp's own .text is 0x265FB0..0x2686A0, nine functions, listed below).
//
// Both moved to src/render/Renderer.cpp at t1238, where four of their six PC neighbours
// (0x004be460 ConvertHSVToBGR, 0x004be650 InitialiseProjectedShadows, ...) already live.
//
// ⭐ THE EVIDENCE THAT SETTLES THIS TU: Shadows.cpp's nine oracle .text entries and their PC
// addresses form a NINE-LONG ORDER-PRESERVING RUN, the whole compiland in order on both sides --
//     0x004c5bb0 ProduceShadowInfo     0x00265FB0      0x004c6fe0 RenderShadowTexture  0x00267C40
//     0x004c6980 BuildShadowVolume     0x00267230      0x004c75d0 SetDimensions        0x00268570
//     0x004c6c90 DeleteShadowInfo      0x00267600      0x004c7700 SetNoOffset          0x00268690
//     0x004c6d60 sShadowInfo::operator= 0x00267720     0x004c7740 GetCorners           0x002686A0
//     0x004c6e80 ReadShadowInfo        0x00267A60
// -- so this TU is 0x004c5bb0..0x004c77d4 and nothing outside that span belongs in this file.
// ⚠ The Ghidra render-naming pass had listed Add/RemoveTerrainShadowList among "Shadows.cpp
// methods"; that list was the evidence for the old move, and it was wrong.

typedef unsigned long DWord;

// cRenderer god-object spine (this TU owns the shadow-list slice: terrainShadowList @+0x4c4).
#include "Renderer.h"
#include "MathsConstants.h"

// ---- cModel::ReadShadowInfo scaffolding (this TU is its LR2.MAP owner) ----
#include "Models.h"        // cModel (ReadShadowInfo is a cModel method)
#include "RenderObject.h"  // cBoundingBox
#include "ShadowInfo.h"    // sShadowInfo (cModel::m_shadowInfo @+0x28)
#include "File.h"          // cFile::Read / SeekCurrent
#include "MemorySystem.h"  // cMemorySystem::GetMemorySys()->GetMemoryHigh (shadow face/edge tables)
#include <string.h>      // memcpy -- the two variable-length shadow-table copies the OG inlines
#include "FMemcpy.h"     // fmemcpy -- sShadowInfo::operator=

extern void *operator new(unsigned int size);   // engine op-new (0x004a4190)

// The global is gpRenderer (from Renderer.h, included above). `gRendererShadow` was a second symbol
// on 0x00549dfc; the VIEW TYPE stays, reached by cast (alias collapse 2026-07-30).

// cModel::ReadShadowInfo(cFile&, tag, size)  (OG 0x004c6e80, 0x15e bytes; PS2 cModel::ReadShadowInfo 0x267a60) —
// consume a SHA0 chunk. Only when the renderer reports shadow volumes available (slot 100 == 1): build the shared
// shadow material (PrepareShadow), allocate a 0x38-byte shadow-info record (@this+0x28), and stream in its face
// table (count @rec+0xc, faces @rec+4, stride 0xc) then edge table (count @rec+8, edges @rec+0, stride 0x24),
// mark the model shadowable (@this+4). Otherwise skip the chunk. `rec` is re-read from this+0x28 per access.
void cModel::ReadShadowInfo(cFile &f, unsigned tag, int size)
{
    if (tag == 0x30414853) {           // 'SHA0'
        if (gpRenderer->UsesShadowVolumes() == 1) {
            gpRenderer->InitialiseProjectedShadows();
            m_shadowInfo = new sShadowInfo;
            f.Read(&m_shadowInfo->m_numFaces, 4, 1);
            cMemorySystem *ms = cMemorySystem::GetMemorySys();
            m_shadowInfo->m_faces = ms->GetMemoryHigh(m_shadowInfo->m_numFaces * 0xc, "Shadow face info");
            f.Read(m_shadowInfo->m_faces, m_shadowInfo->m_numFaces * 0xc, 1);
            f.Read(&m_shadowInfo->m_numEdges, 4, 1);
            ms = cMemorySystem::GetMemorySys();
            m_shadowInfo->m_edges = ms->GetMemoryHigh(m_shadowInfo->m_numEdges * 0x24, "Shadow edge info");
            f.Read(m_shadowInfo->m_edges, m_shadowInfo->m_numEdges * 0x24, 1);
            m_shadowInfo->m_allocMask |= 1 << m_shadowInfo->m_refCount;
            m_shadowInfo->m_refCount += 1;
            m_solidShadow = 1;
        } else {
            f.SeekCurrent(size);
        }
    }
}


// ---------------------------------------------------------------------------------------------------
// cModel::DeleteShadowInfo  (OG 0x004c6c90)
//
// MOVED HERE FROM src/models/Models.cpp AT t1239. It is the third entry of the nine-long
// Shadows.cpp run documented at the top of this file (PS2 0x00267600), so this file is its home;
// it had been in Models.cpp because cModel is declared there, which is a CLASS argument and not a
// COMPILAND one.
//
// Its tail call goes to 0x004be860 (cRenderer::ShutdownProjectedShadows), which moved the other way in the same tick (to
// src/render/Renderer.cpp, Renderer.cpp's own compiland). The view below is a DECLARATION only --
// one definition, in that file, reached across the TU boundary exactly as before.

void operator delete(void *p);   // 0x004a41b0


// cModel::DeleteShadowInfo()  (OG 0x004c6c90, 0xc1 bytes) — drop one reference on the model's shadow-info
// block (@+0x28; refcount slot @si+0x34). When the slot's alloc-bit (bit si->f34 in the mask @si+0x30) is
// still set, clear it and — if the whole mask is now empty — free the two shadow buffers @si+0 / @si+4 via
// the model memory system. Then, if the texture-bit (mask @si+0x2c) is set, unload the shadow texture @si+0x28
// through the global resource manager. When the refcount slot @si+0x34 hits 0 the block is deleted and the
// pointer nulled. Finally release the renderer's projected-shadow resources
// (cRenderer::ShutdownProjectedShadows, 0x004be860). All this->0x28 re-reads are kept
// as fresh reloads (the intervening FreeMemory/GetMemorySys calls clobber the cached pointer) — matches the OG.
void cModel::DeleteShadowInfo()
{
    if (m_shadowInfo != 0) {
        m_shadowInfo->m_refCount = m_shadowInfo->m_refCount - 1;
        if (m_shadowInfo->m_refCount <= 0x1f) {
            unsigned u = 1u << m_shadowInfo->m_refCount;
            if ((u & m_shadowInfo->m_allocMask) != 0) {
                m_shadowInfo->m_allocMask = ~u & m_shadowInfo->m_allocMask;
                if (m_shadowInfo->m_allocMask == 0) {
                    if (m_shadowInfo->m_edges != 0) {
                        cMemorySystem *m = cMemorySystem::GetMemorySys();
                        m->FreeMemory(m_shadowInfo->m_edges);
                    }
                    if (m_shadowInfo->m_faces != 0) {
                        cMemorySystem *m = cMemorySystem::GetMemorySys();
                        m->FreeMemory(m_shadowInfo->m_faces);
                    }
                }
            }
            if ((m_shadowInfo->m_texMask & (1u << m_shadowInfo->m_refCount)) != 0)
                gpRenderer->UnloadTexture(m_shadowInfo->m_texture, 1);
            if (m_shadowInfo->m_refCount == 0) {
                operator delete(m_shadowInfo);
                m_shadowInfo = 0;
            }
        }
        gpRenderer->ShutdownProjectedShadows();
    }
}


// ---------------------------------------------------------------------------------------------------
// sShadowInfo::operator=(const sShadowInfo &)  (OG 0x004c6d60, 0x120 bytes; PS2 0x00267720)
//
// Fourth entry of the nine-long Shadows.cpp run documented at the top of this file. It is NOT a
// whole-struct copy: four dwords are field-copied (+0x8/+0xc/+0x10/+0x28), three are zeroed
// (+0x2c/+0x30/+0x34), five are left untouched (+0x14..+0x24), and the two heap tables @+0x00/+0x04 are
// freshly allocated and then copied (+0x08 * 0x24 and +0x0c * 0xc bytes). The gate tests the SOURCE's
// +0x04 only -- when o.f04 == 0 the whole alloc/copy half is skipped and the destination keeps its stale
// tables (an OG behaviour, reproduced as-is, not "fixed"); +0x00 is never tested. There is also no free()
// of the destination's existing tables -- an OG leak, reproduced as-is.
//
// +0x2c / +0x30 / +0x34 are [inferred] texture-mask / alloc-mask / refcount (from the DONE
// DeleteShadowInfo below); the refcount is ALSO the shift count for both mask bits and is bumped
// unconditionally on both paths.
//
// sShadowInfo is a .cpp-LOCAL view here, deliberately: the spine has no sShadowInfo (the owning compiland
// keeps its own at src/models/Models.cpp, whose size comment states 0x38), and hoisting it to include/
// would trip the dup-type ratchet. Both views state the same 14 dwords, so the mangled name -- and the
// cast call at src/models/Models.cpp:1135 -- still line up. sizeof 0x38 is attested independently by the
// `push 0x38 / call operator new` inside the byte-PASS ReadShadowInfo above.

// (sShadowInfo now lives in include/ShadowInfo.h -- hoisted 2026-12-04, both local views retired.)


sShadowInfo &sShadowInfo::operator=(const sShadowInfo &o)
{
    m_numEdges = o.m_numEdges;
    m_numFaces = o.m_numFaces;
    m_enabled = o.m_enabled;
    m_texture = o.m_texture;
    m_texMask = 0;
    m_allocMask = 0;
    m_refCount = 0;
    if (o.m_texture != -1) {
        gpRenderer->LoadTexture(m_texture);
        m_texMask = m_texMask | (1 << m_refCount);
    }
    if (o.m_faces != 0) {
        cMemorySystem *m = cMemorySystem::GetMemorySys();
        m_faces = m->GetMemoryHigh(m_numFaces * 0xc, "Shadow face info");
        m = cMemorySystem::GetMemorySys();
        m_edges = m->GetMemoryHigh(m_numEdges * 0x24, "Shadow edge info");
        fmemcpy(m_edges, o.m_edges, m_numEdges * 0x24);
        fmemcpy(m_faces, o.m_faces, m_numFaces * 0xc);
        m_allocMask = m_allocMask | (1 << m_refCount);
    }
    m_refCount = m_refCount + 1;
    return *this;
}

// sShadowInfo::SetNoOffset()  (PC 0x004c7700, PAL 0x00268690) -- centre the shadow on the model's origin.
void sShadowInfo::SetNoOffset()
{
    m_offset = Vector(0.0f, 0.0f, 0.0f);
}

// PC 0x004c75d0, PAL 0x00268570 -- fit the shadow to a model's box: half extents scaled by (sx, sz), centre on
// the ground plane.
void sShadowInfo::SetDimensions(cBoundingBox &box, float sx, float sz)
{
    Vector low(2147483647.0f, 2147483647.0f, 2147483647.0f);
    Vector high(-2147483647.0f, -2147483647.0f, -2147483647.0f);
    for (int i = 0; i < 8; ++i) {
        if (low.x > box.m_corners[i].x) low.x = box.m_corners[i].x;
        if (low.y > box.m_corners[i].y) low.y = box.m_corners[i].y;
        if (low.z > box.m_corners[i].z) low.z = box.m_corners[i].z;
        if (high.x < box.m_corners[i].x) high.x = box.m_corners[i].x;
        if (high.y < box.m_corners[i].y) high.y = box.m_corners[i].y;
        if (high.z < box.m_corners[i].z) high.z = box.m_corners[i].z;
    }
    float halfX = (high.x - low.x) * 0.5f;
    float halfZ = (high.z - low.z) * 0.5f;
    m_offset = Vector(halfX + low.x, 0.0f, halfZ + low.z);
    m_halfX = halfX * sx;
    m_halfZ = halfZ * sz;
}

// PC 0x004c7740, PAL 0x002686a0 -- the four ground corners, as a strip.
void sShadowInfo::GetCorners(Vector *out)
{
    out->x = m_offset.x - m_halfX;
    out->y = 0.0f;
    out->z = m_offset.z + m_halfZ;
    out++;
    out->x = m_offset.x + m_halfX;
    out->y = 0.0f;
    out->z = m_offset.z + m_halfZ;
    out++;
    out->x = m_offset.x - m_halfX;
    out->y = 0.0f;
    out->z = m_offset.z - m_halfZ;
    out++;
    out->x = m_offset.x + m_halfX;
    out->y = 0.0f;
    out->z = m_offset.z - m_halfZ;
}
