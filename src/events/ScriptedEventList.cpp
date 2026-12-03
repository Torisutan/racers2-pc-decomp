// Scripted Event List.cpp — cEventList runtime (PC reconstruction). PS2 oracle: Scripted Event List.cpp
// (the runtime side of class cEventList; the parser side is Script Parsing.cpp, already done). Runtime
// cluster PC ~0x0047f080-0x004803ff (the cScriptedEvent event hierarchy at 0x480400+ is a DIFFERENT .obj,
// src/events2/ScriptedEvents.cpp). cEventList vtable 0x005332e8. State field @+0x58 (0=idle, 1..4=active
// phases). Actor array base @+0x6c, element stride 0x94, [0]=skeleton ptr; trigger-object index @+0x68.
// Backend: base.
//
// FIELD LAYOUT (from PS2 oracle + PC bytes):
//   +0x58  int   m_state          (0 idle / 1..4 active phases)
//   +0x68  u32   m_triggerIndex   (actor index of the trigger object; 0xd == "none/invalid")
//   +0x6c  char* m_actors         (actor array base; stride 0x94; actor[0] = skeleton pointer)

void operator delete(void *p);  // 0x004a41b0

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem(int) @0x004af2f0 -- the canonical getter
#include <string.h>
#pragma intrinsic(strcmp)   // GetEventList's name compare is MSVC's inline (2-bytes-at-a-time) strcmp

// The sound-emitter sub-object referenced by StartSound/SetSpeed: the emitter pointer of each of the 8
// sound records (cEventList::m_sounds[i].emitter, @+0x118 + i*0xa8). StartSound fires the emitter's play
// virtual at vtable byte 0x34 (PS2 puts it at byte 0x3c -- the usual 2-slot PS2 vtable shift); SetSpeed
// retimes it via slot 7 (byte 0x1c). Placeholder-virtual view.
struct cSoundEmitter {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {}
    virtual void s04() {} virtual void s05() {} virtual void s06() {}
    virtual void SetSpeed(float s);              // slot 7 (byte 0x1c)
    virtual void s08() {} virtual void s09() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void Play();   // slot 13 (byte 0x34)
};

// cScriptActor sub-object (0x94-byte records in the actor array @cEventList+0x6c). Start/End walk the array
// firing these thiscall hooks. Canonical home = include/ScriptActor.h (Script Actor.cpp TU).
#include "ScriptActor.h"

// cCinematicDirector singleton -- Start hands it the level's viewport/camera-set id.
#include "CinematicDirector.h"   // cCinematicDirector spine (Instance/SetViewportState)
// 0x0053e3c0 is gpRaceData (attested; see include/GameData.h). Was `int *g_cameraStateTable` here -- a
// second symbol on the address. The int-array reading survives as a cast: base[levelIdx*0xd1 + 0x17].
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)

// Front-end / feedback manager singletons touched by the state-entry helpers. All declared-only (masked calls).
#include "Secondaries.h"   // cSecondaryManager spine (m_state@+0x58, StartMenu, IsYesNo..., GetLastYesNo...)
extern cSecondaryManager *g_secondaryManager;                        // 0x00554470
#include "ScriptTriggerManager.h"   // canonical cTriggerManager (Instance / SetFFEffectEnabled + ShutDownObject)
#include "NPCText.h"   // cNPCTextManager spine (SetTimerSpeed = FUN_0045fad0)
// The screen-fade host @0x005544a0. This TU used to model it as its own pair of types --
//   struct cEffectScreenFades { void ScreenFade(int, float); };   // FUN_00478dd0
//   struct sScreenFadeHost { char _pad0[0x58]; cEffectScreenFades *screenFades; };
//   extern sScreenFadeHost *g_screenFadeHost;                     // 0x005544a0
// -- which is the SAME SHAPE include/Foyer.h already owned as cFadeHost/cFader: identical +0x58 member
// offset AND the identical method address 0x478dd0. Not two views of one object, then, but one type under
// two names, costing THREE symbols (the global plus a duplicate mangled name for the same method:
// cEffectScreenFades::ScreenFade and cFader::DoFade are one function). Unified 2026-07-30 (alias collapse).
#include "Foyer.h"   // cFadeHost / cFader + g_fadeHost @0x005544a0 (fader @+0x58, DoFade 0x00478dd0)
// g_npcTextMgr @0x00554490 comes from NPCText.h (included above).

#include "EventList.h"   // cEventList god-object spine (this TU owns the runtime methods)
#include "SplineLinker.h"  // cSplineLinker (cObject base: m_objControl flag word)
#include "LegoRacer.h"     // cLegoRacer m_playerSlot / m_camera / m_camOneShot / m_mobile
#include "GenMobile.h"     // cGeneralMobile (cObject base) -- the racer's m_mobile
#include "StoryControl.h"  // sRaceData / RaceData() -- per-player m_viewport
#include <stddef.h>          // offsetof (layout asserts in LegoNormalRacer.h)
#include "Skeleton.h"        // cSkeleton (cObject chain: m_objControl; m_animMaster @+0x1e4)
#include "Minifigs.h"        // cLegoMiniFig::skeleton
#include "LegoNormalRacer.h" // cLegoNormalRacer::m_miniFig @+0x1f4

// The registry of loaded event lists (searched by name) is cEventList::m_pListsLoaded + m_numLoaded (class statics,
// EventList.h). Each entry's name lives at +0xac0.
// The parser-state statics are DEFINED here, in their LR2.MAP owner TU (they were file-scope globals of
// Script Parsing.cpp before 02.12.2026); m_pListsLoaded / m_numLoaded / m_bAnyScriptActive stay declared-only.
char *cEventList::m_pBuffer;
char *cEventList::m_pCurrent;
char *cEventList::m_pEnd;
int   cEventList::m_TimeStamp;
char  cEventList::m_Keyword[0x40];

