// Lego Car.cpp — cLegoCar. PS2 twin Lego Car.cpp / cLegoCar. Backend base.

#include "LegoCar.h"
#include "CollisionSystem.h"   // cCollisionSystem::{FreeMemory,Delete,ChangeShell}, pCollisionSystem
#include "Models.h"            // cModel::m_collShell (cCarShellManager::InitialiseObject)
#include "LegoCarBricks.h"   // cLegoCarBrick -- the real class behind the cCSMBrick view
#include "GameControl.h"   // gTheGameManager + the tank-track animator pair (0x0045edf0/0x0045ee30)
#include "Renderer.h"      // gpRenderer + cRenderer::GetMaterial (0x004c06d0)
#include "CollisionSFXHolder.h" // cCollisionSFXManager::StartCollSFX (0x0043ccc0) + its singleton
#include "Random.h"           // cRandomWrapper::GetRandomWrapper (0x004b99b0) -- LCG inlined by callers
#include "PoolConstants.h"    // g_five530930 (5.0f) -- the POOLED constant, not a fresh literal

// The bounds-check Fatal() text is ONE pooled entry shared by BOTH callers -- the OG pushes
// 0x00542ad0 at 0x00445463 (DetachBrick) and again at 0x004454c8 (AttachBrick). Homed in
// src/data/StringConstants.cpp. AttachBrick used to pass "Bad Brick Index!" (with an EXCLAMATION
// MARK), which occurs 0 times in the whole image; the image holds "Bad Brick Index." (a FULL STOP)
// exactly once, at 0x00542ad0.
extern char g_badBrickIndex542ad0[];   // 0x00542ad0

extern "C" int strcmp(const char *a, const char *b);   // CRT; /Oi inlines it, no call
#pragma intrinsic(strcmp)

struct sLegoCarBase { void Ctor(sInitLegoCar *init); };   // 0x004c7c60 shared base ctor (thiscall)
extern int cLegoCar_vt;    // 0x00531604 primary vtable
extern int cLegoCar_vt2;   // 0x005315b4 secondary vtable (@+0x58)

// cLegoCar::cLegoCar(sInitLegoCar*)  (OG 0x004408a0, 0xb0; PS2 __ct__8cLegoCarFP12sInitLegoCar) -- base-
// construct, seed two fields from the init (+0x1bc from init+0x104, +0x294 from init+0x108), zero the state
// fields, then install the two (MI) vtables and zero the +0x1c0 quad.
// t1170: the SEVENTEEN pre-vptr stores moved OUT of the body and into the MEMBER-INITIALIZER slot
// (the slot helper lives in include/LegoCar.h); the trailing four-store loop STAYS in the body.
// That pair straddles MSVC's two vptr stores exactly as retail does. The comment that used to sit
// here said the vptr stores were "not movable by any source shape" -- true of a body-only shape,
// and the whole ctor vptr-ordering floor rested on that one shape having been tested (t1168).
// **THE 2026-08-07 TRADE IS REFUNDED: the two `@88@` thunks 0x00445ba0 / 0x00445bb0 keep their
// byte matches AND this ctor gets its own back.**
cLegoCar::cLegoCar(sInitLegoCar *init)
    : cCar((sInitCar *)init),
      racer(init->m_racer), m_surfaceProps(0), f_1f4(0), i_204(0), flags_214(0), f_218(0), f_21c(0),
      bestSpeed(0), bestSlip(0), i_264(0), f_268(0), i_290(0), brickSource(init->m_brickSource),
      shellManager(0), f_2c4(0), f_2c8(0), i_2cc(0)
{
    for (int i = 0; i < 4; i++)
        wheels[i] = 0;
}

// Was `extern const float gFloat_52f2f0;`. The `const` made this a SEPARATE symbol (@@3MB, not @@3MA)
// from the same object's other names -- collapsed 2026-07-30.
extern float g_zero52f2f0;   // 0x0052f2f0 (= 0.0f; shared pool constant, see PoolConstants.h)
extern const float gPitFixTimer;    // pit-fix cooldown value @0x00531598 (0.3f)

// The car's sound handles are cSoundEffect (include/SoundEffect.h) -- the four TU-local slot views this
// file used to carry for them (sCarSoundSlots / sPitFixView / cBrickSoundObj / cCarSoundObjVT) are unified
// there (30.11.2026). Wheels are cLegoWheel, the brick manager is cCarBrickManager.
#include "SoundEffect.h"
#include "LegoWheel.h"
#include "LegoNormalRacer.h"
#include "RaceControl.h"
#include "RenderObject.h"
#include "Terrain2.h"

extern "C" double sqrt(double x);

// cLegoCar::UpdateObject(float), PC 0x00442730, PAL 0x00284040.
int cLegoCar::objSlot6(float dt)
{
    if (flags_214 & 1)
        flags_214 |= 8;
    else
        flags_214 &= ~8;
    flags_214 &= ~3;

    int changed = 0;
    if (f_224 >= 4.0f || racer->m_racerControl != 2 || !gTheGameManager.m_raceMgr)
        f_224 = 5.0f;
    else if (gTheGameManager.m_raceMgr->m_state >= 2)
        f_224 += dt;

    if (racer) {
        m_fadeAmount = racer->m_f70;
        if (racer->m_i80 == 0) {
            m_fadeParameter = racer->m_fadeParameter;
            m_stealth = 0;
        } else {
            m_stealth = 1;
        }
        if (racer->CanHaveShield() == 1) {
            m_renderObject->SetForcedMaterial((short)racer->m_forcedMaterial);
            m_renderObject->SetForcedTexture(racer->m_forcedTexture);
            m_renderObject->m_flags |= 0x20;
            if (racer->m_shieldDuration > 0.0f)
                gTheGameManager.SetShieldAnimator(m_renderObject, racer->m_shieldStrength);
        }

        for (int i = 0; i < 4; ++i) {
            cLegoWheel *wheel = wheels[i];
            wheel->m_fadeAmount = racer->m_f70;
            if (racer->m_i80 == 0) {
                wheel->m_fadeParameter = racer->m_fadeParameter;
                wheel->m_stealth = 0;
            } else {
                wheel->m_stealth = 1;
            }
            if (racer->CanHaveShield() == 1) {
                wheel->m_renderObject->SetForcedMaterial((short)racer->m_forcedMaterial);
                wheel->m_renderObject->SetForcedTexture(racer->m_forcedTexture);
                wheel->m_renderObject->m_flags |= 0x20;
                if (racer->m_shieldDuration > 0.0f)
                    gTheGameManager.SetShieldAnimator(wheel->m_renderObject, racer->m_shieldStrength);
            }
        }
    }

    if (!racer->m_ghostCar || racer->m_ghostCar->m_mode == 1)
        ProcessSounds();

    if (m_killMotionTime > 0.0f)
        m_killMotionTime -= dt;
    else
        m_killMotionTime = 0.0f;

    if (m_killMotionTime > 0.0f) {
        if (m_f190 != 0.0f || m_f18c != 0.0f || f_1f4 != 0.0f)
            changed = 1;
        ZeroKineticEnergy();
    } else {
        cControlData controls = *racer->GetControlData(0);
        unsigned char buttons = controls.m_buttons[1];
        float speed = (float)sqrt(m_vel.z * m_vel.z + m_vel.y * m_vel.y + m_vel.x * m_vel.x);
        float lowSpeed = 0.0f;
        if (speed < 28.0f)
            lowSpeed = (28.0f - speed) * (1.0f / 28.0f);

        float previousSteer = m_f190;
        m_f190 = (lowSpeed * 0.3f + 0.5f) * m_steeringScale * (float)controls.m_axis[0] * (1.0f / 127.0f);
        if ((racer->m_flags & 1) == 1)
            m_f190 = 0.0f;

        float previousDrive = m_f18c;
        if ((m_motionLock & 2) == 2) {
            m_f18c = 0.0f;
        } else {
            float limit = lowSpeed * 10000.0f + 10000.0f;
            m_driveLimit = limit;
            float drive = (float)(buttons & 1) * -0.1f + (float)((buttons >> 2) & 1) * 0.1f;
            float rage = racer->m_rageStrength;
            float power = f_218 + 1.0f;
            float boost = f_1f4 + 1.0f;
            if (rage != 0.0f) {
                power += rage * 2.0f;
                flags_214 |= 4;
            } else {
                flags_214 &= ~4;
            }
            limit *= power * boost;
            float change = drive * m_driveScale * power * limit;
            if ((m_f18c > 0.0f && change < 0.0f) || (m_f18c < 0.0f && change > 0.0f))
                m_f18c = 0.0f;
            m_f18c += change;
            if (drive == 0.0f)
                m_f18c *= 0.75f;
            if (m_f18c > limit)
                m_f18c = limit;
            if (m_f18c < -limit)
                m_f18c = -limit;
            if (rage > 0.0f && m_f18c != 0.0f)
                static_cast<cLegoNormalRacer *>(racer)->DoWheelie(dt);
        }

        float previousBoost = f_1f4;
        f_1f4 -= dt * 0.1f;
        if (f_1f4 < 0.0f)
            f_1f4 = 0.0f;
        float speedFraction = 1.0f;
        if (speed < 28.0f)
            speedFraction = speed * (1.0f / 28.0f);
        m_f18c = (2.0f - speedFraction * m_surfaceProps->m_f04) * m_f18c * 0.5f;

        if ((m_motionLock & 4) == 4)
            m_f194 = m_brakeScale;
        else
            m_f194 = (float)((buttons >> 1) & 1) * m_brakeScale;
        if (m_f194 != 0.0f)
            m_f18c = 0.0f;

        float scale = racer->m_driveAndBrakeScale;
        m_f18c *= scale;
        m_f194 *= scale;
        if (m_f18c != previousDrive || m_f190 != previousSteer || f_1f4 != previousBoost)
            changed = 1;

        SendThatCarToTheFudgeFactory();
        if (f_2a8 > 0.0f) {
            f_2a8 -= dt;
            if (f_2a8 < 0.0f)
                f_2a8 = 0.0f;
        }
        if (f_2ac > 0.0f) {
            f_2ac -= dt;
            if (f_2ac <= 0.0f) {
                f_2ac = 0.0f;
                soundObjects[5]->Stop();
            }
            float volume = (0.7f / gPitFixTimer) * f_2ac;
            soundObjects[5]->SetVol(volume, volume);
        }
        if (f_22c > 0.0f) {
            f_22c -= dt;
            if (f_22c < 0.0f)
                f_22c = 0.0f;
        }
        SndCalcBestWheelSpeed();
        SndCalcBestWheelSlip();
        FXSmoke();
        SetFeedback(speed);
        if ((racer->m_flags & 4) && m_groundedWheels != 0 && racer->m_surfaceFX.m_surfaceId != 100) {
            racer->m_magnaTrack.Reset();
            racer->m_flags &= ~4;
        }
    }
    return changed;
}

void cLegoCar::FXSmoke()
{
}

// PC 0x00443cd0, PAL 0x00285eb0. Dampen and align the chassis when it has fewer than four contacts.
void cLegoCar::SendThatCarToTheFudgeFactory()
{
    if (racer->m_flags & 4)
        return;

    Vector contactNormal(0.0f, 0.0f, 0.0f);
    int grounded = 0;
    for (int i = 0; i < 4; ++i) {
        cLegoWheel *wheel = wheels[i];
        if (wheel->m_contactOwner) {
            ++grounded;
            Vector normal = wheel->m_contactNormal;
            contactNormal += normal;
        }
    }
    m_groundedWheels = grounded;

    Matrix *rotation = MobilePhysics()->GetRotationMat();
    Vector forward(rotation->m[2], rotation->m[5], rotation->m[8]);
    Quaternion target = {0.0f, 0.0f, 0.0f, 1.0f};
    Quaternion orientation = *MobilePhysics()->GetQuaternion();
    Vector direction = forward;
    Vector velocity;
    velocity = m_vel;
    Vector up(0.0f, 1.0f, 0.0f);

    if (grounded == 4) {
        if (i_1dc == 1) {
            ++i_1e0;
        } else {
            i_1dc = 1;
            i_1e0 = 0;
        }
        return;
    }

    m_angMomentum.x *= 0.8f;
    m_angMomentum.y *= 0.8f;
    m_angMomentum.z *= 0.8f;
    m_angVel.x *= 0.8f;
    m_angVel.y *= 0.8f;
    m_angVel.z *= 0.8f;
    m_accum108.x *= 0.8f;
    m_accum108.y *= 0.8f;
    m_accum108.z *= 0.8f;

    float blend;
    if (grounded < 2) {
        if (i_1dc == -1)
            return;
        if (i_1dc == 0) {
            ++i_1e0;
            direction = m_airborneForward;
        } else {
            i_1dc = 0;
            i_1e0 = 0;
            m_airborneOrientation = orientation;
            direction.x = velocity.x;
            direction.z = velocity.z;
            if (direction.x == 0.0f && direction.z == 0.0f) {
                direction.x = forward.x;
                direction.z = forward.z;
            }
            direction.y = 0.0f;
            if (forward.x * velocity.x + forward.y * velocity.y + forward.z * velocity.z < 0.0f) {
                direction.x *= -1.0f;
                direction.y *= -1.0f;
                direction.z *= -1.0f;
            }
            m_airborneForward = direction;
        }
        if (racer->m_flags & 4) {
            up = racer->m_magnaTrack.m_up;
        } else if (gpRaceData->m_terrain) {
            Vector point = *MobilePhysics()->GetPosition();
            Vector support;
            Vector normal;
            if (static_cast<cTerrain2 *>(gpRaceData->m_terrain)->GetSupportPoint(point, support, normal))
                up = normal;
        }
        target.CreateLineOfSightOri(direction, Vector(0.0f, 0.0f, 0.0f), up, 0);
        float alignment = up.x * rotation->m[1] + up.y * rotation->m[4] + up.z * rotation->m[7];
        if (alignment < 0.0f)
            alignment = 0.0f;
        blend = (1.0f - alignment) * 0.08f;
    } else {
        if (i_1dc == 1) {
            ++i_1e0;
        } else {
            i_1dc = 1;
            i_1e0 = 0;
        }
        float speed = forward.x * velocity.x + forward.y * velocity.y + forward.z * velocity.z;
        if (!(speed >= 0.3f))
            return;
        float length = (float)sqrt(contactNormal.y * contactNormal.y + contactNormal.z * contactNormal.z
                                 + contactNormal.x * contactNormal.x);
        if (!(length >= 0.01f))
            return;
        float inverse = 1.0f / length;
        contactNormal.x *= inverse;
        contactNormal.y *= inverse;
        contactNormal.z *= inverse;
        target.CreateLineOfSightOri(forward, Vector(0.0f, 0.0f, 0.0f), contactNormal, 0);
        blend = 0.08f;
    }

    orientation.LinearInterpolatation(target, orientation, blend);
    MobilePhysics()->SetOrientation(orientation);
}

// cLegoCar::StopSounds()  (OG 0x00445160, 0x46; PS2 StopSounds__8cLegoCarFv 0x00287a10, 0x88)
// -- silence the car: call slot 14 on each of its five sound handles, then clear the sound-state word.
//
// NAME PINNED BY LINK ORDER in 18b, before this body was read: PS2 has ProcessSounds 0x002874d0
// IMMEDIATELY followed by StopSounds 0x00287a10, and the PC has ProcessSounds 0x00444db0 (ending
// 0x0044515f) IMMEDIATELY followed by this. Same adjacency in both binaries, `Fv` matches the bare `ret`,
// and DisableCar's tail call reaches it with no arguments.
//
// SIZE 0x46 RE-DERIVED: bare `ret` at 0x004451a5, then 10 bytes of 90 to cCarShellManager::cCarShellManager
// at 0x004451b0. One function fills the 81-byte gap; unlike the last three holes there is nothing else in it.
//
// **+0x27c IS SKIPPED, AND THAT IS THE OG's DOING, NOT A TRANSCRIPTION SLIP.** The handles run
// +0x26c, +0x270, +0x274, +0x278 and then jump straight to +0x280. Whatever occupies +0x27c is either not
// a sound handle or is deliberately left playing. Written out as five separate calls rather than a loop
// for exactly that reason -- a stride-4 loop would be wrong.
void cLegoCar::StopSounds()
{
    soundObjects[0]->Stop();
    soundObjects[1]->Stop();
    soundObjects[2]->Stop();
    soundObjects[3]->Stop();
    soundObjects[5]->Stop();   // [4] (+0x27c) skipped -- the OG's own choice, see above

    i_264 = 0;
}

// The three-flag "go limp" block DisableCar applies to the car and then to each of its four wheels. The OG
// INLINES it at both sites -- there is no call in the original.
//
// TWO DEAD BRANCHES, TRANSCRIBED LITERALLY -- they are the OG's, not slips. The bit-3 clause reads
// `or al,8; test al,8; jnz` : after ORing bit 3 in, testing bit 3 can never be zero, so the
// `or eax,0x2000000` that follows is UNREACHABLE. AttatchBrickToCar in LegoCarBricks.cpp has the mirror
// image of this (`and al,0xf7; test al,8; jnz`, where the branch is never taken and the OR always runs) --
// the same set/clear helper written once and used both ways round. Simplifying either would drop
// instructions the OG has.
//
// The outer guards are spelled `(f & BIT) != BIT` rather than `!(f & BIT)`: the OG materialises the masked
// value and compares it (`mov ecx,eax; and ecx,8; cmp cl,8`), which is what the == form emits. The INNER
// test is the plain truth form (`test al,8`). Both spellings appear in one function; they are not
// interchangeable.
// A MACRO, NOT A static FUNCTION -- measured: as a `static void` helper VC6 declined to inline it and
// emitted two CALLs, giving 22 instructions against the OG's 74 (25.0%). VC6 treats `inline` as a hint
// only and has no __forceinline, so a macro is the sole way to guarantee the OG's shape. The subsystem
// already uses macros this way (BRICK_FLAGS in LegoCarBricks.h).
// `o` is any cGeneralMobile (the car itself or one of its cLegoWheels): +0x08 is cObject::m_objControl and
// +0x60 is the cMobilePhysics subobject's m_collObj (+0x58 + 0x08).
#define GO_LIMP_FLAGS(o)                                                    \
{                                                                           \
    cGeneralMobile *o_ = (o);                                               \
    unsigned int f = o_->m_objControl;                                      \
    if ((f & 8) != 8) {                                                     \
        f = f | 8;                                                          \
        o_->m_objControl = f;                                               \
        if (!(f & 8))                                                       \
            o_->m_objControl = f | 0x2000000;                               \
    }                                                                       \
    f = o_->m_objControl;                                                   \
    if ((f & 2) != 2) {                                                     \
        f = f | 2;                                                          \
        o_->m_objControl = f;                                               \
    }                                                                       \
    f = o_->m_objControl;                                                   \
    if ((f & 4) != 4) {                                                     \
        f = f | 4;                                                          \
        o_->m_objControl = f;                                               \
    }                                                                       \
    cCollisionSystem::DisableCollisions(o_->m_collObj);                     \
}

// cLegoCar::DisableCar()  (OG 0x00444370, 0xc4; PS2 DisableCar__8cLegoCarFv 0x002865c0, 0x1e0)
// -- park the car: set the three "disabled" flag bits and kill collision on the chassis, then do the same
// to each of the four wheels, then stop its sounds.
//
// FOUND BY THE GAP MAP, but include/LegoNormalRacer.h had ALREADY anchored the address on a `cLegoCar_view`
// (DisableCar 0x00444370, EnableCar 0x00444440). Declared on the real cLegoCar here, as that header's own
// comment prescribes for functions whose bodies exist.
//
// SIZE 0xc4 RE-DERIVED: bare `ret` at 0x00444433, then 12 bytes of 90 to EnableCar at 0x00444440.
// `ret` with no immediate = ZERO stack args, matching the oracle's `Fv`.
//
// THE WHEEL ARRAY IS THE MIRROR'S: +0x1c0, four pointers, exactly as SndCalcBestWheelSpeed above walks it.
// The tail call is 0x00445160 = StopSounds -- name pinned by LINK ORDER (PS2 ProcessSounds 0x002874d0 is
// immediately followed by StopSounds 0x00287a10; the PC has ProcessSounds 0x00444db0 ending 0x0044515f
// immediately followed by 0x00445160), plus the no-arg call shape, plus the semantic fit.
void cLegoCar::DisableCar()
{
    GO_LIMP_FLAGS(this);

    cLegoWheel **pw = wheels;
    int n = 4;
    do {
        GO_LIMP_FLAGS(*pw);
        pw++;
        n--;
    } while (n != 0);

    StopSounds();
}

// The CLEAR-form counterparts of GO_LIMP_FLAGS, split in two because EnableCar uses them differently at
// its two sites: the car clears bit 3 unconditionally, each WHEEL only clears it when the object behind
// +0x1d0 reads <= 8. Macros for the same reason as GO_LIMP_FLAGS -- VC6 will not reliably inline a static.
//
// UNLIMP_BIT3 is the THIRD sighting of the set/clear helper: `and al,0xf7; test al,8; jnz` leaves the
// following `or 0x2000000` ALWAYS reachable (the branch can never be taken), the exact mirror of
// DisableCar's `or al,8; test al,8; jnz` where it is never reachable. AttatchBrickToCar has the same clear
// form. Transcribed literally at every site.
// NOTE the guard spelling flips with the direction: CLEARING tests `if (f & BIT)` (plain `test al,8`),
// SETTING tests `if ((f & BIT) != BIT)` (`mov r,eax; and r,8; cmp rl,8`). Both appear in this file.
#define UNLIMP_BIT3(o)                                                      \
{                                                                           \
    unsigned int f = (o)->m_objControl;                                     \
    if (f & 8) {                                                            \
        f = f & 0xfffffff7;                                                 \
        (o)->m_objControl = f;                                              \
        if (!(f & 8))                                                       \
            (o)->m_objControl = f | 0x2000000;                              \
    }                                                                       \
}
#define UNLIMP_TAIL(o)                                                      \
{                                                                           \
    unsigned int f = (o)->m_objControl;                                     \
    if (f & 2)                                                              \
        (o)->m_objControl = f & 0xfffffffd;                                 \
    f = (o)->m_objControl;                                                  \
    if (f & 4)                                                              \
        (o)->m_objControl = f & 0xfffffffb;                                 \
    cCollisionSystem::EnableCollisions((o)->m_collObj);                     \
}

// Vtable-slot views for EnableCar's tail. Only the slots actually reached are named; the leading dummies
// exist purely to put those slots at the right offsets. [ADDRESS-NAMED -- no oracle names for these slots.]
// Slot 21 is used with DIFFERENT signatures on two different receivers, which is why there are two views
// rather than one: the object behind +0x1bc takes no argument, cLegoCar's own slot 21 takes a float.
struct sCarSrcSlots {   // the object pointed to by cLegoCar+0x1bc
    virtual void s0() {} virtual void s1() {} virtual void s2() {} virtual void s3() {}
    virtual void s4() {} virtual void s5() {} virtual void s6() {} virtual void s7() {}
    virtual void s8() {} virtual void s9() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {} virtual void s14() {} virtual void s15() {}
    virtual void s16() {} virtual void s17() {} virtual void s18() {} virtual void s19() {}
    virtual void s20() {}
    // Return types read off the consumers (30.11.2026): EnableCar hands GetA_58's result to the physics
    // subobject's SetOrientation (cMobilePhysics slot 9) and GetB_54's to SetPosition (slot 8).
    virtual Vector     *GetB_54();      // slot 21 (+0x54)
    virtual Quaternion *GetA_58();      // slot 22 (+0x58)
};
// (sCarPhysSlots -- the old view of the +0x58 subobject -- is gone: callers use MobilePhysics()->X.)
struct sCarSelfSlots {  // cLegoCar itself, reached by cast so no virtual is added to the real class
    virtual void s0() {} virtual void s1() {} virtual void s2() {} virtual void s3() {}
    virtual void s4() {} virtual void s5() {} virtual void s6() {} virtual void s7() {}
    virtual void s8() {} virtual void s9() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {} virtual void s14() {} virtual void s15() {}
    virtual void s16() {} virtual void s17() {} virtual void s18() {} virtual void s19() {}
    virtual void s20() {}
    virtual void SetScale_54(float v);   // slot 21 (+0x54)
};
float g_carEnableScale5790d0 = 0.0f;   // 0x005790d0
extern float g_carEnableMul5303a4;     // 0x005303a4

// cLegoCar::EnableCar()  (OG 0x00444440, 0xe8; PS2 EnableCar__8cLegoCarFv 0x002867a0, 0x25c)
// -- bring the car back: clear the three "disabled" bits and re-enable collision on the chassis, do the
// same per wheel, then re-seat the physics sub-object from the source object at +0x1bc and re-apply the
// scale.
//
// NOT A PURE MIRROR OF DisableCar, and two of the differences were NOT predicted before reading:
//   (1) the per-wheel bit-3 clause is GUARDED -- `mov ecx,[esi+0x1d0]; cmp dword [ecx],8; jg` skips just
//       that clause (not the whole body) when the int behind +0x1d0 exceeds 8. The car's own bit-3 clause
//       has no such guard.
//   (2) there is a four-vcall TAIL that DisableCar has no counterpart for.
//
// SIZE 0xe8 RE-DERIVED: bare `ret` at 0x00444527, then 8 bytes of 90 to the next function at 0x00444530
// (which is `ret 4` and calls DetatchAllBricks 0x0043f4a0 -- DamageCar, still unrowed).
// `ret` with no immediate = ZERO stack args, matching the oracle's `Fv`.
void cLegoCar::EnableCar()
{
    UNLIMP_BIT3(this);
    UNLIMP_TAIL(this);

    cLegoWheel **pw = wheels;
    int n = 4;
    do {
        cLegoWheel *w = *pw;
        if (*(int *)kindDescriptor <= 8)   // descriptor dword[0] = the vehicle-kind enum (U-2)
            UNLIMP_BIT3(w);
        UNLIMP_TAIL(w);
        pw++;
        n--;
    } while (n != 0);

    // The physics subobject @+0x58 (cMobilePhysics slots 9 / 8), re-seated from the racer.
    MobilePhysics()->SetOrientation(*((sCarSrcSlots *)racer)->GetA_58());
    MobilePhysics()->SetPosition(*((sCarSrcSlots *)racer)->GetB_54());
    ((sCarSelfSlots *)this)->SetScale_54(g_carEnableMul5303a4 * g_carEnableScale5790d0);
}

// [inferred] view of an object vcalled on its slot-13 (vtable +0x34) leg. TWO call sites use it, on two
// DIFFERENT fields: NotifyPitFix below on the pit object at +0x280, and ApplyChassisDamage here on the
// object at +0x28c. Declared once, up here, so the earlier of the two functions can see it -- minting a
// second identical view would have created a duplicate symbol for one slot.
// (sPitFixView -> UNIFIED 30.11.2026: both receivers are cLegoCar::soundObjects[] entries, [5] pit hum and
// [8] chassis broken, and slot 13 is cSoundEffect::StartSound.)

