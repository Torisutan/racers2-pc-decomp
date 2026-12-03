// DirectInput.cpp [inferred] — PC DirectInput 8 device manager/wrapper (no PS2 twin; PS2 uses the pad).
// Byte-match target. Backend sp5/8966 /O2. Uses the DX8 SDK dinput.h (IDirectInputDevice8).
//
// Located via DINPUT8.DLL/DirectInput8Create (init FUN_004aed30: di=DirectInput8Create(hInst,0x800,
// &IID_IDirectInput8A,&this->di,0); di->CreateDevice(GUID_SysKeyboard@0x5383c8,...)) + the debug-string
// table -- 0x549f2c holds "IDirectInputDevice8_GetCapabilities" (UNDERSCORES: the "::" spelling
// occurs 0 times in the whole image, so it was never the OG text) etc. Device-wrapper vtable @0x53598c.
//
// cInputManager: vtable@0, field4@4, count@8, devices[]@0xc (cInputDevice* array).
// cInputDevice: vtable@0, enabled@4, ..., IDirectInputDevice8* diDevice@0x8c.

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include "InputManager.h"   // g_inputManager @0x00549e80 (the shared singleton)
#include "StringConstants.h"   // the CheckHR API-name strings @0x00549e84..

struct cInputDevice;

// The device wrapper uses a C-style manual vtable (vtable @0x53598c): the virtual
// slots are called with `this` pushed on the stack (not __thiscall) via `call [ecx+off]`,
// so they are plain __stdcall function pointers with an explicit self argument.
struct cInputDeviceVtbl {
    void *slot0, *slot1, *slot2, *slot3;                                       // +0x00..+0x0c
    void *slot4, *slot5, *slot6, *slot7;                                       // +0x10..+0x1c
    int (__stdcall *Slot8)(cInputDevice *self, void *a);                       // +0x20
    int (__stdcall *Slot9)(cInputDevice *self, void *a, void *b, int c);       // +0x24
    int (__stdcall *Slot10)(cInputDevice *self);                              // +0x28
};

struct cInputDevice {
    const cInputDeviceVtbl *vtbl;       // +0x00
    int                  enabled;       // +0x04
    int                  field8;        // +0x08
    char                 name[0x80];    // +0x0c..0x8b (device product name)
    IDirectInputDevice8 *diDevice;      // +0x8c
    DIDEVCAPS            caps;          // +0x90  (0x2c bytes)
    char                 stateBuf[0x100]; // +0xbc  (256-byte keyboard state)

    int  ReadState(int unused);         // FUN_004ec590 (vtable slot0; ret 4 = 1 unused arg)
    int  IsKeyDown(int key);            // FUN_004ec630
    void GetDeviceInfo();               // FUN_004af1e0
    int  ConfigureMouseObject(const void *lpddoi);  // FUN_004ec3f0
};

// The keyboard/mouse device wrappers created by cInputManager::Initialise. Distinct classes
// (distinct vtables 0x53598c / 0x535928 and sizes 0x1bc / 0xcc) sharing the vtbl/enabled/field8/
// diDevice prefix layout with cInputDevice. Trivial ctors set (enabled=0, vtbl, field8=type).
struct cKeyboardDevice {
    const cInputDeviceVtbl *vtbl;       // +0x00
    int   enabled;                      // +0x04
    int   field8;                       // +0x08
    char  pad0c[0x80];                  // +0x0c..0x8b
    IDirectInputDevice8 *diDevice;      // +0x8c
    char  pad90[0x12c];                 // +0x90..0x1bb  -> sizeof 0x1bc
    cKeyboardDevice() { enabled = 0; vtbl = (const cInputDeviceVtbl *)0x0053598c; field8 = 1; }
};

struct cMouseDevice {
    const cInputDeviceVtbl *vtbl;       // +0x00
    int   enabled;                      // +0x04
    int   field8;                       // +0x08
    char  pad0c[0x80];                  // +0x0c..0x8b
    IDirectInputDevice8 *diDevice;      // +0x8c
    char  pad90[0x2c];                  // +0x90..0xbb
    char  stateBuf[0x10];               // +0xbc..0xcb  (16-byte DIMOUSESTATE)  -> sizeof 0xcc
    cMouseDevice() { enabled = 0; vtbl = (const cInputDeviceVtbl *)0x00535928; field8 = 2; }
    int ReadState(int unused);          // FUN_004ec470 (vtable slot0; ret 4)
};

