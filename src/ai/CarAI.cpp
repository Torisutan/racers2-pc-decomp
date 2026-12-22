// Car AI.cpp - cCarAIObject. PS2 twin Car AI.cpp / cCarAIObject. Backend base.

#include "CarAI.h"
#include "AISystem.h"   // cAISupervisor::FindWhereIAm (cross-TU call target)
#include "Maths.h"      // Vector, Quaternion::CreateLineOfSightOri
#include "Random.h"     // cRandomWrapper::GetRandomWrapper (UseNemesis inlines its LCG)
#include "PoolConstants.h"   // pooled float constants
#include "WeaponNemesis.h"   // cWeaponNemesis::m_ReleaseTime @0x00533838 (its compiland header, rule 9)
#include "IntConstants.h"    // DAT_005320b4 (0.1f stored by its bit pattern)
#include "MobilePhysics.h"   // cAtomPhysics::m_owner in the UseStealth target-state walk
#include "LegoCar.h"    // cLegoCar -- the driven mobile (racer back-link @+0x1bc, MrHatesHatesYouAll)
#include "LegoRacer.h"
#include "LegoWeapon.h" // cLegoWeapon::m_kind (DoRageUsage)
#include "RaceData.h"
#include "Minifigs.h"    // cLegoSkeleton::m_minifig -> cLegoMiniFig::racer (PinkMe)
#include "Camera.h"      // cCamera::m_velSuppress (PinkMe)
#include <math.h>
#include "MathsConstants.h"
#include "MiniFigConstants.h"
#include "RaceStartConstants.h"

// How close another racer must be to block a lane change, squared below. Name [inferred].
static const float LaneBlockDistance = 6.0f;   // 0x005320ac
float g_aiPerceptRangeSq56f7c8 = LaneBlockDistance * LaneBlockDistance;   // 0x0056f7c8

// A target counts as straight ahead within 20 degrees.
float PickupMaxDotP = (float)cos(20.0f * (PI * (1.0f / 180.0f)));   // 0x0056f7dc

// The object-registry entry of cCarAIObject; pCarAIObj points here.
cRegisterCarAIObject RegisterCarAIObject;   // 0x0056f7e0 [inferred name]
// Local externs rather than IntConstants.h / WeaponNemesis.h: a same-name/same-type declaration
// mangles identically, so it costs no symbol and avoids a header that redefines placement new here.

// cCarAIObject::InitialiseObject (OG 0x00455d60): initialise the engine object, then reset this AI.
void cCarAIObject::InitialiseObject()
{
    cObject::InitialiseObject();
    ResetObject();
}

// One entry of the heading triple-array the sub-object's slot 6 returns. Layout INFERRED from the two
// call sites only (TODO T1 -- no oracle name for the class or the fields): UpdateObject reads dwords
// +0x04/+0x10/+0x1c from one entry and +0x08/+0x14/+0x20 from the next, i.e. three 12-byte records of
// {int, float, float} (a quad per axis). Stride is NOT exercised -- only the two offsets are.
struct sCarAIHeading {
    int   _00;
    float f04, f08;
    int   _0C;
    float f10, f14;
    int   _18;
    float f1c, f20;
};

// Polymorphic sub-object embedded at (mobile + 0x58); vtable slot 5 (@+0x14) returns the world position.
// Placeholder-virtual view -- slots 5/6/7 are exercised (position, heading triple array, orientation).
// [inferred method names]
struct cCarAIPerceptionView {
    virtual void vs0(); virtual void vs1(); virtual void vs2();
    virtual void vs3(); virtual void vs4();
    virtual const Vector &GetPosition();            // slot 5 (byte offset 0x14)
    virtual const sCarAIHeading *GetHeading();      // slot 6 (byte offset 0x18)
    virtual const Quaternion *GetOri();             // slot 7 (byte offset 0x1c)
};
// The mobile object (this->m58): a 0x58-byte head then the perception view as a secondary base, so a virtual
// call through the mobile pointer dispatches via base+0x58 -- matching the OG's `[d+0x58]` addressing.
struct sCarAIMobileHead { virtual void h0(); char _pad[0x54]; };   // own vtable@0 + pad => 0x58 bytes
struct cCarAIMobile : sCarAIMobileHead, cCarAIPerceptionView {};    // perception secondary base @ +0x58

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)

// AI tuning globals (PC reads these; the PS2 build folds them into the literal `x + 0.75`). [inferred names]
#include "BuilderCommon.h"   // g_one52f2d0 @0x0052f2d0 (same float; DAT_ was a dup)
#include "RaceControl.h"   // cRaceManager @0x00554474 -- CarAI called it a "session object
                          // pointer (state @+0x58)", which is cRaceManager's own +0x58 state.

#include "String24.h"   // the attested first parameter type
#include "WeaponsManager.h"   // cWeaponsManager + g_weaponsManager @0x005544a4
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "LegoObjectMessages.h"   // LRMSG_* message-name globals

int cCarAIObject::RefCount; // 0x0056f818; PS2 LR2.MAP names cCarAIObject::RefCount

// cCarAIObject::GetObjectSize()  (OG 0x00455ce0; PS2 cCarAIObject::GetObjectSize) -- the object size.
int cCarAIObject::GetObjectSize()
{
    return 0x32c;
}

// cRegisterCarAIObject::MakeGameObj(int, void*)  (OG 0x00455c70, 0x25 bytes) — allocate a cCarAIObject (0x32c
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x32c.
void *cRegisterCarAIObject::MakeGameObj(int version, void *initData)
{
    cCarAIObject *obj = (cCarAIObject *)::operator new(0x32c);
    if (obj != 0)
        return new (obj) cCarAIObject(*(sInitCObject *)initData);
    return 0;
}

// cCarAIObject::cCarAIObject(sInitCObject&) (PC 0x00455ca0, 0x40 bytes). The shared AI bases forward
// the category and descriptor to cObject; the constructor then clears its controller state and records
// the next per-class instance index.
cCarAIObject::cCarAIObject(sInitCObject &init)
    : cLegoAIObject(9, &init)
{
    ++RefCount;
    m_instanceIndex = RefCount;
}

// cCarAIObject::IsTrackAIIsCrapAt()  (OG 0x00458680, 0x2b bytes; PS2 0x27fc30) -- static; true only when the
// story session (the pointer @0x53e3c0) reports mode +8==6, sub-mode +0xc in {2,4}, and stage +0x10==5.
// Body-confirmed == PS2 cCarAIObject::IsTrackAIIsCrapAt (PS2 reads the object gp-relative; PC via the pointer).
int cCarAIObject::IsTrackAIIsCrapAt()
{
    sRaceData *g = RaceData();
    if (g->m_gameMode != 6)
        return 0;
    if (g->m_world != 2 && g->m_world != 4)
        return 0;
    return g->m_track == 5;
}

// cCarAIObject::UseCorkscrew(int)  (OG 0x00458fe0, 0x56 bytes; PS2 0x280960) -- fire the standard projectile
// bookkeeping, then (when `use` set and the corkscrew flag bit 8 clear) if the AI is far enough ahead of its
// target (scaled distance + lead < limit) latch flag bit 8 and store 1.0f at +0x2e4. Body-confirmed == PS2.
// FLOOR (REIMPLEMENTED, no golden): 87.5% skeleton, 100% control-flow, FP correct. Residual is a reg-alloc
// artifact -- the OG hoists the mask 8 into CL (survives the `fnstsw ax` clobber) and reloads the flag byte into
// AL; no source shape or backend (base/sp5/rtm/pack) reproduces the cross-block constant-in-register hoist.
void cCarAIObject::UseCorkscrew(int use)
{
    StandardProjectileUsage();
    if (use != 0 && m_control.m_driving.useWeapon == 0) {
        float ahead = g_one532084 * m_targetDist;
        float margin = g_one532084 * 0.75f;
        if (ahead + margin < m_aheadDist) {
            m_control.SetButton(8, 1);
            m_weaponTimerBits = 0x3f800000;
        }
    }
}

// cCarAIObject::SwitchingToAIControl()  (OG 0x00458cf0, 0x7d bytes; PS2 0x280500) -- when the AI supervisor
// (@+0x60) has registered sections and a current section (@+0x68) exists, snapshot the section/index into
// +0x270/+0x274, re-localise via cAISupervisor::FindWhereIAm using the mobile's perception position, then
// reset the AI-control latches (+0x2c8/+0x2b0 = 1, +0x26c = 0) and zero the +0x74..+0x1f4 path buffer.
// Body-confirmed == PS2 SwitchingToAIControl (PC vtable/slot offsets differ from PS2; PC wins).
void cCarAIObject::SwitchingToAIControl()
{
    if (0 < m_supervisor->m_i58 && m_section != 0) {
        m_prevSection = m_section;
        m_prevSectionNode = m_sectionNode;
        cCarAIMobile *mobile = (cCarAIMobile *)m_mobile;
        const Vector &pos = mobile->GetPosition();
        m_supervisor->FindWhereIAm(&m_section, &m_sectionNode, pos);
    }
    m_state = 1;
    m_forwards = 1;
    m_cutSceneState = 0;
    for (sAITargetSlot *p = m_targets; p != &m_targets[32]; p++) {
        p->m_distance = 0.0f;
        p->m_cosAngle = 0.0f;
        p->c = 0;
    }
    m_numTargets = 0;
}

// cCarAIObject::MrHatesHatesYouAll()  (OG 0x00459460, 0x8d bytes; PS2 0x280f30) -- when the mobile's state
// bitfield (@+8, bits [13..] == 3) marks the "nemesis" case, emit two debug messages, then decay the rage
// timer (@+0x320) by 0.05 and clamp it up to 1.0 (also clearing @+0x31c). Body-confirmed == PS2.
void cCarAIObject::MrHatesHatesYouAll()
{
    // The driven mobile is the AI's cLegoCar (racer back-link @+0x1bc); the type test reads the cObject
    // control word's bits 13.. (object category 3).
    cLegoCar *mobile = (cLegoCar *)m_mobile;
    if ((unsigned char)(mobile->m_objControl >> 0xd) == 3) {
        void *packet[2];
        packet[0] = mobile->racer;
        packet[1] = (void *)8;
        gTheGameManager.m_weaponsMgr->ProcessMessage(LRMSG_PlayerDemandsWeapon, (void *)packet);
        gTheGameManager.m_weaponsMgr->ProcessMessage(LRMSG_PlayerFiresWeapon,
                            ((cLegoCar *)m_mobile)->racer);
    }
    float x = m_rageLimit - g_pt05_52fae0;
    m_rageBits = 0;
    m_rageLimit = x;
    if (x < g_one52f2d0)
        m_rageLimitBits = 0x3f800000;
}

// cCarAIObject::UseStealth(int)  (OG 0x00459040, 0x70 bytes; PS2 0x2809f0) -- when `use` is clear just latch
// the stealth flag (bit 8) + store the stealth power (@+0x2e4). Otherwise scan the current section list
// (@+0x1f4 count, elements @+0x74 stride 0xc) and, on the first entry whose state bitfield ((.+8 >> 0xd) & 0xff)
// is 3 or 4, latch + store and break out. Body-confirmed == PS2. The button goes through cControlData::SetButton
// (the inline is what makes the OG re-read +0x1f4 in the found branch).
void cCarAIObject::UseStealth(int use)
{
    if (use == 0) {
        m_control.SetButton(8, 1);
        m_weaponTimerBits = DAT_005320b4;
        return;
    }
    for (int i = 0; i < m_numTargets; i++) {
        unsigned int v = (m_targets[i].c->m_owner->m_objControl >> 0xd) & 0xff;
        if (v == 3 || v == 4) {
            m_control.SetButton(8, 1);
            m_weaponTimerBits = DAT_005320b4;
            i = m_numTargets;
        }
    }
}

