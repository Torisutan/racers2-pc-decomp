#ifndef LR2_LEAGUETRACKS_H
#define LR2_LEAGUETRACKS_H

// League Tracks.cpp — cLeagueTracks (front-end league track-select menu item; a cMenuItem-family
// selector, twin of cCarSelect/cMiniFigSelect). PS2 oracle: League Tracks.cpp / cLeagueTracks (LR2.MAP).
// PC cluster anchored 2026-07-20 via the ctor's `mov [reg+0xc0],-1` (`c0 00 00 00 ff ff ff ff`, 1 hit)
// -> ctor FUN_00416b20 (body-confirmed vs PS2 0x334ec0). Cluster 0x416a80-0x4175d0, vtable @0x52fb44.
//
// Layout (PS2-confirmed, PC offsets identical): 10-entry cTextString* arrays @+0x5c and @+0x84 (stride 4),
// active flag @+0x48, a -1/idx field @+0x4c, a flag @+0x58, @+0xac=0, two -1.0f floats @+0xb8/+0xbc,
// @+0xc0=-1. Reconstructed leaf-first with this-offset casts (large object; no full layout).

#include "MenuItems.h"   // canonical cMenuItem base (ctor 0x004196f0)

#include "Overlay.h"     // cTextString + cBGRA — HighlightString calls SetColour(const cBGRA&)

// The highlight colour for the selected row (a cBGRA dword @0x00561714, PS2 symbol NiceRedColour).
extern cBGRA g_niceRedColour;   // 0x00561714
// Player/session table; +0x1a6c is the count of leagues unlocked so far (rows past it are dimmed).
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)

#include "MouseControl.h"   // canonical cMouseControl (was defined locally here before 2026-07-25)

extern int vt_cLeagueTracks;   // 0x0052fb44  cLeagueTracks vtable

struct cLeagueTracks : cMenuItem {
    cLeagueTracks();                                                  // 0x00416b20
    void SetControlsActive(int active);                              // 0x00416fe0
    void GetMouseActiveOption(int &out, const cMouseControl *mouse); // 0x00417410
    void HighlightString(int index, int selected);                   // 0x00417230 (PS2 0x00335840)
    void SetTrackStrings();                                          // 0x00417010 (declared-only callee)
};

#endif // LR2_LEAGUETRACKS_H
