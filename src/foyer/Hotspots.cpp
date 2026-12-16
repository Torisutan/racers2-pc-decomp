// Hotspots.cpp -- the cFoyerHotSpot translation unit (PC reconstruction).
// PS2 oracle compiland: Hotspots.cpp. Split out of FoyerCtor.cpp at t248: that file held 6 rows of
// *foyer.cpp* (0x0043a2a0..0x0043a3b0) and these 3 of *Hotspots.cpp* (0x0043c2f0..0x0043c330), a
// clean contiguous tail with a wide address gap between the two compilands. Audited BY ADDRESS.
// cFoyerManager and g_foyerManager are duplicated here from FoyerCtor.cpp because they are
// .cpp-LOCAL declarations, not header types -- separate TUs, so no C2011. Backend base /O2.

struct sInitFoyerManager;           // opaque init descriptor passed to the manager ctor
#include "Maths.h"   // Vector - spine type (was a local POD copy; the OG Vector has ctors)
#include "Object.h"                  // cObject spine base (0x58 bytes, polymorphic; ctor FUN_004a2e20)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "MathsConstants.h"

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

    void RegisterHotSpot(const struct cFoyerHotSpot *hs);     // FUN_0043a410 (def in Foyer.cpp)
    void UnregisterHotSpot(const struct cFoyerHotSpot *hs);   // FUN_0043a420
    void RegisterStartPos(const struct cFoyerStartPos *sp);   // FUN_0043a440
    void UnregisterStartPos(const struct cFoyerStartPos *sp); // FUN_0043a460
};

// The global foyer manager singleton (child objects self-register through it on Init/ShutDown).
// g_foyerManager: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// cFoyerHotSpot — a foyer hotspot trigger object; registers itself with the manager.
struct cFoyerHotSpot : cObject {
    float m_x;          // +0x58
    float m_y;          // +0x5c
    float m_z;          // +0x60
    float m_radiusSq;   // +0x64

    void InitialiseObject();    // FUN_0043c2f0 (override)
    void ShutDownObject();      // FUN_0043c310 (override)
    int  CheckObjectActivation(const Vector &p) const;  // FUN_0043c330
};

// cFoyerHotSpot::InitialiseObject()  (OG FUN_0043c2f0, 0x0043c2f0, 0x15 bytes)
// Base Init first, then register unconditionally (no null-guard on the manager here).
void cFoyerHotSpot::InitialiseObject()
{
    cObject::InitialiseObject();
    gTheGameManager.m_foyerMgr->RegisterHotSpot(this);
}

// cFoyerHotSpot::ShutDownObject()  (OG FUN_0043c310, 0x0043c310, 0x1c bytes)
// Unregister from the manager (if any), then chain the base ShutDown.
void cFoyerHotSpot::ShutDownObject()
{
    if (gTheGameManager.m_foyerMgr)
        gTheGameManager.m_foyerMgr->UnregisterHotSpot(this);
    cObject::ShutDownObject();
}

// cFoyerHotSpot::CheckObjectActivation(const Vector&) const  (OG FUN_0043c330, 0x0043c330, 0x69 bytes)
// True when the query point lies inside the hotspot's radius (squared-distance test).
// NEAR-MATCH FLOOR (98.6% skel / 100% CF, invariant base/sp5/rtm): behaviorally exact, off by ONE
// instruction — the OG keeps the summed distance in a live x87 spill slot (`fst [esp+N]`, non-popping)
// that our optimizer elides. LEVERS that got it here (banked): (1) copy the Vector& to a local first
// (`Vector v = p;`) so the members marshal integer-through-stack like the OG, and (2) flip the compare
// to `m_radiusSq > d2` so radiusSq is `fld`'d and the branch polarity (fcompp/jnz) matches. The lone
// residual is an x87 spill the source can't force. No golden (sub-100%).
int cFoyerHotSpot::CheckObjectActivation(const Vector &p) const
{
    Vector v = p;
    float dx = v.x - m_x;
    float dy = v.y - m_y;
    float dz = v.z - m_z;
    float d2 = dx * dx + dy * dy + dz * dz;
    if (m_radiusSq > d2)
        return 1;
    return 0;
}