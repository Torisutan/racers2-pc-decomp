// Weapon Bloodhound.cpp — cWeaponBloodhound. PS2 twin Weapon Bloodhound.cpp / cWeaponBloodhound. Backend base.

#include <math.h>
#include "WeaponBloodhound.h"
#include "LegoRacer.h"   // cLegoRacer::GetEdgeControlData (0x44a520) + IsStealthy (0x44b0a0)
#include "CheckPoint.h"   // cCheckPointObjectInfo::m_i3c (race position)
#include "GameData.h"    // gpRaceData @0x0053e3c0 (player list: count @+0x18, racer* array @+0x28, stride 4)

#include "EffectsManager.h"   // g_effectsManager @0x0055449c (cEffectsManager*)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "MathsConstants.h"
#include "MiniFigConstants.h"
#include "RaceStartConstants.h"
#include "PoolConstants.h"

// Launch: the hound rises at m_LaunchSpeed and slows to a stop over m_LaunchTime. Names [inferred].
const float cWeaponBloodhound::m_LaunchTime = 1.2f;                     // 0x0053356c
static const float m_LaunchSpeed = 4.5f;                                // 0x00533570
static const float m_LaunchDeceleration = -(m_LaunchSpeed / cWeaponBloodhound::m_LaunchTime);   // 0x00573228
static const float m_EngineSoundDelay = cWeaponBloodhound::m_LaunchTime - 1.0f;            // 0x00573790
// cWeaponBloodhound::m_FlareOffset in LR2.MAP.
static const Vector m_FlareOffset(0.0f, 0.3f, -2.2f);                  // 0x005736f8
const cBGRA cWeaponBloodhound::m_EngineColour = 0xfff88328;            // 0x005737b4  orange

// The hound's spawn descriptor (LR2.MAP).
sInitLegoWeapon DefaultLWBloodhoundInit = sInitGeneralMobile(   // 0x00573580
    sInitCObject(10),
    sInitMobilePhysics(
        sInitAtomPhysics(Vector(0.0f, 0.0f, 0.0f), Quaternion(Vector(0.0f, 0.0f, 0.0f), 1.0f), 0.5f, 0.5f, 0),
        1.0f, MatDiag(1.0f, 1.0f, 1.0f)),
    sFileName("game data\\common\\weapons\\bloodhound\\models\\bloodhound_weapon.md2"));

// cWeaponBloodhound::CheckForTargettingChange(int)  (OG 0x004827c0, 295B; PS2 0x003235b0) -- retarget the
// bloodhound at the racer in the next occupied lane. Determine a scan direction (`a`): forced to -1 when there
// is no current target or the caller passed non-zero or the launcher's edge-control has the reverse bit (0x80);
// forced to +1 only when the forward bit (0x100) is set; else (control neutral) abort. Then, starting from the
// current lane (target's, or the launcher's, +0x120->+0x3c), step lane by `a` (wrapping 1..playerCount) and, for
// each stepped-to lane, scan the race's racer array (@gpRaceData+0x28, count @+0x18) for the racer in that lane;
// the first one that is not the launcher, is targettable (+0xdc==1) and is not stealthy becomes the new target
// (+0x4cc). Bounded by two counters so it never loops past the racer count.
//
// REIMPLEMENTED (not blessed): behaviourally exact and BYTE-IDENTICAL for the ~37-instruction prologue+filter
// (verified by hand: dumpbin of our obj matches the Ghidra listing 0x4827c0..0x482852 exactly). The residual is
// a register-COLOURING cascade in the lane-scan loop: the OG keeps the outer countdown in ECX and the reloaded
// player-count in EAX; MSVC here colours the countdown into EAX and the count into EDX (reordering `lane+=a`
// ahead of the count read already flipped the direction reg `a` into EDX to match).
// TOOL-VERIFIABLE SINCE 2026-10-20 -- this paragraph's earlier "CANNOT be tooling-verified" claim is
// SUPERSEDED. The whole-exe sweep slice for this entry IS still misaligned (the switch table at 0x004827a8
// eats the entry byte 0x83), but the sanctioned NON-SWEEP slice source now exists:
// src/weapons/goldens/cWeaponBloodhound.CheckForTargettingChange.og.lst -- 94 insns, 0x004827c0..0x004828e7,
// retail bytes, re-phased by nop-filling the DATA gap OUTSIDE the body. Measured against it at the pinned
// base + "/nologo /c /O2 /Gd /Gy- /GF- /Zl": og=94 ours=90 counts-agree=no, skeleton 78.3%,
// register-normalized 78.3%, control-flow 90.2%, FIRST DIVERGENCE = OG #43 `mov ecx,eax`. Read that pair
// together: the register-normalized score does NOT beat the skeleton score, so the residual is NOT pure
// register colouring -- the countdown/player-count register ROLES and the lane-scan loop SHAPE both differ.
// No golden, no bless. Packet:
// docs/evidence/Weapon Bloodhound.cpp/evidence-004827c0-og-lst-slice-2026-10-20.md
void cWeaponBloodhound::CheckForTargettingChange(int a)
{
    int dir;
    if (m_huntTarget == 0) {
        dir = 1;
    } else {
        dir = a;
        if (a == 0 && gpRaceData->m_numRacers <= 2)
            return;
    }
    int flags = *(int *)((char *)m_target->GetEdgeControlData(0) + 4);
    if (dir != 0 || (flags & 0x80))
        a = -1;
    else if ((flags & 0x100) == 0)
        return;
    else
        a = 1;

    int lane;
    if (m_huntTarget != 0)
        lane = m_huntTarget->m_checkPointInfo->m_i3c;
    else
        lane = m_target->m_checkPointInfo->m_i3c;

    int local_c = gpRaceData->m_numRacers;
    int cnt = gpRaceData->m_numRacers;
    do {
        lane += a;
        int pc = gpRaceData->m_numRacers;
        if (lane < 1)
            lane = pc;
        else if (lane > pc)
            lane = 1;
        cnt--;
        int i = 0;
        if (pc > 0) {
            cLegoRacer **racers = gpRaceData->m_racers;
            do {
                cLegoRacer *racer = racers[i];
                if (racer->m_checkPointInfo->m_i3c == lane) {
                    if (racer != m_target && racer->m_cameraMode == 1
                        && racer->IsStealthy() == 0) {
                        m_huntTarget = racer;
                        return;
                    }
                    local_c--;
                    break;
                }
                i++;
            } while (i < pc);
        }
    } while (local_c >= 0 && cnt >= 0);
}

