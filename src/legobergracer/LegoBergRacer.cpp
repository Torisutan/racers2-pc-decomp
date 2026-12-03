// Lego Berg Racer.cpp — cLegoBergRacer (the berg/snow racer variant). PS2 twin Lego Berg Racer.cpp /
// cLegoBergRacer. Backend base. See include/LegoBergRacer.h. Located via tools/worklist.py; each body
// PS2-confirmed vs its twin before reconstructing.

#include "LegoBergRacer.h"
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem (footstep-sound stop)
#include "Maths.h"            // Quaternion (SetDefaultMode's 0x10-byte orientation temp)

extern float g_one52f2d0;     // 0x0052f2d0 (= 1.0f; shared pool constant, see PoolConstants.h)
                              // g_zero52f2f0 (0x0052f2f0) comes in via LegoRacer.h
extern float g_tenth52f3c8;   // 0x0052f3c8 (= 0.1f)   ModeRunning's footstep threshold

// The shadow texture SetShadowable asks the renderer for, homed in src/data/StringConstants.cpp. This
// file used to pass the truncated prefix "game data\\common\\effects"; the OG pushes 0x00542348 at
// 0x0043e180, the full path to mini_shadow.tga (its only occurrence in the image), so bergs shadow onto a
// file that does not exist as written. Repo-local name, like every pooled literal here.
extern char g_miniShadow542348[]; // 0x00542348  "game data\common\effects\shadow\mini_shadow.tga"
// ModeRunning's two run-scale multipliers are SOURCE LITERALS, not named externs: 3.0f pools to
// g_three52f440 (0x0052f440) and 0.2f to g_fifth52f6e4 (0x0052f6e4). Writing them as the externs made VC6
// commute both products and TAIL-MERGE the shared `fmul` -- see the note on ModeRunning below.

// The cAnimMaster hanging off this+0x1f8, as the mode ticks drive it. include/AnimMaster.h models
// SetManualParameters as (int,int,int,int) because every EXISTING byte-matched caller passes raw float
// BITS (0x3f800000) as ints; the oracle's real signature is (int,float,float,float) and this TU passes a
// COMPUTED float, which needs the float-typed declaration to get the `push ecx / fstp [esp]` shape rather
// than an int round-trip. Per-TU view with a unique name, per this file's cBergSoundView pattern.
struct cBergAnimView {
    // Both ROWED (Anim Master.cpp): 0x004c5560 cAnimMaster::FindAnimationID(char*, int) and
    // 0x004c5640 cAnimMaster::InitAnimIDIntoSlot(int, int). Declared on this per-TU view rather than
    // pulled from include/AnimMaster.h, which has 9 TU includers and is therefore not editable here.
    int  FindAnimationID(char *name, int load);                        // 0x004c5560
    void InitAnimIDIntoSlot(int animId, int slot);                     // 0x004c5640
    void SetManualParameters(int i, float x, float y, float unused);   // 0x004c56a0, ret 0x10
};

// cControlData is only forward-declared in LegoRacer.h, so reaching the button word through the shared
// accessor needs a value CAST -- and that extra cast node costs the load its register (VC6 stops reusing
// the returned pointer's EAX). A per-TU view whose GetControlData returns a COMPLETE type makes the button
// read a plain member access. +0x00 is the held-button bitfield; 0x100 is the "start running" button.
// cBergSkeleton::SpecialCameraControl(cCamera*, int&)  (OG 0x0043e450, 0x27 bytes, ends 0x0043e476 then
// nine `90`; PS2 0x00360740, 0x30) -- hand the camera straight to the racer's normal-camera worker with a
// FIXED pitch of 8.0f and speed 1.0f, then report handled. The racer pointer hangs off this+0x39c.
//
// BOTH FLOATS ARE LITERALS, NOT EXTERNS: the OG pushes `68 00 00 80 3f` and `68 00 00 00 41` as
// IMMEDIATES. Contrast cLegoCar::SpecialCameraControl (0x00443c00), which computes its pitch and reads
// four constants from MEMORY -- the berg skeleton just passes fixed values.
// ---------------------------------------------------------------------------------------------------
// The two CONSTRUCTORS of this compiland, at 0x0043e0c0 and 0x0043e0e0. Both sit BELOW every previously
// rowed function of the TU, which is why the gap map never surfaced them -- it only spans rowed addresses.
//
// Their base ctors are what identify them, and both are already rowed: 0x00452460 is
// cWalkerSkeleton::cWalkerSkeleton(sInitSkeleton&) and 0x004484b0 is
// cLegoRacer::cLegoRacer(sInitLegoRacer*). Each agrees argument-for-argument with the oracle's spelling of
// the corresponding derived ctor (__ct__13cBergSkeletonFR13sInitSkeleton takes a REFERENCE,
// __ct__14cLegoBergRacerFP14sInitLegoRacer takes a POINTER).
//
// THE VTABLE ADDRESSES ARE SELF-VERIFYING, not assumed: 0x005313c4 holds 0x0043e100 at +0x10,
// 0x0043e370 at +0x18, 0x0043e330 at +0x1c and 0x0043e710 at +0x60 -- four functions byte-matched in this
// very file (InitialiseObject, UpdateObject, ShutDownObject, SetOrientation). A vtable containing our own
// goldens is proof of which class it belongs to. It also confirms this file's cBergRacerVT slot reading:
// +0x5c is cLegoRacer::SetPosition 0x00446640 and +0x60 is cLegoBergRacer::SetOrientation 0x0043e710.

extern char g_vtblLegoBergRacer;    // 0x005313c4  cLegoBergRacer vtable

// A REAL derived ctor (02.12.2026): the base-ctor call and both vptr stores (primary 0x00531370, MI
// secondary 0x00531320 at +0x58) are emitted by the compiler -- no hand-written vtable stores.
cBergSkeleton::cBergSkeleton(sInitSkeleton &init)
    : cWalkerSkeleton(init)
{
}

cLegoBergRacer::cLegoBergRacer(sInitLegoRacer *init)
    : cLegoRacer(init)   // 0x004484b0
{
    *(void **)this = &g_vtblLegoBergRacer;
}

