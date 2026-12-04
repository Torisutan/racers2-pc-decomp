// Arctic Bonus Game.cpp — cArcticBonusGame (the Arctic-world bonus game). PS2 __vt @0x0039ee10.
// PC vtable 0x005343dc; pickup model bonus_arctic.md2. Backend base.

#include "BonusGames.h"
#include "BonusGamePickups.h"   // cBonusPickup::IgnoreRacerCollision 0x00496430 (plan row 39)

// The per-pickup-count gravity scale table BonusGameGravity() indexes, at 0x0054927c. ORACLE-NAMED:
// LR2.MAP lists `GravityMultiplier (object,global) found in Arctic Bonus Game.cpp`, this compiland.
extern const float GravityMultiplier[];
// DEFINED HERE because this IS the owner compiland LR2.MAP names. The VALUE is read out of the PC image
// at 0x0054927c: 24 bytes = 6 floats, exactly LR2.MAP's `.data` size, and the table has no WRITE xref, so
// the image bytes are real initialisers:
//   3f800000 3f800000 3f4ccccd 3e19999a 3f000000 be4ccccd
//   = 1.0, 1.0, 0.8, 0.6, 0.5, -0.2   (the scale goes negative on the last entry)
// BonusGameGravity indexes it with a RUNTIME index (GravityMultiplier[f78]), so MSVC still emits the OG's
// `fld [eax*4+disp]` against a reloc: defining the array does NOT fold the reference.
const float GravityMultiplier[6] = { 1.0f, 1.0f, 0.8f, 0.6f, 0.5f, -0.2f };   // 0x0054927c

// The two HUD indicator textures LoadTextures() opens, homed in src/data/StringConstants.cpp at the
// image VAs in the comments (text read out of docs/reference/LR2/'LEGO Racers 2.exe'; LR2.MAP has no
// symbol for a pooled literal, so the names are repo-local). The TEXT matters at runtime: an earlier
// draft passed "ball1.tga"/"ball0.tga", and a whole-image scan for those two returns 0 hits -- the OG
// opens neither, so the HUD indicator would never have appeared.
extern char g_balloon5492f8[];      // 0x005492f8  "Game Data\HUD\Bonus Games\PC\balloon.tga"
extern char g_balloonGrey5492c8[];  // 0x005492c8  "Game Data\HUD\Bonus Games\PC\balloon_grey.tga"


// cArcticBonusGame::cArcticBonusGame()  (OG FUN_00495680, 0x1c) -- base-construct, install vtable, point
// modelPath at the pickup model.
cArcticBonusGame::cArcticBonusGame()
{
    modelPath = "game data\\common\\models\\pickups\\bonus_arctic.md2";
}

// cArcticBonusGame::~cArcticBonusGame()  (OG FUN_004956c0, 0xb) -- trivial dtor (+ ??_G at FUN_004956a0).
cArcticBonusGame::~cArcticBonusGame()
{
}

// cArcticBonusGame::Begin(int)  (OG FUN_004956d0, PS2 Begin__16cArcticBonusGameFi) -- start the Arctic bonus
// game at difficulty `arg`: base begin, drop distance @+0x68 = arg?300:360, count(@+0x58)=8, mirror into @+0x64,
// f70=5, f94=1, and the Arctic gravity @+0x15c (global @0x5790cc). Body-confirmed vs OG bytes; twin of Restart.
void cArcticBonusGame::Begin(int arg)
{
    cBonusGameManager::Begin(arg);
    if (arg != 0)
        f68 = 300.0f;
    else
        f68 = 360.0f;
    // ⭐ THIS TAIL IS `Reset__16cArcticBonusGameFv`, ORACLE-NAMED AND ADDRESS-LESS (t318). Restart() below
    // ends in the identical five statements. **EXTRACTING IT INTO A REAL void Reset() WAS MEASURED AND
    // BROKE BOTH CALLERS** (Begin +7 instructions, Restart +6), so the block stays OPEN-CODED here. See
    // the note in BonusGames.h -- the name is recorded, the refactor is not.
    count = 8;
    f64 = f68;
    f70 = 5;
    f94 = 1;
    f15c = g_gravityMag5790cc;
}

// cArcticBonusGame::Restart()  (OG FUN_00495730, PS2 0x312590) -- base Restart, drop distance by difficulty,
// fixed count, plus the Arctic gravity value (f15c = global @0x5790cc).
void cArcticBonusGame::Restart()
{
    cBonusGameManager::Restart();
    if (f7c != 0) {
        f68 = 300.0f;
    } else {
        f68 = 360.0f;
    }
    // The same `Reset__16cArcticBonusGameFv` tail as Begin(int) above -- open-coded, see the note there.
    count = 8;
    f64 = f68;
    f70 = 5;
    f94 = 1;
    f15c = g_gravityMag5790cc;
}

