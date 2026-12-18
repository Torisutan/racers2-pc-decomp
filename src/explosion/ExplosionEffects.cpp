// ExplosionEffects.cpp — the explosion EFFECT classes (PC reconstruction).
// PS2 oracle: Explosion Effects.cpp. See include/Explosion.h for layout + anchors.
// Backend: base (SP6 9782) /O2 — pinned by first clean match.
//
// RENAMED FROM Explosion.cpp AT t1252, AND THE OLD HEADER LINE WAS STALE IN THE SAME BREATH: it
// read "PS2 oracle: Explosion Manager.cpp / Explosion Effects.cpp", but Explosion Manager.cpp was
// split out into ExplosionManager.cpp back at t247. One compiland, one src file.
//
// ⭐ THE RENAME ALSO COLLAPSED A FICTIONAL SECOND PATH. Seven rows carried
// `src = src/effects/ExplosionEffects.cpp`, A FILE THAT HAS NEVER EXISTED, and all seven attest
// `Explosion Effects.cpp` exactly as the bodies here do. They are not a second TU: their addresses
// INTERLEAVE with this file's across one contiguous span 0x00471180..0x004730e0 with nothing else
// between — cExplosionFireball::Initiate 0x004712c0 sits between this file's Render 0x00471280 and
// the next class, and cExplosionScreenFlash::Initialise 0x00472e30 sits immediately before this
// file's own Reinitialise 0x00472f70. All 31 rows now name this file.
//
// ⚠ The seven collapsed rows are IDENTIFIED, not implemented — they are planned additions HERE,
// which is what a `src` on an unreconstructed row means. Nothing was moved and nothing was written.

#include "SoundEffect.h"   // cSoundEffect::StartSound (slot 13) on m_sound
#include "FloatToInt.h"   // FloatToInt (attested header inline; LR2.MAP lists a copy for Explosion Effects.cpp)
#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830
#include "Explosion.h"
#include "Overlay.h"      // sOverlayUV: two floating-point texture coordinates
#include "MenuItems.h"    // gOverlayManager (0x00655228) -- cExplosionScreenFlash::Initialise grabs its overlay
#include "GenMobile.h"     // cGeneralMobileFadable -- the debris boulder @+0x1f4 (GetPosition = cMobilePhysics slot 5)
#include "MobilePhysics.h"  // cAtomPhysics::PhysicsDeltaMS
#include "PoolConstants.h"
#include "RenderObject.h"   // cBoulderObject::Render
#include "Models.h"   // cBoulderObject::Render
#include "ActiveLights.h"   // cBoulderObject::Render
#include "RenderContext.h"   // cBoulderObject::Render
#include "Random.h"        // cRandomWrapper::GetRandomWrapper
#include "MathsConstants.h"

// The effect vtables: vt_cExplosionRenderer in ExplosionManager.h, the two subclasses' in ExplosionEffects.h.
#include "ExplosionManager.h"
#include "ExplosionEffects.h"


// --- cExplosionFireball small virtuals (repeating template across the effect subclasses) ---

// cExplosionFireball::Initialise()  (OG 0x00471180, 0x08 bytes) — clear the particle handle.
void cExplosionFireball::Initialise()
{
    particle = 0;
}

// cExplosionFireball::Reinitialise()  (OG 0x00471190, 0x1a bytes) — return the live particle to
// the global manager, then clear the handle. PS2 twin cExplosionFireball::Reinitialise 0x002ebab0.
void cExplosionFireball::Reinitialise()
{
    gParticleManager.FreeParticle(particle);
    particle = 0;
}

// cExplosionFireball::Shutdown()  (OG 0x004718c0, 0x05 bytes) — tail-call the virtual Reinitialise
// (vtable slot 5): `mov eax,[ecx]; jmp [eax+0x14]`.
void cExplosionFireball::Shutdown()
{
    ((cEffectObj *)this)->Reinitialise();
}

// cExplosionFireball::Init4712c0(const Vector&, float, int, int)  (OG 0x004712c0, 0x18a; PS2 0x002ebcd0) -- arm
// the fireball: lifetime in physics steps (count * scale ms), a 16.16 cursor stepping through `count` atlas
// frames over `scale` ms, then claim a particle: 5x5 quad, size 2, full white, additive, at m_pos, slightly
// pulled toward the camera. Update() then builds the first frame's UVs.
void cExplosionFireball::Init4712c0(const Vector &pos, float scale, int count, int host)
{
    field18 = 0;
    m_pos = pos;
    field1c = FloatToInt(((count * scale) * 0.001f) * cAtomPhysics::PhysicsFPS);
    field20 = 0;
    int step;
    if (scale > g_zero52f2f0)
        step = FloatToInt(cAtomPhysics::PhysicsDeltaMS / scale * g_65536_5325a4);
    else
        step = 0;
    field24 = step;
    field28 = count << 16;
    field2c = host;
    particle = gParticleManager.GetParticle();
    if (particle != 0) {
        particle->m_f38 = 5.0f;
        particle->m_f3c = 5.0f;
        particle->m_size = 2.0f;
        unsigned char c = FloatToInt(255.0f);
        cBGRA tint;
        tint.a = c;
        tint.b = c;
        tint.g = c;
        tint.r = c;
        particle->m_tint = tint;
        particle->m_pos = m_pos;
        sOverlayUV corners[2] = { {0.0f, 1.0f}, {1.0f, 0.0f} };
        sParticleTex uv;
        uv.handle = -1;
        uv.m_uv[0] = corners[0];
        uv.m_uv[1] = corners[1];
        particle->m_tex = uv;
        particle->m_mode = TRANSPARENCY_ADDITIVE;
        particle->m_vel = Vector(0.0f, 0.0f, 0.0f);
        particle->m_depthBias = -0.005f;
    }
    Update();
}

// cExplosionFireball::Render()  (OG 0x00471280, 0x31) — submit the live particle to the device.
// The standard two-call effect-render template, third instance after cFireWork (FireWorks.cpp:56)
// and cGeyser (Geyser.cpp:46). SHAPES PINNED FROM --dump-og:
//  (1) EARLY-OUT on `particle` (+0x08), which is then RE-READ for the DrawBatch argument
//      (`mov eax,[esi+8]` appears twice) — never cached in a local.
//  (2) gpRenderer is LOADED TWICE (`mov ecx,[0x549dfc]` before GetZOrder and again after it
//      returns). The NAMED LOCAL is what keeps the second load below the helper call: nesting
//      GetZOrder inside the argument list lets MSVC hoist device/vtable above it (Geyser.cpp).
//  (3) +0x0c is a `Vector` — from GetZOrder's ORACLE-ATTESTED signature (Renderer.h:57-62),
//      reached by offset cast rather than by widening the modelled struct.
//  (4) mode 2 (FireWorks/Geyser both pass 4), and the effect argument is the PARTICLE, not `this`.
void cExplosionFireball::Render()
{
    if (particle != 0) {
        int v = gpRenderer->GetZOrder(&m_pos);
        gpRenderer->device->DrawBatch(2, 0, particle, v);
    }
}


extern "C" double sqrt(double x);   // intrinsic under /O2 -- compiles to a bare `fsqrt`, no call
#pragma intrinsic(sqrt)
#include "Camera.h"   // gCurrentCamera (0x00679ef0) + cCamera::m_affectsWorld (+0x1cc)
// 0x0052f49c (= 0.25f, PoolConstants.h:56) is NOT declared as an extern here on purpose -- see the
// commutation lever recorded on cExplosionFireball::Update below; this TU spells it as a LITERAL.

// The 20-byte block Update writes into the particle at +0x20: one dword copied straight from the
// effect's +0x2c, then a UV rectangle built from the animation cursor. TU-LOCAL and POSITIONAL --
// nothing attests the field names, and the only evidence for the grouping is the `rep movsd` (ecx=5)
// that copies all five dwords into the particle in one go.
struct sFireballUV {
    int   tex;   // +0x00  <- effect +0x2c, unchanged
    float u0;    // +0x04
    float v0;    // +0x08
    float u1;    // +0x0c  = u0 + 0.25f
    float v1;    // +0x10  = v0 - 0.25f
};

