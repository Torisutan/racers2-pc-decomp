// Bonus Games Common.cpp — cBonusGameManager, the shared base for the per-world bonus games.
// See include/BonusGames.h for the anchor + PS2 vtable map. PS2 cBonusGameManager::__vt @0x0039ef90.
// Backend base.

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem(int) @0x004af2f0 -- the canonical getter
#include "BonusGames.h"
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// cBonusGameManager::cBonusGameManager()  (OG FUN_00496700, 0x2f) -- construct the cObject grand-base with
// type tag eObjType(9)==0x900, the sInitCObject blob @0x578218 and a null cAtomPhysics*, then clear field128
// and install the manager vtable. eObjType(9) is materialised in-place in cObject's first arg slot (9<<8).
cBonusGameManager::cBonusGameManager()
    : cObject(eObjType(9), (sInitCObject *)&DAT_00578218, 0)
    , field128(0)   // 20r: tried in the MEM-INITIALIZER LIST to see whether it precedes the vptr store
{
}

// cBonusGameManager::~cBonusGameManager()  (OG FUN_00496750, 0xb) -- trivial base dtor: reset the vptr to the
// manager vtable (0x00534574), then tail-chain to the grand-base dtor (FUN_004a2ed0).
cBonusGameManager::~cBonusGameManager()
{
}

// cBonusGameManager::GetObjectSize()  (OG FUN_004954a0, 6B: mov eax,0x15c; ret) -- vtable slot 20; the shared
// query size for every bonus game. All five per-world subclasses inherit this base slot (no override), so a
// single non-inlined leaf serves all. PS2 twin @0x312980 (`li v0,0x15c; jr ra`). This PC address is ICF-folded
// with another class returning 0x15c (sibling vtable @0x00530ea4).
int cBonusGameManager::GetObjectSize()
{
    return 0x15c;
}

// cBonusGameManager::NotifyBonusHasBeenAwarded()  (OG FUN_00497280, 0x1f) -- flag the award: enter state phase
// 6 (award/post-award), reset the state timer, then refresh the HUD's car-upgrade icons via the global cHUD
// singleton (tail-call cHUDManager::NotifyBonusHasBeenAwarded, 0x00433130 -- RE-ATTRIBUTED 2026-08-01
// from the invented `cHUD::SetUpCarUpgrades`; see include/Hud.h). PS2 twin @0x3144e0 inlines that scan.
void cBonusGameManager::NotifyBonusHasBeenAwarded()
{
    statePhase = 6;
    stateTimer = 0.0f;
    gTheGameManager.m_hudMgr->NotifyBonusHasBeenAwarded();
}

// cBonusGameManager::FreeTextures()  (OG FUN_00498070, 0x87) -- release the six HUD textures back to the
// renderer (map dot, score digits, carried icons, texA/texB, and the +0x124 handle), but only once they have
// been loaded (field128 != 0 gate). PS2 twin @0x3156c0 -- identical six-handle sequence. Uses the renderer
// singleton *(cRenderer**)0x549dfc; each UnloadTexture(handle, 1) frees one handle.
void cBonusGameManager::FreeTextures()
{
    if (field128 != 0) {
        gpRenderer->UnloadTexture(tex14c, 1);
        gpRenderer->UnloadTexture(tex150, 1);
        gpRenderer->UnloadTexture(tex154, 1);
        gpRenderer->UnloadTexture(texA, 1);
        gpRenderer->UnloadTexture(texB, 1);
        gpRenderer->UnloadTexture(tex124, 1);
    }
}

// cBonusGameManager::InitScoreHUDItems()  (OG FUN_00497be0, 0x94; PS2 @0x315100) -- wire up the score/carried HUD
// widgets from the HUD position table (g_hudManager->hudPositions, ids 0x43..0x46): configure the +0x11c widget (element 0x45,
// a config value, mode 4), stash element 0x46, and point the +0x118 widget at elements 0x43/0x44 and the score
// texture (texA). Helper setters keep FUN_ local names (no PS2 symbols recovered for them).
void cBonusGameManager::InitScoreHUDItems()
{
    cHUDPositions *items = &gTheGameManager.m_hudMgr->hudPositions;
    ((cTextString *)hud11c)->SetPosition(*(const sPoint *)items->GetHUDPosition(0x45), -1);
    ((cTextString *)hud11c)->SetFont(*(cFont *)gTheGameManager.m_fontMgr->m_fonts[3]);
    ((cTextString *)hud11c)->SetLayer(4);
    field120 = *(int *)items->GetHUDPosition(0x46);
    ((cOverlay *)hud118)->SetPosition(*(const sPoint *)items->GetHUDPosition(0x43));
    ((cOverlay *)hud118)->SetSize(*(const sPoint *)items->GetHUDPosition(0x44));
    ((cOverlay *)hud118)->SetTexturePage(texA);
}

// cBonusGameManager::SetUpHUD(items)  (OG FUN_00497a90, 0x6f; PS2 @0x314f60) -- install the shared HUD: copy the
// eight HUD descriptor slots into the manager (the +0x108 slot is stored out of order, matching the OG), then
// load the HUD textures (virtual LoadTextures), lay out the map + score HUD items, and run the per-world HUD
// hook (virtual slot 32).
void cBonusGameManager::SetUpHUD(sBonusGameHUDItems &items)
{
    hud104 = items.f0;
    hud10c = items.f8;
    hud110 = items.fc;
    hud114 = items.f10;
    hud118 = items.f14;
    hud11c = items.f18;
    hud108 = items.f4;
    tex124 = items.f1c;
    LoadTextures();
    InitMapHUDItems();
    InitScoreHUDItems();
    InitCarriedHUDItems();   // was `vslot32()`; slot 32 NAMED t308 from the vtable at 0x00534574
}

// cBonusGameManager::UpdateObject(dt)  (OG FUN_00496e70, 0x63; PS2 UpdateObject(float)@0x314050) -- the per-frame
// state dispatcher (vtable slot 6): route to the handler for the current statePhase. Phase 2 (Active) is the one
// virtual leg so each world's subclass can override the gameplay; the rest are shared non-virtual handlers.
// Phases 5 and 7 fall through to the default (no-op, return 0).
int cBonusGameManager::objSlot6(float dt)   // = UpdateObject (cObject vtable slot 6)
{
    switch (statePhase) {
    case 0:  return StateIntro(dt);
    case 1:  return StatePressWhenReady(dt);
    case 2:  return StateActive(dt);
    case 3:  return StateEndPause(dt);
    case 4:  return StateOutro(dt);
    case 5:  return 0;
    case 6:  return StatePostAwardMenu(dt);
    case 7:  return 0;
    default: return 0;
    }
}

// cBonusGameManager::ShutDownObject()  (OG FUN_00496e10, 0x54; PS2 @0x313fc0) -- teardown (vtable slot 7): run the
// cObject base teardown, stop the three sound emitters through the sound system (slot 0x3c), release the status
// text string, and free the HUD textures (virtual FreeTextures, slot 25).
void cBonusGameManager::objSlot7()   // = ShutDownObject (cObject vtable slot 7)
{
    cObject::ShutDownObject();
    cSoundSystem *snd = (cSoundSystem *)cSoundInterface::GetSoundSystem(1);
    snd->StopSound(soundRefEC);
    snd->StopSound(soundRefE8);
    snd->StopSound(objRef);
    textString->Free();
    FreeTextures();
}

// cBonusGameManager::StateIntro(dt)  (OG FUN_004972a0, 0x54; PS2 @0x314500) -- the intro state: while the intro
// event list is still running, wait; once it stops, enter phase 1 (press-when-ready), clear the readiness
// latch (+0x158), freeze the player car and start the intro NPC prompt (npcType 0, textType 4). Returns 1 the
// frame the intro completes, else 0. `dt` is unused (the state ignores it). The +0x158 clear reuses the eax
// register that already holds the (zero) IsRunning result inside the taken branch.
int cBonusGameManager::StateIntro(float dt)
{
    if (eventList->IsRunning() == 0) {
        statePhase = 1;
        field158 = 0;
        racer->FreezePlayer(1);
        gTheGameManager.m_npcTextMgr->StartNPCText((eNPCType)0, (eNPCTextType)4, -1.0f, 0);   // public entry FUN_0045faf0
        return 1;
    }
    return 0;
}

// StatePressWhenReady scaffolding (unique local view names): the control-interface poll (FUN_004b8250, receiver
// is the global control interface @0x54a330, obj = the bonus manager's controller @this+0xe0), the global
// sub-object @0x549e80 whose vtable slot 0 is pinged, and the "arm" sound/effect FUN_0040a290.
struct sBGPollBuf { char a; char b; short c; };                                   // 4-byte input-poll buffer
#include "ControlInterface.h"   // cControlInterface (ReadController 0x004b8250, PS2-attested)  // 0x004b8250
// 0x0054a330 is ONE object; this TU's `cBGCtrlRead` view is kept (it models only the slots/fields this
// consumer uses) but now reaches the canonical global by cast -- a cast-only view adds no symbol.
struct cControlInterface;
extern cControlInterface *g_controlInterface;   // 0x0054a330
#include "RenderDevice.h"   // g_renderDevice @0x00549e80 -- the real class behind
                            // this TU's former `cBGGlobalObj549` view
void Fn40a290(int a, int b);                                                      // 0x0040a290 [untracked]

