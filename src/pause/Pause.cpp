// Pause.cpp -- cPauseMode, the global pause-mode game object (LR2, PC).
// Cluster 0x4bb670-0x4bb9b0 (fresh vein; picked from pick_next_tu 0x4bb670/0x4bb8f0 runs).
// Anchored by the "Global Pause Mode" name string (0x54a3c8) fed to the ctor + vtable @0x5360d0.
// PS2 oracle: Pause.cpp / class cPauseMode (SetTimeBlock(float), IsPauseTimeBlockOn() named there).
// A single global instance lives at 0x679f88; the __fastcall free wrappers forward to it. Backend base.
//
// Layout (fields observed here; base cGameMode occupies +0x00..+0x57, vtable ptr @+0x00):
//   +0x58 active flag         +0x5c pauseCb valid   +0x60 unpauseCb valid   +0x64 pauseCb obj
//   +0x68 unpauseCb obj       +0x6c snapshot time   +0x70 time-block expiry  +0x74 interface ptr

#include "Pause.h"   // cPauseMode spine (this TU owns the pause-mode methods; bodies below)

// FUN_00434150 -- global "current time in seconds" clock (returns on the x87 stack). The OG passes
// the caller's `this` in ECX at the callsite (fastcall-shaped), so model it with a void* arg.
extern float __fastcall GetGameTime_00434150(void *self);

// The shared 0.0f pool constant @0x0052f2f0. Kept as an EXTERNAL scalar (not a literal 0.0f) so the
// compare emits FCOMP [mem] exactly as the OG does, not an FLDZ/FTST fold.
// This TU used to spell it `g_pauseTimeEpsilon` and, worse, declared it `const` -- MSVC mangles
// `const float` as `@@3MB` vs `@@3MA`, so that was a THIRD symbol on the address even though two other
// TUs already had their own names for it (link-closure alias collapse, 2026-07-30). Non-const now, so
// all three consumers name one symbol; extern-with-no-initialiser still cannot be constant-folded.
extern float g_zero52f2f0;   // 0x0052f2f0  (= 0.0f)

// cPauseMode::cPauseMode(sInitCObject*)  (OG 0x004bb6f0, 0x46; PS2 ctor inlined into its static init) --
// the global pause-mode object: a cObject of type 9 with no physics body, every own field cleared and the
// time block disarmed (-1.0f). The OG builds the by-value eObjType straight in the outgoing slot
// (`push ecx / mov ecx,esp / push 9 / call eObjType::eObjType`).
cPauseMode::cPauseMode(sInitCObject *init)
    : cObject(eObjType(9), init, 0),
      f58(0), f5c(0), f60(0), f64(0), f68(0), f6c(0), f70(-1.0f), f74(0)
{
}

// The global pause-mode object (LR2.MAP: gPauseMode, Pause.cpp). Its compiler-generated dynamic initializer is
// 0x004bb660 (construct 0x004bb670 + atexit registration 0x004bb6d0 of the teardown 0x004bb6e0). The descriptor:
// ctl 10, name `Global Pause Mode` (0x0054a3c8), no owner ("" @0x00553888) -- the owner temporary is built first.
#include "InitCObject.h" g_pauseMode(&sInitCObject(10, String24("Global Pause Mode"), String24("")));   // 0x00679f88

// FUN_004bb740 -- store the pause interface pointer @+0x74.
void cPauseMode::SetInterface(void *p)
{
    f74 = (cPauseInterface *)p;
}

// FUN_004bb750 -- clear the pause interface pointer (ignores its stack arg; OG RET 4).
void cPauseMode::ClearInterface(void *)
{
    f74 = 0;
}

// FUN_004bb760 -- register the pause callback object; raise its valid flag @+0x5c.
void cPauseMode::PauseGame(void *p)
{
    f5c = 1;
    f64 = p;
}

// FUN_004bb780 -- register the unpause callback object; raise its valid flag @+0x60.
void cPauseMode::UnpauseGame(void *p)
{
    f60 = 1;
    f68 = p;
}

// FUN_004bb970 -- drop the pause callback (clear its valid flag).
void cPauseMode::CleanupPossiblePauseLock()
{
    f5c = 0;
}

// FUN_004bb8f0 -- arm a time block: expiry = now + dt.
// ---------------------------------------------------------------------------------------------
// UpdatePauseMode scaffolding. Every piece below was ALREADY modelled elsewhere in the tree; nothing
// here is invented.
#include "GameLoopTimeController.h"  // cGameLoopTimeController -- the function-local static's class
#include "SoundInterface.h"          // cSoundInterface::GetSoundSystem(int) @0x004af2f0
#include "BuilderCommon.h"           // gOverlayMgr (cOverlayManager @0x00655228) -- UpdatePauseMode

// 0x006ff530. Named in src/object/AppMainLoop.cpp; the frame count handed to UpdateSound each tick.
extern unsigned int g_frameCounter;

