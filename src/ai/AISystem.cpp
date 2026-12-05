// AI System.cpp — cAISupervisor / cAIQuad / cAISection / cKillBox. PS2 twin AI System.cpp. Backend base.

#include "Application.h"   // cApplication::GetApp() @0x0049a760 -- the canonical static getter
#include "AISystem.h"
#include "Maths.h"   // complete Vector -- TestPosition copies it by value (the OG's 12-byte temp)
#include "VisualizationObjects.h"   // cRGBA + vizSetOutline/vizSetColour/vizAddSphere (cKillSphere::UpdateObject)

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

#include "FileName.h"   // sDirectoryName + its const char* ctor FUN_004a2320

// The editor's control-point marker model path, a file-scope sDirectoryName constructed at load time.
// OG initialiser 0x004b57e0 (0x10): `push 0x0054a1b0` (the string below, read from the PE),
// `mov ecx,0x00679c48` (this object), `call 0x004a2320` (sDirectoryName::sDirectoryName(const char*),
// already declared in FileName.h), `ret`.
//
// ATTRIBUTION: sandwiched between rowed src/ai functions, and its ONLY consumer outside the initialiser
// is cAIQuad::InitialiseObject 0x004b5880 -- whose `src` field is still empty, but every cAIQuad AND
// cAISection symbol is owned by "AI System.cpp" in the oracle, which is this TU.
//
// NAME IS [INFERRED], address-anchored: the oracle's AI System.cpp data objects are all anonymous
// (@1417, @2123, ...), so there is no attested name to take. Defined HERE, before the registration
// block at the end of the file, because 0x004b57e0 precedes those initialisers in the image.
sDirectoryName gAIControlPointModel679c48(
    "Game Data\\Editor Only\\Control Point\\Models\\1 meter white diamond.MD2");   // 0x00679c48

// cAISupervisor::GetObjectSize()  (OG 0x004b6050; PS2 cAISupervisor::GetObjectSize) -- the object size.
int cAISupervisor::GetObjectSize() { return 0x90c; }

// cRegisterAISupervisor::MakeGameObj(int, void*)  (OG 0x004b6c80, 0x25 bytes) — allocate a cAISupervisor (0x90c
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x90c.
void *cRegisterAISupervisor::MakeGameObj(int version, void *initData)
{
    cAISupervisor *obj = (cAISupervisor *)::operator new(0x90c);
    if (obj != 0)
        return new (obj) cAISupervisor(*(sInitAISupervisor *)initData);
    return 0;
}

// cRegisterKillSphereSupervisor::MakeGameObj(int, void*)  (OG 0x004b6f70, 0x25 bytes) — allocate a
// cKillSphereSupervisor (0x258) and construct from init data; null on alloc fail. Correlated to PS2 by unique
// object size 0x258.
void *cRegisterKillSphereSupervisor::MakeGameObj(int version, void *initData)
{
    cKillSphereSupervisor *obj = (cKillSphereSupervisor *)::operator new(0x258);
    if (obj != 0)
        return new (obj) cKillSphereSupervisor(*(sInitKillSphereSupervisor *)initData);
    return 0;
}

// cAIQuad::GetObjectSize()  (OG 0x004b5850; PS2 cAIQuad::GetObjectSize) -- the object size.
int cAIQuad::GetObjectSize() { return 0xc0; }

// cAIQuad::ShutDownObject()  (OG 0x004b59f0, 0x57 bytes; PS2 0x002c3540, vtable slot 7) — when running in the
// editor (GetApp()->IsEditor(), slot 5) AND this quad owns a render object (@+0x48), tear that render object
// down (cRenderObject::ShutDown + cObject::DeleteRenderObject) and release its shared material/texture, then
// always run the cObject base teardown. The material/texture live in two file-scope globals shared by all quads.
void cAIQuad::ShutDownObject()
{
    if (((cAIQuadApp *)cApplication::GetApp())->IsEditor() != 0 && ((int)((cObject *)this)->m_renderObject) != 0) {
        ((cRenderObject *)((void *)((cObject *)this)->m_renderObject))->ShutDown();
        ((cObject *)this)->DeleteRenderObject();   // 0x004aa530 attested cObject::DeleteRenderObject
        gpRenderer->UnloadMaterial(g_AIQuadMaterial);
        gpRenderer->UnloadTexture(g_AIQuadTexture, 1);
    }
    ((cObject *)this)->ShutDownObject();
}

// cObject::DeleteRenderObject [declared-only] — this TU only CALLS it (above). The body moved to
// src/object/ObjectRendering.cpp at t1248: LR2.MAP attests
// `DeleteRenderObject__7cObjectFv (func,global) found in Object Rendering.cpp`, and a (func,global)
// symbol is out-of-line in exactly ONE compiland. Its `cRenderObjDel` slot-0 view travelled with it;
// the declaration this file needs comes from Object.h via AISystem.h.

// cRegisterAIQuad::MakeGameObj(int, void*)  (OG 0x004b6d90, 0x25 bytes) — allocate a cAIQuad (0xc0 = its
// GetObjectSize) and construct from init data; null on alloc fail. Size 0xc0 collides with cSplineSkeleton/
// cSplineLinker; disambiguated by the factory's ctor 0x004b57f0 == cAIQuad's ctor.
void *cRegisterAIQuad::MakeGameObj(int version, void *initData)
{
    cAIQuad *obj = (cAIQuad *)::operator new(0xc0);
    if (obj != 0)
        return new (obj) cAIQuad(*(sInitAIQuad *)initData);
    return 0;
}

// cAIQuad::~cAIQuad()  (OG 0x004b5a50, 0x0b bytes) — restore the vtable (0x00535dc0) @+0 then tail-call
// (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps the body out-of-line so the ??_G thunk
// emits a real masked-reloc CALL.
extern int cAIQuad_vt;                // 0x00535dc0
// 30.11.2026: a REAL destructor -- the compiler emits the vtable restore and the base-dtor tail jump.
#pragma auto_inline(off)
cAIQuad::~cAIQuad()
{
}
#pragma auto_inline(on)

// cAIQuad::~cAIQuad() [scalar deleting destructor]  (OG 0x004b5860, 0x1e bytes) — MSVC ??_G thunk (vtable
// slot 0): run ~cAIQuad() (RealDtor 0x004b5a50), then operator delete(this) iff the deleting flag is set.
void *cAIQuad::ScalarDeletingDtor(char flags)
{
    this->cAIQuad::~cAIQuad();   // qualified: the direct (non-virtual) call the ??_G thunk makes
    if (flags & 1) operator delete(this);
    return this;
}

extern "C" void *memset(void *, int, unsigned int);
#pragma intrinsic(memset)

// cKillSphereSupervisor::InitialiseObject()  (OG 0x004b5490, 0x25 bytes) — zero the two fixed 0x40-slot
// pointer arrays (spheres@+0x58, boxes@+0x158) then run the cObject base init. Twin: PS2 InitialiseObject
// __21cKillSphereSupervisor @0x2c2e20.
void cKillSphereSupervisor::InitialiseObject()
{
    for (int i = 0; i < 0x40; i++)
        m_spheres[i] = 0;
    for (int j = 0; j < 0x40; j++)
        m_boxes[j] = 0;
    ((cObject *)this)->InitialiseObject();
}

// cKillSphereSupervisor::ShutDownObject()  (OG 0x004b54c0, 0x45 bytes) — walk both slot arrays; for each live
// entry run its ShutDownObject (vtable slot 7); then the cObject base teardown. PS2 @0x2c2e70.
void cKillSphereSupervisor::ShutDownObject()
{
    cKillSphere **p = m_spheres;
    int n = 0x40;
    do {
        if (*p != 0)
            (*p)->objSlot7();   // cObject slot 7 = ShutDownObject (virtual)
        p++;
    } while (--n);
    cKillBox **q = m_boxes;
    n = 0x40;
    do {
        if (*q != 0)
            (*q)->objSlot7();   // cObject slot 7 = ShutDownObject (virtual)
        q++;
    } while (--n);
    ((cObject *)this)->ShutDownObject();
}

// cKillSphereSupervisor::AddSphere(cKillSphere*)  (OG 0x004b5510, 0x22 bytes) — store into the first empty
// spheres[] slot (@+0x58, 0x40 slots); stop once placed. PS2 AddSphere__21cKillSphereSupervisor @0x2c2f20.
void cKillSphereSupervisor::AddSphere(void *s)
{
    for (int i = 0; i < 0x40; i++) {
        if (m_spheres[i] == 0) {
            m_spheres[i] = (cKillSphere *)s;
            i = 0x40;
        }
    }
}

