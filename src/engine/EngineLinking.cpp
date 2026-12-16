// EngineLinking.cpp -- ForceEngineObjectLinking(). PS2 twin: Engine Linking.cpp (LR2.MAP, 0x00265d90).
// Node from the AppMainLoop frame-refresh init-walk: FUN_004a3580 calls ForceEngineObjectLinking (FUN_004e7080)
// after the per-object refresh. The function anchors one global object (DontUnlinkMe, which is ICF-folded to
// the shared empty stub 0x479030 on PC) then broadcasts ForceLinking() to every registered engine manager
// singleton (vtable slot 2 / byte 8). The manager pointers are file-scope globals; their identities are masked
// in the byte-match, so they are modelled as 25 distinct cLinkable* in the OG call order (distinct to defeat CSE).

// A linkable engine manager: ForceLinking() re-links its pending objects into the world (vtable slot 2).
#include "Linkable.h"   // cLinkable [inferred] placeholder-virtual interface (shared with Ensure Objects Linked.cpp)
#include "MathsConstants.h"

// cObject::DontUnlinkMe() -- non-virtual, empty on PC (ICF-folded to the shared stub FUN_00479030). Called on
// the engine's persistent anchor object so the relink pass does not tear it down. cObject is the spine base.
#include "Object.h"
// The anchored object at 0x0067a318 IS the particle-manager singleton -- ORACLE-ATTESTED: LR2.MAP has
// `gParticleManager (object,global) found in Particles.cpp`, and our name already matches the oracle's
// exactly. This TU used to declare its own `cObject gEngineLinkAnchor` for the same address, which -- a
// different name AND a different type -- made it a second symbol for one object. Collapsed 2026-07-30.
// The cast keeps the emitted shape identical: `mov ecx, offset gParticleManager` either way.
#include "Particles.h"   // cParticleManager + gParticleManager @0x0067a318 (OBJECT, not a pointer)

extern cLinkable *gEngLink_0054af24;
extern cLinkable *gEngLink_0054accc;
extern cLinkable *gEngLink_0054ab28;
extern cLinkable *gEngLink_0054acb8;
extern cLinkable *gEngLink_0054ba8c;
extern cLinkable *gEngLink_0054aca4;
extern cLinkable *gEngLink_0054b940;
extern cLinkable *gEngLink_0054aaa0;
extern cLinkable *gEngLink_0054ba5c;
extern cLinkable *gEngLink_0054af40;
extern cLinkable *gEngLink_0054b9d8;
extern cLinkable *gEngLink_0054b9e0;
extern cLinkable *gEngLink_0054b9dc;
extern cLinkable *gEngLink_0054b9e4;
extern cLinkable *gEngLink_0054b9cc;
extern cLinkable *gEngLink_0054a430;
extern cLinkable *gEngLink_00549a74;
extern cLinkable *gEngLink_00549a78;
extern cLinkable *gEngLink_0054aff4;
extern cLinkable *gEngLink_0054a620;
extern cLinkable *gEngLink_0054a3e0;
extern cLinkable *gEngLink_0054a3dc;
extern cLinkable *gEngLink_0054aa94;
extern cLinkable *gEngLink_0054b9ac;
extern cLinkable *gEngLink_0054b974;

// ForceEngineObjectLinking()  (OG FUN_004e7080, PS2 0x00265d90) -- relink all engine-side objects.
void ForceEngineObjectLinking()
{
    ((cObject *)&gParticleManager)->DontUnlinkMe();
    gEngLink_0054af24->ForceLinking();
    gEngLink_0054accc->ForceLinking();
    gEngLink_0054ab28->ForceLinking();
    gEngLink_0054acb8->ForceLinking();
    gEngLink_0054ba8c->ForceLinking();
    gEngLink_0054aca4->ForceLinking();
    gEngLink_0054b940->ForceLinking();
    gEngLink_0054aaa0->ForceLinking();
    gEngLink_0054ba5c->ForceLinking();
    gEngLink_0054af40->ForceLinking();
    gEngLink_0054b9d8->ForceLinking();
    gEngLink_0054b9e0->ForceLinking();
    gEngLink_0054b9dc->ForceLinking();
    gEngLink_0054b9e4->ForceLinking();
    gEngLink_0054b9cc->ForceLinking();
    gEngLink_0054a430->ForceLinking();
    gEngLink_00549a74->ForceLinking();
    gEngLink_00549a78->ForceLinking();
    gEngLink_0054aff4->ForceLinking();
    gEngLink_0054a620->ForceLinking();
    gEngLink_0054a3e0->ForceLinking();
    gEngLink_0054a3dc->ForceLinking();
    gEngLink_0054aa94->ForceLinking();
    gEngLink_0054b9ac->ForceLinking();
    gEngLink_0054b974->ForceLinking();
}
