// Script Actor.cpp — cScriptActor. PS2 twin Script Actor.cpp / cScriptActor. Backend base.

#include "ScriptActor.h"
#include "ActorFactory.h"   // cActorFactory::Instance / DeleteActor (cross-TU callees)
#include "Bodyparts.h"      // cBodypartManager::CacheFace
#include "AnimHandler.h"    // sAnimSlot (cAnimPlayer::m_entry -> length)
#include "AnimMaster.h"     // cAnimMaster::InitAnimIntoSlot / SetManual* / SetAnimBlend
#include "Skeleton.h"       // cSkeleton::HeadOverride
#include "SplineSkeleton.h"   // cSplineSkeleton::StopMotion 0x004d65a0 (attested)

// Global bodypart-manager singleton pointer (PS2 twin caches iRam0043268c into the CacheFace `this`; PC reads
// it directly as the guard + the CacheFace receiver). Typed from the confirmed CacheFace call.
#include "Bodyparts.h"   // cBodypartManager + gBodypartMgr @0x00554494

// Placeholder-virtual view of the actor's skeleton/model sub-object torn down at (this + 0x7c): slot 0 =
// scalar-deleting dtor, slot 7 (+0x1c) = ShutDownObject. [inferred shape] (same idiom as cFoyerSubObj).
struct cScriptActorSubObj {
    virtual void ScalarDtor(int flag);   // slot 0
    virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void v4() {} virtual void v5() {} virtual void v6() {}
    virtual void ShutDownObject();       // slot 7 (+0x1c)
    void StopMotion();                   // 0x004d65a0 non-virtual (direct-called) -- clears anim slot bit0 + sets +0x9c bit5
};


// ---------------------------------------------------------------------------
// TU-local views needed by cScriptActor::Initialise. Every OFFSET below is cited to the body of OG
// 0x0047c090 or to cSplineSkeleton ctor 0x004d62b0; the field NAMES are not attested anywhere in the
// oracle (LR2.MAP names the type sInitSplineSkeleton and nothing more), so they stay descriptive -- TODO.
// ---------------------------------------------------------------------------

// The one-dword cObjectControl view -- the same view src/brick/LegoBrickUtils.cpp:60 uses. The OG frame
// proves the footprint: its temp sits at esp+0 and the 0x74-byte blob starts at esp+4 (0x0047c0d4).
struct cObjectControl {
    unsigned int word;                                        // +0x00 the packed state dword
    cObjectControl(int p1, int p2, int p3, int p4, unsigned char p5,
                   int p6, unsigned char p7, int p8, int p9, int p10);   // 0x00404150 (`ret 0x28`)
};

// sInitSplineSkeleton -- the init blob cSplineSkeleton ctor 0x004d62b0 consumes BY POINTER (PS2
// __ct__15cSplineSkeletonFP19sInitSplineSkeleton). Size 0x74: it is the esp+4 slot of OG 0x0047c090 and
// the frame (4 + 0x74 + 0x18 + 0x18) resolves to exactly the 0xa8 the prologue reserves. The four 24-byte
// fields ARE String24 members, NOT raw buffers -- the OG writes them two different ways and both are
// visible in 0x0047c090: +0x04/+0x1C are 6-dword copies (rep movsd at 0x0047c0f8 / 0x0047c108 = the
// implicit copy-ctor of String24) while +0x34/+0x4C get a String24(const char*) CTOR CALL on the member
// (0x0047c106 / 0x0047c114, ECX = blob+0x34 / blob+0x4C). The OG also emits no default-ctor call for the
// blob at all, so the whole thing is one mem-initialiser list; and because the OG runs the two copies
// BEFORE those two ctor calls, which in turn run BEFORE the three int stores, the members must be
// declared in exactly this order and the ints must be assigned in the ctor BODY.
// TODO: LR2.MAP attests the type name and nothing else; every field name here is descriptive.
struct sInitSplineSkeleton {
    unsigned int ctl;         // +0x00 packed cObjectControl dword (cSplineSkeleton ctor never reads it)
    String24     name04;      // +0x04
    String24     name1C;      // +0x1C
    String24     name34;      // +0x34
    String24     name4C;      // +0x4C
    int          unk64;       // +0x64 -> object+0xAC (ctor reads it at 0x004d6302)
    int          unk68;       // +0x68 -> object+0xB0
    int          unk6C;       // +0x6C -> object+0xB4
    int          unk70;       // +0x70 -> object+0xB8. NOT written here: the OG reads stack residue, and
                              //       both platforms zero exactly three dwords (PS2 0x002ea468/6c/78)

