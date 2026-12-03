// Waterfalls.cpp — cWaterFall / cSteamPoint object-registry factories. PS2 twin Waterfalls.cpp. Backend base.

#include "Application.h"   // cApplication::GetApp() @0x0049a760 -- the canonical static getter
#include "Waterfalls.h"
#include <string.h>
#include "Object.h"        // cObject::ShutDownObject (0x4a2fe0) — the base teardown both objects tail into
#include "Renderer.h"      // cRenderer::UnloadTexture (0x4c0ee0)
#include "Particles.h"     // cParticleManager::FreeParticle (0x4bd590) + gParticleManager
#include "MemorySystem.h"  // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)
// FindWaterfallEdges only: Vector / Matrix / Quaternion (Vector::Normalise 0x004a4c80,
// Vector::operator*= 0x004a4e00, Matrix::operator=(const Quaternion&) 0x004a4d30).
#include "Maths.h"

extern cRenderer *gpRenderer;   // 0x00549dfc — the render/resource god-object singleton pointer

// The effect textures, homed in src/data/StringConstants.cpp. cWaterFall used to pass
// "game_data/common/effects/common/waterfalltop" and ".../waterfall"; neither text occurs in the whole
// image. The OG pushes 0x005473a8 (smoke1.tga) at 0x004ce517 for the +0x4a4 handle and 0x0054aaa8
// (waterfall_effects\water_droplet.tga) at 0x004ce535 for +0x4a0. smoke1.tga is ONE pool entry shared by
// three callers: cSteamPoint loads the same VA at 0x004d02f9 (its text already matched -- VA-only
// repoint). Repo-local names, like every pooled literal here.
extern char g_smoke1_5473a8[];    // 0x005473a8  "game data\common\effects\common\textures\smoke1.tga"
extern char g_waterDroplet54aaa8[]; // 0x0054aaa8  "game data\common\effects\common\textures\waterfall_effects\water_droplet.tga"

// cWaterFall::InitialiseObject()  (OG 0x004ce500, 0xef; PS2 InitialiseObject__10cWaterFallFv, slot 4) --
// base-init, load the two effect textures (+0x4a4/+0x4a0), zero the three work arrays (@+0xdc/+0x15c/+0x1dc),
// resolve the two optional named objects (+0xd4/+0xd8 from the +0x8c/+0xb8 name fields), run the setup helper,
// then cache the app's slot-5 value (+0x4d8).
void cWaterFall::InitialiseObject()
{
    cObject::InitialiseObject();                    // cObject::InitialiseObject 0x004a2f10 (real base init)
    textureHandleB = gpRenderer->LoadTexture(g_smoke1_5473a8, 0, -1, 1, 1);
    textureHandleA = gpRenderer->LoadTexture(g_waterDroplet54aaa8, 0, -1, 1, 1);
    cParticle **p;
    int i;
    p = particlesA;
    for (i = 0x20; i != 0; i--) *p++ = 0;
    p = particlesB;
    for (i = 0x20; i != 0; i--) *p++ = 0;
    p = particlesC;
    for (i = 0x40; i != 0; i--) *p++ = 0;
    if (attachNameA[0] != '\0')
        attachA = (cObject *)EnsureGetcObject(attachNameA, 1, 0);
    else
        attachA = 0;
    if (attachNameB[0] != '\0')
        attachB = (cWaterSheet *)EnsureGetcObject(attachNameB, 1, 0);
    else
        attachB = 0;
    FindWaterfallEdges(edgeCount);
    appSlot5 = ((cAppSlot5 *)cApplication::GetApp())->GetV();
}

// cWaterFall::UpdateObject(float)  (OG 0x004ce6c0, 0xdb bytes; PS2 UpdateObject__10cWaterFallFf
// 0x00325d90) — the per-frame tick. Re-resolve the two named objects (+0xd4 source, +0xd8 target) from
// their name fields whenever the cached handle is null OR the app's slot-5 flag (+0x4d8, cached by
// InitialiseObject) says the object registry moved. If the SOURCE object changed identity across that
// re-resolve, drop every live particle and re-scan the waterfall's edges. Then, while a source object
// exists, run the five per-frame workers in the twin's exact order. `dt` is unused in both builds; the
// PC still returns 0 (`xor eax,eax` between the pops) where the PS2 twin is void.
// Body-confirmed 1:1 vs PS2 0x325d90 — that twin is what names all six helpers.
int cWaterFall::UpdateObject(float dt)
{
    (void)dt;
    cObject *prevSource = attachA;

    // Same shape as InitialiseObject's pair: non-empty-name case FIRST so the EnsureGetcObject call is
    // the `jz` fall-through, matching the OG's branch layout.
    if (prevSource == 0 || appSlot5 != 0) {
        if (attachNameA[0] != '\0')
            attachA = (cObject *)EnsureGetcObject(attachNameA, 1, 0);
        else
            attachA = 0;
    }
    if (attachB == 0 || appSlot5 != 0) {
        if (attachNameB[0] != '\0')
            attachB = (cWaterSheet *)EnsureGetcObject(attachNameB, 1, 0);
        else
            attachB = 0;
    }

    if (prevSource != attachA) {
        FreeParticles();
        FindWaterfallEdges(edgeCount);
    }
    if (attachA != 0) {
        UpdateModel();
        UpdateWaterSplashes();
        CreateWaterSplashes();
        UpdateWaterDrops();
        CreateWaterDrops();
    }
    return 0;
}

