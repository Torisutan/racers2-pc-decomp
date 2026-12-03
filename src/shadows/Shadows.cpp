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

// ---- cModel::ReadShadowInfo scaffolding (this TU is its LR2.MAP owner) ----
#include "Models.h"        // cModel (ReadShadowInfo is a cModel method)
#include "File.h"          // cFile::Read / SeekCurrent
#include "MemorySystem.h"  // cMemorySystem::GetMemorySys()->GetMemoryHigh (shadow face/edge tables)
#include <string.h>      // memcpy -- the two variable-length shadow-table copies the OG inlines

extern void *operator new(unsigned int size);   // engine op-new (0x004a4190)

// The renderer god-object @0x00549dfc viewed for shadow use: slot 100 (byte +0x190) is the
// shadow-volumes-available query; PrepareShadow (0x004be650, non-virtual direct call) builds the
// shared shadow-render material the first time. Placeholder-virtual; only slot 100 is real.
struct cRendererShadow {
    virtual int q00(); virtual int q01(); virtual int q02(); virtual int q03(); virtual int q04();
    virtual int q05(); virtual int q06(); virtual int q07(); virtual int q08(); virtual int q09();
    virtual int q10(); virtual int q11(); virtual int q12(); virtual int q13(); virtual int q14();
    virtual int q15(); virtual int q16(); virtual int q17(); virtual int q18(); virtual int q19();
    virtual int q20(); virtual int q21(); virtual int q22(); virtual int q23(); virtual int q24();
    virtual int q25(); virtual int q26(); virtual int q27(); virtual int q28(); virtual int q29();
    virtual int q30(); virtual int q31(); virtual int q32(); virtual int q33(); virtual int q34();
    virtual int q35(); virtual int q36(); virtual int q37(); virtual int q38(); virtual int q39();
    virtual int q40(); virtual int q41(); virtual int q42(); virtual int q43(); virtual int q44();
    virtual int q45(); virtual int q46(); virtual int q47(); virtual int q48(); virtual int q49();
    virtual int q50(); virtual int q51(); virtual int q52(); virtual int q53(); virtual int q54();
    virtual int q55(); virtual int q56(); virtual int q57(); virtual int q58(); virtual int q59();
    virtual int q60(); virtual int q61(); virtual int q62(); virtual int q63(); virtual int q64();
    virtual int q65(); virtual int q66(); virtual int q67(); virtual int q68(); virtual int q69();
    virtual int q70(); virtual int q71(); virtual int q72(); virtual int q73(); virtual int q74();
    virtual int q75(); virtual int q76(); virtual int q77(); virtual int q78(); virtual int q79();
    virtual int q80(); virtual int q81(); virtual int q82(); virtual int q83(); virtual int q84();
    virtual int q85(); virtual int q86(); virtual int q87(); virtual int q88(); virtual int q89();
    virtual int q90(); virtual int q91(); virtual int q92(); virtual int q93(); virtual int q94();
    virtual int q95(); virtual int q96(); virtual int q97(); virtual int q98(); virtual int q99();
    virtual int ShadowVolumesAvailable();   // slot 100 (byte +0x190)
    void PrepareShadow();                   // 0x004be650 (non-virtual direct call)
};
// The global is gpRenderer (from Renderer.h, included above). `gRendererShadow` was a second symbol
// on 0x00549dfc; the VIEW TYPE stays, reached by cast (alias collapse 2026-07-30).