    // The initialiser order below IS the OG instruction order (declared order wins over the written
    // order); the three int assignments belong to the body because the OG emits them after the ctor calls.
    sInitSplineSkeleton(const cObjectControl &c, const String24 &nameA, const String24 &nameB)
        : ctl(c.word), name04(nameA), name1C(nameB), name34(""), name4C("")
    {
        unk64 = 0;
        unk68 = 0;
        unk6C = 0;
    }
};

// [inferred] TU-local view -- no oracle symbol. The OG frame of 0x0047c090 tiles its locals
// [cObjectControl @L+0x00][sInitSplineSkeleton @L+0x04][String24 @L+0x78][String24 @L+0x90], and MSVC
// only produces that tiling when the control object and the blob are MEMBERS of one local declared in
// that order (member order controls slot order). The cSplineSkeleton ctor argument is then the address of
// the second member (lea ecx,[esp+0x14] = L+0x04 = &block.init), which is exactly what the OG pushes.
struct sScriptActorInitBlock {
    cObjectControl        control;    // +0x00 -- the cObjectControl ctor gets ECX = L+0x00
    sInitSplineSkeleton   init;       // +0x04 -- passed BY POINTER to 0x004d62b0

    // Args are evaluated right-to-left, so the "" temporary (last arg) is built FIRST at L+0x78 and
    // "NoName" second at L+0x90 -- the OG order. Member-init order then gives the OG body order:
    // control ctor, ctl store, name04 copy, name1C copy, name34/name4C ctor calls, three int stores.
    sScriptActorInitBlock(const String24 &nameA, const String24 &nameB)
        : control(1, 1, 0, 0, 0, 0, 0, 0, 0, 0), init(control, nameA, nameB) {}
};

// Sized + placeholder-virtual view of cSplineSkeleton, needed so the new-expression below emits the OG
// shape: operator new(0xc0) (pushed at 0x0047c119) with the MSVC test/jz null path, then the virtual
// InitialiseObject as `call [vptr+0x10]` (slot 4 read off the vtable at 0x00536a54 = 0x004d6350).
struct cSplineSkeletonNew {
    char _pad[0xc0 - 4];                                     // +0x04..+0xBF (the vptr occupies +0x00)
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void InitialiseObject();                          // slot 4 (+0x10) == 0x004d6350
    cSplineSkeletonNew(sInitSplineSkeleton *init);            // 0x004d62b0 [declared-only; eObjType-7 ctor]
};

// The two flag dwords Initialise pokes on the new object. +0x08 takes an UNGUARDED `or 0x400000`
// (0x0047c164) and a GUARDED single-bit set of bit 2 (0x0047c17e -- `and ecx,4 / cmp cl,4 / jz`, MSVC
// canonical 1-bit bitfield store); +0x9C takes an unguarded `and ~2` (0x0047c16f). Two views because the
// same dword is written both as a plain int and as a bitfield.
struct cSplineSkeletonState {
    void         *vptr;         // +0x00
    char          pad04[4];
    unsigned int  word08;       // +0x08
    char          pad0C[0x9C - 0x0C];
    unsigned int  word9C;       // +0x9C
};
struct cSplineSkeletonBits {
    void         *vptr;         // +0x00
    char          pad04[4];
    unsigned int  low2 : 2;     // +0x08 bits 0..1
    unsigned int  bit2 : 1;     // +0x08 bit 2 -- the guarded write
    unsigned int  rest : 29;
    char          pad0C[0x9C - 0x0C];
    unsigned int  word9C;       // +0x9C
};

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)