// cKillSphereSupervisor::AddBox(cKillBox*)  (OG 0x004b5540, 0x2a bytes) — twin of AddSphere for boxes[]@+0x158.
void cKillSphereSupervisor::AddBox(void *b)
{
    for (int i = 0; i < 0x40; i++) {
        if (m_boxes[i] == 0) {
            m_boxes[i] = (cKillBox *)b;
            i = 0x40;
        }
    }
}

// cKillSphereSupervisor::RemoveSphere(cKillSphere*)  (OG 0x004b5570, 0x1f bytes) — clear every spheres[] slot
// that matches. PS2 RemoveSphere__21cKillSphereSupervisor @0x2c2fc0 (walking pointer + down-counter).
void cKillSphereSupervisor::RemoveSphere(void *s)
{
    cKillSphere **p = m_spheres;
    int n = 0x40;
    do {
        if (*p == s)
            *p = 0;
        p++;
    } while (--n);
}

// cKillSphereSupervisor::RemoveBox(cKillBox*)  (OG 0x004b5590, 0x1f bytes) — twin of RemoveSphere for boxes[].
void cKillSphereSupervisor::RemoveBox(void *b)
{
    cKillBox **p = m_boxes;
    int n = 0x40;
    do {
        if (*p == b)
            *p = 0;
        p++;
    } while (--n);
}

// cKillSphereSupervisor::TestPosition(const Vector&)  (OG 0x004b55c0, 0xb1 bytes; PS2 0x2c3020
// TestPosition__21cKillSphereSupervisorFRC6Vector) — is `pos` inside any live kill volume? Walk the 0x40
// spheres[] slots (@+0x58) testing squared distance against the sphere's stored radius² (@+0x68), then the
// 0x40 boxes[] slots (@+0x158), delegating each to cKillBox::PointInBox. Both loops stop at the first hit.
// BODY-CONFIRMED vs the PS2 twin: identical two-loop shape, same 0x40 bounds, same field offsets
// (+0x58/+0x5c/+0x60 centre, +0x68 radius²). ONE STRUCTURAL DIFFERENCE, and it is the PC side that is
// simpler: PS2 INLINES the box AABB test (|dx|<+0x70, |dy|<+0x74, |dz|<+0x78) into this function, whereas
// the PC build calls cKillBox::PointInBox out of line (`mov ecx,[esi]; push pos; call 0x004b53a0`).
// `Vector` is deliberately left INCOMPLETE here (AISystem.h) — taking its address is all that is needed, so
// this does not pull a maths type into the TU.
int cKillSphereSupervisor::TestPosition(const Vector &pos)
{
    int hit = 0;
    cKillSphere **slot = m_spheres;
    for (int i = 0; i < 0x40 && hit == 0; i++) {
        cKillSphere *s = *slot;
        if (s != 0) {
            Vector v = pos;
            float dx = v.x - s->m_centre.x;
            float dy = v.y - s->m_centre.y;
            float dz = v.z - s->m_centre.z;
            if (dz * dz + dx * dx + dy * dy < s->m_radiusSq)
                hit = 1;
        }
        slot++;
    }

    cKillBox **bslot = m_boxes;
    for (int j = 0; j < 0x40 && hit == 0; j++) {
        if (*bslot != 0 && (*bslot)->PointInBox(pos) != 0)
            hit = 1;
        bslot++;
    }
    return hit;
}

// cAISupervisor::RecurseDistToSection(cAISection*, cAISection*, int, int)  (OG 0x004b66f0, 0xfb bytes; PS2
// 0x2c4510 RecurseDistToSection__13cAISupervisorFP10cAISectionP10cAISectionii) — hop distance from `cur` to
// `target` across the section link graph. Each section holds up to 8 outgoing link ids at +0x60 (0 terminates);
// a link id is 1-BASED into the supervisor's section table @+0x58, hence the `id - 1` everywhere. While a
// section has a single exit the walk just steps along it counting hops; at the first FORK (2+ links) it
// recurses down all 8 slots and takes the minimum. Guards: dist > 10 or depth > 2 => 10000 (unreachable), and
// returning to the section we started from => 10000 (cycle).
// BODY-CONFIRMED vs the PS2 twin: same 8-link scan, same `1 < n` fork test, same 10/2 guards, same 10000
// sentinel, same min-reduce over an 8-int stack array. The two builds only differ in how they spell the same
// address: PC uses `+0x58 + id*4` for the linear step and `+0x5c + (id-1)*4` for the recursive one — those are
// the same byte (0x5c + (id-1)*4 == 0x58 + id*4) — so each form is reproduced where the PC uses it.
int cAISupervisor::RecurseDistToSection(cAISection *cur, cAISection *target, int dist, int depth)
{
    cAISection *walk = cur;
    if (cur == target)
        return dist;
    for (;;) {
        int *base = (int *)((char *)walk + 0x60);
        int n = 0;
        int *c = base;
        do {
            if (*c == 0)
                break;
            n++;
            c++;
        } while (n < 8);

        if (n < 2) {
            dist++;
            if (walk == target)
                return dist;
            walk = *(cAISection **)((char *)this + 0x58 + *base * 4);
            if (walk == cur)
                return 10000;
            continue;
        }

        if (10 < dist)
            return 10000;
        if (2 < depth)
            return 10000;
        int best[8];
        int *out = best;
        int *l = base;
        int k = 8;
        do {
            if (*l - 1 < 0)
                *out = 10000;
            else
                *out = RecurseDistToSection(
                    *(cAISection **)((char *)this + 0x5c + (*l - 1) * 4), target, dist, depth + 1);
            l++;
            out++;
            k--;
        } while (k != 0);

        int r = 10000;
        int *p = best;
        int m = 8;
        do {
            if (*p < r)
                r = *p;
            p++;
            m--;
        } while (m != 0);
        return r;
    }
}

// cAISupervisor::InitialiseObject()  (OG 0x004b6060, 0x53 bytes) — run the cObject base init, copy four fields
// from the spawn descriptor (this->init@+0x44: +0x40->+0x58, +0x3c->+0x45c, +0x38->+0x460, +0x34->+0x864),
// clear +0x888, then zero the two owned arrays: registered-objects[]@+0x88c (0x20 dwords) and the
// section-grid[]@+0x5c (0x100 dwords). Twin: PS2 InitialiseObject__13cAISupervisor @0x2c3bc0.
void cAISupervisor::InitialiseObject()
{
    ((cObject *)this)->InitialiseObject();
    int *init = ((int *)((cObject *)this)->m_objInit);
    m_i58  = init[0x10];   // init+0x40
    m_i45c = init[0xf];    // init+0x3c
    m_i460 = init[0xe];    // init+0x38
    m_i864 = init[0xd];    // init+0x34
    m_i888 = 0;
    for (int i = 0; i < 0x20; i++)
        m_objects[i] = 0;
    for (int j = 0; j < 0x100; j++)
        m_sections[j] = 0;
}

// cAISupervisor::RegisterAISection(cAISection*)  (OG 0x004b60c0, 0x0b bytes) — store the section into the
// section table (@+0x58) at the index the section carries in its own +0x5c field. PS2 @0x2c3c60.
void cAISupervisor::RegisterAISection(void *sec)
{
    m_sections[((cAISection *)sec)->m_id - 1] = (cAISection *)sec;
}

// cAISupervisor::GetAIObject(cGeneralMobile*)  (OG 0x004b61f0, 0x38 bytes; PS2 0x2c3ec0) - linear search of the
// 32-slot registered-object table @+0x88c for the entry whose owner field (+0x58) is `mobile`; return it, or 0
// when no slot matches. Body-confirmed vs PS2 0x2c3ec0: same table offset, same 32-slot bound, same "walk a
// moving pointer but re-index the table for the returned value" shape.
// REIMPLEMENTED FLOOR under this TU's pinned backend `base` (85.1% skeleton, 100% register-normalized on every
// instruction present): the OG DUPLICATES the `pop edi/pop esi/pop ebx/ret 4` epilogue for the found and
// not-found exits, while base/sp5/rtm MERGE them behind a `jmp`. Not flag-steerable (/Ox, /O2 /Ob2, /Ot /Og /Oi
// all give 85.1%). The SAME source is 100% (byte-identical) under --backend pack -- but 4 cKillSphereSupervisor
// goldens in this file are 100% under base and only 88-92% under pack (prologue-schedule policy), so the file's
// backend is contradictory and NO golden was blessed. See the status.json notes for 0x004b61f0.
void *cAISupervisor::GetAIObject(cGeneralMobile *mobile)
{
    void *found = 0;
    int i = 0;
    cAIObject **p = m_objects;
    do {
        if (*p != 0 && (*p)->m_mobile == mobile) {
            found = m_objects[i];
            break;
        }
        i++;
        p++;
    } while (i < 0x20);
    return found;
}

