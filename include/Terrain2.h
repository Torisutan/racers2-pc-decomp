#ifndef LR2_TERRAIN2_H
#define LR2_TERRAIN2_H

#include "Object.h"   // cObject::RealDtor 0x004a2ed0 (the real base destructor body)
#include "MobilePhysics.h"   // cMobilePhysics -- the ATTESTED secondary MI base @+0x58 (the `88` in @88@)

// cTerrain2 — the terrain god-object (Terrain Generic.cpp / Terrain Collision.cpp; real size 0x4af0).
// Reconstructed as a split across two .objs (audited BY ADDRESS): TerrainGeneric.cpp owns the ctor/dtor +
// grid accessors, TerrainCollision.cpp owns the AABB corner queries. Both slices read fields by raw offset
// (F/FF macros), so this shared type only pins the size to the highest raw offset touched (0x174) plus the
// one NAMED member DataFileExists uses (dataDir @0xb4). Unified 2026-07-18 (was defined 2x). MakeGameObj
// allocates the real 0x4af0 via a literal, so the under-modelled size here is inert.
#include "FileName.h"   // sDirectoryName dataDir @+0xb4
#include "Maths.h"      // Vector (GetVertexPos out param; GetPmin/GetPmax return by value)

struct sInitTerrain2;

// A heightmap grid element (0x120 bytes; returned by GetHeightMapGrid/GetGridInfo). The mip sub-block
// (PS2 sMapGrid, embedded @elem+0x90) is fully named for SetMipEdges: dst vertex grid @+0, dims @+4/+6,
// edge-source buffer @+8, two banks of 4 source offsets @+0xc/+0x14 (indexed left/top/right/bottom),
// and the 4 stored edge mip levels @+0x1c.
struct sMapGrid {
    int         points;               // +0x00  vertex-grid base (8-byte verts)  [param_1[0]]
    short       width;                // +0x04  columns  [(short)param_1[1]]
    short       height;               // +0x06  rows      [*(short*)(this+6)]
    int         src;                  // +0x08  edge source buffer (2-byte entries)  [param_1[2]]
    short       srcOff0[4];           // +0x0c  source offset per edge when level==0 {left,top,right,bottom}
    short       srcOff1[4];           // +0x14  source offset per edge when level!=0 {left,top,right,bottom}
    signed char edge[4];              // +0x1c  stored edge mip levels {left,top,right,bottom}
    void SetMipEdges(signed char *edges);   // FUN_004cb340 (289B; PS2 sMapGrid::SetMipEdges @0x30a470)
};

// **REAL MULTIPLE INHERITANCE 2026-08-06.** cTerrain2 is `cTerrain2 : cObject, cMobilePhysics` -- the same
// direct shape as cCamera and cGeneralMobile, all three identified by the shared dtor tail (a branchless
// `this ? this+0x58 : 0` guarded store of cFadableBase_vt58 = an INLINED ~cMobilePhysics, then a CALL to
// ~cObject 0x004a2ed0). Deriving for real is what makes MSVC emit the adjustor thunk at 0x004cc7f0
// (`83 e9 58` SUB ECX,0x58 + `e9` JMP 0x0044b190), attested as @88@__dt__9cTerrain2Fv, unwritable by hand.
// LAYOUT: the base subobject is 0x5c (cObject 0x58 + cMobilePhysics's vptr), so the old `pad0[0xb4]`
// placeholder shrinks to the bytes that remain before dataDir at +0xb4. Static-asserted below.
// ** SECONDARY BASE CORRECTED 27.11.2026 (skeleton spine run): it is retail cAtomPhysics, NOT cMobilePhysics. **
// The OG ctor 0x004c81e0 inlines exactly the cAtomPhysics constructor on this+0x58 (owner=this @+0x5c, 0 @+0x60,
// quat/pos from the init block, vptr 0x00531c3c = cAtomPhysics's vtable, Quaternion::Normalise, Matrix=Quaternion)
// and then installs its own secondary vtable 0x00536744 -- it never runs cMobilePhysics's ctor 0x004a6070 nor
// installs 0x00535398. And dataDir sits at +0xb4 = 0x58 + 0x5c, i.e. right after a 0x5c-byte cAtomPhysics,
// which a 0x128-byte cMobilePhysics would overlap. So the base region is cAtomPhysics-sized.
// Modelled by this TERRAIN-LOCAL view rather than the `cAtomPhysics` struct itself because that one declares
// its destructor DECLARED-ONLY (cGeneralStatic's dtors tail-jmp it), while ~cTerrain2 0x004c9210 INLINES the
// base-dtor vptr restore (the guarded `this ? this+0x58 : 0` store of 0x00531c3c) -- the inline `{}` below.
// The view's storage mirrors cAtomPhysics's 0x5c PC layout field for field. Only the destructor is declared
// virtual (the vtable SHAPE is data the byte gate cannot see; declaring 19 more slots would mint 19 unresolved
// fiction symbols). TODO: unify with cAtomPhysics once that class carries its real 20-slot vtable.
struct cTerrainAtomPhysicsView {
    virtual ~cTerrainAtomPhysicsView() {}   // inlined vptr restore in ~cTerrain2; @88@ thunk 0x004cc7f0
    cObject    *atomOwner;     // +0x04  (ctor: this)
    int         atomF8;      // +0x08  (ctor: 0)
    int         atomFlags;    // +0x0c  (ctor: low two bits cleared)
    Quaternion  atomQuat;     // +0x10  init+0x40
    Vector      atomPos;     // +0x20  init+0x34
    Matrix      atomMat;     // +0x2c  derived from quat
    Vector      atomV50;     // +0x50  init+0x50
};
typedef char _chk_cTerrainAtomPhysicsView[(sizeof(cTerrainAtomPhysicsView) == 0x5c) ? 1 : -1];