int cBergSkeleton::SpecialCameraControl(cCamera *cam, int &mode)
{
    m_racer->ProcessNormalRacerCamera(cam, mode, 8.0f, 1.0f);
    return 1;
}

struct cBergControlData { int m_buttons; };
struct cBergRacerCtrl   { cBergControlData *GetControlData(int edge); };   // 0x0044a4f0

// cLegoBergRacer::ChangeBergMode(int)  (OG 0x0043e480, 0x17 bytes) -- the mode dispatcher: mode 10 is
// RUNNING, anything else is STANDING. ATTESTED: the PS2 oracle carries the symbol
// `ChangeBergMode__14cLegoBergRacerFi` in Lego Berg Racer.cpp (no .text row -- the PS2 build inlined it),
// and the body is exactly a dispatch to this class's two Init*Mode leaves, both already DONE anchors.
// ARM ORDER read off the body layout: the fall-through arm is InitModeStanding, so the tested condition
// is `!= 10`, not `== 10`. Neither call reloads ECX -- `this` survives in ECX across the compare.
void cLegoBergRacer::ChangeBergMode(int mode)
{
    if (mode != 10)
        InitModeStanding();
    else
        InitModeRunning();
}

extern float gAnalogScale;      // 0x005303d0 (= 1/127) raw stick unit -> normalized; already named in
                                // include/PoolConstants.h, declared locally per this file's convention
extern float g_negpt1_52f2f4;  // 0x0052f2f4 (= -0.1f)  the negative steering dead-zone edge

// The base cLegoRacer::UpdateObject(float) 0x00448fc0 (ROWED, src/racer/LegoRacer.cpp) as a DIRECT
// thiscall. A TU-local view rather than a member on the shared LegoRacer.h spine, per this file's
// standing preference -- the call is non-virtual and reloc-masked either way.
struct cBergBaseUpdate { int UpdateObject(float dt); };   // 0x00448fc0

// The cWalkerSkeleton at +0x1f4 as the per-frame tick drives it. Both callees are UNROWED; the names are
// OURS. They sit in the same 0x00452xxx cluster as 0x00452a40 cWalkerSkeleton::SetForwardDirFromQuat, which
// is what pins the receiver's CLASS. Arities are read off the call sites: one float, and (float, int).
struct cBergWalkerTick {
    void Fn452a80(float turn);           // 0x00452a80  steering/turn input, +-100 or 0
    void Fn4525b0(float speed, int f);   // 0x004525b0  called with a fixed 3.5f and 0
};

// cLegoBergRacer::UpdateObject(float)  (OG 0x0043e370, 0xde bytes, ends 0x0043e44d then two `90`; oracle
// UpdateObject__14cLegoBergRacerFf) -- the per-frame tick. Run the base racer update and keep its result
// for the return, tick whichever mode the racer is in, convert the analog steering axis into a discrete
// +-100 turn command for the walker, drive it at a fixed speed, then sync the racer's own position and
// orientation FROM the walker's mobile sub-object.
//
// SIZE CORRECTED THIS TICK: the row carried pc_size 0x187, which would run to 0x0043e4f7 and swallow THREE
// byte-matched goldens (SpecialCameraControl 0x43e450, ChangeBergMode 0x43e480, SetDefaultMode 0x43e4a0).
// The body ends at 0x0043e44b with `c2 04 00` RET 4, so the true size is 0xde.
//
// THE STEERING BYTE IS ATTESTED, NOT INFERRED: the multiplier at 0x005303d0 is already named gAnalogScale
// in include/PoolConstants.h (= 0.007874015718698502f = 1/127), which is exactly the raw-stick normalizer,
// so the `movsx` of the signed byte at controldata+2 is an analog axis. It is read through a byte cast
// rather than by adding a member to cBergControlData, so ModeStanding's existing shape is untouched.
//
// THE TWO THRESHOLD COMPARES ARE AGAINST MEMORY (`fcom [52f3c8]` / `fcomp [52f2f4]`) so both are EXTERN
// CONSTS, while the three results are IMMEDIATE stores (`mov [esp+10h],42C80000h`) so 0.0f/100.0f/-100.0f
// are SOURCE LITERALS. Both shapes in one function, exactly as the standing lever predicts.
// DEFINED BELOW, after cBergRacerVT -- the virtual view it calls through is declared further down this
// file and C++ needs it complete at the call site. The skeleton's position/orientation are its real
// cMobilePhysics slots 5/7 (02.12.2026).

// cLegoBergRacer::ModeStanding(float)  (OG 0x0043e510, 0x9f bytes; PS2 0x003607f0, 212B) -- the idle-mode
// per-frame tick. ATTESTED by a one-to-one bracket between the two DONE anchors InitModeStanding (0x43e500)
// and InitModeRunning (0x43e5b0): exactly one PS2 symbol and exactly one PC function lie between them.
//
// Poll the racer's control block (GetControlData(0), the cLegoRacer base accessor -- `this` is still live
// in ECX, which is why the OG call looks like a free call); button 0x100 kicks the racer into RUNNING.
// Then decay the idle->run blend weight @+0x224 towards zero at m_IdleToRunFade per second, clamping at 0,
// and push the two blend weights into the anim master @+0x1f8: channel 0 gets the complement (1 - w) and
// channel 1 gets the stored run scale @+0x220 with weight w.
//
// The 1.0f appears TWICE in two different shapes and both are the same source literal: as an FP-expression
// operand it is `fld` from the pooled constant (g_one52f2d0), as a float ARGUMENT it is `push 3f800000h`.
//
// PARKED at 95.3% skeleton / 100% control-flow / 43-vs-43 instructions. The whole residual is ONE
// instruction pair: the OG loads the button word back into the pointer's own register (`mov eax,[eax]` /
// `test ah,1`), ours picks a fresh one (`mov ecx,[eax]` / `test ch,1`). REGISTER-ALLOCATION FLOOR --
// backend sweep is flat (base 95.3, sp5 95.3, rtm 95.3, pack/pack5 86.0, so base IS the maximum) and FOUR
// source constructs were disconfirmed, all returning exactly 95.3%:
//   (1) hoisting the returned POINTER into a local;  (2) a complete-return-type view so the button read
//   needs no value cast;  (3) dropping the `!= 0` from the boolean context;  (4) hoisting the loaded VALUE
//   into a local.  The FP-compare orientation WAS a real source fact and is fixed below (writing it as
//   `0.0f < w` instead of `w > 0.0f` cost 9.3 points and both control-flow diffs).
void cLegoBergRacer::ModeStanding(float dt)
{
    if (((cBergRacerCtrl *)this)->GetControlData(0)->m_buttons & 0x100)
        ChangeBergMode(10);

    if (m_runBlend > g_zero52f2f0) {
        float w = m_runBlend - m_IdleToRunFade * dt;
        m_runBlend = w;
        if (w < g_zero52f2f0)
            m_runBlend = 0.0f;
    }

    ((cBergAnimView *)m_animMaster)->SetManualParameters(0, 1.0f, g_one52f2d0 - m_runBlend, 0.0f);
    ((cBergAnimView *)m_animMaster)->SetManualParameters(1, m_runScale, m_runBlend, 0.0f);
}