// cScriptActor::Initialise()  (OG 0x0047c090, 0x152 bytes; PS2 0x2ea390) -- build the spline-skeleton init
// blob (packed control word 0x0000000A, the names "NoName" / "" / "" / "", three zero ints and one
// deliberately untouched dword), news the cSplineSkeleton with it, publishes it at @+0x7c and virtual-calls
// InitialiseObject; sets the object flags; asks cActorFactory::Instance() for the model named by @+4 and
// stores it at @+0; and if @+0x24 says face textures are required, caches the face record
// (model+0x39c -> +0x84) eight times through gBodypartMgr. Body-confirmed vs the twin statement for
// statement (see docs/evidence/scriptactor/evidence-0047c090-Initialise.md).
void cScriptActor::Initialise()
{
    sScriptActorInitBlock block("NoName", "");   // 0x0053e178 / 0x00553888; control packs to 0x0000000A

    cSplineSkeletonNew *skel = new cSplineSkeletonNew(&block.init);
    *(void **)((char *)this + 0x7c) = skel;
    skel->InitialiseObject();

    cSplineSkeletonState *st = (cSplineSkeletonState *)skel;
    st->word08 |= 0x400000;
    st->word9C &= ~2;
    ((cSplineSkeletonBits *)skel)->bit2 = 1;

    int actor = *(int *)((char *)this + 4);
    if (actor != 0)
        *(cSkeleton **)this = cActorFactory::Instance()->NewActor(actor);

    if (*(int *)((char *)this + 0x24) != 0) {
        int face = *(int *)(*(char **)this + 0x39c);
        *(int *)((char *)this + 8) = face;
        cBodypartManager *mgr = gBodypartMgr;
        int rec = *(int *)(face + 0x84);
        for (int i = 0; i < 8; i++)
            mgr->CacheFace(rec, i, 1);
    }
}

// cScriptActor::Shutdown()  (OG 0x0047c1f0, 0x66 bytes; PS2 0x2ea590) -- tear the actor down: if it owns a
// face (this+0x24) and the bodypart manager exists, re-cache all 8 face expressions (7..0) back into the
// pool; if it holds a factory actor (this+4), delete it through cActorFactory::Instance()->DeleteActor;
// then shut down + delete the skeleton/model sub-object (this+0x7c). Body-confirmed == PS2 Shutdown.
// FLOOR (REIMPLEMENTED, no golden): 95.5% skeleton, 100% control-flow, behaviorally exact. Sole residual is a
// 1-insn scheduler transposition -- the OG loads+tests the mgr global (ebx) BEFORE completing the face load
// (ebp), sinking the face load into the test->jz shadow; MSVC (all 5 backends) emits the full base->face
// dependency chain first, then the mgr load. Invariant across every source shape tried (nested-if / flattened
// && / face-inside / direct-global / mgr-cached-early). Same class as the cInputFormat-ctor test-hoist floor.
void cScriptActor::Shutdown()
{
    if (*(int *)((char *)this + 0x24) != 0) {
        cBodypartManager *mgr = gBodypartMgr;
        int face = *(int *)(*(int *)((char *)this + 8) + 0x84);
        if (mgr != 0) {
            int i = 7;
            do {
                mgr->CacheFace(face, i, 0);
                i = i - 1;
            } while (i >= 0);
        }
    }

    int actor = *(int *)((char *)this + 4);
    if (actor != 0)
        cActorFactory::Instance()->DeleteActor(actor);

    (*(cScriptActorSubObj **)((char *)this + 0x7c))->ShutDownObject();
    cScriptActorSubObj *o = *(cScriptActorSubObj **)((char *)this + 0x7c);
    if (o != 0)
        o->ScalarDtor(1);
    *(void **)((char *)this + 0x7c) = 0;
}

