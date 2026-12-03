// Force Objects.cpp - cContactForceController. PS2 twin Force Objects.cpp / cContactForceController. Anchored by GetObjectSize = `mov eax,0x665c; ret`
// (unique @0x004e6730, single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef FORCEOBJECTS_H
#define FORCEOBJECTS_H

#include "BaseForceObjects.h"   // cPassiveForceObject -- each record IS one (its +0x5c..+0x64 triple is
                              // cleared per contact, and SetupContactPoints is called on it)
#include "CollisionSystem.h"   // cCollisionInfo + cAtomPhysics

// One contact-force record (0xcc). The layout is confirmed by arithmetic: the array starts at +0x58 and
// holds 0x80 of them, and 0x58 + 0x80*0xcc == 0x6658 -- exactly the count field, with GetObjectSize
// returning 0x665c (count + 4).
struct cContactForceRecord : cPassiveForceObject {
    char  pad68[0xc0 - 0x68];
    float cx, cy, cz;      // +0xc0  the cCollisionInfo contact vector, copied verbatim
};                         // 0xcc

struct cContactForceController {
    char                 pad00[0x58];
    cContactForceRecord  m_records[0x80];   // +0x58 .. +0x6657
    int                  m_count;           // +0x6658  live record count (cap 0x80)

    int GetObjectSize();   // 0x004e6730 (PS2 cContactForceController::GetObjectSize) -- return 0x665c
    void ClearAll();       // 0x004fbe50  clear the active-contact count @+0x6658
    // 0x004fbe60 (PS2 AddContacts__23cContactForceControllerFP14cCollisionInfoi)
    void AddContacts(cCollisionInfo *info, int count);
    // 0x004e6740 (PS2 0x00213ac0) -- the MSVC ??_G scalar-deleting destructor. LAYOUT-NEUTRAL: this
    // class is NOT given a real C++ virtual destructor, because that would force it to derive from
    // cObject and would give cContactForceRecord a virtual dtor too -- a spine-layout change for one
    // TU. See the definition for what the OG's array loop actually is.
    void *ScalarDeletingDtor(char flags);
};

#endif // FORCEOBJECTS_H