// cBonusGameManager::StatePressWhenReady(dt)  (OG FUN_00497300, 0xbe bytes) -- phase 1: poll the
// controller (zeroed 4-byte buffer). With NO input, arm the readiness latch (+0x158=1) the first such frame.
// Once armed, the first frame WITH input fires: play the arm effect (0040a290(3,1)), ping the global sub-object,
// go to phase 2 (Active), unfreeze the player and clear the NPC prompt. `dt` is unused.
int cBonusGameManager::StatePressWhenReady(float dt)
{
    sBGPollBuf cd;
    cd.c = 0;
    cd.a = 0;
    cd.b = 0;
    g_controlInterface->ReadController((void *)*(int *)((char *)this + 0xe0), &cd, 0, 1);
    unsigned rest = *(unsigned int *)((char *)&cd + 1);   // overlapping dword read at offset 1 (b/c)
    int input = ((unsigned char)cd.a << 8) | (rest & 0xff);
    if (input == 0) {
        if (field158 == 0) {
            field158 = 1;
            return 1;
        }
    } else if (field158 != 0) {
        Fn40a290(3, 1);
        ((cRenderDevice *)g_inputManager)->Reset(1);
        statePhase = 2;
        racer->FreezePlayer(0);
        gTheGameManager.m_npcTextMgr->RemoveNPCText();
        return 1;
    }
    return 0;
}

// cBonusGameManager::StateOutro(dt)  (OG FUN_004979d0, 0x80; PS2 @0x314e60) -- the outro state: once the outro
// event finishes, lock the player's controls (SetIgnoreControllerInputs + the racer's control-lock vtable slot),
// then open the correct end menu: the summary/quit menu (0x30, phase 5) when the bonus was both completed
// (field5c) and story-relevant (field60), otherwise the plain quit menu (0x29, phase 7). `dt` is unused.
int cBonusGameManager::StateOutro(float dt)
{
    if (eventList->IsRunning() == 0) {
        racer->SetIgnoreControllerInputs(1);
        ((cLegoRacerVT *)racer)->FreezeC(1);   // control-lock: primary vtable slot 29 (+0x74)
        if (field5c != 0 && field60 != 0) {
            statePhase = 5;
            gTheGameManager.m_secondaryMgr->StartMenu(0x30);
            return 1;
        }
        gTheGameManager.m_secondaryMgr->StartMenu(0x29);
        statePhase = 7;
        return 1;
    }
    return 0;
}

// cBonusGameManager::StatePostAwardMenu(dt)  (OG FUN_00497a50, 0x40; PS2 @0x314f00) -- the final state: hold
// for three seconds after the award menu, then re-open the quit/summary menu (eMenuType 0x29) and advance to
// phase 7 (done). stateTimer accumulates dt; the store-and-compare keeps the summed value in the FPU.
int cBonusGameManager::StatePostAwardMenu(float dt)
{
    stateTimer = dt + stateTimer;
    if (stateTimer > 3.0f) {
        gTheGameManager.m_secondaryMgr->StartMenu(0x29);
        statePhase = 7;
    }
    return 1;
}

// cBonusGameManager::Build(int)  (OG 0x00496760, 0xe6 bytes; PS2 Build(int)) -- the static per-world factory:
// allocate and construct the bonus game for `type` (0 Sandy 0x208 / 1 Arctic 0x168 / 2 Adventurers 0x15c /
// 3 Mars 0x15c / anything else Car Craze 0x15c), then run its InitialiseObject (vtable slot 4, +0x10) and
// return it. A failed allocation leaves a null object and still takes the shared vcall tail, which is MSVC's
// standard `new T` null-check codegen (the five cases cross-jump into one).
// (Reconstructed from the OG after the original definition was lost to a bad in-place edit; each case's class
// is pinned by its CTOR ADDRESS + object size, both of which the OG spells out.)
cBonusGameManager *cBonusGameManager::Build(int type)
{
    cBonusGameManager *obj;
    switch (type) {
    case 0:  obj = new cSandyBonusGame;       break;   // ctor 0x004985e0, sizeof 0x208
    case 1:  obj = new cArcticBonusGame;      break;   // ctor 0x00495680, sizeof 0x168
    case 2:  obj = new cAdventurersBonusGame; break;   // ctor 0x00495480, sizeof 0x15c
    case 3:  obj = new cMarsBonusGame;        break;   // ctor 0x00498420, sizeof 0x15c
    default: obj = new cCarCrazeBonusGame;    break;   // ctor 0x004982c0, sizeof 0x15c
    }
    obj->objSlot4();   // = InitialiseObject, VIRTUAL slot 4 -- the OG vcalls it (`mov eax,[esi]; call
                       // [eax+16]`), so it must go through the slot, not cObject's non-virtual view.
    return obj;
}

// cBonusGameManager::UpdateCarriedHUDItems()  (OG 0x00497ee0, 0x6c bytes; PS2 0x00315490) -- vtable slot 34.
// Re-page the carried-pickup HUD row: the first f78 (collected) icons get the "full" texture page (texA), the
// remaining ones up to f70 (total) get the "empty" page (texB); every icon is made visible either way. The
// icon array is a cOverlay* table behind +0x104. Body-confirmed vs PS2 0x315490: same two loops, same bounds,
// same texture-page fields, same SetVisibility(1) on both legs.
// NOTE the OG re-reads BOTH the array base (+0x104) and the loop bound (+0x78 / +0x70) on every iteration, so
// neither is hoisted into a local here.
void cBonusGameManager::UpdateCarriedHUDItems()
{
    int i;
    for (i = 0; i < f78; i++) {
        cOverlay *o = ((cOverlay **)hud104)[i];
        o->SetVisibility(1);
        o->SetTexturePage(texA);
    }
    for (i = f78; i < f70; i++) {
        cOverlay *o = ((cOverlay **)hud104)[i];
        o->SetVisibility(1);
        o->SetTexturePage(texB);
    }
}

// The three shared HUD widget constants LoadTextures passes by reference. Their SOURCE NAMES ARE UNKNOWN
// (not in LR2.MAP), so they are named after their addresses; only their TYPES are established, by the PS2
// signatures cOverlay::SetColour(const cBGRA&) and cOverlay::SetSize(const sPoint&).
extern const cBGRA  g_bgra578254;    // 0x00578254  arrow tint
extern const cBGRA  g_bgra57849c;    // 0x0057849c  target tint
extern const cBGRA  g_bgra578498;    // 0x00578498  pickup tint
extern const sPoint g_size5784a8;    // 0x005784a8  shared icon size

// cBonusGameManager::LoadTextures()  (OG 0x00497f50, 0x113 bytes; PS2 0x00315560) -- vtable slot 24. Load the
// three shared bonus-game HUD textures, then style the fixed widgets: the arrow (+0x110) and the target
// (+0x114) get one colour/size/page each, and the 16-entry pickup-icon array behind +0x10c is styled and
// hidden. Finally mark the textures loaded (+0x128 = 1, the flag FreeTextures gates on).
// Body-confirmed vs PS2 0x315560: same three texture paths in the same order into +0x14c/+0x150/+0x154, same
// per-widget calls, same 16-iteration array loop, same trailing flag. The PS2 twin counts the loop with a
// separate index; the PC OG walks a BYTE offset (0,4,..,0x3c) and re-reads the array base each iteration --
// which a plain indexed loop over the icon array emits (an explicit `off / 4` index does NOT, 89.7%).
void cBonusGameManager::LoadTextures()
{
    tex14c = gpRenderer->LoadTexture("Game Data\\HUD\\Bonus Games\\arrow.tga", 0, -1, 1, 1);
    tex150 = gpRenderer->LoadTexture("Game Data\\HUD\\Bonus Games\\pickup.tga", 0, -1, 1, 1);
    tex154 = gpRenderer->LoadTexture("Game Data\\HUD\\Bonus Games\\target.tga", 0, -1, 1, 1);
    ((cOverlay *)hud110)->SetColour(g_bgra578254);
    ((cOverlay *)hud110)->SetSize(g_size5784a8);
    ((cOverlay *)hud110)->SetTexturePage(tex14c);
    ((cOverlay *)hud114)->SetColour(g_bgra57849c);
    ((cOverlay *)hud114)->SetSize(g_size5784a8);
    ((cOverlay *)hud114)->SetTexturePage(tex154);
    for (int i = 0; i < 16; i++) {
        cOverlay *o = ((cOverlay **)hud10c)[i];
        o->SetColour(g_bgra578498);
        o->SetSize(g_size5784a8);
        o->SetTexturePage(tex150);
        o->SetVisibility(0);
    }
    field128 = 1;
}

