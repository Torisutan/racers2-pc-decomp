// scPartitionerStatic.cpp — the static-object voxel grid (PC reconstruction). PS2 oracle:
// scPartitionerStatic.cpp. Only the small, confidently-attributed pieces are reconstructed here; the
// grid/Intersect/Add/Update bodies are FP/spatial-heavy (see Unimplemented.cpp).
// See include/PartitionerStatic.h for layout/anchors. Backend: base.

#include "PartitionerStatic.h"
#include "PartitionerInfo.h"
#include "PartitionerMobile.h"
#include "CollisionSystem.h"

// scDebug Output.cpp globals, named by LR2.MAP and the PAL pair-query twin.
extern scPhysics *pDebugStaticPhysics;        // 0x006ff034
extern scPhysics *pDebugMobilePhysics;        // 0x006ff038
extern cCollisionObject *pDebugStaticObject;  // 0x006ff03c
extern cCollisionObject *pDebugMobileObject;  // 0x006ff040

// PC 0x00508a10, PAL 0x002cd2c0. Append contacts for one object pair.
int scCollisionManager::Intersect(cCollisionObject *a, cCollisionObject *b)
{
    objectA = a;
    objectB = b;
    state4c6c = 0;
    if (a->m_partInfo.group == -3 || b->m_partInfo.group == -3) {
        cCollisionInfo &contact = contacts[numContacts];
        contact.normal = Vector(0, 1, 0);
        contact.normalCopy = Vector(0, 1, 0);
        contact.hitPoint = Vector(0, 0, 0);
        contact.dist = 0;
        contact.bodyA = a->m_atom;
        contact.bodyB = b->m_atom;
        if (numContacts < 255)
            ++numContacts;
    } else {
        if (a->m_score < b->m_score) {
            objectA = b;
            objectB = a;
        }
        scPhysics *first = &objectA->m_physics;
        scPhysics *second = &objectB->m_physics;
        scPhysics *relative = &relativePhysics;
        relative->pos.x = second->pos.x - first->pos.x;
        relative->pos.y = second->pos.y - first->pos.y;
        relative->pos.z = second->pos.z - first->pos.z;
        relative->pos.TransposedMatMul(first->mat);
        relative->mat.GetMatMulTransposedFirst(first->mat, second->mat);

        int firstContact = numContacts;
        scShape *firstShape = &objectA->m_shell->m_shape;
        scShape *secondShape = &objectB->m_shell->m_shape;
        if (objectB->m_isRay) {
            if (!ShapeBoxRayIntersect(firstShape, secondShape->m_boxes))
                return 0;
        } else {
            pDebugStaticObject = objectA;
            pDebugMobileObject = objectB;
            pDebugStaticPhysics = &objectA->m_physics;
            pDebugMobilePhysics = &objectB->m_physics;
            int hit = firstShape->Intersect(secondShape);
            pDebugStaticObject = 0;
            pDebugMobileObject = 0;
            if (!hit)
                return 0;
        }

        scPhysics physics; // Present in both twins, despite no later use.
        for (int i = firstContact; i < numContacts; ++i) {
            cCollisionInfo &contact = contacts[i];
            contact.bodyA = objectA->m_atom;
            contact.bodyB = objectB->m_atom;
            contact.normal *= objectA->m_physics.mat;
            contact.normalCopy *= objectA->m_physics.mat;
            contact.hitPoint *= objectA->m_physics.mat;
        }
    }
    return 1;
}

// PC 0x00508ca0, PAL 0x002cd520. Copy and transform the box before the ray query.
int scCollisionManager::ShapeBoxRayIntersect(scShape *shape, scOBox *box)
{
    if (numContacts >= 255)
        return 0;
    cCollisionInfo &contact = contacts[numContacts];
    scOBox transformed = *box;
    scPhysics *physics = &pCollisionManager->relativePhysics;
    transformed.m_centre *= physics->mat;
    transformed.m_centre += physics->pos;
    transformed.m_axis[0] *= physics->mat;
    transformed.m_axis[1] *= physics->mat;
    transformed.m_axis[2] *= physics->mat;
    if (!shape->ShapeBoxRayIntersect(transformed, contact))
        return 0;
    ++numContacts;
    return 1;
}

