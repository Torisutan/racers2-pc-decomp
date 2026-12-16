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

int scColl::FindEdgeWithPoint(const scVertex *vertex) const
{
    const scEdge *edge = edges;
    for (int remaining = edgeCount; remaining > 0; --remaining, ++edge) {
        if (edge->v0 == vertex || edge->v1 == vertex)
            return edgeCount - remaining;
    }
    return -1;
}

int scColl::FindPoint(const scVertex *vertex) const
{
    scVertex *const *point = points;
    for (int remaining = pointCount; remaining > 0; --remaining, ++point) {
        if (*point == vertex)
            return pointCount - remaining;
    }
    return -1;
}

// PC 0x0050bc30. Puts the slot at the head of the free list; both links hold the old head.
void scColl::ReleaseEdge(int slot)
{
    edges[slot].nextFree0 = edgeFreeHead;
    edges[slot].nextFree1 = edgeFreeHead;
    edgeFreeHead = slot;
    --edgeCount;
}

int scColl::FindEdge(const scVertex *v0, const scVertex *v1) const
{
    int remaining = edgeCount;
    const scEdge *edge = edges;
    while (remaining > 0) {
        if (edge->v0 == v0 && edge->v1 == v1)
            return edgeCount - remaining;
        --remaining;
        ++edge;
    }
    return -1;
}

int scColl::FindPlaneWithEdge(const scVertex *v0, const scVertex *v1) const
{
    scTriangle *const *plane = planes;
    for (int remaining = planeCount; remaining > 0; --remaining, ++plane) {
        const scVertex *const *vertex = (*plane)->vertices;
        for (int i = 0; i < 3; ++i, ++vertex) {
            if (*vertex == v0 || *vertex == v1)
                return planeCount - remaining;
        }
    }
    return -1;
}

void scColl::ReleasePointContacts(const scVertex *v0, const scVertex *v1)
{
    int remaining = pointCount;
    scVertex *const *point = points;
    while (remaining > 0) {
        if (*point == v0) {
            int slot = pointCount - remaining;
            if (slot >= 0) {
                pointFreeLinks[slot] = pointFreeHead;
                pointFreeHead = slot;
                --pointCount;
            }
            break;
        }
        --remaining;
        ++point;
    }

    remaining = pointCount;
    point = points;
    while (remaining > 0 && *point != v1) {
        --remaining;
        ++point;
    }
    if (remaining > 0) {
        int slot = pointCount - remaining;
        pointFreeLinks[slot] = pointFreeHead;
        pointFreeHead = slot;
        --pointCount;
    }
}

// PC 0x0050ca30. Same plane walk as the header-inline form; PAL 0x0022c490.
int scColl::FindPlaneWithPoint(const scVertex *vertex) const
{
    scTriangle *const *plane = planes;
    for (int remaining = planeCount; remaining > 0; --remaining, ++plane) {
        const scTriangle &triangle = **plane;
        if (triangle.v0 == vertex || triangle.v1 == vertex || triangle.v2 == vertex)
            return planeCount - remaining;
    }
    return -1;
}

// PC 0x0050ca70, PAL 0x0022c4f0.
int scColl::FindCoplanarPlane(const Vector &normal) const
{
    scTriangle *const *plane = planes;
    for (int remaining = planeCount; remaining > 0; --remaining, ++plane) {
        const Vector &planeNormal = (*plane)->normal;
        const float dot = planeNormal.z * normal.z + planeNormal.y * normal.y + planeNormal.x * normal.x;
        if (dot > 0.99f)
            return planeCount - remaining;
    }
    return -1;
}

// PC 0x0050cad0, PAL 0x0022c570. Walks the triangle's three vertices; for each one frees
// its point slot and every edge slot that names it.
void scColl::DeletePlaneLinks(const scTriangle *triangle)
{
    scVertex *const *vertex = triangle->vertices;
    for (int corner = 3; corner > 0; --corner, ++vertex) {
        int slot = -1;
        scVertex *const *point = points;
        for (int remaining = pointCount; remaining > 0; --remaining, ++point) {
            if (*point == *vertex) {
                slot = pointCount - remaining;
                break;
            }
        }
        if (slot >= 0) {
            pointFreeLinks[slot] = pointFreeHead;
            pointFreeHead = slot;
            --pointCount;
        }

        slot = -1;
        const scEdge *edge = edges;
        for (int edgesLeft = edgeCount; edgesLeft > 0; --edgesLeft, ++edge) {
            if (edge->v0 == *vertex || edge->v1 == *vertex) {
                slot = edgeCount - edgesLeft;
                break;
            }
        }
        if (slot >= 0) {
            edges[slot].nextFree0 = edgeFreeHead;
            edges[slot].nextFree1 = edgeFreeHead;
            edgeFreeHead = slot;
            --edgeCount;
        }
    }
}

// PC0x0050b910, PAL0x0022b6a0.
cCollisionInfo *scColl::AddPointCollision(const scVertex *vertex)
{
    if (FindPoint(vertex) >= 0)
        return 0;
    if (FindEdgeWithPoint(vertex) >= 0)
        return 0;
    if (FindPlaneWithPoint(vertex) >= 0)
        return 0;
    if (pointCount >= 32)
        return 0;
    int slot = pointCount;
    if (pointFreeHead >= 0) {
        slot = pointFreeHead;
        pointFreeHead = pointFreeLinks[slot];
    }
    ++pointCount;
    points[slot] = const_cast<scVertex *>(vertex);
    return &pointRecords[slot];
}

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
    contact->f4a |= 2;
    contact->f4a = (contact->f4a & 3) | ((triangle - pTrianglesArray) << 2);

    scVertex interpolated;
    interpolated.Interpolate(*from, *to, fraction);
    contact->hitPoint = interpolated.m_a;
    contact->normal = interpolated.m_b;

    const float normalSquared = contact->normal.Dot(contact->normal);
    if (normalSquared < 1.0e-5f)
        return 0;
    const float inverseLength = 1.0f / -static_cast<float>(sqrt(normalSquared));
    contact->normal.x *= inverseLength;
    contact->normal.y *= inverseLength;
    contact->normal.z *= inverseLength;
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
    Vector &contactNormal = contact->normal;
    contactNormal = normal;
    contactNormal.x *= -1.0f;
    contactNormal.y *= -1.0f;
    contactNormal.z *= -1.0f;
    contact->normalCopy = contactNormal;
    contact->dist = depth;
    contact->hitPoint = centre;
    distance = -distance;
    contact->hitPoint.x += distance * normal.x;
    contact->hitPoint.y += distance * normal.y;
    contact->hitPoint.z += distance * normal.z;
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