// cExplosionFireball::Update()  (OG 0x004711b0, 0xcd; vtable slot 1) -- per-frame: age the fireball,
// free it when its life runs out, otherwise advance a 16.16 animation cursor and rebuild the
// particle's UV rectangle from it. Returns 0 when the effect is dead, 1 while it is live.
//
// SHAPES PINNED FROM THE LISTING:
//  (1) THE PARTICLE IS READ ONCE (`mov edx,[esi+8]`) and kept in edx all the way to the closing
//      `lea edi,[edx+0x20]` -- a NAMED LOCAL, not the repeated member read Render uses.
//  (2) THE LIFE TEST IS `!=`, on the PRE-INCREMENTED counter: `inc eax` / `cmp eax,ecx` /
//      `mov [esi+0x18],eax` / `jnz`.
//  (3) THE WRAP IS THE 40z RING FORM -- store the sum first, then `if (v >= wrap) v -= wrap;`
//      (`jl` past the subtract, so SIGNED).
//  (4) `sar 0x10` + `and 3` and `sar 0x12` read two fields out of the same 16.16 cursor, which is
//      RE-LOADED from +0x20 after the wrap rather than reused from the register holding the sum.
//  (5) THE 20-BYTE STORE IS ONE STRUCT ASSIGNMENT (`rep movsd`, ecx = 5), and u1/v1 are built by
//      READING BACK u0/v0 from the local (`fld [esp+0x10]` / `fld [esp+0x14]`), not from the x87
//      stack -- so they are member reads in the source, not shared subexpressions.
//  (6) **THE 0.25f MUST BE A LITERAL, NOT AN `extern float`.** Written as
//      `uv.u1 = uv.u0 + g_quarter52f49c;` VC6 COMMUTES the addition and emits `fld [global]` /
//      `fadd [esp+16]` -- the mirror of the OG's `fld [esp+16]` / `fadd [global]`. Writing the
//      operands the other way round in the source changes NOTHING (measured: identical output), so
//      it is a canonicalisation, not source order. With a LITERAL the source order survives. The
//      subtractions never showed it because `-` does not commute.
int cExplosionFireball::Update()
{
    sParticleTex uv;
    uv.handle = 0;

    cParticle *p = particle;
    if (p == 0)
        return 0;

    if (++field18 == field1c) {
        gParticleManager.FreeParticle(p);
        particle = 0;
        return 0;
    }

    field20 += field24;
    if (field20 >= field28)
        field20 -= field28;

    uv.handle = field2c;
    int c = field20;
    uv.u0 = (float)((c >> 16) & 3) * 0.25f;
    uv.v0 = g_one52f2d0 - (float)(c >> 18) * 0.25f;
    uv.u1 = uv.u0 + 0.25f;
    uv.v1 = uv.v0 - 0.25f;
    p->m_tex = uv;
    return 1;
}

// cExplosionScreenFlash::Render()  (OG 0x00472ff0, 0xd7 = 76 insns, no padding -- CONFIRMED by byte
// accounting; vtable slot 2). Owner Explosions.cpp, read from the row.
//
// Fade the full-screen flash overlay by the camera's distance from the blast.
//
// **BUILD VARIANT: /Oy- . The OG opens `push ebp` / `mov ebp,esp` / `sub esp,20` -- the 26d/28g
// frame-pointer signature. 20 bytes is exactly the Vector copy (12) + the float temp + the int.**
//
// SHAPES PINNED FROM --dump-og:
//  (1) THE POSITION IS COPIED BY VALUE, not used through the returned pointer: the OG moves three
//      INTEGERS into [ebp-20]/[ebp-16]/[ebp-12] and then `fld`s them back as floats. That is a
//      whole-Vector assignment (27v/28l), and the int-register route is the 28c/28e lever.
//  (2) THE CAMERA'S +0x58 IS AN EMBEDDED SUB-OBJECT, dispatched through slot 5 -- `lea ecx,[eax+88]`
//      paired with `mov eax,[eax+88]` from the SAME base, exactly 28n's test. The former sDebrisPosVT view
//      declared above for cExplosionSmokingDebris is the same shape at the same offset and slot, so
//      it is REUSED rather than duplicated.
//  (3) THE LENGTH IDIOM IS ALREADY SOLVED IN THE TREE: src/camera/CinematicOperator.cpp:651 uses
//      `(float)sqrt(dz*dz + dy*dy + dx*dx)` under `#pragma intrinsic(sqrt)` and its comment records
//      the very sequence seen here (`fld st(0)` / `fmul st,st(1)` / `fld st(2)` / `fmul st,st(3)` /
//      `faddp` / `fld st(3)` / `fmul st,st(4)` / `faddp` / `fsqrt`). Summation order is dz, dy, dx.
//  (4) THREE EXITS, and their targets were computed by hand: the camera guard jumps PAST the
//      `fstp st(0)` (nothing is on the x87 stack yet) into the hide tail; the `+0x20 != 1` guard
//      jumps straight to the epilogue with NO hide call at all; and only the `fcom` guard lands ON
//      the `fstp st(0)`, because there the faded value is still live and must be popped.
void cExplosionScreenFlash::Render()
{
    if (gCurrentCamera->m_affectsWorld == 0) {
        overlay->SetVisibility(0);
        return;
    }
    if (m_hasPos != 1)
        return;

    Vector p = *gCurrentCamera->GetPosition();
    float dx = p.x - m_pos.x;
    float dy = p.y - m_pos.y;
    float dz = p.z - m_pos.z;
    float d2 = dz * dz + dy * dy + dx * dx;

    float dist;
    if (d2 > 0.01f)
        dist = (float)sqrt(d2);
    else
        dist = g_zero52f2f0;

    float a = (g_one52f2d0 - dist / m_range) * m_level;
    if (a > g_zero52f2f0) {
        float t = a * 255.0f;
        overlay->SetAlpha((int)t);
        overlay->SetVisibility(1);
    } else {
        overlay->SetVisibility(0);
    }
}

// --- cExplosionSmokingDebris ---

// The debris render object at +0x1f4 EMBEDS a sub-object at +0x58 whose first dword is its own vptr.
// The OG proves it is embedded rather than a pointer: it takes the ADDRESS with `lea ecx,[eax+88]`
// while loading the vptr with `mov eax,[eax+88]` -- both from the same base. A pointer member would
// have loaded the pointer once instead. Slot 5 (+0x14) hands back the debris position.
// (The former sDebrisPosVT view is gone: both callers use the real classes' GetPosition.)

// cExplosionSmokingDebris::Render()  (OG 0x00472490, 0x33 = 19 insns, no padding -- the row's size was
// flagged UNVERIFIED by the 28i sweep and is CONFIRMED here by byte accounting; vtable slot 2).
// Owner Explosions.cpp, checked from the row rather than assumed from the class name.
//
// The PLAIN two-call render template (28h, third instance in this TU) with one twist: the position
// argument is not a field but the return of a VIRTUAL CALL on that embedded sub-object.
//
// SHAPES: (1) the NAMED LOCAL for the depth key is load-bearing -- it keeps the SECOND `gpRenderer`
// load BELOW the GetZOrder call; nesting the call in DrawBatch's argument list lets MSVC hoist the
// device load above it (Geyser.cpp measured 13 control-flow diffs from exactly that).
// (2) ONE exit, no guards, so no shared-vs-separate epilogue question arises here.
void cExplosionSmokingDebris::Render()
{
    int v = gpRenderer->GetZOrder(m_debris->GetPosition());
    gpRenderer->device->DrawBatch(4, 0, this, v);
}

// cExplosionSmokingDebris::Initialise()  (OG 0x00472110, 0x0f bytes) — clear the whole particle
// array; the constant-size fill compiles to `rep stosd`. PS2 twin 0x002ed350.
void cExplosionSmokingDebris::Initialise()
{
    for (int i = 0; i < 110; i++)
        particles[i] = 0;
}

// cExplosionSmokingDebris::Shutdown()  (OG 0x004725a0, 0x26 bytes) — free every one of the 110
// particle slots (fixed-count down-counter do-while). PS2 twin 0x002ed9b0.
void cExplosionSmokingDebris::Shutdown()
{
    cParticle **p = particles;
    int i = 110;
    do {
        gParticleManager.FreeParticle((cParticle *)*p);
        *p = 0;
        p++;
        i--;
    } while (i != 0);
}

// Three TU-local views for call shapes THIS function makes that no shared header models. They are
// cast-only (no object of any of them is ever constructed), so they cannot perturb any layout.
//


extern "C" double sin(double);
extern "C" double cos(double);
#pragma intrinsic(sin)   // /Oi: bare `fsin` / `fcos`, no CRT call -- the body has ZERO libc calls
#pragma intrinsic(cos)

