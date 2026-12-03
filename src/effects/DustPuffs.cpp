// Dust Puffs.cpp — cEffectDustPuffs. PS2 twin Dust Puffs.cpp / cEffectDustPuffs. Backend base.

#include "DustPuffs.h"

// The class vtable @0x00532c68 (identified 47d by slot-matching, re-confirmed 47e/47f by THIS ctor's store).
// Declared file-locally rather than in DustPuffs.h: that header has THREE includers (DustPuffs.cpp,
// EffectsManager.cpp, RenderContext.h), so it is not a leaf and an addition there would ripple.
extern int vt_cEffectDustPuffs;

// The dust smoke texture, homed in src/data/StringConstants.cpp. This file used to pass
// "game_data/common/textures/Smoke", which occurs 0 times in the whole image; the OG pushes 0x005473dc at
// 0x00470783 and so opens Smoke\smoke001.tga. Repo-local name, like every pooled literal here.
extern char g_smoke001_5473dc[];   // 0x005473dc  "game data\common\textures\Smoke\smoke001.tga"

// The three Fatal() arguments of Initialise() are pooled literals too, homed in
// src/data/StringConstants.cpp. Our format string and our __FILE__ literal were BOTH wrong: the
// single-backslash spelling drops every backslash under MSVC 6.0 (C4129), so the file used to pass
// "C:DevLego Racers 2Game CodeEffectsDust Puffs.cpp", which occurs 0 times in the whole image, while
// the image holds "C:\Dev\Lego Racers 2\Game Code\Effects\Dust Puffs.cpp" exactly once at 0x00547434.
extern char g_fatalFmt54740c[];   // 0x0054740c  "Line : %d\nFile : \"%s\"\nERROR : \"%s\"\n\n"
extern char g_dustPuffsPath547434[];   // 0x00547434  the __FILE__ literal of this TU
extern char g_alreadyInitialised54746c[];   // 0x0054746c  the message arg

// cEffectDustPuffs::cEffectDustPuffs()  (OG 0x00470710, 0x21; PS2 __ct__17cEffectDustPuffsFv @0x2ffe30)
// -- zero the ring-buffer cursors, mark the texture unloaded, then install the vtable.
//
// The vtable store is LAST, after the three field stores -- that is the ordinary ctor layout, not a
// scheduling trick, so no volatile is needed here. The two cursors are zeroed through a SHARED zero
// register (`xor ecx,ecx` then two register stores) while the -1 and the vtable are immediates, so the
// two zeros must be written together and the other two separately.
cEffectDustPuffs::cEffectDustPuffs()
{
    field804 = 0;
    field808 = 0;
    tex = -1;
    vtable = (void *)&vt_cEffectDustPuffs;
}

// cEffectDustPuffs::Render()  (OG 0x004709e0, vtable slot 2; PS2 cEffectDustPuffs::Render) -- unconditionally
// dispatch the dust batch through the renderer's context (cRenderer+0x7c) vtable slot 0 (no live-count guard,
// unlike CarSmoke/Sparkles).
void cEffectDustPuffs::Render()
{
    gpRenderer->device->DrawBatch(4, 0, this, 0);
}

// cEffectDustPuffs::RenderDirectly(void*)  (OG 0x00470a00, 0xc9 bytes; PS2
// RenderDirectly__17cEffectDustPuffsFPv 0x00300400, vtable slot 3) -- draw the dust RING BUFFER. The live
// span runs from field804 to field808, clamped to the 512-slot capacity; slots are indexed `n & 0x1ff`.
// Open the batch (mode 5), SCAN forward for the first valid particle and bind the batch from ITS
// parameters, then draw every valid particle in the span -- restarting from field804, NOT from where the
// scan stopped (unlike cExplosionSmokingDebris::RenderDirectly, which shares one induction). Close (mode 6).
// The counters are compared UNSIGNED in the OG (`jc`/`jnc`), so the locals are unsigned; the two fld/fstp
// pairs are float BY-VALUE args to BeginBatch, not arithmetic.
void cEffectDustPuffs::RenderDirectly(void *ctx)
{
    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(5);

    unsigned int end = (unsigned int)field808;
    unsigned int i = (unsigned int)field804;
    if (end - i >= 0x200)
        end = i + 0x200;

    for (; i < end; i++) {
        cParticle *p = particles[i & 0x1ff];
        if (ParticleIsValid(p)) {
            // Named FLOAT locals, not inline `*(float*)` reads: a memory-to-memory float copy compiles to
            // an integer `mov`, where a named float local routes it through the FPU and emits the OG's
            // `fld`/`fstp` pair (the float-local lever).
            float b = *(float *)((char *)p + 0x34);
            float a = *(float *)((char *)p + 0x38);
            ((cRenderBatchVT *)gpRenderer)->BeginBatch(
                *(int *)((char *)p + 0x20), *(int *)((char *)p + 0x48), a, b);
            break;
        }
    }

    for (unsigned int j = (unsigned int)field804; j < end; j++) {
        cParticle *q = particles[j & 0x1ff];
        if (ParticleIsValid(q))
            ((cRenderBatchVT *)gpRenderer)->DrawItem((int)q);
    }

    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(6);
}

