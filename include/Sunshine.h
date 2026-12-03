#ifndef LR2_SUNSHINE_H
#define LR2_SUNSHINE_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Sunshine.cpp — cSunFlare object-registry factory (PS2 twin Sunshine.cpp / cRegisterSunFlare). cRegisterSunFlare::MakeGameObj
// correlated to the PS2 factory by unique object size 0x1dc. Backend base.
// ShutDownObject callees: free the overlay array + unload the flare textures. The overlay was modelled here
// as cSFOverlay, a duplicate mangled name for cOverlay::Free (alias collapse 2026-07-30).
#include "Overlay.h"   // cOverlay (Free 0x004b2e00) -- spine owner
extern cRenderer *gpRenderer;                               // 0x00549dfc gpRenderer

struct sInitSunFlare;
struct cSunFlare {
    cSunFlare(sInitSunFlare &init);   // 0x46ebc0 [declared-only ctor; masked reloc]
    void InitialiseObject();   // 0x0046ec10 (slot 4) build 22 overlays + 21 flare records + the lazily-built colour table
    void ShutDownObject();       // 0x0046f670 (slot 7) free 22 overlays (@+0x80) + unload 4 textures (@+0x70..+0x7c) + base
    int  UpdateObject(float dt); // 0x0046f0a0 (slot 6; PS2 0x2f4740) fade the flare alpha toward/away from its max
};
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterSunFlare derives from cClassRegistration: its file-scope initializer 0x0046f6d0 runs the base
// ctor with the name "cSunFlare" (@0x0054734c) and then overwrites the base vtable with its own
// (0x00532bb0). The registry object itself is gRegisterSunFlare @0x00571c20.
struct cRegisterSunFlare : cClassRegistration {
    cRegisterSunFlare();                              // 0x0046f6d0  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x46f6f0  new(0x1dc) + cSunFlare ctor
};

#endif // LR2_SUNSHINE_H