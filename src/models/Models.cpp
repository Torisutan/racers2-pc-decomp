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

#include "RenderGroup.h"   // cRenderGroup spine (this TU is its PS2 home; def moved to the shared header)
#include "RenderObject.h"  // canonical cBoundingBox
#include "Camera.h"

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
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc (same god-object as gpRenderer; renderer view here)
#include <string.h>      // (kept for parity with the OG's inline string ops)

extern void *operator new(unsigned int size);   // engine op-new (0x004a4190)

// cRenderSkin — canonical definition lives in SkinProcess.h (its own TU's home). This was a .cpp-LOCAL
// duplicate until 2026-08-01; the spine ratchet flagged it as soon as the real header appeared.
#include "SkinProcess.h"   // cRenderSkin (ctor 0x004e7f10 parses the SKN0 chunk against the model)

// MyPrintf — global debug printf (declared-only, cdecl varargs).
void MyPrintf(const char *fmt, ...);   // 0x004ab3b0

// The float constant seeding the SKN0 recentre's z-min bound (0x0053545c == 0x4f000000 == 2.1474836e+09).
extern float gModelBBoxInit;   // 0x0053545c
// The .MDL debug format string used by the collision-regen path (@0x00549bdc).
extern char gRegenCollisionFmt[];   // 0x00549bdc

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
                unsigned short &texture = group->m_textureBlends.m_blends[j].m_state.m_texture;
                if (oldId == -1 || (short)texture == oldId)
                    texture = (unsigned short)newId;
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
    cCollisionShell **slot = &m_collShell;
    if (*slot != 0)
        cCollisionSystem::FreeMemory(*slot);
    *slot = (cCollisionShell *)shell;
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

// cRenderGroup::operator=(const cRenderGroup&) — OG 0x4a9580. Assignment is a zero-offset copy: build a
// Vector3(0,0,0) on the stack and forward to CopyWithOffset(other, zero), returning its result.
// PS2 twin __as__12cRenderGroupFRC12cRenderGroup 0x20cb10 (identical: zero Vector then call CopyWithOffset).
cRenderGroup &cRenderGroup::operator=(const cRenderGroup &o)
{
    Vector3 zero(0.0f, 0.0f, 0.0f);
    return CopyWithOffset(o, zero);
}

// Placeholder-virtual view of cRenderGroup's polymorphic sub-resources (@+0xc / +0x10); vtable slot 0 = dtor.
struct cRGSub { virtual void Dtor(); };

// cRenderGroup::~cRenderGroup() — OG 0x4a7cc0 (non-deleting RealDtor; PS2 __dt__12cRenderGroupFv 0x20a750).
// Free the id buffer @+8 (via the memory system), then run the slot-0 dtor of each live polymorphic sub-resource
// @+0x10 then @+0xc (the last is a tail-call). ICF-fold hub: same-shaped dtors in other TUs (terrain
// sTerrMip4Accel::Dtor, FlameTrail) fold onto this address and alias it.
cRenderGroup::~cRenderGroup()
{
    if (f8 != 0) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory((void *)f8);
    }
    if (f10 != 0)
        ((cRGSub *)f10)->Dtor();
    if (fc != 0)
        ((cRGSub *)fc)->Dtor();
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
// cModel::ReadModel — the .MDL model-geometry parser (OG 0x004a8140, 0xf78 = 3960 bytes;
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
struct cModelRenderGO {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {} virtual void s04() {}
    virtual void s05() {} virtual void s06() {} virtual void s07() {} virtual void s08() {} virtual void s09() {}
    virtual void s10() {} virtual void s11() {} virtual void s12() {} virtual void s13() {} virtual void s14() {}
    virtual void s15() {} virtual void s16() {}
    virtual int  s17(unsigned fmt, unsigned count, unsigned char mask, int flag) { return 0; }   // +0x44
    virtual void s18(void *group) {}                                                  // +0x48
    virtual void s19() {}
    virtual void s20() {} virtual void s21() {} virtual void s22() {} virtual void s23() {} virtual void s24() {}
    virtual void s25() {} virtual void s26() {} virtual void s27() {}
    virtual int  s28(int handle) { return 0; }                                                   // +0x70
    virtual int  s29(int handle) { return 0; }                                                   // +0x74
    virtual int  s30(int handle) { return 0; }                                                   // +0x78
    virtual void s31() {} virtual void s32() {} virtual void s33() {} virtual void s34() {}
    virtual void s35() {} virtual void s36() {} virtual void s37() {} virtual void s38() {} virtual void s39() {}
    virtual void s40() {} virtual void s41() {} virtual void s42() {} virtual void s43() {} virtual void s44() {}
    virtual void s45() {} virtual void s46() {} virtual void s47() {} virtual void s48() {} virtual void s49() {}
    virtual void s50() {} virtual void s51() {} virtual void s52() {} virtual void s53() {} virtual void s54() {}
    virtual void s55() {} virtual void s56() {} virtual void s57() {} virtual void s58() {} virtual void s59() {}
    virtual void s60() {} virtual void s61() {} virtual void s62() {} virtual void s63() {}
    virtual int  s64(int primType, int count) { return 0; }                                      // +0x100
    virtual void s65() {} virtual void s66() {} virtual void s67() {}
    virtual unsigned s68(int descHandle) { return 0; }                                           // +0x110
    virtual void s69() {}
    virtual void s70() {} virtual void s71() {} virtual void s72() {} virtual void s73() {} virtual void s74() {}
    virtual void s75() {} virtual void s76() {} virtual void s77() {} virtual void s78() {} virtual void s79() {}
    virtual void s80() {} virtual void s81() {} virtual void s82() {} virtual void s83() {} virtual void s84() {}
    virtual void s85() {} virtual void s86() {}
    virtual int  s87(cFile *f, cModel *m, unsigned tag, int size, int b, int c) { return 0; }    // +0x15c
    virtual void s88() {}
    virtual int  s89(int a, int b, int c) { return 0; }                                          // +0x164
};

