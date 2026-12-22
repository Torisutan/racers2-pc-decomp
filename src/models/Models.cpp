// Models.cpp — cModelResources (per-model texture/material ID tables). PS2 twin: Models.cpp /
// cModelResources (LR2.MAP). PC cluster 0x4a97d0-0x4a9847, anchored BEHAVIORALLY: the accessor set
// (Reset/GetTexture/GetMaterial/SetTexture/SetMaterial) matches cModelResources's LR2.MAP inventory
// name-for-name with identical field model (class MEDIUM-HIGH, per-method HIGH).
//
// Layout: a single u16[] ID table @+0 (short *base); the material IDs live in the same table after the
// textures, offset by matBase@+4 (short). +6 holds a second short count. Getters sign-extend (movsx),
// so the element type is signed short.

// The model resource memory system: cMemorySystem::GetMemorySys() @0x4a3ed0 returns the allocator; its
// GetMemoryHigh(size,name)/FreeMemory(ptr) are @0x4a4050/0x4a4150. The u16-per-id table is tagged
// "Model resources". All three come from MemorySystem.h (included below).
// This TU used to invent `struct cMemSys { Alloc 0x4a4050; Free 0x4a4150; }` plus a FREE function
// `cMemSys *GetMemSys()` 0x4a3ed0 for the allocator -- while ALSO calling the real thing four times below
// (cMemorySystem::GetMemorySys()->FreeMemory, lines ~756/757/938/987). One TU using both spellings of the
// same three functions is the clearest possible proof they are the same functions. The canonicals are in
// MemorySystem.h (already included below) and are DEFINED in src/memory/Memory.cpp, so the view was pure
// duplicate mangling: ?GetMemSys@@YAPAUcMemSys@@XZ, ?Alloc@cMemSys@@..., ?Free@cMemSys@@...
// Note GetMemorySys is a STATIC MEMBER, not a free function, and Alloc's real name/signature is
// GetMemoryHigh(unsigned, char *). Collapsed 2026-07-30 (alias closure).

#include "FMemcpy.h"   // fmemcpy -- the OG copies with the jecxz-guarded rep movsd/movsb helper
#include "RenderGroup.h"   // cRenderGroup spine (this TU is its PS2 home; def moved to the shared header)
#include "RenderObject.h"  // canonical cBoundingBox
#include "Camera.h"
#include "PrimitiveBuffer.h" // cPrimitiveBuffer/cPS2PrimitiveBuffer
#include "VertexBuffer.h"    // cVertexBuffer/cSourceVertexBuffer
#include "MathsConstants.h"

#include "ShadowInfo.h"     // sShadowInfo (0x38; hoisted 2026-12-04 from the local views here + Shadows.cpp)
extern void *operator new(unsigned int size);      // engine op-new wrapper (OG 0x004a4190)

// cApplication viewed via its vtable: GetApp()@0x4a760 returns the singleton; slot 5 (byte +0x14) is a
// no-arg int mode query the model-name compare consults (0 => case-insensitive exact match; else prefix +
// '~' wildcard). Placeholder-virtual view; semantics of slot 5 unconfirmed -> vq5 name.
#include "Application.h"   // canonical cApplication view + GetApp() 0x0049a760; slot 5 = IsEditor (model-name mode query)

extern "C" int _stricmp(const char *a, const char *b);
extern "C" int _strnicmp(const char *a, const char *b, unsigned int n);
extern "C" unsigned int strlen(const char *s);
#pragma intrinsic(strlen)

#include "Models.h"   // cModel spine (this TU is its LR2.MAP home; def moved to the shared header 2026-07-20)

// ---- cModel::Read scaffolding (the model-load factory streams a .MDL file's chunks) ----
#include "Renderer.h"   // cRenderer::SetDelayedTextureLoading (Read's delayed-tex bracket)
#include "File.h"        // cFile (ctor/Read/SeekCurrent/CloseFile/~) — Read streams the .MDL chunks
#include "CollisionSystem.h"   // cCollisionSystem::FixUpPointers (ReadCollisionData fixes up the loaded shell)
#include <string.h>      // (kept for parity with the OG's inline string ops)

extern void *operator new(unsigned int size);   // engine op-new (0x004a4190)

// cRenderSkin — canonical definition lives in SkinProcess.h (its own TU's home). This was a .cpp-LOCAL
// duplicate until 2026-08-01; the spine ratchet flagged it as soon as the real header appeared.
#include "SkinProcess.h"   // cRenderSkin (ctor 0x004e7f10 parses the SKN0 chunk against the model)
#include "PoolConstants.h"
#include "StringConstants.h"

// MyPrintf — global debug printf (declared-only, cdecl varargs).
void MyPrintf(const char *fmt, ...);   // 0x004ab3b0

// The float constant seeding the SKN0 recentre's z-min bound (0x0053545c == 0x4f000000 == 2.1474836e+09).
// The .MDL debug format string used by the collision-regen path (@0x00549bdc).

// cModel::ReplaceTexture(oldId, newId)  (OG 0x004a95b0, 0x7e bytes) — PS2 cModel::ReplaceTexture 0x20cb40.
// For every render group of every detail level, rewrite each texstage slot whose texture id equals oldId
// (or every slot, when oldId == -1) to newId. Walks the texstage entries back-to-front.
void cModel::ReplaceTexture(int oldId, int newId)
{
    for (int i = 0; i < m_detailCount; ++i) {
        int n = m_detailLevels[i].groupCount;
        cRenderGroup *group = m_detailLevels[i].groups;
        for (; n > 0; --n, ++group) {
            for (int j = group->m_textureBlends.m_count - 1; j >= 0; --j) {
                short &texture = group->m_textureBlends.m_blends[j].m_state.m_texture;
                if (oldId == -1 || texture == oldId)
                    texture = (short)newId;
            }
        }
    }
}

// cModelFileInfo::IsModelSame(name)  (OG 0x004a7900, 0x91 bytes) — PS2 cModelFileInfo::IsModelSame 0x20a3d0.
// mode 0: plain case-insensitive whole-string match against the record name @+4. Otherwise: a
// case-insensitive PREFIX match of length strlen(name), accepted when the lengths are equal, or when the
// record name ends in '~' and is exactly one char longer (a truncation wildcard).
int cModelFileInfo::IsModelSame(const char *name)
{
    if (cApplication::GetApp()->IsEditor() == 0)
        return _stricmp(name, this->name) == 0;
    int nameLen = strlen(name);
    int recLen = strlen(this->name);
    if (_strnicmp(name, this->name, nameLen) == 0) {
        if (nameLen == recLen)
            return 1;
        if (this->name[recLen - 1] == '~' && nameLen == recLen - 1)
            return 1;
    }
    return 0;
}

// 0x004a79a0. LR2.MAP StoreNewRecord__14cModelFileInfoFP6cModelPCc;
// PAL Read 0x20a860 inlines the model assignment, strcpy, and initial reference.
void cModelFileInfo::StoreNewRecord(cModel *model, const char *name)
{
    this->model = model;
    strcpy(this->name, name);
    refcount = 1;
}

