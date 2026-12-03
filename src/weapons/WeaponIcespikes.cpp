// Weapon Icespikes.cpp — cWeaponIcespikes. PS2 twin Weapon Icespikes.cpp / cWeaponIcespikes. Backend base.

#include "WeaponIcespikes.h"

// cWeaponIcespikes::GetObjectSize()  (OG 0x00485d20; PS2 cWeaponIcespikes::GetObjectSize) -- the object size.
int cWeaponIcespikes::GetObjectSize()
{
    return 0x9f8;
}

// cWeaponIcespikes::GetTotalWeaponEffectTime()  (OG 0x00485d30; PS2 cWeaponIcespikes::GetTotalWeaponEffectTime)
// -- constant 1.0f on-screen time (PS2 returns 0x3f800000; PC loads the pooled 1.0f constant).
float cWeaponIcespikes::GetTotalWeaponEffectTime()
{
    return 1.0f;
}

// cWeaponIcespikes::ActivateWeapon(cLegoRacer* racer)  (OG 0x00488b00, 0x1b bytes; PS2 0x003632c0) — run the
// cLegoWeapon base activation, then put the ice-spikes weapon into its firing state (@+0x184 = 3).
//
// **38l looked at this address again because `tools/ps2_order_audit.py` flags it as sitting inside
// WeaponOilslick.cpp's contiguous .text run. It is almost certainly ANOTHER ICF FOLD, exactly like
// 0x00485f90 below: PS2 has cWeaponIcespikes::ActivateWeapon AND cWeaponOilslick::ActivateWeapon at the
// SAME 0x2c size, and both do "base activate, then state = 3", so the PC linker had two identical bodies
// to fold. NOT re-attributed -- an ICF fold has two correct owners, and this row already names one.**
void cWeaponIcespikes::ActivateWeapon(cLegoRacer *racer)
{
    cLegoWeapon::ActivateWeapon(racer);
    *(int *)((char *)this + 0x184) = 3;
}

#include "Random.h"   // cRandomWrapper::GetRandomWrapper 0x004b99b0

extern "C" float sinf(float);
extern "C" float cosf(float);

// cWeaponIcespikes::m_ShardPositions -- the static shard-shape table, 16 entries of 0xc floats: the three
// corner offsets of each shard triangle. PS2 attests the symbol name (m_ShardPositions__16cWeaponIcespikes).
extern float m_ShardPositions[];   // 0x005741c0

// One signed random draw in [-k, +k], with the RNG's enable flag (+0x48) short-circuiting to zero.
// Written as ONE inline helper on purpose: the OG calls an out-of-line copy (0x0043bcb0) at three sites and
// expands it in place at the other four, which is MSVC's inliner running out of budget inside a function
// this size -- not two different source constructs. The same compiler on the same shape should split the
// same way.
static inline float RandSigned(float k)
{
    unsigned int *s = (unsigned int *)cRandomWrapper::GetRandomWrapper();
    if (s[0x12] == 0)
        return 0.0f;
    unsigned int v = s[0] * s[4] + s[1];
    s[4] = v;
    // The stream's mask/bias pair turns the state into a float bit-pattern in [1,2) -- a REINTERPRET, not a
    // conversion (there is no fild here).
    unsigned int bits = (s[3] & v) | s[2];
    float x = (*(float *)&bits - 1.0f) * k;
    return (x + x) - k;
}

#include "Renderer.h"        // gpRenderer + cRenderer::device @+0x7c
#include "RenderContext.h"   // sRenderContext::DrawBatch (slot 0) -- the shared effect-batch entry
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

// cWeaponIcespikes::Render()  (OG 0x004864c0, 0x4a bytes; PS2 0x363a40, vtable slot 12) -- draw the ice
// spikes, but only while the weapon is in state 4 and more than one spike remains. Two spikes to four fall
// back to the plain cObject::Render; five or more draws the 16-element spike batch at +0x198, stride 0x84.
//
// SIZE INCLUDES THE TAIL JUMP: the `ret` is at 0x00486504 but the function does NOT end there -- the
// `jmp 0x004aa790` at 0x00486505 is the tail-call for the short-count arm, and `90` padding only starts at
// 0x0048650a. So 0x4a is right, and stopping at the `ret` would have truncated the body by five bytes.
// 0x004aa790 is cObject::Render (oracle-named, already commented as slot 12 in include/Object.h); the
// non-virtual callee view was added there this tick.
//
// DO NOT HOIST gpRenderer: the OG re-reads 0x00549dfc INSIDE the loop every iteration (`mov eax,[...]` is
// the first instruction of the loop body), so the global stays in the loop, unlike the cSea/cShootingStars
// members of this family which load the device once.
//
// FAMILY: mode 3 and the literal 0x64, the same immediates as the byte-matched cWeaponOilslick::Render --
// but Oilslick draws ONE batch at this+0x198 while this walks SIXTEEN of them. The family gives the call
// shape; the count, stride and guards came off the listing and are confirmed by the PS2 twin.
void cWeaponIcespikes::Render()
{
    if (*(int *)((char *)this + 0x184) == 4 && *(int *)((char *)this + 0x188) > 1) {
        if (*(int *)((char *)this + 0x188) >= 5) {
            int i = 0;
            char *spike = (char *)this + 0x198;
            do {
                gpRenderer->device->DrawBatch(3, 0, spike, 0x64);
                i++;
                spike += 0x84;
            } while (i < 0x10);
        } else {
            ((cObject *)this)->Render();          // cObject::Render 0x004aa790 (tail-called)
        }
    }
}

