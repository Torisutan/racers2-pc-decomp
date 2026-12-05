#ifndef LR2_INPUTMANAGER_H
#define LR2_INPUTMANAGER_H

// The shared engine singleton pointer @0x00549e80 -- PROVEN to be the cInputManager singleton.
//
// Evidence (read out of `LEGO Racers 2.exe`, not from comments):
//   * [0x00549e80] holds 0x00653080, and src/dinput/DInput.cpp already casts that very VA:
//     `((cInputManager *)0x00653080)->AddDevice(...)`.
//   * cInputManager::Initialise (0x004aed30) occurs ONCE in the image, at VA 0x00535918 =
//     slot 1 of the vtable @0x00535914:
//       slot0 0x004af000 | slot1 0x004aed30 | slot2 0x004af050 | slot3 0x004af170 | slot4 0x004af1a0
//   * That matches all three per-TU views exactly: slot 0 = `Reset(int)`, slot 1 = `Initialise()`,
//     slot 4 (+0x10) = `Resolve`/`GetDevice`. InitialiseEngine (FUN_004f6310) calls slot 1 here.
//
// SO `cRenderDevice` IS A MISNOMER -- this is the INPUT manager, not a D3D device; the engine
// bring-up order is renderer -> input manager -> control interface. The view TYPES are kept as-is
// (each TU knows a different slot subset) and reached by cast; renaming them is follow-up work.
// The views were: cRenderDevice (RenderDevice.h), sDeviceResolver (DeviceResolver.h),
// cDeviceResolver (DInput.cpp, extern "C" -- which made it a THIRD symbol for one object).
struct cInputManager;   // layout + methods owned by src/dinput/DInput.cpp (vtable @0x00535914)

extern cInputManager *g_inputManager;   // 0x00549e80  (holds 0x00653080 -- the singleton object)

// A per-input data-format descriptor holder, built by its constructor from a `kind` selector. Name
// [inferred]. Moved here from src/dinput/DInput.cpp (2026-12-05) because cGameController
// (src/dinput/DInputController.cpp) embeds 32 of them: its ctor's first array loop calls the default
// ctor 0x004ec670 at stride 0xe4 == sizeof(cInputFormat).
struct cGameInput;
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
typedef char _chk_cInputFormat_size[(sizeof(cInputFormat) == 0xe4) ? 1 : -1];

#endif // LR2_INPUTMANAGER_H
