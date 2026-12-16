// bone.cpp
#include "Bone.h"
#include "MathsConstants.h"

// PAL 0x0021f3e0. On PC the skeleton array constructor calls the same empty
// constructor as cStaticOverlayManager (0x00460680).
cBone::cBone()
{
}

// 0x004f60f0, PAL 0x0021f3f0. The whole skeleton shares one array of bones.
void cBone::Initialise(sInitBone *init, cSkeleton *owner)
{
    skeleton = owner;
    index = init->index;
    parentIndex = init->parentIndex;
    if (parentIndex >= 0)
        parent = this - index + parentIndex;
    else
        parent = 0;
    localPosition = init->position;
    localRotation = init->rotation;
    Quaternion identity(Vector(0.0f, 0.0f, 0.0f), 1.0f);
    rot = identity;
}