// A game-controller object built per enumerated device by the EnumDevices callback (size 0x2124).
// Holds a 32-element array of 0xe4-byte sub-objects at +0xbc (each with a trivial/empty dtor), so
// its destruction inlines a 32-iteration reverse array-dtor loop + operator delete.
struct cControllerElement {
    char pad[0xe4];
    ~cControllerElement();   // non-inline (folds to the shared empty stub) -> real dtor calls
};
struct cGameController {
    char               header[0xbc];   // +0x00..0xbb
    cControllerElement arr[32];        // +0xbc..0x1d3b
    char               tail[0x3e8];    // +0x1d3c..0x2123  -> sizeof 0x2124
    cGameController();                  // FUN_004ed8c0
    int Init(const void *lpddi);       // FUN_004ed9a0
};

// The game-side input object that owns data-format registration (manual C-style vtable; the
// register-format method is slot 18 / offset 0x48, called this-on-stack).
struct cGameInput;
struct cGameInputVtbl {
    void *slots[18];            // +0x00..+0x47
    int (__stdcall *RegisterFormat)(cGameInput *self, const void *guid, void *desc,
                                    void **out, int flags);   // +0x48
};
struct cGameInput { const cGameInputVtbl *vtbl; };

// A per-input data-format descriptor holder, built by its constructor from a `kind` selector.
struct cInputFormat {
    cGameInput *gameObj;        // +0x00
    void       *field4;         // +0x04 (register-format out slot)
    int         field8;         // +0x08
    int         type;           // +0x0c
    char        pad10[0xd0];    // +0x10..0xdf
    int         fieldE0;        // +0xe0
    cInputFormat();                                           // FUN_004ec670
    cInputFormat(cGameInput *obj, int kind, unsigned type);   // FUN_004ec680
};

struct cInputManager {
    void          *vtbl;        // +0x00
    IDirectInput8 *di;          // +0x04
    int            count;       // +0x08
    cInputDevice  *devices[32]; // +0x0c..0x8b
    cInputDevice  *keyboard;    // +0x8c
    cInputDevice  *mouse;       // +0x90

    void AcquireAll();          // FUN_004af130
    void AddDevice(cInputDevice *device);  // FUN_004af090
    int  Initialise();          // FUN_004aed30
};

// THE OG'S INPUT-MANAGER SINGLETON, AND THE POINTER TO IT -- defined here because this TU owns the layout.
// The OG image STORES 0x00653080 at 0x00549e80 (read straight out of the exe), i.e. the pointer is
// statically initialised to the object, exactly as reproduced below; it is not filled in at runtime.
// Extent is pinned independently: sizeof(cInputManager) = 4+4+4+0x80+4+4 = 0x94, and 0x00653080 + 0x94 =
// 0x00653114, which is precisely where gInputLastHR sits (declared just below). No slack, no overlap.
// This also retires a RAW VA: AddDevice's caller used to write ((cInputManager *)0x00653080), an address
// that is UNMAPPED in the standalone build -- a latent bad access the unresolved-symbol count cannot see.
// `mov ecx, offset g_theInputManager` assembles identically to `mov ecx, 0x653080` (operand relocated),
// so the conversion is byte-free; src/dinput stayed 27 pass / 0 fail.
cInputManager  g_theInputManager;                     // 0x00653080
cInputManager *g_inputManager = &g_theInputManager;   // 0x00549e80

// gDeviceResolver (PTR @0x549e80): a device-lookup singleton; GetDevice(index,kind) at vtable slot4 (off 0x10).
struct cDeviceResolver {
    virtual void          slot0() {}
    virtual void          slot1() {}
    virtual void          slot2() {}
    virtual void          slot3() {}
    virtual cInputDevice *GetDevice(int index, int kind);  // slot4, off 0x10
};
extern "C" void            *gHwnd;             // DAT_0067a4a0 (window handle)
extern "C" void            *ghInstance;        // DAT_0067a4a8 (module instance)

