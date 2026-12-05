// Wheel.cpp — cWheel. PS2 twin Wheel.cpp / cWheel. Backend base.

#include "Wheel.h"
#include "Car.h"

extern "C" double sin(double);
extern "C" double cos(double);
extern "C" double sqrt(double);

extern int g_tick549bb8;         // 0x00549bb8 PAL cAtomPhysics::UniqueFrameID
extern float g_timeStep5790d4;   // 0x005790d4 PAL cMobilePhysics::DeltaTime
#include "Maths.h"   // Vector (the +0x240/+0x268 fields are Vector value-type assignments)
#include "CollisionSystem.h"   // cCollisionInfo::flags (PreventCollisionImpulse) + the engine operator
                               // new (OG 0x004a4190) and placement new, formerly declared locally here

// File-scope 2*PI global with a DYNAMIC initializer (OG 0x004cc810, 0xf bytes:
// `fld <pi>; fadd st,st; fstp <gWheelTwoPi>`). Same construction as gSplineSkeletonTwoPi in
// src/splineskeleton/SplineSkeleton.cpp (0x004d6af0, byte-matched): `PI` being an extern const is what
// forces the doubling to run at load time instead of folding to a literal.
//
// DEFINED HERE, BEFORE gRegisterWheel, TO PRESERVE THE OG'S INITIALISER ORDER: the image runs this one
// at 0x004cc810 and the cRegisterWheel initialiser at 0x004cd730, and MSVC numbers the `$E` thunks by
// definition order within the object file.
//
// The OG loads its pi from 0x00536804 -- this TU's OWN copy of the constant (it reads 0x40490fdb) --
// not the copy Maths.h declares; the emitted instruction is identical either way because the operand is
// a masked reloc, so the spine PI is reused rather than inventing a second symbol. The name is
// [inferred]: LR2.MAP does not name the object. Destination 0x0067b6ac.
float gWheelTwoPi = PI + PI;   // 0x0067b6ac

// PC 0x004cca50, PAL 0x00221e40.
cCar *cWheel::GetpCar()
{
    return static_cast<cCar *>(m_objParent);
}

// PC 0x004ccb10, PAL 0x00221f70.
int cWheel::PreparePhysics()
{
    if (m_objParent != m_requestedParent) {
        Vector offset = m_wheelOffset;
        if (m_objParent)
            UnlinkFromParent(1);
        LinkToParent(m_requestedParent, 1);
        m_wheelOffset = offset;
    }

    cCar *car = GetpCar();
    if (!m_objParent)
        return MobilePhysics()->StandardPreparePhysics();

    if (m_lastContactFrame != g_tick549bb8) {
        if (!m_grounded) {
            ++m_contactAge;
            return 0;
        }
        m_grounded = 0;
        m_contactAge = 0;
        if (car)
            car->m_i1b4 &= ~m_i238;
        return 0;
    }

    if (m_grounded) {
        ++m_contactAge;
    } else {
        m_grounded = 1;
        m_contactAge = 0;
        if (car)
            car->m_i1b4 |= m_i238;
    }
    m_passiveForce.pts[0].CacheWorldRelPos();
    m_passiveForce.pts[1].CacheWorldRelPos();
    return 0;
}

