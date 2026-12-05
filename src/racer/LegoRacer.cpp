// Lego Racer.cpp — cLegoRacer (the player/AI racer game object; cLegoCar subclass). PS2 twin: Lego Racer.cpp /
// cLegoRacer (LR2.MAP). PC cluster ~0x44a400-0x44ad40. Accessors below are map-named by exact behavioral
// fingerprint against the PS2 cLegoRacer inventory (per-method HIGH); the two SetForced* setters have no PS2
// symbol (inlined on PS2) but write the exact fields their ResetForced* counterparts clear — [inferred].
//
// Fields: control mode @+0x68; control-data blocks @+0xb0/+0xc4, edge-control blocks @+0xb4/+0xc8;
// forced-texture @+0x1c4/+0x1c8, forced-material @+0x1cc.

// cLegoRacer (flat) + cLegoRacerVT (primary-vtable placeholder view) — the spine types.
#include "LegoRacer.h"
#include "GameControl.h"    // g_controlInterface @0x0054a330 + cGameManager::UnassignController
#include "ControlGeneric.h"  // cController::GetRealDevice (0x004b7dd0)
#include "WeaponsManager.h"   // cWeaponsManager::DoesRacerHaveAWeapon (0x490130) + g_weaponsManager @0x5544a4
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15) — RemoveSounds
#include "LegoWeapon.h"       // cLegoWeapon::m_kind (+0x180) -- GetCinematicInterestRating / IsStealthy

// The AI supervisor (declared-only): reachable via cLegoRacer+0x88.
#include "AISystem.h"   // cAISupervisor spine (SetAIObjectSleeping/ChangeRegisteredObject)
#include "CarAI.h"      // cLegoAIObject fields copied by UpdateObject
#include "GenMobile.h"  // cMobilePhysics secondary-base accessors
#include "ControlInterface.h" // ReadController on the race input path
// The checkpoint supervisor (declared-only) — held at +0x64 of g_raceMgr @0x00554474, NOT of the 0x00554478 slot (that is the cBattleManager singleton).
#include "CheckPoint.h"   // cCheckPointSupervisor spine (ChangeRegisteredObject)
struct cCPHolder { char pad[0x64]; cCheckPointSupervisor *cp; };  // its +0x64 = the checkpoint supervisor
// 0x00554474 is ONE object; the `((cCPHolder *)g_raceMgr)` view is kept as a CAST (a cast-only view adds no symbol).
#include "RaceControl.h"   // g_raceMgr @0x00554474
#include "PoolConstants.h"   // g_one52f2d0, g_two52f8a4 (2.0f), g_fifth52f6e4 (0.2f), g_five530930 (5.0f)
#include "MobilePhysics.h"   // cAtomPhysics::PhysicsDeltaTime @0x005790d0 (the physics tick length)

#define F(o)  (*(int *)((char *)this + (o)))
#define FW(o) (*(short *)((char *)this + (o)))

// cLegoRacer::BeginCutScene() — OG 0x44a4c0. Save the control mode@+0xdc into +0xe0, then force mode 5 (cutscene).
void cLegoRacer::BeginCutScene()
{
    int old = m_cameraMode;
    m_cameraMode = 5;
    m_savedCameraMode = old;
}

// cLegoRacer::EndCutScene() — OG 0x44a4e0. Restore the saved control mode from +0xe0.
void cLegoRacer::EndCutScene() { m_cameraMode = m_savedCameraMode; }

// cControlData (the 4-byte raw controller frame) is modelled in include/LegoRacer.h since 30.11.2026 --
// its layout is pinned by the PS2 oracle's cControlData::ClearData.

// cControlData::SetAxis(int, float)  (OG 0x00448750, 0x4a; PS2 0x5c) -- clamp `v` to [-1,1] and store it as
// a signed byte scaled by 127 at raw[axis + 2].
//
// NAME IS ORACLE-ATTESTED AND UNIQUE: LR2.MAP has exactly one `cControlData::SetAxis(int,float)`. Note the
// oracle files it under **Camera.cpp** while this PC address sits inside the cLegoRacer cluster -- the usual
// COMDAT split, where position identifies the TU that emitted the copy, not the class. It is banked to this
// file because the bracketing rows (cLegoRacer's ctor at 0x004484b0 and GetObjectSize at 0x004487a0) are
// both owned here, i.e. audited BY ADDRESS.
//
// THE CONSTANTS SAY WHAT IT IS: 0x0052f2d4 = -1.0f, 0x0052f2d0 = +1.0f, 0x00531934 = 127.0f -- a clamp to
// the unit interval scaled into a signed byte, which is exactly an analog-axis frame value. Corroborated by
// the call sites: 0x00448547 passes `lea edi,[ebp+0xb0]` as the receiver, and cLegoRacer::GetControlData(0)
// returns `this + 0xb0`, so the object really is the racer's control block. Ten call sites image-wide.
//
// SIZE 0x4a RE-DERIVED: `c2 08 00` at 0x00448797 -- `ret 8` = TWO stack arguments (int + float), matching
// the attested signature -- then six 0x90 up to cLegoRacer::GetObjectSize at 0x004487a0.
//
// The float->int conversion is a `call __ftol` (0x0051a038), i.e. the plain `(char)` cast; this TU is not
// built with /QIfist, so no bare `fistp` appears. Both clamp arms are `fstp st(0)` + `fld <const>` -- the
// compiler discarding the loaded value and reloading the bound, which is what a plain assignment emits.
void cControlData::SetAxis(int axis, float v)
{
    if (v < -1.0f)
        v = -1.0f;
    else if (v > 1.0f)
        v = 1.0f;

    m_axis[axis] = (char)(v * 127.0f);
}

// cLegoRacer::GetControlData(int) — OG 0x44a4f0. Pick the primary control block: +0xb0 unless (edge==0 and
// the control mode@+0x68 is neither 1 nor 3), in which case +0xc4.
cControlData *cLegoRacer::GetControlData(int edge)
{
    if (edge == 0) {
        int mode = m_racerControl;
        if (mode != 1 && mode != 3)
            return &m_controls[1].m_raw;
    }
    return &m_controls[0].m_raw;
}

// cLegoRacer::GetEdgeControlData(int) — OG 0x44a520. Same selection, edge blocks @+0xb4 / +0xc8.
// TODO: the pointee is the bank's sEdgeControlData (WeaponBloodhound reads its +4 buttonEdge); the
// declared cControlData* return type is kept only so the mangled name callers link against is unchanged.
cControlData *cLegoRacer::GetEdgeControlData(int edge)
{
    if (edge == 0) {
        int mode = m_racerControl;
        if (mode != 1 && mode != 3)
            return (cControlData *)&m_controls[1].m_edge;
    }
    return (cControlData *)&m_controls[0].m_edge;
}

// cLegoRacer::FreezePlayer(int) — OG 0x4496a0. Freeze (or unfreeze) the racer's physics via three of its own
// virtuals: only when freezing, call +0x78; then always +0x7c(freeze) and +0x74(freeze).
void cLegoRacer::FreezePlayer(int freeze)
{
    cLegoRacerVT *v = (cLegoRacerVT *)this;
    if (freeze) v->FreezeA();
    v->FreezeB(freeze);
    v->FreezeC(freeze);
}

// cLegoRacer::ChangeCurrentMobile(from,to) — OG 0x4496d0. Outside game mode 3, re-register the racer's mobile
// with the AI supervisor (@+0x88), and in mode 4 with the checkpoint supervisor; then point +0x1e8 at `to`.
//
// REIMPL — functional-equivalence floor (control-flow 100%, behaviorally exact; NOT byte-identical, no golden).
// The OG pins `from`→EBX and `to`→ESI in callee-saved regs across both ChangeRegisteredObject calls (3 pushed
// regs); every vendored VC6 backend (base/sp5/pack/pack5/rtm — all 80.0%, invariant) instead reloads them from
// their stack slots and saves only EDI. A whole-function register-coloring divergence not controllable from C.
void cLegoRacer::ChangeCurrentMobile(cGeneralMobile *from, cGeneralMobile *to)
{
    if (gTheGameManager.m_gameMode != 3) {
        m_aiSupervisor->ChangeRegisteredObject(from, to);
        if (gTheGameManager.m_gameMode == 4)
            ((cCPHolder *)gTheGameManager.m_raceMgr)->cp->ChangeRegisteredObject(from, to);
        m_mobile = to;
        return;
    }
    m_mobile = to;
}

// cLegoRacer::SetIgnoreControllerInputs(int) — OG 0x44a550. Set/clear flag-bit0 @+0xd8; unless the game mode
// (@0x554450) is 3, sleep/wake this racer's AI object via the AI supervisor@+0x88 on the mobile@+0x1e8.
void cLegoRacer::SetIgnoreControllerInputs(int ignore)
{
    if (ignore) m_flags |= 1; else m_flags &= ~1;
    if (gTheGameManager.m_gameMode != 3) {
        cAISupervisor *ai = m_aiSupervisor;
        ai->SetAIObjectSleeping(m_mobile, ignore);
    }
}