// cAISupervisor::SetAIObjectSleeping(cGeneralMobile*, int)  (OG 0x00489970, 0x3 bytes) — empty stub (`ret 8`).
// Both parameters are ignored; the PS2 twin is likewise a no-op.
void cAISupervisor::SetAIObjectSleeping(cGeneralMobile *, int)
{
}

// cAISupervisor::ChangeRegisteredObject(cGeneralMobile*, cGeneralMobile*)  (OG 0x004b61b0, 0x37 bytes) — find the
// AI object registered to `from`, re-point its owner field (+0x58) at `to`, then clear its per-target scratch
// block (@+0x74..+0x1f4, 32 x 3-dword entries + the trailing count @+0x1f4).
void cAISupervisor::ChangeRegisteredObject(cGeneralMobile *from, cGeneralMobile *to)
{
    cAIObject *obj = (cAIObject *)GetAIObject(from);
    if (obj != 0) {
        obj->m_mobile = to;
        for (sAITargetSlot *p = obj->m_targets; p != &obj->m_targets[32]; p++) {
            p->m_distance = 0.0f;
            p->b = 0;
            p->c = 0;
        }
        obj->m_numTargets = 0;
    }
}

// cAISection::GetObjectSize()  (OG 0x004b56d0; PS2 cAISection::GetObjectSize) -- the object size.
int cAISection::GetObjectSize() { return 0x1c8; }

// cKillBox::GetObjectSize()  (OG 0x004b6f30; PS2 cKillBox::GetObjectSize) -- the object size.
int cKillBox::GetObjectSize() { return 0x84; }

// cKillBox::PointInBox(const Vector&)  (OG 0x004b53a0, 0xb6 bytes) -- the per-box AABB test that
// cKillSphereSupervisor::TestPosition delegates to. The PS2 build INLINES this into
// TestPosition__21cKillSphereSupervisor while the PC build keeps it out of line, so it has no ADDRESSED
// oracle entry -- but the ADDRESS-LESS symbol list still NAMES it `PointInBox__8cKillBoxFRC6Vector`.
// The previous note here read the inlining as proof that "no PS2 oracle symbol exists"; that is the
// error (t232/t235): inlining removes the ADDRESS, not the NAME. The old spelling `TestPosition` was
// borrowed from the SIBLING cKillSphereSupervisor, whose own 0x004b55c0 keeps it.
//
// Centre at +0x58/+0x5c/+0x60, half-extents at +0x70/+0x74/+0x78. The OG copies the referenced Vector
// into a 12-byte stack temp (`sub esp,0xc`) and then overwrites each component with its delta, so the
// source is a local copy followed by component-wise subtraction -- not three scalar locals.
//
// The zero it compares against is the shared pool constant 0x0052f2f0, not an immediate: an fcom
// against MEMORY means the source names an extern const float, so g_zero52f2f0 is required here.
extern float g_zero52f2f0;   // 0x0052f2f0 (= 0.0f; shared pool constant, see PoolConstants.h)

int cKillBox::PointInBox(const Vector &pos)
{
    Vector d = pos;
    d.x = d.x - m_centre.x;
    d.y = d.y - m_centre.y;
    d.z = d.z - m_centre.z;
    if (d.x < g_zero52f2f0) d.x = -d.x;
    if (d.y < g_zero52f2f0) d.y = -d.y;
    if (d.z < g_zero52f2f0) d.z = -d.z;
    if (d.x < m_halfExtent.x &&
        d.y < m_halfExtent.y &&
        d.z < m_halfExtent.z)
        return 1;
    return 0;
}

// cKillSphere::InitialiseObject()  (OG 0x004b5020, 0x75 bytes; PS2 0x002c2820, vtable slot 4) -- the mirror of
// ShutDownObject below: unless the object is flagged out (+0x8 bit 23), a RETAIL run sets the "registered"
// bit and adds this sphere to the supervisor, while an EDITOR run clears that bit and registers nothing.
// Either way the cObject base init runs.
//
// SIZE CONFIRMED: `ret` at 0x004b5094, 0x004b5095..0x004b509f is `90` padding, next function 0x004b50a0 --
// exactly 0x75. The entry `sub esp,0x18` is the 24-byte String24 temp, not spill space.
//
// THE BASE INIT IS ONE STATEMENT, NOT TWO. The OG emits `mov ecx,esi / call 0x004a2f10` TWICE, once per exit
// path, which reads like two source calls. The PS2 twin has a single trailing InitialiseObject__7cObjectFv
// outside the whole guard, so this is VC6 TAIL-DUPLICATING one statement into both paths. Writing it twice
// would be encoding the optimiser's output as source.
//
// THE SET IS WRITTEN AS A BITFIELD ASSIGNMENT, exactly the cLegoCarBrick lesson again. PS2 emits
// `f = (f & 0xfb) | 4` -- clear the 1-bit field at bit 2, then set it -- and the PC emits only `or al,4`
// because clearing a bit the OR immediately sets is a no-op, so VC6 drops the AND entirely. Source keeps the
// honest mask-and-set and lets VC6 do the narrowing.
//
// BRANCH ARMS, checked against the jump directions: `jnz 0x004b5089` on bit 23 SKIPS the whole body;
// `jnz 0x004b5080` on IsEditor() takes the EDITOR arm, so the fall-through (and therefore the first source
// arm) is the NON-editor path.
//
// The supervisor lookup is the same idiom ShutDownObject uses, but with NO null check -- the OG calls
// AddSphere straight on the returned pointer. "KillSphereSupervisor" @0x0053e590 read out of the image.
void cKillSphere::InitialiseObject()
{
    if ((((cObject *)this)->m_objControl & 0x800000) == 0) {
        if (((cAIQuadApp *)cApplication::GetApp())->IsEditor() == 0) {
            unsigned int f = ((cObject *)this)->m_objControl;
            if ((f & 4) != 4)
                ((cObject *)this)->m_objControl = (f & 0xfffffffb) | 4;
            cKillSphereSupervisor *o = (cKillSphereSupervisor *)KS_GetcObject(String24("KillSphereSupervisor"), 0, 0);
            o->AddSphere(this);
        } else {
            unsigned int f = ((cObject *)this)->m_objControl;
            if ((f & 4) != 0)
                ((cObject *)this)->m_objControl = f & 0xfffffffb;
        }
    }
    ((cObject *)this)->InitialiseObject();          // cObject::InitialiseObject 0x004a2f10
}

// cKillSphere::ShutDownObject()  (OG 0x004b50a0, 0x45 bytes; PS2 0x002c2910, vtable slot 7) — run the cObject
// base teardown; then, unless running in the editor, look up the kill-sphere supervisor by name and unregister
// this sphere from it.
void cKillSphere::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    if (((cAIQuadApp *)cApplication::GetApp())->IsEditor() == 0) {
        cKillSphereSupervisor *o = (cKillSphereSupervisor *)KS_GetcObject(String24("KillSphereSupervisor"), 0, 0);
        if (o != 0)
            o->RemoveSphere(this);
    }
}

// The cObjectControl sub-object embedded at cObject+0x8 (PS2 +0x4). The METHOD NAME IS ORACLE-ATTESTED --
// the PS2 twin calls GetEditorSleepAll__14cObjectControlFv on it -- so only the local view is inferred, not
// the name. Cast-only, so no spine change: the same entry point is already modelled TU-locally in
// src/object/ObjectControl.cpp (cObjectControl::GetEditorSleepAll, "return bit4 of the flags") and as
// cSkyEditorQuery in include/Skybox.h. Three TU-local views of one address is the established practice here.
struct cKS_EditorQuery { unsigned int GetEditorSleepAll(); };   // 0x004a3140 (thiscall on this+8)