// The sound system returned by GetSoundSystem(1) (0x004af2f0); ShutDownObject fires slot 15 (byte 0x3c) on it
// per emitter to unregister/stop it. Placeholder-virtual view; declared-only.
extern void *GetSoundSystem_4af2f0(int which);   // 0x004af2f0  cSoundInterface::GetSoundSystem(int)
struct cEvSoundSys {
    virtual void v00() {} virtual void v01() {} virtual void v02() {} virtual void v03() {}
    virtual void v04() {} virtual void v05() {} virtual void v06() {} virtual void v07() {}
    virtual void v08() {} virtual void v09() {} virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {} virtual void v14() {} virtual void StopEmitter(void *e); // slot 15 (byte 0x3c)
};
// Event objects in the collected-event array @+0x5b8: ShutDownObject fires vtable slot 2 (byte 8) then deletes each.
struct cEvEventObj { virtual void e0(); virtual void e1(); virtual void Teardown(); };  // slot 2 (byte 8)
// The two cSplineLinker sub-objects @+0xa1c/+0xa20: slot 7 (byte 0x1c) reset, then scalar-deleting-dtor (slot 0).
struct cEvLinker {
    virtual void ScalarDtor(int flag);   // slot 0
    virtual void l1(); virtual void l2(); virtual void l3(); virtual void l4(); virtual void l5(); virtual void l6();
    virtual void Reset();                // slot 7 (byte 0x1c)
};

// cEventList::ShutDownObject()  (OG 0x0047f330, 0xe4 bytes; PS2 0x2d6d10) -- tear the event list down: base teardown;
// Shutdown each of the 12 cScriptActor records in the actor array (@+0x6c, stride 0x94, BACKWARD from 0x65c); for each
// collected event (@+0x5b8, count @+0x9b8, backward) fire its teardown vcall (slot 2) then operator delete it; grab the
// sound system and stop each of the +0x5b4 emitters (@+0x118, stride 0xa8, backward); reset + delete the 2 spline
// linkers (@+0xa20/+0xa1c); finally array-delete the actor array. Body-confirmed == PS2 ShutDownObject.
void cEventList::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)

    int off = 0x65c;
    do {
        ((cScriptActor *)(*(char **)((char *)this + 0x6c) + off))->Shutdown();
        off -= 0x94;
    } while (off >= 0);

    int i = eventCount - 1;
    if (i >= 0) {
        cEvEventObj **p = (cEvEventObj **)((char *)this + i * 4 + 0x5b8);
        int n = i + 1;
        do {
            (*p)->Teardown();
            p--;
        } while (--n != 0);
    }

    i = eventCount - 1;
    if (i >= 0) {
        void **p = (void **)((char *)this + i * 4 + 0x5b8);
        int n = i + 1;
        do {
            operator delete(*p);
            p--;
        } while (--n != 0);
    }

    cEvSoundSys *ss = (cEvSoundSys *)cSoundInterface::GetSoundSystem(1);
    int j = m_numSounds - 1;
    if (j >= 0) {
        void **q = (void **)((char *)this + j * 0xa8 + 0x118);
        int m = j + 1;
        do {
            ss->StopEmitter(*q);
            q = (void **)((char *)q - 0xa8);
        } while (--m != 0);
    }

    char *s = (char *)this + 0xa20;
    int k = 2;
    do {
        (*(cEvLinker **)s)->Reset();
        cEvLinker *lk = *(cEvLinker **)s;
        if (lk != 0)
            lk->ScalarDtor(1);
        s -= 4;
    } while (--k != 0);

    char *arr = *(char **)((char *)this + 0x6c);
    if (arr != 0)
        operator delete(arr - 4);
}

// cEventList::GetActorSkeleton(int) const  (OG 0x004801a0, 0x13 bytes; PS2 0x2d8310) -- return the skeleton
// pointer of actor `actor` (the first field of its 0x94-byte record in the actor array @+0x6c).
void *cEventList::GetActorSkeleton(int actor) const
{
    return m_actors[actor].m_skeleton;
}

// cEventList::GetTriggerObject() const  (OG 0x004801e0, 0x15 bytes; PS2 0x2d8390) -- return the trigger
// object's skeleton. The trigger index @+0x68 is a slot into the actor array; when it names a real actor
// (<= 0xc) resolve it to that actor's skeleton (actor[idx][0]), otherwise return the raw index unchanged.
unsigned int cEventList::GetTriggerObject() const
{
    unsigned int idx = m_triggerIndex;
    if (idx <= 0xc)   // OG emits `cmp 0xc; ja` (idx>0xc skips), not `cmp 0xd; jae`
        idx = (unsigned int)m_actors[idx].m_skeleton;
    return idx;
}

// cEventList::IsRunning() const  (OG 0x004801c0, 0x20 bytes) — true while the event list is in any of
// its active states (1..4), tested as an explicit compare chain.
int cEventList::IsRunning() const
{
    int state = m_state;
    if (state == 1 || state == 2 || state == 3 || state == 4)
        return 1;
    return 0;
}

// cEventList::HasValidTriggerObject() const  (OG 0x00480200, 0x0b bytes; PS2 0x2d83e0) -- true when a trigger
// object index (@+0x68) has been set.
int cEventList::HasValidTriggerObject() const
{
    return m_triggerIndex != 0;
}

// cEventList::StartSound(int) const  (OG 0x0047fe40, 0x1c bytes; PS2 0x2d7ed0) -- play the sound of actor
// `actor`: fetch its sound emitter (the emitter-pointer array @+0x118 has a 0xa8-byte stride) and fire its
// play virtual (emitter vtable slot 13, byte 0x34).
void cEventList::StartSound(int actor) const
{
    m_sounds[actor].emitter->Play();
}