// cExplosionSmokingDebris::Initiate(const Vector&,cModel*,float,int,int,float,float)
//   (OG 0x004725d0, 0x32c bytes, `ret 0x1c`; PS2
//    Initiate__23cExplosionSmokingDebrisFRC6VectorP6cModelfiiff). Arm one pooled debris element:
//    seed its velocity and angular velocity, aim it, hand it its model, and wake it up.
//
// SEMANTICS. The burst direction is a point on a sphere: `azim` is an azimuth, `polar` a polar angle
// offset by PI so that a zero `spread` lands the debris straight UP, and `scale` is the speed. Each
// of the eight RNG draws is guarded by the wrapper flag at +0x48 -- with the flag clear the game runs
// DETERMINISTIC and the draw is a hard 0.0f, so a deterministic build gets a straight-up burst with no
// jitter at all. `lifetime` is turned into a count of physics STEPS via PhysicsDeltaMS, and the step
// count selects one of two regimes: stepping debris spins at -1 with a 50.0f ceiling, non-stepping
// debris uses 0xffff8000 and 10.0f. `spin` is packed as (spin << 16) - 1 at +0x1e0.
//
// SHAPES PINNED FROM THE OG (all eight are load-bearing -- see the iteration log):
//  (1) THE JITTER IS THE FIRST STATEMENT. Its fld/fmul runs before the prologue pushes have finished
//      and its fstp is the last thing before the lifetime test; a fifth of `scale` (0.2f is a POOL
//      LITERAL -- as an `extern float` VC6 canonicalises the global into the fld and mirrors the OG).
//  (2) THE +0x1d8 ZERO STORE IS BEFORE THE LIFETIME TEST, not with the other five zero stores after it.
//  (3) FLOAT->INT IS FloatToInt: the PS2 twin inlines its +-0.49999 body, the PC its fld/fistp body
//      (no __ftol call anywhere in the body).
//  (4) THE STEP TEST IS `cmp eax,ebx` / six stores / `jz`: the flags are set SIX instructions before the
//      branch that consumes them, so the six stores must sit between the test and the branch.
//  (5) FIVE OF THE EIGHT DRAWS ARE STORED AND THREE ARE CONSUMED ON THE x87 STACK (sites 2, 5 and 8).
//      Site 5 feeds the x component and site 8 the second Vector's x, so those two draws are INLINE in
//      the expression that uses them; sites 3/4 and 6/7 are locals declared in the order the OG CALLS
//      them, which is NOT the order they are used.
//  (6) `twoPi` IS `pi + pi` ON A GLOBAL: the self-add (`fadd st,st`) survives only if the operand is a
//      non-foldable lvalue -- with a literal the whole thing folds to one constant and the fadd vanishes.
//  (7) BOTH VECTORS ARE WHOLE-STRUCT ASSIGNMENTS: the OG builds a 12-byte temp and copies it across
//      dword-wise through a `lea` cursor, and reads each component back out of the temp -- three
//      independent `fstp [esi+disp]` stores would be a different function.
//  (8) THE TAIL ORDER IS LOAD-BEARING: SetPosition, then the model/float handoff, then
//      ToggleDebrisObject(1), and ONLY THEN the 110-slot clear (rep stosd), the position copy, and the
//      VIRTUAL Update (`call [vptr+4]` -- a direct call would emit an e8 and break the tail).
void cExplosionSmokingDebris::Initiate(const Vector &pos, cModel *model, float lifetime,
                                       int spin, int count, float scale, float spread)
{
    float jitter = scale * 0.2f;
    m_1d8 = 0;

    int step;
    if (lifetime > g_zero52f2f0) {
        step = FloatToInt((cAtomPhysics::PhysicsDeltaMS / lifetime) * g_65536_5325a4);
    } else {
        step = 0;
    }

    m_animStep = step;
    m_animWrap = (spin << 0x10) - 1;
    m_texHandle = count;
    m_1c0 = 0;
    m_1c8 = 0;
    m_1d0 = 0;
    if (step != 0) {
        m_1cc = 50.0f;
        m_1d4 = -1;
        m_1c4 = (float)cAtomPhysics::PhysicsFPS * g_20_531894;
        m_sound->StartSound();   // cSoundEffect slot 13 (+0x34)
    } else {
        m_1cc = 10.0f;
        m_1d4 = 0xffff8000;
        m_1c4 = (float)cAtomPhysics::PhysicsFPS * g_ten52f3e4;
    }

    // ONE wrapper local, EIGHT separate calls: the OG calls GetRandomWrapper once per draw and keeps it
    // in EAX for both the flag test and the `mov ecx,eax` that feeds rand(). One call for the whole
    // function would be a different function, and eight locals would blow the 0x38 frame.
    cRandomWrapper *w;
    w = cRandomWrapper::GetRandomWrapper();
    float twoPi = g_pi532d3c + g_pi532d3c;
    float azim = (w->m_randomEnabled == 0)
               ? 0.0f : w->a0.rand() * twoPi;
    w = cRandomWrapper::GetRandomWrapper();
    float polar = ((w->m_randomEnabled == 0)
                ? 0.0f : w->a0.rand() * spread) + g_pi532d3c;
    w = cRandomWrapper::GetRandomWrapper();
    float jx = (w->m_randomEnabled == 0)
             ? 0.0f : w->a0.rand() * jitter;
    w = cRandomWrapper::GetRandomWrapper();
    float jy = (w->m_randomEnabled == 0)
             ? 0.0f : w->a0.rand() * jitter;

    // Velocity, world space. cos() is of azim for z and of polar for y -- NOT the same argument twice,
    // and the y term negates the PRODUCT (`fchs` after the multiply, not after the cos). The x draw is
    // INLINE because the OG leaves that one on the x87 stack instead of storing it.
    cMobilePhysics *mp = m_debris;
    w = cRandomWrapper::GetRandomWrapper();
    float dx = ((w->m_randomEnabled == 0) ? 0.0f : w->a0.rand() * jitter);
    float sp = sin(polar);
    Vector vel(sin(azim) * sp * scale, -(cos(polar) * scale), cos(azim) * sp * scale);
    vel.x += dx;
    vel.y += jy;
    vel.z += jx;
    mp->m_linMomentum = vel;
    mp->m_linMomentum *= mp->m_mass;
    mp->UpdateVelAndw();

    // Angular velocity, LOCAL space: three draws times ten, then the whole vector is transformed by the
    // inverse of the object's matrix at +0xd8. The draws run z, y, x but the vector is built (x, y, z),
    // and only the last one is consumed off the x87 stack.
    w = cRandomWrapper::GetRandomWrapper();
    float wz = (w->m_randomEnabled == 0) ? 0.0f : w->a0.rand() * g_ten52f3e4;
    w = cRandomWrapper::GetRandomWrapper();
    float wy = (w->m_randomEnabled == 0) ? 0.0f : w->a0.rand() * g_ten52f3e4;
    mp = m_debris;
    w = cRandomWrapper::GetRandomWrapper();
    mp->m_angMomentum =
        Vector((w->m_randomEnabled == 0) ? 0.0f : w->a0.rand() * g_ten52f3e4,
               wy, wz);
    Matrix inv;
    inv.Invert(mp->m_matD8);
    mp->m_angMomentum *= inv;
    mp->UpdateVelAndw();

    ((cMobilePhysics *)m_debris)->SetPosition(pos);
    m_debris->m_renderObject->m_model = model;
    m_debris->m_occlRadius = m_debris->m_renderObject->m_model->m_radius;
    ToggleDebrisObject(1);

    for (int i = 0; i < 110; i++)
        particles[i] = 0;
    m_pos = pos;
    ((cEffectObj *)this)->Update();
}

// cExplosionBlastRing::Initialise()  (OG 0x00471b80, 0x3d bytes) — reset all 24 ring-segment
// records to the default pattern. Floats (1.0f) stored as their integer bit pattern held in a
// register, matching OG's `mov ecx,0x3f800000` + reuse. PS2 twin 0x002ec9e0.
void cExplosionBlastRing::Initialise()
{
    sRenderQuad *q = m_quads;
    int i = 0x18;
    do {
        q->m_material = -1;
        q->v[0].u = 0.0f;
        q->v[1].u = 1.0f;
        q->v[2].u = 0.0f;
        q->v[3].u = 1.0f;
        q->v[0].v = 0.0f;
        q->v[1].v = 0.0f;
        q->v[2].v = 1.0f;
        q->v[3].v = 1.0f;
        q->m_mode = 4;
        q++;
        i--;
    } while (i != 0);
}