// cLegoCar::ApplyChassisDamage(float)  (OG 0x00444530, 0x49)  [name inferred -- see below]
// -- take `dmg` off the chassis health, and if that empties it, zero the field, blow every brick off the
// car, and tell the object at +0x28c.
//
// **NOT DamageCar, THOUGH I BANKED IT AS THAT LAST TICK.** 18c recorded this address as
// `cLegoCar::DamageCar(float) [inferred -- one signal short]` because the PS2 link order could not
// corroborate it. Decompiling the PS2 twin DamageCar__8cLegoCarFf 0x00286ce0 settled it: that function's
// FINAL BLOCK is exactly this code, but it also has a first half -- a DetatchNextBrick loop -- that this
// 0x49 does not contain. `references_to` then closed it: DetatchNextBrick 0x0043f4e0 has exactly ONE
// caller, 0x00444906, and this function has exactly ONE caller, 0x00444954 -- both inside the SAME
// function starting at **0x004447f0**, which opens with the twin's two guards verbatim. So 0x004447f0 IS
// DamageCar and this is its OUTLINED TAIL, the same parent/leaf split as SetBricks in
// LegoCarBricks.cpp. The oracle has no name for it; ApplyChassisDamage is local and unattested.
//
// SIZE 0x49 RE-DERIVED: `ret 4` at 0x00444576, then 7 bytes of 90 to RepairChassis at 0x00444580.
//
// The `fst` before the `fcomp` is store-then-branch: the new health is written unconditionally and only
// then tested, so the source computes it into a local, stores it, and compares the LOCAL -- reloading the
// field would emit a second `fld`. The `mov [esi+0x2bc],0` sits between the `push` and the `call`, the
// usual POST-PUSH scheduling.
//
// +0x28c's slot 13 (+0x34) is the same slot sPitFixView above already names, so that view is reused rather
// than minting a second identical one. Note +0x2a8 -- the pit-fix latch NotifyPitFix sets -- is what gates
// this whole path from inside DamageCar: a car being repaired takes no damage.
void cLegoCar::ApplyChassisDamage(float dmg)
{
    float health = chassisHp - dmg;
    chassisHp = health;

    if (health <= g_zero52f2f0) {
        chassisHp = 0.0f;
        brickManager->DetatchAllBricks(5.0f);
        soundObjects[8]->StartSound();   // chassis-broken sound
    }
}

// cLegoCar::RepairTheCarTotally()  (OG 0x004445a0, 0x3d; PS2 RepairTheCarTotally__8cLegoCarFv 0x00286a30)
// -- put the whole car back together: restore the chassis-health float from its stored maximum, then keep
// asking the brick manager for the next detached brick until it says there are none left, staggering each
// re-attachment 0.3s further out so the bricks fly back on in sequence rather than all at once.
//
// NAME PINNED THREE WAYS, not by proximity alone: (1) LR2.MAP puts RepairTheCarTotally at PS2 0x00286a30
// IMMEDIATELY AFTER RepairChassis at 0x00286a20 -- the same adjacency the PC has (0x00444580 then this),
// so two independent link orders agree; (2) the mangling `__8cLegoCarFv` is NO-ARG, matching the bare `ret`
// (0 stack args) rather than `ret 4`; (3) the body is the repair itself. The other repair-family candidate,
// PinkEffectRepair, sits 0x440 further on at PS2 0x00286e70 and is not adjacent to anything here.
//
// FIELDS: +0x2bc is the chassis-health float that the byte-DONE RepairChassis (in src/racer/LegoRacer.cpp)
// ADDS into -- this function assigns it wholesale from +0x2b0, which is therefore the full-health value.
// +0x298 is the cCarBrickManager*; the call is 0x0043f520 = AttatchNextBrick(float), already declared
// returning `int`, which is exactly what the OG's `test eax,eax` consumes.
//
// DO-WHILE, NOT WHILE: there is no pre-test -- the first instruction of the loop is the argument load at
// 0x004445b8 and the only branch is the `jnz` back to it. The `fadd` of 0.3f is also placed BEFORE the
// `test eax,eax` (the timer is dead once the loop exits, so the add is free to float above the test).
// 0x0052fa18 = 0.3f, read out of .rdata this tick; 0x0052fa14 = 0.15f re-confirmed alongside it.
void cLegoCar::RepairTheCarTotally()
{
    float when = 3.0f;

    chassisHp = f_2b0;

    int more;
    do {
        more = brickManager->AttatchNextBrick(when);
        when = when + 0.3f;
    } while (more != 0);
}


// cLegoCar::NotifyPitFix(float)  (OG 0x004445e0, 0x62; PS2 NotifyPitFix__8cLegoCarFf 0x286a90) -- start a pit
// fix: if the cooldown (+0x2ac) has expired (==0), poke the pit object (+0x280, slot 13); re-arm the cooldown
// (+0x2ac = gPitFixTimer); and if no fix is already running (+0x2a8 == 0) latch it (+0x2a8 = 0.1, +0x2a4 = t)
// and kick FixCar(t).
void cLegoCar::NotifyPitFix(float t)
{
    if (f_2ac == g_zero52f2f0)
        soundObjects[5]->StartSound();   // pit-hum sound
    f_2ac = gPitFixTimer;
    if (f_2a8 == g_zero52f2f0) {
        f_2a8 = 0.1f;
        f_2a4 = t;
        FixCar(t);
    }
}

// cLegoCar::FixCar(float)  (OG 0x00444650, 0x171; PS2 FixCar__8cLegoCarFf, 368 bytes)
// -- spend a budget of repair `t` on the car: first top the CHASSIS up to the +0x2b8 threshold via
// RepairChassis, then spend whatever is left re-attaching bricks one at a time, each one costing +0x2c0
// worth of health and going back on 0.1s further out than the last.
//
// FOUND BY THE GAP MAP, but the header had already anchored it: include/LegoCar.h carried
// `void FixCar(float t); // 0x00444650 (declared-only; called by NotifyPitFix)` -- so reading the header
// before the binary named the target before a single byte was read. No header change was needed.
//
// SIZE 0x171 RE-DERIVED: `ret 4` at 0x004447be, then 15 bytes of 90 to PlayAttatchBrickSound at
// 0x004447d0. `ret 4` = ONE stack arg, matching the `Ff` mangling.
//
// FRAME IS AN EXACT FIT: `sub esp,0x10` = FOUR locals (target, nextBrickAt, when, end) -- and the fifth
// working value REUSES THE INCOMING ARGUMENT SLOT [esp+0x18]. That is why `t` is assigned twice below:
// once as the leftover repair budget, then again as the running health cursor. Writing it as a fresh
// local would add 4 frame bytes the OG does not have.
//
// FIELDS: +0x2b0 full health, +0x2b8 the chassis/brick split point, +0x2bc current health (the same field
// RepairChassis adds into and RepairTheCarTotally resets), +0x2c0 health per brick, +0x298 the
// cCarBrickManager whose +0x70 is an INT count (note the `fild`, not `fld`).
//
// TWO MIN/CLAMP IDIOMS, both store-then-branch rather than a branchy max: `fst [esp+4]` then `fcomp`
// leaves the value stored and replaces it only on the losing arm; `fcom` (NON-popping) then
// `fstp st0` + `fld` on the losing arm is the same trick with the value still in st(0).
void cLegoCar::FixCar(float t)
{
    if (chassisHp == f_2b0)
        return;

    // Phase 1: the chassis, but only up to the split point.
    if (chassisHp < f_2b8) {
        float amt = t;
        if (t + chassisHp > f_2b8)
            amt = f_2b8 - chassisHp;
        RepairChassis(amt);
        t = t - amt;
    }

    if (t == g_zero52f2f0)
        return;

    // Phase 2: the bricks. `target` is where health ends up; the cursor walks from the current health to
    // it in +0x2c0-sized steps, attaching a brick each time it crosses the next multiple.
    // ONE read of +0x2bc feeding BOTH uses: the OG does `fld [esi+0x2bc]; fld st(0)`, keeping the
    // duplicate on the FPU stack across the compare. Reading the field twice emits two `fld`s and was
    // the only divergence in the first compile (96.3%).
    float cur = chassisHp;
    float target = cur + t;
    if (target > f_2b0)
        target = f_2b0;

    t = cur - f_2b8;                                            // the cursor, in the ARG slot
    float end  = target - f_2b8;
    float next = (float)brickManager->m_attachedCount * f_2c0;
    float when = 3.0f;

    while (t != end) {
        float step = end - t;
        if (step > f_2c0)
            step = f_2c0;
        t = t + step;
        if (t > next) {
            brickManager->AttatchNextBrick(when);
            next = next + f_2c0;
            when = when + 0.1f;
        }
    }

    chassisHp = target;
}

extern String24 LRMSG_HitRacer;   // 0x00577030 "HIT A RACER" (LegoObjectMessages.cpp)

// cLegoCar::PreventCollisionImpulse(cCollisionInfo*)  (OG 0x00444d30, 0x31;
// PS2 PreventCollisionImpulse__8cLegoCarFP14cCollisionInfo 0x00287410, 0x4c)
// -- of the two parties in the collision record, pick the one that is NOT this car and tell it (slot 15)
// about the tag at 0x00577030 together with this car's +0x164. Returns 0.
//
// NAME PINNED BY BRACKETING, the 18f-strength form: the PC runs RequestKillMotion 0x004449e0 -> [the
// 0x00444a00 function] -> THIS -> GetSurfaceGrip 0x00444d70, and the PS2 runs RequestKillMotion 0x00286f40
// -> CollisionCallBack 0x00286f60 -> PreventCollisionImpulse 0x00287410 -> GetSurfaceGrip 0x00287460.
// Same slot, same neighbours on BOTH sides. Plus `ret 4` = ONE stack arg, matching `FP14cCollisionInfo`.
//
// SIZE 0x31 RE-DERIVED: `ret 4` at 0x00444d5e, then 15 bytes of 90 to GetSurfaceGrip at 0x00444d70.
// The `xor eax,eax` immediately before the epilogue is a deliberate `return 0`, not dead code -- so the
// return type is int, which the mangling does not encode.
//
// info->bodyA / bodyB are the two colliding physics bodies, each with its owning object at +0x04; the
// code takes the first owner, and if that IS this car it takes the second instead, then sends it
// LRMSG_HitRacer (cObject slot 15 = ProcessMessage) with this car's racer as the parameter.
//
// THE `add ecx,-0x58` IS EXPLAINED (U-1, 30.11.2026): this overrides cMobilePhysics slot 13, a
// secondary-only virtual, so `this` arrives as the +0x58 subobject; converting it to cObject* for the
// comparison is the -0x58, and `racer` (+0x1bc) is emitted [ecx+0x164]. BYTE-IDENTICAL against members.
// `this == other` (not `other == this`) is the operand order that gives retail's `cmp ecx,eax`.
int cLegoCar::PreventCollisionImpulse(cCollisionInfo *info)
{
    void *arg = racer;
    cObject *other = info->bodyA->m_owner;
    if (this == other)
        other = info->bodyB->m_owner;
    other->ProcessMessage(LRMSG_HitRacer, arg);
    return 0;
}

// cLegoCar::DamageCar(float)  (OG 0x004447f0, 0x170; PS2 DamageCar__8cLegoCarFf 0x00286ce0, 0x190)
// -- take `dmg` off the car. While health is still above the chassis/brick split point +0x2b8, the damage
// is paid in BRICKS: walk a cursor down from the current surplus to the new one in +0x2c0-sized steps,
// blowing one brick off each time the cursor crosses the next brick's threshold. Whatever damage is left
// over once the bricks are gone (or all of it, if health was already below the split) goes to the chassis
// through the outlined ApplyChassisDamage.
//
// TWO GUARDS, TAKEN VERBATIM FROM THE TWIN (18e): return if health is not strictly positive, and return if
// +0x2a8 -- the pit-fix latch NotifyPitFix sets -- is non-zero. **A car being repaired takes no damage.**
//
// SIZE 0x170 RE-DERIVED: `ret 4` at 0x0044495d, and PinkEffectRepair starts immediately at 0x00444960 with
// NO padding. `ret 4` = ONE stack arg, matching `Ff`.
//
// FRAME `sub esp,0x10` = FOUR locals (nh, spend, next, end) -- and **the incoming argument slot [esp+0x18]
// is REUSED as the fifth working value, the cursor**, which is why `dmg` is reassigned mid-function. The
// same shape FixCar uses; a fresh local would add 4 frame bytes the OG does not have.
//
// `spend` is initialised to 0.0f BEFORE the split test and re-assigned to `dmg` on the else path -- that is
// the OG's own hoist (`mov [esp+8],0` at 0x0044482e sits above the compare, and 0x00444934 restores it),
// not a tidy-up of mine.
//
// The step clamp is store-then-branch ON THE FPU STACK with no memory temp: `fld cursor; fsub end; fcom
// [+0x2c0]` keeps the difference in st(0) and only the losing arm replaces it. Same idiom as FixCar.
// mgr+0x70 is the attached-brick COUNT (AttatchBrickToCar increments it) and is an INT -- note `fild`.
void cLegoCar::DamageCar(float dmg)
{
    if (chassisHp <= g_zero52f2f0)
        return;
    if (f_2a8 != g_zero52f2f0)
        return;

    float spend = 0.0f;
    float nh = chassisHp - dmg;

    if (chassisHp >= f_2b8) {
        // Damage deep enough to eat past the last brick: clamp, and remember the overflow for the chassis.
        if (nh < f_2b8) {
            spend = f_2b8 - nh;
            nh = f_2b8;
        }

        dmg = chassisHp - f_2b8;                                 // the cursor, in the ARG slot
        float end  = nh - f_2b8;
        float next = (float)(brickManager->m_attachedCount - 1) * f_2c0;

        while (dmg != end) {
            float step = dmg - end;
            if (step > f_2c0)
                step = f_2c0;
            dmg = dmg - step;
            if (dmg <= next) {
                brickManager->DetatchNextBrick(5.0f);
                next = next - f_2c0;
            }
        }

        chassisHp = nh;
    } else {
        spend = dmg;
    }

    if (spend != g_zero52f2f0)
        ApplyChassisDamage(spend);
}

// cLegoCar::ZeroKineticEnergy()  (OG 0x004449a0, 0x34; PS2 ZeroKineticEnergy__8cLegoCarFv 0x00286ed0, 0x64)
// -- kill all motion: run the base cCar version, then zero each of four sub-objects' physics, then clear
// the counter at +0x19c.
//
// THE TWIN NAMED BOTH UNKNOWNS AT ONCE. Decompiling PS2 0x00286ed0 gives `ZeroKineticEnergy__4cCarFv()` as
// its first call, which resolves **0x004c80d0 = cCar::ZeroKineticEnergy()** -- an address that had no row
// and appeared nowhere in the tree. LR2.MAP then corroborates it (`ZeroKineticEnergy__4cCarFv`, Car.cpp,
// PS2 0x00221250). It is declared NON-VIRTUAL in Car.h because Car.h's own reasoning already places it on
// the cMobilePhysics SECONDARY vtable; the PC reaches it here as an explicitly qualified base call, which
// is a direct call and not a vcall.
//
// SIZE 0x34 RE-DERIVED: bare `ret` at 0x004449d3, then 12 bytes of 90 to RequestKillMotion at 0x004449e0.
//
// THE +0x168 / +0x1c0 "DISCREPANCY" IS RESOLVED (U-1, 30.11.2026): this is an override of the
// cMobilePhysics secondary-only virtual slot 19, so `this` arrives as the +0x58 subobject and every member
// displacement is 0x58 lower -- wheels (+0x1c0) is emitted as [ebx+0x168] and f_1f4 as [ebx+0x19c]. The
// PS2 twin's +0x1c0 was the same array all along. The wheel call is a real vcall of slot 19 through each
// wheel's own +0x58 subobject (`lea ecx,[eax+0x58]` / `mov edx,[eax+0x58]`).
void cLegoCar::ZeroKineticEnergy()
{
    cCar::ZeroKineticEnergy();

    cLegoWheel **pp = wheels;
    int n = 4;
    do {
        (*pp)->ZeroKineticEnergy();
        pp++;
        n--;
    } while (n != 0);

    f_1f4 = 0;
}

// cLegoCar::PinkEffectRepair()  (OG 0x00444960, 0x3e; PS2 PinkEffectRepair__8cLegoCarFv 0x00286e70, 0x54)
// -- the cheat/pickup repair: if the chassis is currently ABOVE the brick split point, take the surplus off
// with DamageCar and immediately hand the same amount back through FixCar, which re-attaches bricks as it
// spends. Net health is unchanged; what it buys is FixCar's staggered re-attachment animation.
//
// NAME PINNED BY LINK ORDER, three ways: PS2 has DamageCar 0x00286ce0 (0x190) immediately followed by
// PinkEffectRepair 0x00286e70, and the PC has DamageCar 0x004447f0 (0x170) immediately followed by this at
// 0x00444960 -- adjacent with NO padding in either binary. `Fv` matches the bare `ret`. And the body calls
// exactly DamageCar and FixCar, which is what a repair effect would do.
//
// SIZE 0x3e RE-DERIVED: bare `ret` at 0x0044499d, then 2 bytes of 90 to ZeroKineticEnergy at 0x004449a0.
//
// `push ecx` is the whole prologue, so there is exactly ONE 4-byte local -- the delta. `push edi` sits
// INSIDE the guarded block (0x00444983), a lazily-saved callee register on the taken path only, the same
// shape DisableCar uses for ebx/ebp.
//
// **THE DamageCar CALL DOES NOT RELOAD ecx** -- it is still `this` from the prologue, so the OG pushes the
// argument and calls straight through. FixCar, one instruction later, DOES reload it. Transcribed as two
// ordinary member calls; MSVC reproduces both.
void cLegoCar::PinkEffectRepair()
{
    if (chassisHp >= f_2b8) {
        float d = chassisHp - f_2b8;
        DamageCar(d);
        FixCar(d);
    }
}

// The sound engine's floor for wheel speed: below 12 units/s the engine note does not drop further.
#include "PoolConstants.h"   // gMinSndWheelSpeed @0x00530928 (= 12.0f, verified 0x41400000)

// The TU's own absolute-value helper: clears the float's sign bit in place rather than calling fabs().
// Taking the argument BY VALUE is what forces the OG's fld/fstp round trip through a stack slot before
// the integer read -- see SndCalcBestWheelSpeed.
static inline float CarFAbs(float f)
{
    *(int *)&f &= 0x7fffffff;
    return f;
}


// cLegoCar::SndCalcBestWheelSpeed()  (OG 0x00444280, 0x8d; PS2 SndCalcBestWheelSpeed__8cLegoCarFv 0x2864e0)
// -- twin of SndCalcBestWheelSlip below, one entry earlier in the TU: when the car is on the ground
// (+0x204 == 0) the sound's wheel-speed level (+0x25c) is the max |speed| (+0x260) over the FOUR wheels
// (ptr array @+0x1c0), each clamped up to 12.0 first; otherwise 0. Note the two comparisons are written in
// OPPOSITE directions (`s < min` then `best < s`), matching the OG -- the slip twin uses `slip > best`.
// The absolute value is NOT fabs(): the OG masks the sign bit through memory
// (fstp/mov/and 0x7fffffff/mov/fld), i.e. the source type-puns the float and clears bit 31. Writing
// fabs() emits the single `fabs` instruction and cannot match.
void cLegoCar::SndCalcBestWheelSpeed()
{
    if (i_204 != 0) {
        bestSpeed = 0.0f;
        return;
    }
    cLegoWheel **p = wheels;
    int   i    = 4;
    float best = g_zero52f2f0;
    do {
        float s = CarFAbs((*p)->m_f260);
        if (s < gMinSndWheelSpeed)
            s = gMinSndWheelSpeed;
        if (best < s)
            best = s;
        p++;
        i--;
    } while (i != 0);
    bestSpeed = best;
}

// cLegoCar::SndCalcBestWheelSlip()  (OG 0x00444310, 0x53; PS2 SndCalcBestWheelSlip__8cLegoCarFv 0x286560) --
// when the car is on the ground (+0x204 == 0), the sound's wheel-slip level (+0x260) is the max slip (+0x284)
// of the two wheels (ptr array @+0x1c8), floored at 0; otherwise 0.
void cLegoCar::SndCalcBestWheelSlip()
{
    if (i_204 != 0) {
        bestSlip = 0.0f;
        return;
    }
    cLegoWheel **p = &wheels[2];   // the two back wheels
    int   i    = 2;
    float best = g_zero52f2f0;
    do {
        float slip = (*p)->m_f284;
        if (slip > best)
            best = slip;
        p++;
        i--;
    } while (i != 0);
    bestSlip = best;
}

// cLegoCar::GetSurfaceGrip()  (OG 0x00444d70, 0x3e; PS2 GetSurfaceGrip__8cLegoCarFv 0x287460) -- surface grip
// = (1.0 - surface->friction(*(+0x1bc)+0x110)) * traction(**(+0x1d4)) + wheelLoad(+0x21c)*0.5, capped at 1.2.
float cLegoCar::GetSurfaceGrip()
{
    int    surfacePtr  = *(int *)((char *)this + 0x1bc);
    float *tractionPtr = *(float **)((char *)this + 0x1d4);
    float g = (1.0f - *(float *)(surfacePtr + 0x110)) * *tractionPtr
            + *(float *)((char *)this + 0x21c) * 0.5f;
    if (g > 1.2f)
        g = 1.2f;
    return g;
}

// cLegoCar::GetObjectSize()  (OG 0x00440950; PS2 cLegoCar::GetObjectSize) -- the object size.
int cLegoCar::GetObjectSize()
{
    return 0x2d0;
}

// cCarShellManager::FatalIfInitialised() const  (OG 0x004451e0, 0x26 bytes; PS2 0x00287b30)
// Assert the shell manager has been shut down: if ANY of the four owned pointers is still live, abort
// with Fatal(). Field order is the OG's test order (+0x4, +0x0, +0x14, +0xc) = PS2 [1],[0],[5],[3].
// auto_inline(off) keeps FatalIfInitialised out-of-line so the dtor below emits a real (tail) CALL
// rather than inlining the four tests -- the documented VC6 lever (no __declspec(noinline) in MSVC6).
// cCarShellManager::cCarShellManager()  (OG 0x004451b0, 0x19 bytes; PS2 0x00287aa0)
// Trivial ctor: zero the seven owned fields. NOT the cObject eObjType-byval floor -- this class is a plain
// aggregate with no base ctor call. `this` copied to a reg first, one xor'd zero reused for every store.
cCarShellManager::cCarShellManager()
{
    m_numObjects = 0;
    m_objects    = 0;
    m_carCollObj = 0;
    m_carShell   = 0;
    m_shellObj   = 0;
    m_shell      = 0;
    *(int *)&m_shellSize = 0;     // integer zero store (`mov [esi+0x30],eax` with the shared xor'd eax)
}

#pragma auto_inline(off)
void cCarShellManager::FatalIfInitialised() const
{
    if (m_objects != 0 || m_numObjects != 0 || m_shell != 0 || m_carShell != 0)
        Fatal("cCarShellManager Is Not Shutdown.");
}

// cCarShellManager::FatalIfShutdown() const  (OG 0x00445210, 0x26 bytes)  [name ATTESTED t232]
// The mirror of FatalIfInitialised: abort if the manager holds NO live pointers at all. PS2 inlines this
// exact test into cCarShellManager::ShutDownObject 0x00287d50 (p[1]==0 && p[0]==0 && p[5]==0 && p[3]==0
// -> Fatal), so it has no ADDRESSED oracle entry -- but the ADDRESS-LESS symbol list names it
// `FatalIfShutdown__16cCarShellManagerCFv` against Lego Car.cpp. The previous note reasoned from the
// inlining straight to "no PS2 symbol to name it by"; that is the error -- inlining removes the ADDRESS.
void cCarShellManager::FatalIfShutdown() const
{
    if (m_objects == 0 && m_numObjects == 0 && m_shell == 0 && m_carShell == 0)
        Fatal("cCarShellManager Is Not Initialised.");
}

// cCarShellManager::ShutDownObject()  (OG 0x004453f0, 0x51 bytes; PS2 0x00287d50)
// Tear the shell down: assert it IS initialised, hand the collision shell + object back to the collision
// system, free the brick array, detach the shell from the collision object, then null all six fields.
// Field order below is the OG's STORE order (+0x14, +0x4, +0x0, +0x8, +0xc, +0x10) -- MSVC keeps the two
// `lea`d pointers (edi=+0x14, ebx=+0x10) live across the calls, so the stores bracket the pops.
void cCarShellManager::ShutDownObject()
{
    FatalIfShutdown();
    cCollisionSystem::FreeMemory(m_shell);
    DeleteBricks();
    cCollisionSystem::Delete(m_shellObj);
    // ChangeShell is a dead-`this` MEMBER invoked on the singleton -> `mov ecx,[pCollisionSystem]`.
    // pCollisionSystem is typed ciCollisionSystem*; `this` is unused by the callee, so the cast records
    // the call shape without asserting the singleton's exact type.
    ((cCollisionSystem *)pCollisionSystem)->ChangeShell(m_carCollObj, m_carShell);
    m_shell      = 0;
    m_objects    = 0;
    m_numObjects = 0;
    m_carCollObj = 0;
    m_carShell   = 0;
    m_shellObj   = 0;
}

// cCarShellManager::DetachBrick(int)  (OG 0x00445450, 0x51 bytes; PS2 0x00287df0)
// Drop the brick at `idx`: bounds-assert, null the slot in the brick array (+0x4), regenerate the
// collision shell's bounding box from the surviving bricks, then re-fit the shell.
// Bound is inclusive of count+1 (the OG Fatals only when idx > *this + 1), matching the PS2 twin.
void cCarShellManager::DetachBrick(int idx)
{
    if (idx < 0 || idx > m_numObjects + 1)
        Fatal(g_badBrickIndex542ad0);
    m_objects[idx] = 0;
    cCollisionSystem::GenerateBoundingBox(m_shell, m_objects, m_numObjects, &m_boxMin, &m_boxMax);
    SetShellSize();
}

// cCarShellManager::~cCarShellManager()  (OG 0x004451d0, 0x5 bytes; PS2 __dt__ 0x00287ad0)
// The whole dtor is the shutdown assert; MSVC tail-calls it, so the function is a single `jmp`.
// (PS2 folds dtor + deleting-dtor into one flag-taking function; MSVC splits them, and the caller at
// 0x0043f36c does `call ~dtor; push this; call operator delete` explicitly.)
cCarShellManager::~cCarShellManager()
{
    FatalIfInitialised();
}