// cLegoBergRacer::InitModeRunning()  (OG 0x0043e5b0, 0xb bytes; PS2 0x003608d0) — set the anim/mode state
// @+0xdc = 10. Body-confirmed vs PS2 0x3608d0.
void cLegoBergRacer::InitModeRunning()
{
    m_cameraMode = 10;
}

// cLegoBergRacer::InitModeStanding()  (OG 0x0043e500, 0xb bytes; PS2 0x003607e0) — set the state @+0xdc = 9.
// Body-confirmed vs PS2 0x3607e0.
void cLegoBergRacer::InitModeStanding()
{
    m_cameraMode = 9;
}

// cLegoBergRacer::GetSurfaceNormal()  (OG 0x0043e9c0, 0xc bytes; PS2 0x00360f70) — return the address of the
// surface-normal field (@+0x2ac) inside the physics/contact sub-object (ptr @+0x1f4). Body-confirmed vs PS2
// 0x360f70 (PS2 reads +0x1f8; PC +0x1f4 -- layout diff, identical operation).
int cLegoBergRacer::GetSurfaceNormal()
{
    return (int)&m_skeleton->m_surfaceNormal;
}

// cLegoBergRacer::GetLastGroundContact()  (OG 0x0043e9b0, 0xc bytes; PS2 0x00360f60) — return the address of
// the last-ground-contact field (@+0x2dc) inside the same sub-object (@+0x1f4). Body-confirmed vs PS2 0x360f60.
int cLegoBergRacer::GetLastGroundContact()
{
    return (int)&m_skeleton->m_lastContact;
}

// The sound-system vtable slot 15 (+0x3c) stops a playing sound by handle. Local view to reach it.
struct cBergSoundView {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}  virtual void v5() {}  virtual void v6() {}  virtual void v7() {}
    virtual void v8() {}  virtual void v9() {}  virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void StopSound(int handle);   // slot 15 (+0x3c)
};

// cLegoBergRacer::ShutdownFootsteps()  (OG 0x0043e980, 0x23 bytes; PS2 0x360f20) -- stop the racer's looping
// footstep sound: fetch the sound system and stop the handle stored in the physics sub-object (@+0x1f4 -> +0x30c).
void cLegoBergRacer::ShutdownFootsteps()
{
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ((cBergSoundView *)ss)->StopSound(m_skeleton->m_footsteps.sounds[0]);
}

// cRenderObject::SetShadowable as this teardown uses it. Per-TU view with a unique name, matching the
// established pattern for 0x004aa260 (cf. cMiniFigShadowObj, cStomperRenderObj, cBHRenderObj).
#include "RenderObject.h"   // cRenderObject (SetShadowable 0x004aa260, PS2-attested)   // 0x004aa260
#include "AnimMaster.h"     // cAnimMaster::FindAnimationID 0x004c5560 / InitAnimIDIntoSlot 0x004c5640 (plan rows 59/60)
#include "WalkerSkeleton.h" // cWalkerSkeleton::ProcessFootsteps 0x00453210 (plan row 19)

// cLegoBergRacer's OWN primary vtable as SetDefaultMode uses it: slot 22 (+0x58) is the virtual
// GetOrientation. Berg has its own 8-byte GetOrientation in the PS2 oracle (0x3607d0); on PC it is not a
// separate listed function -- almost certainly ICF-folded with cLegoRacer::GetOrientation 0x00445f20,
// which has the identical body (`return &this->orient`). The call site here is VIRTUAL either way.
struct cBergRacerVT {
    virtual void w00() {} virtual void w01() {} virtual void w02() {} virtual void w03() {}
    virtual void w04() {} virtual void w05() {} virtual void w06() {} virtual void w07() {}
    virtual void w08() {} virtual void w09() {} virtual void w10() {} virtual void w11() {}
    virtual void w12() {} virtual void w13() {} virtual void w14() {} virtual void w15() {}
    virtual void w16() {} virtual void w17() {} virtual void w18() {} virtual void w19() {}
    virtual void w20() {} virtual void w21() {}
    virtual Quaternion *GetOrientation();   // slot 22, vtable +0x58
    // Slots 23/24 are ORACLE-ATTESTED AS A PAIR, not guessed from the call shape: LR2.MAP's Lego Berg
    // Racer.cpp carries SetPosition__14cLegoBergRacerFRC6Vectori and
    // SetOrientation__14cLegoBergRacerFRC10Quaternioni -- both (reference, int), exactly the arity
    // UpdateObject calls them with, and in that order. SetOrientation is additionally rowed on PC at
    // 0x0043e710 (DONE) with that same signature. Called VIRTUALLY here (through this+0x00), which is why
    // the direct declaration in the header cannot be used for these two call sites.
    virtual void SetPosition(const Vector &v, int update);        // slot 23, vtable +0x5c
    virtual void SetOrientation(const Quaternion &q, int update); // slot 24, vtable +0x60
    virtual void w25() {} virtual void w26() {} virtual void w27() {}
    // slot 28, vtable +0x70 -- called on `this` with no arguments at the tail of InitialiseObject,
    // right after the base cLegoRacer::InitialiseObject. Name is OURS; the slot index is what is pinned.
    virtual void Fn70();
};

