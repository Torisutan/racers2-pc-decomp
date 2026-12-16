// Actor Factory.cpp — cActorFactory. PS2 twin Actor Factory.cpp / cActorFactory. Backend base.

#include "ActorFactory.h"
#include "Bodyparts.h"   // cBodypartManager + gBodypartMgr (0x00554494)
#include "Maths.h"      // Vector -- the value type NewRocketRacer stages
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "MathsConstants.h"
#include "MiniFigConstants.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)

// cActorFactory::NewBerg()  (OG 0x0047bdf0, 0x4d; PS2 NewBerg__13cActorFactoryFv) -- lazily construct the Berg
// actor (@+0x20) on first request: new(0x2a4) + ctor(g_bergInit), run its slot-4 init, set flag 0x400000; then
// bump the refcount (+0x24) and return the actor.
cSkeleton *cActorFactory::NewBerg()
{
    if (m_berg == 0) {
        cSkeleton *obj = (cSkeleton *)::operator new(0x2a4);
        obj = obj != 0 ? new (obj) cSkeleton(g_bergInit) : 0;
        m_berg = obj;
        obj->InitialiseObject();   // InitialiseObject (vtable slot 4)
        unsigned int *pf = &m_berg->m_objControl;
        *pf |= 0x400000;
    }
    m_refCount++;
    return m_berg;
}

// Slot-0 (??_G scalar-deleting dtor) + slot-7 (ShutDownObject) view of a factory actor, for the teardown vcalls.
void cActorFactory::DeleteActor(int actorId)
{
    switch (actorId) {
    case 1:
        if (--m_sparkyRefs == 0) {
            m_sparky->ShutDownObject();   // ShutDownObject (vtable slot 7)
            delete m_sparky;
            m_sparky = 0;
        }
        return;
    case 4:
        if (--m_rocketRefs == 0) {
            m_rocketRacer->ShutDownObject();
            delete m_rocketRacer;
            m_rocketRacer = 0;
        }
        return;
    case 3:
        if (--m_alienQueenRefs == 0) {
            m_alienQueen->ShutDownObject();
            delete m_alienQueen;
            m_alienQueen = 0;
        }
        return;
    case 2:
        if (--m_bossRefs == 0) {
            m_bossMech->ShutDownObject();
            delete m_bossMech;
            m_bossMech = 0;
        }
        return;
    case 5:
        if (--m_refCount == 0) {
            m_berg->ShutDownObject();
            delete m_berg;
            m_berg = 0;
        }
        return;
    case 6:
        if (--m_sanisterRefs == 0) {
            m_sanister->ShutDownObject();
            delete m_sanister;
            m_sanister = 0;
        }
        return;
    }
}

// cActorFactory::NewBossMech()  (OG 0x0047b8f0, 0x65 bytes; PS2 0x00345320) — hand out the shared
// Boss-Mech actor, creating it on first use: allocate 0x2a4 bytes, construct it from the spawn descriptor
// @0x0056e2a0, set the "actor" flag bit 0x400000 @+0x8, run its slot-4 initialise, then set bit 1 of the
// same word if it is not already set. Either way bump the refcount @+0xc and return the actor.
// Body-confirmed vs PS2 0x345320 -- every flag offset shows the expected PS2->PC +4 layout shift
// (PS2 byte +6 bit 6 / byte +4 bit 1 == PC dword +8 bits 0x400000 / 0x2).
cSkeleton *cActorFactory::NewBossMech()
{
    if (m_bossMech == 0) {
        void *mem = operator_new_4a4190(0x2a4);
        cSkeleton *a;
        if (mem != 0)
            a = new (mem) cSkeleton(g_bossMechInit);
        else
            a = 0;
        m_bossMech = a;
        m_bossMech->m_objControl |= 0x400000;
        m_bossMech->InitialiseObject();   // InitialiseObject
        unsigned int *pf = &m_bossMech->m_objControl;
        unsigned int f = *pf;
        if ((f & 2) != 2)
            *pf = f | 2;
    }
    m_bossRefs = m_bossRefs + 1;
    return m_bossMech;
}