// cScriptActor::StartScript()  (OG 0x0047c280, 0xee bytes; PS2 0x2ea680) -- begin the actor's script: for a
// podium mode (this+4 == 7 or 8) set up the podium actor; reset the anim/blend state (+0x48/+0x54/+0x4c=0,
// +0x68=10); grab the skeleton's cAnimMaster (skeleton@this+0 -> +0x1e4), mark it active (+0x84=1), load anim
// slot 0 then slot 1 (caching each element's paramC into +0x60/+0x64 and 1.0f into +0x58/+0x5c), snapshot the
// slot-0 duration into +0x50, prime the two manual-blend channels + clear the head-override; finally clear
// the flag bit 4 at (this+0x7c)+8. Body-confirmed == PS2 StartScript.
void cScriptActor::StartScript()
{
    if (m_actorType == 7 || m_actorType == 8)
        SetupPodiumActor();

    m_anim48 = 0;
    m_anim54 = 0;
    m_anim4c = 0;
    m_expression = 10;

    cAnimMaster *am = m_skeleton->m_animMaster;
    am->m_mode = 1;

    am->InitAnimIntoSlot(m_animName, 0);
    float d0 = *(float *)&am->Elem(0)->m_paramC;
    m_manualSpeed0 = d0;
    m_animSpeed0 = 1.0f;
    am->InitAnimIntoSlot(m_animName, 1);
    float d1 = *(float *)&am->Elem(1)->m_paramC;
    m_manualSpeed1 = d1;
    m_animSpeed1 = 1.0f;
    float d2 = am->Elem(0)->m_entry->length;
    m_anim50 = d2;

    am->SetManualParameters(0, 0x3f800000, 0, 0);
    am->SetManualParameters(1, 0x3f800000, 0x3f800000, 0);
    am->SetManualBlend(0.0f);
    am->SetAnimBlend(0, 2);
    am->SetAnimBlend(0, 3);
    m_skeleton->HeadOverride(0);

    m_linked = 0;
    unsigned int *pflags = &((cSplineSkeletonState *)m_splineSkeleton)->word08;
    if ((*pflags & 4) != 0)
        *pflags = *pflags & 0xfffffffb;
}

// cScriptActor::EndScript()  (OG 0x0047c370, 0x5d bytes; PS2 0x2ea7f0) -- end the actor's script: the mirror of
// StartScript's tail. Stop the current motion; grab the skeleton's cAnimMaster (skeleton@this+0 -> +0x1e4); re-load
// anim slots 0 and 1 from the actor's name buffer (@this+0xc); restore the two manual-blend channel speeds from the
// cached slot durations (@+0x60/+0x64); finally SET the flag bit 4 at (this+0x7c)+8 (StartScript clears it, EndScript
// sets it). f60/f64 pass as raw dwords (the OG uses integer MOV, same as SetManualSpeed's int-store). Body-confirmed
// == PS2 EndScript.
// cScriptActor::LinkToMobile(const cMobilePhysics *, const Vector &)  (OG 0x0047c9c0, 0x38 bytes; PS2
// `LinkToMobile__12cScriptActorFPC14cMobilePhysicsRC6Vector` 0x2eb1b0, 44B) -- attach this actor to a
// moving object: remember the mobile @+0x84 and the follow offset @+0x88, raise the linked flag @+0x80,
// then stop any spline motion.
//
// ANCHOR: the 0xc8 hole after StopMotion holds EXACTLY THREE occupants (0x0047c940 / 0x0047c970 /
// 0x0047c9c0), and PS2 Script Actor.cpp defines exactly three functions there in the same order --
// SetPosition(const Vector&) 0x2eb100, SetOrientation(const Quaternion&) 0x2eb150, LinkToMobile 0x2eb1b0.
// **THE SIGNATURE PICKS THIS ONE OUT: it is the only one of the three with TWO arguments (`ret 8`); the
// other two are `ret 4`.** Its single call is StopMotion 0x0047c930, already rowed in this file.
//
// EXTENT: 6 bytes of 0x90 leading filler (SetOrientation ends 0x0047c9ba); ends `c2 08 00` at +0x35.
//
// SHAPE: `mov eax,[esp+4]` reads the FIRST argument BEFORE `push esi`, so the second argument is then at
// [esp+0xc], not [esp+8]. The offset is a whole-Vector copy (three dword moves through esi/eax), and the
// `+0x80 = 1` store is SCHEDULED INTO THE MIDDLE of that copy -- source order is mob, offset, flag, call.
void cScriptActor::LinkToMobile(const cMobilePhysics *mob, const Vector &offset)
{
    m_linkMobile = mob;
    *(Vector *)m_linkOffset = offset;
    m_linked = 1;
    StopMotion();
}