// cKillSphere::UpdateObject(float)  (OG 0x004b50f0, 0x5b bytes; PS2 0x002c2990, vtable slot 6) -- EDITOR-ONLY
// visualisation: when running in the editor and the editor has not slept all objects, draw this kill volume
// as a translucent pale-blue sphere. In a retail run both guards fail and the whole body is skipped.
//
// SIZE CONFIRMED: `ret 4` at 0x004b5148 ends at 0x004b514a, 0x004b514b..0x004b514f is `90` padding, and the
// next function starts at 0x004b5150 -- exactly 0x5b.
//
// THE PS2 TWIN NAMED EVERY CALLEE, which is what made this cheap. It gave vizSetOutline__Fi (0x004e8b60),
// vizAddSphere__FRC6Vectorf (0x004e8a80) and GetEditorSleepAll__14cObjectControlFv (0x004a3140); the `__F`
// manglings are why the two viz entries went into include/VisualizationObjects.h as free functions rather
// than becoming a local view. vizSetColour and cRGBA were already there.
//
// AND IT SETTLED THE STORE ORDER. The PC fills the colour bytes in the emitted order +1, +0, +3, +2 (VC6
// hoists the repeated 0x80 into AL and schedules around the `lea`), which reads as arbitrary. PS2 assigns
// them plainly in field order r, g, b, a -- so that is source order and the PC ordering is scheduling.
//
// ARGUMENT ORDER: `push ecx` (radius from +0x64) then `push esi` (the Vector at +0x58) pushes right-to-left,
// so the Vector is the FIRST parameter -- which is also what the mangled name RC6Vectorf says. The PS2
// decompiler prints the two swapped; the mangling is the authority.
int cKillSphere::UpdateObject(float dt)
{
    if (((cAIQuadApp *)cApplication::GetApp())->IsEditor() &&
        ((cKS_EditorQuery *)&((cObject *)this)->m_objControl)->GetEditorSleepAll() == 0) {
        vizSetOutline(0);
        cRGBA c;
        c.r = 0x80;
        c.g = 0xc8;
        c.b = 0xff;
        c.a = 0x80;
        vizSetColour(c);
        vizAddSphere(m_centre, m_radius);
    }
    return 0;
}

// The static triangle-index table for a box, at 0x0054a14c: 36 unsigned shorts = 12 triangles over the 8
// corners (0,1,2 / 2,3,0 / 6,5,4 / 4,7,6 / ...), read out of the image to confirm the counts below.
// NAME IS LOCAL AND INFERRED -- the ADDRESS is certain, but the table is anonymous data with no oracle
// symbol. The push is a masked reloc, so the name costs nothing in the compare.
extern unsigned short g_vizBoxTriangles[];   // 0x0054a14c [INFERRED NAME]

// cKillBox::UpdateObject(float)  (OG 0x004b5330, 0x63 bytes; PS2 0x002c2d00, vtable slot 6) -- EDITOR-ONLY
// visualisation and the exact twin of cKillSphere::UpdateObject above: identical guards, identical colour,
// only the draw call differs -- a mesh of the box's 8 corners instead of a sphere.
//
// SIZE CONFIRMED: `ret 4` at 0x004b5390 ends at 0x004b5392, 0x004b5393..0x004b539f is `90` padding, next
// function at 0x004b53a0 -- exactly 0x63, matching the row's recorded size.
//
// THE CORNER BUFFER @+0x80 IS THE ONE ShutDownObject FREES in the editor, which is consistent: it is
// allocated only for editor runs, and only editor runs ever reach this draw.
//
// COUNTS: 8 vertices and 12 TRIANGLES (not 12 indices). The mangling `vizAddMesh__FP6VectorPUsii` fixes the
// parameter types, and the table at 0x0054a14c reads as triangle triples, so 12 is the triangle count and
// the table is 36 shorts -- a triangulated box, 6 quad faces x 2.
int cKillBox::UpdateObject(float dt)
{
    if (((cAIQuadApp *)cApplication::GetApp())->IsEditor() &&
        ((cKS_EditorQuery *)&((cObject *)this)->m_objControl)->GetEditorSleepAll() == 0) {
        vizSetOutline(0);
        cRGBA c;
        c.r = 0x80;
        c.g = 0xc8;
        c.b = 0xff;
        c.a = 0x80;
        vizSetColour(c);
        vizAddMesh(m_corners, g_vizBoxTriangles, 8, 12);
    }
    return 0;
}

// cKillBox::ShutDownObject()  (OG 0x004b52b0, 0x72 bytes; PS2 0x002c2c50, vtable slot 7) — twin of cKillSphere:
// base teardown; then (non-editor) look up the supervisor by name and RemoveBox this box; then, in the editor,
// free the owned @+0x80 buffer through the memory system.
void cKillBox::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    if (((cAIQuadApp *)cApplication::GetApp())->IsEditor() == 0) {
        cKillSphereSupervisor *o = (cKillSphereSupervisor *)KS_GetcObject(String24("KillSphereSupervisor"), 0, 0);
        if (o != 0)
            o->RemoveBox(this);
    }
    if (((cAIQuadApp *)cApplication::GetApp())->IsEditor() != 0 && m_corners != 0) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory(m_corners);
    }
}

// The 0x34-byte init record cAISupervisor::RegisterObject hands to the object registry: a flag word
// followed by two String24 name buffers. TU-LOCAL -- only this call site is known, so the type is not
// promoted to the spine and the field names are neutral where the meaning is not proven.
struct sAIObjInit {
    int      f0;     // +0x00  always 0 here
    String24 name;   // +0x04  the registered object's name
    String24 type;   // +0x1c  the AI-object type name
};

// cAISupervisor::RegisterObject(cGeneralMobile*, String24, int)  (OG 0x004b60d0, 0xd9 bytes; PS2
// RegisterObject__14cAISupervisorFP14cGeneralMobile8String24i 0x002c3c80) -- spawn an AI object for
// `mobile` through the global registry and record it in the supervisor's table.
// The String24 is passed BY VALUE (the OG's `ret 0x20` = 4 + 24 + 4 proves it). The init record is built
// from two String24 temporaries and then has its name overwritten by the caller's -- that redundant first
// write IS in the OG (it is a default being overridden), so it is written literally here; "optimising" it
// away would lose one of the three `rep movsd` copies.
// The table stores reload `this->+0x888` before EVERY use rather than caching it -- also as the OG does.
void *cAISupervisor::RegisterObject(cGeneralMobile *mobile, String24 name, int flag)
{
    char *b = (char *)this;

    // NAMED locals, measured better than assigning from temporaries directly (72.7% vs 58.9%): the
    // temporary form lets MSVC slot-reuse the two String24s and shrinks the frame to 76 bytes where the
    // OG frames 100. The residual is that the OG copies from the ctor's RETURN VALUE (it parks eax in ebp
    // and later does `mov esi,ebp`), which a named local cannot express -- see the floor note.
    String24 typeName(DAT_553888);   // constructed FIRST in the OG
    String24 noName("NoName");

    sAIObjInit init;
    init.f0 = 0;
    init.name = noName;
    init.type = typeName;
    init.name = name;

    // `name`, not `&name`: ObjectFactory's first parameter is the oracle's `const String24&`
    // (ObjectFactory__14cClassRegisterFRC8String24iPvi). Same address push, so codegen is unchanged.
    void *obj = g_classRegister.ObjectFactory(name, 0x34, &init, 1);

    *(void **)(b + *(int *)(b + 0x888) * 4 + 0x88c) = obj;
    *(void **)(*(char **)(b + *(int *)(b + 0x888) * 4 + 0x88c) + 0x60) = this;
    *(void **)(*(char **)(b + *(int *)(b + 0x888) * 4 + 0x88c) + 0x58) = mobile;
    *(int *)(*(char **)(b + *(int *)(b + 0x888) * 4 + 0x88c) + 0x64) = flag;

    // Read, increment, store, then index with the NEW count off base +0x888 (which lands on the entry
    // just written, since the array itself starts at +0x88c) -- the OG's exact addressing.
    int n = *(int *)(b + 0x888) + 1;
    *(int *)(b + 0x888) = n;
    return *(void **)(b + n * 4 + 0x888);
}

#include "Splines.h"   // cSourceVertexBuffer -- LR2.MAP puts it in Splines.cpp, but its PC address
                      // lands in THIS .obj cluster, so it is defined here (audited by address).

// 0x004b5fd0, 0x20 = 32 bytes, terminator `c2 10 00` at 0x004b5fed -- SIZE VERIFIED AT THE TERMINATOR
// FROM THE PE. `ret 10h` pins FOUR stack arguments.
//
// **THE NAME Fn4b5fd0 IS OURS.** No oracle symbol could be matched to it, and that is stated rather than
// papered over. What IS pinned:
//   * FOUR arguments, written into an EIGHT-BYTE record with narrowing: dword -> +0x00, low WORD -> +0x04,
//     low BYTE -> +0x06, low BYTE -> +0x07.
//   * Its two callers, found by references_to. One is cAIQuad::MakeModel (0x004b5a60, this TU); the other
//     (0x004d277a) lies in an unmapped region between Waterfalls.cpp and TerrainOcclusion.cpp.
//   * The MakeModel call site shows what the record is: `lea ecx,[esi+ecx*8+8]` against a count at
//     [esi+4] guarded by `cmp ax,4 / jge`, i.e. it APPENDS to a max-4 array of 8-byte entries and the
//     caller bumps the count itself. It passes (0, <word>, 0, 0).
// The oracle's AI System.cpp table names no 4-argument 8-byte setter, and this address is a COMDAT
// region (this TU emits several, including cSourceVertexBuffer's), so the symbol may belong to a class
// whose PS2 copy was inlined or emitted elsewhere. Not guessed.
//
// OWNED BY THIS TU BY BOTH BRACKETING ROWS: cSourceVertexBuffer::Setup (0x004b5f10) below and
// cAISupervisor::GetObjectSize (0x004b6050) above are both rowed to src/ai/AISystem.cpp.
// 8-byte record, field widths read off the stores (dword, word, byte, byte). Names [inferred].
struct sAIRecord4 {
    unsigned int   m_a;   // +0x00
    unsigned short m_b;   // +0x04
    unsigned char  m_c;   // +0x06
    unsigned char  m_d;   // +0x07
    void Fn4b5fd0(unsigned int a, int b, int c, int d);   // 0x004b5fd0
};

