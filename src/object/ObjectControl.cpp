#include "MemorySystem.h"   // cMemorySystem::GetMemorySys()->GetMemoryHigh / FreeMemory (list realloc)

// ObjectControl.cpp — cObject (engine object base) + cLayerMask (collision-layer bitset).
// PS2 twin: Object Control.cpp (LR2.MAP). PC cObject cluster anchored HIGH by vtable 0x535240
// (= cObject::__vt): FUN_004a2f10 sets DAT_005499b8 = cObject::ObjectsNeedOccluding (map sdata),
// with render-obj@+0x54 / physics@+0x48 / occlusion layout. cLayerMask methods are co-located
// (map: cLayerMask::IsLayerOn @0x217210 0x48, FlipLayer @0x217260 0x48, both Object Control.cpp).
// Fields via offset from `this`; names derived from LR2.MAP + behavior. Backend: TBD (sweep).

// A 3-float world position and a 4-float orientation quaternion. Only ever passed by const-ref here
// (a single pointer per arg), so opaque forward-decls suffice for the byte-match.
struct Vector;       // 3 floats (position)
struct Quaternion;   // 4 floats (orientation)

// cRenderObject sub-object (Render Object.cpp); its render-side setters are declared-only.
#include "RenderObject.h"   // cRenderObject spine (SetFading/SetPosition/SetOrientation + dtors)
#include "Models.h"         // cModel::m_collShell (+0x40) -- InitialiseObject's collision registration

// EnsureHeirarchyOrder()s failure text is a pooled literal, homed in
// src/data/StringConstants.cpp. Ours was TRUNCATED: "failed to find the parent object" is only a
// PREFIX of the image entry -- the whole-image NUL-terminated count of the short form is 0 (it
// matches only as a substring), while "failed to find the parent object in the list!" counts 1 at
// 0x00549a04, pushed at 0x004a3441.
extern char g_parentMissing549a04[];   // 0x00549a04

// cPhysics sub-object (@cObject+0x54). ValidatePhysicalAndCollidables calls its vtable[0] with 0 (a
// collidable/active query) and reads a flag @+0x08. NOTE: `IsActive` is a DESCRIPTIVE local name for the
// vtable slot -- it has no standalone PS2 symbol (a bare vcall); the class/field offsets are PC-verified.
struct cAtomPhysics;   // opaque physics body (the parent's cPhysics, passed as cAtomPhysics* on PS2)

struct cPhysics {
    virtual int IsActive(int);  // vtable slot 0 (called with 0) -- [inferred name, not a PS2 symbol]
    int _pad04;                 // +0x04
    int m_field08;              // +0x08 (query gate flag)

    // cMobilePhysics::LinkToParentPhysics / UnlinkFromParentPhysics -- chain/detach this physics body
    // under the parent's. Declared-only thiscall members (PS2 cMobilePhysics).
    void LinkToParentPhysics(cAtomPhysics *parentPhysics, int flag);   // FUN_004a6bb0
    void UnlinkFromParentPhysics(int flag);                            // FUN_004a6c30
};

struct cLayerMask;                       // defined near the end of this TU
#include "InitCObject.h"                 // sInitCObject -- object spawn descriptor (cObject ctor param)
// Fixed 24-byte name buffer (PS2 String24). Its default ctor is out-of-line (FUN_004a2170); modelled via a
// thiscall helper so the ctor call sites reproduce `mov ecx,buf; call`.
#include "String24.h"   // 24-byte fixed name buffer (spine value type)
#include "ControlInterface.h"   // cControlInterface spine (singleton @0x0054a330)
struct String24Init { void Construct(); };   // FUN_004a2170 (String24::String24()); in-place ctor helper

// cObject — engine object base. +0x04 packs order/type, parent @+0x40, render @+0x48, physics @+0x54.
struct cObject {
    void          *m_vtable;    // +0x00
    int            m_order;     // +0x04  (hierarchy order; >>8 = object type)
    int            m_field08;   // +0x08  (flags; include/Object.h: m_objControl)
    int            m_field0c;   // +0x0c  saved control word (include/Object.h: m_objSavedControl)
    String24       m_name;      // +0x10  own name (include/Object.h: m_objName)
    String24       m_parentName;// +0x28  parent name (include/Object.h: m_objParentName)
    cObject       *m_parent;    // +0x40
    sInitCObject  *m_init;      // +0x44  spawn descriptor (include/Object.h: m_objInit)
    cRenderObject *renderObj;   // +0x48
    unsigned char  m_occlState; // +0x4c  ctor 0xff; start of the block passed to the occlusion determiner
    unsigned char  m_occl4d;    // +0x4d
    unsigned short m_occl4e;    // +0x4e
    float          m_occlRadius;         // +0x50  cached occlusion radius -- LinkToOcclusion reads it from
                                         //        the render sub-object and caches it here;
                                         //        cGeneralMobile::RelinkToOcclusion (0x004bcf30) re-sends it
    cPhysics      *m_physics;   // +0x54

