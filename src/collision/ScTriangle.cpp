#include "ScMesh.h"
#include "ScSphere.h"
#include "CollisionSystem.h"
#include <math.h>
#include "MathsConstants.h"

#pragma intrinsic(sqrt)

scTriangle *pTrianglesArray;   // 0x006ff018, PAL 0x003a292c (scTriangle.cpp)

// PC 0x0050bfd0, PAL 0x0022b810.
int scTriangle::RayIntersect(const Vector &origin, const Vector &direction, cCollisionInfo &info) const
{
    float distance = planeK - normal.Dot(origin);
    if (distance > 1.0e-7f)
        return 0;
    float denominator = normal.Dot(direction);
    if (!(denominator <= -1.0e-7f))
        return 0;
    distance /= denominator;
    if (!(distance <= info.dist && distance >= 0.0f))
        return 0;
    Vector hit = origin;
    hit.x += distance * direction.x;
    hit.y += distance * direction.y;
    hit.z += distance * direction.z;
    Vector edge = v1->m_a;
    Vector relative = v0->m_a;
    edge.x -= relative.x;
    edge.y -= relative.y;
    edge.z -= relative.z;
    relative.x -= hit.x;
    relative.y -= hit.y;
    relative.z -= hit.z;
    Vector cross;
    cross.z = relative.x * edge.y - relative.y * edge.x;
    cross.x = relative.y * edge.z - relative.z * edge.y;
    cross.y = relative.z * edge.x - relative.x * edge.z;
    if (normal.Dot(cross) < -1.0e-7f)
        return 0;
    edge = v2->m_a;
    relative = v1->m_a;
    edge.x -= relative.x;
    edge.y -= relative.y;
    edge.z -= relative.z;
    relative.x -= hit.x;
    relative.y -= hit.y;
    relative.z -= hit.z;
    cross.z = relative.x * edge.y - relative.y * edge.x;
    cross.x = relative.y * edge.z - relative.z * edge.y;
    cross.y = relative.z * edge.x - relative.x * edge.z;
    if (normal.Dot(cross) < -1.0e-7f)
        return 0;
    edge = v0->m_a;
    relative = v2->m_a;
    edge.x -= relative.x;
    edge.y -= relative.y;
    edge.z -= relative.z;
    relative.x -= hit.x;
    relative.y -= hit.y;
    relative.z -= hit.z;
    cross.z = relative.x * edge.y - relative.y * edge.x;
    cross.x = relative.y * edge.z - relative.z * edge.y;
    cross.y = relative.z * edge.x - relative.x * edge.z;
    if (normal.Dot(cross) < -1.0e-7f)
        return 0;
    info.dist = distance;
    info.normal = normal;
    info.hitPoint = hit;
    info.triangleFeature = 1;
    info.triangleIndex = this - pTrianglesArray;
    info.normalCopy = normal;
    return 1;
}

// scColl::AddPointCollision (PC0x0050b910, PAL0x0022b6a0) is a header inline (ScMesh.h, MAP multidef).

// PC 0x0050b4a0, PAL 0x0022a8e0.
// PC keeps the plane and edge contact builders out of line. PAL inlines their
// fill logic into this overload and calls the scColl allocators from there.
int __cdecl AddSpherePlaneContact(const scTriangle *triangle, const Vector &normal,
                                  float radius, const Vector &centre, float distance,
                                  scColl &coll); // 0x0050ba00 [inferred]
int __cdecl AddSphereEdgeContact(const scTriangle *triangle, const scSphere &sphere,
                                 const scVertex *from, const scVertex *to,
                                 const Vector &edgeOffset, const scVertex *start,
                                 float fraction, scColl &coll) // 0x0050bc70 [inferred]
{
    cCollisionInfo *contact = coll.AddEdgeCollision(from, to, 0);
    if (!contact)
        return 0;
    contact->triangleFeature = 1;
    contact->triangleIndex = triangle - pTrianglesArray;

    scVertex interpolated;
    interpolated.Interpolate(*from, *to, fraction);
    contact->hitPoint = interpolated.m_a;
    contact->normal = interpolated.m_b;

    const float normalSquared = contact->normal.GetLengthSquared();
    if (normalSquared < 1.0e-5f)
        return 0;
    contact->normal *= 1.0f / -(float)sqrt(normalSquared);
    contact->normalCopy = contact->normal;
    contact->dist = sphere.FindCollisionDepth(contact->hitPoint, contact->normalCopy);
    return 1;
}

// PC0x0050ba00; PAL fills this record in scTriangle::Intersect after AddPlaneCollision.
int __cdecl AddSpherePlaneContact(const scTriangle *triangle, const Vector &normal,
                                  float radius, const Vector &centre, float distance, scColl &coll)
{
    float depth = radius - distance;
    cCollisionInfo *contact = coll.AddPlaneCollision(triangle);
    if (!contact)
        return 0;
    contact->normal = normal;
    contact->normal *= -1.0f;
    contact->normalCopy = contact->normal;
    contact->dist = depth;
    contact->hitPoint = centre;
    contact->hitPoint.AddScaled(-distance, normal);
    contact->triangleFeature = 1;
    contact->triangleIndex = triangle - pTrianglesArray;
    return 1;
}