// scVoxel::scVoxel()  (OG 0x005084b0, 0x09 bytes) — empty the cell.
scVoxel::scVoxel()
{
    head = 0;
}

// scPartitionerStatic::Remove(scPartitionerInfo*)  (OG 0x00508840, 0x4a bytes) — unlink the info from every
// voxel in its footprint: iterate the grid rectangle [info+0xc, info+0x10) x [info+0x14, info+0x18) and, for
// each cell, remove the info's node (the grid's node pool is @this+0x1c). Bounds reloaded each iteration.
void scPartitionerStatic::Remove(scPartitionerInfo *info)
{
    for (int x = info->cell[0]; x < info->cell[1]; x++)
        for (int y = info->cell[2]; y < info->cell[3]; y++) {
            scVoxel *c = GetVoxel(x, y);
            c->RemoveInfo(info, pool);
        }
}

// scPartitionerStatic::GetVoxel(int x, int y)  (OG 0x00508500, 0x18 bytes) — address of the voxel at grid coord
// (x,y): grid base (@+0x20) + (y*width + x)*sizeof(scVoxel), where the row shift (log2 width) is @+0x18.
scVoxel *scPartitionerStatic::GetVoxel(int x, int y)
{
    return &voxels[(y << shift) + x];
}


// The node pool's allocator: link a fresh node for `info` in front of the current chain head and return
// the new head. 0x00507420 is ROWED as scNodeBuffer::New(void*, scNodePtr*) in
// src/partitioner/scPartitionerList.cpp -- that row is what pins both the receiver and the argument order.
struct sVoxelPoolNew { void *New(scPartitionerInfo *info, void *head); };   // 0x00507420

// scVoxel::Add(scPartitionerInfo*, scNodeBuffer*)  (OG 0x005084c0, 0x1a = 26 bytes, terminator `c2 08 00`
// at 0x005084d7 then six 0x90 -- SIZE VERIFIED AT THE TERMINATOR FROM THE PE).
//
// ORACLE-NAMED, and this time the address-less story is CHECKED rather than assumed (tick 59's lesson):
// LR2.MAP's scPartitionerStatic.cpp lists exactly ONE scVoxel .text row -- the constructor, PS2
// 0x002CC5F0 -- while carrying `Add__7scVoxelFP17scPartitionerInfoP12scNodeBuffer` and
// `Delete__7scVoxelFP17scPartitionerInfoP12scNodeBuffer` as symbols with NO address, i.e. inlined on PS2.
// The parse that established that absence returns the full 5802 .text rows, so the gap is real.
//
// The mangling gives both parameter types outright: scPartitionerInfo* then scNodeBuffer*. That second
// type is exactly what the body treats arg2 as -- the receiver of scNodeBuffer::New.
//
// BRACKETED by scVoxel::scVoxel (0x005084b0) and this class's Delete/RemoveInfo (0x005084e0), both DONE
// rows of this TU, with nothing rowed between. Add and Delete are the only two scVoxel methods the oracle
// names, and the Delete slot is already taken by 0x005084e0 -- so this is Add.
//
// The method name is the ORACLE's; the enclosing struct is a TU-LOCAL view because
// include/PartitionerStatic.h has THREE includers and may not be added to.
struct scVoxelAddView { void *head; void Add(scPartitionerInfo *info, void *pool); };   // 0x005084c0

void scVoxelAddView::Add(scPartitionerInfo *info, void *pool)
{
    head = ((sVoxelPoolNew *)pool)->New(info, head);
}

// The node pool that unlinks a partitioner-info node from a voxel's chain (thiscall on the pool).
struct sVoxelPool { void Fn507470(scPartitionerInfo *info, scVoxel *v); };   // 0x00507470

// scVoxel::RemoveInfo(scPartitionerInfo*, void* pool)  (OG 0x005084e0, 0x12 bytes) — forward to the pool's node
// unlinker: pool->Fn507470(info, this).
void scVoxel::RemoveInfo(scPartitionerInfo *info, void *pool)
{
    ((sVoxelPool *)pool)->Fn507470(info, this);
}

extern float g_half52f408;   // 0x0052f408 (= 0.5f, shared pool constant)