struct cTerrain2 : cObject, cTerrainAtomPhysicsView {
    sDirectoryName dataDir;                       // +0xb4  (source directory for terrain data)
    char           pad134[0x4a58 - 0x134];        // +0x134.. (collision-slice raw-offset region; unmodelled)
    int            m_debrisTexture;               // +0x4a58 texture id the explosion manager re-skins its default
                                                  //         debris model with (-1 = none); ShutDownObject unloads it [inferred]

    cTerrain2(sInitTerrain2 &init);               // 0x004c81e0 [declared-only ctor; masked reloc]
    void  ShutDownObject();                       // 0x004c8fe0 (PS2 0x307840, vtable slot 7): free all terrain resources
    void  eInitEditorData();                      // 0x004f6df0 (PS2 0x306460) [TerrainEditor.cpp slice]
    void  eWriteDataToDisk(int mode);             // 0x004f6eb0 [declared-only; called from ShutDownObject]
    // ??1 0x004c9210 + ??_G 0x0044b190 + adjustor{88} thunk 0x004cc7f0, all three from this declaration.
    virtual ~cTerrain2();
    int   GetGridInfo(int a, int b);              // FUN_004ca850  (PS2 0x309610)
    int   GetHeightMapGrid(int a, int b) const;   // FUN_004cb680  (PS2 0x30A920)
    void  SetupMipDists();                        // 0x004cb470 (PS2 0x30a660) -- tail-calls the next
    void  SetupDynamicMipDists();                 // 0x004cb530 (PS2 0x30a740) [declared-only]
    unsigned short *GetHeightmapPoint(int a, int b) const; // FUN_004cb630 (PS2 0x30A8A0)
    // Fill `out` with the four corner Vectors of grid cell (gx, gz); returns 0 when the cell is out of
    // range or its far corner is flagged as a hole.
    int   GetCornerPoints(int gx, int gz, struct Vector *out);   // 0x004c3f40 (PS2 0x310110)
    int   DataFileExists();                       // FUN_004cc7b0  (PS2 0x30C280)
    void  GetVertexPos(int gx, int gz, unsigned short h, Vector &out); // FUN_004ca630 (PS2 0x309300)
    Vector GetPmin() const;                       // FUN_004c4140  (PS2 0x310430)  [Terrain Collision.cpp]
    Vector GetPmax() const;                       // FUN_004c41a0  (PS2 0x3104B0)  [Terrain Collision.cpp]
    // FUN_004c4cb0 (PS2 0x311170) [Terrain Collision.cpp] [declared-only] -- fill the scTerrain's mesh with the
    // terrain triangles inside the sphere (centre, radius). Called by scTerrain::Intersect(const scSphere&).
    void  BuildCollisionTerrain(struct scTerrain &t, const Vector &centre, float radius);
};

// Build-time guard for the layout note above: the base subobject must be exactly 0x5c so dataDir keeps its
// attested +0xb4. A negative array size is the VC6-era static assert. (No total-size assert: this view is
// deliberately under-modelled -- it stops at the highest raw offset touched, 0x174, while the real object
// is 0x4af0 and MakeGameObj allocates that via a literal.)
typedef char _chk_cTerrain2_base[(sizeof(cObject) + sizeof(cTerrainAtomPhysicsView) == 0xb4) ? 1 : -1];
typedef char _chk_cTerrain2_dataDirAt[((unsigned)&((cTerrain2 *)0)->dataDir == 0xb4) ? 1 : -1];
typedef char _chk_cTerrain2_dataDir[(sizeof(cTerrain2) >= 0x174) ? 1 : -1];
typedef char _chk_cTerrain2_debrisTex[((unsigned)&((cTerrain2 *)0)->m_debrisTexture == 0x4a58) ? 1 : -1];

#endif // LR2_TERRAIN2_H