// cEventList::Start()  (OG 0x0047fd10, 0x82 bytes; PS2 0x2d7ca0) -- begin playback: run every actor's
// StartScript() hook (actor array @+0x6c, stride 0x94, count @+0x70), hand the level's viewport/camera-set id
// to the cinematic director, reset the fast-forward counters (@+0xa24/+0xa28), then for the two sub-objects
// @+0xa1c/+0xa20 clear the "active" flag bit2 of their +8 flag word.
// REIMPL FLOOR (behaviorally exact): the OG zeroes the two adjacent dwords (+0xa24/+0xa28) via a shared zeroed
// register (`xor ecx,ecx` + two direct `mov [esi+disp],ecx`); MSVC won't reproduce that from any clean C here
// (plain assignment -> immediate stores; inline memset -> register but an extra `lea` base). The 6-byte size
// delta then cascades. Everything else (actor loop, viewport hand-off, flag loop) is byte-identical. No golden.
void cEventList::Start()
{
    cScriptActor *actor = m_actors;
    int i = 0;
    if (m_numActors > 0) {
        do {
            actor->StartScript();
            i++;
            actor++;
        } while (i < m_numActors);
    }
    int levelIdx = m_racer->m_playerSlot;
    int stateId = gpRaceData->m_players[levelIdx].m_viewport;
    cCinematicDirector::Instance()->SetViewportState(stateId, 2);

    m_linkerSpeed[0] = 0;
    m_linkerSpeed[1] = 0;
    cSplineLinker **pp = m_linkers;
    int n = 2;
    do {
        unsigned int *pf = &(*pp)->m_objControl;
        unsigned int f = *pf;
        if (f & 4)
            *pf = f & 0xfffffffb;
        pp++;
        n--;
    } while (n != 0);
}

// cEventList::End()  (OG 0x0047fda0, 0x5e bytes; PS2 0x2d7d90) -- end playback: run every actor's EndScript()
// hook walking the actor array BACKWARD (from the last actor down), then for the two sub-objects @+0xa1c/+0xa20
// set the "active" flag bit2 of their +8 flag word (if not already set).
void cEventList::End()
{
    cScriptActor *actor = &m_actors[m_numActors - 1];
    int i = 0;
    if (m_numActors > 0) {
        do {
            actor->EndScript();
            i++;
            actor--;
        } while (i < m_numActors);
    }
    cSplineLinker **pp = m_linkers;
    int n = 2;
    do {
        unsigned int *pf = &(*pp)->m_objControl;
        unsigned int f = *pf;
        if ((f & 4) != 4)
            *pf = f | 4;
        pp++;
        n--;
    } while (n != 0);
}

// cEventList::UpdateActors(float)  (OG 0x0047fe00, 0x30 bytes; PS2 0x2d7e60) -- tick every actor: walk the
// actor array (@+0x6c, stride 0x94, count @+0x70) calling each cScriptActor::Update(dt).
void cEventList::UpdateActors(float dt)
{
    cScriptActor *actor = m_actors;
    int i = 0;
    if (m_numActors > 0) {
        do {
            actor->Update(dt);
            i++;
            actor++;
        } while (i < m_numActors);
    }
}

// cEventList::ProcessStateSparkyMenu(float)  (OG 0x0047f6a0, 0x34 bytes; PS2 0x2d71d0) -- per-frame update while
// the Sparky pop-up menu is open: tick the actors, and once the secondary manager leaves its menu states
// (its +0x58 is no longer 2/3/4) drop this list back to the playing state (2). Always returns 1 (still active).
// REIMPL FLOOR (88.2%, behaviorally exact): the OG reuses ONE register for the g_secondaryManager pointer->state
// load-chain (`mov eax,[glob]; mov eax,[eax+0x58]`); MSVC pins eax for the `return 1` and loads the pointer via
// ecx instead (`mov ecx,[glob]; mov eax,[ecx+0x58]`). Flat across base/sp5/rtm (pack worse). No golden.
int cEventList::ProcessStateSparkyMenu(float dt)
{
    UpdateActors(dt);
    int menuState = g_secondaryManager->m_state;
    if (menuState != 2 && menuState != 3 && menuState != 4)
        m_state = 2;
    return 1;
}

// cEventList::UpdateObject(float)  (OG 0x0047f420, jump-table switch; PS2 0x2d6ea0) -- per-frame virtual: drive
// the list's state machine (state @+0x58). State 1 (just activated) runs Start(), advances to the playing
// state (2) and kicks the screen fade; states 2/3/4 delegate to the matching Process* handler and return its
// result; any other state does nothing (returns 0).
int cEventList::UpdateObject(float dt)
{
    switch (m_state) {
    case 1:
        Start();
        m_state = 2;
        g_fadeHost->fader->DoFade(2, 0.0f);
        return 1;
    case 2:
        return ProcessStateActive(dt);
    case 3:
        return ProcessStateYesNo(dt);
    case 4:
        return ProcessStateSparkyMenu(dt);
    default:
        return 0;
    }
}

// cEventList::ProcessStateYesNo(float)  (OG 0x0047f630, 0x65 bytes; PS2 0x2d7140) -- per-frame update while a
// yes/no prompt is open: tick the actors; once the secondary manager's yes/no sub-menu closes
// (IsYesNoSubMenuActive()==0), read the choice -- a non-zero result means "yes": resume playing (state=2,
// +0xa3c=2); a zero result means "no": mark +0xa3c=3 and DeActivate the list; either way restore the NPC-text
// timer speed to 1.0. Always returns 1 (still active).
int cEventList::ProcessStateYesNo(float dt)
{
    UpdateActors(dt);
    cSecondaryManager *mgr = g_secondaryManager;   // OG caches the singleton in a callee-saved reg across both calls
    if (mgr->IsYesNoSubMenuActive() == 0) {
        if (mgr->GetLastYesNoSubMenuResult() != 0) {
            m_state = 2;
            m_finish = 2;
        } else {
            m_finish = 3;
            DeActivate();
        }
        g_npcTextMgr->SetTimerSpeed(1.0f);
    }
    return 1;
}

// cEventList::EnterYesNoState()  (OG 0x00480060, 0x82 bytes; PS2 0x2d8190) -- switch the list into the yes/no
// prompt state: pop the yes/no sub-menu at screen point (0.5, 0.65) with no auto-timeout (all four trailing
// params = -1), set the state to 3, clear the four result/scratch slots (@+0xa2c..+0xa38), disable force-feedback
// effects, clear the fast-forward gate (@+0xa10), reset playback speed to 1.0, and stop the NPC-text timer. Superset
// of EnterSparkyMenuState (shared tail). sPoint stored as raw dword constants (integer MOV, matches OG). PS2 confirmed.
void cEventList::EnterYesNoState()
{
    float pt[2];
    pt[0] = 0.5f;
    pt[1] = 0.65f;
    g_secondaryManager->StartYesNoSubMenu(pt, 0, -1, -1, -1, -1);
    m_state = 3;
    m_yesNo[3] = 0;
    m_yesNo[2] = 0;
    m_yesNo[1] = 0;
    m_yesNo[0] = 0;
    cTriggerManager::Instance()->SetFFEffectEnabled(0);
    m_ffState = 0;
    SetSpeed(1.0f);
    g_npcTextMgr->SetTimerSpeed(0);
}