// cWaterFall::RenderDirectly(void*)  (OG 0x004cfcf0, 0x10c bytes; PS2 0x00327d20) -- draw the waterfall's
// three particle-quad banks. Batch mode 5, then the TOP texture (@+0x4a4) covers the splash bank
// (@+0x15c, count @+0x4c0) and the edge bank (@+0xdc, count @+0x4bc); then the FALL texture (@+0x4a0)
// covers the drops bank (@+0x1dc, count @+0x4c4); close with batch mode 6. Non-null entries only.
// `ctx` is unused but the OG still ends in `ret 4`. Structural twin of cSteamPoint::RenderDirectly
// (0x004d0940) below -- same renderer slots, same two levers, so it is written in the identical form.
void cWaterFall::RenderDirectly(void *ctx)
{
    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(5);
    ((cRenderBatchVT *)gpRenderer)->BeginBatch(textureHandleB, 2, 1.0f, 1.0f);

    cParticle **quad = particlesB;
    for (int i = 0; i < spawnCountB; i++, quad++) {
        if (*quad != 0)
            ((cRenderBatchVT *)gpRenderer)->DrawItem((int)*quad);
    }
    quad = particlesA;
    for (int j = 0; j < spawnCountA; j++, quad++) {
        if (*quad != 0)
            ((cRenderBatchVT *)gpRenderer)->DrawItem((int)*quad);
    }

    ((cRenderBatchVT *)gpRenderer)->BeginBatch(textureHandleA, 2, 1.0f, 1.0f);

    quad = particlesC;
    for (int k = 0; k < spawnCountC; k++, quad++) {
        if (*quad != 0)
            ((cRenderBatchVT *)gpRenderer)->DrawItem((int)*quad);
    }

    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(6);
}

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cRegisterWaterFall::MakeGameObj(int, void*)  (OG 0x004cfe30, 0x25 bytes) — allocate a cWaterFall (0x4dc) and
// construct from init data; null on alloc fail. Correlated to PS2 by unique object size 0x4dc.
void *cRegisterWaterFall::MakeGameObj(int version, void *initData)
{
    cWaterFall *obj = (cWaterFall *)::operator new(0x4dc);
    if (obj != 0)
        return new (obj) cWaterFall(*(sInitWaterFall *)initData);
    return 0;
}

// cRegisterSteamPoint::MakeGameObj(int, void*)  (OG 0x004d0b10, 0x25 bytes) — allocate a cSteamPoint (0x150) and
// construct from init data; null on alloc fail. Correlated to PS2 by unique object size 0x150.
void *cRegisterSteamPoint::MakeGameObj(int version, void *initData)
{
    cSteamPoint *obj = (cSteamPoint *)::operator new(0x150);
    if (obj != 0)
        return new (obj) cSteamPoint(*(sInitSteamPoint *)initData);
    return 0;
}

// cWaterFall::FreeParticles()  (OG 0x004ce640, 0x75 bytes; PS2 FreeParticles__10cWaterFallFv) — return
// every live cParticle in the three fixed slot banks (@+0xdc x0x20, @+0x15c x0x20, @+0x1dc x0x40) to the
// particle manager and null each slot. Forward-walking do-while loops.
void cWaterFall::FreeParticles()
{
    cParticle **p = particlesA;
    int i = 0x20;
    do {
        gParticleManager.FreeParticle(*p);
        *p = 0;
        p++;
    } while (--i != 0);
    p = particlesB;
    i = 0x20;
    do {
        gParticleManager.FreeParticle(*p);
        *p = 0;
        p++;
    } while (--i != 0);
    p = particlesC;
    i = 0x40;
    do {
        gParticleManager.FreeParticle(*p);
        *p = 0;
        p++;
    } while (--i != 0);
}

// cWaterFall::ShutDownObject()  (OG 0x004ce5f0, 0x4d bytes; PS2 0x00325c70) — release the particle
// effect, clear the three state slots @+0x4bc/+0x4c0/+0x4c4, unload both texture handles
// (@+0x4a0/+0x4a4) through the renderer singleton, then chain to the cObject base teardown.
// Body-confirmed vs PS2 0x325c70.
void cWaterFall::ShutDownObject()
{
    FreeParticles();
    spawnCountC = 0;
    spawnCountB = 0;
    spawnCountA = 0;
    gpRenderer->UnloadTexture(textureHandleA, 1);
    gpRenderer->UnloadTexture(textureHandleB, 1);
    cObject::ShutDownObject();
}

// cSteamPoint::ShutDownObject()  (OG 0x004d0400, 0x7e bytes; PS2 0x00328a00) — return every live
// cParticle in the array @+0xf8 (count @+0xfc) to the particle manager and null its slot, zero the
// count, free the array itself through the memory system, unload the texture handle @+0x100, then
// chain to the cObject base teardown. Body-confirmed vs PS2 0x328a00.
void cSteamPoint::ShutDownObject()
{
    cParticle **p = m_particles;
    // count-then-pointer bump order (i before p) — a for(;;i++) header emits the pointer bump first.
    int i = 0;
    while (i < m_numParticles) {
        gParticleManager.FreeParticle(*p);
        *p = 0;
        i = i + 1;
        p = p + 1;
    }
    m_numParticles = 0;
    // receiver FIRST, then the argument load — calling GetMemorySys() inside the call expression
    // makes MSVC evaluate (and hoist) the argument before the call.
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(m_particles);
    m_particles = 0;
    gpRenderer->UnloadTexture(m_texture, 1);
    cObject::ShutDownObject();
}