// cCarShellManager::SetBricks(cLegoCarBrick**, int)  (OG 0x00445240, 0x92 bytes)  [name ATTESTED t232 --
// `SetBricks__16cCarShellManagerFPP13cLegoCarBricki` in the oracle's ADDRESS-LESS symbol list]
// -- allocate the shell's collision-object array and seed it: one slot per brick PLUS a trailing slot for
// the car's own shell (@+0x10), then walk the bricks placing each one's collision object at that brick's
// initial position/orientation and recording it in the array.
//
// NO ORACLE NAME, and the reason is instructive: LR2.MAP lists exactly EIGHT cCarShellManager symbols and
// this is not one of them. PS2 INLINED it into cCarShellManager::InitialiseObject(cLegoCar*) (0x00287b80,
// 0x1cc) -- the same split that already produced FatalIfShutdown and DeleteBricks in
// this file. MSVC outlined it, so a source-level function does exist; only its spelling is unattested.
// Named as the counterpart of DeleteBricks below, which releases the very array this allocates.
// PROVEN OUTLINED, not guessed: references_to gives it exactly ONE caller, 0x0044539a, which lies inside
// 0x004452f0 -- and 0x004452f0 is InitialiseObject (`ret 4` = one arg = cLegoCar*, opens on the
// FatalIfInitialised assert, calls SetShellSize). 0xfd + 0x92 = 0x18f against the twin's 0x1cc.
//
// SIZE 0x92 RE-DERIVED: `ret 0x8` at 0x004452cf, then 14 bytes of 90 to DeleteBricks at 0x004452e0.
// **`ret 0x8` is TWO stack args** -- which is how I know this is NOT InitialiseObject despite sitting in
// InitialiseObject's slot in the link order.
//
// THE MIRROR DID THE WORK: AttachBrick below already establishes this exact idiom -- cCSMMatrix built from
// GetInitOrientation(), then the pCollisionSystem slot-4 PlaceShell with the `1` and `&ori` pushed ACROSS
// the intervening GetInitPosition() call. Written as ONE expression here for the same reason.
// Note the OG re-reads `bricks[i]` three times per iteration rather than hoisting it, so it is spelled out
// three times here; `this` is what gets spilled to a stack slot instead (esi is reused as the counter).
void cCarShellManager::SetBricks(cLegoCarBrick **bricks, int count)
{
    // INERT, MEASURED 17w: spelling every access as `(char *)this + K` instead of through this `b` local
    // changes NOTHING (60.4% / 32.1% / CF 100.0% either way, to the decimal). The OG's extra 4 frame bytes
    // are a spill slot for `this`, and the local is not what decides whether that spill happens.
    char *b = (char *)this;

    *(int *)b = count + 1;
    *(void **)(b + 0x4) = ::operator new((count + 1) * 4);
    // The trailing slot holds the car's own collision object, not a brick's.
    *(void **)(*(char **)(b + 0x4) + count * 4) = *(void **)(b + 0x10);

    for (int i = 0; i < count; i++) {
        cCSMMatrix ori;
        ori = bricks[i]->GetInitOrientation();
        ((cCSMCollisionSys *)pCollisionSystem)->PlaceShell(*(void **)((char *)bricks[i] + 0x60),
                                      bricks[i]->GetInitPosition(), &ori, 1);
        *(void **)(*(char **)(b + 0x4) + i * 4) = *(void **)((char *)bricks[i] + 0x60);
    }
}

// cCarShellManager::DeleteBricks()  (OG 0x004452e0, 0xb bytes; __thiscall) -- hand the brick-pointer array
// (@+0x4) back to the engine allocator with a raw ::operator delete (no dtor, no null-check). PS2 inlines this
// into ShutDownObject, so it has no ADDRESSED oracle entry; the ADDRESS-LESS symbol list still names it
// `DeleteBricks__16cCarShellManagerFv` (Lego Car.cpp) [name ATTESTED t232]. Kept out-of-line (auto_inline
// off) so the ShutDownObject call site emits a real CALL rather than folding it in.
void cCarShellManager::DeleteBricks()
{
    ::operator delete(m_objects);
}
#pragma auto_inline(on)

// cCarShellManager::InitialiseObject(cLegoCar*)  (OG 0x004452f0, 0xfd; PS2 0x00287b80, 0x1cc)
// -- stand the car's collision shell up: assert we are NOT already initialised, seed the shell's local
// bounding box to a fixed -2..+2 x 0..3 x -2..+2 volume, take the car's collision object and its shell,
// register a new collision object for that shell, then hand the car's bricks to SetBricks, fit the
// box to what came back, and cycle the car's own collision object off and on so the new geometry lands.
//
// IDENTITY CONFIRMED FOUR WAYS (tick 17w): it occupies InitialiseObject's slot in a PC link order that
// reproduces the PS2 order exactly; `ret 4` = ONE stack arg = cLegoCar*; it opens on the byte-DONE
// FatalIfInitialised; and it calls SetShellSize, a cCarShellManager member.
//
// SIZE 0xfd RE-DERIVED: `ret 4` at 0x004453ea, three bytes of 90, ShutDownObject at 0x004453f0.
//
// ARGUMENT ORDER TO THE HELPER -- RE-DERIVED, NOT RECALLED. The caller pushes [mgr+0x60] then [mgr+0x64];
// thiscall pushes RIGHT TO LEFT, so the FIRST push is the LAST parameter. Cross-checked against the
// helper's own frame (sub 0x28 + 2 pushes puts arg1 at [esp+0x34] and arg2 at [esp+0x38]; it reads
// [esp+0x38] into the counter and [esp+0x34] into the array base). Therefore **+0x60 is the COUNT and
// +0x64 is the ARRAY** -- the opposite of the note I was carrying.
//
// EVERY CALLEE IS BYTE-DONE, and the spine had already predicted this call site: CollisionSystem.h's
// ChangeShell comment names 0x004453c9 -- an address inside this very function -- as one of its two PC
// callers. Add / DisableCollisions / EnableCollisions / GenerateBoundingBox are STATIC (the OG sets no
// receiver); ChangeShell is the dead-`this` member invoked on the singleton, hence `mov ecx,[0x00679e34]`
// right before it. That asymmetry is visible in the bytes and the header agrees independently.
//
// THE THREE SCRATCH SLOTS: `sub esp,0xc` is exactly three 4-byte temporaries, written and read back for
// each vector component in turn (the constructed-temporary dance), and REUSED for the second vector --
// disjoint lifetimes, one slot each. Three named float locals is the shape that reproduces it.
void cCarShellManager::InitialiseObject(cLegoCar *car)
{
    FatalIfInitialised();

    // ONE Vector TEMPORARY, REUSED. Plain `float x,y,z` locals do NOT work -- VC6 constant-folds them
    // away and emits three direct immediate stores, costing 16 instructions (65 vs the OG's 81, measured).
    // The OG builds a 12-byte temporary and copies it out dword by dword, which is what `sub esp,0xc` is:
    // exactly one Vector, reused for the second because the lifetimes are disjoint.
    m_boxMin = Vector(-2.0f, 0.0f, -2.0f);
    m_boxMax = Vector(2.0f, 3.0f, 2.0f);

    // The car's own collision object (cMobilePhysics base, +0x60), and its model's shell.
    m_carCollObj = car->m_collObj;
    m_carShell   = (cCollisionShell *)car->m_renderObject->m_model->m_collShell;

    m_shellObj = (cCollisionObject *)cCollisionSystem::Add(m_carShell, 0);
    cCollisionSystem::DisableCollisions(m_shellObj);

    {
        cCarBrickManager *mgr = car->brickManager;
        SetBricks(mgr->m_bricks, mgr->m_brickCount);
    }

    cCollisionSystem::GenerateBoundingBox(m_shell, m_objects, m_numObjects, &m_boxMin, &m_boxMax);
    SetShellSize();
    ((cCollisionSystem *)pCollisionSystem)->ChangeShell(m_carCollObj, m_shell);
    cCollisionSystem::DisableCollisions(m_carCollObj);
    cCollisionSystem::EnableCollisions(m_carCollObj);
}

// cCarShellManager::AttachBrick(int, cLegoCarBrick*)  (OG 0x004454b0, 0xaa bytes; PS2 0x00287e70) —
// attach `brick` at shell slot `idx`: bounds-check the index (Fatal "Bad Brick Index."), record the
// brick's collision object (@brick+0x60; PS2 +0x5c, the expected +4 shift) in the shell array @+0x4,
// build a Matrix from the brick's initial orientation, place that shell in the world at the brick's
// initial position, regenerate the shell bounding box, resize the shell, and cycle the car's collision
// object (@+0x8) off and on so the new geometry is picked up. Body-confirmed vs PS2 0x287e70.
//
// NOTE on the argument interleave: the OG pushes `1` and `&ori` BEFORE calling GetInitPosition, which
// makes them look like that call's arguments. They are not — GetInitPosition() takes none. MSVC is
// building the vcall's right-to-left argument list ACROSS the intervening call, so writing the whole
// thing as ONE expression reproduces the interleave.
void cCarShellManager::AttachBrick(int idx, cLegoCarBrick *brick)
{
    char *b = (char *)this;
    if (idx < 0 || *(int *)b + 1 < idx)
        Fatal(g_badBrickIndex542ad0);

    *(void **)(*(char **)(b + 0x4) + idx * 4) = *(void **)((char *)brick + 0x60);

    cCSMMatrix ori;
    ori = brick->GetInitOrientation();

    // Same singleton as the ChangeShell call above (0x00679e34); the cCSMCollisionSys view names its
    // vtable slot 4, and pCollisionSystem is the one canonical global for the address.
    ((cCSMCollisionSys *)pCollisionSystem)->PlaceShell(*(void **)(*(char **)(b + 0x4) + idx * 4),
                                  brick->GetInitPosition(), &ori, 1);

    GenerateBoundingBox(b + 0x14, *(void **)(b + 0x4), *(int *)b, b + 0x18, b + 0x24);
    SetShellSize();
    DisableCollisions_4b9830(*(void **)(b + 0x8));
    EnableCollisions_4b9850(*(void **)(b + 0x8));
}

#include "GenMobile.h"      // cGeneralMobile::UpdatePhysics -- the base this tail-calls
#include "PoolConstants.h"

// cLegoCar::UpdatePhysics()  (OG 0x004431a0, 0x1bf bytes; PS2 UpdatePhysics__8cLegoCarFv @0x284d70)
// -- body-confirmed against the twin's opening block.
//
// The SLEEP CHECK, then hand off to the base. A car goes to sleep only when all three hold: the engine
// input at +0x18c is exactly zero, ALL FOUR wheels report grounded (the top nibble of +0x1b4 is 0xf), and
// its linear speed squared is under 0.15. Sleeping zeroes both velocity triples, both accumulator triples
// and the angular pair, then raises bit 3 of the physics flags -- which is cleared unconditionally on the
// way in, so it re-arms every tick.
//
// NB THE PS2 TWIN IS FAR LARGER: it INLINES the whole rigid-body integration (quaternion advance, inertia
// tensor rebuild, velocity clamps) that the PC reaches by tail-calling cGeneralMobile::UpdatePhysics. Only
// this opening block is shared, so the twin guides the sleep test and nothing after it.
int cLegoCar::UpdatePhysics()
{
    char *t = (char *)this;
    *(unsigned int *)(t + 0x1ac) = *(unsigned int *)(t + 0x1ac) & 0xfffffff7;
    // The OG loads all three velocity components onto the x87 stack BEFORE squaring any of them, then
    // pops three dead values -- the signature of three NAMED locals, not an inline sum of three loads.
    float vz = *(float *)(t + 0x120);
    float vy = *(float *)(t + 0x11c);
    float vx = *(float *)(t + 0x118);
    if (*(float *)(t + 0x18c) == g_zero52f2f0
        && ((unsigned char)*(int *)(t + 0x1b4) & 0xf0) == 0xf0
        && vx * vx + vy * vy + vz * vz < g_pt15_52fa14) {
        // SIX VECTOR ASSIGNMENTS, not eighteen zero stores. The OG builds a zero Vector on the stack
        // (three constant stores) and COPIES it into each triple -- load/store per component -- which is
        // why the block costs ~7 instructions per Vector instead of 3.
        *(Vector *)(t + 0x118) = Vector(0.0f, 0.0f, 0.0f);
        *(Vector *)(t + 0x100) = Vector(0.0f, 0.0f, 0.0f);
        *(Vector *)(t + 0x154) = Vector(0.0f, 0.0f, 0.0f);
        *(Vector *)(t + 0x160) = Vector(0.0f, 0.0f, 0.0f);
        *(Vector *)(t + 0x10c) = Vector(0.0f, 0.0f, 0.0f);
        *(Vector *)(t + 0x124) = Vector(0.0f, 0.0f, 0.0f);
        *(unsigned int *)(t + 0x1ac) = *(unsigned int *)(t + 0x1ac) | 8;
    }
    return ((cGeneralMobile *)this)->UpdatePhysics();
}

// cLegoCar::PreparePhysics() collaborators.
//
// 0x00579118 -- a gravity-DERIVED per-step scale, NOT a timing static (established 2026-08-01 from the
// gravity-setter API at 0x004a5fe0/0x004a6000/0x004a6020: 0x004a5fe0 sets the gravity global 0x005790cc
// from the -9.81f default @0x00535380, and 0x00579118 is then computed as gravity / 331.0f (@0x0053537c)).
// So despite sitting next to cAtomPhysics::PhysicsDeltaMS (0x00579114) / PhysicsFPS (0x00579140), it is
// one of the gravity-API scalars, not one of the five LR2.MAP timing statics. Stays offset-named until its
// exact role (gravity per physics step) is attested against the twin.
float g_physScale579118 = 0.0f;   // 0x00579118  (= gravityMag / 331.0f)
// 0x005790cc -- the gravity magnitude (float). Also declared in include/BonusGames.h; C externs are
// unmangled so both spellings name one symbol, and the type is now unified as float in both (a plain
// float->float copy into cArcticBonusGame::f15c stays a GP-register `mov`, byte-identical to the old
// int-view copy).
float g_gravityMag5790cc = 0.0f;   // 0x005790cc
// g_gameState554450: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
// The manager at 0x005544b4 whose vtable slot 0x74 (slot 29) returns the current gravity scale.
//
// SLOTS CORRECTED 2026-08-13 (tick 18l). This view used to declare GetGravityScale as its ONLY virtual,
// which puts it at slot 0 (+0x00) -- so PreparePhysics emitted `call [edx]` where the OG at 0x0044316b
// has `call dword ptr [EDX + 0x74]`. The comment above was right and the struct was wrong: a real
// wrong-virtual bug, not a cosmetic one. It stayed invisible because 0x00442f20 is REIMPLEMENTED with
// NO golden, so the byte gate never looked at it -- src/car has been passing 48 goldens the whole time.
// The 28 fillers below place GetGravityScale at slot 29 (+0x74) and CollisionCallBack's callee at slot
// 28 (+0x70). [ADDRESS-NAMED -- neither slot has an oracle name.]
//
// The same object is spelled `g_bonusTimerObj5544b4` in src/hud/hud.cpp (+0x64 = a countdown timer) and
// `g_bonusOwner5544b4` in src/bonusgame/BonusGamePickups.cpp (+0xdc = a directory name), so it is really
// the bonus-game manager rather than a "gravity source"; the name here is left alone because renaming a
// symbol shared by three TUs is a user decision.
struct cGravitySource {
    virtual void s0() {} virtual void s1() {} virtual void s2() {} virtual void s3() {}
    virtual void s4() {} virtual void s5() {} virtual void s6() {} virtual void s7() {}
    virtual void s8() {} virtual void s9() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {} virtual void s14() {} virtual void s15() {}
    virtual void s16() {} virtual void s17() {} virtual void s18() {} virtual void s19() {}
    virtual void s20() {} virtual void s21() {} virtual void s22() {} virtual void s23() {}
    virtual void s24() {} virtual void s25() {} virtual void s26() {} virtual void s27() {}
    virtual void  NotifyImpact_70(float impact);   // slot 28 (+0x70)
    virtual float GetGravityScale();               // slot 29 (+0x74)
};
// g_gravitySource5544b4: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// cLegoCar::PreparePhysics()  (OG 0x00442f20, 0x274 bytes; PS2 PreparePhysics__8cLegoCarFv @0x284aa0)
// -- body-confirmed against the twin.
//
// Seed this frame's force/torque accumulators. Three paths:
//  * WHEELS ON GROUND (racer flag bit 2 at +0xd8): average the ground normals of every wheel whose
//    contact slot (+0x2ac) is live -- note the running sum starts at (0,1,0), i.e. biased UP, so a single
//    contact still yields a sensible normal -- Normalise only when more than one wheel contributed, and
//    fall back to the stored normal when none did. The result is written back to the racer and then used
//    to split gravity: `grip` (the racer's +0xfc) is steered along the surface normal and the REMAINDER
//    (1 - grip) is applied straight down. That is what makes a gripping car hug a slope and a sliding one
//    fall.
//  * BONUS-GAME MODE (state 6 with no attachment): plain scaling plus a gravity scale fetched by vcall.
//  * OTHERWISE: hand off to the base cMobilePhysics::StandardPreparePhysics.
int cLegoCar::PreparePhysics()
{
    char *t = (char *)this;
    char *racer = *(char **)(t + 0x1bc);
    *(short *)(racer + 0xf4) = 0;
    *(int *)(racer + 0xe8) = 0x3f800000;
    *(int *)(racer + 0xe4) = 0x3f800000;

    racer = *(char **)(t + 0x1bc);
    if ((*(unsigned char *)(racer + 0xd8) & 4) != 0) {
        float grip = *(float *)(racer + 0xfc);
        char **wheel = (char **)(t + 0x1c0);
        float nx = 0.0f;
        float ny = 1.0f;
        float nz = 0.0f;
        int hits = 0;
        int n = 4;
        do {
            char *w = *wheel;
            if (*(int *)(w + 0x2ac) != 0) {
                nx = nx + *(float *)(w + 0x240);
                hits = hits + 1;
                ny = ny + *(float *)(w + 0x244);
                nz = nz + *(float *)(w + 0x248);
            }
            wheel++;
            n--;
        } while (n != 0);

        if (hits == 0) {
            nx = *(float *)(racer + 0x104);
            ny = *(float *)(racer + 0x108);
            nz = *(float *)(racer + 0x10c);
        } else if (1 < hits) {
            ((Vector *)&nx)->Normalise();
        }

        racer = *(char **)(t + 0x1bc);
        *(float *)(racer + 0x104) = nx;
        *(float *)(racer + 0x108) = ny;
        *(float *)(racer + 0x10c) = nz;

        *(float *)(t + 0x160) = g_physScale579118 * *(float *)(t + 0x10c);
        *(float *)(t + 0x164) = g_physScale579118 * *(float *)(t + 0x110);
        *(float *)(t + 0x168) = g_physScale579118 * *(float *)(t + 0x114);
        *(float *)(t + 0x154) = g_physScale579118 * *(float *)(t + 0x100);
        *(float *)(t + 0x158) = g_physScale579118 * *(float *)(t + 0x104);
        *(float *)(t + 0x15c) = g_physScale579118 * *(float *)(t + 0x108);

        float g = g_gravityMag5790cc * *(float *)(t + 0x178);
        float along = g * grip;
        *(float *)(t + 0x154) = along * nx + *(float *)(t + 0x154);
        *(float *)(t + 0x158) = ny * along + *(float *)(t + 0x158);
        *(float *)(t + 0x15c) = along * nz + *(float *)(t + 0x15c);
        *(float *)(t + 0x158) = (g_one52f2d0 - grip) * g + *(float *)(t + 0x158);
        return 0;
    }

    if (gTheGameManager.m_gameMode == 6 && *(int *)(racer + 0x58) == 0) {
        *(float *)(t + 0x160) = g_physScale579118 * *(float *)(t + 0x10c);
        *(float *)(t + 0x164) = g_physScale579118 * *(float *)(t + 0x110);
        *(float *)(t + 0x168) = g_physScale579118 * *(float *)(t + 0x114);
        *(float *)(t + 0x154) = g_physScale579118 * *(float *)(t + 0x100);
        *(float *)(t + 0x158) = g_physScale579118 * *(float *)(t + 0x104);
        *(float *)(t + 0x15c) = g_physScale579118 * *(float *)(t + 0x108);
        *(float *)(t + 0x158) = ((cGravitySource *)gTheGameManager.m_bonusGameMgr)->GetGravityScale() * *(float *)(t + 0x178)
                              + *(float *)(t + 0x158);
        return 0;
    }

    return ((cMobilePhysics *)this)->StandardPreparePhysics(), 0;
}

// cLegoCar::~cLegoCar() is now defined INLINE in LegoCar.h -- see the comment there. Retail has no
// ??1cLegoCar at all (its ??_G 0x00440960 calls cGeneralMobileFadable::~cGeneralMobileFadable directly),
// and only an INLINE empty body reproduces that shape; an out-of-line one made ??_G call our ??1.

// ---------------------------------------------------------------------------------------------------
// cLegoCar::CollisionCallBack collaborators.
//
// The two parties of a collision are cAtomPhysics bodies (cCollisionInfo::bodyA/bodyB, retyped 30.11.2026):
// slot 0 IsMobile, slot 3 GetSurfacePropsAtPos, slot 5 GetPosition, non-virtual GetSurfaceProps.

// The cLegoRacer that owns this car: primary+0x1bc, i.e. +0x164 from the cMobilePhysics sub-object --
// the same field PreparePhysics reads as `+0x1bc` from the primary. Only one method is reached here.
// [declared-only; masked reloc]
#include "LegoRacer.h"   // cLegoRacer::TriggerShield 0x0044afb0 (plan row 15; the file already includes this at line 2059)
struct sRacerShieldView {
    void TriggerShield(float duration);   // 0x0044afb0 (PS2 cLegoRacer, Lego Racer.cpp)
    // 0x00449750, ALREADY ROWED as cLegoRacer::ProcessNormalRacerCamera(cCamera*, int&, float, float)
    // in src/racer/LegoRacer.cpp -- the parameter types below are READ OFF THAT ROW, not inferred from
    // this call site. It is a direct `call`, no vptr load, with ecx = *(this+0x1bc).
    void ProcessNormalRacerCamera(struct cCamera *cam, int &mode, float pitch, float speed);
};

// A 3-float view used ONLY to reach the dot-product helper at 0x00431ef0 (thiscall, one Vector* stack
// arg, `ret 4`, leaves x*ox + y*oy + z*oz on the x87 stack). DELIBERATELY NOT added to Maths.h's Vector:
// 0x00431ef0 does not sit in the maths.cpp address range that owns Normalise (0x004a4c80), so its owning
// TU -- and with it the claim that this really is Vector::Dot -- is unattested. A TU-local view commits
// to nothing and costs nothing. [ADDRESS-NAMED; declared-only]
struct sVecDot {
    float Dot_431ef0(const sVecDot &other) const;   // 0x00431ef0
};

// The race/session block. ORACLE-ATTESTED as `gpRaceData` (LR2.MAP .sdata 003A16E8, Game Control.cpp);
// the PS2 twin reaches this same block through iGpffff8578, which is what identifies it here. Field +8
// is a mode/state enum tested against 5, 6 and 7.
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)
#include "StoryControl.h"   // sRaceData (RaceData()->m_gameMode)

extern "C" double sqrt(double x);   // CRT; intrinsic under /O2 -- compiles to a bare FSQRT, no call
#pragma intrinsic(sqrt)

