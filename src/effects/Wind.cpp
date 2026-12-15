// Wind.cpp — cEffectWind. PS2 twin Wind.cpp / cEffectWind. Backend base.

#include "Wind.h"
#include "MathsConstants.h"

// cEffectWind::cEffectWind()  (OG 0x0047b230; PS2 __ct__11cEffectWind) -- zero the state fields and seed the two
// gust constants (5.0f scale, 0.5f bias). PS2 body identical (same offsets/constants).
cEffectWind::cEffectWind()
{
    field0 = 0;
    field4 = 0;
    field8 = 0;
    field18 = 0;
    field1c = 0;
    field20 = 0;
    gustScale = 5.0f;
    gustBias = 0.5f;
    field38 = 0;
}
