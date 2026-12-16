#ifndef LR2_SPLINEPOINT_H
#define LR2_SPLINEPOINT_H

// Start position of spline points and AI quad corners. Header name [inferred].
#include "Maths.h"   // Vector

// Where a new spline point or AI quad corner starts. Name [inferred]; both cSpline::cSpline 0x004d0c80 and
// cAIQuad::cAIQuad 0x004b57f0 fill their arrays from it.
extern Vector DefaultSplinePoint;   // 0x006e4e20  (0, 0, 7)
extern Quaternion DefaultOrientation;   // 0x0067b700

// A Vector that starts at the default point. Name [inferred].
struct sSplinePoint : Vector {
    sSplinePoint() : Vector(DefaultSplinePoint) {}
};

#endif // LR2_SPLINEPOINT_H