// cSteamPoint::RenderDirectly(void*)  (OG 0x004d0940, 0x86 bytes; PS2 0x00329230) — draw the steam
// point's particle quads: put the renderer in batch mode 5, arm the batch with this steam point's
// material handle (@+0x100, mode 2, 1.0f, 1.0f), then walk the quad array @+0xf8 (count @+0xfc) issuing
// a draw for every non-null entry, and close with batch mode 6. The `ctx` parameter is unused (the OG
// still ends in `ret 4`). Body-confirmed vs PS2 0x329230 — every renderer slot is PS2 = PC + 8
// (0x12c/0x14c/0x150 -> 0x124/0x144/0x148), and the PC vcalls gpRenderer's vptr directly where the PS2
// hops through its sub-object at +0x4f8.
void cSteamPoint::RenderDirectly(void *ctx)
{
    // Re-read gpRenderer at EVERY vcall — caching it in a local costs an extra callee-saved register.
    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(5);
    ((cRenderBatchVT *)gpRenderer)->BeginBatch(m_texture, 2, 1.0f, 1.0f);

    // Both increments belong in the for-increment, counter FIRST: the OG emits `inc ebx` then
    // `add edi,4`. Advancing the pointer in the body instead reverses them.
    cParticle **quad = m_particles;
    for (int i = 0; i < m_numParticles; i++, quad++) {
        if (*quad != 0)
            ((cRenderBatchVT *)gpRenderer)->DrawItem((int)*quad);
    }

    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(6);
}

#include "Particles.h"   // gParticleManager (VALUE global) + cParticleManager::FreeParticle 0x004bd590

// The per-tick downward velocity bleed applied to a falling water drop.
extern float g_pt02_52f418;   // 0x0052f418 (= 0.02f)

// cWaterFall::UpdateWaterDrops()  (OG 0x004cfb80, 0x75; PS2 UpdateWaterDrops__10cWaterFallFv
// 0x327b40) -- body-confirmed. Walk the water-drop particle slots (+0x1dc, count +0x4c4): a live
// drop whose lifetime (+0x58) has not yet passed its height limit (+0x14) is integrated -- position
// (+0x10..+0x18) += velocity (+0x00..+0x08), then the Y velocity bleeds by 0.02 -- and one that has
// is returned to the particle pool and its slot nulled.
void cWaterFall::UpdateWaterDrops()
{
    int        i    = 0;
    cParticle **slot = particlesC;
    if (spawnCountC > 0) {
        do {
            cParticle *p = *slot;
            if (p != 0) {
                if (p->m_pos.y < p->m_user58) {
                    gParticleManager.FreeParticle(p);
                    *slot = 0;
                } else {
                    p->m_pos.x = p->m_pos.x + p->m_vel.x;
                    p->m_pos.y = p->m_vel.y + p->m_pos.y;
                    p->m_pos.z = p->m_vel.z + p->m_pos.z;
                    p->m_vel.y = p->m_vel.y - g_pt02_52f418;
                }
            }
            i++;
            slot++;
        } while (i < spawnCountC);
    }
}


// The .data name buffer at 0x00553888 -- the engine's DEFAULT object name. cSteamPoint::InitialiseObject
// COMPARES its attach-target name against it, which is what finally explains the buffer: it is the "no
// object named" sentinel, which is why 13p/13q/13r pass it as a placeholder name/owner in spawn descriptors.
// (The symbol is spelled g_ownerName553888 in four other TUs; that name is an invented one and now reads
// wrong, but renaming it is a cross-TU change, so it is left alone here.)
extern char g_ownerName553888[];   // 0x00553888

// cSteamPoint::InitialiseObject()  (OG 0x004d02e0, 0x11b bytes; PS2 0x328860, vtable slot 4) -- base init;
// load the smoke texture into +0x100; allocate the particle-pointer array (+0xf8, count*4 bytes, count at
// +0xfc) and zero it; if the attach-target name at +0xd0 is NOT the engine default, resolve that object and
// cache its +0x54 into +0x14c; then sync two flag bits against whether +0xf4 is set.
//
// SIZE 0x11b RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x004d03fa, five `90` bytes, next function
// cSteamPoint::ShutDownObject at the 16-byte-aligned 0x004d0400.
//
// NOT THE sInitCObject DESCRIPTOR VEIN, despite carrying the census tell (`push 0x00553888`). There is no
// `operator new` and no descriptor here: the buffer feeds a String24 that is COMPARED against the object's
// own name field. `sub esp,0x18` = 24 = exactly one String24 and nothing else, which says so before the
// body is read.
//
// THE COMPARISON IS String24::operator== INLINED, and it must be written as the operator, not open-coded:
// the biased-pointer form (`lea ebx,[esp+K]; sub ebx,edx; cmp [ebx+eax],cl`) is what the header's inline
// definition emits. The object at +0xd0 is the LEFT operand -- the OG loads ITS byte into CL and compares
// the temporary against it, matching the `o.d[i] != d[i]` order the header comment warns about.
//
// RECEIVER ORDER IS THE OPPOSITE OF 13s HERE: the OG calls GetMemorySys FIRST and pushes the arguments
// after, so the receiver is a NAMED LOCAL. Written as a chained call it would hoist the argument evaluation
// ahead of the call. Same idiom as cSteamPoint::ShutDownObject just below.
//
// The array count at +0xfc is RE-READ every iteration of the zero loop -- not hoisted -- and +0xf4 is
// RE-READ for the second bitfield block. Both are in the twin; do not cache either.
//
// THE ZERO LOOP'S TWO INCREMENTS MUST BE IN THE for-CLAUSE, `i++, p++`, NOT `p++` in the body. That was the
// only thing between 99.0% and byte-exact: with `p++` in the body VC6 emits `add eax,4` before `inc ecx`,
// and the OG has them the other way round. The twin shows `p++` inside the body, so this is a case where
// the twin's STATEMENT PLACEMENT is a decompiler artifact and the listing's instruction order wins.
void cSteamPoint::InitialiseObject()
{
    cObject::InitialiseObject();                    // cObject::InitialiseObject 0x004a2f10
    m_texture = gpRenderer->LoadTexture(g_smoke1_5473a8, 0, -1, 1, 1);
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    cParticle **p = (cParticle **)ms->GetMemoryHigh(m_numParticles << 2,
                                                    (char *)"Steam point particles");
    m_particles = p;
    for (int i = 0; i < m_numParticles; i++, p++)
        *p = 0;
    String24 def(g_ownerName553888);
    if ((m_attachName == def) == 0)
        m_attachPhysics = ((cObject *)EnsureGetcObject(&m_attachName, 1, 0))->m_physics;

    unsigned int *f = &m_objControl;
    int b = (m_enabled != 0);
    if (((*f >> 3) & 1) != (unsigned int)b) {
        *f = (*f & 0xfffffff7) | ((b & 1) << 3);
        if ((*f & 8) == 0)
            *f = *f | 0x2000000;
    }
    b = (m_enabled != 0);
    if (((*f >> 2) & 1) != (unsigned int)b)
        *f = (*f & 0xfffffffb) | ((b & 1) << 2);
}

