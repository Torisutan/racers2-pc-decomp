// hud.cpp — cHUD (in-race heads-up display, one per player, named "HUD %d"). PS2 twin hud.cpp / cHUD.
// Backend base. Re-homed 2026-07-12 from the src/unknown/tu_0042e060.cpp placeholder (was cUnk530788):
// vtable 0x00530788 is cHUD::__vt, so FUN_0042e060 is ~cHUD (its own placeholder note predicted this).
//
// PC anchor (Ghidra): cObject-derived game object, ctor 0x0042dfa0 = cHUD::cHUD(sInitHUD*) (installs vtable
// 0x00530788, size 0x208, created per-racer by cHUDManager setup 0x00432f80 via the "HUD %d" name-format).
// NOTE: the PC DX8 HUD implementation diverges heavily from the PS2 one (see memory camera-hud-scout) — only
// the destructor pair is reconstructed here so far.

#include "Hud.h"
#include "Font.h"       // cLegoFontManager + g_legoFontMgr @0x005544c4 (m_fonts[4] font-slot array)
#include "CheckPoint.h" // cCheckPointObjectInfo (cHUD+0x68, cLegoRacer+0x120): lap, flags, lap timer
#include "LegoRacer.h"  // cLegoRacer (cHUD+0x64): m_checkPointInfo +0x120, m_mobile +0x1e8
#include "LapTimer.h"   // cTimerText(float, unsigned char) @0x004c1650 -- formats a time as "MM:SS.CC"
#include "GameData.h"   // gpGameData @0x0053e3bc + gpRaceData @0x0053e3c0
#include "BattleManager.h"   // cBattleManager::GetFightPosition (0x00406980) -- race position in battle mode
#include "StoryControl.h"   // RaceData() typed gpRaceData view; cStoryManager award members
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "Maths.h"

// 0x00431ef0 [inferred]. The surviving PC copy follows UpdateCPArrow, which calls it.
float Vector::Dot(const Vector &v) const
{
    return v.z * z + v.y * y + v.x * x;
}

// A 20-byte position-icon record: cHUD::UpdateRacePosition copies one (indexed by finishing place) out of
// the overlay-texture manager's table @g_overlayTexMgr+0x25c into the position-icon overlay's +0x30.
// (sHudPosIcon retired 03.12.2026: the record is sOverlayTexture, cOverlay::texture / cOverlayTextureManager::m_tex.)

// cHUD::SetRecordText()  (OG 0x00430d20, 0x1b9 bytes; PS2 SetRecordText__4cHUDFv @0x0033b340) — when the
// session is in the record-attack sub-state (*(int*)(gpRaceData+8)==5), (re)build the two on-screen record
// widgets: the holder-name text @this+0xa0 and the time text @this+0xa4. Font (g_legoFontMgr slot 3), layer,
// HUD-position layout (elements 0x23/0x24/0x1e) and scale are applied to both; the best-lap record for the
// current track/mode (gpRaceData +0xc/+0x10) is fetched from cBestTimes @gpGameData+0x244, its time formatted
// via cTimerText onto the time widget and its name onto the name widget. The name scale is shrunk to fit when
// the two positions are closer than one element's width, and the name is cleared then re-shown iff time>=0.
void cHUD::SetRecordText()
{
    if (RaceData()->m_gameMode == 5) {
        cFont *font = (cFont *)gTheGameManager.m_fontMgr->m_fonts[3];
        m_texts[12]->SetFont(*font);
        m_texts[13]->SetFont(*font);
        m_texts[12]->SetLayer(4);
        m_texts[13]->SetLayer(4);
        cHUDManager *m = this->manager;
        sPoint pos1 = *(sPoint *)m->hudPositions.GetHUDPosition(0x23);
        m = this->manager;
        sPoint pos2 = *(sPoint *)m->hudPositions.GetHUDPosition(0x24);
        m_texts[12]->SetPosition(pos1, -1);
        m_texts[13]->SetPosition(pos2, -1);
        m = this->manager;
        float scale = *(float *)m->hudPositions.GetHUDPosition(0x1e);
        m_texts[12]->SetScale(scale);
        m_texts[13]->SetScale(scale);
        sBestTime rec = *gpGameData->m_bestTimes.GetBestLapTime(RaceData()->m_world, RaceData()->m_track);
        cTimerText tt(rec.time, 0x3a);
        m_texts[13]->SetText((unsigned char *)&tt, 0xc, 0.0f);
        m_texts[12]->SetText((unsigned short *)&rec, 8, 0.0f);
        float thr = m_texts[12]->cachedWidth;
        float diff = pos2.x - pos1.x - 0.01f;
        if (thr > diff)
            scale = diff / thr * scale;
        m_texts[12]->SetScale(scale);
        m_texts[12]->SetText(-1, 0, 0.0f);
        if (rec.time >= 0.0f)
            m_texts[12]->SetText((unsigned short *)&rec, 8, 0.0f);
    }
}

// cHUD::UpdateRacePosition()  (OG 0x00430ee0, 0x7c bytes; PS2 UpdateRacePosition__4cHUDFv @0x0033b570) —
// unless the session is in the record-attack sub-state (gpRaceData+8==5), refresh the on-screen race/battle
// position: the finishing place comes from cBattleManager::GetFightPosition(ownerRacer) in battle mode
// (gpRaceData+8==3) else from the tracked entity's +0x3c. The 20-byte position-icon texture record for that
// place (overlay-texture table @g_overlayTexMgr+0x25c, stride 0x14) is copied into the icon overlay (@this+0xe8)
// at +0x30, the icon is made visible, and the ordinal-suffix string (GetSTNDTHTextID) is set on the position
// text @this+0x9c.  The battle-mode receiver is g_battleMgr @0x00554478 (the cBattleManager singleton;
// the OG loads [0x00554478] into ECX at 0x00430efb before `call 0x00406980`). It used to be spelled here
// as a cast off a second cHUDManager -- HUD.h's invented `g_bgHudManager`; the cast is gone (renamed
// 2026-10-16, packet docs/evidence/hud/evidence-00554478-singleton-2026-10-16.md).
//
// REIMPLEMENTED (not blessed): behaviourally exact, 83.3% skel / 100% CF (base=sp5=rtm). The whole residual
// is register COLOURING the toolchain won't reproduce -- identical skeleton, ops, offsets and order, but the OG
// colours {arg->edx, tracked-temp->eax, g_overlayTexMgr->edx, place*5->ecx} where our VC6 picks a different
// permutation. Steering the arg / id through temps shifts the colouring without landing it (id-temp: 78.6->83.3;
// arg-temp: worse). A deep reg-alloc floor.
void cHUD::UpdateRacePosition()
{
    int mode = RaceData()->m_gameMode;
    if (mode != 5) {
        int place;
        if (mode == 3)
            place = gTheGameManager.m_battleMgr->GetFightPosition((cLegoRacer *)this->ownerRacer);
        else
            place = *(int *)((char *)this->trackedEntity + 0x3c);
        m_overlays[13]->texture = gTheGameManager.m_overlayTextureMgr->m_tex[30 + place];   // +0x25c = record 30
        m_overlays[13]->SetVisibility(1);
        int id = this->GetSTNDTHTextID(place);
        m_texts[11]->SetText(id, 8, 0.0f);
    }
}

// cHUDManager::GetObjectSize()  (OG 0x00432e80, 6B) — sizeof cHUDManager (vtable slot). PS2 twin
// cHUDManager::GetObjectSize @0x33e740. `mov eax,imm; ret` is opt/backend-invariant.
int cHUDManager::GetObjectSize() { return 0x3f4; }