// [inferred] view of the racer's AI object (from cAISupervisor::GetAIObject): SetRacerControl vcalls its
// slot-22 (vtable +0x58) "start AI control" leg.
struct cRacerAIObjView {
    virtual void v00() {} virtual void v01() {} virtual void v02() {} virtual void v03() {} virtual void v04() {}
    virtual void v05() {} virtual void v06() {} virtual void v07() {} virtual void v08() {} virtual void v09() {}
    virtual void v10() {} virtual void v11() {} virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void v15() {} virtual void v16() {} virtual void v17() {} virtual void v18() {} virtual void v19() {}
    virtual void v20() {} virtual void v21() {} virtual void StartControl();   // slot 22 -> vtable +0x58
    virtual void SequenceInitiated();   // slot 23 -> vtable +0x5c
};

// cLegoRacer::SetRacerControl(int)  (OG 0x449640, 0x52; PS2 SetRacerControl__10cLegoRacerFi 0x289ed0) -- on
// the transition INTO AI control (mode +0x68 becomes 2), hand the racer's mobile (+0x1e8) to the AI supervisor
// (+0x88) and kick its AI object (slot 22). Store the new mode, then unless the game mode (@0x554450) is 3,
// wake the AI object (SetAIObjectSleeping 0).
void cLegoRacer::SetRacerControl(int mode)
{
    if (m_racerControl != 2 && mode == 2) {
        cAISupervisor *ai = m_aiSupervisor;
        cRacerAIObjView *obj = (cRacerAIObjView *)ai->GetAIObject(m_mobile);
        obj->StartControl();
    }
    m_racerControl = mode;
    if (gTheGameManager.m_gameMode != 3) {
        cAISupervisor *ai = m_aiSupervisor;
        ai->SetAIObjectSleeping(m_mobile, 0);
    }
}

// cLegoRacer::SetForcedTexture(...) [inferred] — OG 0x44ace0. Copy a 2-int texture override to +0x1c4/+0x1c8.
void cLegoRacer::SetForcedTexture(const int *texPair)
{
    m_forcedTexture.mode = texPair[0];
    m_forcedTexture.word1 = texPair[1];
}

// cLegoRacer::SetForcedMaterial(int) [inferred] — OG 0x44ad00. Store the material override @+0x1cc.
void cLegoRacer::SetForcedMaterial(int material) { m_forcedMaterial = material; }

// cLegoRacer::ResetForcedTexture() — OG 0x44ad10. Clear the forced texture (@+0x1c4 int, @+0x1c8 word) to -1.
void cLegoRacer::ResetForcedTexture()
{
    m_forcedTexture.mode = -1;
    m_forcedTexture.texture = -1;
}

// cLegoRacer::ResetForcedMaterial() — OG 0x44ad30. Clear the forced material @+0x1cc to -1.
void cLegoRacer::ResetForcedMaterial() { m_forcedMaterial = -1; }


extern "C" void *memcpy(void *dst, const void *src, unsigned int n);   // ghost-buffer bulk copy (rep movs)

// Pack a direction vector (4 floats @src) into a 10:10:10:2 uint @dst -- the ghost record's normal slot.
// FP helper (float*round+bit-pack), declared-only cross-call. OG 0x004a5380, __thiscall(uint* this, float*).
struct sGhostNormalPack { void Pack(float *src); };   // 0x004a5380

// cRacerGhostCar (the per-racer ghost-recording helper, same Lego Racer.cpp TU) is modelled in
// include/LegoRacer.h since 30.11.2026.

// cRacerGhostCar::cRacerGhostCar(unsigned)  (OG 0x0044a590, 0x2f bytes, ends 0x0044a5bf then ONE `90`;
// PS2 __ct__14cRacerGhostCarFUi 0x0028b2d0) -- unpack the ghost handle and clear the record header.
//
// ORACLE-ATTESTED and bracketed on both sides by rowed functions (SetIgnoreControllerInputs 0x0044a550
// before, ResetGhostCar 0x0044a5c0 after). `mov eax,ecx` at entry with every store going through eax is
// the ctor shape -- a ctor returns `this` in eax.
//
// THE HANDLE IS UNSIGNED: `shr esi,3` (not `sar`) is the byte-visible tell. Bits 3..4 are the ghost MODE
// @+0x46530 and bits 0..1 the race-data index @+0x46534, which is exactly how CreateARacer below reads the
// same handle back (`(ghost & 0x18) == 0x10` and `(ghost & 3) * 4`).
//
// STORE ORDER IS THE OG'S, written literally, the same convention ResetGhostCar already byte-matches with:
// +0, then the two unpacked fields, then +8/+0xc/+4. One zeroed register feeds all four header stores.
cRacerGhostCar::cRacerGhostCar(unsigned handle)
{
    m_state = 0;
    m_mode = (handle >> 3) & 3;
    m_raceIndex = handle & 3;
    m_frameCount = 0;
    m_writeIndex = 0;
    m_numRecords = 0;
}

// cRacerGhostCar::ResetGhostCar(cLegoRacer*) — OG 0x44a5c0. Clear the ghost record header (@+0/+8/+0xc/+4);
// when the ghost mode flag @+0x46530 is 2, mark the racer (arg@+0x70 = 1.0f).
void cRacerGhostCar::ResetGhostCar(cLegoRacer *racer)
{
    m_state = 0;
    m_frameCount = 0;
    m_writeIndex = 0;
    m_numRecords = 0;
    if (m_mode == 2)
        racer->m_f70 = 1.0f;
}

// cRacerGhostCar::GhostLapChecker(int store)  (OG 0x0044a780, 0xe9 bytes) — when recording is live (@+0x46530==1):
// advance the lap slot (@+0x10 = laps@+8 % 3, mapped 0->3), then append the current sample to the inline record
// array (@+0x14, stride 0x10, up to 18000 recs) at index @+0xc: xyz from @+0x46514/8/c + a packed normal from
// @+0x46520. If store==1, copy the whole 18000-record buffer to the ghost slot (@[obj+0x11c], via the session
// table @0x53e3c0 indexed by @+0x46534) and stamp its count/lap. Finally arm the ghost slot header and reset the
// per-frame counters (@+4/+8/+0xc). NOTE: the FUN_004a5380 call args are resolved against the OG skeleton.
void cRacerGhostCar::GhostLapChecker(int store)
{
    if (*(int *)((char *)this + 0x46530) == 1) {
        unsigned lap = *(unsigned *)((char *)this + 8) % 3;
        *(unsigned *)((char *)this + 0x10) = lap;
        if (lap == 0)
            *(int *)((char *)this + 0x10) = 3;
        unsigned idx = *(unsigned *)((char *)this + 0xc);
        int obj = (int)gpRaceData->m_racers[*(int *)((char *)this + 0x46534)];
        int *ghost = *(int **)(obj + 0x11c);
        if (idx < 18000) {
            *(unsigned *)((char *)this + 4) = idx;
            int *rec = (int *)((char *)this + idx * 0x10 + 0x14);
            int *src = (int *)((char *)this + 0x46514);
            rec[0] = src[0];
            rec[1] = src[1];
            rec[2] = src[2];
            unsigned i2 = *(unsigned *)((char *)this + 0xc);
            ((sGhostNormalPack *)((char *)this + (i2 + 2) * 0x10))->Pack((float *)((char *)this + 0x46520));
            if (store == 1) {
                memcpy((char *)(ghost + 5), (char *)this + 0x14, 288000);
                ghost[1] = *(int *)((char *)this + 4);
                ghost[4] = *(int *)((char *)this + 0x10);
            }
        }
        *ghost = 1;
        ghost[2] = 0;
        ghost[3] = 0;
        *(int *)((char *)this + 4) = 0;
        *(int *)((char *)this + 8) = 0;
        *(int *)((char *)this + 0xc) = 0;
    }
}

// cLegoRacer::GetCinematicInterestRating()  (OG 0x0044a870, 0xad bytes; PS2 0x0028b7d0) — score how
// interesting this racer is for the cinematic camera. 0 if it already holds a live weapon (state @+0x180==7);
// else a fixed priority: 10/9 for the two positive rating timers (@+0x19c/+0x1a0), 6 if the mid timer
// (@+0x198) is non-zero, 5 for the last timer (@+0x1a4); otherwise 3 if in mode 2 (@+0xdc), else 7 when the
// current mobile's flag (@+0x3c off +0x120) is 1, else 4.
int cLegoRacer::GetCinematicInterestRating()
{
    cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon((cLegoRacer *)this);
    if (w != 0 && w->m_kind == 7)
        return 0;
    if (m_rating19c > g_zero52f2f0) return 10;
    if (m_rating1a0 > g_zero52f2f0) return 9;
    if (m_rageRequest != g_zero52f2f0) return 6;
    if (m_rating1a4 > g_zero52f2f0) return 5;
    if (m_cameraMode != 2)
        return ((m_checkPointInfo->m_i3c - 1 != 0) ? 0xfffffffd : 0) + 7;
    return 3;
}

