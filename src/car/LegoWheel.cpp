// Lego Wheel.cpp - cLegoWheel. PS2 twin Lego Wheel.cpp / cLegoWheel. Backend base.

#include "LegoWheel.h"
#include "Wheel.h"   // base cWheel::InitialiseObject (0x004cc940)
#include "Car.h"
#include <math.h>

extern float g_timeStep5790d4;   // 0x005790d4 PAL cMobilePhysics::DeltaTime
extern int g_tick549bb8;         // 0x00549bb8 PAL cAtomPhysics::UniqueFrameID

static inline float LegoWheelAbs(float value)
{
    *(int *)&value &= 0x7fffffff;
    return value;
}

// PC 0x0044c750, PAL 0x00354400. LEGO wheels take motor torque only with a live contact.
void cLegoWheel::MoveTheWheel(float length, float roadTorque)
{
    float engine = 0.0f;
    cCar *car = GetpCar();
    float brake;
    if (car)
        brake = car->GetBrakeTorqueMagnitude(m_brakeTorqueScale);
    else
        brake = 0.0f;
    brake = brake + LegoWheelAbs(m_f260) + 100.0f;
    float speed = m_f260;
    if (speed < 0.0f)
        brake = -brake;

    float frictionTorque = roadTorque - brake;
    if (car)
        engine = -car->GetEngineTorque(m_engineTorqueScale, speed);
    if (m_grounded == 1)
        m_f260 = m_f260 + g_timeStep5790d4 * m_invWheelInertia * engine;
    speed = m_f260;
    float spin = speed + g_timeStep5790d4 * m_invWheelInertia * frictionTorque;
    if (speed >= 0.001f) {
        if (spin < 0.001f)
            spin = -0.001f;
    } else if (speed <= -0.001f && spin > -0.001f) {
        spin = 0.001f;
    }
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

    Vector offset = m_suspensionAxis;
    m_suspensionLength += (length - m_suspensionLength) * 0.125f;
    float displacement = -(m_suspensionLength - m_radius);
    offset.x *= displacement;
    offset.y *= displacement;
    offset.z *= displacement;
    offset += m_wheelOffset;
    m_relPos = offset;

    angle *= 0.5f;
    Vector wheelSpin((float)sin(angle), 0.0f, 0.0f);
    Quaternion roll = {wheelSpin.x, wheelSpin.y, wheelSpin.z, (float)cos(angle)};
    Quaternion direction;
    GetWheelDirection(direction, 1);
    direction *= roll;
    m_relQuat = direction;
}

// cLegoWheel::GetObjectSize()  (OG 0x0044b350; PS2 cLegoWheel::GetObjectSize) -- the object size.
int cLegoWheel::GetObjectSize()
{
    return 0x2c8;
}

// cLegoWheel::InitialiseObject()  (OG 0x0044bdc0, 0x14 bytes; PS2 0x00353420) — run the base cWheel init,
// then zero the wheel's own field @+0x2ac. Body-confirmed vs PS2 0x353420. Found via tools/worklist.py.
void cLegoWheel::InitialiseObject()
{
    cWheel::InitialiseObject();
    m_i2ac = 0;
}

// cLegoWheel::cLegoWheel(sInitWheel&)  (OG 0x0044b2f0, ret 4) -- base-construct the cWheel subobject
// (call 0x004cc820), seed the 0x2b0 sub-object with four float params, clear +0x2ac, then install the three
// vtables (primary 0x00531a88 @+0, secondary 0x00531a38 @+0x58, third 0x00531a34 @+0x18c).
//
// **DOCUMENTED FLOOR, no golden.** Two reasons it cannot byte-match yet: (1) the +0x18c cPassiveForceObject
// base is not modelled (see Wheel.h), so its vptr store is absent; (2) cWheel's own ctor uses the known
// eObjType-by-value construct-in-arg-slot form. It is defined ONLY because defining it is what makes MSVC
// emit cLegoWheel's vtable, which is what emits the byte-matched `@88@` thunks 0x0044ca10 / 0x0044ca20.
cLegoWheel::cLegoWheel(sInitWheel &init)
    : cWheel(init), m_i2ac(0), m_tyreMarks(0.3f, 0.8f, 8.0f, 15.0f)
{
}

