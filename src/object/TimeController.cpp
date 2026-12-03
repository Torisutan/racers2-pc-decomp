// TimeController.cpp -- cGameLoopTimeController::ResetTimer, the fixed-timestep frame pacer reset.
// PS2 twin: Object Control.cpp -> cGameLoopTimeController::ResetTimer(int) @ PS2 0x00216f00.
// PC OG: FUN_004a3810 (0x2f bytes). Called from AppMainLoop's function-static init of the loop-time
// controller @0x6ff520 (with mode 0). Zeroes the 5 timing accumulators, resets the global timer
// (gpTimer()->vtable[5]), and restarts the control interface for the mode. TU-split of Object Control.cpp
// (PC addr sits in the same 0x4a2xxx-0x4a3xxx cluster as ObjectControl.cpp). Backend base.

// Global frame timer; only its reset slot (vtable[5] / byte 0x14) is needed here.
struct cTimer {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual void Reset();   // slot 5 (byte 0x14)
};
extern cTimer *gpTimer();   // FUN_004b2960

// cControlInterface::Restart(int)  (FUN_004b7c70) -- non-virtual __thiscall on the singleton @0x54a330.
#include "ControlInterface.h"   // cControlInterface spine (this TU calls Restart)
extern cControlInterface *g_controlInterface;   // 0x0054a330

#include "GameLoopTimeController.h"   // cGameLoopTimeController spine (this TU owns the ResetTimer body)

// cGameLoopTimeController::ResetTimer(int)  (OG FUN_004a3810)
void cGameLoopTimeController::ResetTimer(int mode)
{
    m_f4 = 0;
    m_f1 = 0;
    m_f0 = 0;
    m_f3 = 0;
    m_f2 = 0;
    gpTimer()->Reset();
    g_controlInterface->Restart(mode);
}