// cLegoRacer::UpdateShield()  (OG 0x0044aec0, 0xe1; PS2 UpdateShield__10cLegoRacerFv 0x28c080) -- body-
// confirmed. While a shield is fitted (+0x1b4 != -1) and time remains (+0x1a8 > 0), recompute the shield
// overlay strength (+0x1b0): in the last 0.2s of the shield's life it ramps DOWN as 1 - (total-left)*5;
// otherwise it ramps UP as (total-2-left)/(total-2), clamped to 0 before the 2s mark. Push the strength
// into the global shield-animator table, then bleed the timer by one physics tick and, when it runs out,
// clear it and drop the forced texture/material overrides.
// NOTE the PC OUTLINES what the PS2 inlines: PS2 writes +0x1c4/+0x1c8/+0x1cc as three literal -1 stores,
// while the PC calls the existing ResetForcedTexture (0x44ad10) + ResetForcedMaterial (0x44ad30) pair.
void cLegoRacer::UpdateShield()
{
    if (m_shieldTexture != -1 && m_shieldTimeLeft > g_zero52f2f0) {
        if (m_shieldDuration - g_fifth52f6e4 < m_shieldTimeLeft) {
            m_shieldStrength =
                g_one52f2d0 - (m_shieldDuration - m_shieldTimeLeft) * g_five530930;
        } else {
            float span = m_shieldDuration - g_two52f8a4;
            if (span < m_shieldTimeLeft)
                m_shieldStrength = 0.0f;
            else
                m_shieldStrength = (span - m_shieldTimeLeft) / span;
        }
        gTheGameManager.SetShieldAnimator(((cObject *)this)->m_renderObject, m_shieldStrength);
        float left = m_shieldTimeLeft - cAtomPhysics::PhysicsDeltaTime;
        m_shieldTimeLeft = left;
        if (left < g_zero52f2f0) {
            m_shieldTimeLeft = 0.0f;
            ResetForcedTexture();
            ResetForcedMaterial();
        }
    }
}

// cLegoRacer::ShutdownShield()  (OG 0x0044ae80, 0x34 bytes; PS2 0x0028c030) — if this racer can carry a shield,
// release the two shield render resources it holds: unload the shield texture (@+0x1b4) and material (@+0x1b8)
// via the renderer. Body-confirmed == PS2 ShutdownShield (CanHaveShield()==1 guard, same two unload calls).
void cLegoRacer::ShutdownShield()
{
    if (CanHaveShield() == 1) {
        gpRenderer->UnloadTexture(m_shieldTexture, 1);
        gpRenderer->UnloadMaterial(m_shieldMaterial);
    }
}

// cLegoRacer::CanHaveShield()  (OG 0x0044b060, 0x31 bytes; PS2 0x0028c2a0) — a racer can carry a shield when
// the story session is live (@0x53e3c0 ->+4 non-null) AND either it is in control-mode 2 (@+0x64) or its shield
// timer (@+0x78) is still positive. Body-confirmed == PS2 CanHaveShield (session guard, ==2 shortcut, f78>0 x87
// compare vs the pooled 0.0f @0x52f2f0).
int cLegoRacer::CanHaveShield()
{
    if (RaceData()->m_storyActive == 0)
        return 0;
    if (m_i64 == 2)
        return 1;
    if (m_f78 > g_zero52f2f0)
        return 1;
    return 0;
}

// cLegoRacer::IsStealthy()  (OG 0x0044b0a0, 0x30 bytes; PS2 0x0028c360) — the racer is stealthy when it holds an
// active weapon (via the weapons manager) whose type @+0x180 is 7 (stealth) and whose state @+0x184 is 5 (live).
// Body-confirmed == PS2 IsStealthy (weapon lookup, ==7 gate, ==5 state test).
// REIMPLEMENTED FLOOR (skeleton 90.9%, CF 100%, all 5 backends + `me`-local source shape): the ONLY divergence is
// the this-pointer setup for the DoesRacerHaveAWeapon call — the OG materialises `this` early (`mov eax,ecx; push
// eax` before loading the mgr into ecx), while every vendored VC6 pushes ecx directly (`this` is dead after the
// call, so it is not kept live; the byte-matching sibling GetCinematicInterestRating USES this after the call,
// which is what forces the eax form there). this-in-ecx scheduling floor; functionally exact. Not blessed.
int cLegoRacer::IsStealthy()
{
    cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon((cLegoRacer *)this);
    if (w == 0)
        return 0;
    if (w->m_kind != 7)
        return 0;
    return w->state == 5;
}

// cLegoRacer::StartSequenceInitiated()  (OG 0x00449730, 0x18 bytes; PS2 0x0028a050) — fetch this racer's AI
// object from the AI supervisor (@+0x88) for its current mobile (@+0x1e8), then tail-call the AI object's
// "sequence initiated" virtual (slot 23 / vtable +0x5c). Body-confirmed == PS2 StartSequenceInitiated.
void cLegoRacer::StartSequenceInitiated()
{
    cRacerAIObjView *obj = (cRacerAIObjView *)m_aiSupervisor->GetAIObject(m_mobile);
    obj->SequenceInitiated();
}

// cLegoRacer::GetObjectSize()  (OG 0x004487a0, 0x6 bytes; PS2 0x0028c420, vtable slot 20) -- the cObject size of
// a cLegoRacer. PC 0x1f4 == PS2 0x1f8 minus the 4-byte racer layout shift (same as cLegoBergRacer/cLegoMechRacer).
int cLegoRacer::GetObjectSize() { return 0x1f4; }

// cLegoRacer::RemoveSounds()  (OG 0x0044ab90, 0x3a bytes; PS2 0x0028bd00) — walk this racer's 6 sound handles
// from @+0x1e4 down to @+0x1d0 and, for each live one, ask the sound system to stop it (StopSound, slot 15) and
// null the slot. Body-confirmed == PS2 RemoveSounds (GetSoundSystem(1), 6-count down-loop, per-handle StopSound).
void cLegoRacer::RemoveSounds()
{
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    int *p = &m_sounds[5];
    int i = 6;
    do {
        int h = *p;
        if (h != 0) {
            ss->StopSound(h);
            *p = 0;
        }
        p--;
        i--;
    } while (i != 0);
}

// --- cLegoRacer::CreateARacer callees / tables (declared-only; every name from the PS2 twin) ---
extern "C" int __cdecl sprintf(char *buf, const char *fmt, ...);   // 0x00519f9f (CRT)
extern void *__cdecl RacerOpNew(unsigned size);                    // 0x004a4190 operator new
extern const char g_racerNameFmt[];                                // 0x00542d98  "Player %d"
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)
// 0x005544dc is the array include/CinematicGameInterface.h owns; this TU spelled it
// `g_racerViewportCameras`, minting a second symbol (link-closure alias collapse, 2026-07-30). Same name
// AND type there, so repeating the extern here costs no symbol and avoids adding a header dependency.
// g_viewportCameras: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
// g_racerInitBlocks: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
// The three racer subclasses' constructors and the ghost-car ctor, all named by the PS2 twin. They are
// THISCALL member constructors -- the OG sets the receiver with `mov ecx,<allocation>` and pushes only the
// init argument. Declaring them as cdecl free functions instead pushes the allocation as a first argument
// and adds an `add esp,8`, which is a 3-instruction divergence per call site (measured: 76.6% -> below).
// Modelled as uniquely-named declared-only views so no cross-TU type is redefined.
struct cRacerCtorNormal { void *Ctor(char *init); };      // 0x004472c0 cLegoNormalRacer::cLegoNormalRacer
struct cRacerCtorMech   { void *Ctor(char *init); };      // 0x00445ef0 cLegoMechRacer::cLegoMechRacer
struct cRacerCtorBerg   { void *Ctor(char *init); };      // 0x0043e0e0 cLegoBergRacer::cLegoBergRacer
struct cRacerCtorGhost  { void *Ctor(unsigned handle); }; // 0x0044a590 cRacerGhostCar::cRacerGhostCar

