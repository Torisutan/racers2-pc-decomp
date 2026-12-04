#ifndef LR2_SCRIPTEDEVENTS_H
#define LR2_SCRIPTEDEVENTS_H

#include "Maths.h"   // Vector in sInitCinematicEvent

// Scripted Events.cpp — the cScriptedEvent Command-pattern hierarchy (~24 event subclasses each with a
// small ctor(sInit&) + tiny virtual Execute()/Stretch). PS2 oracle: Scripted Events.cpp. PC cluster
// ~0x00480400-0x00481200. Base vtable 0x0053335c. Anchored via the cEventList::Keyword* parse handlers
// (Script Parsing.cpp, DONE): each does operator new(size) then the matching event ctor then
// cEventList::__NewEvent (named AddEvent until t1196).
//
// Ctor layout: +0 vptr, +4 event-type id, then packed copies of the sInit blob (init.f4->+8,
// init.f0->+0xc, then own fields from init.f8..). Each ctor installs the base vtable (0x53335c) then
// its own. We model every event as a non-polymorphic struct and store the vtables by hand (extern
// symbols -> reloc-masked) in OG order. The base store goes through a volatile lvalue so MSVC keeps it
// (a double-vtable ctor otherwise DSE's it). Three schedules, keyed on own-field count:
//   0 own : base vptr DSE'd -> single (final) vtable store only.
//   1 own : base vptr, (load field), final vptr, (store field)  -- final vptr lands before the store.
//   2 own : base vptr, store f0, store f1, final vptr.

#define F(o) (*(int *)((char *)this + (o)))
#define VPTR_BASE  (*(int volatile *)((char *)this) = (int)&vt_cScriptedEvent)
#define VPTR(sym)  (F(0) = (int)&(sym))

struct sInitScriptedEvent { int f0, f4, f8, fc, f10, f14, f18, f1c, f20, f24, f28; };

// sInitActorLinkEvent -- LR2.MAP names cActorLinkEvent's init record distinctly from sInitScriptedEvent,
// exactly as it does for sInitCinematicEvent below. Same TU ("Scripted Events.cpp") for both, so the
// owner field does NOT separate them here; what does is how the bodies read their argument:
//
//   sInitScriptedEvent&  -> cYesNoEvent / cCameraShakeEvent / cSparkyMenuEvent ctors (56B on PS2, 0x1e on
//                           PC): each reads EXACTLY TWO fields, +0x00 and +0x04, and nothing further.
//   sInitActorLinkEvent& -> cActorLinkEvent ctor (96B on PS2, 0x4d on PC): reads SEVEN fields, +0x00,
//                           +0x04, +0x08, +0x0c, +0x10, +0x14, +0x18.
//
// The oracle's type split lines up with the observed field extent, which corroborates that the split is
// real rather than a demangler quirk. It is NOT proof of the layout: the fields below are only the ones
// the single reader touches, and the struct's true extent past +0x18 is UNATTESTED (no
// sInitActorLinkEvent::sInitActorLinkEvent symbol exists in the map, unlike sInitCinematicEvent's).
// Safe as written because nothing in the tree constructs or aggregate-initialises one -- it is only ever
// taken by reference. TODO: size/extent if a constructor or an allocation site ever turns up.
struct sInitActorLinkEvent { int f0, f4, f8, fc, f10, f14, f18; };

struct sBlk6 { int a[6]; };   // 24-byte struct-copy -> REP MOVSD

struct sBlk3 { int a[3]; };   // 12-byte struct-copy -> three inline mov pairs (NOT rep movsd)

// sInitCinematicEvent — LR2.MAP names cCinematicEvent's init record distinctly from sInitScriptedEvent,
// and it is genuinely larger (out to +0x48). The first three fields line up with every other event's.
struct sInitCinematicEvent {
    int f0, f4, f8, fc, f10, f14, f18, f1c, f20;
    sBlk3 f24, f30;
    Vector targetOffset;              // +0x3c  copied into sCinematicShot
    int f48;
    // 0x00480440 -- LR2.MAP attests `sInitCinematicEvent::sInitCinematicEvent()` in Scripted Events.cpp,
    // bracketed one-to-one between cSoundEvent::Execute and cCinematicEvent::cCinematicEvent. It leaves
    // f0/f4/f10/f20 UNTOUCHED, which is why they are not assigned in the body. Size-neutral (no virtuals);
    // nothing in the tree aggregate-initialises this struct -- it is only ever taken by reference -- so
    // suppressing the implicit default ctor cannot break an existing initialiser.
    sInitCinematicEvent();                        // 0x00480440
};

