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
// draw three values from the second random stream into a gust Vector, store it at +0x24 and return it (PS2
// returns this+0x24; the OG builds a named stack Vector, copies it in and returns lea [esi+0x24]).
Vector &cEffectWind::GetGust(float amount)
{
    Vector g;
    amount *= 0.003f;
    g.x = amount * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 2.0f - amount;
    g.y = amount * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 2.0f - amount;
    g.z = amount * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 2.0f - amount;
    gust = g;
    return gust;
}
