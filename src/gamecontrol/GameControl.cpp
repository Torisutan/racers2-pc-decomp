// Game Control.cpp — cGameManager (PC reconstruction). PS2 oracle: Game Control.cpp / cGameManager.
// See include/GameControl.h for layout/anchors. Backend: TBD (sweep the batch).

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem(int) @0x004af2f0 -- the canonical getter
#include "GameControl.h"
#include "GameLoopTimeController.h"
#include "Localisation.h"   // cLocalisationStringsManager::GetString (loc mgr @ this+0x74)
#include "GameData.h"       // sGameData::SetPlayerName (@+0x130) — canonical home (Game Data.cpp)
#include "StoryControl.h"   // sPlayerName spine + story-session
#include "LoadWorld.h"      // cLegoWorld::ShutdownGameObjects/RemoveLayerMask + String24
#include "Foyer.h"          // cFoyerManager::DestroyJumpPointScripts
#include "OverlayTextures.h" // cOverlayTextureManager::RemovePlayerFaceTextures
#include "NPCText.h"        // cNPCTextManager::DestroyNPCs
#include "ObjectList.h"     // cObjectList::GetpObjList + ReInitialiseAllObjects
#include "Overlay.h"      // cOverlayManager spine -- UnregisterLocalisationManager (0x004b3890)
#include "LegoRacer.h"      // cLegoRacer::m_playerSlot (+0x58)
#include "TextBox.h"        // cTextBoxManager::EndAllTextBoxes (0x00439030)
#include "MenuCtor.h"       // cMenuManager::ModeShutDown / ModeInitialise / FixUpFonts
#include "EffectsManager.h" // cEffectsManager (slot 4 InitialiseObject, flameTrails @+0x88)
#include "ControlGeneric.h" // cController (+0x170 field written by SetHumanInputRecorded)

void operator delete(void* p);                  // 0x004a41b0

// The manager singleton. DEFINED HERE as its single LR2.MAP owner: the oracle carries
// `gTheGameManager (object,global) found in Game Control.cpp` and `004325F0 00009BC8 .bss` -- a
// 0x9BC8 zero-initialised VALUE (not a pointer), which corroborates the modelled struct size.
// It is constructed by a CRT dynamic initialiser: PC 0x00406f50 is `push 0x5542c0; mov ecx,0x5543f8;
// call 0x00406fa0; ret` = cGameManager::cGameManager(sInitGameManager*) on this object with the
// descriptor at 0x005542c0 (NO LR2.MAP name found for that descriptor -> address-named).
// Declared `extern` in include/GameControl.h for every consumer.
extern sInitGameManager g_initGameManager5542c0;   // 0x005542c0
cGameManager gTheGameManager(&g_initGameManager5542c0);   // 0x005543f8  (LR2.MAP .bss 004325F0, 0x9BC8 bytes)

// gpGameData / gpRaceData -- the two session-window pointers. BOTH are ORACLE-ATTESTED by name and owner:
// LR2.MAP `003A16E4 4 .sdata gpGameData (Game Control.cpp)` and `003A16E8 4 .sdata gpRaceData
// (Game Control.cpp)`, so this compiland defines both. Their VALUES are read out of the PC image at
// 0x0053e3bc = 0x00554528 and 0x0053e3c0 = 0x0055c4e4: neither is NULL and neither slot has a WRITE xref,
// so both are STATIC pointer initialisers. Both targets are INSIDE the gTheGameManager singleton
// (@0x005543f8 .. +0x9BC8), i.e. they are windows onto two of its sub-blocks, not separate objects; the
// offsets are pure image arithmetic, written against gTheGameManager so the exe stays self-consistent at
// any link base:
//   0x00554528 - 0x005543f8 = 0x130  game-data block -- corroborated independently, since GameData.h puts
//                                    sGameData::SetPlayerName (0x0040ad30) at cGameManager+0x130.
//   0x0055c4e4 - 0x005543f8 = 0x80ec race/session table -- the block every consumer reads as +0x0 mode,
//                                    +0x8 demo tag, +0xc world, +0x10 track, +0x18 racer count, +0x20
//                                    float, +0x28 racer* array (8 records of stride 0x344 per GameData.h,
//                                    ending at +0x9b0c -- still inside the 0x9BC8 object).
// Both are now member addresses (27.11.2026): cGameManager::m_gameData @+0x130 and the m_raceData block
// @+0x80ec (include/GameControl.h, size-asserted against GetObjectSize 0x9be0).
sGameData *gpGameData = &gTheGameManager.m_gameData;                       // 0x0053e3bc
sRaceData *gpRaceData = &gTheGameManager.m_raceData;                       // 0x0053e3c0

// [inferred] view of the RNG singleton (@0x00679e48) that ReinitialiseObjectsAndManagers reseeds: it restores
// the running state (+0x10/+0x30) from the saved seed (+0x40/+0x44) and re-arms it (+0x48 = 1). Named locally
// (cRandomWrapper is an [inferred] type owned by Secondaries.cpp — a second definition would trip the spine
// dup ratchet).
struct sRngReseedView {
    char pad00[0x10];
    int  f10;                // +0x10
    char pad14[0x30 - 0x14];
    int  f30;                // +0x30
    char pad34[0x40 - 0x34];
    int  f40;                // +0x40
    int  f44;                // +0x44
    int  f48;                // +0x48
};
#include "Random.h"   // cRandomWrapper::GetRandomWrapper() @0x004b99b0 -- the canonical static getter

// Placeholder-virtual view of the foyer sub-objects torn down by DestroyFoyer (story-session @+0x28 and the
// cGameManager @+0x88 object): slot 0 = scalar-deleting dtor, slot 7 (+0x1c) = ShutDownObject. [inferred shape]
struct cFoyerSubObj {
    virtual void ScalarDtor(int flag);   // slot 0
    virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void v4() {} virtual void v5() {} virtual void v6() {}
    virtual void ShutDownObject();       // slot 7 (+0x1c)
};
extern char DAT_0053e7d4;   // "Foyer" layer name  [inferred]
extern char DAT_0053e7dc;   // "Explore" layer name  [inferred]

// DestroyTrack helpers (declared-only; addresses masked): the CRT sprintf, the cRaceManager deferred-sound
// unload (a no-`this` forward on PC), and the 4 track/battle/bonus/static layer-name strings.
extern "C" int sprintf(char *buf, const char *fmt, ...);
// the race sub-object @cGameManager+0x7c IS a cRaceManager; DestroyTrack calls its deferred-sound unload
// (a thiscall on that object, hence `this->0x7c` lands in ecx) before later tearing the object down.
struct cRaceMgrView { void RemoveSoundsThatNeedLoadingLast(); };   // 0x0040eb50 (PS2 cRaceManager::RemoveSounds...Grrr)
extern char s_TrackFmt[];   // 0x0053e838 "Track_%d"
extern char s_Battle[];     // 0x0053e830 "Battle"
extern char s_Bonus[];      // 0x0053e828 "Bonus"
extern char s_Static[];     // 0x0053e844 "Static"

// GetWorldName helpers (addresses masked as relocs). FUN_004b4a60 = "is a levelname override set?" (__cdecl,
// returns int); FUN_004b4a80 = copy the override into a caller buffer (__cdecl). World-name string literals +
// the "%s.wrl" save-path format live in the .rdata pool. A 128-byte sDirName path buffer holds the result.
extern "C" char *strcpy(char *dst, const char *src);
#pragma intrinsic(strcpy)
extern "C" int  IsLevelNameOverridden(char *nameBuf);          // 0x004b4a60 (__cdecl)
extern "C" void GetLevelNameOverride(char *nameBuf, char *dst, int n);  // 0x004b4a80 (__cdecl)
extern char s_levelname[];  // 0x0053e78c  cmdline level-name buffer
extern char s_world1[];     // 0x0053e784  "arctic"
extern char s_world2[];     // 0x0053e77c
extern char s_world3[];     // 0x0053e774
extern char s_world4[];     // 0x0053e768  "carcraze"
extern char s_world0[];     // 0x0053e760  "sandy" (default)
extern char s_worldFmt[];   // 0x0053e740  "Game Data\\Saved Worlds\\%s.wrl" (measured: SPACES, not underscores)
struct sGCWorldPath { char d[0x80]; sGCWorldPath(); };   // 128-byte path buffer (sDirectoryName), ctor 0x004a2360

// cGameManager::GetWorldName(int)  (OG 0x00408910, 0xdf bytes; PS2 0x2b8880) -- build the save-file world path.
// t1174 SIZE CORRECTED, and all three candidate values were in circulation at once: the ledger row said
// 0xf0, this comment said 0xdc, and the body actually ends on `c2 04 00` (`ret 4`) at 0x004089ee -> 0xdf.
// Bracketed by measurement against this same source: 0xf0 -> OG 78 insns / skeleton 77.6 / CF 100.0 (it
// swallows the 0x90 pad and the four-entry switch JUMP TABLE at 0x004089f0, which decode as NINE phantom
// instructions); 0xdf -> OG 69 / 81.1 / CF 100.0; 0xdc -> OG 68 / 81.4 but CF falls to 96.6 because it
// clips a real instruction. Only 0xdf keeps the control flow whole. The residual 81.1 is the genuine
// REIMPL floor and is unaffected by any of this.
// If a cmdline level-name override is set, use it; otherwise pick the world's base name by index (1..4 else the
// default), then sprintf "Game_Data\Saved\Worlds\<name>.wrl" into a lazily-constructed static path buffer and
// return it. The 128-byte sDirName static is guard-constructed (ctor 0x4a2360 + atexit dtor) on first use.
char *cGameManager::GetWorldName(int world)
{
    char local[0x40];
    if (IsLevelNameOverridden(s_levelname) != 0) {
        GetLevelNameOverride(s_levelname, local, 0x40);
    } else {
        char *s;
        switch (world) {
        case 1: s = s_world1; break;
        case 2: s = s_world2; break;
        case 3: s = s_world3; break;
        case 4: s = s_world4; break;
        default: s = s_world0;
        }
        strcpy(local, s);
    }
    static sGCWorldPath worldPath;               // 0x0055e060 (guard 0x0055e108)
    sprintf(worldPath.d, s_worldFmt, local);
    return worldPath.d;
}