// cLegoRacer::CreateARacer(int)  (OG 0x004487b0, 0x1ae bytes; PS2 CreateARacer__10cLegoRacerFi 0x00288c20)
// -- build the racer for session slot `idx`. Fill the per-type init block from the session record (name
// formatted "Player %d", plus the viewport camera and ten copied fields), then allocate and construct the
// subclass the vehicle type selects, attach a ghost-car replay when the record carries one, and run the
// new racer's vtable slot 4 (Initialise).
// TWO OG BEHAVIOURS THAT MUST BE REPRODUCED, NOT "FIXED":
//  * `racer->+0x11c = 0` runs even when the allocation FAILED and racer is NULL. The PS2 twin has that
//    store twice (once inside the 1/3/5/6 arm, once after the switch) and MSVC merged them into one site.
//  * The camera value is assigned to the INCOMING PARAMETER, whose home slot MSVC reuses once `idx` is
//    dead. A separate local would allocate a new slot, grow the frame and shift every [esp+disp].
cLegoRacer *cLegoRacer::CreateARacer(int idx)
{
    char *rec = (char *)&gpRaceData->m_players[idx];
    char buf[24];
    sprintf(buf, g_racerNameFmt, idx);

    idx = 0;                                    // parameter slot reused on purpose — see the note above
    if (*(int *)(rec + 0x10) != -1)
        idx = ((int *)gTheGameManager.m_cameras)[*(int *)(rec + 0x10)];

    char *init = ((char **)gTheGameManager.m_playerRecords)[*(int *)rec];

    String24 name(buf);
    *(String24 *)(init + 4) = name;             // 24-byte struct assign -> rep movsd

    *(int *)(init + 0x48) = idx;
    *(int *)(init + 0x40) = *(int *)(rec + 0xc);
    *(int *)(init + 0x3c) = *(int *)(rec + 8);
    *(int *)(init + 0x34) = *(int *)rec;
    *(int *)(init + 0x38) = *(int *)(rec + 4);
    *(int *)(init + 0x44) = *(int *)(rec + 0x18);
    *(int *)(init + 0x4c) = *(int *)(rec + 0x1c);
    *(int *)(init + 0x50) = *(int *)(rec + 0x338);
    *(int *)(init + 0x54) = *(int *)(rec + 0x33c);
    *(int *)(init + 0x58) = *(int *)(rec + 0x340);

    char *racer = 0;
    switch (*(int *)(init + 0x3c)) {
    case 1:
    case 3:
    case 5:
    case 6:
        {
            void *m = RacerOpNew(0x208);
            if (m != 0)
                racer = (char *)((cRacerCtorNormal *)m)->Ctor(init);
        }
        break;
    case 2:
        {
            void *m = RacerOpNew(0x228);
            if (m != 0)
                racer = (char *)((cRacerCtorMech *)m)->Ctor(init);
        }
        break;
    case 4:
        {
            void *m = RacerOpNew(0x228);
            if (m != 0)
                racer = (char *)((cRacerCtorBerg *)m)->Ctor(init);
        }
        break;
    }

    *(int *)(racer + 0x11c) = 0;

    unsigned ghost = *(unsigned *)(init + 0x44);
    if (ghost != 0) {
        void *m = RacerOpNew(0x46538);
        char *g = m != 0 ? (char *)((cRacerCtorGhost *)m)->Ctor(ghost) : 0;
        *(char **)(racer + 0x11c) = g;
        if (g != 0) {
            *(int *)(racer + 0x114) = *(int *)(g + 0x46534);
            *(int *)(racer + 0x118) = *(int *)(g + 0x46530);
            if ((ghost & 0x18) == 0x10) {
                *(int *)(racer + 0x70) = 0x3f800000;
                *(int *)(racer + 0x60) = *(int *)((char *)gpRaceData->m_racers[ghost & 3] + 0x60);
            }
        }
    }

    ((cLegoRacerVT *)racer)->v04();
    return (cLegoRacer *)racer;
}

// The minifig sub-object held at cLegoRacer+0x8c, as ShutDownObject drives it: slot 7 (vtable +0x1c) is the
// cObject teardown, slot 0 the scalar deleting dtor. Uniquely named so it cannot collide with the
// cLegoMiniFig spine type. NOTE PC reaches this vtable at +0x00 where PS2 uses +0x54 (its MI secondary
// base), and the slots follow the PS2 = PC + 8 rule (PS2 +0x24/+0x08 -> PC +0x1c/+0x00).
// The game-manager singleton OBJECT at 0x005543f8 (NOT a pointer). TUs used to declare per-TU views of
// it under distinct invented names; the alias-closure phase collapsed them onto the one canonical
// `gTheGameManager` in GameControl.h (oracle-attested, LR2.MAP .bss 0x9BC8, Game Control.cpp).

struct cRacerMiniFigVT {
    virtual void *ScalarDtor(char flags);   // slot 0, vtable +0x00
    virtual void s1() {} virtual void s2() {} virtual void s3() {}
    virtual void s4() {} virtual void s5() {} virtual void s6() {}
    virtual void ShutDownObject();          // slot 7, vtable +0x1c
};

// The real input device behind a cController, as the teardown stops it: two vcalls at PC +0x44 and +0x18
// (PS2 +0x4c / +0x20 -- the PS2 = PC + 8 rule again).
struct cRacerRealDeviceVT {
    virtual void d0(); virtual void d1(); virtual void d2(); virtual void d3();
    virtual void d4(); virtual void d5();
    virtual void Stop(int a);               // slot 6,  vtable +0x18
    virtual void d7();  virtual void d8();  virtual void d9();  virtual void d10();
    virtual void d11(); virtual void d12(); virtual void d13(); virtual void d14();
    virtual void d15(); virtual void d16();
    virtual void Release();                 // slot 17, vtable +0x44  (0x44/4 == 17)
};

// cLegoRacer::ShutDownObject()  (OG 0x00448f40, 0x79 bytes; PS2 0x00289520, 240B) -- cObject vtable slot 7.
// Tear the racer down: shut the minifig (@+0x8c) down through its own slot 7, drop the shield and the six
// sounds, run the cObject base teardown, then release this racer's controller -- look it up through the
// control interface and, if it has a real device, release and stop it -- hand the controller slot back to
// the game manager, and finally delete the minifig via its scalar deleting dtor. Body-confirmed 1:1
// against the twin, which names every callee. `this->f8c` is re-derived INLINE at both uses (the OG
// reloads `[esi+0x8c]` for the final null-check rather than caching it).
void cLegoRacer::ShutDownObject()
{
    if (*(void **)((char *)this + 0x8c) != 0)
        ((cRacerMiniFigVT *)*(void **)((char *)this + 0x8c))->ShutDownObject();
    ShutdownShield();
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    RemoveSounds();
    cController *c = g_controlInterface->GetController(this, 0, 0, 1);
    if (c != 0) {
        void *dev = (void *)c->GetRealDevice();
        if (dev != 0) {
            ((cRacerRealDeviceVT *)dev)->Release();
            ((cRacerRealDeviceVT *)dev)->Stop(0);
        }
    }
    gTheGameManager.UnassignController(this);
    if (*(void **)((char *)this + 0x8c) != 0)
        ((cRacerMiniFigVT *)*(void **)((char *)this + 0x8c))->ScalarDtor(1);
}