// cLegoBergRacer::SetDefaultMode()  (OG 0x0043e4a0, 0x57 bytes; PS2 0x00360770, 84B) -- put the racer
// back into its default (on-foot, standing) configuration: hand the racer's current orientation to the
// minifig, make the minifig the current mobile in place of the vehicle body (@+0x1e8), and enter
// STANDING mode. ANCHORED by order + size + body: PC order matches PS2 order across this cluster, and
// the body ends in a direct call to InitModeStanding 0x43e500 (a DONE anchor), which is exactly what
// "set the default mode" means for this class.
//
// NOTE this function is NOT in Ghidra's `functions list` for the cluster -- it lives in the gap after
// ChangeBergMode's 9 bytes of `90` padding and was found only by reading the listing across that gap.
//
// The 0x10-byte quaternion copy is a WHOLE-STRUCT assignment (VC6 expands it to four dword pairs
// inline), not four hand-written stores; the OG interleaves the last store and the two ECX loads into
// that sequence, which is scheduling, not source.
// ---------------------------------------------------------------------------------------------------
// cLegoBergRacer::InitialiseObject() support views.
extern void *operator new(unsigned int size);   // 0x004a4190 (engine op-new wrapper), per this repo's
                                                // standing convention -- see include/CollisionSystem.h

// The berg SKELETON, created here. `new cBergSkeletonObj(&g_bergSkeletonInit)` -- operator new(0x3a0)
// then the null-guarded ctor at 0x0043e0c0 (UNROWED; the ctor's name is OURS, its ARITY is read off the
// call). 0x3a0 = 928 bytes is read straight off the `push 3a0h`.
//
// WHAT IT IS, PROVEN RATHER THAN ASSUMED: this function stores `this` into the new object's +0x39c, and
// cBergSkeleton::SpecialCameraControl (0x0043e450, BYTE-MATCHED in this file) reads its own +0x39c to
// reach the racer. The two agree on the field, so the object at racer+0x1f4 IS the cBergSkeleton.
struct cBergSkeletonObj {
    cBergSkeletonObj(void *init);   // 0x0043e0c0
    char pad[0x3a0];
};
extern char g_bergSkeletonInit;     // 0x0056cdb8, the static init descriptor handed to that ctor

// The skeleton's own vtable, slot 4 (+0x10) -- called once with no arguments right after creation.
struct cBergSkelVT {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void Prepare();         // slot 4, vtable +0x10
};

// The render object hanging off skeleton+0x48, and the effect pair reached through its +0x08.
// 0x004aa260 is ROWED as cRenderObject::SetShadowable(int, char*, int). 0x004c75d0 / 0x004c7700 are
// UNROWED and their names are OURS; arities are read off the call sites.
struct cBergEffectView {
    void Fn4c75d0(int a, float b, float c);   // 0x004c75d0
    void Fn4c7700();                          // 0x004c7700
};
struct cBergRenderView {
    void SetShadowable(int on, char *path, int flag);   // 0x004aa260
    void Fn4aa360(int a);                               // 0x004aa360 (ROWED, unnamed)
};

// The 24-byte name buffer at racer+0x90. Declared as a per-TU view rather than using String24 because
// FileName.h (which defines it) is included much further down this file; the ctor is the SAME address,
// 0x004a2130 String24::String24(const char*), and the whole-struct assignment gives the OG's `rep movsd`
// of six dwords.
struct sBergName24 { sBergName24(const char *s); char d[0x18]; };   // ctor 0x004a2130

// 0x004b9850 is ROWED as cCollisionSystem::EnableCollisions(cCollisionObject*) and is called here as a
// __cdecl FREE function (`push arg / call / add esp,4`), not a thiscall -- so it is declared that way.
extern void BergEnableCollisions(void *collisionObject);   // 0x004b9850

// Two more skeleton methods: 0x004524c0 (UNROWED, name OURS, two int arguments) and the base
// cLegoRacer::InitialiseObject 0x00448980 (ROWED, src/racer/LegoRacer.cpp).
struct cBergSkelInitView { void Fn4524c0(int a, int b); };   // 0x004524c0
struct cBergBaseInit     { void InitialiseObject(); };       // 0x00448980