void sAIRecord4::Fn4b5fd0(unsigned int a, int b, int c, int d)
{
    m_a = a;
    m_b = (unsigned short)b;
    m_c = (unsigned char)c;
    m_d = (unsigned char)d;
}

// -------------------------------------------------------------------------------------------------
// cAIQuad::MakeModel()  (OG 0x004b5a60, 0x4ac bytes; PS2 MakeModel__7cAIQuadFv @0x002C3620, 0x5a0)
//
// ORACLE NAME: LR2.MAP:16947 -- "002C3620 000005A0 .text  cAIQuad::MakeModel() (AI System.cpp)" -- an
// exact Class::Method string in the compiland that owns this TU, so the name is a DIRECT join.
//
// WHAT IT BUILDS: the EDITOR-ONLY debug model for the nav quad. The texture path is read straight out of
// the PE at 0x0054a20c -- "Game Data\\Editor Only\\Common\\Textures\\AI.tga" -- an Editor Only path, which
// is why this is a debug visualiser and not a game model. Four corner Vectors at +0x5c/+0x68/+0x74/+0x80
// are uploaded as a position+normal+uv stream and closed by a 12-index (4-triangle, two-sided) set.
//
// LAYOUT WITNESSES (every one read from the PC image; none guessed):
//   * [this+0x58] = the cModel this method fills. Its first dword becomes 0x314c444d, whose bytes are
//     4d 44 4c 31 = "MDL1" -- the model magic. +0x20 (detail count) becomes 1 and +0x08 takes the float
//     at 0x00535458, which reads 0x461c4000 = 10000.0 out of the PE; the PS2 twin stores
//     MAX_RADIUS__6cModel into that same slot, so the VALUE is oracle-attested (the spelling of our
//     extern is OURS -- see g_10000_535458 in src/data/PoolConstants.cpp).
//   * cModel+0x0c = a one-element cDetailLevel array (0x14/element, NO new[] cookie, so the element type
//     has a trivial destructor and MSVC runs the ctor through the array iterator 0x00401020).
//     cModel+0x0c -> cDetailLevel+0x10 = a one-element cRenderGroup array allocated as 0x40 = 0x3c object
//     + 4-byte new[] cookie, i.e. that element type DOES have a destructor -- the same pairing
//     src/models/Models.cpp documents for cDetailLevel::Delete. Both arrays are the engines own new[].
//   * cRenderGroup+0x00/+0x02 = primitive type and vertex count (both 4); +0x04 = material handle;
//     +0x0c = the object renderer slot +0x44 returns for (0xb, count, 1, 0); +0x10 = the index buffer
//     renderer slot +0x100 returns; +0x14 = flag word carrying a write cursor; +0x18 = the texture-stage
//     count, capped at FOUR, indexing the same max-4 array of EIGHT-byte records that this TU 0x004b5fd0
//     setter writes. The +0x44 "build the vertex/render buffer" and +0x100 "make a primitive (index)
//     buffer" slots are the same two slots src/models/Models.cpp cModelRenderGO already names.
//   * 0x00679bc4 / 0x00679c44 are the shared handles g_AIQuadMaterial / g_AIQuadTexture (PS2
//     MaterialIndex__7cAIQuad / BitMapNum__7cAIQuad). Both are 16-BIT: the OG stores AX from the loader
//     and reads them back with movsx.
//
// THE SHADE PROPS: the 0x1c-byte record handed to cRenderer::LoadMaterial 0x004be050 (NOT the
// 0x004c0770 cMaterialProps overload in Renderer.h) is a zero dword, a three-dword vector whose bits are
// all ones, then 0.8 / 0.2 / 0.0 (0x3f4ccccd / 0x3e4ccccd / 0). The PS2 twin builds the same seven dwords
// in the same order. HOW MSVC MATERIALISES the all-ones triple -- mov al,0ffh then four byte stores into
// a scratch dword, read back, three times over -- is toolchain output; the SOURCE reason for an
// all-ones vector is NOT proven, so it stays a TODO rather than being named as a colour or a sentinel.
//
// STATUS 2026-10-17 (queue impl-004b5a60-cAIQuad_MakeModel): SEMANTICS COMPLETE, NOT BLESSED. The body
// below compiles and is decoded instruction-by-instruction out of the PE, but it is NOT a byte-match yet
// and has NO golden: 380 OG instructions vs 321 ours, and the skeleton score (11.1 pct, measured IDENTICALLY
// on backend base AND backend sp5 with the rows pinned flags) is dominated by ONE cascade -- the frame here
// is 0x54/0x58 where the OG frames 0x6c, so every ebp-relative displacement differs. The control-flow spine
// is already 90.6 pct. Three leads for the next run: (1) the OG keeps props, vb and tri in DISJOINT frame
// slots (0x1c each, no reuse) where this spelling lets MSVC overlap them; (2) the OG materialises the
// all-ones shade-prop triple as mov al,0ffh plus four byte stores into a scratch dword, three times over --
// an idiom this spelling does not reproduce, and its SOURCE reason is still TODO; (3) the OG inlines the
// 0x18-byte index copy as rep movsd/rep movsb, which needs the memcpy intrinsic. UNFINISHED WORK, not a
// measured floor.
// EVERY gpRenderer READ BELOW IS KEPT AS THE OG HAS IT (four separate loads of 0x00549dfc). Do not hoist.
// The 1 that the OG holds in EDI from the detail-level write through the Fn44/Setup argument list, and
// zeroes at 0x004b5dd8, is written here as the literal 1 the source must have had.
// -------------------------------------------------------------------------------------------------

#include "ArrayConstruct.h"   // ArrayConstruct 0x00401020 -- the array-new element ctor iterator
#include <string.h>           // memcpy -- the 0x18-byte index copy the OG inlines as rep movsd/movsb

extern void *operator new[](unsigned int size);   // engine array op-new (aliases 0x004a4190)
extern const float g_10000_535458;                 // 0x00535458 = 10000.0f (bits 0x461c4000).
// The value+address spelling is this projects pool-constant convention; the ROLE is oracle-attested -- the
// PS2 twin stores MAX_RADIUS__6cModel into cModel+0x08 from this very slot.

// TU-LOCAL DECLARED-ONLY VIEWS. cDetailLevel and cRenderGroup are owned by src/models/Models.cpp, which
// defines them FILE-LOCALLY, so they cannot be included here; these are the same two shapes restated
// under AI-local names so the dup-type ratchet stays clean. Only the ctor/dtor matter -- every field
// access below is a raw byte offset -- but the destructor on cAIRenderGroup is load-bearing: it is what
// makes new[] lay down the 4-byte cookie the OG writes at block+0.
// 0x004a8ec0, the ledger-attested cDetailLevel::cDetailLevel, seen as a free __thiscall function so
// its address can be handed to the array iterator (VC6 cannot take the address of a ctor). The
// name is a TU-local VIEW of that attested address, not a new claim.
void cDetailLevelCtor(void *self);                  // 0x004a8ec0
struct cAIRenderGroup {  cAIRenderGroup(); ~cAIRenderGroup(); };       // ctor 0x004a8e70

// The 0x1c-byte shade-property record the 0x004be050 overload takes by const&.
struct sAIShadeProps {
    int   f00;                 // +0x00  zero
    int   f04, f08, f0c;       // +0x04  the three all-ones dwords (source reason TODO, see above)
    float f10, f14, f18;       // +0x10  0.8f, 0.2f, 0.0f
};
struct cRendererShadeMat {             // cRenderer view: the 0x004be050 overload ONLY
    int LoadMaterial(const sAIShadeProps &props, int flag);        // 0x004be050
};