// cEventList::EnterSparkyMenuState()  (OG 0x004800f0, 0x49 bytes; PS2 0x2d8240) -- switch the list into the
// "Sparky" pop-up-menu state: launch menu 0x2d on the secondary manager, set the state to 4, disable force-
// feedback effects, clear the fast-forward gate (@+0xa10), reset playback speed to 1.0, and stop the NPC-text
// timer.
void cEventList::EnterSparkyMenuState()
{
    g_secondaryManager->StartMenu(0x2d);
    m_state = 4;
    cTriggerManager::Instance()->SetFFEffectEnabled(0);
    m_ffState = 0;
    SetSpeed(1.0f);
    g_npcTextMgr->SetTimerSpeed(0);
}

// cEventList::GetEventList(const char*)  (OG 0x0047f990, 0x6e bytes; PS2 0x2d76c0) -- static: scan the global
// registry of loaded event lists for the one whose name (@+0xac0) matches `name`, returning it or 0. The name
// compare is MSVC's inline strcmp. Search loop -> pack backend.
cEventList *cEventList::GetEventList(const char *name)
{
    int i = 0;
    while (i < m_numLoaded) {
        if (strcmp((const char *)m_pListsLoaded[i] + 0xac0, name) == 0)
            return m_pListsLoaded[i];
        i++;
    }
    return 0;
}

// cEventList as the teardown path SEES it: a .cpp-local PLACEHOLDER-VIRTUAL VIEW, no data members, so
// the two teardown calls dispatch through the vtable (`call [reg+slot]`) exactly as the OG does.
// include/EventList.h's cEventList is a NON-VIRTUAL layout view (22 byte-matched rows depend on it), so
// the virtuals live here -- the same trick as cSoundEmitter above.
struct cEventListVt {
    virtual void *ScalarDeletingDtor(char flags);   // slot 0 (byte 0x00)
    virtual void v1(); virtual void v2(); virtual void v3();
    virtual void InitialiseObject();                // slot 4 (byte 0x10)
    virtual void v5(); virtual void v6();
    virtual void ShutDownObject();                  // slot 7 (byte 0x1c)
};

// The ALLOCATION view for Create. sizeof MUST be 0xae0 to reproduce the OG's `push 2784`, and the ctor
// is cEventList::cEventList(sFileName&) at 0x0047efa0 (the matcher masks call reloc operands, 26w, so a
// locally-declared ctor's `call #` matches byte-for-byte). .cpp-LOCAL DELIBERATELY: declaring ANY ctor on
// cEventList itself would suppress its implicit default ctor, which is NOT layout-neutral (27j).
struct cEventListAlloc {
    char pad[0xae0];
    cEventListAlloc(struct sFileName &name);
};
// 0x004a3ed0 -- returns a record whose +0xc gates whether a NON-matching top-of-stack is still destroyed.
extern "C" int *EventListDestroyGate();

// cEventList::Create(sFileName&)  (OG 0x0047f820, 0xec) -- static FIND-OR-CREATE factory. Scans the
// loaded-list stack for a list already carrying this name (case-insensitively, capped at 0x80) and
// returns it; otherwise allocates, constructs, initialises and pushes a new one.
// LOAD-BEARING, all pinned from the OG:
//   * FOUR callee-saved pushes (ebx/ebp/esi/edi, param at [esp+20]) because the outer scan keeps BOTH a
//     walking POINTER (`add ebp,4`) AND a separate INT INDEX live -- write both, not one;
//   * the count is RE-READ from the global on each miss (`mov ecx,[#]`), NOT cached;
//   * BOTH the NUL hit AND the 0x80 cap reach the SAME found-block (`return m_pListsLoaded[i];`);
//   * the NUL test uses the UNFOLDED character while the comparison uses the folded copies;
//   * the flags tail is a LOCAL COPY stored back ONCE: `v = f; if ((v & 4) != 4) v |= 4; f = v;`.
// OG: push ebx/ebp/esi/edi; mov edi,[esp+20]; cmp byte [edi],0/jz; mov eax,[count]; mov [esp+20],0 ...
cEventList *cEventList::Create(sFileName &name)
{
    char *n = (char *)&name;
    if (*n == 0)
        return 0;

    int i = 0;
    cEventList **p = m_pListsLoaded;
    if (m_numLoaded > 0) {
        for (;;) {
            char *c = (char *)p[0] + 0xa40;
            int j = 0;
            for (;;) {
                char raw = n[j];
                char b = *c;
                char a = raw;
                if (a > 96 && a < 123) a &= 0xdf;
                if (b > 96 && b < 123) b &= 0xdf;
                if (a != b)
                    break;
                if (raw == 0)
                    return m_pListsLoaded[i];
                j++;
                c++;
                if (j >= 128)
                    return m_pListsLoaded[i];
            }
            i++;
            p++;
            if (i >= m_numLoaded)
                break;
        }
    }

    cEventListVt *e = (cEventListVt *)new cEventListAlloc(name);
    int *f = (int *)((char *)e + 8);
    *f |= 0x400000;
    e->InitialiseObject();
    int v = *f;
    if ((v & 4) != 4)
        v |= 4;
    *f = v;
    m_pListsLoaded[m_numLoaded] = (cEventList *)e;
    m_numLoaded++;
    return (cEventList *)e;
}

