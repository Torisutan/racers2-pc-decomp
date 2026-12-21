// Weapon Slizer.cpp — cWeaponSlizer. PS2 twin Weapon Slizer.cpp / cWeaponSlizer. Backend base.

#include "InitSoundEffect.h"   // sInitSoundEffect -- the four preload descriptors
#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830
#include "WeaponSlizer.h"
#include "LegoRacer.h"   // cLegoRacer::GetControlData (GetLaunchRotation)
#include "String24.h"   // String24(const char*) 0x004a2130 — the LoadSounds sound-name temporaries
#include "MathsConstants.h"
#include "MiniFigConstants.h"
#include "PoolConstants.h"

int cWeaponSlizer::m_ParticleTextureIndex = -1;   // 0x00548c80
int cWeaponSlizer::m_PolygonTextureIndex = -1;    // 0x00548c84

// The slizer disk's spawn descriptor (LR2.MAP).
sInitWeaponSlizer DefaultLWSlizerInit = sInitLegoWeapon(sInitGeneralMobile(   // 0x00576490
    sInitCObject(2),
    sInitMobilePhysics(
        sInitAtomPhysics(Vector(0.0f, 0.0f, 0.0f), Quaternion(Vector(0.0f, 0.0f, 0.0f), 1.0f), 0.0f, 1.0f, 0),
        1.0f, MatDiag(1.0f, 1.0f, 1.0f)),
    sFileName("game data\\common\\weapons\\slizer disk\\slizer disk.md2")));

// Slizer flight: launched at top speed, slowing to its end speed over most of the flight.
// SLIZER_CARRIED_OFFSET and SLIZER_PARTICLE_COLOUR are in LR2.MAP; the other names are [inferred].
const float SLIZER_SPIN_TIME = 0.6f;                                          // 0x00533bb0
static const float SlizerSpinRate = 1.0f / SLIZER_SPIN_TIME;                  // 0x00576218
static const Vector SLIZER_CARRIED_OFFSET(0.0f, 1.5f, 0.0f);                  // 0x00576360
static const cBGRA SLIZER_PARTICLE_COLOUR = 0xfff0e020;                       // 0x00576220  yellow
const float SLIZER_TOP_SPEED = 80.0f;                                         // 0x00533bd4
const float SLIZER_END_SPEED = 70.0f;                                         // 0x00533bd8
static const float SlizerSpeedDrop = SLIZER_TOP_SPEED - SLIZER_END_SPEED;     // 0x00576358
const float SLIZER_FLIGHT_TIME = 5.0f;                                        // 0x00533bdc
static const float SlizerSlowdownTime = SLIZER_FLIGHT_TIME * 0.8f;            // 0x0057621c
static const float SlizerSlowdownRate = 1.0f / SlizerSlowdownTime;            // 0x00576488
static const float SlizerLaunchImpulse = SLIZER_TOP_SPEED * 30.0f;            // 0x00576210

// cWeaponSlizer::cWeaponSlizer(sInitWeaponSlizer*)  (OG 0x0048b850, 0x68 bytes; PS2 0x002fb550) -- the loop is the
// compiler's construction of the 64 trail quads in m_segments.
cWeaponSlizer::cWeaponSlizer(sInitWeaponSlizer *init) : cLegoWeapon(init)
{
    m_kind = 5;
}

// cWeaponSlizer::GetObjectSize()  (OG 0x0048b8c0; PS2 cWeaponSlizer::GetObjectSize) -- the object size.
int cWeaponSlizer::GetObjectSize()
{
    return 0x2cb8;
}

// cWeaponSlizer::InitTrailPolys()  (OG 0x0048c9f0, 0x22 bytes) — zero the trail-poly array: 0x40 slots at
// +0x2d8 with stride 0x38, then clear the trail-poly count @+0x2ca4.
void cWeaponSlizer::InitTrailPolys()
{
    sSlizerTrailPoly *p = m_trailPolys;
    int i = 0x40;
    do {
        p->m_alpha = 0.0f;
        p++;
        i--;
    } while (i != 0);
    m_curTrailPoly = 0;
}

// cWeaponSlizer::FreeTrailParticles()  (OG 0x0048ca20, 0x29 bytes) — hand each of the 0x30 trail particles
// (@+0x1e0) back to gParticleManager and null the slot.
void cWeaponSlizer::FreeTrailParticles()
{
    cParticle **p = m_trailParticles;
    int i = 0x30;
    do {
        gParticleManager.FreeParticle(*p);
        *p = 0;
        p++;
        i--;
    } while (i != 0);
}