// cGameManager::SetDefaultPlayerNames()  (OG 0x0040a3d0, 0x67 bytes; PS2 0x2bb8d0) -- fill player slots 0 and 1
// with the default localised names (string ids 0x391/0x392) resolved through the localisation manager (@+0x74),
// wrapped into an sPlayerName temp and stored in the embedded sGameData (@+0x130). Body-confirmed == PS2.
void cGameManager::SetDefaultPlayerNames()
{
    unsigned short *str;
    m_localisationMgr->GetString(0x391, str);
    m_gameData.SetPlayerName(sPlayerName(str), 0);
    m_localisationMgr->GetString(0x392, str);
    m_gameData.SetPlayerName(sPlayerName(str), 1);
}

// DestroyWorld callees. EndAllTextBoxes clears the on-screen text-box manager @this+0x94; the two Delete()s
// are static frees of the singleton trigger/cinematic managers; g_obj549e80 is a global sub-object whose vtable
// slot 0 is pinged with 0; ReadController polls a zeroed 4-byte control buffer to flush pending input.
void TriggerManager_Delete();                             // 0x0047e3b0 (cTriggerManager::Delete, static)
void CinematicDirector_Delete();                          // 0x0045ba70 (cCinematicDirector::Delete, static)
#include "RenderDevice.h"   // g_renderDevice @0x00549e80 -- the real class behind
                            // this TU's former `cGlobalObj549` view
#include "ControlInterface.h"   // cControlInterface (ReadController 0x004b8250, PS2-attested)   // 0x004b8250
struct sDWControlData { char a; char b; short c; };       // 4-byte input-poll buffer

// cGameManager::DestroyWorld()  (OG 0x00408850, 0xb6 bytes; PS2 0x2b8750) -- tear down the loaded world: end the
// text boxes, shut down + delete the world object (@+0xdc), free the trigger/cinematic singletons, destroy the
// in-game managers/cameras/ever-present things, mark no-world (+0xe0=-1), reset the global sub-object, flush a
// zeroed controller poll, then quiet the sound system (fade @slot7(-1) + stop @slot20(0)). Body-confirmed == PC.
void cGameManager::DestroyWorld()
{
    m_textBoxMgr->EndAllTextBoxes();
    // The world is a cObject-derived game object: slot 7 ShutDownObject, then the slot-0 deleting dtor.
    cObject *w = (cObject *)m_world;
    if (w != 0) {
        w->objSlot7();
        delete (cObject *)m_world;
        m_world = 0;
    }
    TriggerManager_Delete();
    CinematicDirector_Delete();
    DestroyInGameManagers();
    DestroyCameras();
    DestroyEverPresentThings(0);
    m_worldIndex = -1;
    ((cRenderDevice *)g_inputManager)->Reset(0);
    sDWControlData cd;
    cd.c = 0;
    cd.a = 0;
    cd.b = 0;
    g_controlInterface->ReadController(this, &cd, 0, 1);
    ((cSoundSystem2 *)cSoundInterface::GetSoundSystem(1))->s07(-1);
    ((cSoundSystem2 *)cSoundInterface::GetSoundSystem(1))->s20(0);
}

// cGameManager::DestroyFoyer()  (OG 0x00409880, 0xc1 bytes; PS2 0x2ba800) -- tear down the foyer world:
// destroy its jump-point scripts (foyer @+0x84, only in the non-Explore foyer), cache face expressions, shut
// down + delete the two foyer sub-objects (story-session @+0x28 and @+0x88), shut down the world's game objects
// (@+0xdc), then unwind the layer named "Foyer"/"Explore" per the foyer flag (@+0x84 +0xe4). Body-confirmed == PS2.
void cGameManager::DestroyFoyer()
{
    cFoyerManager *foyer = m_foyerMgr;
    if (foyer->m_committed == 0)
        foyer->DestroyJumpPointScripts(m_worldIndex);
    CachePlayerExpressions(0);

    ((cObject *)RaceData()->m_racers[0])->objSlot7();
    delete (cObject *)RaceData()->m_racers[0];
    RaceData()->m_racers[0] = 0;

    ((cObject *)m_hudMgr)->objSlot7();
    delete (cObject *)m_hudMgr;
    m_hudMgr = 0;

    m_world->ShutdownGameObjects();

    if (m_foyerMgr->m_committed != 0)
        m_world->RemoveLayerMask(String24(&DAT_0053e7dc));
    else
        m_world->RemoveLayerMask(String24(&DAT_0053e7d4));
}

// cGameManager::DestroyInGameManagers()  (OG 0x004091e0, 0xea bytes; PS2 0x2b9360) -- shut down + delete the
// five in-game sub-managers (@+0xd0/+0xbc/+0xa0/+0xac/+0xa4; each: slot 7 ShutDownObject then delete via slot 0
// ScalarDtor(1), then null the slot), and between the first two and the last three, drop the player face
// textures (overlay mgr @0x554488, story-session @+0x370) and destroy the NPCs (npc mgr @+0x98). Body == PS2.
void cGameManager::DestroyInGameManagers()
{
    // Each sub-manager is a cObject-derived game object: slot 7 ShutDownObject, then `delete` through
    // the slot-0 deleting dtor (which re-reads and re-tests the member), then null it.
    if (m_collisionSfxMgr != 0) {
        ((cObject *)m_collisionSfxMgr)->objSlot7();
        delete (cObject *)m_collisionSfxMgr;
        m_collisionSfxMgr = 0;
    }
    if (m_bonusGameMgr != 0) {
        ((cObject *)m_bonusGameMgr)->objSlot7();
        delete (cObject *)m_bonusGameMgr;
        m_bonusGameMgr = 0;
    }
    // +0x370 of the race block = the first player record's character (record base +0x4c, +0x324).
    gTheGameManager.m_overlayTextureMgr->RemovePlayerFaceTextures(
        (const sCharacterInfo *)&RaceData()->m_players[0].m_character);
    m_npcTextMgr->DestroyNPCs(m_worldIndex);
    if (m_uniqueBlocks != 0) {
        ((cObject *)m_uniqueBlocks)->objSlot7();
        delete (cObject *)m_uniqueBlocks;
        m_uniqueBlocks = 0;
    }
    if (m_weaponsMgr != 0) {
        ((cObject *)m_weaponsMgr)->objSlot7();
        delete (cObject *)m_weaponsMgr;
        m_weaponsMgr = 0;
    }
    if (m_effectsMgr != 0) {
        ((cObject *)m_effectsMgr)->objSlot7();
        delete (cObject *)m_effectsMgr;
        m_effectsMgr = 0;
    }
}

// cGameManager::DestroyTrack()  (OG 0x00409e50, 0x16b bytes; PS2 0x2bb080) -- tear down the loaded track/
// battle/bonus world: flush the PC-sound-engine deferred sounds (only with a live race sub-object @+0x7c),
// cache face expressions, walk the story-session object array (@host+0x28, count @host+0x18) backward
// shutting down + deleting each entry (freeing its @+0x11c buffer), stop all sounds, tear down the @+0x88
// object, shut down the world's game objects (@+0xdc), unwind the mode-specific + "Static" layer masks, then
// tear down the race sub-object @+0x7c. Body-confirmed == PS2 DestroyTrack.
void cGameManager::DestroyTrack()
{
    if (*(cRaceMgrView **)((char *)this + 0x7c) != 0)
        (*(cRaceMgrView **)((char *)this + 0x7c))->RemoveSoundsThatNeedLoadingLast();
    CachePlayerExpressions(0);

    // NB: the story-session host (*(char**)0x53e3c0) is RELOADED after every call — the intervening vcalls
    // invalidate it — so it is accessed inline, never cached in a local (that would keep it in a register).
    int n = gpRaceData->m_numRacers - 1;
    if (n >= 0) {
        int i = n + 1;
        int j = n;
        do {
            cFoyerSubObj *e = (cFoyerSubObj *)gpRaceData->m_racers[j];
            if (e != 0) {
                e->ShutDownObject();
                cFoyerSubObj *e1 = (cFoyerSubObj *)gpRaceData->m_racers[j];
                void *sub = *(void **)((char *)e1 + 0x11c);
                if (sub != 0)
                    operator delete(sub);
                cFoyerSubObj *e2 = (cFoyerSubObj *)gpRaceData->m_racers[j];
                if (e2 != 0)
                    e2->ScalarDtor(1);
                gpRaceData->m_racers[j] = 0;
            }
            j--;
            i--;
        } while (i != 0);
    }

    cSoundInterface::GetSoundSystem(1)->UpdateSound(0xffffffff);

    (*(cFoyerSubObj **)((char *)this + 0x88))->ShutDownObject();
    cFoyerSubObj *o = *(cFoyerSubObj **)((char *)this + 0x88);
    if (o != 0)
        o->ScalarDtor(1);
    *(void **)((char *)this + 0x88) = 0;

    ((cLegoWorld *)*(char **)((char *)this + 0xdc))->ShutdownGameObjects();

    char buf[20];
    if (*(int *)((char *)this + 0x58) == 4)
        sprintf(buf, s_TrackFmt, gpRaceData->m_track);
    else if (*(int *)((char *)this + 0x58) == 5)
        sprintf(buf, s_Battle);
    else
        sprintf(buf, s_Bonus);
    ((cLegoWorld *)*(char **)((char *)this + 0xdc))->RemoveLayerMask(String24(buf));
    ((cLegoWorld *)*(char **)((char *)this + 0xdc))->RemoveLayerMask(String24(s_Static));

    if (*(int *)((char *)this + 0x7c) != 0) {
        (*(cFoyerSubObj **)((char *)this + 0x7c))->ShutDownObject();
        cFoyerSubObj *r = *(cFoyerSubObj **)((char *)this + 0x7c);
        if (r != 0)
            r->ScalarDtor(1);
        *(void **)((char *)this + 0x7c) = 0;
    }
}