// scPartitionerStatic::Add(scPartitionerInfo*)  (OG 0x00508740, 0xff bytes; PS2 0x002cca30) -- convert the
// info's world-space bounding box (@+0x1c min x, @+0x20 min y, @+0x24 max x, @+0x28 max y) into the grid
// rectangle the Remove path above already iterates (@+0xc x0, @+0x14 y0, @+0x10 x1, @+0x18 y1), clamp it
// to the grid, then link the info into every voxel it covers.
// The min edges take -0.5 and the max edges +0.5 before truncation, which is how the OG rounds outward.
// The origin is NOT one point: x uses @this+0 and y uses @this+8. Scale @+0x10, grid width @+0x14.
// Bounds are re-read from the info at the bottom of every iteration, exactly as Remove spells it.
void scPartitionerStatic::Add(scPartitionerInfo *info)
{
    float t;
    int w = width;
    int n;
    float scale = cellScale;

    t = (info->minX - originX) * scale - g_half52f408;
    __asm { fld t }
    __asm { fistp n }
    info->cell[0] = n;
    t = (info->minZ - originZ) * scale - g_half52f408;
    __asm { fld t }
    __asm { fistp n }
    info->cell[2] = n;
    t = (info->maxX - originX) * scale + g_half52f408;
    __asm { fld t }
    __asm { fistp n }
    info->cell[1] = n;
    t = (info->maxZ - originZ) * scale + g_half52f408;
    __asm { fld t }
    __asm { fistp n }
    info->cell[3] = n;

    if (info->cell[0] < 0) info->cell[0] = 0;
    if (info->cell[2] < 0) info->cell[2] = 0;
    if (info->cell[1] >= w) info->cell[1] = w - 1;
    if (info->cell[3] >= w) info->cell[3] = w - 1;

    for (int x = info->cell[0]; x < info->cell[1]; x++)
        for (int y = info->cell[2]; y < info->cell[3]; y++) {
            scVoxelAddView *c = (scVoxelAddView *)GetVoxel(x, y);
            c->Add(info, pool);
        }
}

// scPartitionerStatic::Update(scPartitionerInfo*)  (OG 0x00508890, 0x1b bytes; PS2 0x002ccda0) -- re-place
// a static object whose bounds moved: drop it from every voxel it currently occupies, then re-insert it
// against its new box. The whole body is those two calls, in that order, on the same info.
// Both callees are byte-verified rows of this TU, and Update is one of the twelve oracle-attested
// scPartitionerStatic methods, so nothing here is inferred.
// The PS2 twin is 0x128 against this 0x1b because it does the work inline instead of calling the pair;
// a genuine forwarder sitting far below the TU's usual size band is expected, not an anomaly.
void scPartitionerStatic::Update(scPartitionerInfo *info)
{
    Remove(info);
    Add(info);
}

// The single call scPartitionerStatic::Intersect makes on itself. 0x00508520 has no oracle symbol and
// no declaration anywhere in the tree, so it takes a POSITIONAL name here rather than an invented
// semantic one -- the same convention PartitionerMobile.h:30 uses for Combine507a80. A CAST-ONLY view
// declares no member of scPartitionerStatic, so that class's 0x24 layout is untouched.
struct scPartitionerStaticFn {
    void Fn508520(scPartitionerInfo *info);   // 0x00508520 [declared-only, POSITIONAL -- unattested]
};

// scPartitionerStatic::Intersect(scPartitionerMobile*)  (OG 0x005088b0, 0x37 bytes) -- walk the mobile
// set's X-span node list (head @mobile+4) and hand every item to the per-item test at 0x00508520,
// skipping the three sentinel tags -1/-2/-3 that mark a non-participating entry. The node walk is the
// standard scNodePtr chain (item @+0x00, next @+0x08); the tag lives at item+0x04.
void scPartitionerStatic::Intersect(scPartitionerMobile *mobile)
{
    scNodePtr *node = mobile->xList.head;
    while (node != 0) {
        scPartitionerInfo *item = (scPartitionerInfo *)node->item;
        int tag = item->group;
        if (tag != -1 && tag != -2 && tag != -3)
            ((scPartitionerStaticFn *)this)->Fn508520(item);
        node = node->next;
    }
}