// cExplosionBlastRing::Update()  (OG 0x00471bc0, 0x62 bytes; PS2 0x002ecab0) — per-frame ring advance:
// bump the phase float @+0xa94 by its rate @+0xaa0 (kept live on the x87 stack for the final test), bump
// the alpha float @+0xaa4 by @+0xaa8, advance the int cursor @+0xaac by @+0xab0 wrapping at @+0xab4, then
// report still-alive = (phase @+0xa94 < limit @+0xa98). Operand order matches OG's fld/fadd (rate first);
// the int-wrap compare is `aac >= ab4` (aac left) to match OG `cmp eax,edx; jl`.
// PAL 0x2ecab0 fixes the member-update order. PC 0x471bc0 tests the less-than flag,
// returning zero on its fall-through path and one at the branch target. Keep the
// explicit not-less-than exit (including the PC unordered comparison behavior).
// SP5: all 24 instructions byte-identical after replacing the former synthetic phase local.
int cExplosionBlastRing::Update()
{
    m_radius = m_radius + m_growth;
    m_aa4 = m_aa4 + m_aa8;
    m_cursor += m_cursorStep;
    if (m_cursor >= m_cursorWrap)
        m_cursor -= m_cursorWrap;
    if (!(m_radius < m_maxRadius))
        return 0;
    return 1;
}

// cExplosionBlastRing::Render()  (OG 0x00471c30, 0x308 = 776 bytes / 243 insns, no data in the tail --
// 8 bytes of 0x90 pad and the next body is Initiate 0x00471f40; PS2 twin 0x002ecb20, LR2.MAP:17675).
// Vtable slot 2 of the effect family (0x00532ea0 holds this address). __thiscall, no args, plain ret.
//
// Two loops over a 50-Vector STACK array (0x258 of the 0x280 frame): loop 1 lays out a closed 25-angle
// ring at inner radius +0xa94 and outer radius +0xa94 + +0xa9c, one fsin/fcos pair feeding both radii;
// loop 2 scatters 4 vertices per ring-segment record (stride 0x70, base +0x08 -- FOUR bytes earlier than
// the header comment's +0x0c, which is the same bytes seen from the other side) plus a per-vertex colour,
// then submits each record: cRenderer::GetZOrder(&record.pos[0]) + sRenderContext::DrawBatch(3, 0, rec, z)
// on gpRenderer->device (+0x7c). Both calls are INSIDE the 24-iteration loop.
//
// SHAPES THAT ARE LOAD-BEARING (each one is an instruction sequence, not a style choice):
//  (1) THE ANGLE STEP IS COMPUTED, NOT FOLDED: fld [0x00532d3c] / fadd st(0),st / fmul [0x00532d50] is
//      three instructions off two POOLED slots. Any literal 2*PI/24 mints a different .rdata slot and
//      collapses the three to one -- a real diff, not a cosmetic one.
//  (2) `this` STAYS IN ECX: +0xa94 is dereferenced INSIDE loop 1 (fmul [ecx+a94] twice per iteration) and
//      three more times in the fade block. Hoisting the radius into a local swaps four operands.
//  (3) THE Y COMPONENT IS A SELF-MOVE, twice per iteration (load the dword just stored, store it back).
//      PS2 renders the same two slots as pfVar2[1] = pfVar2[1] + 0.0. No fadd on PC -- keep it a dword copy.
//  (4) THE FADE VALUE LIVES IN TWO SLOTS and the float->int + sign-test + 0xff clamp block appears TWICE
//      with the byte scales between them. A shared helper or one hoisted int collapses ~20 instructions.
//  (5) THE COLOUR SCALE IS BYTE-WISE ON STACK LOCALS: dword read + `and 0xff` (never movzx), `shr 8`
//      (so the product must be UNSIGNED), byte write-back into the SAME local -- which is why both
//      cBGRA values are COPIED into locals first. Member order is r, g, b, a; memory order is b, g, r, a.
//  (6) The NAMED GetZOrder local keeps the second gpRenderer load below the call (see :63 and Geyser.cpp).
//  (7) BUILD VARIANT: /QIfist. The OG converts both fades with a bare `fistp` (round-to-nearest) and the
//      extent has ZERO CRT calls; without /QIfist the same C emits two `call @__ftol`. Precedent in this
//      very file is the row at 0x00472ff0.
void cExplosionBlastRing::Render()
{
    int cur = m_cursor >> 16;                       // 16.16 cursor -- SIGNED (OG uses `sar`)
    int material = m_materials[cur];        // fetched ONCE per frame
    float angStep = (g_pi532d3c + g_pi532d3c) * g_24th532d50;
    float outer = m_width + m_radius;
    float half = g_half52f408 * m_maxRadius;   // OG: fld [ecx+a98] THEN fmul the pool 0.5f
    Vector ring[50];

    if (m_follow != 0)                   // a follow-target refreshes the centre in place
        m_centre = *m_follow;

    Vector *centre = &m_centre;
    float angle = g_zero52f2f0;
    Vector *p = ring;
    int i = 25;                                     // 25 angles x 2 radii = a CLOSED ring (v25 == v0)
    do {
        float sn = sin(angle);
        *p = *centre; p++;                          // the cursor advances BEFORE the in-place updates,
        p[-1].y = p[-1].y;                          // so every write below is [cursor-disp] (note (3))
        *p = *centre; p++;
        float cs = cos(angle);
        float sri = sn * m_radius;
        float cri = cs * m_radius;     // the two COSINE products are SPILLED ([ebp-10]/[ebp-28])
        p[-2].x = p[-2].x + sri;                    // while the two SINE products stay on the x87 stack, so
        p[-2].z = p[-2].z + cri;                    // four frame slots and the drain depend on this shape
        float sro = sn * outer;
        float cro = cs * outer;
        p[-1].y = p[-1].y;
        p[-1].x = p[-1].x + sro;
        p[-1].z = p[-1].z + cro;
        angle = angle + angStep;
        i--;
    } while (i != 0);

    float fadeA, fadeB;
    if (m_radius < half)
        fadeA = g_one52f2d0;
    else
        fadeA = g_one52f2d0 - (m_radius - half) / half;
    fadeB = fadeA = fadeA * g_255_52f89c;    // ONE x87 value, TWO frame slots (OG: fst + fstp)

    cBGRA ca = m_colour1;
    cBGRA cb = m_colour2;

    // THE CONVERSION IS BARE `fistp DWORD` (round-to-nearest), no CRT call: the dev inline FloatToInt
    // (include/FloatToInt.h). A C cast lowers to `fistp QWORD` under /QIfist on every back-end.
    int ia = FloatToInt(fadeA);
    if (ia & (int)0x80000000)              // OG: test eax,0x80000000 / jz -- an explicit MASK test,
        ia = 0;                            // not `< 0` (that form emits test eax,eax / jge)
    else if ((unsigned)ia > 255u)          // OG: cmp eax,255 / jbe -- UNSIGNED upper bound
        ia = 255;
    ca.r = (unsigned char)(((unsigned)ca.r * (unsigned)ia) >> 8);
    ca.g = (unsigned char)(((unsigned)ca.g * (unsigned)ia) >> 8);
    ca.b = (unsigned char)(((unsigned)ca.b * (unsigned)ia) >> 8);
    ca.a = (unsigned char)(((unsigned)ca.a * (unsigned)ia) >> 8);

    int ib = FloatToInt(fadeB);
    if (ib & (int)0x80000000)              // OG: test eax,0x80000000 / jz -- an explicit MASK test,
        ib = 0;                            // not `< 0` (that form emits test eax,eax / jge)
    else if ((unsigned)ib > 255u)          // OG: cmp eax,255 / jbe -- UNSIGNED upper bound
        ib = 255;
    cb.r = (unsigned char)(((unsigned)cb.r * (unsigned)ib) >> 8);
    cb.g = (unsigned char)(((unsigned)cb.g * (unsigned)ib) >> 8);
    cb.b = (unsigned char)(((unsigned)cb.b * (unsigned)ib) >> 8);
    cb.a = (unsigned char)(((unsigned)cb.a * (unsigned)ib) >> 8);

    sRenderQuad *rec = m_quads;
    Vector *src = ring + 3;
    int k = 24;
    do {
        rec->v[0].pos = src[-2];          // outer, angle k
        rec->v[1].pos = src[0];           // outer, angle k+1
        rec->v[2].pos = src[-3];          // inner, angle k
        rec->v[3].pos = src[-1];          // inner, angle k+1
        rec->m_material = material;
        for (int j = 0; j < 4; j++)
            rec->v[j].colour = (j & 2) ? ca : cb;
        int z = gpRenderer->GetZOrder(&rec->v[0].pos);
        gpRenderer->device->DrawBatch(3, 0, rec, z);
        src += 2;
        rec++;
        k--;
    } while (k != 0);
}
// --- cExplosionScreenFlash (thin overlay-driver) ---