// ---- cGameManager::ShutDownObject() support types ---------------------------------------------
// [inferred] placeholder-virtual view of the child at this+0xb4. Measured: it is torn down with ONE
// primary-vtable call at SLOT 1 (+0x04) and then a RAW operator delete -- no deleting dtor and no
// destructor call at all. The PS2 twin dispatches the same teardown through an INTERIOR vptr
// ([obj+0x98], slot 3), so the child is multiply derived; the PC slot is mapped by BEHAVIOUR, never
// by equal slot index (packet section 8d). THE ORACLE NAME OF THE SLOT-1 CALLEE IS UNRESOLVED -- it
// is on the packet's "still unknown" list -- so V0/Slot1 are positional placeholders, not names.
// Slot 0 is never called by this function. (Tension worth recording, NOT resolved here: this TU's
// DONE DestroyEverPresentThings 0x0040a1d0 reaches the same +0xb4 slot as cLegoSpecialCharManager
// and calls its NON-virtual UnloadTextures -- a different call, so the two do not conflict.)
struct cFieldB4View {
    virtual void V0();     // slot 0 (+0x00)  [placeholder -- never called here]
    virtual void Slot1();  // slot 1 (+0x04)  [placeholder -- callee identity TODO]
};

// [inferred] views for the five teardown slots whose destructor runs DIRECTLY -- a plain 5-byte call,
// never a vcall -- onto the image-wide 1-byte ret stub 0x00479030 (rowed DONE as cMenuItem::ShutDown,
// the ICF hub; here it stands for ~cLoadingScreensManager, ~cStoryManager, ~cOverlayTextureManager,
// ~cLegoFontManager and ~cLocalisationStringsManager), plus the two ShutDowns at +0xd4/+0x8c that PC
// also folds onto that same stub. The real classes declare NEITHER those destructors nor those two
// ShutDowns (include/LoadingScreens.h, StoryControl.h, OverlayTextures.h, Font.h, Localisation.h all
// declare none), so they go on a TU-local view instead of editing five spine headers.
// DECLARED-ONLY (no body) is deliberate twice over: an empty "{}" destructor is inlined away and emits
// nothing, while the OG emits a real call at every one of the 7 stub sites (so each site needs a
// 5-byte call to EXIST -- the matcher masks call targets, so the fold itself is not required here);
// and a user-declared destructor is the lever that stops VC6 folding delete's own null-check into the
// caller's guard where the OG keeps two tests (precedent: include/ScriptedEvents.h:170 and the LEVER
// note at src/events2/ScriptedEvents.cpp:591).
struct cDirectShutDownView { void ShutDown(); ~cDirectShutDownView(); };   // both sites: 0x00479030
struct cDirectDtorView { ~cDirectDtorView(); };                             // 0x00479030

// The overlay manager singleton. IT IS AN OBJECT AT 0x00655228, NOT A POINTER -- the OG loads its
// address (`mov ecx,0x00655228` = b9 28 52 65 00 at 0x00408267). 0x00655228 is PAST the 0x00554000
// raw-data end (.bss), so no value may ever be asserted for it and it must stay a symbol reference.
// Declared by VALUE here (same as the owner TU, src/overlay/Overlay.cpp:31) so the call site emits
// that same `mov ecx,offset` shape. Declared-only externs of this symbol also live in
// include/BuilderCommon.h:41, DemoMode.h:40 and MenuItems.h:68 (NOT in Overlay.h, which owns only the
// type -- packet section 7 is wrong on that one detail).
extern cOverlayManager gOverlayMgr;   // 0x00655228

// cGameManager::ShutDownObject()  (OG 0x00407f40, 0x35e = 862 bytes / 284 instructions; PS2 0x2b79d0
// -- LR2.MAP 16810, size 0x4EC with an INCLUSIVE end address; vtable 0x0052f528 slot 7, read off the
// row's ??_G 0x004071d0) -- the game manager's own teardown: free the +0xd8 table, unregister the
// material animators, tear down 19 owned sub-managers in a fixed order, then run the base teardown.
// 25 blocks; the ORDER is itself twin evidence -- the PS2 body has the same 25 in the same order at
// the same offsets (mod the measured +0x18 rule) and shows the SAME two missing null stores.
//
// MUST BE PRESERVED, every one byte-observable on BOTH oracles (packet 12.7):
//   - +0xd8 (the 0x2f0-byte table) and +0xcc (cLegoFontManager) are freed WITHOUT nulling the slot.
//     A correct-looking implementation nulls both; the OG does not, on PC or PS2. Not a bug to fix.
//   - +0x70 and +0xb4 are RAW deletes: operator delete only, no destructor call at all.
//   - +0x90 runs its destructor ONLY -- there is no ShutDown call for that slot.
//   - the 8-entry +0x110 loop counts DOWN in EBX (lea edi,[esi+0x110]; mov ebx,8; add edi,4;
//     dec ebx; jnz) and push ebx / pop ebx hug that loop and nothing else.
//   - EBP is the KNOWN-ZERO sentinel: 41 of 41 cmp instructions compare against EBP, none against
//     memory, and there is no frame pointer and no sub esp. VC6 spends EBP on that only when it is
//     otherwise free, which here follows from ESI (this), EDI (the freed pointer) and EBX (the loop
//     counter) all being live -- a consequence of the shape, not hand-forced.
//   - 9 of 9 add esp,4 sit immediately after a call of operator delete (0x004a41b0) -- the cdecl
//     cleanup pattern, reproduced by writing the frees as operator delete calls.
// All 14 shape-A sites reuse this TU's cFoyerSubObj placeholder-virtual view (slot 7 = ShutDownObject
// at +0x1c, slot 0 = the scalar deleting dtor with push 1), which is the idiom this TU already
// byte-matches in DestroyInGameManagers. Offsets whose class neither oracle names stay fieldNN.
void cGameManager::ShutDownObject()
{
    // 1. +0xd8 -- the 0x2f0-byte table. Clear its header word and its +0x2ec word (PS2 writes the
    //    same two as [t] and t[0xbb]; 0xbb * 4 = 0x2ec), free it, and -- DELIBERATELY -- do not null
    //    the +0xd8 slot.
    cCredits *credits = m_credits;
    if (credits != 0) {
        credits->count = 0;
        credits->activeFlag = 0;
        operator delete(credits);
    }

    // 2. drop the eight material animators (0x0045f6c0, its own row; emitted into Material Animators.cpp)
    UnregisterMaterialAnimators();

    // 3. +0x9bdc cScreenPrinter (identity attested by this TU's DONE FixUpFonts) -- shape A.
    //    NB the slot is 0x9bdc, not PS2's 0x9bc4: measured +0x18 shift for offsets above +0xd8.
    if (m_screenPrint != 0) {
        ((cObject *)m_screenPrint)->objSlot7();
        delete (cObject *)m_screenPrint;
        m_screenPrint = 0;
    }

    // 4. +0xd4 cLoadingScreensManager -- ShutDown(), then delete, then null. On PC BOTH the ShutDown
    //    and the destructor are the 1-byte stub 0x00479030. delete re-tests the slot because the
    //    call above invalidates the cached pointer, which is the second guard the OG has here.
    if (m_loadingScreensMgr != 0) {
        ((cDirectShutDownView *)m_loadingScreensMgr)->ShutDown();
        delete (cDirectShutDownView *)m_loadingScreensMgr;
        m_loadingScreensMgr = 0;
    }

    // 5. the eight +0x110 slots -- delete and null, nothing else (no dtor, no vcall). Counter in EBX.
    sGameManagerPlayerRecord **slot = m_playerRecords;
    int count = 8;
    do {
        if (*slot != 0) {
            operator delete(*slot);
            *slot = 0;
        }
        slot++;
    } while (--count != 0);

    // 6. +0xc8 cDemoManager (attested: InitialiseObject packet section 5) -- shape A.
    if (m_demoMgr != 0) {
        ((cObject *)m_demoMgr)->objSlot7();
        delete (cObject *)m_demoMgr;
        m_demoMgr = 0;
    }

    // 7. +0xb8 cNetworkControl (attested: InitialiseObject packet section 5) -- shape A.
    if (m_networkControl != 0) {
        ((cObject *)m_networkControl)->objSlot7();
        delete (cObject *)m_networkControl;
        m_networkControl = 0;
    }

    // 8. +0xb4 field_b4 -- shape B: ONE vcall at primary slot 1, then a RAW operator delete (no dtor
    //    at all -- the pointer is re-read but NOT re-tested, so there is only the outer guard), null.
    if (m_specialCharMgr != 0) {
        ((cFieldB4View *)m_specialCharMgr)->Slot1();
        operator delete(m_specialCharMgr);
        m_specialCharMgr = 0;
    }

    // 9. +0xb0 field_b0 -- shape A.
    if (m_menuMgr != 0) {
        ((cObject *)m_menuMgr)->objSlot7();
        delete (cObject *)m_menuMgr;
        m_menuMgr = 0;
    }

    // 10. +0xa8 field_a8 -- shape A.
    if (m_secondaryFxMgr != 0) {
        ((cObject *)m_secondaryFxMgr)->objSlot7();
        delete (cObject *)m_secondaryFxMgr;
        m_secondaryFxMgr = 0;
    }

    // 11. +0x98 field_98 -- shape A.
    if (m_npcTextMgr != 0) {
        ((cObject *)m_npcTextMgr)->objSlot7();
        delete (cObject *)m_npcTextMgr;
        m_npcTextMgr = 0;
    }

    // 12. +0x94 field_94 -- shape A.
    if (m_textBoxMgr != 0) {
        ((cObject *)m_textBoxMgr)->objSlot7();
        delete (cObject *)m_textBoxMgr;
        m_textBoxMgr = 0;
    }

    // 13. +0x84 field_84 -- shape A.
    if (m_foyerMgr != 0) {
        ((cObject *)m_foyerMgr)->objSlot7();
        delete (cObject *)m_foyerMgr;
        m_foyerMgr = 0;
    }

    // 14. +0x80 field_80 -- shape A.
    if (m_battleMgr != 0) {
        ((cObject *)m_battleMgr)->objSlot7();
        delete (cObject *)m_battleMgr;
        m_battleMgr = 0;
    }

    // 15. +0xc4 field_c4 -- shape A.
    if (m_reverbAreaMgr != 0) {
        ((cObject *)m_reverbAreaMgr)->objSlot7();
        delete (cObject *)m_reverbAreaMgr;
        m_reverbAreaMgr = 0;
    }

    // 16. +0xc0 field_c0 -- shape A.
    if (m_killSphereSupervisor != 0) {
        ((cObject *)m_killSphereSupervisor)->objSlot7();
        delete (cObject *)m_killSphereSupervisor;
        m_killSphereSupervisor = 0;
    }

    // 17. +0x78 field_78 -- shape A.
    if (m_secondaryMgr != 0) {
        ((cObject *)m_secondaryMgr)->objSlot7();
        delete (cObject *)m_secondaryMgr;
        m_secondaryMgr = 0;
    }

    // 18. +0x8c cStoryManager -- ShutDown() + delete + null, exactly like block 4 (both calls are the
    //     0x00479030 stub on PC; PS2 names them ShutDown__13cStoryManagerFv and __dt__...).
    if (m_storyMgr != 0) {
        ((cDirectShutDownView *)m_storyMgr)->ShutDown();
        delete (cDirectShutDownView *)m_storyMgr;
        m_storyMgr = 0;
    }

    // 19. +0x90 cOverlayTextureManager -- DESTRUCTOR ONLY: no ShutDown call exists for this slot.
    //     One guard only here (delete's own check folds into the caller's, the ScriptedEvents lever).
    if (m_overlayTextureMgr != 0) {
        delete (cDirectDtorView *)m_overlayTextureMgr;
        m_overlayTextureMgr = 0;
    }

    // 20. +0x9c field_9c -- shape A.
    if (m_bodypartMgr != 0) {
        ((cObject *)m_bodypartMgr)->objSlot7();
        delete (cObject *)m_bodypartMgr;
        m_bodypartMgr = 0;
    }

    // 21. +0x70 field_70 -- RAW delete (no dtor at all) + null.
    if (m_pauseController != 0) {
        operator delete(m_pauseController);
        m_pauseController = 0;
    }

    // 22. +0x6c field_6c -- shape A.
    if (m_pauseDetector != 0) {
        ((cObject *)m_pauseDetector)->objSlot7();
        delete (cObject *)m_pauseDetector;
        m_pauseDetector = 0;
    }

    // 23. +0xcc cLegoFontManager -- real ShutDown (0x0042ce80, include/Font.h:40) then delete via the
    //     stub destructor -- and DELIBERATELY no null store on +0xcc (both oracles agree).
    if (m_fontMgr != 0) {
        m_fontMgr->ShutDown();
        delete (cDirectDtorView *)m_fontMgr;
    }

    // 24. +0x74 cLocalisationStringsManager -- unregister it from the overlay manager singleton
    //     (thiscall on &gOverlayMgr, so the callee pops: NO add esp after 0x004b3890), Destroy() its
    //     own buffers, delete it via the stub destructor, null. Every use RE-READS the slot -- the
    //     intervening calls invalidate it -- which is why the OG has three loads and two guards here.
    if (m_localisationMgr != 0) {
        gOverlayMgr.UnregisterLocalisationManager(m_localisationMgr);
        m_localisationMgr->Destroy();
        delete (cDirectDtorView *)m_localisationMgr;
        m_localisationMgr = 0;
    }

    // 25. base teardown -- cObject::ShutDownObject() 0x004a2fe0 (this stays in ESI: mov ecx,esi).
    cObject::ShutDownObject();
}

