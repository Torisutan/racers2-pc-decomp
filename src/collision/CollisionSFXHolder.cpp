// Collision SFX Holder.cpp

#include "CollisionSFXHolder.h"
#include "Maths.h"
#include "SoundEffect.h"
#include "SoundInterface.h"
#include "MathsConstants.h"
#include "MiniFigConstants.h"

// PC 0x0043c9d0 / PAL 0x00369670. Object type 9; no sounds until InitialiseObject.
cCollisionSFXManager::cCollisionSFXManager(sInitCObject *init)
    : cObject(9, init, 0), m_soundCount(0)
{
}

// cCollisionSFXManager::GetObjectSize()  (OG 0x0043ca00; PS2 cCollisionSFXManager::GetObjectSize) -- the object size.
int cCollisionSFXManager::GetObjectSize()
{
    return 0xdc;
}

// 0x0043cc80 / PAL 0x003699d0. TODO: the shared sound interface still
// declares PC slot 15 as StopSound(int). PAL identifies SfxRemoveSound(cSoundEffect*).
void cCollisionSFXManager::ShutDownObject()
{
    cObject::ShutDownObject();
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    for (int i = m_soundCount - 1; i >= 0; i--)
        ss->SfxRemoveSound((cSoundEffect *)m_sounds[i]);   // TODO: slot 15 is SfxRemoveSound(cSoundEffect*) (PAL); int signature shared by ~50 callers
}

// cCollisionSFXManager::CalculateImpactVolume(float)  (OG 0x0043cd30, 0x30 bytes; PS2 0x00369b50;
// LR2.MAP:2186 CalculateImpactVolume__20cCollisionSFXManagerFf) -- ramp an impact magnitude into 0..1.
// __thiscall with an UNUSED this (the body never touches ECX; `ret 4`). THE PC BUILD DOES NOT FOLD THE
// DIVISOR: 40.0f and 5.0f are loaded and FSUBs'd at runtime (PS2 folds to the literal 35.0 -- PC wins,
// so the source must NOT say / 35.0f). The only clamp is the FCOM / FNSTSW AX / TEST AH,0x41 / JNZ-skip
// over `fstp st0` + `fld 1.0f` -- exactly `if (t > 1.0f) t = 1.0f;`, with NO lower clamp.
// 0x00531118 / 0x0053111c are THIS COMPILAND'S OWN .rdata (its vtable starts at the very next dword,
// 0x00531120); values measured from the retail image. 0x0052f2d0 is the shared pooled 1.0f.
extern float g_five531118;    // 0x00531118 (= 5.0f)
extern float g_forty53111c;   // 0x0053111c (= 40.0f)
extern float g_one52f2d0;     // 0x0052f2d0 (= 1.0f)

float cCollisionSFXManager::CalculateImpactVolume(float volume)
{
    float t = (volume - g_five531118) / (g_forty53111c - g_five531118);
    if (t > g_one52f2d0)
        t = g_one52f2d0;
    return t;
}

// 0x0043ccc0 / PAL 0x00369a60. Collision sound IDs start at one.
void cCollisionSFXManager::StartCollSFX(int id, Vector *at, float volume)
{
    if (id > 0 && id <= m_soundCount) {
        float impactVolume = CalculateImpactVolume(volume);
        if (impactVolume >= 0.001f) {
            --id;
            cSoundInterface::GetSoundSystem(1);
            m_sounds[id]->SetPosition(at->x, at->y, at->z);
            m_sounds[id]->SetVol(impactVolume, impactVolume);
            m_sounds[id]->StartSound();
        }
    }
}
