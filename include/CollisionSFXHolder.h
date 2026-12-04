// Collision SFX Holder.cpp - cCollisionSFXManager. PS2 twin Collision SFX Holder.cpp / cCollisionSFXManager. Anchored by GetObjectSize = `mov eax,0xdc; ret`
// (unique @0x0043ca00, single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef COLLISIONSFXHOLDER_H
#define COLLISIONSFXHOLDER_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15) — ShutDownObject stops every held sound

struct Vector;   // Maths.h -- only ever passed by address to StartCollSFX below

struct cCollisionSFXManager {
    int  GetObjectSize();       // 0x0043ca00 (PS2 cCollisionSFXManager::GetObjectSize) -- return 0xdc
    void ShutDownObject();      // 0x0043cc80 (slot 7) base + stop every held sound (count@+0x58, handles@+0x5c) backward
    // NAMED 2026-08-13 (tick 18r) from cLegoCar::SetFeedback 0x00445640, on three independent signals:
    // ARITY -- the call pushes exactly (int, Vector*, float), using `push ecx` + `fstp [esp]` to pass the
    // float, matching the oracle's declared three; LINK ORDER -- it sits immediately after ShutDownObject
    // 0x0043cc80 (0x37, ending 0x0043ccb7) with only the oracle's 8-byte UpdateObject stub between, which
    // the PC folds; BODY -- a collision sound taking a position and a volume. [declared-only]
    void StartCollSFX(int id, Vector *at, float volume);   // 0x0043ccc0 (PS2 0x00369a60)
    // 0x0043cd30 (PS2 0x00369b50; LR2.MAP:2186 CalculateImpactVolume__20cCollisionSFXManagerFf) --
    // ramp an impact magnitude to 0..1: (volume - 5.0f) / (40.0f - 5.0f), clamped at 1.0f. __thiscall
    // with an UNUSED this: the PC body never touches ECX and pops exactly one stack arg.
    float CalculateImpactVolume(float volume);   // 0x0043cd30 (PS2 0x00369b50)
};

// The singleton. A POINTER, not an object -- SetFeedback reaches it with `mov ecx,[0x005544c8]`, unlike
// gTheGameManager which is loaded as an immediate address. [ADDRESS-NAMED; PENDING USER DECISION]
// g_collisionSFX5544c8: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

#endif // COLLISIONSFXHOLDER_H