extern "C" HRESULT gInputLastHR;      // DAT_00653114 (last DirectInput HRESULT)
extern "C" HRESULT gDeviceStateHR;    // DAT_006e455c (last keyboard GetDeviceState/Acquire HRESULT)
extern "C" HRESULT gMouseStateHR;     // DAT_006e4554 (last mouse GetDeviceState/Acquire/SetProperty HRESULT)
extern "C" int     gInputDeviceData;  // DAT_00653078 (last wrapper Slot8 result)
extern "C" void *memset(void *dst, int val, unsigned len);
#pragma intrinsic(memset)
extern "C" char *strcpy(char *dst, const char *src);
#pragma intrinsic(strcpy)

// CheckHR (OG FUN_004aed00, 36B stub): if hr!=0, call dev->vtbl[0x54](dev,&hr) to report; returns hr==0?1:0.
extern "C" int CheckHR(IDirectInputDevice8 *dev, HRESULT hr, const char *what);

// ReadState(unused)  (OG FUN_004ec590, 0x004ec590, 0x95 bytes; [inferred])
// Poll the device's 256-byte state into stateBuf. On failure (device lost), re-Acquire and retry;
// if the re-acquire also fails, zero the state buffer. Classic DirectInput read-and-reacquire.
// Vtable slot0 (0x53598c); __thiscall with one unused stack arg (ret 4). The 256-byte clear is the
// game's hand-written inline-asm zero-fill (direct-0 variant), which forces the EBP frame and homes
// the buffer pointer at [ebp-4] -- the compiler's memset intrinsic would emit the optimized form.
int cInputDevice::ReadState(int unused)
{
    IDirectInputDevice8 *dev = diDevice;
    if (dev != 0) {
        int *buf = (int *)stateBuf;
        gDeviceStateHR = dev->GetDeviceState(0x100, buf);
        if (gDeviceStateHR != 0) {
            gDeviceStateHR = diDevice->Acquire();
            if (gDeviceStateHR == 0) {
                gDeviceStateHR = diDevice->GetDeviceState(0x100, buf);
                return 1;
            }
            // Home the buffer pointer only here (deferred) so the [ebp-4] store lands in the clear block.
            void *p = buf;
            __asm {
                mov edx, 0x100
                mov eax, 0
                mov ecx, edx
                mov edi, p
                shr ecx, 2
                jecxz rs1
                rep stosd
            rs1:
                mov ecx, edx
                and ecx, 3
                jz  rs2
                rep stosb
            rs2:
            }
        }
    }
    return 1;
}

// IsKeyDown(key)  (OG FUN_004ec630, 0x004ec630, 0x10 bytes; [inferred])
// Return the pressed bit (0x80) of the captured state byte for `key`, shifted to bit 0.
int cInputDevice::IsKeyDown(int key)
{
    return (unsigned char)stateBuf[key] >> 7;
}

// MaskToCount(mask)  (OG FUN_004ae9d0, 0x004ae9d0, 0x46 bytes; [inferred])
// Map a full low-bit mask (2^n - 1) to (8 - n); anything else -> 0.
int MaskToCount(unsigned mask)
{
    switch (mask) {
    case 0x7f: return 1;
    case 0x3f: return 2;
    case 0x1f: return 3;
    case 0x0f: return 4;
    case 0x07: return 5;
    case 0x03: return 6;
    case 0x01: return 7;
    }
    return 0;
}

// ---- Game-wrapper device-vtable forwarders (all __stdcall free fns, [inferred]) ----

// FUN_004aeac0 (0x004aeac0, 39B; [inferred])
// dev->Slot9(c, a, 0) == 0 ; guarded by a null-device check.
int __stdcall InputReadDeviceState(void *a, cInputDevice *dev, void *c)
{
    if (dev != 0)
        return dev->vtbl->Slot9(dev, c, a, 0) == 0;
    return 0;
}

// FUN_004aeaf0 (0x004aeaf0, 18B; [inferred])
// dev->Slot10() == 0 (no null check).
int __stdcall InputPollDevice(cInputDevice *dev)
{
    return dev->vtbl->Slot10(dev) == 0;
}

