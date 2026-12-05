// ScriptedEvents.cpp — cScriptedEvent event hierarchy ctors (PC reconstruction). PS2 oracle:
// Scripted Events.cpp. See include/ScriptedEvents.h. Backend: base.

#include "ScriptedEvents.h"
#include "CinematicDirector.h"   // cCinematicDirector::Instance (0x45ba20) + SetViewportShot (0x45bcc0)
#include "EventList.h"           // cEventList::GetActorSkeleton (0x4801a0)
#include "EffectsManager.h"     // cEffectsManager::carSmoke (+0x58) -- cSmokeEvent
#include "LegoRacer.h"          // cLegoRacer::m_playerSlot (+0x58)
#include "StoryControl.h"       // RaceData()->m_players[].m_viewport
#include "GenMobile.h"          // cGeneralMobile (cObject + cMobilePhysics @+0x58): cMobilePositionEvent target
#include "MobilePhysics.h"       // cAtomPhysics (spine; owner Camera.cpp) + Vector/Quaternion/Matrix
#include "ScriptActor.h"       // cScriptActor::SetNextExpression (0x0047c870)
#include "Object.h"            // cObject::SetFading (0x004a3120)
#include "Spinner.h"           // cSpinner::CalculateRotationQuat (0x004d7460) -- cSpinnerEvent::Execute's tail-jump target
#include "ScreenFades.h"      // cEffectScreenFades::ScreenFade 0x00478dd0 (dead-alias repoint, plan row 25)
#include "CameraShaker.h"     // cEffectCameraShaker::StartGlobalShake 0x0046ff90 (camera-shake repoint)

// 0x0053e3c0 is gpRaceData (attested; see include/GameData.h). Was `int *g_cameraStateTable` here -- a
// second symbol on the address. The int-array reading survives as a cast: base[idx*0xd1 + 0x17].
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)
extern void *operator new(unsigned int size);   // 0x004a4190 engine op-new wrapper

// The 0x30-byte cinematic path/spline object built by MakePath; Init stores the source object @+0 and kicks off
// the spline setup (0x004d1a20). [inferred view — only alloc size, the +0x10 clear, and Init are observed.]
// 0x0045dc40 is cCinematicSpline::SetSpline -- PS2-ATTESTED (SetSpline__16cCinematicSplineFP7cSpline) and
// already declared in CinematicSpline.h. This TU invented `struct cCinePathObj { void Init(void *); }` for
// the same function, i.e. a duplicate mangled symbol. Three facts pin it to one object, not an ICF fold:
// same method address, the same 0x30 allocation size, and the same +0x10 field zeroed right after the
// alloc (cCinematicSpline::m_flag, which that class's ctor zeroes). Collapsed 2026-07-30.
#include "CinematicSpline.h"   // cCinematicSpline::SetSpline 0x0045dc40 (0x30-byte object, m_flag @+0x10)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// --- ctors: real cScriptedEvent hierarchy (30.11.2026). The compiler emits the base vptr store (kept when
// own fields follow, dead-store-eliminated when there are none) and the final vptr store; the field/vptr
// interleave the OG shows is VC6's own scheduling of these member-initialiser lists. Prototyped
// byte-identical on every shape before conversion. ---

// cYesNoEvent::cYesNoEvent  (OG 0x00480c10, 0x1e bytes, type 0x8)
cYesNoEvent::cYesNoEvent(sInitScriptedEvent &init) : cScriptedEvent(0x8, init) {}

// cCameraShakeEvent::cCameraShakeEvent  (OG 0x00480ca0, 0x1e bytes, type 0xa)
cCameraShakeEvent::cCameraShakeEvent(sInitScriptedEvent &init) : cScriptedEvent(0xa, init) {}

// cSparkyMenuEvent::cSparkyMenuEvent  (OG 0x00480f90, 0x1e bytes, type 0x13)
cSparkyMenuEvent::cSparkyMenuEvent(sInitScriptedEvent &init) : cScriptedEvent(0x13, init) {}

// cScreenFadeEvent::cScreenFadeEvent  (OG 0x00480c50, 0x2a bytes, type 0x9)
cScreenFadeEvent::cScreenFadeEvent(sInitScriptedEvent &init) : cScriptedEvent(0x9, init), m_fade(init.f8) {}

// cJibberEvent::cJibberEvent  (OG 0x00480e50, 0x2a bytes, type 0x11)
cJibberEvent::cJibberEvent(sInitScriptedEvent &init) : cScriptedEvent(0x11, init), m_jibber(init.f8) {}

// cSmokeEvent::cSmokeEvent  (OG 0x00480f40, 0x2a bytes, type 0xb)
cSmokeEvent::cSmokeEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0xb, init), m_target((cPositionalObj *)init.f8) {}

// cSpinnerEvent::cSpinnerEvent  (OG 0x00480cf0, 0x30 bytes, type 0xc)
cSpinnerEvent::cSpinnerEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0xc, init), m_spinner((cSpinner *)init.f8), m_value(*(float *)&init.fc) {}

// cRenderSleepEvent::cRenderSleepEvent  (OG 0x00480e90, 0x30 bytes, type 0x12)
cRenderSleepEvent::cRenderSleepEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0x12, init), m_target((cObject *)init.f8), m_sleep(init.fc) {}

// cTextBoxEvent::cTextBoxEvent  (OG 0x00480880, type 0x2) — base blob, +0x10, then a 6-dword REP MOVSD
// (init+0xc -> this+0x14) and a trailing field (+0x2c = init+0x24).
cTextBoxEvent::cTextBoxEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0x2, init), m_npcType(init.f8), m_text(*(sBlk6 *)&init.fc),
      m_duration(*(float *)&init.f24) {}