// The 23-dword (92-byte) constant blob at 0x0056fa28 that cCinematicEvent's ctor REP MOVSDs into this+0x10.
// [inferred: the default-initialised state of the embedded shot record; only the copy is observed.]
struct sCineBlk23 { int a[23]; };
// NAME ATTESTED 2026-07-31 (was the repo-local `g_cinematicEventDefaults`): the PS2 twin of
// cCinematicDirectorImp::SelectObjectBoundShot renders this object as
// `m_ClearShot__18cCinematicOperator`, i.e. the STATIC data member cCinematicOperator::m_ClearShot.
// It is the 23-dword cleared-shot template every new shot is initialised from.
struct cCinematicOperatorStatics { static sCineBlk23 m_ClearShot; };   // 0x0056fa28

extern int vt_cScriptedEvent;    // 0x0053335c  base
extern int vt_cTextBoxEvent;     // 0x0053337c  (REP MOVSD, +1 tail field)
extern int vt_cAnimationEvent;   // 0x0053338c  (REP MOVSD, +2 tail fields)
extern int vt_cSoundEvent;       // 0x0053334c  (1 own)
extern int vt_cExpressionEvent;  // 0x0053339c  (3 own)
extern int vt_cCinematicEvent;   // 0x0053336c  (REP MOVSD template + 3 Vector copies)
extern int vt_cActorPositionEvent;// 0x005333ac (2 own)
extern int vt_cActorMotionEvent; // 0x005333bc  (2 own)
extern int vt_cYesNoEvent;       // 0x005333dc  (0 own)
extern int vt_cScreenFadeEvent;  // 0x005333ec  (1 own)
extern int vt_cCameraShakeEvent; // 0x005333fc  (0 own)
extern int vt_cSpinnerEvent;     // 0x0053340c  (2 own)
extern int vt_cMobileMotionEvent;// 0x0053341c  (5 own)
extern int vt_cMobilePositionEvent;// 0x0053342c (2 own)
extern int vt_cJibberEvent;      // 0x0053343c  (1 own)
extern int vt_cRenderSleepEvent; // 0x0053344c  (2 own)
extern int vt_cSmokeEvent;       // 0x0053345c  (1 own)
extern int vt_cSparkyMenuEvent;  // 0x0053346c  (0 own)
extern int vt_cMobileFadeEvent;  // 0x0053347c  (2 own)
extern int vt_cActorLinkEvent;   // 0x005333cc  (5 own)

// Execute() forwards to a sub-object (the parsed target) via a declared-only callee (reloc-masked).
struct cEventTarget {
    // FireYesNo (0x00480060) -> cEventList::EnterYesNoState, FireSound (0x0047fe40) ->
    // cEventList::StartSound, FireMobileFade (0x004a3120) -> cObject::SetFading and
    // FireExpression (0x0047c870) -> cScriptActor::SetNextExpression(int,float) are ATTESTED
    // members of OTHER classes -- their call sites now cast to the real receiver.
    void FireActorMotion(int a);                  // OG 0x0047c900
    void FireActorLink(int a, void *p);           // OG 0x0047c9c0
    void FireMobileMotion(int a, int b, int c, int d, int e); // OG 0x00480140
    void FireScreenFade(int a, int b);            // OG 0x00478dd0
    // 0x0047f620 until 2026-09-03 -- a PHANTOM: that address is mid-body inside cEventList::
    // ProcessStateActive (0x0047f4b0 + 0x178). The true callee is read from the only call site,
    // cSmokeEvent::Execute 0x00480f70: `00480f80: call 00470630`.
    void FireSmoke(void *p);                      // OG 0x00470630
    // FireCameraShake DELETED 2026-10-16 (it was: void FireCameraShake(float,float,int); // OG 0x0047ff90).
    // The invented symbol was wrong on ADDRESS, OWNER and 3rd-param TYPE: the only retail caller,
    // cCameraShakeEvent::Execute 0x00480cd0, emits e8 a7 f2 fe ff at 0x00480ce4 = call 0x0046ff90 =
    // cEffectCameraShaker::StartGlobalShake(float,float,cLegoRacer*) (LR2.MAP:17656), declared in
    // CameraShaker.h. 0x0047ff90 is cEventList::SetSpeed(float) -- a byte-DONE row, ret 4, ONE argument
    // against the THREE this caller pushes. The v1 golden masks the call displacement, which is why the
    // gate never caught it. Call site repointed in src/events2/ScriptedEvents.cpp.
    void FireActorPos1(void *p);                  // OG 0x0047c940
    void FireActorPos2(void *p);                  // OG 0x0047c970
};
// embedded physics sub-object (at owner+0x58); vcalls hit vtable slots 0x20 (v8) / 0x24 (v9).
struct cPhysSub {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual void v5() {} virtual void v6() {} virtual void v7() {}
    virtual void v8(void *p) {}   // vtable+0x20
    virtual void v9(void *p) {}   // vtable+0x24
};
extern void RenderSleepFree(void *p);   // OG 0x004b9830 (__cdecl)