// [inferred] TU-LOCAL CAST-ONLY VIEW of the EMBEDDED sub-object at skeleton+0x58. It is embedded, not
// pointed to: the OG does `lea ecx,[esi+0x58]` for the receiver while reading the vtable from
// `[esi+0x58]` itself, so that word is the sub-object's own vptr. Only slot 8 (+0x20) is reached.
struct sActorPosTarget {
    virtual void v0(); virtual void v1(); virtual void v2(); virtual void v3();
    virtual void v4(); virtual void v5(); virtual void v6(); virtual void v7();
    virtual void Slot8(const Vector &pos);          // slot 8 -> vtbl+0x20
    virtual void Slot9(const Quaternion &ori);      // slot 9 -> vtbl+0x24  (added 42c)
};

// cScriptActor::SetPosition(const Vector&)  (OG 0x0047c940, 0x26, `ret 4`; PS2 0x2eb100, 80 bytes)
//
// Drop the link latch, stop any spline motion, then hand the position to the skeleton's embedded
// sub-object at +0x58.
//
// **THIS ADDRESS'S CLASS WAS THE OPEN QUESTION FROM TICK 31y, AND THE ORACLE SETTLES IT.**
// include/ScriptedEvents.h declares it as `cEventTarget::FireActorPos1(void *)`. But **cEventTarget has
// ZERO symbols anywhere in LR2.MAP** -- it is a cast-view name this tree invented for the events
// dispatch -- whereas the oracle owns Script Actor.cpp entirely with cScriptActor (16 symbols and no
// other class) and lists SetPosition immediately after StopMotion, exactly as the PC lays them out. The
// bytes already said so in 31y: `this` flows UNCHANGED in ecx into 0x0047c930, which this file has
// byte-matched as cScriptActor::StopMotion.
//
// ORDER IS PINNED BY THE BYTES: the +0x80 clear comes FIRST, before any call -- it is not folded in
// afterwards. `mov esi,[esi]` re-reads `*this` AFTER the StopMotion call because the call clobbers it,
// which is why the skeleton is spelled out again rather than hoisted into a local.
void cScriptActor::SetPosition(const Vector &pos)
{
    m_linked = 0;
    StopMotion();
    m_skeleton->SetPosition(pos);   // cMobilePhysics slot 8 via the +0x58 secondary base
}

// cScriptActor::SetOrientation(const Quaternion&)  (OG 0x0047c970, 0x4a, `ret 4`; PS2 0x2eb150, 92 bytes)
//
// The middle occupant of the same 0xc8 hole, and NOT a mirror of SetPosition -- it neither clears the
// +0x80 latch nor calls StopMotion. It hands the orientation to the skeleton's embedded sub-object
// (slot 9, +0x24, one slot past SetPosition's), then derives the forward vector: build a rotation
// matrix from the quaternion and push {0,0,1} through it.
//
// **THE FRAME PROVES THE TWO LOCALS AND THEIR ORDER**: `sub esp,0x30` = 48 bytes = a Vector (12) at
// [esp+0x08] plus a Matrix (36) at [esp+0x14], exactly and with nothing left over. Both callees were
// already declared and attested in include/Maths.h -- Matrix::operator=(const Quaternion&) 0x004a4d30
// and Vector::operator*=(const Matrix&) 0x004a4e00 -- so nothing new is minted here.
//
// The three {0,0,1} stores appear BETWEEN the matrix call's argument setup and the call itself; that is
// VC6 scheduling into the gap, not source order.
void cScriptActor::SetOrientation(const Quaternion &ori)
{
    ((sActorPosTarget *)((char *)*(void **)this + 0x58))->Slot9(ori);

    Vector dir;
    Matrix m;
    dir.x = 0.0f;
    dir.y = 0.0f;
    dir.z = 1.0f;
    m = ori;
    dir *= m;
}

