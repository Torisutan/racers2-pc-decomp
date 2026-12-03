#ifndef LR2_PARTITIONERSTATIC_H
#define LR2_PARTITIONERSTATIC_H

// scPartitionerStatic.cpp — the static-object voxel grid. PS2 oracle: scPartitionerStatic.cpp
// (12 functions, 9 data). PC cluster ~0x005084xx-0x005089xx. The grid/Intersect/Add/Update bodies
// are FP/spatial-heavy and not yet reconstructed; see src/partitioner/Unimplemented.cpp.

#include "PartitionerList.h"

struct Vector;
struct scPartitionerInfo;
struct scPartitionerMobile;
struct cCollisionInfo;

// A grid cell: the head of a singly-linked list of the objects occupying it. Attributed HIGH — the
// grid ctor (0x00508690) builds its voxel array by looping this ctor.
struct scVoxel {
    void *head;   // +0x00
    scVoxel();    // 0x005084b0
    void RemoveInfo(scPartitionerInfo *info, void *pool);   // 0x005084e0 unlink info's node from this cell [DONE base]
};

// 0x24 bytes. Fields not yet mapped; kept opaque so the size is honest and no field is invented.
struct scPartitionerStatic {
    char _opaque[0x24];

    scPartitionerStatic(int a, const Vector &v, float f, int b, scNodeBuffer *pool); // 0x00508690
    // [2026-09-03 tick 223 CORRECTION] These two carried INVENTED names, GetCell and Insert. The oracle
    // gives scPartitionerStatic exactly twelve method symbols -- Add, AddUnique, GetVoxel, Intersect,
    // RayIntersect, Remove, Update, ctor, dtor and their mwcats aliases -- and neither GetCell nor
    // Insert is among them. GetVoxel was already the ps2_name on 0x00508500's own row, so the header
    // had been disagreeing with the ledger; Add is the oracle name for 0x00508740.
    // WHY THE NAME AUDIT MISSED Insert: tools/audit_header_names.py tested `name in MAP`, a bare
    // substring over the whole map, and Insert matched scList32::InsertItem in a DIFFERENT class. The
    // tool now requires the class-scoped mangled form Name__<len><Class>.
    scVoxel *GetVoxel(int x, int y);                   // 0x00508500 voxel at grid coord (x,y) [DONE base]
    // Return type corrected to void with the name: the OG leaves whatever the loop counter happens to
    // hold in eax and never sets a result deliberately, which is what a void function does. The old
    // `int` was part of the same invented declaration.
    void Add(scPartitionerInfo *info);                 // 0x00508740
    void Remove(scPartitionerInfo *info);              // 0x00508840
    void Update(scPartitionerInfo *info);              // 0x00508890
    void Intersect(scPartitionerMobile *mobile);       // 0x005088b0
    unsigned RayIntersect(scPartitionerInfo *info, const Vector &a, const Vector &dir,
                          cCollisionInfo &ci);         // 0x005088f0
};

#endif // LR2_PARTITIONERSTATIC_H
