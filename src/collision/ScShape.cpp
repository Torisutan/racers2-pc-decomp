// ScShape.cpp — scShape teardown (PS2 oracle: scShape.cpp per LR2.MAP: Delete/Reset/GetPmin/GetPmax/Allocate
// all found in scShape.cpp). PC cluster ~0x004f91f0-0x004f96xx, audited BY ADDRESS. scShape owns an scAABBtree
// @+0, an scTerrain @+4, and two heap buffers @+8/@+0xc. Backend: base.

#include "scFileRead.h"    // scShape
#include "ScSphere.h"
#include "MathsConstants.h"
#include "ScSphereCopy.h"
extern void operator delete(void *p);   // 0x004a41b0 engine op-delete

// [inferred] PC clears the binary32 sign bit; PAL uses the scalar ABS operation.
static inline float ShapeAbs(float value)
{
    union { float value; unsigned int bits; } number;
    number.value = value;
    number.bits &= 0x7fffffff;
    return number.value;
}

// PC 0x004fa2b0, PAL 0x00263420.
int scShape::ShapeBoxRayIntersect(scOBox &box, cCollisionInfo &contact)
{
    int hit = 0;
    float scale = box.m_halfExtent.x;
    Vector direction = box.m_axis[0];
    direction.x *= scale;
    direction.y *= scale;
    direction.z *= scale;
    contact.dist = 1.0f;
    if (m_numSpheres) {
        scSphere *sphere = m_spheres;
        scSphere *end = sphere + m_numSpheres;
        for (; sphere != end; ++sphere)
            if (sphere->RayIntersect(box.m_centre, direction, contact))
                hit = 1;
    }
    if (m_numBoxes) {
        scOBox *item = m_boxes;
        scOBox *end = item + m_numBoxes;
        for (; item != end; ++item) {
        }
    }
    if (m_tree || m_terrain) {
        if (m_tree) {
            float extentX, extentY, extentZ;
            extentX = ShapeAbs(box.m_axis[0].x) * box.m_halfExtent.x +
                       ShapeAbs(box.m_axis[2].x) * box.m_halfExtent.z +
                       ShapeAbs(box.m_axis[1].x) * box.m_halfExtent.y;
            extentY = ShapeAbs(box.m_axis[0].y) * box.m_halfExtent.x +
                       ShapeAbs(box.m_axis[2].y) * box.m_halfExtent.z +
                       ShapeAbs(box.m_axis[1].y) * box.m_halfExtent.y;
            extentZ = ShapeAbs(box.m_axis[0].z) * box.m_halfExtent.x +
                       ShapeAbs(box.m_axis[2].z) * box.m_halfExtent.z +
                       ShapeAbs(box.m_axis[1].z) * box.m_halfExtent.y;
            Vector max = box.m_centre;
            Vector min = box.m_centre;
            min.x -= extentX;
            min.y -= extentY;
            min.z -= extentZ;
            max.x += extentX;
            max.y += extentY;
            max.z += extentZ;
            if (m_tree->Intersect(min, max) &&
                m_tree->m_mesh.RayIntersect(box.m_centre, direction, contact, scAABBtree::TriList))
                hit = 1;
        }
        if (m_terrain) {
            scSphere bounds;
            bounds.radius = box.m_halfExtent.x * 0.5f;
            bounds.centre = box.m_centre;
            bounds.centre.x += bounds.radius * box.m_axis[0].x;
            bounds.centre.y += bounds.radius * box.m_axis[0].y;
            bounds.centre.z += bounds.radius * box.m_axis[0].z;
            bounds.radiusSquared = box.m_halfExtent.x * box.m_halfExtent.x;
            if (m_terrain->Intersect(bounds) &&
                m_terrain->m_mesh.RayIntersect(box.m_centre, direction, contact))
                hit = 1;
        }
    }
    return hit;
}