// cEffectDustPuffs::IsInitialised()  (OG 0x004707b0; PS2 cEffectDustPuffs::IsInitialised const) -- the effect is
// initialised once its texture handle has been loaded (tex != -1).
int cEffectDustPuffs::IsInitialised()
{
    return tex != -1;
}

// cEffectDustPuffs::Shutdown()  (OG 0x00470810, vtable slot 4; PS2 cEffectDustPuffs::Shutdown) -- free every live
// dust particle, unhook from the particle manager, unload the texture, and mark uninitialised.
void cEffectDustPuffs::Shutdown()
{
    FreeAllParticles();
    gParticleManager.UnregisterRenderer((cEffectRenderer *)this);
    gpRenderer->UnloadTexture(tex, 1);
    tex = -1;
}

// cEffectDustPuffs::ParticleIsValid(cParticle*)  (OG 0x00470ba0; PS2 const) -- a slot holds a live particle iff
// its pointer is non-null. `this` is unused (dead-this: the arg is read straight off the stack).
//
// THE PARAMETER IS `cParticle*`, NOT `void*` -- but note the BASIS: pointer-vs-pointer is NOT observable in
// the machine code. The body is `mov ecx,[esp+4]; xor eax,eax; test ecx,ecx; setne al; ret 4` -- it never
// dereferences p, and even if it did, every pointer type loads identically. So this rests on the ORACLE and
// on internal consistency, not on the bytes: LR2.MAP gives ParticleIsValid(cParticle*), UpdateParticle(cParticle*)
// on this same class, and FreeParticle(cParticle*) on the manager -- which is handed particles[index] directly.
// Typing the array `cParticle*` (see DustPuffs.h) is what the three signatures jointly assert; the previous
// `void*` array forced the `(cParticle *)` cast in FreeParticle below, which is now gone.
int cEffectDustPuffs::ParticleIsValid(cParticle *p) const
{
    return p != 0;
}

// cEffectDustPuffs::FreeParticle(unsigned)  (OG 0x00470bb0; PS2 cEffectDustPuffs::FreeParticle) -- if the slot
// holds a live particle, return it to the manager, clear the slot, bump the freed counter and report 1; else 0.
int cEffectDustPuffs::FreeParticle(unsigned int index)
{
    if (!ParticleIsValid(particles[index]))
        return 0;
    gParticleManager.FreeParticle(particles[index]);
    particles[index] = 0;
    field804++;
    return 1;
}

// cEffectDustPuffs::FreeAllParticles()  (OG 0x004707c0; PS2 cEffectDustPuffs::FreeAllParticles) -- walk all 512
// slots freeing any live particle and clearing the slot, then reset both counters. field804 is the walk index
// (kept in a register but written back each iteration so the callees see it via `this`).
void cEffectDustPuffs::FreeAllParticles()
{
    unsigned int i = 0;
    cParticle **p = particles;
    do {
        field804 = i;
        if (ParticleIsValid(*p))
            FreeParticle(i);
        *p = 0;
        i++;
        p++;
    } while (i < 512);
    field804 = 0;
    field808 = 0;
}

// cEffectDustPuffs::Initialise()  (OG 0x00470740, 0x6d bytes; vtable slot 0; PS2 0x002fff20) — zero all 512
// particle slots (rep stosd), assert it isn't already initialised, load the dust smoke texture into the handle
// (@+0x80c), reset the two counters (@+0x804/+0x808), and register as a particle renderer.
void cEffectDustPuffs::Initialise()
{
    for (int i = 0; i < 512; i++)
        particles[i] = 0;
    if (IsInitialised())
        Fatal(g_fatalFmt54740c, 0x2f, g_dustPuffsPath547434, g_alreadyInitialised54746c);
    tex = gpRenderer->LoadTexture(g_smoke001_5473dc, 0, -1, 1, 1);
    field804 = 0;
    field808 = 0;
    gParticleManager.RegisterRenderer((cEffectRenderer *)this);
}
