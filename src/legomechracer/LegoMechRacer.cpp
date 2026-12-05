// Lego Mech Racer.cpp — cLegoMechRacer (the mech walker racer variant). PS2 twin Lego Mech Racer.cpp /
// cLegoMechRacer. Backend base. Located via tools/worklist.py; each body PS2-confirmed vs its twin.

#include "LegoMechRacer.h"
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem (footstep-sound stop)
#include "AnimMaster.h"  // cAnimMaster::SetManualParameters 0x004c56a0 (ModeStanding)
#include "LegoRacer.h"   // cLegoRacer::CanHaveShield 0x0044b060 (base method, was aliased onto the subclass)

// The cLegoRacer base constructor as a DIRECT thiscall. 0x004484b0 is ROWED as
// cLegoRacer::cLegoRacer(sInitLegoRacer*) in src/racer/LegoRacer.cpp -- and that row is what identifies
// this class's base. TU-local view rather than a member on the shared LegoRacer.h spine.
extern char g_vtblLegoMechRacer;                   // 0x0053175c  cLegoMechRacer's own vtable

// cLegoMechRacer::cLegoMechRacer(sInitLegoRacer*)  (OG 0x00445ef0, 0x19 = 25 bytes, terminator `c2 04 00`
// at 0x00445f06 then seven 0x90 -- SIZE VERIFIED AT THE TERMINATOR FROM THE PE).
//
// THE VTABLE IDENTIFIES THE CLASS, with no inference: the ctor installs 0x0053175c, and that vtable holds
// 0x00445f40 at slot 4, 0x004461e0 at slot 6 and 0x00446180 at slot 7 -- cLegoMechRacer's InitialiseObject,
// UpdateObject and ShutDownObject, the last of which is already a byte-matched golden of this TU.
// The oracle agrees on both name and position: __ct__14cLegoMechRacerFP14sInitLegoRacer, PS2 0x0032fc40,
// size 0x34, listed as the FIRST function of Lego Mech Racer.cpp -- and on PC this address precedes
// InitialiseObject (0x00445f40) exactly as the PS2 order does.
//
// SIZE RATIO STATED: PS2 0x34 = 52 bytes against this 25, ratio 0.48. The PC ctor only chains the base and
// stores one vptr; the PS2 side plausibly inlines more of the base. An explanation, not a proof -- the
// standing guard only rejects a PC body LARGER than 3x its oracle entry.
//
// BOTH CTOR PRE-CHECKS RUN BEFORE WRITING: no eObjType by-value tell in this range, and status.json holds
// no `@88@` adjustor-thunk row for cLegoMechRacer, so the ctor-vptr-ordering floor does not apply.
//
// The vptr store is an EXPLICIT store, not declared inheritance -- cLegoMechRacer is a flat struct in the
// header and this TU already carries byte-matched functions against that layout.
cLegoMechRacer::cLegoMechRacer(sInitLegoRacer *init)
    : cLegoRacer(init)   // 0x004484b0
{
    *(char **)this = &g_vtblLegoMechRacer;
}

// The sound-system vtable slot 15 (+0x3c) stops a playing sound by handle. Local view (twin of cLegoBergRacer's).
struct cMechSoundView {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}  virtual void v5() {}  virtual void v6() {}  virtual void v7() {}
    virtual void v8() {}  virtual void v9() {}  virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void StopSound(int handle);   // slot 15 (+0x3c)
};

#include "Maths.h"   // Quaternion -- SetDefaultMode copies the racer orientation into a frame local

// Slot 22 (+0x58) of cLegoRacer's primary vtable returns the racer's orientation quaternion.
// include/LegoRacer.h's cLegoRacerVT pins that slot as `v22()` returning void, and widening its return type
// there would be a NON-additive edit to a shared header, so this TU takes its own view instead.
struct cMechOrientVT {
    virtual void p00(); virtual void p01(); virtual void p02(); virtual void p03(); virtual void p04();
    virtual void p05(); virtual void p06(); virtual void p07(); virtual void p08(); virtual void p09();
    virtual void p10(); virtual void p11(); virtual void p12(); virtual void p13(); virtual void p14();
    virtual void p15(); virtual void p16(); virtual void p17(); virtual void p18(); virtual void p19();
    virtual void p20(); virtual void p21();
    virtual Quaternion *GetOrientation();   // idx 22 -> vtable +0x58
};

