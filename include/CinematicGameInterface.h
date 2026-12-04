#ifndef LR2_CINEMATICGAMEINTERFACE_H
#define LR2_CINEMATICGAMEINTERFACE_H

// cCinematicGameInterfaceLR2 — the LR2 game-side implementation of the cinematic system's game interface
// (viewport count/camera queries + shot-list build). PS2 oracle: CinematicGameInterfaceLR2.cpp. PC cluster
// ~0x0045c340-0x0045c400; vtable 0x005324a0. Home TU: src/cinematicgameinterface/CinematicGameInterfaceLR2.cpp.
struct sCinematicShot;

// 0x0053e3c0 is gpRaceData (ORACLE-ATTESTED: LR2.MAP .sdata 003A16E8, Game Control.cpp -- see
// include/GameData.h for the full derivation). This header used to call it `g_cameraStateTable` (`int *`),
// a second symbol on the address; the int-array reading is kept as a CAST at the use sites.
// [0] == 1 -> split-screen -> 2 viewports; that is the same +0 "mode" word cRaceContext::mode names.
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)
// g_viewportCameras: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

extern int vt_cCinematicGameInterfaceLR2;   // 0x005324a0  vtable
void operator delete(void *p);              // 0x004a41b0

struct cCinematicGameInterfaceLR2 {
    int GetNumViewports();               // 0x0045c360  (*((int *)gpRaceData) == 1) ? 2 : 1  (branchless sbb)
    int GetViewportCamera(int viewport); // 0x0045c370  g_viewportCameras[viewport]
    void *ScalarDeletingDtor(char flags); // 0x0045c340  ??_G (vtable slot 0); trivial dtor -> inlined vtable restore
};

#endif // LR2_CINEMATICGAMEINTERFACE_H
