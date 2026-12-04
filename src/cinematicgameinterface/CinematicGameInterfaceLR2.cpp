// CinematicGameInterfaceLR2.cpp — cCinematicGameInterfaceLR2, the LR2 game-side hooks the cinematic director calls to
// query the current viewport layout. Backend base. See the header.
//
// t1294: renamed from CinematicGameInterface.cpp [renamed-from]. This file IS the oracle compiland, so the old
// "PS2 twin CinematicGameInterfaceLR2.cpp" note is not a twin reference any more — it was this
// file's own name all along, recorded as if it named a different TU. The LR2 suffix is the only
// one in the 465-compiland set: it marks the single game-specific adapter in a cinematic family
// that is otherwise generic (CinematicCamera/Director/Operator/Spline), so it is load-bearing and
// must not be normalised away. The compiland's spelling is confirmed by a SYMBOL, not only by the
// map's `found in` column — `__sinit_CinematicGameInterfaceLR2.cpp` (tools/oracle_sinit_check.py).

#include "CinematicGameInterface.h"
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// cCinematicGameInterfaceLR2::GetNumViewports()  (OG 0x0045c360, 0x10 bytes; PS2 0x279dc0) — 2 viewports in
// split-screen (race state table flag @*((int *)gpRaceData) == 1), otherwise 1. The OG compiles the ternary to
// the branchless dec/neg/sbb/add idiom.
int cCinematicGameInterfaceLR2::GetNumViewports()
{
    return (gpRaceData->m_mode == 1) ? 2 : 1;
}

// cCinematicGameInterfaceLR2::GetViewportCamera(int)  (OG 0x0045c370, 0x0b bytes; PS2 0x279de0) — the camera id
// bound to viewport `viewport`, read from the global per-viewport array.
int cCinematicGameInterfaceLR2::GetViewportCamera(int viewport)
{
    return ((int *)gTheGameManager.m_cameras)[viewport];
}

// cCinematicGameInterfaceLR2::ScalarDeletingDtor(char)  (OG 0x0045c340, 0x1d bytes) — the ??_G scalar-deleting dtor
// (vtable slot 0). The class has a trivial destructor (just the vtable restore, no base/member teardown), so the
// RealDtor is inlined here: reinstall the vtable, then operator delete this if bit 0 of `flags` is set; return this.
void *cCinematicGameInterfaceLR2::ScalarDeletingDtor(char flags)
{
    *(int *)this = (int)&vt_cCinematicGameInterfaceLR2;
    if (flags & 1)
        operator delete(this);
    return this;
}
