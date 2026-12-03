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

#endif // LR2_INPUTMANAGER_H