// cEventList::Destroy(sFileName&)  (OG 0x0047f910, 0x79) -- static: if the TOP of the loaded-list stack
// carries this name, shut it down, delete it and pop. LOAD-BEARING, all three pinned from the OG:
//   * the 0x80 loop cap FALLS THROUGH TO THE DESTROY (128 equal chars counts as equal; 0x80 is the
//     sFileName buffer size, not an early-out);
//   * the mismatch arm is ASYMMETRIC -- it returns ONLY when the gate's +0xc is 0, otherwise it falls
//     through into the destroy as well;
//   * the NUL test uses the UNFOLDED character while the comparison uses the folded copies.
// OG: push ebx/esi/edi; mov edi,[esp+16]; cmp byte [edi],0/jz; mov eax,[count]; mov esi,[eax*4+base]...
void cEventList::Destroy(sFileName &name)
{
    char *n = (char *)&name;
    if (*n == 0)
        return;
    cEventListVt *top = (cEventListVt *)m_pListsLoaded[m_numLoaded - 1];
    int i = 0;
    for (;;) {
        char raw = n[i];
        char b = ((char *)top)[i + 0xa40];
        char a = raw;
        if (a > 96 && a < 123) a &= 0xdf;
        if (b > 96 && b < 123) b &= 0xdf;
        if (a != b) {
            if (EventListDestroyGate()[3] == 0)
                return;
            break;
        }
        if (raw == 0)
            break;
        if (++i >= 128)
            break;
    }
    top->ShutDownObject();
    if (top)
        top->ScalarDeletingDtor(1);
    m_numLoaded--;
}

// cEventList::~cEventList()  (OG 0x0047f0a0, 0x0b bytes) — restore the vtable (0x005332e8) @+0 then
// tail-call (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps the body out-of-line so the
// ??_G thunk emits a real masked-reloc CALL.
extern int cEventList_vt;            // 0x005332e8
#pragma auto_inline(off)
void cEventList::RealDtor()
{
    *(int **)this = &cEventList_vt;
    ((cObject *)this)->RealDtor();   // cObject::~ 0x004a2ed0 (real base destructor)
}
#pragma auto_inline(on)

// cEventList::~cEventList() [scalar deleting destructor]  (OG 0x0047f080, 0x1e bytes) — MSVC ??_G thunk
// (vtable slot 0): run ~cEventList() (RealDtor 0x0047f0a0), then operator delete(this) iff the deleting
// flag (hidden arg bit0) is set.
void *cEventList::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1) operator delete(this);
    return this;
}

// A pending scripted event as ExecutePendingEvents sees it: a polymorphic object (vtable @+0) whose action is
// vtable slot 0, with its run-state at +4 (5 = "ready to fire this frame").
struct cPendingEvent {
    virtual void Fire();
    int   m_runState;   // +4  5 = ready to fire this frame
    float m_time;       // +8  timestamp on the script clock
};

// cEventList::ExecutePendingEvents()  (OG 0x0047f6e0, 0x45 bytes; PS2 0x2d7250) — walk the collected event array
// (@+0x5b8) from the current index (@+0x9bc) to eventCount (@+0x9b8); for every event whose state (@+4) is 5,
// fire it via vtable slot 0, advancing the index as we go. Index + count are re-read each iteration.
// Body-confirmed == PS2 cEventList::ExecutePendingEvents.
void cEventList::ExecutePendingEvents()
{
    if (m_eventCursor < eventCount) {
        do {
            cPendingEvent *ev = (cPendingEvent *)events[m_eventCursor];
            if (ev->m_runState == 5)
                ev->Fire();
            ++m_eventCursor;
        } while (m_eventCursor < eventCount);
    }
}

#include "SecondaryControls.h"      // cSecondaryControls::ReadButtons (0x0042b330), reached via the
                                    // cSecondaryManager singleton's controls object @+0x78

// cEventList::FlushPositionEvents()  (OG 0x0047f730, 0xf0 bytes) — PS2-INLINED, so it has no address in
// LR2.MAP; it is attested only as the address-less symbol `FlushPositionEvents__10cEventListFv`, owner
// "Scripted Event List.cpp" (`Fv` = no arguments, matching the decoded __fastcall f(this) exactly).
// Drain the collected-event array (@+0x5b8) from the cursor (@+0x9bc) up to the count (@+0x9b8) in one of
// TWO modes, chosen by comparing the script clock (@+0x9c4) against the position limit (@+0x9c0):
//   clock <= limit — a TIME-DRIVEN pump: fire events while the next one's timestamp (@+8) is already due,
//                    then poll the skip button and, on a fresh press, DeActivate the list.
//   clock >  limit — the list has over-run: fire EVERY remaining event at once, then DeActivate.
// The skip poll is an edge detector: @+0x9d0 latches 1 while the button is released, so a press only
// counts once; @+0xa3c records that the skip has been consumed.
void cEventList::FlushPositionEvents()
{
    if (m_clock <= m_endTime) {
        while (m_eventCursor < eventCount) {
            cPendingEvent *ev = (cPendingEvent *)events[m_eventCursor];
            if (ev->m_time > m_clock)
                break;
            ev->Fire();
            ++m_eventCursor;
        }
        if (m_skipEnabled != 0) {
            unsigned int buttons =
                ((cSecondaryControls *)*(void **)((char *)g_secondaryManager + 0x78))->ReadButtons() & 0x202;
            if (buttons == 0) {
                if (m_skipArmed == 0)
                    m_skipArmed = 1;
            } else if (m_skipArmed != 0) {
                if (m_finish == 0)
                    m_finish = 1;
                DeActivate();
            }
        }
    } else {
        while (m_eventCursor < eventCount) {
            cPendingEvent *ev = (cPendingEvent *)events[m_eventCursor];
            ++m_eventCursor;
            ev->Fire();
        }
        DeActivate();
    }
}

// The fast-forward curve's three thresholds. Read from the image: 0.25f is the hold time before FF
// engages, 1.25f the ramp length, 3.0f the top speed multiplier. They are REAL GLOBALS, not compiler
// pool entries -- the OG computes `3.0f - 1.0f` at RUNTIME (`fld [0x5332e4]; fsub [0x52f2d0]`) instead
// of folding it to 2.0f, which it could only fail to do if both operands are separate named objects.
extern float g_one52f2d0;      // 0x0052f2d0 (= 1.0f)   the shared 1.0 this TU's ramp is anchored on
extern float g_pt25_5332dc;    // 0x005332dc (= 0.25f)  hold time before FF engages
extern float g_1pt25_5332e0;   // 0x005332e0 (= 1.25f)  ramp length
extern float g_3_5332e4;    // 0x005332e4 (= 3.0f)   top speed multiplier