// cGameManager::~cGameManager()  (OG 0x00407240, 0x0b bytes) — restore the vtable (0x0052f528) @+0 then
// tail-call (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps it out-of-line so the ??_G thunk
// emits a real masked-reloc CALL.
extern int cGameManager_vt;                     // 0x0052f528
#pragma auto_inline(off)
void cGameManager::RealDtor()
{
    *(int**)this = &cGameManager_vt;
    ((cObject *)this)->RealDtor();   // cObject::~ 0x004a2ed0 (real base destructor)
}
#pragma auto_inline(on)

// cGameManager::~cGameManager() [scalar deleting destructor]  (??_G, OG 0x004071d0, 0x1e bytes)
// MSVC compiler thunk for the heap-`delete`d polymorphic cGameManager: run the real dtor (0x00407240,
// declared-only RealDtor -> masked reloc, ecx=this not reloaded), then free via operator delete when the
// hidden deleting flag (bit0) is set. /O2. See docs/ai/kickoff-scalar-deleting-dtor-mining.md.
void* cGameManager::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1)
        operator delete(this);
    return this;
}

// cGameManager::SetHumanInputRecorded(cLegoRacer*, int)  (OG 0x0040a150, 0x20 bytes)
// Set the "input recorded" flag @+0x170 on the player-controller object for `racer`'s slot (the slot
// index lives at racer+0x58; ignored when >= 8).
void cGameManager::SetHumanInputRecorded(cLegoRacer *racer, int recorded)
{
    int slot = racer->m_playerSlot;
    if (slot < 8)
        m_controllers[slot]->deviceId = recorded;   // TODO naming: ControlGeneric.h calls +0x170 deviceId
}

// cGameManager::StopMusic()  (OG 0x0040a3b0, 0x11 bytes)
// Tail-call the sound interface's Stop method (vtable +0x60) on the singleton.
void cGameManager::StopMusic()
{
    cSoundInterface::GetSoundSystem(1)->Stop();
}

// cGameManager::AssignController(cLegoRacer*)  (OG 0x00409fc0, 0x1f bytes; PS2 0x2bb2a0) -- give the
// racer's player slot a controller (no-op when the slot index @racer+0x58 is >= 8).
void cGameManager::AssignController(cLegoRacer *racer)
{
    int slot = racer->m_playerSlot;
    if (slot < 8)
        g_controlInterface->ReassignController(this, racer, slot, 0);
}

// cGameManager::UnassignController(cLegoRacer*)  (OG 0x00409fe0, 0x1f bytes; PS2 0x2bb2e0) -- mirror of
// AssignController with swapped object args and c/d.
void cGameManager::UnassignController(cLegoRacer *racer)
{
    int slot = racer->m_playerSlot;
    if (slot < 8)
        g_controlInterface->ReassignController(racer, this, 0, slot);
}

// cGameManager::DestroyEverPresentThings(int)  (OG 0x0040a1d0, 0x51 bytes; PS2 0x2bb500) -- tear down
// the always-loaded sub-systems (menu/text-box/sounds/special-char/fonts).
void cGameManager::DestroyEverPresentThings(int keep)
{
    m_menuMgr->ModeShutDown(keep == 0);
    gTheGameManager.m_overlayTextureMgr->RemoveTextBoxTextures();
    ((cSecondaryManagerView *)m_secondaryMgr)->RemoveSounds();   // view: defined under that name in Secondaries.cpp
    m_specialCharMgr->UnloadTextures();
    m_fontMgr->DestroyFonts(keep != 0);
}

// cGameManager::FixUpFonts()  (OG 0x0040a230, 0x1b bytes; PS2 0x2bb570) -- re-fix the menu + screen-print
// fonts (PC cScreenPrint sub-object @+0x9bdc).
void cGameManager::FixUpFonts()
{
    m_menuMgr->FixUpFonts();
    m_screenPrint->FixUpFonts();
}

// cGameManager::LoadEverPresentThings(int)  (OG 0x0040a170, 0x59 bytes; PS2 0x2bb470) -- (re)load the
// always-loaded sub-systems (fonts/special-char/sounds/text-box/menu).
void cGameManager::LoadEverPresentThings(int keep)
{
    m_fontMgr->LoadFonts(keep != 0);
    FixUpFonts();
    m_specialCharMgr->LoadTextures();
    ((cSecondaryManagerView *)m_secondaryMgr)->LoadSounds(keep);   // view: see DestroyEverPresentThings
    gTheGameManager.m_overlayTextureMgr->LoadTextBoxTextures();
    m_menuMgr->ModeInitialise(keep == 0);
}

// cGameManager::ResetCameraViewports()  (OG 0x00409440, 0x103 bytes, BARE `ret` at 0x00409542 then
// THIRTEEN `90`; PS2 ResetCameraViewports__12cGameManagerFv) -- lay the 3 viewport cameras @+0xe4..+0xec
// out for the current split-screen mode.
//
// **THE GUARD IS A SWITCH, NOT AN if/else CHAIN.** The OG spells it `mov eax,[gpRaceData+0x1c]` /
// `sub eax,0` / `jz` / `dec eax` / `jz` / `dec eax` / `jnz <ret>` -- the small-switch dispatch shape, with
// K (the lowest case label) = 0, which is why the first subtract is `sub eax,0` rather than a bare `dec`.
//
// **EACH cRect IS A BY-VALUE STRUCT ARGUMENT, NOT A NAMED LOCAL.** `sub esp,0x10` / `mov reg,esp` / four
// dword stores through that register / `call` is MSVC building the 16-byte argument in place, and
// cCamera::SetDimensions(cRect) taking it by value is what pins the field order to {x, y, w, h}.
//
// **THE SCREEN SIZE IS RE-READ FOR THE SHARED TAIL.** The OG reloads g_screenSize at 0x004094e7 rather
// than keeping the split arm's w/h live, so the tail reads the global again rather than reusing locals.
void cGameManager::ResetCameraViewports()
{
    cCamera **p = m_cameras;
    switch (RaceData()->m_viewportLayout) {
    case 0:
        p[0]->SetDimensions(cRect(0, 0, g_screenSize->w, g_screenSize->h));
        return;
    case 1: {
        int w = g_screenSize->w;
        int h = (unsigned int)g_screenSize->h >> 1;
        p[0]->SetDimensions(cRect(0, 0, w, h));
        p[1]->SetDimensions(cRect(0, h, w, h));
        break;
    }
    case 2: {
        int w = (unsigned int)g_screenSize->w >> 1;
        int h = g_screenSize->h;
        p[0]->SetDimensions(cRect(0, 0, w, h));
        p[1]->SetDimensions(cRect(w, 0, w, h));
        break;
    }
    default:
        return;
    }
    p[2]->SetDimensions(cRect(0, 0, g_screenSize->w, g_screenSize->h));
}