// 0x004a79e0. LR2.MAP GetLoadedModelPointer; inlined into PAL Read.
cModel *cModelTracker::GetLoadedModelPointer(const char *name)
{
    for (unsigned int i = 0; i < (unsigned int)count; ++i) {
        if (entries[i].model == 0)
            return 0;
        if (entries[i].IsModelSame(name))
            return entries[i].model;
    }
    return 0;
}

// 0x004a7a30. LR2.MAP StoreNewModel; PAL Read scans the same 512 slots.
void cModelTracker::StoreNewModel(cModel *model, const char *name)
{
    unsigned int i;
    for (i = 0; i < 512; ++i) {
        if (entries[i].model == 0)
            break;
    }
    entries[i].StoreNewRecord(model, name);
    ++count;
}

// 0x004a7b20. LR2.MAP AddNewReference; inlined into the PAL Read cache hit.
void cModelTracker::AddNewReference(cModel *model)
{
    unsigned int i;
    for (i = 0; i < (unsigned int)count; ++i) {
        if (entries[i].model == model)
            break;
    }
    ++entries[i].refcount;
}

cModelTracker gModelTracker;   // 0x00579168

// cModel::FinaliseRenderGroups()  (OG 0x004a9020, 0x50 bytes) — PS2 cModel::FinaliseRenderGroups 0x20c010.
// For every render group of every detail level, hand the group record to the manager (slot 18) to finalise
// its platform buffers. detailCount@+0x20 is re-read each outer pass (aliased across the manager vcall).
void cModel::FinaliseRenderGroups()
{
    for (int i = 0; i < m_detailCount; ++i) {
        cRenderGroup *group = m_detailLevels[i].groups;
        int count = m_detailLevels[i].groupCount;
        for (int j = 0; j < count; ++j, ++group)
            gpRenderer->FinaliseRenderGroup(*group);
    }
}

// cModel::Read(name, a, b, c)  (OG 0x004a7d40, 0x373 bytes; PS2 cModel::Read 0x20a860) — the model-load factory.
// STATIC. When caching is enabled (b==0) a cached copy is ref-bumped and returned. Otherwise allocate + default-
// init the model header ('MDL2' magic @+0, +0x24=1, rest zeroed), open the .MDL file, and stream its chunk list:
// SHA0 -> ReadShadowInfo, SKN0 -> build a cRenderSkin @+0x18 and recentre the 8 shadow verts about their AABB
// centre, COLD (only when a==1) -> ReadCollisionData (a 0 result flags a regen). Finalise the render groups,
// optionally ask the app to regenerate collision, register the model in the cache (b==0), and return it.
// The staged Vector midpoint and inferred reading-completion flag reproduce the PC's float stores
// and shared read head. Source-shape evidence: docs/evidence/render/ModelLoading.md.
cModel *cModel::Read(const char *name, int a, int b, int c)
{
    cModel *m;
    if (b == 0) {
        m = gModelTracker.GetLoadedModelPointer(name);
        if (m != 0) {
            gModelTracker.AddNewReference(m);
            return m;
        }
    }
    m = new cModel;
    int ok;
    cFile file(name, (FileAccessType)0, &ok);
    if (ok == 0)
        return 0;
    gpRenderer->SetDelayedTextureLoading(1);
    m->ReadModel(name, file, b, c);
    int colFail = 0;
    unsigned int tag, size;
    bool reading = true; // [inferred] ordinary chunk-reader completion state
    while (reading) {
        if (file.Read(&tag, 4, 1) == 0 || tag == 0 || file.Read(&size, 4, 1) == 0) {
            reading = false;
            continue;
        }
        switch (tag) {
        case 0x30414853: {                            // 'SHA0'
            m->ReadShadowInfo(file, 0x30414853, size);
            break;
        }
        case 0x304e4b53: {                     // 'SKN0'
            m->m_skin = new cRenderSkin(m, file);
            Vector *verts = m->m_boundingBox ? m->m_boundingBox->m_corners : 0;
            if (verts != 0) {
                Vector low(2147483647.0f, 2147483647.0f, 2147483647.0f);
                Vector high(-2147483647.0f, -2147483647.0f, -2147483647.0f);
                int i;
                for (i = 0; i < 8; ++i) {
                    const Vector &corner = verts[i];
                    if (low.x > corner.x) low.x = corner.x;
                    if (low.y > corner.y) low.y = corner.y;
                    if (low.z > corner.z) low.z = corner.z;
                    if (high.x < corner.x) high.x = corner.x;
                    if (high.y < corner.y) high.y = corner.y;
                    if (high.z < corner.z) high.z = corner.z;
                }
                Vector centre = high;
                centre.x -= low.x; centre.y -= low.y; centre.z -= low.z;
                centre.x *= 0.5f; centre.y *= 0.5f; centre.z *= 0.5f;
                centre += low;
                for (i = 0; i < 8; ++i) {
                    verts[i].x -= centre.x;
                    verts[i].y -= centre.y;
                    verts[i].z -= centre.z;
                }
            }
            break;
        }
        case 0x444c4f43:
          if (a == 1) {           // 'COLD' (collision, only when requested)
            if (m->ReadCollisionData(file, 0x444c4f43, size) == 0)
                colFail = 1;
          } else {
            file.SeekCurrent(size);
          }
          break;
        default:
            file.SeekCurrent(size);
            break;
        }
    }
    file.CloseFile();
    gpRenderer->SetDelayedTextureLoading(0);
    m->FinaliseRenderGroups();
    if (colFail) {
        MyPrintf(gRegenCollisionFmt, name);
        cApplication::GetApp()->RegenerateCollisionData(name, m);
    }
    if (b == 0)
        gModelTracker.StoreNewModel(m, name);
    return m;
}

// cModel::ResetCollData(void* shell, int size)  (OG 0x004a7d00, 0x3b bytes; oracle
// `ResetCollData__6cModelFP15cCollisionShellUi`. PC-outlined, PS2 inlines it into
// ReadCollisionData) — free any existing collision shell (@+0x40) through the collision system, then store the new
// shell and its size (@+0x44).
void cModel::ResetCollData(void *shell, int size)
{
    if (m_collShell != 0)
        cCollisionSystem::FreeMemory(m_collShell);
    m_collShell = (cCollisionShell *)shell;
    m_collSize = size;
}

// cModel::ReadCollisionData(cFile&, tag, size)  (OG 0x004a80c0, 0x71 bytes; PS2 cModel::ReadCollisionData 0x20ad90) —
// consume a COLD chunk: drop any existing collision shell, and (for a non-empty COLD chunk) allocate `size` bytes,
// stream the shell in, and fix up its internal pointers. Returns 2 for an empty chunk, else FixUpPointers' success.
int cModel::ReadCollisionData(cFile &f, unsigned tag, int size)
{
    ResetCollData(0, 0);
    if (tag != 0x444c4f43)                 // 'COLD'
        return 0;
    m_collSize = size;
    if (size == 0) {
        m_collShell = 0;
        return 2;
    }
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    void *buf = ms->GetMemoryHigh(m_collSize, "New Collision Data");
    m_collShell = (cCollisionShell *)buf;
    f.Read(buf, m_collSize, 1);
    return cCollisionSystem::FixUpPointers((cCollisionShell *)m_collShell) != 0;
}