// cWeaponSlizer::UpdateTrail(float)  (OG 0x0048ca50, 0x3f4; PS2 0x2fcd00) -- advance to the next trail slot and
// particle, launch that particle forward from just below the slizer, lay the slot at the slizer's position
// with a side direction (up x velocity), then age every particle (fade, tint, grow, drift) and every slot
// (fade; while alive widen and rebuild its two edges). Statement order is the PS2 twin's.
void cWeaponSlizer::UpdateTrail(float dt)
{
    m_curTrailPoly = (m_curTrailPoly + 1) % 0x40;
    sSlizerTrailPoly *poly = &m_trailPolys[m_curTrailPoly];
    cParticle *particle = m_trailParticles[++m_i2a0 % 0x30];
    Matrix rot;
    rot = quat;
    if (particle) {
        Vector forward(rot.m[2], rot.m[5], rot.m[8]);
        Vector start = pos;
        start.y -= 0.5f;
        start += forward;
        particle->m_pos = start;
        forward.y += 0.81525f;
        particle->m_vel = forward;
        particle->m_visible = 1;
        particle->m_f4c = 0.0125f;
        particle->m_fade = 1.0f;
    }
    Vector side(rot.m[4] * m_vel.z - rot.m[7] * m_vel.y,
                rot.m[7] * m_vel.x - rot.m[1] * m_vel.z,
                rot.m[1] * m_vel.y - rot.m[4] * m_vel.x);
    side.Normalise();
    side *= 1.8f;
    poly->m_pos = pos;
    poly->m_dir = side;
    poly->m_width = 1.0f;
    poly->m_alpha = 1.0f;

    cParticle **pp = m_trailParticles;
    for (int i = 0; i < 0x30; i++, pp++) {
        cParticle *p = *pp;
        if (p) {
            p->m_fade -= dt * 1.5f;
            if (p->m_fade < 0.0f)
                p->m_fade = 0.0f;
            cBGRA colour = SLIZER_PARTICLE_COLOUR;
            colour *= p->m_fade;
            p->m_tint = colour;
            p->m_f4c += dt * 0.8f;
            p->m_f38 = p->m_f4c;
            p->m_f3c = p->m_f4c;
            Vector step = p->m_vel;
            step *= dt * 4.0f;
            p->m_pos += step;
            p->m_f40 = FloatToInt(m_aimOffset.y * 0.2f * (256.0f / TWO_PI)) & 0xff;
        }
    }

    sSlizerTrailPoly *slot = m_trailPolys;
    for (int j = 0; j < 0x40; j++, slot++) {
        slot->m_alpha -= dt * 1.0f;
        if (slot->m_alpha < 0.0f) {
            slot->m_alpha = 0.0f;
        } else {
            slot->m_width -= dt * -0.35f;
            if (slot->m_width < 0.0f)
                slot->m_width = 0.0f;
            Vector offset = slot->m_dir;
            offset *= slot->m_width;
            slot->m_edgeA = slot->m_pos;
            slot->m_edgeA -= offset;
            slot->m_edgeB = slot->m_pos;
            slot->m_edgeB += offset;
        }
    }
}

// The four sounds LoadSounds registers (LR2.MAP names).
static sInitSoundEffect FlyInit("SL_FLY", "game data\\sounds\\weapons\\loops\\slfly.vag", "noname", 1);   // 0x00576228
static sInitSoundEffect BounceInit("SL_BOUNCE", "game data\\sounds\\weapons\\slbounce.vag", "noname", 1);   // 0x00576370
static sInitSoundEffect FireInit("SL_FIRE", "game data\\sounds\\weapons\\slfire.vag", "noname", 1);   // 0x005760f8
static sInitSoundEffect ExplodeInit("SL_EXPLODE", "game data\\sounds\\weapons\\slhit.vag", "noname", 1);   // 0x00576580

// cWeaponSlizer::LoadSounds()  (OG 0x0048d310, 0xcb bytes; PS2 0x002fd270) — preload the 4 slizer sound
// banks for this weapon (sound slot 13), then load its 4 named sounds (SL_FLY/BOUNCE/FIRE/EXPLODE via sound
// slot 17) and cache their handles @+0x2cac/+0x2cb0/+0x2ca8/+0x2cb4. Body-confirmed == PS2 LoadSounds.
void cWeaponSlizer::LoadSounds()
{
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->SfxAddSound(&FlyInit, this, 0);
    ss->SfxAddSound(&BounceInit, this, 0);
    ss->SfxAddSound(&FireInit, this, 0);
    ss->SfxAddSound(&ExplodeInit, this, 0);
    m_sndFly    = ss->SfxGetSound(this, &String24("SL_FLY"));
    m_sndBounce = ss->SfxGetSound(this, &String24("SL_BOUNCE"));
    m_sndFire   = ss->SfxGetSound(this, &String24("SL_FIRE"));
    m_snd2cb4   = ss->SfxGetSound(this, &String24("SL_EXPLODE"));
}

// cWeaponSlizer::FreeSounds()  (OG 0x0048d3e0, 0x17 bytes; PS2 0x002fd3d0) — hand this weapon back to the
// sound system so it releases every sound the weapon still owns: fetch the sound singleton
// (GetSoundSystem(1)) and vcall slot 16 (+0x40) with `this` as the object argument.
void cWeaponSlizer::FreeSounds()
{
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->SfxRemoveAllFromObj(this);
}

// cWeaponSlizer::ShutDownObject()  (OG 0x0048ba20, 0x79 bytes; PS2 0x002fb8c0, vtable slot 7) — tear the
// weapon down: first shut down the sub-object @+0x1dc (its own ShutDownObject, vtable slot 7), free the
// sounds and trail particles, unload the two shared slizer textures (guarded by the -1 sentinel and reset),
// run the cLegoWeapon base teardown, then delete the sub-object via its scalar-deleting-dtor (vtable slot 0).
void cWeaponSlizer::ShutDownObject()
{
    m_sensor->ShutDownObject();
    FreeSounds();
    FreeTrailParticles();
    if (m_ParticleTextureIndex != -1) { gpRenderer->UnloadTexture(m_ParticleTextureIndex, 1); m_ParticleTextureIndex = -1; }
    if (m_PolygonTextureIndex != -1) { gpRenderer->UnloadTexture(m_PolygonTextureIndex, 1); m_PolygonTextureIndex = -1; }
    cLegoWeapon::ShutDownObject();   // cLegoWeapon::ShutDownObject 0x00451be0 (PS2 0x002e7a40)
    delete m_sensor;
}