// cLegoWheel::~cLegoWheel()  -- EMPTY ON PURPOSE, and it models no OG body.
// Its only job is to make MSVC emit the destructor triple so the `@88@` adjustor thunk
// ??_EcLegoWheel@@WFI@AEPAXI@Z (OG 0x0044ca30, attested by LR2.MAP as @88@__dt__10cLegoWheelFv)
// exists to be matched. The ??1/??_G it drags along are FLOORS -- see LegoWheel.h for why.
// Do NOT delete this definition: without it the vtable and the thunk are never emitted.
#pragma auto_inline(off)
cLegoWheel::~cLegoWheel()
{
}
#pragma auto_inline(on)

// t1298 DEPARTURE NOTE [renamed-from]: cObjectControl::cObjectControl(...) (0x00404150) USED TO BE
// DEFINED HERE and now lives in src/brick/LegoBrickUtils.cpp. It never belonged to this TU: the
// body sits 0x47200 (~291KB) from every other row of this file, and the MARKER WALL places it --
// bracketed by cLegoBrickUtils::CreateALegoBrick (0x00403fd0) and DestroyALegoBrick (0x004042a0),
// both (func,global) and both attesting LegoBrick Utils.cpp, inside the wall opened by the 2*PI
// marker at 0x00403fc0. Its own `found in Object Control.cpp` is a (func,multidef) COMDAT
// attestation, which says where the LINKER put one copy, NOT whose .obj the wall is.
// This note is a HISTORICAL reference, not a claim on that address.


#include "Skidmark.h"   // cEffectSkidmarks::StartSkidmark / AddSkidmark
#include "Overlay.h"    // cBGRA { unsigned char b, g, r, a }
#include "Maths.h"      // Vector
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "EffectsManager.h"   // cEffectsManager::skidmarks (+0x6c) / iceCracks (+0x74)
#include "LegoCar.h"
#include "LegoRacer.h"
#include "FlameTrail.h"
#include "RenderObject.h"
#include "CollisionSystem.h"

// PC 0x0044bf50, PAL 0x003535f0. A wheel accepts one suitable static contact per physics frame.
void cLegoWheel::StoreSpecialContact(cCollisionInfo *info)
{
    cAtomPhysics *other = info->bodyB;
    cLegoCar *car = static_cast<cLegoCar *>(m_objParent);
    if ((!info->bodyA->IsMobile(1) || !other->IsMobile(1)) && m_lastContactFrame != g_tick549bb8) {
        m_passiveForce.SetupContactPoints(info);
        if (m_i2ac == 0) {
            if (info->normal.y < 0.25f)
                return;
        } else {
            const Vector &up = car->racer->m_magnaTrack.m_up;
            if (up.x * info->normal.x + up.z * info->normal.z + up.y * info->normal.y < 0.7f)
                return;
        }
        Vector normal(info->normal.x, info->normal.y, info->normal.z);
        m_contactNormal = normal;
        m_contactDistance = info->dist;
        m_lastContactFrame = g_tick549bb8;
    }
}

// PC 0x0044c050, PAL 0x00353740. Keep the two contact offsets in world space for this step.
int cLegoWheel::PreparePhysics()
{
    cLegoCar *car = static_cast<cLegoCar *>(m_objParent);
    if (m_lastContactFrame != g_tick549bb8) {
        if (m_grounded == 0) {
            ++m_contactAge;
            return 0;
        }
        m_grounded = 0;
        m_contactAge = 0;
        car->m_i1b4 &= ~m_i238;
        return 0;
    }

    if (m_grounded != 0) {
        ++m_contactAge;
    } else {
        m_grounded = 1;
        m_contactAge = 0;
        car->m_i1b4 |= m_i238;
    }
    m_passiveForce.pts[0].CacheWorldRelPos();
    m_passiveForce.pts[1].CacheWorldRelPos();
    return 0;
}