// What renderer slot +0x44 hands back: the object whose slot +0x10 takes the vertex descriptor.
struct cAIVertexTarget {
    virtual void v00(); virtual void v01(); virtual void v02(); virtual void v03();
    void Fn10(void *vb, int flag);                                // slot 4  (+0x10)
};
// The index buffer renderer slot +0x100 hands back. Lock reports success as 1, Unlock takes two flags,
// and +0x14 is a WRITE CURSOR: read, copied into, then advanced by the copied length.
struct cAIIndexBuffer {
    virtual void v00();
    int  Lock(int a, int count, int b);                           // slot 1  (+0x04)
    void Unlock(int a, int b);                                    // slot 2  (+0x08)
};
// cRenderer vtable view -- ONLY the two slots this method reaches are named; the pads encode the offsets.
struct cRendererAIView {
    virtual void p00(); virtual void p01(); virtual void p02(); virtual void p03();
    virtual void p04(); virtual void p05(); virtual void p06(); virtual void p07();
    virtual void p08(); virtual void p09(); virtual void p10(); virtual void p11();
    virtual void p12(); virtual void p13(); virtual void p14(); virtual void p15();
    virtual void p16();
    cAIVertexTarget *Fn44(int fmt, unsigned short count, int uvCount, int flag);   // slot 17 -> +0x44
    virtual void p18(); virtual void p19(); virtual void p20(); virtual void p21();
    virtual void p22(); virtual void p23(); virtual void p24(); virtual void p25();
    virtual void p26(); virtual void p27(); virtual void p28(); virtual void p29();
    virtual void p30(); virtual void p31(); virtual void p32(); virtual void p33();
    virtual void p34(); virtual void p35(); virtual void p36(); virtual void p37();
    virtual void p38(); virtual void p39(); virtual void p40(); virtual void p41();
    virtual void p42(); virtual void p43(); virtual void p44(); virtual void p45();
    virtual void p46(); virtual void p47(); virtual void p48(); virtual void p49();
    virtual void p50(); virtual void p51(); virtual void p52(); virtual void p53();
    virtual void p54(); virtual void p55(); virtual void p56(); virtual void p57();
    virtual void p58(); virtual void p59(); virtual void p60(); virtual void p61();
    virtual void p62(); virtual void p63();
    cAIIndexBuffer *Fn100(int flag, int count);                   // slot 64 -> +0x100
};

// The OG re-navigates cModel -> detail[0] -> groups[0] before almost every access, and MSVC6 really does
// re-emit those three loads: a store through a pointer invalidates its cached memory values. Writing the
// chain out per statement (instead of caching it in locals) is what reproduces that instruction count, so
// the three macros below are load-bearing, not style. Offsets read from the image: cModel+0x0c is the
// detail array, cDetailLevel+0x10 is the group array.
#define AIQ_MODEL   (*(char **)(self + 0x58))
#define AIQ_DETAIL  (*(char **)(AIQ_MODEL + 0x0c))
#define AIQ_RG      (*(char **)(AIQ_DETAIL + 0x10))

void cAIQuad::MakeModel()
{
    char *self = (char *)this;

    sAIShadeProps props;
    props.f00 = 0;
    props.f04 = -1;
    props.f08 = -1;
    props.f0c = -1;
    props.f10 = 0.8f;
    props.f14 = 0.2f;
    props.f18 = 0.0f;
    g_AIQuadMaterial = (short)((cRendererShadeMat *)gpRenderer)->LoadMaterial(props, 1);
    g_AIQuadTexture = (short)gpRenderer->LoadTexture(
        "Game Data\\Editor Only\\Common\\Textures\\AI.tga", 0, -1, 1, 1);   // literal at 0x0054a20c

    *(int *)(AIQ_MODEL + 0x00) = 0x314c444d;           // "MDL1" (bytes 4d 44 4c 31)
    *(int *)(AIQ_MODEL + 0x20) = 1;                    // one detail level

    // The engine array-new for ONE cDetailLevel: 0x14 bytes with NO cookie, so the element type has a
    // trivial destructor and the ctor runs through the array iterator 0x00401020. Written out rather than
    // spelled new T[1] because VC6 routes the cookie-carrying form through its ??_H helper, which the OG
    // build plainly did not use (see the group allocation below for the cookie).
    char *detBlock = (char *)::operator new(0x14);
    if (detBlock != 0)
        ArrayConstruct(detBlock, 0x14, 1, (void (*)())cDetailLevelCtor);
    *(char **)(AIQ_MODEL + 0x0c) = detBlock;
    *(int *)(detBlock + 0x00) = 1;                     // cDetailLevel+0x00 -- field meaning TODO
    *(int *)(AIQ_DETAIL + 0x08) = 1;                   // cDetailLevel+0x08 -- the group count

    // ONE cRenderGroup, allocated as 0x40 = 0x3c object + 4-byte element-count, with the count written at
    // block+0 and the object constructed at block+4 -- the new[] cookie that src/models/Models.cpp
    // documents for this element type ("it HAS a destructor, so new[] left an element count in the
    // cookie at p-4"). Spelled by hand for the same reason as above.
    char *grpBlock = (char *)::operator new(0x40);
    cAIRenderGroup *groups;
    if (grpBlock != 0) {
        *(int *)grpBlock = 1;
        groups = (cAIRenderGroup *)(grpBlock + 4);
        new (groups) cAIRenderGroup();
    } else {
        groups = 0;
    }
    *(cAIRenderGroup **)(AIQ_DETAIL + 0x10) = groups;

    *(short *)(AIQ_RG + 0x04) = g_AIQuadMaterial;
    *(int *)(AIQ_RG + 0x14) = 0;                       // flags, with the texture cursor at +0x18
    *(short *)(AIQ_RG + 0x18) = 0;
    *(unsigned char *)(AIQ_RG + 0x1b) = 1;
    if (*(short *)(AIQ_RG + 0x18) < 4) {               // the max-FOUR texture-stage array
        int stage = *(short *)(AIQ_RG + 0x18);
        *(short *)(AIQ_RG + 0x18) = (short)(stage + 1);
        ((sAIRecord4 *)(AIQ_RG + 0x1c + stage * 8))->Fn4b5fd0(0, (int)g_AIQuadTexture, 0, 0);
        *(int *)(AIQ_RG + 0x14) |= 1;
    }
    *(short *)(AIQ_RG + 0x00) = 4;                     // ePrimitiveType
    *(short *)(AIQ_RG + 0x02) = 4;                     // vertex count
    *(void **)(AIQ_RG + 0x0c) = (void *)((cRendererAIView *)gpRenderer)->Fn44(
        0xb, *(unsigned short *)(AIQ_RG + 0x02), 1, 0);

    cSourceVertexBuffer vb;
    vb.Setup(0xb, 4, 1, 4);

    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    char *buf = (char *)ms->GetMemoryHigh((unsigned int)vb.field1a * (unsigned int)vb.size10,
                                          (char *)"cSourceVertexBuffer");   // literal at 0x0054a1f8
    short have = 1;

    Vector up(0.0f, 1.0f, 0.0f);                       // every corner is lit from straight above
    float uv[2];
    int stride = vb.size10;

    uv[0] = 0.0f;
    uv[1] = 0.0f;
    *(Vector *)(buf + vb.offset00)                = *(Vector *)(self + 0x5c);
    *(Vector *)(buf + vb.offset04)                = up;
    *(float *)(buf + vb.offset0c)                 = uv[0];
    *(float *)(buf + vb.offset0c + 4)             = uv[1];

    uv[0] = 1.0f;
    uv[1] = 0.0f;
    *(Vector *)(buf + stride + vb.offset00)       = *(Vector *)(self + 0x68);
    *(Vector *)(buf + stride + vb.offset04)       = up;
    *(float *)(buf + stride + vb.offset0c)        = uv[0];
    *(float *)(buf + stride + vb.offset0c + 4)    = uv[1];

    uv[0] = 1.0f;
    uv[1] = 1.0f;
    *(Vector *)(buf + stride * 2 + vb.offset00)   = *(Vector *)(self + 0x74);
    *(Vector *)(buf + stride * 2 + vb.offset04)   = up;
    *(float *)(buf + stride * 2 + vb.offset0c)    = uv[0];
    *(float *)(buf + stride * 2 + vb.offset0c + 4) = uv[1];

    uv[0] = 0.0f;
    uv[1] = 1.0f;
    *(Vector *)(buf + stride * 3 + vb.offset00)   = *(Vector *)(self + 0x80);
    *(Vector *)(buf + stride * 3 + vb.offset04)   = up;
    *(float *)(buf + stride * 3 + vb.offset0c)    = uv[0];
    *(float *)(buf + stride * 3 + vb.offset0c + 4) = uv[1];

    ((cAIVertexTarget *)*(void **)(AIQ_RG + 0x0c))->Fn10((void *)&vb, 0);

    *(float *)(AIQ_MODEL + 0x08) = g_10000_535458;   // 10000.0f; PS2 attests the role as cModel::MAX_RADIUS

    *(void **)(AIQ_RG + 0x10) = (void *)((cRendererAIView *)gpRenderer)->Fn100(
        0, (int)(*(unsigned short *)(AIQ_RG + 0x00)) * 3);

    cAIIndexBuffer *ib = (cAIIndexBuffer *)*(void **)(AIQ_RG + 0x10);
    if (ib->Lock(0, (int)(*(unsigned short *)(AIQ_RG + 0x00)) * 3, 1) == 1) {
        unsigned short tri[12];                        // four triangles, each winding both ways
        tri[0] = 0;  tri[1] = 1;  tri[2] = 2;
        tri[3] = 0;  tri[4] = 2;  tri[5] = 1;
        tri[6] = 0;  tri[7] = 2;  tri[8] = 3;
        tri[9] = 0;  tri[10] = 3; tri[11] = 2;
        int   len = 0x18;
        char *src = (char *)tri;
        char *dst = *(char **)((char *)ib + 0x14);     // the buffer write cursor
        memcpy(dst, src, len);
        *(int *)((char *)ib + 0x14) += 0x18;
        ib->Unlock(1, 1);
    }

    if (have != 0 && buf != 0)
        cMemorySystem::GetMemorySys()->FreeMemory(buf);
}