// ---------------------------------------------------------------------------------------------
// PlayBootVideos scaffolding.
#include "FileName.h"                 // sFileName -- PlayVideo takes one by CONST REFERENCE
#include "GameLoopTimeController.h"   // the function-local static below

extern "C" int __cdecl sprintf(char *buf, const char *fmt, ...);   // 0x00519f9f (CRT)

// 0x00553888 -- a RUNTIME-FILLED .data name buffer, not an .rdata literal; src/brick/BrickBuilder.cpp
// already names it. It is the path PREFIX the movie names are appended to.
extern char g_brickDirName553888[];

// 0x0040a600 -- reads the install path out of the registry (HKEY_LOCAL_MACHINE 0x80000002, subkey
// @0x0053e474, KEY_ALL_ACCESS, and the second argument selects between two value-name strings
// @0x0053e49c / @0x0053e4a8). **UNATTESTED: LR2.MAP names nothing at this address, so it keeps an
// ADDRESS-BASED placeholder rather than an invented name.** __stdcall is not a guess -- the caller
// pushes two arguments and never cleans them (its only `add esp,4` belongs to GetSoundSystem).
void __stdcall Fn40a600(const char **paths, int which);

// 0x0049a390 -- ORACLE-ATTESTED. LR2.MAP 704-710 ("PS2 Play Movie.c") gives
// `GetVideoPlayer__15cVideoInterfaceFv`, the local static object `VideoInterface$1644`, and the player
// methods `PlayVideo__18cPS2VideoInterfaceFRC9sFileNamei`, `IsVideoPlaying`, `StopVideo`.
// The PC body is a Meyers singleton: guard bit 0 of 0x00578620, a one-time vptr store of 0x0053496c
// into the object at 0x00578624, an atexit thunk at 0x0049a3d0 (a bare `ret` -- a trivial dtor), then
// `mov eax,0x578624`. **PlayVideo's `const sFileName &` is what makes the 0x80-byte stack buffer an
// sFileName rather than a raw char array.** Declared-only, .cpp-local, so no header moves (34x/34z/35f).
struct cVideoInterface {
    virtual void PlayVideo(const sFileName &name, int notFirst);   // slot 0 (vtable +0x00)
    static cVideoInterface *GetVideoPlayer();                      // 0x0049a390
};

// The sound system's first four slots. include/SoundInterface.h already models this object, but only
// from slot 7 up, and slot 2's RESULT IS TESTED here -- so this is a .cpp-local view rather than a
// retype of a header six directories wide (34q/34x/34z/35f). Positional names, as the header uses.
struct cGCSoundSlots {
    virtual void vp00();
    virtual void vp01();          // slot 1 (+0x04)
    virtual int  vp02();          // slot 2 (+0x08) -- status; the OG branches on the return
    virtual void vp03();          // slot 3 (+0x0c)
};

// cGameManager::PlayBootVideos()  (OG 0x0040a440, 0xf5 bytes, BARE `ret` at 0x0040a534 then ELEVEN
// `90`; PS2 PlayBootVideos__12cGameManagerFv @0x002BB950) -- play the three boot splash movies.
//
// **THE THREE STRINGS WERE READ FROM THE BYTES** at 0x0053e8ec / 0x0053e8cc / 0x0053e8ac, and the
// format at 0x0053e8a4 is literally "%s%s". Playback order is LEGO, then ATD (Attention to Detail, the
// developer), then LR2. **THE STORE ORDER INTO THE ARRAY IS THE REVERSE OF THE WALK ORDER** -- the OG
// fills [1],[2],[3] and only then [0], which is why the prefix assignment comes last.
//
// **THE TAIL IS THE FUNCTION-LOCAL-STATIC CONSTRUCT, IDENTICAL TO BonusGamesCommon.cpp's:** guard bit 0
// of 0x006ff500 gates the ctor + atexit(0x004038d0) on the object at 0x006ff520, then the same object is
// reset UNGUARDED. The ctor(int) aliases ResetTimer at 0x004a3810 by an ICF fold, so both statements
// compile to one call target -- the CONSTRUCT is what is matched, not the reloc.
void cGameManager::PlayBootVideos()
{
    const char *paths[4];

    m_bootVideosPlayed = 1;
    paths[1] = "Game Data\\Movies\\LEGO splash.mpg";
    paths[2] = "Game Data\\Movies\\ATD splash.mpg";
    paths[3] = "Game Data\\Movies\\LR2 splash.mpg";
    paths[0] = g_brickDirName553888;
    Fn40a600(paths, 0);

    cGCSoundSlots *snd = (cGCSoundSlots *)cSoundInterface::GetSoundSystem(1);
    if (snd->vp02() == 0)
        snd->vp01();

    cVideoInterface *player = cVideoInterface::GetVideoPlayer();
    sFileName path;
    int i;
    for (i = 0; i < 3; i++) {
        sprintf(path.name, "%s%s", paths[0], paths[i + 1]);
        player->PlayVideo(path, i != 0);
    }

    static cGameLoopTimeController s_timer(0);
    s_timer.ResetTimer(0);

    snd->vp03();
}

// cGameManager::SetCamerasActive()  (OG 0x004095b0, 0x21 bytes; PS2 0x2ba3f0) -- activate each of the
// 3 viewport cameras @+0xe4..+0xec that is present.
void cGameManager::SetCamerasActive()
{
    cCamera **p = m_cameras;
    int i = 3;
    do {
        if (*p != 0)
            (*p)->SetCameraActive();
        p++;
        i--;
    } while (i != 0);
}

// cGameManager::ResetInGameManagers()  (OG 0x004091a0, 0x34 bytes; PS2 0x2b92f0) -- reset the two
// in-game managers @+0xac/+0xa4 (vtable slot 4) then reset the flame-trails effect @(+0xa4)->+0x88.
void cGameManager::ResetInGameManagers()
{
    // vtable slot 4 is cObject's InitialiseObject slot: re-initialising IS the reset.
    cObject *m1 = (cObject *)m_weaponsMgr;
    if (m1 != 0)
        m1->objSlot4();
    cEffectsManager *m2 = m_effectsMgr;
    if (m2 != 0)
        m2->InitialiseObject();
    ((cEffectFlameTrails *)m_effectsMgr->flameTrails)->Reset();
}

// cGameManager::ReinitialiseObjectsAndManagers()  (OG 0x004086e0, 0x30; PS2 0x2b8520) -- re-init every game
// object, reset the in-game managers, then reseed the RNG singleton from its saved seed and re-arm it.
void cGameManager::ReinitialiseObjectsAndManagers()
{
    cObjectList::GetpObjList()->ReInitialiseAllObjects();
    ResetInGameManagers();
    sRngReseedView *rw = (sRngReseedView *)cRandomWrapper::GetRandomWrapper();
    rw->f10 = rw->f40;
    rw->f30 = rw->f44;
    rw->f48 = 1;
}

// cGameManager::DestroyCameras()  (OG 0x00409550, 0x5f bytes; PS2 0x2ba330) -- tear down each of the 3
// cameras @+0xec..+0xe4: stop its sounds (if the +0x34c flag is set), ShutDown, delete, null the slot.
// REIMPLEMENTED FLOOR (CF 94.1%, all 5 backends): the OG emits a REDUNDANT delete-null-check
// `test esi,esi; jz; call [eax]` (the scalar-deleting-dtor guard) even though `cam` is provably non-null
// inside `if(cam!=0)`. The intervening virtual ShutDown() call makes MSVC6's OG build re-emit the guard;
// every vendored backend elides it. Documented genuine "delete-null-check elision" floor. Not blessed.
void cGameManager::DestroyCameras()
{
    cCameraObj **p = (cCameraObj **)((char *)this + 0xec);
    int i = 3;
    do {
        cCameraObj *cam = *p;
        if (cam != 0) {
            if (*(int *)((char *)cam + 0x34c) != 0) {
                cSoundSystem2 *ss = (cSoundSystem2 *)cSoundInterface::GetSoundSystem(1);
                ss->StopSoundsForObject(*p);
                *(int *)((char *)cam + 0x34c) = 0;
            }
            cam->ShutDown();
            delete cam;
            *p = 0;
        }
        p--;
        i--;
    } while (i != 0);
}

#include "LoadingScreens.h"       // cLoadingScreensManager: SetLoadingProgress / Update / End
#include "ActorFactory.h"         // operator_new_4a4190
#include "Hud.h"                  // cHUDManager (ctor 0x00432e40, size 0x3f4)
#include "LegoRacer.h"            // cLegoRacer::CreateARacer (static)
#include "ScriptTriggerManager.h" // cTriggerManager::Instance
#include "MemorySystem.h"         // cMemorySystem::GetMemorySys / ReadAllMemory
#include "Secondaries.h"          // cSecondaryManager::RequestExitGame
#include "Renderer.h"             // gpRenderer @0x00549dfc

// The loading-screen singleton End() is called on. NOTE it is a DIFFERENT object from the one this
// manager drives for progress: SetLoadingProgress/Update take `this->+0xd4`, but End takes this global.
// Not declared anywhere else in the tree; address-named.
// g_loadingScreens5544cc: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

extern char s_foyerLayer[];       // 0x0053e7d4 "Foyer"
extern char s_exploreLayer[];     // 0x0053e7dc "Explore"
extern char s_hudManagerName[];   // 0x0053e7c8 "HUD Manager"
extern char s_hudManagerFile[];   // 0x00553888

// sInitHUDManager -- the descriptor cHUDManager's ctor takes. NESTED, not flat, and the OG proves it:
// it builds one local, copies only the 0x34 NAMES BLOCK into a second (`rep movsd ecx=0xd` starting at
// +0x04, SKIPPING f00), and writes a `2` to a DIFFERENT field of each (+0x00 on the source, +0x38 on the
// copy). ONE rep-movsd means ONE struct assignment; three separate member copies would emit three.
struct sHUDNames      { String24 name; int f1c; String24 file; };   // 0x34
struct sInitHUDManager { int f00; sHUDNames names; int f38; };      // 0x3c