// PC 0x0044b3d0, PAL 0x003528f0. Resolve the suspension load and tyre slip at the wheel's contact.
int cLegoWheel::UpdatePhysics()
{
    cLegoCar *car = static_cast<cLegoCar *>(m_objParent);
    cLegoRacer *racer = car->racer;
    sPhysicalSurfaceProps *surface = &racer->m_surfaceFX;
    if (car->m_killMotionTime > 0.0f)
        ZeroKineticEnergy();
    if (m_i2ac > 0)
        --m_i2ac;

    if ((car->m_i1b4 & m_i238) == 0) {
        MoveTheWheel(m_restLength, 0.0f);
        m_contactOwner = 0;
        m_f284 = 0.0f;
        m_tyreMarks.StopSkidding();
        return 1;
    }

    Vector normalForce(0.0f, 0.0f, 0.0f);
    cAtomPhysics *carBody = car->m_physics;
    Matrix *bodyRotation = carBody->GetRotationMat();
    Vector springAxis = m_suspensionAxis;
    springAxis *= *bodyRotation;
    Vector carPosition = *car->MobilePhysics()->GetPosition();

    int groundIndex = m_passiveForce.pts[0].m_body == carBody;
    cMaterialPoint &ground = m_passiveForce.pts[groundIndex];
    cMaterialPoint &wheel = m_passiveForce.pts[1 - groundIndex];
    m_contactOwner = ground.m_body->m_owner;

    if (surface) {
        cObject *terrain = gpRaceData->m_terrain;
        sPhysicalSurfaceProps props;
        if (terrain && m_contactOwner == terrain && (car->flags_214 & 1) == 0) {
            car->flags_214 |= 1;
            terrain->m_physics->GetSurfacePropsAtPos(props, carPosition, 1.0f);
            if (racer->m_surfaceFX.m_surfaceId <= props.m_surfaceId)
                *surface = props;
        }
        if ((car->flags_214 & 1) == 0) {
            sPhysicalSurfaceProps *contactSurface = m_contactOwner->m_physics->GetSurfaceProps();
            if (contactSurface) {
                if (contactSurface->m_surfaceId == 100)
                    m_i2ac = 5;
                car->flags_214 |= 2;
                if (racer->m_surfaceFX.m_surfaceId <= contactSurface->m_surfaceId)
                    *surface = *contactSurface;
            }
        }
    }

    Vector contact;
    ground.GetWorldPos(contact);
    Vector mount = m_wheelOffset;
    mount *= *bodyRotation;
    float length = ((mount.y + carPosition.y) - contact.y) * springAxis.y
                 + ((mount.z + carPosition.z) - contact.z) * springAxis.z
                 + springAxis.x * ((mount.x + carPosition.x) - contact.x);
    if (length < 0.0f)
        length = 0.0f;
    else if (length > m_restLength + m_restLength)
        length = m_restLength + m_restLength;

    Vector angular = car->m_angVel;
    Vector mountVelocity = car->m_vel;
    mountVelocity.x += angular.y * mount.z - angular.z * mount.y;
    mountVelocity.y += angular.z * mount.x - angular.x * mount.z;
    mountVelocity.z += angular.x * mount.y - angular.y * mount.x;
    Vector groundVelocity;
    ground.GetWorldVel(groundVelocity);
    mountVelocity -= groundVelocity;
    float alongSpring = mountVelocity.x * springAxis.x + mountVelocity.y * springAxis.y
                      + mountVelocity.z * springAxis.z;
    float load = (length - m_restLength) * m_springRate + alongSpring * m_springDamping;
    if (load > 0.0f) {
        if (load > 25000.0f)
            load = 25000.0f;
        normalForce.x = springAxis.x * load;
        normalForce.y = springAxis.y * load;
        normalForce.z = springAxis.z * load;
    }
    if (normalForce.x * m_contactNormal.x + normalForce.y * m_contactNormal.y
        + normalForce.z * m_contactNormal.z <= 0.0f) {
        normalForce = Vector(0.0f, 0.0f, 0.0f);
        length = m_restLength;
        load = 0.0f;
    }

    Quaternion wheelDirection;
    GetWheelDirection(wheelDirection, 0);
    Quaternion bodyDirection;
    bodyDirection = *bodyRotation;
    wheelDirection *= bodyDirection;
    Matrix wheelRotation;
    wheelRotation = wheelDirection;
    Vector slip;
    m_passiveForce.GetWorldVelocityDiff(slip);
    slip.x = -slip.x;
    slip.y = -slip.y;
    slip.z = -slip.z;

    Vector tread(m_axleAxis.y * m_suspensionAxis.z - m_axleAxis.z * m_suspensionAxis.y,
                 m_axleAxis.z * m_suspensionAxis.x - m_axleAxis.x * m_suspensionAxis.z,
                 m_axleAxis.x * m_suspensionAxis.y - m_axleAxis.y * m_suspensionAxis.x);
    tread *= wheelRotation;
    float treadSpeed = m_f260 * m_radius;
    m_treadVelocity = tread;
    m_treadVelocity.x *= treadSpeed;
    m_treadVelocity.y *= treadSpeed;
    m_treadVelocity.z *= treadSpeed;
    slip += m_treadVelocity;
    float normalSpeed = -(slip.x * m_contactNormal.x + slip.y * m_contactNormal.y + slip.z * m_contactNormal.z);
    slip.x += normalSpeed * m_contactNormal.x;
    slip.y += normalSpeed * m_contactNormal.y;
    slip.z += normalSpeed * m_contactNormal.z;
    m_f284 = (float)sqrt(slip.Dot(slip));
    float slipSpeed = (float)sqrt(slip.Dot(slip));

    float roadTorque = 0.0f;
    Vector friction(0.0f, 0.0f, 0.0f);
    if (slipSpeed > 0.0001f) {
        float grip = car->racer->m_driveAndBrakeScale;
        grip = m_tyreGrip * load * grip * car->GetSurfaceGrip();
        if (slipSpeed < 2.0f)
            grip *= slipSpeed * 0.5f;
        grip /= slipSpeed;
        friction.x = slip.x * grip;
        friction.y = slip.y * grip;
        friction.z = slip.z * grip;
        roadTorque = -(friction.x * tread.x + friction.y * tread.y + friction.z * tread.z) * m_radius;
    }
    wheel.m_pos.y *= m_forceLeverScale;
    wheel.CacheWorldRelPos();

    bool rear = m_i238 == 0x40 || m_i238 == 0x80;
    m_passiveForce.m_force = normalForce;
    if ((car->m_motionLock & 8) != 8)
        m_passiveForce.m_force += friction;
    m_passiveForce.ApplyForce(0);

    if (car->m_surfaceProps->m_bit1) {
        cBGRA colour = {200, 200, 200, 32};
        m_tyreMarks.AddSkidding(contact, m_contactNormal, colour, m_f284);
    } else {
        m_tyreMarks.StopSkidding();
    }
    if (car->m_surfaceProps->m_bit0 && rear)
        m_tyreMarks.AddIceCracks(contact, m_contactNormal);
    else
        m_tyreMarks.StopIceCracks();

    if (rear && racer) {
        int fast = 0;
        if (car->f_218 != 0.0f) {
            Vector v = racer->m_mobile->m_vel;
            fast = (float)sqrt(v.x * v.x + v.y * v.y + v.z * v.z) * 2.2374146f > 50.0f;
        }
        if (fast || racer->m_rageStrength != 0.0f) {
            Matrix renderRotation;
            renderRotation = racer->m_mobile->m_renderObject->m_orientation;
            Vector up(renderRotation.m[1], renderRotation.m[4], renderRotation.m[7]);
            if (up.y > 0.25f)
                ((cEffectFlameTrails *)gTheGameManager.m_effectsMgr->flameTrails)
                    ->DropTrail(contact, up, (cAtomPhysics *)MobilePhysics(), fast);
        }
    }
    MoveTheWheel(length, roadTorque);
    return 1;
}