// cExplosionScreenFlash::Initialise()  (OG 0x00472e30, 0x13d; PS2 0x002ee770) -- grab the full-screen flash
// overlay: a unit quad (0,0)-(1,1), untextured (handle -1, UVs (0,1)-(1,0)), colour 0xffff8000, mode 3 on
// layer 0, and keep it hidden until Init4730e0 arms it.
void cExplosionScreenFlash::Initialise()
{
    sOverlayProps props;
    props.pos.x = 0.0f;
    props.pos.y = 0.0f;
    props.far_corner.x = 1.0f;
    props.far_corner.y = 1.0f;
    props.at10.x = 0.0f;
    props.at10.y = 0.0f;
    props.at18.x = 1.0f;
    props.at18.y = 1.0f;
    props.colour28 = 0xffff8000;
    props.d2c = 0xffffffff;
    props.u_min = 0.0f;
    props.v_min = 1.0f;
    props.u_max = 1.0f;
    props.v_max = 0.0f;
    props.angle40 = 0.0f;
    props.i44 = 3;
    props.d48 = 0;
    props.layer = 0;
    overlay = gOverlayManager.GetOverlay(props);
    overlay->SetVisibility(0);
}

// cExplosionScreenFlash::Reinitialise()  (OG 0x00472f70, 0x0b bytes) — overlay->Reset(0). PS2 0x2ee960.
void cExplosionScreenFlash::Reinitialise()
{
    overlay->SetVisibility(0);   // 0x004b2e20 cOverlay::SetVisibility
}

// cExplosionScreenFlash::Shutdown()  (OG 0x004730d0, 0x08 bytes) — tail-call overlay->Shutdown():
// `mov ecx,[ecx+8]; jmp 0x004b2e00`.
void cExplosionScreenFlash::Shutdown()
{
    overlay->Free();   // 0x004b2e00 cOverlay::Free
}

// cExplosionScreenFlash::Update()  (OG 0x00472f80, 0x65 bytes; PS2 0x2ee970) -- age the screen flash:
// while the level at +0x0c is still positive, push it to the overlay as an 8-bit alpha, keep the
// overlay visible, subtract one fade step and report still-active; otherwise hide the overlay and
// report dead.
//
// NAME BY PS2 ORDER between two ROWED anchors of the same class (Reinitialise 0x2ee960 -> Update
// 0x2ee970 -> Render 0x2eea50 on PS2; 0x00472f70 -> HERE -> 0x00472ff0 on PC), corroborated by arity:
// the OG ends in a BARE `ret`, matching the no-arg `Update__21cExplosionScreenFlashFv` symbol. The
// other unrowed no-arg candidates do not fit that slot -- Initialise is 492 PS2 bytes and the ctor 48.
//
// The +0x0c / +0x10 field roles are ATTESTED by Init4730e0 above, which stores its `a` parameter at
// +0x0c and its `fadeStep` at +0x10; raw casts here match this TU's existing style.
//
// The float->int is the dev inline FloatToInt (include/FloatToInt.h): `fstp [ebp-4]; fld [ebp-4];
// fistp [ebp-8]` through stack slots, NOT `__ftol` -- which is what forces the `push ebp; mov ebp,esp`
// frame. Same helper as cEffectFlameTrails::Reset in src/effects/FlameTrail.cpp.
//
// The `fcomp` is against a MEMORY operand and the only register-form x87 byte in the body is
// `df e0` (fnstsw ax), which the operand-form triage permits.
int cExplosionScreenFlash::Update()
{
    if (m_level > 0.0f) {
        overlay->SetAlpha((unsigned char)FloatToInt(m_level * 255.0f));   // 0x004b3050 cOverlay::SetAlpha
        overlay->SetVisibility(1);             // 0x004b2e20 cOverlay::SetVisibility
        m_level = m_level - m_fadeStep;
        return 1;
    }
    overlay->SetVisibility(0);
    return 0;
}

// cExplosionScreenFlash::Init4730e0(unsigned, float, float, const Vector *, float)
// (OG 0x004730e0, 0x57 bytes, ends 0x00473137 then NINE `90`) -- arm the flash: recolour the overlay,
// store the fade parameters, and latch the world position when one is supplied.
//
// `ret 0x14` = five dword arguments, exactly the declaration Explosion.h already carried and exactly
// what InitiateScreenFlash forwards.
//
// THE FIRST ARGUMENT IS PASSED BY VALUE AND ITS ADDRESS IS TAKEN: `lea eax,[esp+8]` (the parameter
// SLOT, not a value loaded out of it) feeding `mov ecx,[esi+8]` / `call 0x004b3040`. 0x004b3040 is
// cOverlay::SetColour(const cBGRA &) -- byte-matched in src/overlay/Overlay.cpp -- so the reference
// binds directly to this function's own by-value colour. That INDEPENDENTLY CONFIRMS 31r's deferred
// refinement (the oracle spells parameter 1 `cBGRA` BY VALUE, not `unsigned`); the four bytes are
// identical either way, so the declaration is left alone and the cast carries the type.
//
// THE SOURCE STORES IN PARAMETER ORDER; THE OG'S EMITTED ORDER IS A ROTATION OF IT. MSVC loads all
// three into eax/ecx/edx before writing any of them back, and in doing so emits them as
// +0x24, +0x0c, +0x10 -- i.e. emitted[0] = source[2], emitted[1] = source[0], emitted[2] = source[1].
// Writing the OG's *emitted* order into the source was the one probe this function needed (78.6% ->
// 100.0%): it produced the same rotation applied twice. Read the rotation, then invert it.
//
// The position copy is a WHOLE-VECTOR ASSIGNMENT: three INTEGER register moves through a
// `lea ecx,[esi+0x14]` cursor, with the +0x20 flag store SCHEDULED BETWEEN the second and third
// element. Fields are reached by offset cast, the same idiom Render() already uses on this class.
void cExplosionScreenFlash::Init4730e0(cBGRA colour, float a, float fadeStep, const Vector *at,
                                       float out)
{
    overlay->SetColour(colour);
    m_level = a;
    m_fadeStep = fadeStep;
    m_range = out;
    if (at != 0) {
        m_pos = *at;
        m_hasPos = 1;
    } else {
        m_hasPos = 0;
    }
}

// --- cExplosionHotFragments small virtuals (particle-array variants of the template) ---

// The motion fields of a hot-fragment particle. TU-LOCAL and POSITIONAL: cParticle is a spine type
// whose body is modelled as `char _pad[0x60]`, and nothing attests these names -- the roles come
// only from cExplosionHotFragments::Update's arithmetic (a velocity integrated into a position).
struct sFragMotion {
    float vx, vy, vz;   // +0x00 .. +0x08
    float pad0c;        // +0x0c
    float px, py, pz;   // +0x10 .. +0x18
};

// cExplosionHotFragments::RenderDirectly(void*)  (OG 0x004716e0, 0x1d9; PS2 0x002ec270) -- draw every hot
// fragment in one particle batch. Brightness envelope over the burst: the first quarter of `life` fades a
// steady glow out while the shimmer fades in; up to 65% only the shimmer shows; the last 35% fades it out.
// Sixteen tints step the shimmer phase by 2pi/16 from `fade`; fragment i takes tint i & 15.
void cExplosionHotFragments::RenderDirectly(void *)
{
    float phase = fade;
    float glowScale, shimmer, glow;
    float rise = life * 0.25f;
    if (rise > age) {
        glowScale = 1.0f;
        shimmer = age / rise;
        glow = 1.0f - shimmer;
    } else {
        float hold = life * 0.65f;
        if (hold > age) {
            glow = 0.0f;
            shimmer = 1.0f;
        } else {
            float k = (age - hold) / (life * 0.35f);
            glowScale = 0.0f;
            shimmer = 1.0f - k;
            glow = k;
        }
    }
    glow = glow * glowScale;
    cBGRA tints[16];
    for (int i = 0; i < 16; i++) {
        tints[i] = m_colour;
        tints[i] *= ((float)sin(phase) * 0.5f + g_half52f408) * shimmer + glow;   // the pooled 0.5 on the add stops VC6 factoring to (sin + 1) * 0.5
        phase = (PI + PI) * 0.0625f + phase;
    }
    gpRenderer->SetRenderPipeline(RENDER_PIPELINE_BEGIN_PARTICLES);
    cParticle **p = particles;
    gpRenderer->SetupParticleRendering((*p)->m_tex.handle, (*p)->m_mode, ((*p)->m_f38), ((*p)->m_size));
    for (int j = 0; j < count; j++, p++) {
        (*p)->m_tint = tints[j & 15];
        gpRenderer->RenderParticle(**p);
    }
    gpRenderer->SetRenderPipeline(RENDER_PIPELINE_END_PARTICLES);
}

