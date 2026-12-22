#ifndef LR2_GAMELOOPTIMECONTROLLER_H
#define LR2_GAMELOOPTIMECONTROLLER_H

// cGameLoopTimeController — the fixed-timestep frame pacer (Object Control.cpp; PC 0x4a3810/0x4a3840).
// KEY: 0x4a3810 is ResetTimer(int) (a void method; body in TimeController.cpp), NOT a real ctor. The
// AppMainLoop frame loop builds its function-static `s_loopTimer(0)` through a ctor(int) that ALIASES
// ResetTimer at 0x4a3810 (declared-only, masked reloc); the non-trivial dtor (atexit thunk 0x4038d0)
// makes the function-static emit its atexit registration. UpdateNewFrame (0x4a3840) drives the loop.
// Unified 2026-07-18 (was defined 2x: AppMainLoop's ctor/dtor/UpdateNewFrame view + TimeController's
// fields/ResetTimer). The ctor==method alias is why this needed a hand-modelled union.
class cGameLoopTimeController {
public:
    unsigned int m_f0, m_f1, m_f2, m_f3, m_f4;         // +0x00..+0x10  timing accumulators (reset by ResetTimer)

    cGameLoopTimeController(int mode);         // 0x004a3810 (ALIAS of ResetTimer; declared-only, masked)
    ~cGameLoopTimeController();                // non-trivial -> atexit thunk 0x004038d0 (declared-only)
    void ResetTimer(int mode);                // 0x004a3810 (the real void-method body; TimeController.cpp)
    int  UpdateNewFrame(float &delta);        // 0x004a3840 (PS2 0x00216f60; nonzero while frames remain)
};

// The PC frame loop and race update use the same local static; PAL names the
// guard init_localstatic4_GetLoopTimeController__23cGameLoopTimeControllerFv.
inline cGameLoopTimeController &GetLoopTimeController()
{
    static cGameLoopTimeController timer(0);
    return timer;
}

#endif // LR2_GAMELOOPTIMECONTROLLER_H
