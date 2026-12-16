// Brick Modifier.cpp - cLegoBrickObject's brick-editing surface. PS2 twin Brick Modifier.cpp.
// Backend base.
//
// OPENED AT t1240. The compiland's PC TU starts at the shared-header 2*PI constant 0x004037a0 and
// runs 0x004037b0..0x00403850 -- ChangeBrickModel, GetModelPointer, MoveThisBrick,
// PositionThisBrick -- ending where Lego Bricks.cpp's own block begins at 0x00403890.
//
// ⭐ include/LegoBricks.h HAD ALREADY RECORDED THE TRUTH: its declaration reads
//     void *GetModelPointer();   // 0x004037e0 (Brick Modifier.cpp; declared only)
// The DEFINITION nevertheless sat in src/brick/LegoBricks.cpp, so the header named the compiland
// and the filing ignored it. Found by tools/audit_obj_split.py --by-owner.
//
// ChangeBrickModel 0x004037b0 is the only body of this TU with no source yet.

#include "LegoBricks.h"   // cLegoBrickObject (this method is declared there)
#include "RenderObject.h" // cRenderObject::m_model (+0x08)
#include "MathsConstants.h"

// cLegoBrickObject::GetModelPointer()  (OG 0x004037e0, 0x07 bytes) — the brick's model, reached through the
// sub-object @+0x48 (model @that+8).
void *cLegoBrickObject::GetModelPointer()
{
    return cObject::m_renderObject->m_model;
}

// cLegoBrickObject::MoveThisBrick(Vector &)  (PC 0x004037f0, PAL 0x002c0ee0) -- relative move.
void cLegoBrickObject::MoveThisBrick(Vector &d)
{
    Vector pos = *GetPosition();
    pos += d;
    SetPosition(pos);
}

// cLegoBrickObject::PositionThisBrick(Vector &)  (PC 0x00403850, PAL 0x002c0f80) -- absolute move.
void cLegoBrickObject::PositionThisBrick(Vector &p)
{
    SetPosition(p);
}