// cLegoCar::CollisionCallBack(cCollisionInfo*, cPhysicsCollInfo&)  (OG 0x00444a00, 0x32f;
// PS2 CollisionCallBack__8cLegoCarFP14cCollisionInfoR16cPhysicsCollInfo 0x00286f60, 0x494)
//
// The car's response to one contact. Of the two parties in the record, take whichever is NOT this car's
// own physics object (+0x54, one dword below `this`), then:
//
//  * SOFTEN THE IMPULSE. Every one of the six floats at collInfo+0x14..+0x28 is scaled by
//    clamp(1.0 / phys->+0x30, 0.2, 1.0) -- a heavier car (or one with more of whatever +0x30 measures)
//    absorbs proportionally less.
//  * WEIGHT BY MASS SHARE. If the other party answers its slot-0 predicate, the impulse is further
//    weighted by other->+0x120 / (this->+0x120 + other->+0x120) -- but only when that sum is above 0.1,
//    which is the divide-by-zero guard. Otherwise the weight stays 1.0.
//  * SCORE THE HIT. `impact` = |collision impulse at info+0x30| * that weight.
//  * SHIELD. A racer whose +0x1b4 is not -1, hit above 20.0, triggers its shield for 5 seconds.
//  * Then the record's first party is notified (slot 5) and the other party's surface properties are
//    fetched, unconditionally -- those two happen on every contact.
//  * DAMAGE. Everything after that is gated: skip outside the bonus mode unless the hit was hard, skip
//    in mode 3 entirely, and skip if a damage effect (+0x1d4) is already running. The direction of the
//    hit is then scored against the car's own +0xc0 axis, and either the bonus game is told about it or
//    a damage effect is latched into +0x1d8/+0x1d4/+0x1dc.
//
// THE INCOMING ARGUMENT SLOTS ARE BOTH REUSED AS LOCALS (the 17y/18h lever, paid a third time). The
// frame is `sub esp,0x18` + four pushes = six local dwords, and those six are ALL consumed by the two
// Vectors in the tail. `mag` and `impact` live at [esp+0x30] and [esp+0x2c], which are the caller's arg2
// and arg1 slots -- dead the moment ebx and eax have been loaded from them.
//
// THE GAME-MODE GLOBAL IS READ DIRECTLY, NOT CACHED. It is re-loaded from 0x00554450 after the vcall at
// 0x00444c2d, and re-loaded from the GLOBAL rather than from a stack slot -- so this is CSE across a
// call-free region, not a local. Writing it as a local would add a spill the OG does not have.
void cLegoCar::CollisionCallBack(cCollisionInfo *info, cPhysicsCollInfo &coll)
{
    int   flagged = 0;

    // `[edi-4]` is cObject::m_physics (+0x54) seen from the +0x58 subobject: this car's own body.
    cAtomPhysics *other = info->bodyA;
    if (other == m_physics)
        other = info->bodyB;

    // TWO STATEMENTS, NOT ONE. Written as `1.0f / *(float *)(...)` VC6 loads the CONSTANT first and
    // emits `fld [1.0]; fdiv [eax+0x30]`; the OG has `fld [eax+0x30]; fdivr [1.0]`. Loading the field
    // into the local first puts it in st0 and turns the divide into the reverse form. (Contrast the
    // `1.0f / len` below, where the divisor is a stack slot needing no address register and the OG DOES
    // load the constant first -- so this is not a blanket rule about reciprocals.)
    float s = shellManager->m_shellSize;
    s = 1.0f / s;
    if (s > 1.0f)
        s = 1.0f;
    else if (s < 0.2f)
        s = 0.2f;

    // DECLARED IN THIS ORDER ON PURPOSE. Both of these land in the caller's argument slots (dead once
    // ebx and eax hold them), and VC6 hands those slots out in declaration order: declaring `mag` first
    // put it in arg1's slot at [esp+0x2c] where the OG has arg2's at [esp+0x34/+0x30].
    float impact;
    float mag = 1.0f;
    coll.v14.x *= s;
    coll.v14.y *= s;
    coll.v14.z *= s;
    coll.v20.x *= s;
    coll.v20.y *= s;
    coll.v20.z *= s;

    if (other->IsMobile(0)) {
        // THE OG BUILDS A STACK TEMP FOR other->+0x120 AND WE DO NOT, AND THAT IS THE WHOLE RESIDUAL.
        // It copies the field's bits through a GP register BEFORE any FP work -- `mov eax,[esi+0x120];
        // fld [edi+0x120]; mov [esp+0x2c],eax; fadd [esp+0x2c]` -- and the divide reads that same slot.
        // Ours emits `fld [edi+0x120]; fadd [esi+0x120]` and re-reads `[esi+0x120]` for the divide, so
        // it allocates ONE argument-area slot where the OG allocates TWO, and every later reference to
        // `mag` sits four bytes low for the rest of the body.
        //
        // FOUR SOURCE SHAPES MEASURED (18l/18m), none reproduces it:
        //   `float ow = *(float *)(other+0x120);`   -> x87 forwarding (fld; fld st(0); fadd; fxch),
        //                                              plus an extra jmp/fstp st(0) at the join
        //   the read spelled out TWICE (below)      -> VC6 does not CSE it; no temp at all.  85.1%
        //   `int owBits = ...; *(float *)&owBits`   -> a REAL frame local: sub esp,0x1c.       72.9%
        //   `float ow; *(int *)&ow = ...;`          -> identical, 242 insns, same frame.        72.9%
        // The last two are the informative pair: taking the address of a local forces it into the
        // sub-esp frame, so the OG's slot is a COMPILER-MANAGED temp in the argument overflow area,
        // NOT a source-level variable. No source spelling of a named variable can land there; the next
        // attempt has to make VC6 *want* a second temp, not declare one.
        // The other body is mobile here, so it is a cMobilePhysics (retail: cMobilePhysics : cAtomPhysics,
        // not yet modelled as inheritance -- hence the cast).
        float sum = m_mass + ((cMobilePhysics *)other)->m_mass;
        if (sum > 0.1f)
            mag = ((cMobilePhysics *)other)->m_mass / sum;
    }

    impact = (float)sqrt(((sVecDot *)&info->impulse)->Dot_431ef0(*(sVecDot *)&info->impulse)) * mag;

    if (((cLegoRacer *)racer)->m_shieldTexture != -1 &&
        other->IsMobile(0) &&
        impact > 20.0f)
        ((cLegoRacer *)racer)->TriggerShield(5.0f);

    info->bodyA->GetPosition();     // slot 5; result unused -- retail makes the call anyway
    other->GetSurfaceProps();

    if (gTheGameManager.m_gameMode != 6 && impact < 20.0f)
        return;
    if (gTheGameManager.m_gameMode == 3)
        return;
    if (f_22c != 0.0f)
        return;

    // ebx is advanced IN PLACE (`add ebx,0xc`), so the record base is dead from here on: everything
    // below uses only the vector at info+0x0c.
    const Vector *n = (const Vector *)&info->cx;
    Vector nrm = m_vel;
    Vector dir = *n;

    // TWO NAMED COMPONENTS, ONE STREAMED -- the CinematicOperator::SetZoom shape (that TU's byte-matched
    // `(float)sqrt(dz*dz + dy*dy + dx*dx)` over three named deltas). The OG preloads z and y as x87
    // values, squares them with `fld st(0)` / `fmul st,st(1)` / `fld st(2)` / `fmul st,st(3)`, and only
    // then streams x from memory twice -- and the two preloaded copies are left dangling and popped by
    // `fstp st(2)` / `fstp st(0)` after the FSQRT. Three plain member reads compile to three independent
    // fld/fmul pairs instead, in an order VC6 picks for itself. Loads run in reverse of expression order.
    float ny = nrm.y;
    float nz = nrm.z;
    float len = (float)sqrt(ny * ny + nz * nz + nrm.x * nrm.x);
    if (len < 0.001f)
        return;

    dir.Normalise();

    float inv = 1.0f / len;
    nrm.x *= inv;
    nrm.y *= inv;
    nrm.z *= inv;
    // The z term comes FIRST because `nrm.z *= inv` leaves its value live in st0 and VC6 consumes it
    // rather than storing it back -- the store is dead-eliminated, and the leftover copy is what the
    // bare `fstp st(0)` after the last FMUL discards.
    float r = (dir.z * nrm.z + dir.y * nrm.y + dir.x * nrm.x) * impact * -1.0f;

    if (!other->IsMobile(0)) {
        if (r < 20.0f)
            return;
        impact = r;
    } else {
        if (gTheGameManager.m_gameMode != 6 && impact < 30.0f)
            return;
        flagged = 1;
    }

    if (gTheGameManager.m_gameMode == 6 && ((cLegoRacer *)racer)->m_racerControl == 1) {
        if (flagged)
            other->m_owner->ProcessMessage(LRMSG_HitRacer, 0);
        else
            ((cGravitySource *)gTheGameManager.m_bonusGameMgr)->NotifyImpact_70(impact);
    } else if (gTheGameManager.m_gameMode != 6) {
        // The `else if` is not cosmetic: it is what produces the redundant `cmp ecx,6; jz <return>` at
        // 0x00444cbf that the mode==6 / +0x68!=1 path falls into, while the mode!=6 entry jumps straight
        // past it. A plain `else` would drop that test.
        int st = RaceData()->m_gameMode;
        if (st == 5)
            return;
        float v = 1.0f / 20.0f * impact;
        if (st == 6 || st == 7)
            v = v * (1.0f - f_220 * 0.9f);
        f_230 = v;
        f_22c = 0.2f;
        v_234 = *n;
    }
}

// (The former `sCollisionEffectRequest` view is sPhysicalSurfaceProps -- MobilePhysics.h, 30.11.2026.)

// cLegoCar::CollisionEffectCallBack(cCollisionInfo*)  (OG 0x00445990, 0xe4;
// PS2 CollisionEffectCallBack__8cLegoCarFP14cCollisionInfo 0x002883e0)
//
// The cosmetic half of a collision, and a direct sibling of CollisionCallBack 0x00444a00: same family,
// same `this` = primary+0x58, same "take whichever party is not me" opening, same slot-0 predicate, same
// +0x120 mass share. It scores the impact along the contact normal and accumulates two running totals
// (+0x270 raw, +0x26c mass-weighted), then asks the other party to produce the effect.
//
// **THE PARTIES ARE READ +0x2c FIRST, +0x28 AS THE FALLBACK -- the OPPOSITE of CollisionCallBack.**
// Both orders are in the retail bytes; neither is a typo, and carrying one across would silently swap
// which object gets the effect.
//
// U-1 (30.11.2026): this is cMobilePhysics SLOT 4 (cLegoCar's secondary vtable 0x005315b4 +0x10 =
// 0x00445990), so `this` is the +0x58 subobject -- `[esi-4]` is m_physics, and the running totals are
// f_2c4/f_2c8 (+0x2c4/+0x2c8), the surface id i_2cc. The 20-byte stack block is sPhysicalSurfaceProps, the
// OUT argument of cAtomPhysics::GetSurfacePropsAtPos (slot 3), seeded by its inline ctor -- the ctor is
// what keeps retail's read-modify-write on the bitfield word (plain assignments fold to one immediate).
// The masses are both LOCALS (97.1% vs 94.2%). RESIDUAL 97.1%, all five backends: retail pushes the
// IsMobile(0) argument before `mov ecx,edi`, ours after -- a 2-instruction scheduling swap.
// Dot product as an INLINE helper taking both Vectors by reference: that is what makes VC6 load the
// normal first (`fld [eax+0x14]; fmul [eax+0x38]`) as retail does; the same expression written inline
// loads the impulse first (87.0% vs 94.2%, measured 30.11.2026). [helper name repo-local]
static inline float CecDot(const Vector &a, const Vector &b) { return a.z * b.z + a.y * b.y + a.x * b.x; }

void cLegoCar::CollisionEffectCallBack(cCollisionInfo *info)
{
    cAtomPhysics *other = info->bodyB;
    if (other == m_physics)
        other = info->bodyA;

    // z, y, x -- the OG computes +0x14 * +0x38 first and folds the +0x0c term in last (the contact normal
    // at +0x0c dotted with the impulse at +0x30). The leading minus is a literal `fchs`.
    float d = -CecDot(*(const Vector *)&info->cx, info->impulse);

    f_2c8 = d + f_2c8;

    // other's mass IS A LOCAL HERE (the 17y lever): the OG loads it ONCE and reuses it on the x87 stack.
    float w;
    if (other->IsMobile(0)) {
        float om = ((cMobilePhysics *)other)->m_mass;
        float mm = m_mass;
        w = om / (mm + om) * d;
    } else
        w = d;

    f_2c4 = w + f_2c4;

    sPhysicalSurfaceProps props;   // inline ctor seeds {1.0f, 0, 0, 0,0,0,0, 0, bits 0/1/0}

    other->GetSurfacePropsAtPos(props, m_pos, 1.0f);

    if (props.m_surfaceId > 0)
        i_2cc = props.m_surfaceId;
}

// A cMaterial is only FORWARD-DECLARED in Renderer.h, so this names the one field ManageTextureAnimation
// touches: the material's NAME at +0x4c, compared against a literal. Deliberately a TU-local view rather
// than a definition in Renderer.h -- the rest of the 0x4c-byte prefix is unverified and a view commits to
// nothing. [ADDRESS-NAMED]
struct sMaterialName { char _pad[0x4c]; char name[1]; };

// cLegoCar::ManageTextureAnimation(int, cRenderObject*)  (OG 0x00445a80, 0x11d;
// PS2 ManageTextureAnimation__8cLegoCarFiP13cRenderObject 0x00288550, 320 bytes)
//
// The tank-track texture hookup. Walk the render object's material groups looking for one named
// "TRACKS"; on the first hit, either register the object with the game manager's tank-track animator or
// unregister it, and return. `on` selects which.
//
// TWO NESTED WALKS: the outer runs over obj->+0x8's entries (count at +0x20, list at +0xc, STRIDE 0x14);
// the inner over each entry's own count at +0x8 and list at +0x10 (STRIDE 0x3c). Each inner element's
// SHORT at +0x4 is a material index, resolved through gpRenderer->GetMaterial(id) -- already byte-matched
// at 0x004c06d0 -- and it is the returned material's +0x4c name that is compared.
//
// THE SECOND ARGUMENT IS THE cMobilePhysics SUB-OBJECT AT +0x58, and it is worth recording why that is
// certain rather than assumed. The OG builds it as `mov eax,[esp+0x1c]; test eax,eax; jz L; add eax,0x58;
// jmp M; L: xor eax,eax` -- MSVC's null-guarded upcast to a base sub-object at +0x58 -- and the ORACLE
// independently declares that parameter as `cMobilePhysics*`. The collision-callback family reaches the
// same offset from the other side (its `this` IS primary+0x58). Two unrelated lines of evidence, one
// answer.
//
// The literal is copied into the frame as dword + word + byte, which is simply how MSVC copies a 7-byte
// string literal; the comparison that follows is an INLINED strcmp, not a call.
void cLegoCar::ManageTextureAnimation(int on, cRenderObject *obj)
{
    char *self = (char *)this;
    char *grp  = *(char **)((char *)obj + 0x8);
    int   count = *(int *)(grp + 0x20);
    int   i = 0;
    // A char[7] INITIALIZER, not seven element assignments. MSVC copies a 7-byte string literal as
    // dword + word + byte straight out of .rdata (`mov eax,[0x542ae4]` / `mov ax,[0x542ae8]` /
    // `mov al,[0x542aea]`), which is exactly what the OG does and what made 18n misread this as a
    // "descriptor". Assigning the characters one at a time gives seven byte stores instead.
    char  want[7] = "TRACKS";

    if (count <= 0)
        return;

    do {
        char *entry = *(char **)(grp + 0xc) + i * 0x14;
        int   n     = *(int *)(entry + 0x8);
        char *elem  = *(char **)(entry + 0x10);

        while (n > 0) {
            sMaterialName *m = (sMaterialName *)gpRenderer->GetMaterial(*(short *)(elem + 0x4));
            if (m != 0 && strcmp(m->name, want) == 0) {
                if (on == 1) {
                    // The null-guarded upcast: transcribed as a conditional rather than written as
                    // `(cMobilePhysics *)this`, because a cast of `this` is known non-null and MSVC
                    // would drop the guard the OG actually emits.
                    gTheGameManager.AddToTankTrackAnimator(
                        obj,
                        (cMobilePhysics *)(self ? self + 0x58 : 0),
                        *(short *)(elem + 0x20));
                } else {
                    gTheGameManager.RemoveFromTankTrackAnimator(obj);
                }
                return;
            }
            n--;
            elem += 0x3c;
        }

        i++;
    } while (i < count);
}

// The force-feedback device hanging off the racer at +0x1f0. SetFeedback is its only caller here and
// reaches five slots; everything between them is a placeholder. [ADDRESS-NAMED -- no oracle names.]
struct sFeedbackDevice {
    virtual void s0() {}  virtual void s1() {}  virtual void s2() {}  virtual void s3() {}
    virtual void s4() {}  virtual void s5() {}  virtual void s6() {}  virtual void s7() {}
    virtual void s8() {}  virtual void s9() {}  virtual void s10() {}
    virtual void SetA_2c(float v);            // slot 11 (+0x2c)
    virtual void SetB_30(float v);            // slot 12 (+0x30)
    virtual void SetC_34(float v);            // slot 13 (+0x34)
    virtual void Start_38(float a, float b);  // slot 14 (+0x38)
    virtual void s15() {} virtual void s16() {} virtual void s17() {} virtual void s18() {}
    virtual void s19() {} virtual void s20() {}
    virtual void Stop_54();                   // slot 21 (+0x54)
};

// The global tick counter. ONE writer, 0x004e6823 in the DirectInput update path, which reads it,
// INCREMENTS it and stores it back -- that is what settles it as a counter rather than the bitmask its
// `test byte [..],3` read sites suggest. SetFeedback uses it three ways: as a phase gate (act only every
// fourth tick), as an elapsed-ticks check against +0x290, and as the value stamped back into +0x290.
// [ADDRESS-NAMED; PENDING USER DECISION]
extern int g_tick549bb8;   // 0x00549bb8

// cLegoCar::SetFeedback(float)  (OG 0x00445640, 0x34b; PS2 SetFeedback__8cLegoCarFf 0x00287ff0, 996)
//
// Drive the wheel's force-feedback device for this frame. Three independent things happen, each gated:
//
//  * WHEEL WEIGHT. `sum` counts 0.5f for each of the TWO wheel slots at +0x1c0 whose +0x274 is 1, but
//    only when +0x1dc is set; that weight then scales the racer's two feedback axes at +0xe4/+0xe8.
//  * IMPACT KICK, once every fourth tick. A pending impact magnitude at +0x2c4 is remapped from [5,50]
//    onto [0,1], its SIGN is chosen by a coin flip off cRandomWrapper's LCG, and the result goes to the
//    device's slot 13. A pending collision sound at +0x2cc is played at most once every four ticks --
//    +0x290 remembers when it last fired. Both pending slots are then cleared.
//  * STEADY RUMBLE. Two more remaps -- `amount/lr` through [1,100]->[1,0], and `fw*amount` through
//    [1,20]->[0,1] -- each clamped and pushed to slots 12 and 11, the second behind its own phase gate.
//
// THE ARGUMENT SLOT IS REUSED AS A LOCAL (the fifth function running to do it): `fst [esp+0x24]` writes
// the second remap straight over the incoming float once it has been consumed.
//
// THE RANDOM DRAW IS TRANSCRIBED, NOT CALLED. cRandomWrapper::GetRandomWrapper() 0x004b99b0 is a real
// call, but the LCG that follows is INLINED by every caller in this codebase (see src/events/
// ScriptActor.cpp): multiply the seed at +0x38 by the multiplier at +0x24, add +0x3c, mask with +0x44
// and OR in +0x40 -- the OR stuffs a float exponent, so the result reads as a float in [1,2) and `- 1.0f`
// maps it to [0,1). Taking the address of `bits` is deliberate: the OG really does spill it to a frame
// slot at [esp+0x1c] and reload it with `fld`, so this is the one place a taken address is correct.
void cLegoCar::SetFeedback(float amount)
{
    char *b     = (char *)this;
    char *racer = *(char **)(b + 0x1bc);
    float *fb   = (float *)(racer + 0xe4);
    float sum   = 0.0f;

    if (*(int *)(b + 0x1dc) == 0) {
        fb = 0;
    } else {
        char **wheel = (char **)(b + 0x1c0);
        int n = 2;
        do {
            char *w = *wheel;
            if (w != 0 && *(int *)(w + 0x274) == 1)
                sum = sum + 0.5f;
            wheel++;
            n--;
        } while (n != 0);
    }

    // Both zeroed by IMMEDIATE store in the OG, so both are floats (18o's discriminator).
    float lr = 0.0f;
    float fw = 0.0f;
    if (fb != 0) {
        lr = sum * fb[1];
        fw = sum * fb[0];
    }

    if ((g_tick549bb8 & 3) == 0) {
        if (*(float *)(b + 0x2c4) > 0.0f) {
            float v = *(float *)(b + 0x2c4);
            sFeedbackDevice *dev = (sFeedbackDevice *)*(char **)(racer + 0x1f0);

            if (dev != 0 && v >= g_five530930) {
                v = (v - g_five530930) * (1.0f / 45.0f);
                if (v > 1.0f)
                    v = 1.0f;

                char *rw = (char *)cRandomWrapper::GetRandomWrapper();
                int   mul = *(int *)(rw + 0x24);
                char *st  = rw + 0x14;
                int   x   = mul * *(int *)st + *(int *)(st + 4);
                *(int *)(st + 0x10) = x;
                int   bits = (x & *(int *)(st + 0xc)) | *(int *)(st + 8);
                if (*(float *)&bits - 1.0f > 0.5f)
                    v = v * -1.0f;

                ((sFeedbackDevice *)*(char **)(racer + 0x1f0))->SetC_34(v);
            }

            if (*(int *)(b + 0x2cc) != 0) {
                // ONE store on both paths -- which is why the OG's `jbe` lands ON the store rather than
                // past it. Written as a local that the guarded branch overwrites.
                int last = *(int *)(b + 0x290);
                if (g_tick549bb8 - last > 3) {
                    gTheGameManager.m_collisionSfxMgr->StartCollSFX(*(int *)(b + 0x2cc),
                                                       (Vector *)(b + 0x78),
                                                       *(float *)(b + 0x2c8));
                    last = g_tick549bb8;
                }
                *(int *)(b + 0x290) = last;
                *(int *)(b + 0x2cc) = 0;
            }
        }
        // Cleared through the zero REGISTER in the OG, not by immediate -- written as int stores.
        *(int *)(b + 0x2c4) = 0;
        *(int *)(b + 0x2c8) = 0;
    }

    char *r2 = *(char **)(b + 0x1bc);
    sFeedbackDevice *d2 = (sFeedbackDevice *)*(char **)(r2 + 0x1f0);
    if (d2 != 0) {
        if (*(float *)(r2 + 0x194) <= 0.0f) {
            d2->Stop_54();
            *(int *)(r2 + 0x1ec) = 0;
        } else if (*(int *)(r2 + 0x1ec) == 0) {
            d2->Start_38(100.0f, 0.5f);
            *(int *)(r2 + 0x1ec) = 1;
        }
    }

    if ((g_tick549bb8 & 3) == 0) {
        char *r3 = *(char **)(b + 0x1bc);
        sFeedbackDevice *d3 = (sFeedbackDevice *)*(char **)(r3 + 0x1f0);
        if (d3 != 0) {
            float k = lr;
            if (k < 0.2f)
                k = 0.2f;
            // THE OG DUPLICATES the `call [edx+0x30]` AND the epilogue into both clamp arms; we emit
            // one of each. MEASURED 2026-08-13 (18t): rewriting this as an early `return` in the upper
            // arm to force two call sites made it WORSE, 82.6% -> 77.2%, with INSERT jumping 4 -> 17 --
            // VC6 duplicated different things in different places. **The OG's tail duplication is not
            // reachable by writing the returns out**, so the plain if/else-if is kept and the negative
            // is recorded here.
            float w = (amount / k - 100.0f) * (-1.0f / 99.0f);
            if (w > 0.5f) {
                w = 0.5f;
            } else if (w < 0.0f) {
                w = 0.0f;
            }
            d3->SetB_30(w);
        }

        if ((g_tick549bb8 & 3) == 0) {
            char *r4 = *(char **)(b + 0x1bc);
            sFeedbackDevice *d4 = (sFeedbackDevice *)*(char **)(r4 + 0x1f0);
            if (d4 != 0) {
                float g = fw;
                if (g < 0.1f)
                    g = 0.1f;
                // Same shape as the block above -- the OG has THREE full epilogues here and we have
                // one. Reverted with it, same measurement.
                amount = (g * amount - 1.0f) * (1.0f / 19.0f);
                if (amount > 1.0f) {
                    amount = 1.0f;
                } else if (amount < 0.0f) {
                    amount = 0.0f;
                }
                d4->SetA_2c(amount);
            }
        }
    }
}

// The cMobilePhysics sub-object at this+0x58, reached here only for slot 6. Its first dword IS the
// vptr -- the OG does `mov eax,[ebx+0x58]` to load it and `lea ecx,[ebx+0x58]` for `this`, which is
// the embedded-sub-object form, not a pointer load. [ADDRESS-NAMED -- the slot has no oracle name.]
struct sCarOrientView {
    virtual void s0() {} virtual void s1() {} virtual void s2() {}
    virtual void s3() {} virtual void s4() {} virtual void s5() {}
    virtual Matrix *GetOrientation_18();   // slot 6 (+0x18)
};

// cLegoCar::SpeedBoost(float)  (OG 0x00443790, 0x97; PS2 SpeedBoost__8cLegoCarFf 0x002856c0, 216)
//
// Push the car along its own forward axis. The scale is 25.0f * amount * this->+0x178, and the
// direction is the THIRD COLUMN of the orientation matrix -- elements [2], [5] and [8] of the nine the
// physics sub-object hands back -- which is added into the accumulator at +0x100..+0x108.
//
// **`Matrix` IS ALREADY `float m[9]` IN Maths.h**, exactly the 36 bytes the OG's `rep movsd` with
// ecx = 9 copies, so the returned matrix is taken BY VALUE into a local rather than modelled with a
// fresh TU-local type. That copy is what the `rep movsd` is; a pointer local would not produce it.
//
// THE SCALE LANDS IN THE INCOMING ARGUMENT'S SLOT (`fstp [esp+0x40]` before the call, read back as
// `[esp+0x38]` after two pops) -- the seventh function in a row to reuse the argument slot as a local,
// and here it happens because `amount` is dead the moment the scale has been computed from it.
// FIELDS (30.11.2026): +0x178 is the physics subobject's m_mass (+0x58 + 0x120) and +0x100..+0x108 its
// m_linMomentum (+0x58 + 0xa8) -- so this is an IMPULSE along the forward axis, scaled by the mass. Slot 6
// of the subobject is cMobilePhysics::GetRotationMat.
void cLegoCar::SpeedBoost(float amount)
{
    // Computed BEFORE the vcall, exactly as the OG does -- `fld [25.0]; fmul <arg>; fmul [ebx+0x178]`
    // left-associated, then straight out to the dead argument slot.
    float s = 25.0f * amount * m_mass;

    Matrix m = *MobilePhysics()->GetRotationMat();

    // THREE NAMED COMPONENTS, NOT THREE SUBSCRIPTS. The OG's frame is `sub esp,0x30` = 48 bytes: the
    // 36-byte matrix at [esp+0x18] PLUS three more dwords, and it copies m[5] and m[8] out to two of
    // them (`fld [esp+0x2c]; fstp [esp+0x10]`, `fld [esp+0x38]; fstp [esp+0x14]`) while keeping m[2]
    // live on the x87 stack. Reading the subscripts inline gives `sub esp,0x24` -- 36 bytes, the matrix
    // alone -- and loses the two slots.
    // MEASURED, BOTH WAYS. The OG's frame is `sub esp,0x30` = 48 bytes: the 36-byte matrix at
    // [esp+0x18] PLUS twelve more, and it spills m[5] and m[8] to two of those dwords
    // (`fld [esp+0x2c]; fstp [esp+0x10]`, `fld [esp+0x38]; fstp [esp+0x14]`) while keeping m[2] live
    // on the x87 stack. Reading the subscripts inline gives `sub esp,0x24` and loses both slots
    // (51.4%); three named floats recover some of it (54.1%, and DELETE 10 -> 7) but VC6 still keeps
    // all three on the x87 stack rather than spilling two. **A `Vector` local -- which is exactly the
    // missing twelve bytes -- was tried and is WORSE (51.4%): VC6 folds it away entirely, because its
    // address is never taken and each member is read once.** The frame gap is the whole residual.
    float dx = m.m[2];
    float dy = m.m[5];
    float dz = m.m[8];

    m_linMomentum.x = dx * s + m_linMomentum.x;
    m_linMomentum.y = dy * s + m_linMomentum.y;
    m_linMomentum.z = dz * s + m_linMomentum.z;
}

// The shared frame timestep. NOT a new declaration: Camera.cpp, hud.cpp, FireWorks.cpp and
// MagnaTrack.cpp all already reach 0x005790d4, and the first two already name it g_timeStep5790d4.
// Spelled the same way here so the tree stays consistent.
extern float g_timeStep5790d4;   // 0x005790d4

// cLegoCar::SpecialCameraControl(cCamera*, int&)  (OG 0x00443c00, 0xc1; PS2 0x00285de0, 204)
//
// Ramp the camera pitch toward a speed-dependent target, then hand the whole thing to the racer's
// normal-camera worker. The target is 5.0 (or 8.0 when bit 2 of the flag byte at +0x214 is set) times
// the speed at +0x244; the current value at +0x240 chases it -- UP at 10.0 per second, DOWN at 3.0 per
// second, so it rises more than three times faster than it falls -- and each arm clamps at the target
// so it never overshoots.
//
// FOUR CONSTANTS, ALL ROUND-TRIPPED: 0x00531590 = 5.0f, 0x00531594 = 8.0f, 0x0052f3e4 = 10.0f,
// 0x0052f440 = 3.0f.
//
// +0x244 IS A FLOAT HERE AND A POINTER IN CollisionCallBack ABOVE, AND BOTH ARE RIGHT: that function is
// a callback on the physics sub-object, so its `this` is primary+0x58 and its +0x244 is really
// primary+0x29c. This one is a cLegoCar method reached through the primary vtable, so +0x244 is
// +0x244. Check WHICH SUB-OBJECT `this` is before calling two offsets a contradiction.
int cLegoCar::SpecialCameraControl(cCamera *cam, int &mode)
{
    // INITIALISE-THEN-OVERWRITE, not a ternary (the 18h lever). The OG loads 5.0 UNCONDITIONALLY and
    // only then tests the bit, discarding it with `fstp st0` on the 8.0 path -- which is what a local
    // seeded above the branch looks like, not what a conditional expression looks like.
    float target = 5.0f;
    if ((unsigned char)flags_214 & 4)
        target = 8.0f;
    target = target * f_244;

    // DECLARED HERE, AFTER THE MULTIPLY, ON PURPOSE. The OG reads +0x244 TWICE: once as `fmul
    // [ecx+0x244]`, which CONSUMES the value on the x87 stack, and again as `mov eax,[ecx+0x244];
    // mov [esp],eax` -- an integer copy into the one-dword frame, which is what a named float local
    // looks like, not what an argument push looks like (that would be a single `push [ecx+0x244]`).
    // Declaring it BEFORE the multiply lets VC6 hoist the copy and then `fmul [esp]` from the slot,
    // which is exactly the one instruction that was wrong on the first compile.
    float speed = f_244;

    if (target > f_240) {
        // `fld dt; fmul 10.0; fadd [+0x240]` -- the product is built first and the member added to it,
        // so the member is the RIGHT operand here.
        f_240 = g_timeStep5790d4 * 10.0f + f_240;
        if (f_240 > target)
            f_240 = target;
    } else if (target < f_240) {
        // Reversed: `fld dt; fmul 3.0; fsubr [+0x240]`. The product is still built first, so writing
        // `member - product` is what makes VC6 pick FSUBR over FSUB.
        f_240 = f_240 - g_timeStep5790d4 * 3.0f;
        if (f_240 < target)
            f_240 = target;
    }

    ((sRacerShieldView *)racer)->ProcessNormalRacerCamera(cam, mode, f_240, speed);
    return 1;
}