#include "StoryControl.h"   // cStoryManager spine (NotifyBonusGameWon 0x004114a0)
// g_storyMgr: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// cBonusGameManager::StateEndPause(dt)  (OG 0x004978b0, 0x120 bytes; PS2 0x00314d00) -- state phase 3: hold for
// five seconds while the status text blinks at 3 Hz, then decide how the bonus game ends. During an adventure
// session (the story block behind gpRaceData +4) pick the outro event: a win first notifies the story
// manager (a zero result means the win awarded nothing, so no event), a loss always uses "bonus_lose". With an
// event, activate it on the player and go to phase 4 (outro); otherwise open the summary menu (0x30, phase 5)
// when the game was both completed and story-relevant -- also locking the player's controls -- or the plain
// quit menu (0x29, phase 7). The status text is hidden on every exit.
// Body-confirmed vs PS2 0x314d00: same timer/threshold, same blink, same branch tree, same menus and phases.
// The two event names were READ from the exe: 0x005494b4 = "bonus_win", 0x005494a8 = "bonus_lose"; the two
// float constants likewise (0x0053455c = 5.0f, 0x0052f440 = 3.0f).
int cBonusGameManager::StateEndPause(float dt)
{
    stateTimer = dt + stateTimer;
    if (stateTimer < 5.0f) {
        textString->SetVisibility(((int)(stateTimer * 3.0f)) & 1);
        return 1;
    }
    eventList = 0;
    if (gpRaceData->m_storyActive != 0) {
        if (field5c != 0) {
            field60 = gTheGameManager.m_storyMgr->NotifyBonusGameWon();
            if (field60 != 0)
                eventList = cEventList::GetEventList("bonus_win");
        } else {
            eventList = cEventList::GetEventList("bonus_lose");
        }
    }
    if (eventList != 0) {
        eventList->Activate(racer, 1);
        statePhase = 4;
    } else if (field5c != 0 && field60 != 0) {
        statePhase = 5;
        gTheGameManager.m_secondaryMgr->StartMenu(0x30);
        racer->SetIgnoreControllerInputs(1);
        ((cLegoRacerVT *)racer)->FreezeC(1);
    } else {
        gTheGameManager.m_secondaryMgr->StartMenu(0x29);
        statePhase = 7;
    }
    textString->SetVisibility(0);
    return 1;
}

// cBonusGameManager::PrepareEndState(int)  (OG 0x00497820, 0x88 bytes; PS2 0x00314bc0) — enter the
// end-of-bonus state: if the bonus was completed (@+0x5c == 1) record a possible new best time, set the
// state phase to 3, show `textId` centred (0.5, 0.5) in the status text string @+0x100, reset the state
// timer, and lock the player car out of controller input (both the direct call and the vtable slot-29
// control lock) before pinging the global object @0x549e80.
// The PS2 keeps the best-time compare-and-store INLINE at the head of this function; the PC build
// extracted it into 0x00497780, which has no PS2 name of its own. Body-confirmed vs PS2 0x314bc0
// (PS2 racer slot +0x7c == PC +0x74, the documented PS2 slot = PC + 8).
#include "Foyer.h"                    // cFadeHost / cFader + g_fadeHost @0x005544a0 (fader @+0x58, DoFade 0x00478dd0)
#include "GameLoopTimeController.h"   // cGameLoopTimeController spine (ctor@0x4a3810 ALIASES ResetTimer)

// 0x00534558 -- a float READ FROM MEMORY (`fld [0x534558]` / `fstp [esp]`) and passed as DoFade's time
// argument. Contrast the -1.0f two calls later, which is pushed as the integer immediate 0xbf800000:
// a float LITERAL becomes an immediate, so an fld-from-memory means a real named constant. Nothing in
// the tree or the oracle attests it; address-named. TODO name it when a writer turns up.
extern float g_1_534558;   // 0x00534558

// Local CAST-ONLY view of the sound system for Restart's two vcalls. SoundInterface.h's canonical
// cSoundSystem models these two slots as ARG-LESS placeholders (vp11/vp20), and widening them there
// would force a re-gate of 11 src dirs plus every transitive includer -- so this TU keeps its own view
// and reaches the same object by cast (a cast-only view adds no symbol). Slot INDICES are what matter;
// the names are deliberately positional because nothing attests their semantics.
struct cBGSoundSys {
    virtual void s00(); virtual void s01(); virtual void s02(); virtual void s03();
    virtual void s04(); virtual void s05(); virtual void s06(); virtual void s07();
    virtual void s08(); virtual void s09(); virtual void s10();
    virtual void Slot11(int a);   // vtable +0x2c  [INFERRED, positional]
    virtual void s12(); virtual void s13(); virtual void s14(); virtual void s15();
    virtual void s16(); virtual void s17(); virtual void s18(); virtual void s19();
    virtual void Slot20(int a);   // vtable +0x50  [INFERRED, positional]
};

// 0x00433050 -- a cHUDManager method (receiver is g_hudManager) taking one cLegoRacer*. NOT attested:
// it sits immediately before the attested ClearAllHUDs 0x00433090, which on PS2 is preceded by
// GetHUDForRacer(cLegoRacer*) -- but the bodies DISAGREE, so the PC/PS2 order does not hold here.
// 0x00433050 is a VOID scan (walks the HUD array @this+0x58, count @+0x60, looking for an entry whose
// +0x58 == 7) while GetHUDForRacer RETURNS a cHUD*. Placeholder name, cast-only view, flagged INFERRED.
struct cBGHudScan { void Fn433050(void *racer); };   // 0x00433050

// The intro-script names Begin picks between, and the "-script" command-line override. Declared as extern
// arrays (the GameControl.cpp precedent) so this TU pushes the OG's own .rdata addresses rather than
// emitting duplicate literals.
extern char s_bonusIntro1[];   // 0x00549488 "bonus_intro_1"
extern char s_bonusIntro2[];   // 0x00549498 "bonus_intro_2"
extern char s_scriptOpt[];     // 0x0053eafc "-script"

// The same two __cdecl command-line helpers src/gamecontrol/GameControl.cpp already names; re-declared
// here because they are free functions with no shared header.
extern "C" int  IsLevelNameOverridden(char *opt);                     // 0x004b4a60
extern "C" void GetLevelNameOverride(char *opt, char *dst, int n);    // 0x004b4a80

// cBonusGameManager::Begin(int)  (OG 0x00496f00, 0x182 bytes; PS2 Begin__17cBonusGameManagerFi @0x314110)
// -- vtable slot 21. Start a bonus-game run: fade in, pause the music channel, clear the per-run counters,
// record the difficulty/world arg, re-acquire the player car from the race session, point the HUD at it,
// activate its camera and freeze it, then resolve the intro script -- "bonus_intro_1" or "bonus_intro_2"
// by the arg, overridden by the "-script" command line if one is set. With a script, activate it; without
// one, fall straight through to the NPC-text prompt and arm the phase. Finally reset the frame pacer.
//
// THE MIRROR IS Restart() DIRECTLY BELOW, and nearly every idiom here is lifted from it verbatim: the
// `double fadeTime` narrowing that makes DoFade take the OG's `fld [0x534558] / push ecx / fstp [esp]`
// FPU path, the cBGSoundSys / cBGHudScan cast-only views, `racer = *(cLegoRacer **)(gpRaceData + 0x28)`,
// the camera-through-+0xa8 vcall, and the function-local-static timer with its guard byte. Reading the
// sibling replaced essentially all of the construct guessing.
void cBonusGameManager::Begin(int arg)
{
    double fadeTime = g_1_534558;
    ((cFadeHost *)gTheGameManager.m_secondaryFxMgr)->fader->DoFade(2, (float)fadeTime);
    ((cBGSoundSys *)cSoundInterface::GetSoundSystem(1))->Slot11(0);
    stateTimer = 0.0f;
    *(int *)((char *)this + 0x6c) = 0;
    f74 = 0;
    f78 = 0;
    f7c = arg;
    field60 = 0;
    *(int *)((char *)this + 0xf0) = 0;
    racer = gpRaceData->m_racers[0];
    ((cBGHudScan *)gTheGameManager.m_hudMgr)->Fn433050(racer);
    ((cCamera *)*(void **)((char *)racer + 0xa8))->SetCameraActive();
    racer->FreezePlayer(1);

    if (gpRaceData->m_storyActive != 0) {
        char *name = s_bonusIntro2;
        if (arg == 0)
            name = s_bonusIntro1;
        eventList = cEventList::GetEventList(name);
    } else {
        eventList = 0;
    }

    char buf[0x20];
    if (IsLevelNameOverridden(s_scriptOpt)) {
        GetLevelNameOverride(s_scriptOpt, buf, 0x1f);
        eventList = cEventList::GetEventList(buf);
    }

    if (eventList != 0) {
        eventList->Activate(racer, 1);
        statePhase = 0;
    } else {
        gTheGameManager.m_npcTextMgr->StartNPCText((eNPCType)0, (eNPCTextType)4, -1.0f, 0);
        statePhase = 1;
        racer->FreezePlayer(1);
        field158 = 0;
    }

    static cGameLoopTimeController s_timer(0);
    s_timer.ResetTimer(0);
}