// cWeaponSlizer::ActivateWeapon(cLegoRacer*)  (OG 0x0048baa0, 0x3a bytes; PS2 0x002fb980) — run the cLegoWeapon
// base activate, disable collisions on this weapon's own collision object (@+0x60) and on the sub-object's
// (@+0x1dc ->+0x60), then seed the trail particles + polys. Body-confirmed == PS2 ActivateWeapon (same two
// DisableCollisions calls, InitTrailParticles + InitTrailPolys tail; PC +0x60 == PS2 +0x5c ABI shift).
void cWeaponSlizer::ActivateWeapon(cLegoRacer *racer)
{
    cLegoWeapon::ActivateWeapon(racer);
    cCollisionSystem::DisableCollisions(m_collObj);
    cCollisionSystem::DisableCollisions(m_sensor->m_collObj);
    InitTrailParticles();
    InitTrailPolys();
}

// cWeaponSlizer::UseWeapon()  (OG 0x0048bae0, 0x1e bytes; PS2 0x002fb9d0) — arm the weapon: set the weapon
// state @+0x184 = 5 and clear the three trail/aim scratch fields @+0x194/+0x19c/+0x198. Body-confirmed == PS2
// UseWeapon (identical stores + order).
void cWeaponSlizer::UseWeapon()
{
    state = 5;
    m_aimOffset.x = 0.0f;
    m_aimOffset.z = 0.0f;
    m_aimOffset.y = 0.0f;
}

// cWeaponSlizer::GetLaunchRotation()  (OG 0x0048bee0, 0x23 bytes) -- half a turn while the racer holds the
// look-back button, so the disk leaves backwards.
float cWeaponSlizer::GetLaunchRotation()
{
    if (m_target->GetControlData(1)->m_buttons[1] & 0x40)
        return -PI;
    return 0.0f;
}

static sInitGeneralMobile DefaultSensorInit(   // 0x00576000
    sInitCObject(2),
    sInitMobilePhysics(
        sInitAtomPhysics(Vector(0.0f, 0.0f, 0.0f), Quaternion(Vector(0.0f, 0.0f, 0.0f), 1.0f), 0.5f, 0.5f, 0),
        1.0f, MatDiag(1.0f, 1.0f, 1.0f)),
    sFileName("game data\\common\\weapons\\slizer disk\\disk sensor.md2"));

// cWeaponSensor::cWeaponSensor()  (OG 0x0048d590, 0x2a bytes; PS2 0x002fd410)
cWeaponSensor::cWeaponSensor() : cGeneralMobile(0xb, &DefaultSensorInit)
{
}

// cWeaponSensor::~cWeaponSensor()  (OG 0x0048d5e0, 0x12 bytes) — restore both vtables (primary 0x00533cf4
// @+0, secondary 0x00533ca4 @+0x58) then tail-call (jmp) the cGeneralMobile base dtor 0x004bcea0.
// auto_inline(off) keeps it out-of-line so the ??_G thunk emits a real masked-reloc CALL.
// The body is EMPTY on purpose -- everything in those 0x12 bytes is compiler-generated from the class
// shape: MSVC restores this class's own two vptrs (primary at +0, cGeneralMobileFadable's at +0x58) and
// then tail-jumps the base dtor. auto_inline(off) keeps it out-of-line so the ??_G emits a real CALL.
// MSVC also derives ??_G (0x0048d5c0) and the adjustor{88} thunk (0x0048da10) from this one definition.
#pragma auto_inline(off)
cWeaponSensor::~cWeaponSensor()
{
}
#pragma auto_inline(on)

// cWeaponSensor::UpdatePhysics() / ::PreparePhysics()  (cObject slots 8/9 = cMobilePhysics slots 11/12).
// Retail's bodies are the shared `xor eax,eax; ret` stub -- trivial overrides that ICF-folded onto it
// (0x00473140 and 0x00403910; those addresses are rowed under their FOLD-WINNER names, which is why they
// read as "BuildCurveFormat" / "cTexture::IsAnimated" and must NOT be attributed to cWeaponSensor).
// Declaring them is what makes MSVC emit the two `@88@` adjustor thunks 0x0048d9f0 / 0x0048da00.
int cWeaponSensor::UpdatePhysics()  { return 0; }
int cWeaponSensor::PreparePhysics() { return 0; }

#include "CollisionSystem.h"   // cCollisionInfo (the sensor hit record)
#include "Maths.h"             // Vector::Normalise 0x004a4c80