// cModel::ReadShadowInfo(cFile&, tag, size)  (OG 0x004c6e80, 0x15e bytes; PS2 cModel::ReadShadowInfo 0x267a60) —
// consume a SHA0 chunk. Only when the renderer reports shadow volumes available (slot 100 == 1): build the shared
// shadow material (PrepareShadow), allocate a 0x38-byte shadow-info record (@this+0x28), and stream in its face
// table (count @rec+0xc, faces @rec+4, stride 0xc) then edge table (count @rec+8, edges @rec+0, stride 0x24),
// mark the model shadowable (@this+4). Otherwise skip the chunk. `rec` is re-read from this+0x28 per access.
void cModel::ReadShadowInfo(cFile &f, unsigned tag, int size)
{
#define REC (*(char **)((char *)this + 0x28))
    if (tag == 0x30414853) {           // 'SHA0'
        if (((cRendererShadow *)gpRenderer)->ShadowVolumesAvailable() == 1) {
            ((cRendererShadow *)gpRenderer)->PrepareShadow();
            char *rec = (char *)::operator new(0x38);
            if (rec != 0) {
                *(int *)(rec + 0x00) = 0;
                *(int *)(rec + 0x04) = 0;
                *(int *)(rec + 0x08) = 0;
                *(int *)(rec + 0x0c) = 0;
                *(int *)(rec + 0x10) = 1;
                *(float *)(rec + 0x14) = 1.0f;
                *(float *)(rec + 0x18) = 1.0f;
                *(int *)(rec + 0x1c) = 0;
                *(int *)(rec + 0x20) = 0;
                *(int *)(rec + 0x24) = 0;
                *(int *)(rec + 0x28) = -1;
                *(int *)(rec + 0x2c) = 0;
                *(int *)(rec + 0x30) = 0;
                *(int *)(rec + 0x34) = 0;
            } else {
                rec = 0;
            }
            *(char **)((char *)this + 0x28) = rec;
            f.Read(REC + 0xc, 4, 1);
            cMemorySystem *ms = cMemorySystem::GetMemorySys();
            *(void **)(REC + 4) = ms->GetMemoryHigh(*(int *)(REC + 0xc) * 0xc, "Shadow face info");
            f.Read(*(void **)(REC + 4), *(int *)(REC + 0xc) * 0xc, 1);
            f.Read(REC + 8, 4, 1);
            ms = cMemorySystem::GetMemorySys();
            *(void **)REC = ms->GetMemoryHigh(*(int *)(REC + 8) * 0x24, "Shadow edge info");
            f.Read(*(void **)REC, *(int *)(REC + 8) * 0x24, 1);
            *(unsigned int *)(REC + 0x30) |= 1 << *(int *)(REC + 0x34);
            *(int *)(REC + 0x34) += 1;
            *(int *)((char *)this + 4) = 1;
        } else {
            f.SeekCurrent(size);
        }
    }
#undef REC
}


// ---------------------------------------------------------------------------------------------------
// cModel::DeleteShadowInfo  (OG 0x004c6c90)
//
// MOVED HERE FROM src/models/Models.cpp AT t1239. It is the third entry of the nine-long
// Shadows.cpp run documented at the top of this file (PS2 0x00267600), so this file is its home;
// it had been in Models.cpp because cModel is declared there, which is a CLASS argument and not a
// COMPILAND one.
//
// Its tail call goes to 0x004be860, which moved the other way in the same tick (to
// src/render/Renderer.cpp, Renderer.cpp's own compiland). The view below is a DECLARATION only --
// one definition, in that file, reached across the TU boundary exactly as before.

void operator delete(void *p);   // 0x004a41b0

// The global resource manager singleton (@0x549dfc) viewed for its render-buffer refcount.
// [declared-only] here -- the definition of Fn4be860 lives in src/render/Renderer.cpp.
// (The `[declared-only]` marker is load-bearing: check_dup_addr.py treats a standalone comment
//  carrying an `(OG <addr>)` marker as a DEFINITION mark, and this file only calls the body.)
struct cResMgr {
    void Fn4be860();                           // 0x004be860
};