// cModel::SetShadowable(enable, name, flag)  (OG 0x004a9630, 0x4f bytes) — PS2 cModel::SetShadowable 0x20cbf0.
// enable==0 tears down existing shadow info; otherwise (re)build it, but force flag off if the manager
// reports shadow volumes unavailable (slot 100). On a solid-shadow build (flag==1) mark the model @+4.
void cModel::SetShadowable(int enable, const char *name, int flag)
{
    if (enable != 0) {
        if (gpRenderer->UsesShadowVolumes() == 0)
            flag = 0;
        ProduceShadowInfo(flag, name);
        if (flag == 1)
            m_solidShadow = 1;
    } else {
        DeleteShadowInfo();
    }
}

// cModelResources::Initialise(int,int) — OG 0x4a9710. Store the texture/material counts (@+4/+6) and
// allocate the (numTex+numMat) u16 ID table @+0, tagged "Model resources".
void cModelResources::Initialise(int numTextures, int numMaterials)
{
    m_numTextures = (short)numTextures;
    m_numMaterials = (short)numMaterials;
    cMemorySystem *m = cMemorySystem::GetMemorySys();
    m_ids = (short *)m->GetMemoryHigh(((int)m_numMaterials + (int)m_numTextures) * 2, "Model resources");
}

// cModelResources::Shutdown() — OG 0x4a9750. Free the ID table (if allocated) then Reset the header.
void cModelResources::Shutdown()
{
    if (m_ids != 0) {
        cMemorySystem *m = cMemorySystem::GetMemorySys();
        m->FreeMemory(m_ids);
    }
    Reset();
}

// cModelResources::UnloadResources() — OG 0x4a9770. Release every material then every texture back to the
// global resource manager, then clear the counts. (Keeps the ID table allocated; Shutdown frees that.)
void cModelResources::UnloadResources()
{
    if (m_ids != 0) {
        int i = m_numMaterials;
        while (--i >= 0)
            gpRenderer->UnloadMaterial(GetMaterial(i));
        int j = m_numTextures;
        while (--j >= 0)
            gpRenderer->UnloadTexture(GetTexture(j), 1);
        m_numMaterials = 0;
        m_numTextures = 0;
    }
}

// cModelResources::GetTexture(int) const — OG 0x4a97e0. base[index] from the ID table @+0.
int cModelResources::GetTexture(int index) const
{
    short *base = m_ids;
    return base[index];
}

// cModelResources::GetMaterial(int) const — OG 0x4a97f0. base[matBase@+4 + index] (materials follow the
// textures in the same table).
int cModelResources::GetMaterial(int index) const
{
    return m_ids[m_numTextures + index];
}

// cModelResources::SetTexture(int,int) — OG 0x4a9810. base[index] = (short)id.
void cModelResources::SetTexture(int index, int id)
{
    short *base = m_ids;
    base[index] = (short)id;
}

// cModelResources::SetMaterial(int,int) — OG 0x4a9830. base[matBase@+4 + index] = (short)id.
void cModelResources::SetMaterial(int index, int id)
{
    m_ids[m_numTextures + index] = (short)id;
}

// cModelResources::Reset() — OG 0x4a97d0. Clear the table ptr@+0 and the two shorts @+6/+4.
void cModelResources::Reset()
{
    m_ids = 0;
    m_numMaterials = 0;
    m_numTextures = 0;
}

// Absolute value of a float with its sign bit masked off. Name [inferred].
static inline float ModelsAbs(float value)
{
    int bits = *(int *)&value & 0x7fffffff;
    return *(float *)&bits;
}

// Two vectors equal within 0.0001. Name [inferred]; expanded in CopyWithOffset with a zero vector on the left, which is
// why each component of the offset is negated first (0x004a933b).
static inline int IsSameVector(const Vector &a, const Vector &b)
{
    return ModelsAbs(a.x - b.x) <= gRepeatWidthThreshold && ModelsAbs(a.y - b.y) <= gRepeatWidthThreshold &&
           ModelsAbs(a.z - b.z) <= gRepeatWidthThreshold;
}

// cRenderGroup::CopyWithOffset(const cRenderGroup &, const Vector &)  (OG 0x004a9300, 0x276 bytes; PS2 0x0020c5b0) --
// copy a group and give it vertex and index buffers of its own. With an offset the new vertices are moved by it; the
// vertex buffer is made modifiable for that and then gets the setting of the first one.
cRenderGroup &cRenderGroup::CopyWithOffset(const cRenderGroup &o, const Vector &off)
{
    fmemcpy(this, &o, sizeof(cRenderGroup));
    if (fc != 0) {
        if (IsSameVector(Vector(0.0f, 0.0f, 0.0f), off)) {
            fc = gpRenderer->CreateVertexBuffer(fc->GetFlags(), fc->GetNumVertices(), fc->GetNumTextureCoords(),
                                                fc->m_modifiable);
            fc->AddVertices(*o.fc, 0);
        } else {
            fc = gpRenderer->CreateVertexBuffer(fc->GetFlags(), fc->GetNumVertices(), fc->GetNumTextureCoords(), 1);
            fc->AddVertices(*o.fc, 0);
            if (fc->Open(0, fc->GetNumVertices(), 0, 0) == 1) {
                fc->SetVertex(0);
                for (int i = 0; i < fc->GetNumVertices(); i++) {
                    Vector *vertex = fc->GetVector();
                    *vertex += off;
                    fc->SetNextVertex();
                }
                fc->Close(1);
            }
            fc->SetModifiable(fc->m_modifiable);
        }
    }
    if (f10 != 0) {
        f10 = gpRenderer->CreatePrimitiveBuffer(o.f10->GetType(), o.f10->GetNumIndices());
        if (f10->Open(0, o.f10->GetNumIndicesUsed(), 1) == 1) {
            f10->AddIndices(o.f10->GetIndices(), o.f10->GetNumIndicesUsed());
            f10->Close(1, 1);
        }
    }
    if (f8 != 0)
        f8 = 0;
    gpRenderer->FinaliseRenderGroup(*this);
    return *this;
}

// cRenderGroup::operator=(const cRenderGroup&) — OG 0x4a9580. Assignment is a zero-offset copy: build a
// Vector(0,0,0) on the stack and forward to CopyWithOffset(other, zero), returning its result.
// PS2 twin __as__12cRenderGroupFRC12cRenderGroup 0x20cb10 (identical: zero Vector then call CopyWithOffset).
cRenderGroup &cRenderGroup::operator=(const cRenderGroup &o)
{
    Vector zero(0.0f, 0.0f, 0.0f);
    return CopyWithOffset(o, zero);
}