// cHUDManager::NotifyBonusHasBeenAwarded()  (OG 0x00433130) -- run the per-HUD upgrade re-scan on
// every HUD that is not already ended.
//
// **pc_size DETERMINED THIS TICK: the row carried 0x0 (one of the 61 genuinely unsized). Byte
// accounting gives 0x2d -- 22 instructions to a `ret` at +0x2c, then THREE `nop` padding bytes, and
// the next function begins at +0x30 = 0x00433160, which is ALREADY ROWED as
// cGreenHudArrowThing::InitialiseObject. The boundary is confirmed from both sides.**
//
// **THE BODY IS cHUDManager::ClearAllHUDs (28x) WITH ONE CALLEE CHANGED.** Same +0x58 array, same
// count @+0x60, same `mode != 7` guard, same hoisted index, same shrink-wrapped esi, same re-read of
// the count in the loop condition. Written by copying that function's shape, not by re-deriving it.
void cHUDManager::NotifyBonusHasBeenAwarded()
{
    int i = 0;
    if (m_numHUDs > 0) {
        cHUD **p = m_huds;
        do {
            if ((*p)->m_mode != 7)
                (*p)->SetUpCarUpgrades();
            i++;
            p++;
        } while (i < m_numHUDs);
    }
}

// cHUD::EndHUD()  (OG 0x0042f600, 0x11 = 6 insns; the row's own 21l note records the same body, and
// the size is CONFIRMED by byte accounting -- 6 instructions summing to 0x11, then fifteen `90`s).
// Blank the HUD, then mark it ended.
//
// **THE MODE CONSTANT IS 7, READ FROM THE BYTES (`c7 4658 07000000`) rather than from the masked
// rendering -- and it is the SAME 7 that cHUDManager::ClearAllHUDs tests against to skip HUDs already
// ended (28x). Two functions, one constant, agreeing.**
//
// SHAPES: (1) `this` is saved in a CALLEE-SAVED register across the ClearHUD call (`push esi` /
// `mov esi,ecx` ... `pop esi`), because the store needs it after the call clobbers ecx; (2) the store
// follows the call, not precedes it; (3) one exit.
void cHUD::EndHUD()
{
    ClearHUD();
    m_mode = 7;
}

// cHUD::ClearHUD()  (OG 0x00432d90, 0x6e = 44 insns, no padding -- CONFIRMED by byte accounting) --
// blank the 17 text slots @+0x70, hide the 59 overlay slots @+0xb4 (the two arrays are ADJACENT:
// 0x70 + 17*4 == 0xb4), then re-hide the map arrow object @+0x1a0.
//
// SHAPES PINNED FROM --dump-og:
//  (1) TWO DOWN-COUNTING LOOPS (`mov edi,17` / `dec edi` / `jnz`, then 59) each walking a 4-byte
//      cursor, with the entry null-checked so only the CALL is skipped, not the advance.
//  (2) **THE THREE CALLEE-SAVED POPS HAPPEN BEFORE THE TAIL BLOCK** -- the arrow-flag work uses no
//      callee-saved register, so `pop edi/esi/ebx` is emitted the moment the loops finish and all
//      THREE of the tail's exits share ONE bare `ret`.
//  (3) **THE TAIL IS THE SAME BITFIELD IDIOM cHUDManager::SetHUDArrowEnabled USES BELOW**, on the
//      same +0x1a0 object and the same `| 0x2000000`, with the enable flag folded to the constant 1.
//      Copied from that sibling rather than re-derived.
//  (4) **THE OG'S FINAL `or eax,0x2000000` ARM IS DEAD CODE**: `or al,8` immediately precedes
//      `test al,8`, so the branch is always taken and the second store can never run. That is what
//      the sibling's source shape generates once the flag is constant, and rule 18 says a latent
//      quirk in the OG is REPRODUCED, not corrected.
void cHUD::ClearHUD()
{
    cTextString **t = m_texts;
    int i = 17;
    do {
        if (*t != 0)
            (*t)->SetText(-1, 0, 0.0f);
        t++;
    } while (--i);

    cOverlay **o = m_overlays;
    int j = 59;
    do {
        if (*o != 0)
            (*o)->SetVisibility(0);
        o++;
    } while (--j);

    cObject *obj = m_arrow;
    if (obj != 0) {
        if ((obj->m_objControl >> 3 & 1) != 1) {
            unsigned v = 1u << 3 | obj->m_objControl & 0xfffffff7;
            obj->m_objControl = v;
            if ((v & 8) == 0)
                obj->m_objControl = v | 0x2000000;
        }
    }
}

// cHUD::SetOverlayCameraType(int)  (OG 0x004302c0, 0x40 bytes; PS2 SetOverlayCameraType__4cHUDFi
// @0x0033a4b0, 88 B) -- stamp the camera-type word onto every widget this HUD owns, so the whole HUD
// renders through the right camera. Walks the SAME two arrays as ClearHUD but in the opposite order:
// first the 59 overlays @+0xb4 (field at cOverlay+0x50), then the 17 text strings @+0x70 (field at
// cTextString+0x238). Both walks null-check the slot, as ClearHUD's do -- the arrays are sparse.
// The loop shape is copied from the byte-matched ClearHUD rather than re-derived.
void cHUD::SetOverlayCameraType(int type)
{
    cOverlay **o = m_overlays;
    int i = 59;
    do {
        if (*o != 0)
            (*o)->cameraType = type;
        o++;
    } while (--i);

    cTextString **t = m_texts;
    int j = 17;
    do {
        if (*t != 0)
            (*t)->scalingEnabled = type;   // the same camera-type word; cTextString::Render doubles a scale when != 0
        t++;
    } while (--j);
}

// cHUDManager::ClearAllHUDs()  (OG 0x00433090, 0x2d = 22 insns, no padding -- CONFIRMED by byte
// accounting) -- walk the same sub-object array @+0x58 (count @+0x60) FORWARD and end every HUD that is
// not already ended.
//
// **THE GUARD IS SELF-EXPLAINING ONCE THE CALLEE IS KNOWN: 0x0042f600 is cHUD::EndHUD, ALREADY ROWED,
// and its recorded body sets the mode word @+0x58 to 7. So `if (mode != 7) EndHUD();` is exactly
// "skip the ones already ended" -- the constant in the `cmp` and the constant EndHUD writes are the
// same 7, which is what makes the reading certain rather than plausible.**
//
// SHAPES PINNED FROM --dump-og:
//  (1) **THE INDEX IS ZEROED ABOVE THE GUARD** (`xor edi,edi` precedes the count test), so `i` is
//      declared before the `if` -- the 28p hoisted-induction lever. The named FALSIFIER is that
//      declaring `i` inside the block would sink the `xor` below the `cmp`.
//  (2) ESI IS SHRINK-WRAPPED: the count guard's `jle` lands on `pop edi`, NOT `pop esi`, because esi
//      is pushed only inside the loop block -- the 28o unequal-pop-count signature.
//  (3) THE COUNT IS RE-READ at the bottom of every pass, not cached in a register.
//  (4) The cursor walks by 4 with a separate index (28a/28d), exactly as the two sibling loops in
//      this TU already do.
void cHUDManager::ClearAllHUDs()
{
    int i = 0;
    if (m_numHUDs > 0) {
        cHUD **p = m_huds;
        do {
            if ((*p)->m_mode != 7)
                (*p)->EndHUD();
            i++;
            p++;
        } while (i < m_numHUDs);
    }
}

