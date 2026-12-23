// scVisualisation.cpp: LR2.MAP lists the file as wholly unused, right after scShape.cpp in the link; here its .obj is
// 0x004f8e00..0x004f90b5, right before scShape.cpp, and holds only start-up code for objects nothing reads.
#include "MathsConstants.h"     // TWO_PI: this compiland's copy is 0x006f0940

// TODO: eight more objects whose constructors do nothing start up here (0x004f8e20..0x004f8f10); their types are not known.

// The corners of a box round the origin, half size 1. Names [inferred].
static const Vector BoxCorners[8] = {   // 0x006ef6e0
    Vector(-1.0f, -1.0f, -1.0f),
    Vector(1.0f, -1.0f, -1.0f),
    Vector(1.0f, -1.0f, 1.0f),
    Vector(-1.0f, -1.0f, 1.0f),
    Vector(-1.0f, 1.0f, -1.0f),
    Vector(1.0f, 1.0f, -1.0f),
    Vector(1.0f, 1.0f, 1.0f),
    Vector(-1.0f, 1.0f, 1.0f)
};
static const Vector NoOffset(0.0f, 0.0f, 0.0f);                          // 0x006e66d0
static const Quaternion NoRotation(Vector(0.0f, 0.0f, 0.0f), 1.0f);      // 0x006f9948