// cLegoBergRacer::InitialiseObject()  (OG 0x0043e100, 0x222 bytes, terminator `c3` at 0x0043e321 then
// fourteen 0x90 to 0x0043e330 -- size VERIFIED against the terminator before use, per the sibling row's
// 0x187 which was impossible). Bring the racer up: on the first call (flag bit 0x800000 clear) create the
// berg skeleton, flag it, back-link the racer into its +0x39c and set the footstep sound up; then prepare
// it, adopt it as the current mobile, and -- only when it was just created -- make it shadowable and poke
// the two effect objects. Then copy the collision flags across, name the AI object "cBergAIObject",
// resolve IDLE_LOOP and RUN_LOOP into anim slots 0 and 1, zero the run-scale vector, and finally run the
// base cLegoRacer::InitialiseObject and the class's own virtual slot 28.
void cLegoBergRacer::InitialiseObject()
{
    char *b = (char *)this;
    int created = 0;

    if ((*(int *)(b + 8) & 0x800000) == 0) {
        created = 1;
        cBergSkeletonObj *sk = new cBergSkeletonObj(&g_bergSkeletonInit);
        *(cBergSkeletonObj **)(b + 0x1f4) = sk;
        *(int *)((char *)sk + 8) |= 0x400000;
        *(void **)(*(char **)(b + 0x1f4) + 0x39c) = this;
        SetupFootsteps();
    }

    ((cBergSkelVT *)*(void **)(b + 0x1f4))->Prepare();
    *(void **)(b + 0x1e8) = *(void **)(b + 0x1f4);

    if (created == 1) {
        cRenderObject *ro = *(cRenderObject **)(*(char **)(b + 0x1f4) + 0x48);
        char *fx = *(char **)((char *)ro + 8);
        ro->SetShadowable(1, g_miniShadow542348, 0);
        ((cBergEffectView *)*(void **)(fx + 0x28))->Fn4c75d0(*(int *)(fx + 0x14), 0.8f, 1.25f);
        ((cBergEffectView *)*(void **)(fx + 0x28))->Fn4c7700();
    }

    *(int *)(*(char **)(b + 0x1f4) + 0xf4) = *(int *)(b + 0x60);

    int *fl = (int *)(*(char **)(b + 0x1f4) + 8);
    *fl = (*fl & 0xffe0dfff) | 0xc000;

    BergEnableCollisions(*(void **)(*(char **)(b + 0x1f4) + 0x60));

    // A NAMED local, not an assignment from a temporary: the OG re-takes the local's address for the
    // copy source (`lea esi,[esp+0Ch]`), whereas assigning from a temporary lets VC6 reuse the ctor's
    // return value in EAX. The name is what forces the second `lea`.
    // SCOPED: the OG frame is exactly 0x18 = 24 bytes, i.e. the name buffer ALONE. The Vector temp below
    // reuses those same slots, which it can only do if the name is dead by then -- so the name lives in
    // its own block. Without the braces the frame grows to 36 and every slot offset shifts.
    {
        sBergName24 aiName("cBergAIObject");
        *(sBergName24 *)(b + 0x90) = aiName;
    }

    cBergAnimView *am = *(cBergAnimView **)(*(char **)(b + 0x1f4) + 0x1e4);
    *(cBergAnimView **)(b + 0x1f8) = am;
    *(int *)((char *)am + 0x84) = 1;
    *(int *)(b + 0x1fc) = (*(cAnimMaster **)(b + 0x1f8))->FindAnimationID("IDLE_LOOP", 1);
    *(int *)(b + 0x204) = (*(cAnimMaster **)(b + 0x1f8))->FindAnimationID("RUN_LOOP", 1);
    (*(cAnimMaster **)(b + 0x1f8))->InitAnimIDIntoSlot(*(int *)(b + 0x1fc), 0);
    (*(cAnimMaster **)(b + 0x1f8))->InitAnimIDIntoSlot(*(int *)(b + 0x204), 1);
    (*(cBergAnimView **)(b + 0x1f8))->SetManualParameters(0, 1.0f, 1.0f, 0.0f);
    (*(cBergAnimView **)(b + 0x1f8))->SetManualParameters(1, 1.0f, 0.0f, 0.0f);

    *(float *)(b + 0x220) = cLegoBergRacer::m_MinRunScale;
    // A local Vector(0,0,0) ASSIGNED to the member -- not three separate stores. That is what produces
    // the OG's shape: the ctor writes 0 to three stack slots, then the whole-struct assignment
    // materializes the destination once (`lea edx,[ebx+214h]`) and copies field by field through it,
    // reloading each slot. VC6 interleaves the ctor stores with the copy loads.
    *(int *)(b + 0x224) = 0;
    *(Vector *)(b + 0x214) = Vector(0.0f, 0.0f, 0.0f);

    ((cBergSkelInitView *)*(void **)(b + 0x1f4))->Fn4524c0(0, 0);
    ((cBergBaseInit *)this)->InitialiseObject();
    ((cBergRacerVT *)this)->Fn70();
    ((cRenderObject *)*(void **)(*(char **)(b + 0x1f4) + 0x48))->SetFading(0);
}

// cLegoBergRacer::UpdateObject(float) -- body; see the header comment block earlier in this file for the
// evidence. Placed here because it calls through cBergRacerVT, declared above.
int cLegoBergRacer::UpdateObject(float dt)
{
    int r = ((cBergBaseUpdate *)this)->UpdateObject(dt);

    switch (m_cameraMode) {
    case 9:  ModeStanding(dt); break;
    case 10: ModeRunning(dt);  break;
    }

    float axis = (float)*((signed char *)((cBergRacerCtrl *)this)->GetControlData(0) + 2) * gAnalogScale;
    float turn = 0.0f;
    if (axis > g_tenth52f3c8)
        turn = 100.0f;
    else if (axis < g_negpt1_52f2f4)
        turn = -100.0f;

    ((cBergWalkerTick *)m_skeleton)->Fn452a80(turn);
    ((cBergWalkerTick *)m_skeleton)->Fn4525b0(3.5f, 0);

    ((cBergRacerVT *)this)->SetPosition(*m_skeleton->GetPosition(), 1);
    ((cBergRacerVT *)this)->SetOrientation(*m_skeleton->GetQuaternion(), 1);
    return r;
}

// cLegoBergRacer::SetOrientation(const Quaternion&, int)  (OG 0x0043e710, 0x5e bytes; PS2 0x00360b90, 136B)
// -- push the orientation down into the minifig's mobile sub-object, and when `update` is set, read it
// straight back out and cache it in the racer's own orient field (@+0x158), post-processing through
// Quaternion::operator*= 0x004a5500 with m_seatOrient (+0x13c).
//
// BODY-CONFIRMED, not merely ordered: the four dwords land on this+0x158, which include/LegoRacer.h already
// pins as the racer orient quaternion. `ret 8` corroborates the arity, but could NOT have chosen between
// this and the sibling SetPosition(const Vector&,int) -- also `ret 8`. SIZE DID NOT CORROBORATE: 94 PC bytes
// vs the PS2 symbol's 136.
//
// The four-dword copy is a whole-struct assignment THROUGH POINTERS (dst/src locals) --
// following the byte-matched precedent cMobilePhysics::GetAttachedQ 0x004a7040 (slot-7 read + copy +
// Quaternion::operator*=).
void cLegoBergRacer::SetOrientation(const Quaternion &q, int update)
{
    m_skeleton->SetOrientation(q);
    if (update) {
        Quaternion *dst = &m_orientation;
        Quaternion *src = m_skeleton->GetQuaternion();
        Quaternion *arg = &m_seatOrient;
        *dst = *src;
        *dst *= *arg;
    }
}

