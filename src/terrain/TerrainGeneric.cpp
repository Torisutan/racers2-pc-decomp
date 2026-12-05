
#include "Object.h"   // cObject spine -- the real base methods (InitialiseObject 0x004a2f10 / ShutDownObject 0x004a2fe0)
// TerrainGeneric.cpp — cTerrain2 (terrain subsystem, bulk). PS2 twin: Terrain Generic.cpp / cTerrain2 (LR2.MAP).
// PC cluster anchored by FUN_004ca630 = cTerrain2::GetVertexPos (VERIFIED; PS2 0x309300).
// Correlation oracle = LR2.MAP address-ordered section (cTerrain2 block ~line 17984-18019).
// Fields are large + scattered, so methods access this-relative fields by explicit offset (F macro)
// rather than a fully-named struct. Backend: TBD (determine via sweep before blessing).
//
// Known cTerrain2 fields (from GetVertexPos + grid accessors):
//   +0x138/+0x13c/+0x140  float axis scales (X, Y, Z)
//   +0x15c/+0x160         int grid dims (X, Z), used as >>1 centering and world/cell divisors
//   +0x1bc                int
//   +0x1c0                int grid width (row stride)
//   +0x1d0                char* grid-info array base (element stride 0x120)

// File-subsystem value types (sFileName / sDirectoryName, both 128-byte; ctors ICF-folded at
// FUN_004a2360, GetFileName FUN_004a2480) from the spine header — was a local mis-sized copy before the
// 2026-07-18 keystone fix. The ctor calls stay reloc-masked (declared-only in the header).
#include "File.h"
#include "Application.h"
#include "StringConstants.h"
int FileExists(const char *name);                                        // FUN_004a2300 (free fn, File.cpp)

#include "Maths.h"   // Vector - spine type (was a local POD copy; the OG Vector has ctors)

// sMapGrid was promoted to include/Terrain2.h on 2026-07-31 (it is needed by TerrainCollision.cpp too;
// defining it in both .cpp files tripped the spine duplicate ratchet). sGridInfo below embeds it, so
// the spine header has to come in HERE rather than at its old position further down.
#include "Terrain2.h"   // sMapGrid + cTerrain2 spine
#include "SurfaceManager.h"
extern int gTerrainEdgeParam;         // DAT_0067b68c (EdgeSync argument)

#include "Terrain2.h"   // cTerrain2 spine (god-object split across Terrain Generic.cpp / Terrain Collision.cpp)

#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterTerrain2 — object-registry factory for cTerrain2 (PS2 cRegisterTerrain2, Terrain Generic.cpp).
// The cClassRegistration base was added 2026-09-02 so the file-scope initialiser 0x004c8190 could be
// emitted; MakeGameObj below never reads `this` (it is ::operator new + placement new), so the added base
// cannot move its codegen — re-verified byte-identical after the change.
struct cRegisterTerrain2 : cClassRegistration {
    cRegisterTerrain2();                              // 0x004c8190  the file-scope initialiser
    void *MakeGameObj(int version, void *initData);   // 0x004c81b0  new(0x4af0) + cTerrain2 ctor
};

#define F(o)  (*(int *)((char *)this + (o)))
#define FF(o) (*(float *)((char *)this + (o)))

extern void *operator new(unsigned int size);     // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new
void operator delete(void *p);                    // @0x004a41b0

// cRegisterTerrain2::MakeGameObj(int, void*)  (OG 0x004c81b0, 0x25 bytes) — allocate a cTerrain2 (0x4af0) and
// construct from init data; null on alloc fail. Size 0x4af0 collides with cLegoTerrain; disambiguated by the
// factory's ctor 0x004c81e0 == cTerrain2::cTerrain2 (status.json IDENTIFIED).
void *cRegisterTerrain2::MakeGameObj(int version, void *initData)
{
    cTerrain2 *obj = (cTerrain2 *)::operator new(0x4af0);
    if (obj != 0)
        return new (obj) cTerrain2(*(sInitTerrain2 *)initData);
    return 0;
}

