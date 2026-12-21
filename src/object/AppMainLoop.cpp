// AppMainLoop.cpp -- AppMainLoop(), the per-frame game tick driven by WinMain's message loop.
// PS2 twin: Object Control.cpp -> AppMainLoop() @ PS2 0x00217490 (LR2.MAP).
// PC OG: FUN_004a3aa0 (0x1f3 bytes). Confirmed against the PS2 body (timed "Total/Move All/Update
// All/Update Sound Time" profiling sections + cApplication vtable calls: DoNotProcessAppMainLoop
// slot7, IsEditor slot5, EndAppMainLoop slot10). Kept in the Object Control TU alongside cObject.
//
// NOTE: the PC decomposition factors several inlined-on-PS2 blocks into helpers (FUN_004a2dd0 begins
// the frame + returns the master object list; FUN_004a3580 refreshes it; FUN_004a34a0 runs physics).
// Names below are behavioral with the OG address noted; treat non-anchored ones as TODO. FP timestep
// values are modelled as opaque dwords (they are bit-copied via integer regs by the OG, never touched
// by an FPU op here). Backend base.

// --- profiling / timebar ---------------------------------------------------------------------------
#include "String24.h"   // 24-byte fixed name buffer (spine value type; char* ctor FUN_004a2130)
#include "TimerBars.h"   // TimeBar_Start 0x004e71c0 / TimeBar_Stop 0x004e77f0 (PS2-attested signatures)
extern void  FPUSetLowPrecisionMode();                        // FUN_004e7b10

// --- master object list ----------------------------------------------------------------------------
// The frame driver's calls use the owner's method names: RunPhysics=ValidatePhysicalAndCollidables
// (0x4a34a0), UpdateAll=BroadcastFrameNotify (0x4a36c0), EditorRefresh=PrepareFrameObjects (0x4a3580).
#include "ObjectList.h"   // cObjectList spine (Object Control.cpp)
extern cObjectList *BeginFrameObjects();     // FUN_004a2dd0 (begins frame, returns the list)
extern void StoreNetworkState(void *list);   // FUN_004e7ae0 (arg &g_frameCounter block)

// --- fixed-timestep loop controller (WinMain frame pacing) ----------------------------------------
#include "GameLoopTimeController.h"   // cGameLoopTimeController spine (ctor@0x4a3810 aliases ResetTimer)

#include "Application.h"   // cApplication spine vtable view (IsEditor@5/DoNotProcess@7/EndAppMainLoop@10) + GetApp()

// --- sound system ----------------------------------------------------------------------------------
#include "SoundInterface.h"   // cSoundInterface spine (UpdateSound @ slot 7; getter cSoundInterface::GetSoundSystem)

// --- pause -----------------------------------------------------------------------------------------
#include "Pause.h"   // cPauseMode spine (UpdatePauseMode; g_pauseMode @0x679f88)

// --- globals ---------------------------------------------------------------------------------------
// 0x005790d0 is cAtomPhysics::PhysicsDeltaTime (PS2-attested static member, a FLOAT). This file used
// to declare it as `extern unsigned int *(unsigned int *)&cAtomPhysics::PhysicsDeltaTime` -- an invented name AND the wrong type,
// and since the type is part of the mangling that was a SECOND symbol for the same object. The dword
// read here is a bit-copy: the tick length is passed around opaquely as a dword. Unified 2026-07-31.
#include "MobilePhysics.h"   // cAtomPhysics::PhysicsDeltaTime @0x005790d0
#include "ObjectControl.h"
#include "IntConstants.h"

// AppMainLoop()  (OG FUN_004a3aa0) -- profile the whole frame, run the fixed-timestep move/update
// loop, then sound + pause + render, and clear the frame-start flag.
void AppMainLoop()
{
    sTimeBarHandle *hTotal = TimeBar_Start(String24("Total Time"));
    if (cApplication::GetApp()->DoNotProcessAppMainLoop())
        return;

    cObjectList *list = BeginFrameObjects();
    float delta = cAtomPhysics::PhysicsDeltaTime;
    if (g_frameStarted == 0 && cApplication::GetApp()->IsEditor() == 0)
        goto afterEditor;
    list->PrepareFrameObjects();
    list = BeginFrameObjects();
afterEditor:;

    cGameLoopTimeController &s_loopTimer = GetLoopTimeController();
    FPUSetLowPrecisionMode();

    unsigned int frameDelta;
    while (s_loopTimer.UpdateNewFrame(frameDelta)) {
        sTimeBarHandle *hMove = TimeBar_Start(String24("Move All Time"));
        delta = cAtomPhysics::PhysicsDeltaTime;
        StoreNetworkState(&g_frameCounter);
        if (cObjectList::PhysicalAndCollidablesValid != 1)
            list->ValidatePhysicalAndCollidables();
        list->StoreOldPQ();
        list->MoveAllObjects(delta);
        TimeBar_Stop(hMove);

        sTimeBarHandle *hUpdate = TimeBar_Start(String24("Update All Time"));
        list->BroadcastFrameNotify(delta);
        if (cApplication::GetApp()->IsEditor())
            list->PrepareFrameObjects();
        g_frameCounter++;
        TimeBar_Stop(hUpdate);
    }

    sTimeBarHandle *hSound = TimeBar_Start(String24("Update Sound Time"));
    cSoundInterface::GetSoundSystem(1)->UpdateSoundSystem(g_frameCounter);
    TimeBar_Stop(hSound);

    g_pauseMode.UpdatePauseMode();
    if (cObjectList::PhysicalAndCollidablesValid != 1)
        list->ValidatePhysicalAndCollidables();
    list->RenderAll(frameDelta);
    cApplication::GetApp()->EndAppMainLoop();
    g_frameStarted = 0;
    TimeBar_Stop(hTotal);
}

// ShutDownAllObjects() [inferred]  (OG 0x004a3ca0, 0x0c bytes; PC-only)
void ShutDownAllObjects()
{
    cObjectList::GetpObjList()->ShutDownAllObjects();
}