// cRenderGroup::~cRenderGroup() — OG 0x4a7cc0 (non-deleting RealDtor; PS2 __dt__12cRenderGroupFv 0x20a750).
// Free the id buffer @+8 (via the memory system), then Delete each live polymorphic sub-resource
// @+0x10 then @+0xc (the last is a tail-call). ICF-fold hub: same-shaped dtors in other TUs (terrain
// sTerrMip4Accel::Dtor, FlameTrail) fold onto this address and alias it.
cRenderGroup::~cRenderGroup()
{
    if (f8 != 0) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory((void *)f8);
    }
    if (f10 != 0)
        f10->Delete();
    if (fc != 0)
        fc->Delete();
}

// cDetailLevel::cDetailLevel() — OG 0x4a8ec0. Zero the three dword fields @+8/+0xc/+0x10.
cDetailLevel::cDetailLevel()
{
    groupCount = 0;
    groupData = 0;
    groups = 0;
}

// cDetailLevel::Delete()  (OG 0x004a7c60, 0x5a bytes; PS2 Delete__12cDetailLevelFv) — release the two
// owned arrays and reset the count. The pairing with the ctor is exact: the ctor zeroes +8/+0xc/+0x10 and
// this frees +0x10 and +0xc, then zeroes +8. The +0x10 array is cRenderGroup[] (0x3c stride, and it HAS a
// destructor, so new[] left an element count in the cookie at p-4 and delete[] walks the array backwards
// before freeing p-4); the +0xc array's element type has no destructor, so its delete[] degenerates to a
// bare operator delete on the pointer itself. Callees: cRenderGroup::~cRenderGroup 0x004a7cc0 and
// operator delete 0x004a41b0. Sole caller: cModel::~cModel's LOD walk (Models.cpp ~1096).
void cDetailLevel::Delete()
{
    if (groups != 0) {
        delete[] groups;
        groups = 0;
    }
    if (groupData != 0) {
        ::operator delete(groupData);
        groupData = 0;
    }
    groupCount = 0;
}



// ============================================================================
// cModel::ReadModel — the .MDL model-geometry parser (OG 0x004a8140, 0xcfc = 3324 bytes;
// PS2 cModel::ReadModel 0x0020ae70). The last and by far the largest cModel::Read callee.
// ============================================================================
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys/GetMemory/FreeMemory — the temp texture/vertex tables
extern void *operator new[](unsigned int size);   // engine array op-new (aliases 0x004a4190)
extern "C" double sqrt(double);                    // bbox circular-radius (x87 SQRT floor)

// The render/resource god-object viewed through ITS vtable (the same singleton @0x549dfc as gpRenderer /
// gpRenderer / gpRenderer). ReadModel threads ~9 slots through it; only those carry real signatures
// (placeholder virtual view). Slot index = vtable byte offset / 4. PS2 threads the
// identical calls through a +0x4f8 sub-object at slot = PC-slot + 8; on PC they are direct gpRenderer vcalls.
//   0x44 s17  build the vertex/render buffer      0x48 s18  finalise a render group
//   0x70 s28  texture-state query (detail pass)   0x74 s29  texture-valid query (colour pass)
//   0x78 s30  is-texture-loaded query             0x100 s64 make a primitive (index) buffer
//   0x110 s68 vertex-format flag                  0x15c s87 collision-embed (G2G) chunk handler
//   0x164 s89 make an index buffer (colour path)
#include "Textures.h"        // cMaterialProps/cShadeProps and renderer material overload

// One serialized texture record in the .MDL table (0x108-byte stride).
struct sModelBitmapRecord {
    char name[0x100];
    int mapType;       // +0x100
    int sourceIndex;   // +0x104; self-index means this record owns the texture load
};
typedef char _chk_sModelBitmapRecord_size[(sizeof(sModelBitmapRecord) == 0x108) ? 1 : -1];

// PC 0x004a8ed0, PAL 0x0020be90: classify the horizontal proportions of all
// eight corners. Both versions retain all six bounds, although only X/Z enter
// the final ratio test. The integer-limit constants round identically to float.
void cBoundingBox::CalculateCircular()
{
    m_unk60 = 1;
    Vector low(2147483647.0f, 2147483647.0f, 2147483647.0f);
    Vector high(-2147483647.0f, -2147483647.0f, -2147483647.0f);
    for (int i = 0; i < 8; ++i) {
        if (low.x > m_corners[i].x) low.x = m_corners[i].x;
        if (low.y > m_corners[i].y) low.y = m_corners[i].y;
        if (low.z > m_corners[i].z) low.z = m_corners[i].z;
        if (high.x < m_corners[i].x) high.x = m_corners[i].x;
        if (high.y < m_corners[i].y) high.y = m_corners[i].y;
        if (high.z < m_corners[i].z) high.z = m_corners[i].z;
    }
    float width = high.x - low.x;
    float depth = high.z - low.z;
    if (width < depth) {
        if (depth > 0.0f && width / depth > 0.5f)
            m_unk60 = 0;
    } else {
        if (width > 0.0f && depth / width > 0.5f)
            m_unk60 = 0;
    }
}