    cObject(int objType, sInitCObject *init, void *physics);   // FUN_004a2e20 (PS2 0x215d50)
    void SetFading(int fade);   // FUN_004a3120  (PS2 0x216590)
    void StoreSubFrameState(const Vector &pos, const Quaternion &rot); // FUN_004a3010 (PS2 0x2163e0, vtable slot1)
    void  RealDtor();           // 0x004a2ed0  ~cObject() (PS2 0x216170)
    void *ScalarDeletingDtor(char flags); // 0x004534e0  ??_G scalar deleting dtor (ICF-shared)
    void  LinkToParent(cObject *parent, int flag);   // FUN_004a3040 (PS2 0x216420)
    // 0x004a30e0, retail vtable SLOT 18. Declared on THIS LOCAL VIEW, not on include/Object.h's cObject:
    // the function lives in this TU and nothing else calls it, so keeping it local avoids touching the
    // spine header (which would force a tree-wide re-gate for no benefit).
    // NAME ATTESTED BY POSITIONAL CORRESPONDENCE: LR2.MAP's Object Control.cpp order matches this PC
    // cluster one-for-one through seven consecutive functions -- cObject 0x00215D50/0x004a2e20, ~cObject
    // /0x004a2ed0, InitialiseObject /0x004a2f10, ShutDownObject /0x004a2fe0, StoreSubFrameState /0x004a3010,
    // LinkToParent /0x004a3040, UnlinkFromParent /0x004a3090 -- and LinkToOcclusion 0x00216540 (0x4C) lands
    // exactly at 0x004a30e0. Corroborated by its PAIR: slot 19 is RelinkToOcclusion (cObject's is the
    // 8-byte `ret 4` stub 0x00403930, which cGeneralMobile overrides at 0x004bcf30, byte-matched).
    void  LinkToOcclusion(struct cOcclusionDeterminer *det);   // 0x004a30e0  slot 18
    void  UnlinkFromParent(int flag);                // FUN_004a3090 (PS2 0x2164b0)
    void  ShutDownObject();                          // FUN_004a2fe0 (PS2 0x216380)
    void  InitialiseObject();                        // FUN_004a2f10 (PS2 0x216220)
    void  UpdateCollObjectPosition();                // FUN_004e6a30 [declared-only]
    cObject *GetcObject(const String24 &key, int unused, cLayerMask *layer); // FUN_004a3780 (PS2 0x216dc0)
};

// Placeholder-virtual view of the cObject vtable for the post-link/unlink notifies (slots 2 and 3).
struct cObjLinkView {
    virtual void v0() {} virtual void v1() {}
    virtual void OnLink();     // slot 2 (byte 8)
    virtual void OnUnlink();   // slot 3 (byte 0xc)
};

#include "TerrainOcclusion.h"   // cOcclusionDeterminer -- the arg type and the 0x004d3fc0 callee

// cObject::LinkToOcclusion(cOcclusionDeterminer*)  (OG 0x004a30e0, 0x35 bytes; PS2 0x00216540, 0x4C)
// -- register this object with the terrain occlusion determiner. Bails out unless the render object at
// +0x48 exists AND its sub-object at +8 exists; otherwise it reads the radius from that sub-object's +8,
// CACHES it into +0x50, and hands (renderInfo, radius, position) to the determiner.
// The cached +0x50 is what cGeneralMobile::RelinkToOcclusion (0x004bcf30) later re-sends -- link then
// relink, same three arguments. Discovered by the vtable walk (slot 18, no row) and named by POSITIONAL
// CORRESPONDENCE against Object Control.cpp; see include/Object.h for the full attestation.
void cObject::LinkToOcclusion(cOcclusionDeterminer *det)
{
    char *ro = (char *)renderObj;
    if (ro != 0) {
        char *sub = *(char **)(ro + 8);
        if (sub != 0) {
            // One FPU load feeding two stores: the OG does `fst [esp]` (the outgoing argument slot) then
            // `fstp [ecx+50h]` (the cache), with ecx still holding `this` -- only afterwards does it form
            // `this+0x4c` via `add ecx,4Ch`. Writing the cache through `this` rather than through a
            // pre-computed char* keeps that order; routing both through one local made MSVC compute
            // `this+0x4c` first and emit `fstp [ecx+4]` instead.
            float radius = *(float *)(sub + 8);
            m_occlRadius = radius;
            // RelinkMobile, not the former `LinkMobile`: the OG call here is `call 004D40A0`, the SAME
            // address cGeneralMobile::RelinkToOcclusion calls. The 0x004d3fc0 declaration it used to name
            // was a phantom (mid-instruction). Codegen is unchanged -- the reloc is masked either way.
            det->RelinkMobile(ro + 0x9c, radius, &m_occlState);
        }
    }
}

// cObject::LinkToParent(cObject*, int)  (OG FUN_004a3040, 0x43 bytes; PS2 0x216420) -- attach this object to
// `parent`. If this has an active physics body (IsActive(0)) and the parent has one too, chain the physics
// (LinkToParentPhysics); set the parent link (+0x40); and unless `flag` suppresses it, fire the object's
// own post-link notify (vtable slot 2).
void cObject::LinkToParent(cObject *parent, int flag)
{
    if (m_physics != 0) {
        if (m_physics->IsActive(0) != 0 && parent->m_physics != 0)
            m_physics->LinkToParentPhysics((cAtomPhysics *)parent->m_physics, flag);
    }
    m_parent = parent;
    if (flag == 0)
        ((cObjLinkView *)this)->OnLink();
}

// cObject::UnlinkFromParent(int)  (OG FUN_004a3090, 0x43 bytes; PS2 0x2164b0) -- detach this object from its
// parent. If this has an active physics body and the parent has one, detach the physics
// (UnlinkFromParentPhysics); clear the parent link (+0x40 = 0); and unless `flag` suppresses it, fire the
// object's own post-unlink notify (vtable slot 3).
void cObject::UnlinkFromParent(int flag)
{
    if (m_physics != 0) {
        if (m_physics->IsActive(0) != 0 && m_parent->m_physics != 0)
            m_physics->UnlinkFromParentPhysics(flag);
    }
    m_parent = 0;
    if (flag == 0)
        ((cObjLinkView *)this)->OnUnlink();
}

// cCollisionSystem::Delete(cCollisionObject*&)  (OG FUN_004b9870) -- release a collision object and null the
// caller's pointer. Declared-only; the byte-match only needs the (masked) call.
extern void CollisionSystemDelete(int &collisionObjRef);   // FUN_004b9870

// cObject::ShutDownObject()  (OG FUN_004a2fe0, 0x30 bytes; PS2 0x216380) -- if this object has both a render
// object (+0x48) and a physics body (+0x54), and the render object is armed (+0x08 != 0), release the physics
// body's collision object (+0x08) through the collision system.
void cObject::ShutDownObject()
{
    if (renderObj != 0 && m_physics != 0 && renderObj->m_model != 0) {
        int collisionObj = m_physics->m_field08;
        if (collisionObj != 0)
            CollisionSystemDelete(collisionObj);
    }
}