// cWeaponSlizer::PreparePhysics()  (OG 0x0048c540, 0x1f6; PS2 PreparePhysics__13cWeaponSlizerFv 0x2fc730)
// -- body-confirmed. Once the weapon is in the homing state (+0x184 == 4), clear the accumulated physics
// state and aim this frame's drive velocity at whatever the sensor is currently seeing.
//
// With a sensor hit: record the contact vector at +0x1cc, then steer toward a point held back from the
// sensor along its facing (+0x194..+0x19c) by (hit distance - 1.2), take the unit vector from the slizer's
// own position to it, and scale by the drive speed at +0x1bc. With no hit, fall back to the stored
// heading at +0x118.
//
// PC/PS2 OFFSET SHIFT: the slizer's own position is +0x74/+0x78/+0x7c on PS2 but +0x78/+0x7c/+0x80 on PC
// (+4) -- the same shift seen in cWeaponCorkScrew::UpdateEngineEffect. Every other offset is identical.
int cWeaponSlizer::PreparePhysics()
{
    if (state == 4) {
        // VALUE-TYPE assignment from a Vector TEMPORARY, not twelve scalar stores. The OG's shape is
        // unmistakable: `lea eax,[esi+352]` for the destination, then per component
        // `mov [esp+N],imm / mov reg,[esp+N] / mov [eax+k],reg` through two stack scratch slots reused
        // round-robin. That is exactly the pattern Overlay.h documents for sTextStringProps' float pairs.
        // Twelve plain `*(int *)(t + off) = 0;` stores compile to twelve direct immediate stores and are
        // 43 instructions short of the OG.
        m_accum108 = Vector(0.0f, 0.0f, 0.0f);
        m_angVel = Vector(0.0f, 0.0f, 0.0f);
        m_angMomentum = Vector(0.0f, 0.0f, 0.0f);
        m_accumFC = Vector(0.0f, 0.0f, 0.0f);

        cCollisionInfo info;
        cWeaponSensor *sensor = m_sensor;
        // **THE `!= 0` (HIT) ARM MUST COME FIRST -- DO NOT FLIP BACK TO `== 0 { fallback } else { ... }`.**
        // The OG branches `jz`, i.e. its FALL-THROUGH is the hit path and the no-hit fallback is the jumped-to
        // block. Testing `== 0` first emits `jnz` and puts the fallback in fall-through. Measured 25i, base:
        // 64.9 -> 68.4 skeleton, 39.0 -> 41.6 reg-norm, and **control-flow 71.4 -> 100.0** (CONTROL_FLOW diff
        // bucket 28 -> 4). Both arms are unique and non-empty, so the 24i/24o exclusions do not apply.
        if (sensor->GetSensorInfo(&info) != 0) {
            m_sensorHit = info.normal;
            // PS2 0x2fc730 shape: the distance term is formed before the GetPosition call (slot 5 of the
            // +0x58 cMobilePhysics base, m_sensor re-read), the position is copied into a local Vector, the
            // facing is read through m_sensor again, and m_pos is subtracted last.
            float t = info.dist - 1.2f;   // UNEVIDENCED split (PS2 writes -(dist - 1.2) after the call; PC subtracts first)
            Vector v = *m_sensor->GetPosition();
            float d = -t;
            Vector &f = m_sensor->m_facing;
            v.x = v.x + d * f.x;
            v.y = v.y + d * f.y;
            v.z = v.z + d * f.z;
            v.x = v.x - pos.x;
            v.y = v.y - pos.y;
            v.z = v.z - pos.z;
            v.Normalise();
            float k = m_spring;
            m_v1c0.x = k * v.x;
            m_v1c0.y = k * v.y;
            m_v1c0.z = k * v.z;
        } else {
            // Vector assignment (07.12.2026: with the hit arm in PS2 shape this is +4 pts over scalar copies;
            // the older "scalar is better" note predated that).
            m_v1c0 = m_vel;
        }
    }
    return 1;
}

#include "Maths.h"   // Vector(float,float,float) -- the ray origin/direction temporaries

#define SF (this->cObject::m_objControl)   // the cObject flags word

// cWeaponSensor::InitialiseObject()  (OG 0x0048d600, 0xb4 bytes; PS2 0x2fd510, vtable slot 4) -- run the
// cGeneralMobile base init, set three bitfields on the flags word @+0x8, then disable the sensor's collision
// object @+0x60 and re-arm it as a straight-down ray of length 10.
//
// SIZE 0xb4 RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x0048d6b3, twelve `90` bytes, next function at the
// 16-byte-aligned 0x0048d6c0.
//
// SAME BITFIELD FAMILY AS cScriptTrigger::InitialiseObject 0x0047e9d0 (banked 13l), including the REDUNDANT
// RE-TEST: here the OG SETS bit 3 and then tests bit 3 again, so the inner branch can never be taken. The
// twin has the same re-test, so it is source -- writing the obvious form would drop instructions. Note this
// is the mirror of 13l, which CLEARED the bit before re-testing it.
//
// THE CLOSING MASK IS THE cLegoCarBrick IDIOM: PS2 emits (f & 0xffe01fff) | 0x2000 -- clear the 8-bit field
// at bits 13..20, set it to 1 -- and the PC emits `and eax,0xffe03fff` + `or ah,0x20` because VC6 declines
// to clear the bit the OR will set. Source carries the honest PS2 mask and lets VC6 narrow it.
//
// SetupAsRay's ARGUMENTS come from the listing, not the twin's rendering: the pushes are right-to-left, so
// the ORIGIN {0,0,0} is the first parameter and the DIRECTION {0,-1,0} the second, with the 10.0f length
// last. The twin's decompile prints them scrambled; the mangling RC6VectorRC6Vectorf confirms two const
// Vector refs then a float.
void cWeaponSensor::InitialiseObject()
{
    cGeneralMobile::InitialiseObject();          // cGeneralMobile::InitialiseObject 0x004bced0
    if ((SF & 2) != 2)
        SF = (SF & 0xfffffffd) | 2;
    if ((SF & 8) != 8) {
        SF = (SF & 0xfffffff7) | 8;
        if ((SF & 8) == 0)
            SF = (SF & 0xfdffffff) | 0x2000000;
    }
    if ((SF & 4) != 4)
        SF = (SF & 0xfffffffb) | 4;
    cCollisionSystem::DisableCollisions(m_collObj);
    Vector dir(0.0f, -1.0f, 0.0f);
    Vector origin(0.0f, 0.0f, 0.0f);
    m_collObj->SetupAsRay(origin, dir, g_10_533bd0);
    SF = (SF & 0xffe01fff) | 0x2000;
}