// FUN_004aeb10 (0x004aeb10, 28B; [inferred])
// gInputDeviceData = dev->Slot8(a); return 1.
int __stdcall InputGetDeviceData(void *a, cInputDevice *dev)
{
    gInputDeviceData = dev->vtbl->Slot8(dev, a);
    return 1;
}

// MouseAxisEnumCallback(lpddoi, pvRef)  (OG FUN_004ec450, 0x004ec450, 15B; [inferred])
// DIEnumDeviceObjects callback used during mouse setup: forward each object instance to the
// device's per-object configurator. __stdcall (DirectInput callback), forwards to a __thiscall method.
int __stdcall MouseAxisEnumCallback(const void *lpddoi, cInputDevice *pvRef)
{
    return pvRef->ConfigureMouseObject(lpddoi);
}

// ConfigureMouseObject(lpddoi)  (OG FUN_004ec3f0, 0x004ec3f0, 0x5cB; [inferred])
// For each axis object, set its range property to [-255, 255] via SetProperty(DIPROP_RANGE).
int cInputDevice::ConfigureMouseObject(const void *lpddoi)
{
    const DIDEVICEOBJECTINSTANCEA *obj = (const DIDEVICEOBJECTINSTANCEA *)lpddoi;
    DIPROPRANGE range;
    if (obj->dwType & 1) {
        range.diph.dwObj = obj->dwOfs;
        range.diph.dwSize = 0x18;
        range.diph.dwHeaderSize = 0x10;
        range.diph.dwHow = 1;
        range.lMin = -255;
        range.lMax = 255;
        gMouseStateHR = diDevice->SetProperty(DIPROP_RANGE, &range.diph);
    }
    return 1;
}

// cMouseDevice::ReadState(unused)  (OG FUN_004ec470, 0x004ec470, 0x59B; [inferred])
// Mouse twin of cInputDevice::ReadState: poll the 16-byte mouse state; on failure re-Acquire and
// retry. No state-buffer clear (unlike the keyboard), single epilogue.
int cMouseDevice::ReadState(int unused)
{
    IDirectInputDevice8 *dev = diDevice;
    if (dev != 0) {
        int *buf = (int *)stateBuf;
        gMouseStateHR = dev->GetDeviceState(0x10, buf);
        if (gMouseStateHR != 0) {
            gMouseStateHR = diDevice->Acquire();
            if (gMouseStateHR == 0)
                gMouseStateHR = diDevice->GetDeviceState(0x10, buf);
        }
    }
    return 1;
}

// DeviceEnumCallback(lpddi, pvRef)  (OG FUN_004edb50, 0x004edb50, 0x76B; [inferred])
// DIEnumDevices callback: build a controller object for the enumerated device; if it initialises,
// register it with the global controller manager g_theInputManager (@0x653080), else destroy it. __stdcall (2 args);
// pvRef is unused.
int __stdcall DeviceEnumCallback(const void *lpddi, void *pvRef)
{
    cGameController *obj = new cGameController;
    if (obj->Init(lpddi) == 1) {
        g_theInputManager.AddDevice((cInputDevice *)obj);
        return 1;
    }
    if (obj != 0) {
        cControllerElement *p = obj->arr + 32;
        int n = 32;
        do {
            --p;
            p->~cControllerElement();
        } while (--n != 0);
        operator delete(obj);
        return 1;
    }
    return 1;
}

// AcquireAll()  (OG FUN_004af130, 0x004af130, 0x3a bytes; [inferred])
// Re-acquire every enabled device's DirectInput interface.
void cInputManager::AcquireAll()
{
    unsigned i = 0;
    if (i < (unsigned)count) {
        cInputDevice **p = devices;
        do {
            cInputDevice *d = *p;
            if (d->enabled != 0) {
                gInputLastHR = d->diDevice->Acquire();
            }
            ++i;
            ++p;
        } while (i < (unsigned)count);
    }
}