// cModel::DeleteShadowInfo()  (OG 0x004c6c90, 0xc1 bytes) — drop one reference on the model's shadow-info
// block (@+0x28; refcount slot @si+0x34). When the slot's alloc-bit (bit si->f34 in the mask @si+0x30) is
// still set, clear it and — if the whole mask is now empty — free the two shadow buffers @si+0 / @si+4 via
// the model memory system. Then, if the texture-bit (mask @si+0x2c) is set, unload the shadow texture @si+0x28
// through the global resource manager. When the refcount slot @si+0x34 hits 0 the block is deleted and the
// pointer nulled. Finally release the model's render buffers (Fn4be860). All this->0x28 re-reads are kept
// as fresh reloads (the intervening FreeMemory/GetMemorySys calls clobber the cached pointer) — matches the OG.
void cModel::DeleteShadowInfo()
{
    int si = *(int *)((char *)this + 0x28);
    if (si != 0) {
        *(int *)(si + 0x34) = *(int *)(si + 0x34) - 1;
        si = *(int *)((char *)this + 0x28);
        if (*(int *)(si + 0x34) <= 0x1f) {
            unsigned u = 1u << *(int *)(si + 0x34);
            if ((u & *(unsigned *)(si + 0x30)) != 0) {
                *(unsigned *)(si + 0x30) = ~u & *(unsigned *)(si + 0x30);
                if (*(int *)(*(int *)((char *)this + 0x28) + 0x30) == 0) {
                    if (*(int *)(*(int *)((char *)this + 0x28)) != 0) {
                        cMemorySystem *m = cMemorySystem::GetMemorySys();
                        m->FreeMemory(*(void **)(*(int *)((char *)this + 0x28)));
                    }
                    if (*(int *)(*(int *)((char *)this + 0x28) + 4) != 0) {
                        cMemorySystem *m = cMemorySystem::GetMemorySys();
                        m->FreeMemory(*(void **)(*(int *)((char *)this + 0x28) + 4));
                    }
                }
            }
            si = *(int *)((char *)this + 0x28);
            if ((*(unsigned *)(si + 0x2c) & (1u << *(int *)(si + 0x34))) != 0)
                gpRenderer->UnloadTexture(*(int *)(si + 0x28), 1);
            if (*(int *)(*(int *)((char *)this + 0x28) + 0x34) == 0) {
                operator delete(*(void **)((char *)this + 0x28));
                *(int *)((char *)this + 0x28) = 0;
            }
        }
        ((cResMgr *)gpRenderer)->Fn4be860();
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

struct sShadowInfo {
    int   f00, f04, f08, f0c;
    int   f10;              // seeded to 1 by ReadShadowInfo
    float f14, f18;         // seeded to 1.0f
    int   f1c, f20, f24;
    int   f28;              // the shadow texture handle, seeded to -1
    int   f2c, f30, f34;
    sShadowInfo &operator=(const sShadowInfo &o);   // 0x004c6d60
};

// 0x004c0ec0 is the ONE-ARGUMENT overload cRenderer::LoadTexture(int) (banked DONE in
// src/textures/Textures.cpp). include/Renderer.h declares only the five-argument overload, so this TU
// reaches it through a cast-only local view -- the same idiom src/fonts/Fonts.cpp:82 uses. A cast-only
// view adds no symbol and no layout.
struct cShadowTexLoader { int LoadTexture(int idx); };   // 0x004c0ec0, via ((cShadowTexLoader *)gpRenderer)

sShadowInfo &sShadowInfo::operator=(const sShadowInfo &o)
{
    f08 = o.f08;
    f0c = o.f0c;
    f10 = o.f10;
    f28 = o.f28;
    f2c = 0;
    f30 = 0;
    f34 = 0;
    if (o.f28 != -1) {
        ((cShadowTexLoader *)gpRenderer)->LoadTexture(f28);
        f2c = f2c | (1 << f34);
    }
    if (o.f04 != 0) {
        cMemorySystem *m = cMemorySystem::GetMemorySys();
        f04 = (int)m->GetMemoryHigh(f0c * 0xc, "Shadow face info");
        m = cMemorySystem::GetMemorySys();
        f00 = (int)m->GetMemoryHigh(f08 * 0x24, "Shadow edge info");
        memcpy((void *)f00, (const void *)o.f00, f08 * 0x24);
        memcpy((void *)f04, (const void *)o.f04, f0c * 0xc);
        f30 = f30 | (1 << f34);
    }
    f34 = f34 + 1;
    return *this;
}