#undef AIQ_MODEL
#undef AIQ_DETAIL
#undef AIQ_RG


// cSourceVertexBuffer::Setup(unsigned int, int, int, int)  (OG 0x004b5f10, 0xb5; PS2
// Setup__19cSourceVertexBufferFUiiii 0x21be60) -- body-confirmed. Lay out one vertex format:
// reset the running offset, stash the two caller values, then for each selected component assign
// its offset and advance, rounding UP to `align` between components. The 16-byte alignment case
// is special: the colour component is placed at offset-4 (packed into the preceding slot) instead
// of consuming its own 4 bytes plus a round-up.
void cSourceVertexBuffer::Setup(unsigned int flags, int a, int uvCount, int align)
{
    unsigned int *p = (unsigned int *)this;
    p[4] = 0;
    *(unsigned short *)((char *)this + 0x1a) = (unsigned short)a;
    p[5] = uvCount;
    *(unsigned short *)((char *)this + 0x18) = (unsigned short)flags;
    if ((flags & 1) != 0) {
        p[0] = 0;
        p[4] = 0xc;
    }
    unsigned int mask = ~((unsigned int)align - 1);
    unsigned int off = (align + p[4] - 1) & mask;
    p[4] = off;
    if ((flags & 2) != 0) {
        p[1] = off;
        p[4] = off + 0xc;
    }
    off = (align + p[4] - 1) & mask;
    p[4] = off;
    if (align == 0x10) {
        if ((flags & 0x14) != 0)
            p[2] = off - 4;
    } else {
        if ((flags & 0x14) != 0) {
            p[2] = off;
            p[4] = off + 4;
        }
        off = (align + p[4] - 1) & mask;
        p[4] = off;
    }
    if ((flags & 8) != 0 && uvCount > 0) {
        p[3] = off;
        p[4] = off + uvCount * 8;
    }
    p[4] = (align + p[4] - 1) & mask;
}


// ---------------------------------------------------------------------------------------------
// cRegisterAISection::MakeGameObj(int, void*)  (OG 0x004b6d20, 0x38 bytes; PS2 cRegisterAISection::MakeGameObj
// @0x002c59a0) -- force the "needs physics" flag bit in the init block, then allocate a cAISection (0x1c8 = its
// GetObjectSize) and construct it; null on allocation failure.
// ANCHORED 2026-08-05 by the Tier B anchor sweep. Same shape as cRegisterThePits::MakeGameObj 0x00451c60
// (byte-matched), i.e. the sibling cRegisterAISupervisor/cRegisterKillSphereSupervisor template PLUS the
// flag-set preamble. NB the flag test is on the DWORD -- Ghidra renders it as a (byte) cast, but writing the
// byte form emits `mov al,[esi]; and al,4; cmp al,4` and does NOT match; the OG masks the dword and lets MSVC
// narrow only the compare to `cmp cl,4`.
void *cRegisterAISection::MakeGameObj(int version, void *initData)
{
    unsigned int *flags = (unsigned int *)initData;
    if ((*flags & 4) != 4)
        *flags = *flags | 4;
    cAISection *obj = (cAISection *)::operator new(0x1c8);
    if (obj != 0)
        return new (obj) cAISection(*(sInitAISection *)initData);
    return 0;
}

// cAISupervisor::AdvanceSection(cAISection*&, const Vector&, Vector&, int, int, cGeneralMobile*)
// (OG 0x004b6450, 0x29c; PS2 @0x2c4160) -- score every live link of *sec and advance to the best one.
//
// SIZE 0x29c CONFIRMED: `ret 0x18` at 0x004b66e6 (3 bytes), FOUR `90` bytes, next function at 0x004b66f0.
// **`ret 0x18` = SIX stack args**, which is what pins the six-parameter signature. FOUR separate `ret 0x18`
// sites (0x004b649f, 0x004b64dd, 0x004b663d, 0x004b66e9) -- multi-exit, so the first `ret` is not the end.
//
// *** THIS FUNCTION IS THE FXCH EXPERIMENT. The dot product below compiles in the OG to
// `fld y; fmul v.y; FXCH; fmul v.z; faddp; FXCH; fmul v.x; faddp` -- TWO `FXCH` permuting THREE live ST
// slots. FXCH is one of the three standing reject criteria and, like FLD STn before 15m, it has NEVER been
// put to a measurement. It is written out here to get that evidence either way. ***
//
// THREE esp REGIONS, not two: `[esp+0x28]` at 0x004b6453 is read after `sub esp,0x18` but BEFORE the three
// pushes, so it is arg4 (mode) there and arg1 after them; a FOURTH push (ebx) at 0x004b64fc shifts
// everything again for the loop body. Anchors verified in each region.
//
// The `mode == 0` arm negates the section vector's X AND Z ONLY (two `FCHS`, on the components loaded
// before and after y) -- it is (-x, +y, -z), NOT a whole-vector negation.
//
// The loop counter lives in arg6's stack slot, which is dead on this path -- the catalogued
// "a local can land outside the frame in a dead arg slot" (14q/14r).
void cAISupervisor::AdvanceSection(cAISection *&sec, const Vector &a, Vector &dir, int mode, int flag,
                                   cGeneralMobile *mobile)
{
    char *t = (char *)this;
    int  *links;
    int   n;
    int   i;

    // DECLARED AND ZEROED HERE, NOT AT ITS FIRST USE: the OG's prologue already has `mov [esp+20],0`
    // before the mode dispatch, alongside a spill of `this` to [esp+12].
    int   found = 0;

    (void)a;   // present in the attested signature; the PC body never reads it

    if (mode != 0) {
        links = (int *)((char *)sec + 0x60);
        n = 0;
        while (links[n] != 0) {
            n++;
            if (n >= 8)
                break;
        }
        if (n < 2) {
            sec = *(cAISection **)(t + links[0] * 4 + 0x58);
            return;
        }
    } else {
        links = (int *)((char *)sec + 0x80);
        n = 0;
        while (links[n] != 0) {
            n++;
            if (n >= 8)
                break;
        }
        if (n < 2) {
            sec = *(cAISection **)(t + links[0] * 4 + 0x58);
            return;
        }
    }

    // 8-float scratch pre-filled with -1.0f (the OG's `rep stosd` of 0xbf800000).
    float *score = (float *)(t + 0x868);
    for (i = 0; i < 8; i++)
        score[i] = -1.0f;

    if (mobile != 0) {
        void *obj = GetAIObject(mobile);
        if (obj != 0) {
            cAISection *target = *(cAISection **)((char *)obj + 0x68);
            for (i = 0; i < 8; i++) {
                if (links[i] != 0)
                    score[i] = (float)RecurseDistToSection(
                        *(cAISection **)(t + links[i] * 4 + 0x58), target, 0, 0);
            }
        }
    } else {
        for (i = 0; i < 8; i++) {
            if (links[i] != 0) {
                cAISection *s = *(cAISection **)(t + links[i] * 4 + 0x58);
                dir.Normalise();
                float x, y, z;
                if (mode != 0) {
                    x = *(float *)((char *)s + 0xb4);
                    y = *(float *)((char *)s + 0xb8);
                    z = *(float *)((char *)s + 0xbc);
                } else {
                    x = -*(float *)((char *)s + 0x1b0);
                    y =  *(float *)((char *)s + 0x1b4);
                    z = -*(float *)((char *)s + 0x1b8);
                }
                float d = y * dir.y + z * dir.z + x * dir.x;
                if (d < 0.0f)
                    d = 0.0f;
                d = 1.0f - d;
                if (d < 0.0f)
                    d = 0.0f;
                else if (d > 1.0f)
                    d = 1.0f;
                score[i] = d;
                if (*(short *)((char *)s + 0xa0) != 0 && found == 0) {
                    score[i] = 10000.0f;
                    found = links[i];
                }
            }
        }
        if (found != 0 && flag != 0) {
            sec = *(cAISection **)(t + found * 4 + 0x58);
            return;
        }
    }

    // Min-scan: entries below zero are dead slots and are skipped.
    float best = score[0];
    int   win  = links[0];
    for (i = 1; i < 8; i++) {
        if (score[i] >= 0.0f && best > score[i]) {
            win  = links[i];
            best = score[i];
        }
    }
    sec = *(cAISection **)(t + win * 4 + 0x58);
}