// File-scope 2*PI global with a DYNAMIC initializer (OG 0x004c8170, 0xf bytes:
// `fld <pi>; fadd st,st; fstp <gTerrain2TwoPi>`). Fourth instance of a shape byte-matched three times
// already (gSplineSkeletonTwoPi 0x004d6af0, gWheelTwoPi 0x004cc810, gCarTwoPi 0x004c77c0): `PI` being an
// extern const is what forces the doubling to run at load time instead of folding to a literal.
//
// DEFINED BEFORE gRegisterTerrain2 TO PRESERVE THE OG'S INITIALISER ORDER -- the image runs this one at
// 0x004c8170 and the cRegisterTerrain2 initialiser at 0x004c8190, and MSVC numbers the `$E` thunks by
// definition order within the object file.
//
// The OG loads its pi from 0x00536728, this TU's OWN copy of the constant (it reads 0x40490fdb), not the
// copy Maths.h declares; the emitted instruction is identical either way because the operand is a masked
// reloc, so the spine PI is reused rather than inventing a second symbol. The name is [inferred]:
// LR2.MAP does not name the object. Destination 0x0067b668 -- distinct from every sibling's, so this is
// a separate object and not an ICF fold.
float gTerrain2TwoPi = PI + PI;   // 0x0067b668

// cRegisterTerrain2::cRegisterTerrain2()  (OG 0x004c8190, 0x1a bytes; `ret` at 0x004c81a9, then SIX 0x90
// onto the 16-aligned 0x004c81b0 -- which is MakeGameObj above, so the two bound each other's extents.)
// Another instance of the 0x1a registration idiom, absolute-addressing encoding:
//   `68 <imm32>` string + `b9 <imm32>` receiver + `e8 <rel32>` base call + `c7 05 <abs32> <imm32>` + ret.
//
// EVERY OPERAND DECODED FROM THE BYTES -- four of the five instructions are masked relocs, so the score
// cannot tell this apart from any other registration initialiser in the image:
//   push 0x0054a7c0  -- the string there READS "cTerrain2"
//   mov  ecx,0x0067b670  -- gRegisterTerrain2
//   call 0x004bd200  -- cClassRegistration::cClassRegistration
//   mov  dword ptr [0x0067b670],0x00536734  -- the REGISTRY's own vtable at object+0; NO SLOTS READ
// ORACLE: LR2.MAP attests __vt__17cRegisterTerrain2 and MakeGameObj__17cRegisterTerrain2FiPv in
// "Terrain Generic.cpp" = this TU. The ctor itself has NO oracle address row (inlined on PS2).
extern int cRegisterTerrain2_vt;      // 0x00536734 -- slots NOT read

inline cRegisterTerrain2::cRegisterTerrain2()
    : cClassRegistration((char *)"cTerrain2")
{
}

cRegisterTerrain2 gRegisterTerrain2;    // 0x0067b670

// cTerrain2::~cTerrain2()  (OG 0x004c9210, 0x48 bytes) — MI dtor. Install cTerrain2's vtables (primary
// 0x00536794 @+0, derived secondary 0x00536744 @+0x58), destroy the embedded sTerrMip4Accel[256] array
// @+0x200 (stride 0x48, ending +0x4a00) in REVERSE via the thiscall element dtor 0x004a7cc0, then RESTORE
// the base secondary interface vtable (0x00531c3c @+0x58) via the branchless `this ? this+0x58 : 0`
// null-guard, then CALL the cObject base dtor 0x004a2ed0. Combines the array-destruction + null-guard
// levers proven on cCheckPointSupervisor + cGeneralMobile. auto_inline(off) keeps it out-of-line.
// The vtables (primary 0x00536794 @+0, secondary 0x00536744 @+0x58) and the cFadableBase_vt58 restore are
// no longer named here: since 2026-08-06 cTerrain2 REALLY derives from cObject + cMobilePhysics, so MSVC
// emits both vptr stores and the null-guarded secondary restore itself.

// Embedded terrain mip/accel record (0x48 bytes); its dtor is the thiscall sub-object cleanup 0x004a7cc0.
// DO NOT "COLLAPSE" THIS ONTO cRenderGroup, even though it shares that address. 0x4a7cc0 is an ICF-fold hub:
// this is a DISTINCT 0x48-byte type whose same-shaped dtor merely folded onto cRenderGroup's (which is 0x3c).
// RealDtor below walks an ARRAY of these, so the size is load-bearing -- retyping would turn `sub edi,0x48`
// into `sub edi,0x3c` and break the byte match. (The eleven genuine aliases of 0x4a7cc0 were collapsed
// 2026-07-30; this one was excluded on purpose. Address agreement is necessary, not sufficient.)
// (sTerrMip4Accel itself now lives in include/Terrain2.h as the element type of cTerrain2::m_mips.)

