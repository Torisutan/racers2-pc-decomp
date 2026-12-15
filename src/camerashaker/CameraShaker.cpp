// Camera Shaker.cpp (LR2.MAP).

#include "CameraShaker.h"
#include "MathsConstants.h"
#include "MiniFigConstants.h"

// PAL 0x002eb260 and 0x002eb270. Both owner calls reach the shared return at PC 0x00479030.
void cEffectCameraShaker::Initialise()
{
}

void cEffectCameraShaker::Shutdown()
{
}

// 0x0046ff90, PAL 0x002eb890
void cEffectCameraShaker::StartGlobalShake(float duration, float strength, cLegoRacer *racer)
{
    sCameraShake *shake = GetNextShake();
    if (shake) {
        shake->kind = 1;
        shake->duration = duration;
        shake->timeRemaining = duration;
        shake->strength = strength;
        shake->currentStrength = strength;
        shake->offset = Vector(0.0f, 0.0f, 0.0f);
        shake->racer = racer;
    }
}

// 0x00470000, PAL 0x002eb900
void cEffectCameraShaker::MakeAShake(int kind, Vector &at, float duration, float radius,
                                     float strength, cLegoRacer *racer)
{
    sCameraShake *shake = GetNextShake();
    if (shake) {
        shake->kind = kind;
        shake->origin = at;
        shake->duration = duration;
        shake->timeRemaining = duration;
        shake->radius = radius;
        shake->strength = strength;
        shake->currentStrength = strength;
        shake->offset = Vector(0.0f, 0.0f, 0.0f);
        shake->racer = racer;
    }
}

// 0x00470090, PAL 0x002eb9b0
sCameraShake *cEffectCameraShaker::GetNextShake()
{
    if (m_numShakes == 32)
        return 0;
    return &m_shakes[m_numShakes++];
}

// 0x004700b0, PAL 0x002eb9f0
void cEffectCameraShaker::StopAShake(int index)
{
    --m_numShakes;
    m_shakes[index] = m_shakes[m_numShakes];
}