// .MDL bounding-box math (declared-only; behavioural — reconstructed as an x87-FP floor). RotAnglesToMatrix
// builds the box orientation from a single yaw angle; each of the 8 corners is transformed by it; the
// circular (bounding-sphere) radius is the half-diagonal length; CalculateCircular finalises the box.
// cModel::ReadModel(name, f, b, c)  (OG 0x004a8140; PS2 cModel::ReadModel 0x0020ae70). Streams the body of a
// .MDL file into `this`: header + version-gated bounding box, the texture table (loading each bitmap through
// the renderer), the cModelResources id tables, the material list, and the GE0/GE1 render-group tree (detail
// levels -> render groups -> per-group texstage remap + vertex/index buffers). `b` (param4) seeds the per-group
// colour flag; `c` (param5) rides through to the collision-embed handler; `name` is unused by the parser.
// Raw-free typed reconstruction. The current source-shape floor and measured candidate forms are recorded in
// docs/evidence/render/ModelLoading.md; do not retain byte-offset views or compiler-shaped stand-ins here.
void cModel::ReadModel(const char *name, cFile &f, int b, int c)
{
    (void)name;
    int colourOnly = 0;                          // bVar3 — the GE2 collision-embed 'colour-only' path
    unsigned idxCount = 0;                       // last group's index count (carries across groups)

    // ---- Phase 1: header ----
    f.Read(&m_magic, 4, 1);             // file magic overwrites the 'MDL2' Read() set (@+0)
    unsigned spare;
    if (m_magic > 0x314c444c)           // newer format: a spare dword follows
        f.Read(&spare, 4, 1);
    f.Read(&m_unknown34, 0xc, 1);       // @+0x34..+0x3f
    f.Read(&m_radius, 4, 1);            // @+0x08

    // ---- Phase 2: version-gated bounding box (x87 FP floor) ----
    if (m_magic < 0x314c444d) {
        m_referenceCount = 0;          // @+0x24 cleared for the old format
    } else {
        f.Read(&m_referenceCount, 4, 1); // @+0x24 spare
        int bboxCount;
        f.Read(&bboxCount, 4, 1);
        if (bboxCount != 0) {
            cBoundingBox *bbox = (cBoundingBox *)::operator new(sizeof(cBoundingBox));
            if (bbox != 0) {
                bbox->m_unk60 = 1;
                bbox->m_unk70 = 0.0f;
            }
            m_boundingBox = bbox;       // @+0x14 bounding-box ptr
            float rd[9];                        // min/max components (6) + offset (3)
            f.Read(rd, 0x24, 1);
            float rot;
            f.Read(&rot, 4, 1);
            Vector angles(0.0f, rot, 0.0f);
            Matrix mat;
            mat.RotAnglesToMatrix(angles);
            // Assemble the 8 corners of the min/max box.
            bbox->m_corners[0].x = rd[0]; bbox->m_corners[0].y = rd[4]; bbox->m_corners[0].z = rd[2];
            bbox->m_corners[1].x = rd[0]; bbox->m_corners[1].y = rd[1]; bbox->m_corners[1].z = rd[2];
            bbox->m_corners[2].x = rd[3]; bbox->m_corners[2].y = rd[4]; bbox->m_corners[2].z = rd[2];
            bbox->m_corners[3].x = rd[3]; bbox->m_corners[3].y = rd[1]; bbox->m_corners[3].z = rd[2];
            bbox->m_corners[4].x = rd[0]; bbox->m_corners[4].y = rd[4]; bbox->m_corners[4].z = rd[5];
            bbox->m_corners[5].x = rd[0]; bbox->m_corners[5].y = rd[1]; bbox->m_corners[5].z = rd[5];
            bbox->m_corners[6].x = rd[3]; bbox->m_corners[6].y = rd[4]; bbox->m_corners[6].z = rd[5];
            bbox->m_corners[7].x = rd[3]; bbox->m_corners[7].y = rd[1]; bbox->m_corners[7].z = rd[5];
            Vector *pv = bbox->m_corners;
            int i;
            for (i = 0; i < 8; i++) {
                *pv *= mat;
                pv->x += rd[6];
                pv->y += rd[7];
                pv->z += rd[8];
                ++pv;
            }
            bbox->m_centre.x = bbox->m_corners[6].x - bbox->m_corners[1].x;
            bbox->m_centre.y = bbox->m_corners[6].y - bbox->m_corners[1].y;
            bbox->m_centre.z = bbox->m_corners[6].z - bbox->m_corners[1].z;
            bbox->m_centre.x *= 0.5f;
            bbox->m_centre.y *= 0.5f;
            bbox->m_centre.z *= 0.5f;
            float r2 = bbox->m_centre.z * bbox->m_centre.z +
                       bbox->m_centre.x * bbox->m_centre.x +
                       bbox->m_centre.y * bbox->m_centre.y;
            float radius = 0.0f;
            if (r2 > 0.0f)
                radius = (float)sqrt((double)r2);
            bbox->m_unk70 = radius;
            bbox->m_centre.x += bbox->m_corners[1].x;
            bbox->m_centre.y += bbox->m_corners[1].y;
            bbox->m_centre.z += bbox->m_corners[1].z;
            m_boundingBox->CalculateCircular();
        }
        char scratch40[0x40];
        f.Read(scratch40, 0x40, 1);
    }

    // ---- Phase 3: texture table ----
    int texCount;
    f.Read(&texCount, 4, 1);
    sModelBitmapRecord *tmpRecs = (sModelBitmapRecord *)cMemorySystem::GetMemorySys()->GetMemory(
        (unsigned)(texCount * sizeof(sModelBitmapRecord)), (char *)"Temporary model bitmaps");
    int  *tmpIds  = (int *)cMemorySystem::GetMemorySys()->GetMemory((unsigned)(texCount * 4),
                                                                    (char *)"Temporary model bitmap indices");
    f.Read(tmpRecs, texCount * sizeof(sModelBitmapRecord), 1);
    {
        sModelBitmapRecord *rec = tmpRecs;
        int i;
        for (i = 0; i < texCount; i++) {
            if (gpRenderer->IsEffectAvailable(rec->mapType) == 1) {
                if (i == rec->sourceIndex)
                    tmpIds[i] = gpRenderer->LoadTexture(rec->name, rec->mapType, -1, 1, 1);
                else
                    tmpIds[i] = gpRenderer->LoadTexture(rec->name, rec->mapType,
                                                       tmpIds[rec->sourceIndex], 1, 1);
            } else {
                tmpIds[i] = -1;
            }
            ++rec;
        }
    }

    // ---- Phase 4: cModelResources id tables ----
    int matCount;
    f.Read(&matCount, 4, 1);
    m_resources.Initialise(texCount, matCount);
    {
        int i;
        for (i = 0; i < texCount; i++)
            m_resources.SetTexture(i, tmpIds[i]);
    }
    cMemorySystem::GetMemorySys()->FreeMemory(tmpIds);
    cMemorySystem::GetMemorySys()->FreeMemory(tmpRecs);

    // ---- Phase 5: materials ----
    {
        int i;
        for (i = 0; i < matCount; i++) {
            cMaterialProps props;
            cShadeProps shade;
            shade.f00 = 0;
            if (m_magic < 0x324c444d) {  // old format: read a compact shade record + convert
                f.Read(&shade, sizeof(shade), 1);
                props.Convert(shade);
            } else {
                f.Read(&props, sizeof(cMaterialProps), 1);
            }
            int matId = gpRenderer->LoadMaterial(&props, 1);
            m_resources.SetMaterial(i, matId);
        }
    }

    // ---- Phase 6: chunk tag for the render-group tree ----
    unsigned tag;
    int chunkSize = 0;
    if (m_magic < 0x314c444d) {
        tag = 0x304f4547;                       // 'GE0' for the old format
    } else {
        f.Read(&tag, 4, 1);
        f.Read(&chunkSize, 4, 1);
        if (tag == 0x30473250) {                // 'G2G' collision-embed chunk
            if (gpRenderer->InitialisePlatformSpecificGeometry((int)&f, (int)this,
                                                               0x30473250, chunkSize, b, c) == 0)
                f.SeekCurrent(chunkSize);
            else
                colourOnly = true;
            f.Read(&tag, 4, 1);
            f.Read(&chunkSize, 4, 1);
        }
        if (tag != 0x304f4547 && tag != 0x314f4547)
            goto tail;
    }

    // ---- Phase 7: detail-level / render-group tree (the giant GE0/GE1 loop) ----
    {
        f.Read(&m_detailCount, 4, 1);    // @+0x20 detailCount
        unsigned count = (unsigned)m_detailCount;
        cDetailLevel *details = new cDetailLevel[count];   // stride 0x14
        m_detailLevels = details;        // @+0x0c
        {
            int n = 0;
            while (n < (int)count) {
                ++n;
                details[n - 1].f0 = n;           // number the detail levels 1..count
            }
        }
        int di;
        for (di = 0; di < m_detailCount; di++) {
            cDetailLevel *detail = &m_detailLevels[di];
            int groupCount;
            if (tag == 0x314f4547) {             // 'GE1': the detail header carries its group table inline
                f.Read(detail, sizeof(*detail), 1);
                groupCount = detail->groupCount; // @+0x08
                if (detail->groupData != 0) {    // @+0x0c — a per-group header table follows
                    void *ghdr = ::operator new(groupCount * 0xc);
                    detail->groupData = (Vector *)ghdr;
                    f.Read(ghdr, groupCount * 0xc, 1);
                }
            } else {                             // 'GE0'
                f.Read(&groupCount, 4, 1);
                detail->groupCount = groupCount; // @+0x08
            }
            cRenderGroup *groups = new cRenderGroup[groupCount];   // stride 0x3c
            detail->groups = groups;             // @+0x10

            int gi;
            for (gi = 0; gi < groupCount; gi++) {
                cRenderGroup *group = &groups[gi];
                int colourFlag = b;
                int anyValid = 0;
                f.Read(group, sizeof(*group), 1);
                group->f8 = 0;
                group->fc = 0;
                group->f10 = 0;

                // Pass A: mark whether any texstage has a valid texture, and remap each texstage id.
                {
                    int k;
                    for (k = 0; k < group->m_textureBlends.m_count; k++) {
                        cTextureBlend *stage = &group->m_textureBlends.m_blends[k];
                        if (gpRenderer->DoesMapTypeModifyVertices(stage->m_mapType) == 1)
                            anyValid = 1;
                        if (stage->m_state.m_texture != -1)
                            stage->m_state.m_texture = (short)m_resources.GetTexture(
                                stage->m_state.m_texture);
                    }
                    if (anyValid)
                        colourFlag = 1;
                }
                // Remap the group material id.
                group->f4 = (unsigned short)m_resources.GetMaterial((short)group->f4);
                // Pass B: force the detail nibble to 0xf on texstages whose texture is not loaded.
                {
                    int k;
                    for (k = 0; k < group->m_textureBlends.m_count; k++) {
                        cTextureBlend *stage = &group->m_textureBlends.m_blends[k];
                        if (gpRenderer->DoesMapTypeHaveCoordSet(stage->m_mapType) == 0)
                            stage->m_state.m_b7 = 0xf;
                    }
                }
                // Pass C: highest real detail nibble -> group detail-level count @+0x1b.
                {
                    unsigned char maxNib = 0;
                    short s;
                    for (s = 0; s < group->m_textureBlends.m_count; s++) {
                        unsigned char nib = group->m_textureBlends.m_blends[s].m_state.m_b7 & 0xf;
                        if (nib != 0xf && maxNib < nib)
                            maxNib = nib;
                    }
                    group->m_textureBlends.m_b7 = maxNib + 1;
                }
                // Pass D: assign each texstage its detail-level slot.
                {
                    int k;
                    for (k = 0; k < group->m_textureBlends.m_count; k++) {
                        cTextureBlend *stage = &group->m_textureBlends.m_blends[k];
                        int slot = 0;
                        if (gpRenderer->DoesMapTypeHaveCoordSet(stage->m_mapType) == 1 &&
                            (slot = (char)stage->m_state.m_b7 & 0xf) == 0xf) {
                            slot = 0;
                            int found;
                            do {
                                int j = 0;
                                while (j < group->m_textureBlends.m_count &&
                                       slot != ((char)group->m_textureBlends.m_blends[j].m_state.m_b7 & 0xf)) {
                                    j++;
                                }
                                found = j;
                            } while (found != group->m_textureBlends.m_count && (slot++, slot < 4));
                            if ((int)(char)group->m_textureBlends.m_b7 <= slot)
                                group->m_textureBlends.m_b7 = slot + 1;
                        }
                        stage->m_state.m_b7 = (char)slot;
                    }
                }

                // Vertex-format block + vertex/index buffers.
                unsigned char vfmt[sizeof(cSourceVertexBuffer)];
                cSourceVertexBuffer *source = (cSourceVertexBuffer *)vfmt;
                source->field1a = 0;
                char *vbuf = 0;
                f.Read(vfmt, sizeof(vfmt), 1);
                unsigned short vcount = source->field1a;
                int stride = source->size10;
                short usedTemp = 0;
                if (colourOnly) {
                    f.SeekCurrent((unsigned)vcount * stride);
                    group->fc = 0;
                    group->f10 = 0;
                    vbuf = 0;
                    usedTemp = 0;
                } else {
                    vbuf = (char *)cMemorySystem::GetMemorySys()->GetMemory((unsigned)vcount * stride,
                                                                           (char *)"Temporary vertex buffer");
                    usedTemp = 0;
                    f.Read(vbuf, (unsigned)vcount * stride, 1);
                    unsigned vff = gpRenderer->GetAdditionalVertexFlags(group->m_textureBlends.m_mapTypes);
                    unsigned short fmtFlag = source->flags18;
                    unsigned char mask = group->m_textureBlends.m_b7;
                    cVertexBuffer *vb = gpRenderer->CreateVertexBuffer(vff | fmtFlag, vcount, mask, colourFlag);
                    group->fc = vb;
                    vb->AddVertices(*source, 0);
                    cMemorySystem::GetMemorySys()->FreeMemory(vbuf);
                }

                // Index count from the primitive type (two encodings by version).
                int primType;
                if (m_magic < 0x314c444d) {
                    f.Read(&primType, 4, 1);
                    switch (primType) {
                    case 0: idxCount = (unsigned)group->f0 * 3;   break;
                    case 1:
                    case 2: idxCount = group->f0 + 2;             break;
                    case 3: idxCount = (unsigned)group->f0 << 1;  break;
                    case 4: idxCount = group->f0 + 1;             break;
                    case 5: idxCount = group->f0;                  break;
                    }
                } else {
                    int hdr[3];
                    f.Read(hdr, 0xc, 1);
                    primType = hdr[0];
                    int raw = hdr[1];   // OG 0x004a8be9: mov ebx,[esp+0x34] = hdr[1] (hdr base esp+0x30)
                    idxCount = (unsigned)raw;
                    switch (primType) {
                    case 0: group->f0 = (unsigned short)(raw / 3);   break;
                    case 1:
                    case 2: group->f0 = (unsigned short)(raw - 2);   break;
                    case 3: group->f0 = (unsigned short)(raw / 2);   break;  // SIGNED /2: OG 0x004a8c30 mov eax,ebx / cdq / sub eax,edx / sar eax,1
                    case 4: group->f0 = (unsigned short)(raw - 1);   break;
                    case 5: group->f0 = (unsigned short)raw;         break;
                    }
                }

                if (colourOnly) {
                    int ib = gpRenderer->GetPlatformSpecificGeometry(m_unknown1c, di, gi);
                    f.SeekCurrent(idxCount << 1);
                    cPS2PrimitiveBuffer *pbuf = gpRenderer->CreatePrimitiveBuffer((ePrimitiveType)6, 0);
                    group->f10 = pbuf;
                    pbuf->indexBase = (unsigned short *)ib;
                } else {
                    cPS2PrimitiveBuffer *pbuf = gpRenderer->CreatePrimitiveBuffer((ePrimitiveType)primType, idxCount);
                    group->f10 = pbuf;
                    if (pbuf->Open(0, idxCount, 1) == 1) {
                        pbuf->AddIndicesFromFile(f, idxCount);
                        pbuf->Close(1, 1);
                    }
                }
                gpRenderer->FinaliseRenderGroup(*group);
                if ((group->m_textureBlends.m_mapTypes & 8) != 0)
                    m_solidShadow = 1;     // @+0x04 — this model needs occluding
                if (usedTemp != 0 && vbuf != 0)
                    cMemorySystem::GetMemorySys()->FreeMemory(vbuf);
            }
        }
    }

    // ---- Phase 8: pick the detail level whose type == 3 ----
tail:
    {
        int i = 0;
        if (m_detailCount > 0) {
            cDetailLevel *dl = m_detailLevels;
            do {
                if (dl->f0 == 3) {
                    m_fadeGroups = dl;
                    return;
                }
                i++;
                ++dl;
            } while (i < m_detailCount);
        }
    }
    m_fadeGroups = 0;
}