// cAnimationEvent::cAnimationEvent  (OG 0x004809e0, type 0x3) — as cTextBoxEvent but two trailing fields
// (+0x2c = init+0x24, +0x30 = init+0x28).
cAnimationEvent::cAnimationEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0x3, init), m_actor((cScriptActor *)init.f8), m_anim(*(sBlk6 *)&init.fc),
      m_duration(*(float *)&init.f24), m_speed(*(float *)&init.f28) {}

// cSoundEvent::cSoundEvent  (OG 0x00480400, type 0x0, 1 own)
cSoundEvent::cSoundEvent(sInitScriptedEvent &init) : cScriptedEvent(0x0, init), m_sound(init.f8) {}

// cExpressionEvent::cExpressionEvent  (OG 0x00480a70, type 0x4, 3 own)
cExpressionEvent::cExpressionEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0x4, init), m_actor((cScriptActor *)init.f8), m_expression(init.fc),
      m_blend(*(float *)&init.f10) {}

// cActorPositionEvent::cActorPositionEvent  (OG 0x00480ae0, type 0x5, 2 own)
cActorPositionEvent::cActorPositionEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0x5, init), m_actor((cScriptActor *)init.f8), m_marker((cDirectionalObj *)init.fc) {}

// cActorMotionEvent::cActorMotionEvent  (OG 0x00480b50, type 0x6, 2 own)
cActorMotionEvent::cActorMotionEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0x6, init), m_actor((cScriptActor *)init.f8), m_spline((cSpline *)init.fc) {}

// cMobileMotionEvent::cMobileMotionEvent  (OG 0x00480d40, type 0xe, 5 own)
cMobileMotionEvent::cMobileMotionEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0xe, init), m_linker(init.f8), m_mobile((cGeneralMobile *)init.fc),
      m_spline((cSpline *)init.f10), m_mode(init.f14), m_duration(*(float *)&init.f18) {}

// cMobilePositionEvent::cMobilePositionEvent  (OG 0x00480dc0, type 0xd, 2 own)
cMobilePositionEvent::cMobilePositionEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0xd, init), m_target((cGeneralMobile *)init.f8), m_source((cDirectionalObj *)init.fc) {}

// cMobileFadeEvent::cMobileFadeEvent  (OG 0x00480fd0, type 0xf, 2 own)
cMobileFadeEvent::cMobileFadeEvent(sInitScriptedEvent &init)
    : cScriptedEvent(0xf, init), m_target((cObject *)init.f8), m_fade(init.fc) {}

// --- clean Execute() forwarders ---

// cActorLinkEvent::cActorLinkEvent  (OG 0x00480ba0, type 0x7, 5 own) — FUNCTIONAL FLOOR (not byte-matched):
// the OG compiled this one ctor with a pointer-rebase addressing scheme (PUSH ESI; ADD ECX,0x10; LEA EDX;
// accesses via [ECX-0x10]/[EDX+n]) that MSVC won't emit from the clean field-store form. Register/addressing
// scheduling divergence, not source-controllable; body below is behaviorally exact. Its init record is the
// distinct sInitActorLinkEvent (same head layout), passed to the base as the common record.
cActorLinkEvent::cActorLinkEvent(sInitActorLinkEvent &init)
    : cScriptedEvent(0x7, (sInitScriptedEvent &)init), m_actor((cScriptActor *)init.f8),
      m_mobile((void *)init.fc)
{
    m_offset[0] = *(float *)&init.f10;
    m_offset[1] = *(float *)&init.f14;
    m_offset[2] = *(float *)&init.f18;
}

// cSoundEvent::Execute()  (OG 0x00480430, 0xd bytes) — target @+0xc, arg @+0x10.
void cSoundEvent::Execute() { m_list->StartSound(m_sound); }

// cActorMotionEvent::Execute()  (OG 0x00480b90, 0xd bytes) — target @+0x10, arg @+0x14.
void cActorMotionEvent::Execute() { m_actor->StartMotion(m_spline); }

// cMobileFadeEvent::Execute()  (OG 0x00481010, 0xd bytes) — target @+0x10, arg @+0x14.
void cMobileFadeEvent::Execute() { m_target->SetFading(m_fade); }

// cExpressionEvent::Execute()  (OG 0x00480ab0, 0x11 bytes) — target @+0x10, args @+0x14,+0x18.
void cExpressionEvent::Execute() { m_actor->SetNextExpression(m_expression, m_blend); }

// cAnimationEvent::Stretch(float)  (OG 0x00480a50, 0x17 bytes; PS2 0x002d8f00, 36 bytes)
// Stretch the animation over `s`: the duration @+0x2c is MULTIPLIED by the factor while the playback
// rate @+0x30 is DIVIDED by it -- longer shot, proportionally slower playback.
//
// NAME BY EXHAUSTION + ORDER: LR2.MAP lists exactly four cAnimationEvent symbols (ctor, Execute,
// Stretch(float), vtable). Only the ctor 0x004809e0 is rowed, and exactly TWO unrowed addresses sit
// between it and the next class's ctor (cExpressionEvent 0x00480a70): 0x00480a30 and 0x00480a50. PS2
// orders them ctor 0x002d8e60 < Execute 0x002d8ee0 < Stretch 0x002d8f00, so the second is Stretch --
// and `ret 4` plus a float argument corroborates, where Execute takes none.
//
// TERM ORDER READ OFF THE OPERANDS, BOTH WAYS ROUND: `fld [esp+4]; fmul [ecx+2ch]` loads the FACTOR
// first, so that line is `s * field`; `fld [ecx+30h]; fdiv [esp+4]` loads the FIELD first, so that one
// is `field / s`. Division is not commutative, so the second is forced -- but the first would have been
// wrong as `field * s`.
// x87 TRIAGE PASSED: all six FPU operands are memory forms; no fld st(n)/fxch/fmul st,st(n).
void cAnimationEvent::Stretch(float s)
{
    m_duration = s * m_duration;
    m_speed = m_speed / s;
}

