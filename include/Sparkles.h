// Sparkles.cpp — cEffectSparkles (sparkle particle effect, a cEffectRenderer subclass owned by
// cEffectsManager @+0x60, new 0x7dc). PS2 twin Sparkles.cpp / cEffectSparkles. PC vtable 0x00532d14
// (slot0 Initialise 0x47a9e0, slot1 Update 0x47aa60, slot2 Render 0x47aba0, slot4 Shutdown 0x47aa10).
// See [[effects-manager-family]] for how the class was identified (InitialiseObject offset+size map).

#ifndef SPARKLES_H
#define SPARKLES_H

// gParticleManager (@0x0067a318) — Shutdown hands every live sparkle back to it. FreeParticle 0x4bd590.
#include "Particles.h"   // cParticleManager + gParticleManager (spine owner: Particles.cpp)

// sRenderContext — the render context/viewport hanging off cRenderer+0x7c; Render dispatches the effect batch
// through its vtable slot 0.
#include "RenderContext.h"   // sRenderContext (DrawBatch slot 0) — spine value

// cRenderer (@0x00549dfc) — Initialise loads the sparkle texture, Shutdown returns it, Render draws through +0x7c.
#include "Renderer.h"   // cRenderer spine (device @+0x7c, UnloadTexture/LoadTexture)
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

#include "Maths.h"   // Vector — StartSparkle takes the spawn position by reference and assigns it by VALUE

// The two VALUE aggregates StartSparkle writes into a fresh cParticle. Evidence that they are value types
// rather than loose fields: the PC build materialises each on the stack and copies it in (a 3-dword move
// for the velocity Vector, a 5-dword `rep movsd` for the block at particle+0x20), where the PS2 twin
// scalarises the same stores. Field names [inferred]; only the layout is evidence.
struct sSparkleUVs  { int a; float u; float v; int b; };   // 4 dwords -> particle+0x24..0x30
struct sSparkleQuad { int tex; sSparkleUVs uv; };          // 5 dwords -> particle+0x20..0x30

// cEffectSparkles — flat layout (the cEffectRenderer base is abstract, vtable-only). 500 live-sparkle slots.
struct cEffectSparkles {
    void *vtable;          // +0x00
    cParticle *particles[500];  // +0x04 .. +0x7d3  (StartSparkle stores GetParticle()'s cParticle*)
    int   count;           // +0x7d4  live sparkle count
    int   tex;             // +0x7d8  sparkle texture handle
    // size 0x7dc

    // Inlined at its only construction site (cEffectsManager::InitialiseObject): clear the live count and
    // install the vtable. See the same note on cEffectCarSmoke.
    inline cEffectSparkles();

    void Initialise();     // 0x0047a9e0 (PS2 cEffectSparkles::Initialise, vtable slot 0)
    void Render();         // 0x0047aba0 (PS2 cEffectSparkles::Render, vtable slot 2)
    // Slot 3, added 39t. The header's slot map was ALREADY CORRECT for 0/1/2/4 -- re-verified this tick by
    // reading the vtable at 0x00532d14 out of .rdata: [0] 0x0047a9e0 [1] 0x0047aa60 [2] 0x0047aba0
    // [3] 0x0047abc0 [4] 0x0047aa10. **This class does NOT carry the rotation defect cGeyserObject has.**
    void RenderDirectly(void *ctx);   // 0x0047abc0 (PS2 cEffectSparkles::RenderDirectly(void*), slot 3)
    void Shutdown();       // 0x0047aa10 (PS2 cEffectSparkles::Shutdown, vtable slot 4)
    void StartSparkle(Vector &pos);   // 0x0047ac40 (PS2 StartSparkle__15cEffectSparklesFR6Vector 0x002da240)
};

// The class vtable as a plain symbol (this flat view has no C++ virtuals). Defined by the owner (Sparkles.cpp).
extern void *cEffectSparkles_vtable;   // 0x00532d14

inline cEffectSparkles::cEffectSparkles() { count = 0; vtable = &cEffectSparkles_vtable; }

#endif // SPARKLES_H