// cModelTracker::DeleteModel(cModel*)  (OG 0x004a7a70, 0xaf bytes; PS2 0x0020a4b0) — find the model's entry,
// drop a reference; if it was the last (refcount < 2) remove the entry (compacting the array down over it),
// null the vacated slot, and free the model. Returns 1 if freed, 0 if only the refcount dropped.
int cModelTracker::DeleteModel(cModel *model)
{
    unsigned n = count;
    unsigned i = 0;
    for (; i < n; ++i) {
        if (entries[i].model == model) break;
    }
    if ((unsigned)entries[i].refcount > 1) {
        --entries[i].refcount;
        return 0;
    }
    count = n - 1;
    for (; i < (unsigned)count; ++i)
        entries[i] = entries[i+1];
    cModelFileInfo *entry = &entries[i];
    entry->model = 0;
    entry->refcount = 0;
    delete model;
    return 1;
}

// cModel::~cModel()  (OG 0x004a7ba0, 0xb1 bytes; PS2 __dt__6cModelFv 0x0020a5c0) -- release everything the
// model owns: the embedded resource block (@+0x2c), the collision shell (@+0x40), the shadow registration,
// the render skin (@+0x18), the detail-level array (@+0x0c, count @+0x20, stride 0x14, walked BACKWARD),
// then hand the model back to the renderer (slot 88) , shut the resource block down and free @+0x14.
// NON-VIRTUAL: the body stores no vtable, so this is the plain real dtor; the ??_G thunk is separate.
// The PS2 twin frees the detail-level array with operator delete[] on (ptr - 0x10) (a GCC array cookie);
// the PC build calls plain operator delete on the pointer itself -- follow the PC.
cModel::~cModel()
{
    m_resources.UnloadResources();
    if (m_collShell != 0) {
        cCollisionSystem::FreeMemory(m_collShell);
        m_collShell = 0;
    }
    SetShadowable(0, 0, 1);
    if (m_skin != 0) {
        delete m_skin;
        m_skin = 0;
    }
    if (m_detailLevels != 0) {
        for (int i = m_detailCount - 1; i >= 0; --i)
            m_detailLevels[i].Delete();
        delete[] m_detailLevels;
    }
    gpRenderer->DeletePlatformSpecificGeometry((int)this);
    m_resources.Shutdown();
    if (m_boundingBox != 0)
        ::operator delete(m_boundingBox);
}