#include "CullingPlanes.h"   // IsSphereInside -- INLINED by the PC (proven 15u on cWeaponThunderBall)

// 0x004ba370 = cCamera::GetZOrder(const Vector*), which returns a **float** -- do not confuse it with
// cRenderer::GetZOrder 0x004bdf00, which returns an int. Both are called here, one per depth question.
struct cSteamCameraV { float GetZOrder(const Vector *v); };
extern cSteamCameraV *gCurrentCamera;   // 0x00679ef0
// The renderer's draw list @gpRenderer+0x7c; slot 0 submits a batch.
struct cSteamRenderListV { virtual void Submit(int mode, int a, void *obj, int z); };

// The object at cWaterFall+0xd8 is a cWaterSheet, asked through a no-argument thiscall.
//
// 2026-09-03: this carried `struct cWaterFallCapV { int Helper4f81b0(); };` under the note "UNROWED
// (checked by whatis AND by grepping src/ and include/), so it keeps the Helper<addr> convention".
// **THAT SEARCH CLAIM HAD EXPIRED.** 0x004f81b0 is rowed BYTE-DONE as `cWaterSheet::GetZOrder()`
// (src/water/Water.cpp) and declared canonically at include/Water.h:38. The class qualifier is what
// discriminates it from cCamera::GetZOrder(const Vector*) at 0x004ba370 -- a different class, not a
// conflict. Note the old comment also guessed the SEMANTICS wrong: it is a depth key, not "a count".
#include "Water.h"   // cWaterSheet::GetZOrder() 0x004f81b0 -- the real type behind cWaterFall+0xd8

// cWaterFall::Render()  (OG 0x004cfc00, 0xef = 81 insns, no padding -- the row's size was flagged
// UNVERIFIED by the 28i sweep and is CONFIRMED here by byte accounting; vtable slot 12).
// Owner Waterfalls.cpp, read from the row.
//
// **THE ENTRY GATE IS THE SAME PAIR cSteamPoint::Render USES DIRECTLY BELOW** -- the camera's own depth
// key for the position plus the radius must exceed 0.1f, then the culling-plane rejection. Only the
// offsets differ (radius @+0x4b8, position @+0x4cc). That whole guard, and the ~20-instruction cull
// loop, came free from include/CullingPlanes.h and the sibling in this very TU.
//
// SHAPES PINNED FROM --dump-og:
//  (1) **THE RADIUS IS A VARIABLE, NOT A LITERAL**: IsSphereInside's `negR = -radius` shows up as
//      `fld [edi+1208]` / `fchs` / `fstp [esp+8]`, and the function's opening `push ecx` is exactly
//      that one 4-byte slot. A literal radius would fold the negation away and drop the `fchs`.
//  (2) THE CAMERA IS HOISTED into a local even though the OG loads 0x00679ef0 twice -- the sibling
//      records that removing the hoist measured WORSE (15v: 68.4 -> 57.1), so it is kept.
//  (3) THE DEPTH KEY IS BUILT BY CLAMPING, not computed in one go: it starts at the literal 1, is
//      replaced by `cRenderer::GetZOrder(model + 156) - 2` when the model exists, then capped at
//      `Helper4f81b0() - 1`, then floored at 0. Three separate guarded adjustments.
//  (4) +0xd4 IS TESTED BEFORE THE CAMERA CALL AND RE-READ AFTER THE CULL -- an early-return guard,
//      then a fresh load for the model walk.
void cWaterFall::Render()
{
    if (*(void **)((char *)this + 0xd4) == 0)
        return;

    char *cam = (char *)gCurrentCamera;
    Vector *pos = (Vector *)((char *)this + 0x4cc);
    if (gCurrentCamera->GetZOrder(pos) + *(float *)((char *)this + 0x4b8) > 0.1f
     && IsSphereInside(*(float *)((char *)this + 0x4b8), cam, pos)) {
        char *obj = *(char **)((char *)this + 0xd4);
        void *cap = *(void **)((char *)this + 0xd8);

        int z = 1;
        char *model = *(char **)(obj + 0x48);
        if (model != 0)
            z = gpRenderer->GetZOrder((const Vector *)(model + 156)) - 2;

        if (cap != 0) {
            int lim = ((cWaterSheet *)cap)->GetZOrder() - 1;
            if (z > lim)
                z = lim;
        }
        if (z < 0)
            z = 0;

        ((cSteamRenderListV *)*(void **)((char *)gpRenderer + 0x7c))->Submit(5, 0, this, z);
    }
}