// g_skidOwner55449c: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// cLegoTyreMarks::cLegoTyreMarks(float,float,float,float)  (OG 0x0044c2d0, 0x2e, ret 0x10;
// PS2 __ct__14cLegoTyreMarksFffff 0x00353ba0) -- both trail handles start closed (-1); arg1 -> +0x0c,
// arg2 -> +0x08, arg3/arg4 -> the ratio bounds. Store order transcribed from the PS2 twin.
cLegoTyreMarks::cLegoTyreMarks(float w, float b, float lo, float hi)
{
    handle = -1;
    iceHandle = -1;
    width = w;
    f8 = b;
    loBound = lo;
    hiBound = hi;
}

// cLegoTyreMarks::StopSkidding()  (OG 0x0044c4b0, 0x14; PS2 0x00353e00) -- close the skid trail on the
// effects manager's skidmark effect (+0x6c). CloseSkidmark resets the handle through the reference.
void cLegoTyreMarks::StopSkidding()
{
    if (handle != -1)
        ((cEffectSkidmarks *)gTheGameManager.m_effectsMgr->skidmarks)->CloseSkidmark(handle);
}

// cLegoTyreMarks::StopIceCracks()  (OG 0x0044c4d0, 0x1a; PS2 0x00353e40) -- same, for the ice-crack
// trail on the effects manager's +0x74 effect (a cEffectIceCracks, i.e. a cEffectSkidmarks).
void cLegoTyreMarks::StopIceCracks()
{
    if (iceHandle != -1)
        ((cEffectSkidmarks *)gTheGameManager.m_effectsMgr->iceCracks)->CloseSkidmark(iceHandle);
}