// PC 0x004f9cb0, PAL 0x002629b0.
void scColl::RemoveSpuriousCollisions(cCollisionInfo *contacts, int &count)
{
    int i = 0;
    while (i < count) {
        bool removed = false;
        if (contacts[i].normalSide) {
            bool opposite = false;
            const Vector &normal = contacts[i].normal;
            for (int j = 0; j < count; ++j) {
                if (contacts[j].normalSide)
                    continue;
                const Vector &otherNormal = contacts[j].normal;
                float dot = normal.z * otherNormal.z;
                dot += otherNormal.x * normal.x;
                dot += normal.y * otherNormal.y;
                if (dot < 0.0f) {
                    opposite = true;
                    break;
                }
            }
            if (opposite) {
                for (int j = i; j < count - 1; ++j)
                    contacts[j] = contacts[j + 1];
                --count;
                removed = true;
            }
        }
        if (!removed)
            ++i;
    }
}

// PC 0x004f97f0, PAL 0x00262280. Append primitive and mesh contacts for one sphere.
int scShape::Intersect(scSphere &sphere)
{
    int hit = 0;
    if (m_numSpheres) {
        scSphere *item = m_spheres;
        scSphere *end = item + m_numSpheres;
        for (; item != end; ++item)
            if (item->Intersect(sphere))
                hit = 1;
    }
    if (m_numBoxes) {
        scOBox *item = m_boxes;
        scOBox *end = item + m_numBoxes;
        for (; item != end; ++item)
            if (item->Intersect(sphere, 0))
                hit = 1;
    }
    if (m_tree || m_terrain) {
        scColl coll;
        int intersects;
        if (m_tree)
            intersects = m_tree->Intersect(sphere, coll);
        else
            intersects = m_terrain->Intersect(sphere, coll);
        if (intersects) {
            hit = 1;
            scCollisionManager *manager = pCollisionManager;
            int &count = manager->numContacts;
            int total = coll.pointCount + coll.planeCount + coll.edgeCount;
            if (total && count + total <= 256) {
                int firstContact = count;
                if (coll.planeCount) {
                    int visited = 0;
                    scTriangle * *slot = coll.planes;
                    cCollisionInfo *record = coll.planeRecords;
                    for (int i = 0; visited < coll.planeCount && i < 16; ++i, ++slot, ++record) {
                        if ((int)*slot > 16) {
                            manager->contacts[count] = *record;
                            cCollisionInfo &contact = manager->contacts[count];
                            contact.normalSide =
                                contact.hitPoint.z * contact.normal.z + contact.hitPoint.y * contact.normal.y + contact.hitPoint.x * contact.normal.x <
                                sphere.centre.z * contact.normal.z + sphere.centre.y * contact.normal.y + sphere.centre.x * contact.normal.x;
                            ++count;
                            ++visited;
                        }
                    }
                }
                if (coll.pointCount) {
                    int visited = 0;
                    scVertex * *slot = coll.points;
                    cCollisionInfo *record = coll.pointRecords;
                    for (int i = 0; visited < coll.pointCount && i < 32; ++i, ++slot, ++record) {
                        if ((int)*slot > 32) {
                            manager->contacts[count] = *record;
                            cCollisionInfo &contact = manager->contacts[count];
                            contact.normalSide =
                                contact.hitPoint.z * contact.normal.z + contact.hitPoint.y * contact.normal.y + contact.hitPoint.x * contact.normal.x <
                                sphere.centre.z * contact.normal.z + sphere.centre.y * contact.normal.y + sphere.centre.x * contact.normal.x;
                            ++count;
                            ++visited;
                        }
                    }
                }
                if (coll.edgeCount) {
                    int visited = 0;
                    scEdge *slot = coll.edges;
                    cCollisionInfo *record = coll.edgeRecords;
                    for (int i = 0; visited < coll.edgeCount && i < 32; ++i, ++slot, ++record) {
                        if ((int)slot->v0 > 32) {
                            if (slot->ComputeDepthAndNormal(coll.box, record)) {
                                manager->contacts[count] = *record;
                                cCollisionInfo &contact = manager->contacts[count];
                                contact.normalSide =
                                    contact.hitPoint.z * contact.normal.z + contact.hitPoint.y * contact.normal.y + contact.hitPoint.x * contact.normal.x <
                                    sphere.centre.z * contact.normal.z + sphere.centre.y * contact.normal.y + sphere.centre.x * contact.normal.x;
                                ++count;
                            }
                            ++visited;
                        }
                    }
                }
                int appended = count - firstContact;
                coll.RemoveSpuriousCollisions(&manager->contacts[firstContact], appended);
                count = firstContact + appended;
            }
        }
    }
    return hit;
}