// ---------------------------------------------------------------------------------------------------
// cLegoCar::CalcWheeliePosOffset(Vector&, Quaternion&) and its TWO OUTLINED HELPERS
//
// 0x00443930 (0xbf) + 0x00443830 (0x77) + 0x004438b0 (0x7e) = 436 bytes are ONE source function in the
// PS2 build (CalcWheeliePosOffset, 0x002857a0, 476 bytes) and THREE in the PC build. The split is not a
// guess: `references_to` gives each helper EXACTLY ONE call site and both are inside 0x00443930.
// They are written here as real member functions because VC6 has no outliner -- if the original had
// them inlined we could not reproduce the call at all, so the calls themselves are the evidence that
// separate functions existed in the source.
//
// BOTH HELPER NAMES ARE ATTESTED (2026-08-13), not inferred. They were written first as invented names
// because the ADDRESSED oracle (tools/ps2_symbols.json, 6051 entries, all with addresses) has no entry
// for either. LR2.MAP's `.mwcats` section does -- 3570 symbols the addressed oracle lacks:
//     .mwcats_GetBackWheelPos__8cLegoCarFR6Vector      (Lego Car.cpp)
//     .mwcats_GetBackWheelOffset__8cLegoCarFR6Vector   (Lego Car.cpp)
// Both cLegoCar methods taking one `Vector&` -- matching the `ret 4` arity -- and the bodies match the
// names. Renaming changed the mangled names, so both goldens were RE-BLESSED and re-measured: a green
// golden validates CODEGEN, never that the symbol is correctly named.
//
// The two wheels are the object pointers at cLegoCar+0x1c8 and +0x1cc; each carries a cMobilePhysics
// sub-object at ITS OWN +0x58 (the same +0x58 convention as cLegoCar itself) and a Vector at +0xd4.

// 0x00443830, 0x77, `ret 4`. The average of the two wheels' PHYSICS POSITIONS. Note the shape: the
// first wheel is COPIED (three integer dword moves = a Vector assignment), the second ADDED, and the
// halving is a SEPARATE second pass of three `fld/fmul/fstp`. Contrast the sibling below, which fuses
// its add and multiply -- two functions doing the same arithmetic with different statement structure,
// so do not "tidy" either one into the other.
void cLegoCar::GetBackWheelPos(Vector &out)
{
    out = *wheels[2]->MobilePhysics()->GetPosition();

    Vector *q = wheels[3]->MobilePhysics()->GetPosition();
    out.x = q->x + out.x;
    out.y = q->y + out.y;
    out.z = q->z + out.z;

    out.x = out.x * 0.5f;
    out.y = out.y * 0.5f;
    out.z = out.z * 0.5f;
}

// 0x004438b0, 0x7e, `ret 4`. The average of the two wheels' Vector at +0xd4 -- reached by pointer
// ARITHMETIC (`mov eax,[ecx+0x1c8]; add eax,0xd4`), never a second dereference.
// THE `sub esp,0xc` FRAME IS ONE Vector (the 17x/18x lever): the second wheel's three floats are staged
// into a real local, and the add and the halving are FUSED into one statement per component. 0x0052f408
// round-trips as exactly 0.5f.
void cLegoCar::GetBackWheelOffset(Vector &out)
{
    // wheel+0xd4 = the wheel's physics subobject m_relPos (+0x58 + 0x7c): its offset from its parent.
    out = wheels[2]->m_relPos;

    // ONE INSTRUCTION SHORT OF BYTE-IDENTICAL, AND IT IS PURE SCHEDULING. 38 vs 38, and the only diff is
    // WHERE `mov ecx,[ecx+8]` (t.z's copy) lands: the OG interleaves it AFTER the `fmul [0.5]`, we emit
    // it one slot earlier. Every other instruction, including the register choices, is identical.
    // MEASURED: splitting this into `Vector t; t = *(...)` (copy-assign instead of copy-init) is INERT
    // -- still 97.4%, same single swap. Left in the simpler form.
    Vector t = wheels[3]->m_relPos;
    out.x = (t.x + out.x) * 0.5f;
    out.y = (t.y + out.y) * 0.5f;
    out.z = (t.z + out.z) * 0.5f;
}

// cLegoCar::CalcWheeliePosOffset(Vector&, Quaternion&)  (OG 0x00443930, 0xbf; PS2 0x002857a0, 476)
//
// How far the body has been displaced by the wheelie, accumulated into the caller's Vector. Take the
// average wheel offset, rotate it out of the body frame by the caller's quaternion AND by the car's own
// orientation, then subtract it -- and the car's own position -- from the average wheel position.
//
// THE FRAME DECOMPOSES EXACTLY AND THAT FIXES THE DECLARATION ORDER. `sub esp,0x60` = 96 = 12 + 12 + 36
// + 36, and the OG's slots are pos at [esp+0x00], off at [esp+0x0c], mq at [esp+0x18], mo at [esp+0x3c].
// VC6 hands out stack slots in DECLARATION order from the low end, so the four have to be declared
// pos, off, mq, mo -- which is NOT the order they are used in (off is used first, pos last). Declaring
// them at point of use would put `off` at the bottom and shift all four.
//
// ALL FOUR CALLEES WERE ALREADY IN THE TREE -- nothing new was declared for this function:
// Matrix::operator=(const Quaternion&) 0x004a4d30 and Vector::operator*=(const Matrix&) 0x004a4e00 are
// both in Maths.h, and the two helpers above are its own.
void cLegoCar::CalcWheeliePosOffset(Vector &out, Quaternion &q)
{
    Vector pos;
    Vector off;
    Matrix mq;
    Matrix mo;

    GetBackWheelOffset(off);
    mq = q;
    off *= mq;

    // WRITTEN INLINE TWICE, NOT HOISTED INTO A NAMED `ph`. A hoisted pointer is live across three calls,
    // so VC6 spills it -- which both shifted every frame slot by four AND turned the first vptr load
    // into `mov eax,[esi]` where the OG has `mov eax,[edi+0x58]`. Spelling the cast out at each use
    // gives the OG's shape: the vptr comes from `[edi+0x58]` the first time, and VC6 keeps the `lea`
    // result in esi by itself so the second call reads `[esi]`.
    mo = *MobilePhysics()->GetQuaternion();
    off *= mo;

    GetBackWheelPos(pos);
    Vector *p = MobilePhysics()->GetPosition();

    // pos.z is never stored back: VC6 keeps it live on the x87 stack across all three groups below,
    // because the only consumer is the final accumulate. Written as ordinary statements -- the chaining
    // is the compiler's, not something the source has to spell.
    pos.x = pos.x - p->x;
    pos.y = pos.y - p->y;
    pos.z = pos.z - p->z;

    pos.x = pos.x - off.x;
    pos.y = pos.y - off.y;
    pos.z = pos.z - off.z;

    out.x = pos.x + out.x;
    out.y = pos.y + out.y;
    out.z = pos.z + out.z;
}

// ---------------------------------------------------------------------------------------------------
// cRegisterLegoCar::MakeGameObj(int, void*)  (OG 0x00440830, 0x6a bytes)
// Name ATTESTED by LR2.MAP: `MakeGameObj__16cRegisterLegoCarFiPv (func,multidef) found in Lego Car.cpp`.
// Same factory shape as the AISystem.cpp family: engine operator new, then placement-construct. A
// DEAD `this` -- `ret 8` cleans the two stack arguments and ecx is never read.
//
// Before allocating it seeds the caller's init block: a WHOLE-VECTOR assignment at +0x60 (which is what
// the `sub esp,12` temporary is for -- the three constants are built in it and copied out through a
// register) and a single direct float store at +0xf8. The direct store is the tell that +0xf8 is NOT
// part of the vector: VC6 writes it as a plain `mov dword ptr [esi+0xf8],imm32`.
// Constants read from the image: 0x3ee177c7, 0x3eb4b4b4, 0x3f888888, 0x3f000000.
// (placement new is already declared in this TU -- do not redeclare it)
struct cRegisterLegoCar { void *MakeGameObj(int version, void *initData); };

void *cRegisterLegoCar::MakeGameObj(int version, void *initData)
{
    ((sInitLegoCar *)initData)->m_60 = Vector(0.440366954f, 0.352941155f, 1.066666603f);
    ((sInitLegoCar *)initData)->m_f8 = 0.5f;
    cLegoCar *obj = (cLegoCar *)::operator new(0x2d0);
    if (obj != 0)
        return new (obj) cLegoCar((sInitLegoCar *)initData);
    return 0;
}

#include "String24.h"   // String24 + its INLINED operator== -- the whole of ProcessMessage below

// The nine remaining message-name globals. **0x00577030 IS DELIBERATELY ABSENT**: this TU already spells
// it LRMSG_HitRacer (declared above PreventCollisionImpulse), and one global
// gets ONE spelling per TU. Every name here is READ FROM THE IMAGE (tick 41u bound all thirteen).
extern String24 LRMSG_HitAPickup;         // 0x00577078 "HIT A PICKUP"
extern String24 LRMSG_HitAGoldenBrick;    // 0x00577060 "HIT A GOLDEN BRICK"
extern String24 LRMSG_HitABonusVortex;    // 0x00576f50 "HIT A BONUS VORTEX"
extern String24 LRMSG_HitByCorkScrew;     // 0x00576fc8 "HIT BY CORK SCREW"
extern String24 LRMSG_HitBySlizer;        // 0x00577048 "HIT BY SLIZER"
extern String24 LRMSG_HitByBloodhound;    // 0x00576fe0 "HIT BY BLOODHOUND"
extern String24 LRMSG_HitABonusPickup;    // 0x00576f68 "HIT A BONUS PICKUP"
extern String24 LRMSG_HitAnIceSpike;      // 0x00576f98 "HIT AN ICE SPIKE"
extern String24 LRMSG_PitSurfaceContact;  // 0x00576fb0 "PIT SURFACE CONTACT"

// cLegoCar::ProcessMessage(String24&, void*)  (OG 0x004439f0, 0x210, ends `c2 08 00` at 0x00443bfd;
// PS2 ProcessMessage__8cLegoCarFR8String24Pv 0x00285980, 1112 bytes)
//
// Ten arms. Nine of them forward the message straight on to the object at `*(this + 0x1bc)` through
// slot 15 (+0x3c); the tenth turns PIT SURFACE CONTACT into a NotifyPitFix call.
//
// **THE FIRST FOUR ARMS RETURN AND THE LAST SIX DO NOT** -- that split is the source shape. The first
// four are an if / else-if chain with an explicit `return;` in each (four duplicated `ret 8`
// epilogues); the last six each fall through into the next compare, so they are independent `if`
// statements sharing one final epilogue. Written all as one chain, VC6 emits a `ret 8` per arm.
//
// `*(this + 0x1bc)` is RE-FETCHED in every arm, so it is spelled out in every arm rather than hoisted.
// From the fifth arm on the OG holds `param` in ebx and the compares drop the `mov bl` -- allocator
// pressure, not source; every arm is written identically.
//
// The receiver call is the real cObject::ProcessMessage (slot 15, named 30.11.2026); `racer` is cast from
// its still-untyped `void *` member until cLegoRacer is rebased onto cObject.
void cLegoCar::ProcessMessage(String24 &msg, void *param)
{
    if (msg == LRMSG_HitAPickup) {
        ((cObject *)racer)->ProcessMessage(LRMSG_HitAPickup, param);
        return;
    } else if (msg == LRMSG_HitRacer) {
        ((cObject *)racer)->ProcessMessage(LRMSG_HitRacer, param);
        return;
    } else if (msg == LRMSG_HitAGoldenBrick) {
        ((cObject *)racer)->ProcessMessage(LRMSG_HitAGoldenBrick, param);
        return;
    } else if (msg == LRMSG_HitABonusVortex) {
        ((cObject *)racer)->ProcessMessage(LRMSG_HitABonusVortex, param);
        return;
    }

    if (msg == LRMSG_HitByCorkScrew)
        ((cObject *)racer)->ProcessMessage(LRMSG_HitByCorkScrew, param);
    if (msg == LRMSG_HitBySlizer)
        ((cObject *)racer)->ProcessMessage(LRMSG_HitBySlizer, param);
    if (msg == LRMSG_HitByBloodhound)
        ((cObject *)racer)->ProcessMessage(LRMSG_HitByBloodhound, param);
    if (msg == LRMSG_HitABonusPickup)
        ((cObject *)racer)->ProcessMessage(LRMSG_HitABonusPickup, param);
    if (msg == LRMSG_HitAnIceSpike)
        ((cObject *)racer)->ProcessMessage(LRMSG_HitAnIceSpike, param);
    if (msg == LRMSG_PitSurfaceContact)
        this->NotifyPitFix(*(float *)param);
}

// cCarShellManager::SetShellSize 0x00445560 (PS2 0x00287f60), declared-only in LegoCar.h until 42h.
// `sqrt` is already declared + made intrinsic earlier in this TU (line ~1195) -- do NOT re-declare it.
// The shell bounds live behind TWO loads -- *(this+0x14) then +0x10 -- and carry a centre Vector at +0
// and an extent Vector at +0x30. Frame `sub esp,0x1c` = 28 = float + Vector + Vector exactly, which is
// what pins these three locals. Both corners (centre-extent) and (centre+extent) are measured, the
// LARGER squared length wins, and one `fsqrt` stores to +0x30. The register-squaring shape
// (`fld st(0)`/`fmul st,st(1)`/`fld st(2)`/`fmul st,st(3)`/`faddp`/...) is the same idiom already
// byte-matched in src/camera/CinematicOperator.cpp -- copied verbatim, z/y/x order included.
void cCarShellManager::SetShellSize()
{
    char *b = *(char **)(*(char **)((char *)this + 0x14) + 0x10);
    Vector ext = *(Vector *)(b + 0x30);
    Vector v = *(Vector *)b;
    float dx = v.x - ext.x;
    float dy = v.y - ext.y;
    float dz = v.z - ext.z;
    v = *(Vector *)b;
    v.x += ext.x;
    v.y += ext.y;
    v.z += ext.z;
    float minusSq = dz * dz + dy * dy + dx * dx;
    float best = v.z * v.z + v.y * v.y + v.x * v.x;
    if (minusSq > best)
        best = minusSq;
    *(float *)((char *)this + 0x30) = (float)sqrt(best);
}


// ---- MOVED HERE AT t253 from src/racer/LegoRacer.cpp ----
// LR2.MAP attributes these six to the *Lego Car.cpp* compiland, i.e. THIS TU, which already owns 44
// rows of it. They were a contiguous HEAD block in LegoRacer.cpp (0x00444580..0x00445f20, all below
// its first Lego Racer row at 0x004484b0). The cCarMotionSub / cBrickSoundObj views travelled with
// them -- both were used only by these bodies.
// LegoRacer.h is included HERE rather than at the top so nothing above this point is affected:
// GetPosition/GetOrientation are cLegoRacer methods and need the complete type.
#include "LegoRacer.h"   // cLegoRacer -- for GetPosition/GetOrientation below
// cLegoRacer::GetPosition() / GetOrientation() — OG 0x445f10 / 0x445f20 (Lego Car.cpp). Return the address of
// the racer's world position (Vector @+0x14c) / orientation (Quaternion @+0x158). `lea eax,[ecx+off];ret`.
Vector     *cLegoRacer::GetPosition()    { return &m_position; }
Quaternion *cLegoRacer::GetOrientation() { return &m_orientation; }

// (cCarMotionSub view RETIRED 2026-12-02: its slot-19 "KillMotion" is cMobilePhysics::ZeroKineticEnergy,
// reached through cLegoCar's real +0x58 secondary base -- see RequestKillMotion.)

// (cBrickSoundObj -> UNIFIED 30.11.2026 into cSoundEffect: soundObjects[6]/[7], slot 13 = StartSound.)

// cLegoCar — base class of cLegoRacer (Lego Car.cpp TU).
#include "LegoCar.h"   // cLegoCar spine (RepairChassis/RequestKillMotion/PlayAttatch/DetatchBrickSound)

// cLegoCar::PlayAttatchBrickSound() / PlayDetatchBrickSound() — OG 0x4447d0 / 0x4447e0. Tail-forward to the
// attach/detach brick-sound object (ptr @+0x284 / +0x288) via its virtual StartSound() (vtable +0x34).
void cLegoCar::PlayAttatchBrickSound() { soundObjects[6]->StartSound(); }
void cLegoCar::PlayDetatchBrickSound() { soundObjects[7]->StartSound(); }

// cLegoCar::RequestKillMotion(float) — OG 0x4449e0. Store the kill-motion time (cCar::m_killMotionTime @+0x1b0),
// then zero the body's kinetic energy: cMobilePhysics slot 19 (vtable +0x4c), reached through the +0x58
// secondary base (was the cCarMotionSub "KillMotion" view).
void cLegoCar::RequestKillMotion(float when)
{
    m_killMotionTime = when;
    ZeroKineticEnergy();
}
// cLegoCar::RepairChassis(float) — OG 0x444580. Add hp to the chassis-health float @+0x2bc. Write the arg as the
// LEFT operand so VC6 emits `fld [arg]; fadd [field]; fstp [field]` (the OG's operand order).
void cLegoCar::RepairChassis(float hp)
{
    chassisHp = hp + chassisHp;
}// ============================================================================
// cLegoCar::InitialiseObject()  --  OG 0x004409A0, pc_size 0x1b04 (6,916 B, 1,461 instructions,
// ONE `ret` at 0x004424A3, frame 0x1300 taken through the alloca probe 0x0051A060, NO frame
// pointer: EBP = `this` from 0x004409B7 to the epilog, so every local is [esp+disp] (414 sites,
// 287 distinct displacements) and every field access is [ebp+disp] (118 sites).
//   oracle  LR2.MAP:16295  `00281750 000024D4 .text cLegoCar::InitialiseObject() (Lego Car.cpp)`
//   oracle  LR2.MAP:2202   decorated `InitialiseObject__8cLegoCarFv` -> ZERO parameters (`Fv`)
//   PS2 twin 0x00281750 (9,428 B) -- semantics only; PC retail wins every conflict
//   evidence docs/evidence/_audit/evidence-004409a0-InitialiseObject-LegoCar-pkt4-2026-10-17.md
//   layout  docs/evidence/_audit/sinitcarbrickmanager-layout-rec2-2026-10-17.md
//
// STATUS 2026-10-17 (imp4): STRUCTURAL DRAFT. It is landing phase by phase in retail program order
// and each phase below names the OG address range it covers. It is NOT byte-matched and NOT
// blessed; the measured score lives in the status.json row, not in this comment.
//
// WHY THE SIXTEEN GUARDED INITIALISATIONS ARE FUNCTION-LOCAL `static` OBJECTS
// --------------------------------------------------------------------------
// The body carries sixteen guard-checked initialisations on TWO guard bytes (0x0056D528 bits
// 1,2,4,8,10,20,40,80 then a second byte 0x0056E1D0 bits 1,2), each of the shape
//     mov al,[guard] / test al,<bit> / jne skip / or al,<bit> / mov [guard],al /
//     mov ecx,&object / call <ctor> / push offset <stub> / call 0x00519F5E / add esp,4
// and every stub it registers is a 16-byte `c3` + 15 nops (0x00442500..0x00442590, i.e. an EMPTY
// destructor). MEASURED with this toolchain (a /O2 base-backend probe, 2026-10-17) that is EXACTLY
// what MSVC 6 emits for a function-local `static` of a class type that has a user-declared
// destructor: the guard byte is shared per function and takes one bit per static IN DECLARATION
// ORDER; the atexit thunk body is `ret` padded to 16; an inlined constructor's member stores are
// rewritten to ABSOLUTE addresses (which is why the stores to 0x0056E188..0x0056E1C8 are absolute
// and not [ecx+disp]); and `d1 = D("bbb")` compiles to `ctor-into-a-temp / mov ecx,20h / mov
// esi,eax / mov edi,&d1 / rep movsd`, which is the OG's assignment shape verbatim. So the statics
// below must keep this declaration order, and their types must carry a destructor.

// sCarDirName -- [INFERRED] TU-local view of the nine 128-byte directory-name statics this function
// lazily constructs (.bss 0x0056D2F0 / 478 / 530 / 5B0 / 630 / 6D8 / 878 / 8F8 and 0x0056E1D8).
// The CANONICAL type is sDirectoryName (include/FileName.h:40, `char path[128]`, ctors 0x004A2360
// default and 0x004A2320 const char*, both DONE at src/file/FileSupportGeneric.cpp:1080ff).
// WHY A VIEW AND NOT THE CANONICAL CLASS: the OG registers an atexit thunk per static, which needs a
// USER-DECLARED destructor, and include/FileName.h declares none for sDirectoryName. Adding one is a
// spine edit with a measured 41-TU / 31-goldens-dir / 738-golden closure
// (docs/evidence/_audit/header-gate-map-2026-10-16.md) and the standing decision for this header
// family is the view/raw-offset idiom -- so the destructor is added HERE and the disagreement is
// recorded instead of silently patched. TODO(spine): attest whether the real type has a destructor.
struct sCarDirName {
    char path[128];              // +0x00  sizeof 0x80 -- the `mov ecx,20h` copies
    sCarDirName();               // 0x004A2360 (declared-only; == canonical sDirectoryName())
    sCarDirName(const char *s);  // 0x004A2320 (declared-only; == canonical ...(...,const char*))
    ~sCarDirName() {}            // EMPTY on purpose -> the registered atexit thunk is a lone `ret`
};

// ---- POD size handles used to SPELL the OG's struct copies ------------------------------
// Plain int/char arrays, so a copy is a compiler-emit (mov ecx,N / rep movsd) and NOT a ctor call.
// The comment gives the OG's `mov ecx,N` dword count and the address of the copy.
struct sCarD10 { int d[10]; };   //  40 B -- `mov ecx,0Ah` at 0x00440A44
struct sCarD13 { int d[13]; };   //  52 B -- `mov ecx,0Dh` at 0x00440B0D (sInitCObject-shaped record)
struct sCarD14 { int d[14]; };   //  56 B -- `mov ecx,0Eh` at 0x00440B22
struct sCarD6  { char b[24]; };  //  24 B -- `mov ecx,6`   (a String24 copied BY VALUE into a record)
struct sCarD32 { char b[128]; }; // 128 B -- `mov ecx,20h` (an sDirectoryName copied BY VALUE)

// sCarWheelInit -- [INFERRED] the 240-byte wheel-init composite, tiled GAP-FREE by the three source
// copies measured in the listing: 52 B (0x00440B0D) + 56 B (0x00440B22) + 128 B (0x00440B35) = 236,
// and the destination runs [esp+0BA0h]..[esp+0C8Fh] = 0xF0, so 4 bytes of tail pad close it. The
// whole record is then copied into the static (`mov ecx,3Ch` = 60 dwords at 0x00440B4F). Interior
// field identities inside the first 52/56 bytes are TODO.
struct sCarWheelInit {
    sCarD13 init;   // +0x00  52 B   ctl + 24 B name + 24 B owner (include/Object.h:66 layout)
    sCarD14 phys;   // +0x34  56 B
    sCarD32 dir;    // +0x6C 128 B
    int     pad;    // +0xEC
};

// sCarWheelInitPack -- [INFERRED] the guard-bit-0x01 static spanning 0x0056E098..0x0056E1CC: the
// 240-byte sCarWheelInit plus SEVENTEEN dwords at 0x0056E188..0x0056E1C8. The 0x134 extent is
// arithmetic, not a guess -- 0x0056E098 + 0xF0 = 0x0056E188 is the first tail store, 0x0056E1C8 is
// the last, and the very next .bss byte 0x0056E1D0 is this function's SECOND guard byte.
struct sCarWheelInitPack {
    sCarWheelInit wheel;     // +0x000
    int           tail[17];  // +0x0F0  0x0056E188..0x0056E1C8
    sCarWheelInitPack();     // inlined by the OG at 0x004409C3..0x00440BE8 -- see below
    ~sCarWheelInitPack() {}  // EMPTY -- the atexit thunk 0x00442590 is a lone `ret`
};


// The .bss character buffer at 0x00553888 -- ZERO at load time (rec2 section 2; the PS2 counterpart
// is the "" literal at 0x003A14CC). Owner/identity TODO (rec2 section 9 TODO 2: scan the 321 .text
// sites holding imm32 0x00553888 for a write). TODO(link): needs a home TU for build_link.py.
extern char g_buf553888[];

// The .rdata "NoName" default name at 0x0053E178 (bytes 4e 6f 4e 61 6d 65 00 verified in retail).
extern char g_noName53e178[];

// The 128-byte directory-name template at 0x0056D998 that seeds the wheel-init record. One of TEN
// such templates this function touches (pkt4 section 6); identity TODO.
extern sCarD32 g_dirTpl56d998;