// cCarAIObject::UpdateLockedState()  (OG 0x00458d70, 0x4d bytes; PS2 0x2805b0) -- while the AI is in a locked
// path-follow state (@+0x2c8 == 1 or 3), scan the section list (@+0x74 stride 0xc) for the target section
// (@+0x284); if it is NOT present, drop back to state 1 and clear @+0x26c. Body-confirmed == PS2.
void cCarAIObject::UpdateLockedState()
{
    int notFound = 1;
    int n;
    if ((m_state == 1 || m_state == 3) && (n = m_numTargets - 1) > 0) {
        cAtomPhysics *target = m_tracked;
        sAITargetSlot *p = m_targets;
        do {
            if (p->c == target)
                notFound = 0;
            p++;
            n = n - 1;
        } while (n != 0);
        if (notFound == 0) {
            m_cutSceneState = 0;
            m_state = 1;
        }
    }
}

// cCarAIObject::Recovering()  (OG 0x00457430, 0x231 bytes; PS2 Recovering__12cCarAIObjectFv 0x0027e370) --
// steer back onto the racing line: aim at the current node, and once inside the node's narrower half-width
// drop back to following (state 1). Between one and four widths out, blend the aim toward the supervisor's
// average curve, fully curve-ward at the edge of the node. Accelerate, no brake or reverse.
// Same node/aim shape as cBonusAIObject::Recovering (BonusgameAI.cpp).
void cCarAIObject::Recovering()
{
    m_stuckTimer += cMobilePhysics::DeltaTime * 0.3f;
    if (m_supervisor->m_i58 > 0 && m_section != 0) {
        cAISection::sAINode *node = &m_section->m_nodes[m_sectionNode];
        m_steeringDirection = node->pos;
        m_steeringDirection -= *m_mobile->GetPosition();
        if (m_steeringDirection.GetLengthSquared() < 0.001f)
            m_steeringDirection = Vector(0.0f, 0.0f, 1.0f);
        float dist = m_steeringDirection.Normalise();
        float width = node->rightWidth > node->leftWidth ? node->leftWidth : node->rightWidth;
        if (dist < width) {
            m_state = 1;
            m_stuckTimer = 0.0f;
        } else if (width * 4.0f > dist) {
            float t = (dist - width) / (width * 3.0f);
            Matrix *m = m_mobile->GetRotationMat();
            Vector curve;
            m_supervisor->GetAverageCurve(&m_section, &m_sectionNode, *m_mobile->GetPosition(), m_forwards,
                                          curve, 0, Vector(m->m[2], m->m[5], m->m[8]));
            curve *= 1.0f - t;
            m_steeringDirection *= t;
            m_steeringDirection += curve;
        }
    }
    m_control.SetButton(1, 1);
    m_control.SetButton(2, 0);
    m_control.SetButton(4, 0);
}

// cCarAIObject::DoMoveToPoint(float)  (OG 0x004595c0, 0x1f0 bytes; PS2 DoMoveToPoint__12cCarAIObjectFf 0x00281100)
// -- drive to the cut-scene point: the pulled-back target while a cut scene runs (speed limits 17/12), the
// `from` point otherwise (12/7). Aim flat at it, accelerate, swerve around anything perceived ahead and
// nearer than the point, brake above the upper limit and coast above the lower one. Arriving ends the cut
// scene, or (outside one) stops the car and reports the target reached.
void cCarAIObject::DoMoveToPoint(float)
{
    float brakeSpeed, coastSpeed;
    if (m_cutSceneActive) {
        m_steeringDirection = m_cutSceneTarget;
        coastSpeed = 12.0f;
        brakeSpeed = 17.0f;
    } else {
        m_steeringDirection = m_cutSceneFrom;
        coastSpeed = 7.0f;
        brakeSpeed = 12.0f;
    }
    Vector pos = *m_mobile->GetPosition();
    m_steeringDirection -= Vector(pos.x, 0.0f, pos.z);
    if (m_steeringDirection.GetLengthSquared() < 0.001f)
        m_steeringDirection = Vector(0.0f, 0.0f, 1.0f);
    float dist = m_steeringDirection.Normalise();
    m_control.SetButton(1, 1);
    m_control.SetButton(2, 0);
    m_control.SetButton(4, 0);
    for (int i = 0; i < m_numTargets; i++) {
        if (m_targets[i].m_cosAngle > PickupMaxDotP && m_targets[i].m_distance < dist) {
            m_tracked = m_targets[i].c;
            DoObstacleAvoid();
        }
    }
    if (m_speed > brakeSpeed)
        m_control.SetButton(2, 1);
    else if (m_speed > coastSpeed)
        m_control.SetButton(1, 0);
    if (m_cutSceneActive) {
        if (dist < 8.0f)
            m_cutSceneActive = 0;
    } else if (dist < 4.0f) {
        m_control.SetButton(2, 1);
        m_reachedTarget = 1;
    }
}

// cCarAIObject::IAmStuckHelpMe()  (OG 0x00458540, 0x131 bytes; PS2 0x27fae0) -- in campaign mode (global
// @0x554450 == 4) with a valid supervisor/section and the session state (@0x554474 +0x58) in [2,6], teleport
// the car onto the current section node: copy its position (@+0x1fc, raised 2.0 in Y), build a line-of-sight
// orientation from the node's direction (negated when @+0x2b0 clear) into the quaternion @+0x208, flag the
// snap (@+0x318), issue the "start following" virtual (slot 24), and lock state (@+0x2c8=1, @+0x2d8=0).
// Body-confirmed == PS2.
void cCarAIObject::IAmStuckHelpMe()
{
    int a = gTheGameManager.m_raceMgr->m_state;
    if (gTheGameManager.m_gameMode == 4 && 0 < m_supervisor->m_i58 &&
        m_section != 0 && a >= 2 && a <= 6) {
        cAISection::sAINode *node = &m_section->m_nodes[m_sectionNode];
        m_spawnPos = node->pos;
        float y = m_spawnPos.y;
        m_spawnPos.y = y + g_two52f8a4;
        Vector dir = node->dir;
        if (m_forwards == 0) {
            dir.x = -dir.x;
            dir.y = -dir.y;
            dir.z = -dir.z;
        }
        Vector up(0.0f, 1.0f, 0.0f);
        Vector zero(0.0f, 0.0f, 0.0f);
        m_spawnOri.CreateLineOfSightOri(dir, zero, up, 0);
        m_snapped = 1;
        PinkMe();
        m_state = 1;
        m_stuckTimerBits = 0;
    }
}

// cCarAIObject::EndCutScene()  (OG 0x00455cf0, 0x15 bytes; PS2 `EndCutScene__12cCarAIObjectFv` 0x281400,
// 16B; vtable slot 6 at 0x005321e8) -- leave the cut-scene: set +0x2c8 and clear the shared cut-scene
// sub-state +0x26c.
//
// **THIS IS NOT A DUPLICATE OF cLegoAIObject::EndCutScene 0x004534b0 BELOW.** The two are the same shape
// and the same 0x15 bytes, which is exactly why the distinction has to be stated: this one stores to
// **+0x2c8**, the other to **+0x260**, and both clear +0x26c. They are two separate PS2 symbols at two
// separate addresses (0x281400 vs 0x281490) on two different classes, so this is a genuine sibling pair,
// NOT an ICF alias.
//
// ANCHOR: PS2 address order is 1:1 with the PC here -- GetObjectSize (0x2813f0 / 0x00455ce0) ->
// EndCutScene (0x281400 / 0x00455cf0) -> HasAIReachedTarget (0x281410 / 0x00455d10). Containment holds
// too: both rowed neighbours are src/ai/CarAI.cpp.
//
// EXTENT: NO leading filler (GetObjectSize ends exactly at 0x00455cf0); ends `c3` at +0x14; 11 bytes of
// 0x90 follow before HasAIReachedTarget at 0x00455d10.
void cCarAIObject::EndCutScene()
{
    m_state = 1;
    m_cutSceneState = 0;
}

// cLegoAIObject::EndCutScene()  (OG 0x004534b0, 0x15 bytes; PS2 0x00281490) — leave the AI cut-scene: mark it
// finished (+0x260 = 1) and clear the cut-scene sub-state (+0x26c = 0).
void cLegoAIObject::EndCutScene()
{
    m_cutSceneDone = 1;
    m_cutSceneState = 0;
}

// cLegoAIObject::HasAIReachedTarget()  (OG 0x00455d10, 0x7 bytes; PS2 0x002814a0) — return the "AI reached its
// target" flag stored @+0x2a4.
int cLegoAIObject::HasAIReachedTarget()
{
    return m_reachedTarget;
}

// cCarAIObject::BeginCutScene(Vector &, Vector &)  (OG 0x004594f0, 0xcf bytes; PS2 0x00281000) -- latch the
// cut-scene start (y flattened), pull the target back 15 units along the normalised heading `to`
// (y by one unit), enter state 9. Component-wise statements as in the PS2 twin.
void cCarAIObject::BeginCutScene(Vector &from, Vector &to)
{
    Vector dir = to;
    m_cutSceneTarget = from;
    m_cutSceneFrom = m_cutSceneTarget;
    m_cutSceneTarget.y = 0.0f;
    m_cutSceneFrom.y = 0.0f;
    dir.Normalise();
    dir.x = dir.x * 15.0f;
    dir.z = dir.z * 15.0f;
    m_cutSceneTarget -= dir;
    m_cutSceneActive = 1;
    m_cutSceneState = 1;
    m_state = 9;
    m_reachedTarget = 0;
}

// cCarAIObject::StandardProjectileUsage()  (OG 0x00459180, 0x2de bytes; PS2 0x00280b80) -- the plain
// projectile rule: collect every other live racer that FindQuadrant puts in quadrant 0 of this car's
// frame, then fire if any of them lies within PickupMaxDotP of the flattened heading.
void cCarAIObject::StandardProjectileUsage()
{
    int numTargets = 0;
    Matrix *m = m_mobile->GetRotationMat();
    Vector dir(m->m[2], m->m[5], m->m[8]);
    m = m_mobile->GetRotationMat();
    Vector up(m->m[1], m->m[4], m->m[7]);
    cGeneralMobile *targets[8];
    cGeneralMobile **next = targets;
    for (int i = 0; i < gpRaceData->m_numRacers; i++) {
        cGeneralMobile *mob = gpRaceData->m_racers[i]->m_mobile;
        Vector at = *mob->GetPosition();
        int q = FindQuadrant(dir, at, up);
        cLegoRacer *racer = gpRaceData->m_racers[i];
        int live = 1;
        if (racer->m_i64 != 4 && racer->m_i64 != 2)
            live = racer->m_i80;
        if (q == 0 && mob != m_mobile && live != 0) {
            *next = mob;
            next++;
            numTargets++;
        }
    }
    if (numTargets != 0) {
        m = m_mobile->GetRotationMat();
        dir = Vector(m->m[2], m->m[5], m->m[8]);
        dir.y = 0.0f;
        if (dir.GetLengthSquared() < 0.001f)
            dir = Vector(0.0f, 0.0f, 1.0f);
        else
            dir.Normalise();
        for (int j = 0; j < numTargets; j++) {
            Vector to = *targets[j]->GetPosition();
            Vector *me = m_mobile->GetPosition();
            to.x = to.x - me->x;
            to.y = to.y - me->y;
            to.z = to.z - me->z;
            if (to.GetLengthSquared() < 0.001f)
                to = Vector(0.0f, 0.0f, 1.0f);
            else
                to.Normalise();
            float dot = dir.z * to.z + dir.x * to.x + dir.y * to.y;
            if (dot > 1.0f)
                dot = 1.0f;
            else if (dot < -1.0f)
                dot = -1.0f;
            if (dot > PickupMaxDotP) {
                m_control.m_buttons[1] |= 8;
                m_weaponTimerBits = DAT_005320b4;
                return;
            }
        }
    }
}