// A per-group primitive buffer (vtable @+0). ReadModel calls slots +4/+8/+0x10 on it and the non-virtual
// cPrimitiveBuffer::AddIndicesFromFile (0x004be020). Placeholder-virtual VIEW.
struct cPrimBufView {
    virtual void b0();
    virtual int  b1(int a, int count, int c);   // +0x4  (reserve/lock; returns 1 on success)
    virtual void b2(int a, int b);              // +0x8  (finalise, 1,1)
    virtual void b3();                          // +0xc
    virtual void b4(void *fmt, int z);          // +0x10 (upload the vertex-format block)
    void AddIndicesFromFile(cFile &f, int count);   // 0x004be020 (non-virtual __thiscall)
};

// Material streaming helpers (declared-only cross-TU views). cRenderer::LoadMaterial (0x004c0770) is not on
// the shared Renderer.h view, so it is reached through a local cast; cMaterialProps::Convert lowers the
// compact 0x1c-byte shade record read from old-format files into the material props the renderer wants.
#include "Textures.h"   // canonical cMaterialProps (this TU is a consumer, not the home)
struct cShadeProps  { char data[0x1c]; };
struct cMatPropsConvert { void Convert(cShadeProps s); };                        // cMaterialProps::Convert 0x004c11e0
struct cRendererMat { int LoadMaterial(const cMaterialProps &p, int flag); };    // 0x004c0770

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
void RotAnglesToMatrix(float *mat, const float *ang);   // Matrix::RotAnglesToMatrix 0x004a4f60
void MulVectorMatrix(float *v, const float *mat);        // Vector::operator*=(const Matrix&)

