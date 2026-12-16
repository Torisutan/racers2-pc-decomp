// EnsureObjectsLinked.cpp -- ForceGameObjectLinking(). PS2 twin: Ensure Objects Linked.cpp (LR2.MAP, 0x00269e40).
// Node from the AppMainLoop frame-refresh init-walk: FUN_004a3580 calls ForceGameObjectLinking (FUN_0049a490)
// right after ForceEngineObjectLinking. Same shape as its engine sibling: anchor one persistent object via
// DontUnlinkMe (ICF-folded to the shared empty stub 0x479030 on PC), then broadcast ForceLinking() (vtable
// slot 2 / byte 8) to every registered game-side manager singleton. Manager identities are masked in the
// byte-match, so they are modelled as 31 distinct cLinkable* in the OG call order (distinct to defeat CSE).

#include "Linkable.h"              // cLinkable [inferred] placeholder-virtual interface (shared with Engine Linking.cpp)
#include "Object.h"                // cObject spine base (DontUnlinkMe = FUN_00479030, ICF-folded stub)
#include "MathsConstants.h"
// The anchored object at 0x005543f8 IS the game-manager singleton (GameControl.h). This TU used to
// declare its own `cObject gGameLinkAnchor` for the same address -- different name AND type, so a second
// symbol for one object. Collapsed 2026-07-30. The cast keeps the emitted shape: `mov ecx, offset <it>`.
#include "GameControl.h"   // cGameManager + gTheGameManager @0x005543f8 (OBJECT, not a pointer)

extern cLinkable *gGameLink_00543590;
extern cLinkable *gGameLink_00543578;
extern cLinkable *gGameLink_0053fb90;
extern cLinkable *gGameLink_005435bc;
extern cLinkable *gGameLink_005435c0;
extern cLinkable *gGameLink_00541b64;
extern cLinkable *gGameLink_00541e68;
extern cLinkable *gGameLink_0054868c;
extern cLinkable *gGameLink_00547248;
extern cLinkable *gGameLink_00546fc4;
extern cLinkable *gGameLink_0054714c;
extern cLinkable *gGameLink_00546fb8;
extern cLinkable *gGameLink_00542ee0;
extern cLinkable *gGameLink_005490ec;
extern cLinkable *gGameLink_00549334;
extern cLinkable *gGameLink_00543508;
extern cLinkable *gGameLink_00541fec;
extern cLinkable *gGameLink_005435a8;
extern cLinkable *gGameLink_00543560;
extern cLinkable *gGameLink_005477e0;
extern cLinkable *gGameLink_005475d0;
extern cLinkable *gGameLink_00543518;
extern cLinkable *gGameLink_00542260;
extern cLinkable *gGameLink_00542264;
extern cLinkable *gGameLink_0054220c;
extern cLinkable *gGameLink_00542210;
extern cLinkable *gGameLink_005478ec;
extern cLinkable *gGameLink_00542268;
extern cLinkable *gGameLink_00541b78;
extern cLinkable *gGameLink_00547358;
extern cLinkable *gGameLink_005478f8;

// ForceGameObjectLinking()  (OG FUN_0049a490, PS2 0x00269e40) -- relink all game-side objects.
void ForceGameObjectLinking()
{
    ((cObject *)&gTheGameManager)->DontUnlinkMe();
    gGameLink_00543590->ForceLinking();
    gGameLink_00543578->ForceLinking();
    gGameLink_0053fb90->ForceLinking();
    gGameLink_005435bc->ForceLinking();
    gGameLink_005435c0->ForceLinking();
    gGameLink_00541b64->ForceLinking();
    gGameLink_00541e68->ForceLinking();
    gGameLink_0054868c->ForceLinking();
    gGameLink_00547248->ForceLinking();
    gGameLink_00546fc4->ForceLinking();
    gGameLink_0054714c->ForceLinking();
    gGameLink_00546fb8->ForceLinking();
    gGameLink_00542ee0->ForceLinking();
    gGameLink_005490ec->ForceLinking();
    gGameLink_00549334->ForceLinking();
    gGameLink_00543508->ForceLinking();
    gGameLink_00541fec->ForceLinking();
    gGameLink_005435a8->ForceLinking();
    gGameLink_00543560->ForceLinking();
    gGameLink_005477e0->ForceLinking();
    gGameLink_005475d0->ForceLinking();
    gGameLink_00543518->ForceLinking();
    gGameLink_00542260->ForceLinking();
    gGameLink_00542264->ForceLinking();
    gGameLink_0054220c->ForceLinking();
    gGameLink_00542210->ForceLinking();
    gGameLink_005478ec->ForceLinking();
    gGameLink_00542268->ForceLinking();
    gGameLink_00541b78->ForceLinking();
    gGameLink_00547358->ForceLinking();
    gGameLink_005478f8->ForceLinking();
}
