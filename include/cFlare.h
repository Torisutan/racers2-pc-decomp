#ifndef LR2_CFLARE_H
#define LR2_CFLARE_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// cFlare.cpp — cFlare (a lens-flare game object, cObject-derived; PC vtable 0x00531054, object size 0x5c;
// active-flare handle @+0x58, -1 == none). Made by cRegisterFlare::MakeGameObj. PS2 twin cFlare.cpp. Backend base.

// ShutDownObject reaches the effects-manager singleton (@0x0055449c); its cEffectFlares sub-object (@+0x84)
// stops the active flare via StopFlare(handle). Declared-only views (reloc-masked).
#include "Maths.h"   // Vector -- sInitFlare's leading position

// sInitFlare (0x1c) and cEffectFlares now live in include/FlareFX.h. UNIFIED 2026-10-16 (queue
// spine-unify-sinitflare): the two duplicate sInitFlare definitions are now ONE 0x1c definition whose
// layout is proven by two exact frame tilings -- 0x0043c650 (sub esp,1ch, the temp fills it exactly)
// and 0x0043c7a0 (sub esp,28h = 1ch temp + 3 dwords); consumers read only +0x00..+0x18 (PC 0x00477170,
// PS2 twin 0x32F660). See docs/evidence/_audit/spine-dup-unification-2026-10-15.md. This TU builds an
// sInitFlare and calls cEffectFlares::StartFlare/StopFlare through cFlareMgr::flares, so it includes the
// header for the complete types. The invented cFlareEffect view is gone; cFlareMgr::flares is now the
// attested cEffectFlares sub-object of cEffectsManager at +0x84.
#include "FlareFX.h"

struct cFlareMgr    { char _pad[0x84]; cEffectFlares *flares; };      // cEffectsManager: cEffectFlares* @+0x84
extern char *g_effectsManager;   // 0x0055449c  [class cEffectsManager attested, Effects Manager.cpp]

struct cFlare {
    // 0x0043c650 (slot 4; PS2 InitialiseObject__6cFlareFv 0x35bc20) -- if no flare is active yet
    // (@+0x58 == -1), build an sInitFlare from the descriptor at @+0x44 and start one; then the base init.
    void InitialiseObject();
    void ShutDownObject();       // 0x0043c6e0 (slot 7) base + stop the active flare (if the effect exists) + reset handle
};

// cFlareCircle — sibling in cFlare.cpp (PC vtable 0x005310b4, object size 0x25c); holds a handle ARRAY @+0x5c
// (count @+0x58). ShutDownObject stops every active flare in the array.
struct cFlareCircle {
    void ShutDownObject();       // 0x0043c8d0 (slot 7) base + stop each flare in the @+0x5c array + reset handles
    void InitialiseObject();     // 0x0043c7a0 (slot 4) place the ring of flares (PS2 0x35b860)
};

#endif // LR2_CFLARE_H
