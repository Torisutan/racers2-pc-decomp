// Weapon ThunderBall.cpp — cWeaponThunderBall. PS2 twin Weapon ThunderBall.cpp / cWeaponThunderBall. Backend base.

#include "WeaponThunderBall.h"
#include "LegoRacer.h"   // cLegoRacer::m_mobile (+0x1e8)
#include "MathsConstants.h"
#include "Camera.h"

const float cWeaponThunderBall::m_ThunderBuildTime = 4.5f;   // 0x00533e64
const float cWeaponThunderBall::m_ThunderFireTime = 0.0f;    // 0x00533e68

// The sphere's step around (a sixteenth of a full turn) and down (a sixteenth of a half turn). Names [inferred].
static float SphereSliceAngle = (PI + PI) * 0.0625f;   // 0x00576f20
static float SphereStackAngle = PI * 0.0625f;          // 0x00576a48

// cWeaponThunderBall::cWeaponThunderBall(sInitLegoWeapon*)  (OG 0x0048e4f0, 0x20 bytes) -- unlike the other
// weapons it leaves m_kind alone.
cWeaponThunderBall::cWeaponThunderBall(sInitLegoWeapon *init) : cLegoWeapon(init)
{
}

// cWeaponThunderBall::~cWeaponThunderBall()  (OG 0x0048e550, 0x12 bytes) — restore both vtables (primary
// 0x00533ed8 @+0, secondary 0x00533e88 @+0x58) then tail-call (jmp) the cGeneralMobile base dtor 0x004bcea0.
// The body is EMPTY on purpose: all 0x12 bytes are compiler-generated from the class shape, and MSVC
// derives ??_G (0x0048e530) and the adjustor{88} thunk (0x0048fd20) from this one definition.
// auto_inline(off) keeps it out-of-line so ??_G emits a real masked-reloc CALL.
#pragma auto_inline(off)
cWeaponThunderBall::~cWeaponThunderBall()
{
}
#pragma auto_inline(on)