// 0x0055449c -- the object whose +0x6c holds the cEffectSkidmarks the trail is appended to.
// [ADDRESS-NAMED: no row and no oracle line for the global itself.]
// g_skidOwner55449c: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// cLegoTyreMarks::AddSkidding(const Vector&, const Vector&, const cBGRA&, float)  (OG 0x0044c340, 0x16c)
// Extend this wheel's skid trail. The fade ratio comes from the OUTLINED helper at 0x0044c300 (the PS2
// twin inlines the divide-and-clamp); at or below zero the trail is ended. Otherwise the ratio is scaled
// to 0..255 and clamped at both ends, every colour channel is multiplied by it and shifted down 8, the
// emit position is offset by vel * 0.1, and the quad is either STARTED (handle == -1, keeping the
// returned handle) or APPENDED.
//
// The OG uses a real EBP frame and REUSES THE INCOMING ARG SLOTS as scratch -- the clamped ratio and then
// the output cBGRA both live in arg4's slot at [ebp+20]. That is a frame-pointer codegen artifact, not a
// source shape; it is why there are two cBGRA locals here rather than one.
void cLegoTyreMarks::AddSkidding(const Vector &pos, const Vector &vel, const cBGRA &colour, float t)
{
    float ratio = FadeRatio(t);
    if (!(ratio > 0.0f)) {
        StopSkidding();
        return;
    }

    cBGRA in = colour;
    int scale = (int)(ratio * 255.0f);
    if (scale < 0)
        scale = 0;
    if (scale > 255)
        scale = 255;

    Vector p;
    p.x = pos.x;
    p.y = pos.y;
    p.z = pos.z;

    cEffectSkidmarks *fx = (cEffectSkidmarks *)gTheGameManager.m_effectsMgr->skidmarks;

    p.x = vel.x * 0.1f + p.x;
    p.y = vel.y * 0.1f + p.y;
    p.z = vel.z * 0.1f + p.z;

    cBGRA out;
    out.b = (unsigned char)((in.b * scale) >> 8);
    out.g = (unsigned char)((in.g * scale) >> 8);
    out.r = (unsigned char)((in.r * scale) >> 8);
    out.a = (unsigned char)((in.a * scale) >> 8);

    if (handle == -1)
        handle = fx->StartSkidmark(width, p, vel, out);
    else
        fx->AddSkidmark(handle, p, vel, out);
}

#include "CollisionSystem.h"   // cCollisionInfo (spine): +0xc contact vector, +0x24 dist, +0x28/+0x2c parties

#include "LegoCar.h"     // cLegoCar::racer -- the wheel's parent car
#include "LegoRacer.h"   // cLegoRacer::m_surfaceFX

// [ADDRESS-NAMED, and deliberately so.] 0x004403d0 is a 31-byte 4-byte-colour reorder -- it writes
// dst[2]=src[0], dst[1]=src[1], dst[0]=src[2], dst[3]=src[3] and returns `this`, i.e. BGR from RGB on a
// {b,g,r,a} quad. NO ORACLE NAME EXISTS: LR2.MAP (including .mwcats) has no `__ct__5cBGRA` and no
// `__as__5cBGRA`; the only cBGRA operator anywhere in the map is `__amu__5cBGRAFf`. It is modelled as a
// converting constructor because that is what the CALL SITE proves: the caller reserves four bytes with
// `push ecx`, points ECX at that outgoing argument slot, and constructs in place -- the by-value class
// argument shape. Declared-only, so MSVC emits the call and nothing else.
// PROMOTED 2026-08-14 to include/CollisionEffectSpawner.h, which src/minifigs/Minifigs.cpp also includes --
// the two TUs carried byte-identical copies of sReorderedColour and sCollisionEffectSpawner, and the
// "one type, one spelling" intent both files stated is now structural instead of hand-maintained. The
// declared-only copy ctor (the 20c lever) moved across verbatim.
#include "CollisionEffectSpawner.h"