// cCarAIObject::DoWeaponUsage(cLegoWeapon *)  (OG 0x00458dc0, 0x78 bytes; PS2 0x00280620) -- when no weapon
// use is pending (bit 3 of the button byte), dispatch on the held weapon's kind; the Use* helpers get
// `m_skill > 0.6f`. Switch shape and case order from the PS2 twin.
void cCarAIObject::DoWeaponUsage(cLegoWeapon *weapon)
{
    if (m_control.m_driving.useWeapon == 0) {
        int skilled = m_skill > 0.6f;
        switch (weapon->m_kind) {
        case 1:
            UseNemesis(skilled);
            return;
        case 2:
            UseShockwave(skilled);
            break;
        case 3:
            UseBloodhound(skilled);
            break;
        case 4:
            UseCorkscrew(skilled);
            break;
        case 5:
            UseSlizer(skilled);
            break;
        case 6:
            UseThunderball(skilled);
            break;
        case 7:
            UseStealth(skilled);
            break;
        }
    }
}

// cCarAIObject::UseSlizer(int)  (OG 0x00458e60, 8 bytes; PS2 UseSlizer__12cCarAIObjectFi) -- the plain
// projectile rule.
void cCarAIObject::UseSlizer(int use)
{
    StandardProjectileUsage();
}

// cCarAIObject::UseShockwave(int)  (OG 0x00459160, 0x16 bytes; PS2 UseShockwave__12cCarAIObjectFi) -- fire at
// once: same body as UseBloodhound.
void cCarAIObject::UseShockwave(int use)
{
    m_control.m_buttons[1] |= 8;
    m_weaponTimerBits = DAT_005320b4;
}

// cCarAIObject::UseBloodhound(int use)  (OG 0x00458fc0, 0x16 bytes; PS2 0x00280940) — flag the bloodhound weapon
// as in-use (state bit @+0x5d |= 8) and arm its 0.1s usage timer (@+0x2e4). The `use` arg is unused.
void cCarAIObject::UseBloodhound(int use)
{
    m_control.m_buttons[1] |= 8;
    m_weaponTimerBits = DAT_005320b4;
}

// [inferred] name and inline form: the a0-stream sibling of the MAP-attested cRandomWrapper::GetNonCriticalRandFloat
// (Random.h). PS2 0x280350 shows the same inlined draw, 0 when the stream is disabled.
static inline float GetCriticalRandFloat(cRandomWrapper *random)
{
    if (random->m_randomEnabled == 0)
        return 0.0f;
    cRandqfloat &r = random->a0;
    r.m_state = r.m_mult * r.m_state + r.m_inc;
    union { unsigned int bits; float value; } result;
    result.bits = (r.m_mask & r.m_state) | r.m_biasBits;
    return result.value - 1.0f;
}

// cCarAIObject::UseNemesis(int)  (OG 0x004590b0, 0xa2 bytes; PS2 0x280aa0 UseNemesis__12cCarAIObjectFi)
// Arm the nemesis weapon when the AI holds one (+0x308): set bit 3 of the flag byte @+0x5d, then schedule
// the release time into +0x2e4. With `fire` clear that is a flat 0.1f; otherwise it is
// (m_ReleaseTime - 1.0f) + v*4.0f, where v is a random value in [-range, +range] and range = 1.0f - (+0x24c).
// BODY-CONFIRMED vs the PS2 twin, which also shows what the PC INLINES: the twin calls
// rand__11cRandqfloatFv, while the PC expands the LCG in place -- state = mult*state + inc, then the
// mantissa trick (mask & state) | bias reinterpreted as a float in [1,2). Reproduced with the same
// unsigned-int indexing + union idiom Random.h prescribes and cScriptActor::SetNextExpression already uses.
// The 0.1f store is an INTEGER move of the bit pattern (IntConstants' DAT_005320b4), matching the OG.
// The OG loads 0x00533838 = cWeaponNemesis::m_ReleaseTime (6.0), as the PS2 twin says (mapping in WeaponNemesis.h).
void cCarAIObject::UseNemesis(int fire)
{
    if (m_heldWeapon != 0) {
        m_control.m_driving.useWeapon = 1;
        if (fire == 0) {
            m_weaponTimerBits = DAT_005320b4;   // 0.1f, stored as its bit pattern
            return;
        }
        float hi = 1.0f - m_skill;
        cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
        float v = -hi;
        if (random->m_randomEnabled != 0) {
            cRandqfloat *stream = &random->a0;
            unsigned int s = stream->m_mult * stream->m_state + stream->m_inc;
            stream->m_state = s;
            union { unsigned int u; float f; } bits;
            bits.u = (stream->m_mask & s) | stream->m_biasBits;
            v = (bits.f - 1.0f) * (hi - v) + v;
        }
        m_weaponTimer = v * 4.0f + (cWeaponNemesis::m_ReleaseTime - 1.0f);
    }
}
#include "WeaponsManager.h"   // cWeaponsManager::DoesRacerHaveAWeapon + g_weaponsManager @0x005544a4
// cCarAIObject::DoRageUsage()  (OG 0x00458be0, 0x108; PS2 DoRageUsage__12cCarAIObjectFv 0x280350)
// -- body-confirmed. Two independent decisions per frame, both writing bits of the AI intent byte @+0x5d.
//
// FIRST: if this racer is holding a weapon that has reached state 4 AND the "fire it" bit (8) is already
// set, roll a random unit value and CLEAR the bit when it comes in under 0.2 -- i.e. a one-in-five chance
// each frame of changing its mind about firing. The RNG's enable flag (+0x48) short-circuits to 0.0, which
// is below the threshold, so a disabled RNG always clears.
//
// SECOND: a hysteresis latch at +0x2bc on whether to rage. It arms when the ahead-distance (+0x2e0) exceeds
// half a unit plus the target distance (+0x244) AND half the AI skill (+0x24c) is below the racer's rage
// value (+0x190); it disarms only once the ahead-distance falls below 1.0. The latch then drives bit 0x10.
//
// NOTE the threshold global g_one532084 is 1.0f, so PS2 folds it out entirely (its decompile shows a bare
// `+ 0.5` and `< 1.0`). The PC build keeps both multiplications, which is what tells us the source names the
// constant rather than writing literals.
void cCarAIObject::DoRageUsage()
{
    cLegoRacer *racer = ((cLegoCar *)m_mobile)->racer;
    cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon(racer);
    if (w != 0 && w->m_kind == 4 && m_control.m_driving.useWeapon != 0) {
        float value = GetCriticalRandFloat(cRandomWrapper::GetRandomWrapper());
        if (value < 0.2f)
            m_control.m_driving.useWeapon = 0;
    }
    if (m_i2bc != 0) {
        if (m_aheadDist < g_one532084)
            m_i2bc = 0;
    } else {
        float ahead = g_one532084 * m_targetDist;
        float margin = g_one532084 * 0.5f;
        if (ahead + margin < m_aheadDist) {
            float rage = ((cLegoCar *)m_mobile)->racer->m_rage;
            if (rage > m_skill * 0.5f)
                m_i2bc = 1;
        }
    }
    if (m_i2bc != 0) {
        m_control.m_driving.flag4 = 1;
        return;
    }
    m_control.m_driving.flag4 = 0;
}

// cCarAIObject::UseThunderball(int)  (OG 0x00458e70, 0x14d; PS2 UseThunderball__12cCarAIObjectFi 0x280710)
// -- body-confirmed. Decide whether to fire the thunderball, and when.
//
// Scores the perception list (base +0x74, stride 0xc, count +0x1f4): every entry whose target carries type
// 3 in the 8-bit field at bit 13 of its flags word contributes 10 if it is nearer than 4096 and 5 if it is
// further. Firing is worthwhile when that score, scaled by 1/70, beats a quarter of the sum of +0x240 and
// +0x250.
//
// On a yes it sets the fire bit (8) at +0x5d and schedules the release into +0x2e4: normally a flat 0.1s,
// but when `allowRandomDelay` is set there is a 70% chance (random >= 0.3) of a randomised 1.0-2.0s delay
// instead -- TWO separate RNG draws, the first choosing whether to delay and the second sizing it.
void cCarAIObject::UseThunderball(int allowRandomDelay)
{
    float nCount = g_zero52f2f0;
    float fCount = g_zero52f2f0;
    for (int i = 0; i < m_numTargets; i++) {
        sAITargetSlot &target = m_targets[i];
        if ((unsigned char)(target.c->m_owner->m_objControl >> 0xd) == 3) {
            if (target.m_distance < g_4096_5320b0)
                nCount = nCount + g_one52f2d0;
            else
                fCount = fCount + g_one52f2d0;
        }
    }

    if (m_f240 / 4.0f + m_f250 / 4.0f
        < (fCount * 5.0f + nCount * 10.0f) / 70.0f) {
        m_control.m_driving.useWeapon = 1;
        if (allowRandomDelay != 0) {
            cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
            float value = g_zero52f2f0;
            if (random->m_randomEnabled != 0) {
                unsigned int state = random->a0.m_mult * random->a0.m_state + random->a0.m_inc;
                random->a0.m_state = state;
                union { unsigned int bits; float value; } result;
                result.bits = (random->a0.m_mask & state) | random->a0.m_biasBits;
                value = result.value - g_one52f2d0;
            }
            if (g_pt3_52fa18 <= value) {
                random = cRandomWrapper::GetRandomWrapper();
                value = g_zero52f2f0;
                if (random->m_randomEnabled != 0) {
                    unsigned int state = random->a0.m_mult * random->a0.m_state + random->a0.m_inc;
                    random->a0.m_state = state;
                    union { unsigned int bits; float value; } result;
                    result.bits = (random->a0.m_mask & state) | random->a0.m_biasBits;
                    value = result.value - g_one52f2d0;
                }
                m_weaponTimer = value + g_one52f2d0;
                return;
            }
        }
        m_weaponTimerBits = DAT_005320b4;
    }
}

struct cRaceManager;                // full def: RaceControl.h
// g_raceMgr: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
                                    // declaration, so this mangles identically and adds no symbol.

// cCarAIObject::CheckpointTest(float)  (OG 0x00458a70, 0x166; PS2 CheckpointTest__12cCarAIObjectFf 0x280170)
// -- body-confirmed. Decide, with hysteresis, whether this AI thinks it is heading the WRONG way round.
//
// Bails unless the supervisor (+0x60) has sections (+0x58 > 0), this racer has a current section (+0x68),
// and the race manager owns a checkpoint set (+0x64). It then linear-searches that set (records at +0x140,
// stride 0x44, count +0x138) for the entry belonging to this racer's mobile (+0x58).
//
// A checkpoint whose reached-count (+0x30) is short of its required count (+0x2c) forces the "wrong way"
// flag at +0x2b0 straight to 1. Otherwise, if the checkpoint names a target object (+0x14), it locates that
// object's world position on the racing line via FindWhereIAm and asks IsPointInFront whether it lies ahead
// in the direction the AI currently believes in.
//
// THE HYSTERESIS: the timer at +0x2d0 accumulates only while the belief and the test DISAGREE -- i.e. it is
// zeroed whenever (wrongWay == 0) matches (inFront == 0), and advanced otherwise. Once the disagreement has
// persisted past 1.5s the belief is INVERTED and the timer reset. Note the flag is read into a local BEFORE
// the branch and that local is what the final inversion uses.
void cCarAIObject::CheckpointTest(float dt)
{
    cAISection *sec;
    cCheckPointSupervisor *cps;
    if (m_supervisor->m_i58 > 0 && (sec = m_section) != 0 &&
        (cps = gTheGameManager.m_raceMgr->m_checkPoints) != 0) {
        cCheckPointObjectInfo *info = 0;
        for (int i = 0; i < cps->m_numObjects; i++) {
            if (cps->m_objects[i].m_mobile == m_mobile) {
                info = &cps->m_objects[i];
                break;
            }
        }
        if (info != 0) {
            if (info->m_lap > info->m_numLaps) {
                m_forwards = 1;
            } else if (info->m_nextCheckPoint != 0) {
                cAISection *fsec = sec;
                int idx = m_sectionNode;
                cCheckPoint *cp = cps->m_checkPoints[info->m_nextCheckPoint - 1];
                Vector at = *cp->GetPosition();
                m_supervisor->FindWhereIAm(&fsec, &idx, at);
                int inFront = m_supervisor->IsPointInFront(m_section, m_sectionNode, fsec, idx, m_forwards, 0);
                if ((m_forwards == 0 || inFront != 0) && (m_forwards != 0 || inFront == 0))
                    m_i2d0 = 0;
                else
                    m_f2d0 = m_f2d0 + dt;
                if (m_f2d0 > g_onehalf532074) {
                    m_forwards = (m_forwards == 0);
                    m_i2d0 = 0;
                }
            }
        }
    }
}


