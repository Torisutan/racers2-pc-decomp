// Weapon Oilslick.cpp — cWeaponOilslick. PS2 twin Weapon Oilslick.cpp / cWeaponOilslick. Stringless cLegoWeapon subclass anchored by GetObjectSize
// = `mov eax,0x220; ret` (unique @0x004889e0). See [[legoweapons-subsystem]].

#ifndef WEAPONOILSLICK_H
#define WEAPONOILSLICK_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "LegoWeapon.h"   // cLegoWeapon base -- ShutDownObject PC 0x00451be0 (5-byte tail-jump to the folded base body 0x004bcef0), PS2 0x002e7a40

// ShutDownObject callees (declared-only, reloc-masked): the cLegoWeapon base teardown (ICF-folded to the shared
// `jmp cGeneralMobile::ShutDownObject` at 0x451be0) and the renderer (unloads the oilslick texture @+0x194).
extern cRenderer *gpRenderer;                                 // 0x00549dfc

#include "VisualizationObjects.h"   // cRGBA -- the four 4-byte colour fields at +0x1b4/+0x1cc/+0x1e4/+0x1fc

struct cWeaponOilslick {
    int GetObjectSize();   // 0x004889e0 (PS2 cWeaponOilslick::GetObjectSize) -- return 0x220
    // 0x004889f0 (slot 4; PS2 InitialiseObject__15cWeaponOilslickFv 0x3610e0) -- load the slick texture the
    // first time through, chain cLegoWeapon::InitialiseObject, then fill the four decal-corner records
    // (colour + two scales each) and raise three render-flag bits on the flags word @+8.
    void InitialiseObject();        // 0x004889f0
    // 0x00485f90 (slot 7) base teardown + unload the oilslick texture. **0x1e bytes, not the 0x18 recorded
    // until 38l.** An ICF FOLD shared with cWeaponIcespikes::ShutDownObject -- both classes' vtables point
    // slot 7 here and LR2.MAP attests both symbols, so this row has TWO correct owners.
    void ShutDownObject();          // 0x00485f90
    void Render();                  // 0x00488d60 -- enqueue the slick decal when it is in the live state
};

#endif // WEAPONOILSLICK_H