// The singleton's storage. cActorFactory as declared in the header is a plain layout struct with no
// constructor, but the OG plainly constructs this object (call 0x0047b5e0) and hands a destructor
// helper (0x0047b5d0) to atexit -- so the STORAGE type must have a non-trivial ctor AND dtor for VC6
// to emit the same once-flag scaffolding. Both are declared-only and TU-local, so nothing is added to
// cActorFactory itself and no header changes: the object is reached by cast, exactly as the OG does.
// The two members STAND FOR the real functions; the calls are reloc-masked, so nothing here asserts a
// link. What they stand for is read from the bytes:
//   0x0047b5e0 (0x28 bytes) zeroes [this+0x00]..[this+0x2c] with a single held zero -- exactly the six
//     {actor*, refcount} pairs DeleteActor above walks, so the object is 0x30 bytes, not 0x28. The
//     oracle NAMES it: cActorFactory::cActorFactory() (PS2 0x00344F00, 0x38 -- __ct__13cActorFactoryFv).
//   0x0047b5d0 is a BARE `ret` -- the compiler-emitted atexit helper, with an empty destructor already
//     folded into it. The oracle's cActorFactory::~cActorFactory() (PS2 0x00344EB0) has no separate PC
//     body here; do not read this address as that symbol.
struct cActorFactoryObj {
    char pad[0x30];
    cActorFactoryObj();    // stands for cActorFactory::cActorFactory(), OG 0x0047b5e0 [unrowed]
    ~cActorFactoryObj();   // stands for the empty atexit helper at 0x0047b5d0
};

// cActorFactory::Instance()  (OG 0x0047b590, 0x33 bytes; PS2 Instance__13cActorFactory 0x344e60) --
// the MSVC local-static singleton: test the once-flag byte @0x00572778, and on the first call set it,
// construct the object @0x00572748 and hand its destructor to atexit; then return its address either
// way. Bare `ret` and no `this` -- a static member, matching include/ActorFactory.h:30.
cActorFactory *cActorFactory::Instance()
{
    static cActorFactoryObj instance;
    return (cActorFactory *)&instance;
}

// --- TU-local view of the actor NewRocketRacer builds ---------------------------------------------
// The produced object is a cLegoMiniFig (0x198 = its own GetObjectSize, 0x0044f530), constructed by
// cLegoMiniFig::cLegoMiniFig(sInitLegoMiniFig&) @0x0044f450 -- both oracle-ATTESTED (LR2.MAP:5074/1237).
// We do NOT reuse include/Minifigs.h's cLegoMiniFig for this: it declares no virtuals, so it carries no
// vptr, and adding any would shift a spine struct shared by 5 TUs. Same reason NewBerg above uses the
// cBergActor placeholder-virtual view. Only the fields this function actually touches are modelled;
// the four NAMES are ours, the OFFSETS are measured off the retail stores (VTable slot 4 = cLegoMiniFig::
// InitialiseObject @0x0044ec50, per ps2-vtables.json cLegoMiniFig::__vt + slot 4).

// The three part-id lookups all search by the SAME character-name literal, which the retail image holds
// at 0x005421e0 ("rocket racer", LR2.MAP:20928 @1827 -- a .data local under NewRocketRacer, so /GF- put it
// in writable .data, not the .rdata pool).

// cActorFactory::NewRocketRacer()  (OG 0x0047bae0, 0x11e bytes; PS2 NewRocketRacer__13cActorFactoryFv
// @0x3454f0) -- hand out the shared Rocket-Racer actor, creating it on first use.
//
// The creation path does something NewBerg/NewBossMech do NOT: it first resolves the character's
// BODY-PART IDS through gBodypartMgr and writes them into the spawn descriptor, THEN constructs over the
// allocation. Three getters run in order (GetHeadID, GetTorsoID, GetLegsID) and their results land at
// descriptor +0x3c/+0x40/+0x44/+0x48 -- note the FIRST result is written TWICE (+0x3c and +0x40) before
// the second call runs, so +0x40 is a copy of the head id, not the torso id. The PS2 twin copies the same
// value twice, so that is source, not a scheduling artifact.
// Then: allocate 0x198, `mem != 0 ? new (mem) T(desc) : 0`, cache it in pair 3 (this+0x18), set the actor
// flag bit 0x400000 @+0x8 (flag FIRST, init second -- NewBossMech's order, not NewBerg's), zero the two
// position/orientation fields (the quaternion getting w=1.0f), run the slot-4 initialise, bump the
// refcount @+0x1c and return the actor's MODEL (actor+0x64) -- NOT the actor. PS2 agrees exactly:
// `*(int *)(*(int *)(param_1 + 0x18) + 100)`.
cSkeleton *cActorFactory::NewRocketRacer()
{
    if (m_rocketRacer == 0) {
        // The manager is loaded ONCE into a callee-saved register and reused as `this` for all three
        // calls (mov edi,[0x00554494] at 0x0047baf4), so the source must hold it in a local pointer.
        cBodypartManager *mgr = gTheGameManager.m_bodypartMgr;
        int partId;
        g_rocketRacerInit.head = mgr->GetHeadID((char *)"rocket racer", partId);
        g_rocketRacerInit.face = g_rocketRacerInit.head;
        g_rocketRacerInit.torso = mgr->GetTorsoID((char *)"rocket racer", partId);
        g_rocketRacerInit.legs = mgr->GetLegsID((char *)"rocket racer");

        void *mem = operator_new_4a4190(0x198);
        cLegoMiniFig *a;
        if (mem != 0)
            a = new (mem) cLegoMiniFig(g_rocketRacerInit);
        else
            a = 0;
        m_rocketRacer = a;

        a->m_objControl |= 0x400000;
        Vector zero(0.0f, 0.0f, 0.0f);
        Quaternion id;
        id.x = zero.x; id.y = zero.y; id.z = zero.z; id.w = 1.0f;
        Vector *pv = &m_rocketRacer->startPos;
        Quaternion *pq = &m_rocketRacer->startOrient;
        *pq = id;
        *pv = zero;
        m_rocketRacer->InitialiseObject();   // InitialiseObject
    }
    m_rocketRefs = m_rocketRefs + 1;
    return m_rocketRacer->skeleton;
}