// cExpressionEvent::Stretch(float)  (OG 0x00480ad0, 0xd bytes; PS2 0x002d8fa0, 16 bytes)
// Scale the expression's own float @+0x18 -- the same field Execute passes as SetNextExpression's second
// argument -- by the factor.
//
// NAME BY EXHAUSTION, and the class is pinned by POSITION: LR2.MAP lists exactly four cExpressionEvent
// symbols (the ctor, Execute, Stretch(float) and the vtable). The ctor 0x00480a70 and Execute 0x00480ab0
// are already rowed, so Stretch is the only function symbol left, and this address sits between
// Execute and the next class's ctor (cActorPositionEvent 0x00480ae0) with nothing rowed in between.
// `ret 4` corroborates the single float argument. This is the OTHER Stretch flagged in the
// cCinematicStretch note below -- two same-named functions in one compiland, kept apart by address.
//
// TERM ORDER READ OFF THE OPERANDS, exactly as for cCinematicEvent's Stretch: the OG does `fld [esp+4]`
// then `fmul [ecx+18h]`, so the FACTOR is loaded first and the source is `s * field`, not `field *= s`.
// x87 TRIAGE PASSED: every FPU operand is a memory address; no `fld st(n)`, `fxch` or `fmul st,st(n)`.
void cExpressionEvent::Stretch(float s)
{
    m_blend = s * m_blend;
}

// cTextBoxEvent::Execute()  (OG 0x004809b0, 0x27 bytes; PS2 0x002d8e20, 52 bytes) — default the NPC-type
// field @+0x10 to 0x3d when it is still -1, then start the NPC text through g_npcTextMgr (@0x00554490)
// with the String24 living at &this[+0x14] and the duration @+0x2c.
//
// WHICH OF THE CLASS'S TWO UNCLAIMED SYMBOLS THIS IS RESTS ON PS2 ORDER ALONE, and that is the weakest
// link here: the oracle lists exactly ctor/Execute/Initialise/vtable for cTextBoxEvent, the ctor
// 0x00480880 is rowed, and two unrowed entries remain (0x004808d0 and this). BOTH are `Fv`, so arity
// cannot separate them. PS2 orders them ctor 0x002d8ca0 < Initialise 0x002d8d20 < Execute 0x002d8e20,
// which maps onto PC 0x00480880 < 0x004808d0 < 0x004809b0 -- so this second entry is Execute.
// The BODY corroborates independently: an Execute forwarder is what every sibling in this TU looks
// like, and the callee resolves to cNPCTextManager::StartNPCText, which is a "do it now" action rather
// than setup. Size also fits (PS2 Execute 52 vs Initialise 248; PC 0x27 vs ~0x110).
//
// The callee is the `(int, const String24&, float, int)` OVERLOAD at 0x0045feb0 -- NOT the eNPCType one
// at 0x0045faf0. Argument order read off the pushes (right-to-left, so the LAST push is the first
// parameter): +0x10, &this[+0x14], +0x2c, 0.
// The OG RE-READS +0x10 after the conditional store, which is what the plain `F(0x10)` spelling gives.
void cTextBoxEvent::Execute()
{
    if (m_npcType == -1)
        m_npcType = 0x3d;
    gTheGameManager.m_npcTextMgr->StartNPCText(m_npcType, *(String24 *)&m_text, m_duration, 0);
}

// cAnimationEvent::Execute()  (OG 0x00480a30, 0x15 bytes; PS2 0x002d8ee0, 24 bytes) — target @+0x10,
// the animation NAME is the String24 living at &this[+0x14], then speed @+0x30 and duration @+0x2c.
// The LAST unclaimed symbol of cAnimationEvent (oracle has exactly ctor/Execute/Stretch/vtable), and the
// bare `ret` confirms it takes no arguments where the sibling Stretch is `ret 4`.
//
// THE FIELD ROLES ARE CROSS-CHECKED BY Stretch: it MULTIPLIES +0x2c by the factor and DIVIDES +0x30 by
// it, so +0x2c is a duration and +0x30 a speed -- which is exactly the order
// SetNextAnim(String24&, float speed, float duration) wants them in. Two independently reconstructed
// functions agreeing on the same two fields is what pins the argument order here.
void cAnimationEvent::Execute()
{
    m_actor->SetNextAnim(*(String24 *)&m_anim, m_speed, m_duration);
}

// cActorLinkEvent::Execute()  (OG 0x00480bf0, 0x10 bytes) — target @+0x10, args @+0x14 and &this[+0x18].
void cActorLinkEvent::Execute() { m_actor->LinkToMobile((const struct cMobilePhysics *)m_mobile, *(const Vector *)m_offset); }

// cMobileMotionEvent::Execute()  (OG 0x00480d90, 0x1d bytes) — target @+0xc, args @+0x10..+0x20.
void cMobileMotionEvent::Execute()
{
    m_list->StartSplineLinker(m_linker, m_mobile, m_spline, m_mode, m_duration);
}