// GetDeviceInfo()  (OG FUN_004af1e0, 0x004af1e0, 161B; [inferred])
// Query the DirectInput device instance; store its product name in the wrapper (or empty on failure).
void cInputDevice::GetDeviceInfo()
{
    DIDEVICEINSTANCEA di;
    void *dst = &di;
    // Hand-written generic inline-asm zero-fill (the game's own memset macro): broadcast the
    // fill byte to a dword, jecxz/jz-guarded rep stosd + rep stosb, dst homed at [ebp-4].
    // Reproduces the OG's frame-forcing generic memset that the compiler intrinsic won't emit.
    __asm {
        mov edx, 0x244
        mov ecx, 0
        and ecx, 0ffh
        mov eax, ecx
        shl ecx, 8
        or  eax, ecx
        shl ecx, 8
        or  eax, ecx
        shl ecx, 8
        or  eax, ecx
        mov ecx, edx
        mov edi, dst
        shr ecx, 2
        jecxz zd
        rep stosd
    zd:
        mov ecx, edx
        and ecx, 3
        jz  zb
        rep stosb
    zb:
    }
    di.dwSize = sizeof(di);
    if (diDevice->GetDeviceInfo(&di) == 0) {
        strcpy(name, di.tszProductName);
        return;
    }
    name[0] = 0;
}

// AddDevice(device)  (OG FUN_004af090, 0x004af090, 150B; [inferred])
// Fill in a new device wrapper's capabilities + name, then append it to the manager's device list.
void cInputManager::AddDevice(cInputDevice *device)
{
    DIDEVCAPS *dst = &device->caps;
    // Same hand-written generic inline-asm zero-fill as GetDeviceInfo (the game's memset macro).
    __asm {
        mov edx, 0x2c
        mov ecx, 0
        and ecx, 0ffh
        mov eax, ecx
        shl ecx, 8
        or  eax, ecx
        shl ecx, 8
        or  eax, ecx
        shl ecx, 8
        or  eax, ecx
        mov ecx, edx
        mov edi, dst
        shr ecx, 2
        jecxz cd
        rep stosd
    cd:
        mov ecx, edx
        and ecx, 3
        jz  cb
        rep stosb
    cb:
    }
    dst->dwSize = sizeof(*dst);
    gInputLastHR = device->diDevice->GetCapabilities(dst);
    CheckHR(device->diDevice, gInputLastHR, s_diGetCapabilities);
    device->GetDeviceInfo();
    devices[count] = device;
    ++count;
}