// cCarAIObject::UpdateDesiredPathOffset()  (OG 0x00457260, 0x1cd; PS2
// UpdateDesiredPathOffset__12cCarAIObjectFv 0x27e0d0) -- body-confirmed. Ease the actual lateral path
// offset (+0x310) toward the desired one (+0x314), unless doing so would steer into a nearby car.
//
// The desired offset is first clamped to +/-0.9. The easing is SKIPPED entirely when the gap between
// desired and actual is inside +/-0.05 -- and note the two bounds are separate pooled constants, not one
// value negated.
//
// Otherwise it takes the mobile's orientation basis (rows 2 and 1 of the matrix at slot 6 -- the right and
// forward vectors, read as three strided dwords each) and scans the perception list for cars (type 3 in the
// 8-bit field at bit 13) closer than the squared cutoff. For each, it classifies the relative position into
// a quadrant via cAIObject::FindQuadrant and BAILS -- leaving the offset untouched this frame -- if the car
// sits in the quadrant we would be steering toward: quadrant 1 when moving right (desired >= actual),
// quadrant 3 when moving left.
void cCarAIObject::UpdateDesiredPathOffset()
{
    bool blocked = false;

    if (g_pt9_532068 < m_desiredPathOffset)
        m_desiredPathOffset = g_pt9_532068;
    else if (m_desiredPathOffset < -g_pt9_532068)
        m_desiredPathOffset = -g_pt9_532068;

    float want = m_desiredPathOffset;
    float have = m_pathOffset;
    if (g_pt05_52fae0 < want - have || want - have < g_negpt05_5321f8) {
        cMobilePhysics *mobile = (cMobilePhysics *)m_mobile;
        Matrix *m = mobile->GetRotationMat();
        Vector right;
        right.x = m->m[2];
        right.y = m->m[5];
        right.z = m->m[8];
        m = mobile->GetRotationMat();
        Vector fwd;
        fwd.x = m->m[1];
        fwd.y = m->m[4];
        fwd.z = m->m[7];
        int i = 0;
        while (i < m_numTargets && !blocked) {
            sAITargetSlot &target = m_targets[i];
            if ((unsigned char)(target.c->m_owner->m_objControl >> 0xd) == 3 &&
                target.m_distance < g_aiPerceptRangeSq56f7c8) {
                Vector *op = target.c->GetPosition();
                Vector at;
                at.x = op->x;
                at.y = op->y;
                at.z = op->z;
                Vector *mp = mobile->GetPosition();
                at.x = at.x - mp->x;
                at.y = at.y - mp->y;
                at.z = at.z - mp->z;
                int q = FindQuadrant(right, at, fwd);
                if (have <= want) {
                    if (q == 1)
                        blocked = true;
                } else if (q == 3) {
                    blocked = true;
                }
            }
            i++;
        }
    }
    if (!blocked)
        m_pathOffset = m_pathOffset - (m_pathOffset - m_desiredPathOffset) * g_pt05_53205c;
}

// cCarAIObject::DoCheckpointInteraction()  (OG 0x00458160, 0x1d9; PS2
// DoCheckpointInteraction__12cCarAIObjectFv 0x27f570) -- body-confirmed. Decide whether to commit to the
// checkpoint currently tracked at +0x284. Returns 1 on commit, 0 otherwise.
//
// TWO quadrant gates, each of which must come back 0 (dead ahead):
//   1. Is the checkpoint ahead of US? Takes our own basis (rows 2 and 1 of the mobile's matrix, read as
//      strided dwords) and the vector from us to it.
//   2. Are WE ahead of IT? Takes the CHECKPOINT's basis the same way -- negated when the wrong-way flag
//      (+0x2b0) is set, so a reversed racer tests against the reversed gate -- and the vector from it to
//      us, which is just the first vector negated.
// Only then does it ask ApproxCollisionPredict for a time-to-impact, clamp that to 1.0, and reject when it
// lands under 0.8. On commit it clears the desired path offset (+0x314) and raises the commit flag
// (+0x308) -- in that order, which is the PC's, not the twin's.
int cCarAIObject::DoCheckpointInteraction()
{
    int   commit = 0;

    // The OG RE-READS the mobile out of this+0x58 at every use (mov eax,[esi+88] before each vcall)
    // rather than holding it in a register. Hoisting it into a local costs two extra callee-saved
    // registers -- the OG saves only ESI and EDI, a hoisted version saves EBX, EBP, ESI and EDI.
    // The standing read-more-than-once-is-a-LOCAL lever runs the OTHER WAY here; the OG is the arbiter.
    // FALSIFIED 2026-09-04 (tick 169): constructing these from three float args --
    // `Vector myRight(m[2], m[5], m[8]);` -- to force the components through the FPU made things WORSE,
    // 64.2 -> 58.9 percent, and broke control flow from a perfect 100 to 65.1. The member-by-member
    // assignment below is the shape that keeps the branch spine exact. Do not re-try the ctor form.
    Matrix *m = m_mobile->GetRotationMat();
    // FIXED 2026-09-02 (tick 187), from a BANKED instance rather than a guess: copying through a NAMED
    // FLOAT LOCAL is what makes VC6 route a float assignment through the FPU (fld/fstp) instead of an
    // integer bit-copy. Found in the byte-matched cSplineSkeleton::SetSplineAndSkeleton 0x004d64d0, and
    // proved on cWalkerSkeleton::SetForwardDirFromQuat 0x00452a40, which went 62.5% -> BYTE-IDENTICAL.
    Vector myRight;
    float rx = m->m[2];
    myRight.x = rx;
    float ry = m->m[5];
    myRight.y = ry;
    float rz = m->m[8];
    myRight.z = rz;
    m = m_mobile->GetRotationMat();
    Vector fwd;
    float fx = m->m[1];
    fwd.x = fx;
    float fy = m->m[4];
    fwd.y = fy;
    float fz = m->m[7];
    fwd.z = fz;

    // The OG re-reads the checkpoint out of this+0x284 at EVERY use -- five `mov ecx,[esi+644]` in the
    // body -- and pushes only ESI and EDI. Holding it in a local costs a third callee-saved register.
    Vector *p = m_tracked->GetPosition();
    Vector toCp;
    // A WHOLE-STRUCT COPY, and that is the simple explanation for the integer movs. Tick 187 recorded
    // this as "matrix-element copies use the FPU, Vector-component copies do not"; tick 188 refines it.
    // Writing the three components through named float locals emits fld/fstp and is WRONG here -- the OG
    // uses mov ecx,[eax] at [#28]. Writing `toCp = *p` gives byte-identical output to three plain member
    // assignments and says what the code MEANS: a Vector copy, which VC6 does with integer moves.
    // The matrix-column extractions above are NOT struct copies -- they gather a stride-3 column -- which
    // is why they need the named float local to reach the FPU.
    toCp = *p;
    p = m_mobile->GetPosition();
    toCp.x = toCp.x - p->x;
    toCp.y = toCp.y - p->y;
    toCp.z = toCp.z - p->z;

    if (((cAIObject *)this)->FindQuadrant(myRight, toCp, fwd) == 0) {
        Matrix *cm = m_tracked->GetRotationMat();
        Vector cpRight;
        float crx = cm->m[2];
        cpRight.x = crx;
        float cry = cm->m[5];
        cpRight.y = cry;
        float crz = cm->m[8];
        cpRight.z = crz;
        cm = m_tracked->GetRotationMat();
        float cfx = cm->m[1];
        fwd.x = cfx;
        float cfy = cm->m[4];
        fwd.y = cfy;
        float cfz = cm->m[7];
        fwd.z = cfz;
        if (m_forwards != 0) {
            cpRight.x = -cpRight.x;
            cpRight.y = -cpRight.y;
            cpRight.z = -cpRight.z;
        }
        Vector toMe;
        toMe.x = -toCp.x;
        toMe.y = -toCp.y;
        toMe.z = -toCp.z;
        if (((cAIObject *)this)->FindQuadrant(cpRight, toMe, fwd) == 0) {
            // PARKED AT 99.3% (149 v 149, CF 100%, LOGIC 0). The only residual is ONE INSTRUCTION OF
            // SCHEDULING: the OG issues the checkpoint re-load mov ecx,[esi+644] between the at.x store
            // and the at.y load, filling the slot the moment ecx frees; ours issues mov edx,[eax+4]
            // there and the re-load one instruction later.
            // FALSIFIED 2026-09-02 (tick 189), both measured, both left it at exactly 99.3% with an
            // identical composition: (1) copy-INITIALISATION `Vector at = *p;` instead of default-construct
            // then assign -- kept anyway, it is the clearer spelling; (2) a FRESH variable for this
            // GetPos result instead of reusing `p`. Source-level shape does not move this schedule.
            p = m_tracked->GetPosition();
            Vector at = *p;
            // The OG both PUSHES the radius and stores it to a stack slot (mov eax,edx / push eax with
            // mov [esp+8],edx alongside) -- that spare slot is the one 4-byte local our frame lacks
            // (ours sub esp,72 vs the OG's 76). A named local gives it a home; passing the read
            // inline as an rvalue does not. NB the returned float is NOT spilled: the OG keeps it on
            // the x87 stack across both compares and drops it with fstp st(0).
            // FOUR pointer hops, not three. The OG chain is mov ecx,[esi+644] / mov edx,[ecx+4] /
            // mov eax,[edx+72] / mov ecx,[eax+8] / mov edx,[ecx+8] -- an extra deref at the end that an
            // earlier reading of this row missed, and which only showed up once everything ahead of it
            // matched and the diff pointer moved this far down.
            float radius = m_tracked->m_owner->m_renderObject->m_model->m_radius;
            float v = ((cAIObject *)this)->ApproxCollisionPredict(at, radius);
            if (v <= g_one52f2d0 && v < g_pt8_52f3f8)
                return 0;
            commit = 1;
            m_desiredPathOffsetBits = 0;
            m_heldWeapon = 1;
        }
    }
    return commit;
}