// cLegoMechRacer::SetDefaultMode()  (OG 0x004463b0, 0x57 bytes, ends 0x00446406 then nine `90`;
// PS2 0x003302d0, 0x54) -- return the mech to its default standing state. Read the racer's orientation
// through vtable slot 22, copy it into a frame local, hand that to the walker skeleton @+0x1f4, swap the
// current mobile from @+0x1e8 to @+0x1f4, then run InitModeStanding.
//
// THE QUATERNION LOCAL IS REAL, not an artifact: the OG copies all four dwords out of the returned pointer
// into the frame and then passes the FRAME's address (`lea eax,[esp+4]` / `push eax`). A `const Quaternion&`
// bound straight to the returned pointer would have pushed that pointer with no copy, so the source names
// a local.
void cLegoMechRacer::SetDefaultMode()
{
    Quaternion ori = *((cMechOrientVT *)this)->GetOrientation();
    m_skeleton->SetForwardDirFromQuat(ori);   // 0x00452a40
    ChangeCurrentMobile(m_mobile, m_skeleton);
    InitModeStanding();
}

// cLegoMechRacer::ChangeMechMode(int)  (OG 0x00446380, 0x27 bytes, ends 0x004463a6 then nine `90`) -- dispatch to
// the matching InitMode leaf for a mech mode value. Classic VC6 dense-switch codegen: `mov eax,[esp+4]` /
// `sub eax,6` / `jz` then `dec`/`jz`, `dec`/`jnz`, i.e. cases 6, 7, 8 with no default body. `this` is never
// reloaded -- it simply flows through ecx into each thiscall leaf.
//
// >>> NO ORACLE NAME FITS, so ChangeMechMode is OURS (see the row). LR2.MAP's two unassigned entries in this PC
// gap are cMechSkeleton::SpecialCameraControl(cCamera*,int&) -- two args, a DIFFERENT class, and it is the
// function ending at 0x00446376 with `ret 8` -- and cLegoMechRacer::SetDefaultMode(), which takes NO
// arguments. This one takes exactly one. Most likely a PC-only outlined helper: the PS2 build would have
// this switch inlined into its caller(s).
void cLegoMechRacer::ChangeMechMode(int mode)
{
    switch (mode) {
    case 6:
        InitModeStanding();
        break;
    case 7:
        InitModeRunning();
        break;
    case 8:
        InitModeJumping();
        break;
    }
}

// The two pool constants ModeStanding compares against, plus its decay rate. All are reached by `fld`/`fcomp`
// against MEMORY rather than an immediate, which is what says the source names extern const floats.
extern float g_zero52f2f0;             // 0x0052f2f0 (= 0.0f, shared pool constant)
extern float g_one52f2d0;              // 0x0052f2d0 (= 1.0f, shared pool constant)
extern float g_1pt20000005_5316b4;   // 0x005316b4 (the stand-blend decay rate; name is ours)

