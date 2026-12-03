#ifndef LR2_PAUSE_H
#define LR2_PAUSE_H

// cPauseMode — the "Global Pause Mode" game-mode singleton (g_pauseMode @0x00679f88). PS2 oracle:
// Pause.cpp (SetTimeBlock/IsPauseTimeBlockOn/PauseGame/UnpauseGame/UpdatePauseMode/...). A cGameMode-
// derived object modelled FLAT (base game-mode occupies +0x00..+0x57, vtable ptr @+0x00).
//
// SPINE HEADER: was defined 2x — the full owner model (Pause.cpp) and a thin UpdatePauseMode view
// (AppMainLoop.cpp). Unified here.
struct cPauseMode {
    char  base[0x58];   // +0x00  base game-mode object (vtable ptr @+0x00)
    int   f58;          // +0x58  active flag
    int   f5c;          // +0x5c  pause-callback valid flag
    int   f60;          // +0x60  unpause-callback valid flag
    void *f64;          // +0x64  pause-callback object
    void *f68;          // +0x68  unpause-callback object
    float f6c;          // +0x6c  snapshot time
    float f70;          // +0x70  time-block expiry (-1.0 = off)
    void *f74;          // +0x74  interface pointer

    void SetInterface(void *p);         // 0x004bb740
    void ClearInterface(void *unused);  // 0x004bb750
    void PauseGame(void *p);            // 0x004bb760 (PS2 PauseGame(cObject*); void* for byte-match)
    void UnpauseGame(void *p);          // 0x004bb780 (PS2 UnpauseGame(int))
    void CleanupPossiblePauseLock();    // 0x004bb970
    void SetTimeBlock(float dt);        // 0x004bb8f0
    int  IsPauseTimeBlockOn();          // 0x004bb910
    void UpdatePauseMode();             // 0x004bb850
};

extern cPauseMode g_pauseMode;   // 0x00679f88

// cPauseModeController — the front-end pause listener; the object being paused is stored @+0x4 (the vtable is @+0).
struct cPauseModeController {
    void *vtable;        // +0x00
    void *m_pausedObj;   // +0x04
    void BeginPauseMode(void *obj);   // 0x004bb9a0 (PS2 0x2da7c0)
};

#endif // LR2_PAUSE_H