// cCarAIObject::DoPowerupCollect()  (OG 0x00458340, 0x1fb; PS2 DoPowerupCollect__12cCarAIObjectFv 0x27f840)
// -- body-confirmed. Steer toward the tracked pickup at +0x284 when we are not already carrying a weapon.
// Returns 1 when a steer was committed.
//
// Bails immediately if the racer already holds a weapon. Otherwise it locates the pickup on the racing line
// (FindWhereIAm seeded from our own section/index) and bails again unless IsPointInFront says it lies ahead
// -- note the final argument is 1 here where CheckpointTest passes 0, i.e. a different search mode.
//
// The steer itself: take the section node's tangent (+0xb4/+0xb8/+0xbc), negated when the wrong-way flag
// (+0x2b0) is CLEAR, and cross it with world up (0,1,0) to get the lateral axis. The cross is written
// longhand -- the *1.0 and *0.0 terms are what the twin shows and what MSVC then folds away. A degenerate
// result (length squared under 0.001) falls back to a fixed axis rather than normalising.
// Projecting the offset-to-pickup onto that axis gives the lateral distance, which is divided by whichever
// of the node's two half-widths (+0xc0 / +0xc4) lies on that side -- the side selection depending on BOTH
// the sign of the projection AND the wrong-way flag.
int cCarAIObject::DoPowerupCollect()
{
    int ret = 0;
    if (gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon(((cLegoCar *)m_mobile)->racer) == 0) {
        cAISection *sec = m_section;
        int idx = m_sectionNode;
        ret = 0;
        Vector at = *m_tracked->GetPosition();
        m_supervisor->FindWhereIAm(&sec, &idx, at);
        if (m_supervisor->IsPointInFront(m_section, m_sectionNode, sec, idx, m_forwards, 1) != 0) {
            cAISection::sAINode *node = &sec->m_nodes[idx];
            Vector d = node->pos;
            Vector t = node->dir;
            d.x = d.x - at.x;
            d.z = d.z - at.z;
            if (m_forwards == 0) {
                t.x = -t.x;
                t.z = -t.z;
            }
            // t = cross(t, (0,1,0)) written longhand; MSVC folds the zero terms.
            float cx = t.z * 1.0f - t.y * 0.0f;
            float cy = t.x * 0.0f - t.z * 0.0f;
            float cz = t.y * 0.0f - t.x * 1.0f;
            t.x = cx;
            t.y = cy;
            t.z = cz;
            if (t.x * t.x + t.y * t.y + t.z * t.z < g_thousandth530658) {
                t.x = 0.0f;
                t.y = 1.0f;
                t.z = 0.0f;
            } else {
                t.Normalise();
            }
            float lateral = t.z * d.z + t.x * d.x + t.y * 0.0f;
            if (lateral < g_zero52f2f0) {
                if (m_forwards != 0)
                    lateral = lateral / node->rightWidth;
                else
                    lateral = lateral / node->leftWidth;
            } else if (m_forwards == 0) {
                lateral = lateral / node->rightWidth;
            } else {
                lateral = lateral / node->leftWidth;
            }
            m_desiredPathOffset = lateral;
            m_cutSceneState = 1;
            ret = 1;
        }
    }
    return ret;
}

// Corner speed limits from the Car AI.cpp read-only constant pool. Names [inferred].
static const float DefaultCoastSpeed = 20.0f;   // 0x00532090
static const float DefaultBrakeSpeed = 35.0f;   // 0x00532094
static const float WorldOneCoastSpeed = 15.0f;  // 0x00532098
static const float WorldOneBrakeSpeed = 25.0f;  // 0x0053209c
static const float MaxCornerSpeed = 60.0f;      // 0x005320a0

// AIProfiles -- PS2 LR2.MAP `.rodata AIProfiles (Car AI.cpp)`, 0xa0 bytes = eight 5-float rows, PC 0x005320d0
// (right after the 6-int PerceptPriority at 0x005320b8). ResetObject picks row m_instanceIndex - 1 (racer
// slots are 1-based). Row type and field names [inferred]; each field lands in the cLegoAIObject member named
// beside it, the 1st and 4th scaled by the race difficulty.
struct sAIProfile {
    float m_f240;          // -> +0x240 (x difficulty)
    float m_targetDist;    // -> +0x244
    float m_f248;          // -> +0x248
    float m_skill;         // -> +0x24c (x difficulty)
    float m_f250;          // -> +0x250
};
static const sAIProfile AIProfiles[8] = {   // 0x005320d0
    { 0.9f, 0.9f, 0.9f, 0.9f, 0.9f },
    { 0.3f, 0.8f, 0.6f, 0.9f, 0.9f },
    { 0.4f, 0.8f, 0.6f, 0.8f, 0.6f },
    { 0.9f, 0.5f, 0.2f, 0.4f, 0.5f },
    { 0.8f, 0.4f, 0.6f, 0.8f, 0.8f },
    { 0.9f, 0.3f, 0.6f, 0.6f, 0.6f },
    { 0.8f, 0.8f, 0.8f, 0.8f, 0.8f },
    { 0.6f, 0.9f, 0.8f, 0.8f, 0.8f },
};

// cCarAIObject::ResetObject()  (OG 0x00455d80, 0x28f bytes; PS2 ResetObject__12cCarAIObjectFv 0x0027c6b0) --
// vtable slot 20. Back to the start of the racing line with every timer, percept and control cleared; the
// corner speed limit scales with the race difficulty, the personality comes from AIProfiles by racer slot,
// and the spawn point/orientation are taken from where the car stands now. Statement order = the PS2 twin's.
void cCarAIObject::ResetObject()
{
    cLegoCar *mobile = (cLegoCar *)m_mobile;
    if ((unsigned char)(mobile->m_objControl >> 0xd) == 3)
        m_i324 = mobile->racer->m_i64 == 5;
    m_perceptionRange = 2100.0f;
    if (m_supervisor->m_i58 > 0) {
        m_section = m_supervisor->m_sections[0];
        m_sectionNode = 0;
    }
    const float halfSpeed = MaxCornerSpeed * 0.5f;
    m_speedThreshold = halfSpeed * gpRaceData->m_difficulty + halfSpeed;
    m_state = 0;
    m_stateTimer = 10000.0f;
    m_steeringDirection = Vector(0.0f, 0.0f, 1.0f);
    m_forwards = 1;
    m_i2ac = 0;
    m_speed = 0.0f;
    m_velocity = Vector(0.0f, 0.0f, 0.0f);
    m_stuckTimer = 0.0f;
    m_lastFollowDistance = 0.0f;
    m_i2dc = 0;
    m_aheadDist = 0.0f;
    m_f2d0 = 0.0f;
    m_weaponTimer = 0.0f;
    m_f2e8 = 0.0f;
    m_checkpointDt = 0.0f;
    m_i2b8 = 0;
    m_cutSceneState = 1;
    m_fireAfterFollowing = 0;
    m_reachedTarget = 1;
    m_recoverTimer = 0.0f;
    m_trackOffset = 0.0f;
    m_pathOffset = 10001.0f;
    m_desiredPathOffset = 0.0f;
    m_rage = 0.0f;
    m_rageLimit = 10000.0f;
    m_snapped = 0;
    m_i218 = 0;
    m_i238 = 0;
    m_tracked = 0;
    m_m328 = 0;
    m_i1f8 = m_instanceIndex;
    for (sAITargetSlot *p = m_targets; p != &m_targets[32]; p++) {
        p->m_distance = 0.0f;
        p->m_cosAngle = 0.0f;
        p->c = 0;
    }
    m_numTargets = 0;
    m_f240 = AIProfiles[m_instanceIndex - 1].m_f240 * gpRaceData->m_difficulty;
    m_targetDist = AIProfiles[m_instanceIndex - 1].m_targetDist;
    m_f248 = AIProfiles[m_instanceIndex - 1].m_f248;
    m_skill = AIProfiles[m_instanceIndex - 1].m_skill * gpRaceData->m_difficulty;
    m_f250 = AIProfiles[m_instanceIndex - 1].m_f250;
    m_control.m_axis[0] = 0;
    m_control.m_axis[1] = 0;
    m_control.SetButton(1, 0);
    m_control.SetButton(2, 0);
    m_control.SetButton(4, 0);
    Vector *pos = m_mobile->GetPosition();
    m_spawnPos = *pos;
    m_pathOffsetStart = *pos;
    m_spawnOri = *m_mobile->GetQuaternion();
}

// cCarAIObject::DecideWhereToGo(float) (OG 0x00456a00, 0x852 bytes; PAL 0x0027d600).
void cCarAIObject::DecideWhereToGo(float dt)
{
    const cAISection::sAINode *node = 0;
    if (m_supervisor->m_i58 > 0 && m_section)
        node = &m_section->m_nodes[m_sectionNode];

    Vector direction;
    if (m_state == 1) {
        Vector heading;
        if (m_velocity.x == 0.0f && m_velocity.z == 0.0f) {
            const Matrix *matrix = m_mobile->GetRotationMat();
            heading = Vector(matrix->m[2], matrix->m[5], matrix->m[8]);
        } else {
            heading = m_velocity;
        }
        if (m_supervisor->m_i58 > 0 && m_section) {
            m_supervisor->GetAverageCurve(&m_section, &m_sectionNode, *m_mobile->GetPosition(),
                                          m_forwards, direction, m_i2ac, heading);
        } else {
            direction = m_steeringDirection;
        }
    } else {
        direction = m_steeringDirection;
    }

    const Matrix *matrix = m_mobile->GetRotationMat();
    Vector axis(matrix->m[2], matrix->m[5], matrix->m[8]);
    if (direction.GetLengthSquared() < 0.001f)
        direction = Vector(0.0f, 0.0f, 1.0f);
    if (axis.GetLengthSquared() < 0.001f)
        axis = Vector(0.0f, 0.0f, 1.0f);
    axis.Normalise();
    direction.Normalise();

    float alignment = axis.y * direction.y + axis.z * direction.z + axis.x * direction.x;
    if (alignment > 1.0f)
        alignment = 1.0f;
    else if (alignment < -1.0f)
        alignment = -1.0f;
    float steer = (float)sqrt(1.0f - alignment);

    matrix = m_mobile->GetRotationMat();
    Vector right(matrix->m[0], matrix->m[3], matrix->m[6]);
    axis = right;
    if (axis.GetLengthSquared() < 0.001f)
        axis = Vector(1.0f, 0.0f, 0.0f);
    axis.Normalise();
    float side = axis.y * direction.y + axis.z * direction.z + axis.x * direction.x;
    if (steer < 0.2f)
        m_aheadDist += dt;
    else
        m_aheadDist = 0.0f;
    if (side < 0.0f)
        steer = -steer;

    if (m_state == 1 && node) {
        axis = node->pos;
        const Vector *position = m_mobile->GetPosition();
        axis.x -= position->x;
        axis.y -= position->y;
        axis.z -= position->z;

        matrix = m_mobile->GetRotationMat();
        Vector up(matrix->m[1], matrix->m[4], matrix->m[7]);
        Vector tangent = node->dir;
        if (!m_forwards) {
            tangent.x = -tangent.x;
            tangent.z = -tangent.z;
        }
        Vector lateral;
        lateral.z = up.x * tangent.y - up.y * tangent.x;
        lateral.x = up.y * tangent.z - up.z * tangent.y;
        lateral.y = up.z * tangent.x - up.x * tangent.z;
        if (lateral.GetLengthSquared() < 0.001f)
            lateral = Vector(0.0f, 1.0f, 0.0f);
        else
            lateral.Normalise();

        float distance = axis.y * lateral.y + axis.z * lateral.z + axis.x * lateral.x;
        float leftWidth = node->leftWidth;
        float rightWidth = node->rightWidth;
        float distanceFromLine;
        if (distance >= 0.0f) {
            distanceFromLine = distance;
            if (m_forwards)
                m_trackOffset = distance / leftWidth;
            else
                m_trackOffset = distance / rightWidth;
        } else {
            distanceFromLine = -distance;
            if (m_forwards)
                m_trackOffset = distance / rightWidth;
            else
                m_trackOffset = distance / leftWidth;
        }
        if (m_pathOffset > 5.0f) {
            m_pathOffsetStart = *m_mobile->GetPosition();
            m_pathOffset = m_trackOffset;
        }
        steer -= (m_pathOffset - m_trackOffset) * 0.6f;
        UpdateDesiredPathOffset();

        float offset = m_trackOffset;
        if (offset < 0.0f)
            offset = -offset;
        if (distanceFromLine < 10.0f && offset > 0.9f && m_speed > DefaultCoastSpeed) {
            m_control.m_driving.brake = 1;
            steer *= 1.0f + m_targetDist;
            m_stateTimer += dt;
        } else if (offset > 1.0f) {
            m_control.m_driving.accelerate = 0;
            steer *= 1.0f + m_targetDist;
            m_stateTimer += dt;
        } else {
            m_control.m_driving.brake = 0;
            m_control.m_driving.accelerate = 1;
            m_control.m_driving.reverse = 0;
            m_stateTimer = 0.0f;
        }
        if (offset > 0.5f)
            m_aheadDist = 0.0f;

        unsigned short slowdown = node->slowdown;
        float corner = slowdown * 0.01f;
        if ((unsigned char)(m_mobile->m_objControl >> 13) == 3)
            corner *= 1.0f + static_cast<cLegoCar *>(m_mobile)->racer->m_cornerSpeedBias;
        corner = 1.0f - corner;
        float coastSpeed;
        float brakeSpeed;
        if (gpRaceData->m_world == 1) {
            coastSpeed = (MaxCornerSpeed - WorldOneCoastSpeed) * corner + WorldOneCoastSpeed;
            brakeSpeed = (MaxCornerSpeed - WorldOneBrakeSpeed) * corner + WorldOneBrakeSpeed;
        } else {
            coastSpeed = (MaxCornerSpeed - DefaultCoastSpeed) * corner + DefaultCoastSpeed;
            brakeSpeed = (MaxCornerSpeed - DefaultBrakeSpeed) * corner + DefaultBrakeSpeed;
        }
        if (slowdown > 0) {
            if (slowdown > 50)
                m_aheadDist = 0.0f;
            if (brakeSpeed < m_speed)
                m_control.m_driving.brake = 1;
            else if (coastSpeed < m_speed)
                m_control.m_driving.accelerate = 0;
        }
        if ((unsigned char)(m_mobile->m_objControl >> 13) == 3 && coastSpeed < m_speed &&
            static_cast<cLegoCar *>(m_mobile)->bestSlip > 4.0f)
            m_control.m_driving.accelerate = 0;
        if (!m_control.m_driving.flag4 && m_speed > m_speedThreshold)
            m_control.m_driving.accelerate = 0;

        if (m_stateTimer > 1.5f) {
            m_prevSection = m_section;
            m_prevSectionNode = m_sectionNode;
            m_supervisor->FindWhereIAm(&m_section, &m_sectionNode, *m_mobile->GetPosition());
            m_state = 7;
        }
    }

    if ((unsigned char)(m_mobile->m_objControl >> 13) != 3) {
        if (steer > 0.1f)
            steer = 1.0f;
        else if (steer < -0.1f)
            steer = -1.0f;
        m_control.m_driving.brake = 0;
        m_control.m_driving.accelerate = 1;
        m_desiredPathOffset = 0.0f;
    }

    // Both builds inline the clamp and scale used by cControlData::SetAxis.
    float axisValue = steer;
    if (steer < -1.0f)
        axisValue = -1.0f;
    else if (steer > 1.0f)
        axisValue = 1.0f;
    m_control.m_axis[0] = (signed char)(axisValue * 127.0f);
}