#pragma auto_inline(off)
cTerrain2::~cTerrain2()
{
    sTerrMip4Accel *p = m_mips + 0x100;
    int i = 0x100;
    do {
        --p;                                      // sub edi,0x48
        p->Dtor();                                // mov ecx,edi; call 0x4a7cc0
        --i;
    } while (i != 0);
}
#pragma auto_inline(on)

// cTerrain2 scalar deleting destructor — OG FUN_0044b190. Run the real ~cTerrain2 (0x4c9210, ecx=this, not
// reloaded), then if the low bit of the hidden flag is set free the object; return this. Confirmed cTerrain2:
// the real dtor stores cTerrain2's vtable 0x536794 @+0 (also installed by the cTerrain2 ctor FUN_004c81e0).
// (No hand-written body: MSVC auto-emits ??_GcTerrain2@@UAEPAXI@Z from the virtual destructor above.)

// InterpolateHMapHeights (OG 0x004cae70). Both calls in CreateMipEdgeData pass five arguments.
// The PAL build inlines the weighted average and lists the signature in Terrain Generic.cpp.
void InterpolateHMapHeights(unsigned short *out, unsigned short *heights, int *weights, int count, int)
{
    int sum = 0;
    int totalWeight = 0;
    for (int i = 0; i < count; ++i) {
        totalWeight += *weights;
        sum += *heights * *weights;
        ++heights;
        ++weights;
    }
    *out = (unsigned short)(sum / totalWeight);
}

// AddHeightAndOffset (OG 0x004cbb50). PAL ApplyOffsetHeights inlines the same saturation.
int AddHeightAndOffset(const unsigned short &height, short offset)
{
    int result = height + offset;
    if (result < 0)
        return 0;
    if (result > 0xffff)
        result = 0xffff;
    return result;
}

// cTerrain2::GetGridInfo(int,int)  — OG FUN_004ca850 (34B).
// Returns &gridInfo[(width*a + b)] with element stride 0x120.
int cTerrain2::GetGridInfo(int a, int b)
{
    return (int)&m_grids[m_gridCols * a + b];
}

// cTerrain2::GetHeightMapGrid(int,int) const — OG FUN_004cb680 (66B).
// Maps (a,b) through the grid dims to a grid cell pointer.
int cTerrain2::GetHeightMapGrid(int a, int b) const
{
    return (int)&m_grids[(m_gridRows * a) / m_dimX * m_gridCols + (m_gridCols * b) / m_dimZ];
}

// cTerrain2::GetVertexPos(int,int,unsigned short,Vector&) — OG FUN_004ca630 (110B).
// Grid cell (gx,gz) + height h -> centred, axis-scaled object-space position.
void cTerrain2::GetVertexPos(int gx, int gz, unsigned short h, Vector &out)
{
    out.x = (float)(gx - (m_dimX >> 1));
    out.z = (float)(gz - (m_dimZ >> 1));
    out.y = (float)h;
    out.x = m_scale.x * out.x;
    out.y = (float)h * m_scale.y;   // (was a FLOOR note; byte-identical since the 03.12.2026 member rewrite)
    out.z = m_scale.z * out.z;
}

// cTerrain2::GetHeightmapPoint(int,int) const — OG FUN_004cb630 (68B).
// Look up the grid cell, sync its edge data, then return &points[width*dz + dx].
unsigned short *cTerrain2::GetHeightmapPoint(int a, int b) const
{
    sGridInfo *g = (sGridInfo *)GetHeightMapGrid(a, b);
    int dx = a - g->originX;
    int dz = b - g->originZ;
    sMapGrid *m = &g->mip;
    m->SetMipEdges((signed char *)&gTerrainEdgeParam);
    return (unsigned short *)(m->points + (m->width * dz + dx) * 8);
}

