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

// 0x00549dfc is the cRenderer god-object singleton. This TU's view type is kept (it encodes the slots
// this consumer uses) but reaches the ONE canonical global by cast -- a cast-only view adds no symbol.

struct cModelResources {
    short *m_ids;                             // +0  u16 ID table: textures, then materials
    short  m_numTextures;                     // +4  (also the material base index)
    short  m_numMaterials;                    // +6

    void  Initialise(int numTextures, int numMaterials);  // 0x4a9710
    void  Shutdown();                         // 0x4a9750
    void  UnloadResources();                  // 0x4a9770
    int   GetTexture(int index) const;        // 0x4a97e0
    int   GetMaterial(int index) const;       // 0x4a97f0
    void  SetTexture(int index, int id);      // 0x4a9810
    void  SetMaterial(int index, int id);     // 0x4a9830
    void  Reset();                            // 0x4a97d0
};

#include "RenderGroup.h"   // cRenderGroup spine (this TU is its PS2 home; def moved to the shared header)

#include "ShadowInfo.h"     // sShadowInfo (0x38; hoisted 2026-12-04 from the local views here + Shadows.cpp)
extern void *operator new(unsigned int size);      // engine op-new wrapper (OG 0x004a4190)

// cModel (PS2 Models.cpp) — a loaded model. detailLevels ptr @+0xc (records stride 0x14: groupCount@+8,
// groupRecs@+0x10), detailCount @+0x20. Each group record (stride 0x3c) has texstageCount@+0x18 and an
// array of 8-byte texstage entries from +0x20 (the texture id is the leading short of each entry).
// The global resource/render manager @0x549dfc viewed through its vtable: slot 100 (byte +0x190) is a
// no-arg int query the model shadow path consults (returns 0 when shadow volumes are unavailable).
// Placeholder-virtual view; only slot 100 carries a real signature (semantics unconfirmed -> vq name).
struct cShadowQuery {
    virtual int v00(); virtual int v01(); virtual int v02(); virtual int v03(); virtual int v04();
    virtual int v05(); virtual int v06(); virtual int v07(); virtual int v08(); virtual int v09();
    virtual int v10(); virtual int v11(); virtual int v12(); virtual int v13(); virtual int v14();
    virtual int v15(); virtual int v16(); virtual int v17(); virtual void v18(int rec); virtual int v19();
    virtual int v20(); virtual int v21(); virtual int v22(); virtual int v23(); virtual int v24();
    virtual int v25(); virtual int v26(); virtual int v27(); virtual int v28(); virtual int v29();
    virtual int v30(); virtual int v31(); virtual int v32(); virtual int v33(); virtual int v34();
    virtual int v35(); virtual int v36(); virtual int v37(); virtual int v38(); virtual int v39();
    virtual int v40(); virtual int v41(); virtual int v42(); virtual int v43(); virtual int v44();
    virtual int v45(); virtual int v46(); virtual int v47(); virtual int v48(); virtual int v49();
    virtual int v50(); virtual int v51(); virtual int v52(); virtual int v53(); virtual int v54();
    virtual int v55(); virtual int v56(); virtual int v57(); virtual int v58(); virtual int v59();
    virtual int v60(); virtual int v61(); virtual int v62(); virtual int v63(); virtual int v64();
    virtual int v65(); virtual int v66(); virtual int v67(); virtual int v68(); virtual int v69();
    virtual int v70(); virtual int v71(); virtual int v72(); virtual int v73(); virtual int v74();
    virtual int v75(); virtual int v76(); virtual int v77(); virtual int v78(); virtual int v79();
    virtual int v80(); virtual int v81(); virtual int v82(); virtual int v83(); virtual int v84();
    virtual int v85(); virtual int v86(); virtual int v87(); virtual int v88(); virtual int v89();
    virtual int v90(); virtual int v91(); virtual int v92(); virtual int v93(); virtual int v94();
    virtual int v95(); virtual int v96(); virtual int v97(); virtual int v98(); virtual int v99();
    virtual int vq100();                             // slot 100 (+0x190)
};

// cApplication viewed via its vtable: GetApp()@0x4a760 returns the singleton; slot 5 (byte +0x14) is a
// no-arg int mode query the model-name compare consults (0 => case-insensitive exact match; else prefix +
// '~' wildcard). Placeholder-virtual view; semantics of slot 5 unconfirmed -> vq5 name.
#include "Application.h"   // canonical cApplication view + GetApp() 0x0049a760; slot 5 = IsEditor (model-name mode query)

extern "C" int _stricmp(const char *a, const char *b);
extern "C" int _strnicmp(const char *a, const char *b, unsigned int n);
extern "C" unsigned int strlen(const char *s);
#pragma intrinsic(strlen)

// cModelFileInfo — a loaded-model registry record; the model name lives @+4.
struct cModelFileInfo {
    int IsModelSame(const char *name);           // 0x4a7900
};

#include "Models.h"   // cModel spine (this TU is its LR2.MAP home; def moved to the shared header 2026-07-20)

// ---- cModel::Read scaffolding (the model-load factory streams a .MDL file's chunks) ----
#include "Renderer.h"   // cRenderer::SetDelayedTextureLoading (Read's delayed-tex bracket)
#include "File.h"        // cFile (ctor/Read/SeekCurrent/CloseFile/~) — Read streams the .MDL chunks
#include "CollisionSystem.h"   // cCollisionSystem::FixUpPointers (ReadCollisionData fixes up the loaded shell)
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc (same god-object as gpRenderer; renderer view here)
#include <string.h>      // (kept for parity with the OG's inline string ops)

extern void *operator new(unsigned int size);   // engine op-new (0x004a4190)

// The model cache Read consults (PC-outlined helpers on a fixed tracker object @0x00579168; on PS2 the
// ModelTracker scan is inlined into Read). Find returns a cached model or 0; AddRef bumps the hit's
// refcount; Add inserts the freshly-loaded model. [inferred] names — PC-only outline, no PS2 twin.
struct cModelCache {
    cModel *Find(const char *name);            // 0x004a79e0
    void    AddRef(cModel *m);                 // 0x004a7b20
    void    Add(cModel *m, const char *name);  // 0x004a7a30
};
// cModelCache is this TU's VIEW of the object at 0x00579168 (its Find/AddRef/Add spellings); the canonical
// is `cModelTracker gModelTracker` in Models.h, included above. Was a RAW VA dereference -- unmapped memory
// in the standalone build -- now re-based onto the symbol. The view type stays; only the address is fixed.
#define g_modelCache (*(cModelCache *)&gModelTracker)