// cCarAIObject::Following(float) (OG 0x00457670, 0x140 bytes; PAL 0x0027e630).
void cCarAIObject::Following(float dt)
{
    m_steeringDirection = *m_tracked->GetPosition();
    m_steeringDirection -= *m_mobile->GetPosition();
    if (m_steeringDirection.GetLengthSquared() < 0.001f)
        m_steeringDirection = Vector(0.0f, 0.0f, 1.0f);

    float distance = m_steeringDirection.Normalise();
    if (distance > m_lastFollowDistance || m_fireAfterFollowing)
        m_stateTimer -= dt;
    m_lastFollowDistance = distance;
    if (m_stateTimer < 0.0f) {
        m_state = 1;
        m_cutSceneState = 0;
        if (m_fireAfterFollowing) {
            m_control.SetButton(8, 1);
            m_weaponTimerBits = DAT_005320b4;
            m_fireAfterFollowing = 0;
        }
    }
    m_control.SetButton(1, 1);
    m_control.SetButton(2, 0);
    m_control.SetButton(4, 0);
}

// cCarAIObject::DoObstacleAvoid()  (OG 0x00457ab0, 0x312; PS2 DoObstacleAvoid__12cCarAIObjectFv 0x0027ec40) --
// above 10 units/s, predict a collision with the tracked percept; when one is due within the next second,
// steer away from it: take the racing-line curve (or the car's heading off the line), rotate it about the
// up axis by 25..50 degrees -- more the sooner the hit -- to the side away from the obstacle, and hold that
// for 0.21 s (state 2, or 10 from the lock-on state 9). At speed, ease off / brake as the hit gets closer.
static const float AvoidSteerTime = 0.21f;   // 0x00532078 [name inferred]

int cCarAIObject::DoObstacleAvoid()
{
    if (m_speed < 10.0f)
        return 0;
    Vector delta = *m_tracked->GetPosition();
    float urgency = m_tracked->m_owner->m_occlRadius;
    float t = ApproxCollisionPredict(delta, urgency);
    if (t > 1.0f)
        return 0;
    urgency = 1.0f - t;
    delta = *m_tracked->GetPosition();
    delta -= *m_mobile->GetPosition();
    Matrix *m = m_mobile->GetRotationMat();
    Vector heading(m->m[2], m->m[5], m->m[8]);
    Vector curve;
    if (m_state == 1 && m_supervisor->m_i58 > 0 && m_section != 0)
        m_supervisor->GetAverageCurve(&m_section, &m_sectionNode, *m_mobile->GetPosition(), m_forwards, curve,
                                      0, heading);
    else
        curve = heading;
    Vector up(0.0f, 1.0f, 0.0f);
    Vector side;
    side.z = up.x * delta.y - up.y * delta.x;
    side.y = up.z * delta.x - up.x * delta.z;
    side.x = up.y * delta.z - up.z * delta.y;
    if (side.GetLengthSquared() < 0.001f)
        side = Vector(0.0f, 1.0f, 0.0f);
    else
        side.Normalise();
    float angle = (side.x * curve.x + curve.y * side.y + curve.z * side.z < 0.0f) ? -(PI * (1.0f / 180.0f) * 50.0f)
                                                                                 : PI * (1.0f / 180.0f) * 50.0f;
    RotVectorAroundAnAxis(curve, up, angle * (0.5f + urgency / 2.0f), 0);
    m_steeringDirection = curve;
    m_state = (m_state == 9) ? 10 : 2;
    m_stateTimer = AvoidSteerTime;
    m_control.SetButton(1, 1);
    m_control.SetButton(2, 0);
    m_control.SetButton(4, 0);
    if (m_speed > DefaultBrakeSpeed) {
        if (urgency > 0.5f)
            m_control.SetButton(1, 0);
        if (urgency > 0.8f)
            m_control.SetButton(2, 1);
    }
    return 1;
}
// cCarAIObject::DoCarInteraction()  (OG 0x00457dd0, 0x38d; PS2 DoCarInteraction__12cCarAIObjectFv 0x0027f070)
// -- react to the tracked car, unless already easing between path offsets. A stealthed racer (racer +0x80 set)
// is ignored. If a collision is predicted within the next second and the dice (m_f240) allow it: closing fast
// (> 26 within 20, or > 10 within 5) means a full avoid (and remember it via +0x308); closing slowly from
// close behind (< 10 within 6) means switch lanes -- away from the side we are already on, or at random.
int cCarAIObject::DoCarInteraction()
{
    int ret = 0;
    float gap = m_desiredPathOffset - m_pathOffset;
    if (gap > 0.05f || gap < -0.05f)
        return 0;
    if ((unsigned char)(m_mobile->m_objControl >> 0xd) == 3 &&
        ((cLegoCar *)m_tracked->m_owner)->racer->m_i80 == 0)
        return 0;
    Vector at = *m_tracked->GetPosition();
    float radius = m_tracked->m_owner->m_renderObject->m_model->m_radius;
    float t = ApproxCollisionPredict(at, radius);
    m_velocity = m_mobile->m_vel;
    Vector myDir = m_mobile->m_vel;
    if (myDir.GetLengthSquared() > 0.001f)
        myDir.Normalise();
    Vector theirDir = ((cGeneralMobile *)m_tracked->m_owner)->m_vel;
    float closing = m_speed - (myDir.x * theirDir.x + theirDir.y * myDir.y + theirDir.z * myDir.z);
    if (!(theirDir.GetLengthSquared() < 0.001f))
        theirDir.Normalise();
    if (t < 1.0) {
        Vector mp = *m_mobile->GetPosition();
        at -= mp;
        float dist = at.Normalise();
        cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
        float r;
        if (random->m_randomEnabled == 0) {
            r = 0.0f;
        } else {
            cRandqfloat *stream = &random->a0;
            stream->m_state = stream->m_state * stream->m_mult + stream->m_inc;
            union { unsigned int u; float f; } bits;
            bits.u = (stream->m_mask & stream->m_state) | stream->m_biasBits;
            r = bits.f - 1.0f;
        }
        if (!(r < m_f240)) {
            if ((closing > 26.0f && dist < 20.0f) || (closing > 10.0f && dist < 5.0f)) {
                ret = DoObstacleAvoid();
                if (ret)
                    m_heldWeapon = 1;
            } else if (closing > 0.0f && closing < 10.0f && dist < LaneBlockDistance) {
                if (m_desiredPathOffset > 0.05f) {
                    m_desiredPathOffset = g_pt3_532070;
                } else if (m_desiredPathOffset < -0.05f) {
                    m_desiredPathOffset = -g_pt3_532070;
                } else {
                    cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
                    float r;
                    if (random->m_randomEnabled == 0) {
                        r = 0.0f;
                    } else {
                        cRandqfloat *stream = &random->a0;
                        stream->m_state = stream->m_mult * stream->m_state + stream->m_inc;
                        union { unsigned int u; float f; } bits;
                        bits.u = (stream->m_mask & stream->m_state) | stream->m_biasBits;
                        r = bits.f - 1.0f;
                    }
                    if (r > 0.5f)
                        m_desiredPathOffset = g_pt3_532070;
                    else
                        m_desiredPathOffset = -g_pt3_532070;
                }
            }
        }
    } else {
        m_desiredPathOffset = 0.0f;
    }
    return ret;
}

// cCarAIObject::PinkMe()  (OG 0x004586b0, 0x3b6; PS2 PinkMe__12cCarAIObjectFv 0x0027fc90; slot 24) -- put the car
// back on the track. In game mode 4 (unless a teleport is latched) at the racer's own recorded pose when there
// is one, else (clearing the latch) at the spawn pose. A target inside the car's own radius is pushed out to
// it; a target inside a kill sphere falls back to the path-offset start; without a racer pose it is raised
// 2.0 unless that puts it in a kill sphere. A racer car is placed through its racer and repaired, anything
// else directly; then re-localise on the racing line, stop, and tell the chase camera to skip two frames.
void cCarAIObject::PinkMe()
{
    Vector pos;
    Quaternion ori;
    if (gTheGameManager.m_gameMode == 4 && m_snapped == 0) {
        if (m_i218 != 0) {
            pos = m_racerPosition;
            ori = m_racerOrientation;
        } else {
            pos = m_spawnPos;
            ori = m_spawnOri;
        }
    } else {
        pos = m_spawnPos;
        ori = m_spawnOri;
        m_snapped = 0;
    }
    float radius = m_mobile->m_occlRadius;
    Vector d = pos;
    d -= *m_mobile->GetPosition();
    float lenSq = d.Dot(d);
    if (radius < 100.0f && lenSq < radius * radius) {
        d = pos;
        d -= *m_mobile->GetPosition();
        d.Normalise();
        d *= radius;
        pos += d;
    }
    cKillSphereSupervisor *kill = gTheGameManager.m_killSphereSupervisor;
    if (kill != 0 && kill->TestPosition(pos))
        pos = m_pathOffsetStart;
    if (m_i218 == 0) {
        pos.y += 2.0f;
        if (kill != 0 && kill->TestPosition(pos))
            pos.y -= 2.0f;
    }
    cLegoRacer *racer;
    if ((unsigned char)(m_mobile->m_objControl >> 13) != 3) {
        m_mobile->SetPosition(pos);
        m_mobile->SetOrientation(ori);
        m_mobile->ZeroKineticEnergy();
        racer = ((cLegoSkeleton *)m_mobile)->m_minifig->racer;
    } else {
        cLegoCar *car = static_cast<cLegoCar *>(m_mobile);
        racer = car->racer;
        racer->SetPosition(pos, 0);
        racer->SetOrientation(ori, 0);
        car->SetPosition(pos);
        car->SetOrientation(ori);
        car->RequestKillMotion(cAtomPhysics::PhysicsDeltaTime * 4.0f);
        car->PinkEffectRepair();
    }
    if (gTheGameManager.m_gameMode == 4 && m_supervisor->m_i58 > 0 && m_section != 0) {
        m_prevSection = m_section;
        m_prevSectionNode = m_sectionNode;
        m_supervisor->FindWhereIAm(&m_section, &m_sectionNode, *m_mobile->GetPosition());
    }
    m_state = 1;
    m_cutSceneState = 0;
    m_control.SetButton(1, 0);
    m_control.SetButton(2, 0);
    m_control.SetButton(4, 0);
    cCamera *camera = racer->m_camera;
    if (camera != 0)
        camera->m_velSuppress = 2;
}