// cWeaponSlizer::Render()  (OG 0x0048c340, 0x1fa; PS2 0x2fc4b0) -- vtable 0x00533c34 slot 12 (+0x30).
// Run the cObject base render, draw the 0x30 trail PARTICLES (@+0x1e0), then emit the 0x40 trail-POLY
// quads (records @+0x2a4, stride 0x38; the alpha sits at +0x34 of each, i.e. the +0x2d8 field
// InitTrailPolys zeroes). Each quad fades by its own alpha and bridges to the previous segment.
//
// SIZE 0x1fa CONFIRMED: bare `ret` at 0x0048c539, six `90` bytes, next function at 0x0048c540.
// **A BARE `ret` (not `ret K`) means ZERO stack arguments** -- confirms the oracle's `Render()`.
//
// FRAME 0x1c = seven dwords: the spilled `this`, two 4-byte colour scratch slots, the loop index and the
// saved block cursor. `this` IS spilled here (`mov [esp+0x24],edi`) and reloaded for the previous-segment
// lookup -- expected, unlike tick 14t where a *missing* spill was the floor.
//
// THE PREVIOUS-SEGMENT STRIDE IS STRENGTH-REDUCED: the OG computes `prev * 0x38` as `(prev * 7) * 8`
// (`lea ebp,[eax*8]; sub ebp,eax`, then a scale-8 index `[this + eax*8 + 0x2d8]`). Plain `prev * 0x38`
// is written here because 56 = 7*8 is exactly the reduction VC6 performs itself.
//
// The dispatch is the established effect-batch pattern: **GetZOrder into a NAMED LOCAL first, then
// re-fetch gpRenderer for the DrawBatch** -- written as one nested expression MSVC hoists the
// device/vtable load above the inner call. gpRenderer is re-loaded at every one of the four dispatches.
//
// 0x0052f2f0 = 0.0f and 0x0052f89c = 255.0f (read from .rdata). The colour is ONE ftol'd byte SPLATTED
// across four adjacent bytes and then read back as a dword, which is why it needs an addressable scratch.
void cWeaponSlizer::Render()
{
    cObject::Render();

    cParticle **pp = m_trailParticles;
    int n = 0x30;
    do {
        cParticle *e = *pp;
        if (e != 0 && e->m_visible != 0) {
            int z = gpRenderer->GetZOrder(&e->m_pos);
            gpRenderer->device->DrawBatch(2, 0, e, z);
        }
        pp++;
    } while (--n);

    char *blk = (char *)this + 0x10a4;
    int   i   = 0;
    char *v   = blk + 0x1c;
    char *rec = (char *)this + 0x2d8;
    do {
        if (*(float *)rec > 0.0f) {
            // MEASURED DEAD (tick 43m): hoisting `col2` up here to share `col`'s scope -- to stop VC6
            // coalescing the two colour quads into ONE slot and so buy the missing dword -- is INERT
            // (52.1%, 149 insns, frame still 0x18). Their lifetimes are disjoint so VC6 merges them
            // anyway. NOTE the OG's lifetimes are disjoint TOO and it still uses [esp+10h] AND
            // [esp+14h], so what keeps them apart there is NOT scope. Do not retry via scope.
            // MEASURED DEAD (tick 43n): `unsigned char cols[2][4]` -- one array, two rows, which VC6
            // cannot coalesce -- scored 46.3% (from 52.1%) with CONTROL_FLOW 7 -> 32, and CRUCIALLY
            // **THE FRAME DID NOT GROW: still `sub esp,18h` despite an 8-byte array.** That is the
            // finding: if an uncoalescable 8-byte object does not enlarge the frame, our shortfall is
            // NOT the col/col2 merge. See the row -- we are also 13 instructions SHORT of the OG.
            unsigned char col[4];
            unsigned char c = (unsigned char)(*(float *)rec * 255.0f);
            col[0] = c;
            col[1] = c;
            col[2] = c;
            col[3] = c;

            // DIRECT copies off the cursors -- deliberately NOT through named pointer locals.
            // MEASURED WORSE (tick 14w): the OG's `lea ecx,[rec-0x28]` / `lea edx,[rec-0x1c]` source
            // pointers and `lea eax,[v-0xc]` / `lea eax,[v+0xc]` destinations LOOK like source-level
            // pointer variables, but writing them as such scored 38.2% against 52.1% here -- the frame
            // OVERSHOT to 0x20 (one too many) and CONTROL_FLOW went 7 -> 43. Those `lea`s are the
            // scheduler's addressing choice, not a construct in the source. Do not retry.
            // MEASURED DEAD (tick 43m): routing ONLY the first vector through a named pointer local
            // (`const int *s0 = rec - 0x28`) -- an attempt to buy exactly ONE frame slot, since 14w's
            // all-four-pointers version OVERSHOT to 0x20 -- is INERT. VC6 CSEs the local away: 52.1%,
            // 149 insns, frame still `sub esp,18h`, byte-for-byte the same object. Do not retry.
            // TICK 43o: the OG keeps EXACTLY TWO source pointers live ACROSS the branch --
            // `lea ecx,[edi-0x28]` / `mov edx,ecx` and `lea edx,[edi-0x1c]` / `mov ebx,edx` are set up
            // here and are STILL CONSUMED in the else-arm at 0x0048c4bf, which copies through
            // [ecx]/[ecx+4]/[ecx+8] and [edx]/... . Both vectors are read TWICE (here and in the arm),
            // which is why 43m's ONE-USE local was CSE'd away and 14w's FOUR pointers overshot.
            // MEASURED DEAD (tick 43o): spelling those two as shared locals `const int *sa/*sb` used in
            // BOTH places gave 44.7% skeleton / 37.1% reg-norm (from 52.1/52.1), CONTROL_FLOW 7 -> 11 --
            // though the instruction count moved 149 -> 151, TOWARD the OG's 162. The frame stayed at
            // `sub esp,18h`. So the OG's two live pointers are real, but a source-level pointer local is
            // not how they arise. FOURTH dead spelling on this axis. Do not retry.
            // TICK 43y -- THE MOST INFORMATIVE RESULT ON THIS ROW, AND IT IS NOT A REVERT-AND-FORGET.
            // Replacing these six int stores with TWO STRUCT ASSIGNMENTS --
            //     *(Vector *)(v - 0xc) = *(const Vector *)(rec - 0x28);
            //     *(Vector *)(v + 0xc) = *(const Vector *)(rec - 0x1c);
            // -- took the instruction count 149 -> 158 against the OG's 162, closing the deficit from
            // THIRTEEN short to FOUR. That is the largest structural movement this row has ever had,
            // and it confirms 43q's lever applies here: the OG's arm at 0x0048c4bf copies through
            // MATERIALISED ADDRESSES, which is a whole-struct assignment, not element-wise stores.
            // BUT skeleton fell 52.1% -> 45.0% (reg-norm 37.5%, CF 97.1%). Reverted on the verdict.
            //
            // TICK 43z CORRECTS 43y's OWN DESCRIPTION: the head does NOT gain an extra instruction.
            // Dumping our head with the struct copy applied shows the SAME instructions with the
            // `mov <reg>,ecx` scheduled ONE SLOT EARLIER (before `push edi` instead of after) and the
            // three register roles ROTATED:
            //     OG    push ebx/ebp/esi/edi, mov edi,ecx, lea ebx,[edi+1E0h], mov ebp,30h
            //     ours  push ebx/ebp/esi,     mov ebp,ecx, push edi, lea edi,[ebp+1E0h], mov ebx,30h
            //   this=EDI cursor=EBX counter=EBP  (OG)   vs   this=EBP cursor=EDI counter=EBX (ours)
            // That is a REGISTER-ASSIGNMENT ROTATION -- the same class as the sibling's ESI/EDI swap
            // (43p), which six spellings failed to control on 0x00405cf0. **The copy construct is
            // settled and right; what remains is allocation, and that axis is spent on this row.**
            *(int *)(v - 0xc) = *(int *)(rec - 0x28);
            *(int *)(v - 0x8) = *(int *)(rec - 0x24);
            *(int *)(v - 0x4) = *(int *)(rec - 0x20);
            *(int *)(v + 0xc) = *(int *)(rec - 0x1c);
            *(int *)(v + 0x10) = *(int *)(rec - 0x18);
            *(int *)(v + 0x14) = *(int *)(rec - 0x14);
            *(int *)v = *(int *)col;
            *(int *)(v + 0x18) = *(int *)col;

            int   prev = (i == 0) ? 0x3f : i - 1;
            char *prec = (char *)this + prev * 0x38 + 0x2a4;
            // The alpha is read through its OWN expression indexed off `this`, NOT through `prec` --
            // the OG emits `fld [this + prev*8 + 0x2d8]` and keeps `prec` purely for the two vectors.
            // Folding them into one base (`prec + 0x34`) collapses two live values into one.
            if (m_trailPolys[prev].m_alpha != 0.0f
                && prev != m_curTrailPoly) {
                unsigned char col2[4];
                unsigned char c2 = (unsigned char)(*(float *)rec * 255.0f);
                col2[0] = c2;
                col2[1] = c2;
                col2[2] = c2;
                col2[3] = c2;

                *(int *)(v + 0x24) = *(int *)(prec + 0xc);
                *(int *)(v + 0x28) = *(int *)(prec + 0x10);
                *(int *)(v + 0x2c) = *(int *)(prec + 0x14);
                *(int *)(v + 0x3c) = *(int *)(prec + 0x18);
                *(int *)(v + 0x40) = *(int *)(prec + 0x1c);
                *(int *)(v + 0x44) = *(int *)(prec + 0x20);
                *(int *)(v + 0x30) = *(int *)col2;
                *(int *)(v + 0x48) = *(int *)col2;
            } else {
                // NOT DEAD CODE -- a deliberately COLLAPSED quad. With no usable predecessor the second
                // vertex pair repeats the CURRENT segment's two vectors and reuses the FIRST colour, so
                // the quad degenerates to a line. The OG still has both source pointers live here, which
                // is why this arm is only twelve instructions.
                *(int *)(v + 0x24) = *(int *)(rec - 0x28);
                *(int *)(v + 0x28) = *(int *)(rec - 0x24);
                *(int *)(v + 0x2c) = *(int *)(rec - 0x20);
                *(int *)(v + 0x3c) = *(int *)(rec - 0x1c);
                *(int *)(v + 0x40) = *(int *)(rec - 0x18);
                *(int *)(v + 0x44) = *(int *)(rec - 0x14);
                *(int *)(v + 0x30) = *(int *)col;
                *(int *)(v + 0x48) = *(int *)col;
            }

            int z = gpRenderer->GetZOrder((const Vector *)(v - 0xc));
            gpRenderer->device->DrawBatch(3, 0, blk, z);
        }
        i++;
        blk += 0x70;
        v   += 0x70;
        rec += 0x38;
    } while (i < 0x40);
}

