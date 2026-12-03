// Brick Collision.cpp — cBrickCollisionData. PS2 twin Brick Collision.cpp / cBrickCollisionData. Backend base.

#include "UniqueBlocks.h"    // cBrickCollisionData (spine) + cLegoUniqueBlocks owner
#include "MemorySystem.h"    // cMemorySystem::GetMemorySys()->GetMemoryHigh (the 140000-byte grid pool alloc)

// cBrickCollisionData::cBrickCollisionData(cLegoUniqueBlocks*)  (OG 0x004034e0, 0x28 bytes; PS2 0x002d3670) —
// store the owning unique-block, then allocate the 140000-byte voxel-flag grid from the high heap. Written as a
// CHAINED expression (GetMemorySys()->GetMemoryHigh) so MSVC pushes the two GetMemoryHigh args before the
// GetMemorySys call, then loads the singleton into ecx — matching the OG's push-args-first scheduling.
cBrickCollisionData::cBrickCollisionData(cLegoUniqueBlocks *owner)
{
    this->owner = owner;
    this->grid = cMemorySystem::GetMemorySys()->GetMemoryHigh(140000, "Memory for storing car builder collision data ");
}

// cBrickCollisionData::~cBrickCollisionData()  (OG 0x00403510, 0x15 bytes; PS2 Brick Collision.cpp) — return the
// 140000-byte voxel-flag grid to the heap. TWO statements here (unlike the ctor's chained form): the arg
// (this->grid) depends on `this`, so MSVC preserves `this` in esi across the GetMemorySys call and loads the
// grid pointer AFTER it returns — the OG's push-esi / load-arg-after shape.
cBrickCollisionData::~cBrickCollisionData()
{
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(this->grid);
}

// cBrickCollisionData::RotateGridCoords(const sBCDGridVector&, sBCDGridVector&, const sBCDGridVector&, int)
// (OG 0x00403530, 0x92 bytes; PS2 0x002d3720) — map `in` grid coords through a 90-degree orientation `ori`
// into `out`, mirroring against the grid dimensions `dims` (this is unused). Branch order follows the OG:
// ori==1 first, then the ori!=2 block (nested ori!=3 -> plain copy, else the ori==3 case), then the ori==2
// tail. The default is a whole-vector (dword) copy.
void cBrickCollisionData::RotateGridCoords(const sBCDGridVector &dims, sBCDGridVector &out,
                                           const sBCDGridVector &in, int ori)
{
    switch (ori) {
    case 1:
        out.x = in.z;
        out.y = in.y;
        out.z = (dims.z - in.x) - 1;
        break;
    case 2:
        out.x = (dims.x - in.x) - 1;
        out.y = in.y;
        out.z = (dims.z - in.z) - 1;
        break;
    case 3:
        out.x = (dims.x - in.z) - 1;
        out.y = in.y;
        out.z = in.x;
        break;
    default:
        out = in;
        break;
    }
}

// cBrickCollisionData::GetVoxelFlags(int block, int rot, const sBCDGridVector&)  (OG 0x004036d0, 0x9f bytes;
// PS2 0x002d3930) — fetch the block's grid dimensions (from the record pointer array @+0xc, dword @rec+8),
// rotate the query position `pos` into the block's local frame (ori = 4 - rot), then return the address of the
// voxel-flag byte: base[block] + ((dims.z*out.y + out.z)*dims.x + out.x). All axis reads are unsigned bytes.
int cBrickCollisionData::GetVoxelFlags(int block, int rot, const sBCDGridVector &pos)
{
    char *base = (char *)this;
    void *rec = *(void **)(base + 0xc + block * 4);
    sBCDGridVector dims = *(sBCDGridVector *)((char *)rec + 8);
    sBCDGridVector out;
    out.x = 0;
    out.y = 0;
    out.z = 0;
    RotateGridCoords(dims, out, pos, 4 - rot);
    return ((unsigned char)dims.z * (unsigned char)out.y + (unsigned char)out.z) * (unsigned char)dims.x
         + *(int *)(base + 0x80c + block * 4)
         + (unsigned char)out.x;
}