// 0x00554490: was `void *g_npcTextMgr` here, a second symbol on it -- the "jibber sink" IS the NPC-text
// manager, and the jibber flag lands at its +0x6c. Collapsed 2026-07-30.
#include "NPCText.h"   // cNPCTextManager + g_npcTextMgr @0x00554490
#include "EffectsManager.h"   // g_effectsManager @0x0055449c (cEffectsManager*)
#include "Foyer.h"   // cFadeHost / cFader + g_fadeHost @0x005544a0 (fader @+0x58)

// ---- REAL VIRTUAL HIERARCHY since 30.11.2026 (user ruling: hand-written vtable stores are RAW) -----------
// VTABLE READ FROM THE IMAGE: every event table is 4 slots, 0x10 apart -- base 0x0053335c = { _purecall,
// 0x004038d0 `ret`, 0x004038d0 `ret`, 0x00403930 `ret 4` }, cCinematicEvent 0x0053336c = { Execute
// 0x00480540, Initialise 0x004805d0, Shutdown 0x00480800, Stretch 0x00480860 }. The PS2 oracle attests the
// base's own empty cScriptedEvent::Initialise() / Shutdown() / Stretch(float) (8-byte bodies each).
// The base ctor is inlined everywhere (no oracle symbol): its (type, init) signature is ours [inferred].
// The compiler now emits both vptr stores (base, then final) -- PROTOTYPED byte-identical on the 0/1/2/3-own
// field shapes before conversion (scratch proto, 30.11.2026). Members typed float are initialised from the
// int init slot's BITS (`*(float *)&init.fN`): a plain dword copy, which is what the OG does.
struct cEventList;
struct cScriptActor;
struct cSpinner;
struct cSpline;
struct cObject;
struct cGeneralMobile;
struct cScriptedEvent {
    int         m_type;   // +0x04  event-type id
    int         m_time;   // +0x08  init.f4 -- start time (read as float by cCinematicEvent::Initialise)
    cEventList *m_list;   // +0x0c  init.f0 -- the owning event list
    cScriptedEvent(int type, sInitScriptedEvent &init)
        : m_type(type), m_time(init.f4), m_list((cEventList *)init.f0) {}
    virtual void Execute() = 0;          // slot 0
    virtual void Initialise() {}         // slot 1  (0x004038d0 in the base table)
    virtual void Shutdown() {}           // slot 2  (0x004038d0)
    virtual void Stretch(float s) {}     // slot 3  (0x00403930)
};