// 0x00475b80 SwitchFireWorks -- declared .cpp-LOCALLY in src/firework/FireWorks.cpp, so this TU needs its
// own cast-only view. Receiver is (*(this+0xa4))->+0x80.
struct cGCFireWorks { void SwitchFireWorks(int enable); };          // 0x00475b80

// The cHUDManager ctor as a TU-LOCAL view: include/Hud.h records the signature
// `cHUDManager(sInitHUDManager*)` only in a COMMENT (0x00432e40), and adding a real declaration there
// would be a shared-spine change requiring a re-gate of every Hud.h consumer for no codegen benefit.
// The descriptor is passed BY POINTER (`lea ecx,[esp+0x58] / push ecx`).
struct cGCHudMgr { cGCHudMgr(sInitHUDManager *init); };   // 0x00432e40

// Placement new, declared locally (include/CollisionSystem.h carries the same inline, but pulling that
// header in here would also redeclare `operator new(unsigned int)` and collide with ActorFactory.h's
// operator_new_4a4190, which is the form this TU already uses).
inline void *operator new(unsigned int, void *p) { return p; }

// The cHUDManager init vcall (slot 4, vtable +0x10) run on the freshly constructed manager.
struct cGCHudInit { virtual void h0(); virtual void h1(); virtual void h2(); virtual void h3();
                    virtual void Slot4(); };

// The sound singleton's slot 14 (+0x38), kicked once the foyer is up. Cast-only positional view.
struct cGCSoundSys {
    virtual void s00(); virtual void s01(); virtual void s02(); virtual void s03(); virtual void s04();
    virtual void s05(); virtual void s06(); virtual void s07(); virtual void s08(); virtual void s09();
    virtual void s10(); virtual void s11(); virtual void s12(); virtual void s13();
    virtual void Slot14();                                          // +0x38 [INFERRED, positional]
};

// The two renderer slots this loader vcalls: slot 2 (+0x08) gates RequestExitGame, slot 97 (+0x184)
// returns the value cached into gpGameData+0x218. Cast-only positional view -- the names are deliberately
// positional because nothing attests their semantics, and Renderer.h's cTexResetable models +0x08 as an
// ARG-LESS Reset(), which is a different signature from the one used here.
struct cGCRendererView {
    virtual void r00(); virtual void r01();
    virtual int  Slot2(int mode);                                   // +0x08 [INFERRED, positional]
    virtual void r03(); virtual void r04(); virtual void r05(); virtual void r06(); virtual void r07();
    virtual void r08(); virtual void r09(); virtual void r10(); virtual void r11(); virtual void r12();
    virtual void r13(); virtual void r14(); virtual void r15(); virtual void r16(); virtual void r17();
    virtual void r18(); virtual void r19(); virtual void r20(); virtual void r21(); virtual void r22();
    virtual void r23(); virtual void r24(); virtual void r25(); virtual void r26(); virtual void r27();
    virtual void r28(); virtual void r29(); virtual void r30(); virtual void r31(); virtual void r32();
    virtual void r33(); virtual void r34(); virtual void r35(); virtual void r36(); virtual void r37();
    virtual void r38(); virtual void r39(); virtual void r40(); virtual void r41(); virtual void r42();
    virtual void r43(); virtual void r44(); virtual void r45(); virtual void r46(); virtual void r47();
    virtual void r48(); virtual void r49(); virtual void r50(); virtual void r51(); virtual void r52();
    virtual void r53(); virtual void r54(); virtual void r55(); virtual void r56(); virtual void r57();
    virtual void r58(); virtual void r59(); virtual void r60(); virtual void r61(); virtual void r62();
    virtual void r63(); virtual void r64(); virtual void r65(); virtual void r66(); virtual void r67();
    virtual void r68(); virtual void r69(); virtual void r70(); virtual void r71(); virtual void r72();
    virtual void r73(); virtual void r74(); virtual void r75(); virtual void r76(); virtual void r77();
    virtual void r78(); virtual void r79(); virtual void r80(); virtual void r81(); virtual void r82();
    virtual void r83(); virtual void r84(); virtual void r85(); virtual void r86(); virtual void r87();
    virtual void r88(); virtual void r89(); virtual void r90(); virtual void r91(); virtual void r92();
    virtual void r93(); virtual void r94(); virtual void r95(); virtual void r96();
    virtual int  Slot97();                                          // +0x184 [INFERRED, positional]
};

// cGameManager::LoadFoyer()  (OG 0x004095e0, 0x296 bytes; PS2 0x2ba450) -- load the foyer world end to end,
// posting loading-screen progress between each stage.
//
// TWO RECEIVER FACTS THAT ONLY THE LISTING SHOWS (Ghidra's decompile drops ECX): the progress pair
// SetLoadingProgress/Update runs on `this->+0xd4`, but End() runs on the SEPARATE singleton at 0x005544cc;
// and SwitchFireWorks' receiver is `(*(this+0xa4))->+0x80`, not the story manager that supplies its arg.
//
// BRANCH-ARM ORDER, checked against the OG before compiling: the layer-mask `jz` jumps to the "Foyer"
// case, so the FALL-THROUGH is the NON-ZERO ("Explore") arm and the source tests non-zero first.
void cGameManager::LoadFoyer()
{
    // The OG selects the layer NAME BY BRANCH and shares ONE ctor call site (test / jz else /
    // push imm / jmp end / else push imm / end: call). A hoisted `char *layer` variable makes
    // MSVC emit `mov eax,imm` in both arms plus one push instead -- measured shape diff. The
    // ternary inside the argument is the spelling that reproduces the branch-selected push.
    ((cLegoWorld *)*(void **)((char *)this + 0xdc))->LoadLayerMask(
        String24(*(int *)(*(char **)((char *)this + 0x84) + 0xe8) ? s_exploreLayer : s_foyerLayer), 1);

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.25f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);
    ((cLegoWorld *)*(void **)((char *)this + 0xdc))->InitialiseGameObjects(0.25f, 0.8f);

    sInitHUDManager init;
    init.f00 = 2;
    init.names.name = String24(s_hudManagerName);
    init.names.file = String24(s_hudManagerFile);
    sInitHUDManager arg;
    arg.names = init.names;
    arg.f38 = 2;
    void *mem = operator_new_4a4190(0x3f4);
    cGCHudMgr *hud = mem ? new (mem) cGCHudMgr(&arg) : 0;
    *(void **)((char *)this + 0x88) = hud;
    ((cGCHudInit *)hud)->Slot4();
    *(int *)((char *)*(void **)((char *)this + 0x88) + 8) |= 0x400000;

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.9f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);

    gpRaceData->m_players[0].m_viewport = 0;
    *(void **)&gpRaceData->m_racers[0] = cLegoRacer::CreateARacer(0);
    *(void **)(*(char **)((char *)this + 0x84) + 0x64) = (void *)gpRaceData->m_racers[0];

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.95f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);
    CachePlayerExpressions(1);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.97f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);

    if (*(int *)(*(char **)((char *)this + 0x84) + 0xe8) == 0)
        ((cFoyerManager *)*(void **)((char *)this + 0x84))
            ->LoadJumpPointScripts(*(int *)((char *)this + 0xe0));

    cTriggerManager *trig = cTriggerManager::Instance();
    trig->m_storyMode = 1;
    trig->m_racer = gpRaceData->m_racers[0];

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.99f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);

    ((cGCFireWorks *)*(void **)(*(char **)((char *)this + 0xa4) + 0x80))
        ->SwitchFireWorks(((cStoryManager *)*(void **)((char *)this + 0x8c))->ShouldFireworksBeOn());

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(1.0f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);
    gTheGameManager.m_loadingScreensMgr->End();

    if (((cGCRendererView *)gpRenderer)->Slot2(2) == 0)
        cSecondaryManager::RequestExitGame();

    ResetCameraViewports();
    *(int *)((char *)gpGameData + 0x218) = ((cGCRendererView *)gpRenderer)->Slot97();
    ((cGCSoundSys *)cSoundInterface::GetSoundSystem(1))->Slot14();
    cMemorySystem::GetMemorySys()->ReadAllMemory();
}

// --- views the LoadTrack body below needs. Derived from the 0x00409950 listing alone; nothing here
// is quoted from another compiland's model, and no offset below is unattested by THIS body. ---------
#include "Object.h"                 // sInitCObject (ctl +0x00 / name +0x04 / owner +0x1c) + cObject

extern char s_raceManagerName[];     // 0x0053e84c "Race Manager"
extern char s_aiSupervisorBonus[];   // 0x0053e814 "AI Supervisor Bonus"
extern char s_aiSupervisorFmt[];     // 0x0053e7fc "AI Supervisor Track %d"
extern char s_cpSupervisorFmt[];     // 0x0053e7e4 "CP Supervisor Track %d"

struct cLayerMask;   // pointer-only 3rd parameter of the named-object lookup below
extern cObject *EnsureGetcObject(const String24 &name, int mode, cLayerMask *layer);   // 0x004a37f0