// cArcticBonusGame::LoadTextures()  (OG FUN_00495780, PS2 0x312600) -- base LoadTextures, then the two
// balloon HUD indicators: the OG pushes 0x005492f8 ("balloon.tga", full colour) into texA(+0x84) and
// 0x005492c8 ("balloon_grey.tga") into texB(+0x80) -- the same full/grey pair the other per-world
// bonus games load (CCBonusGame "power crystals full/grey", SandyBonusGame "people full/grey").
void cArcticBonusGame::LoadTextures()
{
    cBonusGameManager::LoadTextures();
    texA = gpRenderer->LoadTexture(g_balloon5492f8, 0, -1, 1, 1);
    texB = gpRenderer->LoadTexture(g_balloonGrey5492c8, 0, -1, 1, 1);
}

// cArcticBonusGame::ProcessPickup(pickup)  (OG FUN_004957d0, PS2 0x312670) -- as Mars, but when the last
// pickup is collected (f78 hits f70) it also clears the +0x160/+0x164 pair.
void cArcticBonusGame::ProcessPickup(void *pickupV)
{
    sBonusPickup *pickup = (sBonusPickup *)pickupV;
    if (f78 < f70 && pickup->f180 == 1) {
        if (((cBonusPickup *)pickup)->IgnoreRacerCollision() == 0) {
            f78 = f78 + 1;
            if (f78 == f70) {
                f160 = 0;
                f164 = 0;
            }
            pickup->SetState(2, 0, 0);   // t300: was Collect(int,int,int) -- see BonusGames.h
            ((cPickupOwner *)objRef)->Notify();
        }
    }
}

// ---------------------------------------------------------------------------------------------------
// cArcticBonusGame::BonusGameGravity()  (OG 0x00495830, 0x11; PS2 BonusGameGravity__16cArcticBonusGameFv
// @0x00312720, 0x24) -- vtable slot 29, overriding the base 0x004954b0. On the ice the gravity is scaled
// by how many pickups you are carrying: GravityMultiplier[f78] * f15c.
//
// IDENTIFIED t316 BY TWO INDEPENDENT SIGNALS. (1) The oracle lists BonusGameGravity__16cArcticBonusGameFv
// as (func,global) found in Arctic Bonus Game.cpp, and it was the only unrowed func in that compiland's
// set besides StateActive. (2) The table this body indexes lives at 0x0054927c, and the SAME compiland's
// oracle entry names a data object `GravityMultiplier (object,global)` -- the name and the code agree
// without either being derived from the other.
//
// f78 is already documented as the pickup-collected counter that ProcessPickup just above bumps, so the
// index needs no new field: heavier load, different gravity.
float cArcticBonusGame::BonusGameGravity()
{
    return GravityMultiplier[f78] * f15c;
}

// ---------------------------------------------------------------------------------------------------
#include "PoolConstants.h"  // g_zero52f2f0 (0x0052f2f0 = 0.0f), g_one52f2d0 (0x0052f2d0 = 1.0f)
#include "Maths.h"          // Vector -- the marker position is COPIED as a struct
#include "NPCText.h"        // cNPCTextManager + g_npcTextMgr @0x554490; String24 comes with it
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// The racer's world position, slot 21. SAME TU-LOCAL VIEW BonusGamesCommon.cpp declares for exactly this
// reason: include/LegoRacer.h spells slot 21 `virtual void v21() {}`, and widening it there costs an
// 11-dir re-gate, so each TU that needs the pointer keeps a cast-only view. See the long note above
// cBonusGameManager::StateActive in BonusGamesCommon.cpp -- this is that precedent, not a new exception.
struct cArcticRacerView {
    virtual void r00(); virtual void r01(); virtual void r02(); virtual void r03(); virtual void r04();
    virtual void r05(); virtual void r06(); virtual void r07(); virtual void r08(); virtual void r09();
    virtual void r10(); virtual void r11(); virtual void r12(); virtual void r13(); virtual void r14();
    virtual void r15(); virtual void r16(); virtual void r17(); virtual void r18(); virtual void r19();
    virtual void r20();
    virtual Vector *Slot21();     // vtable +0x54 -- the racer's world position
};

// 0x005343d8 = 0.5f, INTEGER bit-copied into +0x6c (`mov eax,[..]; mov [..],eax`). A literal 0.5f would
// give an immediate store instead, so this MUST be spelled as a bare `extern float` -- spelling 2 of the
// three-spelling rule. Arctic's own pooled copy; the base's identical 0.5f lives at 0x0053456c.
extern float g_pt5_5343d8;   // 0x005343d8