// cLegoMechRacer::ModeStanding(float)  (OG 0x00446420, 0x9f bytes, ends 0x004464be; PS2 0x00330340, 0xd4)
// -- the per-frame standing state. If the control edge asks (bit 8 of the first dword of GetControlData(0)),
// request mode 7 (running). Then decay the stand-blend @+0x224 by rate*dt, clamped at zero. Finally push two
// animation blends into the walker's anim master @+0x1f8: channel 0 gets (1.0f, 1 - blend) and channel 1 gets
// (@+0x220, blend).
//
// ALL FPU WORK IS AGAINST MEMORY OPERANDS -- no `st(n)` anywhere -- so the sequence follows source term order
// (see the tick 26 entry: that is the difference between an x87 function that reproduces and one that floors).
// The literal 1.0f is pushed as an IMMEDIATE by the OG while the subtraction reads 0x0052f2d0 from memory, so
// the two spellings are deliberately different here.
//
// REIMPLEMENTED, 95.3% skeleton -- 43/43 instructions, control flow 100%, and EVERY float operation matches.
// The entire residue is TWO instructions of register choice: the OG reuses the call's return register
// (`mov eax,[eax]` / `test ah,1`) where VC6 gives us `mov ecx,[eax]` / `test ch,1`. Naming the loaded value
// as a local `int` does not move it, and the backend sweep is NOT uniform (base/sp5/rtm 95.3%, pack/pack5
// 86.0%), so no codegen flag reaches it either. Left as the best shape.
void cLegoMechRacer::ModeStanding(float dt)
{
    int edge = *(int *)GetControlData(0);
    if ((edge & 0x100) != 0)
        ChangeMechMode(7);

    float *blend = &m_standBlend;
    if (*blend > g_zero52f2f0) {
        *blend = *blend - g_1pt20000005_5316b4 * dt;
        if (*blend < g_zero52f2f0)
            *blend = 0.0f;
    }

    m_animMaster->SetManualParameters(0, 1.0f, g_one52f2d0 - *blend, 0.0f);
    m_animMaster->SetManualParameters(1, m_runScale, *blend, 0.0f);
}

// cLegoMechRacer::ShutdownFootsteps()  (OG 0x00447120, 0x61 bytes; PS2 0x00331670) -- stop the mech's 6 looping
// footstep sounds: fetch the sound system, then stop each handle stored in the walker sub-object (@+0x1f4),
// high offset first (@+0x320, 0x31c, 0x318, 0x314, 0x310, 0x30c). Body-confirmed vs PS2 0x331670 (6 StopSound);
// twin of cLegoBergRacer::ShutdownFootsteps (which stops only the single @+0x30c handle).
void cLegoMechRacer::ShutdownFootsteps()
{
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    sWalkerFootsteps *h = &m_skeleton->m_footsteps;   // +0x304 block base (OG strength-reduces to this)
    ((cMechSoundView *)ss)->StopSound(h->sounds[5]);   // sub+0x320
    ((cMechSoundView *)ss)->StopSound(h->sounds[4]);   // sub+0x31c
    ((cMechSoundView *)ss)->StopSound(h->sounds[3]);   // sub+0x318
    ((cMechSoundView *)ss)->StopSound(h->sounds[2]);   // sub+0x314
    ((cMechSoundView *)ss)->StopSound(h->sounds[1]);   // sub+0x310
    ((cMechSoundView *)ss)->StopSound(h->sounds[0]);   // sub+0x30c
}

// cLegoMechRacer::InitModeRunning()  (OG 0x004464c0, 0xb bytes; PS2 0x00330420) — set mode @+0xdc = 7.
// Body-confirmed vs PS2 0x330420.
void cLegoMechRacer::InitModeRunning()
{
    m_cameraMode = 7;
}

// cLegoMechRacer::InitModeStanding()  (OG 0x00446410, 0xb bytes; PS2 0x00330330) — set mode @+0xdc = 6.
// Body-confirmed vs PS2 0x330330.
void cLegoMechRacer::InitModeStanding()
{
    m_cameraMode = 6;
}

// cLegoMechRacer::InitModeJumping()  (OG 0x00446620, 0xb bytes; PS2 InitModeJumping__14cLegoMechRacerFv) -- set
// mode @+0xdc = 8 (the third mode-state leaf, twin of Standing=6 / Running=7). Value read from the OG bytes.
void cLegoMechRacer::InitModeJumping()
{
    m_cameraMode = 8;
}

// cLegoMechRacer::GetObjectSize()  (OG 0x00445f30, 0x6 bytes; PS2 0x003317b0, vtable slot 20) -- the cObject
// size of a cLegoMechRacer. PC 0x228 == PS2 0x22c minus the 4-byte racer layout shift. LR2.MAP: multidef.
int cLegoMechRacer::GetObjectSize() { return 0x228; }

// cRenderObject::SetShadowable as this teardown uses it. Per-TU view with a unique name, matching the
// established pattern for 0x004aa260 (cf. cBergRenderObj, cMiniFigShadowObj, cStomperRenderObj).
#include "RenderObject.h"   // cRenderObject (SetShadowable 0x004aa260, PS2-attested)   // 0x004aa260