// cBonusGameManager::Restart()  (OG 0x00497090, 0x132 bytes; PS2 0x00314290, 364B) -- vtable slot 22.
// ATTESTED by both-ends bracketing: PC Begin(int) 0x00496f00 -> [this] -> QuitBonus(int) 0x004971d0
// mirrors PS2 Begin 0x00314110 -> Restart 0x00314290 -> QuitBonus 0x00314400.
//
// Tear the current run down and start it again: stop the music, clear every HUD, fade in, reset the
// per-run counters, re-acquire the player car from the race-data session, re-activate its camera and
// freeze it, reset the frame pacer, reinitialise the object managers, rebuild the HUD, replay the
// intro prompt, then unpause the sound system.
//
// `racer` (+0xe0) is RE-READ before each of the three uses that follow a call -- the calls clobber the
// register, and the OG reloads rather than spilling. Do not hoist it into a local.
void cBonusGameManager::Restart()
{
    gTheGameManager.StopMusic();
    gTheGameManager.m_hudMgr->ClearAllHUDs();
    // The fade time reaches DoFade as a DOUBLE-typed expression narrowed on the push: the OG does
    // `fld dword [0x534558]` / `push ecx` / `fstp dword [esp]`. Passing the float global directly lets
    // MSVC take its one-instruction bitwise shortcut (`mov eax,[m]` / `push eax`) and skip the FPU.
    double fadeTime = g_1_534558;
    ((cFadeHost *)gTheGameManager.m_secondaryFxMgr)->fader->DoFade(2, (float)fadeTime);
    ((cBGSoundSys *)cSoundInterface::GetSoundSystem(1))->Slot20(2);
    stateTimer = 0.0f;
    *(int *)((char *)this + 0x6c) = 0;
    f74 = 0;
    f78 = 0;
    field60 = 0;
    *(int *)((char *)this + 0xf0) = 0;
    racer = gpRaceData->m_racers[0];
    ((cBGHudScan *)gTheGameManager.m_hudMgr)->Fn433050(racer);
    ((cCamera *)*(void **)((char *)racer + 0xa8))->SetCameraActive();
    racer->FreezePlayer(1);
    // VC6 function-local static: the guard byte at 0x006ff500 bit 0 gates the ctor + atexit(0x004038d0)
    // registration, then the object at 0x006ff520 is reset unguarded. The ctor(int) ALIASES ResetTimer
    // at 0x004a3810 (an ICF fold documented in GameLoopTimeController.h), so both calls target the same
    // address -- and the matcher masks call reloc operands, so a green score does NOT prove the two
    // relocs resolve where the OG's do. The construct, not the target, is what is being matched here.
    static cGameLoopTimeController s_timer(0);
    s_timer.ResetTimer(0);
    gTheGameManager.ReinitialiseObjectsAndManagers();
    InitMapHUDItems();
    InitScoreHUDItems();
    InitCarriedHUDItems();   // was `vslot32()`; slot 32 NAMED t308 from the vtable at 0x00534574
    gTheGameManager.m_npcTextMgr->StartNPCText((eNPCType)0, (eNPCTextType)4, -1.0f, 0);
    statePhase = 1;
    field158 = 0;
    racer->FreezePlayer(1);
    ((cBGSoundSys *)cSoundInterface::GetSoundSystem(1))->Slot11(0);
}

// cBonusGameManager::CheckForNewRecordTime()  (OG 0x00497780, 0xa0 bytes) -- the compare-and-store block
// the PS2 keeps INLINE at the head of PrepareEndState; the PC build extracted it, so it has no PS2 name.
//
// elapsed = +0x68 minus +0x64. Store it iff there is no record yet (the stored time compares < 0) or we
// beat it. Returns 1 when the record was written, 0 otherwise -- PrepareEndState discards the result.
//
// The stored time arrives as [eax+0x14] loaded into an INT register and pushed to the stack before
// `fld` reads it back: float bits carried in an integer register, NOT a conversion.
int cBonusGameManager::CheckForNewRecordTime()
{
    // SINGLE EXIT with a result variable, not two `return` statements: the OG zeroes the result register
    // in the PROLOGUE (`xor esi,esi`, before the first call) and loads 1 into a SECOND register inside the
    // taken block (`mov ebp,1`), then falls into one shared `mov eax,<reg> / pop / add esp / ret` tail.
    int result = 0;
    // The world index is RE-READ from gpRaceData at BOTH call sites (`mov edx,[gpRaceData] / mov ecx,[edx+0xc]`
    // appears a second time inside the record block) -- do NOT hoist it into a local.
    sBestTime *best = gpGameData->m_bestTimes
                          .GetBestBonusTime(gpRaceData->m_world, f7c);
    // best->time is COPIED into a stack slot through an integer register (`mov ecx,[eax+0x14] /
    // mov [esp+8],ecx`) and both the fld and the fcom read THAT SLOT -- i.e. a local float, not two
    // direct memory reads. (MSVC copies a 4-byte float local via an int register.)
    float bestTime = best->time;
    float elapsed = f68 - f64;
    // The OG tests "no record yet" FIRST and jumps FORWARD into the record path on it, then falls
    // through to the beaten-the-record test -- i.e. the positive form below, not a combined early return.
    if (bestTime < g_zero52f2f0 || elapsed < bestTime) {
        // Exactly 20 bytes are copied (mov ecx,5 / rep movsd) -- the holderName array only, NOT the whole
        // 0x18-byte sBestTime -- and `time` is written separately. A fixed-count rep movsd means a struct
        // assignment with a compile-time size, so model the name block as its own 20-byte type.
        // `result = 1` is the FIRST statement in the block, not the last: the OG sets it before the
        // rep-movsd (`mov ebp,1` precedes the copy) and therefore has to keep it in a CALLEE-SAVED
        // register across the SetBestBonusTime call (push ebp ... mov eax,ebp / pop ebp). Assigning it
        // at the bottom instead collapses to a plain `mov eax,1` in the tail.
        result = 1;
        sBestTime t;
        *(sPlayerName *)t.holderName = gpGameData->m_names[0];   // the 20-byte player-1 name (GameData.h)
        t.time = elapsed;
        gpGameData->m_bestTimes.SetBestBonusTime(gpRaceData->m_world, f7c, t);
    }
    return result;
}

void cBonusGameManager::PrepareEndState(int textId)
{
    if (field5c == 1)
        CheckForNewRecordTime();

    statePhase = 3;
    textString->SetText(textId, 1, 0.0f);

    sPoint pt;
    pt.x = 0.5f;
    pt.y = 0.5f;
    textString->SetPosition(pt, -1);

    stateTimer = 0.0f;
    racer->SetIgnoreControllerInputs(1);
    ((cLegoRacerVT *)racer)->FreezeC(1);
    ((cRenderDevice *)g_inputManager)->Reset(0);
}

// cBonusGameManager::QuitBonus(int)  (OG 0x004971d0, 0xa2 bytes; PS2 0x00314400) — tear the bonus game
// down: stop the music, clear every HUD, destroy the track. Then, unless the caller asked to keep the
// current phase (`keepPhase` non-zero while already in phase 7), hand the session back to mode 7 and
// re-arm the secondary manager's race data, remembering the session's pending value. Finally set the
// quit state to {2, 0} and move to phase 8. Body-confirmed vs PS2 0x314400 — the PS2 keeps those last
// three stores as a COMMON TAIL after the if; MSVC tail-duplicates them into both arms, which is why
// the PC decompile prints them twice (see the tail-duplication anti-lever).
void cBonusGameManager::QuitBonus(int keepPhase)
{
    gTheGameManager.StopMusic();
    // OG 0x004971dd `mov ecx,[0x00554480]` / call 0x00433090 -- the ONE cHUDManager. This used to call
    // ClearAllHUDs on 0x00554478 (the cBattleManager singleton): a WRONG RECEIVER, fixed 2026-10-16.
    gTheGameManager.m_hudMgr->ClearAllHUDs();
    gTheGameManager.DestroyTrack();

    if (gpRaceData->m_storyActive != 0 && (keepPhase == 0 || statePhase != 7)) {
        gpRaceData->m_gameMode = 7;
        gTheGameManager.m_secondaryMgr->SetRaceData();
        gTheGameManager.m_pendingWorld = gpRaceData->m_world;
    }

    gTheGameManager.m_gameMode = 2;
    gTheGameManager.m_stateStarted = 0;
    statePhase = 8;
}

#include "Terrain2.h"   // cTerrain2::GetPmin 0x004c4140 / GetPmax 0x004c41a0 -- BOTH RETURN Vector BY VALUE