// cSteamPoint::Render()  (OG 0x004d0890, 0xa8; vtable slot 12) -- three gates before the steam jet is
// submitted. First an LOD/behind-camera test: the camera's own depth key for the jet position @+0x124,
// plus the jet's radius @+0x130, must exceed 0.1f. Then the same culling-plane rejection
// cWeaponThunderBall::Render uses, on that position and radius. Only then is it keyed into the draw list
// -- and note the depth key comes from a DIFFERENT point, @+0x8c, not the position that was culled.
void cSteamPoint::Render()
{
    // The camera IS hoisted into a local even though the OG loads 0x00679ef0 TWICE. **Removing the hoist
    // to honour Rule 6 was MEASURED WORSE (15v): 68.4% -> 57.1%.** Rule 6 says the OG's re-read is real,
    // but it does not follow that a source-level cache reproduces worse code -- here it reproduces better.
    char *cam = (char *)gCurrentCamera;
    Vector *pos = (Vector *)((char *)this + 0x124);
    if (gCurrentCamera->GetZOrder(pos) + *(float *)((char *)this + 0x130) > 0.1f
     && IsSphereInside(*(float *)((char *)this + 0x130), cam, pos)) {
        // gpRenderer is loaded TWICE by the OG (Rule 6) -- and unlike ThunderBall there is no `z -= 10`.
        int z = gpRenderer->GetZOrder((const Vector *)((char *)this + 0x8c));
        ((cSteamRenderListV *)*(void **)((char *)gpRenderer + 0x7c))->Submit(5, 0, this, z);
    }
}

// cRegisterWaterFall::cRegisterWaterFall()  (OG 0x004cfe10, 0x1a bytes; `ret` at 0x004cfe29, then SIX
// `90` before MakeGameObj at 0x004cfe30). ORACLE: LR2.MAP 7982/7985 list gRegisterWaterFall and
// pRegisterWaterFall in `Waterfalls.cpp`, this TU.
//
// The seventh instance of the 0x1a registration idiom (cRegisterMiniFig 0x0043c590, cRegisterFlare
// 0x0043c5e0, cRegisterFlareCircle 0x0043c730, cRegisterSkeleton 0x004c2d70, cRegisterSpinner
// 0x004d7840, cRegisterSea 0x004ff860, cRegisterLightning 0x004fdcc0): run the cClassRegistration base
// ctor with the registry name, then overwrite the base vtable with this class's own.
//
// The pushed literal is at 0x0054aaf8 and READS "cWaterFall".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj immediately after pushes 0x4dc, the cWaterFall
// object size this header already records.
//
// **NOT DONE: this TU also owns gRegisterSteamPoint (LR2.MAP 8010), a SECOND registry whose initializer
// has NOT been located. cRegisterSteamPoint is still a bare struct.**
extern int cRegisterWaterFall_vt;    // 0x00536958 -- slots NOT read

inline cRegisterWaterFall::cRegisterWaterFall()
    : cClassRegistration((char *)"cWaterFall")
{
}

cRegisterWaterFall gRegisterWaterFall;   // 0x0067b6d8

// cRegisterSteamPoint::cRegisterSteamPoint()  (OG 0x004d0af0, 0x1a bytes; `ret` at 0x004d0b09, then SIX
// `90` before MakeGameObj at 0x004d0b10). ORACLE: LR2.MAP 8010 lists gRegisterSteamPoint in
// `Waterfalls.cpp` -- the SECOND registry this TU owns.
//
// Same 0x1a idiom as gRegisterWaterFall above. The pushed literal is at 0x0054ab1c and READS
// "cSteamPoint". **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj immediately after pushes 0x150, the cSteamPoint
// object size this header already records.
//
// **THE TWO REGISTRY GLOBALS OF THIS TU ARE ADJACENT: 0x0067b6b8 (SteamPoint) and 0x0067b6d8
// (WaterFall), 0x20 apart. That is a WITHIN-TU fact only -- registries of DIFFERENT TUs remain
// scattered (0x0056ccb0-trio, 0x0067a3f8, 0x0067bb40, 0x006f9ac0, 0x006f99d0).**
extern int cRegisterSteamPoint_vt;   // 0x005369bc -- slots NOT read

inline cRegisterSteamPoint::cRegisterSteamPoint()
    : cClassRegistration((char *)"cSteamPoint")
{
}

cRegisterSteamPoint gRegisterSteamPoint;   // 0x0067b6b8

// ============================================================================
// cWaterFall::FindWaterfallEdges(int)  --  OG 0x004ce7a0, 0x7de = 2014 bytes, thiscall, `ret 4`.
// PS2 twin FindWaterfallEdges__10cWaterFallFi @0x00325E90 (LR2.MAP:18378, PS2 size 0xa34 -- a PS2
// size, NOT the PC extent). Evidence:
//   docs/evidence/_audit/evidence-004ce7a0-FindWaterfallEdges-pkt2-2026-10-17.md  (+ its section 14
//   adjudication, which is what fixes the 0x4f000000 seed as 2147483648.0f and NOT FLT_MAX).
//
// What it does: resolve the attach target (this+0xd4) -> holder(+0x48) -> registry(+8), set bit 5 of
// byte +6 of every vertex of every sub-object, then -- while the source locks -- collect up to 16
// 28-byte edge records (+0x2dc) taken from the vertices whose Y is within 0.05 of the lowest Y and
// which do not coincide with a record already kept; each record's normal is the source normal
// flattened to XZ and unitised, or (0,1,0) when degenerate. The records are then ordered by a
// swap-sort (farthest-from-origin first, then repeatedly the record nearest its predecessor), every
// position and normal is rotated by the holder's quaternion, offset by a 12-byte base position, and
// chained into a running total edge length (+0x4ac, x0.999) plus a per-record distance (+0x18). An
// AABB min/max gives a padded half-extent radius (+0x4b8) and a centre (+0x4cc..+0x4d4). Finally the
// total is clamped to [10,50], the +0x0ac factor to [0,1], and (clampedTotal * clampedFactor * 0.02)
// drives the three particle-bank counts (+0x4bc even-rounded, +0x4c0, +0x4c4 x2).
//
// The `edge` argument is NOT read anywhere in the body (no [ebp+8] reference in the whole 0x7de);
// both callers pass this+0xa4 (`edgeCount`). Return type stays void (TODO: unattested by LR2.MAP,
// which demangles parameters only -- the PS2 twin is void and both PC callers discard EAX).