extern int gObjectsNeedOccluding;   // DAT_005499b8 (cObject::ObjectsNeedOccluding; armed on every init)

// cCollisionSystem statics (declared-only; masked calls). Add returns the created cCollisionObject*.
extern int  CollisionSystemAdd(void *shell, cPhysics *physics);   // FUN_004b9810 (Add)
#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830

// The public GetcObject entry (ensures the list singleton, then searches) -- FUN_004a37f0. Distinct from the
// search body cObject::GetcObject (0x4a3780); modelled as its own [inferred] free function.
extern cObject *EnsureGetcObject(const String24 &name, int mode, cLayerMask *layer);   // FUN_004a37f0

// Placeholder-virtual view of the physics vtable for the per-init hook at slot 16 (byte 0x40).
struct cPhysicsInitView {
    virtual void s0() {}  virtual void s1() {}  virtual void s2() {}  virtual void s3() {}
    virtual void s4() {}  virtual void s5() {}  virtual void s6() {}  virtual void s7() {}
    virtual void s8() {}  virtual void s9() {}  virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {} virtual void s14() {} virtual void s15() {}
    virtual void OnInit();   // slot 16 (byte 0x40)
};

// cObject::InitialiseObject()  (OG FUN_004a2f10, 0xcc bytes; PS2 0x216220) -- bring an object online. Arm the
// occlusion pass; sync the packed order words (+0x08/+0x0c) per the "already-initialised" bit23; run the
// physics per-init hook; if the object has a render shell and a physics body, register a collision object with
// the collision system and, once armed, enable it and push its position; clear the parent link and, if the
// object names a parent (+0x28), find & link to it; finally set the initialised bit23 (and clear the transient
// bit0). `bVar1` (whether this is a fresh init vs a restore) gates the collision-object creation.
void cObject::InitialiseObject()
{
    gObjectsNeedOccluding = 1;
    unsigned int flags = (unsigned int)m_field08;
    int bVar1 = 1;
    if ((flags & 0x800000) == 0x800000) {
        bVar1 = 0;
        m_field08 = m_field0c;
    } else {
        m_field0c = (int)flags;
    }
    if (m_physics != 0)
        ((cPhysicsInitView *)m_physics)->OnInit();
    cModel *model;
    if (renderObj != 0 && m_physics != 0 && (model = renderObj->m_model) != 0) {
        if (bVar1) {
            int collisionObj = CollisionSystemAdd(model->m_collShell, m_physics);
            m_physics->m_field08 = collisionObj;
        }
        if (model->m_collShell != 0) {
            cCollisionSystem::EnableCollisions((cCollisionObject *)(void *)m_physics->m_field08);
            UpdateCollObjectPosition();
        }
    }
    m_parent = 0;
    if (m_parent == 0 && m_parentName.d[0] != 0) {
        cObject *parent = EnsureGetcObject(m_parentName, 1, 0);
        LinkToParent(parent, 0);
    }
    m_field08 |= 0x800000;
    if (m_field08 & 1)
        m_field08 &= 0xfffffffe;
}

void operator delete(void *p);  // 0x004a41b0

// cObject::SetFading(int)  (OG 0x004a3120, 0x14 bytes) — forward to the render object if present.
// The object's own `this` is only used to fetch renderObj (dead-this forwarder). PS2 twin 0x216590.
void cObject::SetFading(int fade)
{
    if (renderObj != 0)
        renderObj->SetFading(fade);
}

// cObject::StoreSubFrameState(const Vector&, const Quaternion&)  (OG FUN_004a3010, 0x21 bytes; PS2 0x2163e0;
// cObject vtable slot 1) -- push this frame's interpolated pose down into the render object: set its position
// (Vector) then its orientation (Quaternion). No null-guard on renderObj (the OG assumes it is present when
// this virtual is invoked); `this` is saved in esi because both forwards read renderObj (+0x48).
void cObject::StoreSubFrameState(const Vector &pos, const Quaternion &rot)
{
    renderObj->SetPosition(pos);
    renderObj->SetOrientation(rot);
}

// The engine's global "is-shutting-down" gate (a Meyers-singleton @0x578c70 reached via FUN_004a3ed0);
// while its +0xc flag is clear, a dying object stops its own 3D sound. Getter modelled declared-only (its
// PS2 identity is unconfirmed; local name, address is evidence).
struct sEngineRunGate { char _pad0[0xc]; int shuttingDown; };   // +0xc flag
extern sEngineRunGate *GetEngineRunGate();          // FUN_004a3ed0 [inferred/local]

// The sound interface (GetSoundSystem(0) == GetSoundInterface, OG 0x004af2f0); ~cObject calls its vtable
// slot +0x40 (index 16) with the dying object to stop its 3D sound. Placeholder-virtual view.
struct cObjSoundSys {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {}
    virtual void s04() {} virtual void s05() {} virtual void s06() {} virtual void s07() {}
    virtual void s08() {} virtual void s09() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {} virtual void s14() {} virtual void s15() {}
    virtual void StopObjectSound(cObject *obj);     // slot 16 -> vtable +0x40
};
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem(int) @0x004af2f0 -- the canonical getter
extern int cObject_vtable;                          // 0x00535240

// cObject::~cObject() [scalar deleting destructor]  (OG 0x004534e0, 0x1e bytes) — the base cObject's own
// MSVC ??_G thunk: run ~cObject() (RealDtor 0x004a2ed0), then operator delete(this) iff the deleting flag
// (hidden arg bit0) is set. ICF-folded: this single thunk is shared by ~50 vtables — every thin
// cObject-derived class whose own destructor is trivial (dtor == base ~cObject) points its slot 0 here.
void *cObject::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1) operator delete(this);
    return this;
}

// The master object list. The list header object is a Meyers function-static @0x578be8 (guard @0x578bf4)
// with two zeroed dwords; the element array + count + the derived active/collidable lists live in the
// separate file-scope globals below (the engine keeps the list metadata in globals).
#include "ObjectList.h"   // cObjectList spine (master object list; method bodies owned by this TU)

