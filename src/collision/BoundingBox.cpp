// BoundingBox.cpp -- AABB / cBoundingBox helper leaves (LR2, PC). Cluster ~0x004f90e0-0x004f91b0.
// PS2 area: scAABBtree.cpp / cBoundingBox (min/max Vector3 corners). The min/max helpers expand a box
// corner component-wise; the reset zeroes the 6 floats. No distinct PS2 symbol for these leaves yet ->
// local descriptive names + TODO. Backend base.

#include "Maths.h"   // Vector - spine type (was a local POD copy; the OG Vector has ctors)

// FUN_004f90e0 -- index of the highest set bit of x (position where x>>i == 1), or -1 if none.
int HighestSetBitIndex(int x)
{
    int idx = -1;
    int i = 0;
    do {
        if (x == 1)
            idx = i;
        i++;
        x >>= 1;
    } while (i < 0x20);
    return idx;
}

// cBoundingBox: two Vector3 corners (min @+0x00, max @+0x0c). 0x18 bytes.
struct cBoundingBox {
    Vector mn;   // +0x00
    Vector mx;   // +0x0c
    cBoundingBox();   // FUN_004f9100
    void Reset();     // FUN_004f9150
};

// FUN_004f9100 -- cBoundingBox default ctor: reset both corners to zero, return this.
cBoundingBox::cBoundingBox()
{
    Reset();
}

// FUN_004f9150 -- zero the box's two corners (6 floats). = PS2 cBoundingBox::Reset() (inlined on PS2;
// a real member since 2026-12-05; the old free __fastcall AABB_Reset(float*) was a stand-in).
void cBoundingBox::Reset()
{
    mn.x = 0;
    mn.y = 0;
    mn.z = 0;
    mx.x = 0;
    mx.z = 0;
    mx.y = 0;
}

// FUN_004f9170 -- pull a corner down to the component-wise minimum of dst and src.
void AABB_ExpandMin(Vector *dst, const Vector *src)
{
    if (src->x < dst->x)
        dst->x = src->x;
    if (src->y < dst->y)
        dst->y = src->y;
    if (src->z < dst->z)
        dst->z = src->z;
}

// FUN_004f91b0 -- push a corner up to the component-wise maximum of dst and src.
void AABB_ExpandMax(Vector *dst, const Vector *src)
{
    if (src->x > dst->x)
        dst->x = src->x;
    if (src->y > dst->y)
        dst->y = src->y;
    if (src->z > dst->z)
        dst->z = src->z;
}