// cLegoRacer::UpdateObject(float) (PC 0x00448fc0, 0x678 bytes; PS2
// UpdateObject__10cLegoRacerFf at 0x00289610). The PS2 body establishes the source ordering: poll and
// decode player controls (or clear them), clear the alternate bank, update ghost data or AI controls,
// then advance shield/magna/rage/timers and update the checkpoint AI's pose. PC omits the PS2 sound
// cues and uses a different checkpoint-facing branch, retained here from the PC body.
int cLegoRacer::objSlot6(float dt)
{
    cControlData raw;
    Vector look;
    Vector up;
    if (m_racerControl == 1 || m_racerControl == 3) {
        for (int i = 0; i < 2; i++)
            raw.SetAxis(i, 0.0f);
        raw.m_buttons[0] = 0;
        raw.m_buttons[1] = 0;
        g_controlInterface->ReadController(this, &raw, 0, 0);
        m_controls[0].m_edge.CalculateEdgeValues(raw);
        m_controls[0].m_raw = raw;
    } else if (m_raceResult == 1) {
        for (int i = 0; i < 2; i++)
            raw.SetAxis(i, 0.0f);
        raw.m_buttons[0] = 0;
        raw.m_buttons[1] = 0;
        g_controlInterface->ReadController(this, &raw, 0, 1);
        m_controls[0].m_edge.CalculateEdgeValues(raw);
        m_controls[0].m_raw = raw;
    } else {
        m_controls[0].m_edge.buttons = 0;
        m_controls[0].m_edge.buttonEdge = 0;
        m_controls[0].m_edge.analog = 0;
        m_controls[0].m_edge.analogEdge = 0;
        raw.ClearData();
        m_controls[0].m_raw = raw;
    }

    if (m_racerControl == 1 || m_racerControl == 3 || m_racerControl == 4) {
        m_controls[1].m_edge.buttons = 0;
        m_controls[1].m_edge.buttonEdge = 0;
        m_controls[1].m_edge.analog = 0;
        m_controls[1].m_edge.analogEdge = 0;
        raw.ClearData();
        m_controls[1].m_raw = raw;
        if (m_ghostCar != 0) {
            if (m_ghostCar->m_mode == 2) {
                if (m_ghostCar->m_state == 1) {
                    m_ghostCar->OverlayGhostDataForFrame(this);
                    SetPosition(m_ghostCar->m_samplePos, 1);
                    SetOrientation(m_ghostCar->m_sampleDir, 1);
                }
            } else {
                m_ghostCar->m_samplePos = *GetPosition();
                m_ghostCar->m_sampleDir = *GetOrientation();
                m_ghostCar->GenerateGhostDataForFrame();
                if ((m_checkPointInfo->m_flags & 4) != 0)
                    m_ghostCar->GhostLapChecker((m_checkPointInfo->m_flags & 8) != 0);
            }
        }
    } else {
        for (int i = 0; i < 2; i++)
            raw.SetAxis(i, 0.0f);
        raw.m_buttons[0] = 0;
        raw.m_buttons[1] = 0;
        cAIObject *ai = (cAIObject *)m_aiSupervisor->GetAIObject(m_mobile);
        raw = ai->m_control;
        m_controls[1].m_edge.CalculateEdgeValues(raw);
        m_controls[1].m_raw = raw;
    }

    UpdateShield();
    m_magnaTrack.Update();
    CheckRage(dt);

    if (m_rating19c > 0.0f) {
        m_rating19c -= dt;
        if (m_rating19c < 0.0f) {
            m_flags &= ~2;
            m_rating19c = 0.0f;
        }
    }
    if (m_rating1a0 > 0.0f) {
        m_rating1a0 -= dt;
        if (m_rating1a0 < 0.0f) m_rating1a0 = 0.0f;
    }
    if (m_rating1a4 > 0.0f) {
        m_rating1a4 -= dt;
        if (m_rating1a4 < 0.0f) m_rating1a4 = 0.0f;
    }
    if (m_gripLoss > 0.0f) {
        m_gripLoss -= dt * 0.4f;
        if (m_gripLoss < 0.0f) m_gripLoss = 0.0f;
    }

    if (m_racerControl == 1 && (GetControlData(0)->m_buttons[1] & 0x40) != 0)
        m_flags |= 0x100;
    else
        m_flags &= ~0x100;

    if (m_checkPointInfo != 0 && (m_checkPointInfo->m_flags & 1) != 0) {
        unsigned flags = m_checkPointInfo->m_flags;
        cLegoAIObject *ai = (cLegoAIObject *)m_aiSupervisor->GetAIObject(m_mobile);
        ai->m_racerPosition = *GetPosition();
        ai->m_racerOrientation = *GetOrientation();
        if (ai->m_section != 0) {
            ai->m_prevSection = ai->m_section;
            ai->m_prevSectionNode = ai->m_sectionNode;
            cMobilePhysics *physics = (cMobilePhysics *)m_mobile;
            m_aiSupervisor->FindWhereIAm(&ai->m_section, &ai->m_sectionNode,
                                         *physics->GetPosition());
            if (ai->m_section != 0 && ai->m_sectionNode < 8) {
                cAISection::sAINode *node = &ai->m_section->m_nodes[ai->m_sectionNode];
                Matrix *rotation = physics->GetRotationMat();
                if (rotation->m[2] * node->dir.x + rotation->m[5] * node->dir.y +
                    rotation->m[8] * node->dir.z < 0.9f) {
                    ai->m_racerPosition = node->pos;
                    ai->m_racerPosition.y += 0.5f;
                    look.x = 0.0f; look.y = 1.0f; look.z = 0.0f;
                    up.x = 0.0f; up.y = 0.0f; up.z = 0.0f;
                    ai->m_racerOrientation.CreateLineOfSightOri(node->dir, look, up, 0);
                }
            }
        }
        ai->m_i238 = 0;
        ai->m_i218 = 1;
        if (m_racerControl == 1) {
            if ((flags & 4) != 0) {
                if (m_checkPointInfo->m_lap == m_checkPointInfo->m_numLaps) return 1;
                if (m_checkPointInfo->m_numLaps < m_checkPointInfo->m_lap)
                    return 1;
            }
        }
    }
    return 1;
}

// ---------------------------------------------------------------------------------------------------
// cLegoRacer::ProcessNormalRacerCamera(cCamera*,int&,float,float)  (OG 0x00449750, 0xa09 = 2569 B,
// 689 insns, ends `c2 10 00` at 0x0044a156; PS2 ProcessNormalRacerCamera__10cLegoRacerFP7cCameraRiff
// 0x0028a080, 0xb3c -- LR2.MAP:16367, `Lego Racer.cpp`) -- the per-frame chase camera.
//
// TWO BODIES IN ONE, chosen by bit 0x400 of the secondary-manager flag word: the REVERB-GATED CUT camera
// (bits 0x400 set AND the +0x1bc state nonzero) aims from a position offset out of the vehicle along the
// reverb/road axis, and the NORMAL chase camera aims from a smoothed look-ahead point. The cut body still
// reaches the shared tail, so both bodies end with the same `+0x168 = aim - pos` and the same `*mode = 1`.
//
// THE FRAME IS sub esp,0x58 + push ebx/esi/edi with `this` in ESI for the whole body, and the local area
// is EXACTLY six Vectors (0x10..0x54) plus one 12-byte compiler temp at 0x58 -- declaring a seventh Vector
// or a named float blows the frame. THE TWO FLOAT ARGUMENTS ARE MUTATED IN PLACE IN THEIR OWN ARG SLOTS
// ([esp+0x70] pitch, [esp+0x74] speed): in the cut body the incoming pitch is dead and the slot becomes a
// temp, which is only legal because the two bodies' live ranges are disjoint. MSVC6 tiles temporaries into
// dead argument slots; naming a local for them instead moves it into the sub-esp area and fails.
//
// ONLY arg1 IS BY REFERENCE. It is read exactly once, at 0x0044a141, and written through at 0x0044a148 --
// AFTER the three pops and BEFORE add esp,0x58 -- so MSVC keeps no live copy of it anywhere.
//
// THE SAME FLAG FIELD IS READ AT TWO WIDTHS: `mov al,[esi+0xd8]; test al,4` (a BYTE read, 0x00449b6e) and
// `mov eax,[esi+0xd8]; test ah,1` (the DWORD, bit 0x100, 0x00449982 / 0x00449fb4). Both widths are in the
// source below because both are in the OG.
//
// |fabs(x)| HERE IS AN INTEGER SIGN-BIT CLEAR THROUGH A STACK SLOT (`mov ecx,[t]; and ecx,7FFFFFFFh;
// mov [t],ecx; fld [t]`), three times, all in ONE slot -- so it is one inlined helper whose float
// parameter is that slot, not three variables and not the x87 `fabs` (which would emit one instruction).
//
// [inferred] field names: +0xac one-shot flag, +0xd8 flags, +0xfc blend weight, +0x12c smoothed FOV,
// +0x168 aim delta, +0x174 saved up-vector, +0x180 smoothed camera position, +0x1bc/+0x1c0 the cut
// state/counter pair, +0x1e8 the vehicle object (its own physics sub-object at +0x58, a Vector at +0x118).
// The return type is read off the bytes (0 at E1, 1 at E2); the PS2 twin declares void.

// TU-local view of the receiver. include/LegoRacer.h's cLegoRacer is a declared-only flat class that does
// NOT declare this row, and adding the declaration there is a spine edit (escalated, not applied); the
// definition therefore hangs off a TU-local view -- the same device the four CALLERS of this row already
// use (sRacerShieldView in src/car/LegoCar.cpp, cBergRacerCamView in src/legobergracer/LegoBergRacer.cpp,
// cMechRacerCamView in src/legomechracer/LegoMechRacer.cpp). TODO: declare it on cLegoRacer.
struct sRacerCamOwner {
    int ProcessNormalRacerCamera(cCamera *cam, int &mode, float pitch, float speed);
};

// The Vector at vehicle+0x118, seen as the argument of the dot-product helper 0x00431ef0 (thiscall, one
// Vector* stack arg, `ret 4`) AND as three floats. Deliberately TU-local: 0x00431ef0 does not sit in the
// maths.cpp range that owns Normalise, so its owning TU -- and with it the claim that this is
// Vector::GetLengthSquared -- is unattested. [ADDRESS-NAMED; PS2 oracle name GetLengthSquared__6VectorCFv]
struct sCamVec {
    float x, y, z;
    float Dot_431ef0(const sCamVec &other) const;   // 0x00431ef0
};

// |x| the way the OG spells it: clear bit 31 of the float's own slot. `fabs()` would emit the single x87
// instruction instead, which is NOT what the bytes do.
__inline float CamAbs(float v)
{
    *(int *)&v &= 0x7fffffff;
    return v;
}

#define CAMVEC   ((sCamVec *)((char *)*(char **)(b + 0x1e8) + 0x118))
#define CAMPHYS  ((cMobilePhysics *)((char *)cam + 0x58))

extern "C" double sqrt(double x);   // CRT; intrinsic under /O2 -- compiles to a bare FSQRT, no call
#pragma intrinsic(sqrt)