// The percept classes ExaminePerception tries, in order. LR2.MAP: PerceptPriority (object,local) .rodata,
// 0x18 bytes, Car AI.cpp.
static const int PerceptPriority[6] = { 2, 5, 3, 4, 6, 0 };   // 0x005320b8

// cCarAIObject::ExaminePerception()  (OG 0x004577b0, 0x2da; PS2 ExaminePerception__12cCarAIObjectFv 0x0027e7c0)
// -- the Mech/Berg body with the racer's six percept classes: when the driven mobile is a racer (type 3),
// bubble-sort the perceived targets by descending cosAngle, then walk them once per PerceptPriority class and
// hand the first one that takes to its interaction (pickups, checkpoints, other cars, obstacles -- class 4
// only when a draw falls under the racer's m_f250, class 6 only in state 9 and never "taking"). If none takes
// the tracked percept is restored; if a new one took and it is a racer, it may become the new m_m328.
void cCarAIObject::ExaminePerception()
{
    if ((unsigned char)(m_mobile->m_objControl >> 13) == 3 && m_numTargets != 0) {
        if (m_numTargets > 1) {
            m_heldWeapon = 0;
            int swapped;
            do {
                swapped = 0;
                for (int i = 0; i < m_numTargets - 1; i++) {
                    if (m_targets[i].m_cosAngle < m_targets[i + 1].m_cosAngle) {
                        sAITargetSlot tmp = m_targets[i + 1];
                        swapped = 1;
                        m_targets[i + 1] = m_targets[i];
                        m_targets[i] = tmp;
                    }
                }
            } while (swapped);
        }
        cAtomPhysics *saved = m_tracked;
        int found = -1;
        int done;
        int p = 0;
        do {
            done = 0;
            int i = 0;
            while (i < m_numTargets) {
                unsigned int objControl = m_targets[i].c->m_owner->m_objControl;
                m_tracked = m_targets[i].c;
                char type = (char)(objControl >> 13);
                if (type == PerceptPriority[p]) {
                    switch (type) {
                    case 4: {
                        cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
                        float r;
                        if (random->m_randomEnabled == 0) {
                            r = 0.0f;
                        } else {
                            cRandqfloat *stream = &random->a0;
                            stream->m_state = stream->m_mult * stream->m_state + stream->m_inc;
                            union { unsigned int u; float f; } bits;
                            bits.u = (stream->m_mask & stream->m_state) | stream->m_biasBits;
                            r = bits.f - 1.0f;
                        }
                        if (r < m_f250 && m_targets[i].m_distance < m_perceptionRange / 2.0f)
                            done = DoObstacleAvoid();
                        break;
                    }
                    case 0:
                        if (m_targets[i].m_distance < m_perceptionRange / 2.0f)
                            done = DoObstacleAvoid();
                        break;
                    case 3:
                        if (m_targets[i].m_distance < m_perceptionRange / 2.0f)
                            done = DoCarInteraction();
                        break;
                    case 5:
                        if (m_targets[i].m_distance < m_perceptionRange / 2.0f)
                            done = DoCheckpointInteraction();
                        break;
                    case 2:
                        if (m_targets[i].m_cosAngle > PickupMaxDotP)
                            done = DoPowerupCollect();
                        break;
                    case 6:
                        if (m_state == 9 && m_targets[i].m_distance < m_perceptionRange / 2.0f)
                            DoObstacleAvoid();
                    default:
                        done = 0;
                        break;
                    }
                }
                if (done) {
                    found = i;
                    i = m_numTargets;
                } else {
                    i++;
                }
            }
            if (done)
                p = 6;
            else
                p++;
        } while (p < 6);
        if (!done) {
            m_tracked = saved;
        } else if (m_tracked != saved) {
            m_m328 = 0;
            if ((unsigned char)(m_targets[found].c->m_owner->m_objControl >> 13) == 3) {
                cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
                float r;
                if (random->m_randomEnabled == 0) {
                    r = 0.0f;
                } else {
                    cRandqfloat *stream = &random->a0;
                    stream->m_state = stream->m_state * stream->m_mult + stream->m_inc;
                    union { unsigned int u; float f; } bits;
                    bits.u = (stream->m_mask & stream->m_state) | stream->m_biasBits;
                    r = bits.f - 1.0f;
                }
                if (r < m_f250)
                    m_m328 = (cGeneralMobile *)m_tracked->m_owner;
            }
        }
    }
}

// cCarAIObject::UpdateObject(float)  (OG 0x004560f0, 0x8e2 bytes; PS2 UpdateObject__12cCarAIObjectFf
// 0x0027cac0 0xB40, MAP:16245) -- cCarAIObject vtable 0x00532180 SLOT 6 (0x00532198).
//
// SOLE REFERENCE: a scan of all 1,236,992 B of .text for E8/E9 rel32 -> 0x004560f0 finds ZERO direct call
// sites, and an absolute-dword scan of every file-backed section finds exactly one hit, the vtable slot.
// The slot read IS the call graph (evidence-004560f0 s6).
//
// EXTENT: `sub esp,0x28` at 0x004560f0 .. `ret 4` at 0x004569cf; the 2-byte `mov edi,edi` filler at
// 0x004569d2 and the 9-dword SWITCH JUMP TABLE at 0x004569d4 are OUTSIDE pc_size (in-gap), so the table
// neither inflates the span nor needs a row of its own.
//
// SHAPE NOTES (all measured, all re-verifiable from the retail bytes):
//   * Single exit at 0x004569c3, `EAX = 1` scheduled BETWEEN the third and the fourth POP -- MSVC only
//     puts it there when `return 1` is the plain tail of a non-void function.
//   * `dt` is never kept in a register: every use re-loads [ESP+0x3c] (the by-value float arg slot), which
//     is what a `float` parameter used in ten places costs. EDI latches it only for the three float callees
//     inside/after the switch.
//   * Callee-clean thiscall everywhere (no `add esp,N` anywhere in the body): the callees end
//     `ret 0x1C` (FindNextPoint, 7 args) / `ret 0x10` (CreateLineOfSightOri, 4) / `ret 0xC` (3) /
//     `ret 4` (1 float or 1 ptr) / `ret` (0).
//   * The switch is a 9-entry JUMP TABLE (cases 2..10, biased -2). Cases 4 and 8 have NO statements: they
//     are absent from the source so MSVC folds their table entries onto the post-switch address, which is
//     exactly what the two repeated `d0664500` table dwords mean.
//   * `+0x2d8 = 4.0f + 1.0f` is TWO pool loads with NO constant folding (FLD [0x0053207c]; FADD
//     [0x0052f2d0]); a literal 5.0f FAILS the strict skeleton.
//   * The `+0x5d` bit-twiddle chains in the state-0 block are three / two SEPARATE read-modify-writes, not
//     one expression: the net mask is identical but the bytes are not.
//   * PC-vs-PS2 conflicts (PC wins, recorded not resolved silently): the mobile mode bitfield is at +0x8 on
//     PC (+4 on PS2); the sub-object vptr is at [mobile+0x58] on PC ([mobile+0xb0] on PS2); the 0.95 test is
//     a direct Y compare on PC (a dot product on PS2). See evidence-004560f0 s4.
//
// UNRESOLVED (carried from the evidence packet, do NOT "fix" by inventing):
//   T1 the class of the sub-object at [mobile+0x58] and the role of its slots 5/6/7 -- no oracle name.
//   T2 no field NAMES exist for any cCarAIObject member; every offset below is attested by USE only.
//   T6 [0x00572f94] is cEventList::m_bAnyScriptActive (LR2.MAP static; mapped 02.12.2026 via PS2 DeActivate).
#include "EventList.h"   // cEventList::m_bAnyScriptActive (LR2.MAP static; address on the declaration)