// PC 0x004f96a0, PAL 0x00262000. Query each primitive in the relative object frame.
int scShape::Intersect(scShape *other)
{
    int hit = 0;
    if (other->m_numSpheres) {
        scSphere transformed;
        scSphere *sphere = other->m_spheres;
        scSphere *end = sphere + other->m_numSpheres;
        for (; sphere != end; ++sphere) {
            transformed = *sphere;
            transformed.Transform(&pCollisionManager->relativePhysics);
            if (Intersect(transformed))
                hit = 1;
        }
    }
    if (other->m_numBoxes) {
        scOBox transformed;
        scOBox *box = other->m_boxes;
        scOBox *end = box + other->m_numBoxes;
        for (; box != end; ++box) {
            scPhysics *physics = &pCollisionManager->relativePhysics;
            transformed = *box;
            transformed.m_centre *= physics->mat;
            transformed.m_centre += physics->pos;
            transformed.m_axis[0] *= physics->mat;
            transformed.m_axis[1] *= physics->mat;
            transformed.m_axis[2] *= physics->mat;
            if (Intersect(transformed))
                hit = 1;
        }
    }
    return hit;
}

// Delete's `delete m_terrain` / `delete m_tree` use the real non-virtual dtors declared in scFileRead.h
// (~scTerrain 0x004fae20, ~scAABBtree 0x00508ec0): MSVC inlines the scalar delete into dtor call + op-delete.
// Reset (0x004f9150) ICF-folds with cBoundingBox::Reset.

// scShape::scShape(cTerrain2*)  (OG 0x004f9110, 0x3d; PS2 0x70) -- construct a collision shape over a
// terrain: reset the six fields, allocate the shape with a single terrain slot, reset the owned scTerrain's
// embedded scMesh (@terrain+4), clear the terrain's first field, then hand the cTerrain2 to
// scTerrain::Build. Returns `this` (`mov eax,esi`), and `ret 4` = ONE stack argument.
//
// NAME PINNED WITHOUT USING THE FOLDER, WHICH WOULD HAVE MISLED. The address sits beside cBoundingBox rows
// in src/collision/BoundingBox.cpp, and the oracle files cBoundingBox under Models.cpp -- neither owns it.
// The class comes from the CALLEES: the first two calls take ecx = this and resolve to scShape::Reset and
// scShape::Allocate, so `this` IS an scShape. LR2.MAP's scShape.cpp then supplies the exact overload --
// it lists BOTH `scShape::scShape()` (0x28) and `scShape::scShape(cTerrain2*)` (0x70), and `ret 4` selects
// the second. The argument type is corroborated by the last callee, scTerrain::Build(cTerrain2*).
scShape::scShape(cTerrain2 *terrain)
{
    Reset();
    Allocate(0, 0, 0, 1);

    m_terrain->Reset();
    m_terrain->Build(terrain);
}

// scShape::Allocate(int,int,int,int)  (OG 0x004f9490, 0x1b0; PS2 0x00261ce0) -- throw the old parts away and make room for
// the given numbers of spheres and boxes, and for a tree or a terrain if asked for.
void scShape::Allocate(int spheres, int boxes, int tree, int terrain)
{
    Delete();
    if (spheres > 0)
        m_spheres = new scSphere[spheres];
    else
        m_spheres = 0;
    if (boxes > 0)
        m_boxes = new scOBox[boxes];
    else
        m_boxes = 0;
    if (tree)
        m_tree = new scAABBtree;
    else
        m_tree = 0;
    if (terrain)
        m_terrain = new scTerrain;
    else
        m_terrain = 0;
}