// cWeaponSlizer::PreventCollisionImpulse(cCollisionInfo*)
//   (OG 0x0048c8f0, 0x11 bytes; PS2 0x002fcb00, 20 bytes)
//
// Override of cMobilePhysics slot 13 (secondary vtable 0x00533be4), so `this` is the +0x58 subobject and
// the retail `[ecx+0x12c]` is cLegoWeapon::state (+0x184). Let the impulse through unless the weapon is
// in state 4. `ret 4`; the argument is never read.
int cWeaponSlizer::PreventCollisionImpulse(cCollisionInfo *)
{
    return state != 4;
}

// cWeaponSlizer::CollisionCallBack(cCollisionInfo*, cPhysicsCollInfo&)
//   (OG 0x0048c880, 0x6a, TWO `ret 8` exits) -- secondary vtable 0x00533be4 slot 15.
//
// Override of cMobilePhysics slot 15 (`this` = +0x58 subobject; every `-0x58` is `this` as the weapon
// object). While bouncing (state 4): tell the other party it was HIT BY SLIZER, then count the bounce --
// on the 50th the weapon deactivates (primary slot 24 = DeactivateWeapon 0x00481500), otherwise the
// bounce sound plays (cSoundEffect slot 13 = StartSound).
//
// THE COMPARE OPERAND ORDER IS THE OPPOSITE OF THE BLOODHOUND'S: here retail is `cmp ecx,edx` with the
// PARTICIPANT on the left. Read it per function.
#include "CollisionSystem.h"   // cCollisionInfo / cAtomPhysics::m_owner
#include "LegoObjectMessages.h"   // LRMSG_* message-name globals