// sCarWheelInitPack's constructor -- inlined by the OG across 0x004409C3..0x00440BE8, which is what
// turns its member stores into absolute-address stores (probe-verified idiom, see the note above).
// Program order below IS retail program order. The seed values are read out of the retail bytes:
// 1.0f materialised at [esp+0B8h], 0.5f = 3F000000 at [esp+94h], 0.8f = 3DCCCCCD at [esp+98h].
inline sCarWheelInitPack::sCarWheelInitPack()
{
    int one;                                    // [esp+000000B8h] 0x004409D0
    one = 0x3F800000;                           // 1.0f, materialised once and re-used through EAX

    // [esp+00000030h] / [esp+0000004Ch] -- two 24-byte frame slots the phase-3 String24 temporaries
    // (0x00440F43 / 0x00440F51) occupy later. The OG reads their FIRST DWORD here, before any
    // constructor has written them (0x00440B7B `mov ecx,[esp+30h]`, 0x00440B77
    // `mov edx,[esp+4Ch]`), i.e. an uninitialised read whose value feeds two of the tail dwords.
    // Recorded, not hidden: TODO for what the source actually names there.
    sCarD6 slot30;
    sCarD6 slot48;

    sCarD13 rec;                                // [esp+00000078h] the sInitCObject-shaped record
    rec.d[3] = one;                             // 0x004409DB
    rec.d[0] = 0; rec.d[1] = 0; rec.d[2] = 0;   // 0x004409EB..0x004409F3
    rec.d[4] = 0; rec.d[5] = 0;                 // 0x004409FA..0x00440A11
    rec.d[6] = one;                             // 0x00440A18
    rec.d[7] = 0x3F000000;                      // 0.5f  0x00440A1F
    rec.d[8] = 0x3DCCCCCD;                      // 0.8f  0x00440A2A
    rec.d[9] = 0;                               // 0x00440A35

    sCarD14 phys;                               // [esp+000000FCh] -- only its first 40 bytes get a
    *(sCarD10 *)&phys = *(sCarD10 *)&rec;       // value: 0x00440A44 `mov ecx,0Ah` / rep movsd

    String24 tName(g_noName53e178);             // 0x00440AC6 -> [esp+00000154h]
    *(sCarD6 *)&rec.d[1] = *(sCarD6 *)&tName;   // 0x00440AEB  rec.name  = "NoName"
    String24 tOwner(g_buf553888);               // 0x00440AD9 -> [esp+0000013Ch]
    *(sCarD6 *)&rec.d[7] = *(sCarD6 *)&tOwner;  // 0x00440AFB  rec.owner = "" (the 0x00553888 buffer)

    sCarWheelInit composite;                    // [esp+00000BA0h] .. [esp+00000C8Fh]
    composite.init = rec;                       // 0x00440B0D  `mov ecx,0Dh`
    composite.phys = phys;                      // 0x00440B22  `mov ecx,0Eh`
    *(sCarD32 *)&composite.dir = *(sCarD32 *)&g_dirTpl56d998;  // 0x00440B35  `mov ecx,20h`
    composite.pad = 0;                          // 0x00440B48  the 4-byte tail pad of the 0xF0 record
    wheel = composite;                          // 0x00440B4F  `mov ecx,3Ch` -> the static at 0x0056E098

    // ---- the 17 tail dwords at 0x0056E188..0x0056E1C8, in retail store order ----
    tail[0] = 0;                                // 0x00440B51
    tail[1] = 0;                                // 0x00440B57
    tail[2] = 0;                                // 0x00440B5D
    tail[9] = 0x3EC00000;                       // 0.375f    0x00440B63
    tail[10] = 0x47435000;                      // 120000.f  0x00440B6D
    tail[3] = 0;                                // 0x00440B7D   (EAX/ECX/EDX hold the five zeros)
    tail[4] = *(int *)&slot48;                  // 0x00440B87
    tail[11] = 0x45DAC000;                      // 7000.f    0x00440B96
    tail[12] = 0x3E99999A;                      // 0.3f      0x00440BA0
    tail[13] = 0x3F400000;                      // 0.75f     0x00440BAA
    tail[14] = 0x40200000;                      // 2.5f      0x00440BB4
    tail[15] = 0x3CA3D70A;                      // 0.02f     0x00440BBE  -- a plain STORE. pkt4
                                                //   section 10 trap 1: 0.02f is NEVER an operand in
                                                //   this body; spelling it as `x * 0.02f` is wrong.
    tail[16] = 1;                               // 0x00440BC8
    tail[5] = 0;                                // 0x00440BD2
    tail[6] = *(int *)&slot30;                  // 0x00440BD7
    tail[7] = 0;                                // 0x00440BDD
    tail[8] = 0;                                // 0x00440BE3
}



// cObjectControl -- [view, hoisted-citation] the 4-byte packed control head. The SAME struct is
// already written out at src/brick/LegoBrickUtils.cpp:60 with the same ten-argument signature, which
// decodes from the oracle mangling `__ct__14cObjectControlFiiiiUciUciii` (LR2.MAP:629, demangled at
// LR2.MAP:13939); the body is rowed DONE at 0x00404150 in that TU. It is TU-local there, so it is
// re-declared here rather than included. TODO: hoist the declaration into a shared header so the two
// spellings cannot drift (rec2 correction 3 also fixes the "SEVEN-argument" note at
// include/Object.h:55 -- the ctor takes TEN).
struct cObjectControl {
    int head;   // +0x00  the packed value -- 25 bits are used by the ctor's bit-packing
    cObjectControl(int p1, int p2, int p3, int p4, unsigned char p5,
                   int p6, unsigned char p7, int p8, int p9, int p10);   // 0x00404150
};

// The vehicle-kind descriptor table base at 0x0053E3C0. Both lookups in this body index it by
// `kind * 209` (LEA/LEA + SHL 4 at 0x00440C0E..0x00440C1F and again at 0x00440D2D..0x00440D3E) from a
// +36Ch byte offset, and the row's dword[0] is the small enum switch A dispatches on. OWNER/TYPE
// TODO; the same LOW-confidence descriptor is cLegoCar::kindDescriptor (include/LegoCar.h:78).
extern int g_kindTable53e3c0[];

#include "SoundInterface.h"  // cSoundInterface::GetSoundSystem(int) -- 0x004AF2F0
#include "LegoWheel.h"   // cLegoWheel -- the wheel class allocated at 0x00440D0E (0x2C8)

// sCarSoundRec -- [view, TU-local] one of the NINE sound-spawn records the phase-6 group fills and
// phase 7 hands to the sound system. THE SIZE IS A MEASURED STRIDE, not a guess: the nine arguments of
// the +0x34 calls at 0x00441C15..0x00441CA7 sit at absolute frame slots 0x180, 0x298, 0x3B0, 0x4C8,
// 0x5E0, 0x6F8, 0x810, 0x928 and 0xA40 (each printed [esp+disp] minus the pushes in flight at its own
// site), i.e. ONE nine-element array at stride 0x118. pkt4 section 6 witnesses the four-copy fill
// group; rec2 witnesses the two String24 + one sDirectoryName member shapes.
// PHASE 6 -- the field writes and MSVC slot assignment for these nine -- is DELIBERATELY NOT
// reconstructed here (status.json row: MSVC stack-slot reuse over the nine records is a source-shape
// search, deferred by the coordinator 2026-10-17). The array is declared ONLY so phase 7 can name its
// arguments, so until phase 6 lands this body is a STRUCTURAL DRAFT, not behaviour-equivalent.
// TODO(phase 6): the field NAMES below are ours -- only the offsets, sizes and values are retail.
//
// Placement new (already declared inline at include/CollisionSystem.h:59, reachable from here) is used
// because the OG calls String24's ctors ONTO existing storage rather than declaring String24 members:
// the record must stay POD, since a String24 member would make MSVC default-construct all nine
// elements up front, and the OG does not -- it constructs one per group, interleaved with stores.

// sCarSoundInit -- [view, TU-local] the 0x68-byte tail of one spawn record, at record +0xB0. Its first
// member is a String24 the OG DEFAULT-CONSTRUCTS (0x004A2170) and then OVERWRITES with a copy of a
// `String24("Empty")` temporary built into one reused frame slot ([esp+078h] in all nine groups --
// MSVC temp-lifetime reuse, not nine variables). Every value is a retail operand: 3F800000h = 1.0f x3,
// 0, 1, 1, 5, 41F00000h = 30.0f, 43160000h = 150.0f, then eleven zero dwords.
struct sCarSoundInit {
    sCarD6 name;        // +0x00  String24 -- 0x004A2170, then the "Empty" copy   (record +0xB0)
    float  f18;         // +0x18  1.0f    (record +0xC8)
    float  f1c;         // +0x1C  1.0f    (record +0xCC)
    float  f20;         // +0x20  1.0f    (record +0xD0)
    int    d24;         // +0x24  0       (record +0xD4)
    int    d28;         // +0x28  1       (record +0xD8)
    int    d2c;         // +0x2C  1       (record +0xDC)
    int    d30;         // +0x30  5       (record +0xE0)
    float  f34;         // +0x34  30.0f   (record +0xE4)
    float  f38;         // +0x38  150.0f  (record +0xE8)
    int    d3c[11];     // +0x3C..+0x64   zeros (record +0xEC..+0x114); sizeof == 0x68
};

// sCarSoundRec -- [view, TU-local] ONE of the nine sound-spawn records. POD on purpose (see above).
// sizeof 0x118 == the measured stride; the array base is [esp+180h].
struct sCarSoundRec {
    sCarD6        name;   // +0x00 <- this+0x10, the car's own 24-byte name (pkt4 section 5, 9 sites)
    sCarD6        who;    // +0x18 <- one of the nine String24 effect-name temps
    sCarD32       dir;    // +0x30 <- one of the nine static .vag directory objects
    sCarSoundInit snd;    // +0xB0
};

// cSoundSpawnVT -- [view, TU-local] placeholder-virtual view of the object EBX holds through all of
// phase 7: the result of cSoundInterface::GetSoundSystem(1), kept in EBX from 0x00440F21 `mov ebx,eax`
// to the join at 0x00441F7E. Only the two slots this body vcalls are pinned; the rest is index
// padding, the same idiom as include/RenderBatchVT.h.
// NAMES: pkt4 section 4 records that NO vtable slot in this body has an oracle name, and that was
// re-measured here against the PS2 oracle -- cSoundInterface::__vt is LR2.MAP:22113 (`0039D380 000000B0
// .vtables cSoundInterface::__vt (Sound Engine.cpp)`) and the blob read from SLES_504.43 is zero at
// both slot displacements (PS2 disp = PC disp + 8, so +0x34 -> 0x3C at 0x0039D3BC and +0x44 -> 0x4C at
// 0x0039D3CC), i.e. PURE-VIRTUAL placeholders with no symbol to borrow. So both names below are
// slot indices, ours, TU-local. Argument ORDER comes from the push sequence (last push = first
// parameter): 0x00441C1E/0x00441C1F push ebp then the record; 0x00441CBF/0x00441CC0 push the name then
// ebp.
struct cSoundSpawnVT {
    virtual void p00(); virtual void p01(); virtual void p02(); virtual void p03();
    virtual void p04(); virtual void p05(); virtual void p06(); virtual void p07();
    virtual void p08(); virtual void p09(); virtual void p10(); virtual void p11();
    virtual void p12();
    virtual void slot13(void *rec, void *car, int zero);   // slot 13 = +0x34, called 9x (phase 7)
    virtual void p14(); virtual void p15(); virtual void p16();
    virtual cSoundEffect *slot17(String24 *name, void *car);       // slot 17 = +0x44, called 9x, returns a handle
};

// cCarSoundObjVT -- [view, TU-local] view of ONE SOUND OBJECT, the handle slot 17 returns and
// cLegoCar::soundObjects[0..8] (+0x26C..+0x28C, include/LegoCar.h:130) stores. Four slots pinned, all
// measured from the retail bytes of phase 7. Same negative control as above for names:
// cSoundEffect::__vt is LR2.MAP:22115 (`0039D480 00000048`) and its blob in SLES_504.43 is zero at
// 0x10/0x20/0x24/0x40 (PC +0x8/+0x18/+0x1C/+0x38 plus the documented PS2 +8), so NO name is available.
// The immediates are the retail operands: +0x8 takes 5C0h/580h/1C0h/180h, +0x18 takes 0,0 then
// 0.7/0.7 (3F333333h) then 0.9/0.9 (3F666666h), +0x1C takes 0 or 1.0f (3F800000h), +0x38 takes none.
// -> UNIFIED 30.11.2026 into cSoundEffect (include/SoundEffect.h); slot 14 is named Stop() there.

// ---- TU-local CAST-ONLY views added with phases 8 and 9 of InitialiseObject (2026-10-17, imp7) ----
// None of the five below declares data, occupies a slot in a shared header, or defines a function, so no
// object file outside this TU can see them and no vtable is emitted for any of them (they are only ever
// used as cast targets, exactly like cSoundSpawnVT / cCarSoundObjVT above). Each exists so a vtable SLOT
// that the retail bytes prove is spelled as a slot instead of a raw [reg+disp].

// One row of g_kindTable53e3c0 at element 209*kind + 0xDB. Every field below is read by THIS body, at
// the address in its comment; the row is 209 dwords (0x00440C14..0x00440C1F LEA/SHL ladder) and the
// fields past +0x18 are TODO (rec2 section 9 TODO 1 -- the pointee class of the record is unnamed).
struct sCarKindDesc {
    int   kindId;   // +0x00  0x004420A9 `mov ecx,[eax]`; range-tested 2..8 and <=8
    float f04;      // +0x04  0x004420C1 `fld [eax+4]`
    int   i08;      // +0x08  0x0044211D `mov eax,[eax+8]` -> stored at wheel+0x298
    float f0C;      // +0x0C  0x004420CE `fld [eax+0Ch]`
    float f10;      // +0x10  0x004420E9 `fld [eax+10h]`
    float f14;      // +0x14  not read by this body
    float f18;      // +0x18  0x00442117 `fld [eax+18h]`
};

// The cMobilePhysics SUB-OBJECT at owner+0x58 (secondary MI base -- include/MobilePhysics.h:77, vptr
// stored by this class ctor at 0x0044092A). Slots 0..7 are filler; the two names are the ATTESTED order
// from include/MobilePhysics.h:125/126 and are exactly the +0x20 / +0x24 displacements called here.
struct cPhysResetVT {
    virtual void p00(); virtual void p01(); virtual void p02(); virtual void p03();
    virtual void p04(); virtual void p05(); virtual void p06(); virtual void p07();
    virtual void SetPosition(const Vector &p);        // slot 8  = +0x20, 0x0044202C
    virtual void SetOrientation(const Quaternion &q); // slot 9  = +0x24, 0x0044203B
};

// cCarBrickManager's vtable (include/LegoCarBricks.h:110 models no vptr). Only +0x08 is called here and
// its name is TODO -- no oracle handle for that slot.
struct cCarBrickManagerVT {
    virtual void bm0(); virtual void bm1(); virtual void slot2();   // +0x08, 0x00441FB5, NAME TODO
};

// cLegoWheel's PRIMARY vtable, slot 2 only. cObject slot 2 is the `ret` post-link notify
// (include/Object.h:104, PC 0x004038d0 stub); the wheel's own occupant is whatever overrides it, and the
// name here is [inferred] from that, NOT attested.
struct cWheelNotifyVT {
    virtual void w0(); virtual void w1(); virtual void postLinkNotify();   // +0x08, 0x0044221F
};

// cObject::LinkToParent(cObject*,int) PC 0x004A3040 (oracle-named, row DONE, `ret 8`) -- include/Object.h
// does NOT declare it, and adding it there would owe a re-gate of every Object.h dependent, so the view
// stays local. Additive-edit TODO.
struct cObjectLinkVT {
    void LinkToParent(cObject *parent, int mode);
};

// cRenderer's vtable, slot 100 only. The 100 fillers exist because the call displacement is +0x190;
// slot 100 IS oracle-named: cRenderer::UsesShadowVolumes() (LR2.MAP:13642, PS2 0x00207450, PC 0x004AEB70,
// `ret 0`) per docs/evidence/_audit/crenderer-vtable-full-table-vtb1-2026-10-17.md line 177.
struct cRendererVT {
    virtual void s00(); virtual void s01(); virtual void s02(); virtual void s03(); virtual void s04(); virtual void s05(); virtual void s06(); virtual void s07(); virtual void s08(); virtual void s09();
    virtual void s10(); virtual void s11(); virtual void s12(); virtual void s13(); virtual void s14(); virtual void s15(); virtual void s16(); virtual void s17(); virtual void s18(); virtual void s19();
    virtual void s20(); virtual void s21(); virtual void s22(); virtual void s23(); virtual void s24(); virtual void s25(); virtual void s26(); virtual void s27(); virtual void s28(); virtual void s29();
    virtual void s30(); virtual void s31(); virtual void s32(); virtual void s33(); virtual void s34(); virtual void s35(); virtual void s36(); virtual void s37(); virtual void s38(); virtual void s39();
    virtual void s40(); virtual void s41(); virtual void s42(); virtual void s43(); virtual void s44(); virtual void s45(); virtual void s46(); virtual void s47(); virtual void s48(); virtual void s49();
    virtual void s50(); virtual void s51(); virtual void s52(); virtual void s53(); virtual void s54(); virtual void s55(); virtual void s56(); virtual void s57(); virtual void s58(); virtual void s59();
    virtual void s60(); virtual void s61(); virtual void s62(); virtual void s63(); virtual void s64(); virtual void s65(); virtual void s66(); virtual void s67(); virtual void s68(); virtual void s69();
    virtual void s70(); virtual void s71(); virtual void s72(); virtual void s73(); virtual void s74(); virtual void s75(); virtual void s76(); virtual void s77(); virtual void s78(); virtual void s79();
    virtual void s80(); virtual void s81(); virtual void s82(); virtual void s83(); virtual void s84(); virtual void s85(); virtual void s86(); virtual void s87(); virtual void s88(); virtual void s89();
    virtual void s90(); virtual void s91(); virtual void s92(); virtual void s93(); virtual void s94(); virtual void s95(); virtual void s96(); virtual void s97(); virtual void s98(); virtual void s99();
    virtual int UsesShadowVolumes();               // slot 100 = +0x190, called 0x004422CF
};