// cWeaponBloodhound::ActivateWeapon(cLegoRacer*)  (OG 0x00482180, 0x47 bytes; PS2 0x00322d80) — run the
// cLegoWeapon base activate, cache the launcher object's collision handle (@+0x190 ->+0x60) into @+0xf4,
// clear @+0x4cc, arm the targetting flag @+0x188 = 1, kick a targetting-change check, then reset @+0x1e8 = -1.
// Body-confirmed == PS2 ActivateWeapon (identical stores + order; PC offsets == PS2, no ABI shift).
void cWeaponBloodhound::ActivateWeapon(cLegoRacer *racer)
{
    cLegoWeapon::ActivateWeapon(racer);
    // Adopt the launcher's physics group (cMobilePhysics::m_physGroup @+0x58+0x9c) so it never hits it.
    m_physGroup = m_target->m_i60;
    m_huntTarget = 0;
    f188 = 1;
    CheckForTargettingChange(1);
    m_flareSlot = -1;
}

// cWeaponBloodhound::DeactivateWeapon()  (OG 0x00482380, 0x78; PS2 DeactivateWeapon__17cWeaponBloodhoundFv) --
// set the two weapon flags, stop the trail effect (slot 14), free the tracked particle if any, clear +0x4cc,
// then run the cLegoWeapon base deactivate.
void cWeaponBloodhound::DeactivateWeapon()
{
    // THE FLAG PROLOGUE MUST GO THROUGH A CACHED LOCAL, NOT THE MEMORY LVALUE. The previous body wrote
    // `if ((*f & 8) != 8) { *f |= 8; if ((*f & 8) != 8) *f |= 0x2000000; }` and scored 69.4%, with the note
    // blaming the vendored VC6 for eliminating the inner branch as provably false. It is not the toolchain:
    // reading and writing through `*f` lets VC6 track the value in memory and fold the re-test, while a
    // cached `unsigned int f` reproduces the OG's `or al,8; test al,8; mov [esi+8],eax; jnz` exactly.
    // Same correction as ticks 13v/13w/13x -- fourth instance of this floor class, fourth byte match.
    // Note the SECOND block carries NO re-test (`or al,2; mov [esi+8],eax`, fall through): per-block, always.
    unsigned int *pf = &m_objControl;
    unsigned int f = *pf;
    if ((f & 8) != 8) {
        f |= 8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
    f = *pf;
    if ((f & 2) != 2) {
        f |= 2;
        *pf = f;
    }
    m_trail->StopSound();
    if (m_flareSlot != -1) {
        ((cEffectFlares *)gTheGameManager.m_effectsMgr->flares)->StopFlare(m_flareSlot);
        m_flareSlot = -1;
    }
    m_huntTarget = 0;
    cLegoWeapon::DeactivateWeapon();
}

// cWeaponBloodhound::GetObjectSize()  (OG 0x004819d0; PS2 cWeaponBloodhound::GetObjectSize) -- the object size.
int cWeaponBloodhound::GetObjectSize()
{
    return 0x4f0;
}

// cWeaponBloodhound::GetTotalWeaponEffectTime()  (OG 0x004819e0; PS2 cWeaponBloodhound::GetTotalWeaponEffectTime) -- sum of the effect-time
// components (1 static float). Names from SLES; addresses are relocs (masked).
float cWeaponBloodhound::GetTotalWeaponEffectTime()
{
    return m_LaunchTime;
}

// cWeaponBloodhound::ShutDownObject()  (OG 0x00482100, PS2 0x00322cd0, vtable slot 7) — un-shadow the weapon's
// render object (@+0x48), run the cLegoWeapon base teardown, stop the 3 tracking sounds (@+0x4ec/+0x4e8/+0x4e4),
// then unload the 3 tracking textures (@+0x4c0/+0x4bc/+0x4b8, high index first).
void cWeaponBloodhound::ShutDownObject()
{
    ((cRenderObject *)((void *)this->cObject::m_renderObject))->SetShadowable(0, 0, 1);
    cLegoWeapon::ShutDownObject();   // cLegoWeapon::ShutDownObject 0x00451be0 (PS2 0x002e7a40)
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->SfxRemoveSound((cSoundEffect *)m_soundB);
    ss->SfxRemoveSound(m_trail);
    ss->SfxRemoveSound((cSoundEffect *)m_soundA);
    int *p = &m_textures[2];
    int i = 3;
    do {
        gpRenderer->UnloadTexture(*p, 1);
        --p;
        --i;
    } while (i != 0);
}

#include "Maths.h"   // Vector

#include "LegoObjectMessages.h"   // LRMSG_* message-name globals


// **`Vector d = aim;` PLUS COMPOUND `-=` IS LOAD-BEARING — DO NOT REWRITE IT COMPONENT-WISE.** The OG
// STRUCT-COPIES aim into a second stack Vector (`mov eax,[esp+8]`/`mov ecx,[esp+12]`/`mov edx,[esp+4]` ->
// `[esp+20]`/`[esp+24]`/`[esp+16]`) and subtracts in place; that copy IS the second of the OG's two stack
// Vectors (24 bytes of frame). Building `d` component-wise from `aim - field` keeps it in registers and
// scores 76.8 against 90.1 for this form (measured 24s, base). A NAMED Vector for the DIFFERENCE does not
// work — the copy must be OF `aim`.
// cWeaponBloodhound::AttackTarget()  (OG 0x00483030, 0xd2; PS2 AttackTarget__17cWeaponBloodhoundFv
// 0x3240a0) -- body-confirmed. With no target, report done (1). Otherwise aim 1.5 units above the
// target's position, steer there via FlyTowardsPoint, and if the bloodhound is now within a squared
// distance of 3.0 of that aim point, switch to state 5 and deliver the hit. Returns 0 while flying.
int cWeaponBloodhound::AttackTarget()
{
    if (m_huntTarget == 0)
        return 1;
    Vector aim = *m_huntTarget->m_mobile->GetPosition();
    aim.y = aim.y + 1.5f;
    FlyTowardsPoint(aim, 1);
    Vector d = aim;
    d.x -= pos.x;
    d.y -= pos.y;
    d.z -= pos.z;
    if (d.x * d.x + d.y * d.y + d.z * d.z < g_three52f440) {
        f188 = 5;
        m_huntTarget->ProcessMessage(LRMSG_HitByBloodhound, this);
    }
    return 0;
}


float cWeaponBloodhound::m_BestAngleDot;         // 0x005737b8
float cWeaponBloodhound::m_BestAngleRemainder;   // 0x005737bc
float cWeaponBloodhound::m_FastAngleDot;         // 0x005737c0
float cWeaponBloodhound::m_FastAngleRemainder;   // 0x005737c4

// cWeaponBloodhound::cWeaponBloodhound(sInitLegoWeapon*)  (OG 0x00481910, 0xb5 bytes; PS2 0x003221a0) -- the
// loop is the compiler's construction of m_burst.
cWeaponBloodhound::cWeaponBloodhound(sInitLegoWeapon *init) : cLegoWeapon(init)
{
    m_kind = 3;
    float degree = PI * (1.0f / 180.0f);
    m_BestAngleDot = (float)cos(degree * 4.0f);
    m_BestAngleRemainder = (float)sqrt(1.0f - m_BestAngleDot * m_BestAngleDot);
    m_FastAngleDot = (float)cos(degree * 8.0f);
    m_FastAngleRemainder = (float)sqrt(1.0f - m_FastAngleDot * m_FastAngleDot);
}

// cWeaponBloodhound::PreparePhysics()  (OG 0x004828f0, 0xa8 bytes; primary slot 9) -- no force until the hound
// follows its route; after that only damping.
int cWeaponBloodhound::PreparePhysics()
{
    if (f188 < 3) {
        m_accumFC = Vector(0.0f, 0.0f, 0.0f);
        return 0;
    }
    float damping = cMobilePhysics::PhysicsDampingConst;
    m_accum108.x = damping * m_angMomentum.x;
    m_accum108.y = damping * m_angMomentum.y;
    m_accum108.z = damping * m_angMomentum.z;
    damping = cMobilePhysics::PhysicsDampingConst;
    m_accumFC.x = damping * m_linMomentum.x;
    m_accumFC.y = damping * m_linMomentum.y;
    m_accumFC.z = damping * m_linMomentum.z;
    return 0;
}

// ---- cWeaponBloodhound's SECONDARY collision interface ------------------------------------------
// OG 0x00483460 (0x60, `ret 8`); PS2 cWeaponBloodhound::CollisionCallBack(cCollisionInfo*,cPhysicsCollInfo&).
// Override of the cMobilePhysics slot-15 virtual, so `this` is the +0x58 subobject: the retail
// `-0x58`s are `this` as the weapon, and `[this+0x130]` is cLegoWeapon::f188 (+0x188).
// Unless the other party is the current terrain, a body in physics group 1..1023 is ignored; otherwise
// latch f188 = 5 and tell the party it was HIT BY BLOODHOUND. GetPhysicsGroup is cAtomPhysics slot 1,
// called twice (retail re-dispatches; it is not CSE-able across a virtual call).
#include "CollisionSystem.h"   // cCollisionInfo / cAtomPhysics::m_owner
#include "StoryControl.h"      // sRaceData::m_terrain (gpRaceData+0x48)

void cWeaponBloodhound::CollisionCallBack(cCollisionInfo *info, cPhysicsCollInfo &)
{
    cObject *other = info->bodyA->m_owner;
    if (this == other)
        other = info->bodyB->m_owner;
    if (other != RaceData()->m_terrain) {
        if (other->m_physics->GetPhysicsGroup() != 0) {
            if (other->m_physics->GetPhysicsGroup() < 1024)
                return;
        }
    }
    f188 = 5;
    other->ProcessMessage(LRMSG_HitByBloodhound, this);
}

// cWeaponBloodhound::GetWeaponTarget(cLegoRacer*&)  (OG 0x004834c0, 0x42; PS2 0x003245f0) -- the racer being
// hunted, once the weapon is on its way.
int cWeaponBloodhound::GetWeaponTarget(cLegoRacer *&racer)
{
    if (m_target->m_cameraMode != 1)
        return 0;
    if (state <= 2)
        return 0;
    if (m_huntTarget == 0)
        return 0;
    racer = m_huntTarget;
    return 1;
}

// cWeaponBloodhound::UpdatePhysics()  (OG 0x004829a0, 0x154; PS2 UpdatePhysics__17cWeaponBloodhoundFv) --
// while the missile is launching (state past 3, sub-state 2) it inherits its owner's vehicle velocity plus
// speed * launch direction, with the force/torque accumulators and the angular state cleared. Then the
// ordinary mobile integration (PS2 inlines cGeneralMobile::UpdatePhysics here; the PC calls it).
// Levers (journaled, weak): the OG tests the sub-state with sub eax,2 / jne (a switch; PS2 shows an if),
// and loads the speed before the velocity copy; the velocity goes through the attested GetVel() inline.
int cWeaponBloodhound::UpdatePhysics()
{
    if (state >= 4) {
        switch (f188) {
        case 2: {
            Vector &vel = GetVel();
            float speed = m_launchSpeed;
            vel = m_target->m_mobile->GetVel();
            vel.x += speed * m_launchDir.x;
            vel.y += speed * m_launchDir.y;
            vel.z += speed * m_launchDir.z;
            m_accumFC = Vector(0.0f, 0.0f, 0.0f);
            m_accum108 = Vector(0.0f, 0.0f, 0.0f);
            m_angMomentum = Vector(0.0f, 0.0f, 0.0f);
            m_angVel = Vector(0.0f, 0.0f, 0.0f);
            break;
        }
        }
    }
    return cGeneralMobile::UpdatePhysics();
}