// PC 0x004cb6d0, PAL 0x0030a990. The argument is in world coordinates.
void cTerrain2::GetSurfacePropsAtPos(sPhysicalSurfaceProps &out, const Vector &pos, float radius)
{
    Vector local = pos;
    const Vector &origin = *m_physics->GetPosition();
    local.x -= origin.x;
    local.y -= origin.y;
    local.z -= origin.z;
    local.TransposedMatMul(*m_physics->GetRotationMat());
    int minX, minZ, maxX, maxZ;
    if (GetTerrainCoverage(local, radius, minX, minZ, maxX, maxZ))
        GetSurfacePropsCoverage(minX, minZ, maxX, maxZ, out);
}

static inline unsigned char TerrainColour(float value)
{
    int whole = (int)value;
    float fraction = value - whole;
    if (fraction > 0.5f || (fraction == 0.5f && whole % 2 != 0))
        ++whole;
    return (unsigned char)whole;
}

// PC 0x004cb780, PAL 0x0030aaa0. Blend the physical surfaces by their packed layer weights.
void cTerrain2::GetSurfacePropsCoverage(int minX, int minZ, int maxX, int maxZ, sPhysicalSurfaceProps &out)
{
    float weightSum = 0.0f;
    float grip = 0.0f, slow = 0.0f, magnitude = 0.0f;
    float blue = 0.0f, green = 0.0f, red = 0.0f;
    float ice = 0.0f, noIce = 0.0f, skid = 0.0f, noSkid = 0.0f;
    float strongest = -1.0f;
    short surfaceId = 0;
    for (int x = minX; x <= maxX; ++x) {
        for (int z = minZ; z <= maxZ; ++z) {
            const sHMapPoint *point = (const sHMapPoint *)GetHeightmapPoint(x, z);
            const sGridInfo *grid = (const sGridInfo *)GetHeightMapGrid(x, z);
            for (int i = 0; i < 4; ++i) {
                int layer = grid->terrainLayers[i];
                if (layer == -1)
                    break;
                int weight4;
                switch (i) {
                case 0: weight4 = point->layerWeights & 15; break;
                case 1: weight4 = (point->layerWeights >> 4) & 15; break;
                case 2: weight4 = (point->layerWeights >> 8) & 15; break;
                default: weight4 = point->layerWeights >> 12; break;
                }
                float weight = (float)weight4;
                sPhysicalSurfaceProps *material = cSurfaceManagerBase::pSurfaceManager->GetpSurface(m_surfaceIds[layer]);
                weightSum += weight;
                grip += material->m_f00 * weight;
                slow += material->m_f04 * weight;
                magnitude += material->m_magnitude * weight;
                blue += material->m_colour.b * weight;
                green += material->m_colour.g * weight;
                red += material->m_colour.r * weight;
                if (material->m_bit0)
                    ice += weight;
                else
                    noIce += weight;
                if (material->m_bit1)
                    skid += weight;
                else
                    noSkid += weight;
                if (strongest < weight) {
                    strongest = weight;
                    surfaceId = material->m_surfaceId;
                }
            }
        }
    }

    if (weightSum < 0.0001f) {
        out = sPhysicalSurfaceProps();
        return;
    }
    float inverse = 1.0f / weightSum;
    out.m_f00 = inverse * grip;
    out.m_f04 = inverse * slow;
    out.m_magnitude = inverse * magnitude;
    out.m_colour.b = TerrainColour(inverse * blue);
    out.m_colour.g = TerrainColour(inverse * green);
    out.m_colour.r = TerrainColour(inverse * red);
    out.m_surfaceId = surfaceId;
    out.m_bit0 = noIce < ice;
    out.m_bit1 = noSkid < skid;
}

