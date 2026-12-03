// Award Display.cpp - cAwardDisplay. PS2 twin Award Display.cpp / cAwardDisplay. Backend base.

#include "AwardDisplay.h"

// cAwardDisplay::GetObjectSize()  (OG 0x004391b0; PS2 cAwardDisplay::GetObjectSize) -- the object size.
int cAwardDisplay::GetObjectSize()
{
    return 0x1c4;
}

// cAwardDisplay::InitialiseObject()  (OG 0x004391e0, 0x69 bytes; PS2 0x294630, vtable slot 4) -- unless the
// object is flagged out (+0x8 bit 23), load the two award models whose names live at +0xb4 and +0x134;
// then run the cGeneralStatic base init; then, if the award is ALREADY on, latch it shown (+0x1c0 = 1) and
// hand the award model (+0x1b8) to its host slot -- the same latch ShutDownObject and UpdateObject perform.
//
// SIZE 0x69 RE-DERIVED AND CONFIRMED CORRECT (the row's own note said the end was not determined): `ret` at
// 0x00439248, seven `90` bytes of padding, next function at the 16-byte-aligned 0x00439250. After three bad
// recorded sizes in four ticks this one holds up.
//
// BOTH cModel::Read RESULTS ARE STORED IN SOURCE ORDER even though the OG emits the first store *inside*
// the second call's argument setup (`mov [esi+1b4h],eax` between the pushes) -- pure scheduling, confirmed
// by the PS2 twin, which has two plain consecutive assignments. Likewise `add esp,0x20` cleans BOTH cdecl
// calls at once; that is VC6 coalescing two 4-argument cleanups, not one 8-argument call.
void cAwardDisplay::InitialiseObject()
{
    if ((*(unsigned int *)((char *)this + 8) & 0x800000) == 0) {
        *(cModel **)((char *)this + 0x1b4) = cModel::Read((const char *)this + 0xb4, 1, 0, 0);
        *(cModel **)((char *)this + 0x1b8) = cModel::Read((const char *)this + 0x134, 1, 0, 0);
    }
    ((cGeneralStatic *)this)->InitialiseObject();   // cGeneralStatic::InitialiseObject 0x004a3de0
    if (IsAwardOn()) {
        *(int *)((char *)this + 0x1c0) = 1;
        *(int *)(*(int *)((char *)this + 0x48) + 8) = *(int *)((char *)this + 0x1b8);
    }
}

void cAwardDisplay::ShutDownObject()
{
    *(int *)(*(int *)((char *)this + 0x48) + 8) = *(int *)((char *)this + 0x1b4);
    ((cGeneralStatic *)this)->ShutDownObject();   // cGeneralStatic::ShutDownObject PC 0x004bcef0 / PS2 0x00303170
    gModelTracker.DeleteModel(*(cModel **)((char *)this + 0x1b8));
    gModelTracker.DeleteModel(*(cModel **)((char *)this + 0x1b4));
}

// cAwardDisplay::UpdateObject(float dt)  (OG 0x00439290, 0x3c bytes; PS2 0x00294710) — the first frame the award
// turns on (0x1c0 latch clear + IsAwardOn), mark it shown and hand the award model (@+0x1b8) to its host slot
// (*(this+0x48))->+8. Returns 1 that frame, 0 otherwise. dt unused.
int cAwardDisplay::UpdateObject(float dt)
{
    int result = 0;
    if (*(int *)((char *)this + 0x1c0) == 0 && IsAwardOn()) {
        void *host = *(void **)((char *)this + 0x48);
        result = 1;
        *(int *)((char *)this + 0x1c0) = 1;
        *(void **)((char *)host + 8) = *(void **)((char *)this + 0x1b8);
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------
#include "StoryControl.h"   // g_storyMgr @0x00554484; cGoldenBrickAwards @+0x1df4, cCarUpgradeAwards @+0x1dfc
#include "GameData.h"       // gpRaceData @0x0053e3c0 -- the world/track slot lives at +0xc

// cAwardDisplay::IsAwardOn()  (OG 0x004392d0, 0x8f; PS2 IsAwardOn__13cAwardDisplayFv @0x00294770, 0xc4)
// -- is the award this display stands for already earned? The display's kind lives at +0x1bc and selects
// which award grid to ask: four race golden bricks, three hidden ones, or the car upgrade.
//
// ⚠⚠ **SIZE 0x8f STOPS AT THE LAST `ret` (0x0043935e) ON PURPOSE. 0x00439360..0x0043937f IS THE DENSE
// SWITCH'S JUMP TABLE -- DATA, NOT CODE.** The `jmp [eax*4 + 0x439360]` displacement IS the table address,
// so it bounds the body for you; extending og-size to the next function would feed the matcher 32 bytes
// of table. PS2 0xc4 -> PC 0x8f is ratio 0.73, this compiland's band.
//
// TABLE READ AT 0x00439360: entries for 0,1,2,3 all point at one arm and 4,5,6 at another -- repeated
// entries are FALL-THROUGH CASE GROUPS, which is why the source says `case 0: case 1: case 2: case 3:`.
// Case 7 is its own arm and anything above 7 lands on the default.
//
// ⭐ **TWO GLOBALS, TWO DIFFERENT ACCESS SHAPES, BOTH TRANSCRIBED LITERALLY.** g_storyMgr is loaded ONCE
// into a callee-saved register and stays live across the whole switch (case 7 still uses it), so it is a
// NAMED LOCAL here. gpRaceData is RE-READ in every arm and never cached -- src/ai/MechAI.cpp:51 records
// exactly that re-read-not-cached behaviour for the same global on a byte-matched sibling. Inside case 7
// the OG reads it ONCE and reuses the value for both the compare and the push, so that arm gets a local.
//
// The 8-byte `cGoldenBrickAwards` copy is BY VALUE (two integer movs from +0x1df4), which is what puts it
// in the frame and makes the calls `lea ecx,[esp+N]`.
int cAwardDisplay::IsAwardOn()
{
    int sel = *(int *)((char *)this + 0x1bc);
    cStoryManager *mgr = g_storyMgr;
    cGoldenBrickAwards awards = *(cGoldenBrickAwards *)((char *)mgr + 0x1df4);

    switch (sel) {
    case 0:
    case 1:
    case 2:
    case 3:
        return awards.HasGoldenBrickRace(gpRaceData->m_world, sel + 1);
    case 4:
    case 5:
    case 6:
        return awards.HasGoldenBrickHidden(gpRaceData->m_world, sel - 4);
    case 7:
        {
            int world = gpRaceData->m_world;
            if (world == 4)
                return *(int *)((char *)mgr + 0x1e00);
            return ((cCarUpgradeAwards *)((char *)mgr + 0x1dfc))->HasCarUpgradeForWorld(world);
        }
    }
    return 0;
}
