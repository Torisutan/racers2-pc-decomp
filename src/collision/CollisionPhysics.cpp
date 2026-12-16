#include "CollisionSystem.h"
#include "MobilePhysics.h"
#include "MathsConstants.h"

static inline Vector Cross(const Vector &a, const Vector &b)
{
    return Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

// PC 0x004fc050, PAL 0x00212c20 (Collision Physics.cpp).
void cCollisionPhysics::TrackCollisionImpulse(cPhysicsCollInfo &body, cCollisionInfo &contact)
{
    Vector zero(0.0f, 0.0f, 0.0f);
    body.v14 = zero;
    body.v20 = zero;
    float speed = contact.normal.z * contact.impulse.z + contact.normal.y * contact.impulse.y
                + contact.impulse.x * contact.normal.x;
    if (speed < 0.0f) {
        float magnitude = -(body.restitution + 1.0f) * speed;
        const Vector &r = contact.hitPoint;
        Vector spin;
        spin.z = r.x * contact.normal.y - r.y * contact.normal.x;
        spin.x = r.y * contact.normal.z - r.z * contact.normal.y;
        spin.y = r.z * contact.normal.x - r.x * contact.normal.z;
        spin *= *body.inverseInertia;
        float effectiveMass = (spin.y * r.z - spin.z * r.y) * contact.normal.x
                            + (spin.z * r.x - spin.x * r.z) * contact.normal.y
                            + (spin.x * r.y - spin.y * r.x) * contact.normal.z + body.inverseMass;
        magnitude /= effectiveMass;
        body.v14.x = contact.normal.x;
        body.v14.y = contact.normal.y;
        body.v14.z = contact.normal.z;
        body.v14.x *= magnitude;
        body.v14.y *= magnitude;
        body.v14.z *= magnitude;
        body.v20 = Cross(r, body.v14);
    }
}

// PC 0x004fc1f0, PAL 0x00212df0 (Collision Physics.cpp).
void cCollisionPhysics::ObjectCollisionImpulse(cPhysicsCollInfo &a, cPhysicsCollInfo &b,
                                               cCollisionInfo &contact)
{
    Vector zero(0.0f, 0.0f, 0.0f);
    a.v14 = zero;
    a.v20 = zero;
    b.v14 = zero;
    b.v20 = zero;

    const Vector &rA = contact.hitPoint;
    const Vector &rB = contact.secondHitPoint;
    const Vector &relativeVelocity = contact.impulse;
    float speed = contact.normal.z * relativeVelocity.z + contact.normal.y * relativeVelocity.y
                + contact.normal.x * relativeVelocity.x;
    if (speed < 0.0f) {
        float magnitude = -(a.restitution * b.restitution + 1.0f) * speed;
        const Vector n(contact.normal.x, contact.normal.y, contact.normal.z);
        Vector spinA = Cross(rA, n);
        spinA *= *a.inverseInertia;
        Vector spinB = Cross(rB, n);
        spinB *= *b.inverseInertia;

        float effectiveMass = (spinB.y * rB.z - spinB.z * rB.y) * n.x
                            + (spinB.z * rB.x - spinB.x * rB.z) * n.y
                            + (spinB.x * rB.y - spinB.y * rB.x) * n.z + b.inverseMass
                            + (spinA.y * rA.z - spinA.z * rA.y) * n.x
                            + (spinA.z * rA.x - spinA.x * rA.z) * n.y
                            + (spinA.x * rA.y - spinA.y * rA.x) * n.z + a.inverseMass;
        magnitude /= effectiveMass;
        Vector impulse(n.x * magnitude, n.y * magnitude, n.z * magnitude);

        a.v14 = impulse;
        a.v20 = Cross(rA, impulse);
        b.v14.x -= impulse.x;
        b.v14.y -= impulse.y;
        b.v14.z -= impulse.z;
        Vector angularImpulse = Cross(rB, impulse);
        b.v20.x -= angularImpulse.x;
        b.v20.y -= angularImpulse.y;
        b.v20.z -= angularImpulse.z;
    }
}

// PC 0x004fc530. Inlined in the PAL MoveEmbeddedMobiles twin.
void CalculateDisplacementRatio(float massA, float massB, float &ratioA, float &ratioB)
{
    float totalMass = massA + massB;
    if (totalMass < 1.0f) {
        ratioA = ratioB = 0.5f;
    } else {
        ratioA = massB / totalMass;
        ratioB = massA / totalMass;
    }
}

// PC 0x004fc580, PAL 0x002130e0 (Collision Physics.cpp).
void cCollisionPhysics::MoveEmbeddedMobiles(cMobilePhysics *a, cMobilePhysics *b,
                                           cCollisionInfo &contact)
{
    if (!(contact.flags & 2)) {
        float ratioA, ratioB;
        float massA = a->m_mass;
        float massB = b->m_mass;
        CalculateDisplacementRatio(massA, massB, ratioA, ratioB);
        Vector posA = *a->GetPosition();
        Vector posB = *b->GetPosition();
        float displacementA = ratioA * contact.dist * 0.5f;
        posA.x += displacementA * contact.normalCopy.x;
        posA.y += displacementA * contact.normalCopy.y;
        posA.z += displacementA * contact.normalCopy.z;
        float displacementB = ratioB * contact.dist * -0.5f;
        posB.x += displacementB * contact.normalCopy.x;
        posB.y += displacementB * contact.normalCopy.y;
        posB.z += displacementB * contact.normalCopy.z;
        a->SetPosition(posA);
        b->SetPosition(posB);
    }
}

// PC 0x004fc4e0. Inlined into PAL MoveEmbeddedObject, 0x002132b0.
float ComputeDisplacementAmount(float speed)
{
    float clamped;
    if (speed < 5.0f)
        clamped = 5.0f;
    else if (speed > 20.0f)
        clamped = 20.0f;
    else
        clamped = speed;
    float fraction = (clamped - 5.0f) / 15.0f;
    return fraction * (0.7f - 0.3f) + 0.3f;
}

// PC 0x004fc680, PAL 0x002132b0 (Collision Physics.cpp).
void cCollisionPhysics::MoveEmbeddedObject(cMobilePhysics *body, cCollisionInfo &contact)
{
    if (!(contact.flags & 2)) {
        const Vector &normal = contact.normalCopy;
        float alignment = contact.normal.z * normal.z;
        alignment += contact.normal.y * normal.y;
        alignment += contact.normal.x * normal.x;
        if (alignment >= 0.0f) {
            const Vector &velocity = contact.impulse;
            float speed = velocity.z * normal.z;
            speed += velocity.y * normal.y;
            speed += velocity.x * normal.x;
            speed = -speed;
            float scale = ComputeDisplacementAmount(speed);
            Vector position = *body->GetPosition();
            float displacement = scale * contact.dist;
            position.x += displacement * normal.x;
            position.y += displacement * normal.y;
            position.z += displacement * normal.z;
            body->SetPosition(position);
        }
    }
}