// cLegoBergRacer::ModeRunning(float)  (OG 0x0043e5c0, 0x14a bytes; PS2 0x003608e0, 440B) -- the running-mode
// per-frame tick and the mirror of ModeStanding: fade the idle->run blend weight (@+0x224) UP towards 1
// instead of down towards 0, then drive the run scale (@+0x220) from the controls -- button 0x200 brakes
// hard (3x the addition), button 0x100 accelerates up to m_MaxRunScale, neither coasts down (0.2x) --
// clamp at m_MinRunScale and drop back to STANDING if it falls through, push both weights into the anim
// master, and run the footstep processor once the racer is actually moving.
//
// THE FOUR CLASS STATICS LAND CONSECUTIVELY AND IN THE ORACLE'S OWN ORDER (m_MinRunScale 0x00531310,
// m_MaxRunScale 0x00531314, m_RunScaleAddition 0x00531318, m_IdleToRunFade 0x0053131c) -- a layout that
// closes exactly like that is itself corroboration that the four address-less oracle rows are these.
//
// The two `-=` arms share the OG's `fsubr [esi+0x220] / fstp [esi+0x220]` tail: that is VC6 tail-merging
// two arms of one if/else-if/else, not a source-level goto.
//
// THE ONE LEVER THAT MATTERED -- LITERAL vs NAMED EXTERN CHANGED HOW FAR THE TAIL-MERGE REACHED.
// Written as `m_RunScaleAddition * g_three52f440` / `* g_fifth52f6e4` this scored 99.4% (83 vs 82) with a
// single `fmul` missing: VC6 COMMUTED both products, loading the constant and multiplying by the shared
// m_RunScaleAddition, which made `fmul [m_RunScaleAddition]` part of the common suffix and merged it into
// ONE instruction. As source literals `3.0f` / `0.2f` the products keep the OG's operand order, the merge
// stops at the `fsubr`, and it is byte-identical. Both constants still resolve to the same pooled floats.
void cLegoBergRacer::ModeRunning(float dt)
{
    if (m_runBlend < g_one52f2d0) {
        float w = m_IdleToRunFade * dt + m_runBlend;
        m_runBlend = w;
        if (w > g_one52f2d0)
            m_runBlend = 1.0f;
        ((cBergAnimView *)m_animMaster)->SetManualParameters(0, 1.0f, g_one52f2d0 - m_runBlend, 0.0f);
    }

    int buttons = ((cBergRacerCtrl *)this)->GetControlData(0)->m_buttons;
    if (buttons & 0x200) {
        m_runScale -= m_RunScaleAddition * 3.0f;
    } else if (buttons & 0x100) {
        if (m_runScale < m_MaxRunScale) {
            float s = m_RunScaleAddition + m_runScale;
            m_runScale = s;
            if (s > m_MaxRunScale)
                m_runScale = m_MaxRunScale;
        }
    } else {
        m_runScale -= m_RunScaleAddition * 0.2f;
    }

    if (m_runScale < m_MinRunScale) {
        m_runScale = m_MinRunScale;
        ChangeBergMode(9);
    }

    ((cBergAnimView *)m_animMaster)->SetManualParameters(1, m_runScale,
                              m_runBlend, 0.0f);

    if (m_runScale > g_tenth52f3c8)
        m_skeleton->ProcessFootsteps(1);
}

void cLegoBergRacer::SetDefaultMode()
{
    Quaternion q = *((cBergRacerVT *)this)->GetOrientation();
    m_skeleton->SetForwardDirFromQuat(q);
    ChangeCurrentMobile(m_mobile, m_skeleton);
    InitModeStanding();
}

// cLegoBergRacer::ShutDownObject()  (OG 0x0043e330, 0x40 bytes; PS2 0x00360490, 116B) -- cObject vtable
// slot 7. Chain the cLegoRacer base teardown, un-shadow the render object hanging off the sub-object at
// +0x1e8, shut the minifig (@+0x1f4) down through its own slot 7, stop the footsteps, then delete the
// minifig. Body-confirmed 1:1 against the twin. NOTE the SetShadowable receiver is at base+0x48 on PC
// where the PS2 twin reads base+0x44 -- the same +4 sub-object shift already recorded for cTerrain2's
// teardown; trust the PC listing. `this+0x1f4` is re-derived at each use, as the OG reloads it.
#include "FileName.h"   // sDirectoryName (the .vag path member of the descriptor) + String24

// sInitSoundEffect -- the sound-effect INIT DESCRIPTOR. TYPE NAME ATTESTED BY THE ORACLE, not inferred:
// LR2.MAP carries `cPS2SoundInterface::SfxAddSound(sInitSoundEffect*,void*,unsigned int)` in Sound
// Engine.cpp, whose signature matches this TU's slot-13 call site argument-for-argument. The LAYOUT below
// is read off the OG's own static-init block (0x0056cfd8..0x0056d0f0, 0x118 = 280 bytes); the oracle names
// no members, so every field role marked [inferred] is a reading of the code, not an attested name.
//
// TU-LOCAL ON PURPOSE: no other reconstructed TU touches this type yet. PROMOTE it to a shared header
// (alongside SoundInterface.h) the moment a second TU needs it -- do not re-define it there.
//
// The member ORDER is not a guess: the OG's init sequence is three memberwise copies (24B rep-movsd, 24B
// rep-movsd, 128B rep-movsd) followed by a String24::String24() CALL on +0xb0, which is exactly
// declaration order for a ctor whose init list covers the first three and leaves the fourth to default-
// construct. m_name is the sound's LOOKUP key, corroborated by SfxGetSound being handed the same "Thud"
// string a few instructions later to fetch the effect straight back out.
struct sInitSoundEffect {
    String24       m_objName;   // +0x000  owning object's name (copied from the walker skeleton's +0x10)
    String24       m_name;      // +0x018  sound name / lookup key ("Thud")
    sDirectoryName m_file;      // +0x030  sample path ("game data\sounds\footstep\grass07.vag")
    String24       m_group;     // +0x0b0  default-constructed, then assigned "Empty" [inferred: group/bank]
    float          m_c8;        // +0x0c8  1.0f  [inferred: volume]
    float          m_cc;        // +0x0cc  1.0f  [inferred: volume rate/second channel]
    float          m_d0;        // +0x0d0  1.0f  [inferred: pitch]
    float          m_d4;        // +0x0d4  0 -- an INT, not 0.0f: the OG stores it from the SHARED ZERO
                                //         register it also uses for m_ec[], and VC6 spells a float `= 0.0f`
                                //         as a 10-byte immediate store instead.
    int            m_d8;        // +0x0d8  1
    int            m_dc;        // +0x0dc  1
    int            m_e0;        // +0x0e0  5     [inferred: priority -- cf. cPS2SoundEffect::SetPriority]
    float          m_e4;        // +0x0e4  30.0f  [inferred: min distance -- cf. SetObjectDistances]
    float          m_e8;        // +0x0e8  150.0f [inferred: max distance]
    int            m_ec[11];    // +0x0ec..+0x114  all zeroed, individually (11 separate stores, no memset)