// cExplosionHotFragments::Update()  (OG 0x004714d0, 0xf3; vtable slot 1) -- age the burst; when it
// outlives its lifetime free every particle and report dead, otherwise integrate each particle and
// advance the fade. Returns 0 when the effect is finished, 1 while it is live.
//
// SHAPES PINNED FROM THE LISTING:
//  (1) THE AGE IS COMPARED IN THE REGISTER: `fld [+0xfb8]` / `fadd [1.0]` / **`fst`** (not `fstp`)
//      / `fcomp [+0xfbc]`. That is the 41s/42i tell for a NAMED LOCAL that is also stored.
//  (2) `test ah,1` is C0, so `jnz` means LESS -- and it jumps to the INTEGRATE path, which makes the
//      FALL-THROUGH arm the free-everything one. The `if` body is therefore `age >= life`.
//  (3) THE FREE LOOP IS cExplosionHotFragments::Reinitialise's LOOP, VERBATIM (that function is
//      byte-matched above): guard `count > 0`, do/while over an induction pointer, count re-read
//      after the call because the call may clobber it.
//  (4) 0x005309d4 = 0x3f7d70a4 = 0.99f and 0x00532d4c = 0x3a03126f = 0.0005f. Both are spelled as
//      LITERALS, not extern floats -- see the 42l commutation lever recorded on
//      cExplosionFireball::Update: an `extern float` on the right of a commutative x87 op gets
//      COMMUTED and mirrors the OG's operand order.
//  (5) THE GRAVITY ADD IS COMPONENT-WISE ON ALL THREE AXES. The OG adds 0.0f to x and to z, which
//      appears as a plain GP `mov edi,[eax]` / `mov [eax],edi` round trip -- writing only the y
//      update would be semantically identical and could never byte-match.
//
// **NOT A MATCH: 87.1%% skeleton / 100.0%% control flow, 71 vs 76 instructions (42m).** Two shapes
// are unsolved and THREE spellings of the gravity block have been measured:
//   (a) `g->vx = g->vx + 0.0f;`  -> VC6 FOLDS IT AWAY ENTIRELY (85.9%%, 73 insns)
//   (b) `g->vx = g->vx;`         -> ALSO ELIMINATED, but one instruction tighter elsewhere (87.1%%)
//   (c) a `Vector` local round trip (`Vector nv = *g; nv.y -= 0.0005f; *g = nv;`) -> allocates a
//       12-byte frame and collapses to 74.0%% / CF 93.3%%. WORST OF THE THREE -- do not retry.
// The OG's four GP moves for the x and z components therefore come from a spelling that VC6 cannot
// prove is a self-store, and none of the three tried is it.
//   The second residual is the FIRST position add: the OG emits `fld [eax+16]` / `fadd [eax]`
// (DESCENDING displacement) while the other two components come out ASCENDING, which is what VC6
// canonicalises member+member to -- and it canonicalises ours the same way. So the OG's first
// statement is NOT a plain `px = px + vx`.
int cExplosionHotFragments::Update()
{
    float t = age + 1.0f;
    age = t;
    if (t >= life) {
        int i = 0;
        cParticle **p = particles;
        if (count > 0) {
            do {
                gParticleManager.FreeParticle(*p);
                *p = 0;
                i++;
                p++;
            } while (i < count);
        }
        count = 0;
        return 0;
    }

    int j = 0;
    cParticle **q = particles;
    if (count > 0) {
        do {
            sFragMotion *m = (sFragMotion *)*q;
            j++;
            q++;
            m->px = m->px + m->vx;
            m->py = m->vy + m->py;
            m->pz = m->vz + m->pz;
            sFragMotion *d = (sFragMotion *)q[-1];
            d->vx = d->vx * 0.99f;
            d->vy = d->vy * 0.99f;
            d->vz = d->vz * 0.99f;
            sFragMotion *g = (sFragMotion *)q[-1];
            g->vx = g->vx;
            g->vy = g->vy - 0.0005f;
            g->vz = g->vz;
        } while (j < count);
    }
    fade = fadeRate + fade;
    return 1;
}

// cExplosionHotFragments::Initialise()  (OG 0x00471450, 0x30 bytes) — clear all live particle slots.
void cExplosionHotFragments::Initialise()
{
    int i = 0;
    cParticle **p = particles;
    if (count > 0) {
        do {
            *p = 0;
            i++;
            p++;
        } while (i < count);
    }
    count = 0;
}

// cExplosionHotFragments::Reinitialise()  (OG 0x00471480, 0x42 bytes) — free every live particle,
// then clear. PS2 twin cExplosionHotFragments::Reinitialise 0x002ebfb0.
void cExplosionHotFragments::Reinitialise()
{
    int i = 0;
    cParticle **p = particles;
    if (count > 0) {
        do {
            gParticleManager.FreeParticle(*p);
            *p = 0;
            i++;
            p++;
        } while (i < count);
    }
    count = 0;
}

// cExplosionHotFragments::Initiate(const Vector&,float,float,int,int,cBGRA,float)  (OG 0x004718d0, 0x2a3;
// PS2 0x002ec5a0) -- arm the burst: centre, tint (forced opaque), lifetime and shimmer rate, then claim up to
// `count` particles (fewer below detail level 8, never over the 1000 slots). Each fragment is a `size` quad at
// the centre flying out along a random direction on the sphere at `speed`, plus a per-axis jitter of a fifth
// of the speed. Same velocity construction as cExplosionSmokingDebris::Initiate below.
void cExplosionHotFragments::Initiate(const Vector &pos, float speed, float life, int host, int count,
                                      cBGRA colour, float size)
{
    float jitter = speed * 0.2f;
    m_pos = pos;
    size = size * 0.25f;
    this->life = life;
    m_colour = colour;
    m_colour.a = 0xff;
    age = 0;
    fade = 0;
    fadeRate = g_pi532d3c * g_four5303a4 * cAtomPhysics::PhysicsDeltaTime;
    if (gpRenderer->m_detailLevel < 8)
        count = FloatToInt((1.0f - (8 - gpRenderer->m_detailLevel) * 0.09f) * count);
    if (count > 1000)
        count = 1000;

    int i;
    cParticle **slot = particles;
    for (i = 0; i < count; i++) {
        cParticle *p = gParticleManager.GetParticle();
        *slot = p;
        if (p == 0)
            break;
        cRandomWrapper *w = cRandomWrapper::GetRandomWrapper();
        float oy = cRandomWrapper::GetRandomWrapper()->a1.rand() * jitter;
        float ox = cRandomWrapper::GetRandomWrapper()->a1.rand() * jitter;
        float oz = w->a1.rand() * jitter;
        (*slot)->m_f38 = size;
        (*slot)->m_f3c = size;
        (*slot)->m_size = 0.05f;
        (*slot)->m_pos = m_pos;
        sOverlayUV corners[2] = { {0.0f, 1.0f}, {1.0f, 0.0f} };
        sParticleTex uv;
        uv.handle = host;
        uv.m_uv[0] = corners[0];
        uv.m_uv[1] = corners[1];
        (*slot)->m_tex = uv;
        (*slot)->m_mode = TRANSPARENCY_ADDITIVE;
        float azim = (g_pi532d3c + g_pi532d3c) * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat();
        float polar = (g_pi532d3c + g_pi532d3c) * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat();
        float sp = sin(polar);
        Vector vel(sin(azim) * sp * speed, -(cos(polar) * speed), cos(azim) * sp * speed);
        vel.x = ox + vel.x;
        vel.y = oy + vel.y;
        vel.z = oz + vel.z;
        (*slot)->m_vel = vel;
        slot++;
    }
    this->count = i;
    ((cEffectObj *)this)->Update();
}

