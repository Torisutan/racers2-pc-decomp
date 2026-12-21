// foyer.cpp — cFoyerManager ctor/dtor cluster (PC reconstruction).
// Isolated from the flat-struct hub TU (Foyer.cpp) because these need the REAL polymorphic
// cObject-derived layout: the ctor inlines the cObject base ctor + resets the derived vtable @0x530e54
// and zero-fills the hotspot/startpos/jump-point arrays; the dtor tail-calls the base dtor. Modeling
// the class as `cFoyerManager : cObject` here keeps the flat-struct hub goldens untouched (same .obj,
// audited BY ADDRESS — no address overlap with Foyer.cpp). Backend base /O2.
// Mirrors src/npctext/NPCTextCtor.cpp (same cObject base: ctor FUN_004a2e20, dtor FUN_004a2ed0).

struct sInitFoyerManager;           // opaque init descriptor passed to the manager ctor
#include "Maths.h"   // Vector - spine type (was a local POD copy; the OG Vector has ctors)

extern "C" void *memset(void *dst, int c, unsigned int n);

#include "Object.h"                  // cObject spine base (0x58 bytes, polymorphic; ctor FUN_004a2e20)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// cFoyerManager — front-end hub, cObject-derived. Own fields begin at 0x58.
struct cFoyerManager : cObject {
    int    m_state;             // +0x58
    int    m_stateParam;        // +0x5c
    int    field60;             // +0x60
    int    field64;             // +0x64
    void  *m_hotSpots[13];      // +0x68
    void  *m_startPos[13];      // +0x9c
    int    m_targetX;           // +0xd0
    int    m_targetY;           // +0xd4
    int    m_targetZ;           // +0xd8
    int    m_hasTarget;         // +0xdc
    int    m_targetWorld;       // +0xe0
    int    fielde4;             // +0xe4
    int    fielde8;             // +0xe8
    int    m_jumpScripts[25];   // +0xec
    int    field150;            // +0x150
    int    field154;            // +0x154

    cFoyerManager(sInitFoyerManager *init);   // FUN_0043a2f0
    virtual ~cFoyerManager();                 // FUN_0043a3b0 (override -> own vtable @0x530e54)
    void InitialiseObject();                  // FUN_0043a3c0 (vtable slot 4; tail-calls the base)

    void RegisterHotSpot(const struct cFoyerHotSpot *hs);     // FUN_0043a410 (def in Foyer.cpp)
    void UnregisterHotSpot(const struct cFoyerHotSpot *hs);   // FUN_0043a420
    void RegisterStartPos(const struct cFoyerStartPos *sp);   // FUN_0043a440
    void UnregisterStartPos(const struct cFoyerStartPos *sp); // FUN_0043a460
};

// The global foyer manager singleton (child objects self-register through it on Init/ShutDown).
// g_foyerManager: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// cFoyerStartPos — a foyer start-position marker object; registers itself with the manager.
struct cFoyerStartPos : cObject {
    int  GetObjectSize();       // FUN_0043a2a0 (PS2 cFoyerStartPos::GetObjectSize) -- return 0x78
    void InitialiseObject();    // FUN_0043a2b0 (override)
    void ShutDownObject();      // FUN_0043a2d0 (override)
};

