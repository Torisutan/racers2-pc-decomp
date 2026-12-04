// Race Start.cpp — cStartLightsManager (the start-line lights sequence). PS2 twin Race Start.cpp. Anchored by
// GetObjectSize = `mov eax,0xb8; ret` (unique @0x0040f390, single vtable ref). GetObjectSize sweep.

#ifndef RACESTART_H
#define RACESTART_H

#include "Renderer.h"                 // cRenderer::UnloadTexture (0x004c0ee0)
#include "SoundInterface.h"           // cSoundInterface::GetSoundSystem + StopSound (slot 15)
#include "Object.h"                   // canonical cObject spine (non-virtual ShutDownObject 0x004a2fe0)
#include "GameLoopTimeController.h"   // cGameLoopTimeController magic-static (ctor@0x4a3810 aliases ResetTimer)
extern cRenderer *gpRenderer;          // 0x00549dfc

// gTheGameManager singleton @0x005543f8 (multi-view hand-rolled singleton — different TUs cast it to a local view,
// cf. cSavePathBuilder in Application.cpp). Canonical type is cGameManager (GameControl.h); here only its
// ReinitialiseObjectsAndManagers @0x004086e0 is needed, so a local declared-only view avoids the heavy include.
#include "GameControl.h"   // cGameManager + gTheGameManager @0x005543f8 (OBJECT, not a pointer)
struct cRaceManager;   // fwd -- the real class @0x00554474 (RaceControl.h owns it;
                       // forward-declared here to avoid an include cycle)
extern cRaceManager *g_raceMgr;   // 0x00554474

// Placeholder-virtual view of an embedded child game object: slot 0 = ??_G scalar-deleting dtor (delete),
// slot 7 = ShutDownObject. Keeps the call emitting `call [vtbl+slot*4]` without a full interface layout.
// (slot 4 named InitialiseObject 2026-08-13, tick 13q -- cStartOfRace::InitialiseObject vcalls it on the
// lights manager it has just built. Naming a placeholder virtual is layout-inert; the slot index is unchanged.)
struct cChildObjV {
    virtual void ScalarDtor(int flag);   // slot 0
    virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void InitialiseObject();     // slot 4
    virtual void v5() {} virtual void v6() {}
    virtual void ShutDownObject();       // slot 7
};

// cStartLights -- the six start-light particles, EMBEDDED in cStartLightsManager at +0x5c (vtable 0x0052f900:
// cStartLights::Render 0x0040ef50 is its slot 2). PS2 Race Start.cpp / cStartLights. Polymorphic but with a
// TRIVIAL dtor: ~cStartLightsManager (0x0040f3c0, 0xb bytes) does no vptr restore for it.
// NOTE: worklist.py proposes PC 0x004041e0 for Initialise -- that is a MIS-ATTRIBUTION (0x004041e0 is
// a 4-argument struct-copy helper, not this). The real address is 0x0040ed60, located via the callers
// of cParticleManager::GetParticle (0x004bd4f0).
struct cParticle;
struct cStartLights {
    virtual void v0() {} virtual void v1() {}
    virtual void Render();               // slot 2 (+0x08)  0x0040ef50 -- frustum-cull then submit slot 0
    virtual void v3() {}
    // slot 4 (vtable +0x10) -- reached by cStartLightsManager::End(). Slot number only; no oracle name.
    virtual void Slot10();
    cParticle *m_particles[6];           // +0x04..+0x18  light particles from gParticleManager
    int        m_numParticles;           // +0x1c  how many slots Initialise filled
    char       pad20[0x24 - 0x20];
    int        m_state;                  // +0x24  sequence state (Render draws only when 1)
    char       pad28[0x30 - 0x28];
    void Initialise();                   // 0x0040ed60 (PS2 Initialise__12cStartLightsFv 0x2b3240)
};

// Stop view of the two sound objects the manager holds at +0xa0/+0xa4: End() vcalls slot 14 (+0x38) on them
// -- the same slot cTextBox's jibber sound object is stopped through (TextBox.h cTBJibber::Stop).
// [slot name inferred; RemoveStartSounds hands the same pointers to cSoundInterface::StopSound]
struct cStartSlot38V {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {}
    virtual void s04() {} virtual void s05() {} virtual void s06() {} virtual void s07() {}
    virtual void s08() {} virtual void s09() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {}
    virtual void Slot38();   // slot 14 (vtable +0x38)
};

