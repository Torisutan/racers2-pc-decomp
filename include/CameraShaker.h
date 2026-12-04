#ifndef LR2_CAMERASHAKER_H
#define LR2_CAMERASHAKER_H

#include "Maths.h"

struct cLegoRacer;

// Record and member names [inferred] from cEffectCameraShaker::Update on PC and PAL.
struct sCameraShake {
    int kind;
    Vector origin;
    float duration;
    float timeRemaining;
    float radius;
    float strength;
    float currentStrength;
    Vector offset;
    cLegoRacer *racer;
};

struct cEffectCameraShaker {
    cEffectCameraShaker() : m_numShakes(0) {}
    void Initialise();
    void Shutdown();
    void Update(float dt);
    void StartGlobalShake(float duration, float strength, cLegoRacer *racer);
    void MakeAShake(int kind, Vector &at, float duration, float radius, float strength, cLegoRacer *racer);
    sCameraShake *GetNextShake();
    void StopAShake(int index);

    sCameraShake m_shakes[32];
    int m_numShakes;
};

typedef char sCameraShake_size_check[sizeof(sCameraShake) == 0x34 ? 1 : -1];
typedef char cEffectCameraShaker_size_check[sizeof(cEffectCameraShaker) == 0x684 ? 1 : -1];

#endif // LR2_CAMERASHAKER_H
