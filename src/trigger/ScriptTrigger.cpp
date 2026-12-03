// Script Trigger.cpp — cScriptTrigger object-registry factory. PS2 twin Script Trigger.cpp. Backend base.

#include "ScriptTrigger.h"
#include "EventList.h"             // cEventList::Activate + the on-enter list's +0xad8 continuation-script id
#include "ScriptTriggerManager.h"  // cTriggerManager::Instance() + the current racer @manager+0x5c

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// The story-manager singleton @0x554484 (same object g_storyMgr points at, viewed here for its continuation-
// script query). Local declared-only view — masked reloc.
struct cTriggerStoryMgr { int PlayStoryContinuationScript(int script); };   // 0x004119b0
// 0x00554484 is ONE object; the `((cTriggerStoryMgr *)g_storyMgr)` view is kept as a CAST (a cast-only view adds no symbol).
#include "RaceControl.h"   // g_storyMgr @0x00554484

// cEventList::Create(sFileName&)  (OG 0x0047f820) -- STATIC on PS2 (the twin passes no `this`), so declared
// as a free function here exactly as src/foyer/Foyer.cpp does; that is what emits the OG's bare `call` with
// one pushed argument and an `add esp,4`.
struct sFileName;
extern int EventListCreate(sFileName &name);     // 0x0047f820

#define TF (*(unsigned int *)((char *)this + 8))   // the cObject flags word this function rewrites

// cScriptTrigger::InitialiseObject()  (OG 0x0047e9d0, 0xa1 bytes; PS2 0x2d6070, vtable slot 4) -- unless the
// object is flagged out (+0x8 bit 23), create the on-enter event list from the name at +0x68 (handle to
// +0xe8) and the fallback list from the name at +0xec (handle to +0x16c), clearing +0x178 when the on-enter
// list has no valid trigger object. Then the cObject base init, then three bitfield updates on +0x8.
//
// SIZE 0xa1 RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x0047ea70, fifteen `90` bytes, next function
// ShutDownObject at the 16-byte-aligned 0x0047ea80.
//
// THE FLAGS WORD IS RE-READ THREE TIMES, once per bitfield statement (`mov eax,[esi+8]` appears three
// times, plus the opening `test dword [esi+8],0x800000` straight from memory). It is deliberately NOT
// cached in a local -- each statement reads it fresh, exactly as the OG does.
//
// PS2/PC OFFSET MAP for the bitfields: the twin works on BYTES +4..+7, which are the PC's DWORD at +8.
// So PS2 byte+4 bit1/bit2/bit3 are 0x2 / 0x4 / 0x8 here, and PS2 byte+7 bit1 is bit 25 = 0x2000000.
// That last one is worth stating because a byte-offset reading would have put it in the wrong place.
//
// THE SECOND TEST IN THE bit-3 BLOCK IS REDUNDANT AND THAT IS FAITHFUL: after clearing bit 3 the OG tests
// it again (`and al,0xf7` / `test al,8` / `jnz`), a branch that can never be taken. The twin has the same
// re-test, so it is in the source, not an artefact -- writing the obvious `if (f & 8) { f &= ~8; f |= ...; }`
// would drop an instruction.
void cScriptTrigger::InitialiseObject()
{
    if ((TF & 0x800000) == 0) {
        cEventList *lst = (cEventList *)EventListCreate(*(sFileName *)((char *)this + 0x68));
        *(cEventList **)((char *)this + 0xe8) = lst;
        if (lst->HasValidTriggerObject() == 0)
            *(int *)((char *)this + 0x178) = 0;
        *(int *)((char *)this + 0x16c) = EventListCreate(*(sFileName *)((char *)this + 0xec));
    }
    ((cObject *)this)->InitialiseObject();          // cObject::InitialiseObject 0x004a2f10
    if ((TF & 2) != 2)
        TF = (TF & 0xfffffffd) | 2;
    if ((TF & 8) != 0) {
        TF = TF & 0xfffffff7;
        if ((TF & 8) == 0)
            TF = TF | 0x2000000;
    }
    {
        int b = (*(int *)((char *)this + 0x178) == 0);
        if ((int)((TF >> 2) & 1) != b)
            TF = (TF & 0xfffffffb) | ((b & 1) << 2);
    }
}

// cScriptTrigger::Activate()  (OG 0x0047ec70, 0xaf bytes; PS2 0x2d6420) — fire the trigger. Read the on-enter
// event list's continuation-script id (@list+0xad8): if there is none (0), OR the story manager confirms the
// continuation should play, activate the on-enter list (@+0xe8); otherwise activate the fallback list (@+0x16c)
// when present. Record the activated list @+0x170 and set the fired flag @+0x174. Body-confirmed == PS2.
void cScriptTrigger::Activate()
{
    cTriggerStoryMgr *sm = ((cTriggerStoryMgr *)g_storyMgr);
    int cond = *(int *)(*(char **)((char *)this + 0xe8) + 0xad8);
    cLegoRacer *racer = *(cLegoRacer **)((char *)cTriggerManager::Instance() + 0x5c);
    if (cond != 0) {
        if (sm->PlayStoryContinuationScript(cond) != 0) {
            (*(cEventList **)((char *)this + 0xe8))->Activate(racer, 1);
            *(int *)((char *)this + 0x174) = 1;
            *(void **)((char *)this + 0x170) = *(void **)((char *)this + 0xe8);
            return;
        }
        if (*(cEventList **)((char *)this + 0x16c) != 0) {
            (*(cEventList **)((char *)this + 0x16c))->Activate(racer, 1);
            *(int *)((char *)this + 0x174) = 1;
            *(void **)((char *)this + 0x170) = *(void **)((char *)this + 0x16c);
            return;
        }
    } else {
        (*(cEventList **)((char *)this + 0xe8))->Activate(racer, 1);
        *(int *)((char *)this + 0x174) = 1;
        *(void **)((char *)this + 0x170) = *(void **)((char *)this + 0xe8);
    }
}