// cScriptActor::StartMotion(cSpline *)  (OG 0x0047c900, 0x29 bytes; PS2 `StartMotion__12cScriptActorFP7cSpline`
// 0x2eb0b0, 56B) -- bind the spline and this actor's skeleton into the cSplineSkeleton sub-object @+0x7c,
// start its motion, then clear the actor's +0x80 flag.
//
// SIBLING OF StopMotion BELOW and spelled the same way: PS2 order runs SetNextExpression 0x2eafd0 ->
// StartMotion 0x2eb0b0 -> StopMotion 0x2eb0f0, and the PC runs 0x0047c870 -> THIS -> 0x0047c930, 1:1.
// Signature agrees (one pointer argument, `ret 4`). Checked per the 39x rule: no existing row claims
// cScriptActor::StartMotion.
//
// EXTENT: 7 bytes of 0x90 leading filler (SetNextExpression ends 0x0047c8f9, entry is 0x0047c900); ends
// `c2 04 00` at +0x26.
//
// **THE +0x7c SUB-OBJECT POINTER IS RE-READ BEFORE EACH CALL** (`mov ecx,[esi+0x7c]` twice), so it is NOT
// hoisted into a local -- the same member-re-read shape as cWorldSnowManager::Render's loop count, and the
// same spelling StopMotion below already uses. The actor's skeleton is `*(cSkeleton **)this` (+0x00, the
// slot SetSkeleton writes), pushed as SetSplineAndSkeleton's SECOND argument.
void cScriptActor::StartMotion(cSpline *spline)
{
    m_splineSkeleton->SetSplineAndSkeleton(spline, m_skeleton);
    m_splineSkeleton->StartMotion();
    m_linked = 0;
}

// cScriptActor::StopMotion()  (OG 0x0047c930, 0x7 bytes; PS2 0x2eb0f0) -- thin tail-call forwarder: hand off to the
// skeleton/model sub-object's own StopMotion (@this+0x7c -> 0x4d65a0), which clears the active anim slot's bit0 and
// sets the sub-object's +0x9c bit5. On PS2 the sub-object body is inlined here; on PC it is a real out-of-line method
// so this compiles to `mov ecx,[ecx+0x7c]; jmp 0x4d65a0`. Body-confirmed == PS2 StopMotion.
void cScriptActor::StopMotion()
{
    m_splineSkeleton->StopMotion();   // 0x004d65a0 attested
}

void cScriptActor::EndScript()
{
    StopMotion();

    cAnimMaster *am = m_skeleton->m_animMaster;
    am->InitAnimIntoSlot(m_animName, 0);
    am->InitAnimIntoSlot(m_animName, 1);
    am->SetManualSpeed(0, *(int *)&m_manualSpeed0);   // raw-dword setter (see SetNextAnim note)
    am->SetManualSpeed(1, *(int *)&m_manualSpeed1);

    unsigned int *pflags = &((cSplineSkeletonState *)m_splineSkeleton)->word08;
    if ((*pflags & 4) != 4)
        *pflags |= 4;
}

// The racer objects found in the story-session list are cLegoNormalRacers; SetupPodiumActor stands the match up.
struct cPodiumRacer { void SetModeStanding(); };   // 0x00447a00 cLegoNormalRacer::SetModeStanding [view]

// The race-data block @0x0053e3c0 -- canonical gpRaceData (ORACLE-ATTESTED: LR2.MAP .sdata 003A16E8, Game
// Control.cpp; derivation in include/GameData.h). SetupPodiumActor below used to reach it through a raw
// `*(char **)0x0053e3c0`, which in the standalone build reads an UNMAPPED address (fixed iter 17).
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)