// cEventList::ProcessFastForward(float&)  (OG 0x0047fe60, 0x122 bytes; PS2 0x002d7f00) — the press-and-hold
// fast-forward state machine, driven off bit 0 of the secondary controls. Three states at +0xa10 with a
// timer at +0xa18:
//   0 idle     -- a press starts the hold: state 1, timer 0.
//   1 holding  -- a release cancels back to 0; otherwise the timer accrues and, once past 0.25s, FF
//                 engages: state 2, timer 0, and the force-feedback effect is switched on.
//   2 fast-fwd -- a release restores state 0, switches the effect off and puts playback back to 1.0f;
//                 otherwise the timer accrues and drives a speed ramp from 1.0 up to 3.0 over 1.25s,
//                 which is applied BOTH to the caller's delta (by reference) and to the list's own speed.
void cEventList::ProcessFastForward(float &dt)
{
    int held = ((cSecondaryControls *)*(void **)((char *)g_secondaryManager + 0x78))->ReadButtons() & 1;

    switch (m_ffState) {
    case 0:
        if (held != 0) {
            m_ffState = 1;
            m_ffTimer = 0.0f;
        }
        break;

    case 1:
        if (held == 0) {
            m_ffState = 0;
        } else {
            float t = dt + m_ffTimer;
            m_ffTimer = t;
            if (t > g_pt25_5332dc) {
                m_ffState = 2;
                m_ffTimer = 0.0f;
                cTriggerManager::Instance()->SetFFEffectEnabled(1);
            }
        }
        break;

    case 2:
        if (held == 0) {
            m_ffState = 0;
            cTriggerManager::Instance()->SetFFEffectEnabled(0);
            SetSpeed(1.0f);
        } else {
            float t = dt + m_ffTimer;
            m_ffTimer = t;
            float scale;
            if (t < g_1pt25_5332e0) {
                float u = t / g_1pt25_5332e0;
                scale = u * (g_3_5332e4 - g_one52f2d0) + g_one52f2d0;
            }
            else
                scale = g_3_5332e4;
            dt = scale * dt;
            SetSpeed(scale);
        }
        break;
    }
}

#include "Hud.h"         // cHUDManager::SetHUDArrowEnabled (0x004330c0) + g_hudManager @0x00554480
#include "LegoRacer.h"   // cLegoRacer::SetIgnoreControllerInputs (0x0044a550) + BeginCutScene (0x0044a4c0)

// The two constants the cut-scene branch selects between, read from the image. THEY ARE SPELLED
// ASYMMETRICALLY IN THE OG AND THAT IS SOURCE, NOT NOISE: 0x00533338 is ALREADY NEGATIVE in memory and is
// loaded straight (`fld`), while 0x005332d8 holds +0.5f and is NEGATED AT RUNTIME (`fld` + `FCHS`) -- so
// that arm's source writes `-k`.
extern float g_negpt03333334_533338;   // 0x00533338 (= 0xbd088889, about -0.0333)
extern float g_pt5_5332d8;        // 0x005332d8 (= 0.5f), used NEGATED

// "A scripted event list is active" is cEventList::m_bAnyScriptActive (class static, EventList.h; LR2.MAP name).

// The menu manager singleton control returns to. [inferred] and .cpp-LOCAL: there is NO Menu.h in the
// tree -- src/menu/Menu.cpp carries FinishMenu as its own local view -- so a positional view here claims
// no layout the oracle has not given us.
struct cMenuFinish { void FinishMenu(int a); };   // 0x0041de70
extern cMenuFinish *g_menuMgr5544a8;              // 0x005544a8

// The racer's cut-scene camera vcall sits at vtable slot 29 (+0x74); LegoRacer.h models no virtuals, so
// the slot is reached through a declared-only positional view (the 29z lever).
struct cRacerCutSceneView {
    virtual void s0(); virtual void s1(); virtual void s2(); virtual void s3(); virtual void s4();
    virtual void s5(); virtual void s6(); virtual void s7(); virtual void s8(); virtual void s9();
    virtual void s10(); virtual void s11(); virtual void s12(); virtual void s13(); virtual void s14();
    virtual void s15(); virtual void s16(); virtual void s17(); virtual void s18(); virtual void s19();
    virtual void s20(); virtual void s21(); virtual void s22();
    virtual void SetCameraTargetA(void *p, int a);   // slot 23 (+0x5c), used by DeActivate
    virtual void SetCameraTargetB(void *p, int a);   // slot 24 (+0x60), used by DeActivate
    virtual void s25(); virtual void s26(); virtual void s27(); virtual void s28();
    virtual void EnterCutSceneCamera(int on);   // slot 29 (+0x74)
};