int cCarAIObject::UpdateObject(float dt)
{
    float nodeY;                    // F+0x00 -- the section-node Y, held across the vcalls below
    Vector dir;                     // F+0x04 -- the direction triple every block shares
    // F+0x10 and F+0x1c are the CreateLineOfSightOri `up`/`zero` temporaries. They are declared INSIDE the
    // C2 block below because that is where the OG initialises them (the six `mov [esp+..],imm32` stores sit
    // immediately before the call at 0x0045631e, not in the prologue); declaring them at function scope makes
    // MSVC hoist the initialisation to the top of the frame, which is the first divergence.

    // A -- clear the four per-frame flags and latch "this is not session type 2" for the early exit in G.
    // ORDER IS THE OG'S: the four byte stores come FIRST (OG 0x004560f9..0x0045610d) and are emitted with an
    // IMMEDIATE 0, which is what leaves EBX free to hold `notSession2` across the calls below. Hoisting the
    // mobile load above them makes MSVC spend EBX on the zero stores instead and spill the flag to the
    // frame -- a 44-byte frame where the OG has 40.
    m_control.m_axis[0] = 0;
    m_control.m_axis[1] = 0;
    m_control.m_buttons[1] = 0;
    m_control.m_buttons[0] = 0;
    // The mode ternary is DUPLICATED into both arms instead of written as one `sess = a ? b : c` local, because
    // that is what the OG does (0x00456100..0x0045611d: arm 1 = `mov edx,[eax+1bc] / mov eax,[edx+68]`, arm 2 =
    // `mov eax,[eax+39c] / mov ecx,[eax+5c] / mov eax,[ecx+68]`, both ending `xor ebx,ebx`, converging on
    // EAX = the session type with NO `sess` temporary at the merge). A single `sess` local forces MSVC to keep
    // a value live across the branch, which costs a frame slot -- 44-byte frame vs the OG's 40.
    // The same inline spelling reappears in block P, which is what a #define/macro accessors would give.
    int notSession2;
    if ((unsigned char)(m_mobile->m_objControl >> 0xd) == 3)
        notSession2 = (((cLegoCar *)m_mobile)->racer->m_racerControl != 2);
    else
        notSession2 = (((cLegoSkeleton *)m_mobile)->m_minifig->racer->m_racerControl != 2);

    // A2 -- while the rage accumulator is armed (@+0x324), decay it and hate everyone when it overruns.
    if (m_i324) {
        float rage = dt + m_rage;
        m_rage = rage;
        if (rage > m_rageLimit)
            MrHatesHatesYouAll();
    }

    // B -- wrong-way accumulator.
    m_checkpointDt += dt;

    // C -- re-aim every 2.0 s: only while the timer has run out, only in the nemesis mode, only when the
    // racer is not in the "locked" session state, and only once per session type.
    float gate = m_recoverTimer - dt;
    m_recoverTimer = gate;
    if (gate < g_zero52f2f0) {
        cLegoCar *m = (cLegoCar *)m_mobile;
        int racerState = m->m_groundedWheels;
        int locked = m->racer->m_flags & 4;
        if ((unsigned char)(m->m_objControl >> 0xd) == 3 && racerState == 4 && locked == 0) {
            if (gTheGameManager.m_gameMode == racerState) {
                // C2 -- aim at the CURRENT section node, flipping the direction when running the track
                // backwards, and build the line-of-sight orientation into the quaternion at +0x208.
                cAISection::sAINode *node = &m_section->m_nodes[m_sectionNode];
                m_spawnPos = node->pos;
                dir = node->dir;
                if (m_forwards == 0) {
                    dir.x = -dir.x;
                    dir.y = -dir.y;
                    dir.z = -dir.z;
                }
                Vector up(0.0f, 1.0f, 0.0f);    // CreateLineOfSightOri arg 3
                Vector zero(0.0f, 0.0f, 0.0f);  // its arg 2
                m_spawnOri.CreateLineOfSightOri(dir, zero, up, 0);
            } else {
                // C1 -- otherwise aim where the mobile is heading; only commit if that heading is
                // essentially straight up (y > 0.95 after normalising).
                const sCarAIHeading *hd =
                    ((cCarAIMobile *)m_mobile)->GetHeading();
                dir.x = hd->f04;
                dir.y = hd->f10;
                dir.z = hd->f1c;
                dir.Normalise();
                if (dir.y > g_pt95_5321f0) {
                    cCarAIMobile *mob = (cCarAIMobile *)m_mobile;
                    m_spawnPos = mob->GetPosition();
                    m_spawnOri = *mob->GetOri();
                }
            }
        }
        m_recoverTimer = 2.0f;
    }

    // D -- on ODD frames, re-project the velocity onto the heading and ask the supervisor for the next
    // point on the racing line.
    int frame = m_i1f8 + 1;
    m_i1f8 = frame;
    if ((frame & 1) != 0) {
        const sCarAIHeading *hd = ((cCarAIMobile *)m_mobile)->GetHeading();
        dir.x = hd->f08;
        dir.y = hd->f14;
        dir.z = hd->f20;
        Vector *vel = &m_velocity;
        *vel = m_mobile->m_vel;
        float sq = vel->z * vel->z + vel->y * vel->y + vel->x * vel->x;
        if (sq < gRepeatWidthThreshold) {
            m_speed = 0.0f;
        } else {
            float n = vel->Normalise();
            dir = *vel;
            m_speed = n;
        }
        if (0 < m_supervisor->m_i58 &&
            m_section != 0) {
            cCarAIMobile *mob = (cCarAIMobile *)m_mobile;
            m_prevSection = m_section;
            m_prevSectionNode = m_sectionNode;
            m_supervisor
                ->FindNextPoint(&m_section,
                                &m_sectionNode,
                                mob->GetPosition(), dir,
                                m_forwards,
                                m_i2ac,
                                m_m328);
        }
    }

    // E -- wrap the frame counter at 25.
    if (m_i1f8 == 0x19)
        m_i1f8 = 0;

    // F -- where am I on the current section? If I am below the node height, re-find it; if I have come
    // out 100.0 BELOW the node, I am off the track -- pink me.
    if (0 < m_supervisor->m_i58 &&
        m_section != 0) {
        cCarAIMobile *mob = (cCarAIMobile *)m_mobile;
        nodeY = m_section->m_fA4;
        if (mob->GetPosition().y < nodeY) {
            m_prevSection = m_section;
            m_prevSectionNode = m_sectionNode;
            m_supervisor
                ->FindWhereIAm(&m_section,
                               &m_sectionNode, mob->GetPosition());
        }
        nodeY = m_section->m_fA4;
        if (nodeY - g_100_52f4a0 > mob->GetPosition().y)
            PinkMe();   // cCarAIObject::PinkMe (vtable slot 24, 0x004586b0)
    }

    // G -- the two early exits. `notSession2` is still the value latched in A: nothing writes EBX again
    // until the rage block below.
    if (gpRaceData->m_gameMode == 3)
        return 1;
    if (notSession2 != 0)
        return 1;

    // H1 -- full perception sweep once every 250 frames... (frame 1).
    if (m_i1f8 == 1)
        ((cAIObject *)this)->PerceiveEnvironment();

    // H2 -- every 2250 frames (frame 9) re-decide the direction of travel, then restart the accumulator.
    if (m_i1f8 == 9) {
        if (gTheGameManager.m_gameMode == 4)
            CheckpointTest(m_checkpointDt);
        m_checkpointDtBits = 0;
    }

    // H3 -- frame 17 is the weapon/rage frame.
    if (m_i1f8 == 0x11) {
        cLegoCar *m = (cLegoCar *)m_mobile;
        if ((unsigned char)(m->m_objControl >> 0xd) == 3 &&
            m_cutSceneState == 0) {
            cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon(m->racer);
            if (w != 0)
                DoWeaponUsage(w);
        }
        DoRageUsage();
        if ((unsigned char)(m->m_objControl >> 0xd) != 3)
            m_i2ac = 1;
        else if (g_half52f408 * m_targetDist >
                 (m->chassisHp / m->f_2b0))
            m_i2ac = 1;
        else
            m_i2ac = 0;
    }

    // I -- drive the perception state.
    if (m_cutSceneState == 0)
        ExaminePerception();
    else
        UpdateLockedState();

    // J -- the driving state machine (@+0x2c8). Cases 4 and 8 have NO statements: MSVC folds their jump
    // table entries onto the post-switch address (the two `d0664500` dwords at 0x004569e4/0x004569f0).
    switch (m_state) {
    case 2:
    case 6:
        gate = m_stateTimer - dt;
        m_stateTimer = gate;
        if (gate < g_zero52f2f0) {
            m_state = 1;
            m_cutSceneState = 0;
        }
        break;
    case 3:
        Following(dt);
        break;
    case 5:
        gate = m_stateTimer - dt;
        m_stateTimer = gate;
        if (gate < g_zero52f2f0) {
            m_stuckTimer = g_four53207c + g_one52f2d0;   // NOT folded to 5.0f
            if (IsTrackAIIsCrapAt() != 0)
                IAmStuckHelpMe();
        }
        break;
    case 7:
        Recovering();
        break;
    case 9:
        DoMoveToPoint(dt);
        break;
    case 10:
        gate = m_stateTimer - dt;
        m_stateTimer = gate;
        if (gate < g_zero52f2f0)
            m_state = 9;
        break;
    }

    // K -- more than one wrong-way event in a row means we are stuck.
    if (m_i238 > 1) {
        IAmStuckHelpMe();
        m_i238 = 0;
    }
    int state = m_state;
    if (state == 5)
        m_stuckTimer += dt;

    // L -- the idle/lost states. One DecideWhereToGo call site (0x00456738) serves BOTH the expired-idle
    // timer and the "wrong-way accumulator is over 4.0 s" path, which is why this is a goto and not a
    // duplicated call: a second call site would emit a second `call rel32`.
    if (state == 0) {
        gate = m_stateTimer - dt;
        m_stateTimer = gate;
        if (gate >= g_zero52f2f0)
            goto atM;
        m_state = 1;
        m_cutSceneState = 0;
    } else if (m_stuckTimer <= g_four53207c) {
        unsigned char *flags = &m_control.m_buttons[1];
        m_control.m_axis[0] = 0;
        if (state == 5) {
            *flags &= ~0x02;
            *flags &= ~0x01;
            *flags |= 0x04;
            m_i238 = m_i238 + 1;
            m_state = 6;
            m_stateTimerBits = g_pt6_532080;
            m_cutSceneState = 1;
            m_stuckTimerBits = 0;
        } else if (state == 6) {
            IAmStuckHelpMe();
        } else {
            *flags |= 0x02;
            *flags &= ~0x02;
            *flags |= 0x04;
            m_state = 5;
            m_stateTimerBits = 0x3f800000;   // 1.0f as an IMMEDIATE, not a pool load
            m_cutSceneState = 1;
            m_stuckTimerBits = 0;
        }
        goto atM;
    }
    DecideWhereToGo(dt);
atM:

    // M -- accumulate the wrong-way timer only while we are still driving toward the saved section.
    state = m_state;
    if (state != 0 && state != 7 &&
        0 < m_supervisor->m_i58 &&
        m_section != 0) {
        if (m_prevSection == m_section &&
            m_prevSectionNode == m_sectionNode)
            m_stuckTimer += dt;
        else
            m_stuckTimerBits = 0;
    }

    // N -- the weapon idle timer: hold the trigger down for 10 s with nothing to shoot and it fires.
    cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon(
        ((cLegoCar *)m_mobile)->racer);
    if (w != 0 && m_weaponTimer > g_zero52f2f0)
        m_f2e8 += dt;
    else
        m_i2e8 = 0;
    if (m_f2e8 > g_ten532088) {
        m_i2e8 = 0;
        m_weaponTimerBits = DAT_005320b4;    // 0.1f as a bit pattern
        m_control.m_buttons[1] |= 8;
    }
    if (m_weaponTimer > g_zero52f2f0)
        m_weaponTimer -= dt;
    else
        m_control.m_buttons[1] &= ~8;

    // O -- in story mode, a racer that has lapped the field loses its "locked" flag.
    if (gTheGameManager.m_gameMode == 4) {
        cCheckPointSupervisor *mgr = gTheGameManager.m_raceMgr->m_checkPoints;
        if (mgr != 0) {
            int n = mgr->m_numObjects;
            int i = 0;
            while (i < n && mgr->m_objects[i].m_mobile != m_mobile)
                i = i + 1;
            if (i < n) {
                cCheckPointObjectInfo *e = &mgr->m_objects[i];
                if (e != 0 && e->m_lap > e->m_numLaps) {
                    m_i218 = 0;
                    m_control.m_buttons[1] &= ~0x10;
                    m_control.m_buttons[1] &= ~8;
                }
            }
        }
    }

    // P -- the OG's own words: if the racer's session flag bit 0 is set and we are not idle, or a script
    // is active, drop all four per-frame flags. [0x00572f94] = cEventList::m_bAnyScriptActive (a scripted event list is running).
    cLegoCar *m2 = (cLegoCar *)m_mobile;
    int sessFlag;
    if ((unsigned char)(m2->m_objControl >> 0xd) == 3)
        sessFlag = m2->racer->m_flags;
    else
        sessFlag = ((cLegoSkeleton *)m2)->m_minifig->racer->m_flags;
    if ((((sessFlag & 1) == 1 && m_state != 0) ||
         cEventList::m_bAnyScriptActive != 0)) {
        m_control.m_axis[0] = 0;
        m_control.m_axis[1] = 0;
        m_control.m_buttons[0] = 0;
        m_control.m_buttons[1] = 0;
    }
    return 1;
}

// cCarAIObject::StartSequenceInitiated()  (OG 0x00456010, 0xdc; PS2 0x0027c9a0; slot 23) -- the start lights
// have begun: arm the AI's start delay. A skilled AI (a random draw under m_skill) gets the doubled base delay
// jittered by a random +-0.25; otherwise base + 0.25. The rage limit resets to 10.
void cCarAIObject::StartSequenceInitiated()
{
    float base = g_startDelay532054 * 2.0f;
    cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
    float value;
    if (random->m_randomEnabled == 0) {
        value = g_zero52f2f0;
    } else {
        unsigned int state = random->a0.m_mult * random->a0.m_state + random->a0.m_inc;
        random->a0.m_state = state;
        union { unsigned int bits; float value; } result;
        result.bits = (random->a0.m_mask & state) | random->a0.m_biasBits;
        value = result.value - g_one52f2d0;
    }
    if (value < m_skill) {
        cRandomWrapper *jitterRandom = cRandomWrapper::GetRandomWrapper();
        float jitter;
        if (jitterRandom->m_randomEnabled == 0) {
            jitter = g_neg1_52f2d4;
        } else {
            jitter = jitterRandom->a0.GetScaledRand(2.0f) - g_one52f2d0;
        }
        m_stateTimer = g_startJitter532058 * jitter + base;
    } else {
        m_stateTimer = g_startJitter532058 + base;
    }
    m_rageLimit = g_startRageLimit53208c;
}