// ---- local views (the vcall receiver's CLASS is not named by the oracle, so every name below is
// OURS and stays in this TU) -----------------------------------------------
// Reached by registry+0x0C -> +0x10 -> +0x0C; it is the receiver of all EIGHT vcalls in this body.
// TODO(unattested): class name. The PS2 twin dispatches the same five logical operations at
// +0x38/+0x0c/+0x60/+0x68/+0x10 -- the known PC+4/PC+8 skew, recorded as a mismatch and
// deliberately NOT modelled (no invented sub-object).
struct cWaterEdgeSourceV {
    virtual void    p00();
    // +0x04. The push ORDER in the OG is 0, 1, 0, 0 (0x004CE88A..890), so the C argument list reads
    // (0, 0, 1, 0); the body requires the result == 1. Roles TODO (unattested).
    virtual int     Lock(int a, int b, int c, int d);
    virtual void    Unlock(int a);                      // +0x08
    virtual void    p0C();  virtual void p10();  virtual void p14();  virtual void p18();
    virtual void    p1C();  virtual void p20();  virtual void p24();  virtual void p28();
    virtual void    p2C();
    virtual int     GetVertexCount();                   // +0x30
    virtual void    p34();  virtual void p38();  virtual void p3C();  virtual void p40();
    virtual void    p44();  virtual void p48();  virtual void p4C();  virtual void p50();
    virtual Vector *GetVertex(int index);               // +0x54  world position (x/y/z)
    virtual Vector *GetNormal(int index);               // +0x5C  the raw normal
};

// The edge record is NOT defined in this TU any more. include/Waterfalls.h now carries
// sWaterfallEdge { x, y, z, nx, ny, nz, dist } -- 7 dwords = 0x1c, no padding -- and types
// cWaterFall::edges[16] with it, so this file has no private view of the record and no cast.
// The access census, the stride proof and the [inferred]-name caveat live on the header record.
// History: this TU grew its own duplicate view while the header still claimed a 16-byte interior.
// That contradiction was escalated as E1, adjudicated 2026-10-20 in
// docs/evidence/Waterfalls.cpp/adjudicate-waterfalls-h-record-plus08-2026-10-20.md, and the header
// was corrected 2026-10-20 under the build lock -- escalation E1 is CLOSED.
// sWaterfallEdge must STAY POD: MSVC6 only emits the OG's `mov ecx,7` + `rep movsd` whole-record
// swaps for a bitwise-copiable struct, so it must NOT grow a Vector member or a ctor.
// WFREC indexes the member rather than going through a named pointer local -- the OG materialises
// `lea edi,[ebx+000002DCh]` inline at each site and has no spare slot for a pointer.
#define WFREC(k) (this->edges[k])

// One vertex of a sub-object. ONLY the 0x3c stride and the flag byte at +6 are proven
// (0x004CE85C `or byte ptr [eax+edi+6],20h` with edi stepping by 3Ch); the rest is padding.
// TODO(unattested): the real vertex layout.
struct sWaterEdgeVertex {
    unsigned char pad0[6];
    unsigned char flags;      // +0x06  bit 5 (0x20) is set by this function
    unsigned char pad1[0x35];
};

// One entry of the registry's sub-object array, stride 0x14 (0x004CE87B `add edx,14h`):
// vertex count @+0x08, vertex array @+0x10. The two leading dwords are TODO.
struct sWaterEdgeBank {
    int               pad00[2];
    int               vertexCount;      // +0x08
    sWaterEdgeVertex *verts;            // +0x10
};

// The registry behind attachA -> +0x48 -> +0x08: sub-object array @+0x0C, count @+0x20.
struct cWaterEdgeRegistryV {
    int             pad00[3];
    sWaterEdgeBank *banks;              // +0x0C
    int             pad0C[3];
    int             bankCount;          // +0x20
};

// Squared distance between two records. EVERY term is a repeated subexpression on purpose: the OG
// spills the three differences into the shared temp area at [ebp-18h..-10h] and keeps no dx/dy/dz
// local, so MSVC6 must be allowed to CSE them the same way here.
// NOTE the x,y,z term order matches the OG product order in pass D (dx^2, then dy^2, then dz^2).
#define WFDIFF2(a, b) ((WFREC(a).x - WFREC(b).x) * (WFREC(a).x - WFREC(b).x) \
                     + (WFREC(a).y - WFREC(b).y) * (WFREC(a).y - WFREC(b).y) \
                     + (WFREC(a).z - WFREC(b).z) * (WFREC(a).z - WFREC(b).z))