// cExplosionSmokingDebris::Reinitialise()  (OG 0x00472120, 0x88 bytes; PS2 0x002ed380) — free and null all 110
// pooled particles (@+0x8), then restart the debris render object (@+0x1f4): make it visible (flag bit0 @+0x8),
// re-init it (vtable slot 4), reset its timers (@+0x180/+0x184), mark it dirty (bit22 @+0x8), and re-toggle it on.
void cExplosionSmokingDebris::Reinitialise()
{
    cParticle **p = particles;
    int i = 0x6e;
    do {
        gParticleManager.FreeParticle((cParticle *)*p);
        *p = 0;
        p++;
        i--;
    } while (i != 0);
    unsigned *flag = &m_debris->m_objControl;
    if ((*flag & 1) != 1)
        *flag = *flag & 0xfffffffe ^ 1;
    m_debris->InitialiseObject();
    cBoulderObject *obj = m_debris;
    obj->m_hitGround = 0;
    obj->m_fadeAmount = 0;
    unsigned *dirty = &m_debris->m_objControl;
    *dirty = *dirty | 0x400000;
    ToggleDebrisObject(0);
}

// cExplosionSmokingDebris::ToggleDebrisObject(int)  (OG 0x00472c80, 0xde bytes; PS2 0x002ee480) — show/hide the
// debris render object (@+0x1f4) and toggle its collision. on==1: clear the 3 hide-flag bits (8/4/2 @obj+8; when
// bit3 is cleared also set the always-on-top bit 0x2000000), enable collisions (@obj+0x60), reset timers
// (@+0x180/+0x184). else: set the 3 hide bits and disable collisions.
void cExplosionSmokingDebris::ToggleDebrisObject(int on)
{
    cBoulderObject *obj = m_debris;
    cCollisionObject *collObj = obj->m_collObj;
    if (on == 1) {
        unsigned flag = obj->m_objControl;
        if (flag & 8) {
            unsigned v = flag & 0xfffffff7;
            obj->m_objControl = v;
            if ((v & 8) == 0)
                obj->m_objControl = v | 0x2000000;
        }
        unsigned *p = &m_debris->m_objControl;
        if (*p & 4)
            *p = *p & 0xfffffffb;
        p = &m_debris->m_objControl;
        if (*p & 2)
            *p = *p & 0xfffffffd;
        cCollisionSystem::EnableCollisions(collObj);
        cBoulderObject *o = m_debris;
        o->m_hitGround = 0;
        o->m_fadeAmount = 0;
        return;
    }
    unsigned flag = obj->m_objControl;
    if ((flag & 8) != 8) {
        unsigned v = flag | 8;
        obj->m_objControl = v;
        if ((v & 8) == 0)
            obj->m_objControl = v | 0x2000000;
    }
    unsigned *p = &m_debris->m_objControl;
    if ((*p & 4) != 4)
        *p = *p | 4;
    p = &m_debris->m_objControl;
    if ((*p & 2) != 2)
        *p = *p | 2;
    cCollisionSystem::DisableCollisions(collObj);
}

// cExplosionSmokingDebris::RenderDirectly(void*)  (OG 0x004724d0, 0xcf bytes; PS2
// RenderDirectly__23cExplosionSmokingDebrisFPv 0x002ed870) -- draw the 110-slot debris particle bank.
// Open the batch (mode 5), SCAN for the first live particle and bind the batch from ITS parameters, then
// draw the remaining live particles from that point on -- with a per-particle texture setup when the
// debris object @+0x1dc is present, without it when it is not. Close with mode 6.
// The two `fld`/`fstp` pairs in the OG are float COPIES (by-value args to BeginBatch), not arithmetic.
// NOTE the scan and the draw loops SHARE their induction: the draw loop starts at whatever index the
// scan stopped at, and the OG derives its trip count as `0x6e - i` -- so they must be one `i`.
void cExplosionSmokingDebris::RenderDirectly(void *ctx)
{
    gpRenderer->SetRenderPipeline(RENDER_PIPELINE_BEGIN_PARTICLES);

    int i = 0;
    cParticle **slot = particles;
    for (; i < 0x6e; i++, slot++) {
        if (*slot != 0) {
            gpRenderer->SetupParticleRendering(m_texHandle, (*slot)->m_mode,
                                       (*slot)->m_f38, (*slot)->m_size);
            break;
        }
    }

    if (m_animStep == 0) {
        for (; i < 0x6e; i++, slot++) {
            if (*slot != 0)
                gpRenderer->RenderParticle(**slot);
        }
    } else {
        for (; i < 0x6e; i++, slot++) {
            if (*slot != 0) {
                SetupParticleTexture(*slot);
                gpRenderer->RenderParticle(**slot);
            }
        }
    }

    gpRenderer->SetRenderPipeline(RENDER_PIPELINE_END_PARTICLES);
}

// ---------------------------------------------------------------------------------------------
// cExplosionBlastRing::Initiate(const Vector&, float, float, float, int, float, int, int*, cBGRA, cBGRA,
// const Vector*)  (OG 0x00471f40, 0x1ca bytes; PS2 @0x2ed020) -- body-confirmed against the twin.
//
// Seed a blast-ring burst. The ring is anchored to `follow` when one is supplied and to `pos` otherwise --
// note it stores the POINTER at +0xac4 either way, so a following ring keeps tracking its target while a
// static one just keeps a copy of the position it was seeded from.
//
// The fade increment at +0xab0 is 16.16 FIXED POINT: PhysicsDeltaMS / lifetime gives the fraction consumed
// per physics step, and *65536 turns it into the increment a 16.16 accumulator adds each tick. A lifetime
// of 0 or less means "no fade" (increment 0) rather than a divide by zero.
//
// When BOTH colours are passed as 0 the ring picks one of three presets at random: red, green, or blue --
// each paired with a white-ish second colour except blue, which pairs with magenta. The RNG is the shared
// cRandomWrapper LCG, stepped inline here rather than through a helper.
void cExplosionBlastRing::Initiate(const Vector &pos, float radius, float width, float growth,
                                   float stored_aa8,
                                   float lifetime, int a, int *b, cBGRA c1, cBGRA c2,
                                   const Vector *follow)
{
    m_follow = follow;
    if (follow == 0)
        follow = &pos;
    // WHOLE-STRUCT ASSIGNMENT, pinned from the OG: it leas a base (`lea ecx,[esi+2696]`) and stores the
    // triple through [ecx+0]/[ecx+4]/[ecx+8] rather than three independent [esi+disp] stores.
    m_centre = *follow;
    m_aa4 = 0;
    // 31p: was `*(int *)... = flags` with an int parameter. Parameter 5 is a FLOAT (see the header),
    // so the store keeps the bit pattern instead of converting. This fn is REIMPLEMENTED with no
    // golden, so no byte evidence is disturbed; the change brings it into line with its own ps2_name.
    m_aa8 = stored_aa8;
    m_maxRadius = radius;
    m_width = width;
    m_cursor = 0;
    m_growth = radius / growth;
    m_radius = width * g_tenth52f3c8;

    // **34k PROBED THE DEAD-PARAMETER-SLOT LEVER HERE AND IT DOES NOT APPLY -- DO NOT RE-TRY IT.** The OG
    // parks this float temp in `radius`'s slot ([ebp+0xc]) and the converted int in `width`'s ([ebp+0x10]),
    // exactly the 34h/34i shape, but writing that in source changes NOTHING (56.7 both ways) and removing
    // the named locals as well makes it WORSE (50.0). **The `sub esp,8` ours emits and the OG does not is
    // NOT caused by these locals** -- it survives every combination -- so the frame difference has some
    // other source. Find that first; the operand slots are a consequence, not the cause.
    int step;
    if (lifetime <= g_zero52f2f0) {
        step = 0;
    } else {
        step = FloatToInt((cAtomPhysics::PhysicsDeltaMS / lifetime) * g_65536_5325a4);
    }
    m_cursorStep = step;
    m_cursorWrap = a << 0x10;
    m_materials = b;

    // **THE ZERO TEST IS A CONSTRUCTED OBJECT, NOT AN INTEGER 0 -- DECODED 34l, NOT YET REPRODUCED.**
    // The OG builds a zero cBGRA on the stack (four byte stores of BL into [ebp+0xc..0xf] -- the
    // `cBGRA(int)` ctor INLINED and constant-folded) and compares the dword against it, TWICE, once
    // per operand: 0x00471ffc for c1 and 0x0047201c for c2, reusing the same dead parameter slot both
    // times. That accounts for 8 of the ~16 instructions ours does not emit.
    // **PROBED IN 34l WITH ONE SHARED `cBGRA z0(0);` TEMPORARY: 56.7 -> 49.6 (ours 119 -> 123 insns).
    // The stores appear but in the wrong place and the whole tail cascades. DO NOT REPEAT THAT SPELLING.**
    // The OG constructs the temporary TWICE, in two non-overlapping scopes that share one slot -- that is
    // the shape to try next, and it has to be done WITHOUT adding named locals (see the frame note above).
    if (*(int *)&c1 == 0 && *(int *)&c2 == 0) {
        int pick = FloatToInt(cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * g_four5303a4);
        // TAIL DUPLICATION, pinned from the OG: each colour-preset arm ends with its OWN copy of the
        // vtable call and returns, rather than falling through to one shared tail.
        // SWITCH, pinned from the OG: the dispatch is `sub eax,ebx / jz / dec eax / jz / dec eax / jz`,
        // MSVC's dense-switch lowering, NOT an if/else-if comparand chain.
        switch (pick) {
        case 0:
            *(int *)&m_colour1 = -0x10000;
            *(int *)&m_colour2 = -0x100;
            Update();
            return;
        case 1:
            *(int *)&m_colour1 = -0xff0100;
            *(int *)&m_colour2 = -0x100;
            Update();
            return;
        case 2:
            *(int *)&m_colour1 = -0xffff01;
            *(int *)&m_colour2 = -0xff01;
            Update();
            return;
        default:
            *(int *)&m_colour1 = -0xffff01;
            *(int *)&m_colour2 = -0x100;
            Update();
            return;
        }
    }
    *(int *)&m_colour1 = *(int *)&c1;
    *(int *)&m_colour2 = *(int *)&c2;
    Update();
}

