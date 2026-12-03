#ifndef LR2_INITCOBJECT_H
#define LR2_INITCOBJECT_H

// Split out of include/Object.h 27.11.2026 (cObject spine run) so the owner TU
// src/object/ObjectControl.cpp -- which keeps its own non-polymorphic cObject model and therefore cannot
// include Object.h -- can read the descriptor through real members instead of raw offsets.

#include "String24.h"   // sInitCObject embeds two of them

// sInitCObject -- the object-spawn descriptor, **DEFINED 2026-08-13 (tick 13p)**. It had been
// forward-declared here as "opaque" since this header was written; the type NAME came from the PS2 twin of
// cCheckPointSupervisor::InitialiseObject, which calls
// __ct__16cLapTimerManagerFP12sInitCObject(mem, &desc). 0x34 bytes: an int head then two String24s, which
// is exactly the `sub esp,0x64` frame of that function (24 + 24 for the two String24 temporaries, 0x34 for
// the descriptor itself).
//
// THE HEAD IS A PACKED cObjectControl VALUE, and the PC never builds it at runtime. The twin calls a
// SEVEN-argument ctor -- __ct__14cObjectControlFiiiiUciUciii(&head, a,b,c,d,e,f,g) -- which VC6
// CONSTANT-FOLDS to a single immediate store: args (0,0,0,0,0,0,0) give 0 here, and (1,0,0,0,0,0,0) give 2
// in cRaceManager::InitialiseObject 0x0040ba40. It is therefore modelled as a plain int rather than
// inventing a cObjectControl class whose field split is not attested. TODO if that ctor is ever needed
// out-of-line.
//
// The 3-argument ctor is what reproduces the OG's construction order: MSVC evaluates arguments
// RIGHT-TO-LEFT, so `owner`'s String24 temporary is built first and `name`'s second, then the member
// initialisers run in DECLARATION order (head, name, owner) -- matching the OG's
// two ctor calls, then the head store, then the two `rep movsd` copies in that order.
struct sInitCObject {
    int      ctl;    // +0x00  packed cObjectControl value (see above)
    String24 name;   // +0x04  the spawned object's name
    String24 owner;  // +0x1c  the owning/parent name
    sInitCObject(int c, const String24 &n, const String24 &o) : ctl(c), name(n), owner(o) {}
};

#endif // LR2_INITCOBJECT_H