// cMobilePositionEvent::Execute()  (OG 0x00480e00, 0x4f bytes) — drive the target mobile's embedded physics
// sub-object (@owner+0x58) via vcalls (set-pos +0x58, set-something +0x64), set flag bit 2 @owner+8, then
// hand owner+0x60 to the render-sleep free.
void cMobilePositionEvent::Execute()
{
    m_target->SetPosition(m_source->m_position);
    m_target->SetOrientation(m_source->m_orientation);
    unsigned int *p = &m_target->m_objControl;
    if ((*p & 2) != 2)
        *p |= 2;
    RenderSleepFree(m_target->m_collObj);
}

// cScreenFadeEvent::Execute()  (OG 0x00480c80, 0x15 bytes) — dialogue mgr (@0x5544a0)->+0x58; args @+0x10, 0.
void cScreenFadeEvent::Execute()
{
    ((cEffectScreenFades *)((cFadeHost *)gTheGameManager.m_secondaryFxMgr)->fader)->ScreenFade(m_fade, 0);
}

// cSmokeEvent::Execute()  (OG 0x00480f70, 0x15 bytes) — dialogue mgr (@0x55449c)->+0x58; arg = field@+0x10 + 0x58.
void cSmokeEvent::Execute()
{
    ((cEventTarget *)((cEffectsManager *)gTheGameManager.m_effectsMgr)->carSmoke)->FireSmoke(&m_target->m_position);
}

// cCameraShakeEvent::Execute()  (OG 0x00480cd0, 0x1a bytes) -- effects mgr (@0x55449c)->+0x68, which is
// the cEffectCameraShaker sub-object; args 1.0f, 10.0f and a NULL racer. The OG call at 0x00480ce4 is
// e8 a7 f2 fe ff = call 0x0046ff90 cEffectCameraShaker::StartGlobalShake(float,float,cLegoRacer*);
// this site used to call the invented cEventTarget::FireCameraShake at 0x0047ff90, which is
// cEventList::SetSpeed(float). Byte-neutral re-point (call displacement is a relocation).
void cCameraShakeEvent::Execute()
{
    ((cEffectCameraShaker *)((cEffectsManager *)gTheGameManager.m_effectsMgr)->camShaker)
        ->StartGlobalShake(1.0f, 10.0f, (cLegoRacer *)0);
}

// cActorPositionEvent::Execute()  (OG 0x00480b20, 0x22 bytes) — target @+0x10; two calls with field@+0x14 (+0x58/+0x64).
void cActorPositionEvent::Execute()
{
    m_actor->SetPosition(m_marker->m_position);
    m_actor->SetOrientation(m_marker->m_orientation);
}

// cYesNoEvent::Execute()  (OG 0x00480c40, 8 bytes) — tail-forward to the parsed target @+0xc.
void cYesNoEvent::Execute() { m_list->EnterYesNoState(); }

// cSparkyMenuEvent::Execute()  (OG 0x00480fc0, 8 bytes) — tail-forward to the parsed target @+0xc.
void cSparkyMenuEvent::Execute() { m_list->EnterSparkyMenuState(); }

// cJibberEvent::Execute()  (OG 0x00480e80, 0xc bytes) — push the jibber flag (@+0x10) into the sink
// object's field @+0x6c.
void cJibberEvent::Execute() { gTheGameManager.m_npcTextMgr->field6c = m_jibber; }

void operator delete(void *p);   // 0x004a41b0

// sInitCinematicEvent::sInitCinematicEvent()  (OG 0x00480440, 0x3a; PS2 size 0x4c)
// -- the default-value constructor for cCinematicEvent's init record. No vptr (a plain descriptor), `ret`
// with NO stack argument, and it returns `this` in eax, all as a default ctor must.
//
// NAME PINNED BY A ONE-TO-ONE ORACLE BRACKET. LR2.MAP's Scripted Events.cpp lists, consecutively,
// cSoundEvent::cSoundEvent / cSoundEvent::Execute / sInitCinematicEvent::sInitCinematicEvent /
// cCinematicEvent::cCinematicEvent -- and the PC addresses run 0x00480400 / 0x00480430 / THIS 0x00480440 /
// 0x00480480 in exactly that order, with all three neighbours already banked to this file. It is the only
// unrowed row in that run, and a no-arg ctor is the only one of the four signatures that fits `c3`.
//
// SIZE 0x3a RE-DERIVED: `c3` at 0x00480479, then five 0x90 up to cCinematicEvent's ctor at 0x00480480.
//
// **f0, f4, f10 AND f20 ARE DELIBERATELY LEFT UNINITIALISED** -- the OG writes +0x08, +0x0c, +0x14..+0x1c,
// +0x24..+0x44 and +0x48, and nothing else. Assigning them would be four extra stores; the caller supplies
// them. The single `xor ecx,ecx` is reused as the zero source for all fourteen zero stores, which VC6 does
// on its own once the assignments are written in ascending field order.
sInitCinematicEvent::sInitCinematicEvent()
{
    f8  = 0;
    fc  = 1;
    f14 = 0;
    f18 = 0;
    f1c = 0;
    // Zero the three vectors one component at a time.
    f24.a[0] = 0; f24.a[1] = 0; f24.a[2] = 0;
    f30.a[0] = 0; f30.a[1] = 0; f30.a[2] = 0;
    targetOffset.x = 0.0f; targetOffset.y = 0.0f; targetOffset.z = 0.0f;
    // 0x41800000 = 16.0f. Declared int in the header, but the stored bit pattern is a float constant, and
    // a compile-time float store emits `mov dword ptr [eax+0x48],41800000h` -- not an FPU store.
    *(float *)&f48 = 16.0f;
}

