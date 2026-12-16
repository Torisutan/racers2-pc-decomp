// EnsureObjectsLinked.cpp -- ForceGameObjectLinking(). PS2 twin: Ensure Objects Linked.cpp (LR2.MAP, 0x00269e40).
// Node from the AppMainLoop frame-refresh init-walk: FUN_004a3580 calls ForceGameObjectLinking (FUN_0049a490)
// right after ForceEngineObjectLinking. Same shape as its engine sibling: anchor one persistent object via
// DontUnlinkMe (ICF-folded to the shared empty stub 0x479030 on PC), then broadcast ForceLinking() (vtable
// slot 2 / byte 8) to every registered game-side manager singleton. Manager identities are masked in the
// byte-match, so they are modelled as 31 distinct cLinkable* in the OG call order (distinct to defeat CSE).

#include "Linkable.h"              // cLinkable [inferred] placeholder-virtual interface (shared with Engine Linking.cpp)
#include "ClassRegistration.h"
#include "HudMap.h"
#include "AwardDisplay.h"
#include "GoldenBrick.h"
#include "Sunshine.h"
#include "Rain.h"
#include "Snow.h"
#include "Clouds.h"
#include "LegoTerrain.h"
#include "StomperMech.h"
#include "BonusPickups.h"
#include "ThePits.h"
#include "CDFMiniFigs.h"
#include "Geyser.h"
#include "FireWorks.h"
#include "ThrusterMobile.h"
#include "cFlare.h"
#include "Laser.h"
#include "ReverbArea.h"
#include "BonusVortex.h"
#include "BoulderSpitter.h"
#include "ShootingStars.h"
#include "Object.h"                // cObject spine base (DontUnlinkMe = FUN_00479030, ICF-folded stub)
#include "MathsConstants.h"
// The anchored object at 0x005543f8 IS the game-manager singleton (GameControl.h). This TU used to
// declare its own `cObject gGameLinkAnchor` for the same address -- different name AND type, so a second
// symbol for one object. Collapsed 2026-07-30. The cast keeps the emitted shape: `mov ecx, offset <it>`.
#include "GameControl.h"   // cGameManager + gTheGameManager @0x005543f8 (OBJECT, not a pointer)

extern cLinkable *gGameLink_00543590;
extern cLinkable *gGameLink_00543578;
extern cLinkable *gGameLink_005435bc;
extern cLinkable *gGameLink_005435c0;
extern cLinkable *gGameLink_0054868c;
extern cLinkable *gGameLink_005435a8;
extern cLinkable *gGameLink_00543560;
extern cLinkable *gGameLink_00542260;
extern cLinkable *gGameLink_00542264;

// ForceGameObjectLinking()  (OG FUN_0049a490, PS2 0x00269e40) -- relink all game-side objects.
void ForceGameObjectLinking()
{
    ((cObject *)&gTheGameManager)->DontUnlinkMe();
    gGameLink_00543590->ForceLinking();
    gGameLink_00543578->ForceLinking();
    pRegisterMapMarker->GetVersionNum();
    gGameLink_005435bc->ForceLinking();
    gGameLink_005435c0->ForceLinking();
    pRegisterAwardDisplay->GetVersionNum();
    pRegisterGoldenBrick->GetVersionNum();
    gGameLink_0054868c->ForceLinking();
    pRegisterSunFlare->GetVersionNum();
    pRegisterWorldRain->GetVersionNum();
    pRegisterWorldSnow->GetVersionNum();
    pRegisterClouds->GetVersionNum();
    pRegisterLegoTerrain->GetVersionNum();
    pRegisterLegoStomperMech->GetVersionNum();
    pRegisterBonusPickup->GetVersionNum();
    pRegisterThePits->GetVersionNum();
    pRegisterMiniFig->GetVersionNum();
    gGameLink_005435a8->ForceLinking();
    gGameLink_00543560->ForceLinking();
    pRegisterGeyser->GetVersionNum();
    pRegisterFireWork->GetVersionNum();
    pRegisterThrusterMobile->GetVersionNum();
    gGameLink_00542260->ForceLinking();
    gGameLink_00542264->ForceLinking();
    pRegisterFlare->GetVersionNum();
    pRegisterFlareCircle->GetVersionNum();
    pRegisterLaser->GetVersionNum();
    pRegisterReverbInit->GetVersionNum();
    pRegisterBonusVortex->GetVersionNum();
    pRegisterBoulderSpitter->GetVersionNum();
    pRegisterShootingStars->GetVersionNum();
}