// Initialise()  (OG FUN_004aed30, 0x004aed30, ~0x2a6 bytes; [inferred])
// Create the DirectInput 8 object, build the keyboard + mouse device wrappers (CreateDevice /
// SetCooperativeLevel / SetDataFormat, each error-checked), register them, enumerate devices,
// enable everything the device-resolver reports, then AcquireAll.
int cInputManager::Initialise()
{
    IDirectInputDevice8 *localDev;

    // Was a call through the raw IAT slot 0x0052f22c. That slot is USER32's SetActiveWindow (resolved
    // by reading the IAT entry's RVA 0x0013bc50 -> name VA 0x0053bc50, hint 544), and calling it by name
    // emits the identical `ff 15 <reloc>` -- only the operand becomes a relocation. This is the only
    // shape that could NOT stay metric-neutral: __imp__SetActiveWindow@4 joins the 21 Win32 imports the
    // tree already carries unresolved (its sibling __imp__SetForegroundWindow@4 is one of them), which
    // is how imports are accounted here -- see docs/ai/imports.md.
    SetActiveWindow((HWND)gHwnd);

    IDirectInput8 **ppdi = &di;
    gInputLastHR = DirectInput8Create((HINSTANCE)ghInstance, 0x800,
                                      IID_IDirectInput8A, (void **)ppdi, 0);
    if (gInputLastHR != 0)
        return 0;

    // --- keyboard ---
    keyboard = (cInputDevice *)new cKeyboardDevice;
    gInputLastHR = (*ppdi)->CreateDevice(GUID_SysKeyboard, &localDev, 0);
    keyboard->diDevice = localDev;
    CheckHR(localDev, gInputLastHR, s_diCreateDevice);
    gInputLastHR = keyboard->diDevice->SetCooperativeLevel((HWND)gHwnd, 6);
    CheckHR(localDev, gInputLastHR, s_diSetCoopLevel);
    gInputLastHR = keyboard->diDevice->SetDataFormat(&c_dfDIKeyboard);
    CheckHR(localDev, gInputLastHR, s_diSetDataFormat);
    AddDevice(keyboard);

    // --- mouse ---
    mouse = (cInputDevice *)new cMouseDevice;
    gInputLastHR = (*ppdi)->CreateDevice(GUID_SysMouse, &localDev, 0);
    mouse->diDevice = localDev;
    CheckHR(localDev, gInputLastHR, s_diSetDeviceObject);
    gInputLastHR = mouse->diDevice->SetCooperativeLevel((HWND)gHwnd, 6);
    CheckHR(localDev, gInputLastHR, s_diSetCoopLevel);
    gInputLastHR = mouse->diDevice->SetDataFormat(&c_dfDIMouse);
    CheckHR(localDev, gInputLastHR, s_diSetDataFormat);
    AddDevice(mouse);
    gInputLastHR = mouse->diDevice->EnumObjects((LPDIENUMDEVICEOBJECTSCALLBACKA)MouseAxisEnumCallback, mouse, 0);
    CheckHR(localDev, gInputLastHR, s_diEnumObjects);

    gInputLastHR = (*ppdi)->EnumDevices(4, (LPDIENUMDEVICESCALLBACKA)DeviceEnumCallback, 0, 1);
    CheckHR(localDev, gInputLastHR, s_diEnumDevices);

    keyboard->enabled = 1;
    mouse->enabled = 1;

    int i = 0;
    cInputDevice *d = ((cDeviceResolver *)g_inputManager)->GetDevice(i, 3);
    if (d != 0) {
        do {
            d->enabled = 1;
            d = ((cDeviceResolver *)g_inputManager)->GetDevice(++i, 3);
        } while (d != 0);
    }
    AcquireAll();
    return 1;
}

// CheckHR(dev, hr, what)  (OG FUN_004aed00, 0x004aed00, 36B; [inferred])
// If hr is S_OK (0), return 1. Otherwise report the failure through the device's error slot
// (vtable+0x54, called with the HRESULT-by-address so the adjacent `what` string is picked up),
// then return 0. __cdecl, FPO (no frame); the `what` arg is passed but read only via &hr's slot.
int CheckHR(IDirectInputDevice8 *dev, HRESULT hr, const char *what)
{
    if (hr == 0)
        return 1;
    if (dev != 0) {
        void **vtbl = *(void ***)dev;
        ((void (__stdcall *)(IDirectInputDevice8 *, HRESULT *))vtbl[21])(dev, &hr);
    }
    return 0;
}

// Per-kind data-format descriptor builders (external; called by the cInputFormat ctor).
extern "C" void *BuildAxisFormat(unsigned type, int a, int b);         // FUN_004ec820
extern "C" void *BuildButtonFormat(unsigned type, int a);              // FUN_004ecbe0
extern "C" void *BuildPovFormat(unsigned type, int a);                 // FUN_004eca50
extern "C" void *BuildScaledFormat(unsigned type, int a, int b);       // FUN_004ed030
extern "C" void *BuildCurveFormat(unsigned type, int a, int b, int c); // FUN_00473140
extern "C" void *BuildRelFormat(unsigned type, int a, int b);          // FUN_004ecd70
extern "C" void *BuildDualFormat(unsigned type, int a, int b, int c);  // FUN_004ed250
extern "C" HRESULT g_lastHR;   // 0x006e4634  (shared last-HRESULT scratch)