// cFoyerManager::cFoyerManager(sInitFoyerManager*)  (OG FUN_0043a2f0, 0x0043a2f0, 0x9d bytes)
// Construct with object type tag 9, seed the state fields, then zero the three child-object arrays.
// **THE FLOOR NOTE HERE WAS STALE AND ITS DIAGNOSIS IS DEAD (tick 20x).** It read: "FUNCTIONAL FLOOR
// (~74.7%, INVARIANT across base/sp5/rtm; pack worse): identical residual to the cNPCTextManager ctor --
// the OG push-allocates the by-value cObjectType arg slot while our toolchain reserves a frame local ...
// Not source-steerable." (1) The eObjType-byval half died at tick 20d (declared-only copy ctor) and the
// MEASURED baseline is 85.7%, not 74.7%. (2) The cNPCTextManager ctor it points at reached BYTE-IDENTICAL
// in 20w by moving its field stores into the mem-initializer list, so the two are no longer the same case.
// The thirteen scalar stores are now in the init list here too (they precede the vptr store in the OG, and
// declaration order already matches the OG's ascending-offset store order); the three arrays are cleared by counted
// loops in the body (PS2 0x294a70), after the vptr store.
// **REMAINING RESIDUAL, 92.9%:** the OG emits `mov [esi+0x58],9` and `mov [esi+0x5c],9` immediately after
// the base-ctor call, but VC6 sinks both IMMEDIATE stores past the edi-register stores and the first
// `lea edi,[esi+0x68]`. Same mechanism as cWeaponShockwave 0x00489ae0 (tick 20v) -- VC6 clusters the
// register stores and sinks intervening immediates -- and there, reordering the source made it WORSE.
cFoyerManager::cFoyerManager(sInitFoyerManager *init)
    : cObject(9, (sInitCObject *)init, 0)
    , m_state(9)
    , m_stateParam(9)
    , field60(-1)
    , field64(0)
    , m_targetX(0)
    , m_targetY(0)
    , m_targetZ(0)
    , m_hasTarget(0)
    , m_targetWorld(-1)
    , fielde4(0)
    , fielde8(0)
    , field150(0)
    , field154(-1)
{
    int i;
    for (i = 0; i < 13; i++)
        m_hotSpots[i] = 0;
    for (i = 0; i < 13; i++)
        m_startPos[i] = 0;
    for (i = 0; i < 25; i++)
        m_jumpScripts[i] = 0;
}

// cFoyerManager::~cFoyerManager()  (OG FUN_0043a3b0, 0x0043a3b0, 0x0b bytes)
// Trivial: reset the vtable and tail-call the base destructor.
cFoyerManager::~cFoyerManager()
{
}

// cFoyerStartPos::GetObjectSize()  (OG FUN_0043a2a0, 0x0043a2a0, 0x06 bytes) -- object size 0x78.
// ICF/COMDAT-folded body: cCarBrickManager (Lego Car Bricks.cpp) emits the identical `mov eax,0x78;ret`
// and folds onto this PC address; the linker kept THIS (foyer.cpp) copy -- the fold body sits directly
// above cFoyerStartPos::InitialiseObject/ShutDownObject at 0x0043a2b0/0x0043a2d0. cCarBrickManager alias.
int cFoyerStartPos::GetObjectSize()
{
    return 0x78;
}

// cFoyerStartPos::InitialiseObject()  (OG FUN_0043a2b0, 0x0043a2b0, 0x1c bytes)
// Register this start-pos with the manager (if any), then chain the base Init.
void cFoyerStartPos::InitialiseObject()
{
    if (gTheGameManager.m_foyerMgr)
        gTheGameManager.m_foyerMgr->RegisterStartPos(this);
    cObject::InitialiseObject();
}

// cFoyerStartPos::ShutDownObject()  (OG FUN_0043a2d0, 0x0043a2d0, 0x1c bytes)
// Unregister from the manager (if any), then chain the base ShutDown.
void cFoyerStartPos::ShutDownObject()
{
    if (gTheGameManager.m_foyerMgr)
        gTheGameManager.m_foyerMgr->UnregisterStartPos(this);
    cObject::ShutDownObject();
}

// cFoyerManager::InitialiseObject()  (OG FUN_0043a3c0, 0x0043a3c0, 0x05 bytes: a single
// `e9 4b 8b 06 00` = JMP 0x004a2f10, then eleven `90`; PS2 foyer.cpp 0x00294C90, size 0x8)
// An override that does nothing but chain the base -- VC6 turns the tail call into a bare JMP.
//
// **FOUND BY WALKING THE VTABLE, NOT BY GAP-MAPPING.** cFoyerManager's vtable is 0x00530e54 (stored by
// both the ctor at 0x0043a364 and the dtor at 0x0043a3b0) and its SLOT 4 -- the cObject
// InitialiseObject slot -- holds 0x0043a3c0. gap_map had reported this address only as part of a
// 21-byte "hole" after the destructor, which is the documented trap: a small gap can be a real function.
//
// **ITS PS2 SIZE OF 0x8 DOES NOT MEAN "EMPTY STUB", AND THAT CORRECTS A RULE THIS PROJECT WROTE AT
// t328.** On MIPS an empty body is `jr ra; nop` = 8 bytes, but a tail call is `j target; nop` = 8 bytes
// too, and a constant return is `jr ra; li v0,K` = 8 bytes as well. **PS2 size 0x8 only implies EMPTY
// when the function returns void AND has no callee** -- otherwise read the PC body before concluding
// anything was inlined away.
void cFoyerManager::InitialiseObject()
{
    cObject::InitialiseObject();
}