void cLegoCar::InitialiseObject()
{
    // 0x004409B9 `mov [esp+10h],ebx` (EBX is zero from the prologue `xor ebx,ebx`). This is the FIRST
    // local in the frame -- [esp+10h] is the lowest slot MSVC hands out once the four pushes have
    // landed -- so the DECLARATION ORDER of the two locals below is what pins them toward +0x10/+0x14.
    // `bodyRan` records whether the guarded block below ran, i.e. whether bit 0x800000 of the inherited
    // +0x8 was clear: retail stamps it in the block's opening (0x00440C03 `mov [esp+10h],1`) and
    // compares it against 1 at three later sites (0x00441F87, 0x004422B6, 0x00442356). Its slot is then
    // REUSED by phase 10 for the brick-count temp (0x00442427 `mov [esp+10h],ecx`, 0x00442431
    // `fild [esp+10h]`) because the flag is dead after 0x0044235A -- MSVC slot reuse, not a second
    // variable. DO NOT hoist or merge the two uses.
    // `wheelIdx` is the SECOND counted loop's index. Unlike phase 2's index, which lives purely in EBX,
    // this one has a frame slot that the body reloads (0x00442239, 0x004422AD), so it is declared as a
    // function-scope local rather than a `for (int ...)` index. Whether that declaration is what buys
    // the slot is a measured question -- the answer is in the status.json row, not here.
    int bodyRan = 0;
    int wheelIdx;

    // ---- 0x004409A0..0x00440BF0  guard bit 0x01: the shared wheel-init record ----
    // Declared FIRST because MSVC hands out the guard bits in declaration order and this one owns
    // bit 1 (0x004409B5 `test al,1`). Its inlined constructor is the whole guarded block.
    static sCarWheelInitPack s_wheelInitPack;

    // ---- 0x00440BF0  the body-wide guard ----
    // `test dword ptr [ebp+8],800000h / jne 00441F80`: an inherited cCar flag at +0x8. Nearly the
    // whole body (0x00440BFD..0x00441F7F) is skipped when the bit is set, so the source wraps it in
    // ONE `if`. Which flag it is stays TODO (pkt4 section 5: +0x8 is "1 test", inherited).
    if ((*(int *)((char *)this + 0x8) & 0x00800000) == 0) {
    bodyRan = 1;                                  // 0x00440C03 `mov dword ptr [esp+10h],1`

        // ---- 0x00440BFD..0x00440C2C  pick this car's kind descriptor ----
        int *racer = (int *)this->racer;                    // [ebp+000001BCh]
        int kind = racer[0x58 / 4];                         // racer+0x58, used as a dword index
        this->kindDescriptor = &g_kindTable53e3c0[kind * 209 + 0xDB];   // 0x00440C26 -> this+0x1D0
        this->b_248 = 0;                                    // 0x00440C2C

        // ---- 0x00440C32..0x00440E33  the four-wheel loop (EBX = 0..3) ----
        // `inc ebx / cmp ebx,4 / jb 00440C32`. EBX is the loop index for the whole body, which is why
        // the indexed stores below are spelled `[ebp+ebx*4+1C0h]` / `+24Ch` in the OG.
        for (int i = 0; i < 4; i++) {
            float seed = 4.0f;                              // 0x00440C32 fld [005303A4h]

            // 0x00440C38..0x00440C99 -- a four-way switch on the loop index whose arms PAIR UP: the
            // compiler merged arm 1 into arm 2's tail (case 1 FALLS THROUGH, 0x00440C76 -> 0x00440C80)
            // and arms 0 and 3 into the other tail (0x00440C5A). Written as a switch so VC6 has the
            // same shape to fold; if it stops folding, this is a scheduling/source-shape item, not a
            // logic bug.
            switch (i) {
            case 1:
                *(int *)0x0056E1C8 = 0x80;                  // 0x00440C76
                // FALL THROUGH on purpose -- the OG falls into arm 2's store at 0x00440C80.
            case 2:
                *(int *)0x0056E1C8 = 0x40;                  // 0x00440D71 (and reached by the fall-in)
                *(float *)0x0056E18C = seed;                // 0x00440C80 fstp  (shared tail B)
                *(int *)0x0056E188 = 0;                     // 0x00440C86
                *(float *)0x0056E190 = 6.0f;                // 0x00440C90
                break;
            case 3:
                *(int *)0x0056E1C8 = 0x20;                  // 0x00440D80
                *(float *)0x0056E190 = seed;                // 0x00440C5A fstp  (shared tail A)
                *(int *)0x0056E188 = 1;                     // 0x00440C60  1.0f
                *(int *)0x0056E18C = 1;                     // 0x00440C6A  1.0f
                break;
            default:
                *(int *)0x0056E1C8 = 0x10;                  // 0x00440C4E
                *(float *)0x0056E190 = seed;                // 0x00440C5A fstp  (shared tail A)
                *(int *)0x0056E188 = 1;                     // 0x00440C60
                *(int *)0x0056E18C = 1;                     // 0x00440C6A
                break;
            }

            // 0x00440CA6..0x00440CE2 -- the per-wheel parameter block, re-seeded every iteration.
            // All eight are plain `mov ds:[global],imm32` STORES; the float bit patterns are read out
            // of the retail bytes (pkt4 section 10).
            *(int *)0x0056E1C0 = 0x4019999A;                // 0.6f     0x00440CA6
            *(int *)0x0056E1C4 = 0x3CA3D70A;                // 0.02f    0x00440CB0
            *(int *)0x0056E1BC = 0x3E19999A;                // 0.15f    0x00440CBA
            *(int *)0x0056E1B0 = 0x46EA6000;                // 30000.f  0x00440CC4
            *(int *)0x0056E1B4 = 0x457A0000;                // 4000.f   0x00440CCE
            *(int *)0x0056E1B8 = 0x3F19999A;                // 0.6f     0x00440CD8
            *(int *)0x0056E1AC = 0x3EE66666;                // 0.45f    0x00440CE2

            // 0x00440C9A..0x00440D55 -- fill the SHARED wheel-init record, then allocate and construct
            // one wheel from it. The record is s_wheelInitPack.wheel: +0x04 the String24 name, +0x08
            // and +0x10 one character each, +0x6C the 128-byte directory. Those offsets are the retail
            // store addresses (0x0056E09C, 0x0056E0A0, 0x0056E0A8, 0x0056E104) minus the 0x0056E098
            // record base, so the tiling is witnessed and not inferred.
            String24 wheelName((const char *) 0x00542A30);  // 0x00440CEC -> [esp+00000B5Ch]
            *(sCarD6 *)&s_wheelInitPack.wheel.init.d[1] = *(sCarD6 *)&wheelName;  // 0x00440CFD
            *(char *)&s_wheelInitPack.wheel.init.d[4] = (char)(i + '0');          // 0x00440D16
            *(char *)&s_wheelInitPack.wheel.init.d[2] = (char)(kind + '0');       // 0x00440D1E
            int *desc = &g_kindTable53e3c0[kind * 209 + 0xDB];   // 0x00440D24..0x00440D45 RE-COMPUTES
                                                                  // the descriptor instead of reusing
                                                                  // this->kindDescriptor -- retail
                                                                  // shape, keep it.
            *(sCarD32 *)&s_wheelInitPack.wheel.dir =
                *(sCarD32 *)((char *)&g_dirTpl56d998 + *desc * 128);              // 0x00440D55

            cLegoWheel *wheel = (cLegoWheel *) operator new(0x2C8);   // 0x00440D0E/0x00440D57
            this->wheels[i] = wheel ? new (wheel) cLegoWheel(
                *(sInitWheel *) &s_wheelInitPack.wheel) : 0;          // 0x00440D6A, 0x00440D91

            // 0x00440D98..0x00440DBA -- a 20-byte per-wheel record, but ONLY when the descriptor's
            // dword[0] is in 1..8.  This is the ONLY writer of the +0x248 flag outside 0x00440C2C.
            if (*desc != 0 && *desc <= 8) {
                this->wheelRecords[i] = operator new(0x14);           // 0x00440DA9
                this->b_248 = 1;                                      // 0x00440DBA
            }

            // 0x00440DC4..0x00440E2F -- `test ebx,ebx / jne 00440E2F`: switch A runs on the FIRST
            // iteration only. It maps the descriptor enum 1..13 (after `dec`, range-checked with
            // `cmp eax,0Ch / ja`) onto the seven state-selector values, through the 13-entry table at
            // 0x004424A4 -- which sits AFTER the body and is NOT part of the extent.
            if (i == 0) {
                switch (*desc - 1) {
                case 0:  this->stateSelector = 4; break;   // 0x00440DDD
                case 1: case 2: case 3:
                case 4: case 5: case 6:
                           this->stateSelector = 3; break; // 0x00440DE9 (six table entries, one body)
                case 7:  this->stateSelector = 1; break;   // 0x00440E25 -- the table routes
                                             //   index 7 to the DEFAULT arm's body
                case 8:  this->stateSelector = 0; break;   // 0x00440DF5
                case 9:  this->stateSelector = 6; break;   // 0x00440E01
                case 10: this->stateSelector = 0; break;   // 0x00440DF5
                case 11: this->stateSelector = 2; break;   // 0x00440E19
                case 12: this->stateSelector = 5; break;   // 0x00440E0D
                default: this->stateSelector = 1; break;   // 0x00440E25
                }
            }
        }

        // ---- 0x00440E39..0x00440F1C  the sInitCarBrickManager record and the manager spawn ----
        // rec2 sections 2/4: ONE 0x3C-byte stack record, gap-free tiled, with exactly one reader (the
        // ctor at 0x0043EB40, `ret 4`, single xref -- the layout is therefore fully determined here.
        // The retail order is: two String24 temporaries (owner first, then name -- MSVC evaluates args
        // right-to-left, include/Object.h:62), the 10-arg cObjectControl, the ctl store at REC+0x00
        // (0x00440EB4), then the two 24-byte `rep movsd` copies (name 0x00440EBB, owner 0x00440ECD),
        // then operator new(0x78) and the two tail dwords at REC+0x34/+0x38 (0x00440ED1/0x00440ED8).
        // T1/T2 are two String24 temporaries built BEFORE this record (0x00440E39 -> slot S+0xB58,
        // 0x00440E4A -> S+0xB88) and NOT consumed by it: rec2 section 2 witnesses their slots are
        // distinct from this record's. Which later record reads them is TODO -- they are emitted
        // here purely because the retail ORDER puts them first.
        String24 tmp1_558(g_noName53e178);          // 0x00440E39 -> [S+0xB58]  TODO consumer
        String24 tmp2_588(g_buf553888);             // 0x00440E4A -> [S+0xB88]  TODO consumer
        (void) tmp1_558; (void) tmp2_588;
        void *brickSource = this->brickSource;      // 0x00440E5B `mov ebx,[ebp+00000294h]` -- EBX
                                                    // holds it across every ctor call below.
                                                    // include/LegoCar.h now types +0x294 as
                                                    // `void *brickSource` (spine-legocar-i294-pointer-
                                                    // field, 2026-10-17, after rec2 correction 2 and
                                                    // ro1: deref'd at 0x0043ED7D to size an allocation,
                                                    // re-read in ShutDownObject), so the `void *` cast
                                                    // that used to be needed here is gone.
        // T3 then T4, IN THAT ORDER: MSVC evaluates ctor arguments right-to-left, so the OWNER
        // temporary is built first (0x00440E61, slot S+0xB70) and the NAME second (0x00440E72,
        // slot S+0x78) -- the same idiom include/Object.h:62 documents for sInitCObject.
        String24 bmOwner(g_buf553888);              // -> record.owner = the empty buffer
        // The name is an UNNAMED temporary in the record ctor call below (see there): retail
        // builds it into the shared 24-byte temp slot [esp+078h] -- the same slot all nine
        // phase-6 "Empty" temps use -- so its lifetime is a full-expression, not a local.
        cObjectControl bmCtl(0, 0, 0, 0, 0, 0, 0, 0, 0, 0);   // 0x00440E84..0x00440EA1 -- TEN zero
                                                    // args (rec2 correction 3: the mangled name
                                                    // __ct__14cObjectControlFiiiiUciUciii is ten,
                                                    // not the seven include/Object.h:55 claims).
        // The record's ctl is the ctor's RETURNED dword, re-loaded at 0x00440EA6 `mov eax,[eax]`
        // and stored at 0x00440EB4 -- rec2 section 2. The packed value is 0 on every path here.
        // The NAME argument is a TEMPORARY on purpose: sInitCarBrickManager takes
        // `const String24 &`, String24 has no destructor, so the temp costs no code and its
        // frame slot is handed back -- retail proves this at 0x00440E77 (the name temp is
        // built into [esp+078h], the slot the nine "Empty" temps reuse at 0x0044139A etc.).
        sInitCarBrickManager bmRec(bmCtl.head, String24(g_noName53e178), bmOwner);
        bmRec.brickSource = brickSource;            // 0x00440ED1 -> REC+0x34
        bmRec.car = this;                           // 0x00440ED8 -> REC+0x38

        cCarBrickManager *bm = (cCarBrickManager *) operator new(0x78);       // 0x00440ECD/0x00440EDF
        this->brickManager = bm ? new (bm) cCarBrickManager(&bmRec) : 0;      // 0x0043EB40, 0x00440EFE

        // 0x00440F04..0x00440F17 -- set bit 0x400000 in the manager's +0x8 dword, then fetch the
        // sound system with quality 1. WHICH flag +0x8/0x400000 is stays TODO (no oracle handle for
        // it; the value is read-modify-written so it is a flag, not an initialiser).
        *(int *)((char *) this->brickManager + 0x8) |= 0x00400000;            // 0x00440F04/0x00440F0F
        // 0x00440F12/0x00440F21 -- the getter result is NOT temporary: retail copies it to EBX
        // (`mov ebx,eax`) and reaches every one of phase 7's 52 vcalls through it. It is spelt as a
        // local here; retail's EBX residence is a register-allocation question, not a semantic one.
        cSoundSpawnVT *snd = (cSoundSpawnVT *) cSoundInterface::GetSoundSystem(1);

        // ---- 0x00440F1A..0x00440FA4  the nine sound-effect name temporaries ----
        // Nine `String24(const char*)` ctors, each into its own frame slot, in the retail order -- the
        // order is load-bearing (it is what fixes the frame slots). Literal addresses are the retail
        // .rdata bytes, read out of the image: Rev/Idle/Skid/Whoosh/Boom/PitHum/PitAddBrick/
        // BrickLost/ChassisBroken. Phase 7 hands these to the nine soundObjects[9] vtable calls.
        String24 sndRev((const char *) 0x00542A2C);            // "Rev"           0x00440F1A
        String24 sndIdle((const char *) 0x00542A24);           // "Idle"          0x00440F2D
        String24 sndSkid((const char *) 0x00542A1C);           // "Skid"          0x00440F3E
        String24 sndWhoosh((const char *) 0x00542A14);         // "Whoosh"        0x00440F4C
        String24 sndBoom((const char *) 0x00542A0C);           // "Boom"          0x00440F5A
        String24 sndPitHum((const char *) 0x00542A04);         // "PitHum"        0x00440F68
        String24 sndPitAddBrick((const char *) 0x005429F8);    // "PitAddBrick"   0x00440F76
        String24 sndBrickLost((const char *) 0x005429EC);      // "BrickLost"     0x00440F87
        String24 sndChassisBroken((const char *) 0x005429DC);  // "ChassisBroken" 0x00440F98

        // ---- 0x00440FA9..0x00440FFC  guard bits 0x02 and 0x04 ----
        // Two more function-local statics on the SAME guard byte 0x0056D528, so declaration order
        // still fixes the bits: these take 0x02 (object 0x0056D8F8) and 0x04 (0x0056D530). Both are
        // DEFAULT-constructed (0x004A2360, not the char* ctor) and both register an empty atexit
        // thunk (0x00442580 / 0x00442570), which is why the type carries a destructor -> sCarDirName.
        static sCarDirName s_dirRevPath;            // guard 0x02 -> object 0x0056D8F8
        static sCarDirName s_dirIdlePath;           // guard 0x04 -> object 0x0056D530

        // ---- 0x00440FFF..0x0044115A  switch B: this car's engine-sound path pair ----
        // Dispatches on this->stateSelector (+0x228), the value switch A just wrote, through the
        // SEVEN-entry table at 0x004424D8 (which, like switch A's table, sits AFTER the extent).
        // Every arm has the SAME shape: build a 128-byte sDirectoryName from a .vag path and ASSIGN
        // it to the guard-0x02 static (`mov ecx,20h / rep movsd` into 0x0056D8F8 -- the probe-verified
        // by-value-assignment idiom), then do the same for the guard-0x04 static (0x0056D530). The
        // arms differ only in the two literal paths, and every one jumps to the shared second ctor
        // call at 0x0044115A -- so the two assignments really are one common tail, not per-arm code.
        switch (this->stateSelector) {
        case 0:
            s_dirRevPath  = sCarDirName((const char *) 0x005429B0);   // engines/looped/2strrev.vag
            s_dirIdlePath = sCarDirName((const char *) 0x00542984);   // engines/looped/2stidle.vag
            break;
        case 1:
            s_dirRevPath  = sCarDirName((const char *) 0x00542954);   // smaldrev.vag
            s_dirIdlePath = sCarDirName((const char *) 0x00542924);   // smaldidl.vag
            break;
        case 2:
            s_dirRevPath  = sCarDirName((const char *) 0x005428F8);   // revpet1.vag
            s_dirIdlePath = sCarDirName((const char *) 0x005428C8);   // idlepet2.vag
            break;
        case 3:
            s_dirRevPath  = sCarDirName((const char *) 0x0054289C);   // revpet2.vag
            s_dirIdlePath = sCarDirName((const char *) 0x005428C8);   // idlepet2.vag -- SAME literal
                                                    // address as case 2 (0x005428C8); retail reuses
                                                    // the string, keep the repeat.
            break;
        case 4:
            s_dirRevPath  = sCarDirName((const char *) 0x0054287C);   // mars/ufo02.vag
            s_dirIdlePath = sCarDirName((const char *) 0x00542858);   // mars/blueeng.vag
            break;
        case 5:
            s_dirRevPath  = sCarDirName((const char *) 0x0054282C);   // landyat.vag
            s_dirIdlePath = sCarDirName((const char *) 0x005427FC);   // car effects/looped/gravel.vag
            break;
        default:
            s_dirRevPath  = sCarDirName((const char *) 0x005427D0);   // bigdrev.vag  -- the `ja` arm
                                                    // at 0x00441008, so this body covers selector 6 AND
                                                    // every out-of-range value.
            s_dirIdlePath = sCarDirName((const char *) 0x005427A0);   // bigdidle.vag
            break;
        }

        // ---- 0x00441161..0x0044129E  guard bits 0x08..0x80, then a SECOND guard byte ----
        // FIVE more statics finish the first guard byte (0x08/0x10/0x20/0x40/0x80 = eight bits used
        // in total), so MSVC must allocate a new guard byte -- and the OG really does switch to
        // 0x0056E1D0 at 0x00441249 for the last two (bits 0x01 and 0x02). All seven are built with
        // the `sDirectoryName(const char*)` ctor (0x004A2320) from a .vag path. NOTE the deliberate
        // repeat: guard-0x80 (0x0056D478) and second-byte bit-0x01 (0x0056D878) take the SAME
        // literal 0x005426F4 "newbrick.vag" but are TWO distinct objects -- a second object, not a
        // second name.
        static sCarDirName s_dirGravel((const char *) 0x005427FC);   // guard 0x08 -> 0x0056D2F0
        static sCarDirName s_dirRageLoop((const char *) 0x00542770); // guard 0x10 -> 0x0056D630
        static sCarDirName s_dirRageBoom((const char *) 0x00542740); // guard 0x20 -> 0x0056D5B0
        static sCarDirName s_dirPitSHum((const char *) 0x0054271C);  // guard 0x40 -> 0x0056E1D8
        static sCarDirName s_dirNewBrick((const char *) 0x005426F4); // guard 0x80 -> 0x0056D478
        static sCarDirName s_dirNewBrick2((const char *) 0x005426F4);// byte 0x0056E1D0 bit 0x01 ->
                                                    // 0x0056D878 (0x00441249..0x00441272)
        static sCarDirName s_dirDelete((const char *) 0x005426CC);   // byte 0x0056E1D0 bit 0x02 ->
                                                    // 0x0056D6D8, "front end/delete.vag"

        // ---- 0x004412A1..0x00441C15  PHASE 6: the nine sound-spawn records ----
        // THE "MSVC SLOT-REUSE WALL" WAS A MEASUREMENT ARTIFACT, not a source-shape problem. Measured
        // from the cached OG listing (tools read of %TEMP%\lr2_match\og_c9ca9f0b900e.txt): there is ONE
        // array of nine 0x118 records at [esp+180h], and its fill order is index 3,0,1,2,4,6,8,5,7 --
        // the same order phase 7 consumes them in. The "nine bases 0x230,0x348,... that are not a
        // clean stride" (imp4's note, and the reason this phase was deferred) are NOT record bases:
        // 0x230 = rec[0]+0xB0, 0x348 = rec[1]+0xB0, ... they are the NINE +0xB0 SUB-OBJECT addresses,
        // and 0x4C8/0x578 mix a base with its own sub-object. Every one of them is base + k*0x118 or
        // base + 0xB0 + k*0x118, so pkt4 section 9's "9 x 0x118 block at [esp+0x230]" is the
        // sub-object array, and phase 7's [esp+180h]-stride-0x118 argument set is the record array.
        // Each group is: copy this+0x10 -> +0, copy an effect-name temp -> +0x18, copy a static .vag
        // dir -> +0x30, default-construct the String24 at +0xB0, fill its scalars, then overwrite it
        // with a "Empty" temporary built into ONE reused slot ([esp+078h] in all nine groups).
        // Two store orders occur: six groups write d28/d2c before the 1.0f trio, three groups
        // (rec2/rec6/rec5) write the 1.0f trio first -- retail source order, kept verbatim per group.
        sCarSoundRec spawnRec[9];

        // The nine "Empty" temporaries are BLOCK-SCOPED below, NOT one named function-scope object.
        // Measured this run from the retail bytes: all nine are built into ONE shared slot --
        // `lea ecx,[esp+07Ch] / push 53EA54h / call 004A2130` at 0x0044139A, 0x004414A8,
        // 0x004415B3, 0x004416BE, 0x004417C9, 0x004418D4, 0x004419E2, 0x00441AF0, 0x00441BFE.
        // MSVC shares a TEMPORARY slot across nine disjoint lifetimes; a NAMED variable owns a
        // dedicated slot it cannot hand back, so the named 24-byte slot object is gone.


        // -- group 0: rec[3]  (OG 0x004412A1..0x004413B9) -- sndRev / s_dirRevPath
        *(sCarD6  *) &spawnRec[3].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x004412B0
        *(sCarD6  *) &spawnRec[3].who  = *(const sCarD6 *) &sndRev;                      // 0x004412C5
        *(sCarD32 *) &spawnRec[3].dir  = *(const sCarD32 *) &s_dirRevPath;                // 0x004412D8
        new ((void *) &spawnRec[3].snd.name) String24;                             // 0x004412E1  0x004A2170
        spawnRec[3].snd.d28 = 1;
        spawnRec[3].snd.d2c = 1;
        spawnRec[3].snd.f18 = 1.0f;
        spawnRec[3].snd.f1c = 1.0f;
        spawnRec[3].snd.f20 = 1.0f;
        spawnRec[3].snd.d24 = 0;
        spawnRec[3].snd.d30 = 5;
        spawnRec[3].snd.f34 = 30.0f;
        spawnRec[3].snd.f38 = 150.0f;
        spawnRec[3].snd.d3c[0] = 0;
        spawnRec[3].snd.d3c[1] = 0;
        spawnRec[3].snd.d3c[2] = 0;
        spawnRec[3].snd.d3c[3] = 0;
        spawnRec[3].snd.d3c[4] = 0;
        spawnRec[3].snd.d3c[5] = 0;
        spawnRec[3].snd.d3c[6] = 0;
        spawnRec[3].snd.d3c[7] = 0;
        spawnRec[3].snd.d3c[8] = 0;
        spawnRec[3].snd.d3c[9] = 0;
        spawnRec[3].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[3].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 004413AD
        }

        // -- group 1: rec[0]  (OG 0x004413AF..0x004414C7) -- sndIdle / s_dirIdlePath
        *(sCarD6  *) &spawnRec[0].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x004413BE
        *(sCarD6  *) &spawnRec[0].who  = *(const sCarD6 *) &sndIdle;                      // 0x004413D3
        *(sCarD32 *) &spawnRec[0].dir  = *(const sCarD32 *) &s_dirIdlePath;                // 0x004413E6
        new ((void *) &spawnRec[0].snd.name) String24;                             // 0x004413EF  0x004A2170
        spawnRec[0].snd.d28 = 1;
        spawnRec[0].snd.d2c = 1;
        spawnRec[0].snd.f18 = 1.0f;
        spawnRec[0].snd.f1c = 1.0f;
        spawnRec[0].snd.f20 = 1.0f;
        spawnRec[0].snd.d24 = 0;
        spawnRec[0].snd.d30 = 5;
        spawnRec[0].snd.f34 = 30.0f;
        spawnRec[0].snd.f38 = 150.0f;
        spawnRec[0].snd.d3c[0] = 0;
        spawnRec[0].snd.d3c[1] = 0;
        spawnRec[0].snd.d3c[2] = 0;
        spawnRec[0].snd.d3c[3] = 0;
        spawnRec[0].snd.d3c[4] = 0;
        spawnRec[0].snd.d3c[5] = 0;
        spawnRec[0].snd.d3c[6] = 0;
        spawnRec[0].snd.d3c[7] = 0;
        spawnRec[0].snd.d3c[8] = 0;
        spawnRec[0].snd.d3c[9] = 0;
        spawnRec[0].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[0].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 004414BB
        }

        // -- group 2: rec[1]  (OG 0x004414BD..0x004415D2) -- sndSkid / s_dirGravel
        *(sCarD6  *) &spawnRec[1].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x004414CC
        *(sCarD6  *) &spawnRec[1].who  = *(const sCarD6 *) &sndSkid;                      // 0x004414DE
        *(sCarD32 *) &spawnRec[1].dir  = *(const sCarD32 *) &s_dirGravel;                // 0x004414F1
        new ((void *) &spawnRec[1].snd.name) String24;                             // 0x004414FA  0x004A2170
        spawnRec[1].snd.d28 = 1;
        spawnRec[1].snd.d2c = 1;
        spawnRec[1].snd.f18 = 1.0f;
        spawnRec[1].snd.f1c = 1.0f;
        spawnRec[1].snd.f20 = 1.0f;
        spawnRec[1].snd.d24 = 0;
        spawnRec[1].snd.d30 = 5;
        spawnRec[1].snd.f34 = 30.0f;
        spawnRec[1].snd.f38 = 150.0f;
        spawnRec[1].snd.d3c[0] = 0;
        spawnRec[1].snd.d3c[1] = 0;
        spawnRec[1].snd.d3c[2] = 0;
        spawnRec[1].snd.d3c[3] = 0;
        spawnRec[1].snd.d3c[4] = 0;
        spawnRec[1].snd.d3c[5] = 0;
        spawnRec[1].snd.d3c[6] = 0;
        spawnRec[1].snd.d3c[7] = 0;
        spawnRec[1].snd.d3c[8] = 0;
        spawnRec[1].snd.d3c[9] = 0;
        spawnRec[1].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[1].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 004415C6
        }

        // -- group 3: rec[2]  (OG 0x004415C8..0x004416DD) -- sndWhoosh / s_dirRageLoop
        *(sCarD6  *) &spawnRec[2].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x004415D7
        *(sCarD6  *) &spawnRec[2].who  = *(const sCarD6 *) &sndWhoosh;                      // 0x004415E9
        *(sCarD32 *) &spawnRec[2].dir  = *(const sCarD32 *) &s_dirRageLoop;                // 0x004415FC
        new ((void *) &spawnRec[2].snd.name) String24;                             // 0x00441605  0x004A2170
        spawnRec[2].snd.f18 = 1.0f;
        spawnRec[2].snd.f1c = 1.0f;
        spawnRec[2].snd.f20 = 1.0f;
        spawnRec[2].snd.d24 = 0;
        spawnRec[2].snd.d28 = 1;
        spawnRec[2].snd.d2c = 1;
        spawnRec[2].snd.d30 = 5;
        spawnRec[2].snd.f34 = 30.0f;
        spawnRec[2].snd.f38 = 150.0f;
        spawnRec[2].snd.d3c[0] = 0;
        spawnRec[2].snd.d3c[1] = 0;
        spawnRec[2].snd.d3c[2] = 0;
        spawnRec[2].snd.d3c[3] = 0;
        spawnRec[2].snd.d3c[4] = 0;
        spawnRec[2].snd.d3c[5] = 0;
        spawnRec[2].snd.d3c[6] = 0;
        spawnRec[2].snd.d3c[7] = 0;
        spawnRec[2].snd.d3c[8] = 0;
        spawnRec[2].snd.d3c[9] = 0;
        spawnRec[2].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[2].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 004416D1
        }

        // -- group 4: rec[4]  (OG 0x004416D3..0x004417E8) -- sndBoom / s_dirRageBoom
        *(sCarD6  *) &spawnRec[4].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x004416E2
        *(sCarD6  *) &spawnRec[4].who  = *(const sCarD6 *) &sndBoom;                      // 0x004416F4
        *(sCarD32 *) &spawnRec[4].dir  = *(const sCarD32 *) &s_dirRageBoom;                // 0x00441707
        new ((void *) &spawnRec[4].snd.name) String24;                             // 0x00441710  0x004A2170
        spawnRec[4].snd.d28 = 1;
        spawnRec[4].snd.d2c = 1;
        spawnRec[4].snd.f18 = 1.0f;
        spawnRec[4].snd.f1c = 1.0f;
        spawnRec[4].snd.f20 = 1.0f;
        spawnRec[4].snd.d24 = 0;
        spawnRec[4].snd.d30 = 5;
        spawnRec[4].snd.f34 = 30.0f;
        spawnRec[4].snd.f38 = 150.0f;
        spawnRec[4].snd.d3c[0] = 0;
        spawnRec[4].snd.d3c[1] = 0;
        spawnRec[4].snd.d3c[2] = 0;
        spawnRec[4].snd.d3c[3] = 0;
        spawnRec[4].snd.d3c[4] = 0;
        spawnRec[4].snd.d3c[5] = 0;
        spawnRec[4].snd.d3c[6] = 0;
        spawnRec[4].snd.d3c[7] = 0;
        spawnRec[4].snd.d3c[8] = 0;
        spawnRec[4].snd.d3c[9] = 0;
        spawnRec[4].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[4].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 004417DC
        }

        // -- group 5: rec[6]  (OG 0x004417DE..0x004418F3) -- sndPitHum / s_dirPitSHum
        *(sCarD6  *) &spawnRec[6].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x004417ED
        *(sCarD6  *) &spawnRec[6].who  = *(const sCarD6 *) &sndPitHum;                      // 0x004417FF
        *(sCarD32 *) &spawnRec[6].dir  = *(const sCarD32 *) &s_dirPitSHum;                // 0x00441812
        new ((void *) &spawnRec[6].snd.name) String24;                             // 0x0044181B  0x004A2170
        spawnRec[6].snd.f18 = 1.0f;
        spawnRec[6].snd.f1c = 1.0f;
        spawnRec[6].snd.f20 = 1.0f;
        spawnRec[6].snd.d24 = 0;
        spawnRec[6].snd.d28 = 1;
        spawnRec[6].snd.d2c = 1;
        spawnRec[6].snd.d30 = 5;
        spawnRec[6].snd.f34 = 30.0f;
        spawnRec[6].snd.f38 = 150.0f;
        spawnRec[6].snd.d3c[0] = 0;
        spawnRec[6].snd.d3c[1] = 0;
        spawnRec[6].snd.d3c[2] = 0;
        spawnRec[6].snd.d3c[3] = 0;
        spawnRec[6].snd.d3c[4] = 0;
        spawnRec[6].snd.d3c[5] = 0;
        spawnRec[6].snd.d3c[6] = 0;
        spawnRec[6].snd.d3c[7] = 0;
        spawnRec[6].snd.d3c[8] = 0;
        spawnRec[6].snd.d3c[9] = 0;
        spawnRec[6].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[6].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 004418E7
        }

        // -- group 6: rec[8]  (OG 0x004418E9..0x00441A01) -- sndPitAddBrick / s_dirNewBrick
        *(sCarD6  *) &spawnRec[8].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x004418F8
        *(sCarD6  *) &spawnRec[8].who  = *(const sCarD6 *) &sndPitAddBrick;                      // 0x0044190D
        *(sCarD32 *) &spawnRec[8].dir  = *(const sCarD32 *) &s_dirNewBrick;                // 0x00441920
        new ((void *) &spawnRec[8].snd.name) String24;                             // 0x00441929  0x004A2170
        spawnRec[8].snd.d28 = 1;
        spawnRec[8].snd.d2c = 1;
        spawnRec[8].snd.f18 = 1.0f;
        spawnRec[8].snd.f1c = 1.0f;
        spawnRec[8].snd.f20 = 1.0f;
        spawnRec[8].snd.d24 = 0;
        spawnRec[8].snd.d30 = 5;
        spawnRec[8].snd.f34 = 30.0f;
        spawnRec[8].snd.f38 = 150.0f;
        spawnRec[8].snd.d3c[0] = 0;
        spawnRec[8].snd.d3c[1] = 0;
        spawnRec[8].snd.d3c[2] = 0;
        spawnRec[8].snd.d3c[3] = 0;
        spawnRec[8].snd.d3c[4] = 0;
        spawnRec[8].snd.d3c[5] = 0;
        spawnRec[8].snd.d3c[6] = 0;
        spawnRec[8].snd.d3c[7] = 0;
        spawnRec[8].snd.d3c[8] = 0;
        spawnRec[8].snd.d3c[9] = 0;
        spawnRec[8].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[8].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 004419F5
        }

        // -- group 7: rec[5]  (OG 0x004419F7..0x00441B0F) -- sndBrickLost / s_dirNewBrick2
        *(sCarD6  *) &spawnRec[5].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x00441A06
        *(sCarD6  *) &spawnRec[5].who  = *(const sCarD6 *) &sndBrickLost;                      // 0x00441A1B
        *(sCarD32 *) &spawnRec[5].dir  = *(const sCarD32 *) &s_dirNewBrick2;                // 0x00441A2E
        new ((void *) &spawnRec[5].snd.name) String24;                             // 0x00441A37  0x004A2170
        spawnRec[5].snd.f18 = 1.0f;
        spawnRec[5].snd.f1c = 1.0f;
        spawnRec[5].snd.f20 = 1.0f;
        spawnRec[5].snd.d24 = 0;
        spawnRec[5].snd.d28 = 1;
        spawnRec[5].snd.d2c = 1;
        spawnRec[5].snd.d30 = 5;
        spawnRec[5].snd.f34 = 30.0f;
        spawnRec[5].snd.f38 = 150.0f;
        spawnRec[5].snd.d3c[0] = 0;
        spawnRec[5].snd.d3c[1] = 0;
        spawnRec[5].snd.d3c[2] = 0;
        spawnRec[5].snd.d3c[3] = 0;
        spawnRec[5].snd.d3c[4] = 0;
        spawnRec[5].snd.d3c[5] = 0;
        spawnRec[5].snd.d3c[6] = 0;
        spawnRec[5].snd.d3c[7] = 0;
        spawnRec[5].snd.d3c[8] = 0;
        spawnRec[5].snd.d3c[9] = 0;
        spawnRec[5].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[5].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 00441B03
        }

        // -- group 8: rec[7]  (OG 0x00441B05..0x00441C1F) -- sndChassisBroken / s_dirDelete
        *(sCarD6  *) &spawnRec[7].name = *(const sCarD6 *) ((char *) this + 0x10);   // 0x00441B14
        *(sCarD6  *) &spawnRec[7].who  = *(const sCarD6 *) &sndChassisBroken;                      // 0x00441B29
        *(sCarD32 *) &spawnRec[7].dir  = *(const sCarD32 *) &s_dirDelete;                // 0x00441B3C
        new ((void *) &spawnRec[7].snd.name) String24;                             // 0x00441B45  0x004A2170
        spawnRec[7].snd.d28 = 1;
        spawnRec[7].snd.d2c = 1;
        spawnRec[7].snd.f18 = 1.0f;
        spawnRec[7].snd.f1c = 1.0f;
        spawnRec[7].snd.f20 = 1.0f;
        spawnRec[7].snd.d24 = 0;
        spawnRec[7].snd.d30 = 5;
        spawnRec[7].snd.f34 = 30.0f;
        spawnRec[7].snd.f38 = 150.0f;
        spawnRec[7].snd.d3c[0] = 0;
        spawnRec[7].snd.d3c[1] = 0;
        spawnRec[7].snd.d3c[2] = 0;
        spawnRec[7].snd.d3c[3] = 0;
        spawnRec[7].snd.d3c[4] = 0;
        spawnRec[7].snd.d3c[5] = 0;
        spawnRec[7].snd.d3c[6] = 0;
        spawnRec[7].snd.d3c[7] = 0;
        spawnRec[7].snd.d3c[8] = 0;
        spawnRec[7].snd.d3c[9] = 0;
        spawnRec[7].snd.d3c[10] = 0;
        {
            String24 emptyTmp((const char *) 0x0053EA54);   // the shared "Empty" temp
            *(sCarD6 *) &spawnRec[7].snd.name = *(const sCarD6 *) &emptyTmp;   // OG 00441C13
        }

        // ---- 0x00441C15..0x00441F7B  phase 7: the sound-system handoff ----
        // MEASURED census of this block (byte-decode of the retail bytes, not the packet summary):
        // FIFTY-TWO vcalls -- 9 x slot13(+0x34) + 9 x slot17(+0x44) + 9 x +0x18 + 9 x +0x1C +
        // 9 x +0x8 + 7 x +0x38. pkt4 section 2 labels this range "38 indirect vtable calls"; the
        // histogram in its own section 4 (9/9/8+1/8/8/7) sums to 52, so 38 is a miscount in the
        // packet. Recorded here rather than repeated.
        // The nine slot13 arguments are NOT in array order. Record base is [email protected],
        // stride 0x118, and the measured argument order is index 3,0,1,2,4,6,8,5,7 -- a source-order
        // fact, kept verbatim.
        snd->slot13(&spawnRec[3], this, 0);   // 0x00441C22  arg at [email protected] = index 3
        snd->slot13(&spawnRec[0], this, 0);   // 0x00441C34  [email protected]
        snd->slot13(&spawnRec[1], this, 0);   // 0x00441C46  [email protected]
        snd->slot13(&spawnRec[2], this, 0);   // 0x00441C58  [email protected]
        snd->slot13(&spawnRec[4], this, 0);   // 0x00441C6A  [email protected]
        snd->slot13(&spawnRec[6], this, 0);   // 0x00441C7C  [email protected]
        snd->slot13(&spawnRec[8], this, 0);   // 0x00441C8E  [email protected]
        snd->slot13(&spawnRec[5], this, 0);   // 0x00441CA0  [email protected]
        snd->slot13(&spawnRec[7], this, 0);   // 0x00441CB2  [email protected]

        // 0x00441CB5..0x00441D69 -- one sound object per sound name. The name temporaries are the nine
        // String24 locals built at 0x00440F1A..0x00440FA4 (their slots, minus the push in flight at
        // each ctor site, are exactly the nine arguments of these calls: 0xBC, 0xD4, 0x30, 0x48, 0x60,
        // 0x18, 0x168, 0x138, 0x150). NOTE the first two stores are SWAPPED relative to the build
        // order: Rev lands at +0x270 (index 1) and Idle at +0x26C (index 0). Index = (off - 0x26C)/4.
        this->soundObjects[1] = snd->slot17(&sndRev, this);            // 0x00441CC5 -> +0x270
        this->soundObjects[0] = snd->slot17(&sndIdle, this);           // 0x00441CDB -> +0x26C
        this->soundObjects[2] = snd->slot17(&sndSkid, this);           // 0x00441CEE -> +0x274
        this->soundObjects[3] = snd->slot17(&sndWhoosh, this);         // 0x00441D01 -> +0x278
        this->soundObjects[4] = snd->slot17(&sndBoom, this);           // 0x00441D14 -> +0x27C
        this->soundObjects[5] = snd->slot17(&sndPitHum, this);         // 0x00441D27 -> +0x280
        this->soundObjects[6] = snd->slot17(&sndPitAddBrick, this);    // 0x00441D3D -> +0x284
        this->soundObjects[7] = snd->slot17(&sndBrickLost, this);      // 0x00441D53 -> +0x288
        this->soundObjects[8] = snd->slot17(&sndChassisBroken, this);  // 0x00441D69 -> +0x28C

        // 0x00441D6F..0x00441F7B -- per-object configuration, in retail order. Every call RELOADS the
        // handle from this+0x26C..+0x28C (`mov ecx,[ebp+...]` immediately before each `mov edx,[ecx]`),
        // so each line spells the field access again rather than caching a pointer.
        this->soundObjects[0]->SetVol(0.0f, 0.0f);   // 0x00441D7B
        this->soundObjects[0]->slot7(0.0f);         // 0x00441D88
        this->soundObjects[0]->slot2(0x5C0);        // 0x00441D98
        this->soundObjects[1]->SetVol(0.0f, 0.0f);   // 0x00441DA7
        this->soundObjects[1]->slot7(0.0f);         // 0x00441DB4
        this->soundObjects[1]->slot2(0x5C0);        // 0x00441DC4
        this->soundObjects[2]->SetVol(0.0f, 0.0f);   // 0x00441DD3
        this->soundObjects[2]->slot7(0.0f);         // 0x00441DE0
        this->soundObjects[2]->slot2(0x580);        // 0x00441DF0
        this->soundObjects[2]->Stop();              // 0x00441DFB
        this->soundObjects[3]->SetVol(0.7f, 0.7f);   // 0x00441E10  3F333333h x2
        this->soundObjects[3]->slot7(1.0f);         // 0x00441E20  3F800000h
        this->soundObjects[3]->slot2(0x5C0);        // 0x00441E30
        this->soundObjects[3]->Stop();              // 0x00441E3B
        this->soundObjects[4]->SetVol(0.7f, 0.7f);   // 0x00441E50
        this->soundObjects[4]->slot7(1.0f);         // 0x00441E60
        this->soundObjects[4]->slot2(0x1C0);        // 0x00441E70
        this->soundObjects[4]->Stop();              // 0x00441E7B
        this->soundObjects[5]->SetVol(0.7f, 0.7f);   // 0x00441E90
        this->soundObjects[5]->slot7(1.0f);         // 0x00441EA0
        this->soundObjects[5]->slot2(0x580);        // 0x00441EB0
        this->soundObjects[5]->Stop();              // 0x00441EBB
        this->soundObjects[6]->SetVol(0.9f, 0.9f);   // 0x00441ED0  3F666666h x2
        this->soundObjects[6]->slot7(1.0f);         // 0x00441EE0
        this->soundObjects[6]->slot2(0x180);        // 0x00441EF0
        this->soundObjects[6]->Stop();              // 0x00441EFB
        this->soundObjects[7]->SetVol(0.9f, 0.9f);   // 0x00441F10
        this->soundObjects[7]->slot7(1.0f);         // 0x00441F20
        this->soundObjects[7]->slot2(0x180);        // 0x00441F30
        this->soundObjects[7]->Stop();              // 0x00441F3B
        this->soundObjects[8]->SetVol(0.9f, 0.9f);   // 0x00441F50
        this->soundObjects[8]->slot7(1.0f);         // 0x00441F60
        this->soundObjects[8]->slot2(0x180);        // 0x00441F70
        this->soundObjects[8]->Stop();              // 0x00441F7B
    }

    // ---- 0x00441F82..0x0044203B  PHASE 8: base init, shield hook, physics reset ----
    // The BASE-class init is NOT at the top of the body: retail calls cCar::InitialiseObject here, AFTER
    // the guarded block, and this is the only call to 0x004C7CB0 in the function (pkt4 section 2).
    // The `xor ebx,ebx` at 0x00441F7E (last instruction of the guarded block) and the
    // `mov [esp+14h],ebx` at 0x00442044 are the SAME zero: retail materialises the loop counter's zero
    // once and pushes THAT register as the 0.0f argument at 0x00441FA1, which is why the push reads as a
    // register and not as an immediate.
    cCar::InitialiseObject();                                 // 0x004C7CB0, view include/Car.h:27
    if (bodyRan == 1) {                                       // 0x00441F87 `cmp [esp+10h],1 / jne`
        if (((sShieldCheck *) this->racer)->IsActive() == 1) { // 0x00441F94 -> 0x0044B060
            // CanHaveShield: sShieldCheck::IsActive IS 0x0044B060 (include/LegoCarBricks.h:32) and the
            // oracle name is cLegoRacer::CanHaveShield (include/LegoRacer.h:63). include/LegoRacer.h is
            // not in this TU's closure, so the sibling TU's view is used rather than adding an include.
            gTheGameManager.AddToShieldAnimator(              // 0x00441FA8 -> 0x0045E930
                *(cRenderObject **) ((char *) this + 0x48), 0.0f);   // 0x00441F9E, inherited cCar +0x48
        }
    }
    ((cCarBrickManagerVT *) this->brickManager)->slot2();     // 0x00441FB5 `call [edx+10h]`

    // 0x00441FB8..0x0044203B -- reset the physics sub-object at +0x58. Its vptr is stored there by the
    // ctor (0x0044092A), so the receiver is `lea esi,[ebp+58h]` and the two vcalls are [eax+20h] /
    // [edx+24h]. The temporaries are frame slots [esp+0ACh] (16 bytes: 0,0,0,1.0f) and [esp+0ECh]
    // (12 bytes: 0,0,0). NOTE the reference to the 12-byte one is pushed at 0x00441FF6 BEFORE its three
    // stores at 0x00441FF9..0x0044200F, and that push is exactly why the stores print as +F0/+F4/+F8 --
    // ESP has already moved by 4. The 16-byte one has x/y/z written through the scratch slots
    // [esp+30h]/[esp+34h]/[esp+38h] (store, reload, store) while the fourth dword is a direct immediate;
    // that asymmetry is VC6's choice for a three-zero group and is residual for this row.
    {
        cPhysResetVT *phys = (cPhysResetVT *) ((char *) this + 0x58);  // 0x00441FD7 `lea esi,[ebp+58h]`
        Quaternion upright;                                // [esp+0ACh] 0x00441FB8..0x00442021
        upright.x = 0.0f; upright.y = 0.0f; upright.z = 0.0f; upright.w = 1.0f;
        Vector origin(0.0f, 0.0f, 0.0f);                   // [esp+0ECh] 0x00441FF9..0x0044200F
        phys->SetPosition(origin);                         // 0x0044202C `call [eax+20h]`
        phys->SetOrientation(upright);                     // 0x0044203B `call [edx+24h]`
    }

    // ---- 0x0044203E..0x0044209B  re-seed the descriptor, the 0.3f default and the +0x208 record ----
    // The descriptor POINTER is recomputed from scratch here -- 0x00442051..0x0044206A repeats the
    // `kind * 209` LEA/SHL ladder of 0x00440C0E..0x00440C1F instruction for instruction -- and re-stored
    // to +0x1D0, and `this->racer` is LOADED TWICE (0x0044203E and 0x00442051) rather than cached.
    // Spelled the same way: retail re-reads, so this does too.
    *(int *) ((char *) this + 0xF4) = ((int *) this->racer)[0x60 / 4];  // 0x00442048/0x0044204B (+0xF4 inherited, TODO)
    int kind2 = ((int *) this->racer)[0x58 / 4];                        // 0x00442057
    sCarKindDesc *kd = (sCarKindDesc *) &g_kindTable53e3c0[kind2 * 209 + 0xDB];
    this->f_224 = 0.3f;                                   // 0x00442071
    this->kindDescriptor = kd;                            // 0x0044207D
    *(Vector *) this->rec_208 = *(Vector *) ((char *) kd + 0x1C);   // 0x00442086..0x00442099 (3 dwords)

    // ---- 0x0044209C..0x00442355  PHASE 9: the second counted loop (EBX = 0..3) ----
    // `inc ebx / cmp ebx,4 / mov [esp+14h],ebx / jb 0044209C` at 0x00442348..0x00442350, i.e. a
    // bottom-tested four-trip loop like phase 2's, but with the index spilled to a frame slot.
    for (wheelIdx = 0; wheelIdx < 4; wheelIdx++) {
        sCarKindDesc *d = (sCarKindDesc *) this->kindDescriptor;  // 0x0044209C, one load per iteration
        char *wheel = (char *) this->wheels[wheelIdx];            // 0x004420A2 `[ebp+ebx*4+1C0h]`
        int n = d->kindId;                                        // 0x004420A9
        float u, v;

        // 0x004420A9..0x00442124 -- the descriptor range test (`cmp ecx,2 / jl` then `cmp ecx,8 / jg`,
        // BOTH bounds inclusive) picks between two FOUR-ARM switches on the index. The arms are SHARED
        // between the two switches -- the tails at 0x0044210D and 0x004420E9 are entered from both -- so
        // the four arm bodies below repeat verbatim with a different index-to-arm mapping, and the
        // mapping really does swap between the two branches. Values are the four sign combinations of
        // (f10,f04) and (f18,f0C); `u` lands at [esp+18h], the reload of [eax+8] at [esp+1Ch], `v` at
        // [esp+20h].
        if (n >= 2 && n <= 8) {
            switch (wheelIdx) {
            case 0:  u = d->f10 + d->f04; v = d->f18 + d->f0C; break;  // 0x0044210D + 0x00442117
            case 1:  u = d->f04 - d->f10; v = d->f0C - d->f18; break;  // 0x004420C1 + 0x004420CE
            case 2:  u = d->f10 + d->f04; v = d->f0C - d->f18; break;  // 0x004420E9
            default: u = d->f04 - d->f10; v = d->f18 + d->f0C; break;  // 0x004420C1 + 0x00442117
            }
        } else {
            switch (wheelIdx) {
            case 0:  u = d->f04 - d->f10; v = d->f18 + d->f0C; break;  // 0x004420E1 -> 0x00442113/117
            case 1:  u = d->f10 + d->f04; v = d->f18 + d->f0C; break;  // 0x0044210D + 0x00442117
            case 2:  u = d->f04 - d->f10; v = d->f0C - d->f18; break;  // 0x004420FB
            default: u = d->f10 + d->f04; v = d->f0C - d->f18; break;  // 0x004420E9
            }
        }
        int rec298 = d->i08;                            // 0x0044211D `mov eax,[eax+8]`

        // 0x00442128..0x004421D7 -- a second FOUR-ARM switch on the index, over the three-dword group
        // that lands BOTH at wheel+0x2A0 and at the globals 0x0056E0CC..0x0056E0D4. In ADDRESS order the
        // DEFAULT arm comes FIRST (0x00442133) and index 0 LAST (0x004421A8): MSVC built a decision tree
        // (`dec eax / je` three times), not a jump table, and gave every arm its OWN scratch triple
        // ([esp+30h], [esp+48h], [esp+60h], [esp+0D4h]) feeding one shared tail. The single `dir` below
        // is the honest C; whether VC6 splits it into four slot triples the way retail does is measured.
        Vector dir;
        switch (wheelIdx) {
        case 0:  dir = Vector( 0.8f, 0.0f,  1.5f); break;   // 0x004421A8  3F4CCCCD / 0 / 3FC00000
        case 1:  dir = Vector(-0.8f, 0.0f, -1.5f); break;   // 0x00442182  BF4CCCCD / 0 / BFC00000
        case 2:  dir = Vector( 0.8f, 0.0f, -1.5f); break;   // 0x0044215C  3F4CCCCD / 0 / BFC00000
        default: dir = Vector(-0.8f, 0.0f,  1.5f); break;   // 0x00442133  BF4CCCCD / 0 / 3FC00000
        }

        // Retail order: the direction triple to wheel+0x2A0..0x2A8, then the three scalars into
        // wheel+0x294/0x298/0x29C, and only THEN the same triple to the globals -- the globals are the
        // last use of `dir`, and they keep the value from the LAST iteration only.
        *(Vector *) (wheel + 0x2A0) = dir;               // 0x004421E8..0x004421ED
        *(float *) (wheel + 0x294) = u;                  // 0x004421F6  (the +0x294 group is WHEEL
                                                        // relative -- ESI = wheels[wheelIdx], see the
                                                        // citation-void note at include/LegoCar.h:152)
        *(int *) (wheel + 0x298) = rec298;               // 0x00442200
        *(float *) (wheel + 0x29C) = v;                  // 0x00442207
        *(Vector *) 0x0056E0CC = dir;                    // 0x0044220A..0x00442215

        ((cWheelNotifyVT *) wheel)->postLinkNotify();    // 0x0044221F `call [edx+10h]`
        ((cObjectLinkVT *) wheel)->LinkToParent((cObject *) this, 0);   // 0x00442227 -> 0x004A3040, ret 8

        // 0x0044222C..0x004422AB -- only when the per-wheel record set was built (b_248, the ONLY other
        // writer of which is 0x00440DBA). The object at wheel+0x60 keeps a clamp counter at +0x14 and a
        // block pointer at +0x0C; the block is stamped with the record for THIS index, then zeroed and
        // given 0.5f / 0.2f. Retail RE-LOADS [eax+0Ch] before every use (0x00442256, 0x00442297,
        // 0x004422A1) instead of caching it, and materialises the three zeros as a Vector TEMPORARY at
        // [esp+0BCh..0C4h] and copies it memberwise (0x00442259..0x00442294) -- a plain `p->x = 0.0f`
        // spelling gives three direct zero stores instead, so the temporary is the shape that matches.
        if (this->b_248) {
            int *ro = *(int **) (wheel + 0x60);
            if (ro[0x14 / 4] < 1) {                      // 0x00442244 `cmp [eax+14h],1 / jge`
                void *rec = this->wheelRecords[wheelIdx]; // 0x00442249 (loaded BEFORE the two stores)
                ro[0x14 / 4] = 1;                         // 0x00442250
                ro[0x0C / 4] = (int) rec;                 // 0x00442253
            }
            *(Vector *) *(void **) (wheel + 0x60 + 0x0C) = Vector(0.0f, 0.0f, 0.0f);
            *(float *) ((char *) *(void **) (wheel + 0x60 + 0x0C) + 0x0C) = 0.5f;   // 0x0044229A
            *(float *) ((char *) *(void **) (wheel + 0x60 + 0x0C) + 0x10) = 0.2f;   // 0x004422A4
        }

        // 0x004422B6..0x00442303 -- the shield hook AGAIN, this time for the WHEEL's render object, and
        // gated on THREE things: this body ran, the descriptor count is <= 8, and the renderer says
        // shadow volumes are on. Retail keeps the constant 1 in EDI (0x0044223D / 0x004422B1) and
        // compares against it; the descriptor count is RE-READ from +0x1D0 (0x004422BC), not cached.
        if (bodyRan == 1) {
            if (*(int *) this->kindDescriptor <= 8) {
                if (((cRendererVT *) gpRenderer)->UsesShadowVolumes() == 1) {   // 0x004422CF +0x190
                    ((cRenderObject *) *(void **) (wheel + 0x48))
                        ->SetShadowable(1, 0, 1);         // 0x004422E0 -> 0x004AA260
                }
            }
            if (((sShieldCheck *) this->racer)->IsActive() == 1) {   // 0x004422EB -> 0x0044B060
                gTheGameManager.AddToShieldAnimator(      // 0x004422FF -> 0x0045E930
                    *(cRenderObject **) (wheel + 0x48), 0.0f);
            }
        }

        // 0x00442304..0x00442345 -- wheel+0xF4 = -4, then the bit edit. THE SHAPE IS LOAD-BEARING:
        // retail loads the flags word ONCE into EAX (0x00442319, after the `cmp eax,8` has already set
        // the flags it needs), modifies the REGISTER, stores it, and then TESTS THE REGISTER IT JUST
        // WROTE (`test al,8` at 0x00442339 / 0x00442324, with the branch taken only after the store at
        // 0x0044233B / 0x00442326). So the inner test is on the new value and there is no second load.
        // Both arms merge into the SAME tail at 0x00442340 (`or eax,2000000h` + store).
        *(int *) (wheel + 0xF4) = -4;                     // 0x00442304
        unsigned int wf = *(unsigned int *) (wheel + 0x08);   // 0x00442319
        if (*(int *) this->kindDescriptor > 8) {          // 0x0044230E..0x0044231C, re-read
            if ((wf & 8u) == 0) {                         // 0x0044232D..0x00442335
                wf |= 8u;
                *(unsigned int *) (wheel + 0x08) = wf;    // 0x0044233B
                if ((wf & 8u) == 0) {                     // 0x00442339/0x0044233E -- re-test of the
                    wf |= 0x02000000u;                    //   register, not of the field
                    *(unsigned int *) (wheel + 0x08) = wf; // 0x00442345
                }
            }
        } else {
            if (wf & 8u) {                                // 0x0044231E..0x00442320
                wf &= ~8u;
                *(unsigned int *) (wheel + 0x08) = wf;    // 0x00442326
                if ((wf & 8u) == 0) {                     // 0x00442324/0x00442329
                    wf |= 0x02000000u;
                    *(unsigned int *) (wheel + 0x08) = wf; // 0x00442345 (the shared tail)
                }
            }
        }
    }

    // 0x00442356..0x00442363 -- the flag local's LAST use. Retail compares [esp+10h] against EDI (which
    // the loop set to 1 at 0x0044223D / 0x004422B1). ManageTextureAnimation takes the flag FIRST: the
    // pushes are `push eax` (0x00442361) then `push edi` (0x00442362), and the last push is the first
    // parameter -- so this is (1, this+0x48), not (0, ...).
    if (bodyRan == 1)
        ManageTextureAnimation(1, *(cRenderObject **) ((char *) this + 0x48));

    // ---- 0x00442368..0x004424A3  phase 10: the tail ----
    // 0x00442368..0x004423AA -- cross-link the four wheels in PAIRS: wheel[k]+0x27C gets its partner.
    // The pairs are (0,1) then (2,3) and every store RELOADS both pointers (the OG re-issues
    // `mov ecx,[ebp+1C0h]` etc. before each store), so nothing is cached here. +0x27C is a cLegoWheel
    // offset no header models (include/LegoWheel.h declares no data members), so it stays a raw
    // offset with the store address as its citation.
    *(int *) ((char *) this->wheels[0] + 0x27C) = (int) this->wheels[1];   // 0x00442368..0x00442374
    *(int *) ((char *) this->wheels[1] + 0x27C) = (int) this->wheels[0];   // 0x0044237A..0x00442386
    *(int *) ((char *) this->wheels[2] + 0x27C) = (int) this->wheels[3];   // 0x0044238C..0x00442398
    *(int *) ((char *) this->wheels[3] + 0x27C) = (int) this->wheels[2];   // 0x0044239E..0x004423AA

    // 0x004423B0..0x004423EA -- the racer's parameters. retail loads the racer pointer ONCE into EAX
    // (0x004423B0) and reads +0x7C/+0x74/+0x78 off it; the first read is DOUBLED by
    // `fadd st(0),st`, which is what VC6 emits for x + x (a `* 2.0f` spelling draws an fmul instead --
    // measured), so the addition spelling is the one that matches the bytes.
    this->i_1dc = -1;                                      // 0x004423B8
    this->m_groundedWheels = 0;                            // 0x004423C2
    this->i_1e0 = 0;                                       // 0x004423C8
    float rr = *(float *) ((char *) this->racer + 0x7C);   // 0x004423CE  fld [eax+7Ch]
    this->f_218 = rr + rr;                                 // 0x004423D1 fadd st(0),st / 0x004423D8 fstp
    // RESIDUAL, MEASURED 2026-10-17 (imp5), NOT source-order: VC6 turns the two plain float copies
    // below into `mov ecx,[eax-112] / mov [ebp+540],ecx` pairs while retail keeps
    // `fld [eax+74h] / fstp [ebp+21Ch]`, and it also hoists `add eax,0E4h` to directly after the
    // `fadd` instead of retail's 0x00442435. Moving this statement to the END of phase 10 was tried
    // and measured WORSE (skeleton 41.8 vs 42.2) without changing either shape, so both are left as
    // compiler-choice residue: the copy form is VC6's /O2 float-copy folding and the hoist is its
    // scheduler. Six instructions of the ~80-instruction tail.
    this->f_21c = *(float *) ((char *) this->racer + 0x74);// 0x004423DE..0x004423E1
    this->f_220 = *(float *) ((char *) this->racer + 0x78);// 0x004423E7..0x004423EA

    // 0x004423F0..0x00442416 -- the four handling defaults then the seeded float. 15.0f is stored
    // TWICE and retail materialises it once into ECX (0x004423D3) and reuses it, which is what VC6
    // does with a repeated literal; 3.0f/12.0f appear once each and stay immediate stores.
    this->f_2b8 = 3.0f;                                    // 0x004423F0
    this->f_2b4 = 12.0f;                                   // 0x004423FA
    this->f_2b0 = 15.0f;                                   // 0x00442404
    this->chassisHp = 15.0f;                               // 0x0044240A  (+0x2BC)
    this->f_240 = 5.0f;                                    // 0x00442410 -- `mov ecx,ds:[00531590h]`
                                                           // and 0x00531590 holds 5.0f in the retail
                                                           // .rdata (bytes 00 00 A0 40), which is why
                                                           // the store reads a pool dword and not an
                                                           // immediate.
    // 0x0044241C..0x0044246A -- 12.0f divided by the brick count. The brick manager is at +0x298 and
    // its count is +0x60 (include/LegoCarBricks.h:114 `m_brickCount`). retail tests the loaded value
    // against zero and re-stores zero on the equal path (`cmp ecx,edx / mov [esp+10h],ecx / jne /
    // mov [esp+10h],edi`) -- a redundant normalisation, kept because the bytes show it. The quotient
    // then sits in ST(0) across FOUR integer stores before the `fstp`, so the division is written
    // first and its result stored last.
    int nBricks = ((cCarBrickManager *) this->brickManager)->m_brickCount;   // 0x0044241C/0x00442422
    float scale = 12.0f / (float) (nBricks != 0 ? nBricks : 0);  // 0x0044242B fild, 0x0044244C fdivr
                                                                // [00530928h] = 12.0f
    this->f_2a4 = 0;                                       // 0x0044243A
    this->m_surfaceProps = &this->racer->m_surfaceFX;       // 0x00442435..0x00442440
                                                           // +0x1D4 is typed float in
                                                           // include/LegoCar.h:93 but retail stores a
                                                           // POINTER here, hence the raw store. TODO
                                                           // (spine): the field type is wrong.
    this->f_2a8 = 0.0f;                                    // 0x00442452
    this->f_2ac = 0.0f;                                    // 0x00442458
    this->f_230 = 0.0f;                                    // 0x0044245E
    this->f_22c = 0.0f;                                    // 0x00442464
    this->f_2c0 = scale;                                   // 0x0044246A  fstp

    // 0x00442446 + 0x00442470..0x00442495 -- the last float of the body, from the +0x294 object:
    //     (p[+0x20] - p[+0x14]) * 0.15f, stored, then clamped down to 1.0f if it exceeds 1.0.
    // 0x0052FA14 = 0.15f and 0x0052F2D0 = 1.0f in the retail .rdata. The clamp keeps the `fst`
    // (store WITHOUT pop) shape: retail stores the value, leaves it in ST(0) for the `fcomp`, and only
    // overwrites the field on the taken path -- which is what a separate assignment plus a comparison
    // of the same local compiles to.
    void *src294 = this->brickSource;                      // 0x00442446 `mov eax,[ebp+00000294h]`
    float clamp = (*(float *) ((char *) src294 + 0x20)     // 0x00442470 fld [eax+20h]
                 - *(float *) ((char *) src294 + 0x14))    // 0x00442473 fsub [eax+14h]
                 * 0.15f;                                  // 0x00442476 fmul [0052FA14h]
    this->f_244 = clamp;                                   // 0x0044247C fst (NOT fstp)
    if (clamp > 1.0f) {                                    // 0x00442482 fcomp [0052F2D0h] + fnstsw
        this->f_244 = 1.0f;                                // 0x0044248F  (taken when ST > 1.0)
    }
    // 0x00442499..0x004424A3 is the single epilog (pop edi/esi/ebp/ebx, add esp,1300h, ret) and needs
    // no source. Phases 8 and 9 (0x00441F82..0x00442355) remain unwritten between phase 7 and this.
}
