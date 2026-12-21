// Terrain Oclusion.cpp — cOcclusionDeterminer (per-world terrain visibility/occlusion determiner; a singleton
// pointed to by cOcclusionDeterminer::pOcclusionDeter @0x0067bafc). PS2 oracle: Terrain Oclusion.cpp / cOcclusionDeterminer (LR2.MAP),
// ctor __ct__20cOcclusionDeterminerFPcR9cTerrain2ii, dtor __dt__20cOcclusionDeterminerFv. Non-polymorphic (the
// dtor restores no vtable). Owned + torn down by cTerrain2::ShutDownObject (Teardown-then-delete @0x4c900e).

#ifndef LR2_TERRAINOCCLUSION_H
#define LR2_TERRAINOCCLUSION_H

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)

#include "Maths.h"   // Vector / Quaternion (the determiner's world placement)
#include "CullingPlanes.h"   // cCullingPlanes -- m_frustum @+0x108
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// [inferred] cObject::IsVisible indexes eight-byte records, then packed two-bit
// visibility results by the object's byte/shift pair.
struct sOcclusionResultTable {
    unsigned char *states;
    int unknown4;
};

// One +0xf8 record (16 bytes): the cell and the exit cluster it belongs to. SetupVisibleGridList reads x/z,
// GetGridCluster 0x004d3e10 returns m_cluster for a matching x/z. Names [inferred].
struct sOcclusionGridCell {
    int x;            // +0x0
    int z;            // +0x4
    int m_unknown8;   // +0x8
    int m_cluster;    // +0xc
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
// cOcclusionLink (PS2 GetOcclusionLink__20cOcclusionDeterminerFRC6VectorfR14cOcclusionLink): where an object's
// visibility lives -- the level whose result table holds it, the bit shift and the byte index of its two-bit
// state in that table. It is exactly cObject's +0x4c block (m_occlState / m_occl4d / m_occl4e), which
// cObject::IsVisible reads back as states[index] >> shift. Field names [inferred].
struct cOcclusionLink {
    signed char    m_level;      // +0  -2 = not linked (GetOcclusionLink's default), else a grid level
    unsigned char  m_shift;      // +1  (cell & 3) * 2
    short          m_index;      // +2  cell >> 2
};
// One record of the +0xac per-level table (8 bytes; both builds read only the signed byte at +5, the row
// shift of that level's result table). Names [inferred].
struct sOcclusionLevelInfo {
    int         m_unknown0;
    signed char m_unknown4;
    signed char m_rowShift;      // +5  cell index = x + (z << m_rowShift)
    short       m_unknown6;
};

struct cOcclusionDeterminer {
    struct cTerrain2 *m_terrain;       // +0x00  the terrain it judges (ExitGridCheck 0x004d3e60 GetGridInfo on it) [name inferred]
    int    m_active;                   // +0x04  GetOcclusionLink does nothing unless this is 1 [inferred]
    int    m_transformed;              // +0x08  1: world points are first moved into the terrain's frame [inferred]
    char   pad0c[0x10 - 0x0c];
    // Layout from GetWorldGridCoordinates (PC 0x004d5c30 / PS2 0x30fa50, identical offsets). Names [inferred].
    Vector     m_position;             // +0x10  world translation added to every corner
    Vector     m_offset;               // +0x1c  subtracted after the rotation (GetOcclusionLink) [inferred]
    Vector     m_cellOrigin;           // +0x28  x/z of the level-0 grid boxes' frame (GetOcclusionLink) [inferred]
    Quaternion m_orientation;          // +0x34  world rotation (Matrix = Quaternion per corner)
    Matrix     m_rotation;             // +0x44  inverse placement rotation; GetOcclusionLink applies it with *= [inferred]
    // Per-level grid-info arrays; grids[0] is indexed as cOcclusionGridInfo records (stride 0x20). Sixteen
    // slots: +0xa8 is NOT a seventeenth pointer but the z-shift both binaries read as a shift count.
    cOcclusionGridInfo *grids[16];     // +0x68..+0xa7 (grids[0..count-1] freed by the dtor)
    unsigned int m_rowShift;           // +0xa8  log2 of the level-0 row width: index = x + (z << m_rowShift)
    sOcclusionLevelInfo *bufac;        // +0xac  per-level table (unconditional free; record type above)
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
    char   padd8[0xe0 - 0xd8];
    float  m_invCellX;                 // +0xe0  1 / level-0 cell size along x (GetOcclusionLink) [inferred]
    float  m_invCellZ;                 // +0xe4  ... along z [inferred]
    int    m_gridsPerCell;             // +0xe8  terrain grids along each side of a level-0 cell [inferred]
    char   padec[0xf4 - 0xec];
    unsigned int m_levelShift;         // +0xf4  world-grid -> level-0 cell shift (gx >> m_levelShift)
    // +0xf8..+0x107 MODELLED 21.12.2026 from SetupVisibleGridList (PC 0x004d3f00 / PS2 0x0030da40): the grid
    // cells to test (16-byte records, x/z first, cluster id at +0xc -- GetGridCluster scans the same table)
    // and the per-frame list of visible cells it fills, each a pointer into the +0xac level table. Both
    // are freed by the dtor. Names [inferred].
    sOcclusionGridCell *m_gridCells;   // +0xf8
    int    m_numGridCells;             // +0xfc
    sOcclusionLevelInfo **m_visibleGrids; // +0x100
    int    m_numVisibleGrids;          // +0x104
    // +0x108: the viewer's frustum in the terrain's frame, a cCullingPlanes (normals +0x108, points +0x150, end
    // cursor +0x198, count +0x19c = 5), built by CreateViewingFrustumInformation(cCamera&) 0x004d46a0 and tested
    // by CompareGridToFrustum 0x004d4520. Name [inferred].
    cCullingPlanes m_frustum;          // +0x108
    void  *rg1a0;                      // +0x1a0 render group (Teardown + delete)
    char   pad1a4[0x1ac - 0x1a4];
    struct cSourceVertexBuffer *m_gridVertices;    // +0x1ac  one terrain grid's vertices (GetPolygons) [inferred]
    struct cSourceVertexBuffer *m_polygonVertices; // +0x1b0  four corners per quad of the cell (GetPolygons) [inferred]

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
    int  GetOcclusionLink(const Vector &pos, float radius, cOcclusionLink &link);   // 0x004d40a0 (PS2 0x0030dc60)
    int  CreateViewingFrustumInformation(struct cCamera &cam);           // 0x004d46a0 (PS2 0x0030e3f0)
    void CreateViewingFrustumInformation(int level, int x, int z);       // 0x004d48e0 (PS2 ...Fiii; names [inferred])
    // LR2.MAP GetGridCluster__20cOcclusionDeterminerFii (stripped on PS2: inlined into ExitGridCheck and
    // SetupVisibleGridList). Scans the +0xf8 records (count +0xfc) for (x, z), returns the record's +0xc or 0.
    int  GetGridCluster(int x, int z);                                  // 0x004d3e10 (return type, names [inferred])
    int  GetTerrainGridVisibility(int x, int z);                        // 0x004d42e0 (PS2 GetTerrainGridVisibility__20cOcclusionDeterminerFii)
    void SetupVisibleGridList(const Vector &viewer);                     // 0x004d3f00 (PS2 0x0030da40)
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
