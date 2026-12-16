// scAABBtree AABBox Intersection.cpp - scAABBtree box and sphere queries. PC 0x00509a90-0x0050acff. Backend: base.

#include "scFileRead.h"    // scAABBtree
#include "ScSphere.h"

// [inferred] PC clears the binary32 sign bit; PAL uses the scalar ABS operation.
static inline float TreeFAbs(float value)
{
    int magnitude = *(int *)&value & 0x7fffffff;
    return *(float *)&magnitude;
}

// scAABBtree::Intersect(scOBox&, scColl&)  (OG 0x00509a90, 0x1b0 bytes; PS2 0x0036e860) -- gather the triangles near
// the box's axis-aligned bounds, then test the box against each.
int scAABBtree::Intersect(scOBox &box, scColl &coll)
{
    float extentX = TreeFAbs(box.m_axis[0].x) * box.m_halfExtent.x +
                    TreeFAbs(box.m_axis[1].x) * box.m_halfExtent.y +
                    TreeFAbs(box.m_axis[2].x) * box.m_halfExtent.z;
    float extentY = TreeFAbs(box.m_axis[0].y) * box.m_halfExtent.x +
                    TreeFAbs(box.m_axis[1].y) * box.m_halfExtent.y +
                    TreeFAbs(box.m_axis[2].y) * box.m_halfExtent.z;
    float extentZ = TreeFAbs(box.m_axis[0].z) * box.m_halfExtent.x +
                    TreeFAbs(box.m_axis[1].z) * box.m_halfExtent.y +
                    TreeFAbs(box.m_axis[2].z) * box.m_halfExtent.z;
    Vector max = box.m_centre;
    Vector min = box.m_centre;
    min.x -= extentX;
    min.y -= extentY;
    min.z -= extentZ;
    max.x += extentX;
    max.y += extentY;
    max.z += extentZ;
    if (!Intersect(min, max))
        return 0;
    return m_mesh.Intersect(box, TriList, coll);
}

// scAABBtree::Intersect(scSphere&, scColl&)  (OG 0x00509c40, 0xb1 bytes; PS2 0x0036e9d0) -- the same for a sphere.
int scAABBtree::Intersect(scSphere &sphere, scColl &coll)
{
    Vector max = sphere.centre;
    Vector min = sphere.centre;
    min.x -= sphere.radius;
    min.y -= sphere.radius;
    min.z -= sphere.radius;
    max.x += sphere.radius;
    max.y += sphere.radius;
    max.z += sphere.radius;
    if (!Intersect(min, max))
        return 0;
    return m_mesh.Intersect(sphere, TriList, coll);
}
