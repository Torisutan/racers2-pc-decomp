#ifndef LR2_RENDERDEVICE_H
#define LR2_RENDERDEVICE_H
#include "InputManager.h"   // g_inputManager @0x00549e80 (the shared singleton)

// The engine "global sub-object" singleton, pointer @0x00549e80.
//
// IDENTIFIED 2026-07-30 by reading its four per-TU views TOGETHER (the iter-31 convergence method) --
// no single view named it:
//   * src/bonusgame/BonusGamesCommon.cpp  cBGGlobalObj549  { virtual void Reset(int); }   slot 0
//   * src/foyer/Foyer.cpp                 cFoyerGlobalObj  { virtual void Reset(int); }   slot 0
//   * src/gamecontrol/GameControl.cpp     cGlobalObj549    { virtual void Reset(int); }   slot 0
//   * src/engine/InitEngine.cpp           cRenderDevice    { slot0; virtual int Initialise(); }  slot 1
// The first three are LITERALLY THE SAME ONE-METHOD STRUCT under three invented names; the fourth adds
// slot 1 and is the only one that pins the ROLE -- InitEngine calls vtable[1] as the render-device
// Initialise during engine startup, and the other three call Reset(0)/Reset(1) when a world, foyer or
// bonus game tears down. Union: slot 0 = Reset(int), slot 1 = Initialise().
//
// NAME IS REPO-LOCAL. LR2.MAP carries no data symbol for this pointer and no attested class was matched,
// so `cRenderDevice` / `g_renderDevice` are this repo's names, kept because InitEngine.cpp's role evidence
// is the only positive identification available. TODO attest.   [RESOLVED -- see the note below.]
// ATTESTED 2026-07-30 (iter 33): the object is the cInputManager singleton -- see
// include/InputManager.h for the vtable/binary evidence. `cRenderDevice` is a MISNOMER kept only
// as this TU's slot-view; the pointer now lives once, as g_inputManager.
struct cRenderDevice {
    virtual void Reset(int mode);   // slot 0 (+0x00) -- called Reset(0) on teardown, Reset(1) by the
                                    //                   bonus-game "arm" path
    virtual int  Initialise();      // slot 1 (+0x04) -- engine startup, InitEngine.cpp
};


#endif // LR2_RENDERDEVICE_H