// Pool constants this body needs that include/PoolConstants.h does not declare.
extern float g_pt4_52f400;              // 0x0052f400 (= 0.4f; a SECOND 0.4 slot, distinct object)
extern float g_fifty530fa0;             // 0x00530fa0 (= 50.0f)
extern float g_2pt2374146_53189c;       // 0x0053189c (= 2.2374146f; second slot, cf. g_2pt2374146_530730)
extern float g_90_531938;               // 0x00531938 (= 90.0f; the COMPARE form, the store is an immediate)
extern float g_1over130_53193c;         // 0x0053193c (= 1/130)
extern float g_mpt01_531940;            // 0x00531940 (= -0.01f)
extern float g_pt66666_531944;          // 0x00531944 (= 0.66666f)
extern float g_32_531948;               // 0x00531948 (= 32.0f; the COMPARE form)
extern float g_24_53194c;               // 0x0053194c (= 24.0f)
extern float g_pt89999998_52f3f4;       // 0x0052f3f4 (= 0.9f)
extern float g_pt69999999_52f6e0;       // 0x0052f6e0 (= 0.7f)
extern float g_1pt5_52fa70;             // 0x0052fa70 (= 1.5f)
extern float g_pt04_530388;             // 0x00530388 (= 0.04f)
extern float g_three52f440;             // 0x0052f440 (= 3.0f)

#include "Camera.h"          // cCamera + PointAtThereFromHere 0x004bb120
#include "ReverbArea.h"      // g_reverbState @0x005544bc + cReverbAreaManager::GetReverbArea 0x0043dc40
#include "Secondaries.h"     // g_secondaryManager @0x00554470 (+0x17c/+0x178 flag word is not modelled)
#include "BattleManager.h"   // g_battleMgr @0x00554478

// FUN_00449750  --  definition-site address marker for the body below (OG 0x00449750,
// 0xa09 = 2569 B, 689 insns; PS2 ProcessNormalRacerCamera__10cLegoRacerFP7cCameraRiff
// 0x0028a080). The row's evidence banner is the section header at the top of this block;
// this marker exists so the shared harvester resolves the marker subject to THIS body
// instead of to the sRacerCamOwner view-struct declaration above it.
int sRacerCamOwner::ProcessNormalRacerCamera(cCamera *cam, int &mode, float pitch, float speed)
{
    char *b = (char *)this;
    Vector V, U, S, R, Q, P;

    // The arg is pushed BEFORE Instance() is evaluated: MSVC pushes the arguments, then the object.
    if (cCinematicDirector::Instance()->GetViewportState(F(0x58)) == 1)
        return 0;

    if (*(int *)(*(char **)((char *)gTheGameManager.m_secondaryMgr + 0x17c) + 0x178) & 0x400) {
        // ---- CUT camera body ----
        V = *((cMobilePhysics *)((char *)*(char **)(b + 0x1e8) + 0x58))->GetPosition();
        void *area = ((cReverbAreaManager *)gTheGameManager.m_reverbAreaMgr)->GetReverbArea(V);
        int n;
        if (area == 0 && (F(0xd8) & 4) == 0)
            n = 1;
        else
            n = 0;
        int st = F(0x1bc);
        if (n != st) {
            F(0x1c0)++;
            if (F(0x1c0) >= 5) {
                F(0x1c0) = 0;
                F(0x1bc) = (st == 0);
                F(0xac) = 1;
            }
        } else if (F(0x1c0) > 0)
            F(0x1c0)--;

        if (F(0x1bc) != 0) {
            U.x = -1.0f;
            U.y = 0.0f;
            U.z = 0.0f;
            if (gpRaceData->m_gameMode != 4 && gpRaceData->m_gameMode != 3) {
                if (gpRaceData->m_world == 3)
                    U.x = 1.0f;
                else if (gpRaceData->m_world == 1 || gpRaceData->m_world == 2 || gpRaceData->m_world == 4) {
                    U.x = 0.0f;
                    U.z = 1.0f;
                }
            }
            R = V;
            pitch = (float)sqrt(CAMVEC->Dot_431ef0(*CAMVEC)) * g_2pt2374146_53189c * g_pt4_52f400 + g_24_53194c;
            if (gpRaceData->m_world == 2 && pitch > g_32_531948)
                pitch = 32.0f;
            R.y = R.y + pitch;
            cam->PointAtThereFromHere(R, V, U);

            Matrix *m = ((cMobilePhysics *)((char *)*(char **)(b + 0x1e8) + 0x58))->GetRotationMat();
            float t0 = m->m[0];
            float a = pitch * m->m[6] * g_half52f408;
            float side = pitch * t0 * g_pt66666_531944;
            if (gpRaceData->m_mode == 1) {
                a = a * g_half52f408;
                side = side * g_half52f408;
            }
            if (F(0xd8) & 0x100) {
                R.x = R.x + a;
                R.z = R.z - side;
            } else {
                R.x = R.x - a;
                R.z = R.z + side;
            }
            if (F(0xac)) {
                F(0xac) = 0;
            } else {
                float sx = R.x * g_tenth52f3c8;
                R.y = R.y * g_tenth52f3c8;
                R.z = R.z * g_tenth52f3c8;
                *(float *)(b + 0x180) = g_pt89999998_52f3f4 * *(float *)(b + 0x180);
                *(float *)(b + 0x184) = g_pt89999998_52f3f4 * *(float *)(b + 0x184);
                *(float *)(b + 0x188) = g_pt89999998_52f3f4 * *(float *)(b + 0x188);
                R.x = sx + *(float *)(b + 0x180);
                R.y = R.y + *(float *)(b + 0x184);
                R.z = R.z + *(float *)(b + 0x188);
            }
            cMobilePhysics *cp = CAMPHYS;
            cp->SetPosition(R);
            *(Vector *)(b + 0x180) = R;
            *(Vector *)(b + 0x180) = *cp->GetPosition();
            *(Vector *)(b + 0x168) = R;
            ((Vector *)(b + 0x168))->x = ((Vector *)(b + 0x168))->x - V.x;
            ((Vector *)(b + 0x168))->y = ((Vector *)(b + 0x168))->y - V.y;
            ((Vector *)(b + 0x168))->z = ((Vector *)(b + 0x168))->z - V.z;
        }
    } else {
        // ---- normal chase-camera body ----
        if (gpRaceData->m_mode == 1)
            speed = g_pt69999999_52f6e0 * speed;
        if ((gTheGameManager.m_gameMode == 5 && *(int *)((char *)gTheGameManager.m_battleMgr + 0x58) < 3) ||
            (gTheGameManager.m_gameMode == 4 && *(int *)((char *)gTheGameManager.m_raceMgr + 0x58) < 2)) {
            pitch = g_1pt5_52fa70 * pitch;
            speed = 0.0f;
        }
        cMobilePhysics *vp = (cMobilePhysics *)((char *)*(char **)(b + 0x1e8) + 0x58);
        P = *vp->GetPosition();
        Matrix *m = vp->GetRotationMat();
        U.x = m->m[2];
        U.y = m->m[5];
        U.z = m->m[8];
        V.x = m->m[1];
        V.y = m->m[4];
        V.z = m->m[7];
        S.x = 0.0f;
        S.y = 1.0f;
        S.z = 0.0f;
        if (*(unsigned char *)(b + 0xd8) & 4) {
            float bw = *(float *)(b + 0xfc);
            if (bw >= 1.0f) {
                S = V;
            } else {
                float inv = 1.0f - bw;
                S.z = S.x = 0.0f;
                S.x = V.x * bw + S.x;
                S.y = V.y * bw + inv;
                S.z = V.z * bw + S.z;
                S.Normalise();
            }
        }
        if (CamAbs(S.x - U.x) > gRepeatWidthThreshold ||
            CamAbs(S.y - U.y) > gRepeatWidthThreshold ||
            CamAbs(S.z - U.z) > gRepeatWidthThreshold)
            *(Vector *)(b + 0x174) = U;
        else
            U = Vector(0.0f, 0.0f, -1.0f);

        int ac = F(0xac);
        P.x = g_three52f440 * S.x + P.x;
        P.y = g_three52f440 * S.y + P.y;
        P.z = g_three52f440 * S.z + P.z;
        R = *(Vector *)(b + 0x180);
        float K = pitch * speed * g_half52f408;
        Q.x = (-pitch) * U.x + V.x * K;
        Q.y = (-pitch) * U.y + V.y * K;
        Q.z = (-pitch) * U.z + V.z * K;
        Q.x = Q.x + P.x;
        Q.y = Q.y + P.y;
        Q.z = Q.z + P.z;
        V = Q;
        if (ac)
            F(0xac) = 0;
        else {
            V.x = Q.x - R.x;
            V.y = Q.y - R.y;
            V.z = Q.z - R.z;
            float s = g_pt04_530388;
            float dot = CAMVEC->x * U.x + CAMVEC->y * U.y + CAMVEC->z * U.z;
            if (dot < 0.0f) {
                s = g_mpt01_531940 * dot;
                if (s > g_pt4_52f400)
                    s = g_pt4_52f400;
                s = s + g_pt04_530388;
            }
            V.x = V.x * s;
            V.y = V.y * s;
            V.z = V.z * s;
            R.x = R.x + V.x; V.x = R.x;
            R.y = R.y + V.y; V.y = R.y;
            R.z = R.z + V.z; V.z = R.z;
            V.x = R.x - P.x;
            V.y = R.y - P.y;
            V.z = R.z - P.z;
            float len = (float)sqrt(V.x * V.x + V.y * V.y + V.z * V.z);
            if (len > pitch * g_1pt5_52fa70) {
                float sc = pitch * g_1pt5_52fa70 / len;
                V.x = V.x * sc;
                V.y = V.y * sc;
                V.z = V.z * sc;
            }
            R = P;
            R.x = V.x + P.x;
            R.y = V.y + P.y;
            R.z = V.z + P.z;
        }
        Q = R;
        cMobilePhysics *cp = CAMPHYS;
        cam->PointAtThereFromHere(Q, P, S);
        *(Vector *)(b + 0x180) = *cp->GetPosition();

        if (F(0xd8) & 0x100) {
            Q = P;
            Q.x = g_three52f440 * S.x + Q.x;
            Q.y = g_three52f440 * S.y + Q.y;
            Q.z = g_three52f440 * S.z + Q.z;
            P.x = P.x - g_ten52f3e4 * U.x;
            P.y = P.y - g_ten52f3e4 * U.y;
            P.z = P.z - g_ten52f3e4 * U.z;
            cam->PointAtThereFromHere(Q, P, S);
        }

        int fl = *(int *)(*(char **)((char *)gTheGameManager.m_secondaryMgr + 0x17c) + 0x178);
        if ((fl & 0x1000) && !(fl & 0x400)) {
            float fq = (float)sqrt(CAMVEC->x * CAMVEC->x + CAMVEC->y * CAMVEC->y + CAMVEC->z * CAMVEC->z)
                     * g_2pt2374146_53189c * g_1over130_53193c;
            if (1.0f < fq)
                fq = 1.0f;
            float fov = (fq * g_fifty530fa0 + g_90_531938) * g_quarter52f49c
                      + g_pt75_52f498 * *(float *)(b + 0x12c);
            *(float *)(b + 0x12c) = fov;
            *(float *)((char *)cam + 0x1a4) = fov;
        } else {
            *(float *)((char *)cam + 0x1a4) = 90.0f;
        }

        *(Vector *)(b + 0x168) = Q;
        ((Vector *)(b + 0x168))->x = ((Vector *)(b + 0x168))->x - P.x;
        ((Vector *)(b + 0x168))->y = ((Vector *)(b + 0x168))->y - P.y;
        ((Vector *)(b + 0x168))->z = ((Vector *)(b + 0x168))->z - P.z;
    }

    mode = 1;
    return 1;
}