// scShape::Delete()  (OG 0x004f9640, 0x5b bytes; PS2 0x261f60) — release the shape's owned resources: destroy
// + op-delete the scTerrain (@+4) then the scAABBtree (@+0), op-delete the two heap buffers (@+8, @+0xc) if
// present, then Reset the six fields. The scalar-delete of each sub-object is split on PC into RealDtor +
// op-delete. Body-confirmed == PS2 scShape::Delete (PS2 renders the buffer frees as delete[] with the alloc-
// header offset + inlines Reset; PC calls plain operator delete + the out-of-line Reset — PC is canonical).
// Statement shape from the PS2 twin (Delete__7scShapeFv 0x261f60): the two owned objects are plain
// delete (the compiler's own null test), the two arrays carry an explicit source null test as well.
void scShape::Delete()
{
    delete m_terrain;
    delete m_tree;
    if (m_spheres)
        delete[] m_spheres;
    if (m_boxes)
        delete[] m_boxes;
    Reset();
}

#include "Maths.h"   // Vector

// The component-wise AABB accumulators, defined in src/collision/BoundingBox.cpp. The PS2 twin
// INLINES these comparisons; the PC outlines them into these two helpers.
void AABB_ExpandMin(Vector *dst, const Vector *src);   // 0x004f9170
void AABB_ExpandMax(Vector *dst, const Vector *src);   // 0x004f91b0

// scShape::GetPmin() const  (OG 0x004f91f0, 0x14a bytes; PS2 0x00261860) -- the minimum corner of everything the
// shape owns.
Vector scShape::GetPmin() const
{
    Vector out(1e8f, 1e8f, 1e8f);
    int i;
    for (i = 0; i < m_numSpheres; i++) {
        const scSphere &sphere = m_spheres[i];
        Vector corner(sphere.centre.x - sphere.radius, sphere.centre.y - sphere.radius,
                      sphere.centre.z - sphere.radius);
        AABB_ExpandMin(&out, &corner);
    }
    for (i = 0; i < m_numBoxes; i++)
        AABB_ExpandMin(&out, &m_boxes[i].GetPmin());
    if (m_tree)
        AABB_ExpandMin(&out, &m_tree->GetPmin());
    if (m_terrain)
        AABB_ExpandMin(&out, &m_terrain->GetPmin());
    return out;
}

// scShape::GetPmax() const  (OG 0x004f9340, 0x14a bytes; PS2 0x00261aa0) -- the maximum corner of everything the
// shape owns.
Vector scShape::GetPmax() const
{
    Vector out(-1e8f, -1e8f, -1e8f);
    int i;
    for (i = 0; i < m_numSpheres; i++) {
        const scSphere &sphere = m_spheres[i];
        Vector corner(sphere.centre.x + sphere.radius, sphere.centre.y + sphere.radius,
                      sphere.centre.z + sphere.radius);
        AABB_ExpandMax(&out, &corner);
    }
    for (i = 0; i < m_numBoxes; i++)
        AABB_ExpandMax(&out, &m_boxes[i].GetPmax());
    if (m_tree)
        AABB_ExpandMax(&out, &m_tree->GetPmax());
    if (m_terrain)
        AABB_ExpandMax(&out, &m_terrain->GetPmax());
    return out;
}

// scShape::RayIntersect(const Vector&, const Vector&, cCollisionInfo&)  (OG 0x004fa210, 0x91 bytes;
// PS2 0x002632b0) -- the boxes are not tested.
int scShape::RayIntersect(const Vector &origin, const Vector &direction, cCollisionInfo &info)
{
    int hit = 0;
    for (int i = 0; i < m_numSpheres; i++) {
        if (m_spheres[i].RayIntersect(origin, direction, info))
            hit = 1;
    }
    if (m_tree || m_terrain) {
        int meshHit;
        if (m_tree)
            meshHit = m_tree->RayIntersect(origin, direction, info);
        else
            meshHit = m_terrain->RayIntersect(origin, direction, info);
        if (meshHit)
            return 1;
    }
    return hit;
}