// cCinematicEvent::cCinematicEvent(sInitCinematicEvent&)  (OG 0x00480480, 0xb8 bytes; PS2 0x002d8680, 476B)
// — type 0x1, and the biggest ctor in the hierarchy. Shape: the usual 3-field base blob and VPTR_BASE, then a
// 23-dword REP MOVSD of the constant template at 0x0056fa28 into this+0x10 (the embedded shot record's
// default state), two fields + two zeroed own-flags, the derived VPTR, and finally the init copies. Note
// F(0x10) is written by the template AND then overwritten from init.f8 — the OG reuses the REP MOVSD's
// destination register (EBX = this+0x10) to do it. The three 12-byte copies are Vector assignments and emit
// three inline mov pairs each, not REP MOVSD (see sBlk3 vs sBlk6). PS2/PC ratio 0.39 is expected here: MIPS
// unrolls the 23-dword copy into ~46 instructions where x86 uses one REP MOVSD.
cCinematicEvent::cCinematicEvent(sInitCinematicEvent &init)
    : cScriptedEvent(0x1, *(sInitScriptedEvent *)&init),   // f0/f4 share sInitScriptedEvent's layout
      m_shot(*(const sCinematicShot *)&cCinematicOperatorStatics::m_ClearShot),
      m_objectRef((cObject *)init.f14), m_targetRef((cObject *)init.f18),
      m_ownsCameraSpline(0), m_ownsTarget(0)
{
    m_shot.type = init.f8;
    m_shot.zoomType = init.fc;
    *(int *)&m_shot.zoomValue = init.f10;
    *(int *)&m_shot.endTime = init.f1c;
    *(sBlk3 *)&m_shot.objPos = init.f24;
    *(sBlk3 *)&m_shot.objDir = init.f30;
    m_shot.targetOffset = init.targetOffset;
    m_shot.mode = init.f20;
    *(int *)&m_shot.f38 = init.f48;
}

// cAtomPhysics (the 0x5c-byte body MakePhysics allocates and constructs INLINE) is a SPINE type — its full
// PC layout was recovered here but lives in include/MobilePhysics.h, whose owning TU is Camera.cpp per
// LR2.MAP. Do not re-declare it locally; that trips the dup ratchet.

// cCinematicEvent::MakePhysics(cObject*)  (OG 0x004806f0, 0xd3 bytes; PS2 0x002d8a90, 248B) — allocate a
// cAtomPhysics for `obj` and construct it in place. `this` is UNUSED (the dead-this member lever), exactly
// as in MakePath below. Body-confirmed 1:1 against the twin, which names all three callees: __nw__FUi,
// Normalise__10QuaternionFv (PC 0x004a5310) and __as__6MatrixFRC10Quaternion (PC 0x004a4d30, already in
// the spine). Note the owner's position is loaded BEFORE the allocation in both builds.
int cCinematicEvent::MakePhysics(void *obj)
{
    if (obj == 0)
        return 0;
    Quaternion q;
    q.x = 0.0f;
    q.y = 0.0f;
    q.z = 0.0f;
    q.w = 1.0f;
    Vector v = *(Vector *)((char *)obj + 0x58);
    cAtomPhysics *p = (cAtomPhysics *)operator new(0x5c);
    if (p != 0) {
        p->m_owner = (cObject *)obj;
        p->m_collObj = 0;
        p->quat = q;
        p->f50 = 0;
        p->m_restitution = 0;
        p->f58 = 0;
        *(int **)p = &cFadableBase_vt58;   // the vptr @+0x00 (was `p->vt` before cAtomPhysics became polymorphic)
        p->pos = v;
        p->flags = p->flags & 0xfffffffc;
        p->quat.Normalise();
        p->mat = p->quat;
        return (int)p;
    }
    return 0;
}

// cCinematicEvent::MakePath(void *obj)  (OG 0x004807d0, 0x28 bytes; PS2 MakePath__15cCinematicEventFP7cObject) —
// allocate a 0x30-byte cinematic path object, clear its +0x10 field, then Init it with the source object (the Init
// stores obj@+0 and starts the spline build). Returns the object (or 0 on alloc failure; Init is still called on the
// null, matching the OG's unguarded thiscall). MakeGameObj-style factory.
int cCinematicEvent::MakePath(void *obj)
{
    cCinematicSpline *p = (cCinematicSpline *)operator new(0x30);
    cCinematicSpline *result = 0;
    if (p != 0) {
        p->m_flag = 0;
        result = p;
    }
    result->SetSpline((cSpline *)obj);
    return (int)result;
}

// cCinematicEvent::Initialise()  (OG 0x004805d0, 0x120 bytes; PS2 0x2d8920) — prime a cinematic shot before it runs.
// If the duration (@+0x68) is unset (==0), derive it from the owning event list's next event of category 1
// (GetNextEventTime(startTime@+8, 1) - startTime); snapshot it into +0x64. Then, keyed on the shot's mode (@+0x10,
// 1..9 in 3 groups of {static, look-at-object, path}), bind the FROM anchor (@+0x6c): modes 1-3 store it into +0x60;
// 4-6 pull the object's world-transform (@obj+0x54) into +0x24 when the handle is valid (>0xc); 7-9 build a path
// (MakePath) + flag it (+0x74) + set the default target (+0x60). A second switch binds the TO anchor (@+0x70) with a
// physics build for modes 1/7 (also normalising the mode to 2/8), the world-transform pull for 2/5/8, and a path
// build for 3/6/9. Body-confirmed == PS2 Initialise. Two MSVC jump-table switches (idx-grouped + direct).
void cCinematicEvent::Initialise()
{
    if (m_shot.endTime == 0.0f)
        m_shot.endTime = m_list->GetNextEventTime(*(float *)&m_time, 1) - *(float *)&m_time;
    *(int *)&m_shot.length = *(int *)&m_shot.endTime;

    switch (m_shot.type) {
    case 1: case 2: case 3:
        m_shot.camera = (cCinematicCamera *)m_objectRef;
        break;
    case 4: case 5: case 6:
        if ((unsigned)m_objectRef > 0xc)
            m_shot.object = m_objectRef->m_physics;
        break;
    case 7: case 8: case 9:
        m_shot.cameraSpline = (cCinematicSpline *)MakePath(m_objectRef);
        m_ownsCameraSpline = 1;
        m_shot.camera = (cCinematicCamera *)g_dat_5435c4;
        break;
    }

    switch (m_shot.type) {
    case 1:
        m_shot.type = 2;
        m_shot.target = (cAtomPhysics *)MakePhysics(m_targetRef);
        m_ownsTarget = 1;
        break;
    case 7:
        m_shot.type = 8;
        m_shot.target = (cAtomPhysics *)MakePhysics(m_targetRef);
        m_ownsTarget = 1;
        break;
    case 2: case 5: case 8:
        if ((unsigned)m_targetRef > 0xc)
            m_shot.target = m_targetRef->m_physics;
        break;
    case 3: case 6: case 9:
        m_shot.targetSpline = (cCinematicSpline *)MakePath(m_targetRef);
        m_ownsTarget = 1;
        break;
    }
}