// The cRaceManager the loader builds into +0x7c. Two thiscall entries on one object: the ctor
// (0x0040b9c0, ret 4) and the deferred-sound kick (0x0040eb40, a tail-jump into 0x0040f7e0). The kick
// is NOT the 0x0040eb50 unload DestroyTrack calls -- two different entries, both on this object.
// LR2.MAP attests both names: __ct__12cRaceManagerFP16sInitRaceManager (MAP 16747) and
// LoadSoundsThatNeedLoadingLastCosOfThePoxyPCSoundEngineGrrrrrrr__12cRaceManagerFv (MAP 16767).
struct sInitRaceManager {
    // Shape view, pinned ONLY by the widths this body moves. With the String24 ctor 0x004a2130
    // correctly read as `ret 4` (callee pops its one argument), the esp displacements in this block
    // normalise to ONE scratch descriptor at a single base: the 2 tag lands at base+0x00, the first
    // 6-dword `rep movsd` at base+0x04, the second at base+0x1C, and the following
    // `rep movsd ecx=0Dh` copies base->base -- 13 dwords = 0x34 -- with NO offset on either side.
    // So the descriptor is 0x34 exactly, is copied WHOLE as a POD, and its three fields sit at
    // +0x00 / +0x04 / +0x1C: byte-for-byte the same shape as sInitCObject above.
    //
    // The two string fields are declared as RAW 24-BYTE FIELDS, not String24 objects, on purpose:
    // this body performs NO construction there (no call to the String24 default ctor 0x004a2170
    // anywhere in the block -- it only copy-assigns 6 dwords in), and declaring class-typed members
    // makes every `sInitRaceManager` local emit two default-ctor calls the OG does not make. The
    // fields are written through a String24 cast, which reproduces the 6-dword `rep movsd` exactly.
    int  ctl;          // +0x00  this body writes 2
    char name[0x18];   // +0x04  24-byte String24 image
    char owner[0x18];  // +0x1C  ditto; 0x00553888, the shared runtime-filled owner buffer
};                                // 0x34 = the 13 dwords the body copies
struct cGCRaceMgr {
    cGCRaceMgr(sInitRaceManager *init);                       // 0x0040b9c0 (ret 4)
    void LoadSoundsThatNeedLoadingLastCosOfThePoxyPCSoundEngineGrrrrrrr();   // 0x0040eb40
};

// cHUDManager's descriptor AS THIS BODY BUILDS IT: it is sInitCObject plus one trailing int. The
// 13-dword copy starts at the destination's +0x00 (a base subobject) and the int lands at +0x34, so
// derivation -- not a flat struct -- is the spelling that reproduces the instruction stream. See
// include/LapTimer.h for the same sInitCObject-derived family pattern.
// TODO(CONFLICT, NOT MINE TO FIX): the sInitHUDManager modelled above for LoadFoyer puts its second
// String24 at +0x20 (a 4-byte gap after the name) and copies from +0x04. THIS body puts the second
// String24 at +0x1c (no gap, exactly sInitCObject's layout) and copies from +0x00. Both bodies call
// the SAME ctor 0x00432e40, so one of the two models is wrong; the LoadFoyer row has no golden and is
// NOT byte-verified, so it is the suspect. Left alone deliberately: changing sInitHUDManager moves
// LoadFoyer's codegen, which is outside this row. Closing measurement: re-derive LoadFoyer's
// descriptor offsets from its own listing.
struct sTrackInitHUD : sInitCObject {
    int f34;   // +0x34  0, or 1 when the mode field (+0x58) is 6
    sTrackInitHUD(const sInitCObject &base) : sInitCObject(base), f34(0) {}
};
struct cGCTrackHudMgr { cGCTrackHudMgr(sTrackInitHUD *init); };   // 0x00432e40 (ret 4)

// 0x00494a50 cNetworkControl::LoadingComplete (MAP 17963) -- declared .cpp-locally behind
// include/NetworkControl.h, which this TU does not pull in; cast-only view, same as cGCFireWorks above.
struct cGCNetworkCtrl { void LoadingComplete(); };

// cGameManager::LoadTrack()  (OG 0x00409950, 0x4FA = 1274 bytes; PS2 0x002ba910) -- bring the race up:
// reseed the RNG, build the race manager (+0x7c) when the mode is a track, load the Static and the
// per-mode layer masks, initialise the game objects, build the HUD manager (+0x88), hook the AI and
// checkpoint supervisors into the race manager, spawn any missing racers, then wire triggers,
// fireworks and the network loader and kick the sound/memory systems.
//
// EXTENT: LR2.MAP:16831 claims 0x770 (the PS2 size). PC measures 0x4FA -- one `ret` at 0x00409e49, six
// 90 pads, and a fresh __thiscall prologue at the 16-aligned 0x00409e50. PC WINS; the conflict is
// recorded, not fixed toward the PS2. Evidence packet:
// docs/evidence/gamecontrol/evidence-00409950-LoadTrack-2026-10-20-liebig-ix.md
//
// WHAT THE LISTING SAYS AND A DECOMPILE HIDES:
//   * ZERO FPU instructions in the whole body -- every progress value is an inline `push imm32`, so the
//     floats below are source literals (each round-trips to its exact 32-bit pattern), not results.
//   * ZERO IAT references, so nothing here is forced through a thunk.
//   * The mode field (+0x58) is an INT compared against 4 / 5 / 6 -- it is NOT the second vtable the
//     card warns about for other classes (this body never uses it as a base register for a vptr fetch).
//   * The checkpoint-supervisor store at [race+0x64] is UNGUARDED -- no null test on the race manager,
//     unlike the AI-supervisor store at +0x68 two statements earlier, which IS guarded.
void cGameManager::LoadTrack()
{
    sRngReseedView *rw = (sRngReseedView *)cRandomWrapper::GetRandomWrapper();
    rw->f40 = rw->f10;
    rw->f44 = rw->f30;
    rw->f48 = 0;

    if (*(int *)((char *)this + 0x58) == 4) {
        // Construction order is OWNER-then-NAME while the STORE order is NAME-then-OWNER; the OG keeps
        // the first ctor's returned pointer live across the second call (it parks it in ebp, which is
        // why the prologue saves four callee-saved registers). This spelling keeps the 0x34 descriptor
        // copy at exactly 13 dwords. Residue TODO: MSVC6 does not re-derive the OG's ebp allocation
        // from any source shape tried here, so ours pushes three callee-saved registers, not four.
        sInitRaceManager rmInit;
        rmInit.ctl = 2;
        *(String24 *)&rmInit.name = String24(s_raceManagerName);
        *(String24 *)&rmInit.owner = String24(s_hudManagerFile);
        sInitRaceManager arg = rmInit;   // the 13-dword `rep movsd`
        void *mem = operator_new_4a4190(0x7c);
        cGCRaceMgr *race = mem ? new (mem) cGCRaceMgr(&arg) : 0;
        *(void **)((char *)this + 0x7c) = race;
        *(int *)((char *)race + 8) |= 0x400000;
        ((cGCHudInit *)*(void **)((char *)this + 0x7c))->Slot4();   // cRaceManager vtable slot 4 (0x0040ba40)
    }

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.23f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);
    ((cLegoWorld *)*(void **)((char *)this + 0xdc))->LoadLayerMask(String24(s_Static), 1);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.24f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);

    // The layer NAME is sprintf'd per mode, and a mode outside 4/5/6 leaves the buffer untouched --
    // the OG really does hand String24 an uninitialised buffer in that case, so no default is written.
    char buf[20];
    if (*(int *)((char *)this + 0x58) == 4)
        sprintf(buf, s_TrackFmt, gpRaceData->m_track);
    else if (*(int *)((char *)this + 0x58) == 5)
        sprintf(buf, s_Battle);
    else if (*(int *)((char *)this + 0x58) == 6)
        sprintf(buf, s_Bonus);
    ((cLegoWorld *)*(void **)((char *)this + 0xdc))->LoadLayerMask(String24(buf), 0);

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.25f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);
    ((cLegoWorld *)*(void **)((char *)this + 0xdc))->InitialiseGameObjects(0.25f, 0.85f);

    sInitCObject hudInit(2, String24(s_hudManagerName), String24(s_hudManagerFile));
    sTrackInitHUD hudArg(hudInit);
    if (*(int *)((char *)this + 0x58) == 6)
        hudArg.f34 = 1;
    void *hudMem = operator_new_4a4190(0x3f4);
    cGCTrackHudMgr *hud = hudMem ? new (hudMem) cGCTrackHudMgr(&hudArg) : 0;
    *(void **)((char *)this + 0x88) = hud;
    ((cGCHudInit *)hud)->Slot4();                                        // cHUDManager vtable slot 4 (0x00432ec0)
    *(int *)((char *)*(void **)((char *)this + 0x88) + 8) |= 0x400000;

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.9f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);

    if (*(int *)((char *)this + 0x58) != 5) {
        // The AI supervisor is looked up under the BONUS name and only re-named for a track; the
        // buffer is the String24 itself, so the sprintf overwrites what the ctor just wrote.
        String24 aiName(s_aiSupervisorBonus);
        if (*(int *)((char *)this + 0x58) == 4)
            sprintf((char *)&aiName, s_aiSupervisorFmt, gpRaceData->m_track);
        cObject *ai = EnsureGetcObject(aiName, 1, 0);
        if (*(void **)((char *)this + 0x7c) != 0)
            *(void **)(*(char **)((char *)this + 0x7c) + 0x68) = ai;
    }

    if (*(int *)((char *)this + 0x58) == 4) {
        String24 cpName;
        sprintf((char *)&cpName, s_cpSupervisorFmt, gpRaceData->m_track);
        cObject *cp = EnsureGetcObject(cpName, 1, 0);
        *(void **)(*(char **)((char *)this + 0x7c) + 0x64) = cp;
        *(int *)((char *)cp + 0x60) = gpRaceData->m_numLaps;
        *(int *)((char *)cp + 0x64) = (gpRaceData->m_gameMode == 5);

        if (gpRaceData->m_gameMode == 6) {
            gTheGameManager.m_storyMgr->SetStoryRaceDifficulty();
        } else {
            // Three SEPARATE assignments, not one ternary chain: a `?:` over float literals makes
            // MSVC6 materialise the values in the constant pool and store them with fld/fstp, while
            // the OG stores each one as an inline immediate (`mov dword ptr [reg+20h],imm32`). The
            // if / else-if / else shape also puts 0.7 on the fall-through exactly where the OG has it.
            int w = gpRaceData->m_world;
            if (w == 0)
                gpRaceData->m_difficulty = 0.35f;
            else if (w == 2)
                gpRaceData->m_difficulty = 0.5f;
            else
                gpRaceData->m_difficulty = 0.7f;
        }
    }

    // Racer slots: the pointer array is at +0x28 (stride 4) and the record array at +0x58 (stride
    // 0x344); a record flag of 1 adopts the running spawn counter, anything else poisons the slot
    // with -1. TODO(packet T5): the record stride is attested by this loop alone.
    int nSpawned = 0;
    for (int i = 0; i < gpRaceData->m_numRacers; i++) {
        if (*(void **)&gpRaceData->m_racers[i] == 0) {
            if (gpRaceData->m_players[i].m_control == 1)
                gpRaceData->m_players[i].m_viewport = nSpawned++;
            else
                gpRaceData->m_players[i].m_viewport = -1;
            *(void **)&gpRaceData->m_racers[i] = cLegoRacer::CreateARacer(i);
        }
    }

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.95f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);
    CachePlayerExpressions(1);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(0.98f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);

    cTriggerManager *trig = cTriggerManager::Instance();
    if (gpRaceData->m_storyActive != 0) {
        trig->m_storyMode = 1;
        trig->m_racer = gpRaceData->m_racers[0];
    } else {
        trig->m_storyMode = 0;
    }

    // The receiver is loaded BEFORE the argument is computed (the OG reads [(this+0xa4)+0x80] into a
    // callee-saved register, THEN calls ShouldFireworksBeOn, then moves it back into ecx) -- a hoisted
    // local is the spelling that keeps that order; the inline cast form evaluates the argument first.
    cGCFireWorks *fw = (cGCFireWorks *)*(void **)(*(char **)((char *)this + 0xa4) + 0x80);
    fw->SwitchFireWorks(((cStoryManager *)*(void **)((char *)this + 0x8c))->ShouldFireworksBeOn());

    if (*(int *)((char *)*(void **)((char *)this + 0xb8) + 0x5c) != 3)
        ((cGCNetworkCtrl *)*(void **)((char *)this + 0xb8))->LoadingComplete();

    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->SetLoadingProgress(1.0f);
    ((cLoadingScreensManager *)*(void **)((char *)this + 0xd4))->Update(0);
    gTheGameManager.m_loadingScreensMgr->End();

    if (((cGCRendererView *)gpRenderer)->Slot2(2) == 0)
        cSecondaryManager::RequestExitGame();

    ResetCameraViewports();
    *(int *)((char *)gpGameData + 0x218) = ((cGCRendererView *)gpRenderer)->Slot97();

    if (*(int *)((char *)this + 0x58) == 4)
        ((cGCRaceMgr *)*(void **)((char *)this + 0x7c))
            ->LoadSoundsThatNeedLoadingLastCosOfThePoxyPCSoundEngineGrrrrrrr();

    // Slot 14 of the sound singleton: the table the getter's own ctor installs puts a CRT purecall
    // stub here, so the concrete table must be installed by a later path. Positional name, INFERRED;
    // do not read it as an attested method (packet TODO T2).
    ((cGCSoundSys *)cSoundInterface::GetSoundSystem(1))->Slot14();
    cMemorySystem::GetMemorySys()->ReadAllMemory();
}

