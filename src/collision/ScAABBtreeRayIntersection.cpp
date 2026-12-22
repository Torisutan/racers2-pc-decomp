// scAABBtree Ray Intersection.cpp - scAABBtree ray queries. PC 0x0050ad20-0x0050b451. Backend: base.

#include "scFileRead.h"    // scAABBtree
#include "MathsConstants.h"

// scAABBtree::RayIntersect(const Vector&, const Vector&, cCollisionInfo&)  (OG 0x0050ad20, 0x31 bytes;
// PS2 0x0036fbc0) -- gather the triangles along the ray, then keep the nearest hit.
int scAABBtree::RayIntersect(const Vector &origin, const Vector &direction, cCollisionInfo &info)
{
    Intersect(origin, direction, info);
    return m_mesh.RayIntersect(origin, direction, info, TriList);
}

// Exchange two floats through their bits (the three xors in each axis of 0x0050ad60). Name [inferred].
static inline void SwapFloats(float &a, float &b)
{
    *(int *)&a ^= *(int *)&b;
    *(int *)&b ^= *(int *)&a;
    *(int *)&a ^= *(int *)&b;
}

// One axis of the slab test: cut [nearest, farthest] down to the part of the ray between `low` and `high`, 0 when
// nothing is left. PS2 0x0036fc30 has this expanded three times, each leaving a flag that the caller then tests.
// Names [inferred]; Raytracing.cpp has a local ClipAxis(float, float, float, float&, float&) of the same kind (LR2.MAP).
static inline int ClipRayAxis(float position, float direction, float low, float high, float &nearest, float &farthest)
{
    if (PointAbs(direction) < 1.0e-5f)
        return position > low && position < high;

    float t0 = (low - position) / direction;
    float t1 = (high - position) / direction;
    if (t0 > t1)
        SwapFloats(t0, t1);
    if (t0 > farthest || t1 < nearest)
        return 0;
    if (t0 > nearest)
        nearest = t0;
    if (t1 < farthest)
        farthest = t1;
    return 1;
}

// RayCubeIntersect(const Vector&, const Vector&, float&, const Vector&, const Vector&)  (OG 0x0050ad60, 0x325 bytes;
// PS2 0x0036fc30) -- does the ray reach the box centre +- halfSize within `distance`? `distance` is only read.
int RayCubeIntersect(const Vector &origin, const Vector &direction, float &distance, const Vector &centre, const Vector &halfSize)
{
    float nearest = 0.0f;
    float farthest = distance;
    if (!ClipRayAxis(origin.x, direction.x, centre.x - halfSize.x, centre.x + halfSize.x, nearest, farthest))
        return 0;
    if (!ClipRayAxis(origin.y, direction.y, centre.y - halfSize.y, centre.y + halfSize.y, nearest, farthest))
        return 0;
    if (!ClipRayAxis(origin.z, direction.z, centre.z - halfSize.z, centre.z + halfSize.z, nearest, farthest))
        return 0;
    if (farthest < nearest)
        return 0;
    return 1;
}

// scAABBtree::FindBranchScale(float, Vector&) const  (OG 0x0050b380, 0xd1 bytes; PS2 0x00370340) -- the half size of
// a branch: `scale` applies only to the axes the tree splits.
void scAABBtree::FindBranchScale(float scale, Vector &out) const
{
    const Vector &half = m_box.m_halfSize;
    switch (m_axisFlags) {
    case 0:
        out = half;
        break;
    case 4:
        out.x = scale * half.x;
        break;
    case 2:
        out.y = scale * half.y;
        break;
    case 1:
        out.z = scale * half.z;
        break;
    case 6:
        out.x = scale * half.x;
        out.y = scale * half.y;
        break;
    case 5:
        out.x = scale * half.x;
        out.z = scale * half.z;
        break;
    case 3:
        out.y = scale * half.y;
        out.z = scale * half.z;
        break;
    case 7:
        out.x = scale * half.x;
        out.y = scale * half.y;
        out.z = scale * half.z;
        break;
    }
}
