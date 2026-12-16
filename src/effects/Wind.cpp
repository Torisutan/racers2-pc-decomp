// Wind.cpp — cEffectWind. PS2 twin Wind.cpp / cEffectWind. Backend base.

#include "Wind.h"
#include "MathsConstants.h"
#include "Random.h"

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

// cEffectWind::GetGust(float)  (OG 0x0047b400; PS2 GetGust__11cEffectWindFf @0x2cff90) -- scale the amount to 0.003x,
// draw three values from the second random stream and store them as the gust vector at +0x24.
void cEffectWind::GetGust(float amount)
{
    float x, y, z;
    amount = 0.003f * amount;
    x = 2.0f * (amount * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat()) - amount;
    y = 2.0f * (amount * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat()) - amount;
    z = 2.0f * (amount * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat()) - amount;
    gust[0] = x;
    gust[1] = y;
    gust[2] = z;
}