// cObject::~cObject()  (OG 0x004a2ed0, 0x40 bytes) — the ROOT engine-object destructor. Install cObject's
// vtable (0x00535240 @+0); unless the engine is shutting down (gate +0xc), stop this object's 3D sound via
// the sound interface (slot +0x40); then unlink it from the master object list (GetpObjList() ensures the
// list singleton, RemoveObjectFromList(this) compacts it out). No base call (cObject is the root).
// Placed BEFORE GetpObjList's definition so that call stays out-of-line (matching the OG `call 0x4a2dd0`).
void cObject::RealDtor()
{
    *(int **)this = &cObject_vtable;
    if (GetEngineRunGate()->shuttingDown == 0) {
        cObjSoundSys *snd = (cObjSoundSys *)cSoundInterface::GetSoundSystem(0);
        if (snd != 0)
            snd->StopObjectSound(this);
    }
    cObjectList::GetpObjList()->RemoveObjectFromList(this);
}

extern int          gStaticBuff;      // DAT_005499ac      cObjectList::StaticBuff (non-owned/static list flag)
extern cObject   **gObjectList;       // PTR_DAT_005499b0  contiguous cObject* array (MainpObjectList)
extern int          gMaxObjects;      // DAT_005499b4      cObjectList::MaxObjects (array capacity)
extern unsigned int gObjectCount;     // DAT_00578bf8      live count
extern int          gObjectListDirty; // DAT_00578c0c      cache-dirty flag (cleared on mutate)

// GetpObjList()  (OG FUN_004a2dd0) -- the master-list header singleton; the trivial 2-field ctor is
// inlined into the function-static guard, plus an atexit(dtor) registration.
cObjectList *cObjectList::GetpObjList()
{
    static cObjectList inst;
    return &inst;
}

// Derived per-frame filter lists (rebuilt by ValidatePhysicalAndCollidables).
extern unsigned int g_activeCount;    // 0x578c00
extern cObject    **g_activeList;     // 0x578c04
extern unsigned int g_collideCount;   // 0x578bfc
extern cObject    **g_collideList;    // 0x578c08

// cObjectList::ValidatePhysicalAndCollidables()  (OG FUN_004a34a0, PS2 0x216ac0) -- walk the master list,
// (1) collect objects whose physics is active AND flagged (+0x08) into the collidable list, and (2) collect
// active/collidable objects and a set of object types (3/4/5/6/0xe) into the active list; then mark the
// list caches valid (0x578c0c = 1). Operates on the file-scope globals (dead `this`).
void cObjectList::ValidatePhysicalAndCollidables()
{
    g_activeCount = 0;
    g_collideCount = 0;
    for (int i = 0; i < (int)gObjectCount; i++) {
        {
            cObject *obj = gObjectList[i];
            int collidable = 0;
            cPhysics *phys = obj->m_physics;
            if (phys != 0) {
                if (phys->IsActive(0) != 0)
                    collidable = 1;
                if (phys->m_field08 != 0 && collidable) {
                    g_collideList[g_collideCount] = obj;
                    g_collideCount++;
                }
            }
            int type = obj->m_order >> 8;
            if (collidable || type == 3 || type == 4 || type == 5 || type == 6 || type == 0xe) {
                g_activeList[g_activeCount] = obj;
                g_activeCount++;
            }
        }
    }
    gObjectListDirty = 1;
}

extern void Fatal(const char *msg);   // FUN_004ab2a0

// App vtable view: canonical cApplication (IsEditor slot 5, GetMaxcObjects slot 25, AllowListRealloc slot 26).
// (The slot-4 render-sub-object hand-off below is a separate C-style cast, not this struct.)
#include "Application.h"
// The control-interface singleton @0x0054a330. TYPED cControlInterface* (include/ControlInterface.h,
// attested class name via the PS2 oracle Control Interface.cpp). It was declared `char *` HERE and
// `cControlInterface *` in GameControl.h / InitEngine.cpp / TimeController.cpp -- SAME NAME, DIFFERENT
// TYPE, which C++ data mangling makes into TWO DISTINCT SYMBOLS, so the shared name was never actually
// shared. `field18` @+0x18 is the net value this TU stored.
//
// ⚠ ITS ONLY USER LEFT AT t1262 (DoNetworkStoreRecall moved to src/network/Networking.cpp, taking a
// copy of this declaration with it). The declaration is KEPT rather than deleted because the comment
// above it is the evidence for the name/type collision, and orphaning that would lose more than the
// dead line costs. An unused `extern` emits nothing.
extern cControlInterface *g_controlInterface;   // 0x0054a330

// cObjectList::DoNetworkStoreRecall [declared-only] -- the body moved to src/network/Networking.cpp
// at t1262. LR2.MAP attests `DoNetworkStoreRecall__11cObjectListFRUi (func,global) found in
// Networking.cpp`, and its PS2 `.text` line shows Networking.cpp contributes that ONE function and
// nothing else. It was filed here BY CLASS; the PC address 0x004e7ae0 was already known to sit in a
// separate .obj from this file's cObjectList cluster. This TU keeps no call to it.