void cWeaponSlizer::CollisionCallBack(cCollisionInfo *info, cPhysicsCollInfo &)
{
    // PS2 0x2fca40 shape: two independent state-4 blocks, an if/else on the bounce count.
    if (state == 4) {
        cObject *other = info->bodyA->m_owner;
        if (other == this)
            other = info->bodyB->m_owner;
        other->ProcessMessage(LRMSG_HitBySlizer, this);
    }
    if (state == 4) {
        if (++m_bounceCount == 50)
            DeactivateWeapon();   // virtual (slot 24)
        else
            m_sndBounce->StartSound();
    }
}

// The 20-byte block InitTrailParticles copies into every trail particle at +0x20 (the OG moves it with
// `mov ecx,5` / `rep movsd`, which is a 5-dword STRUCT ASSIGNMENT, not five stores).
// The trailing FOUR dwords arrive as a STRUCT COPIED FROM A TEMPORARY: the OG writes each literal into
// one stack slot, reads it straight back into a register, and stores it into the descriptor -- the
// write-then-read-back tell. Only the texture handle is written into the descriptor directly.
struct sSlizerTrailTail { int a; float b; float c; int d; };
struct sSlizerTrailDesc { int tex; sSlizerTrailTail t; };


// cWeaponSlizer::InitTrailParticles()  (OG 0x0048c910, 0xd2 bytes; declared-only in WeaponSlizer.h) --
// seed the 0x30 trail particles at +0x1e0. Each is pulled from gParticleManager and, when the pool
// returns one, stamped with the shared descriptor plus a few per-particle constants; the slot is written
// either way, so a pool miss stores a null. Finally the trail cursor at +0x2a0 is reset.
// The float at 0x00533bb4 READS 0.0125f (Ghidra, 2026-09-03).
void cWeaponSlizer::InitTrailParticles()
{
    sSlizerTrailDesc d;
    sSlizerTrailTail t;

    // MEASURED ORDERINGS (skeleton / reg-norm, OG 51 insns):
    //   this form (temp first, then d.tex, then the copy) .......... 49.0 / 15.7, ours 51
    //   d.tex hoisted above the temp writes ......................... 47.1 / 25.5, ours 51
    //   no temp at all -- five direct field stores .................. 54.2 / 29.2, ours 45
    // The no-temp form scores highest but is STRUCTURALLY WRONG: it emits six fewer instructions and
    // omits the write-then-read-back the OG plainly performs. The temp form reproduces the exact
    // instruction COUNT, so it is the one kept; the residual is slot/register assignment, and our frame
    // is `sub esp,44` against the OG's `sub esp,40` -- one extra 4-byte spill.
    t.a = 0;
    t.b = 1.0f;
    t.c = 1.0f;
    t.d = 0;
    d.tex = m_ParticleTextureIndex;
    d.t = t;

    cParticle **p = m_trailParticles;
    int i = 0x30;
    do {
        cParticle *q = gParticleManager.GetParticle();
        if (q != 0) {
            q->m_mode = (eTransparencyType)2;
            q->m_colour = SLIZER_PARTICLE_COLOUR;
            q->m_f38 = 0.0125f;
            q->m_f3c = 0.0125f;
            *(sSlizerTrailDesc *)&q->m_tex = d;
            q->m_visible = 0;
            q->m_fade = 1.0f;
        }
        *p = q;
        p++;
        i--;
    } while (i != 0);
    m_i2a0 = 0;
}

