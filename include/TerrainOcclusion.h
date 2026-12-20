// Terrain Oclusion.cpp — cOcclusionDeterminer (per-world terrain visibility/occlusion determiner; a singleton
// pointed to by cOcclusionDeterminer::pOcclusionDeter @0x0067bafc). PS2 oracle: Terrain Oclusion.cpp / cOcclusionDeterminer (LR2.MAP),
// ctor __ct__20cOcclusionDeterminerFPcR9cTerrain2ii, dtor __dt__20cOcclusionDeterminerFv. Non-polymorphic (the
// dtor restores no vtable). Owned + torn down by cTerrain2::ShutDownObject (Teardown-then-delete @0x4c900e).

#ifndef LR2_TERRAINOCCLUSION_H
#define LR2_TERRAINOCCLUSION_H

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)

#include "Maths.h"   // Vector / Quaternion (the determiner's world placement)
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// [inferred] cObject::IsVisible indexes eight-byte records, then packed two-bit
// visibility results by the object's byte/shift pair.
struct sOcclusionResultTable {
    unsigned char *states;
    int unknown4;
};

// cOcclusionDeterminer — the terrain occlusion state. Only the fields the destructor frees are mapped.
// The two-bit visibility states. Names [inferred].
enum eOcclusionState {
    kOcclusionVisible      = 0,   // the cell's ground can be seen
    kOcclusionGroundHidden = 1,   // only what stands on it can be seen
    kOcclusionHidden       = 2    // nothing can be seen
};
// cOcclusionGridInfo (PS2 SetupCornersWithIncrement__18cOcclusionGridInfoFP6Vectorf): one grid cell's
// record. cOcclusionDeterminer::grids[0] is an array of them -- both binaries index it `* 0x20` -- and
// SetupCornersWithIncrement seeds `out` with the cell's eight local-space corners. Field names [inferred].
// SetupGridInformation 0x004d3590 builds the centre/half-extent pair from a min (+0) / max (+0x10) box.
struct cOcclusionGridInfo {
    Vector m_center;         // +0x00
    float  m_radius;         // +0x0c
    Vector m_halfExtent;     // +0x10
    int    m_state;          // +0x1c
    void SetupCorners(Vector *out);                           // 0x004d5cd0 (PS2 0x0030fb20)
    void SetupCornersWithIncrement(Vector *out, float inc);   // 0x004d5da0 (PS2 0x0030fbc0)
};
struct cOcclusionDeterminer {
    struct cTerrain2 *m_terrain;       // +0x00  the terrain it judges (ExitGridCheck 0x004d3e60 GetGridInfo on it) [name inferred]
    char   pad04[0x10 - 0x04];
    // Layout from GetWorldGridCoordinates (PC 0x004d5c30 / PS2 0x30fa50, identical offsets). Names [inferred].
    Vector     m_position;             // +0x10  world translation added to every corner
    char       pad1c[0x34 - 0x1c];
    Quaternion m_orientation;          // +0x34  world rotation (Matrix = Quaternion per corner)
    char       pad44[0x68 - 0x44];
    // Per-level grid-info arrays; grids[0] is indexed as cOcclusionGridInfo records (stride 0x20). Sixteen
    // slots: +0xa8 is NOT a seventeenth pointer but the z-shift both binaries read as a shift count.
    cOcclusionGridInfo *grids[16];     // +0x68..+0xa7 (grids[0..count-1] freed by the dtor)
    unsigned int m_rowShift;           // +0xa8  log2 of the level-0 row width: index = x + (z << m_rowShift)
    void  *bufac;                      // +0xac  buffer (unconditional free)
    sOcclusionResultTable *m_resultTables; // +0xb0, PC 0x004aa540 / PAL 0x00218910
    int    unknownb4;                     // +0xb4, not read by this consumer
    unsigned char *m_visibilityData;   // +0xb8  two bits per cell, for every viewing cell [inferred]
    char   padbc[0xc0 - 0xbc];
    int    count;                      // +0xc0  live grid count
    int    m_visibilityBytes;          // +0xc4  size of m_visibilityData [inferred]
    float  m_viewerIncrement;          // +0xc8  raises the viewing cell's top corners [inferred]
    float  m_cellIncrement;            // +0xcc  passed to SetupCornersWithIncrement
    int    m_width;                    // +0xd0  cells along x [inferred]
    int    m_depth;                    // +0xd4  cells along z [inferred]
    char   padd8[0xe8 - 0xd8];
    int    m_gridsPerCell;             // +0xe8  terrain grids along each side of a level-0 cell [inferred]
    char   padec[0xf4 - 0xec];
    unsigned int m_levelShift;         // +0xf4  world-grid -> level-0 cell shift (gx >> m_levelShift)
    void  *buff8;                      // +0xf8  buffer (conditional free)
    char   padfc[0x100 - 0xfc];
    void  *buf100;                     // +0x100 buffer (conditional free)
    char   pad104[0x1a0 - 0x104];
    void  *rg1a0;                      // +0x1a0 render group (Teardown + delete)

    ~cOcclusionDeterminer();           // 0x004d34d0  __dt__20cOcclusionDeterminerFv
    // LR2.MAP GetGridInfo__20cOcclusionDeterminerFiii (multidef = in-class; PS2 copy 0x0030d360, PC inlines it).
    cOcclusionGridInfo *GetGridInfo(int level, int x, int z)
    {
        return &grids[level][x + (z << (m_rowShift - level))];
    }
    void SetupGridInformation(struct cTerrain2 &terrain);   // 0x004d3590 (PS2 0x0030cec0)
    // Point the determiner at the camera being made current. Named by the PS2 twin of cCamera::Use
    // (SetViewpoint__20cOcclusionDeterminerFR7cCamera); thiscall, one pushed arg. [declared-only]
    void SetViewpoint(struct cCamera &cam);   // 0x004d3a60
    // PS2 CompareGridToFrustum__20cOcclusionDeterminerFP18cOcclusionGridInfo: returns 0 / 4 / 8 (inside /
    // outside / straddling), which CreateViewingFrustumInformation stores at grid+0x1c and recurses on 8.
    int  CompareGridToFrustum(cOcclusionGridInfo *grid);                 // 0x004d4520
    void CreateViewingFrustumInformation(int level, int x, int z);       // 0x004d48e0 (PS2 ...Fiii; names [inferred])
    // LR2.MAP GetGridCluster__20cOcclusionDeterminerFii (stripped on PS2: inlined into ExitGridCheck and
    // SetupVisibleGridList). Scans the +0xf8 records (count +0xfc) for (x, z), returns the record's +0xc or 0.
    int  GetGridCluster(int x, int z);                                  // 0x004d3e10 (return type, names [inferred])
    // Returns how cell (gx, gz) looks from cell (viewX, viewZ): an eOcclusionState.
    int  CreateStaticInformation2(struct cTerrain2 &terrain, int gx, int gz, int viewX, int viewZ); // 0x004d5310
    void GetPolygons(struct cTerrain2 &terrain, int gx, int gz, int &count);  // 0x004d54f0
    int  IsPolygonBackFacing(int polygon, Vector &point);                     // 0x004d5720
    void SaveInformation(char *fileName);     // 0x004d5e50
    int  LoadInformation(char *fileName);     // 0x004d5f30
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

    // The singleton. A STATIC MEMBER, not a free global: LR2.MAP lists
    // `003A2CC8 00000004 .sbss cOcclusionDeterminer::pOcclusionDeter (Terrain Oclusion.cpp)`.
    static cOcclusionDeterminer *pOcclusionDeter;   // 0x0067bafc
};

#endif // LR2_TERRAINOCCLUSION_H