struct cTextBoxEvent : cScriptedEvent {          // type 0x2
    int   m_npcType;    // +0x10  -1 -> 0x3d in Execute
    sBlk6 m_text;       // +0x14  a String24 by value (24-byte REP MOVSD from init+0xc)
    float m_duration;   // +0x2c
    cTextBoxEvent(sInitScriptedEvent &init);   // 0x00480880
    void Execute();                            // 0x004809b0
};
struct cAnimationEvent : cScriptedEvent {        // type 0x3
    cScriptActor *m_actor;     // +0x10
    sBlk6         m_anim;      // +0x14  animation name (String24 by value)
    float         m_duration;  // +0x2c
    float         m_speed;     // +0x30
    cAnimationEvent(sInitScriptedEvent &init);   // 0x004809e0
    void Execute();                              // 0x00480a30
    void Stretch(float s);                       // 0x00480a50
};
struct cSoundEvent : cScriptedEvent {            // type 0x0
    int m_sound;        // +0x10
    cSoundEvent(sInitScriptedEvent &init);       // 0x00480400
    void Execute();                              // 0x00480430
};
struct cExpressionEvent : cScriptedEvent {       // type 0x4
    cScriptActor *m_actor;       // +0x10
    int           m_expression;  // +0x14
    float         m_blend;       // +0x18  SetNextExpression's float; scaled by Stretch
    cExpressionEvent(sInitScriptedEvent &init);  // 0x00480a70
    void Execute();                              // 0x00480ab0
    void Stretch(float s);                       // 0x00480ad0
};
struct cActorLinkEvent : cScriptedEvent {        // type 0x7
    cScriptActor *m_actor;       // +0x10
    void         *m_mobile;      // +0x14  the cMobilePhysics to link to
    float         m_offset[3];   // +0x18  a Vector by value
    cActorLinkEvent(sInitActorLinkEvent &init);  // 0x00480ba0
    void Execute();                              // 0x00480bf0
};
struct cActorPositionEvent : cScriptedEvent {    // type 0x5
    cScriptActor *m_actor;       // +0x10
    cDirectionalObj *m_marker;   // +0x14  position @+0x58 / orientation @+0x64 (PS2 twin: SetPosition/SetOrientation of them)
    cActorPositionEvent(sInitScriptedEvent &init);   // 0x00480ae0
    void Execute();                                  // 0x00480b20
};
struct cActorMotionEvent : cScriptedEvent {      // type 0x6
    cScriptActor *m_actor;       // +0x10
    cSpline      *m_spline;      // +0x14
    cActorMotionEvent(sInitScriptedEvent &init);     // 0x00480b50
    void Execute();                                  // 0x00480b90
};
struct cYesNoEvent : cScriptedEvent {            // type 0x8
    cYesNoEvent(sInitScriptedEvent &init);           // 0x00480c10
    void Execute();                                  // 0x00480c40
};
struct cScreenFadeEvent : cScriptedEvent {       // type 0x9
    int m_fade;                  // +0x10
    cScreenFadeEvent(sInitScriptedEvent &init);      // 0x00480c50
    void Execute();                                  // 0x00480c80
};
struct cCameraShakeEvent : cScriptedEvent {      // type 0xa
    cCameraShakeEvent(sInitScriptedEvent &init);     // 0x00480ca0
    void Execute();                                  // 0x00480cd0
};
struct cSpinnerEvent : cScriptedEvent {          // type 0xc
    cSpinner *m_spinner;         // +0x10
    float     m_value;           // +0x14  pushed into the spinner's +0x64
    cSpinnerEvent(sInitScriptedEvent &init);         // 0x00480cf0
    void Execute();                                  // 0x00480d30
};
struct cMobileMotionEvent : cScriptedEvent {     // type 0xe
    int             m_linker;    // +0x10
    cGeneralMobile *m_mobile;    // +0x14
    cSpline        *m_spline;    // +0x18
    int             m_mode;      // +0x1c
    float           m_duration;  // +0x20  divided by Stretch
    cMobileMotionEvent(sInitScriptedEvent &init);    // 0x00480d40
    void Execute();                                  // 0x00480d90
    void Stretch(float f);                           // 0x00480db0
};
struct cMobilePositionEvent : cScriptedEvent {   // type 0xd
    cGeneralMobile  *m_target;   // +0x10  its cMobilePhysics (+0x58) slots 8/9 take the source's pose
    cDirectionalObj *m_source;   // +0x14
    cMobilePositionEvent(sInitScriptedEvent &init);  // 0x00480dc0
    void Execute();                                  // 0x00480e00
};
struct cJibberEvent : cScriptedEvent {           // type 0x11
    int m_jibber;                // +0x10
    cJibberEvent(sInitScriptedEvent &init);          // 0x00480e50
    void Execute();                                  // 0x00480e80
};
struct cRenderSleepEvent : cScriptedEvent {      // type 0x12
    cObject *m_target;           // +0x10  its flag word (+0x08) gets bits 2/3
    int      m_sleep;            // +0x14
    cRenderSleepEvent(sInitScriptedEvent &init);     // 0x00480e90
    void Execute();                                  // 0x00480ed0
};
struct cSmokeEvent : cScriptedEvent {            // type 0xb
    cPositionalObj *m_target;    // +0x10  smoke fires at its +0x58 position
    cSmokeEvent(sInitScriptedEvent &init);           // 0x00480f40
    void Execute();                                  // 0x00480f70
};
struct cSparkyMenuEvent : cScriptedEvent {       // type 0x13
    cSparkyMenuEvent(sInitScriptedEvent &init);      // 0x00480f90
    void Execute();                                  // 0x00480fc0
};
struct cMobileFadeEvent : cScriptedEvent {       // type 0xf
    cObject *m_target;           // +0x10
    int      m_fade;             // +0x14
    cMobileFadeEvent(sInitScriptedEvent &init);      // 0x00480fd0
    void Execute();                                  // 0x00481010
};