// cCinematicEvent::Shutdown()  (OG 0x00480800, 0x54 bytes; PS2 0x2d8be0) — release the event's owned resources:
// if the flag @+0x78 is set, delete the two buffers @+0x5c (POD, operator delete) and @+0x44 (polymorphic child,
// scalar-deleting-dtor slot 0x12); and if the flag @+0x74 is set, delete the buffer @+0x58. Body-confirmed
// == PS2 Shutdown (0x2d8be0), which shows the same triple guard (ptr, own-flag, ptr).
// LEVER: the third test is `delete`'s OWN null-check. VC6 folds it into the caller's `if (ptr)` unless
// (a) the deleted type has a user-declared dtor (cCinematicBuffer) or is polymorphic, AND (b) the guard's
// expression type differs from the deleted pointer type (guard reads the slot as `int`).
void cCinematicEvent::Shutdown()
{
    if (m_shot.targetSpline != 0 && m_ownsTarget != 0)
        delete (cCinematicBuffer *)m_shot.targetSpline;
    if (m_shot.target != 0 && m_ownsTarget != 0)
        delete m_shot.target;               // cAtomPhysics virtual dtor, slot 18 (+0x48)
    if (m_shot.cameraSpline != 0 && m_ownsCameraSpline != 0)
        delete (cCinematicBuffer *)m_shot.cameraSpline;
}

// cCinematicEvent::Stretch(float)  (OG 0x00480860, 0x17 = 23 bytes, terminator `c2 04 00` at 0x00480874
// then nine 0x90 -- SIZE VERIFIED AT THE TERMINATOR, and it matches the tick-57 PE enumerator's proposal).
//
// ORACLE-NAMED FROM THE ADDRESS-LESS SYMBOL LIST: LR2.MAP's Scripted Events.cpp carries
// `Stretch__15cCinematicEventFf` -- cCinematicEvent::Stretch(float) -- as a symbol with NO .text row,
// i.e. a function the PS2 build INLINED, which is exactly why the PC has a standalone body the oracle's
// address table does not cover. It is listed immediately beside Shutdown, and Shutdown is the PC row
// directly before this address (0x00480800). The `Ff` suffix pins the single float parameter, which the
// `ret 4` frame and the `fld [esp+4]` confirm.
//
// ⚠ THE NAME `Stretch(float)` EXISTS TWICE IN THIS COMPILAND: cExpressionEvent::Stretch(float) is a
// DIFFERENT function and does have a .text row (PS2 0x002d8fa0). This one is cCinematicEvent's, fixed by
// position: it is bracketed by cCinematicEvent::Shutdown (0x00480800) and cTextBoxEvent::cTextBoxEvent
// (0x00480880), both DONE rows of this TU, with nothing rowed in between.
//
// Scale the shot's two float fields at +0x64 and +0x68 by the factor. TERM ORDER READ OFF THE OPERANDS:
// the OG does `fld [esp+4]` then `fmul [ecx+64h]`, i.e. the FACTOR is loaded first, so the source is
// `s * field` and not `field * s`.
//
// x87 TRIAGE PASSED: every FPU operand is a MEMORY address (fld [esp+4] / fmul [ecx+64h] / fstp
// [ecx+64h]); no `fld st(n)`, `fxch` or `fmul st,st(n)`.
//
// The method name is the ORACLE's; the enclosing struct is a TU-LOCAL view because include/ScriptedEvents.h
// has SEVEN includers and may not be added to. No existing view claims this address (checked by grep).
void cCinematicEvent::Stretch(float s)
{
    m_shot.length = s * m_shot.length;
    m_shot.endTime = s * m_shot.endTime;
}

// cCinematicEvent::Execute()  (OG 0x00480540, 0x85 bytes; PS2 0x002d8860) — resolve the shot's two actor
// skeletons (indices @+0x6c/+0x70, each < 0xc) into their world-transform pointers (@skel+0x58, stored
// @+0x24/+0x44), then hand the shot record (@this+0x10) to the cinematic director for the current player's
// viewport (player index derived through the owning event-list @+0xc).
void cCinematicEvent::Execute()
{
    cCinematicDirector *dir = cCinematicDirector::Instance();
    int shot = RaceData()->m_players[m_list->m_racer->m_playerSlot].m_viewport;
    // The skeleton is a cGeneralMobile; its +0x58 cMobilePhysics base IS the retail cAtomPhysics (retail
    // cMobilePhysics : cAtomPhysics, not modelled as a base here), so the null-checked upcast is the OG's `skel ? skel+0x58 : 0`.
    if ((unsigned int)m_objectRef < 0xc)
        m_shot.object = (cAtomPhysics *)(cMobilePhysics *)(cGeneralMobile *)m_list->GetActorSkeleton((int)m_objectRef);
    if ((unsigned int)m_targetRef < 0xc)
        m_shot.target = (cAtomPhysics *)(cMobilePhysics *)(cGeneralMobile *)m_list->GetActorSkeleton((int)m_targetRef);
    dir->SetViewportShot(shot, &m_shot);
}

