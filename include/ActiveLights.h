#ifndef LR2_ACTIVELIGHTS_H
#define LR2_ACTIVELIGHTS_H

#include "Maths.h"

// PAL/MAP SetupLights(const Vector*,float,int,cActiveLights&) names the type.
// PC 0x4bf150 tests the first word for -1, then reads/writes three floats.
// RenderDirectly supplies the embedded block at cRenderObject +0xd4.
struct cActiveLights {
    unsigned int mask; // enabled-light bits; -1 requests recalculation [inferred]
    Vector direction; // accumulated and normalised lighting direction [inferred]
};

typedef char ActiveLightsSizeCheck[(sizeof(cActiveLights) == 0x10) ? 1 : -1];

#endif