// This TU's absolute-value helper. The OG does NOT call fabs(): it type-puns the float in its own
// stack slot and clears bit 31 (`mov ecx,[ebp-4]` / `and ecx,7FFFFFFFh` / `mov [ebp-4],ecx`), which
// is what an inline helper taken BY VALUE produces. Same idiom as CarFAbs in src/car/LegoCar.cpp.
static inline float WFAbs(float f)
{
    *(int *)&f &= 0x7fffffff;
    return f;
}

extern "C" double sqrt(double x);   // CRT; intrinsic under /O2 -- a bare fsqrt, no call
#pragma intrinsic(sqrt)

void cWaterFall::FindWaterfallEdges(int edge)
{
    // Declaration order follows the OG frame, shallow slot first; the OG frame is `sub esp,98h` =
    // 152 = 7 x 4 (registry/i/j/source/vertexCount/bestDist/bestIndex) + 4 x 12 (maxBound/normal/
    // minBound/base) + 36 (Matrix) + 28 (record) + 12 of expression temps at [ebp-18h..-10h].
    // TODO(frame): `v` and `spread` are NOT in that tally -- the OG keeps the GetVertex result in
    // EAX and the spawn-scale product in the dead [ebp-0Ch] slot. They are locals here because
    // MSVC6 /O2 will not keep either in a register across their uses; see the residual note.
    int                registry;      // OG [ebp-4]
    int                i;             // OG [ebp-8]
    int                j;             // OG [ebp-0Ch] -- ONE variable: the mark-loop byte offset, the
                                      // dedupe index, the sort's outer counter AND the final product
    Vector             maxBound;      // OG [ebp-24h..-1Ch]; overwritten in place with the half-extents
    cWaterEdgeSourceV *source;        // OG [ebp-28h]
    int                vertexCount;   // OG [ebp-2Ch]
    Vector             normal;        // OG [ebp-38h..-30h]
    float              bestDist;      // OG [ebp-3Ch]
    int                bestIndex;     // OG [ebp-40h]
    Vector             minBound;      // OG [ebp-4Ch..-44h]
    Vector             base;          // OG [ebp-58h..-50h]
    Matrix             orientation;   // OG [ebp-7Ch..-59h]
    sWaterfallEdge     swap;          // OG [ebp-98h..-7Dh]
    Vector            *v;             // GetVertex result (never spilled by the OG)
    float              spread;        // the spawn-scale product (OG reuses [ebp-0Ch])

    (void)edge;                                    // never read -- see the header comment

    // ---- resolve the attach target. A null registry handle means "nothing to do"; a handle whose
    // +0x48 holder has no +0x08 object CLEARS the handle before returning (0x004ce7ca).
    if (this->attachA == 0)
        return;
    registry = *(int *)(*(int *)((char *)this->attachA + 0x48) + 0x08);
    if (registry == 0) {
        this->attachA = 0;
        return;
    }

    // The two sort accumulators are initialised HERE in the OG (0x004ce7d8 and 0x004ce7fc), long
    // before the sort that reads them -- MSVC emits an initializer at its statement position, so the
    // original spelled them in this order. bestIndex = 0 is also "slot 0 wins if nothing beats it".
    bestIndex = 0;

    source      = (cWaterEdgeSourceV *)*(int *)(*(int *)(*(int *)(registry + 0x0C) + 0x10) + 0x0C);
    orientation = *(const Quaternion *)(*(int *)((char *)this->attachA + 0x48) + 0x8C);

    bestDist    = 0.0f;                            // 0.0 seeds the MAXIMISING pass below
    base        = *(const Vector *)(*(int *)((char *)this->attachA + 0x48) + 0x9C);
    vertexCount = source->GetVertexCount();

    this->recordCount     = 0;
    this->minYAccumulator = 2147483648.0f;         // 0x4f000000 == 2^31, NOT FLT_MAX (packet 14.1)

    // ---- mark every vertex of every sub-object: or 0x20 into byte +6 of each 0x3C-stride vertex.
    // Deliberately no bank/vertex pointer locals: the OG re-reads [bank+8], [bank+0x10] and
    // [registry+0x20] INSIDE the loops (0x004CE859/5C/64/73), which is what repeated member selects
    // cost, while the 0x14 and 0x3C strides come out strength-reduced.
    for (i = 0; i < ((cWaterEdgeRegistryV *)registry)->bankCount; i++)
        for (j = 0; j < ((cWaterEdgeRegistryV *)registry)->banks[i].vertexCount; j++)
            ((cWaterEdgeRegistryV *)registry)->banks[i].verts[j].flags |= 0x20;

    if (source->Lock(0, 0, 1, 0) == 1) {
        // ---- pass A: the lowest Y over all vertices (min-reduce on the MEMBER, read every time)
        for (i = 0; i < vertexCount; i++) {
            v = source->GetVertex(i);
            if (v->y < this->minYAccumulator)
                this->minYAccumulator = v->y;
        }

        // ---- pass B: keep up to 16 DISTINCT vertices that lie on that lowest plane
        for (i = 0; i < vertexCount; i++) {
            if (this->recordCount >= 16)
                continue;
            v = source->GetVertex(i);   // NOTE the OG keeps the POINTER, not a copy
            if (WFAbs(this->minYAccumulator - v->y) >= 0.05f)
                continue;
            for (j = 0; j < this->recordCount; j++) {
                if (WFAbs(v->x - WFREC(j).x) >  1e-4f) continue;
                if (WFAbs(v->y - WFREC(j).y) >  1e-4f) continue;
                if (WFAbs(v->z - WFREC(j).z) <= 1e-4f) break;   // coincides with record j
            }
            if (j != this->recordCount)
                continue;                                       // a duplicate of a record already kept

            WFREC(this->recordCount).x = v->x;
            WFREC(this->recordCount).y = v->y;
            WFREC(this->recordCount).z = v->z;
            normal = *source->GetNormal(i);
            normal.y = 0.0f;                                    // flatten to XZ before unitising
            if (normal.x * normal.x + normal.z * normal.z > 0.01f)
                normal.Normalise();
            else
                normal = Vector(0.0f, 1.0f, 0.0f);
            WFREC(this->recordCount).nx = normal.x;
            WFREC(this->recordCount).ny = normal.y;
            WFREC(this->recordCount).nz = normal.z;
            this->recordCount++;
        }

        // ---- pass C: the record FARTHEST from the origin moves to slot 0 (bestDist seeds 0.0).
        // The squared length is a repeated subexpression, NOT a local: the OG keeps it on the FPU
        // stack (`fcomp st(1)` then `fstp [ebp-3Ch]`) and never reserves a slot for it.
        for (i = 0; i < this->recordCount; i++) {
            if (bestDist < WFREC(i).x * WFREC(i).x + WFREC(i).z * WFREC(i).z + WFREC(i).y * WFREC(i).y) {
                bestDist  = WFREC(i).x * WFREC(i).x + WFREC(i).z * WFREC(i).z + WFREC(i).y * WFREC(i).y;
                bestIndex = i;
            }
        }
        swap    = WFREC(0);
        WFREC(0) = WFREC(bestIndex);
        WFREC(bestIndex) = swap;

        // ---- pass D: chain order -- for each slot in turn, the record nearest its predecessor.
        // The three differences live in the shared 12-byte temp area at [ebp-18h..-10h]; no dx/dy/dz
        // locals (the OG frame has no room for them).
        for (j = 1; j < this->recordCount; j++) {
            bestDist  = 2147483648.0f;
            bestIndex = 0;
            for (i = j; i < this->recordCount; i++) {
                if (bestDist > WFDIFF2(i - 1, i)) {
                    bestDist  = WFDIFF2(i - 1, i);
                    bestIndex = i;
                }
            }
            swap            = WFREC(j);
            WFREC(j)        = WFREC(bestIndex);
            WFREC(bestIndex) = swap;
        }

        // ---- pass E: rotate + offset every record, chain the distances, track the AABB
        this->totalEdgeLength = 0.0f;
        minBound = Vector(2147483648.0f, 2147483648.0f, 2147483648.0f);
        maxBound = Vector(-2147483648.0f, -2147483648.0f, -2147483648.0f);
        for (i = 0; i < this->recordCount; i++) {
            Vector *pos = (Vector *)&WFREC(i).x;      // in place, exactly like the OG (`mov ecx,edi`)
            Vector *nrm = (Vector *)&WFREC(i).nx;
            *pos *= orientation;                      // 0x004A4E00 Vector::operator*=(const Matrix&)
            *nrm *= orientation;
            pos->x = pos->x + base.x;
            pos->y = pos->y + base.y;
            pos->z = pos->z + base.z;
            WFREC(i).dist = 0.0f;
            if (i > 0) {
                WFREC(i).dist = (float)sqrt(WFDIFF2(i, i - 1));
                this->totalEdgeLength = this->totalEdgeLength + WFREC(i).dist;
            }
            if (minBound.x > WFREC(i).x) minBound.x = WFREC(i).x;
            if (minBound.y > WFREC(i).y) minBound.y = WFREC(i).y;
            if (minBound.z > WFREC(i).z) minBound.z = WFREC(i).z;
            if (maxBound.x < WFREC(i).x) maxBound.x = WFREC(i).x;
            if (maxBound.y < WFREC(i).y) maxBound.y = WFREC(i).y;
            if (maxBound.z < WFREC(i).z) maxBound.z = WFREC(i).z;
        }

        // ---- the padded bounding sphere. The half-extents are stored BACK INTO maxBound's slots.
        this->totalEdgeLength = this->totalEdgeLength * 0.999f;      // 0x0053694C
        maxBound.x = (maxBound.x - minBound.x) * 0.5f;
        maxBound.y = (maxBound.y - minBound.y) * 0.5f;
        maxBound.z = (maxBound.z - minBound.z) * 0.5f;
        this->vecCC[0] = minBound.x;
        this->vecCC[1] = minBound.y;
        this->vecCC[2] = minBound.z;
        // term order x, z, y -- the same x/z/y order pass C uses
        this->radius = (float)sqrt((maxBound.x + 2.0f) * (maxBound.x + 2.0f)
                                 + (maxBound.z + 2.0f) * (maxBound.z + 2.0f)
                                 + (maxBound.y + 4.0f) * (maxBound.y + 4.0f));
        this->vecCC[0] = this->vecCC[0] + maxBound.x;
        this->vecCC[1] = this->vecCC[1] + maxBound.y;
        this->vecCC[2] = this->vecCC[2] + maxBound.z;
        source->Unlock(0);
    }

    // ---- the spawn-scale cascade. Both clamps re-read their field on every comparison, which is
    // what a nested ternary over a member costs under MSVC6 -- the value is NOT stored back.
    spread = ((this->totalEdgeLength >= 50.0f) ? 50.0f
              : ((this->totalEdgeLength <= 10.0f) ? 10.0f : this->totalEdgeLength))
           * ((this->f_ac >= 1.0f) ? 1.0f
              : ((this->f_ac <= 0.0f) ? 0.0f : this->f_ac))
           * 0.02f;
    this->spawnCountA = (int)(spread * 32.0f) & ~1;   // forced EVEN
    this->spawnCountB = (int)(spread * 32.0f);        // recomputed, NOT masked
    this->spawnCountC = (int)(spread * 64.0f);
}