// cGameManager::RemoveFromShieldAnimator(cRenderObject*) (0x0045e960), reached on the gTheGameManager singleton
// OBJECT at 0x005543f8 -- the OG loads the address as an immediate (`mov ecx,0x5543f8`).
// This TU once declared its own view of that singleton under a unique name, which used to be the pattern
// here; the alias-closure phase collapsed every such view onto the one canonical global in GameControl.h.
#include "GameControl.h"   // cGameManager + gTheGameManager @0x005543f8 (OBJECT, not a pointer)

// cLegoMechRacer::ShutDownObject()  (OG 0x00446180, 0x60 bytes; PS2 0x0032ff20) -- cObject vtable slot 7.
// Twin of cLegoBergRacer::ShutDownObject with one extra leading branch: a shielded racer must first drop its
// shield render object (minifig@+0x1f4 -> +0x48) from the gTheGameManager shield animator. Then chain the cLegoRacer base
// teardown, un-shadow the render object hanging off the sub-object at +0x1e8, shut the minifig down through
// its own slot 7, stop the footsteps, and delete the minifig. Body-confirmed 1:1 against the twin. NOTE both
// inner offsets are +0x48 on PC where the PS2 twin reads +0x44 -- the recorded +4 sub-object shift; trust the
// PC listing. `this+0x1f4` is re-derived at each use, as the OG reloads it.
void cLegoMechRacer::ShutDownObject()
{
    if (CanHaveShield() == 1)   // 0x0044b060 base method
        gTheGameManager.RemoveFromShieldAnimator(m_skeleton->m_renderObject);
    cLegoRacer::ShutDownObject();   // 0x00448f40 (real base)
    m_mobile->m_renderObject->SetShadowable(0, 0, 1);
    m_skeleton->objSlot7();         // cObject slot 7 = ShutDownObject
    ShutdownFootsteps();
    delete m_skeleton;
}

#include "String24.h"   // String24 + its INLINED operator== -- the whole of ProcessMessage below

// [inferred] TU-LOCAL CAST-ONLY VIEW of the object this class forwards weapon hits to. Slot 32 (+0x80)
// is the weapon-hit reaction: include/LegoRacer.h models the SAME slot as cLegoRacerVT::Slot32 with the
// SAME argument shape and the SAME constants (CORK SCREW 255.0f, SLIZER 0.0f, BLOODHOUND 170.0f), so
// this body is independent corroboration of that signature rather than a fresh guess. Slot 24 (+0x60)
// is reached on the message's `param`, not on the target. Never instantiated, so it mints no symbol.
struct sMechMsgTarget {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14(); virtual void v15();
    virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual void v21(); virtual void v22(); virtual void v23();
    virtual void Slot24();                                       // slot 24 -> vtbl+0x60
    virtual void v25(); virtual void v26(); virtual void v27();
    virtual void v28(); virtual void v29(); virtual void v30(); virtual void v31();
    virtual void Slot32(int weaponId, float amount, int flags);  // slot 32 -> vtbl+0x80
};