// cHUDManager::ShutDownObject()  (OG 0x00433000, 0x48 bytes; PS2 0x0033e1b0, vtable slot 7) — walk the sub-object
// array @+0x58 (count @+0x60) BACKWARD, shutting each down (vtable slot 7) and scalar-deleting it (slot 0, null-
// checked); release this HUD's texture set (@+0x3d0) through the overlay-texture-manager singleton; run the base.
void cHUDManager::ShutDownObject()
{
    int i = m_numHUDs - 1;
    if (i >= 0) {
        cHUD **p = &m_huds[i];
        int n = i + 1;
        do {
            (*p)->objSlot7();   // cObject slot 7 = ShutDownObject (virtual)
            delete *p;          // virtual dtor: the ??_G slot-0 call, null-guarded
            p--;
            n--;
        } while (n != 0);
    }
    gTheGameManager.m_overlayTextureMgr->RemoveHUDTextures(m_mapMode);
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cHUD::GetObjectSize()  (OG 0x004472f0, 6B) — sizeof cHUD (vtable slot). PS2 twin cHUD::GetObjectSize @0x33e750.
int cHUD::GetObjectSize() { return 0x208; }

// cHUD::ShutDownObject()  (OG 0x0042f3f0, 0xb0 bytes; PS2 0x003391a0, vtable slot 7) — stop the HUD sound (@+0x1fc,
// slot 15), free the 59 overlay elements (@+0xb4..+0x19c, backward, null-checked) and the 17 text strings
// (@+0x70..+0xb0, backward, unconditional), tear down the sub-object @+0x1a0 (slot 7 then slot 0), then base.
void cHUD::ShutDownObject()
{
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    if (m_sound != 0) {
        ss->StopSound(m_sound);
        m_sound = 0;
    }
    cOverlay **p1 = &m_overlays[58];
    int i = 0x3b;
    do {
        if (*p1 != 0) { (*p1)->Free(); *p1 = 0; }
        p1--;
        i--;
    } while (i != 0);
    cTextString **p2 = &m_texts[16];
    int j = 0x11;
    do {
        (*p2)->Free();
        *p2 = 0;
        p2--;
        j--;
    } while (j != 0);
    cObject *sub = m_arrow;
    if (sub != 0) {
        sub->objSlot7();
        delete m_arrow;
    }
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cHUD::GetSTNDTHTextID(int)  (OG 0x00432e00, 0x38 bytes; PS2 0x0033ddf0) — map a finishing place to the
// ordinal-suffix string id: 1->0x28 (st), 2->0x29 (nd), 3->0x2a (rd), 4+ ->0x27 (th), else -1. Pure int
// logic (no DX8), body-identical to the PS2 twin. `this` unused.
int cHUD::GetSTNDTHTextID(int place)
{
    int id = -1;
    if (3 < place)
        return 0x27;
    if (place == 3)
        return 0x2a;
    if (place == 2)
        return 0x29;
    if (place == 1)
        id = 0x28;
    return id;
}

void operator delete(void* p);                  // 0x004a41b0

extern int cHUD_vtable;                          // 0x00530788 (cHUD::__vt); reloc-masked in the match

// cHUD::~cHUD()  (real destructor, OG 0x0042e060, 0xa bytes) — reset vptr to cHUD's vtable, tail-call the
// core-object base dtor. #pragma auto_inline(off) keeps it out-of-line so the ??_G thunk below emits a real
// masked-reloc CALL to it (rather than inlining the vtable store).
#pragma auto_inline(off)
cHUD::~cHUD()   // 30.11.2026: real dtor -- compiler-emitted vptr restore + base-dtor tail jump
{
}
#pragma auto_inline(on)

// cHUD::~cHUD() [scalar deleting destructor]  (??_G, OG 0x0042e040, 0x1e bytes)
// MSVC compiler thunk for the heap-`delete`d polymorphic cHUD: run the real dtor (0x0042e060), then free via
// operator delete when the deleting flag (bit0) is set. /O2. See docs/ai/kickoff-scalar-deleting-dtor-mining.md.
void* cHUD::ScalarDeletingDtor(char flags)
{
    this->cHUD::~cHUD();   // qualified: the direct call the ??_G thunk makes
    if (flags & 1)
        operator delete(this);
    return this;
}

// cHUDManager::~cHUDManager()  (OG 0x00432eb0, 0x0b bytes) — restore the vtable (0x00530940) @+0 then
// tail-call (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps it out-of-line so the ??_G thunk
// emits a real masked-reloc CALL.
extern int cHUDManager_vtable;                  // 0x00530940 (cHUDManager::__vt)
#pragma auto_inline(off)
cHUDManager::~cHUDManager()   // 30.11.2026: real dtor (see ~cHUD)
{
}
#pragma auto_inline(on)

// cHUDManager::~cHUDManager() [scalar deleting destructor]  (??_G, OG 0x00432e90, 0x1e bytes)
// Same ??_G thunk shape; real dtor 0x00432eb0 (declared-only RealDtor -> masked reloc), /O2.
// See docs/ai/kickoff-scalar-deleting-dtor-mining.md.
void* cHUDManager::ScalarDeletingDtor(char flags)
{
    this->cHUDManager::~cHUDManager();   // qualified: the direct call the ??_G thunk makes
    if (flags & 1)
        operator delete(this);
    return this;
}

#include "Textures.h"   // cMatPropBlock / cMaterialProps -- the 0x4c prop block this builds on the stack

// The four-float colour component the material prop block is written in terms of. [inferred] and
// .cpp-LOCAL: LR2.MAP attests no name for it, and the block itself is modelled opaquely (cMatPropBlock =
// int w[19]), so naming this on the shared header would claim a layout the oracle does not give us.
// It exists because the OG builds each component as a TEMPORARY in the outgoing-argument area and then
// copies it out field-by-field -- the `mov [esp+K],imm / mov reg,[esp+K] / mov [dest],reg` dance that
// makes up two thirds of this function. A plain scalar store would emit `mov [dest],imm` instead.
struct sMatColour4 {
    float r, g, b, a;
    sMatColour4(float r_, float g_, float b_, float a_) : r(r_), g(g_), b(b_), a(a_) {}
};

// The stack record this function fills is a 0x58-byte cMaterialProps. This is a deliberate .cpp-LOCAL
// view (the same 0x58 total, spelled field by field) and NOT a by-value embed of the spine struct, so
// it is SIZE-INDEPENDENT of include/Textures.h -- measured: adding the spine's field_54 did not change
// this TU's codegen by one byte (verify_tu/audit_bytematch --dir src/hud identical before/after).
// `tail` here is the same +0x54 dword the spine now names field_54; the OG stores 0 to it at this slot.
// (cMaterialProps itself is 0x58 -- ATTESTED, see include/Textures.h. The old comment called it 0x54,
// which predated that attestation.)
// Its constructor accounts for the three stores the OG makes BEFORE the base call.
struct sArrowMatProps {
    cMatPropBlock props;    // +0x00  (0x4c)
    char          name[8];  // +0x4c
    int           tail;     // +0x54
};

// cGreenHudArrowThing::InitialiseObject()  (OG 0x00433160, 0x14e bytes; vtable 0x00530830 slot 4;
// PS2 0x0033e490) — run the cGeneralMobile base init, then build a material property record on the stack
// and register it with the renderer, keeping the handle at +0x18c. That handle is exactly what the
// byte-matched sibling ShutDownObject below hands back to cRenderer::UnloadMaterial, which is what pins
// the +0x18c field and this function's purpose.
// The record is four RGBA colour components -- ambient 0, then 2.0, 0.5 and 0.75 across the board --
// followed by the scalar at +0x40 (10.0f), a zero at +0x44 and 7 at +0x48. Straight-line: no branches at
// all, and not one x87 instruction; every float reaches the stack as an integer bit pattern.
void cGreenHudArrowThing::InitialiseObject()
{
    sArrowMatProps m;

    m.props.w[18] = 0;
    m.tail = 0;
    m.name[0] = 0;

    ((cGeneralMobile *)this)->InitialiseObject();   // cGeneralMobile::InitialiseObject 0x004bced0 (byte-DONE)

    *(sMatColour4 *)((char *)&m + 0x00) = sMatColour4(0.0f, 0.0f, 0.0f, 0.0f);
    *(sMatColour4 *)((char *)&m + 0x10) = sMatColour4(2.0f, 2.0f, 2.0f, 2.0f);
    *(sMatColour4 *)((char *)&m + 0x20) = sMatColour4(0.5f, 0.5f, 0.5f, 0.5f);
    *(sMatColour4 *)((char *)&m + 0x30) = sMatColour4(0.75f, 0.75f, 0.75f, 0.75f);
    *(float *)((char *)&m + 0x40) = 10.0f;
    *(int *)((char *)&m + 0x44) = 0;
    *(int *)((char *)&m + 0x48) = 7;

    m_material = gpRenderer->LoadMaterial((cMaterialProps *)&m, 1);
}

// cGreenHudArrowThing::ShutDownObject()  (OG 0x004332b0, 0x1e bytes; slot 7; PS2 0x0033e540) — free the
// arrow's material handle (@+0x18c) via the renderer, then tail into the cGeneralMobile base teardown.
void cGreenHudArrowThing::ShutDownObject()
{
    gpRenderer->UnloadMaterial(m_material);
    cGeneralMobile::ShutDownObject();  // cGeneralMobile::ShutDownObject PC 0x004bcef0 / PS2 0x00303760
}

// cGreenHudArrowThing::SetZTesting(int)  (OG 0x00433400, 0x80 bytes; PS2 0x0033e6b0) — walk every mesh in the
// arrow's render model (@this+0x48 -> model @+8) and, for each vertex (stride 0x3c), set/clear the z-test flag
// bit 3 (@+6, enabled==0 -> set) and write the object's z value (@+0x18c) into the vertex's z field (@+4).
void cGreenHudArrowThing::SetZTesting(int enabled)
{
    int model = *(int *)(*(int *)((char *)this + 0x48) + 8);
    int count = *(int *)(model + 0x20);
    if (count > 0) {
        int i = 0;
        do {
            int record = *(int *)(model + 0xc) + i;
            int n = *(int *)(record + 8);
            if (n > 0) {
                unsigned short *p = (unsigned short *)(*(int *)(record + 0x10) + 6);
                do {
                    n--;
                    *p = *p & 0xfff7 | (unsigned short)((enabled == 0) * 8);
                    p[-1] = (unsigned short)*(int *)((char *)this + 0x18c);
                    p += 0x1e;
                } while (n != 0);
            }
            i += 0x14;
            count--;
        } while (count != 0);
    }
}

// cHUDManager::SetHUDArrowEnabled(cLegoRacer*, int)  (OG 0x004330c0, 0x70 bytes; PS2 0x0033e350) — find the
// per-racer HUD entry (array @+0x58, count @+0x60; each entry's owner racer is @+0x64) for `racer`, then on
// its green arrow object (@entry+0x1a0) flip the z-test flag bit 3 (@obj+8) to match `enabled` (enabled==0 =>
// set). When enabling, also set the always-on-top bit (0x2000000). No-op if already in the desired state.
void cHUDManager::SetHUDArrowEnabled(cLegoRacer *racer, int enabled)
{
    // RE-TESTED 2026-08-13 (tick 13z) AND REVERTED. The dead-flag-block lever that byte-matched four other
    // functions (13v/13w/13x/13y) does NOT help here, and the row had already said so: "Hoisting the
    // (enabled==0) temp made it WORSE (68.8%)". Applying the proven form -- cached flags word, named
    // `b = (enabled == 0)`, explicit `& 1` -- measured 68.1% under the PINNED backend (pack), reproducing
    // that recorded result almost exactly. It does lift `base` from 78.3% to 88.2%, but base is not what
    // this row is pinned to, and under base the whole remaining residual is the loop peel.
    // BACKEND SWEEP 2026-08-13: base/sp5/rtm 88.2% skel / 75.0% CF (47 OG vs 46 ours, first iteration
    // peeled); pack/pack5 68.1% skel / **100.0% CF** at 47 vs 47, residual REGISTER_ALLOC 11 + LOGIC 4.
    // pack reaching 100% control-flow is the documented signature of a LOOP-ROTATION SOURCE-SHAPE FLOOR.
    // The form below is the better one on the pinned backend; left as it was.
    int i = 0;
    if (*(int *)((char *)this + 0x60) > 0) {
        int *p = (int *)((char *)this + 0x58);
        do {
            if (*(int *)(*p + 100) == (int)racer)
                goto found;
            i++;
            p++;
        } while (i < m_numHUDs);
        return;
    found:
        int obj = *(int *)(*(int *)((char *)this + 0x58 + i * 4) + 0x1a0);
        if (obj != 0) {
            if ((*(unsigned int *)(obj + 8) >> 3 & 1) != (unsigned)(enabled == 0)) {
                unsigned u = (unsigned)(enabled == 0);
                unsigned v = u << 3 | *(unsigned int *)(obj + 8) & 0xfffffff7;
                *(unsigned int *)(obj + 8) = v;
                if ((v & 8) == 0)
                    *(unsigned int *)(obj + 8) = v | 0x2000000;
            }
        }
    }
}

#include "StoryControl.h"   // cGoldenBrickAwards (embedded in cStoryManager @+0x1df4) + g_storyMgr
#include "String24.h"       // the 24-byte scratch buffer the counter is formatted into

extern "C" int sprintf(char *buf, const char *fmt, ...);   // statically-linked CRT

// cHUD::UpdateGoldenBrick()  (OG 0x004321f0, 0x6f bytes; PS2 UpdateGoldenBrick__4cHUDFv 0x33cd70)
// -- refresh the golden-brick counter text as "collected/total". Does nothing outside a live session
// (gpRaceData+4 null).
//
// NAME CORROBORATED BY CALLEES rather than by the body: 0x00410cb0 is the byte-matched
// cGoldenBrickAwards::GetNumGoldenBricks and 0x004b3b70 is the byte-matched cTextString::SetText.
//
// THE AWARDS OBJECT IS COPIED BY VALUE. The OG loads the two dwords at g_storyMgr+0x1df4/+0x1df8 into a
// local 8-byte temp and calls GetNumGoldenBricks on THAT (`lea ecx,[esp+8]`), not on the manager's copy --
// cGoldenBrickAwards is a value class, so the copy must stay in the source or the two loads disappear.
// The total is the literal 0x23 (35).
void cHUD::UpdateGoldenBrick()
{
    if (RaceData()->m_storyActive == 0)
        return;

    cGoldenBrickAwards awards = gTheGameManager.m_storyMgr->m_current.m_goldenBricks;
    int n = awards.GetNumGoldenBricks();

    String24 buf;
    sprintf(buf.d, "%d/%d", n, 0x23);
    m_texts[16]->SetText((unsigned char *)buf.d, 0xc, 0.0f);
}

// cHUD::SetUpCarUpgrades()  (OG 0x00430090, 0x22e bytes; PS2 SetUpCarUpgrades__4cHUDFv @0x0033a190,
// 788 B) -- (re)build the three car-upgrade readouts: per upgrade type, a bonus-count text widget
// (slots +0x74/+0x78/+0x7c) and an icon overlay (slots +0xb4/+0xb8/+0xbc). Called from SetUpHUD
// 0x0042f620 while the HUD is built, and from cHUDManager::NotifyBonusHasBeenAwarded 0x00433130 when
// a bonus lands -- the two moments the readout can go stale.
//
// SHAPES: (1) cCarUpgradeAwards is a VALUE class, so the copy out of g_storyMgr+0x1dfc must stay in
// the source or the `lea ecx,<local>` receivers collapse into direct loads -- the same rule
// UpdateGoldenBrick above records for cGoldenBrickAwards. (2) BOTH 3-iteration loops dispatch on the
// index with a SWITCH, not arithmetic: the OG emits `dec eax / jz` chains, and in the second loop the
// texture index (0/2/4, plus a conditional +1) is not an affine function of the slot index anyway.
// (3) The icon copy is a 20-byte struct assignment (`rep movsd` with ecx=5) out of the overlay-texture
// manager's table at +4, indexed by texture number -- the same sHudPosIcon idiom UpdateRacePosition
// uses against the +0x25c table.
void cHUD::SetUpCarUpgrades()
{
    if (RaceData()->m_storyActive != 0) {
        cCarUpgradeAwards awards = gTheGameManager.m_storyMgr->m_current.m_carUpgrades;
        cFont *font = (cFont *)gTheGameManager.m_fontMgr->m_fonts[3];

        m_texts[1]->SetFont(*font);
        m_texts[2]->SetFont(*font);
        m_texts[3]->SetFont(*font);
        m_texts[1]->SetLayer(4);
        m_texts[2]->SetLayer(4);
        m_texts[3]->SetLayer(4);

        char buf[16];
        int i = 0;
        do {
            int slot, type;
            switch (i) {
            case 1:  slot = 2; type = 1; break;
            case 2:  slot = 3; type = 2; break;
            default: slot = 1; type = 0; break;
            }
            sprintf(buf, "%d", awards.GetNumCarBonuses(type));
            m_texts[slot]->SetText((unsigned char *)buf, 4, 0.0f);
            i++;
        } while (i < 3);

        cHUDManager *m;
        sPoint p;
        sPoint *q;

        m = this->manager;
        p = *(sPoint *)m->hudPositions.GetHUDPosition(0);
        m = this->manager;
        q = (sPoint *)m->hudPositions.GetHUDPosition(0x29);
        p.x += q->x;
        p.y += q->y;
        m_texts[1]->SetPosition(p, -1);

        m = this->manager;
        p = *(sPoint *)m->hudPositions.GetHUDPosition(2);
        m = this->manager;
        q = (sPoint *)m->hudPositions.GetHUDPosition(0x2a);
        p.x += q->x;
        p.y += q->y;
        m_texts[2]->SetPosition(p, -1);

        m = this->manager;
        p = *(sPoint *)m->hudPositions.GetHUDPosition(4);
        m = this->manager;
        q = (sPoint *)m->hudPositions.GetHUDPosition(0x2b);
        p.x += q->x;
        p.y += q->y;
        m_texts[3]->SetPosition(p, -1);

        int j = 0;
        do {
            int idx, tex, type;
            switch (j) {
            case 1:  idx = 1; tex = 2; type = idx; break;
            case 2:  idx = 2; tex = 4; type = idx; break;
            default: tex = 0; idx = 0; type = 0; break;
            }
            if (awards.HasCarUpgrade(type) == 0)
                tex++;
            m_overlays[idx]->texture = gTheGameManager.m_overlayTextureMgr->m_tex[tex];
            m_overlays[idx]->SetVisibility(1);
            j++;
        } while (j < 3);
    }
}

// cHUD::UpdateRaceTimes()  (OG 0x00430ad0, 0xad bytes; PS2 UpdateRaceTimes__4cHUDFv 0x33b040)
// -- refresh the three race-time readouts (race time, current lap, and best lap) from the lap timer
// reached through this->+0x68 -> +0x40.
//
// NAME CORROBORATED BY CALLEES, all independently byte-matched: cTimerText::cTimerText 0x004c1650,
// cTimerText::ConvertTimeToText 0x004c16a0, cHUDPositions::GetHUDPosition 0x0042dd40 and
// cTextString::SetText 0x004b3b70.
//
// TWO ORDERING FACTS, both taken from the OG rather than tidied:
//   * The if/else chain tests i==1 FIRST, then i==2, with i==0 as the trailing else -- that is the
//     emitted-block order, so it is written that way here.
//   * The destination text slot is a LITERAL PER BRANCH (5, 7, 9), not an expression: the OG does
//     `mov esi,5` / `mov esi,7` / `mov esi,9` inside each arm and indexes [this + esi*4 + 0x70].
//     Writing it as 5 + 2*i would compute where the OG loads a constant.
void cHUD::UpdateRaceTimes()
{
    cLapTimer *lap = trackedEntity->m_timer;

    cTimerText tt(0.0f, 0x3a);   // ':' separator
    manager->hudPositions.GetHUDPosition(0x1e);

    int i = 0;
    do {
        // A SWITCH, not an if/else chain: the OG dispatches with `mov eax,ebx; dec eax; jz ...`, the
        // documented decrement-and-test signature MSVC emits for a switch over small consecutive values.
        // An if/else chain emits `cmp ebx,1` instead and diverges from instruction 17 onward.
        float v;
        int slot;
        switch (i) {
        case 1:
            v = lap->m_lapTime.fraction + lap->m_lapTime.whole;
            slot = 7;
            break;
        case 2:
            // `slot = 9` is assigned in BOTH arms on purpose: the OG emits `mov esi,9` twice, once per
            // path. Hoisting it above the if emits it once and loses an instruction.
            if (lap->m_numBest == 0) {
                v = 0.0f;
                slot = 9;
            } else {
                slot = 9;
                v = *lap->m_bestTimes;
            }
            break;
        default:
            v = lap->m_raceTime.fraction + lap->m_raceTime.whole;
            slot = 5;
            break;
        }
        tt.ConvertTimeToText(v);
        m_texts[slot]->SetText((unsigned char *)&tt, 0xc, 0.0f);
        i++;
    } while (i < 3);
}

// The object the bonus countdown is read out of. A CONFLICT IS RECORDED HERE RATHER THAN RESOLVED:
// src/car/LegoCar.cpp declares this SAME address as `cGravitySource *g_gravitySource5544b4` and vcalls its
// slot 29 (GetGravityScale); this TU only ever reads its +0x64 as a float. Both readings are consumer-local
// inferences and LR2.MAP carries no data symbol for the address, so nothing here commits to either -- it is
// declared as a neutral byte pointer, which is all the offset this function uses actually needs.
struct sHudBonusTimerSrc { char pad00[0x64]; float m_time; };   // only +0x64 is used here
// g_bonusTimerObj5544b4: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// cHUD::UpdateBonusTimer()  (OG 0x00430b80, 0x62 bytes; PS2 UpdateBonusTimer__4cHUDFv 0x33b150)
// -- refresh the bonus-game countdown: format the timer held at (0x005544b4)->+0x64 through a cTimerText,
// push it into the text widget at this+0x84, then re-apply that widget's scale from the HUD layout table
// (position type 0x3e).
//
// NAME CORROBORATED BY CALLEES, all independently byte-matched: cTimerText::cTimerText 0x004c1650,
// cTimerText::ConvertTimeToText 0x004c16a0, cTextString::SetText 0x004b3b70, cHUDPositions::GetHUDPosition
// 0x0042dd40 and cTextString::SetScale 0x004b3e50.
//
// This is the function whose PS2 twin pinned the cHUDPositions chain that include/Hud.h documents: the
// manager comes from this->manager (+0x60) and the layout table is ITS +0x64, which is why the OG reads
// `mov eax,[esi+0x60] / lea ecx,[eax+0x64]` rather than touching the g_hudManager global.
//
// The text-widget pointer at this+0x84 is RE-READ for the SetScale call -- the OG reloads `[esi+0x84]`
// after GetHUDPosition returns, so it is not cached in a local.
void cHUD::UpdateBonusTimer()
{
    cTimerText tt(0.0f, 0x3a);   // ':' separator
    float t = ((sHudBonusTimerSrc *)gTheGameManager.m_bonusGameMgr)->m_time;
    tt.ConvertTimeToText(t);
    m_texts[5]->SetText((unsigned char *)&tt, 4, 0.0f);
    cHUDManager *m = this->manager;
    float scale = *(float *)m->hudPositions.GetHUDPosition(0x3e);
    m_texts[5]->SetScale(scale);
}

// The static scratch buffer the lap counter is formatted into (OG 0x0056bd24). Not a stack local: the OG
// writes through a pointer initialised straight from this address.
extern char g_hudLapText[16];   // 0x0056bd24

// cHUD::UpdateLap()  (OG 0x004309c0, 0x10c bytes; PS2 UpdateLap__4cHUDFv 0x33aec0)
// -- rebuild the lap-counter text and return the current lap. Normally "cur/total"; in the record-attack
// sub-state (*(int*)(gpRaceData+8) == 5, the same test SetRecordText uses) only the current lap is shown.
//
// HAND-ROLLED FORMATTER, no sprintf: each number is reduced to at most three digits, then emitted
// right-to-left with leading-zero suppression so the final digit always prints.
// `v % 10` and `v / 10` are written as SEPARATE expressions on purpose -- the OG computes the remainder
// with `mov ecx,10; cdq; idiv ecx` and then RECOMPUTES the quotient with the magic multiply 0x66666667,
// because loading that constant clobbers the idiv result. Folding them into one divmod loses an
// instruction group.
int cHUD::UpdateLap()
{
    int lap = trackedEntity->m_lap;

    // Statement order follows the OG: lap, then the count, then the buffer pointer, then the state read.
    int n = 2;
    char *p = g_hudLapText;
    if (RaceData()->m_gameMode == 5)
        n = 1;

    // PRE-TESTED loop, not `if (n) do {...} while`: the OG guards with `cmp eax,ebx; jle`, a SIGNED
    // greater-than-zero test, and re-tests before the body.
    for (int i = 0; i < n; i++) {
        {
            int v = lap;
            if (i != 0) {
                *p++ = '/';
                v = RaceData()->m_numLaps;
            }

            int digits[3];
            digits[0] = 0;
            digits[1] = 0;
            digits[2] = 0;

            int *q = digits;
            int k = 0;
            do {
                *q = v % 10;
                v = v / 10;
                if (v == 0)
                    break;
                k++;
                q++;
            } while (k < 3);

            // The OG starts AT digits[2] and decrements the pointer at the END of the body
            // (`lea eax,[esp+0x28]` ... `sub eax,4` after the test), not one-past with a pre-decrement.
            int emitted = 0;
            int c = 2;
            int *r = &digits[2];
            do {
                if (*r != 0 || emitted != 0 || c == 0) {
                    emitted = 1;
                    *p++ = (char)(*r + '0');
                }
                c--;
                r--;
            } while (c >= 0);

        }
    }

    *p = 0;
    m_texts[10]->SetText((unsigned char *)g_hudLapText, 0xc, 0.0f);
    return lap;
}

// The "new record" banner's on-screen dwell time (OG float @0x0053075c).
extern float g_3pt82999992_53075c;   // 0x0053075c
extern float g_zero52f2f0;         // 0x0052f2f0 (= 0.0f; shared pool constant)

// cHUD::UpdateRecordLapDisplay(float)  (OG 0x00430bf0, 0x125 bytes; PS2 0x33b1d0)
// -- only active in the record-attack sub-state (gpRaceData+8 == 5, the same test SetRecordText uses).
// While the banner timer at +0x1c4 is non-negative it counts down by dt and, on expiry, blanks the banner
// text (+0xa8) and rebuilds the record widgets. While it is negative the racer's lap state is polled
// instead: once both flags 4 and 8 are set on the lap object, a lap time better than the stored best at
// +0x1c0 (or any time at all, when +0x1c0 is still negative) becomes the new best and raises the banner.
//
// NAME CORROBORATED BY CALLEES, all rowed: cTextString::SetFont/SetLayer/SetScale/SetPosition/SetText,
// cHUDPositions::GetHUDPosition and cHUD::SetRecordText 0x00430d20.
void cHUD::UpdateRecordLapDisplay(float dt)
{
    if (RaceData()->m_gameMode == 5) {
        // ARM ORDER IS LOAD-BEARING: the OG FALLS THROUGH into the new-record check and emits the
        // countdown block LAST. Writing the countdown as the `if` arm emits it first and misplaces the
        // whole block (75.0% skeleton with 16 instructions transposed).
        if (m_recordTimer < g_zero52f2f0) {
            cCheckPointObjectInfo *lapObj = ownerRacer->m_checkPointInfo;
            unsigned int flags = lapObj->m_flags;
            if ((flags & 4) != 0 && (flags & 8) != 0) {
                float lapTime = lapObj->m_timer->m_lastLap;
                if (m_bestLap < g_zero52f2f0 ||
                    lapTime < m_bestLap) {
                    m_bestLap = lapTime;
                    m_recordTimer = g_3pt82999992_53075c;

                    // The banner widget is cached in a register across all five calls in the OG.
                    cTextString *ts = m_texts[14];
                    ts->SetFont(*(cFont *)gTheGameManager.m_fontMgr->m_fonts[3]);
                    ts->SetLayer(4);
                    // Manager through a NAMED LOCAL, as SetRecordText does: the OG loads it into a
                    // register and `lea`s the +0x64 table offset (`mov eax,[esi+96]; lea ecx,[eax+100]`),
                    // where the inline chain emits `mov ecx,[esi+96]; add ecx,100`.
                    cHUDManager *m = this->manager;
                    ts->SetScale(*(float *)m->hudPositions.GetHUDPosition(0x26));
                    ts->SetText(0x140, 0x49, 0.0f);
                    m = this->manager;
                    ts->SetPosition(*(sPoint *)m->hudPositions.GetHUDPosition(0x25), -1);
                }
            }
        } else {
            float t = m_recordTimer - dt;
            m_recordTimer = t;
            if (t < g_zero52f2f0) {
                m_texts[14]->SetText(-1, 0, 0.0f);
                SetRecordText();
            }
        }
    }
}

extern "C" double sqrt(double x);   // CRT
extern float g_2pt2374146_530730;   // 0x00530730  velocity-magnitude -> displayed-speed scale
extern float g_timeStep5790d4;  // 0x005790d4  shared frame timestep (also 1/dt source in Camera.cpp)
extern float g_pt15000001_52fa14;    // 0x0052fa14  hysteresis threshold

// The 0x14-byte texture block a speedo digit overlay carries at +0x30. It MUST be a single POD type: the
// OG copies it with `mov ecx,5; rep movsd`, i.e. one whole-struct assignment. Writing the five dwords in a
// hand-rolled loop emits five explicit moves and cannot match.
// (sSpeedoDigitUV retired 03.12.2026: see sOverlayTexture.)

// cHUD::UpdateSpeedo()  (OG 0x00430f60, 0x135 bytes; PS2 UpdateSpeedo__4cHUDFv 0x33b650)
// -- refresh the three speedometer digit overlays from the racer's speed.
// The reading is the velocity magnitude off the physics object at [[this+0x64]+0x1e8], scaled. It is not
// applied immediately: while it differs from the displayed value at +0x1f4 a timer at +0x1f8 accumulates,
// and only once that passes the threshold does the display latch (a hysteresis that stops the digits
// flickering). The digits are then rendered least-significant first, walking the overlay pointer array
// DOWNWARD from this+0xe4.
void cHUD::UpdateSpeedo()
{
    char *phys = *(char **)(*(char **)((char *)this + 0x64) + 0x1e8);
    float speed = (float)sqrt(*(float *)(phys + 0x120) * *(float *)(phys + 0x120) +
                              *(float *)(phys + 0x11c) * *(float *)(phys + 0x11c) +
                              *(float *)(phys + 0x118) * *(float *)(phys + 0x118)) * g_2pt2374146_530730;

    if (speed < m_shownSpeed || m_shownSpeed < speed)
        m_speedHold = g_timeStep5790d4 + m_speedHold;
    else
        *(int *)&m_speedHold = 0;

    if (g_pt15000001_52fa14 < m_speedHold) {
        m_shownSpeed = speed;
        *(int *)&m_speedHold = 0;
    }

    int digit;
    if (*(int *)(*(char **)((char *)this + 0x64) + 0xdc) < 4) {
        // The OG copies the float BITS through an int stack local and then converts from THAT slot:
        //   mov eax,[ecx+0x1f4] ; mov [ebp-8],eax ; fld [ebp-8] ; fistp [ebp-4]
        // -- a BARE fistp, with no control-word dance and no __ftol call. Writing `(int)floatExpr`
        // straight off the member lets MSVC keep the value in a register and drops a frame slot, so the
        // int-local bit-copy is modelled explicitly.
        int bits = *(int *)&m_shownSpeed;
        int n;
        __asm { fld dword ptr bits }
        __asm { fistp n }
        digit = n;
    } else {
        digit = 0;
    }

    // RE-TESTED 2026-09-03 tick 226 AFTER the __ftol lever raised this function 37.4 -> 54.5, in case the
// original refutation had been measured against a body missing the inline conversion. IT STILL HOLDS:
// hoisting costs 3.2 points (54.5 -> 51.3). The finding below is confirmed, not inherited.
// REFUTED BY MEASUREMENT (2026-08-15): hoisting the overlay-texture-manager base into a named local
    // before the loop -- which the OG appears to keep at ebp-0xc -- cost 5.5 points (45.3 -> 39.8) and took
    // CONTROL_FLOW diffs 43 -> 54. It forces an extra callee-saved register (`push ebx` at insn #3), the
    // CSE-pressure class. The global is re-read per iteration here deliberately.
    int c = 2;
    cOverlay **p = &m_overlays[12];
    do {
        (*p)->texture = gTheGameManager.m_overlayTextureMgr->m_tex[30 + digit % 10];   // +0x25c = record 30
        (*p)->SetVisibility(1);
        if (c <= 0)
            break;
        p--;
        digit = digit / 10;
        c--;
    } while (c >= 0);
}

#include "WeaponsManager.h"   // cWeaponsManager::DoesRacerHaveAWeapon 0x00490130 + g_weaponsManager @0x005544a4
#include "LegoWeapon.h"       // cLegoWeapon + PRIMARY-vtable slot-25 GetWeaponTarget (0x005334ec +0x64)
                              //   HOISTED above the placement new below: LegoWeapon.h reaches
                              //   CollisionSystem.h:119, which defines the SAME inline, and two bodies for
                              //   one function in one TU is C2084. Same signature, same body -- no behavior
                              //   change for the InitialiseObject placement new that follows.

extern "C" int __cdecl sprintf(char *buf, const char *fmt, ...);   // 0x00519f9f (CRT)
extern void *operator new(unsigned int size);                      // engine op-new wrapper (OG 0x004a4190)
#if !defined(LR2_COLLISIONSYSTEM_H)
inline void *operator new(unsigned int, void *p) { return p; }     // placement new
#endif

// The .data buffer at 0x00553888 -- the engine's DEFAULT / "no object named" sentinel (established at tick
// 13t by cSteamPoint::InitialiseObject, which COMPARES against it). Passed here as the descriptor's owner,
// meaning "no owner".
extern char g_ownerName553888[];   // 0x00553888

// cHUDManager::InitialiseObject()  (OG 0x00432ec0, 0x13e bytes; PS2 0x33df60, vtable slot 4) -- base init;
// initialise the embedded cHUDPositions table at +0x64; load the HUD texture set for mode +0x3d0, and when
// that mode is 0 derive the map transform; then build ONE cHUD per screen (2 in split-screen, else 1) into
// the +0x58 array, naming each "HUD <i>", running its own InitialiseObject and flagging it 0x400000.
//
// SIZE 0x13e RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x00432ffd, two `90` bytes, next function
// cHUDManager::ShutDownObject at the 16-byte-aligned 0x00433000.
//
// THE FRAME PREDICTED THE DESCRIPTOR BEFORE THE ORACLE CONFIRMED IT. `sub esp,0xa0` = 160 =
// 4 (spilled `this`) + 24 + 24 + 0x34 (init) + **0x38** (arg), exactly, with no slack -- so the descriptor
// handed to cHUD is 0x38, one dword longer than an sInitCObject, and the `rep movsd` copies only 0xd dwords
// into it before that dword is stored separately. LR2.MAP then names it: `__ct__4cHUDFP8sInitHUD`. The extra
// member is the manager back-pointer that becomes cHUD::manager @+0x60. Second instance of the derived-
// descriptor shape after sInitLapTimer (13s).
//
// `buf` IS DECLARED INSIDE THE LOOP, deliberately: it lands on the first String24 temporary's dead slot
// (+0x14) and the loop's String24 lands on the second (+0x2c), which is what keeps the frame at 160 with no
// separate buffer slot. That is the 13r arrangement -- and the exact opposite of 13s, where hoisting `buf`
// out was required. Scope placement is a lever in both directions; the frame arithmetic decides which way.
//
// PER-CALL-SITE CHOICES, all read off the listing: the base init runs FIRST and unconditionally (no
// 0x800000 guard anywhere in this one); the slot-4 vcall goes through the pointer the ctor just returned;
// but the flag set RELOADS from the array slot and MATERIALISES the address (`mov eax,[ebp]; add eax,8`),
// so it needs a named pointer local -- the 13q form, not 13s's folded one. The loop bound is re-read from
// the spilled `this` every iteration.
void cHUDManager::InitialiseObject()
{
    ((cObject *)this)->InitialiseObject();          // cObject::InitialiseObject 0x004a2f10
    hudPositions.InitialiseHUDPositions();          // 0x0042d9c0 on the embedded table at +0x64
    gTheGameManager.m_overlayTextureMgr->LoadHUDTextures(m_mapMode);
    if (m_mapMode == 0)
        CalcMapParameters();                        // 0x0042d270

    sInitCObject init(6, String24("NoName"), String24(g_ownerName553888));
    sInitHUD arg(init, this);

    if (RaceData()->m_mode == 1)
        m_numHUDs = 2;
    else
        m_numHUDs = 1;

    for (int i = 0; i < m_numHUDs; i++) {
        char buf[20];
        sprintf(buf, "HUD %d", i);
        arg.name = String24(buf);
        void *mem = ::operator new(0x208);
        cHUD *h = mem ? new (mem) cHUD(&arg) : 0;
        m_huds[i] = h;
        h->objSlot4();                              // cObject slot 4 = InitialiseObject (virtual)
        unsigned int *f = &m_huds[i]->m_objControl;
        *f = (*f & 0xffbfffff) | 0x400000;
    }
}

// cHUDManager::StartHUDOfMode7(cLegoRacer*)  (OG 0x00433050, 0x36) -- scan the HUD array (@+0x58, count
// @+0x60) for the entry whose mode word @+0x58 is 7 and call cHUD::StartHUD(racer) on it. No-op if the
// count is zero or no entry matches. **NAME IS A PLACEHOLDER** -- see Hud.h; only StartHUD is attested.
//
// TWO EPILOGUES, both `pop esi; pop ebx; ret 4`: loop-exhaustion FALLS INTO the first, while the
// `count <= 0` test at the top JUMPS PAST it to the second (the found-path's own epilogue). That is why
// the early-out is spelled as a guarding `if (count > 0)` around the whole body rather than an early
// `return` -- the same shape SetHUDArrowEnabled 0x004330c0 uses a few functions up.
void cHUDManager::StartHUDOfMode7(cLegoRacer *racer)
{
    int count = *(int *)((char *)this + 0x60);
    int i = 0;
    if (count > 0) {
        int *p = (int *)((char *)this + 0x58);
        do {
            if (*(int *)(*p + 0x58) == 7)
                goto found;
            i++;
            p++;
        } while (i < count);
        return;
    found:
        ((cHUD *)*(int *)((char *)this + 0x58 + i * 4))->StartHUD(racer);
    }
}

// cHUD::UpdateTarget()  (OG 0x00432ae0, 0x147 bytes; PS2 UpdateTarget__4cHUDFv @0x33d930 -- LR2.MAP:4876
// symbol row + LR2.MAP:18622 .text row, size 0x198, owner hud.cpp) -- retarget the weapon-lock readout.
//
// Clear the target text first, unconditionally: the +0xac text widget gets SetText(-1,0,0.0f) BEFORE the
// weapon is even tested, so the clear is a statement ahead of the guard, not part of the else path.
// Then ask the weapons singleton for the racer's weapon; the answer is the RECEIVER of the virtual, not a
// racer -- `ff 52 64` @0x00432b26 reads [receiver+0x00], so it is the PRIMARY table 0x005334ec and
// 0x64/4 = slot 25 = cLegoWeapon::GetWeaponTarget(cLegoRacer*&) (LR2.MAP:3384; the base answer
// 0x00403900 is `xor eax,eax / ret 4`, arity-checked). The racer pointer is the callee's OUT param.
// The lock is then projected: CalcScreenPosOfObject(target->[0x1e8], sPoint&, float&) -- three stack args,
// both epilogues `ret 0xc` @0x00432d7c/0x00432d86 -- and on success the +0xf4 OVERLAY (SetPosition +
// SetVisibility receiver, NOT a text widget) is moved onto it and made visible.
// The ordinal block only runs for a real finishing place: target->[0x120]->[0x3c] is range-tested 1..8
// INCLUSIVE with two separate jumps (`83 fe 01 jl` / `83 fe 08 jg` @0x00432b6f/75), and an out-of-range
// place still leaves the overlay VISIBLE -- so `visible = 1` is set BEFORE the test, not inside it.
// Register facts the source has to respect (all measured, all live across calls):
//   * [this+0xf4] is loaded BEFORE the DoesRacerHaveAWeapon push (@0x00432afb) and SPILLED -- EBX is
//     re-used for the GetSTNDTHTextID result @0x00432ba2 -- then RELOADED at 0x00432c13 for the tail.
//   * [this+0xac] is loaded TWICE: once for the first SetText (@0x00432b0b) and once @0x00432b9c, after
//     which every text call reuses it. PS2 keeps one value; PC wins, so the second load must be spelled.
//   * the target pointer is re-read from its slot twice (@0x00432b31, 0x00432b62) -- it is a local whose
//     address escapes to the callee, so MSVC keeps it memory-resident.
//   * the final SetPosition pushes its `-1` BEFORE the GetHUDPosition call @0x00432c06 runs, which only
//     happens if that call is nested inside the argument list rather than staged through a temporary.
// Frame is EXACTLY the locals: cLegoRacer*(4) + cOverlay*(4) + float(4) + sPoint(8) + char[8] = 0x1c, with
// the four saved regs BELOW them, so every [esp+disp] here is literal to the local order.
//
// Two SPELLING facts that are worth their weight: each GetHUDPosition site needs its OWN materialized
// `cHUDManager *` local. Written inline as `this->manager->hudPositions.GetHUDPosition(t)`, MSVC 6 puts the
// manager in ECX and folds the +0x64 into `add ecx,64`, destroying the base; with a named local it emits the
// OG's `mov reg,[edi+60] / lea ecx,[reg+64]` instead. Two separate locals (not one) because the OG RELOADS
// [this+0x60] at both sites (0x00432b98 and 0x00432c13) -- one local shared across the calls would be kept in
// a callee-saved register and load only once.
// Likewise the projected object must be hoisted into its own local: inline, EAX takes the `mov [esp+10]`
// target reload and the [target+0x1e8] load sinks BELOW the `lea` for &pt; as a separate local, EAX is
// reserved for the arg-1 result, so the target temp lands in ECX and dies, forcing the load BETWEEN the
// `push &dist` and the `lea &pt` exactly as the OG has it at 0x00432b35.
void cHUD::UpdateTarget()
{
    cLegoRacer *target;
    cOverlay *overlay = m_overlays[16];
    float dist;
    sPoint pt;
    char buf[8];
    int visible = 0;

    cLegoWeapon *weapon = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon((cLegoRacer *)this->ownerRacer);
    m_texts[15]->SetText(-1, 0, 0.0f);
    if (weapon != 0) {
        if (weapon->GetWeaponTarget(target) != 0) {
            cObject *obj = target->m_mobile;
            if (CalcScreenPosOfObject(obj, pt, dist) != 0) {
                overlay->SetPosition(pt);
                visible = 1;
            }
            // A MISS HERE DOES NOT SKIP THE ORDINAL BLOCK: the jz at 0x00432b4f is a TWO-BYTE short
            // branch to 0x00432b62, which is the `mov eax,[esp+0x10]` that starts the place load -- three
            // instructions ahead, not the tail. So the projection only gates the overlay move and the
            // visibility flag; the ordinal readout runs on the target regardless. Nesting the place block
            // inside this test (the obvious reading) makes that branch a 6-byte near jump to the tail and
            // costs one instruction of the frame's worth of layout.
            int place = target->m_checkPointInfo->m_i3c;   // the racer's race position (1..8)
            if (place >= 1 && place <= 8) {
                sprintf(buf, ": %d", place);
                int id = GetSTNDTHTextID(place);
                cTextString *txt = m_texts[15];
                cFont *font = (cFont *)gTheGameManager.m_fontMgr->m_fonts[3];
                txt->SetFont(*font);
                txt->SetLayer(4);
                cHUDManager *manager = this->manager;
                txt->SetScale(*(float *)manager->hudPositions.GetHUDPosition(0x30));
                txt->SetText(0x347, 8, 0.0f);
                txt->CatText((unsigned char *)buf, 0);
                txt->CatText(id, 0);
                cHUDManager *mgr2 = this->manager;
                txt->SetPosition(*(sPoint *)mgr2->hudPositions.GetHUDPosition(0x2f), -1);
            }
        }
    }
    overlay->SetVisibility(visible);
}
