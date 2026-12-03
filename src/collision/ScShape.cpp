// ScShape.cpp — scShape teardown (PS2 oracle: scShape.cpp per LR2.MAP: Delete/Reset/GetPmin/GetPmax/Allocate
// all found in scShape.cpp). PC cluster ~0x004f91f0-0x004f96xx, audited BY ADDRESS. scShape owns an scAABBtree
// @+0, an scTerrain @+4, and two heap buffers @+8/@+0xc. Backend: base.

#include "scFileRead.h"    // scShape
extern void operator delete(void *p);   // 0x004a41b0 engine op-delete

// scShape's owned sub-objects, torn down by Delete (declared-only RealDtor views; op-delete is separate = the
// PC scalar-delete split). Reset (@+0x4f9150) clears the six fields; it ICF-folds with cBoundingBox::Reset.
struct scTerrainDtorView  { void Dtor(); };   // scTerrain::~scTerrain   0x004fae20
struct scAABBtreeDtorView { void Dtor(); };   // scAABBtree::~scAABBtree 0x00508ec0
struct scShapeResetView   { void Reset(); };  // scShape::Reset (folded)  0x004f9150

// Views used only by the ctor below. Same declared-only convention as the three above.
struct scShapeAllocView   { void Allocate(int a, int b, int c, int d); };  // scShape::Allocate 0x004f9490
struct scMeshResetView    { void Reset(); };                              // scMesh::Reset     0x004fb040
struct scTerrainBuildView { void Build(cTerrain2 *t); };                   // scTerrain::Build  0x004faef0

// scShape::scShape(cTerrain2*)  (OG 0x004f9110, 0x3d; PS2 0x70) -- construct a collision shape over a
// terrain: reset the six fields, allocate the shape with a single terrain slot, reset the owned scTerrain's
// embedded scMesh (@terrain+4), clear the terrain's first field, then hand the cTerrain2 to
// scTerrain::Build. Returns `this` (`mov eax,esi`), and `ret 4` = ONE stack argument.
//
// NAME PINNED WITHOUT USING THE FOLDER, WHICH WOULD HAVE MISLED. The address sits beside cBoundingBox rows
// in src/collision/BoundingBox.cpp, and the oracle files cBoundingBox under Models.cpp -- neither owns it.
// The class comes from the CALLEES: the first two calls take ecx = this and resolve to scShape::Reset and
// scShape::Allocate, so `this` IS an scShape. LR2.MAP's scShape.cpp then supplies the exact overload --
// it lists BOTH `scShape::scShape()` (0x28) and `scShape::scShape(cTerrain2*)` (0x70), and `ret 4` selects
// the second. The argument type is corroborated by the last callee, scTerrain::Build(cTerrain2*).
//
// **THE OWNED TERRAIN POINTER IS RE-READ.** The OG loads `[esi+4]` into edi for the scMesh reset and the
// `[edi] = 0` store, then loads `[esi+4]` AGAIN into ecx for the Build call. Written as one cached local it
// would collapse to a single load, so the second read is spelled out as the member expression again.
scShape::scShape(cTerrain2 *terrain)
{
    ((scShapeResetView *)this)->Reset();
    ((scShapeAllocView *)this)->Allocate(0, 0, 0, 1);

    char *t = *(char **)((char *)this + 4);
    ((scMeshResetView *)(t + 4))->Reset();
    *(int *)t = 0;
    ((scTerrainBuildView *)*(char **)((char *)this + 4))->Build(terrain);
}

// scShape::Delete()  (OG 0x004f9640, 0x5b bytes; PS2 0x261f60) — release the shape's owned resources: destroy
// + op-delete the scTerrain (@+4) then the scAABBtree (@+0), op-delete the two heap buffers (@+8, @+0xc) if
// present, then Reset the six fields. The scalar-delete of each sub-object is split on PC into RealDtor +
// op-delete. Body-confirmed == PS2 scShape::Delete (PS2 renders the buffer frees as delete[] with the alloc-
// header offset + inlines Reset; PC calls plain operator delete + the out-of-line Reset — PC is canonical).
void scShape::Delete()
{
    void *terrain = *(void **)((char *)this + 4);
    if (terrain != 0) {
        ((scTerrainDtorView *)terrain)->Dtor();
        operator delete(terrain);
    }
    void *tree = *(void **)this;
    if (tree != 0) {
        ((scAABBtreeDtorView *)tree)->Dtor();
        operator delete(tree);
    }
    if (*(void **)((char *)this + 8) != 0)
        operator delete(*(void **)((char *)this + 8));
    if (*(void **)((char *)this + 0xc) != 0)
        operator delete(*(void **)((char *)this + 0xc));
    ((scShapeResetView *)this)->Reset();
}