// PC 0x004ccc40, PAL 0x002220b0.
int cWheel::UpdatePhysics()
{
    if (!m_objParent)
        return MobilePhysics()->StandardUpdatePhysics();

    cCar *car = GetpCar();
    if (car->m_killMotionTime > 0.0f)
        ZeroKineticEnergy();

    if (!(car->m_i1b4 & m_i238)) {
        MoveTheWheel(m_restLength, 0.0f);
        m_contactOwner = 0;
        m_f284 = 0.0f;
        if (car->DetachWheels())
            UnlinkFromParent(0);
    } else {
        cAtomPhysics *body = m_objParent->m_physics;
        const Vector &localSpringAxis = m_suspensionAxis;
        Vector springAxis = localSpringAxis;
        springAxis *= *body->GetRotationMat();

        int groundIndex = 0;
        if (m_passiveForce.pts[0].m_body == body)
            groundIndex = 1;
        m_contactOwner = m_passiveForce.pts[groundIndex].m_body->m_owner;
        Vector contact;
        m_passiveForce.pts[groundIndex].GetWorldPos(contact);

        Vector mount = m_wheelOffset;
        mount *= *body->GetRotationMat();
        mount += *body->GetPosition();
        mount.x -= contact.x;
        mount.y -= contact.y;
        mount.z -= contact.z;
        float length = springAxis.x * mount.x + springAxis.y * mount.y + springAxis.z * mount.z;
        float maxLength = m_restLength + m_restLength;
        if (length > maxLength)
            length = maxLength;
        if (length < 0.0f)
            length = 0.0f;

        Vector groundVelocity;
        m_passiveForce.pts[groundIndex].GetWorldVel(groundVelocity);
        Vector mountVelocity;
        MobilePhysics()->GetOffsetFromParentVelWS(m_wheelOffset, mountVelocity);
        Vector velocity = mountVelocity;
        velocity.x -= groundVelocity.x;
        velocity.y -= groundVelocity.y;
        velocity.z -= groundVelocity.z;
        float springVelocity = velocity.x * springAxis.x + velocity.y * springAxis.y
                             + velocity.z * springAxis.z;
        float load = (length - m_restLength) * m_springRate + springVelocity * m_springDamping;
        if (load < 0.0f)
            load = 0.0f;
        else if (load > 20000.0f)
            load = 20000.0f;

        Vector normalForce(springAxis.x * load, springAxis.y * load, springAxis.z * load);
        if (!(normalForce.x * m_contactNormal.x + normalForce.y * m_contactNormal.y
              + normalForce.z * m_contactNormal.z > 0.0f)) {
            normalForce = Vector(0.0f, 0.0f, 0.0f);
            load = 0.0f;
            length = m_restLength;
        }

        float grip = m_tyreGrip;
        Quaternion orientation;
        GetWheelDirection(orientation, 0);
        orientation *= *body->GetQuaternion();
        Matrix rotation;
        rotation = orientation;

        Vector slip;
        m_passiveForce.GetWorldVelocityDiff(slip);
        slip.x *= -1.0f;
        slip.y *= -1.0f;
        slip.z *= -1.0f;
        Vector tread;
        tread.z = m_axleAxis.x * localSpringAxis.y - m_axleAxis.y * localSpringAxis.x;
        tread.x = m_axleAxis.y * localSpringAxis.z - m_axleAxis.z * localSpringAxis.y;
        tread.y = m_axleAxis.z * localSpringAxis.x - m_axleAxis.x * localSpringAxis.z;
        tread *= rotation;
        m_treadVelocity = tread;
        float treadSpeed = m_f260 * m_radius;
        m_treadVelocity.x *= treadSpeed;
        m_treadVelocity.y *= treadSpeed;
        m_treadVelocity.z *= treadSpeed;
        slip += m_treadVelocity;

        Vector friction(0.0f, 0.0f, 0.0f);
        float roadTorque = 0.0f;
        float normalSpeed = -(slip.x * m_contactNormal.x + slip.y * m_contactNormal.y
                            + slip.z * m_contactNormal.z);
        slip.x += normalSpeed * m_contactNormal.x;
        slip.y += normalSpeed * m_contactNormal.y;
        slip.z += normalSpeed * m_contactNormal.z;
        float slipSpeed = (float)sqrt(slip.x * slip.x + slip.y * slip.y + slip.z * slip.z);
        m_f284 = slipSpeed;
        if (slipSpeed > 0.0001f) {
            grip *= load;
            if (slipSpeed < 0.25f)
                grip *= slipSpeed * 4.0f;
            grip /= slipSpeed;
            friction.x = slip.x * grip;
            friction.y = slip.y * grip;
            friction.z = slip.z * grip;
            roadTorque = -((friction.x * tread.x + friction.y * tread.y
                          + friction.z * tread.z) * m_radius);
        }

        cMaterialPoint &wheel = m_passiveForce.pts[1 - groundIndex];
        Vector lever = wheel.m_pos;
        lever.y *= m_forceLeverScale;
        wheel.m_pos = lever;
        wheel.CacheWorldRelPos();

        int contactAge = m_contactAge;
        if (m_partnerWheel && m_partnerWheel->m_grounded)
            contactAge = (contactAge + m_partnerWheel->m_contactAge) >> 1;
        float frictionScale = contactAge * 0.1f;
        if (frictionScale > 1.0f)
            frictionScale = 1.0f;
        friction.x *= frictionScale;
        friction.y *= frictionScale;
        friction.z *= frictionScale;
        if (m_grounded) {
            m_passiveForce.m_force = normalForce;
            m_passiveForce.m_force += friction;
            m_passiveForce.ApplyForce(0);
        }

        MoveTheWheel(length, roadTorque);
        if (!car)
            return 1;
        if (car->DetachWheels())
            UnlinkFromParent(0);
    }
    return 1;
}