// cWeaponThunderBall::ActivateWeapon(cLegoRacer*)  (OG 0x0048f060, 0x63 bytes, ends 0x0048f0c3 then
// THIRTEEN `90`; PS2 ActivateWeapon__18cWeaponThunderBallFP10cLegoRacer 0x003016c0) -- run the cLegoWeapon
// base activation, then seed the beam state: the 2.0f @+0x1a0, the two beam colours @+0x210/+0x214, and two
// zeroed counters @+0x1b0/+0x1b8.
//
// THE TWO COLOURS ARE BY-VALUE TEMPORARIES BUILT BYTE-BY-BYTE IN ONE REUSED STACK SLOT, then read back as
// dwords: `mov cl,0xff` / `mov al,0x80` and four `mov byte ptr [esp+N]` for the first, a partial rewrite
// (`mov cl,0x10`) for the second. BOTH are built before EITHER is stored -- that is MSVC scheduling, not
// source order. The second temporary re-writes [esp+8] with 0xff even though the slot already holds it,
// because it is a fresh object, not an edit of the first.
//
// The base call leaves ecx alone: `push esi` / `mov esi,ecx` / `push eax` / `call` -- the entry `this`
// flows into cLegoWeapon::ActivateWeapon (0x004814b0) unchanged, the same shape 32c read on cWeaponStealth.
// cWeaponThunderBall::DeactivateWeapon()  (OG 0x0048f190, 0x34 bytes, ends 0x0048f1c3 then twelve `90`;
// next function cWeaponThunderBall::UpdateObject at the 16-byte-aligned 0x0048f1d0) -- raise the bit-3
// hide/sleep flag on the flags word @+8, run the cLegoWeapon base deactivate, then clear the counter @+0x1b0.
//
// THE FLAG BLOCK IS THE ESTABLISHED "DEAD `or eax,0x2000000`" IDIOM, not a floor: the never-taken re-test
// `if ((f & 8) == 0)` must be written LITERALLY or VC6 emits nothing for it (see the note on
// cLegoBrickObject::Deactivate in src/brick/BrickBuilder.cpp). The flags word is CACHED in a local across
// the block -- the OG loads `[esi+8]` once into EAX and stores it back twice.
//
// The base call leaves ecx alone (`mov ecx,esi` / `call 0x00481500`), the same shape ActivateWeapon uses.
void cWeaponThunderBall::DeactivateWeapon()
{
    unsigned int *pf = &m_objControl;
    unsigned int f = *pf;
    if ((f & 8) != 8) {
        f |= 8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
    cLegoWeapon::DeactivateWeapon();   // cLegoWeapon::DeactivateWeapon 0x00481500
    m_stage = 0;
}

void cWeaponThunderBall::ActivateWeapon(cLegoRacer *racer)
{
    cLegoWeapon::ActivateWeapon(racer);   // cLegoWeapon::ActivateWeapon 0x004814b0
    m_radius = 2.0f;
    m_colourA = cTBColour(0xff, 0x80, 0x80, 0x80);
    m_colourB = cTBColour(0xff, 0x10, 0x10, 0x80);
    m_i1b8 = 0;
    m_stage = 0;
}

// cWeaponThunderBall::GetObjectSize()  (OG 0x0048e510; PS2 cWeaponThunderBall::GetObjectSize) -- the object size.
int cWeaponThunderBall::GetObjectSize()
{
    return 0x258;
}

// cWeaponThunderBall::GetTotalWeaponEffectTime()  (OG 0x0048e520; PS2 cWeaponThunderBall::GetTotalWeaponEffectTime)
// -- build-up time + fire time. Names from SLES; addresses are relocs (masked).
float cWeaponThunderBall::GetTotalWeaponEffectTime()
{
    return m_ThunderBuildTime + m_ThunderFireTime;
}

// cWeaponThunderBall::ShutDownObject()  (OG 0x0048efc0, 0xa0 bytes; slot 7; PS2 0x00301600) — run the
// cLegoWeapon base teardown, stop the weapon's three looping sounds (@+0x24c/+0x250/+0x254) via the sound
// system, free its material (@+0x1e4) and two textures (@+0x1ec/+0x1e8) through the renderer, then tear down
// and free the effect render group (@+0x1dc).
void cWeaponThunderBall::ShutDownObject()
{
    cLegoWeapon::ShutDownObject();
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->SfxRemoveSound((cSoundEffect *)m_soundA);
    ss->SfxRemoveSound((cSoundEffect *)m_soundB);
    ss->SfxRemoveSound(m_fireSink);
    gpRenderer->UnloadMaterial(m_material);
    gpRenderer->UnloadTexture(m_texture1, 1);
    gpRenderer->UnloadTexture(m_texture2, 1);
    cRenderGroup *rg = m_renderGroup;
    if (rg != 0) {
        rg->~cRenderGroup();
        operator delete(rg);
        m_renderGroup = 0;
    }
}

// cWeaponThunderBall::UseWeapon()  (OG 0x0048f0d0, 0xb9 bytes; PS2 cWeaponThunderBall::UseWeapon) — arm the
// thunderball: state@+0x184 = 5; if the collision-asleep bit (8) is set, clear it and re-arm bit 0x2000000;
// clear one per-racer scratch slot @+0x1bc for each active racer (count @ gpRaceData+0x18); reset the charge
// fields (+0x19c = 0, +0x1b0 = +0x1b4 = 2); notify the fire sink @+0x254 (slot 13); then snapshot the aim
// position from the owning racer's embedded aim source (this+0x190 -> +0x1e8 -> +0x58, slot 5) into +0x218
// and set the build timer +0x1a8 = 1.2f, +0x1ac = 0.
void cWeaponThunderBall::UseWeapon()
{
    state = 5;

    // Wake rendering: the inlined cObjectControl::SetSleepingRender(0) (LR2.MAP address-less inline; see
    // cHUDManager::SetHUDArrowEnabled). The "re-test after clearing" is that helper's own wake check.
    if (m_control.sleepRender != 0) {
        m_control.sleepRender = 0;
        if (m_control.sleepRender == 0)
            m_objControl |= 0x2000000;
    }

    // Guard FIRST, then set up the walking pointer: the OG tests the racer count before the `lea`, so
    // the pointer must not be live across the guard (otherwise it costs a callee-saved register).
    int i = 0;
    if (gpRaceData->m_numRacers > 0) {
        int *slot = m_hit;
        do {
            *slot = 0;
            i++;
            slot++;
        } while (i < gpRaceData->m_numRacers);
    }

    m_i19c = 0;
    m_stage = 2;
    m_i1b4 = 2;
    m_fireSink->StartSound();

    // The owner racer's vehicle mobile; its cMobilePhysics base (+0x58) slot 5 = GetPosition.
    Vector *aim = m_target->m_mobile->GetPosition();
    m_centre = *aim;
    m_buildTimer = 1.2f;
    m_i1ac = 0;
}

#include "GameData.h"   // gpRaceData @0x0053e3c0 -- racer count at +0x18, racer array at +0x28

extern "C" double sqrt(double);
#pragma intrinsic(sqrt)

// cWeaponThunderBall::RadiusCollisionCheck(int, int)  (OG 0x0048f710, 0x134; PS2
// RadiusCollisionCheck__18cWeaponThunderBallFii 0x302050) -- body-confirmed.
// Sweep every racer (count gpRaceData+0x18, array gpRaceData+0x28) except the firing racer (+400).
// A racer inside the current blast radius (+0x1a0 of the distance from the ball centre at
// +0x218..+0x220) that has not already been hit this discharge (per-racer flag array at +0x1bc) is
// flagged and takes the shock, at DOUBLE damage during the early stages (stage < 3).
// Returns 1 if anyone was hit.
// Shape from PS2 0x302050: counted for-loop indexing m_racers[i] / m_hit[i], a single ret, the centre
// copied into a local Vector. The hoisted `amount` local is UNEVIDENCED (PS2 converts in each arm).
// NEAR-OK 99.5: the OG also stores d.z back to the local (one extra fst).
int cWeaponThunderBall::RadiusCollisionCheck(int stage, int damage)
{
    int ret = 0;
    int n = gpRaceData->m_numRacers;
    for (int i = 0; i < n; i++) {
        cLegoRacer *racer = gpRaceData->m_racers[i];
        if (racer != 0 && racer != m_target) {
            Vector d = m_centre;
            Vector *rp = racer->m_mobile->GetPosition();
            d.x = d.x - rp->x;
            d.y = d.y - rp->y;
            d.z = d.z - rp->z;
            if ((float)sqrt(d.x * d.x + d.y * d.y + d.z * d.z) <= m_radius && m_hit[i] == 0) {
                float amount = (float)damage;
                m_hit[i] = 1;
                if (stage < 3)
                    racer->HitRacerWithWeapon(6, amount + amount, 0);
                else
                    racer->HitRacerWithWeapon(6, amount, 0);
                ret = 1;
            }
        }
    }
    return ret;
}


// `IsSphereInside` was TU-local here through 15u; PROMOTED to the spine in 15v once cSteamPoint::Render
// 0x004d0890 turned out to inline the identical loop. All the load-bearing source shapes and the
// measured-inert cursor bias are documented in the header.
#include "CullingPlanes.h"


// cWeaponThunderBall::Render()  (OG 0x0048fbf0, 0x8a; PS2 Render__18cWeaponThunderBallFv 0x302670) --
// cull the ball against the current camera's planes using its radius @+0x1a0 and position @+0x218; if it
// survives, key it into the renderer's draw list by depth, biased 10 nearer and clamped at zero.
void cWeaponThunderBall::Render()
{
    // Hoisted: the OG's FIRST instruction after the frame is `mov eax,[0x00679ef0]` -- the camera is
    // loaded BEFORE `this` is parked in edi. Reading the radius off `this` first costs eax (and with it
    // the 1-byte `a1` short encoding that only exists for eax).
    char *cam = (char *)gCurrentCamera;
    if (IsSphereInside(m_radius, cam, &m_centre)) {
        int z = gpRenderer->GetZOrder(&m_centre);
        z = z - 10;
        if (z < 0)
            z = 0;
        // gpRenderer is RE-READ here -- the OG loads 0x00549dfc a SECOND time (Rule 6).
        gpRenderer->device->DrawBatch(5, 0, this, z);
    }
}

// cWeaponThunderBall::RenderDirectly(void*)  (OG 0x0048fc80, 0x9e; PS2 0x003026f0) -- draw the spinning ball:
// on the firing racer while it builds up, at the launch point afterwards.
void cWeaponThunderBall::RenderDirectly(void *)
{
    Matrix rotation;
    rotation.RotAnglesToMatrix(m_rotation);

    Vector position;
    if (m_i1b4 != 1 && m_stage < 3)
        position = m_target->m_mobile->m_renderObject->m_position;
    else
        position = m_centre;

    gpRenderer->SetWorldMatrix(&rotation, &position);
    gpRenderer->ProcessAndRenderGeometry(*m_renderGroup);
}