// cMechSkeleton::cMechSkeleton(sInitSkeleton&)  (OG 0x00445ec0, 0x20 bytes, `ret 4`, returns this;
// oracle __ct__13cMechSkeletonFR13sInitSkeleton, NAME-ONLY in LR2.MAP under Lego Mech Racer.cpp --
// the PS2 inlined it, which removes the ADDRESS and not the NAME.)
//
// **t1166 -- THIS WAS BLOCKED FOR A YEAR BY A REFUSAL WRITTEN ABOUT A DIFFERENT CLASS.** The row
// carried tick 29l's note that "this ctor's own class already has a BANKED @88@ MI adjustor thunk,
// and per the ctor vptr-ordering floor it is EITHER/OR per class". Three things were wrong with
// that, each independently sufficient:
//   1. The address was misnamed. 0x00445ec0 is cMechSkeleton's ctor; the cLegoSkeleton ctor that
//      argument was about is 0x0044ec20 (rowed t1165). cMechSkeleton has NO banked @88@ thunk.
//   2. The per-CLASS either/or was falsified at t287 (cBonusPickup is byte-identical WITH both
//      thunks banked). The constraint is PER FUNCTION: it bites only when retail put body stores
//      BEFORE the vptr stores. This body has NO body stores at all -- base call, then the two
//      vptrs, which is exactly where MSVC6 puts them. Nothing can disagree.
//   3. The technique that makes it free was already banked in this tree. cBergSkeleton's ctor
//      (0x0043e0c0) is byte-DONE with a golden and differs from this body in SIX BYTES, all of
//      them reloc operands -- the call displacement and the two vtable addresses. Keeping a FLAT
//      view and writing the vptr stores BY HAND sidesteps the ordering floor entirely, and costs
//      the class nothing: cBergSkeleton has both its ctor and its methods byte-matched.
// The standing rule "before excluding ANY shape, grep status.json for a banked instance of it"
// would have caught this; it was never run.
// 02.12.2026: now a REAL derived ctor (cMechSkeleton : cWalkerSkeleton, include/LegoMechRacer.h) -- the
// base call and both vptr stores are compiler-emitted, as for the cBergSkeleton twin.
cMechSkeleton::cMechSkeleton(sInitSkeleton &init)
    : cWalkerSkeleton(init)
{
}

// cMechSkeleton::SpecialCameraControl(cCamera*, int&)  (OG 0x00446350, 0x27 bytes, ends 0x00446376 then
// nine `90`; PS2 0x003302a0, 0x30) -- hand the camera to the racer's normal-camera worker with a FIXED
// pitch of 20.0f and speed 1.0f, then report handled. The racer hangs off this+0x39c.
//
// EXACT TWIN of cBergSkeleton::SpecialCameraControl (0x0043e450, banked tick 33): same shape, same
// callee, same +0x39c, same two push-IMMEDIATE floats -- ONLY the pitch differs (20.0f here, 8.0f there).
// The cLegoCar twin (0x00443c00) is NOT a copy: it computes its pitch and reads four constants from
// memory. Two of the three share a body; the third does not.
int cMechSkeleton::SpecialCameraControl(cCamera *cam, int &mode)
{
    m_racer->ProcessNormalRacerCamera(cam, mode, 20.0f, 1.0f);
    return 1;
}

extern String24 LRMSG_HitByCorkScrew;     // 0x00576fc8 "HIT BY CORK SCREW"
extern String24 LRMSG_HitBySlizer;        // 0x00577048 "HIT BY SLIZER"
extern String24 LRMSG_HitByBloodhound;    // 0x00576fe0 "HIT BY BLOODHOUND"

// cMechSkeleton::ProcessMessage(String24&, void*)  (OG 0x004466c0, 0xc9, ends `c2 08 00` at 0x00446786;
// PS2 ProcessMessage__13cMechSkeletonFR8String24Pv 0x330790, 412 bytes)
//
// Forward three weapon-hit messages to the object at `*(this + 0x2a4)`, but only while that object's
// +0x64 reads 2.
//
// **THE GUARD IS TWO SEPARATE EARLY RETURNS, NOT A SHORT-CIRCUIT `&&`** -- each test jumps
// independently to the shared epilogue, which is what an `&&` would not produce.
//
// **NONE OF THE THREE ARMS RETURNS**; each falls through into the next compare, so they are three
// independent `if` statements sharing one epilogue -- and consequently VC6 emits exactly ONE `ret 8`
// here, where every other dispatcher in this vein duplicated it per returning arm.
//
// THE ASYMMETRY IS THE OG's OWN: arm 1 reuses the pointer the guard already loaded, while arms 2 and 3
// re-read `*(this + 0x2a4)`. Spelled out exactly that way rather than tidied into one local.
void cMechSkeleton::ProcessMessage(String24 &msg, void *param)
{
    cLegoRacer *t = (cLegoRacer *)m_msgTarget;   // the racer (its +0x64 player-record word)
    if (t == 0)
        return;
    if (t->m_i64 != 2)
        return;

    if (msg == LRMSG_HitByCorkScrew)
        ((cLegoRacerVT *)t)->Slot32(4, 255.0f, 0);
    if (msg == LRMSG_HitBySlizer) {
        ((cLegoRacerVT *)m_msgTarget)->Slot32(5, 0.0f, 0);
        ((sMechMsgTarget *)param)->Slot24();
    }
    if (msg == LRMSG_HitByBloodhound)
        ((cLegoRacerVT *)m_msgTarget)->Slot32(3, 170.0f, 0);
}