// cInputFormat::cInputFormat()  (OG 0x004ec670, 0x10 bytes) -- the default ctor: zero the first four
// dwords and return `this`.
//   mov eax,ecx / xor ecx,ecx / mov [eax+0xc],ecx / mov [eax+4],ecx / mov [eax+8],ecx / mov [eax],ecx / ret
// WHY cInputFormat, and how strongly: the four zeroed slots are EXACTLY this struct's first four members
// (gameObj +0, field4 +4, field8 +8, type +0xc) and the function is bracketed by two rowed rows of this
// file. THAT IS A STRUCTURAL INFERENCE, NOT AN ATTESTATION -- the oracle has no name for this address, and
// `cInputFormat` is itself our [inferred] name (see the 3-arg ctor below). A different class with the same
// first four dwords would look identical.
// STORE ORDER IS +0xc, +4, +8, +0 -- NOT declaration order, so this must be a BODY of assignments; a
// member-init list would emit declaration order and mismatch.
cInputFormat::cInputFormat()
{
    type = 0;
    field4 = 0;
    field8 = 0;
    gameObj = 0;
}

// cInputFormat::cInputFormat(gameObj, kind, type)  (OG FUN_004ec680, 0x004ec680, 378B; [inferred])
// Build a data-format descriptor for `kind` and register it with the game input object (slot 0x48).
cInputFormat::cInputFormat(cGameInput *obj, int kind, unsigned type)
{
    if (type > 2)
        type = 2;
    this->type = type;
    fieldE0 = 0;
    void **out = &field4;
    *out = 0;
    field8 = 0;
    gameObj = obj;
    if (obj == 0)
        return;
    void *desc;
    switch (kind) {
    case 0:
        desc = BuildAxisFormat(type, 0, 0);
        g_lastHR = obj->vtbl->RegisterFormat(obj, &GUID_ConstantForce, desc, out, 0);
        return;
    case 1:
        desc = BuildButtonFormat(type, 0);
        g_lastHR = obj->vtbl->RegisterFormat(obj, &GUID_Friction, desc, out, 0);
        return;
    case 2:
        desc = BuildPovFormat(type, 0);
        g_lastHR = obj->vtbl->RegisterFormat(obj, &GUID_Spring, desc, out, 0);
        return;
    case 3:
        desc = BuildScaledFormat(type, 0x3f800000, 0);
        g_lastHR = obj->vtbl->RegisterFormat(obj, &GUID_Sine, desc, out, 0);
        return;
    case 4:
        desc = BuildCurveFormat(type, 0x3f800000, 0, 0x3f000000);
        g_lastHR = obj->vtbl->RegisterFormat(obj, &GUID_Square, desc, out, 0);
        return;
    case 5:
        desc = BuildRelFormat(type, 0, 0);
        g_lastHR = obj->vtbl->RegisterFormat(obj, &GUID_ConstantForce, desc, out, 0);
        return;
    case 6:
        desc = BuildDualFormat(type, 0, 0, 0);
        g_lastHR = obj->vtbl->RegisterFormat(obj, &GUID_Sine, desc, out, 0);
        break;
    }
}

// File-scope constant initialiser (OG 0x004ec580, 0xf bytes) -- fld [0x00536e60] / fadd st(0),st(0) /
// fstp [0x006e4560] / ret. 0x00536e60 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x006e4560. `fadd st(0),st(0)` is x + x, never x * 2.0f; the PC
// cannot fold it because pi is an extern const.
// This TU has TWO adjacent pi copies, 0x00536e60 and 0x00536e64; the second feeds the initialiser at
// OG 0x004ec660, still unwritten.
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
// The owning .obj is settled by CONTAINMENT: this sits between two byte-DONE rows of this file,
// 0x004ec470 and 0x004ec590.
extern float g_pi536e60;
extern float g_twopi6e4560;

void InitConst6e4560() { g_twopi6e4560 = g_pi536e60 + g_pi536e60; }

// File-scope constant initialiser (OG 0x004ec660, 0xf bytes) -- fld [0x00536e64] / fadd st(0),st(0) /
// fstp [0x006e46a8] / ret. 0x00536e64 was READ from the image and holds 0x40490fdb == 3.14159274f. It
// is the SECOND of this TU's two adjacent pi copies; g_pi536e60 above is the other one and is NOT the
// same global.
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
// The owning .obj is settled by CONTAINMENT: this sits between 0x004ec630 (DONE) and 0x004ec680
// (REIMPLEMENTED), both rows of this file.
extern float g_pi536e64;
extern float g_twopi6e46a8;

void InitConst6e46a8() { g_twopi6e46a8 = g_pi536e64 + g_pi536e64; }