#include "Maths.h"   // Vector

// The component-wise AABB accumulators, defined in src/collision/BoundingBox.cpp. The PS2 twin
// INLINES these comparisons; the PC outlines them into these two helpers.
void AABB_ExpandMin(Vector *dst, const Vector *src);   // 0x004f9170
void AABB_ExpandMax(Vector *dst, const Vector *src);   // 0x004f91b0

// The two owned sub-objects that can contribute corners. Declared-only; named by the PS2 twin, which
// renders these calls as GetPmin__6scOBoxCFv / GetPmin__9scTerrainCFv.
// scOBox was PROMOTED to include/CollisionSystem.h 2026-08-08d (it is also the box type
// ciCollisionSystem::GenerateBoundingBoxInternal builds), so the local copy is gone -- keeping both
// is a C2011 redefinition. GetPmin 0x00506a30 / GetPmax 0x00506b90 now live on the canonical type.
struct scTerrainBounds { Vector GetPmin() const;   // 0x004faf20
                        Vector GetPmax() const; };  // 0x004fb080 [inferred sibling]

// scShape::GetPmin() const  (OG 0x004f91f0, 0x14a; PS2 GetPmin__7scShapeCFv 0x261860) --
// body-confirmed. The minimum corner of everything the shape owns: seed with +1e8 on all three axes,
// then pull it down against (a) every sphere in the +0x08 array (count +0x10, stride 0x14) using
// centre - radius, (b) every oriented box in the +0x0c array (count +0x14, stride 0x3c) via
// scOBox::GetPmin, (c) the scAABBtree at +0x00 if present, using its stored min corner
// (+0x18..+0x20) minus its extent (+0x24..+0x2c), and (d) the scTerrain at +0x04 if present.
//
// **THE 1e8 SEED MUST BE WRITTEN AS A FLOAT LITERAL (`out.x = 1e8f;`), NOT AS AN INTEGER TYPE-PUN
// (`*(int *)&out.x = 0x4cbebc20;`). DO NOT "RESTORE" THE BIT PATTERN.** Same value, different codegen:
// three identical INT constants get CSE'd into a register (`mov eax,4CBEBC20h` once, then three 4-byte
// register stores), while three FLOAT literals each emit their own 8-byte `mov dword ptr [esp+N],imm32`
// -- which is what the OG does. Measured 25d, base: 61.8 -> 63.0 skeleton and **37.8 -> 63.0
// register-normalized (+25.2)**, DELETE(og) 4 -> 0, count 106 -> 105.
// This is the 25b rule (RaceControl AdjustDynamicDifficulty) at its proven site: a constant's
// materialisation is only observable where the value is stored DIRECTLY TO MEMORY.
Vector scShape::GetPmin() const
{
    const int *p = (const int *)this;
    Vector out;
    out.x = 1e8f;
    out.y = 1e8f;
    out.z = 1e8f;
    int i = 0;
    if (p[4] > 0) {
        int off = 0;
        do {
            const float *s = (const float *)(off + p[2]);
            Vector c;
            c.z = s[2] - s[3];
            c.y = s[1] - s[3];
            c.x = s[0] - s[3];
            AABB_ExpandMin(&out, &c);
            i++;
            off += 0x14;
        } while (i < p[4]);
    }
    i = 0;
    if (p[5] > 0) {
        int boff = 0;
        do {
            Vector b = ((const scOBox *)(p[3] + boff))->GetPmin();
            AABB_ExpandMin(&out, &b);
            i++;
            boff += 0x3c;
        } while (i < p[5]);
    }
    int tree = p[0];
    if (tree != 0) {
        Vector c;
        c.x = *(const float *)(tree + 0x18) - *(const float *)(tree + 0x24);
        c.y = *(const float *)(tree + 0x1c) - *(const float *)(tree + 0x28);
        c.z = *(const float *)(tree + 0x20) - *(const float *)(tree + 0x2c);
        Vector d = c;
        AABB_ExpandMin(&out, &d);
    }
    if (p[1] != 0) {
        Vector t = ((const scTerrainBounds *)p[1])->GetPmin();
        AABB_ExpandMin(&out, &t);
    }
    return out;
}