// cCinematicEvent — owns two allocated buffers (@+0x5c / +0x58, guarded by own-flags @+0x78 / +0x74) plus a
// polymorphic child (@+0x44) deleted via its scalar-deleting-dtor at vtable slot 0x12 (byte 0x48). Shutdown
// `delete`s all three (the delete idiom reproduces the OG's doubled null-guards). PS2: Scripted Events.cpp.
#include "CinematicOperator.h"   // sCinematicShot (0x5c) -- the record cCinematicEvent carries at +0x10
// LAYOUT 03.12.2026 (ScriptedEvents.cpp raw cleanup). Type 0x1, vtable 0x0053336c (ctor stores the base then
// this one). +0x10..+0x6b is an sCinematicShot: the ctor seeds it from cCinematicOperator::m_ClearShot
// (23 dwords) and Execute hands &m_shot to cCinematicDirector::SetViewportShot. Names [inferred].
struct cCinematicEvent : cScriptedEvent {
    sCinematicShot m_shot;          // +0x10
    // +0x6c / +0x70: the shot's object / target reference. Below 0xc it is an actor slot of the owning
    // event list (Execute resolves GetActorSkeleton(slot) + 0x58); otherwise a cObject pointer.
    cObject *m_objectRef;           // +0x6c
    cObject *m_targetRef;           // +0x70
    int      m_ownsCameraSpline;    // +0x74  m_shot.cameraSpline made by MakePath (Shutdown deletes it)
    int      m_ownsTarget;          // +0x78  m_shot.target / targetSpline made here (Shutdown deletes them)
    cCinematicEvent(sInitCinematicEvent &init);   // 0x00480480 (PS2 0x002d8680)
    void Initialise();              // 0x004805d0 (PS2 0x2d8920)  slot 1
    void Shutdown();                // 0x00480800 (PS2 0x2d8be0)  slot 2
    void Execute();                 // 0x00480540 (PS2 0x2d8860)  slot 0
    void Stretch(float s);          // 0x00480860 (PS2 Stretch__15cCinematicEventFf, inlined there) slot 3
    int  MakePath(void *obj);       // 0x004807d0 (PS2 MakePath__15cCinematicEventFP7cObject) [declared-only]
    int  MakePhysics(void *obj);    // 0x004806f0 (PS2 MakePhysics__15cCinematicEventFP7cObject) [declared-only]
};
typedef char _chk_cCinematicEvent_shot[((unsigned)&((cCinematicEvent *)0)->m_shot == 0x10) ? 1 : -1];
typedef char _chk_cCinematicEvent_owns[((unsigned)&((cCinematicEvent *)0)->m_ownsTarget == 0x78) ? 1 : -1];
extern int g_dat_5435c4;           // 0x005435c4 [inferred: default target stored into f60 for path-mode shots]

// Owned plain buffer deleted by cCinematicEvent::Shutdown [inferred type — only its deletion is observed].
// A user-declared (empty) dtor is what makes VC6 keep `delete`'s own null-check instead of folding it into
// the caller's `if (ptr)` guard, which is what the OG does.
struct cCinematicBuffer { ~cCinematicBuffer() {} };

struct cCinematicChild {   // scalar-deleting-dtor at vtable slot 0x12 (byte 0x48); 18 pad virtuals then it [inferred]
    virtual void p00(); virtual void p01(); virtual void p02(); virtual void p03(); virtual void p04();
    virtual void p05(); virtual void p06(); virtual void p07(); virtual void p08(); virtual void p09();
    virtual void p10(); virtual void p11(); virtual void p12(); virtual void p13(); virtual void p14();
    virtual void p15(); virtual void p16(); virtual void p17();
    virtual ~cCinematicChild();          // slot 0x12 (byte 0x48) -> scalar-deleting-dtor
};

#endif // LR2_SCRIPTEDEVENTS_H
