// Hotspots.cpp -- the cFoyerHotSpot translation unit (PC reconstruction).
// PS2 oracle compiland: Hotspots.cpp. Split out of FoyerCtor.cpp at t248: that file held 6 rows of
// *foyer.cpp* (0x0043a2a0..0x0043a3b0) and these 3 of *Hotspots.cpp* (0x0043c2f0..0x0043c330), a
// clean contiguous tail with a wide address gap between the two compilands. Audited BY ADDRESS.
// The foyer types come from include/Foyer.h (the TU-local cFoyerManager/cFoyerHotSpot copies were retired
// 18.12.2026). Backend base /O2.

struct sInitFoyerManager;           // opaque init descriptor passed to the manager ctor
#include "Maths.h"   // Vector - spine type (was a local POD copy; the OG Vector has ctors)
#include "Object.h"                  // cObject spine base (0x58 bytes, polymorphic; ctor FUN_004a2e20)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "MathsConstants.h"
#include "Foyer.h"   // cFoyerManager, cPositionalObj, cFoyerHotSpot (the shared foyer models; the TU-local copies were retired 18.12.2026)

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
    float dx = v.x - m_position.x;
    float dy = v.y - m_position.y;
    float dz = v.z - m_position.z;
    float d2 = dx * dx + dy * dy + dz * dz;
    if (m_radiusSq > d2)
        return 1;
    return 0;
}

// cRegisterFoyerHotSpot -- the object-registry factory for cFoyerHotSpot (LR2.MAP MakeGameObj__21cRegisterFoyerHotSpotFiPv,
// Hotspots.cpp). TU-local like the other registration classes.
struct cRegisterFoyerHotSpot : cClassRegistration {
    cRegisterFoyerHotSpot() : cClassRegistration((char *)"cFoyerHotSpot") {}
    void *MakeGameObj(int version, void *initData);   // 0x0043c280 (PS2 0x002964b0)
};

// The registration object; its inline ctor is the load-time initializer 0x0043c260. Name [inferred].
cRegisterFoyerHotSpot gRegisterFoyerHotSpot;   // 0x0056cc08

// cRegisterFoyerHotSpot::MakeGameObj(int,void*)  (OG 0x0043c280, 0x6c bytes, ret 8; PS2 0x002964b0) -- allocate
// 0x6c and run the inline cPositionalObj -> cFoyerHotSpot ctor chain.
void *cRegisterFoyerHotSpot::MakeGameObj(int version, void *initData)
{
    return new cFoyerHotSpot((sInitFoyerHotSpot *)initData);
}