// PC 0x004a9070 / PAL 0x0020c0d0: copy the flat model header, then
// replace its owned bounding box, detail groups, shadow descriptor and shell.
cModel &cModel::operator=(const cModel &other)
{
    fmemcpy(this, &other, sizeof(cModel));
    if (m_boundingBox) {
        m_boundingBox = new cBoundingBox;
        fmemcpy(m_boundingBox, other.m_boundingBox, sizeof(cBoundingBox));
    }
    m_resources.Reset();
    int count = m_detailCount;
    m_detailLevels = new cDetailLevel[count];
    for (int i = 0; i < count; ++i)
        m_detailLevels[i].f0 = i + 1;
    for (int level = 0; level < m_detailCount; ++level) {
        m_detailLevels[level].groupCount = other.m_detailLevels[level].groupCount;
        m_detailLevels[level].groups = new cRenderGroup[m_detailLevels[level].groupCount];
        cRenderGroup *dst = m_detailLevels[level].groups;
        cRenderGroup *src = other.m_detailLevels[level].groups;
        for (int group = 0; group < m_detailLevels[level].groupCount; ++group)
            *dst++ = *src++;
    }
    if (m_shadowInfo) {
        m_shadowInfo = new sShadowInfo;
        *m_shadowInfo = *other.m_shadowInfo;
    }
    if (m_collShell && m_collSize) {
        m_collShell = (cCollisionShell *)cMemorySystem::GetMemorySys()->GetMemoryHigh(
            m_collSize, "New Collision Data");
        fmemcpy(m_collShell, other.m_collShell, m_collSize);
        cCollisionSystem::FixUpPointers(m_collShell);
    } else {
        m_collShell = 0;
        m_collSize = 0;
    }
    return *this;
}

#include "CullingPlanes.h"

// PC 0x004a74b0 / PAL 0x00209df0. Two parallel plane arrays; the clipped
// test uses the positive radius and strict <, unlike IsSphereInside below.
int cCullingPlanes::IsSphereClipped(const Vector *pos, float radius)
{
    const Vector *normal = m_normal;
    const Vector *point = m_point;
    while (normal < m_normalEnd) {
        float distance = (pos->x - point->x) * normal->x;
        distance += (pos->y - point->y) * normal->y;
        distance += (pos->z - point->z) * normal->z;
        if (distance < radius)
            return 1;
        ++normal;
        ++point;
    }
    return 0;
}

// cModel::RenderShadowVolume(cRenderObject&) const -- PC 0x004a9680,
// PAL 0x0020cc80. The cCullingPlanes member is header-inline (MAP multidef).
void cModel::RenderShadowVolume(cRenderObject &object) const
{
    if (m_shadowInfo) {
        float radius = m_radius;
        radius += 50.0f;
        if (IsSphereInside(gCurrentCamera->m_cullingPlanes, &object.m_position, radius))
            gpRenderer->shadowCache->Add((eRenderType)1, &object, 0, 0);
    }
}

// ---------------------------------------------------------------------------------------------------
// PC 0x004a7250 / PAL 0x00209a90: choose the detail level and submit
// material groups through the sorted or grouped render cache.
#include "Object.h"
#include "Textures.h"
float cModel::MipScreenSize = 0.2f; // 0x00549bd8
int cModel::NoMipping = 0;          // 0x0058a170

