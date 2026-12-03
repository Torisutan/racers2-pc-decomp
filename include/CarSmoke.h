// Car Smoke.cpp — cEffectCarSmoke (car exhaust/skid smoke particle effect, a cEffectRenderer subclass owned by
// cEffectsManager @+0x58, new 0x40c). PS2 twin Car Smoke.cpp / cEffectCarSmoke. PC vtable 0x00532d28
// (slot0 Initialise 0x470110, slot1 Update 0x470190, slot2 Render 0x470390, slot4 Shutdown 0x470140).
// See [[effects-manager-family]] for how the class was identified (InitialiseObject offset+size map).

#ifndef CARSMOKE_H
#define CARSMOKE_H

// gParticleManager (@0x0067a318) — Shutdown hands every live smoke particle back to it. FreeParticle 0x4bd590.
#include "Particles.h"   // cParticleManager + gParticleManager (spine owner: Particles.cpp)

// sRenderContext — the render context/viewport hanging off cRenderer+0x7c; Render dispatches the effect batch
// through its vtable slot 0.
#include "RenderContext.h"   // sRenderContext (DrawBatch slot 0) — spine value

// cRenderer (@0x00549dfc) — Initialise loads the smoke texture, Shutdown returns it, Render draws through +0x7c.
#include "Renderer.h"   // cRenderer spine (device @+0x7c, UnloadTexture/LoadTexture)
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

// cEffectCarSmoke — flat layout (the cEffectRenderer base is abstract, vtable-only). 256 live-particle slots.
struct cEffectCarSmoke {
    void *vtable;          // +0x00
    void *particles[256];  // +0x04 .. +0x403
    int   count;           // +0x404  live particle count
    int   tex;             // +0x408  smoke texture handle
    // size 0x40c

    // Inlined at its only construction site (cEffectsManager::InitialiseObject): clear the live count and
    // install the vtable. The PS2 twin also stores the abstract cEffectRenderer vtable first; the PC build
    // drops that store as dead, which is why this view is flat rather than derived.
    inline cEffectCarSmoke();

    void Initialise();     // 0x00470110 (PS2 cEffectCarSmoke::Initialise, vtable slot 0)
    void Render();         // 0x00470390 (PS2 cEffectCarSmoke::Render, vtable slot 2)
    void Shutdown();       // 0x00470140 (PS2 cEffectCarSmoke::Shutdown, vtable slot 4)
};

// The class vtable, as a plain symbol: this flat view has no C++ virtual functions, so the vptr store the
// OG ctor performs is written by hand. Defined by the owning TU (Car Smoke.cpp).
extern void *cEffectCarSmoke_vtable;   // 0x00532d28

inline cEffectCarSmoke::cEffectCarSmoke() { count = 0; vtable = &cEffectCarSmoke_vtable; }

#endif // CARSMOKE_H