// ---------------------------------------------------------------------------------------------------
// cLegoRacer::UpdateRage(float)  (OG 0x0044a160, 0x46, ends `c2 04 00` at 0x0044a1a3 then TEN `90`;
// PS2 UpdateRage__10cLegoRacerFf 0x28ac40, 80 bytes) -- advance the rage level @+0x190 by dt and clamp
// it into [0,1]. ORACLE-ATTESTED name and signature, and the PC address is bracketed by two rowed
// cLegoRacer rows in THIS TU in the roster's own order: ProcessNormalRacerCamera 0x00449750 (0xa09,
// ending 0x0044a159) and BeginCutScene 0x0044a4c0. CheckRage 0x0044a1b0 and ProcessMessage share the
// same hole and are still unwritten.
//
// THE SUM STAYS LIVE IN st(0) ACROSS BOTH COMPARES: the OG uses `fst` (store, keep) for the member and
// compares the register, never reloading -- so the member re-read is written plainly and VC6 does the
// rest, exactly as cWeaponPickup::UpdateObject already documents for its own sum.
//
// **THE SAME LITERAL 1.0f APPEARS TWICE IN TWO DIFFERENT FORMS**: `fcom dword ptr [0x0052f2d0]` for the
// COMPARE (VC6 pools an x87 compare operand) and `mov dword ptr [ecx+0x190],0x3f800000` for the STORE
// (a plain immediate). Same for 0.0f: `fcomp [0x0052f2f0]` vs `mov ...,0`. One source literal each.
//
// The bare `fstp st0` on the clamp-to-1 arm is compiler x87 cleanup, not source.
void cLegoRacer::UpdateRage(float dt)
{
    m_rage = dt + m_rage;
    if (m_rage > 1.0f)
        m_rage = 1.0f;
    else if (m_rage < 0.0f)
        m_rage = 0.0f;
}

// ---------------------------------------------------------------------------------------------------
// cLegoRacer::CheckRage(float)  (OG 0x0044a1b0, 0xca, ends `c2 04 00` at 0x0044a277 then SIX `90`;
// PS2 CheckRage__10cLegoRacerFf 0x28ac90, 196 bytes) -- the consumer side of the three-float rage block
// UpdateRage above feeds. ORACLE-ATTESTED, and it sits between UpdateRage 0x0044a160 (now rowed) and
// ProcessMessage 0x0044a280 in exactly the roster's order, all inside this TU.
//
//   +0x190  the rage LEVEL that UpdateRage fills and this decays
//   +0x194  a derived strength, set to 0.5f at full rage and 0.25f otherwise
//   +0x198  a per-frame REQUEST flag: zero means nothing asked for rage this frame, and every exit
//           path clears it, so it is re-armed by the caller each frame.
//
// **THE 1.0f TEST IS AN INTEGER COMPARE AND THE 0.0f TESTS ARE NOT -- AND THAT IS THE COMPILER, NOT THE
// SOURCE.** `cmp dword ptr [ecx+0x190],0x3f800000` for `== 1.0f`, but `fld`/`fcomp [0x0052f2f0]` for
// every `== 0.0f`. VC6 may lower a float equality against a constant to a 32-bit integer compare only
// when that constant has a UNIQUE bit pattern; 0.0f has two (+0 and -0), so it cannot. Both are written
// as ordinary float comparisons here.
//
// The zeroing runs share one `xor eax,eax` register: VC6 materialises the zero once when two or more
// stores need it, where UpdateRage's single store used a plain immediate.
//
// *** PARKED AT 95.5% skeleton / 100.0% CONTROL FLOW / 44 insns vs 44 -- NOT byte-matched. ***
// THE RESIDUAL IS TWO INSTRUCTIONS OF BLOCK ORDER AND NOTHING ELSE: the OG lays the tail blocks out as
// [triple-zero+ret] [0x0044a25c: xor/f194/f198/ret] [0x0044a26d: f198=0/ret]; we emit the last two the
// other way round. Same instructions, same operands, same branch kinds -- the diff is literally
// `mov dword ptr [ecx+0x198],0` + `ret 4` appearing before rather than after the four-instruction block.
// THREE SPELLINGS MEASURED, DO NOT RE-TRY: (1) early `if (f198 == 0.0f) { ...; return; }` -- INVERTED
// THE FIRST BRANCH (jz for jnz), 88.6% / CF 80.0; (2) `if (f198 != 0.0f) { ...; f198 = 0; return; }`
// with the zero pair after -- 95.5%, blocks swapped; (3) the present explicit `else { ...; return; }`
// with the shared trailing store -- 95.5%, identical output to (2). Source order of the two exits does
// not steer VC6's placement here.
void cLegoRacer::CheckRage(float dt)
{
    // BRANCH-ARM ORDER IS FALL-THROUGH: the OG `jnz`s the request-is-zero case AWAY to a block placed
    // after the main body, so the main body is the fall-through and the test is `!= 0.0f`. Writing it
    // as an early `== 0.0f` return emitted `jz` instead -- measured, one inverted branch, 88.6%.
    if (m_rageRequest != 0.0f) {
        if (m_rage != 0.0f && m_rageStrength == 0.0f) {
            if (m_rage == 1.0f)
                m_rageStrength = 0.5f;
            else
                m_rageStrength = 0.25f;
        }

        if (m_rage > 0.0f) {
            m_rage = m_rage - dt * 0.2f;
            if (m_rage <= 0.0f) {
                m_rage = 0.0f;
                m_rageStrength = 0.0f;
                m_rageRequest = 0.0f;
                return;
            }
        }
    } else {
        // The else-arm is written BEFORE the shared trailing store, which is what puts the OG's
        // 0x0044a25c block ahead of 0x0044a26d. Ending the if-arm with its own `f198 = 0; return;`
        // instead emitted the two blocks the other way round -- measured, two instructions, 95.5%.
        m_rageStrength = 0.0f;
        m_rageRequest = 0.0f;
        return;
    }

    m_rageRequest = 0.0f;
}

#include "String24.h"    // String24 + its INLINED operator== -- the whole of ProcessMessage below
#include "StoryControl.h"   // g_storyMgr @0x00554484 + GoldenBrickCollected / BonusVortexActivated
                            // + cCarUpgradeAwards::HasCarUpgrade (0x00410e70), used by TriggerShield