// 0x004bb7a0 / 0x004bb7f0 -- the two one-shot callback dispatchers. Both are NULLARY THISCALLS on
// cPauseMode (the OG leaves the entry `this` in ecx and calls straight through), and both are reached
// ONLY from UpdatePauseMode. ADDRESS-NAMED on purpose: neither is attested. Declared on cPauseMode in
// include/Pause.h since 2026-12-04 (was a .cpp-local cPauseModeDispatch view); the +0x74 object is the
// header's cPauseInterface (merged the old cPauseTickListener / cPauseBeginListener views).

// cPauseMode::UpdatePauseMode()  (OG 0x004bb850, 0x9d bytes, BARE `ret` at 0x004bb8ec -- nullary
// thiscall -- then THREE `90`, with SetTimeBlock at 0x004bb8f0) -- the per-frame pause tick. Fire the
// two pending one-shot callbacks, and if pause mode is active, advance the clock snapshot, hand the
// delta to the interface object, and pump the sound system.
//
// **THIS WAS THE LAST HOLE IN src/pause (10 rows, all DONE). Decoded in 35c and banked IDENTIFIED
// before it was written; the decode is in the row's `match` field verbatim.**
//
// **THE FUNCTION-LOCAL STATIC IS THE WHOLE REASON THIS WAITED.** VC6 emits it as: test bit 0 of the
// guard byte at 0x006ff500, and on the 0->1 edge set the bit, run the ctor on the object at 0x006ff520,
// and register the dtor thunk 0x004038d0 with atexit 0x00519f5e. **A function-local static emits that
// guard AT THE POINT OF DECLARATION (33m), so the declaration has to sit exactly where the guard test
// appears -- after the listener call, before the sound pump.** src/bonusgame/BonusGamesCommon.cpp
// already carries the identical construct on the SAME guard byte and the SAME object, which is what
// identified the class: the ctor 0x004a3810 is an ICF fold of cGameLoopTimeController::ResetTimer, so
// both spellings target one address. **The matcher masks call reloc operands, so a green score does NOT
// prove the reloc resolves where the OG's does -- the CONSTRUCT is what is being matched.**
//
// **THE LITERAL 1 IS WRITTEN AT ALL THREE SITES, NOT SHARED.** The OG keeps it in ebx and reuses it as
// the `== 1` comparand twice, the guard bit, and the pushed argument to GetSoundSystem; per 34b/34c/34r
// that CSE is the compiler's to make, not the source's.
void cPauseMode::UpdatePauseMode()
{
    if (f5c == 1) {
        f5c = 0;
        Fn4bb7a0();
    }
    if (f60 == 1) {
        f60 = 0;
        Fn4bb7f0();
    }
    if (f58 == 0)
        return;

    // `fld st0` duplicates the clock read so ONE call feeds both the delta and the new snapshot.
    float now = GetGameTime_00434150(this);
    float delta = now - f6c;
    f6c = now;

    if (f74 != 0)
        f74->OnTick(delta);

    static cGameLoopTimeController s_timer(0);

    cSoundInterface::GetSoundSystem(1)->UpdateSound(g_frameCounter);
}

void cPauseMode::SetTimeBlock(float dt)
{
    f70 = GetGameTime_00434150(this) + dt;
}

// FUN_004bb910 -- is the time block still active? Expires (and disarms) once now passes the window.
int cPauseMode::IsPauseTimeBlockOn()
{
    if (f70 < g_zero52f2f0)
        return 0;
    float now = GetGameTime_00434150(this);
    if (now < f6c) {
        f70 = -1.0f;
        return 0;
    }
    if (f70 < now) {
        f70 = -1.0f;
        return 0;
    }
    return 1;
}

// ---- global-singleton free wrappers (the pause mode lives at 0x679f88) --------------------------
// The instance is `g_pauseMode`, declared by Pause.h (included above). This TU used to re-declare it
// locally as `g_PauseMode`; that case-only spelling difference minted a SECOND symbol at 0x00679f88
// (link-closure alias collapse, 2026-07-30) -- do not re-introduce a local extern here.

// FUN_004bb980 -- set the global pause mode's interface pointer.
void __fastcall Pause_SetInterface(void *p)
{
    g_pauseMode.SetInterface(p);
}

// FUN_004bb990 -- clear the global pause mode's interface pointer.
void __fastcall Pause_ClearInterface(void *p)
{
    g_pauseMode.ClearInterface(p);
}

// cPauseModeController::BeginPauseMode(cObject*)  (OG 0x004bb9a0, 0x07 bytes; PS2 0x2da7c0) -- record the object
// that is entering pause (@+0x4). (PS2 stores it @+0 as there is no vtable; the PC controller is polymorphic.)
void cPauseModeController::BeginPauseMode(void *obj)
{
    m_pausedObj = obj;
}