int scTriangle::Intersect(const scSphere &sphere, float distance, scColl &coll) const
{
    const float planeRadiusSquared = sphere.radiusSquared - distance * distance;
    int from = 2;
    int to = 0;
    Vector relative = sphere.centre;
    relative.x -= vertices[from]->m_a.x;
    relative.y -= vertices[from]->m_a.y;
    relative.z -= vertices[from]->m_a.z;
    Vector edge;
    float side;
    do {
        edge = vertices[to]->m_a;
        const Vector &start = vertices[from]->m_a;
        edge.x -= start.x;
        edge.y -= start.y;
        edge.z -= start.z;
        side = (edge.x * normal.y - edge.y * normal.x) * relative.z
             + (edge.z * normal.x - edge.x * normal.z) * relative.y
             + (edge.y * normal.z - edge.z * normal.y) * relative.x;
        if (side > 0.0f)
            break;
        relative.x -= edge.x;
        relative.y -= edge.y;
        relative.z -= edge.z;
        from = to;
        ++to;
        if (to == 3)
            return AddSpherePlaneContact(this, normal, sphere.radius, sphere.centre, distance, coll);
    } while (true);

    float edgeLengthSquared = edge.z * edge.z + edge.y * edge.y + edge.x * edge.x;
    float inverseEdgeLengthSquared = 1.0f / edgeLengthSquared;
    if (planeRadiusSquared < inverseEdgeLengthSquared * side * side)
        return 0;

    float projection = relative.z * edge.z + relative.y * edge.y + relative.x * edge.x;
    const scVertex *vertex;
    if (projection < 0.0f) {
        float squared = relative.z * relative.z + relative.y * relative.y + relative.x * relative.x;
        if (sphere.radiusSquared < squared || static_cast<float>(sqrt(squared)) < 0.0001f)
            return 0;
        vertex = vertices[from];
    } else {
        float projectedSquared = projection * projection * inverseEdgeLengthSquared;
        if (edgeLengthSquared < projectedSquared) {
            relative.x -= edge.x;
            relative.y -= edge.y;
            relative.z -= edge.z;
            float squared = relative.Dot(relative);
            if (sphere.radiusSquared < squared || static_cast<float>(sqrt(squared)) < 0.0001f)
                return 0;
            vertex = vertices[to];
        } else {
            if (sphere.radiusSquared < relative.Dot(relative) - projectedSquared)
                return 0;
            float fraction = projection * inverseEdgeLengthSquared;
            edge.x *= fraction;
            edge.y *= fraction;
            edge.z *= fraction;
            return AddSphereEdgeContact(this, sphere, vertices[from], vertices[to],
                                        edge, vertices[from], fraction, coll);
        }
    }

    cCollisionInfo *contact = coll.AddPointCollision(vertex);
    if (!contact)
        return 0;
    contact->hitPoint = vertex->m_a;
    contact->f4a |= 2;
    contact->f4a = (contact->f4a & 3) | ((this - pTrianglesArray) << 2);
    contact->normal.x = vertex->m_b.x * -1.0f;
    contact->normal.y = vertex->m_b.y * -1.0f;
    contact->normal.z = vertex->m_b.z * -1.0f;
    contact->normalCopy = Vector(contact->normal.x, contact->normal.y, contact->normal.z);
    contact->dist = sphere.FindCollisionDepth(contact->hitPoint, contact->normalCopy);
    return 1;
}

// [inferred] This TU's absolute value: the OG clears bit 31 of a by-value copy in its stack slot
// (0x0050c888..0x0050c89b, nd eax,0x7fffffff) and compares against a float, not fabs()'s double.
static inline float TriangleFAbs(float value)
{
    *(int *)&value &= 0x7fffffff;
    return value;
}

// scTriangle::FindMin(const Vector&) const  (PC 0x0050c390; LR2.MAP FindMin__10scTriangleCFRC6Vector, which the
// PS2 inlined into Intersect(scOBox) 0x0022bb10) -- the corner lying furthest against `dir`.
scVertex *scTriangle::FindMin(const Vector &dir) const
{
    float minDot = v0->m_a.Dot(dir);
    scVertex *best = v0;
    float dot = v1->m_a.Dot(dir);
    if (dot < minDot) {
        minDot = dot;
        best = v1;
    }
    if (v2->m_a.Dot(dir) < minDot)
        return v2;
    return best;
}