// PC 0x004cd2d0, PAL 0x00222870.
void cWheel::GetWheelDirection(Quaternion &direction, int relative)
{
    float steer = 0.0f;
    cCar *car = GetpCar();
    if (car)
        steer = car->GetSteerAngle(m_steerScale);

    Quaternion q;
    if (relative != 0) {
        if (m_i238 & 0x50)
            steer += PI;
        steer *= 0.5f;
        q.x = 0.0f;
        q.z = 0.0f;
        q.y = (float)sin(steer);
        q.w = (float)cos(steer);
        direction = q;
        return;
    }

    steer *= 0.5f;
    float s = (float)sin(steer);
    Matrix *rotation = car->MobilePhysics()->GetRotationMat();
    q.x = rotation->m[1];
    q.y = rotation->m[4];
    q.z = rotation->m[7];
    q.x *= s;
    q.y *= s;
    q.z *= s;
    q.w = (float)cos(steer);
    direction = q;
}

// PC 0x004cd3e0, PAL 0x002229c0. Advance the spring travel, steer, and wheel spin.
static inline float WheelAbs(float value)
{
    *(int *)&value &= 0x7fffffff;
    return value;
}

void cWheel::MoveTheWheel(float length, float roadTorque)
{
    float brake = 0.0f;
    float engine = 0.0f;
    cCar *car = GetpCar();
    if (car)
        brake = car->GetBrakeTorqueMagnitude(m_brakeTorqueScale);
    float speed = m_f260;
    brake = brake + WheelAbs(speed) + 100.0f;
    if (speed < 0.0f)
        brake = -brake;

    float frictionTorque = roadTorque - brake;
    if (car)
        engine = -car->GetEngineTorque(m_engineTorqueScale, speed);
    speed = m_f260 + g_timeStep5790d4 * m_invWheelInertia * engine;
    m_f260 = speed;
    float spin = speed + g_timeStep5790d4 * m_invWheelInertia * frictionTorque;
    if (speed >= 0.001f && spin < 0.001f)
        spin = -0.001f;
    if (speed <= -0.001f && spin > -0.001f)
        spin = 0.001f;
    m_f260 = spin;

    float angle = m_wheelAngle + spin * g_timeStep5790d4;
    m_wheelAngle = angle;
    if (angle > PI + PI)
        m_wheelAngle = angle - (PI + PI);
    if (m_wheelAngle < 0.0f)
        m_wheelAngle += PI + PI;
    angle = m_wheelAngle;
    if (m_i238 & 0x50)
        angle = PI + PI - angle;

    m_suspensionLength += (length - m_suspensionLength) * 0.125f;
    float displacement = -(m_suspensionLength - m_radius);
    Vector offset = m_suspensionAxis;
    offset.x *= displacement;
    offset.y *= displacement;
    offset.z *= displacement;
    offset += m_wheelOffset;
    m_relPos = offset;

    float halfAngle = angle * 0.5f;
    Quaternion roll = {(float)sin(halfAngle), 0.0f, 0.0f, (float)cos(halfAngle)};
    Quaternion direction;
    GetWheelDirection(direction, 1);
    direction *= roll;
    m_relQuat = direction;
}

// cWheel::GetObjectSize()  (OG 0x004cc930; PS2 cWheel::GetObjectSize) -- the object size.
int cWheel::GetObjectSize()
{
    return 0x294;
}

#define F(o)  (*(unsigned int *)((char *)this + (o)))

// cWheel::InitialiseObject()  (OG 0x004cc940, 0xcc; PS2 InitialiseObject__6cWheelFv 0x221d70, vtable slot 4) --
// run the cGeneralMobile base init, set the wheel's category bits (+0x08), clear the per-frame contact/force
// state, seed the ground-distance sentinels (+0x268/+0x26c/+0x270 = -100223.0) and copy +0x228 -> +0x264.
void cWheel::InitialiseObject()
{
    ((cGeneralMobile *)this)->InitialiseObject();   // cGeneralMobile::InitialiseObject 0x004bced0 (real base)
    F(0x08) = (F(0x08) & 0xffe03fff) | 0x2000;
    *(Vector *)((char *)this + 0x240) = Vector(0.0f, 0.0f, 0.0f);
    F(0x23c) = 0;
    F(0x258) = 0;
    F(0x25c) = 0;
    F(0x260) = 0;
    F(0x280) = 0;
    F(0x1f4) = 0;
    F(0x27c) = 0;
    F(0x278) = 0;
    F(0x274) = 0;
    F(0x284) = 0;
    F(0x264) = F(0x228);
    *(Vector *)((char *)this + 0x268) = Vector(-99999.0f, -99999.0f, -99999.0f);
}

// cRegisterWheel::MakeGameObj(int, void*)  (OG 0x004cd750, 0x25 bytes) — allocate a cWheel (0x294 = its
// GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x294.
void *cRegisterWheel::MakeGameObj(int version, void *initData)
{
    cWheel *obj = (cWheel *)::operator new(0x294);
    if (obj != 0)
        return new (obj) cWheel(*(sInitWheel *)initData);
    return 0;
}