// The gravity setter at 0x004a6020: writes the magnitude to 0x005790cc and the derived per-step scale
// (magnitude / 331.0f) to 0x00579118. UNROWED and with no oracle name yet -- LegoCar.cpp:1021 documents
// the same three-entry API (0x004a5fe0 / 0x004a6000 / 0x004a6020) without naming it either, so the name
// here is ADDRESS-TAGGED rather than invented. ⭐ It writes the very global BonusGameGravity() reads.
extern "C" void SetGravity4a6020(float magnitude);

// cArcticBonusGame::StateActive(float)  (OG 0x00495850, 0x1b4; PS2 StateActive__16cArcticBonusGameFf
// @0x00312750, 0x228) -- vtable slot 31, overriding the base at 0x004973c0. Runs the Arctic round clock,
// ends the round on time-out or on hitting the target score, re-prompts the loitering player, and once
// every pickup is collected runs a two-step outro: show the BONUS_ARC1 message, then a second later drop
// everything, restore the world gravity and clear the message.
//
// SIZE 0x1b4 MEASURED FROM THE BYTES: the last `ret 4` ends at 0x00495a04, then 12 bytes of 90-padding
// before the `jmp` thunk at 0x00495a10. THREE `ret 4` sites -- the epilogue is tail-duplicated.
//
// ⚠⚠ **REUSED THE BASE'S IDIOM, RE-READ ITS PREDICATE.** The base tests `f74 >= count`; the Arctic OG has
// `cmp eax,ecx; jnz` -- an EQUALITY. Copying the base line verbatim would have compiled, behaved almost
// identically, and been wrong. Same trap as t303.
//
// **THE FRAME IS THE CHECKSUM AGAIN**: 0x18 = ONE String24 (24 bytes), whose first 12 bytes are reused by
// the Vector in the disjoint loiter scope (`lea ecx,[esp+0x10]` after three pushes lands on the frame
// base). Same one-temporary-two-scopes shape as t314.
//
// The asymmetric dx/dy/v.z spelling below is INHERITED FROM THE BASE TWIN, not re-derived: the OG stores
// only the z difference back (`fst [esp+0xc]`, a dead store it keeps) while x and y stay on the FPU.
int cArcticBonusGame::StateActive(float dt)
{
    char *tp = (char *)this;

    f64 = f64 - dt;
    if (f64 < g_zero52f2f0) {
        f64 = 0.0f;
        field5c = 0;
        PrepareEndState(0x8b);
    }

    if (f74 == count) {
        field5c = 1;
        PrepareEndState(0x23);
    }

    if (f78 != 0) {
        Vector v = m_markerPos;
        Vector *p = ((cArcticRacerView *)racer)->Slot21();
        float dx = v.x - p->x;
        float dy = v.y - p->y;
        v.z = v.z - p->z;
        if (v.z * v.z + dy * dy + dx * dx < 500.0f) {
            *(float *)(tp + 0x6c) = *(float *)(tp + 0x6c) - dt;
            if (*(float *)(tp + 0x6c) < g_zero52f2f0) {
                *(float *)(tp + 0x6c) = g_pt5_5343d8;
                vslot30();               // slot 30 = DropPickup 0x004974f0 (see BonusGames.h)
            }
        }
    }

    if (f78 == f70) {
        // `fld [esp+0x20]; fadd [esi+0x160]` loads dt FIRST, so the source sum is spelled dt + f160.
        // `fst` (not `fstp`) keeps the value on the FPU for the switch arms -- that is a NAMED LOCAL.
        float t = dt + f160;
        f160 = t;
        switch (f164) {         // `sub eax,0; jz` then `dec eax; jnz` -- the VC6 switch idiom
        case 0:
            if (t > g_one52f2d0) {
                // ⭐ THE MANAGER IS HOISTED INTO A NAMED LOCAL BECAUSE THE OG PUTS IT IN A CALLEE-SAVED
                // REGISTER. It loads 0x00554490 into esi (killing `this`) BEFORE building the argument,
                // then does `mov ecx,esi`; that only happens if the pointer must survive the String24
                // ctor call, which clobbers ecx. Written as a direct `g_npcTextMgr->...` call VC6
                // evaluates the argument first and loads the pointer straight into ecx afterwards,
                // saving the `mov` -- one instruction shorter and wrong.
                f164 = 1;
                cNPCTextManager *mgr = gTheGameManager.m_npcTextMgr;
                mgr->StartNPCText(0, String24("BONUS_ARC1"), 7.5f, 0);
            }
            break;
        case 1:
            if (t > 8.5f) {
                vslot27();       // slot 27 = DropAllPickups 0x004975b0
                SetGravity4a6020(f15c);
                gTheGameManager.m_npcTextMgr->RemoveNPCText(0);
                f164 = 2;
            }
            break;
        }
    }

    return 1;
}