// cRenderSkin — canonical definition lives in SkinProcess.h (its own TU's home). This was a .cpp-LOCAL
// duplicate until 2026-08-01; the spine ratchet flagged it as soon as the real header appeared.
#include "SkinProcess.h"   // cRenderSkin (ctor 0x004e7f10 parses the SKN0 chunk against the model)

// MyPrintf — global debug printf (declared-only, cdecl varargs).
void MyPrintf(const char *fmt, ...);   // 0x004ab3b0

// Placeholder-virtual view of the app for Read's regen-collision vcall (slot 35 @ vtable+0x8c), reached off
// GetApp(); only that slot carries a real signature (VC6 rejects a __thiscall fn-ptr typedef).
struct cAppRegenView {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {} virtual void s04() {}
    virtual void s05() {} virtual void s06() {} virtual void s07() {} virtual void s08() {} virtual void s09() {}
    virtual void s10() {} virtual void s11() {} virtual void s12() {} virtual void s13() {} virtual void s14() {}
    virtual void s15() {} virtual void s16() {} virtual void s17() {} virtual void s18() {} virtual void s19() {}
    virtual void s20() {} virtual void s21() {} virtual void s22() {} virtual void s23() {} virtual void s24() {}
    virtual void s25() {} virtual void s26() {} virtual void s27() {} virtual void s28() {} virtual void s29() {}
    virtual void s30() {} virtual void s31() {} virtual void s32() {} virtual void s33() {} virtual void s34() {}
    virtual void RegenCollisionForModel(const char *name, cModel *m);   // slot 35 (byte 0x8c)
};

// The float constant seeding the SKN0 recentre's z-min bound (0x0053545c == 0x4f000000 == 2.1474836e+09).
extern float gModelBBoxInit;   // 0x0053545c
// The .MDL debug format string used by the collision-regen path (@0x00549bdc).
extern char gRegenCollisionFmt[];   // 0x00549bdc

// cModel::ReplaceTexture(oldId, newId)  (OG 0x004a95b0, 0x7e bytes) — PS2 cModel::ReplaceTexture 0x20cb40.
// For every render group of every detail level, rewrite each texstage slot whose texture id equals oldId
// (or every slot, when oldId == -1) to newId. Walks the texstage entries back-to-front.
void cModel::ReplaceTexture(int oldId, int newId)
{
    int i = 0;
    if (*(int *)((char *)this + 0x20) > 0) {
        int off = 0;
        do {
            int *dl = (int *)(off + *(int *)((char *)this + 0xc));
            int n = dl[2];                        // groupCount @+8
            int rec = dl[4];                      // groupRecs @+0x10
            if (n > 0) {
                do {
                    for (int j = *(short *)(rec + 0x18) - 1; j >= 0; j--) {
                        short *p = (short *)(rec + 0x20 + j * 8);
                        if (oldId == -1 || *p == oldId)
                            *p = (short)newId;
                    }
                    rec += 0x3c;
                    n--;
                } while (n != 0);
            }
            i++;
            off += 0x14;
        } while (i < *(int *)((char *)this + 0x20));
    }
}

// cModelFileInfo::IsModelSame(name)  (OG 0x004a7900, 0x91 bytes) — PS2 cModelFileInfo::IsModelSame 0x20a3d0.
// mode 0: plain case-insensitive whole-string match against the record name @+4. Otherwise: a
// case-insensitive PREFIX match of length strlen(name), accepted when the lengths are equal, or when the
// record name ends in '~' and is exactly one char longer (a truncation wildcard).
int cModelFileInfo::IsModelSame(const char *name)
{
    const char *rec = (char *)this + 4;
    if (cApplication::GetApp()->IsEditor() == 0)
        return _stricmp(name, rec) == 0;
    int nameLen = strlen(name);
    int recLen = strlen(rec);
    if (_strnicmp(name, rec, nameLen) == 0) {
        if (nameLen == recLen)
            return 1;
        if (rec[recLen - 1] == '~' && nameLen == recLen - 1)
            return 1;
    }
    return 0;
}

// cModel::FinaliseRenderGroups()  (OG 0x004a9020, 0x50 bytes) — PS2 cModel::FinaliseRenderGroups 0x20c010.
// For every render group of every detail level, hand the group record to the manager (slot 18) to finalise
// its platform buffers. detailCount@+0x20 is re-read each outer pass (aliased across the manager vcall).
void cModel::FinaliseRenderGroups()
{
    int off = 0;
    int i = 0;
    if (*(int *)((char *)this + 0x20) > 0) {
        do {
            int *dl = (int *)(*(int *)((char *)this + 0xc) + off);
            int rec = dl[4];                      // groupRecs @+0x10
            int n = dl[2];                        // groupCount @+8
            if (n > 0) {
                do {
                    ((cShadowQuery *)gpRenderer)->v18(rec);
                    rec += 0x3c;
                    n--;
                } while (n != 0);
            }
            i++;
            off += 0x14;
        } while (i < *(int *)((char *)this + 0x20));
    }
}

