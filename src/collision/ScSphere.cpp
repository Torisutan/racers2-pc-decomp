#include "ScSphere.h"
#include "CollisionSystem.h"
#include <math.h>
#include "MathsConstants.h"
#pragma intrinsic(sqrt)

// PC 0x00509760, PAL 0x0022a540.
int scSphere::RayIntersect(const Vector &origin, const Vector &direction, cCollisionInfo &contact)
{
    Vector offset = origin;
    offset.x -= centre.x;
    offset.y -= centre.y;
    offset.z -= centre.z;
    float a = direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
    float b = 2.0f * (offset.z * direction.z + offset.x * direction.x + offset.y * direction.y);
    float c = offset.z * offset.z + offset.x * offset.x + offset.y * offset.y - radiusSquared;
    float discriminant = b * b - 4.0f * a * c;
    if (discriminant < 0.0f)
        return 0;
    {
        float distance = (-b - (float)sqrt(discriminant)) / (2.0f * a);
        if (distance <= contact.dist && distance >= 0.0f) {
            contact.triangleFeature = 0;
            contact.dist = distance;
            contact.hitPoint = origin;
            contact.hitPoint.x += distance * direction.x;
            contact.hitPoint.y += distance * direction.y;
            contact.hitPoint.z += distance * direction.z;
            Vector &normal = contact.normal;
            normal = contact.hitPoint;
            normal.x -= centre.x;
            normal.y -= centre.y;
            normal.z -= centre.z;
            float inverseRadius = 1.0 / radius;
            normal.x *= inverseRadius;
            normal.y *= inverseRadius;
            normal.z *= inverseRadius;
            contact.normalCopy = normal;
            return 1;
        }
    }
    return 0;
}

// PC 0x00509920, PAL 0x0022a750.
float scSphere::FindCollisionDepth(const Vector &point, const Vector &normal) const
{
    Vector offset = centre;
    offset.x -= point.x;
    offset.y -= point.y;
    offset.z -= point.z;
    float a = normal.x * normal.x + normal.y * normal.y + normal.z * normal.z;
    float b = normal.z * offset.z;
    b += normal.x * offset.x;
    b += normal.y * offset.y;
    b *= 2.0f;
    float c = offset.z * offset.z;
    c += offset.x * offset.x;
    c += offset.y * offset.y;
    c -= radiusSquared;
    float discriminant = b * b - 4.0f * a * c;
    if (discriminant < 0.0f)
        return 0.0f;
    float root = (float)sqrt(discriminant);
    float denominator = 2.0f * a;
    float first = (-b - root) / denominator;
    float second = (-b + root) / denominator;
    if (first < 0.0f)
        first = 0.0f;
    if (second < 0.0f)
        second = 0.0f;
    if (second >= first)
        second = first;
    return second;
}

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