// [ADDRESS-NAMED.] 0x004403f0, 471 bytes, `ret 0x10`, __thiscall on the global at 0x005430f8. The
// signature is DERIVED, not guessed: tracing esp push-by-push across 0x0044c71a..0x0044c742 gives four
// dwords -- (const Vector&, float, 4-byte colour BY VALUE, float) -- which is exactly the 16 bytes `ret
// 0x10` cleans, and the callee's own body independently reads [ebp+0xc] and [ebp+0x14] as floats.
// It is shared by exactly three callers (0x0044038c, 0x0044c742, 0x00451730 -- the three
// CollisionEffectCallBacks) and has no oracle symbol under any permutation of its mangled signature.
// NOT `cEffectSkidmarks::StartSkidmark` despite being 471 bytes against that function's 468 with the same
// arity: the caller set contains nothing from Skidmark.cpp, arg2 here is a float where StartSkidmark's is
// a `const Vector&`, and StartSkidmark is separately rowed at 0x0047a780.
// (sCollisionEffectSpawner and g_collisionEffectSpawner5430f8 now come from the header included above.)

// cLegoWheel::CollisionEffectCallBack(cCollisionInfo *)  (OG 0x0044c630, 0x11f, `ret 4`;
// PS2 CollisionEffectCallBack__10cLegoWheelFP14cCollisionInfo, 764 bytes)
//
// Spawn the wheel's collision effect at the contact point. The contact position is the record's leading
// Vector, biased by the position of the FIRST party and -- only when THIS object is the SECOND party --
// by the contact vector scaled by the hit distance. The effect is skipped entirely unless the wheel's
// state word is 0x40 or 0x80, and again unless the surface record's magnitude reaches 0.1f.
//
// Override of cMobilePhysics slot 4 (secondary vtable 0x00531a38 +0x10 = 0x0044c630), so `this` is the
// +0x58 subobject: `[esi+0x1e0]` is m_i238, `[esi-4]` m_physics, `[esi-0x18]` m_objParent (the car),
// `[esi+0xc0]` this wheel's m_vel, and the parent's `+0x118` is the car's m_vel.
//
// The 0x18 frame is EXACTLY two Vectors and nothing else, which is what fixes the two locals below.
void cLegoWheel::CollisionEffectCallBack(cCollisionInfo *info)
{
    int state = m_i238;
    if (state != 0x40 && state != 0x80)
        return;

    Vector a;
    Vector b;

    // The body pointer is read BEFORE the Vector copy on purpose: the OG loads it into ecx first, which
    // is what pushes the copy's scratch register to edx. Reading it after leaves ecx free and VC6 takes it.
    cAtomPhysics *party = info->bodyA;
    a = info->hitPoint;

    Vector *partyPos = party->GetPosition();
    a.x = a.x + partyPos->x;
    a.y = a.y + partyPos->y;
    a.z = a.z + partyPos->z;

    if (info->bodyB == m_physics) {
        // Named local ON PURPOSE: the OG loads the distance ONCE and duplicates it on the x87 stack.
        float d = info->dist;
        a.x = d * info->normal.x + a.x;
        a.y = d * info->normal.y + a.y;
        a.z = d * info->normal.z + a.z;
    }

    cLegoCar *car = (cLegoCar *)m_objParent;
    sPhysicalSurfaceProps *surf = &((cLegoRacer *)car->racer)->m_surfaceFX;
    if (surf->m_magnitude < 0.1f)
        return;

    // The null test really does come AFTER the dereference above; that is the OG's order, not a slip.
    if (car)
        b = car->m_vel;
    else
        b = m_vel;

    // ONE expression on purpose: the by-value colour is what makes VC6 reserve four bytes and construct
    // the argument in place.
    g_collisionEffectSpawner5430f8->Fn4403f0(a, b.GetLength(), sReorderedColour(surf->m_colour), surf->m_magnitude);
}

#include "String24.h"   // String24 + its INLINED operator== -- the whole of ProcessMessage below
#include "LegoCar.h"    // cLegoCar::racer @+0x1bc -- the wheel's parent (m_objParent) is its car