// One 36-byte record in the cAISection table copied from the init block. [TU-LOCAL INVENTED TYPE --
// only its SIZE is evidence: the OG copies 8 of them with `mov ecx,9; rep movsd` and `add 36`.]
struct sAISecRec { int w[9]; };

// cAISection::InitialiseObject()  (OG 0x004b56e0, 0x10c bytes) -- run the cObject base, copy the init
// block's fields and two tables into the section, then look the section's named object up through the
// layer mask and register with the supervisor.
//
// SIZE 0x10c RE-DERIVED 16u: the recorded 0x16b ran 0x5f bytes into the next function. The true
// terminator is a bare `c3` (zero args, matching the name) at 0x004b57eb, reached by an internal `jmp`
// over eleven bytes of INTERIOR alignment padding -- there is a second `ret` at 0x004b57cd, so the
// function has two exits.
//
// The outer loop's counter is SPILLED to [esp+0x10] because `rep movsd` consumes ecx. That is a
// consequence of the copy, not a source shape -- a plain `for` reproduces it.
void cAISection::InitialiseObject()
{
    ((cObject *)this)->InitialiseObject();          // 0x004a2f10

    char *tp = (char *)this;
    char *ip = *(char **)(tp + 0x44);

    *(int *)(tp + 0x5c)   = *(int *)(ip + 0x34);
    *(short *)(tp + 0xa0) = *(short *)(ip + 0x78);
    *(short *)(tp + 0xa2) = *(short *)(ip + 0x7a);
    *(int *)(tp + 0xa4)   = *(int *)(ip + 0x7c);

    int i;
    // Two parallel dword streams 28 bytes apart, copied together in one 8-iteration loop.
    for (i = 0; i < 8; i++) {
        *(int *)(tp + 0x60 + i * 4) = *(int *)(ip + 0x38 + i * 4);
        *(int *)(tp + 0x80 + i * 4) = *(int *)(ip + 0x58 + i * 4);
    }
    for (i = 0; i < 8; i++)
        *(sAISecRec *)(tp + 0xa8 + i * 36) = *(sAISecRec *)(ip + 0x80 + i * 36);

    if (cApplication::GetApp()->IsEditor() == 0) {
        unsigned char layer = (unsigned char)(*(unsigned int *)ip >> 5);
        // 16x MEASURED INERT: replacing this loop with an intrinsic `memset(&mask, 0, sizeof(mask))`
        // changed NOTHING (85.9%, 75 insns, same composition, same first divergence). This loop ALREADY
        // compiles to `mov ecx,8; lea edi; rep stosd` -- the zero-init was never the problem.
        cLayerMask mask;
        int k;
        for (k = 0; k < 8; k++)
            mask.bits[k] = 0;
        if (layer != 252) {
            mask.FlipLayer(layer);
            void *obj = KS_GetcObject(*(const String24 *)(ip + 0x1c), 1, &mask);
            *(void **)(tp + 0x58) = obj;
            ((cAISupervisor *)obj)->RegisterAISection(this);
        }
    }
}

// -------------------------------------------------------------------------------------------------
// cRegisterAISupervisor::cRegisterAISupervisor()  (OG 0x004b6c60, 0x1a bytes; `ret` at 0x004b6c79,
// then SIX 0x90 to the 16-aligned 0x004b6c80.)  The 0x1a registration idiom in the absolute-addressing
// encoding, the same shape as the banked cRegisterCar 0x004c77e0 and cRegisterWheel 0x004cd730:
//   push 0x0054a23c                          -- the string there READS "cAISupervisor"
//   mov  ecx,0x00679c28                      -- gRegisterAISupervisor, the global being constructed
//   call 0x004bd200                          -- cClassRegistration::cClassRegistration
//   mov  dword ptr [0x00679c28],0x00535e68   -- the REGISTRY's own vtable; no cAISupervisor vtable
//
// IDENTITY IS FROM THE DECODED OPERANDS, NOT FROM THE SCORE: four of the five instructions carry a
// masked reloc, so every member of this idiom byte-matches every other and the match score validates
// CODEGEN ONLY. The pushed string is what names the class.
//
// ATTRIBUTION TO THIS TU: the initialiser is SANDWICHED -- the nearest rowed function on BOTH sides
// belongs to src/ai/AISystem.cpp. That rule was validated against the 69 already-banked thunk-
// initialisers before being used here: sandwiched cases are 33/33 correct, where the plain
// "next rowed row" rule is only 21/36. The pushed string "cAISupervisor" corroborates it independently.
//
// ORACLE: LR2.MAP attests the class cRegisterAISupervisor (and MakeGameObj__21cRegisterAISupervisorFiPv
// / ConvertInitDataToNewFormat__21cRegisterAISupervisorFPvRUiiUi). The ctor itself has NO oracle address
// row -- the PS2 build inlines it -- so the name comes from the class, not from a symbol.
//
// NOT TU-LOCAL: AISystem.h ALREADY declares cRegisterAISupervisor (its MakeGameObj is banked), so the
// base + ctor were added THERE rather than re-defined here -- a second definition is a C2011, and the
// standing rule is to promote/extend the canonical struct, never to shadow it. AISystem.h has 6
// includers, so all of them are re-gated after this change.
extern int cRegisterAISupervisor_vt;              // 0x00535e68 -- slots NOT read

inline cRegisterAISupervisor::cRegisterAISupervisor()
    : cClassRegistration((char *)"cAISupervisor")
{
}

cRegisterAISupervisor gRegisterAISupervisor;      // 0x00679c28

// The other five registration objects of this TU. Same 0x1a idiom, one initialiser each, DEFINED IN THE
// OG'S ADDRESS ORDER (0x004b6c60 < 0x004b6d00 < 0x004b6d70 < 0x004b6dd0 < 0x004b6e80 < 0x004b6f50) so the
// `$E` thunks are numbered the way the image has them. Every operand below was decoded from the PE, not
// copied forward: the pushed string, the receiver (which is also the store destination), the shared base
// call 0x004bd200, and the registry vtable. The match score cannot confirm any of them -- 4 of the 5
// instructions are reloc operands -- so the strings are the identity evidence.
extern int cRegisterAISection_vt;                 // 0x00535e78
extern int cRegisterAIQuad_vt;                    // 0x00535e88
extern int cRegisterKillSphere_vt;                // 0x00535e98
extern int cRegisterKillBox_vt;                   // 0x00535efc
extern int cRegisterKillSphereSupervisor_vt;      // 0x00535f60

inline cRegisterAISection::cRegisterAISection()
    : cClassRegistration((char *)"cAISection")
{
}
cRegisterAISection gRegisterAISection;            // 0x00679c08   init 0x004b6d00

inline cRegisterAIQuad::cRegisterAIQuad()
    : cClassRegistration((char *)"cAIQuad")
{
}
cRegisterAIQuad gRegisterAIQuad;                  // 0x00679ba8   init 0x004b6d70

inline cRegisterKillSphere::cRegisterKillSphere()
    : cClassRegistration((char *)"cKillSphere")
{
}
cRegisterKillSphere gRegisterKillSphere;          // 0x00679bc8   init 0x004b6dd0

inline cRegisterKillBox::cRegisterKillBox()
    : cClassRegistration((char *)"cKillBox")
{
}
cRegisterKillBox gRegisterKillBox;                // 0x00679b88   init 0x004b6e80

inline cRegisterKillSphereSupervisor::cRegisterKillSphereSupervisor()
    : cClassRegistration((char *)"cKillSphereSupervisor")
{
}
cRegisterKillSphereSupervisor gRegisterKillSphereSupervisor;   // 0x00679be8   init 0x004b6f50