// The 8-byte forced-texture record TriggerShield builds is sRacerForcedTexture (include/LegoRacer.h).

// cLegoRacer::TriggerShield(float)  (OG 0x0044afb0, 0xa5 bytes; PS2 TriggerShield__10cLegoRacerFf) --
// start this racer's shield. The racer-side twin of cLegoMiniFig::TriggerShield (0x00451540, byte-DONE),
// which this is written from -- but the two are NOT mirrors: the minifig arms its timers with the
// ARGUMENT, and this one discards the argument and arms both with a literal 2.5f.
//
// SHAPES PINNED FROM THE LISTING:
//  (1) **THE FLOAT ARGUMENT IS ACCEPTED AND NEVER READ.** `ret 4` gives the arity, but no `[esp+..]`
//      load of it exists; the only stack traffic is the 8-byte local aggregate.
//  (2) FOUR guards, ALL jumping to the one shared epilogue: no shield fitted (+0x1b4 == -1); no session
//      (gpRaceData+4 == 0); then, **ONLY WHEN +0x64 != 2**, the story check
//      `g_storyMgr->m_carUpgradeAwards.HasCarUpgrade(1)`; and finally the timer still running.
//  (3) `fld [+0x1a8] / fcomp 0.0f / fnstsw / test ah,0x41 / jz epilogue` -- C0 and C3 both clear means
//      GREATER, so the work runs only when the remaining time is <= 0.
//  (4) The aggregate is passed BY POINTER (`lea edx,[esp+4]; push edx`), and +0x1b4 -- the same field
//      guard (2) tests as a DWORD against -1 -- is re-read here as a WORD.
//  (5) The tail materialises 2.5f ONCE in a register (`mov eax,0x40200000`) and stores it to BOTH
//      +0x1a8 and +0x1ac.
void cLegoRacer::TriggerShield(float duration)
{
    if (m_shieldTexture == -1)
        return;
    int session = RaceData()->m_storyActive;
    if (session == 0)
        return;
    if (m_i64 != 2) {
        if (gTheGameManager.m_storyMgr->m_current.m_carUpgrades.HasCarUpgrade(1) == 0)
            return;
    }
    if (m_shieldTimeLeft > g_zero52f2f0)
        return;

    sRacerForcedTexture pair;
    pair.texture = (short)m_shieldTexture;
    pair.mode = 1;
    pair.b6 = 0;
    pair.b7 = 0;
    SetForcedTexture(&pair.mode);
    SetForcedMaterial(m_shieldMaterial);
    UpdateShield();

    m_shieldTimeLeft = 2.5f;
    m_shieldDuration = 2.5f;
}

// [inferred] TU-LOCAL CAST-ONLY VIEW of the four different objects ProcessMessage vcalls, pinned only
// at the slots it uses. Never instantiated, so it mints no symbol. Slot 15 is ProcessMessage itself --
// cross-TU confirmed: arm 1 hands g_weaponsManager the same {racer, extra} pair that
// cWeaponsManager::ProcessMessage (src/weapons/WeaponsManager.cpp, byte-matched) reads back out.
struct sRacerMsgTarget {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14();
    virtual void ProcessMessage(String24 &name, void *param);   // slot 15 -> vtbl+0x3c
    virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual void v21(); virtual void v22(); virtual void v23();
    virtual void Slot24();                                      // slot 24 -> vtbl+0x60
    virtual void v25();
    virtual void Slot26(void *what);                            // slot 26 -> vtbl+0x68
    virtual void Slot27();                                      // slot 27 -> vtbl+0x6c
};

// [inferred] the 8-byte outgoing argument the "HIT A PICKUP" arm builds on the stack -- the ENTIRE
// frame (`sub esp,8`). It is the SAME struct src/weapons/WeaponsManager.cpp calls sWmMsgParam and
// reads back for PLAYER WANTS WEAPON; spelled locally rather than promoted, since neither TU owns it.
struct sRacerWantsWeapon {
    void *racer;    // +0x00
    void *extra;    // +0x04
};

// [inferred] cast-only view for the racer's own sound call. SAME SPELLING AS src/menu/Menu.cpp's
// cRacerSndV -- 0x0044abd0 is oracle-attested as cLegoRacer::PlaySound(cLegoRacer::eRacerSounds) const.
struct cRacerSndV { void PlaySound(int snd); };

// [inferred] the object at 0x005544b4. **DELIBERATELY NOT NAMED**: three TUs already spell this global
// three different ways (g_gravitySource5544b4 in LegoCar.cpp, g_bonusOwner5544b4, g_bonusTimerObj5544b4),
// so it has no settled typed home and this TU does not invent a fourth. Address-named, cast at use.
// g_obj5544b4: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

extern String24 LRMSG_PlayerWantsWeapon;   // 0x00576f80 "PLAYER WANTS WEAPON"
extern String24 LRMSG_HitAPickup;          // 0x00577078 "HIT A PICKUP"
extern String24 LRMSG_HitRacer;            // 0x00577030 "HIT A RACER"
extern String24 LRMSG_HitAGoldenBrick;     // 0x00577060 "HIT A GOLDEN BRICK"
extern String24 LRMSG_HitABonusVortex;     // 0x00576f50 "HIT A BONUS VORTEX"
extern String24 LRMSG_HitByCorkScrew;      // 0x00576fc8 "HIT BY CORK SCREW"
extern String24 LRMSG_HitBySlizer;         // 0x00577048 "HIT BY SLIZER"
extern String24 LRMSG_HitByBloodhound;     // 0x00576fe0 "HIT BY BLOODHOUND"
extern String24 LRMSG_HitAnIceSpike;       // 0x00576f98 "HIT AN ICE SPIKE"
extern String24 LRMSG_HitABonusPickup;     // 0x00576f68 "HIT A BONUS PICKUP"

// cLegoRacer::ProcessMessage(String24&, void*)  (OG 0x0044a280, 0x236, ends `c2 08 00` at 0x0044a4b3;
// PS2 ProcessMessage__10cLegoRacerFR8String24Pv 0x28ad20, 1204 bytes)
//
// The racer's reaction to every gameplay collision message. **NINE ARMS, AND ONLY ONE OF THEM RETURNS**
// -- every other arm falls through into the next compare, so these are nine INDEPENDENT `if`
// statements, not a chain. Written as a chain VC6 emits a `ret 8` per arm and the tail cannot match.
//
// The whole frame is `sub esp,8`: the single 8-byte struct arm 1 builds.
void cLegoRacer::ProcessMessage(String24 &msg, void *param)
{
    if (msg == LRMSG_HitAPickup) {
        // SHORT-CIRCUIT `||`: the OG tests the pointer, jumps INTO the body when it is null, and only
        // then compares the far field -- so the null check cannot be a separate nested `if`.
        cRacerGhostCar *o = m_ghostCar;
        if (o == 0 || o->m_mode != 2) {
            sRacerWantsWeapon s;
            s.racer = this;
            s.extra = param;
            ((sRacerMsgTarget *)gTheGameManager.m_weaponsMgr)->ProcessMessage(LRMSG_PlayerWantsWeapon, &s);
        }
    }

    // THE ONLY ARM THAT RETURNS, on both paths.
    if (msg == LRMSG_HitRacer) {
        if (gTheGameManager.m_gameMode == 6) {
            ((sRacerMsgTarget *)gTheGameManager.m_bonusGameMgr)->Slot27();
            return;
        }
        cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon((cLegoRacer *)this);
        if (w != 0)
            ((sRacerMsgTarget *)w)->ProcessMessage(LRMSG_HitRacer, param);
        return;
    }

    if (msg == LRMSG_HitAGoldenBrick) {
        if (m_racerControl == 1) {
            ((cRacerSndV *)this)->PlaySound(4);
            gTheGameManager.m_storyMgr->GoldenBrickCollected((cGoldenBrick *)param);
        }
    }

    if (msg == LRMSG_HitABonusVortex) {
        if (m_racerControl == 1)
            gTheGameManager.m_storyMgr->BonusVortexActivated((const cBonusVortex *)param);
    }

    if (msg == LRMSG_HitByCorkScrew)
        ((cLegoRacerVT *)this)->Slot32(4, 255.0f, 0);

    if (msg == LRMSG_HitBySlizer) {
        ((cLegoRacerVT *)this)->Slot32(5, 0.0f, 0);
        ((sRacerMsgTarget *)param)->Slot24();
    }

    if (msg == LRMSG_HitByBloodhound)
        ((cLegoRacerVT *)this)->Slot32(3, 170.0f, 0);

    if (msg == LRMSG_HitAnIceSpike)
        ((cLegoRacerVT *)this)->Slot32(9, 200.0f, 0);

    if (msg == LRMSG_HitABonusPickup) {
        if (m_racerControl == 1)
            ((sRacerMsgTarget *)gTheGameManager.m_bonusGameMgr)->Slot26(param);
    }
}
