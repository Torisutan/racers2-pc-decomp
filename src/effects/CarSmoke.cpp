// Car Smoke.cpp — cEffectCarSmoke. PS2 twin Car Smoke.cpp / cEffectCarSmoke. Backend base.

#include "CarSmoke.h"
#include "MathsConstants.h"

// The smoke particle texture is ONE shared pool entry with three callers (this TU, cWaterFall and
// cSteamPoint), homed in src/data/StringConstants.cpp. The text here already matched the OG, so this is
// a VA-only repoint: the OG pushes 0x005473a8 at 0x00470121, an inline literal costs a TU-private copy.
extern char g_smoke1_5473a8[];   // 0x005473a8  "game data\common\effects\common\textures\smoke1.tga"

// cEffectCarSmoke::Initialise()  (OG 0x00470110, vtable slot 0; PS2 cEffectCarSmoke::Initialise) -- load the
// smoke particle texture ("game data\common\effects\common\textures\smoke1...") and clear the live count.
void cEffectCarSmoke::Initialise()
{
    tex = gpRenderer->LoadTexture(g_smoke1_5473a8, 0, -1, 1, 1);
    count = 0;
}

// cEffectCarSmoke::Render()  (OG 0x00470390, vtable slot 2; PS2 cEffectCarSmoke::Render) -- when any smoke is
// live, dispatch the batch through the renderer's context (cRenderer+0x7c) vtable slot 0.
void cEffectCarSmoke::Render()
{
    if (count != 0)
        gpRenderer->device->DrawBatch(4, 0, this, 0);
}

// cEffectCarSmoke::Shutdown()  (OG 0x00470140, vtable slot 4; PS2 cEffectCarSmoke::Shutdown) -- return every
// live smoke particle to the global manager (zeroing each slot), reset the count, then unload the smoke texture.
void cEffectCarSmoke::Shutdown()
{
    void **p = particles;
    int n = count;
    if (n > 0) {
        do {
            gParticleManager.FreeParticle((cParticle *)*p);
            *p = 0;
            p++;
        } while (--n);
    }
    count = 0;
    gpRenderer->UnloadTexture(tex, 1);
}

// cEffectCarSmoke::MakeSmokeMask(Vector &, float, unsigned int)  (PC 0x004706d0, PAL 0x002d0a10) -- one puff;
// a plain forward to StartSmokeParticle, which returns 0 when all 256 slots are in use.
int cEffectCarSmoke::MakeSmokeMask(Vector &pos, float life, unsigned int colour)
{
    return StartSmokeParticle(pos, life, colour);
}