// cWheel::cWheel(sInitWheel&)  (OG 0x004cc820) -- DOCUMENTED FLOOR, not a match candidate; its only job
// here is to force MSVC to emit cWheel's vtable so the `@88@` adjustor thunks 0x004cd780/0x004cd790 exist.
// The eObjType argument 9 is ATTESTED, not guessed: the OG encodes it literally as `6a 09` (push 9) at
// 0x004cc82d, feeding a stack temp that cGeneralMobileFadable::cGeneralMobileFadable (0x0043f8d0, called at
// 0x004cc836) takes BY VALUE -- the known eObjType-byval ctor floor family. The OG then constructs a
// cPassiveForceObject base at +0x18c (`lea ebx,[esi+18ch]` / call 0x004cd7c0), which Wheel.h deliberately
// does not model, so that part is absent here.
// auto_inline(off) is LOAD-BEARING: cRegisterWheel::MakeGameObj above is byte-matched and calls this ctor
// through placement new, so letting /O2 inline it would destroy that match.
#pragma auto_inline(off)
cWheel::cWheel(sInitWheel &init)
    : cGeneralMobileFadable(eObjType(9), &init)
{
}
#pragma auto_inline(on)

// cRegisterWheel::cRegisterWheel()  (OG 0x004cd730, 0x1a bytes; `ret` at 0x004cd749, then SIX `90` before
// cRegisterWheel::MakeGameObj at 0x004cd750 -- the +0x20 spacing, CONFIRMED FROM THE BYTES.)
// ORACLE: LR2.MAP 1697 places gRegisterWheel in `Wheel.cpp`, this TU; the .bss line at 23701 gives the
// object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// The nineteenth instance of the 0x1a registration idiom and the TENTH in the absolute-addressing encoding:
// `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is BACKWARD here (0x004cd73f - 0x1053f == 0x004bd200); direction carries no meaning.
//
// The pushed literal is at 0x0054aa98 and READS "cWheel".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// **THE MATCH CANNOT CONFIRM WHICH FUNCTION THIS IS EITHER.** Four of the five instructions are masked
// relocs, so every registration initialiser in the image byte-matches every other one (measured 37m).
// Identity here rests on FACTORY-0x20, the oracle TU, the decoded operands, and the COFF symbol +
// relocation tables -- NOT on the score.
//
// The runtime object address 0x0067b690 is taken from `mov ecx,<imm32>`, not from the .bss line. The stored
// vtable 0x005368bc is the REGISTRY's own; no cWheel vtable is involved and NO SLOTS WERE READ.
//
// Corroboration independent of the codegen: MakeGameObj at +0x20 opens `push 0x294` (imm32 form), the
// cWheel object size this file's byte-matched factory and cWheel::GetObjectSize both record.
extern int cRegisterWheel_vt;      // 0x005368bc -- slots NOT read

inline cRegisterWheel::cRegisterWheel()
    : cClassRegistration((char *)"cWheel")
{
}

cRegisterWheel gRegisterWheel;    // 0x0067b690

// cWheel::PreventCollisionImpulse(cCollisionInfo*)  (OG 0x004cca60, 0x16 bytes)
//
// The cLegoWheel twin (0x0044c040) plus one guard: only stamp the contact record when the wheel has a
// parent object. RESOLVED 30.11.2026 (U-1): the retail `[ecx-0x18]` is `this` = the +0x58 subobject of a
// slot-13 override, so the guard reads primary +0x40 = cObject::m_objParent.
//
// The `jz` SKIPS the store (it jumps when the guard word is zero), so the store is the fall-through.
int cWheel::PreventCollisionImpulse(cCollisionInfo *info)
{
    if (m_objParent)
        info->flags = 32;
    return 0;
}

// cWheel::ZeroKineticEnergy()  (OG 0x004cd6a0, 0x7f bytes; PS2 ZeroKineticEnergy__6cWheelFv 0x00222a90)
//
// Override of cMobilePhysics slot 19 (secondary-only virtual), so `this` is the +0x58 subobject: same
// shape as cCar::ZeroKineticEnergy 0x004c80d0 and the base 0x0042f240, with the trailing store to m_f260
// (+0x260, emitted [ecx+0x208]). BYTE-IDENTICAL since 30.11.2026 -- the former "96.8% scheduling floor"
// came from compiling it as a non-virtual primary-`this` member, not from the source shape.
void cWheel::ZeroKineticEnergy()
{
    Vector z(0.0f, 0.0f, 0.0f);
    m_angVel      = z;   // [ecx+0xcc] -- `this` is the +0x58 subobject (slot-19 override)
    m_vel         = z;   // [ecx+0xc0]
    m_angMomentum = z;   // [ecx+0xb4]
    m_linMomentum = z;   // [ecx+0xa8]
    m_f260 = 0.0f;       // [ecx+0x208] = +0x260
}
