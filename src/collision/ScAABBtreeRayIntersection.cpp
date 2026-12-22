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