// cModel::Read(name, a, b, c)  (OG 0x004a7d40, 0x373 bytes; PS2 cModel::Read 0x20a860) — the model-load factory.
// STATIC. When caching is enabled (b==0) a cached copy is ref-bumped and returned. Otherwise allocate + default-
// init the model header ('MDL2' magic @+0, +0x24=1, rest zeroed), open the .MDL file, and stream its chunk list:
// SHA0 -> ReadShadowInfo, SKN0 -> build a cRenderSkin @+0x18 and recentre the 8 shadow verts about their AABB
// centre, COLD (only when a==1) -> ReadCollisionData (a 0 result flags a regen). Finalise the render groups,
// optionally ask the app to regenerate collision, register the model in the cache (b==0), and return it.
// NOTE: expected REIMPL floor — the SKN0 AABB recentre is x87 min/max (FCOMP/FNSTSW), which VC6 does not lower
// bit-for-bit like the OG (see AddItem); the surrounding control flow / chunk dispatch is faithful.
cModel *cModel::Read(const char *name, int a, int b, int c)
{
    cModel *m;
    if (b == 0) {
        m = g_modelCache.Find(name);
        if (m != 0) {
            g_modelCache.AddRef(m);
            return m;
        }
    }
    m = (cModel *)::operator new(0x48);
    if (m != 0) {
        char *p = (char *)m;
        *(int *)(p + 0x00) = 0x324c444d;   // 'MDL2'
        *(int *)(p + 0x04) = 0;
        *(int *)(p + 0x08) = 0;
        *(int *)(p + 0x0c) = 0;
        *(int *)(p + 0x10) = 0;
        *(int *)(p + 0x14) = 0;
        *(int *)(p + 0x18) = 0;
        *(int *)(p + 0x1c) = 0;
        *(int *)(p + 0x20) = 0;
        *(int *)(p + 0x24) = 1;
        *(int *)(p + 0x28) = 0;
        *(int *)(p + 0x2c) = 0;
        *(short *)(p + 0x30) = 0;
        *(short *)(p + 0x32) = 0;
        *(int *)(p + 0x40) = 0;
        *(int *)(p + 0x44) = 0;
    }
    int ok;
    cFile file(name, (FileAccessType)0, &ok);
    if (ok == 0)
        return 0;
    gpRenderer->SetDelayedTextureLoading(1);
    m->ReadModel(name, file, b, c);
    int colFail = 0;
    unsigned int tag, size;
    while (file.Read(&tag, 4, 1) != 0 && tag != 0 && file.Read(&size, 4, 1) != 0) {
        if (tag == 0x30414853) {                            // 'SHA0'
            m->ReadShadowInfo(file, 0x30414853, size);
        } else if (tag == 0x304e4b53) {                     // 'SKN0'
            void *mem = ::operator new(0x20);
            cRenderSkin *skin = mem ? new (mem) cRenderSkin(m, file) : 0;
            *(cRenderSkin **)((char *)m + 0x18) = skin;
            float *verts = *(float **)((char *)m + 0x14);
            if (verts != 0) {
                float minx = 2.1474836e+09f, miny = 2.1474836e+09f, minz = gModelBBoxInit;
                float maxx = -2.1474836e+09f, maxy = -2.1474836e+09f, maxz = -2.1474836e+09f;
                float *pv = verts;
                int i;
                for (i = 0; i < 8; i++) {
                    if (pv[0] < minx) minx = pv[0];
                    if (pv[1] < miny) miny = pv[1];
                    if (pv[2] < minz) minz = pv[2];
                    if (maxx < pv[0]) maxx = pv[0];
                    if (maxy < pv[1]) maxy = pv[1];
                    if (maxz < pv[2]) maxz = pv[2];
                    pv += 3;
                }
                float cx = (maxx - minx) * 0.5f + minx;
                float cy = (maxy - miny) * 0.5f + miny;
                float cz = (maxz - minz) * 0.5f + minz;
                pv = verts;
                for (i = 0; i < 8; i++) {
                    pv[0] -= cx;
                    pv[1] -= cy;
                    pv[2] -= cz;
                    pv += 3;
                }
            }
        } else if (tag == 0x444c4f43 && a == 1) {           // 'COLD' (collision, only when requested)
            if (m->ReadCollisionData(file, 0x444c4f43, size) == 0)
                colFail = 1;
        } else {
            file.SeekCurrent(size);
        }
    }
    file.CloseFile();
    gpRenderer->SetDelayedTextureLoading(0);
    m->FinaliseRenderGroups();
    if (colFail) {
        MyPrintf(gRegenCollisionFmt, name);
        ((cAppRegenView *)cApplication::GetApp())->RegenCollisionForModel(name, m);
    }
    if (b == 0)
        g_modelCache.Add(m, name);
    return m;
}

// cModel::ResetCollData(void* shell, int size)  (OG 0x004a7d00, 0x3b bytes; oracle
// `ResetCollData__6cModelFP15cCollisionShellUi`. PC-outlined, PS2 inlines it into
// ReadCollisionData) — free any existing collision shell (@+0x40) through the collision system, then store the new
// shell and its size (@+0x44).
void cModel::ResetCollData(void *shell, int size)
{
    cCollisionShell **p = (cCollisionShell **)((char *)this + 0x40);
    if (*p != 0)
        cCollisionSystem::FreeMemory(*p);
    *(int *)((char *)this + 0x44) = size;
    *p = (cCollisionShell *)shell;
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
    m_collShell = buf;
    f.Read(buf, m_collSize, 1);
    return cCollisionSystem::FixUpPointers((cCollisionShell *)m_collShell) != 0;
}

