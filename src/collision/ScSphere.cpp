#include "ScSphere.h"
#include "CollisionSystem.h"
#include <math.h>
#pragma intrinsic(sqrt)

// PC 0x00509a40, PAL 0x0022a870.
void scSphere::Transform(scPhysics *physics)
{
    centre *= physics->mat;
    centre += physics->pos;
}

// PC 0x00509600, PAL 0x0022a350 (scSphere.cpp).
int scSphere::Intersect(scSphere &other)
{
    float dx = centre.x - other.centre.x;
    float dy = centre.y - other.centre.y;
    float distanceSquared = dy * dy + dx * dx;
    float dz = centre.z - other.centre.z;
    distanceSquared += dz * dz;
    float sumOfRadii = other.radius + radius;
    if (sumOfRadii * sumOfRadii < distanceSquared)
        return 0;
    if (distanceSquared < 1.0e-6f)
        return 0;

    float distance = (float)sqrt(distanceSquared);
    cCollisionInfo &contact = pCollisionManager->contacts[pCollisionManager->numContacts];
    contact.f4a &= ~2;
    contact.normal.x = centre.x;
    contact.normal.y = centre.y;
    contact.normal.z = centre.z;
    contact.normal.x -= other.centre.x;
    contact.normal.y -= other.centre.y;
    contact.normal.z -= other.centre.z;
    float inverseDistance = 1.0f / distance;
    contact.normal.x *= inverseDistance;
    contact.normal.y *= inverseDistance;
    contact.normal.z *= inverseDistance;
    contact.normalCopy = Vector(contact.normal.x, contact.normal.y, contact.normal.z);
    contact.dist = sumOfRadii - distance;
    contact.hitPoint = centre;
    float towardsOther = -radius;
    contact.hitPoint.x += towardsOther * contact.normalCopy.x;
    contact.hitPoint.y += towardsOther * contact.normalCopy.y;
    contact.hitPoint.z += towardsOther * contact.normalCopy.z;
    if (pCollisionManager->numContacts < 255)
        ++pCollisionManager->numContacts;
    return 1;
}