// cEventList::Activate(cLegoRacer*, int)  (OG 0x0047fa00, 0x16f bytes; PS2 0x002d7750) — bind a loaded
// script to a racer and hand the game over to it. Two early-outs first: a pending jump-point world at
// +0xadc diverts to the foyer instead, and the racer must be in control mode 1 or nothing happens.
// Otherwise: state 2, remember the racer and its mode, reset the four playback counters, run at 1.0
// speed, give the script actor the racer's skeleton and mark that skeleton visible, and cache the
// cinematic viewport state for this racer's slot. Then either enter a cut-scene (HUD arrow off, controller
// input ignored, cut-scene camera, BeginCutScene) with the playback offset taking one of the two
// constants, or -- when +0x9e8 is zero -- zero the offset and Start() immediately. Finally the trigger
// manager is told a script is running, the menu is dismissed, any NPC text is removed, m_bAnyScriptActive goes
// to 1, and bit 2 of this->+8 is cleared.
void cEventList::Activate(cLegoRacer *racer, int a)
{
    int jumpPoint = m_jumpPoint;
    if (jumpPoint != 0) {
        g_foyerManager->ActivateJumpPointScript(jumpPoint);
        return;
    }
    if (racer->m_i64 != 1)
        return;

    m_state = 2;
    m_racer = racer;
    m_racerMode = racer->m_cameraMode;
    m_eventCursor = 0;
    m_ffState = 0;
    m_finish = 0;
    m_skipArmed = 0;
    SetSpeed(1.0f);

    cSkeleton *skel = ((cLegoNormalRacer *)racer)->m_miniFig->skeleton;
    m_actors->SetSkeleton(skel);
    unsigned int sf = skel->m_objControl;
    if ((sf & 2) != 2) {
        sf |= 2;
        skel->m_objControl = sf;
    }

    cCinematicDirector *dir = cCinematicDirector::Instance();
    m_viewportState = dir->GetViewportState(RaceData()->m_players[m_racer->m_playerSlot].m_viewport);

    if (m_cutScene != 0) {
        g_hudManager->SetHUDArrowEnabled(racer, 0);
        float offset;
        if (a != 0)
            offset = g_negpt03333334_533338;
        else
            offset = -g_pt5_5332d8;
        m_clock = offset;
        racer->SetIgnoreControllerInputs(1);
        ((cRacerCutSceneView *)racer)->EnterCutSceneCamera(1);
        racer->BeginCutScene();
    } else {
        m_clock = 0;
        Start();
    }

    unsigned int *tf = &((cObject *)cTriggerManager::Instance())->m_objControl;
    unsigned int f = *tf;
    if ((f & 8) != 8) {
        f |= 8;
        *tf = f;
        // LATENT DEAD ARM, REPRODUCED NOT FIXED: the `or` above just set bit 3, so this test can never
        // succeed and the OG's `or ecx,0x2000000` at 0x0047fb33 is unreachable.
        if ((f & 8) == 0) {
            f |= 0x2000000;
            *tf = f;
        }
    }

    g_menuMgr5544a8->FinishMenu(1);
    g_npcTextMgr->RemoveNPCText();
    m_bAnyScriptActive = 1;

    int ef = *(int *)&((cObject *)this)->m_objControl;
    if ((ef & 4) != 0) {
        ef &= ~4;
        *(int *)&((cObject *)this)->m_objControl = ef;
    }
}

#include "LegoNormalRacer.h"   // cLegoNormalRacer::SetModeDriving (0x00447990)

// The two spline linkers this class owns at +0xa1c/+0xa20. This used to be a TU-local view declared here
// (moved up so DeActivate could see it, with StartSplineLinker near the end also using it). It is now the
// CANONICAL header type because src/splinelinker/SplineLinker.cpp defines SetVelocity -- two definitions
// of one type is what tools/spine_audit.py counts as a dup. Names/signatures unchanged; the only added
// members are the data fields, and this TU only ever uses cSplineLinker through a POINTER, so no call
// site changes. MOVED UP from further down this file so DeActivate (below) can see it.
#include "SplineLinker.h"

// File-scope helper of this TU (__cdecl, one argument). NAME ATTESTED: PS2 DeActivate 0x2d79a0 calls
// OnFootHack__FP10cLegoRacer at exactly this point (the racerMode==2 arm), so FUN_00480340 = OnFootHack.
void OnFootHack(cLegoRacer *racer);   // 0x00480340

// cEventList::DeActivate()  (OG 0x0047fb70, 0x19f bytes; PS2 0x002d79a0) — the exact mirror of Activate:
// hand control back to the game. Flush anything still pending, restore the cinematic viewport state that
// Activate cached at +0x5c, drop the NPC text, End() the list, stop both spline linkers, and put playback
// back to 1.0. If a cut-scene was entered (+0x9e8), reverse it: give the controller back, leave the
// cut-scene camera, unfreeze and EndCutScene; fade if the finish state warrants it; and unless the list
// asked otherwise (+0x9ec) put the racer back into driving mode and restore its two camera targets.
// Finally the HUD arrow returns, force-feedback is switched off, state goes to 0, the trigger manager is
// told no script is running, m_bAnyScriptActive goes to 0, and bit 2 of this->+8 is SET -- Activate clears it.
void cEventList::DeActivate()
{
    ExecutePendingEvents();

    int viewport = RaceData()->m_players[m_racer->m_playerSlot].m_viewport;
    cCinematicDirector::Instance()->SetViewportState(viewport, m_viewportState);
    g_npcTextMgr->RemoveNPCText();
    End();

    cSplineLinker **linker = m_linkers;
    int n = 2;
    do {
        (*linker)->Stop();
        linker++;
        n--;
    } while (n != 0);

    if (m_racer->m_camera != 0)
        m_racer->m_camOneShot = 1;

    SetSpeed(1.0f);

    if (m_cutScene != 0) {
        (m_racer)->SetIgnoreControllerInputs(0);
        ((cRacerCutSceneView *)m_racer)->EnterCutSceneCamera(0);
        (m_racer)->FreezePlayer(0);
        (m_racer)->EndCutScene();

        int finish = m_finish;
        if (finish == 1 || finish == 3 || m_fadeOnEnd != 0)
            g_fadeHost->fader->DoFade(2, 0);

        if (m_restoreRacer != 0) {
            unsigned int *pf = &m_racer->m_mobile->m_objControl;
            unsigned int f = *pf;
            if ((f & 2) != 0) {
                f &= ~2;
                *pf = f;
            }
            if (m_racerMode != 2)
                ((cLegoNormalRacer *)m_racer)->SetModeDriving();
            else
                OnFootHack(m_racer);
            if (m_restoreCamera != 0) {
                ((cRacerCutSceneView *)m_racer)
                    ->SetCameraTargetA(m_cameraTargetA, 1);
                ((cRacerCutSceneView *)m_racer)
                    ->SetCameraTargetB(m_cameraTargetB, 1);
            }
        }
    }

    g_hudManager->SetHUDArrowEnabled(m_racer, 1);
    cTriggerManager::Instance()->SetFFEffectEnabled(0);
    m_state = 0;

    unsigned int *tf = &((cObject *)cTriggerManager::Instance())->m_objControl;
    unsigned int tflags = *tf;
    if ((tflags & 8) != 0) {
        tflags &= ~8;
        *tf = tflags;
        // The mirror of Activate's dead arm -- and here it is the BRANCH that is dead, not the body: the
        // `and` just cleared bit 3, so this test always succeeds and the `or` always runs.
        if ((tflags & 8) == 0) {
            tflags |= 0x2000000;
            *tf = tflags;
        }
    }

    m_bAnyScriptActive = 0;

    int ef2 = *(int *)&((cObject *)this)->m_objControl;
    if ((ef2 & 4) != 4) {
        ef2 |= 4;
        *(int *)&((cObject *)this)->m_objControl = ef2;
    }
}

