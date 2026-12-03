#ifndef LR2_BOULDERSPITTER_H
#define LR2_BOULDERSPITTER_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Boulder Spitter.cpp — cBoulderSpitter object-registry factory (PS2 twin Boulder Spitter.cpp / cRegisterBoulderSpitter). cRegisterBoulderSpitter::MakeGameObj
// correlated to the PS2 factory by unique object size 0xc4. Backend base.
#include "AwardDisplay.h"   // sModelTracker gModelTracker (0x579168) + DeleteModel (0x4a7a70)

struct sInitBoulderSpitter;
struct cBoulderSpitter {
    cBoulderSpitter(sInitBoulderSpitter &init);   // 0x46f740 [declared-only ctor; masked reloc]
    // 0x0046f7d0 (slot 4; PS2 InitialiseObject__15cBoulderSpitterFv 0x36c600) -- unless flagged out
    // (+0x8 bit 23), load the rock model into +0xc0 and, on a machine reporting fewer than 5 of whatever
    // cRenderer tracks at +0x4d0, scale the spawn rate at +0xb4 by 5/n. Then the cObject base init and
    // zero the two timers at +0xb8/+0xbc.
    void InitialiseObject();
    void ShutDownObject();       // 0x0046fa20 (slot 7): base teardown + delete cached model @+0xc0
};
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterBoulderSpitter derives from cClassRegistration: its file-scope initializer 0x0046fa60 runs the
// base ctor with the name "cBoulderSpitter" (@0x00547394) and then overwrites the base vtable with its own
// (0x00532c20). The registry object itself is gRegisterBoulderSpitter @0x00571c40.
struct cRegisterBoulderSpitter : cClassRegistration {
    cRegisterBoulderSpitter();                        // 0x0046fa60  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x46fa80  new(0xc4) + cBoulderSpitter ctor
};

#endif // LR2_BOULDERSPITTER_H