// ---------------------------------------------------------------------------------------------------
// THE TU'S OPENING INITIALISER BLOCK  (OG 0x00445be0..0x00445cb0, six bodies)
//
// MOVED HERE FROM src/car/LegoCarBricks.cpp AT t1232, and the move is measured, not preferred. The
// CRT dynamic-initializer table's thunk at 0x00445bd0 jumps to 0x00445be0, and a TU's initializers come
// FIRST in its .text contribution (t1209/t1210), so this block OPENS Lego Mech Racer.cpp's .obj. Lego Car
// Bricks.cpp's own cluster is 0x0043f430..0x00440600 x27, over 0x5000 below it, and every one of these six
// rows already carried owner `Lego Mech Racer.cpp` -- src and owner disagreed and the owner was right.
//
// FOUND BY tools/audit_obj_split.py's MIXED-CLASS test (t1231): src/car/LegoCarBricks.cpp was one of two
// src files whose two .obj clusters name DISJOINT oracle compilands. t1227 reported five such split files
// and read them all as an ORDERING debt; that reading was right for three and wrong for these two.
//
// THE CODEGEN IS UNCHANGED: all six are byte-DONE and their goldens moved with them
// (src/car/goldens -> src/legomechracer/goldens). Only the TU they are compiled in changed.
//
#include "PoolConstants.h"   // g_one52f2d0 -- the pooled 1.0f the reciprocal initialisers load

// ---------------------------------------------------------------------------------------------------
// FILE-SCOPE DYNAMIC INITIALISER  (OG 0x00445c20, 0x13 bytes; reached via the 5-byte `jmp` thunk at
// 0x00445c10) -- one of a run of derived float constants computed at startup:
//     0x00445be0   g_56e7e0 = kPi + kPi                 (kPi = 0x00531690 = 3.14159274f)
//     0x00445c20   g_56e29c = 1.0f / k542aec            <-- THIS ONE
//     0x00445c50   g_56e494 = 1.0f / k53169c
//     0x00445c80   g_56e490 = k5316a0 * <lit> - k5316a0
//     0x00445cb0   g_56e298 = 1.0f / k5316a4
//
// WHY THESE ARE DYNAMIC AND NOT FOLDED, which is the whole identification: the divisors are NOT literals.
// 0x0053169c and 0x005316a4 BOTH hold 0.25f at two DISTINCT addresses -- a literal pool dedupes identical
// values, so two live slots with the same value can only be two separately NAMED variables. They are
// extern constants defined in another TU, so VC6 cannot fold `1.0f / k` and must emit a startup
// initialiser. (k542aec here is 0.5f, read from the image at 0x00542aec.)
//
// THE NUMERATOR MUST BE THE POOLED EXTERN, NOT A LITERAL `1.0f` -- the 29t lever. The OG emits
// `FLD float ptr [0x0052f2d0]`, six bytes. x87 has a two-byte FLD1 (D9 E8) and VC6 is known to reach for
// these short forms (29t: `return 0.0f;` emits the two-byte FLDZ, not a pooled load), so writing the
// literal risks a 2-byte load against the OG's 6-byte one and an outright byte-layer failure. Going
// through PoolConstants.h's g_one52f2d0 guarantees the memory form.
//
// FREE FUNCTION, not a method: absolute addressing throughout, ecx never read, bare `ret` (the 29h/29i
// tell). Written out BY HAND as a named function rather than as a real `float g = ...;` file-scope
// initialiser -- the 29g-29k lever. A genuine dynamic initialiser would also emit a CRT `.CRT$XCU`
// section entry and an unpredictable `??__E` label into this TU; the hand-written form is byte-identical
// where it counts and leaves the rest of the file alone.
//
// BYTE ACCOUNTING CLOSES EXACTLY: FLD(6) + FDIV(6) + FSTP(6) + RET(1) = 19 = 0x13, the recorded pc_size.
//
// NAMES ARE POSITIONAL. There is no oracle symbol for any of these globals or for the initialiser itself,
// so they are named by address. The VALUES are certain (read from the image); the ROLES are not.
float g_542aec = 0.5f;   // 0x00542aec  (= 0.5f)  -- extern const defined in another TU
float g_56e29c = 0.0f;   // 0x0056e29c  (.data, startup-computed)