// cModel::SetShadowable(enable, name, flag)  (OG 0x004a9630, 0x4f bytes) — PS2 cModel::SetShadowable 0x20cbf0.
// enable==0 tears down existing shadow info; otherwise (re)build it, but force flag off if the manager
// reports shadow volumes unavailable (slot 100). On a solid-shadow build (flag==1) mark the model @+4.
void cModel::SetShadowable(int enable, const char *name, int flag)
{
    if (enable != 0) {
        if (((cShadowQuery *)gpRenderer)->vq100() == 0)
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

// cRenderGroup::cRenderGroup() — OG 0x4a8e70. Zero the header, set the +0x1b flag, and init the 4 material-slot
// records @+0x1c (handle=-1, flags=0xffff, +6=0xf, +7=3). PS2 twin __ct__12cRenderGroup 0x20bdf0 (identical).
cRenderGroup::cRenderGroup()
{
    f0 = 0; f2 = 0; f4 = 0; f6 = 0;
    f8 = 0; fc = 0; f10 = 0; f14 = 0;
    f18 = 0; f1a = 0; f1b = 1;
    sRenderGroupRec *p = recs;
    int n = 4;
    do {
        p->handle = -1;
        p->flags = 0xffff;
        p->b6 = 0xf;
        p->b7 = 3;
        p++;
    } while (--n);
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
// (placeholder-virtual VIEW, like cShadowQuery). Slot index = vtable byte offset / 4. PS2 threads the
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

// .MDL bounding-box math (declared-only; behavioural — reconstructed as an x87-FP floor). RotAnglesToMatrix
// builds the box orientation from a single yaw angle; each of the 8 corners is transformed by it; the
// circular (bounding-sphere) radius is the half-diagonal length; CalculateCircular finalises the box.
void RotAnglesToMatrix(float *mat, const float *ang);   // Matrix::RotAnglesToMatrix 0x004a4f60
void MulVectorMatrix(float *v, const float *mat);        // Vector::operator*=(const Matrix&)
void CalculateCircular(float *bbox);                     // cBoundingBox::CalculateCircular 0x004a8ed0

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
            CalculateCircular(bbox);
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
    if (n != 0) {
        sModelEntry *p = entries;
        do {
            if (p->model == model)
                break;
            i++;
            p++;
        } while (i < n);
    }
    if ((unsigned)entries[i].refcount <= 1) {
        count = n - 1;
        while (i < (unsigned)count) {
            entries[i] = entries[i + 1];
            i++;
        }
        entries[i].model = 0;
        entries[i].refcount = 0;
        if (model != 0)
            delete (sModelDelDtor *)model;
        return 1;
    }
    entries[i].refcount = entries[i].refcount - 1;
    return 0;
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
    char *b = (char *)this;
    ((cModelResources *)(b + 0x2c))->UnloadResources();
    if (*(int *)(b + 0x40) != 0) {
        ModelCollisionFreeMemory((void **)(b + 0x40));
        *(int *)(b + 0x40) = 0;
    }
    SetShadowable(0, 0, 1);
    void *skin = *(void **)(b + 0x18);
    if (skin != 0) {
        ((cModelRenderSkin *)skin)->Dtor();
        ::operator delete(skin);
        *(int *)(b + 0x18) = 0;
    }
    if (*(int *)(b + 0xc) != 0) {
        // Reverse walk from the LAST element: the OG derives the byte offset of element count-1 with
        // `lea edi,[eax+eax*4]; shl edi,2` (i*20) and keeps a SEPARATE trip counter `lea ebx,[eax+1]`.
        int i = *(int *)(b + 0x20) - 1;
        if (i >= 0) {
            char *p = *(char **)(b + 0xc) + i * 0x14;
            do {
                ((cDetailLevel *)p)->Delete();
                p -= 0x14;
                i--;
            } while (i >= 0);
        }
        ::operator delete(*(void **)(b + 0xc));
    }
    ((cModelRendererVT *)gpRenderer)->ReleaseModel(this);
    ((cModelResources *)(b + 0x2c))->Shutdown();
    if (*(int *)(b + 0x14) != 0)
        ::operator delete(*(void **)(b + 0x14));
}

#define M(o) (*(int *)((char *)this + (o)))
#define O(o) (*(int *)((char *)&o_ + (o)))

// cModel::operator=(const cModel&)  (OG 0x004a9070, 0x28a; PS2 __as__6cModelFRC6cModel @0x20c0d0) --
// DEEP copy. The flat head (0x48 bytes) is copied wholesale first, which leaves every owned pointer
// aliasing the source; the rest of the function replaces each one with a fresh allocation.
//
// The two arrays are ordinary C++ `new T[n]`, and the OG shows the difference between them: cDetailLevel
// allocates exactly n*0x14 with NO array cookie, while cRenderGroup allocates n*0x3c + 4 and stores the
// count in that leading dword. That is MSVC's rule -- the cookie exists only when the element type has a
// destructor, and cRenderGroup has one where cDetailLevel does not.
//
// Where the twin differs: the PS2 build calls __construct_new_array for both arrays and expands several
// memcpys inline with alignment-checked dual paths. The PC build has neither -- plain new[] and rep movsd.
cModel &cModel::operator=(const cModel &o_)
{
    // The size goes through a VARIABLE deliberately. A constant-size memcpy compiles to the short
    // `mov ecx,18` + `rep movsd` form; the OG uses MSVC's GENERIC expansion (`mov edx,72`, then
    // shr/jecxz/rep movsd and and-3/rep movsb), which is what a non-folded size produces.
    int headSize = 0x48;
    memcpy(this, &o_, headSize);

    if (M(0x14) != 0) {
        int *p = (int *)::operator new(0x74);
        if (p != 0) {
            p[0x18] = 1;
            p[0x1c] = 0;
        }
        M(0x14) = (int)p;
        int blkSize = 0x74;
        memcpy(p, (const void *)O(0x14), blkSize);
    }

    ((cModelResources *)((char *)this + 0x2c))->Reset();

    int n = M(0x20);
    M(0xc) = (int)new cDetailLevel[n];

    int i = 0;
    if (n > 0) {
        int off = 0;
        do {
            i++;
            *(int *)(M(0xc) + off) = i;
            off = off + 0x14;
        } while (i < n);
    }

    int lo = 0;
    if (M(0x20) > 0) {
        int off = 0;
        do {
            *(int *)(M(0xc) + 8 + off) = *(int *)(off + 8 + O(0xc));
            int gc = *(int *)(M(0xc) + 8 + off);
            cRenderGroup *rg = new cRenderGroup[gc];
            int j = 0;
            *(int **)(M(0xc) + 0x10 + off) = (int *)rg;
            cRenderGroup *src = *(cRenderGroup **)(off + 0x10 + O(0xc));
            if (*(int *)(M(0xc) + off + 8) > 0) {
                do {
                    rg[j] = *src;
                    j++;
                    src++;
                } while (j < *(int *)(M(0xc) + 8 + off));
            }
            lo++;
            off = off + 0x14;
        } while (lo < M(0x20));
    }

    if (M(0x28) != 0) {
        int *p = (int *)::operator new(0x38);
        if (p != 0) {
            p[0] = 0;  p[1] = 0;  p[2] = 0;  p[3] = 0;
            p[4] = 1;
            p[5] = 0x3f800000;
            p[6] = 0x3f800000;
            p[7] = 0;  p[8] = 0;  p[9] = 0;
            p[10] = -1;
            p[11] = 0; p[12] = 0; p[13] = 0;
        }
        M(0x28) = (int)p;
        *(sShadowInfo *)M(0x28) = *(const sShadowInfo *)O(0x28);
    }

    if (M(0x40) != 0 && M(0x44) != 0) {
        cMemorySystem::GetMemorySys();
        M(0x40) = (int)cMemorySystem::GetMemorySys()->GetMemoryHigh(M(0x44), "New Collision Data");
        memcpy((void *)M(0x40), (const void *)O(0x40), M(0x44));
        cCollisionSystem::FixUpPointers((cCollisionShell *)M(0x40));
        return *this;
    }
    M(0x40) = 0;
    M(0x44) = 0;
    return *this;
}

// ---- cCullingPlanes::IsSphereInside(const Vector*, float) --------------------------------------
// OG 0x004aa730 (0x5d, `ret 8`, thiscall); PS2 IsSphereInside__14cCullingPlanesFPC6Vectorf 0x20d000.
//
// THE OUT-OF-LINE COPY of the routine include/CullingPlanes.h reproduces inline at three call sites.
// That header asserted "the PC INLINES it at every call site", which is why this address was never rowed;
// tick 178 falsified it -- cWaterSheet::Render 0x004f8050 calls this one.
//
// NAMED FROM ITS OWN RETURN SEMANTICS, which is the only thing that separates the oracle's two
// same-signature 132-byte candidates: it returns 0 the moment one plane gives
// dot(pos - point, normal) <= -radius, and 1 only if EVERY plane passes. Returning 1 for NOT-clipped is
// IsSphereInside; IsSphereClipped would have the opposite polarity.
//
// Source shape taken verbatim from the header's three load-bearing notes (each measured in tick 15u):
// the cursor MUTATES rather than being copied; the dot product is THREE statements so VC6 evaluates
// x,y,z in the OG's order; and the OG's `lea ecx,[eax+80]` / negative-displacement bias is left OUT
// because writing it is measured inert -- VC6 canonicalises straight back to it.
#include "CullingPlanes.h"

// **TWO PARALLEL CURSORS ARE LOAD-BEARING.** The plane block is two parallel arrays -- normals at +0x00
// and positions at +0x48, both stride 12 -- and writing it that way, with a cursor over EACH and both
// advanced by 3 floats, is what makes this byte-identical. VC6 does the induction-variable elimination
// itself and the survivor lands on exactly the OG cursor bias (`add ecx,80`, positions at
// [ecx-8]/[ecx-4]/[ecx], normals at [ecx-80]/[ecx-76]/[ecx-72]).
//
// FOUR SHAPES WERE FALSIFIED FIRST, all measured; none is worth re-trying:
//   * ONE cursor with offsets +0x00/+0x48 -- 76.5%, CF 100%, LOGIC 8. Structurally perfect, but VC6
//     centres the bias on the NORMALS (`add ecx,4`) instead of the positions.
//   * ONE cursor PRE-BIASED by 80 with negative displacements -- LOGIC 0 but CF 50%, because pre-biasing
//     makes VC6 UNROLL THE LOOP BY 2, emitting a second copy of the body. A higher skeleton score bought
//     by emitting a LONGER function is not progress.
//   * the same, as `for (;;)` with the test at the bottom -- identical to the do-while, inert.
//   * a `goto` tail to reorder the return blocks -- completely inert.
// A five-backend sweep was also flat (base/sp5/rtm 79.4, pack/pack5 76.5), so no back-end avoids the
// unroll: the shape was the whole problem, and the shape is the array structure.
int cCullingPlanes::IsSphereInside(const Vector *pos, float radius)
{
    const float *nrm = &m_normal[0].x;
    const float *pnt = &m_point[0].x;
    char *end = (char *)m_normalEnd;
    float negR = -radius;
    while ((char *)nrm < end) {
        float d = (pos->x - pnt[0]) * nrm[0];
        d = d + (pos->y - pnt[1]) * nrm[1];
        d = d + (pos->z - pnt[2]) * nrm[2];
        if (d <= negR)          // `test ah,0x41` + `jnz` TAKEN => bail on `<=`
            return 0;
        nrm += 3;
        pnt += 3;
    }
    return 1;
}

// ---------------------------------------------------------------------------------------------------
// cModel::RenderShadowVolume(cRenderObject&) const  (OG 0x004a9680)  -- still spelled
// sROCullView::Helper4a9680 here.
//
// MOVED HERE FROM src/renderobject/RenderObject.cpp AT t1242. LR2.MAP puts
// cModel::RenderShadowVolume(cRenderObject&) const in Models.cpp at PS2 .text 0x0020CC80,
// between cModel::SetShadowable (0x0020CBF0) and cModelResources::Initialise (0x0020CD90) --
// and the PC side holds the same three in the same order at 0x004a9630 / 0x004a9680 / 0x004a9710.
//
// THE OLD FILE CALLED IT AN "UNNAMED frustum cull" AND RULED OUT cRenderObject::RenderShadow
// FOR IT. That rejection was CORRECT and is not disturbed: RenderShadow is 0x004a9cb0, it is
// `ret 0`, and its receiver really is a cRenderObject. But the two objections it raised are
// precisely what THIS name predicts:
//   * ARITY. `ret 4` is one stack argument -- the `cRenderObject&` in the oracle signature.
//   * TYPE OF +0x8. `fld [ecx+8]` reads a FLOAT, which is wrong for cRenderObject (whose +8 is
//     the model pointer) and right for a cModel.
//   * AND THE CALLER SAYS SO OUTRIGHT: cRenderObject::RenderShadow calls it as
//     `((sROCullView *)m)->Helper4a9680((sROCullPos *)this)` where `m = *(this+8)` is THE MODEL.
//     Receiver = model, argument = render object, exactly the oracle signature.
// RULING OUT ONE NAME IS NOT LEAVING A BODY UNNAMED, and the ledger has carried the right one
// all along.
//
// NOT RENAMED IN SOURCE: cModel::RenderShadowVolume would have to be declared on cModel in
// include/Models.h, which CLAUDE.md re-gates every dependent TU for. The TU-local views travel
// with the body instead (the t1239 shape) and the rename is recorded as owed.
struct cCamera;
extern cCamera *gCurrentCamera;    // 0x00679ef0 (canonical; see src/camera/Camera.cpp)
struct cRenderer;
extern cRenderer *gpRenderer;      // 0x00549dfc (canonical)
extern float g_fifty530fa0;        // 0x00530fa0 (= 50.0f)

// The renderer's draw object at gpRenderer+0x84, reached through slot 0. Declared-only so the vcall
// emits `mov edx,[ecx]; call [edx]` rather than being inlined away.
struct sRODrawSlot {
    virtual void Draw(int a, void *obj, int c, int d);
};

// The argument: only its position at +0x9c/+0xa0/+0xa4 is touched here.
struct sROCullPos {
    char  pad00[0x9c];
    float x, y, z;      // +0x9c / +0xa0 / +0xa4
};

// `this`: a float at +0x8 (radius) and a non-zero gate at +0x28. NOT cRenderObject -- see above.
struct sROCullView {
    char  pad00[0x08];
    float radius8;                     // +0x08
    char  pad0c[0x28 - 0x0c];
    int   gate28;                      // +0x28
    void  Helper4a9680(sROCullPos *p);
};

void sROCullView::Helper4a9680(sROCullPos *p)
{
    if (gate28 == 0)
        return;
    sROCullPos *q = p;
    float lim = -(radius8 + g_fifty530fa0);
    const float *n   = (const float *)((char *)gCurrentCamera + 0x270);
    const float *end = *(const float **)((char *)gCurrentCamera + 0x300);
    while (n < end) {
        float d = (q->x - n[18]) * n[0]
                + (q->y - n[19]) * n[1]
                + (q->z - n[20]) * n[2];
        if (d <= lim)
            return;
        n += 3;
    }
    ((sRODrawSlot *)*(void **)((char *)gpRenderer + 0x84))->Draw(1, q, 0, 0);
}

// ---------------------------------------------------------------------------------------------------
// cModel::Render(cRenderObject&)   --   OG 0x004a7250, pc_size 0x255 (597 B, 200 insns, THREE `ret 4`
// exits at 0x004a73e5 / 0x004a7413 / 0x004a74a2, then 11 x `90` pad to 0x004a74b0: the extent is exact
// and no jump leaves the body).
//
// NAMED BY THE ORACLE, not by me. LR2.MAP:13732 is an addressed line that carries address + size + name +
// compiland in one go: "00209A90 00000360 .text cModel::Render(cRenderObject&) (Models.cpp)". The PS2
// twin Render__6cModelFR13cRenderObject has a DEGENERATE size-1 Ghidra object, so the PS2 size is cited
// from the MAP (0x360) and its listing was read over the MAP extent, never from the stub. PC 0x255 /
// PS2 0x360 = 0.69, between this compiland's two banked neighbours (IsSphereClipped 0.63, RenderDirectly
// 0.74). The mangling fixes the parameter type independently of any inference: `F R13cRenderObject`.
//
// Spelled here as the TU-local view method sModelRenderView::Render. Renaming it to cModel::Render needs
// a declaration on cModel in include/Models.h, which re-gates every dependent TU, so the rename is
// recorded as OWED -- exactly the shape sROCullView::Helper4a9680 above uses for the same reason.
//
// WHAT IT DOES. Every fact below is read out of the retail image (evidence packet
// docs/evidence/models/evidence-004a7250-cModel-Render-2026-10-18-mdl1.md):
//   1. asks the CURRENT CAMERA's culling-plane block (gCurrentCamera+0x270, include/CullingPlanes.h)
//      whether the render object's position (+0x9c) is clipped by the model radius at this+0x08, and
//      merges the answer into BIT 3 of the render object's flag dword at +0xb4.
//   2. picks the depth key: with instance data (+0xd0 nonzero) the object's centre-offset Vector goes
//      through cRenderer::GetZOrder(const Vector*) 0x004bdf00; otherwise the object's own float at +0xb8
//      goes through cRenderer::GetZOrder(float) 0x004bdf30. Both arms land in ONE int.
//   3. vcalls slot +0x2c of the object stored at renderObj+0x04.
//   4. picks a detail level: 1 when renderObj+0xbc is below the 0.2f global at 0x00549bd8, forced back to
//      0 when the runtime int at 0x0058a170 == 1 AND the model radius > 25.0f, then clamped to count-1.
//      0.2f is a WRITABLE .data global, so it is an extern and NEVER a pool literal; 25.0f is a read-only
//      pool constant (0x00530924), so it IS a literal. 0x0058a170 is not file-backed and is NOT the 2*PI
//      dword at 0x0058a16c -- two different dwords, do not conflate them.
//   5. walks render groups at stride 0x3c and submits each one to the renderer's batch objects at
//      gpRenderer+0x7c / +0x80 through vtable SLOT 0, args pushed right-to-left as
//      `push <z>; push <rec>; push <obj>; push 0`.
//
// ONE STALE CLAIM CORRECTED BY THE BYTES, not by the packet: the vcall at 0x004a72da is
// `mov ecx,[ebx+4]` / `mov edx,[ecx]` / `call [edx+2ch]` -- the base really IS renderObj+0x04. The
// dword at +0xb8 belongs to the OTHER arm (it is the float pushed to GetZOrder(float) at 0x004a72ce).
//
// PS2 CAVEAT, do not copy: the flag field is a BYTE on PS2 (lbu/sb at +0xb0) and a DWORD on PC (+0xb4).
// A texstage entry of the group-record array at rec+0x1c, stride 8. The scan treats the first dword as a
// pointer -- the first NULL entry is the one it wants -- and the WORD at entry+4 as the stage id, where -1
// means "none" (`mov edx,[esi+ecx*8+1ch]` 0x004a7458, `lea eax,[esi+edx*8+1ch]` 0x004a746c,
// `movsx eax,[eax+4]` 0x004a7474, `cmp eax,-1` 0x004a7478).
// TODO: include/Models.h:7 words these entries as living "from +0x20"; the measured ARRAY BASE is +0x1c
// and +0x20 is an entry's SECOND dword. That is a wording TODO in the header -- the bytes here are the
// measured ones and this run does not edit include/.
struct sModelTexStage {
    void  *tex;      // +0x00  NULL = the entry the scan stops at
    short  id;       // +0x04  -1 = no stage
    short  pad06;
};

// One render group record. The stride 0x3c is measured (`add esi,3ch` at 0x004a73d4 / 0x004a7405 /
// 0x004a7494, and both array ends are computed as count * 3 * 5 * 4 = count * 60), so sizeof this view
// is load-bearing. Only the three fields this body reads are named.
struct sModelGroupRec {
    char  pad00[0x04];
    short materialId;               // +0x04  u16, movsx'd, straight to cRenderer::GetMaterial(int)
    char  pad06[0x18 - 0x06];
    short texStageCount;            // +0x18  signed short (both loop tests are WORD compares)
    char  pad1a[0x1c - 0x1a];
    sModelTexStage texStages[1];    // +0x1c  stride 8, indexed 0..texStageCount-1
    char  pad24[0x3c - 0x24];
};

// The group-ARRAY header, read through the same three dwords on both paths (0x004a7343-0x004a7354 and
// 0x004a7416-0x004a7422): count @+0x08, per-group position table @+0x0c (stride 0x0c), records @+0x10.
// include/Models.h:6 already words the cDetailLevel record exactly that way ("groupCount@+8,
// groupRecs@+0x10"), and the model's own array at cModel+0x10 turns out to share the shape.
struct sModelGroupArray {
    char  pad00[0x08];
    int   groupCount;               // +0x08  records * 0x3c = the array end
    void *offsets;                  // +0x0c  Vector table; 0 = the groups carry no per-group offset
    void *groups;                   // +0x10  records, stride 0x3c
};

// cRenderObject, limited to what this body touches. +0xd0 is the SAME dword the render object's own
// centre-offset accessor reads (src/renderobject/RenderObject.cpp: Helper4a9d20 returns ptr+0x64 when
// this+0xd0 is set, else a shared zeroed default) -- which is why testing +0xd0 and calling that
// accessor are the same question here.
struct sModelRenderObj {
    void *vptr;                     // +0x00  cRenderObject carries a vtable (0x00530f98, RenderObject.h)
    void *f04;                      // +0x04  object whose vtable slot +0x2c is called [identity TODO]
    char  pad08[0x9c - 0x08];
    float x, y, z;                  // +0x9c/+0xa0/+0xa4  position (the same three sROCullPos names)
    char  pad_a8[0xb4 - 0xa8];
    int   flagsB4;                  // +0xb4  bit 3 = "sphere clipped"
    float fB8;                      // +0xb8  depth source when there is no instance data
    float threshBC;                 // +0xbc  compared against the 0.2f global at 0x00549bd8
    void *fC0;                      // +0xc0  selects WHICH group array, and whether +0x0c is used
    char  pad_c4[0xd0 - 0xc4];
    void *instanceD0;               // +0xd0  instance data (Helper4a9d20 reads the identical dword)
};

// `this`, a cModel: the bounding radius at +0x08 -- the SAME float sROCullView::radius8 above reads --
// the detail-level array @+0x0c (records are cDetailLevel, 0x14: the index is scaled by 5 then by 4),
// the model's own group array @+0x10 and the level count @+0x20. Method-only apart from those four.
struct sModelRenderView {
    char  pad00[0x08];
    float radius8;                  // +0x08
    cDetailLevel *levels;           // +0x0c
    sModelGroupArray *groups;       // +0x10
    char  pad14[0x20 - 0x14];
    int   levelCount;               // +0x20
    void  Render(sModelRenderObj &obj);   // 0x004a7250 = cModel::Render(cRenderObject&)
};

// --- declared-only views for the callees. None of these edits include/; each reaches the canonical
// --- function, so moving one to its spine header later is a pure rename with no codegen change.
#include "Camera.h"   // cCamera::GetZOrder(const Vector*) 0x004ba370, which returns a FLOAT

// 0x004a9d20 -- DEFINED in src/renderobject/RenderObject.cpp; declared-only here across the TU boundary,
// same struct name and method name so the mangled symbol is ONE definition, not an alias.
// 03.12.2026: it is cRenderObject::GetCentreOffset() const, PS2-attested.
#include "RenderObject.h"

// 0x004a74b0 cCullingPlanes::IsSphereClipped(const Vector*,float) (IDENTIFIED, 0x53, `ret 8`, thiscall,
// end pointer at this+0x90). TODO it belongs on cCullingPlanes in include/CullingPlanes.h beside
// IsSphereInside; adding a member there is an include/ edit this run deliberately does not make.
struct cModelCullV { int IsSphereClipped(const Vector *pos, float radius); };

// 0x004bdf30 = cRenderer::GetZOrder(float) (PS2 GetZOrder__9cRendererFf, LR2.MAP:17781). The canonical
// cRenderer in include/Renderer.h declares only the Vector* overload at 0x004bdf00, so the float overload
// is reached through a view. TODO move it onto cRenderer beside its overload.
struct cModelRenderZV { int GetZOrder(float z); };

// The renderer's two batch-submission sub-objects, [gpRenderer+0x7c] (dispatched at 0x004a73d2,
// 0x004a7403, 0x004a7492) and [gpRenderer+0x80] (0x004a744b), BOTH at vtable SLOT 0 with four args. A
// virtual call mints no symbol, so this view costs nothing in alias terms. include/Renderer.h pins
// device at +0x7c as sRenderContext*, but its DrawBatch is (int,int,void*,int) while this call site's
// SECOND argument is a pointer -- so the measured shape lives here rather than forcing RenderContext.h.
struct sModelDrawSlot {
    virtual void DrawBatch(int mode, void *obj, void *rec, int z);
};

// The object at renderObj+0x04, called with no arguments at vtable slot +0x2c
// (`mov ecx,[ebx+4]` / `mov edx,[ecx]` / `call [edx+2ch]` at 0x004a72da-0x004a72df). Placeholder slots
// only: the class and the method are attested nowhere, so nothing here invents either.
struct sModelInstVT {
    virtual void p0();  virtual void p1();  virtual void p2();  virtual void p3();
    virtual void p4();  virtual void p5();  virtual void p6();  virtual void p7();
    virtual void p8();  virtual void p9();  virtual void p10();
    virtual void Slot2c();   // +0x2c -- the slot this body calls [name TODO]
};

extern float g_pt2_549bd8;   // 0x00549bd8 = 0.2f -- WRITABLE .data (the next dword is ASCII text), so an
                             // extern and not a literal; identity TODO. TU precedent g_fifty530fa0 above.
extern int   g_int58a170;    // 0x0058a170 -- runtime-only (NOT file-backed), compared against 1; identity
                             // TODO, and it is NOT the 2*PI dword at 0x0058a16c.

// MEASURED RESULT (2026-10-18, modelr1 / impl-004a7250-cmodel-render-t2). Shape history 44.7, 49.4,
// 62.9, 67.5, 72.9, 77.0, 79.6 skeleton; FINAL 79.6 percent skeleton / 44.3 register-normalized / 97.4
// control flow, ours 197 instructions against the OG 200, backend base with /O2 /Gd /Gy- /GF- /Zl.
// BACKEND SWEEP base = sp5 = rtm = 79.6 and pack = pack5 = 68.4 (control flow 96.0), and /Oy- is WORSE
// (62.9): pack NOT helping means this is not the loop-rotation source-shape floor but the deep
// register-allocation floor. NOT BLESSED -- no golden, state REIMPLEMENTED. The residual LOGIC rows are
// (a) VC6 hoisting the gCurrentCamera load above mov esi,ecx where the OG loads it after the radius
// spill, and (b) the OG keeping zOrder in callee-saved EBP (mov ebp,eax plus the same spill we emit)
// while ours assigns EBP to the loop end and reloads zOrder from the slot. No data, frame or
// block-structure difference is left, only naming and scheduling. 0x00464d70 is byte-DONE at 0x265 with
// 55.9 percent x87 and five LARGER rows are byte-DONE (max 0x31b), so neither size nor x87 is the
// blocker here; allocator state is.
//
void sModelRenderView::Render(sModelRenderObj &obj)
{
    // 1. the culling question and the bit-3 merge it feeds. The fresh `(char*)cam + 0x270` pointer is
    //    what emits `lea ecx,[eax+270]`; mutating a parameter would emit `add` instead (the shape
    //    include/CullingPlanes.h records as load-bearing). `and ecx,0xfffffff7` is exactly (& ~8).
    float radius = radius8;
    int clipped = ((cModelCullV *)((char *)gCurrentCamera + 0x270))
                      ->IsSphereClipped((const Vector *)&obj.x, radius);
    obj.flagsB4 = (obj.flagsB4 & ~8) | ((clipped & 1) << 3);

    // 2. the depth key, one int either way. The renderer global is RE-READ inside each arm (two separate
    //    `mov ecx,[0x00549dfc]`), which the named-local spelling in src/laser/Laser.cpp is what pins.
    int zOrder;
    if (obj.instanceD0 != 0)
        zOrder = gpRenderer->GetZOrder(
            ((const cRenderObject *)&obj)->GetCentreOffset());
    else {
        float zSrc = obj.fB8;
        zOrder = ((cModelRenderZV *)gpRenderer)->GetZOrder(zSrc);
    }

    // 3. the per-object hook.
    ((sModelInstVT *)obj.f04)->Slot2c();

    // 4. the detail level. `fld/fcomp/fnstsw` + `test ah,0x1` is a plain `<`; the second test is
    //    `test ah,0x41` + `jnz`, so its FALL-THROUGH is `radius8 > 25.0f` (25.0f is a pool literal).
    int level = (obj.threshBC < g_pt2_549bd8) ? 1 : 0;
    if (g_int58a170 == 1 && radius8 > 25.0f)
        level = 0;
    if (level >= levelCount)
        level = levelCount - 1;
    sModelGroupArray *src = (sModelGroupArray *)(levels + level);

    // THE BRANCH ORDER IS NOT COSMETIC. The OG tests [ebx+c0] and jumps FORWARD to the fC0 == 0 block,
    // which it lays out LAST (0x004a7334 `jz 0x004a7416`), so the instance-array walk has to be written
    // first for the blocks to land where the OG put them.
    if (obj.fC0 != 0) {
        // The model's own array when it has one, otherwise the detail level's. +0x10 is loaded into the
        // cursor register here, which is why `this` is dead from this point on (0x004a733a).
        if (groups != 0)
            src = groups;
        int n = src->groupCount;                     // +0x08 FIRST, then +0x10, then +0x0c (0x004a7343)
        sModelGroupRec *rec = (sModelGroupRec *)src->groups;
        const Vector *ofs = (const Vector *)src->offsets;
        sModelGroupRec *end = rec + n;
        if (ofs != 0) {
            while (rec < end) {
                // The three sums are transcribed with the OG's OPERAND ORDER -- x adds the offset to the
                // object (`fld [ebx+9c]`/`fadd [edi]`), y and z add the object to the offset
                // (`fld [edi+4]`/`fadd [ebx+a0]`, `fld [edi+8]`/`fadd [ebx+a4]`).
                //
                // THE DEFAULT CTOR PLUS A COPY-ASSIGN IS LOAD-BEARING, and it is the biggest single lever
                // here. The OG stages a REAL 12-byte Vector temp at [esp+14] (three fstps) and moves it
                // into the address-taken object at [esp+20] with INTEGER moves, which is why its frame is
                // 0x1c. Constructing in place -- Vector v(a,b,c); or Vector v = Vector(a,b,c);, both
                // spellings measured IDENTICAL -- lets VC6 copy-propagate the temp away, fold each fstp
                // into a field and shrink the frame to 0x10 (72.9 vs 77.0 skeleton). A copy-assign is
                // opaque to that propagation, so the temp survives. Same lesson
                // src/weapons/WeaponPickups.cpp records for 0x004898a0.
                Vector v;
                v = Vector(obj.x + ofs->x, ofs->y + obj.y, ofs->z + obj.z);
                int z = ((cModelRenderZV *)gpRenderer)
                            ->GetZOrder(gCurrentCamera->GetZOrder(&v));
                ((sModelDrawSlot *)gpRenderer->device)->DrawBatch(0, &obj, rec, z);
                rec = rec + 1;
                ofs = ofs + 1;
            }
        } else {
            while (rec < end) {
                ((sModelDrawSlot *)gpRenderer->device)->DrawBatch(0, &obj, rec, zOrder);
                rec = rec + 1;
            }
        }
    } else {
        // The detail level's own array; no per-group offset. The OG loads +0x10 BEFORE +0x08 here
        // (0x004a7416), so the order below is transcribed, not tidied.
        sModelGroupRec *rec = (sModelGroupRec *)src->groups;
        sModelGroupRec *end = rec + src->groupCount;
        while (rec < end) {
            cMaterial *mat = gpRenderer->GetMaterial(rec->materialId);
            // SELECT THE TARGET AND THE KEY, THEN CALL ONCE. The OG's two arms converge on ONE shared tail
            // at 0x004a748e (push esi; push ebx; push 0; call [edx]): the +0x7c arm pushes its key and
            // JUMPS there (0x004a744b), the +0x80 arm falls in. Two separate call statements duplicate the
            // tail and cost four instructions plus a control-flow block; one statement with arm-assigned
            // slot/key merges it (measured 77.0 to 79.6 skeleton, control flow 92.1 to 97.4).
            sModelDrawSlot *slot;
            int key;
            if (mat->props.w[18] != 0) {        // material +0x48, nullable [meaning TODO]
                slot = (sModelDrawSlot *)gpRenderer->device;
                key = zOrder;
            } else {
                int stage = 0;
                for (short i = 0; i < rec->texStageCount; i = i + 1) {
                    sModelTexStage *p = &rec->texStages[i];
                    if (p->tex != 0)
                        continue;
                    if (p != 0) {
                        int id = p->id;
                        if (id != -1)
                            stage = id;
                    }
                    break;
                }
                slot = (sModelDrawSlot *)*(void **)((char *)gpRenderer + 0x80);
                key = stage;
            }
            slot->DrawBatch(0, &obj, rec, key);
            rec = rec + 1;
        }
    }
}