// sMapGrid::SetMipEdges(signed char *edges)  (OG 0x004cb340, 0x121 bytes; PS2 0x30a470) — re-stitch the four
// shared mip-edges of this grid cell when a neighbour's edge mip level changed. `edges` points at 4 signed bytes
// {left,top,right,bottom}; each is compared with the stored level (@+0x1c). For each edge that changed, pick the
// source run offset (bank srcOff0 when the new level is 0, else srcOff1), copy that edge's `height` (columns) or
// `width` (rows) 16-bit vertices from the source buffer into the destination grid, and store the new level.
// Left/right walk down a column (stride width*8); top/bottom walk across a row (stride 8). Pure integer.
void sMapGrid::SetMipEdges(signed char *edges)
{
    if (*(int *)edges == *(int *)edge)
        return;
    // Left column (edge 0)
    char e = edges[0];
    if (e != edge[0]) {
        int off = srcOff0[0];
        if (e != 0) off = srcOff1[0];
        edge[0] = e;
        int i = 0;
        unsigned short *sp = (unsigned short *)(src + off * 2);
        if (height > 0) {
            do {
                int idx = width * i;
                unsigned short v = *sp;
                i++;
                sp++;
                *(unsigned short *)(points + idx * 8) = v;
            } while (i < height);
        }
    }
    // Right column (edge 2)
    e = edges[2];
    if (e != edge[2]) {
        int off = srcOff0[2];
        if (e != 0) off = srcOff1[2];
        edge[2] = e;
        int i = 0;
        unsigned short *sp = (unsigned short *)(src + off * 2);
        if (height > 0) {
            do {
                i++;
                unsigned short v = *sp;
                sp++;
                *(unsigned short *)(points + width * i * 8 - 8) = v;
            } while (i < height);
        }
    }
    // Top row (edge 1)
    e = edges[1];
    if (e != edge[1]) {
        int off = srcOff0[1];
        if (e != 0) off = srcOff1[1];
        edge[1] = e;
        int i = 0;
        unsigned short *sp = (unsigned short *)(src + off * 2);
        if (width > 0) {
            do {
                unsigned short v = *sp;
                sp++;
                *(unsigned short *)(points + i * 8) = v;
                i++;
            } while (i < width);
        }
    }
    // Bottom row (edge 3)
    e = edges[3];
    if (e != edge[3]) {
        int off = srcOff0[3];
        if (e != 0) off = srcOff1[3];
        edge[3] = e;
        int j = 0;
        unsigned short *sp = (unsigned short *)(src + off * 2);
        if (width > 0) {
            do {
                unsigned short v = *sp;
                int idx = (height - 1) * width + j;
                j++;
                sp++;
                *(unsigned short *)(points + idx * 8) = v;
            } while (j < width);
        }
    }
}

// cUnk4c8010 — a lighting/sun sub-object reached via cTerrain2+0x1f8 (and FUN_004cca50 = field+0x40),
// NOT cTerrain2. Its two float scale getters build a Y-heading sun-direction vector in FUN_004cd2d0
// (and one caller, FUN_0044c750, is outside the terrain cluster entirely). Real PS2 class unidentified
// (inlined on PS2, no standalone symbol); the code physically sits in this .obj so it stays here.
struct cUnk4c8010 {
    float GetScale190(float v) const;             // FUN_004c8010 (v * field@0x190)
    float GetScale194(float v) const;             // FUN_004c8020 (v * field@0x194)
};
float cUnk4c8010::GetScale190(float v) const { return v * FF(0x190); }
float cUnk4c8010::GetScale194(float v) const { return v * FF(0x194); }

// cTerrain2::DataFileExists() — OG FUN_004cc7b0 (60B).
// Build "<dataDir>\TerrData.tdf" into a scratch buffer, then test whether the file exists.
int cTerrain2::DataFileExists()
{
    sFileName fullPath;
    dataDir.GetFileName(fullPath, "TerrData.tdf");
    return FileExists(fullPath.name);
}

// --- cTerrain2::ShutDownObject teardown callee views (declared-only, reloc-masked) ---
#include "Renderer.h"   // cRenderer spine + gpRenderer (0x00549dfc): UnloadTexture /
                       // UnloadMaterial / RemoveTerrainFromShadowList
struct cTerrObjBase { void DeleteRenderObject(); }; // 0x004a2fe0 / 0x004aa530
struct cTerrOccDtor { void Dtor(); };                  // 0x004d34d0 cOcclusionDeterminer::~
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)
// This TU used to invent `struct cTerrMemSys { void FreeMemory(void *); }` + a FREE function
// `cTerrMemSys *GetTerrMemSys()` for the allocator -- while the comment above already named the real
// thing ("via GetMemorySys->FreeMemory"). Both are cMemorySystem members declared in MemorySystem.h and
// DEFINED in src/memory/Memory.cpp, so the view was pure duplicate mangling. Note GetMemorySys is a
// STATIC MEMBER, not a free function. Collapsed 2026-07-30 (alias closure).
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys 0x004a3ed0 / ::FreeMemory 0x004a4150
struct cTerrCollSys { static void Delete(void *objRef); static void FreeMemory(void *shellRef); }; // 0x004b9870/0x004b9890
struct cTerrSlot0   { virtual void v0() = 0; };        // vtable-slot-0 vcall view (owned render objects)
extern void TerrFatal(const char *msg);                // 0x004ab2a0 (assert/fatal)