// scTriangle::Intersect(const scOBox&,scColl&) const  (PC 0x0050c410, PAL 0x0022bb10) -- find the axis of least
// overlap between the box and this triangle and record one contact for it: the triangle's plane (axis 0),
// its deepest corner (axes 1..3) or a triangle edge against a box axis (axes 4..12).
int scTriangle::Intersect(const scOBox &box, scColl &coll) const
{
    float depth;
    int axisIndex;
    Vector axis;
    if (!FastMinAxisOverlap(box, axis, depth, axisIndex))
        return 0;

    switch (axisIndex) {
    case 0: {
        cCollisionInfo *contact = coll.AddPlaneCollision(this);
        if (!contact)
            return 0;
        box.FindMax(axis, &contact->hitPoint);
        contact->dist = depth;
        contact->normal = axis;
        contact->normalCopy = axis;
        contact->hitPoint.AddScaled(-depth, axis);
        contact->triangleFeature = 1;
        contact->triangleIndex = this - pTrianglesArray;
        return 1;
    }
    case 1:
    case 2:
    case 3: {
        scVertex *vertex = FindMin(axis);
        cCollisionInfo *contact = coll.AddPointCollision(vertex);
        if (!contact)
            return 0;
        contact->hitPoint = vertex->m_a;
        contact->normal = axis;
        contact->triangleFeature = 1;
        contact->triangleIndex = this - pTrianglesArray;
        contact->normalCopy = contact->normal;
        contact->dist = box.FindCollisionDepth(contact->hitPoint, contact->normal);
        return 1;
    }
    case 4:
    case 5:
    case 6:
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
    case 12: {
        int edgeEnd[3] = { 0, 0, 1 };     // [inferred] PS2 copies them from the statics _1259/_1260
        int edgeStart[3] = { 1, 2, 2 };
        int index = axisIndex - 4;
        int boxAxis = index / 3;
        int edge = index - boxAxis * 3;
        int start = edgeStart[edge];
        int end = edgeEnd[edge];
        const scVertex *from = vertices[start];
        const scVertex *to = vertices[end];
        cCollisionInfo *contact = coll.AddEdgeCollision(from, to, this);
        if (!contact)
            return 0;
        Vector point;
        box.FindMax(axis, &point);
        Vector cross;
        cross.CrossProduct(axis, box.m_axis[boxAxis]);
        float pointDot = point.Dot(cross);
        Vector direction;
        direction = to->m_a;
        direction -= from->m_a;
        float fraction = direction.Dot(cross);
        if (TriangleFAbs(fraction) < 1.0e-7f) {
            coll.ReleaseEdge(contact - coll.edgeRecords);
            return 0;
        }
        fraction = (pointDot - from->m_a.Dot(cross)) / fraction;
        scVertex interpolated;
        interpolated.Interpolate(*from, *to, fraction);
        contact->hitPoint = interpolated.m_a;
        return 1;
    }
    }
    return 0;
}

// [inferred] The square of a length from its three parts, summed z, x, y as in scSphere::FindCollisionDepth. The parts
// are loaded last to first before any product (0x0050cca5), as the arguments of a call are.
static inline float SumOfSquares(float x, float y, float z)
{
    float sum = z * z;
    sum += x * x;
    sum += y * y;
    return sum;
}

// scTriangle::FastMinAxisOverlap(const scOBox&,Vector&,float&,int&) const  (OG 0x0050cba0, 0x203 bytes; PS2 0x0022c670) --
// the axis along which box and triangle overlap least, how deep, and its number. The edge axes (4..12) come without
// being normalised, and one of the first four has to be better by a margin.
int scTriangle::FastMinAxisOverlap(const scOBox &box, Vector &axis, float &depth, int &axisIndex) const
{
    sTriBoxOverlapData data[13];
    if (!FastOverlap(box, data))
        return 0;

    axisIndex = 0;
    depth = 1e7f;
    int i;
    sTriBoxOverlapData *candidate = data;
    for (i = 0; i < 4; i++, candidate++) {
        float above = candidate->triMax + candidate->boxRadius;
        float below = candidate->boxRadius - candidate->triMin;
        const Vector &direction = candidate->axis;
        float side = direction.x * normal.x;
        side += direction.z * normal.z;
        side += direction.y * normal.y;
        if (side > 0.0f) {
            if (above < depth - 0.01f) {
                axisIndex = i;
                depth = above;
                candidate->axis *= -1.0f;
            }
        } else {
            if (below < depth - 0.001f) {
                axisIndex = i;
                depth = below;
            }
        }
    }
    for (; i < 13; i++, candidate++) {
        float above = candidate->triMax + candidate->boxRadius;
        float below = candidate->boxRadius - candidate->triMin;
        float lengthSquared = SumOfSquares(candidate->axis.x, candidate->axis.y, candidate->axis.z);
        if (lengthSquared >= 1.0e-7f) {
            float inverse = 1.0f / (float)sqrt(lengthSquared);
            if (above < below) {
                above *= inverse;
                if (above < depth - 0.001f) {
                    axisIndex = i;
                    depth = above;
                    candidate->axis *= -inverse;
                }
            } else {
                below *= inverse;
                if (below < depth - 0.01f) {
                    axisIndex = i;
                    depth = below;
                    candidate->axis *= inverse;
                }
            }
        }
    }
    axis = data[axisIndex].axis;
    return 1;
}

// sTriBoxOverlapData::IsSeparated() const  (OG 0x0050d740, 0x25 bytes) -- do the two extents miss each other?
int sTriBoxOverlapData::IsSeparated() const
{
    if (boxRadius < triMin || -boxRadius > triMax)
        return 1;
    return 0;
}