// The five-dword block a particle carries at +0x20: its texture plus a UV rectangle. Written as one
// unit -- the OG builds it in stack slots and copies it across with a five-dword rep movsd, which is a
// whole-struct assignment, so it is modelled as a struct rather than five separate stores.

// cExplosionSmokingDebris::SetupParticleTexture(cParticle*)  OG 0x00472b70 size 0x104; oracle
// cExplosionSmokingDebris::GetNewParticle()  (OG 0x00472900, 0x26e; PS2 0x002edf70) -- claim a free slot and a
// pool particle, scatter it around the debris object (+-0.4 when textured, +-0.3 otherwise), give it a slow
// random rise, a random 1..255 fade start, and point it at its atlas cell.
cParticle *cExplosionSmokingDebris::GetNewParticle()
{
    int i;
    for (i = 0; i < 110; i++) {
        if (particles[i] == 0)
            break;
    }
    if (i == 110)
        return 0;
    cParticle *p = gParticleManager.GetParticle();
    if (p == 0)
        return 0;
    particles[i] = p;

    Vector off;
    if (m_animStep != 0) {
        cRandomWrapper *rw = cRandomWrapper::GetRandomWrapper();
        float y = cRandomWrapper::GetRandomWrapper()->a1.rand() * 0.8f - 0.4f;
        float x = cRandomWrapper::GetRandomWrapper()->a1.rand() * 0.8f - 0.4f;
        off = Vector(x, y, rw->a1.rand() * 0.8f - 0.4f);
        p->m_f38 = p->m_f3c = 1.0f;
    } else {
        cRandomWrapper *rw = cRandomWrapper::GetRandomWrapper();
        float y = cRandomWrapper::GetRandomWrapper()->a1.rand() * 0.6f - 0.3f;
        float x = cRandomWrapper::GetRandomWrapper()->a1.rand() * 0.6f - 0.3f;
        off = Vector(x, y, rw->a1.rand() * 0.6f - 0.3f);
        p->m_f38 = p->m_f3c = 0.25f;
    }
    off += *m_debris->GetPosition();
    cBGRA black;
    black.b = 0;
    black.g = 0;
    black.r = 0;
    black.a = 0;
    p->m_pos = off;
    p->m_tint = black;
    p->m_size = 0.5f;
    p->m_mode = (eTransparencyType)4;
    p->m_vel = Vector(0.0f, -cRandomWrapper::GetRandomWrapper()->a1.GetScaledRand(0.03f), 0.0f);
    p->m_age = 0;
    p->m_live = FloatToInt(cRandomWrapper::GetRandomWrapper()->a1.GetScaledRand(127.0f) + 128.0f);
    p->m_frame = 0;
    p->m_visible = m_animStep;
    SetupParticleTexture(p);
    return p;
}

// SetupParticleTexture__23cExplosionSmokingDebrisFP9cParticle. Point one particle at the right cell of
// the debris atlas.
//
// PAL 0x2ee2e0 and PC 0x472b70 agree on both subtraction directions and the
// two UV-pair copies; the old raw implementation reversed the V and age scales.
//
// THE POOLED CONSTANTS DECODE THE ATLAS. 0x0052f49c is 0.25, 0x0052f408 is 0.5, 0x0052f2d0 is 1.0,
// 0x00532d54 is 1/60 and 0x0052fa70 is 1.5. So the frame word at particle+0x54 packs a column in bits
// 16..17 and a row above bit 18, addressing a FOUR-COLUMN atlas whose cells are a quarter wide and half
// a unit tall, with V running from 1.0 downwards. Reading the constants first is what turned a block of
// x87 into that sentence.
void cExplosionSmokingDebris::SetupParticleTexture(cParticle *p)
{
    sParticleTex uv;
    if (m_animStep != 0) {
        uv.handle = m_texHandle;

        int frame = p->m_frame;
        int col = (frame >> 16) & 3;
        int row = frame >> 18;

        uv.u0 = (float)col * 0.25f;
        uv.v0 = 1.0f - (float)row * 0.5f;
        uv.u1 = uv.u0 + 0.25f;
        uv.v1 = uv.v0 - 0.5f;

        p->m_tex = uv;
        p->m_f3c = p->m_f38 = 1.5f - (float)p->m_age * (1.0f / 60.0f);
        return;
    } else {
        sOverlayUV corners[2] = { {0.0f, 1.0f}, {1.0f, 0.0f} };
        uv.handle = m_texHandle;
        uv.m_uv[0] = corners[0];
        uv.m_uv[1] = corners[1];
        p->m_tex = uv;
    }
}

// cBoulderObject::Render()  (OG 0x00472d60, 0xb2; PS2 0x002ee670) -- when on screen: pass the fade to the
// render object, cache its projected size, force a light recalculation, then draw it straight away when it
// is fully opaque (fade 0) or queue it on the renderer's depth-sorted list.
void cBoulderObject::Render()
{
    if (((cObject *)this)->IsVisible() == 1) {
        m_renderObject->m_fadeAmount = (m_fadeAmount);   // parenthesised: VC6 then copies through the FPU (fld/fstp), as the OG does
        cRenderObject *ro = m_renderObject;
        float depth = ro->m_depth;
        float radius = ro->m_model->m_radius;
        ro->m_shadowSignificance = gpRenderer->GetProjectedSize(radius, depth);
        m_renderObject->m_activeLights.mask = 0xffffffff;
        if (m_fadeAmount == 0.0f) {
            RenderDirectly(0);
            return;
        }
        int z = gpRenderer->GetZOrder(GetPosition());
        gpRenderer->device->DrawBatch(5, 0, this, z);
    }
}

// cBoulderObject::CollisionCallBack(cCollisionInfo*,cPhysicsCollInfo&)  (OG 0x00473ae0, 0x2e; PS2 0x002eed50) --
// note that the boulder has hit something that does not move.
void cBoulderObject::CollisionCallBack(cCollisionInfo *info, cPhysicsCollInfo &coll)
{
    cAtomPhysics *other = info->GetOtherBody(m_physics);
    if (other->IsMobile(0) == 0)
        m_hitGround = 1;
}

// cBoulderObject::RenderDirectly(void*)  (OG 0x00472e20, 0xf; PS2 0x002ee760) -- draw the model now.
void cBoulderObject::RenderDirectly(void *ctx)
{
    m_renderObject->m_model->RenderDirectly(*m_renderObject);
}