// cMobileMotionEvent::Stretch(float)  (OG 0x00480db0, 0xd; PS2 Stretch__18cMobileMotionEventFf
// 0x002d9330) -- divide the stored motion duration at +0x20 by the supplied factor, in place.
//
// FOUR INSTRUCTIONS, no calls, no branches: fld [ecx+32] / fdiv [esp+4] / fstp [ecx+32] / ret 4.
// The operand order is the OG's: the MEMBER is the dividend and the argument the divisor, so this is
// `member /= f`, not `member = f / member`.
//
// THE BLOCK ON THIS ROW WAS GOVERNANCE, NOT EVIDENCE, and its own note said so. It needed one additive
// declaration on cMobileMotionEvent. That declaration is NON-VIRTUAL, so the class layout cannot change.
// The row estimated "SEVEN includers"; the MEASURED transitive closure of ScriptedEvents.h is THREE TUs
// in three dirs (src/events2, src/bonusgame, src/cinematicdirector), all re-gated.
void cMobileMotionEvent::Stretch(float f)
{
    m_duration /= f;
}

// cSpinnerEvent::Execute()  (OG 0x00480d30, 0x10; PS2 Execute__13cSpinnerEventFv) -- push the stored
// spin value at +0x14 into the target spinner's +0x64, then hand off to the spinner to rebuild its
// rotation quaternion from it.
//
// FIVE INSTRUCTIONS: mov eax,ecx / mov ecx,[eax+0x10] / fld [eax+0x14] / fstp [ecx+0x64] / jmp. The
// last one is a TAIL JUMP, not a call: the callee is void, thiscall, takes no argument, and `ecx`
// already holds the target -- so VC6 drops the frame and jumps. Nothing follows it, and the next
// rowed function (cMobileMotionEvent's ctor) starts at 0x00480d40, so the extent is 0x10 with no
// padding. The +0x10 / +0x14 pair is exactly what this class's own ctor stores (init.f8 / init.fc).
//
// THE TAIL-CALL TARGET IS NAMED BY THE ORACLE, NOT BY ME. The row left 0x004d7460 unrowed and told
// future ticks to hang a receiver method off cEventTarget, which would have been an invention. But
// LR2.MAP's call tree lists CalculateRotationQuat__8cSpinnerFv (cSpinner.cpp) as the sole child of
// Execute__13cSpinnerEventFv, in the same shape it uses for cSmokeEvent::Execute -> MakeSmokeCloud,
// and the addressed table has cSpinner::CalculateRotationQuat() at PS2 0x002FE680 with no PC row
// claiming it. The receiver is cSpinner, and include/Spinner.h already declares that class -- so the
// method is EXTENDED onto the canonical struct rather than shadowed by a TU-local view.
void cSpinnerEvent::Execute()
{
    cSpinner *t = m_spinner;
    // NAMED FLOAT LOCAL, and it is load-bearing: written as a single-expression copy
    // (*(float *)(t + 0x64) = *(float *)(this + 0x14)) VC6 does the whole thing in the integer unit,
    // mov eax,[eax+20] / mov [ecx+100],eax, and the match drops to 60%. Binding the value to a float
    // local first forces the FPU pair the OG uses, fld [eax+20] / fstp [ecx+100]. Same lever as the
    // t187 finding, applied in the opposite direction -- there a local was needed to stop an x87
    // reload, here to stop an integer bit-copy.
    float v = m_value;
    t->m_spinValue = v;
    t->CalculateRotationQuat();
}

// cRenderSleepEvent::Execute()  (OG 0x00480ed0, 0x67 bytes, ends `c3` at 0x00480f36 then nine `90`;
// PS2 Scripted Events.cpp 0x002D94F0, size 0xac) -- toggle two render flags on the target object.
//
// **ADDRESS TAKEN FROM THE VTABLE, NOT FROM THE GAP.** The event vtables in this TU are a 0x10 stride of
// four slots with Execute at SLOT 0: 0x0053344c holds 0x00480ed0 (this function) and the next base
// 0x0053345c holds 0x00480f70, which is already rowed as cSmokeEvent::Execute -- so the stride and the
// slot are both corroborated by a rowed neighbour.
//
// Target object is this+0x10 and the parameter is this+0x14; the flags word is object+8. BOTH members
// are RE-READ for the second block (0x00480f08 / 0x00480f0b), so they stay direct member reads.
//
// TWO VARIABLE-TARGET BIT ASSIGNMENTS, AND THE ASYMMETRY IS THE DOCUMENTED ONE: the **bit 3** block
// carries the dead `or 0x2000000` follow-up and the **bit 2** block does NOT -- exactly as
// src/brick/LegoBricks.cpp and src/brick/BrickBuilder.cpp already record.
//
// **THE POLARITY IS THE OPPOSITE OF THE NEAREST PRECEDENT -- READ THE OPERAND, DO NOT INHERIT IT.**
// cFoyerManager::SetChallengePositions (t330) computes its wanted bit with `setz` (param == 0); this OG
// emits `setnz` at 0x00480ee3 and 0x00480f1b, so the wanted bit here is (param != 0).
void cRenderSleepEvent::Execute()
{
    unsigned int *f = &m_target->m_objControl;
    unsigned int want = (m_sleep != 0);
    if (((*f >> 3) & 1) != want) {
        *f = (*f & 0xfffffff7) | ((want & 1) << 3);
        if ((*f & 8) == 0)
            *f = *f | 0x2000000;
    }

    unsigned int *g = &m_target->m_objControl;
    unsigned int want2 = (m_sleep != 0);
    if (((*g >> 2) & 1) != want2)
        *g = (*g & 0xfffffffb) | ((want2 & 1) << 2);
}