// cWeaponSensor::ResetSensorInfo()  (OG 0x0048d830, 0x4d; the PS2 inlines it, name [inferred]) -- forget the
// last hit.
void cWeaponSensor::ResetSensorInfo()
{
    m_hitNormal = Vector(0.0f, 0.0f, 0.0f);
    m_hitDist = 3.402823466e+38f;
    m_hit = 0;
}

// cWeaponSensor::SetSensorPosition(const Vector&, const Vector&, const Vector&)  (OG 0x0048d8d0, PS2 0x002fd890)
// -- face the sensor along `dir` with its sideways component (across `vel` and world up) removed, place it two
// units ahead of `pos`, turn it from up onto that facing, and forget the last hit.
void cWeaponSensor::SetSensorPosition(const Vector &pos, const Vector &dir, const Vector &vel)
{
    Vector up(0.0f, 1.0f, 0.0f);
    Vector side(vel.y * up.z - vel.z * up.y, vel.z * up.x - vel.x * up.z, vel.x * up.y - vel.y * up.x);
    side.Normalise();

    float d = dir.x * side.x + dir.y * side.y + dir.z * side.z;
    m_facing = dir;
    m_facing -= Vector(side.x * d, side.y * d, side.z * d);
    m_facing.Normalise();

    this->pos = pos;
    this->pos += Vector(m_facing.x * 2.0f, m_facing.y * 2.0f, m_facing.z * 2.0f);
    quat.CreateReorientationQuat(up, m_facing);
    ResetSensorInfo();
}

// cWeaponSensor::GetSensorInfo(cCollisionInfo*)  (OG 0x0048d880, 0x42) -- the last hit, if there is one.
int cWeaponSensor::GetSensorInfo(cCollisionInfo *out)
{
    if (m_hit) {
        out->normal = m_hitNormal;
        out->dist = m_hitDist;
        return 1;
    }
    return 0;
}

// cWeaponSlizer::UpdatePhysics()  (OG 0x0048c740, 0x138; PS2 UpdatePhysics__13cWeaponSlizerFv 0x2fc8e0) -- while
// homing (state 4), ease the velocity toward the drive velocity, integrate the position, and move the sensor
// one step ahead of it.
int cWeaponSlizer::UpdatePhysics()
{
    if (state == 4) {
        Vector d = m_v1c0;
        d -= m_vel;
        Vector &vel = GetVel();
        float k = DeltaTime * 10.0f;
        vel.x += k * d.x;
        vel.y += k * d.y;
        vel.z += k * d.z;
        pos.x += DeltaTime * vel.x;
        pos.y += DeltaTime * vel.y;
        pos.z += DeltaTime * vel.z;
        m_linMomentum = vel;
        Vector ahead = pos;
        ahead.x += DeltaTime * vel.x;
        ahead.y += DeltaTime * vel.y;
        ahead.z += DeltaTime * vel.z;
        m_sensor->SetSensorPosition(ahead, m_v1b0, vel);
        return 1;
    }
    return 0;
}

#include "LegoBricks.h"   // cGeneralStatic -- the non-mobile body the sensor ray may touch

static inline float SensorAbs(float value)
{
    *(int *)&value &= 0x7fffffff;
    return value;
}

// cWeaponSensor::PreventCollisionImpulse(cCollisionInfo*)  (OG 0x0048d6c0, 0x16a; PS2 0x002fd680) -- cMobilePhysics
// slot 13. The sensor never takes an impulse; when it touches a static body that does not veto the contact,
// keep the hit nearest the ray (smallest |y| in sensor space) and its normal turned to face along the ray.
int cWeaponSensor::PreventCollisionImpulse(cCollisionInfo *info)
{
    if (info->bodyA->m_owner == this) {
        cObject *other = info->bodyB->m_owner;
        if (other->m_physics->IsMobile(0) == 0 &&
            ((cGeneralStatic *)other)->PreventCollisionImpulse(info) != 1) {
            m_hit++;
            Vector p = info->hitPoint;
            Quaternion &q = quat;
            Quaternion inv = q;
            inv.x = -q.x;
            inv.y = -q.y;
            inv.z = -q.z;
            inv.w = q.w;
            Matrix m;
            m = inv;
            p *= m;
            float d = SensorAbs(p.y);
            if (m_hitDist > d) {
                m_hitDist = d;
                m_hitNormal = info->normal;
                Vector &n = m_hitNormal;
                if (n.x * m_facing.x + n.y * m_facing.y + n.z * m_facing.z < 0.0f)
                    n *= -1.0f;
            }
        }
    }
    return 1;
}