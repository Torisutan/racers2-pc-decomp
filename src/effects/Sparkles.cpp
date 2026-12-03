// Sparkles.cpp — cEffectSparkles. PS2 twin Sparkles.cpp / cEffectSparkles. Backend base.

#include "Sparkles.h"

// The sparkle particle texture, homed in src/data/StringConstants.cpp. This file used to pass
// "...common\\textures\\sparkle.tga", which occurs 0 times in the whole image: the OG pushes 0x00547a74 at
// 0x0047a9f1, i.e. it loads star.tga. The class therefore draws the star sprite, not a sparkle one.
extern char g_star547a74[];   // 0x00547a74  "game data\common\effects\common\textures\star.tga"

// cEffectSparkles::Initialise()  (OG 0x0047a9e0, vtable slot 0; PS2 cEffectSparkles::Initialise) -- load the
// sparkle particle texture and clear the live count.
void cEffectSparkles::Initialise()
{
    tex = gpRenderer->LoadTexture(g_star547a74, 0, -1, 1, 1);
    count = 0;
}

// cEffectSparkles::Render()  (OG 0x0047aba0, vtable slot 2; PS2 cEffectSparkles::Render) -- when any sparkle is
// live, dispatch the batch through the renderer's context (cRenderer+0x7c) vtable slot 0.
void cEffectSparkles::Render()
{
    if (count > 0)
        gpRenderer->device->DrawBatch(4, 0, this, 0);
}

#include "RenderBatchVT.h"   // SetBatchMode @+0x124 (slot 73), BeginBatch @+0x144 (81), DrawItem @+0x148 (82)

// cEffectSparkles::RenderDirectly(void *)  (OG 0x0047abc0, 0x75 bytes; vtable slot 3 -- VTABLE-ATTESTED at
// 0x00532d20; PS2 `RenderDirectly__15cEffectSparklesFPv` 0x2da190, 0xa8) -- open the batch (mode 5), bind it
// from the FIRST sparkle's parameters, draw all `count` live sparkles, close (mode 6).
//
// **SAME TEMPLATE AS cEffectDustPuffs::RenderDirectly 0x00470a00** (DustPuffs.cpp) -- identical BeginBatch
// argument shape, right down to the float-local lever. It is SIMPLER than the DustPuffs one in two ways:
// the slots here are a plain prefix (no `& 0x1ff` ring wrap, no two-counter span), and there is NO scan for
// the first valid particle -- this effect binds unconditionally from slot 0, so it has one loop, not two.
// It is also simpler than cGeyserObject::RenderDirectly 0x00477f50, which needs a bound-yet FLAG.
//
// EXTENT: entry is at the very start of the hole (NO leading filler this time), `c2 04 00` at +0x72, then
// 11 bytes of 0x90 before StartSparkle at 0x0047ac40. No trailing jump table.
//
// **THE TWO FLOATS ARE NAMED LOCALS, NOT INLINE `*(float *)` READS** -- the float-local lever, exactly as
// DustPuffs.cpp documents it: a memory-to-memory float copy compiles to an integer `mov`, where a named
// float local routes it through the FPU and emits the OG's `fld`/`fstp` pair (the `push ecx` before each
// `fstp [esp]` is the 4-byte stack reservation for a by-value float argument, not a real push of ecx).
// Declaration order is load-bearing: `b` (+0x34) is read BEFORE `a` (+0x38), matching the OG's fld order.
void cEffectSparkles::RenderDirectly(void *ctx)
{
    void **slot = particles;
    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(5);

    void *p = slot[0];
    float b = *(float *)((char *)p + 0x34);
    float a = *(float *)((char *)p + 0x38);
    ((cRenderBatchVT *)gpRenderer)->BeginBatch(
        *(int *)((char *)p + 0x20), *(int *)((char *)p + 0x48), a, b);

    int n = count;
    if (n > 0) {
        do {
            ((cRenderBatchVT *)gpRenderer)->DrawItem((int)*slot);
            slot++;
        } while (--n);
    }

    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(6);
}

// cEffectSparkles::Shutdown()  (OG 0x0047aa10, vtable slot 4; PS2 cEffectSparkles::Shutdown) -- return every
// live sparkle to the global manager (no per-slot zeroing, unlike CarSmoke), reset the count, then unload the
// sparkle texture.
void cEffectSparkles::Shutdown()
{
    void **p = particles;
    if (count > 0) {
        int n = count;
        do {
            gParticleManager.FreeParticle((cParticle *)*p);
            p++;
        } while (--n);
    }
    count = 0;
    gpRenderer->UnloadTexture(tex, 1);
}

// cEffectSparkles::StartSparkle(Vector&)  (OG 0x0047ac40, 0x11e bytes; PS2
// StartSparkle__15cEffectSparklesFR6Vector 0x002da240) -- spawn one sparkle at `pos`. Skipped entirely
// below detail level 4 (renderer+0x4d0) or once all 500 slots are live; a null particle from the global
// pool also aborts. The new particle gets: velocity (0, 0.01, 0), the spawn position, colour 0xfffae01e,
// mode 2 (+0x48), life/scale constants 0.1f (+0x34) and 0.2f (+0x38/+0x3c), the sparkle texture quad
// (+0x20), and a cleared +0x4c. Body-confirmed 1:1 vs PS2 0x2da240.
// Renderer detail level is read by RAW OFFSET rather than added to the cRenderer spine -- one field on a
// god-object header would force a re-verify of every dependent TU for no gain here.
void cEffectSparkles::StartSparkle(Vector &pos)
{
    if (*(int *)((char *)gpRenderer + 0x4d0) > 3 && count != 500) {
        cParticle *p = gParticleManager.GetParticle();
        if (p != 0) {
            char *q = (char *)p;
            particles[count] = p;
            count = count + 1;
            *(unsigned *)(q + 0x1c) = 0xfffae01e;
            *(int *)(q + 0x48) = 2;
            *(Vector *)(q + 0x10) = pos;
            *(Vector *)q = Vector(0.0f, 0.01f, 0.0f);
            *(unsigned *)(q + 0x38) = 0x3e4ccccd;
            *(unsigned *)(q + 0x3c) = 0x3e4ccccd;
            *(unsigned *)(q + 0x34) = 0x3dcccccd;
            sSparkleQuad quad;
            sSparkleUVs uv = { 0, 1.0f, 1.0f, 0 };
            quad.tex = tex;
            quad.uv = uv;
            *(sSparkleQuad *)(q + 0x20) = quad;
            *(int *)(q + 0x4c) = 0;
        }
    }
}
