// DInputController.cpp [inferred] — PC DirectInput 8 game-controller (joystick) device wrapper.
// No PS2 twin (PS2 reads the pad), so ALL names are [inferred]. Byte-match target.
// Backend sp5/8966 /O2. Uses the DX8 SDK dinput.h (IDirectInputDevice8 / IDirectInput8).
//
// The joystick analog of the keyboard/mouse device blocks in cInputManager::Initialise
// (DInput.cpp, DONE). Built + destroyed by DeviceEnumCallback (0x4edb50, DONE): it does
// `new cGameController` (ctor 0x4ed8c0) + `Init(lpddi)` (0x4ed9a0), and on Init==1 registers
// the object with the controller manager g_theInputManager (@0x653080), else runs the inlined 32x array-dtor.
//
// Reuses CheckHR + the same string/GUID/DIDATAFORMAT objects as the DI init. Those were raw ADDRESSES
// until 2026-07-30; they are now symbols (StringConstants.h, DInputGuids.cpp, DInputFormats.cpp).

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include "StringConstants.h"   // the CheckHR API-name strings @0x00549e84..

// ---- Controller sub-object array elements (constructed by the derived ctor's two member arrays) ----
// arr[32] @0xbc is cInputFormat[32] (include/InputManager.h): stride 0xe4 == sizeof(cInputFormat), and the
// element ctor the loop calls is cInputFormat::cInputFormat() 0x004ec670.
#include "FMemset.h"   // fmemset -- the engine's fast fill
#include "InputManager.h"
// arr2[32] @0x1d3c, stride 0x1c, element ctor FUN_004edbf0 (zeros + one 1.0f field). Class name [inferred].
struct cControllerElement2 {
    char pad[0x1c];
    cControllerElement2();   // FUN_004edbf0 [declared-only]
};

// ---- cGameController (0x2124-byte joystick wrapper) ----
// A thin derived class over a polymorphic base (vtable 0x536ed4 base, 0x536e70 derived): the ctor stores
// BOTH vptrs, which is plain MSVC order for real classes -- base mem-init (enabled = 0) + base vptr, then the
// derived members (the two element arrays, the five zeroed fields in declaration order), then the derived
// vptr, then the body (type = 3). The element-ctor calls keep the base vptr store alive.
// The base is cInputDevice (InputDevice.h): its vtable 0x536ed4 has _purecall in slots 0..3 and the default
// stubs after, and Init's slot-8 vcall (+0x20) is cInputDevice::Shutdown.
#include "InputDevice.h"

struct cGameController : cInputDevice {
    char                 name[0x80];    // +0x000c..0x008b (device product name, DInput.cpp model)
    IDirectInputDevice8 *diDevice;      // +0x008c
    DIDEVCAPS            caps;          // +0x0090..0x00bb (0x2c)
    cInputFormat         arr[32];       // +0x00bc..0x1d3b (stride 0xe4)
    cControllerElement2  arr2[32];      // +0x1d3c..0x20bb (stride 0x1c)
    int                  field20bc;     // +0x20bc
    int                  field20c0;     // +0x20c0
    DIJOYSTATE           joyState;      // +0x20c4..0x2113 (0x50, the c_dfDIJoystick layout Init() selects)
    int                  field2114;     // +0x2114
    int                  field2118;     // +0x2118  (acquired flag)
    int                  field211c;     // +0x211c
    int                  field2120;     // +0x2120
                                        //          -> sizeof 0x2124

    cGameController();                              // FUN_004ed8c0
    int  Init(const DIDEVICEINSTANCEA *lpddi);      // FUN_004ed9a0
    int  CountFFActuators(const DIDEVICEOBJECTINSTANCEA *lpddoi);  // FUN_004edd20
    void EnumObjectsSetup();                        // FUN_004ee0c0 (__thiscall, no args)
    void PostInit();                                // FUN_004ed950 (__thiscall, no args)
    void ApplyPolled(cGameController *self);        // FUN_004ee190 (__thiscall(self))
    virtual int ReadState(int unused);              // 0x004edd50 (slot 0 of vtable 0x00536e70)
    void CalibrateFirstRead();                      // 0x004edf20 [inferred] first non-zero state: scale the axes
};

// The EnumObjects thunk Init() passes below; defined further down, next to the member it forwards to.
int __stdcall ControllerObjectEnumCallback(const void *lpddoi, cGameController *pvRef);  // FUN_004edbd0

// CheckHR (OG FUN_004aed00): if hr!=0, report via dev error slot; returns hr==0?1:0.
extern "C" int CheckHR(IDirectInputDevice8 *dev, HRESULT hr, const char *what);

extern "C" IDirectInput8 *gControllerDI;   // DAT_00653084 (2nd IDirectInput8 object)
extern "C" HRESULT        g_lastHR;         // 0x006e4634  (shared last-HRESULT scratch)
extern "C" void          *gHwnd;            // DAT_0067a4a0 (window handle)
extern "C" void          *gActiveController;// DAT_006e47d0 (last-initialised controller)

