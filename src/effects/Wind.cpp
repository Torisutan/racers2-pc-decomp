// Wind.cpp — cEffectWind. PS2 twin Wind.cpp / cEffectWind. Backend base.

#include "Wind.h"
#include "MobilePhysics.h"   // cAtomPhysics::PhysicsDeltaTime
#include "MathsConstants.h"
#include "Random.h"

// cEffectWind::cEffectWind()  (OG 0x0047b230; PS2 __ct__11cEffectWind) -- zero the state fields and seed the two
// gust constants (5.0f scale, 0.5f bias). PS2 body identical (same offsets/constants).
cEffectWind::cEffectWind()
{
    m_wind.x = 0.0f;
    m_wind.y = 0.0f;
    m_wind.z = 0.0f;
    m_change.x = 0.0f;
    m_change.y = 0.0f;
    m_change.z = 0.0f;
    gustScale = 5.0f;
    gustBias = 0.5f;
    m_time = 0.0f;
}

// cEffectWind::Update()  (OG 0x0047b260, 0x194; PS2 0x002cfd20) -- remember the last wind; draw a new change when the timer
// runs out (half as strong upwards), otherwise add a tenth of the change to the wind.
// OPEN (89%): the OG copies depth onto itself after the second draw, and finishes x and z in another order.
void cEffectWind::Update()
{
    m_lastWind = m_wind;
    m_time -= cAtomPhysics::PhysicsDeltaTime;
    if (m_time <= 0.0f) {
        float height = gustScale * 0.01f;
        height *= cAtomPhysics::PhysicsDeltaTime;
        float depth = height * 2.0f;
        float width = height * 2.0f;
        float x = width * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 2.0f - width;
        float y = height * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 2.0f - height;
        float z = depth * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 2.0f - depth;
        m_change = Vector(x, y, z);
        cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
        m_time = random->GetNonCriticalRandFloat(gustBias) + 0.3f;
    } else {
        m_wind.x += m_change.x * 0.1f;
        m_wind.y += m_change.y * 0.1f;
        m_wind.z += m_change.z * 0.1f;
    }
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