void cModel::Render(cRenderObject &obj)
{
    int clipped = gCurrentCamera->m_cullingPlanes.IsSphereClipped(&obj.m_position, m_radius);
    obj.m_flags = (obj.m_flags & ~8) | ((clipped & 1) << 3);
    int zOrder;
    if (obj.m_bbox != 0)
        zOrder = gpRenderer->GetZOrder(obj.GetCentreOffset());
    else
        zOrder = gpRenderer->GetZOrder(obj.m_depth);
    obj.m_owner->PreRenderFunc();
    int level = obj.m_shadowSignificance < MipScreenSize ? 1 : 0;
    if (NoMipping == 1 && m_radius > 25.0f) level = 0;
    if (level >= m_detailCount) level = m_detailCount - 1;
    cDetailLevel *detail = m_detailLevels + level;
    // PC and PAL test the stored float bits, including negative zero.
    union { float value; unsigned bits; } fade;
    fade.value = obj.m_fadeAmount;
    if (fade.bits != 0) {
        if (m_fadeGroups != 0) detail = m_fadeGroups;
        int count = detail->groupCount;
        cRenderGroup *group = detail->groups;
        const Vector *offset = detail->groupData;
        cRenderGroup *end = group + count;
        if (offset != 0) {
            for (; group < end; ++group, ++offset) {
                Vector position;
                position = Vector(obj.m_position.x + offset->x,
                                  offset->y + obj.m_position.y,
                                  offset->z + obj.m_position.z);
                int z = gpRenderer->GetZOrder(gCurrentCamera->GetZOrder(&position));
                ((cRenderCache *)gpRenderer->device)->Add((eRenderType)0, &obj, group, z);
            }
        } else {
            for (; group < end; ++group)
                ((cRenderCache *)gpRenderer->device)->Add((eRenderType)0, &obj, group, zOrder);
        }
    } else {
        cRenderGroup *group = detail->groups;
        cRenderGroup *end = group + detail->groupCount;
        for (; group < end; ++group) {
            cMaterial *material = gpRenderer->GetMaterial((short)group->f4);
            cRenderCache *cache;
            int key;
            if (material->props.m_blendMode != 0) {
                cache = (cRenderCache *)gpRenderer->device;
                key = zOrder;
            } else {
                key = 0;
                cTextureBlend *blend = group->m_textureBlends.GetBlend(0);
                if (blend != 0) {
                    int id = blend->m_state.m_texture;
                    if (id != -1) key = id;
                }
                cache = gpRenderer->groupedCache;
            }
            cache->Add((eRenderType)0, &obj, group, key);
        }
    }
}

// cModel::RenderDirectly(cRenderObject&) const -- PC 0x004a7510, PAL 0x00209e80.
// Both twins cull before PreRenderFunc, choose the second detail level from shadow significance,
// set the renderer's current object/world matrix, and prepare lights before walking the selected
// groups. The group loop and fade-material save/restore follow the PS2 body; PC uses the same group
// and material offsets with its +4 ABI shift.
void cModel::RenderDirectly(cRenderObject &object) const
{
    int clipped = gCurrentCamera->m_cullingPlanes.IsSphereClipped(&object.m_position, m_radius);
    object.m_owner->PreRenderFunc();

    int level = object.m_shadowSignificance < MipScreenSize ? 1 : 0;
    if (NoMipping == 1 && m_radius > 25.0f)
        level = 0;
    if (level >= m_detailCount)
        level = m_detailCount - 1;

    cDetailLevel *detail = m_detailLevels + level;
    gpRenderer->currentObject = &object;
    gpRenderer->SetWorldMatrix(&object.m_orientation, &object.m_position);
    if (object.m_bbox == 0) {
        gpRenderer->SetupLights(&object.m_position, m_radius, m_solidShadow, object.m_activeLights);
    } else {
        gpRenderer->SetupLights(object.GetCentreOffset(), m_boundingBox->m_unk70,
                                m_solidShadow, object.m_activeLights);
    }

    union { float value; unsigned int bits; } fade;
    fade.value = object.m_fadeAmount;
    if (fade.bits == 0) {
        cRenderGroup *group = detail->groups;
        cRenderGroup *end = group + detail->groupCount;
        if (group < end) {
            do {
                group->m_flag8 = clipped == 0;
                if ((object.m_flags & 0x10) == 0) {
                    gpRenderer->ProcessAndRenderGeometry(*group);
                } else {
                    if ((object.m_flags & 0x20) != 0)
                        gpRenderer->ProcessAndRenderGeometry(*group);

                    cTextureBlends oldBlends;
                    int forcedMaterial = object.m_forcedMaterial;
                    short oldMaterial;
                    if (forcedMaterial != -1) {
                        oldMaterial = group->f4;
                        group->f4 = (unsigned short)forcedMaterial;
                    }

                    if (object.m_forcedTexture.m_mapType != -1) {
                        cTextureBlends *blends = &group->m_textureBlends;
                        oldBlends.m_mapTypes = blends->m_mapTypes;
                        oldBlends.m_count = blends->m_count;
                        oldBlends.m_b6 = blends->m_b6;
                        oldBlends.m_b7 = blends->m_b7;
                        for (int i = 0; i < 4; ++i) {
                            oldBlends.m_blends[i].m_mapType = blends->m_blends[i].m_mapType;
                            oldBlends.m_blends[i].m_state = blends->m_blends[i].m_state;
                        }

                        blends->m_mapTypes = 0;
                        blends->m_count = 0;
                        blends->m_b7 = 1;
                        if (blends->m_count < 4) {
                            short slot = blends->m_count++;
                            blends->m_blends[slot].m_mapType = object.m_forcedTexture.m_mapType;
                            blends->m_blends[slot].m_state = object.m_forcedTexture.m_state;
                            blends->m_mapTypes |= 1U << (object.m_forcedTexture.m_mapType & 0x1f);
                        }
                        gpRenderer->CreateRenderSetup(*group);
                    }

                    gpRenderer->ProcessAndRenderGeometry(*group);

                    if (object.m_forcedTexture.m_mapType != -1) {
                        cTextureBlends *blends = &group->m_textureBlends;
                        blends->m_mapTypes = oldBlends.m_mapTypes;
                        blends->m_count = oldBlends.m_count;
                        blends->m_b6 = oldBlends.m_b6;
                        blends->m_b7 = oldBlends.m_b7;
                        for (int i = 0; i < 4; ++i) {
                            blends->m_blends[i].m_mapType = oldBlends.m_blends[i].m_mapType;
                            blends->m_blends[i].m_state = oldBlends.m_blends[i].m_state;
                        }
                    }
                    if (forcedMaterial != -1)
                        group->f4 = oldMaterial;
                }
                ++group;
            } while (group < end);
        }
    } else {
        if (m_fadeGroups != 0)
            detail = m_fadeGroups;
        cRenderGroup *group = detail->groups;
        cRenderGroup *end = group + detail->groupCount;
        for (; group < end; ++group) {
            group->m_flag8 = clipped == 0;
            cMaterial *material = gpRenderer->GetMaterial((short)group->f4);
            int oldBlendMode = material->props.m_blendMode;
            unsigned int oldAlphaBits = (unsigned int)material->props.w[17];
            union { float value; unsigned int bits; } alpha;
            alpha.bits = oldAlphaBits;

            material->props.m_blendMode = 1;
            if (oldBlendMode == 1)
                alpha.value = 1.0f - (1.0f - alpha.value) * (1.0f - object.m_fadeAmount);
            else
                alpha.value = object.m_fadeAmount;
            material->props.w[17] = (int)alpha.bits;

            gpRenderer->ProcessAndRenderGeometry(*group);

            material->props.w[17] = (int)oldAlphaBits;
            material->props.m_blendMode = oldBlendMode;
        }
    }
}