// cObjectList::ReallocList(int)  (OG FUN_004a3170, 0x112 bytes; PS2 0x216630) -- (re)allocate the master
// object list to `count` slots (0 => query the app's default GetMaxcObjects), copy the live objects across,
// free the previous (owned) buffers, then reallocate the parallel physical + collidable filter lists to the
// same capacity and invalidate the caches. `StaticBuff` marks the current buffer as engine-provided/static
// (not freed on realloc); after the first realloc the list is heap-owned (StaticBuff = 0). Runs only when
// there is a buffer to grow (StaticBuff set) or an explicit non-zero count was requested.
// REG-ALLOC FLOOR: 85.5% skeleton / 100% control-flow, flat across all 5 backends (sp5/base/pack/pack5/rtm).
// Behaviorally EXACT. Residual = register allocation in the copy loop: OG reloads gObjectCount into the same
// register that carries the copied element (ebp double-duty), forcing a per-iteration count reload and a
// count-into-EAX-then-restore-newList dance around the guard; MSVC schedules a freer allocation from the
// index-based source and won't reproduce the OG pinning. Same class as sibling EnsureHeirarchyOrder. No golden.
void cObjectList::ReallocList(int count)
{
    if (gStaticBuff == 0) {
        if (count == 0)
            return;
    } else if (count == 0) {
        count = cApplication::GetApp()->GetMaxcObjects();
    }
    int byteSize = count * 4;
    cObject **newList = (cObject **)cMemorySystem::GetMemorySys()->GetMemoryHigh(byteSize, "Main Object List");
    // Copy the live objects across. The OG walks the destination as a single pointer and reaches the
    // source via a precomputed (src - dst) byte offset (only the dst pointer + the index stay live),
    // so express the read as *(char*)p + off rather than an independent src[i] index.
    cObject **p = newList;
    if ((int)gObjectCount > 0) {
        int off = (int)((char *)gObjectList - (char *)newList);
        int i = 0;
        do {
            i++;
            *p = *(cObject **)((char *)p + off);
            p++;
        } while (i < (int)gObjectCount);
    }
    if (gStaticBuff == 0)
        cMemorySystem::GetMemorySys()->FreeMemory(gObjectList);
    gStaticBuff = 0;
    gObjectList = newList;
    gMaxObjects = count;
    if (g_activeList != 0)
        cMemorySystem::GetMemorySys()->FreeMemory(g_activeList);
    if (g_collideList != 0)
        cMemorySystem::GetMemorySys()->FreeMemory(g_collideList);
    g_activeList  = (cObject **)cMemorySystem::GetMemorySys()->GetMemoryHigh(byteSize, "Main physical List");
    g_collideList = (cObject **)cMemorySystem::GetMemorySys()->GetMemoryHigh(byteSize, "Main collidable List");
    gObjectListDirty = 0;
}

// cObjectList::AddObjectToList(const cObject*)  (OG FUN_004a3290, 0xb5 bytes; PS2 0x2167b0) -- insert `obj`
// into the master list keeping it sorted by hierarchy order (+0x04). First honour any pending realloc (static
// buffer + gate) and grow the buffer if full (when the app allows it); then find the first slot whose object
// out-ranks `obj`, shift the tail up one, drop `obj` in, and bump the count / invalidate the cache.
void cObjectList::AddObjectToList(const cObject *obj)
{
    if (gStaticBuff != 0) {
        cMemorySystem::GetMemorySys();
        if (cMemorySystem::MemorySystemOK == 1)
            ReallocList(0);
    }
    if (gObjectCount >= (unsigned)gMaxObjects) {
        if (cApplication::GetApp()->AllowListRealloc())
            ReallocList(gMaxObjects + 0x100);
    }
    int i = 0;
    if ((int)gObjectCount > 0) {
        cObject **p = gObjectList;
        do {
            if ((unsigned)(*p)->m_order > (unsigned)obj->m_order)
                break;
            i++;
            p++;
        } while (i < (int)gObjectCount);
    }
    unsigned int n = gObjectCount;
    while ((int)n > i) {
        gObjectList[n] = gObjectList[n - 1];
        n--;
    }
    gObjectList[i] = (cObject *)obj;
    gObjectCount++;
    gObjectListDirty = 0;
}

// Per-object view for the frame-prepare loop: bit0 of the byte @+0x08 gates the refresh; slot 4 (byte 0x10)
// of the object's own vtable performs the per-object relink step (thiscall). Slot 5 (byte 0x14) is an
// int-returning eligibility query used by ReInitialiseAllObjects.
struct cFrameObj {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void Relink();      // slot 4 (byte 0x10)
    virtual int  IsReinitable();// slot 5 (byte 0x14)
    virtual void FrameNotify(void *frame);  // slot 6 (byte 0x18) -- per-object per-frame hook
};

// Slot-6 view of the COLLISION-SYSTEM singleton @0x00679e34 -- i.e. pCollisionSystem (CollisionSystem.h,
// defined in src/collision/ScInterface.cpp), NOT a separate "reinit manager" as this view's old
// name `cReinitMgr` claimed. Proven from the binary (2026-07-30, iter 34):
//   * ReInitialiseAllObjects (FUN_004a35f0) = `8b 0d 34 9e 67 00 | 8b 01 | ff 50 18`
//     -> mov ecx,[0x00679e34]; mov eax,[ecx]; call [eax+0x18]   (slot 6)
//   * CollisionSystem_EnsureInstance (0x004b95e0) is what BUILDS that slot: `mov eax,[0x00679e34]`,
//     operator new(8), `mov dword [eax], 0x00535fa0` (the vtable), `mov [0x00679e34], eax`.
//   * Vtable 0x00535fa0 slot 1 = 0x004f4e40 = the attested ciCollisionSystem::FindCollision, so the
//     table is ciCollisionSystem's; slot 6 (+0x18) = 0x004f4c50, whose name is still open.
// The view TYPE is kept (ciCollisionSystem is modelled with NON-virtual methods, so this slot cannot be
// added to it without disturbing that class) and the one canonical global is reached by cast.
// ReInitialiseAllObjects fires this slot 6 hook before the per-object passes.
struct cCollisionSysReinit {
    virtual void s0() {} virtual void s1() {} virtual void s2() {}
    virtual void s3() {} virtual void s4() {} virtual void s5() {}
    virtual void Prepare();   // slot 6 (byte 0x18) = OG 0x004f4c50
};

// C-STYLE view of the app vtable for the slot-4 hand-off: unlike IsEditor (a true thiscall virtual), this
// slot is invoked with the app pushed on the stack as the first arg (__cdecl fn-ptr; add esp,8 cleanup).
struct cAppCVtbl {
    void *s0, *s1, *s2, *s3;
    void (*Slot4)(void *self, void *subObj);   // byte 0x10
};
struct cAppC { cAppCVtbl *vtbl; };

