#ifndef LR2_SCSPHERE_H
#define LR2_SCSPHERE_H

// scSphere -- {Vector centre @+0x00; float radius @+0x0c}, 0x10 bytes. Oracle-attested as a TYPE (LR2.MAP:
// scOBox::GetBoundingSphere(scSphere&) const, scTerrain::Intersect(const scSphere&), scMesh::Intersect(
// scSphere&,scColl&)). Radius @+0x0c is read by scTerrain::Intersect(const scSphere&) 0x004fae47 and written
// by scOBox::GetBoundingSphere 0x005069e0.
//
// TODO(spine): src/collision/ScOBBox.cpp still carries an identical TU-local definition (it does not include
// this header). Collapse it onto this header when that TU is next touched; same layout, no codegen change.
#include "Maths.h"   // Vector

struct scSphere {
    Vector centre;   // +0x00
    float  radius;   // +0x0c
};

#endif // LR2_SCSPHERE_H