// cTerrain2::ShutDownObject()  (OG 0x004c8fe0, 0x22a bytes; PS2 0x307840, vtable slot 7) — free every terrain
// resource: base ShutDownObject, remove from the renderer shadow list, delete the occlusion determiner, tear
// down the collision object/shell, clear the two mip-record arrays (@+0x258 fwd / @+0x49c4 back, stride 0x48),
// unload the base material + the +0x210 render object, free the per-record heap buffers (loops over +0x4ae8 /
// +0x4aec via GetMemorySys->FreeMemory), op-delete the vertex block @+0x1d0, unload all textures, optionally
// write dirty data to disk, free the two side buffers, delete the render group @+0x4a08 and its material, then
// DeleteRenderObject. Guarded by the already-shutdown bit @+8.
void cTerrain2::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();
    if ((*(unsigned char *)((char *)this + 8) & 1) == 0) {
        gpRenderer->RemoveTerrainFromShadowList(this);
        cOcclusionDeterminer *occ = m_occlusion;
        if (occ != 0) {
            ((cTerrOccDtor *)occ)->Dtor();
            operator delete(occ);
            m_occlusion = 0;
        }
        if (m_collShell == 0)
            TerrFatal(g_terrNoCollShell54a858);
        cTerrCollSys::Delete(&m_physics->m_collObj);
        cTerrCollSys::FreeMemory(&m_collShell);
        int *pa = (int *)((char *)this + 600);
        int ia = 0xff;
        do { *pa = 0; pa += 0x12; --ia; } while (ia != 0);
        void **pb = (void **)((char *)this + 0x49c4);
        int ib = 0x100;
        do { ((cTerrSlot0 *)*pb)->v0(); *pb = 0; pb -= 0x12; --ib; } while (ib != 0);
        gpRenderer->UnloadMaterial(m_baseMaterial);
        ((cTerrSlot0 *)F(0x210))->v0();
        F(0x210) = 0;
        int ic = m_numGridBufsA - 1;
        if (ic >= 0) {
            int off = ic * 0x20;
            do {
                int base = (int)m_grids;
                cMemorySystem *ms = cMemorySystem::GetMemorySys();
                ms->FreeMemory(*(void **)(off + base + 0x98));
                off -= 0x20;
                --ic;
            } while (ic >= 0);
        }
        int nd = m_numGridBufsB - 1;
        if (nd > 0) {
            int off = nd * 0x20;
            do {
                void *v = *(void **)(off + 0x90 + (int)m_grids);
                cMemorySystem *ms = cMemorySystem::GetMemorySys();
                ms->FreeMemory(v);
                off -= 0x20;
                --nd;
            } while (nd != 0);
        }
        { cMemorySystem *ms = cMemorySystem::GetMemorySys(); ms->FreeMemory(m_buf4a7c); }
        { cMemorySystem *ms = cMemorySystem::GetMemorySys(); ms->FreeMemory(m_buf4ae4); }
        operator delete(m_grids);
        int ne = m_numTextures;
        if (ne - 1 >= 0) {
            int *pe = &m_textures[ne - 1];
            do {
                gpRenderer->UnloadTexture(*pe, 1);
                --pe;
                --ne;
            } while (ne != 0);
        }
        gpRenderer->UnloadTexture(m_debrisTexture, 1);
        if (m_preOffsetHeights != 0) {
            if (m_editDirty != 0)
                eWriteDataToDisk(0);
            cMemorySystem *ms = cMemorySystem::GetMemorySys();
            ms->FreeMemory(m_preOffsetHeights);
            m_preOffsetHeights = 0;
        }
        if (m_heightOffsets != 0) {
            cMemorySystem *ms = cMemorySystem::GetMemorySys();
            ms->FreeMemory(m_heightOffsets);
            m_heightOffsets = 0;
        }
        cRenderGroup *rg = m_renderGroup;
        if (rg != 0) {
            rg->~cRenderGroup();
            operator delete(rg);
        }
        gpRenderer->UnloadMaterial(m_groupMaterial);
    }
    ((cTerrObjBase *)this)->DeleteRenderObject();
}