    // Inlined by /O2 -- the OG has no out-of-line ctor for it. The two `const char*` call-site arguments
    // convert through String24's / sDirectoryName's non-explicit const-char* ctors, which is where the two
    // stack TEMPORARIES (0x18 and 0x80 bytes -- the whole 0xb4 frame) come from. They are built RIGHT TO
    // LEFT, the sDirectoryName first, exactly as the OG does.
    sInitSoundEffect(const String24 &obj, const String24 &name, const sDirectoryName &file)
        : m_objName(obj), m_name(name), m_file(file)
    {
        m_c8 = 1.0f;
        m_cc = 1.0f;
        m_d0 = 1.0f;
        m_d4 = 0.0f;
        m_d8 = 1;
        m_dc = 1;
        m_e0 = 5;
        m_e4 = 30.0f;
        m_e8 = 150.0f;
        m_ec[0] = 0;  m_ec[1] = 0;  m_ec[2] = 0;  m_ec[3] = 0;  m_ec[4] = 0;  m_ec[5] = 0;
        m_ec[6] = 0;  m_ec[7] = 0;  m_ec[8] = 0;  m_ec[9] = 0;  m_ec[10] = 0;
        m_group = "Empty";
    }

    // Declared (empty) ON PURPOSE: the OG registers an atexit destructor thunk for the static below
    // (`push 0043e970h / call atexit`, and 0x0043e970 is a bare `ret`). VC6 only emits that registration
    // for a static whose type has a non-trivial destructor -- String24/sDirectoryName have none, so the
    // empty dtor has to be declared HERE. It is a codegen-attested fact, not decoration.
    ~sInitSoundEffect() {}
};

// The cSoundEffect returned by SfxGetSound (PS2 cPS2SoundEffect, Sound Engine.cpp). Per-TU vtable view;
// the four slots this TU calls carry ORACLE names whose arities match the call sites exactly:
//   slot  2 (+0x08) SetFlags(unsigned int)   <- push 80h
//   slot  6 (+0x18) SetVol(float,float)      <- push 3f000000h twice (0.5f, 0.5f)
//   slot  7 (+0x1c) SetPitch(float)          <- push 3f800000h (1.0f)
//   slot 14 (+0x38) StopSound()              <- no args
// SLOT ASSIGNMENT IS INFERRED from the LR2.MAP declaration order of cPS2SoundEffect (dtor, SetPriority,
// SetFlags, SetOffTimes, SetOnTimes, SetFadeTimes, SetVol, SetPitch, SetPosition, SetVelocity,
// SetDirection, SetObjectDistances, GetSoundIndex, StartSound, StopSound, AllowReverb), which lands all
// four of this TU's call sites on a method of the right arity -- a four-way coincidence if wrong. TODO:
// +0x38 is StopSound under that mapping and StartSound if the vtable carries one extra leading slot;
// setting a looping footstep effect up in the STOPPED state (cWalkerSkeleton::ProcessFootsteps starts it
// per step) is what makes StopSound the better reading. Names are reloc-masked either way.
struct cBergSoundEffect {
    virtual void e00() {} virtual void e01() {}
    virtual void SetFlags(unsigned int flags);            // slot  2 (+0x08)
    virtual void e03() {} virtual void e04() {} virtual void e05() {}
    virtual void SetVol(float vol, float rate);           // slot  6 (+0x18)
    virtual void SetPitch(float pitch);                   // slot  7 (+0x1c)
    virtual void e08() {} virtual void e09() {} virtual void e10() {}
    virtual void e11() {} virtual void e12() {} virtual void e13() {}
    virtual void StopSound();                             // slot 14 (+0x38)
};

// The sound singleton as THIS TU vcalls it -- both names ATTESTED from LR2.MAP (Sound Engine.cpp):
//   slot 13 (+0x34) SfxAddSound(sInitSoundEffect*, void*, unsigned int)  -- register the effect
//   slot 17 (+0x44) SfxGetSound(void*, String24*)                        -- fetch it back by name
// The oracle spells SfxGetSound's second parameter `String24*`; it is declared as a const reference here
// so the call site can pass a temporary. Identical ABI (the address is pushed either way).
struct cBergSfxSys {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {}
    virtual void s04() {} virtual void s05() {} virtual void s06() {} virtual void s07() {}
    virtual void s08() {} virtual void s09() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {}
    virtual void SfxAddSound(sInitSoundEffect *init, void *obj, unsigned int flags);   // slot 13 (+0x34)
    virtual void s14() {} virtual void s15() {} virtual void s16() {}
    virtual cBergSoundEffect *SfxGetSound(void *obj, const String24 &name);            // slot 17 (+0x44)
};

// The footstep block living INSIDE the cWalkerSkeleton at its +0x304 (the sub-object hanging off the
// racer's +0x1f4). ShutdownFootsteps already pins +0x30c as the field the sound system is asked to
// release, which is +0x08 of this block -- i.e. the effect pointer stored below. Offsets are this
// function's own stores; roles beyond the pointer are [inferred].
struct sBergFootstepState {
    int               m_active;    // +0x00 (skeleton +0x304) set to 1 up front
    int               m_valid;     // +0x04 set once the effect exists
    cBergSoundEffect *m_sound;     // +0x08 (skeleton +0x30c) -- the handle ShutdownFootsteps releases
    char              pad0c[0x28]; // +0x0c..+0x33 untouched here
    int               m_34;        // +0x34 = 2
    int               m_38;        // +0x38 = 0
    float             m_3c;        // +0x3c = 1.0f
    int               m_40;        // +0x40 = 0
    float             m_44;        // +0x44 = 15.0f
    float             m_48;        // +0x48 = 1.0f
    int               m_4c;        // +0x4c = 0
};