void InitConst56e29c()
{
    g_56e29c = g_one52f2d0 / g_542aec;
}

// FILE-SCOPE DYNAMIC INITIALISER  (OG 0x00445c50, 0x13 bytes; thunk at 0x00445c40) -- the same shape as
// InitConst56e29c above, which carries the full reasoning. k53169c = 0.25f, read from the image; the row's
// own 20i note independently records "divisor 0.25; result 0x0056e494 = 4.0", and a quotient of 4.0 from a
// divisor of 0.25 confirms the numerator is 1.0 without relying on our own read of 0x0052f2d0.
//
// k53169c (0x0053169c) and k5316a4 (0x005316a4) BOTH hold 0.25f at DISTINCT addresses. A literal pool
// dedupes, so these cannot be pool slots -- they are two separately named extern constants, which is
// exactly why VC6 must emit a startup initialiser here instead of folding.
extern float g_pt25_53169c;   // 0x0053169c  (= 0.25f)  -- extern const defined in another TU
float g_56e494 = 0.0f;   // 0x0056e494  (.data, startup-computed; = 4.0f at runtime)

void InitConst56e494()
{
    g_56e494 = g_one52f2d0 / g_pt25_53169c;
}

// FILE-SCOPE DYNAMIC INITIALISER  (OG 0x00445cb0, 0x13 bytes; thunk at 0x00445ca0) -- third of the run and
// identical in shape to the two above; see InitConst56e29c for the full reasoning. k5316a4 = 0.25f, read
// from the image, and the row's own 20i note independently records "result 0x0056e298 = 4.0", which forces
// the numerator to 1.0 without relying on our read of 0x0052f2d0.
//
// NOTE k5316a4 (0x005316a4) holds the SAME 0.25f as k53169c (0x0053169c) used by InitConst56e494 -- two
// distinct addresses, so two distinct named externs, NOT one pooled literal. That duplication is the
// evidence these are named constants from another TU, and hence why VC6 must emit startup initialisers
// here rather than folding the quotients.
extern float g_pt25_5316a4;   // 0x005316a4  (= 0.25f)  -- extern const, DISTINCT from g_pt25_53169c
float g_56e298 = 0.0f;   // 0x0056e298  (.data, startup-computed; = 4.0f at runtime)

void InitConst56e298()
{
    g_56e298 = g_one52f2d0 / g_pt25_5316a4;
}