// cBonusGameManager::InitMapHUDItems()  (OG 0x00497b10, 0xc5, bare `ret`) -- wire up the mini-map HUD:
// copy two sPoint entries out of the HUD position table (ids 0x41 = map origin, 0x42 = map size) into
// +0x12c/+0x134, then cache the terrain's world extent and its RECIPROCAL so the per-frame map code can
// convert a world position to a map fraction with two multiplies instead of two divides.
//
// **THE PUSH BEFORE EACH GetPmin/GetPmax IS THE HIDDEN RETURN-VALUE BUFFER, NOT AN ARGUMENT.** Both are
// nullary `const` getters that return a Vector BY VALUE, so MSVC passes the address of a caller temporary;
// `sub esp,0xc` is exactly one Vector, which is the frame-size checksum for this body. Each of the four
// calls materialises a fresh temporary into that same slot, which is why GetPmin and GetPmax are each
// called TWICE rather than once with both components read.
//
// The two sPoint stores are STRUCT COPIES (two integer movs apiece), the tell this file's sibling
// InitScoreHUDItems already relies on. `fdivr` against the pooled 1.0f @0x0052f2d0 is `1.0f / extent`.
// The header called this an "FP floor"; the floating point here is two reciprocals and nothing more.
void cBonusGameManager::InitMapHUDItems()
{
    cHUDPositions *items = &gTheGameManager.m_hudMgr->hudPositions;

    m_mapOrigin = *(const sPoint *)items->GetHUDPosition(0x41);
    m_mapSize = *(const sPoint *)items->GetHUDPosition(0x42);

    cTerrain2 *t = (cTerrain2 *)gpRaceData->m_terrain;
    m_mapMinX = t->GetPmin().x;
    m_mapMinZ = t->GetPmin().z;
    m_mapInvWidth = 1.0f / (t->GetPmax().x - m_mapMinX);
    m_mapInvDepth = 1.0f / (t->GetPmax().z - m_mapMinZ);

    LoadPickups();   // was `vslot35()`; slot 35 NAMED t308 from the vtable at 0x00534574
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::StateActive(float)  (OG 0x004973c0, 0x12b; vtable slot 31) -- the state-2 arm of
// UpdateObject: run the round clock, announce the countdown, end the round on time-out or on the score
// target, and re-trigger the "get to the marker" prompt while the player loiters near it.
//
// SIZE 0x12b MEASURED FROM THE BYTES: `ret 4` ends at 0x004974ea then 90-padding; the `mov eax,1` in
// front of it confirms the int return that the slot-31 declaration claims. Found by GAP-MAPPING the TU
// (t297) -- it sits at the head of the largest hole, 0x004973be..0x00497780.
//
// ⭐ THE COUNTDOWN TABLE IS WHAT GIVES +0xf0 ITS MEANING. 0x0054934c reads 30, 25, 20, 15, 13, 11, 9, 7
// -- DESCENDING -- so [+0xf0] is an announcement CURSOR walking a ladder, not a generic array index.
// That came from reading the .rdata, not from the shape of the loop. 0x00534568 = 500.0f is compared
// against a SQUARED length (no fsqrt anywhere), and 0x0053456c = 0.5f is copied into +0x6c with an
// INTEGER mov -- a bit-copy, which is why it is spelled as a float object rather than a literal.
//
// **THE RACER'S SLOT 21 IS REACHED THROUGH A TU-LOCAL VIEW, AND THAT IS THE PRECEDENT THIS FILE ALREADY
// SET.** include/LegoRacer.h's shared cLegoRacerVT declares it `virtual void v21() {}`, but the OG
// dereferences the return at +0/+4/+8 with no sret push, so it returns a POINTER. Widening it there was
// MEASURED, not guessed: the transitive closure is 16 TUs across 11 src dirs, and a search of the whole
// tree found NO caller of cLegoRacerVT::v21 -- so the retype is semantically safe but costs an 11-dir
// re-gate to verify. cBGSoundSys twenty lines above took exactly this decision for exactly this reason
// ("widening them there would force a re-gate of 11 src dirs ... so this TU keeps its own view"), so a
// cast-only view here is consistent practice, not a new exception. RECORDED as a deferred cleanup: fold
// the retype in when some other change already pays an 11-dir gate.
struct cBGRacerPos {
    virtual void r00(); virtual void r01(); virtual void r02(); virtual void r03(); virtual void r04();
    virtual void r05(); virtual void r06(); virtual void r07(); virtual void r08(); virtual void r09();
    virtual void r10(); virtual void r11(); virtual void r12(); virtual void r13(); virtual void r14();
    virtual void r15(); virtual void r16(); virtual void r17(); virtual void r18(); virtual void r19();
    virtual void r20();
    virtual Vector *Slot21();     // vtable +0x54 -- the racer's world position [INFERRED, positional]
    // slot 22 (vtable +0x58) -- the racer's ORIENTATION. Added t310 because UpdateMapHUDItems feeds the
    // return straight into Matrix::operator=(const Quaternion&) 0x004a4d30, which TYPES it. Declared-only.
    virtual Quaternion *GetOrientation();
};

// [inferred, positional] the transform node embedded at a pickup's +0x58: slot 5 returns its position.
// Same node shape SandyBonusGame.cpp models as cSandyDropOffView; kept TU-local (dup-ratchet).
struct cBGMapNode {
    virtual void n0() {} virtual void n1() {} virtual void n2() {} virtual void n3() {} virtual void n4() {}
    virtual float *GetPosition();   // slot 5 (vtable +0x14)
};

// The countdown emitter cached at +0xec. Slot 7 takes a float (the OG pushes 2.0f), slot 13 is nullary.
// Cast-only positional view, same reasoning as cBGSoundSys above.
struct cBGCountdownSfx {
    virtual void c00(); virtual void c01(); virtual void c02(); virtual void c03();
    virtual void c04(); virtual void c05(); virtual void c06();
    virtual void Slot7(float a);  // vtable +0x1c  [INFERRED, positional]
    virtual void c08(); virtual void c09(); virtual void c10(); virtual void c11(); virtual void c12();
    virtual void Slot13();        // vtable +0x34  [INFERRED, positional]
};

extern const float g_bgCountdownTable[];   // 0x0054934c -- 30/25/20/15/13/11/9/7, descending
extern float g_pt5_53456c;        // 0x0053456c = 0.5f (INTEGER-copied into +0x6c)

int cBonusGameManager::StateActive(float dt)
{
    char *tp = (char *)this;

    f64 = f64 - dt;
    if (f64 < g_bgCountdownTable[*(int *)(tp + 0xf0)]) {
        ((cBGCountdownSfx *)soundRefEC)->Slot7(2.0f);
        ((cBGCountdownSfx *)soundRefEC)->Slot13();
        ++*(int *)(tp + 0xf0);
    }

    if (f64 < g_zero52f2f0) {
        f64 = 0.0f;
        field5c = 0;
        PrepareEndState(0x8b);
    }

    if (f74 >= count) {
        field5c = 1;
        PrepareEndState(0x23);
    }

    if (f78 != 0) {
        Vector v = m_markerPos;
        Vector *p = ((cBGRacerPos *)racer)->Slot21();
        // ASYMMETRIC ON PURPOSE, AND THE BYTES SAY SO: the OG stores ONLY the z difference back
        // (`fst [esp+0xc]`, a NON-POPPING store it keeps) while x and y stay on the FPU stack.
        //
        // ⛔⛔ **CORRECTED t317 -- THIS SPELLING DOES *NOT* REPRODUCE THAT STORE.** The comment here used
        // to claim "two temporaries and one member assignment is what reproduces it"; measured, this
        // function's ONE AND ONLY divergence is that missing `fst`, and the 99.4% is exactly it. t317 also
        // probed `float dz = v.z - p->z; v.z = dz;` (which explains the NON-POPPING store, since the value
        // keeps a name after the lvalue dies) -- INERT, still one DELETE. **The mechanism is plain
        // dead-local store elimination: VC6 drops any store to a local that nothing reads afterwards,
        // however the value is spelled.** The fix must make the local ESCAPE or stay LIVE, which no
        // spelling tried so far does. DO NOT re-probe the naming axis; it is 2-for-2 inert.
        //
        // ⭐ SHARED WITH cArcticBonusGame::StateActive 0x00495850 (t317), which sits at 99.6% on the SAME
        // single instruction. One mechanism blocks two byte-matches -- solving it pays twice.
        float dx = v.x - p->x;
        float dy = v.y - p->y;
        v.z = v.z - p->z;
        if (v.z * v.z + dy * dy + dx * dx < 500.0f) {
            *(float *)(tp + 0x6c) = *(float *)(tp + 0x6c) - dt;
            if (*(float *)(tp + 0x6c) < g_zero52f2f0) {
                *(float *)(tp + 0x6c) = g_pt5_53456c;
                vslot30();
            }
        }
    }

    return 1;
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::DropPickup()  (OG 0x004974f0, 0xbd; PS2 DropPickup__17cBonusGameManagerFv
// 0x00314820) -- give ONE carried pickup back to the world: find the first pickup in the manager's
// array that is in state 2 (carried), tell the owner, and re-launch it from the player toward the
// drop marker, then move one unit from the carried counter to the score.
//
// ORDER-ATTESTED (t299) BETWEEN TWO ALREADY-ROWED ANCHORS: LR2.MAP runs StateActive -> DropPickup ->
// DropAllPickups -> PrepareEndState and the PC cluster runs 0x004973c0 -> 0x004974f0 -> 0x004975b0 ->
// 0x00497820 in the same order, with StateActive rowed at t298 and PrepareEndState byte-DONE -- so the
// unknown is BRACKETED by rows, not floating. Size ratio 0xbd/0x118 = 0.71 agrees with DropAllPickups'
// 0x1c3/0x280 = 0.70. SIZE MEASURED: `ret` at 0x004975ac, three 90s, DropAllPickups at 0x004975b0.
//
// **THE SEMANTICS CONFIRM THE NAME, AND THE CALLEE IS WHY.** 0x00496250 is cBonusPickup::SetState,
// byte-matched at t289, and SetState(3, origin, target) seeds spawnPos/spawnVel -- the launch state.
// So this drops exactly one pickup, which is what DropPickup() means.
//
// **THE 0x18 FRAME IS TWO Vectors, AND THAT IS THE CHECKSUM ON THE LOCALS.** `origin` sits at the
// higher slot (esp+0x14) and `target` at the lower (esp+0x8), which is VC6's declaration order for
// two same-sized locals -- so origin is declared first. The two `fadd`s are against the pooled 2.0f
// and 6.0f OBJECTS (`fadd [0x0052f8a4]` / `fadd [0x00532984]`), not literals.
//
// ARGUMENT PUSH ORDER SETTLES WHICH VECTOR IS WHICH: the OG pushes &target, then &origin, then 3 --
// right-to-left -- so the call is SetState(3, &origin, &target) with origin taken from the RACER and
// target from this+0x88. Reaching the racer position through the same TU-local cBGRacerPos view
// StateActive uses (see the note there; widening cLegoRacerVT::v21 costs an 11-dir re-gate).
//
// TWO LEVERS TOOK THIS FROM 67.2% TO BYTE-IDENTICAL, BOTH OF THEM SOURCE SHAPE:
//
// (1) **A FLOAT LITERAL AND A NAMED `extern float` DO NOT SCHEDULE THE SAME WAY** (75.8 -> 90.3).
//     0x0052f8a4 and 0x00532984 already have names in the tree (g_two52f8a4 in PoolConstants.h,
//     g_6_532984 in CarBuilderManager.h), and spelling them that way looks strictly more informative --
//     but a named extern is a VARIABLE, so VC6 hoists its `fld` above the struct-copy stores and then
//     commutes the add, giving `fld [g]; fadd [slot]`. The OG has `fld [slot]; fadd [const]`, the
//     literal form. The pooled address is reached anyway because the linker folds identical float
//     constants -- which is why the OG's own source could not have told the two apart by address.
//     ⭐ THE OPERAND ORDER OF AN `fadd` IS EVIDENCE ABOUT THE SOURCE, NOT JUST ABOUT SCHEDULING.
//
// (2) **THE POINTER IS THE PRIMARY INDUCTION VARIABLE, NOT THE COUNTER** (90.3 -> 100). Written as
//     `for (i = 0; i < n; ++i) { p = pickups[i]; ... }` the whole residual was a 5-instruction
//     eax/ecx swap: VC6 gave EAX to the counter and ECX to the strength-reduced pointer, and hoisted
//     `xor eax,eax` into the prologue. The OG has it the other way round -- EAX for the pointer,
//     ECX for the counter, `xor ecx,ecx` after `mov esi,ecx`. Declaring the walking pointer as a real
//     variable and stepping it by hand flips both, because VC6 allocates EAX to whichever induction
//     variable the source defines first. ⭐ A PURE REGISTER-ALLOCATION RESIDUAL IS NOT AUTOMATICALLY
//     AN ALLOCATION FLOOR -- WHICH VARIABLE THE SOURCE MAKES PRIMARY IS STILL A SOURCE CHOICE.

void cBonusGameManager::DropPickup()
{
    int n = m_numPickups;
    sBonusPickup **pp = (sBonusPickup **)m_pickups;
    int i = 0;

    while (i < n) {
        sBonusPickup *p = *pp;
        if (p->f180 == 2) {
            ((cPickupOwner *)objRef)->Notify();

            // THREE INTEGER MOVS APIECE = A STRUCT ASSIGNMENT, then the height bump IN PLACE. The OG
            // copies the whole Vector with `mov`s and only then does `fld [slot]; fadd const;
            // fstp [slot]` -- so the source is a copy followed by `y = y + k`, not a field-by-field
            // build with the addition folded into the initialiser (that emits `fld const; fadd mem`).
            Vector origin = *((cBGRacerPos *)racer)->Slot21();
            origin.y = origin.y + 2.0f;
            Vector target = m_markerPos;
            target.y = target.y + 6.0f;

            p->SetState(3, &origin, &target);

            --f78;
            ++f74;
            break;
        }
        ++i;
        ++pp;
    }
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::DropAllPickups()  (OG 0x004975b0, 0x1c3; PS2 DropAllPickups__17cBonusGameManagerFv
// 0x00314940) -- the round is over: silence the emitter and scatter EVERY carried pickup. Each one is
// lifted one "up" unit out of the racer's frame, planted at that world position, given a launch velocity
// of {random +/-20, 10, random +/-20}, and put into state 4.
//
// ORDER-ATTESTED (t299) between StateActive and PrepareEndState, both rowed. SIZE MEASURED: `ret` at
// 0x00497772, thirteen 90s, CheckForNewRecordTime at 0x00497780. ⚠ `cSandyBonusGame::DropAllPickups`
// 0x00499410 is a DIFFERENT function -- the class qualifier is the discriminator.
//
// **IT NOTIFIES A DIFFERENT OWNER THAN DropPickup DOES**: +0xe8 (soundRefE8), not +0xe4, through the
// same slot 13. That contrast is what says the two +0xe4/+0xe8 objects are distinct roles, not aliases.
//
// **THE 0x50 FRAME DECOMPOSES EXACTLY, AND THAT FIXES THE DECLARATION ORDER** (the LegoCar.cpp
// CalcWheeliePosOffset rule): 4 + 4 + 12 + 12 + 12 + 36 = 80, with the OG's slots at +0x00 (i), +0x04
// (bits), +0x08 (pos), +0x14 (up), +0x20 (vel) and +0x2c (m). VC6 hands out slots in DECLARATION order
// from the low end, so all six are declared up front -- `vel` BEFORE `m` even though `m` is used first.
// The loop counter is SPILLED to +0x00 (five callee-saved registers are already committed) while the
// walking pointer keeps EBX; `[+0xd8]` is RE-READ every iteration, so the count is NOT a local.
//
// NOTHING NEW WAS MINTED -- every callee was already in the tree: cRandomWrapper::GetRandomWrapper
// 0x004b99b0 (Random.h), Matrix::operator=(const Quaternion&) 0x004a4d30 and Vector::operator*=(const
// Matrix&) 0x004a4e00 (Maths.h), and cBonusPickup::SetState 0x00496250, byte-DONE at t289.
//
// THE RANDOM DRAW IS TRANSCRIBED, NOT CALLED -- the LCG on stream a1 (@+0x14) is inlined exactly as
// Random.h documents and as BonusVortex.cpp does twenty lines of source away: state = state*mult + inc,
// then `(state & mask) | bias` reinterpreted as a float in [1,2). `- 1.0f` maps it to [0,1) and
// `- 0.5f` centres it. ⭐ `fadd st0,st0` IS A DOUBLING -- it needs a NAMED LOCAL (`t + t`); written as
// `* 20.0f` VC6 folds the pair into one `fmul` and the instruction disappears.
//
// **RECONSTRUCTED AND BANKED AT 93.6% (t301), 125 vs 125 instructions, CF 100.0%.** Two levers got it
// there and both are recorded because the next attempt should start here, not re-derive:
//   * `vel.y = <the 10.0f object>` HAD TO GO THROUGH A NAMED FLOAT LOCAL (84.8 -> 93.6). Spelled as a
//     literal VC6 emits one immediate store; spelled as a bare `extern float` it emits an INTEGER
//     bit-copy (`mov ecx,[g]; mov [slot],ecx`). Only binding it to a named `float` first produces the
//     OG's `fld [0x00534570]; fstp [esp+0x34]`. Third success for that lever.
//   * The declaration order above is NOT cosmetic -- the 0x50 frame decomposes exactly and five of the
//     six locals land on the OG's slots.
// TWO RESIDUALS, BOTH NAMED AND BOTH PROBED:
//   (1) `i` AND `bits` ARE SWAPPED (6 of the 7 diff instructions): the OG has i at +0x00 and bits at
//       +0x04, we have them the other way round. **PROBED AND INERT, DO NOT RE-PROBE:** swapping the
//       two DECLARATIONS changed nothing (both orders give bits@0), and replacing the address-taken
//       `unsigned bits` with an address-free `union { unsigned u; float f; }` was inert to the decimal
//       -- so the "address-taken locals are segregated to the low end" theory is FALSIFIED. Whatever
//       orders these two spilled scalars, it is not declaration order and not address-taken-ness.
//   (2) ONE INSTRUCTION: the OG loads the SetPosition vptr as `mov edx,[edi+0x58]` before computing
//       `lea ecx,[edi+0x58]`; we compute the lea early and load `mov edx,[ecx]`. Same work, one byte
//       shorter, scheduled a slot later.
#include "Random.h"   // cRandomWrapper::GetRandomWrapper 0x004b99b0 -- stream a1 @+0x14, LCG inlined

// 0x00534570 = 10.0f, the next entry in this TU's own .rdata run after 0x00534568 (500.0f) and
// g_pt5_53456c (0x0053456c). **IT IS A NAMED FLOAT OBJECT, NOT A LITERAL, AND THE BYTES SAY SO**:
// `vel.y = 10.0f` as a literal compiles to one immediate store (`mov dword ptr [slot],41200000h`), but the
// OG spends TWO instructions going through the FPU -- `fld [0x00534570]; fstp [esp+0x34]` -- which is the
// tell for an extern whose value the compiler cannot see. It is the drop's vertical launch speed and,
// reused in the `fmul`, the half-width of the horizontal random spread.
extern float g_10_534570;   // 0x00534570 = 10.0f

// [inferred, positional] the transform node of the object the racer holds at +0x1f8, reached at +0x58 --
// the same node SandyBonusGame.cpp models as cSandyXformFullView (slot 7 = orientation quaternion).
struct cBGXformNode {
    virtual void n0() {} virtual void n1() {} virtual void n2() {} virtual void n3() {}
    virtual void n4() {} virtual void n5() {} virtual void n6() {}
    virtual Quaternion *GetQuaternion();          // slot 7 (vtable +0x1c)
};

// [inferred, positional] the pickup's SECOND base subobject at +0x58 -- the one whose vtable
// cBonusPickup's dtor restores at 0x00534490. Slot 8 plants it at a world position.
struct cBGPickupNode {
    virtual void q0() {} virtual void q1() {} virtual void q2() {} virtual void q3() {}
    virtual void q4() {} virtual void q5() {} virtual void q6() {} virtual void q7() {}
    virtual void SetPosition(const Vector &v);    // slot 8 (vtable +0x20)
};

void cBonusGameManager::DropAllPickups()
{
    char *tp = (char *)this;
    int i;
    unsigned bits;
    Vector pos;
    Vector up;
    Vector vel;
    Matrix m;
    sBonusPickup **pp;

    ((cPickupOwner *)soundRefE8)->Notify();

    pp = (sBonusPickup **)m_pickups;
    for (i = 0; i < m_numPickups; ++i, ++pp) {
        sBonusPickup *p = *pp;
        if (p->f180 == 2) {
            pos = *((cBGRacerPos *)racer)->Slot21();
            up.x = 0.0f;
            up.y = 1.0f;
            up.z = 0.0f;
            m = *((cBGXformNode *)(*(char **)((char *)racer + 0x1f8) + 0x58))->GetQuaternion();
            up *= m;
            pos.x = pos.x + up.x;
            pos.y = pos.y + up.y;
            pos.z = pos.z + up.z;
            ((cBGPickupNode *)((char *)p + 0x58))->SetPosition(pos);

            {
                float speed = g_10_534570;
                vel.y = speed;
            }
            {
                unsigned *s = (unsigned *)((char *)cRandomWrapper::GetRandomWrapper() + 0x14);
                s[4] = s[4] * s[0] + s[1];
                bits = (s[4] & s[3]) | s[2];
                float t = (*(float *)&bits - 1.0f - 0.5f) * g_10_534570;
                vel.x = t + t;
            }
            {
                unsigned *s = (unsigned *)((char *)cRandomWrapper::GetRandomWrapper() + 0x14);
                s[4] = s[4] * s[0] + s[1];
                bits = (s[4] & s[3]) | s[2];
                float t = (*(float *)&bits - 1.0f - 0.5f) * g_10_534570;
                vel.z = t + t;
            }

            *(Vector *)((char *)p + 0x100) = vel;
            *(Vector *)((char *)p + 0x118) = vel;
            --f78;
            p->SetState(4, 0, 0);
        }
    }
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::UpdateMapHUDItems()  (OG 0x00497d80, 0x15f; PS2 UpdateMapHUDItems__17cBonusGameManagerFv)
// -- VTABLE SLOT 33. Redraw the mini-map each frame: one dot per pickup still lying in the world, the
// player arrow with its heading, and the blinking destination marker.
//
// **THE SLOT IS READ FROM THE VTABLE, NOT INFERRED** (t308): 0x00534574 slots 32..35 are 0x00497c80 /
// 0x00497d80 / 0x00497ee0 / 0x00498120, anchored on slot 31 = StateActive and slot 34 =
// UpdateCarriedHUDItems, both already rowed. cSandyBonusGame overrides this at 0x00498e70.
//
// THE 0x30 FRAME DECOMPOSES EXACTLY: 4 (the spilled loop counter) + 8 (one sPoint) + 0x24 (one Matrix),
// low-to-high in that declaration order -- the same shape as the Sandy override.
//
// ⚠⚠ **TWO REAL DIFFERENCES FROM THE SANDY OVERRIDE, BOTH READ OFF THE BYTES RATHER THAN ASSUMED.**
//   (1) THE PER-ITEM TEST IS THE PICKUP'S OWN STATE: `cmp [eax+0x180],1` on the object itself, where
//       Sandy tests its parallel +0x1b8 ROUTE state. Different array, different question.
//   (2) **THE CALL ORDER INSIDE THE LOOP IS REVERSED**: here it is SetVisibility(1) and THEN
//       SetPosition; Sandy positions first and shows second. Copying the sibling's statement order
//       would have cost the match for no visible reason -- REUSE THE IDIOM, RE-READ THE ORDER.
//   (3) The destination-marker block is gated on the +0x94 blink flag ALONE (Sandy also requires a held
//       passenger), it reads `this+0x88` directly rather than a route entry, and it shows the marker
//       with a LITERAL 1 where Sandy passes f94 itself.
//
// PI IS THIS TU'S OWN COPY AT 0x00534540 -- a per-TU pooled literal, exactly as the Sandy twin reads its
// own at 0x0053473c and the shared `extern const float PI` sits at 0x0053708c. Same value, three
// addresses, one per TU. The 0.5f is the SHARED pool object g_half52f408, and it has to be: if both were
// literals VC6 would fold `PI * 0.5f` into one constant and the `fmul` would vanish.
#include "PoolConstants.h"   // g_half52f408 (0x0052f408 = 0.5f), the SHARED pool object

extern "C" double atan2(double y, double x);   // intrinsic under /O2 -- compiles to `fpatan`, no call

void cBonusGameManager::UpdateMapHUDItems()
{
    char *tp = (char *)this;
    int i;
    sPoint pt;
    Matrix m;

    sBonusPickup **pp = (sBonusPickup **)m_pickups;
    for (i = 0; i < m_numPickups; ++i, ++pp) {
        sBonusPickup *p = *pp;
        cOverlay *dot = ((cOverlay **)hud10c)[i];
        if (p->f180 == 1) {
            dot->SetVisibility(1);
            GetMapDotPosition(pt, *(const Vector *)((cBGMapNode *)((char *)p + 0x58))->GetPosition());
            dot->SetPosition(pt);
        } else {
            dot->SetVisibility(0);
        }
    }

    GetMapDotPosition(pt, *(const Vector *)((cBGRacerPos *)racer)->Slot21());
    m = *((cBGRacerPos *)racer)->GetOrientation();
    ((cOverlay *)hud110)->SetAngle((float)(atan2(m.m[2], -m.m[8]) - 3.141593f * g_half52f408));
    ((cOverlay *)hud110)->SetPosition(pt);
    ((cOverlay *)hud110)->SetVisibility(1);

    if (f94 != 0) {
        GetMapDotPosition(pt, m_markerPos);
        ((cOverlay *)hud114)->SetPosition(pt);
        ((cOverlay *)hud114)->SetVisibility(1);
    } else {
        ((cOverlay *)hud114)->SetVisibility(0);
    }

    ((cOverlay *)hud108)->SetVisibility(1);
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::UpdateHUD()  (OG 0x00498100, 0x1e; PS2 UpdateHUD__17cBonusGameManagerFv) -- the
// per-frame HUD umbrella: refresh the score text, then the mini-map, then the carried-pickup icons.
//
// NO FRAME AT ALL -- `push esi; mov esi,ecx`, three calls, `pop esi; ret`.
//
// **THE TWO VIRTUAL CALLS ARE WHAT IDENTIFY IT** (t307): `call [eax+0x84]` and `call [edx+0x88]` are
// vtable slots 33 and 34, and slot 34 was ALREADY ROWED as UpdateCarriedHUDItems 0x00497ee0. The only
// remaining oracle name that DRIVES the carried-HUD updater rather than being driven by it is UpdateHUD.
//
// ⚠ The first call is DIRECT, not virtual, and its target 0x00497d20 has NO ORACLE NAME -- see the
// header: the compiland's set is closed without it, so it is a PC-only extracted helper carrying an
// explicitly `[inferred, PC-only]` tag. **That tag is not an attestation.**
//
// The two virtual calls are written unqualified: VC6 does not devirtualise a call on `this`, so
// `UpdateMapHUDItems()` emits `mov eax,[esi]; call [eax+0x84]` exactly as the OG has it. Writing
// `cBonusGameManager::UpdateMapHUDItems()` would have forced a DIRECT call and broken the match.
void cBonusGameManager::UpdateHUD()
{
    UpdateScoreHUDText();
    UpdateMapHUDItems();
    UpdateCarriedHUDItems();
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::GetMapDotPosition(sPoint &out, const Vector &pos)  (OG 0x004981d0, 0x95; PS2
// GetMapDotPosition__17cBonusGameManagerFR6sPointRC6Vector) -- convert a world position into mini-map
// overlay coordinates, using exactly what InitMapHUDItems 0x00497b10 cached at +0x12c..+0x148.
//
// **THE CALLING CONVENTION IDENTIFIED IT BEFORE THE BODY DID** (t307): `ret 8` on a __thiscall is two
// stack arguments plus `this`, which is precisely the oracle's `R6sPointRC6Vector`.
//
// ⚠⚠ **THE AXES ARE CROSSED, AND THAT IS WHAT THE BYTES SAY.** The chain fed by world **z** is scaled
// by the map size's **x** (+0x134) and lands in `out.x`; the chain fed by world **x** is scaled by the
// size's **y** (+0x138) and lands in `out.y`. The mini-map is rotated a quarter turn. Written the
// "obvious" way (x to x, z to y) this would compile and look right and be wrong.
//
// ⭐ THE 0.05f/0.8f PAIR IS A 5% MARGIN: each axis fraction is squeezed into [0.05, 0.85] of the map
// rect before being scaled. Both constants were READ FROM THE IMAGE (0x0052f3f8 = 0x3f4ccccd = 0.8f,
// 0x0052fae0 = 0x3d4ccccd = 0.05f) and both are already named in include/PoolConstants.h -- the values
// there matched, which is the cross-check, not the source of the claim.
//
// ⭐ THE `- 0.5f ... + 0.5f` PAIRS ARE NOT DEAD CODE. FP is not associative, so VC6 keeps them: they are
// a mirror about the axis centre, `-(t - 0.5f) + 0.5f` on the z chain (which also runs `1.0f - t` first)
// and the identity `(t - 0.5f) + 0.5f` on the x chain. Cancelling them algebraically loses four
// instructions.
//
// The out-parameter is seeded by a STRUCT ASSIGNMENT from the map origin at +0x12c -- two integer movs
// of what are really floats -- and each axis is then accumulated onto it.
void cBonusGameManager::GetMapDotPosition(sPoint &out, const Vector &pos)
{
    float fz = (pos.z - m_mapMinZ) * m_mapInvDepth;
    float u = ((-((g_one52f2d0 - fz) - g_half52f408) + g_half52f408) * g_pt8_52f3f8 + g_pt05_52fae0)
              * m_mapSize.x;

    float fx = (pos.x - m_mapMinX) * m_mapInvWidth;
    float v = (((fx - g_half52f408) + g_half52f408) * g_pt8_52f3f8 + g_pt05_52fae0)
              * m_mapSize.y;

    out = m_mapOrigin;
    out.x = u + out.x;
    out.y = v + out.y;
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::InitCarriedHUDItems()  (OG 0x00497c80, 0x97; PS2
// InitCarriedHUDItems__17cBonusGameManagerFv) -- VTABLE SLOT 32. Lay the five carried-pickup icons out in
// a row from the HUD position table and leave them all hidden; UpdateCarriedHUDItems 0x00497ee0 turns the
// right number of them back on each frame.
//
// ⭐ **AN INIT PLACES ITS ITEMS AND SETS THEM INVISIBLE -- THAT IS WHAT DISTINGUISHES IT FROM THE UPDATE**,
// and it is what settled the last two oracle names in this compiland against each other (t308).
//
// **THE 0x10 FRAME DECOMPOSES EXACTLY: TWO sPoints.** Table id 0x47 is the running POSITION (frame +0xc)
// and 0x48 is the item SIZE (frame +0x14) -- and the size is reused as the horizontal step, which is what
// makes the second one a size rather than a second position.
//
// The step constant 0x00534564 = 0x3c23d70a = **0.01f**, READ FROM THE IMAGE. It sits immediately before
// this file's own 500.0f (0x00534568) and g_pt5_53456c (0x0053456c).
//
// ⚠⚠ **THE LITERAL-vs-NAMED SPELLING IS UNOBSERVABLE HERE -- MEASURED, NOT ASSUMED.** A TU-LOCAL
// .rdata address is consistent with BOTH: a literal pools per-TU, and so does a file-scope `const float`
// defined in that TU, so the address narrows it to "this TU" and NOTHING MORE. Both spellings scored
// 96.1 pct, to the decimal. The name below is a readability choice, not a claim about the original.
//
// ⭐⭐ **THE LEVER WAS THE GROUPING LOCAL, NOT THE CONSTANT'S SPELLING (96.1 -> 100).** VC6 canonicalises
// a flat FP sum: written as one expression, `gap + pos.x + size.x` loads a MEMBER first however it is
// parenthesised, where the OG loads the CONSTANT first. Splitting it at the grouping boundary the OG
// shows -- `float step = gap + pos.x; pos.x = step + size.x;` -- reproduces it exactly. That is
// [[float-constant-literal-vs-named]] section 2, and it is the axis that mattered; section 4's
// address test was the wrong tool for this divergence.
//
// DIFFED AGAINST ITS BYTE-DONE TWIN UpdateCarriedHUDItems IN THIS FILE: that one also re-reads BOTH the
// array base (+0x104) and the texture handle on EVERY iteration rather than hoisting them, and the OG
// here does the same, so the member accesses stay inline.
extern const float g_pt01_534564;   // 0x00534564 = 0.01f -- the gap between carried-icon slots

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::LoadPickups()  (OG 0x00498120, 0xa9; PS2 LoadPickups__17cBonusGameManagerFv) --
// VTABLE SLOT 35. Build the pickup array at load time: look up "pickup0", "pickup1", ... until one is
// missing, arm each with SetState(1), and finally cache the drop marker's position.
//
// **THIS IS WHERE `this+0x88` COMES FROM** -- t300 reconstructed DropPickup launching a pickup toward
// `this+0x88` and could only call it "the drop marker". It is the world object literally named
// **"target"** (0x00549534, read from the image; NOT a format string, unlike the loop's `pickup%i` at
// 0x0054953c), looked up ONCE at load with mode 1, its position copied in as three integer movs.
// The Sandy override instead has one "target%i" per route -- same idea, per-route.
//
// **THE 0x28 FRAME DECOMPOSES EXACTLY**: a 0x10 name buffer plus ONE 24-byte String24. The trailing
// lookup's String24 reuses the same slot because the two scopes are disjoint -- which is the checksum
// that says there is one temporary here and not two.
//
// ⚠⚠ **EXPECT THE SANDY TWIN'S CEILING.** cSandyBonusGame::LoadPickups 0x00498db0 is parked at 41.6 pct
// on a named residual: VC6 CONSTANT-PROPAGATES the just-zeroed +0xd8 count into the first sprintf and
// PEELS the first iteration (`push 0` instead of `push [esi+0xd8]`), where the OG loads the member even
// on the first pass. **This OG copy does the same thing, so it is a SECOND WITNESS for the same
// question.** The loop-shape axis is 4-for-4 inert across the two functions -- do not re-permute it.
#include "String24.h"    // String24 value type + its const char* ctor (0x004a2130)
#include "LayerMask.h"   // cLayerMask -- the third parameter's type, per ObjectControl.cpp

// The public GetcObject entry, declared with the OWNER's spelling from src/object/ObjectControl.cpp.
extern cObject *EnsureGetcObject(const String24 &name, int mode, cLayerMask *layer);   // 0x004a37f0

extern "C" int __cdecl sprintf(char *buf, const char *fmt, ...);   // 0x00519f9f (CRT)

void cBonusGameManager::LoadPickups()
{
    char *tp = (char *)this;
    char name[16];

    m_numPickups = 0;
    for (;;) {
        sprintf(name, "pickup%i", m_numPickups);
        cObject *obj = EnsureGetcObject(String24(name), 0, 0);
        if (obj == 0)
            break;
        m_pickups[m_numPickups] = obj;
        ((sBonusPickup *)obj)->SetState(1, 0, 0);
        ++m_numPickups;
    }

    cObject *marker = EnsureGetcObject(String24("target"), 1, 0);
    m_markerPos = *(const Vector *)((cBGMapNode *)((char *)marker + 0x58))->GetPosition();
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::GetNumberOfRacers(int)  (OG 0x00498270, 0x28; PS2
// GetNumberOfRacers__17cBonusGameManagerFi) -- how many racers a given bonus-game mode runs. Every entry
// is 8, but the OG really does index a five-entry table rather than returning a constant.
//
// **IT IS A STATIC, AND THE CALLING CONVENTION SAID SO BEFORE THE BODY DID** (t307): a bare `ret` with
// the argument at `[esp+0x18]` -- above the 0x14 frame -- means there is no `this`, which matches the
// oracle's `Fi` (one int, no implicit object) exactly.
//
// **THE 0x14 FRAME IS FIVE ints, AND THAT IS THE CHECKSUM.** The table has to be a REAL LOCAL ARRAY:
// naming five constant locals never produces stack slots (t209/t210 measured that axis dead); a value
// gets a slot when the compiler must MATERIALISE it (t211), and an initialised local array is exactly
// that. Returning a bare 8 would fold the whole function away.
//
// ⭐ The OG hoists the repeated 8 into one register (`mov eax,8`) and stores it five times, which is the
// tell that all five initialisers are the SAME value rather than five separate immediates.
int cBonusGameManager::GetNumberOfRacers(int mode)
{
    int racers[5] = { 8, 8, 8, 8, 8 };
    return racers[mode];
}

// ---------------------------------------------------------------------------------------------------
// cBonusGameManager::BonusGameGravity()  (OG 0x004954b0, 7 bytes; PS2 BonusGameGravity__17cBonusGameManagerFv
// @0x00284d60, 0x8) -- vtable slot 29. The default bonus-game gravity: just the global magnitude.
//
// ⭐⭐ **THIS IS AN ICF-FOLDED COMDAT BODY, AND FIVE VTABLES PROVE IT.** references_to 0x004954b0 returns
// 0x005343a8 / 0x005345e8 / 0x00534684 / 0x00534720 / 0x005347f4 -- the base plus CarCraze, LOM, Sandy and
// Adventurers, every subclass EXCEPT cArcticBonusGame, which overrides at 0x00495830. That is exactly the
// five compilands LR2.MAP lists a `.mwcats_BonusGameGravity__17cBonusGameManagerFv` COMDAT copy for.
//
// ⚠⚠ **THE `found in <compiland>` LIST IS NOT A CLASS'S FULL METHOD SET.** This method's `(func,multidef)`
// entry is homed to `Lego Car.cpp`, so enumerating `found in Bonus Games Common.cpp` never showed it --
// which is how t315 could call that compiland complete while this base virtual sat unrowed. The COMDAT
// copies are only visible on the `.mwcats_` lines. Same neighbourhood precedent as GetObjectSize
// 0x004954a0, which is likewise a multidef homed here.
//
// The global is the same 0x005790cc that ArcticBonusGame.cpp's Begin/Restart already store into f15c.
float cBonusGameManager::BonusGameGravity()
{
    return g_gravityMag5790cc;
}

void cBonusGameManager::InitCarriedHUDItems()
{
    cHUDPositions *items = &gTheGameManager.m_hudMgr->hudPositions;
    sPoint pos = *(const sPoint *)items->GetHUDPosition(0x47);
    sPoint size = *(const sPoint *)items->GetHUDPosition(0x48);
    int i;

    for (i = 0; i < 5; ++i) {
        cOverlay *o = ((cOverlay **)hud104)[i];
        o->SetTexturePage(texB);
        o->SetPosition(pos);
        o->SetSize(size);
        o->SetVisibility(0);
        float step = g_pt01_534564 + pos.x;
        pos.x = step + size.x;
    }
}