// cScriptActor::SetupPodiumActor()  (OG 0x0047ca00, 0x53 bytes; PS2 0x002eb1e0) — scan the story session's object
// list (@0x53e3c0: count@+0x18, pointer array@+0x28) for the racer whose mobile flag (@+0x120 ->+0x3c) matches the
// wanted podium mode (2 if this->f4==7 else 3); bind that racer's skeleton (@+0x1f4 ->+0x64) into this->f0 and
// stand it up. Body-confirmed == PS2 SetupPodiumActor (PC +0x1f4 == PS2 +0x1f8, racer -4 shift).
// REIMPL, pack 84.9%/CF-80% (tick 22l). The OLD comment here called this a "whole-function register-COLORING
// divergence ... regardless of source shape/backend" at 41.7%. THAT CLAIM IS DISPROVED: moving the array-base
// initialisation inside the `if (count > 0)` guard -- where the OG computes it (`lea edx,[ecx+0x28]` AFTER the
// `jle`) -- moved the score 41.7 -> 84.9, and register-normalized moved with it (41.7 -> 84.9), so the residual
// was never colouring. A source-shape change was worth 43.2 points.
// WHAT REMAINS (named, not ground): the OG DUPLICATES its epilogue -- `pop edi/esi/ebp/ebx; ret` appears twice,
// once for the loop-exhaustion path at 0x0047ca3d and once for the found/early-out path at 0x0047ca52 -- while
// VC6 tail-merges to a single epilogue and reaches it with a `jmp`. Plus one scheduling difference on the
// `mov ecx,[gpRaceData]` / `mov esi,[ecx+0x18]` pair. 38 insns vs 35. Not blessed.
void cScriptActor::SetupPodiumActor()
{
    sRaceData *g = gpRaceData;
    int mode = (*(int *)((char *)this + 4) != 7) + 2;
    int count = g->m_numRacers;
    int i = 0;
    if (count > 0) {
        char **p = (char **)g->m_racers;   // 22l: the OG computes the base INSIDE the guard (lea after the jle)
        do {
            char *obj = *p;
            if (*(int *)(*(int *)(obj + 0x120) + 0x3c) == mode) {
                *(int *)this = *(int *)(*(int *)(obj + 0x1f4) + 0x64);
                ((cPodiumRacer *)obj)->SetModeStanding();
                return;
            }
            i++;
            p++;
        } while (i < count);
    }
}

// cScriptActor::SetSkeleton(cSkeleton*)  (OG 0x0047c260, 0x9 bytes; PS2 0x002ea660) — store the actor's
// skeleton pointer at @+0 (the first member).
void cScriptActor::SetSkeleton(cSkeleton *skel)
{
    *(cSkeleton **)this = skel;
}

// cScriptActor::SetFaceTexturesRequired()  (OG 0x0047c270, 0x8 bytes; PS2 0x002ea670) — mark that this actor
// requires its face textures to be loaded (@+0x24 = 1).
void cScriptActor::SetFaceTexturesRequired()
{
    m_faceTexturesRequired = 1;
}

// The engine's random wrapper (PS2 cRandomWrapper::GetRandomWrapper 0x004b99b0). Callers INLINE its LCG
// rather than calling a Next()/Rand() method: state@+0x24 = state*mult@+0x14 + inc@+0x18, then the mantissa
// trick (state & mask@+0x20) | bias@+0x1c reinterpreted as a float to land in [1,2).
#include "Random.h"   // canonical cRandomWrapper / sRStreamFull (owner src/random/Random.cpp)

// cLegoMiniFig::PickExpression(int) as this TU reaches it (@this+8, cached from skeleton+0x39c).
struct cScriptActorFace { void PickExpression(int expr); };   // 0x0044f650

// cScriptActor::SetNextExpression(int, float)  (OG 0x0047c870, 0x89 bytes; PS2 0x002eafd0) -- queue the
// actor's next facial expression: record it (@+0x68), clear the elapsed timer (@+0x6c), stash the hold time
// (@+0x70) and cache the minifig (@+8 from skeleton+0x39c). Expressions 8 and 9 are the RANDOM ones: clear
// @+0x74 and roll a delay in [0.1,0.3) into @+0x78, then pick the neutral expression 0 instead.
// Body-confirmed 1:1 vs the twin, which names GetRandomWrapper / PickExpression and the constants 1.0/0.2/0.1.
void cScriptActor::SetNextExpression(int expr, float t)
{
    *(int *)((char *)this + 0x68) = expr;
    *(int *)((char *)this + 0x70) = *(int *)&t;   // pure copy -> the OG uses an INTEGER mov, not fld/fstp
    *(int *)((char *)this + 0x6c) = 0;
    *(int *)((char *)this + 8) = *(int *)(*(char **)this + 0x39c);

    if (expr == 8 || expr == 9) {
        *(int *)((char *)this + 0x74) = 0;
        cRandomWrapper *r = cRandomWrapper::GetRandomWrapper();
        // Stream fields are indexed as unsigned int[] (sRStreamFull stays opaque -- see Random.h):
        // [0]=mult [1]=inc [2]=bias(1.0f) [3]=mask(mantissa) [4]=state.
        unsigned int s = ((unsigned int *)r)[9];    // r+0x24 == a1.state, read via the UNBIASED wrapper ptr
        unsigned int *c = (unsigned int *)&r->a1;   // OG then biases the base by 20 == &a1, the 2nd full stream
        s = s * c[0] + c[1];
        c[4] = s;
        union { unsigned int u; float f; } bits;
        bits.u = (c[3] & s) | c[2];
        *(float *)((char *)this + 0x78) = (bits.f - 1.0f) * 0.2f + 0.1f;
        ((cScriptActorFace *)*(int *)((char *)this + 8))->PickExpression(0);
    } else {
        ((cScriptActorFace *)*(int *)((char *)this + 8))->PickExpression(expr);
    }
}

