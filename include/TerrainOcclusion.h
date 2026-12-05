// Terrain Oclusion.cpp — cOcclusionDeterminer (per-world terrain visibility/occlusion determiner; a singleton
// pointed to by pOcclusionDeter @0x0067bafc). PS2 oracle: Terrain Oclusion.cpp / cOcclusionDeterminer (LR2.MAP),
// ctor __ct__20cOcclusionDeterminerFPcR9cTerrain2ii, dtor __dt__20cOcclusionDeterminerFv. Non-polymorphic (the
// dtor restores no vtable). Owned + torn down by cTerrain2::ShutDownObject (Teardown-then-delete @0x4c900e).

#ifndef LR2_TERRAINOCCLUSION_H
#define LR2_TERRAINOCCLUSION_H

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)

#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// [inferred] cObject::IsVisible indexes eight-byte records, then packed two-bit
// visibility results by the object's byte/shift pair.
struct sOcclusionResultTable {
    unsigned char *states;
    int unknown4;
};

// cOcclusionDeterminer — the terrain occlusion state. Only the fields the destructor frees are mapped.
struct cOcclusionDeterminer {
    char   pad00[0x68];
    void  *grids[(0xac - 0x68) / 4];   // +0x68..+0xab  (inline grid-info buffer array; grids[0..count-1] freed)
    void  *bufac;                      // +0xac  buffer (unconditional free)
    sOcclusionResultTable *m_resultTables; // +0xb0, PC 0x004aa540 / PAL 0x00218910
    int    unknownb4;                     // +0xb4, not read by this consumer
    void  *bufb8;                      // +0xb8  buffer (unconditional free)
    char   padbc[0xc0 - 0xbc];
    int    count;                      // +0xc0  live grid count
    char   padc4[0xf8 - 0xc4];
    void  *buff8;                      // +0xf8  buffer (conditional free)
    char   padfc[0x100 - 0xfc];
    void  *buf100;                     // +0x100 buffer (conditional free)
    char   pad104[0x1a0 - 0x104];
    void  *rg1a0;                      // +0x1a0 render group (Teardown + delete)

    ~cOcclusionDeterminer();           // 0x004d34d0  __dt__20cOcclusionDeterminerFv
    // Point the determiner at the camera being made current. Named by the PS2 twin of cCamera::Use
    // (SetViewpoint__20cOcclusionDeterminerFR7cCamera); thiscall, one pushed arg. [declared-only]
    void SetViewpoint(struct cCamera &cam);   // 0x004d3a60
    // Fill `out` with the eight world-space corners of grid (gx, gz). [PS2 0x30fa50]
    int  GetWorldGridCoordinates(int gx, int gz, struct Vector *out);   // 0x004d5c30
    // The occlusion-determiner side of the link/relink pair. Both are thiscall with the SAME three pushed
    // args: a pointer into the object's render sub-object (+0x9c off the object at its +0x48), a radius
    // float, and the position at +0x4c. LinkToOcclusion reads the radius fresh and caches it at +0x50;
    // RelinkToOcclusion reuses that cached value.
    // [declared-only; masked reloc. NAME INFERRED -- no oracle line maps this address.]
    //
    // THERE IS ONLY ONE FUNCTION HERE. A second declaration
    //     void LinkMobile(void *renderInfo, float radius, void *pos);   // 0x004d3fc0
    // sat beside this one until 2026-09-03 and was WRONG TWICE OVER: 0x004d3fc0 is not a function start
    // at all -- it falls INSIDE the `fild dword ptr [esp+20h]` at 0x004d3fbe -- and there was never a
    // second callee to name, because BOTH callers reach THIS address. Read from the two OG bodies:
    //     cObject::LinkToOcclusion        0x004a30e0 -> `004a310c: call 004D40A0`
    //     cGeneralMobile::RelinkToOcclusion 0x004bcf30 -> `004bcf49: call 004D40A0`
    // ⚠ So the `Re` in RelinkMobile is NOT evidence of a relink-only role -- the name is inferred and the
    // function serves the initial link as well. Do not read intent into it.
    void RelinkMobile(void *renderInfo, float radius, void *pos);   // 0x004d40a0
                                                                    // <- cObject::LinkToOcclusion AND
                                                                    //    cGeneralMobile::RelinkToOcclusion
};

extern cOcclusionDeterminer *pOcclusionDeter;   // *(cOcclusionDeterminer**)0x0067bafc — the singleton

#endif // LR2_TERRAINOCCLUSION_H