#include "MobilePhysics.h"   // cMobilePhysics spine (ResetPhysicsValues = FUN_004a6190)
extern void ForceEngineObjectLinking();                  // FUN_004e7080 (Engine Linking.cpp)
extern void ForceGameObjectLinking();                    // FUN_0049a490 (Ensure Objects Linked.cpp)

// cObjectList::PrepareFrameObjects()  (OG FUN_004a3580, 0x69 bytes) [inferred, PC-factored] -- the per-frame
// object prepare+relink block. PS2 INLINES this into AppMainLoop (0x217490); the PC compiler out-lined it
// (called by AppMainLoop 0x4a3aa0), so it has no distinct PS2 symbol -> [inferred] name. Grow the list to the
// app default, re-order the hierarchy, arm the physics reset, then for every object flagged (bit0 @+0x08) hand
// its render sub-object (+0x10) to the app (slot 4) and relink the object itself (its own slot 4); finally mark
// the list prepared (field0 = 1) and force engine- then game-side object linking.
void cObjectList::PrepareFrameObjects()
{
    ReallocList(0);
    EnsureHeirarchyOrder();
    cMobilePhysics::ResetPhysicsValues();
    unsigned int i = 0;
    if (i < gObjectCount) {
        do {
            cObject *obj = gObjectList[i];
            if (obj->m_field08 & 1) {
                cAppC *app = (cAppC *)cApplication::GetApp();
                app->vtbl->Slot4(app, &((cObject *)obj)->m_name);
                ((cFrameObj *)obj)->Relink();
            }
            i++;
        } while (i < gObjectCount);
    }
    m_field0 = 1;
    ForceEngineObjectLinking();
    ForceGameObjectLinking();
}

// cObjectList::ReInitialiseAllObjects()  (OG FUN_004a35f0, 0xc8 bytes; PS2 0x216c20) -- rebuild the object
// list, fire the object-control prepare hook and physics reset, then two passes: (1) for each reinitable
// object, if it is enabled (bit23) but not disabled (bit22) and not already active (bit0), set active (bit0);
// (2) for each active+reinitable object, hand its render sub-object (+0x10) to the app (slot 4, C-style) and
// relink it (its own slot 4).
void cObjectList::ReInitialiseAllObjects()
{
    ReallocList(0);
    EnsureHeirarchyOrder();
    ((cCollisionSysReinit *)pCollisionSystem)->Prepare();
    cMobilePhysics::ResetPhysicsValues();

    int i = 0;
    if ((int)gObjectCount > 0) {
        do {
            cFrameObj *obj = (cFrameObj *)gObjectList[i];
            if (obj->IsReinitable() != 0) {
                int ok = 1;
                if ((((cObject *)obj)->m_field08 & 1) != 0)
                    ok = 0;
                if ((((cObject *)obj)->m_field08 & 0x800000) == 0)
                    ok = 0;
                if ((((cObject *)obj)->m_field08 & 0x400000) == 0 && ok != 0) {
                    // The OG reloads the flags word here (a redundant read the compiler kept across the
                    // `&& ok` branch); a volatile read reproduces that reload exactly (MSVC otherwise CSEs
                    // it with the condition read -- invariant across all 5 backends). Behaviour is identical.
                    unsigned int g = *(volatile unsigned int *)&((cObject *)obj)->m_field08;
                    if ((g & 1) != 1)
                        ((cObject *)obj)->m_field08 = (int)((g & 0xfffffffe) ^ 1);
                }
            }
            i++;
        } while (i < (int)gObjectCount);
    }

    i = 0;
    if ((int)gObjectCount > 0) {
        do {
            cFrameObj *obj = (cFrameObj *)gObjectList[i];
            if ((((cObject *)obj)->m_field08 & 1) != 0 && obj->IsReinitable() != 0) {
                cAppC *app = (cAppC *)cApplication::GetApp();
                app->vtbl->Slot4(app, &((cObject *)obj)->m_name);
                obj->Relink();
            }
            i++;
        } while (i < (int)gObjectCount);
    }
}

// The per-frame render/flush manager singleton (a pointer stored @0x549dfc); its FUN_004c0910 method walks the
// manager's object lists and draws/renders them. Declared-only; the byte-match only needs the masked thiscall.
// [inferred] identity (the manager class is not confirmed here).
struct cFrameFlushMgr { void FlushFrame(); };   // FUN_004c0910
// 0x00549dfc is the cRenderer god-object singleton. This TU's view type is kept (it encodes the slots
// this consumer uses) but reaches the ONE canonical global by cast -- a cast-only view adds no symbol.
struct cRenderer;
extern cRenderer *gpRenderer;   // 0x00549dfc (the canonical name for this object)

// cObjectList::BroadcastFrameNotify(void*)  (OG FUN_004a36c0, 0x48 bytes) [inferred, PC-factored] -- the
// per-frame object hook: for every object that is neither hidden (bit2 of flags @+0x08) nor otherwise excluded
// (bit4), fire its per-frame virtual (own vtable slot 6) with the frame context; then flush the render manager
// (@0x549dfc). PS2 INLINES this into AppMainLoop (0x217490) -> no distinct PS2 symbol -> [inferred] name. `this`
// (the list) is dead; the loop walks the master-list globals and counts down. The two flag bits are folded into
// one OR'd test to reproduce the OG's single `and/shr/and/or/test` skip check (not two separate branches).
void cObjectList::BroadcastFrameNotify(void *frame)
{
    cObject **p = gObjectList;
    // Guard reads the count into a scratch reg (there is no call before the test); the loop counter is copied
    // into a callee-saved reg only inside the branch, since the per-object vcall clobbers the caller-saved regs.
    if (0 < gObjectCount) {
        unsigned int n = gObjectCount;
        do {
            cObject *obj = *p;
            unsigned int flags = obj->m_field08;
            if ((((flags >> 2) & 4) | (flags & 4)) == 0)
                ((cFrameObj *)obj)->FrameNotify(frame);
            p++;
            n--;
        } while (n != 0);
    }
    ((cFrameFlushMgr *)gpRenderer)->FlushFrame();
}