// ---------------------------------------------------------------------------------------------
// THIS TU'S LOAD-TIME INITIALISER CLUSTER (OG 0x00480370..0x004803e0), MOVED HERE FROM
// src/events/ScriptedEventList.cpp AT t1274.
//
// WHY IT IS HERE AND NOT THERE, measured rather than argued.  Every compiland in this region emits
// the same cluster, in the same order, IMMEDIATELY BEFORE its own functions:
//
//     Script Trigger.cpp        0x0047e7e0 2*PI | 0x0047e800 NoName | 0x0047e820 MF_IntoRunBlend ...
//                               functions from 0x0047eab0
//     Scripted Event List.cpp   0x0047ee40 pi+pi | 0x0047ee60 NoName | 0x0047ee80 MF_IntoRunBlend ...
//                               functions from 0x0047f080 .. 0x00480340
//     THIS TU                   0x00480370 pi+pi | 0x00480390 NoName | 0x004803b0 MF_IntoRunBlend ...
//                               functions from 0x00480400 (cSoundEvent::cSoundEvent, below)
//
// A TU emits exactly ONE pi+pi marker, ONE String24("noname") placeholder and ONE MF_IntoRunBlend.
// Scripted Event List.cpp already has all three at 0x0047ee40/60/80, so this run cannot also be its:
// it is a COMPLETE SECOND CLUSTER, and a marker is a WALL.  The NoName family is one object per
// compiland (65 rowed, 65 distinct compilands) and Scripted Events.cpp had none until this one.
// Corroborated by the AFTER-side rule and by every .text row from 0x00480400 up attesting
// Scripted Events.cpp.  0x0053333c holds pi (0x40490fdb), read from the image.
extern float g_pi53333c;       // 0x0053333c (= 3.14159274f)  a SECOND pi, distinct from g_pi531690
float g_twopi572fa0 = 0.0f;    // 0x00572fa0 (= pi + pi)

// THE TU MARKER (OG 0x00480370, 0xf bytes), reached through the CRT thunk at 0x00480360.
// `FADD ST0,ST0` is `x + x`, NOT `2.0f * x` -- the 29u/29y distinction, and the reason this is
// written as an addition of the same extern twice rather than a multiply.
void InitConst572fa0()
{
    g_twopi572fa0 = g_pi53333c + g_pi53333c;
}

extern float g_one52f2d0;      // 0x0052f2d0 (= 1.0f)  the shared numerator of every reciprocal
float g_half5486a4 = 0.5f;     // 0x005486a4 (= 0.5f)  a THIRD distinct 0.5f, not g_542aec nor g_half52f408
float g_recip572f98 = 0.0f;    // 0x00572f98 (= 1.0f / g_half5486a4)

// MF_IntoRunBlend for THIS compiland (OG 0x004803b0, 0x13 bytes), reached through the CRT thunk at
// 0x004803d0.  The 29u-29y reciprocal shape: the OG divides AT RUNTIME rather than folding, which is
// only possible if both operands are separate named objects.  Scripted Event List.cpp's own
// MF_IntoRunBlend is a DIFFERENT initialiser at 0x0047ee80 writing a DIFFERENT object (0x00572e18)
// from a DIFFERENT 0.5f (0x005486a0, not 0x005486a4) -- the pair is the clearest tell that these are
// two compilands, not one.
void InitConst572f98()
{
    g_recip572f98 = g_one52f2d0 / g_half5486a4;
}

extern float g_pt25_533348;    // 0x00533348 (= 0.25f)  a SECOND distinct 0.25f, not g_pt25_5332dc
float g_recip572f9c = 0.0f;    // 0x00572f9c (= 1.0f / g_pt25_533348)

// OG 0x004803e0, 0x13 bytes, reached through the CRT thunk at 0x004803d0 -- the one that immediately
// PRECEDES it, unlike the previous initialiser's.  Last of this cluster: cSoundEvent::cSoundEvent
// begins at 0x00480400.
void InitConst572f9c()
{
    g_recip572f9c = g_one52f2d0 / g_pt25_533348;
}

#include "String24.h"   // String24::String24(const char*) 0x004a2130 (byte-DONE in src/file/FileSupportGeneric.cpp)

// THIS COMPILAND'S NoName PLACEHOLDER (object at 0x00572fa8) -- one of the 67 per-compiland
// String24("noname") objects, and the one that settles the whole run: Scripted Event List.cpp's is a
// DIFFERENT object at 0x00572f68, initialised at 0x0047ee60.  Its initialiser at 0x00480390 is
// `push "noname"; mov ecx,0x572fa8; call String24::String24(const char*)`, with the string READ FROM
// THE IMAGE at 0x0053df24.  DEFINED WITH ITS INITIALISER rather than hand-writing the scaffolding:
// that makes VC6 emit the dynamic initialiser itself, which claims less than a .cpp-local view would.
String24 g_name572fa8("noname");