// Init(lpddi)  (OG FUN_004ed9a0, 0x004ed9a0, 428B; [inferred])
// Set up the DirectInput 8 device for an enumerated joystick: CreateDevice / SetDataFormat /
// SetCooperativeLevel / GetCapabilities / EnumObjects, each error-checked via CheckHR.
int cGameController::Init(const DIDEVICEINSTANCEA *lpddi)
{
    IDirectInputDevice8 *localDev;

    SetForegroundWindow((HWND)gHwnd);
    if (field2118 != 0)
        Shutdown();
    type = 3;
    field2118 = 1;
    field211c = 0;
    field2120 = 0;

    DIDEVCAPS *dst = &caps;
    g_lastHR = gControllerDI->CreateDevice(lpddi->guidInstance, &localDev, 0);
    CheckHR(localDev, g_lastHR, s_diCreateDevice);
    diDevice = localDev;
    g_lastHR = diDevice->SetDataFormat(&c_dfDIJoystick);
    CheckHR(diDevice, g_lastHR, s_diSetDataFormat);
    g_lastHR = diDevice->SetCooperativeLevel((HWND)gHwnd, 5);
    CheckHR(diDevice, g_lastHR, s_diSetCoopLevel);

    fmemset(dst, 0, sizeof(*dst));
    dst->dwSize = 0x2c;
    g_lastHR = diDevice->GetCapabilities(dst);
    CheckHR(diDevice, g_lastHR, s_diGetCapabilities);

    field20bc = 0;
    field20c0 = 0;
    EnumObjectsSetup();
    g_lastHR = diDevice->EnumObjects((LPDIENUMDEVICEOBJECTSCALLBACKA)ControllerObjectEnumCallback, this, 3);
    CheckHR(diDevice, g_lastHR, s_diEnumObjects);

    gActiveController = this;
    PostInit();
    if (dst->dwFlags & 0x100)
        ApplyPolled(this);
    return 1;
}

// cGameController::CountFFActuators(lpddoi)  (OG FUN_004edd20, 0x004edd20, 37B; [inferred])
// The body of the EnumObjects pass Init() runs: stop the enumeration once 0x20 objects have been taken
// (return DIENUM_STOP), otherwise tally the object if it is a force-feedback actuator and continue.
// The `& 1` is DIDOI_FFACTUATOR (dinput.h:1013), and +0x1c is DIDEVICEOBJECTINSTANCEA::dwFlags -- both
// read out of the SDK header, not assumed. `this` is ecx; the single arg is stack (__thiscall, ret 4).
int cGameController::CountFFActuators(const DIDEVICEOBJECTINSTANCEA *lpddoi)
{
    if (field20bc >= 0x20)
        return 0;
    if (lpddoi->dwFlags & DIDOI_FFACTUATOR)
        field20c0++;
    return 1;
}

// ControllerObjectEnumCallback(lpddoi, pvRef)  (OG FUN_004edbd0, 0x004edbd0, 14B; [inferred])
// The DIEnumDeviceObjects thunk Init() hands to EnumObjects: forward to the __thiscall counter above.
// Identical shape to DInput.cpp's MouseAxisEnumCallback -- __stdcall(2 args) loading `this` from the
// second stack slot into ecx and tail-calling the member.
int __stdcall ControllerObjectEnumCallback(const void *lpddoi, cGameController *pvRef)
{
    return pvRef->CountFFActuators((const DIDEVICEOBJECTINSTANCEA *)lpddoi);
}

// cGameController::ReadState(int)  (0x004edd50; [inferred], slot 0 of vtable 0x00536e70; the keyboard and mouse
// devices' slot 0 are the other two ReadState bodies, DInput.cpp). Read the joystick state: poll first when both
// the device and its data format need polling, re-acquire a lost device once, and clear the state when the stick
// is unplugged.
int cGameController::ReadState(int)
{
    DIDEVCAPS *dst = &caps;

    if (diDevice != 0) {
        fmemset(dst, 0, sizeof(*dst));
        dst->dwSize = sizeof(*dst);
        g_lastHR = diDevice->GetCapabilities(dst);
        if (g_lastHR == 0 && (dst->dwFlags & DIDC_ATTACHED)) {
            if ((dst->dwFlags & DIDC_POLLEDDEVICE) && (dst->dwFlags & DIDC_POLLEDDATAFORMAT)) {
                g_lastHR = diDevice->Poll();
                if (g_lastHR != 0) {
                    g_lastHR = diDevice->Acquire();
                    if (g_lastHR != 0)
                        goto done;
                    g_lastHR = diDevice->Poll();
                    if (g_lastHR != 0)
                        goto done;
                }
            }
            g_lastHR = diDevice->GetDeviceState(sizeof(joyState), &joyState);
            if (g_lastHR != 0) {
                g_lastHR = diDevice->Acquire();
                if (g_lastHR == 0)
                    g_lastHR = diDevice->GetDeviceState(sizeof(joyState), &joyState);
            }
        } else {
            fmemset(&joyState, 0, sizeof(joyState));
        }
    }
done:
    CalibrateFirstRead();
    return 1;
}

// cGameController::cGameController()  (OG FUN_004ed8c0, 0x004ed8c0, 118B; [inferred])
// enabled=0, set the base vtable (0x536ed4), construct the two member arrays (arr[32]@0xbc +
// arr2[32]@0x1d3c), zero the tail state fields, set the final vtable (0x536e70), type=3.
// Both vtable stores are the compiler's own for cGameController : cInputDevice (de-rawed 2026-12-05).
cGameController::cGameController()
    : field20bc(0), field20c0(0), field2114(0), field2118(0), field2120(0)
{
    type = 3;
}