extern "C" double sqrt(double);
#pragma intrinsic(sqrt)
#include "PoolConstants.h"   // g_zero52f2f0, g_half52f408

// **NAMING THE THREE DIFFERENCES (ex/ey/ez) BEFORE SQUARING IS LOAD-BEARING — DO NOT FOLD THEM BACK.**
// The OG computes all three differences first (`fld [edx+112]`/`fsub [edx]` x3, held on the x87 stack) and
// only then squares. Writing `dz = (p[0x1e]-p[2])*(p[0x1e]-p[2])` etc. as fully-squared terms scores 70.2
// against 78.3 for this form (measured 24u, base). NOTE the OG still reserves 12 bytes where this reserves
// 8 — the third slot is the SPILLED ey difference and is NOT produced by naming it; that part is open.
// cTerrain2::SetupMipDists()  (OG 0x004cb470, 0xbd; PS2 SetupMipDists__9cTerrain2Fv 0x30a660) --
// body-confirmed. Walk the grid-info array (+0x1d0, stride 0x120) and find the largest grid
// diagonal (3D) and the largest flat diagonal (XZ only); store them at +0x1f0 and +500, put minus
// half the 3D diagonal at +0x1ec, then hand off to SetupDynamicMipDists.
// **PC/PS2 STRUCTURAL DIFFERENCE:** the PS2 twin INLINES SetupDynamicMipDists, so its body is far
// longer than this one; on PC the two are separate functions and this ends in a TAIL CALL.
void cTerrain2::SetupMipDists()
{
    int   n       = m_numGrids;
    float maxDiag = 0.0f;
    float maxFlat = g_zero52f2f0;
    if (n > 0) {
        // The OG walks a FLOAT cursor parked on bmin (+0x10) and reaches bmax as p[0x1c..0x1e] (+0x70 further),
        // advancing 0x48 floats (= the 0x120 element) per cell. Spelled through sGridInfo members it scores lower
        // (74.8 / 71.3 / 67.8 for three member spellings vs 78.3 here), so the float-index walk stays (TODO raw).
        float *p = &m_grids->bmin.x;
        do {
            float ex = p[0x1c] - p[0];
            float ey = p[0x1d] - p[1];
            float ez = p[0x1e] - p[2];
            float flat = ex * ex + ez * ez;
            float d  = (float)sqrt(ey * ey + flat);
            if (maxDiag < d)
                maxDiag = d;
            float f = (float)sqrt(flat);
            if (maxFlat < f)
                maxFlat = f;
            p += 0x48;
            n--;
        } while (n != 0);
    }
    m_mipMaxFlat = maxFlat;
    float half = maxDiag * g_half52f408;
    m_mipMaxDiag = maxDiag;
    m_mipNegHalfDiag = -half;
    SetupDynamicMipDists();
}

// cTerrain2::ApplyOffsetHeights (OG 0x004cbb80, PAL 0x0030b150).
void cTerrain2::ApplyOffsetHeights()
{
    sFileName name;
    dataDir.GetFileName(name, s_ModData_hmd);
    if (m_useTemporaryName)
        name.MakeNameTemporary();
    int size = m_dimX * m_dimZ * sizeof(*m_heightOffsets);
    m_heightOffsets = static_cast<short *>(
        cMemorySystem::GetMemorySys()->GetMemoryHigh(size, "Terrain Mod Data"));
    int opened = 1;
    cFile file(name.name, kFileRead, &opened);
    if (opened) {
        file.Read(m_heightOffsets, size, 1);
        for (int x = 0; x < m_dimX; ++x) {
            for (int z = 0; z < m_dimZ; ++z) {
                sHMapPoint &point = m_heightMap[z * m_dimX + x];
                short offset = m_heightOffsets[z * m_dimX + x];
                point.height = (unsigned short)AddHeightAndOffset(point.height, offset);
            }
        }
    } else if (cApplication::GetApp()->IsEditor()) {
        short *offset = m_heightOffsets;
        for (int x = 0; x < m_dimX; ++x) {
            for (int z = 0; z < m_dimZ; ++z)
                *offset++ = 0;
        }
    }
    if (!cApplication::GetApp()->IsEditor()) {
        cMemorySystem *memory = cMemorySystem::GetMemorySys();
        memory->FreeMemory(m_heightOffsets);
        m_heightOffsets = 0;
    }
}