// cObject-derived game object (name "Start Lights Manager" @0x53eabc, ctor 0x0040f320, vtable 0x0052f8ac,
// size 0xb8, embedded cStartLights w/ vtable 0x0052f900 @+0x5c). ??_G scalar-deleting-dtor 0x0040f3a0
// (compiler-emitted); real ~cStartLightsManager 0x0040f3c0. Field names [inferred] from use.
struct cStartLightsManager : cObject {
    char           pad58[0x5c - 0x58];
    cStartLights   m_lights;             // +0x5c..+0x8b embedded light bank
    void          *m_lightSlots[3];      // +0x8c  per-light records (SetLightColour writes a colour at +0x30)
    int            m_sequence;           // +0x98  (End resets to -1)
    float          m_sequenceTimeRemaining; // +0x9c  seconds until the next light [inferred]
    cStartSlot38V *m_sounds[2];          // +0xa0/+0xa4 start-sound objects (RemoveStartSounds / End)
    char           pada8[0xac - 0xa8];
    cObject       *m_lightObject;        // +0xac  child game object (cLight embedded at +0x58, colour at +0x68)
    int            m_texture;            // +0xb0  texture handle (ShutDownObject unloads it)
    float          m_brightness;         // +0xb4  colour scale (SetLightColour)

    virtual ~cStartLightsManager();      // 0x0040f3c0
    void LoadStartSounds();              // 0x0040f7e0 (PS2 0x2b4290) -- declared-only
    // (cStartLights is declared below -- the light bank this manager owns.)
    // ADDED 2026-08-13 (tick 13q). Declared-only; the call site is a masked reloc. The descriptor type is
    // sInitCObject (Object.h), NOT a distinct "sInitStartOfRace" -- the PS2 twin of cStartOfRace::InitialiseObject
    // inlines the whole chain down to __ct__7cObjectF8eObjTypeP12sInitCObjectP12cAtomPhysics(obj, 0x900, &desc),
    // which names it. eObjType 0x900 is folded into the PC ctor.
    cStartLightsManager(sInitCObject *init);   // 0x0040f320
    int GetObjectSize();   // 0x0040f390 (PS2 cStartLightsManager::GetObjectSize) -- return 0xb8
    void ShutDownObject();                  // 0x0040f790 (vtable slot 7)
    void RemoveStartSounds();               // 0x0040fb70 — stop the two start sounds @+0xa4/+0xa0
    void Render();                          // 0x00410330 (vtable slot 12) — forward to sub-object @+0x5c
    // 0x00410090 -- ORACLE-ATTESTED (t233): `SetLightColour__19cStartLightsManagerFi18eStartLightsColour`
    // in Race Start.cpp. The old positional name `SetLightColour` and its `int on` second parameter were
    // both wrong: the body dispatches the second argument against 0 and 2, so it is an ENUM, not a flag
    // (0 = off, 2 = green, else red). The parameter TYPE stays `int` -- no placeholder enum is invented
    // here [[placeholder-enum-cast-convention]]; only the misleading spelling is fixed.
    void SetLightColour(int index, int colour);
    void End();                             // 0x00410040 cStartLightsManager::End() (ORACLE-NAMED t1080)
    float CalcCurrPossStartLinePower();     // 0x00410280
};

// cStartOfRace — the start-of-race sequence object (name "Start of Race Manager" @0x53e95c, ctor 0x00410340
// = cStartOfRace(sInitCObject*) [was written "sInitStartOfRace" -- an invented name, corrected 13q], vtable
// 0x0052f964, size 0x68; made inside cRaceManager setup, stored at
// cRaceManager+0x6c). ??_G scalar-deleting-dtor 0x00410390; real ~cStartOfRace 0x004103b0. PS2 Race Start.cpp.
struct cStartOfRace : cObject {
    int                  m_state;           // +0x58  start sequence state (End sets 6 = ended) [inferred]
    char                 pad5c[0x60 - 0x5c];
    cStartLightsManager *m_lightsMgr;       // +0x60  built by InitialiseObject
    char                 pad64[0x68 - 0x64];

    // ADDED 2026-08-13 (tick 13q). Declared-only. Its descriptor is sInitCObject, NOT the "sInitStartOfRace"
    // this header used to name in a comment -- see cStartOfRace::InitialiseObject in the .cpp for the proof.
    cStartOfRace(sInitCObject *init);       // 0x00410340 (called by cRaceManager::InitialiseObject 0x0040ba40)
    virtual ~cStartOfRace();                // 0x004103b0 (??_G 0x00410390 is compiler-emitted)
    int  GetObjectSize();                   // 0x00410380 (PS2 cStartOfRace::GetObjectSize) -- return 0x68
    void InitialiseObject();                // 0x004103c0 (vtable slot 4) — build the lights manager into +0x60

    void ShutDownObject();                  // 0x00410470 (vtable slot 7) — child @+0x60 teardown + base
    void End();                             // 0x004107b0 — mark ended (state@+0x58=6) + reset the lights mgr @+0x60
    void RestartTimersAndObjects();         // 0x004107c0 — reinit all objects/managers + reset the frame timer
};

typedef char cStartLights_size_is_0x30[(sizeof(cStartLights) == 0x30) ? 1 : -1];
typedef char cStartLightsManager_size_is_0xb8[(sizeof(cStartLightsManager) == 0xb8) ? 1 : -1];
typedef char cStartOfRace_size_is_0x68[(sizeof(cStartOfRace) == 0x68) ? 1 : -1];

#endif // RACESTART_H