// Placeholder-virtual view of the cObject vtable for the shutdown broadcast (slot 7, byte 0x1c = ShutDownObject
// in the base, overridden per-class).
struct cObjShutdownView {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void v4() {} virtual void v5() {} virtual void v6() {}
    virtual void ShutDown();   // slot 7 (byte 0x1c)
};

// cObjectList::ShutDownAllObjects()  (OG FUN_004a3710, 0x67 bytes) [inferred, PC-factored] -- walk the master
// list and shut down every object that is not flagged persistent (bit22 @+0x08), calling its own shutdown
// virtual (slot 7). A shutdown may remove one or more objects from the list (the count drops), so after each
// call the loop re-reads the count and, if it shrank, searches backward from the current slot to find where
// this object migrated to and rewinds the index accordingly. `this` (the list) is dead. PS2 inlines this into
// AppMainLoop -> no distinct PS2 symbol -> [inferred] name.
// REIMPL FLOOR (behaviorally exact): the inner backward-search rotation and the outer bit22-skip block layout
// are in tension across backends -- pack reaches skeleton-100% but the bit22 `jne` lands one branch-distance
// off (compaction block scheduled inline), while base nails the outer layout but rotates the inner loop the
// other way (`jg` forward-exit vs OG `jle` back-edge). No backend satisfies both; ~97.7% base / 1-byte pack.
// No golden.
void cObjectList::ShutDownAllObjects()
{
    unsigned int i = 0;
    unsigned int count = gObjectCount;
    if (0 < count) {
        do {
            unsigned int prevCount = count;
            cObject *obj = gObjectList[i];
            if ((obj->m_field08 & 0x400000) == 0) {
                ((cObjShutdownView *)obj)->ShutDown();
                count = gObjectCount;
            }
            if (prevCount != count) {
                int delta = (int)(prevCount - count);
                int k = 0;
                if (delta >= 0) {
                    cObject **q = &gObjectList[i];
                    do {
                        if ((unsigned)((int)i - k) < count && *q == obj) {
                            i -= k;
                            break;
                        }
                        k++;
                        q--;
                    } while (k <= delta);
                }
            }
            i++;
        } while (i < count);
    }
}

// cObjectControl — the editor/game object-control state holder. field0 is a byte flag word; bit4 = the
// "editor sleep all" flag. PS2 twin cObjectControl (Object Control.cpp).
struct cObjectControl {
    unsigned int m_flags;   // +0x00 (dword flag word; bit4 = editor-sleep-all)

    unsigned int GetEditorSleepAll();   // FUN_004a3140 (PS2 0x2165c0)
    void         AdjustStateForGame();  // FUN_004a3150 (PS2 0x2165d0)
};

// cObjectControl::GetEditorSleepAll()  (OG FUN_004a3140, 0x10 bytes; PS2 0x2165c0) -- return bit4 of the flags.
unsigned int cObjectControl::GetEditorSleepAll()
{
    return (m_flags >> 4) & 1;
}

// cObjectControl::AdjustStateForGame()  (OG FUN_004a3150, 0x20 bytes; PS2 0x2165d0) -- outside the editor,
// clear the editor-sleep-all flag (bit4).
void cObjectControl::AdjustStateForGame()
{
    if (cApplication::GetApp()->IsEditor() == 0)
        m_flags &= 0xffffffef;
}

// cObjectList::EnsureHeirarchyOrder()  (OG FUN_004a33d0, PS2 0x216970) -- reorder the master list so every
// object with a parent (+0x40) whose order (+0x04) is <= its own is preceded by that parent: skip if the
// parent is already earlier in the list, otherwise find it later and swap it to just before the child
// (re-examining that slot); error if missing ("failed to find the parent object in the list!" @0x00549a04). Then clear the
// cache flag. Confirmed name (PS2 body + string). goto-structured to match the OG branch spine.
// REIMPLEMENTED FLOOR: behaviorally exact, but the OG keeps a parallel element-index + byte-offset induction
// pair live across 5 callee-saved regs, which MSVC won't reproduce from index-based source (reg-alloc floor).
void cObjectList::EnsureHeirarchyOrder()
{
    int i = 0;
    if ((int)gObjectCount <= 0) {
        gObjectListDirty = 0;
        return;
    }
    do {
        cObject *obj = gObjectList[i];
        cObject *parent = obj->m_parent;
        int k;
        if (parent != 0 && (unsigned)parent->m_order <= (unsigned)obj->m_order) {
            if (i >= 1) {
                for (int j = 0; j < i; j++)
                    if (gObjectList[j] == parent)
                        goto next;                 // parent already earlier -> ordered
            }
            k = i + 1;
            if (k < (int)gObjectCount) {
                for (; k < (int)gObjectCount; k++)
                    if (gObjectList[k] == parent)
                        goto reorder;
            }
            Fatal(g_parentMissing549a04);
        reorder:
            i--;
            gObjectList[i + 1] = parent;
            gObjectList[k] = obj;
        }
    next:;
        i++;
    } while (i < (int)gObjectCount);
    gObjectListDirty = 0;
}

// cObjectList::RemoveObjectFromList(const cObject*)  (OG 0x004a3350, 0x72 bytes) — linear search for
// `obj`, compact the array over the hole, drop the count. Static __stdcall (operates on the file-scope
// list globals).
// FUNCTIONAL FLOOR (49%, behaviorally exact, invariant across backends): the search+compact keeps one
// more value live than OG parks in registers, so MSVC saves a 3rd callee-saved reg (push ebp) + rotates
// the loop. Same class as the cParticleManager::UnregisterRenderer search floor.
void cObjectList::RemoveObjectFromList(const cObject *obj)
{
    unsigned int i = 0;
    cObject **p = gObjectList;
    if (gObjectCount != 0) {
        do {
            if (*p == obj)
                break;
            i++;
            p++;
        } while (i < gObjectCount);
    }
    i++;
    if (gObjectCount <= i) {
        gObjectCount--;
        gObjectListDirty = 0;
        return;
    }
    do {
        gObjectList[i - 1] = gObjectList[i];
        i++;
    } while (i < gObjectCount);
    gObjectCount--;
    gObjectListDirty = 0;
}

