#ifndef LR2_PAUSE_H
#define LR2_PAUSE_H

// cPauseMode — the "Global Pause Mode" game-mode singleton (g_pauseMode @0x00679f88). PS2 oracle:
// Pause.cpp (SetTimeBlock/IsPauseTimeBlockOn/PauseGame/UnpauseGame/UpdatePauseMode/...). A cGameMode-
// derived object modelled FLAT (base game-mode occupies +0x00..+0x57, vtable ptr @+0x00).
//
// SPINE HEADER: was defined 2x — the full owner model (Pause.cpp) and a thin UpdatePauseMode view
// (AppMainLoop.cpp). Unified here.
// The pause interface object registered at +0x74 (SetInterface). Only slots 2..4 are reached, all from
// Pause.cpp: OnPauseBegin(+0x64 object) by the apply dispatcher 0x004bb7a0, nullary OnPauseEnd by the
// release dispatcher 0x004bb7f0, OnTick(delta) by UpdatePauseMode. Slot names [inferred]; slots 0/1 unknown.
// (2026-12-04: merges the two Pause.cpp-local views cPauseBeginListener / cPauseTickListener.)
struct cPauseInterface {
    virtual void v0();
    virtual void v1();
    virtual void OnPauseBegin(void *obj);   // slot 2 (+0x08)
    virtual void OnPauseEnd();              // slot 3 (+0x0c)
    virtual void OnTick(float delta);       // slot 4 (+0x10)
};

#include "Object.h"   // cObject -- the 0x58-byte base
// cPauseMode : cObject -- PROVEN 2026-12-10 from the PC bytes: the static teardown 0x004bb6e0 is
// `mov ecx,0x00679f88 / jmp 0x004a2ed0` (cObject::~cObject), and the ctor 0x004bb6f0 calls the cObject
// ctor 0x004a2e20 with eObjType(9) before zeroing +0x58..+0x74 and storing its own vptr 0x005360d0.
struct cPauseMode : cObject {
    int   f58;          // +0x58  active flag
    int   f5c;          // +0x5c  pause-callback valid flag
    int   f60;          // +0x60  unpause-callback valid flag
    void *f64;          // +0x64  pause-callback object
    void *f68;          // +0x68  unpause-callback object
    float f6c;          // +0x6c  snapshot time
    float f70;          // +0x70  time-block expiry (-1.0 = off)
    cPauseInterface *f74; // +0x74  interface pointer (SetInterface)

    cPauseMode(sInitCObject *init);     // 0x004bb6f0 (cObject(eObjType(9), init, 0); vtable 0x005360d0)
    void SetInterface(void *p);         // 0x004bb740
    void ClearInterface(void *unused);  // 0x004bb750
    void PauseGame(void *p);            // 0x004bb760 (PS2 PauseGame(cObject*); void* for byte-match)
    void UnpauseGame(void *p);          // 0x004bb780 (PS2 UnpauseGame(int))
    void CleanupPossiblePauseLock();    // 0x004bb970
    void SetTimeBlock(float dt);        // 0x004bb8f0
    int  IsPauseTimeBlockOn();          // 0x004bb910
    void UpdatePauseMode();             // 0x004bb850
    // The two one-shot dispatchers UpdatePauseMode fires (PS2 inlines both, so no name is attested;
    // ADDRESS-NAMED on purpose). Nullary thiscalls on this object.
    void Fn4bb7a0();                    // 0x004bb7a0  pause-apply
    void Fn4bb7f0();                    // 0x004bb7f0  pause-release
};

extern cPauseMode g_pauseMode;   // 0x00679f88

// cPauseModeController — the front-end pause listener; the object being paused is stored @+0x4 (the vtable is @+0).
struct cPauseModeController {
    void *vtable;        // +0x00
    void *m_pausedObj;   // +0x04
    void BeginPauseMode(void *obj);   // 0x004bb9a0 (PS2 0x2da7c0)
    void UpdatePauseMode(float dt);   // 0x004bb9b0 (PS2 0x2da7e0)
};

#endif // LR2_PAUSE_H