// cModel::ReadModel(name, f, b, c)  (OG 0x004a8140; PS2 cModel::ReadModel 0x0020ae70). Streams the body of a
// .MDL file into `this`: header + version-gated bounding box, the texture table (loading each bitmap through
// the renderer), the cModelResources id tables, the material list, and the GE0/GE1 render-group tree (detail
// levels -> render groups -> per-group texstage remap + vertex/index buffers). `b` (param4) seeds the per-group
// colour flag; `c` (param5) rides through to the collision-embed handler; `name` is unused by the parser.
// EXPECTED REIMPL FLOOR: the x87 bounding-box block, the ~9 renderer god-object vcalls, the array-new detail/
// group construction and the divide-by-3 index-count math all diverge from VC6 codegen; reconstructed
// behaviourally and body-confirmed against the PS2 twin (which is byte-for-byte the same control flow).
void cModel::ReadModel(const char *name, cFile &f, int b, int c)
{
    (void)name;
    char *T = (char *)this;
    int  *M = (int *)this;
    bool colourOnly = false;                    // bVar3 — the GE2 collision-embed 'colour-only' path
    int  totalGroups = 0;                       // running sum of every detail level's group count
    unsigned idxCount = 0;                       // last group's index count (carries across groups)

    // ---- Phase 1: header ----
    f.Read(this, 4, 1);                       // file magic overwrites the 'MDL2' Read() set (@+0)
    unsigned spare;
    if (M[0] > 0x314c444c)                     // newer format: a spare dword follows
        f.Read(&spare, 4, 1);
    f.Read(T + 0x34, 0xc, 1);                  // @+0x34 (0xc bytes)
    f.Read(T + 8, 4, 1);                       // @+0x08 (4 bytes)

    // ---- Phase 2: version-gated bounding box (x87 FP floor) ----
    if (M[0] < 0x314c444d) {
        M[9] = 0;                              // @+0x24 cleared for the old format
    } else {
        f.Read(T + 0x24, 4, 1);                // @+0x24 spare
        int bboxCount;
        f.Read(&bboxCount, 4, 1);
        if (bboxCount != 0) {
            float *bbox = (float *)::operator new(0x74);
            if (bbox != 0) {
                *(int *)((char *)bbox + 0x60) = 1;
                *(int *)((char *)bbox + 0x70) = 0;
            }
            M[5] = (int)bbox;                  // @+0x14 bounding-box ptr
            float rd[9];                        // min/max components (6) + offset (3)
            f.Read(rd, 0x24, 1);
            float rot;
            f.Read(&rot, 4, 1);
            float ang[3];
            ang[0] = 0.0f; ang[1] = rot; ang[2] = 0.0f;
            float mat[9];
            RotAnglesToMatrix(mat, ang);
            // Assemble the 8 corners of the min/max box.
            bbox[0]  = rd[0]; bbox[1]  = rd[4]; bbox[2]  = rd[2];
            bbox[3]  = rd[0]; bbox[4]  = rd[1]; bbox[5]  = rd[2];
            bbox[6]  = rd[3]; bbox[7]  = rd[4]; bbox[8]  = rd[2];
            bbox[9]  = rd[3]; bbox[10] = rd[1]; bbox[11] = rd[2];
            bbox[12] = rd[0]; bbox[13] = rd[4]; bbox[14] = rd[5];
            bbox[15] = rd[0]; bbox[16] = rd[1]; bbox[17] = rd[5];
            bbox[18] = rd[3]; bbox[19] = rd[4]; bbox[20] = rd[5];
            bbox[21] = rd[3]; bbox[22] = rd[1]; bbox[23] = rd[5];
            float *pv = bbox;
            int i;
            for (i = 0; i < 8; i++) {
                MulVectorMatrix(pv, mat);
                pv[0] += rd[6];
                pv[1] += rd[7];
                pv[2] += rd[8];
                pv += 3;
            }
            bbox[0x19] = bbox[0x12] - bbox[3];  // half-diagonal (corner6 - corner1)
            bbox[0x1a] = bbox[0x13] - bbox[4];
            bbox[0x1b] = bbox[0x14] - bbox[5];
            bbox[0x19] *= 0.5f;
            bbox[0x1a] *= 0.5f;
            bbox[0x1b] *= 0.5f;
            float r2 = bbox[0x1b] * bbox[0x1b] + bbox[0x19] * bbox[0x19] + bbox[0x1a] * bbox[0x1a];
            float radius = 0.0f;
            if (r2 > 0.0f)
                radius = (float)sqrt((double)r2);
            bbox[0x1c] = radius;
            bbox[0x19] += bbox[3];               // recentre
            bbox[0x1a] += bbox[4];
            bbox[0x1b] += bbox[5];
            m_boundingBox->CalculateCircular();
        }
        char scratch40[0x40];
        f.Read(scratch40, 0x40, 1);
    }

    // ---- Phase 3: texture table ----
    int texCount;
    f.Read(&texCount, 4, 1);
    char *tmpRecs = (char *)cMemorySystem::GetMemorySys()->GetMemory((unsigned)(texCount * 0x108),
                                                                     (char *)"Temporary model bitmaps");
    int  *tmpIds  = (int *)cMemorySystem::GetMemorySys()->GetMemory((unsigned)(texCount * 4),
                                                                    (char *)"Temporary model bitmap indices");
    f.Read(tmpRecs, texCount * 0x108, 1);
    {
        char *rec = tmpRecs;
        int i;
        for (i = 0; i < texCount; i++) {
            if (((cModelRenderGO *)gpRenderer)->s30(*(int *)(rec + 0x100)) == 1) {
                if (i == *(int *)(rec + 0x104))
                    tmpIds[i] = gpRenderer->LoadTexture(rec, *(int *)(rec + 0x100), -1, 1, 1);
                else
                    tmpIds[i] = gpRenderer->LoadTexture(rec, *(int *)(rec + 0x100),
                                                       tmpIds[*(int *)(rec + 0x104)], 1, 1);
            } else {
                tmpIds[i] = -1;
            }
            rec += 0x108;
        }
    }

    // ---- Phase 4: cModelResources id tables ----
    int matCount;
    f.Read(&matCount, 4, 1);
    ((cModelResources *)(T + 0x2c))->Initialise(texCount, matCount);
    {
        int i;
        for (i = 0; i < texCount; i++)
            ((cModelResources *)(T + 0x2c))->SetTexture(i, tmpIds[i]);
    }
    cMemorySystem::GetMemorySys()->FreeMemory(tmpIds);
    cMemorySystem::GetMemorySys()->FreeMemory(tmpRecs);

    // ---- Phase 5: materials ----
    {
        int i;
        for (i = 0; i < matCount; i++) {
            char props[0x58];
            char shade[0x1c];
            *(int *)(props + 0x48) = 0;
            ((cMaterialProps *)props)->name[0] = 0;   // OG 0x004a860d: mov byte ptr [esp+0xfc],0
            *(int *)(props + 0x54) = 0;
            *(int *)shade = 0;
            if (M[0] < 0x324c444d) {            // old format: read a compact shade record + convert
                f.Read(shade, 0x1c, 1);
                ((cMatPropsConvert *)props)->Convert(*(cShadeProps *)shade);
            } else {
                f.Read(props, 0x58, 1);
            }
            int matId = ((cRendererMat *)gpRenderer)->LoadMaterial(*(cMaterialProps *)props, 1);
            ((cModelResources *)(T + 0x2c))->SetMaterial(i, matId);
        }
    }

    // ---- Phase 6: chunk tag for the render-group tree ----
    unsigned tag;
    int chunkSize = 0;
    if (M[0] < 0x314c444d) {
        tag = 0x304f4547;                       // 'GE0' for the old format
    } else {
        f.Read(&tag, 4, 1);
        f.Read(&chunkSize, 4, 1);
        if (tag == 0x30473250) {                // 'G2G' collision-embed chunk
            if (((cModelRenderGO *)gpRenderer)->s87(&f, this, 0x30473250, chunkSize, b, c) == 0)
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
        f.Read(T + 0x20, 4, 1);                 // @+0x20 detailCount
        unsigned count = (unsigned)M[8];
        cDetailLevel *details = new cDetailLevel[count];   // stride 0x14
        M[3] = (int)details;                    // @+0x0c
        {
            int off = 0, n = 0;
            while (n < (int)count) {
                n++;
                *(int *)((char *)M[3] + off) = n;   // number the detail levels 1..count
                off += 0x14;
            }
        }
        int detailOff = 0;
        int di;
        for (di = 0; di < M[8]; di++) {
            int *detail = (int *)((char *)M[3] + detailOff);
            int groupCount;
            if (tag == 0x314f4547) {             // 'GE1': the detail header carries its group table inline
                f.Read(detail, 0x14, 1);
                groupCount = detail[2];          // @+0x08
                if (detail[3] != 0) {            // @+0x0c — a per-group header table follows
                    void *ghdr = ::operator new(groupCount * 0xc);
                    detail[3] = (int)ghdr;
                    f.Read(ghdr, groupCount * 0xc, 1);
                }
            } else {                             // 'GE0'
                f.Read(&groupCount, 4, 1);
                detail[2] = groupCount;          // @+0x08
            }
            cRenderGroup *groups = new cRenderGroup[groupCount];   // stride 0x3c
            detail[4] = (int)groups;             // @+0x10
            totalGroups += groupCount;

            int gi;
            for (gi = 0; gi < groupCount; gi++) {
                char *group = (char *)groups + gi * 0x3c;
                unsigned short *pg = (unsigned short *)group;
                int colourFlag = b;
                bool anyValid = false;
                f.Read(group, 0x3c, 1);
                *(int *)(group + 0x08) = 0;
                *(int *)(group + 0x0c) = 0;
                *(int *)(group + 0x10) = 0;
                unsigned short *p20 = pg + 10;   // texstage walk base (+0x14, stride 8 bytes)

                // Pass A: mark whether any texstage has a valid texture, and remap each texstage id.
                {
                    unsigned short *p = p20;
                    int k;
                    for (k = 0; k < (short)pg[0xc]; k++) {   // texstage count @+0x18
                        if (((cModelRenderGO *)gpRenderer)->s29(*(int *)(p + 4)) == 1)
                            anyValid = true;
                        if (p[6] != 0xffff)
                            p[6] = (unsigned short)((cModelResources *)(T + 0x2c))->GetTexture((short)p[6]);
                        p += 4;
                    }
                    if (anyValid)
                        colourFlag = 1;
                }
                // Remap the group material id.
                pg[2] = (unsigned short)((cModelResources *)(T + 0x2c))->GetMaterial((short)pg[2]);
                // Pass B: force the detail nibble to 0xf on texstages whose texture is not loaded.
                {
                    unsigned short *p = p20;
                    int k;
                    for (k = 0; k < (short)pg[0xc]; k++) {
                        if (((cModelRenderGO *)gpRenderer)->s28(*(int *)(p + 4)) == 0)
                            *(unsigned char *)(p + 7) = 0xf;
                        p += 4;
                    }
                }
                // Pass C: highest real detail nibble -> group detail-level count @+0x1b.
                {
                    unsigned char maxNib = 0;
                    unsigned short *p = pg;
                    short s;
                    for (s = 0; s < (short)pg[0xc]; s++) {
                        unsigned char nib = (unsigned char)p[0x11] & 0xf;
                        if (nib != 0xf && maxNib < nib)
                            maxNib = nib;
                        p += 4;
                    }
                    *(unsigned char *)(group + 0x1b) = maxNib + 1;
                }
                // Pass D: assign each texstage its detail-level slot.
                {
                    unsigned short *p = p20;
                    int k;
                    for (k = 0; k < (short)pg[0xc]; k++) {
                        int slot = 0;
                        if (((cModelRenderGO *)gpRenderer)->s28(*(int *)(p + 4)) == 1 &&
                            (slot = (char)p[7] & 0xf) == 0xf) {
                            slot = 0;
                            int found;
                            do {
                                int j = 0;
                                unsigned short *q = pg;
                                while (j < (short)pg[0xc] && slot != ((char)q[0x11] & 0xf)) {
                                    q += 4;
                                    j++;
                                }
                                found = j;
                            } while (found != (short)pg[0xc] && (slot++, slot < 4));
                            if ((int)*(char *)(group + 0x1b) <= slot)
                                *(char *)(group + 0x1b) = (char)(slot + 1);
                        }
                        *(char *)(p + 7) = (char)slot;
                        p += 4;
                    }
                }

                // Vertex-format block + vertex/index buffers.
                unsigned char vfmt[0x28];
                *(unsigned short *)(vfmt + 0x1a) = 0;
                int vbuf = 0;
                f.Read(vfmt, 0x28, 1);
                unsigned short vcount = *(unsigned short *)(vfmt + 0x1a);
                int stride = *(int *)(vfmt + 0x10);
                short usedTemp = 0;
                if (colourOnly) {
                    f.SeekCurrent((unsigned)vcount * stride);
                    *(int *)(group + 0x0c) = 0;
                    *(int *)(group + 0x10) = 0;
                    vbuf = 0;
                    usedTemp = 0;
                } else {
                    vbuf = (int)cMemorySystem::GetMemorySys()->GetMemory((unsigned)vcount * stride,
                                                                        (char *)"Temporary vertex buffer");
                    usedTemp = 0;
                    f.Read((void *)vbuf, (unsigned)vcount * stride, 1);
                    unsigned vff = ((cModelRenderGO *)gpRenderer)->s68(*(int *)(group + 0x14));
                    unsigned short fmtFlag = *(unsigned short *)(vfmt + 0x18);
                    unsigned char mask = *(unsigned char *)(group + 0x1b);
                    cPrimBufView *vb = (cPrimBufView *)((cModelRenderGO *)gpRenderer)->s17(vff | fmtFlag, vcount, mask, colourFlag);
                    *(int *)(group + 0x0c) = (int)vb;
                    vb->b4(vfmt, 0);
                    cMemorySystem::GetMemorySys()->FreeMemory((void *)vbuf);
                }

                // Index count from the primitive type (two encodings by version).
                int primType;
                if (M[0] < 0x314c444d) {
                    f.Read(&primType, 4, 1);
                    switch (primType) {
                    case 0: idxCount = (unsigned)pg[0] * 3;   break;
                    case 1:
                    case 2: idxCount = pg[0] + 2;             break;
                    case 3: idxCount = (unsigned)pg[0] << 1;  break;
                    case 4: idxCount = pg[0] + 1;             break;
                    case 5: idxCount = pg[0];                 break;
                    }
                } else {
                    int hdr[3];
                    f.Read(hdr, 0xc, 1);
                    primType = hdr[0];
                    int raw = hdr[1];   // OG 0x004a8be9: mov ebx,[esp+0x34] = hdr[1] (hdr base esp+0x30)
                    idxCount = (unsigned)raw;
                    switch (primType) {
                    case 0: pg[0] = (unsigned short)(raw / 3);   break;
                    case 1:
                    case 2: pg[0] = (unsigned short)(raw - 2);   break;
                    case 3: pg[0] = (unsigned short)(raw / 2);   break;  // SIGNED /2: OG 0x004a8c30 mov eax,ebx / cdq / sub eax,edx / sar eax,1
                    case 4: pg[0] = (unsigned short)(raw - 1);   break;
                    case 5: pg[0] = (unsigned short)raw;         break;
                    }
                }

                if (colourOnly) {
                    int ib = ((cModelRenderGO *)gpRenderer)->s89(*(int *)(T + 0x1c), di, gi);
                    f.SeekCurrent(idxCount << 1);
                    int pbuf = ((cModelRenderGO *)gpRenderer)->s64(6, 0);
                    *(int *)(group + 0x10) = pbuf;
                    *(int *)(pbuf + 0x10) = ib;
                } else {
                    cPrimBufView *pbuf = (cPrimBufView *)((cModelRenderGO *)gpRenderer)->s64(primType, idxCount);
                    *(int *)(group + 0x10) = (int)pbuf;
                    if (pbuf->b1(0, idxCount, 1) == 1) {
                        pbuf->AddIndicesFromFile(f, idxCount);
                        pbuf->b2(1, 1);
                    }
                }
                ((cModelRenderGO *)gpRenderer)->s18(group);
                if ((*(int *)(group + 0x14) & 8) != 0)
                    M[1] = 1;                     // @+0x04 — this model needs occluding
                if (usedTemp != 0 && vbuf != 0)
                    cMemorySystem::GetMemorySys()->FreeMemory((void *)vbuf);
            }
            detailOff += 0x14;
        }
    }

    // ---- Phase 8: pick the detail level whose type == 3 ----
tail:
    {
        int i = 0;
        if (M[8] > 0) {
            int *dl = (int *)M[3];
            do {
                if (*dl == 3) {
                    M[4] = M[3] + i * 0x14;
                    return;
                }
                i++;
                dl += 5;
            } while (i < M[8]);
        }
    }
    M[4] = 0;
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
    memcpy(this, &other, sizeof(cModel));
    if (m_boundingBox) {
        m_boundingBox = new cBoundingBox;
        memcpy(m_boundingBox, other.m_boundingBox, sizeof(cBoundingBox));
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
        memcpy(m_collShell, other.m_collShell, m_collSize);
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
extern cCamera *gCurrentCamera; // 0x00679ef0
extern float g_fifty530fa0;     // 0x00530fa0
void cModel::RenderShadowVolume(cRenderObject &object) const
{
    if (m_shadowInfo && IsSphereInside(m_radius + g_fifty530fa0,
                                       (char *)gCurrentCamera, &object.m_position))
        gpRenderer->shadowCache->Add((eRenderType)1, &object, 0, 0);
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
                    int id = (short)blend->m_state.m_texture;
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

                    if (object.m_forcedTextureType != -1) {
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
                            blends->m_blends[slot].m_mapType = object.m_forcedTextureType;
                            blends->m_blends[slot].m_state = object.m_forcedTextureState;
                            blends->m_mapTypes |= 1U << (object.m_forcedTextureType & 0x1f);
                        }
                        gpRenderer->CreateRenderSetup(*group);
                    }

                    gpRenderer->ProcessAndRenderGeometry(*group);

                    if (object.m_forcedTextureType != -1) {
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
