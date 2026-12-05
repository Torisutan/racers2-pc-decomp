#include "ScSphere.h"
#include "CollisionSystem.h"
#include <math.h>
#pragma intrinsic(sqrt)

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
    contact.cx = centre.x;
    contact.cy = centre.y;
    contact.cz = centre.z;
    contact.cx -= other.centre.x;
    contact.cy -= other.centre.y;
    contact.cz -= other.centre.z;
    float inverseDistance = 1.0f / distance;
    contact.cx *= inverseDistance;
    contact.cy *= inverseDistance;
    contact.cz *= inverseDistance;
    contact.normalCopy = Vector(contact.cx, contact.cy, contact.cz);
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
