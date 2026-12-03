#ifndef LR2_DEVICERESOLVER_H
#define LR2_DEVICERESOLVER_H
#include "InputManager.h"   // g_inputManager @0x00549e80 (the shared singleton)

// sDeviceResolver [inferred] — the device-resolver singleton (@0x549e80). Placeholder-virtual view:
// 4 dummy slots then Resolve at slot 4 (vtable+0x10), which maps a (hwId, kind) to a live controller id
// (nonzero => that device is present). VC6 rejects __thiscall on a fn-ptr, so the slot is reached through
// a virtual. NOT IN ORACLE (a masked-vcall view, no attested class name) -> [inferred], dedicated header.
// Shared by ControlGeneric.cpp (cController::GetRealDevice) and SecondaryControls.cpp.
struct sDeviceResolver {
    virtual int f0();
    virtual int f1();
    virtual int f2();
    virtual int f3();
    virtual int Resolve(int hwId, int kind);   // vtable+0x10
};

#endif // LR2_DEVICERESOLVER_H