// cLegoBergRacer::SetupFootsteps()  (OG 0x0043e770, 0x1f7 bytes; PS2 0x00360c40, 736B) -- build the
// racer's looping footstep sound: register a one-time static descriptor with the sound system, fetch the
// resulting effect back by name, park it in the skeleton's footstep block and prime its volume/pitch/
// flags, leaving it stopped for cWalkerSkeleton::ProcessFootsteps to trigger per step.
//
// ATTESTED: the PS2 oracle rows `cLegoBergRacer::SetupFootsteps()` at 0x00360c40 in Lego Berg Racer.cpp,
// and the PC address is a ONE-TO-ONE BRACKET between the DONE anchors SetOrientation (0x0043e710) and
// ShutdownFootsteps (0x0043e980) -- and this body IS the counterpart of ShutdownFootsteps, reaching the
// same skeleton +0x30c slot from the other side.
//
// `this->m_skeleton` (+0x1f4) is RE-READ at all FOUR use sites, per the standing do-not-cache-what-the-OG-
// re-reads lever; the +0x304 block pointer, by contrast, IS a source local (the OG keeps it in EBP across
// every call). The descriptor is a FUNCTION-LOCAL STATIC: the `test al,1 / or cl,1` byte guard at
// 0x0056cfb8 plus the atexit registration is VC6's one-time-init idiom, and it is what makes the
// skeleton-name load at the top run before the branch.
//
// PARKED at 71.5% skeleton / 96.6% control-flow / 123-vs-123 INSTRUCTIONS, frame `sub esp,0B4h` EXACT.
// Equal instruction counts, an exact frame and a near-exact call spine mean the logic and the descriptor
// LAYOUT are right; the residual is three classes, none of them source-steerable:
//
//   (1) REGISTER-ALLOCATION FLOOR (the bulk). The OG parks `this` in EDI, we get ESI. That single naming
//       difference cascades: with EDI free, VC6 hoists the constant 0 into it (`xor edi,edi / push edi`
//       + `mov [ebp+..],edi`) where the OG spends a literal `push 0` and a fresh `xor eax,eax` after the
//       calls. Register-normalized (54.5%) scoring BELOW skeleton (71.5%) is this project's recorded
//       signature for exactly that. BACKEND SWEEP IS DEAD FLAT -- base/sp5/rtm/pack/pack5 all return
//       123-vs-123 / 71.5% / 96.6%, so `base` is the maximum and no cohort explains it.
//   (2) TEMPORARY-SLOT ASSIGNMENT. The sDirectoryName temp lands on the OG's slot exactly ([esp+44h]),
//       but the two String24 temps are SWAPPED: the OG gives the static-init "Thud" temp the lower slot
//       (0x14) and "Empty" 0x2c, we get the reverse. Both builds then reuse the freed slot for the
//       SfxGetSound temp, so this is the allocator's ordering, not a source fact.
//   (3) A TOOLING FLOOR, not a codegen one -- and it is the reason this function CANNOT reach a clean
//       skeleton verdict however good the source gets. Three instructions take the ADDRESS OF A MEMBER of
//       an object DEFINED IN OUR OWN .obj (`mov edi,<&init.m_name>` etc.). dumpbin renders an addend-0
//       relocation as `offset <sym>` (which the matcher masks to `#`) but a NONZERO addend as a BARE
//       INTEGER -- so we emit `mov edi,18h` / `mov edi,30h` / `mov ecx,0B0h` against the linked exe's
//       `mov edi,56cff0h` / `56d008h` / `56d088h`. Same instruction, same length, different rendering;
//       the byte layer's reloc-render fold only fires when the BYTES match, which they cannot for an
//       unlinked obj. Masking immediates that carry a relocation (dumpbin /relocations) is the general
//       fix and would pay off for every future function owning a static aggregate.
//
// LEVERS TRIED AND DISCONFIRMED (both measured, both WORSE -- recorded so they are not retried):
//   * Splitting the first store off the block pointer to chase the OG's `mov [ebp+772],1 / add ebp,304h`
//     (we emit `add` then `mov [ebp],1`): the intervening store may alias the pointer, so VC6 RE-LOADS
//     +0x1f4 and the frame grows a spill slot. 71.5% -> 54.2%. Routing both through one `char *skel`
//     local instead got the displaced store but still paid the frame: 71.5% -> 48.3%.
//   * Binding the skeleton name to a `const String24 &` local before the static, to explain why the OG
//     evaluates it ABOVE the guard branch: the reference SPILLS, frame 180 -> 188. 71.5% -> 48.3%.
//   * Typing m_d4 as `int` so its 0 comes from the shared zero register as the OG's does (`mov [#],eax`,
//     5 bytes, vs our 10-byte immediate store): locally right, globally worse -- instruction count fell
//     123 -> 118 and the score 71.5% -> 59.8%. Left as `float`; the OG's zero-register store is a
//     consequence of residual (1), not an independent fact.
void cLegoBergRacer::SetupFootsteps()
{
    sBergFootstepState *fs =
        (sBergFootstepState *)((char *)*(void **)((char *)this + 0x1f4) + 0x304);
    fs->m_active = 1;

    cBergSfxSys *sfx = (cBergSfxSys *)cSoundInterface::GetSoundSystem(1);

    static sInitSoundEffect init(*(String24 *)((char *)*(void **)((char *)this + 0x1f4) + 0x10),
                                 "Thud",
                                 "game data\\sounds\\footstep\\grass07.vag");

    sfx->SfxAddSound(&init, *(void **)((char *)this + 0x1f4), 0);

    fs->m_sound = sfx->SfxGetSound(*(void **)((char *)this + 0x1f4), "Thud");
    fs->m_valid = 1;

    fs->m_sound->SetVol(0.5f, 0.5f);
    fs->m_sound->SetPitch(1.0f);
    fs->m_sound->SetFlags(0x80);
    fs->m_sound->StopSound();

    fs->m_34 = 2;
    fs->m_38 = 0;
    fs->m_3c = 1.0f;
    fs->m_40 = 0;
    fs->m_44 = 15.0f;
    fs->m_48 = 1.0f;
    fs->m_4c = 0;
}

void cLegoBergRacer::ShutDownObject()
{
    cLegoRacer::ShutDownObject();   // 0x00448f40 (real base)
    m_mobile->m_renderObject->SetShadowable(0, 0, 1);
    m_skeleton->objSlot7();         // cObject slot 7 = ShutDownObject
    ShutdownFootsteps();
    delete m_skeleton;
}