// cPauseModeController::UpdatePauseMode(float)  (OG 0x004bb9b0, 0x12 bytes; PS2 0x2da7e0) -- while paused only the
// overlay manager keeps running: the twin is a single tail call cOverlayManager::UpdateObject(&gOverlayManager, dt).
void cPauseModeController::UpdatePauseMode(float dt)
{
    gOverlayMgr.UpdateObject(dt);
}
// cPauseMode::Fn4bb7a0()  (OG 0x004bb7a0, 0x50 bytes) -- THE PAUSE-APPLY DISPATCHER, the first of
// the two one-shot callbacks UpdatePauseMode fires. **THE NAME AND THE DECLARATION WERE ALREADY IN THIS
// FILE** (a cPauseModeDispatch view in 34x/34z; on cPauseMode since 2026-12-04): address-named on purpose, because nothing
// attests it -- the PS2 inlines this body into UpdatePauseMode, exactly like SetInterface/ClearInterface.
//
// FIFTEEN bytes of 0x90 leading filler (UnpauseGame ends 0x004bb791); ends `c3` at +0x4f, so the CODE
// EXTENT is 0x50. **THE 0xa3 HOLE HOLDS TWO FUNCTIONS** -- the release dispatcher Fn4bb7f0 is the second.
//
// What it does: snapshot the clock into +0x6c, tell the pause interface at +0x74 that the object at +0x64
// is entering pause (its vtable slot 2), disable the control interface, mute the sound system, silence the
// input manager, and finally raise the active flag +0x58. **EVERY FIELD IT TOUCHES IS ALREADY MODELLED IN
// include/Pause.h**, so nothing new was added to the spine; the receiver is a cPauseMode reached through
// the view, so the fields come off a base cast.
//
// The three undeclared vtable slots use TU-LOCAL placeholder-virtual views rather than widening a shared
// header: SoundInterface.h's cSoundSystem view already has a `vp11()` at this exact slot but declares it
// nullary, and giving it the argument here would re-gate that header's whole closure for one call.
// The two globals are ADDRESS-ANCHORED on purpose -- 0x0054a330 is `g_controlInterface` in GameControl.h
// (21 dirs of closure) and 0x00549e80 is `g_inputManager` in InputManager.h, and this file's own
// 2026-07-30 note warns that a same-address/different-type extern mints a SECOND symbol. These names say
// the address out loud instead of pretending to be the canonical ones.
struct cPauseCtrlIface {              // the control interface @0x0054a330
    void Fn4b8f40(int enable);              // 0x004b8f40 [address-anchored; NOT attested]
};
struct cPauseSoundVT {                // what cSoundInterface::GetSoundSystem(1) returns
    virtual void s0();  virtual void s1();  virtual void s2();  virtual void s3();
    virtual void s4();  virtual void s5();  virtual void s6();  virtual void s7();
    virtual void s8();  virtual void s9();  virtual void s10();
    virtual void SetPaused(int on);         // slot 11 (vtable +0x2c)
};
struct cPauseInputVT {                // the input manager @0x00549e80
    virtual void SetEnabled(int on);        // slot 0 (vtable +0x00)
};
extern cPauseCtrlIface *gp_iface54a330;   // 0x0054a330 (canonically g_controlInterface)
extern cPauseInputVT   *gp_input549e80;   // 0x00549e80 (canonically g_inputManager)

void cPauseMode::Fn4bb7a0()
{
    f6c = GetGameTime_00434150(this);

    if (f74 != 0)
        f74->OnPauseBegin(f64);

    gp_iface54a330->Fn4b8f40(1);
    ((cPauseSoundVT *)cSoundInterface::GetSoundSystem(1))->SetPaused(1);
    gp_input549e80->SetEnabled(0);

    f58 = 1;
}

// cPauseMode::Fn4bb7f0()  (OG 0x004bb7f0, 0x53 bytes) -- THE PAUSE-RELEASE DISPATCHER, second
// occupant of the same 0xa3 hole and the mirror of Fn4bb7a0 above. Entry is at 0x004bb7f0 with NO leading
// filler (Fn4bb7a0 ends exactly there); ends `c3` at +0x52, so the CODE EXTENT is 0x53, followed by 13
// bytes of 0x90 before UpdatePauseMode at 0x004bb850.
//
// **IT IS NOT A MIRROR IMAGE -- THREE THINGS DIFFER, AND ALL THREE ARE IN THE BYTES:**
//   * the interface notification is vtable **slot 3** (+0x0c) and takes **NO argument**, where the apply
//     half calls slot 2 with the +0x64 object;
//   * the control-interface / sound / input calls pass the INVERTED flag (0, 0, 1 vs 1, 1, 0);
//   * **the sound and input restores sit behind a SECOND guard on +0x68** (the unpause-callback object)
//     that the apply half does not have -- so a release with no registered unpause object still clears
//     the active flag and re-enables control, but leaves sound and input alone.
// The clock snapshot into +0x6c and the trailing `[esi+0x58] = 0` are the only parts that mirror exactly.
void cPauseMode::Fn4bb7f0()
{
    f6c = GetGameTime_00434150(this);

    if (f74 != 0)
        f74->OnPauseEnd();

    gp_iface54a330->Fn4b8f40(0);

    if (f68 != 0) {
        ((cPauseSoundVT *)cSoundInterface::GetSoundSystem(1))->SetPaused(0);
        gp_input549e80->SetEnabled(1);
    }

    f58 = 0;
}