#include "LayerMask.h"   // cLayerMask spine (this TU owns IsLayerOn/FlipLayer; defs below)

// cLayerMask::IsLayerOn(unsigned char) — OG FUN_004a3a20. Test-bit form (dodges the movsx floor). Returns
// BOOL as a full-eax int (not `bool`) — callers compare the whole eax (ShutdownGameObjects `cmp eax,[f20]`).
int cLayerMask::IsLayerOn(unsigned char nn) const
{
    int n = nn;
    return (1 << (n % 32) & bits[(unsigned)n >> 5]) != 0;
}

// cLayerMask::FlipLayer(unsigned char) — OG FUN_004a3a60. Toggle bit n.
void cLayerMask::FlipLayer(unsigned char nn)
{
    int n = nn;
    int mask = 1 << (n % 32);
    unsigned int idx = (unsigned)n >> 5;
    unsigned int w = bits[idx];
    bits[idx] = w ^ mask;
}

// cObject::GetcObject(const String24&, int, cLayerMask*)  (OG FUN_004a3780, 0x6d bytes; PS2 0x216dc0) --
// find the object whose 24-char name (+0x10) equals `key`; when `layer` is given, also require the object's
// layer (field @+0x08, >>5) to be enabled in it. `this` is dead (iterates the master list). The String24
// compare is INLINED on PC (PS2 calls String24::operator==): a bounded (<=24) char loop that reaches the key
// via a precomputed (key - name) byte offset so only the name pointer walks.
// BACKEND = pack (the inline-strncmp loop rotation is pack-specific: base/sp5/rtm rotate it wrong at ~64% CF,
// pack/pack5 reach CF-100). REG-ALLOC FLOOR: 88.9% skeleton / 100% control-flow on pack. Behaviorally EXACT;
// the residual is whole-function register coloring (OG parks gObjectCount in ecx + a redundant early xor eax,
// ours colors count into eax) -- invariant, same class as the other search-loop coloring floors. No golden.
cObject *cObject::GetcObject(const String24 &key, int unused, cLayerMask *layer)
{
    unsigned int i = 0;
    if (i < gObjectCount) {
      do {
        cObject *obj = gObjectList[i];
        const char *name = obj->m_name.d;
        int off = (int)((const char *)&key - name);
        int j = 0;
        do {
            char c = *name;
            if (name[off] != c)
                goto next;
            if (c == 0)
                break;
            name++;
            j++;
        } while (j < 0x18);
        if (layer == 0)
            return obj;
        if (layer->IsLayerOn((unsigned char)((unsigned int)obj->m_field08 >> 5)))
            return obj;
    next:
        i++;
      } while (i < gObjectCount);
    }
    return 0;
}

// cObject::cObject(eObjType, sInitCObject*, cAtomPhysics*)  (OG FUN_004a2e20, 0xaa bytes; PS2 0x215d50) --
// construct the engine object base: stash the type/order (+0x04), zero the flags (+0x08) and +0x0c, default-
// construct the two String24 name buffers (own name +0x10, parent name +0x28), clear the link fields (parent
// +0x40, render +0x48), set the fade default (+0x50 = 0x4f000000) and physics (+0x54), install the cObject
// vtable, then -- if a spawn descriptor is supplied -- copy its state in (adjusting for game/editor), force the
// "active" bit0, and finally register with the master object list.
// REIMPL near-match 93.1% skeleton / 100% control-flow, FLAT across all 5 backends. Behaviorally EXACT (offsets
// byte-verified). Residual = invariant prologue instruction scheduling: the OG orders `xor esi,esi` before
// `lea edi`, hoists the `cmp param3,0` test up among the field stores, and addresses the +0x0c zero via ebp+disp
// rather than the just-computed edi -- MSVC won't reproduce that ordering from straight-line C. No golden.
// 27.11.2026 (cObject spine run): the two String24 members are now real members, so the compiler emits
// their default-ctor calls (FUN_004a2170) itself, after the declaration-order initialisers of +0x04/+0x08/
// +0x0c -- the OG order. The former `+0x3c = 0` store was not in the OG (0x004a2e20 stores +0x40/+0x44/
// +0x48 only; PS2 0x00215d50 agrees) and is dropped.
cObject::cObject(int objType, sInitCObject *init, void *physics)
    : m_order(objType), m_field08(0), m_field0c(0)
{
    m_parent = 0;
    m_init = 0;
    renderObj = 0;
    m_occlState = 0xff;
    m_occl4d = 0;
    m_occl4e = 0;
    m_occlRadius = 2147483648.0f;   // 2^31 (OG: mov [ebp+50h],4F000000h)
    m_physics = (cPhysics *)physics;
    *(int **)this = &cObject_vtable;
    if (init != 0) {
        m_init = init;
        ((cObjectControl *)init)->AdjustStateForGame();
        m_field08 = init->ctl;
        m_name = init->name;
        m_parentName = init->owner;
    }
    unsigned int f = (unsigned int)m_field08;
    if ((f & 1) != 1)
        m_field08 = (int)((f & 0xfffffffe) ^ 1);
    cObjectList::GetpObjList()->AddObjectToList(this);
}

// EnsureGetcObject(const String24&, int, cLayerMask*)  (OG FUN_004a37f0, 0x1c bytes) -- the public entry that
// callers (e.g. InitialiseObject's auto-parent link) use to look an object up by name. MSVC pushes the three
// forwarded args, then materialises `this` (the master-list singleton) into ecx and tail-calls the search body
// cObject::GetcObject (0x4a3780), which cleans the args (thiscall). PC-factored: PS2 has a single
// cObject::GetcObject; the PC compiler split the "ensure list, then search" into this __cdecl wrapper + the
// thiscall search body. [inferred] name -- no distinct PS2 symbol.
cObject *EnsureGetcObject(const String24 &name, int mode, cLayerMask *layer)
{
    return ((cObject *)cObjectList::GetpObjList())->GetcObject(name, mode, layer);
}