#include "AnimMaster.h"   // cAnimMaster::InitAnimIntoSlot (0x004c55f0)

// OnFootHack(cLegoRacer*)  (OG 0x00480340, 0x20 bytes; PS2 OnFootHack__FP10cLegoRacer) — the on-foot counterpart of the SetModeDriving arm above:
// reach the racer's skeleton (racer->+0x1f4 -> +0x64), take its anim master (+0x1e4) and put "RUN_LOOP"
// back into slot 1. __cdecl with one argument, and its address falls inside this TU's own attested range,
// so it is a file-scope helper of Scripted Event List.cpp. Name from the PS2 call site in DeActivate.
void OnFootHack(cLegoRacer *racer)
{
    ((cLegoNormalRacer *)racer)->m_miniFig->skeleton->m_animMaster->InitAnimIntoSlot("RUN_LOOP", 1);
}

// THE FOUR INITIALISERS AT 0x00480370..0x004803e0 ARE NOT IN THIS TU -- MOVED TO
// src/events2/ScriptedEvents.cpp AT t1274.  They were placed here on the argument that the .data block
// at 0x00572f94.. is "this TU's constant block" because m_bAnyScriptActive is attested to Scripted Event
// List.cpp.  That argument is refuted: m_bAnyScriptActive has TEN .text consumers across SIX compilands
// (Pause Mode, Minifigs, Bonusgame AI, Car AI, Script Trigger, Scripted Event List), so it is an
// EXTERN, not a file-scope member, and adjacency in .data crosses a TU boundary exactly as freely as
// adjacency in .text does.  THIS TU'S OWN INITIALISER CLUSTER IS 0x0047ee40..0x0047ef40 and is
// complete: its pi+pi marker (0x0047ee40), its NoName placeholder (0x0047ee60) and its
// MF_IntoRunBlend (0x0047ee80).  A TU emits exactly ONE of each, and 0x00480370/0x00480390/0x004803b0
// are a SECOND of all three -- so they open the NEXT compiland, whose functions begin at 0x00480400
// (cSoundEvent::cSoundEvent, Scripted Events.cpp).
//
// m_bAnyScriptActive STAYS: it is written by Activate/DeActivate above, and the .data boundary between
// 0x00572f94 and 0x00572f98 mirrors the .text boundary between 0x00480340 and 0x00480370.


#include "CinematicDirector.h"      // cCinematicDirector::Instance + SetViewportReplaySpeed
#include "ScriptTriggerManager.h"   // cTriggerManager::Instance + SetFFSoundPitch (0x0047e7c0)
#include "NPCText.h"                // g_npcTextMgr + cNPCTextManager::SetTimerSpeed
#include "GameData.h"               // gpRaceData @0x0053e3c0
#include "Foyer.h"                  // g_fadeHost @0x005544a0
#include "ScreenFades.h"            // cEffectScreenFades (the fader's real class; m_speed @+0x14)

// The global replay-speed scalar the event list publishes for other systems to read.
float g_replaySpeed572b58 = 0.0f;   // 0x00572b58

// [inferred] declared-only view of cSplineLinker: this TU drives its velocity, and StartSplineLinker
// starts/stops one of the two linkers (@+0xa1c/+0xa20).
struct cSpline;          // opaque spline (passed straight through)
struct cGeneralMobile;   // opaque mobile (passed straight through)
// (cSplineLinker's view moved above cEventList::DeActivate earlier in this file.)


// cEventList::SetSpeed(float)  (OG 0x0047ff90, 0xc3; PS2 SetSpeed__10cEventListFf 0x2d8080) --
// body-confirmed. Publish a new replay speed everywhere: store it (+0xa14), retime this list's
// viewport in the cinematic director, publish the global scalar, retime every sub-event
// (+0x118, stride 0xa8, count +0x5b4), then the trigger manager's force-feedback pitch, the NPC
// text crawl, both spline linkers (+0xa1c/+0xa20 with per-linker base velocities at +0xa24/+0xa28)
// and the fade host's timer.
void cEventList::SetSpeed(float speed)
{
    m_speed = speed;
    int viewport = RaceData()->m_players[m_racer->m_playerSlot].m_viewport;
    cCinematicDirector::Instance()->SetViewportReplaySpeed(viewport, speed);
    g_replaySpeed572b58 = speed;
    for (int i = 0; i < m_numSounds; i++)
        m_sounds[i].emitter->SetSpeed(speed);
    cTriggerManager::Instance()->SetFFSoundPitch(speed);
    g_npcTextMgr->SetTimerSpeed(speed);
    int i2 = 0;
    do {
        m_linkers[i2]->SetVelocity(m_linkerSpeed[i2] * m_speed);
        i2++;
    } while (i2 < 2);
    ((cEffectScreenFades *)g_fadeHost->fader)->m_speed = speed;   // cFader is the older name of 0x00478dd0's class
}

// cEventList::StartSplineLinker(int, cGeneralMobile*, cSpline*, int, float)  (OG 0x00480140, 95B; PS2
// 0x002d82b0) -- drive spline linker `idx` (one of the two @+0xa1c/+0xa20). A non-zero velocity `v` records
// it as the linker's base velocity (@+0xa24/+0xa28) and starts the linker moving `mobile` along `spline` at
// v scaled by this list's current replay speed (+0xa14); a zero velocity stops the linker.
void cEventList::StartSplineLinker(int idx, cGeneralMobile *mobile, cSpline *spline, int a, float v)
{
    if (v != 0.0f) {
        m_linkerSpeed[idx] = v;
        m_linkers[idx]->Start(
            spline, mobile, a, v * m_speed);
        return;
    }
    m_linkers[idx]->Stop();
}