#include "CollisionSystem.h"   // cCollisionInfo / cAtomPhysics::m_owner
#include "String24.h"
extern String24 LRMSG_HitAnIceSpike;   // 0x00576f98 "HIT AN ICE SPIKE" (LegoObjectMessages.cpp)

// cWeaponIcespikes::PreventCollisionImpulse(cCollisionInfo*)  (OG 0x00486a20, 0x50 bytes, ends 0x00486a70
// with NO padding; PS2 PreventCollisionImpulse__16cWeaponIcespikesFP14cCollisionInfo) -- of the two parties
// in the collision record, pick the one that is NOT this weapon; if its gate object @+0x54 refuses (slot 0
// returns 0) leave the impulse alone and return 1; otherwise notify that party and shatter the spike.
//
// THE SHAPE IS src/car/LegoCar.cpp's BYTE-MATCHED cLegoCar::PreventCollisionImpulse, extended by one guard.
// info+0x28 and info+0x2c are the two colliding parties, each a pointer whose +0x04 is the object; the code
// takes the first, and if that IS us it takes the second instead.
//
// THE `-0x58` IS EXPLAINED (U-1, 30.11.2026): an override of cMobilePhysics slot 13 receives `this` = the
// +0x58 subobject, so every use of `this` as the weapon object (compare, message parameter, ShatterSpike's
// receiver) is the -0x58 conversion. The "gate object" at other+0x54 is cObject::m_physics, and its slot 0
// is cAtomPhysics::IsMobile(int) const.
//
// `ret 4` = one stack arg. BOTH exits set eax explicitly (`mov eax,1` / `xor eax,eax`).
int cWeaponIcespikes::PreventCollisionImpulse(cCollisionInfo *info)
{
    cObject *other = info->bodyA->m_owner;
    if (this == other)
        other = info->bodyB->m_owner;

    if (other->m_physics->IsMobile(0) == 0)
        return 1;

    other->ProcessMessage(LRMSG_HitAnIceSpike, this);
    ShatterSpike();
    return 0;
}

// cWeaponIcespikes::ShatterSpike()  (OG 0x00486700, 0x314; PS2 ShatterSpike__16cWeaponIcespikesFv 0x363ce0)
// -- body-confirmed. Break the spike into its 16 shards and scatter them.
//
// Sets the state to 5, clears the timer, puts the weapon's collision object to sleep, then walks the 16
// shard records (base +0x198, stride 0x84) against the static shape table (+0xc floats per shard). Each
// record gets: its centre (shape corner 0 + the spike's world position @+0x9e8), then three jittered
// corners (each shape corner + a +/-0.2 random offset, then the world position), then a random angular
// velocity (+/-3, +/-6, +/-3) and a random spin angle of +/-0.08 stored as its sine and cosine.
void cWeaponIcespikes::ShatterSpike()
{
    char *t = (char *)this;
    *(int *)(t + 0x188) = 5;
    *(int *)(t + 0x18c) = 0;
    ((cLegoWeapon *)this)->SleepWeaponCollision();

    char  *rec = t + 0x198;
    float *src = m_ShardPositions;
    int    n   = 0x10;
    // Derived FROM rec, not recomputed from `this`: the OG stores rec to a stack slot and then does
    // `add esi,96`, i.e. the walking pointer is rec biased by 0x60, sharing rec's induction.
    float *p   = (float *)(rec + 0x60);
    do {
        p[-2] = src[0];
        p[-1] = src[1];
        p[0]  = src[2];
        p[-2] = *(float *)(t + 0x9e8) + p[-2];
        p[-1] = *(float *)(t + 0x9ec) + p[-1];
        p[0]  = *(float *)(t + 0x9f0) + p[0];

        int i = 0;
        do {
            float x, y, z;
            if (i == 1) {
                x = src[3]; y = src[4]; z = src[5];
            } else if (i == 2) {
                x = src[6]; y = src[7]; z = src[8];
            } else {
                x = src[0]; y = src[1]; z = src[2];
            }
            float dx = RandSigned(0.2f);
            float dy = RandSigned(0.2f);
            float dz = RandSigned(0.2f);
            int next = i + 1;
            float *q = (float *)(rec + 0x10 + i * 0x18);
            float wy = *(float *)(t + 0x9ec);
            float wz = *(float *)(t + 0x9f0);
            q[0] = (dx + x) + *(float *)(t + 0x9e8);
            q[1] = (dy + y) + wy;
            q[2] = (dz + z) + wz;
            i = next;
        } while (i < 3);

        p[4] = RandSigned(3.0f);
        p[5] = RandSigned(6.0f);
        p[6] = RandSigned(3.0f);
        float a = RandSigned(0.08f);
        rec = rec + 0x84;
        src = src + 0xc;
        n--;
        p[7] = sinf(a);
        p[8] = cosf(a);
        p = p + 0x21;
    } while (n != 0);
}

// cWeaponIcespikes::cWeaponIcespikes(sInitLegoWeapon*) -- DOCUMENTED FLOOR, models no reconstructed OG body.
// Forces MSVC to emit cWeaponIcespikes' vtable so the `@88@` adjustor thunk 0x00486a80 exists to be matched.
#pragma auto_inline(off)
cWeaponIcespikes::cWeaponIcespikes(sInitLegoWeapon *init)
    : cLegoWeapon(init)
{
}
#pragma auto_inline(on)