// FILE-SCOPE DYNAMIC INITIALISER  (OG 0x00445c80, 0x19 bytes; thunk at 0x00445c70) -- the one member of
// this run that is not a reciprocal. See InitConst56e29c for the shared reasoning.
//
//     FLD  [0x005316a0]   6      k5316a0 = 0.8f
//     FMUL [0x0052f440]   6      3.0f
//     FSUB [0x005316a0]   6      k5316a0 again
//     FSTP [0x0056e490]   6      result 1.600000024
//     RET                 1
//                        25 = 0x19 exactly
//
// REPRODUCE THE LONG FORM. The OG computes 2k as `k * 3 - k`. `2.0f * k` would emit two instructions
// instead of three and fail the byte layer outright. The row's 20i note records "0.8 and 3.0; result
// 0x0056e490 = 1.600000024", which corroborates both operands -- but note the VALUE alone cannot
// discriminate: 0.8f*3.0f-0.8f and 2.0f*0.8f both round to ~1.6000000238. Only the instruction sequence
// distinguishes them, which is precisely why the arithmetic must not be simplified.
//
// k5316a0 is loaded TWICE from the same address rather than cached in a register, so the source names it
// at both uses (the re-read direction of the cache-vs-re-read lever, as in 29s/29t).
//
// OPERAND ORDER IS LOAD-BEARING. VC6 emits the x87 product as FLD <right operand>; FMUL <left
// operand>, so the source writes g_three52f440 * g_pt80000001_5316a0 (3.0f on the LEFT) to make FLD
// load 0.8f and FMUL the 3.0f, matching the OG. The reverse spelling is arithmetically identical but
// SWAPS the two DIR32 operands and fails the reloc-addend verifier.
//
// 0x0052f440 is a THIRD pooled 3.0f -- PoolConstants.h already carries g_three532f14 and g_three532f18 at
// different addresses. Declared .cpp-LOCAL here rather than added to the shared header, which keeps this
// tick's blast radius at zero (same choice as the initialisers above).
extern float g_pt80000001_5316a0;        // 0x005316a0  (= 0.8f)   -- extern const defined in another TU
extern float g_three52f440;   // 0x0052f440  (= 3.0f)   -- THIRD pooled 3.0f, not in PoolConstants.h
float g_56e490 = 0.0f;        // 0x0056e490  (.data, startup-computed; = 1.600000024 at runtime)

void InitConst56e490()
{
    g_56e490 = g_three52f440 * g_pt80000001_5316a0 - g_pt80000001_5316a0;
}

// FILE-SCOPE DYNAMIC INITIALISER  (OG 0x00445be0, 0xf bytes; thunk at 0x00445bd0) -- the first body of the
// run and the last one banked; closes the float cluster. See InitConst56e29c for the shared reasoning.
//
//     FLD  [0x00531690]   6      kPi = 3.14159274f
//     FADD ST0,ST0        2      dc c0
//     FSTP [0x0056e7e0]   6      result 6.283185482 = 2*pi
//     RET                 1
//                        15 = 0xf exactly
//
// THE INSTRUCTION LENGTH PROVES THE SOURCE FORM. `FADD ST0,ST0` is the two-byte `dc c0`; `2.0f * kPi`
// would emit a six-byte FMUL against a pooled 2.0f and the body would be 0x13, not 0xf. So 0xf only
// closes with `kPi + kPi`. This is stronger evidence than 29x had, where the recorded RESULT could not
// discriminate between two candidate forms -- here the size alone rules one out.
//
// AND THE IDIOM IS ATTESTED ELSEWHERE: PoolConstants.h already records, for cCircularThing::
// SetUpIconsForMenu, that "the OG ADDS the constant to itself rather than multiplying by 2, so 2*PI is
// not a separate pooled object". Same shape, different TU, found by an earlier pass that was not looking
// at this function -- so `kPi + kPi` is an established codebase idiom, not an inference from one body.
//
// 0x00531690 is a THIRD pooled PI (PoolConstants.h carries g_pi52fa20 and g_pi532d3c). Declared
// .cpp-LOCAL here, keeping this tick's blast radius at zero as in 29t-29x.
extern float g_pi531690;   // 0x00531690  (= 3.14159274f)  -- THIRD pooled PI, not in PoolConstants.h
float g_56e7e0 = 0.0f;     // 0x0056e7e0  (.data, startup-computed; = 6.283185482 at runtime)

void InitConst56e7e0()
{
    g_56e7e0 = g_pi531690 + g_pi531690;
}

#include "String24.h"   // String24::String24(const char*) 0x004a2130 (byte-DONE in src/file/FileSupportGeneric.cpp)

// The file-scope String24 at 0x0056e900, constructed from "noname" (the string at 0x0053df24, read from
// the image -- the SAME literal src/events/ScriptedEventList.cpp's 0x00572fa8 object uses). Its dynamic
// initialiser is OG 0x00445c00: `push 0x53df24; mov ecx,0x56e900; call 0x004a2130; ret`.
// DEFINED WITH ITS INITIALISER rather than hand-writing the scaffolding -- unlike the InitConst* helpers
// above, which COMPUTE values and therefore have to be written out by hand.
String24 g_name56e900("noname");