// --- Sparky: the pair-1 twin of NewRocketRacer -------------------------------------------------------
// The InitSparky spawn descriptor. LR2.MAP attests `.bss 0048B8D0 InitSparky (Actor Factory.cpp)` size 0x64
// for the PS2 twin; the PC twin is 0x00572780, proven by the ctor call itself (`push 0x00572780`
// @0x0047b83d feeding cLegoMiniFig::cLegoMiniFig(sInitLegoMiniFig&) @0x0044f450). .bss is unreadable at
// load, so this is an EXTERN with no values claimed. Declared (with g_rocketRacerInit) in include/ActorFactory.h;
// the part ids go through the named sInitLegoMiniFig fields (include/Minifigs.h).

// PAIR 1 of the factory (actor @this+0x00, refcount @this+0x04) -- the same pair DeleteActor `case 0`
// walks (ActorFactory.cpp:51). The header leaves +0x00..+0x07 as pad00[0x08] because the oracle attests
// the METHODS and never the field spelling, so this TU addresses the pair by measured offset instead of
// editing a shared spine struct.

// cActorFactory::NewSparky()  (OG 0x0047b7d0, 0x118 bytes; PS2 NewSparky__13cActorFactoryFv @0x345200,
// LR2.MAP:18706 size 0x120) -- hand out the shared Sparky actor, creating it on first use.
//
// Structurally the Rocket-Racer twin, so the same three bodypart lookups run first, all by the SAME
// character name ("sparky", retail 0x005420c4), and their results go into the InitSparky descriptor at
// +0x3c/+0x40/+0x44/+0x48. THE DOUBLE STORE IS THE HEAD RESULT, not the torso result: GetHeadID's EAX is
// written to +0x3c @0x0047b7fd AND again to +0x40 @0x0047b80a with NO intervening call (so the second
// store is a register copy, not a re-load), +0x44 gets the TORSO id and +0x48 the LEGS id. PS2 agrees
// exactly (`uRam0048b90c = GetHeadID(...); uRam0048b910 = uRam0048b90c;`), so it is source, not scheduling.
// The out-param `partId` is handed to BOTH 2-arg getters and never read here.
// Then: allocate 0x198, `mem != 0 ? new (mem) T(desc) : 0`, cache into pair 1, set the actor flag bit
// 0x400000 @+0x8 (flag FIRST, init second), zero the position and build the identity quaternion (w=1.0f)
// -- MSVC6 INTERLEAVES the two value-type stores quat.x, vec.x, quat.y, vec.y, quat.z, vec.z, quat.w --
// run the slot-4 initialise, bump the refcount @+0x04 and return the actor's MODEL (actor+0x64).
// The constructed pointer is re-read from the member three times after the cache store (@0x0047b861,
// 0x0047b8cd, 0x0047b8da): PS2 re-reads too, so the member -- not the local -- must be the operand.
cSkeleton *cActorFactory::NewSparky()
{
    if (m_sparky == 0) {
        cBodypartManager *mgr = gTheGameManager.m_bodypartMgr;
        int partId;
        int headId = mgr->GetHeadID((char *)"sparky", partId);
        g_sparkyInit.head = headId;
        g_sparkyInit.face = headId;
        g_sparkyInit.torso = mgr->GetTorsoID((char *)"sparky", partId);
        g_sparkyInit.legs = mgr->GetLegsID((char *)"sparky");

        void *mem = operator_new_4a4190(0x198);
        cLegoMiniFig *a;
        if (mem != 0)
            a = new (mem) cLegoMiniFig(g_sparkyInit);
        else
            a = 0;
        m_sparky = a;

        a->m_objControl |= 0x400000;
        Vector zero(0.0f, 0.0f, 0.0f);
        Quaternion id;
        id.x = zero.x; id.y = zero.y; id.z = zero.z; id.w = 1.0f;
        Vector *pv = &m_sparky->startPos;
        Quaternion *pq = &m_sparky->startOrient;
        *pq = id;
        *pv = zero;
        m_sparky->InitialiseObject();   // InitialiseObject
    }
    m_sparkyRefs = m_sparkyRefs + 1;
    return m_sparky->skeleton;
}