// cRegisterScriptTrigger::MakeGameObj(int, void*)  (OG 0x47ee00, 0x25 bytes) — allocate a cScriptTrigger (0x188) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterScriptTrigger::MakeGameObj by unique object size 0x188.
void *cRegisterScriptTrigger::MakeGameObj(int version, void *initData)
{
    cScriptTrigger *obj = (cScriptTrigger *)::operator new(0x188);
    if (obj != 0)
        return new (obj) cScriptTrigger(*(sInitScriptTrigger *)initData);
    return 0;
}
// cScriptTrigger::ShutDownObject()  (OG 0x0047ea80, 0x22 bytes; slot 7; PS2 0x002d61a0) — run the cObject
// base teardown, then destroy the trigger's two named event-lists (sFileName buffers @+0xec and @+0x68) by
// unregistering each from the global event-list registry via the static cEventList::Destroy.
void cScriptTrigger::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    cEventList_Destroy((char *)this + 0xec);
    cEventList_Destroy((char *)this + 0x68);
}

#include "Renderer.h"   // cRenderer spine + gpRenderer (0x00549dfc) + GetZOrder(const Vector*) 0x004bdf00
#include "Maths.h"      // Vector

extern cRenderer *gpRenderer;      // 0x00549dfc
extern float g_three_53325c;       // 0x0053325c  (= 3.0f) marker height offset

// The trigger object reached through cEventList::GetTriggerObject()->+0x54: slot 5 returns its world
// position. Placeholder-virtual view (PS2 calls slot +0x1c, PC +0x14 -- the documented PS2 = PC + 2 shift).
struct cTrigObjPosV {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}
    virtual Vector *GetWorldPos();     // slot 5 (+0x14)
};

// The renderer's draw-list sub-object at gpRenderer+0x80; slot 0 submits one object with a depth key.
// (PS2 reaches it at +0x7c and calls slot +8 -- the same 2-slot shift.)
struct cRenderListV {
    virtual void Submit(int kind, int flags, void *obj, int zorder);   // slot 0 (+0x00)
};

// cScriptTrigger::Render()  (OG 0x0047ed20, 0xae bytes; PS2 Render__14cScriptTriggerFv 0x2d64f0) -- draw the
// trigger's debug marker: bail unless the marker object exists (+0x17c) and the manager's flag bits 3 and 4
// are both clear; otherwise take the trigger object's world position, raise y by 3.0f, copy it into the
// manager's marker object (+0x7c) at +0x10, and submit that object to the renderer's draw list keyed by
// cRenderer::GetZOrder.
//
// *** SIZE CORRECTED: THE ROW SAID 0xda; IT IS 0xae. *** `ret` at 0x0047edcd, two `90` bytes, then an
// incremental-link thunk `jmp 0x0047ede0` at 0x0047edd0. The recorded 0xda ran past that thunk AND over the
// whole next function (0x0047ede0..0x0047edf9). Size = 0x0047edce - 0x0047ed20.
//
// NOT an IsSphereInside reject: there is no biased-pointer loop over gCurrentCamera+0x270 -- no loop at all.
// The `sub esp,0xc` frame is exactly the one Vector local.
//
// gpRenderer is RE-READ for the second call (the OG loads [0x00549dfc] twice) and the manager singleton is
// RE-FETCHED via Instance() rather than cached across the vcall -- neither is hoisted.
void cScriptTrigger::Render()
{
    if (*(int *)((char *)this + 0x17c) == 0)
        return;

    // The OG MATERIALISES the +8 flag address (`add eax,8; mov eax,[eax]`) rather than folding it.
    unsigned int *pf = (unsigned int *)((char *)cTriggerManager::Instance() + 8);
    unsigned int f = *pf;
    if (((f & 8) | ((f >> 1) & 8)) != 0)
        return;

    unsigned int trig = ((cEventList *)*(void **)((char *)this + 0xe8))->GetTriggerObject();
    Vector *src = ((cTrigObjPosV *)*(void **)(trig + 0x54))->GetWorldPos();

    Vector v;
    // Order MEASURED: `v.y += c` must come AFTER the z copy in the source even though the OG's `fadd`
    // schedules between the y store and the z load -- moving it up in the source drops 98.1% -> 73.6%
    // and loses two instructions. VC6 hoists the `fld` and sinks the `fstp` on its own.
    v.x = src->x;
    v.y = src->y;
    v.z = src->z;
    v.y += g_three_53325c;

    void *marker = *(void **)((char *)cTriggerManager::Instance() + 0x7c);
    *(Vector *)((char *)marker + 0x10) = v;

    int z = gpRenderer->GetZOrder(&v);
    ((cRenderListV *)*(void **)((char *)gpRenderer + 0x80))->Submit(2, 0, marker, z);
}