// cLegoWheel::ProcessMessage(String24&, void*)  (OG 0x0044c100, 0x1c4, ends `c2 08 00` at 0x0044c2c1;
// PS2 ProcessMessage__10cLegoWheelFR8String24Pv, 928 bytes)
//
// An eight-way message forwarder. The wheel bails immediately if its owner pointer at +0x40 is null, and
// otherwise re-fetches `*(owner + 0x1bc)` in EVERY arm and calls slot 15 (+0x3c) on it with the message
// global and the caller's param.
//
// **THE ARMS SPLIT INTO TWO GROUPS AND THAT SPLIT IS THE SOURCE SHAPE.** The first four each end in their
// own `ret 8`, so they are an if / else-if chain that returns. The last four DO NOT return -- each falls
// through into the next compare -- so they are four independent `if` statements. Written as one chain the
// body would emit a `ret` per arm and could not match.
//
// From the fifth arm on the OG hoists `param` once into ebx (`mov ebx,[esp+0x18]` at 0x0044c211, folded
// into the middle of that arm's compare) and pushes ebx thereafter. That is register scheduling, not a
// source difference; the later arms are written exactly like the earlier ones.
//
// All eight names are READ FROM THE IMAGE (tick 41u bound every message-name String24 global in one
// sweep). LRMSG_HitRacer keeps the spelling include/WeaponStealth.h already gave 0x00577030 even though
// the string is "HIT A RACER" -- renaming someone else's invented identifier is not this tick's business.
struct sWheelMsgTarget {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14();
    virtual void Slot15(String24 &name, void *param);      // vtbl+0x3c
};

extern String24 LRMSG_HitAPickup;         // 0x00577078 "HIT A PICKUP"
extern String24 LRMSG_HitRacer;          // 0x00577030 "HIT A RACER"
extern String24 LRMSG_HitAGoldenBrick;    // 0x00577060 "HIT A GOLDEN BRICK"
extern String24 LRMSG_HitABonusVortex;    // 0x00576f50 "HIT A BONUS VORTEX"
extern String24 LRMSG_HitABonusPickup;    // 0x00576f68 "HIT A BONUS PICKUP"
extern String24 LRMSG_HitBySlizer;        // 0x00577048 "HIT BY SLIZER"
extern String24 LRMSG_HitByBloodhound;    // 0x00576fe0 "HIT BY BLOODHOUND"
extern String24 LRMSG_HitAnIceSpike;      // 0x00576f98 "HIT AN ICE SPIKE"

void cLegoWheel::ProcessMessage(String24 &msg, void *param)
{
    cLegoCar *owner = (cLegoCar *)m_objParent;   // a wheel's parent is its car
    if (owner == 0)
        return;

    if (msg == LRMSG_HitAPickup) {
        ((sWheelMsgTarget *)owner->racer)->Slot15(LRMSG_HitAPickup, param);
        return;
    } else if (msg == LRMSG_HitRacer) {
        ((sWheelMsgTarget *)owner->racer)->Slot15(LRMSG_HitRacer, param);
        return;
    } else if (msg == LRMSG_HitAGoldenBrick) {
        ((sWheelMsgTarget *)owner->racer)->Slot15(LRMSG_HitAGoldenBrick, param);
        return;
    } else if (msg == LRMSG_HitABonusVortex) {
        ((sWheelMsgTarget *)owner->racer)->Slot15(LRMSG_HitABonusVortex, param);
        return;
    }

    if (msg == LRMSG_HitABonusPickup)
        ((sWheelMsgTarget *)owner->racer)->Slot15(LRMSG_HitABonusPickup, param);
    if (msg == LRMSG_HitBySlizer)
        ((sWheelMsgTarget *)owner->racer)->Slot15(LRMSG_HitBySlizer, param);
    if (msg == LRMSG_HitByBloodhound)
        ((sWheelMsgTarget *)owner->racer)->Slot15(LRMSG_HitByBloodhound, param);
    if (msg == LRMSG_HitAnIceSpike)
        ((sWheelMsgTarget *)owner->racer)->Slot15(LRMSG_HitAnIceSpike, param);
}

// cLegoWheel::PreventCollisionImpulse(cCollisionInfo*)  (OG 0x0044c040, 0xf bytes)
//
// Slot 13 of the SECONDARY (cMobilePhysics) vtable -- the slot cLegoCar 0x00444d30 and cWeaponIcespikes
// 0x00486a20 both occupy under this name, which is what names it here.
//
// Stamp the contact record's 16-BIT field @+0x48 with 32 and always let the impulse through. The store
// is `mov word ptr [eax+48h],20h` -- a WORD, not a dword -- so the field is spelled `short`.
// `this` IS NEVER READ: the whole body works off the argument (cCollisionInfo::flags, a WORD).
int cLegoWheel::PreventCollisionImpulse(cCollisionInfo *info)
{
    info->flags = 32;
    return 0;
}