// cGameManager::CachePlayerExpressions(int)  (OG 0x0040a250, 0x36 bytes; PS2 0x2bb5b0) -- for each of the
// 8 player slots, cache the current face expression via the bodypart manager (@+0x9c). No-op when the active
// world/face-set index (story session @0x53e3c0 +0x374) is negative. Body-confirmed = PS2 CachePlayerExpressions.
void cGameManager::CachePlayerExpressions(int expr)
{
    // +0x374 of the race block = word 1 of the first player record's sCharacter (+0x4c + 0x324 + 4).
    int set = RaceData()->m_players[0].m_character.face;
    if (set >= 0) {
        int i = 0;
        do {
            m_bodypartMgr->CacheFace(set, i, expr);
            i++;
        } while (i < 8);
    }
}

// sLegoControllerMappings -- the per-device button-binding record. **THE LAYOUT IS PINNED BY TWO
// INDEPENDENT FUNCTIONS, NOT INFERRED FROM EITHER ALONE.** SetDefaultControllerMappings (just below, already
// reconstructed) writes exactly the COMPLEMENT of what the constructor clears: it fills the three-int header
// at +0x00/+0x04/+0x08 -- which the ctor pointedly does NOT touch -- and then walks the SAME three arrays at
// the SAME offsets with the SAME counts (9 at +0x1c, 9 at +0x64, 2 at +0x0c), all 8-byte stride. Its highest
// field is p[0x2a] = +0xa8, giving sizeof 0xac, and cGameManager's ctor constructs an array of TWO of these
// at this+0x1e4 with `add ebx,0xac` -- so the size is confirmed from a third function again.
struct sLegoControllerMappings {
    int m_player;        // +0x00  \ the three-int header: written by SetDefaultControllerMappings,
    int m_device;        // +0x04  | deliberately left UNINITIALISED by the constructor
    int m_enabled;       // +0x08  /
    int m_pair[2][2];    // +0x0c  2 entries x 8 bytes
    int m_action[9][2];  // +0x1c  9 entries x 8 bytes
    int m_altAction[9][2];  // +0x64  9 entries x 8 bytes
    sLegoControllerMappings();   // 0x004071f0
};

// sLegoControllerMappings::sLegoControllerMappings()  (OG 0x004071f0, 0x42; PS2 0x74) -- zero the three
// binding arrays and nothing else. Three back-to-back down-counted loops clearing 8-byte entries, sharing
// one `xor edi,edi` as the zero source; returns `this` and takes no stack argument (`c3`).
//
// NAME PINNED FOUR WAYS. (1) LR2.MAP's Game Control.cpp lists sLegoControllerMappings::sLegoControllerMappings()
// immediately before cGameManager::~cGameManager(), and this address immediately precedes the PC
// ~cGameManager at 0x00407240. (2) Its ONLY caller, inside cGameManager's ctor at 0x00407089, constructs an
// array of TWO at this+0x1e4 with stride 0xac -- matching the span this body clears (0x0c..0xab). (3)
// SetDefaultControllerMappings fills precisely the fields this ctor skips and clears precisely the arrays
// this ctor clears. (4) cGameManager really does take sLegoControllerMappings* in that setter, per LR2.MAP.
//
// SIZE 0x42 RE-DERIVED: `c3` at 0x00407231, then fourteen 0x90 up to ~cGameManager at 0x00407240.
sLegoControllerMappings::sLegoControllerMappings()
{
    int *p = &m_pair[0][0];
    int i = 2;
    do {
        p[0] = 0;
        p[1] = 0;
        p += 2;
        i--;
    } while (i != 0);

    p = &m_action[0][0];
    i = 9;
    do {
        p[0] = 0;
        p[1] = 0;
        p += 2;
        i--;
    } while (i != 0);

    p = &m_altAction[0][0];
    i = 9;
    do {
        p[0] = 0;
        p[1] = 0;
        p += 2;
        i--;
    } while (i != 0);
}

// cGameManager::SetDefaultControllerMappings(sLegoControllerMappings*, eDeviceType, int)  (OG 0x0040a000,
// 0x141 bytes; PS2 0x2bb5b0->wait 0x2bb310) -- fill a controller-mapping struct `m` with the default button
// bindings for `device`/`player`: header (player,device,enabled), a 9-entry action loop zeroed, a 2-entry
// pair zeroed, the fixed action-id table, then the per-player default DInput key scancodes (player 0 vs
// non-0). Body-confirmed = PS2 SetDefaultControllerMappings (identical scancode blocks; `this` unused).
void cGameManager::SetDefaultControllerMappings(void *m, int device, int player)
{
    int *p = (int *)m;
    *p = player;
    p[1] = device;
    p[2] = 1;
    int *q = p + 7;
    int i = 9;
    do {
        q[0x12] = 0;
        *q = 0;
        q += 2;
        i--;
    } while (i != 0);
    q = p + 3;
    i = 2;
    do {
        *q = 0;
        q += 2;
        i--;
    } while (i != 0);
    p[0x24] = 1;
    p[0x28] = 1;
    p[0x2a] = 1;
    p[0x29] = 1;
    p[0x1a] = 0;
    p[0x1c] = 3;
    p[0x1e] = 4;
    p[0x20] = 6;
    p[0x22] = 7;
    p[0x26] = 2;
    p[0x27] = 2;
    if (player == 0) {
        p[4] = 0xcb;
        p[6] = 0xcd;
        p[8] = 200;
        p[10] = 0x39;
        p[0xc] = 0xd0;
        p[0xe] = 2;
        p[0x10] = 3;
        p[0x12] = 4;
        p[0x14] = 5;
        p[0x16] = 6;
        p[0x18] = 7;
        return;
    }
    p[4] = 0x4b;
    p[6] = 0x4d;
    p[8] = 0x48;
    p[10] = 0x4c;
    p[0xc] = 0x50;
    p[0xe] = 0xd2;
    p[0x10] = 199;
    p[0x12] = 0xc9;
    p[0x14] = 0xd3;
    p[0x16] = 0xcf;
    p[0x18] = 0xd1;
}

// cGameManager::GetObjectSize()  (OG 0x004071c0, 0x6 bytes; PS2 0x002bbaa0, vtable slot 20) -- the cObject size
// of the cGameManager god-object. PC 0x9be0 == PS2 0x9bc8 + 0x18 (extra PC-side fields).
int cGameManager::GetObjectSize() { return 0x9be0; }

// ⛔⛔ 0x004278d0 MOVED TO src/secondaries/Secondaries.cpp AT t1245. LR2.MAP puts
// RemoveSounds__17cSecondaryManagerFv in Secondaries.cpp (PS2 .text 0x002A1DC0, immediately
// after LoadSounds 0x002A1B60 -- and the PC holds the same pair in the same order at
// 0x004276e0 / 0x004278d0). include/GameControl.h's view has said so on the declaration all
// along: "0x004278d0 = cSecondaryManager::RemoveSounds() (PS2 0x002A1DC0)".
//
// The call site above stays -- only the DEFINITION left, and the view in include/GameControl.h
// is [declared-only] for it now. The class is NOT renamed to cSecondaryManager: that class
// lives in include/Secondaries.h, which TEN TUs include, so the rename would re-gate all ten
// for a cosmetic change. It is recorded as OWED.