#include "String24.h"   // String24 -- the anim name is copied in by value
#include "PoolConstants.h"   // g_zero52f2f0
extern float g_pt40000001_5331b8;   // 0x005331b8 (= 0.4f) blend-window threshold

// cScriptActor::SetNextAnim(String24&, float, float)  (OG 0x0047c780, 0xe8; PS2
// SetNextAnim__12cScriptActorFR8String24ff 0x2eae70) -- body-confirmed.
// While the current anim still has more than 0.4s of blend left (+0x4c), the request is QUEUED: the
// name is copied into +0x28, the speed and duration bit-patterns into +0x40/+0x44 and the pending
// flag +0x48 is set. Otherwise it starts immediately on the actor's cAnimMaster (skeleton->+0x1e4):
// load the anim into the current slot (+0x54), set the manual blend to 1.0 for slot 1 and 0 otherwise,
// then work out the play time -- when the caller passes 0 the anim's own length (slot elem ->+4 ->
// +0x144) divided by the speed, less the 0.4 blend window -- reset the elapsed timer, set the manual
// speed, record the speed in the per-slot array at +0x58, and flip to the other slot.
// RAW-DWORD SETTERS: cAnimMaster::SetManualParameters and cAnimMaster::SetManualSpeed are declared
// taking INTS, and their callers hand them float BIT PATTERNS (0x3f800000 = 1.0f), so every value
// going into one of them must be an int / a bit-cast *(int *)&f -- passing a float there would
// convert the number 1065353216 instead of moving its bits. SetManualBlend is NOT one of them: its
// parameter is a real float (PS2 SetManualBlend__11cAnimMasterFf), so the blend below is a float.
void cScriptActor::SetNextAnim(String24 &name, float speed, float duration)
{
    char *t = (char *)this;
    if (*(float *)(t + 0x4c) < g_pt40000001_5331b8) {
        *(String24 *)(t + 0x28) = name;
        *(float *)(t + 0x40) = speed;
        *(float *)(t + 0x44) = duration;
        *(int *)(t + 0x48) = 1;
        return;
    }
    cAnimMaster *am = *(cAnimMaster **)(*(char **)t + 0x1e4);
    am->InitAnimIntoSlot((char *)&name, *(int *)(t + 0x54));
    float blend = 1.0f;
    if (*(int *)(t + 0x54) != 1)
        blend = 0.0f;
    am->SetManualBlend(blend);
    if (duration == g_zero52f2f0)
        *(int *)(t + 0x50) = (int)(*(float *)(*(int *)(*(int *)((char *)am + 0x90
                                    + *(int *)(t + 0x54) * 4) + 4) + 0x144) / speed - g_pt40000001_5331b8);
    else
        *(int *)(t + 0x50) = *(int *)&duration;
    *(int *)(t + 0x4c) = 0;
    am->SetManualSpeed(*(int *)(t + 0x54), *(int *)&speed);
    *(float *)(t + 0x58 + *(int *)(t + 0x54) * 4) = speed;
    *(int *)(t + 0x54) = (*(int *)(t + 0x54) == 0);
}
