// Race Start.cpp — cStartLightsManager. PS2 twin Race Start.cpp. Backend base.

#include "GameLoopTimeController.h"
#include "RaceStart.h"
#include "LegoRacer.h"
#include "RaceControl.h"   // cRaceManager (g_raceMgr->m_restartArg)
#include "Particles.h"     // cParticle fields written by cStartLights::SetupLights
#include "CheckPoint.h"    // selected checkpoint polygon centre
#include "RaceData.h"      // game mode / track offsets
#include "PoolConstants.h"
#include <math.h>

void operator delete(void* p);                  // 0x004a41b0

int CmdLine_HasArg(char *arg);                   // 0x004b4a60 [inferred PC name]
int CmdLine_GetArgValue(char *arg, char *out, int outsize); // 0x004b4a80 [inferred PC name]

// Start-light timing and power constants [names inferred].
static const float kStartScriptDelay = 0.0f;          // 0x0052f7b8
static const float kStartCountdownDelay = 5.0f;       // 0x0052f7bc, 2 seconds in PAL
static const float kStartLightInterval = 0.8f;       // 0x0052f7c0
static float kStartGreenDuration = 4.0f;             // 0x0052f7c4
static float kStartFadeDuration = 2.0f;              // 0x0052f7c8
static const float kStartReleaseDuration = 2.0f;      // 0x0052f7cc
static const float kStartLinePowerWindow = 0.25f;    // 0x0052f7d0
static const float kMaxStartLinePower = 1.0f;        // 0x0052f7d4
static const float kMinStartLinePower = 0.25f;       // 0x0052f7d8
static float kStartLightIntensity = 5.0f;              // 0x0052f7e0
static const float kIdealStartTime = 3.0f * kStartLightInterval - kStartLightInterval;  // 0x0055e240
static const float kInvStartLinePowerWindow = 1.0f / kStartLinePowerWindow;             // 0x0055e1b8

// cStartLightsManager::~cStartLightsManager()  (OG 0x0040f3c0, 0x0b bytes) — vtable 0x0052f8ac store + jmp
// ~cObject (0x004a2ed0), compiler-emitted from the empty body on the real cObject subclass. cStartLights (the
// embedded +0x5c bank) has a trivial dtor, so no second vptr store. ??_G 0x0040f3a0 is compiler-generated.
cStartLightsManager::~cStartLightsManager()
{
}

// cStartOfRace::cStartOfRace(sInitStartOfRace*) (PC 0x00410340, PAL 0x002b4f00)
cStartOfRace::cStartOfRace(sInitStartOfRace *init)
    : cObject(eObjType(9), init, 0), m_state(6), m_elapsedTime(0.0f), m_lightsMgr(0)
{
}

// cStartOfRace::~cStartOfRace()  (OG 0x004103b0, 0x0b bytes) — vtable 0x0052f964 store + jmp ~cObject, from the
// empty body. ??_G 0x00410390 is compiler-generated.
cStartOfRace::~cStartOfRace()
{
}

// cStartLightsManager::ShutDownObject()  (OG 0x0040f790, 0x47 bytes; vtable slot 7) — run the cObject base
// teardown, then if the embedded child game object @+0xac exists shut it down (slot 7) and delete it (slot 0),
// null the slot, and finally free the manager's texture handle @+0xb0 via the renderer.
void cStartLightsManager::ShutDownObject()
{
    cObject::ShutDownObject();                        // cObject::ShutDownObject 0x004a2fe0 (non-virtual)
    if (m_lightObject != 0) {
        m_lightObject->objSlot7();                    // virtual ShutDownObject (slot 7)
        delete m_lightObject;                         // null test + slot 0 (scalar deleting dtor, flag 1)
        m_lightObject = 0;
    }
    gpRenderer->UnloadTexture(m_texture, 1);
}

// cStartLightsManager::RemoveStartSounds()  (OG 0x0040fb70, 0x4b bytes) — fetch the sound system, then for
// each of the two live start-sound handles (@+0xa4, @+0xa0) stop it (cSoundInterface slot 15) and null it.
void cStartLightsManager::RemoveStartSounds()
{
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    cStartSlot38V *h = m_sounds[1];
    if (h != 0) {
        ss->StopSound((int)h);
        m_sounds[1] = 0;
    }
    h = m_sounds[0];
    if (h != 0) {
        ss->StopSound((int)h);
        m_sounds[0] = 0;
    }
}

// cStartLightsManager::Render()  (OG 0x00410330, 9 bytes; vtable slot 12) — tail-call the embedded
// sub-object's render entry (sub-object @+0x5c, its vtable slot 2).
void cStartLightsManager::Render()
{
    cStartLights *lights = &m_lights;
    lights->Render();
}

// cStartLightsManager::End()  (OG 0x00410040, 0x4d bytes, ends 0x0041008d then THREE `90`) -- put
// every start light back to its off state and quiet the two attached objects.
//
// THE FIRST CALL LEAVES ecx ALONE (the 32b/32c shape): `push esi` / `mov esi,ecx` / two `push 0` / the -1
// store / `call` -- ecx is still the entry `this`, so only the SECOND and THIRD calls reload it with
// `mov ecx,esi`. The `-1` store into +0x98 is SCHEDULED BETWEEN the argument pushes and the call; that is
// MSVC filling a slot, not a source-order statement, so the store is written FIRST.
//
// Arguments push right-to-left, so `push 0` / `push 1` is (1, 0): the light INDEX comes first and runs
// 0, 1, 2.
//
// THE +0x5c DISPATCH IS AN EMBEDDED SUB-OBJECT (the 31y tell): `lea ecx,[esi+0x5c]` with the vtable read
// from `[esi+0x5c]` ITSELF. The +0xa0/+0xa4 dispatches are the opposite -- `mov ecx,[esi+0xa0]` then
// `mov edx,[ecx]` -- so those fields hold POINTERS.
void cStartLightsManager::End()
{
    m_sequence = -1;
    SetLightColour(0, 0);
    SetLightColour(1, 0);
    SetLightColour(2, 0);
    cStartLights *lights = &m_lights;
    lights->Shutdown();
    m_sounds[0]->Slot38();
    m_sounds[1]->Slot38();
}

#include "Lighting.h"   // cLight::SwitchLight 0x004bed30 (oracle-attested, byte-DONE in src/lighting)

// The 16-byte four-float colour this function builds. TU-LOCAL and SIZE-ONLY: the four floats are forced
// by the four dword stores and the four `fmul`s in the tail, and nothing here claims what the fields are
// called. **`cRGBA` is NOT this type -- it is four BYTES (33y/34n: do not bind to the nearest-looking
// type). `Quaternion` in Maths.h is a float4 but it is a ROTATION, not a colour.**
struct sStartColour { float a, b, c, d; };

// The OG copies the temporary out with FOUR PLAIN DWORD MOVES through eax/ecx/edx. Writing `col = tmp;`
// makes VC6 emit a `rep movsd` and burn edi as the scratch (measured: an extra `push edi` the OG has not
// got). Element copies off the two bases are the 34i shape and keep the integer moves.
#define COPY16(D, S)                                    \
    ((int *)&(D))[0] = ((const int *)&(S))[0];          \
    ((int *)&(D))[1] = ((const int *)&(S))[1];          \
    ((int *)&(D))[2] = ((const int *)&(S))[2];          \
    ((int *)&(D))[3] = ((const int *)&(S))[3];

// 0x004bee30 -- a __thiscall on the child game object, taking no arguments, called only on the two "lit"
// paths. UNROWED and referenced nowhere else in the tree, so it is DECLARED-ONLY here by address (33c).
void ChildApply_4bee30(cChildObjV *child);

// cStartLightsManager::SetLightColour(int index, eStartLightsColour colour)  (OG 0x00410090, 0x1ea bytes;
// `ret 8` at 0x00410277 then SIX `90`).
// **ORACLE-ATTESTED**: LR2.MAP `SetLightColour__19cStartLightsManagerFi18eStartLightsColour` in Race
// Start.cpp. RENAMED t233 -- the header's old positional name `SetLightColour` and its `int on` second
// parameter are both gone. **The parameter is an ENUM, not a flag** (the body dispatches on it against 0
// and 2); its TYPE remains `int` because no attested enum spelling is available to declare. The rename
// was found by the t233 fix to audit_header_vs_ledger.py, which until then could not bind an address
// written in the comment ABOVE a declaration to the name on it.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) THE COLOUR IS A LOCAL, NOT AN ARGUMENT. Following its address across the `push` shows the only
//      callee (SwitchLight) takes one pushed int, and the shared tail READS the block back.
//  (2) colour 0 = OFF: dim {0.1,0.1,0.1}, SwitchLight(0), and NO ChildApply call.
//      colour 2 = green {0,1,0}; anything else = red {1,0,0}. Both lit arms also write the SAME colour at
//      5.0f into the child at +0x68, then ChildApply + SwitchLight(1). 0x0052f7e0 was READ: 5.0f.
//  (3) THE TAIL SCALES ALL FOUR COMPONENTS by the manager's float at +0xb4 and stores them through
//      `[this + index*4 + 0x8c] + 0x30`, after a null guard on the array slot. The scale is held on the
//      x87 stack across all four multiplies and popped with a bare `fstp st0`.
void cStartLightsManager::SetLightColour(int index, int colour)
{
    // **DO NOT HOIST THE CHILD POINTER (32f).** The OG keeps `this` in esi and re-reads `[esi+0xac]`
    // inside each arm. Hoisting it into a local costs a SECOND register for `this` -- measured as an
    // extra `push edi` / `mov edi,ecx` / `mov esi,[edi+0xac]` at the top, and it shifted every later
    // frame offset. 34e's caveat applies in reverse here: read WHERE the OG re-reads, and it does.
    char *t = (char *)this;
    sStartColour col;

    // **THE COLOUR IS BUILT IN A TEMPORARY AND THEN COPIED (34l/34n).** The OG's frame is `sub esp,0x20` =
    // TWO 16-byte slots, and every constant is stored into the temporary at [esp+0x14..0x20] and read
    // straight back out into the real local at [esp+4..0x10]. Assigning `col`'s members directly gives one
    // slot and half the instructions -- measured at 12.6% with `sub esp,16`.
    sStartColour tmp;
    if (colour == 0) {
        tmp.a = 0.1f;
        tmp.b = 0.1f;
        tmp.c = 0.1f;
        *(int *)&tmp.d = colour;
        COPY16(col, tmp)
        ((cLight *)(*(char **)(t + 0xac) + 0x58))->SwitchLight(0);
    } else {
        sStartColour *lit = (sStartColour *)(*(char **)(t + 0xac) + 0x68);
        if (colour == 2) {
            tmp.a = 0.0f;  tmp.b = 1.0f;  tmp.c = 0.0f;  *(int *)&tmp.d = 0;
            COPY16(col, tmp)
            tmp.a = 0.0f;  tmp.b = 5.0f;  tmp.c = 0.0f;  tmp.d = 0.0f;
            COPY16(*lit, tmp)
        } else {
            tmp.a = 1.0f;  tmp.b = 0.0f;  tmp.c = 0.0f;  *(int *)&tmp.d = 0;
            COPY16(col, tmp)
            tmp.a = 5.0f;  tmp.b = 0.0f;  tmp.c = 0.0f;  tmp.d = 0.0f;
            COPY16(*lit, tmp)
        }
        ChildApply_4bee30(*(cChildObjV **)(t + 0xac));
        ((cLight *)(*(char **)(t + 0xac) + 0x58))->SwitchLight(1);
    }

    char *slot = *(char **)(t + index * 4 + 0x8c);
    if (slot != 0) {
        float s = *(float *)(t + 0xb4);
        sStartColour *dst = (sStartColour *)(slot + 0x30);
        col.a *= s;  dst->a = col.a;
        col.b *= s;  dst->b = col.b;
        col.c *= s;  dst->c = col.c;
        col.d *= s;  dst->d = col.d;
    }
}

// cStartLightsManager::CalcCurrPossStartLinePower()  (OG 0x00410280, PAL 0x002b4db0)
float cStartLightsManager::CalcCurrPossStartLinePower()
{
    if (m_sequence == -1)
        return -1.0f;
    if (m_sequence >= 4)
        return 0.0f;
    if (m_sequence == 0)
        return -1.0f;

    float offset = (m_sequence - 1) * kStartLightInterval
                 + (kStartLightInterval - m_sequenceTimeRemaining) - kIdealStartTime;
    if (offset < -kStartLinePowerWindow)
        return -1.0f;
    if (offset > kStartLinePowerWindow)
        return 0.0f;

    return (kMaxStartLinePower - kMinStartLinePower)
         * (kStartLinePowerWindow - (float)fabs(offset)) * kInvStartLinePowerWindow
         + kMinStartLinePower;
}

// cStartOfRace::ShutDownObject()  (OG 0x00410470, 0x21 bytes; vtable slot 7) — shut down the child object
// @+0x60 (slot 7), then delete it if non-null (slot 0), then run the cObject base teardown.
void cStartOfRace::objSlot7()
{
    m_lightsMgr->objSlot7();                  // virtual ShutDownObject (slot 7, unconditional)
    delete m_lightsMgr;                       // null test + slot 0 (scalar deleting dtor)
    cObject::ShutDownObject();
}

// cStartLightsManager::UpdateObject(float), PC 0x0040fdd0, PAL 0x002b4980.
int cStartLightsManager::objSlot6(float dt)
{
    m_brightness = 1.0f;
    if (m_coloursInitialised == 0) {
        cCheckPointSupervisor *checkPoints = g_raceMgr->m_checkPoints;
        if (checkPoints == 0)
            return 0;
        m_checkPoint = checkPoints->m_checkPoints[checkPoints->m_lapCheckPoint - 1];
        SetLightColour(0, 0);
        SetLightColour(1, 0);
        SetLightColour(2, 0);
        m_coloursInitialised = 1;
    }

    if (m_sequence == -1 || m_sequence == 6) {
        m_brightness = 0.0f;
        m_lights.m_brightness = 0.0f;
        m_lights.Update();
        return 0;
    }

    dt = m_sequenceTimeRemaining - dt;
    m_sequenceTimeRemaining = dt;
    if (!(dt > 0.0f)) {
        m_sequence++;
        m_sequenceTimeRemaining = kStartLightInterval;
        cStartSlot38V *sound = 0;
        switch (m_sequence) {
        case 1:
            sound = m_sounds[0];
            SetLightColour(0, 1);
            break;
        case 2:
            sound = m_sounds[0];
            SetLightColour(1, 1);
            break;
        case 3:
            sound = m_sounds[0];
            SetLightColour(2, 1);
            break;
        case 4:
            sound = m_sounds[1];
            SetLightColour(0, 2);
            SetLightColour(1, 2);
            SetLightColour(2, 2);
            m_sequenceTimeRemaining = kStartGreenDuration;
            break;
        case 5:
            m_sequenceTimeRemaining = kStartFadeDuration;
            break;
        case 6:
            m_brightness = 0.0f;
            static_cast<cPointLight *>(m_lightObject)->SwitchLight(0);
            break;
        }
        if (sound != 0)
            sound->Play();
    } else if (m_sequence == 5) {
        sColour colour;
        colour.r = 0.0f;
        colour.b = 0.0f;
        colour.a = 0.0f;
        m_brightness = g_one52f2d0 / kStartFadeDuration * dt * kStartLightIntensity;
        colour.g = m_brightness;
        static_cast<cPointLight *>(m_lightObject)->m_diffuse = colour;
        static_cast<cPointLight *>(m_lightObject)->SetLightInfo();
        m_brightness /= kStartLightIntensity;
        SetLightColour(0, 2);
        SetLightColour(1, 2);
        SetLightColour(2, 2);
    }
    m_lights.m_brightness = m_brightness;
    m_lights.Update();
    return 1;
}

// cStartOfRace::UpdateObject(float) (PC 0x004104a0, PAL 0x002b52e0).
int cStartOfRace::objSlot6(float dt)
{
    int result = 1;
    int i;
    switch (m_state) {
    case 0:
        for (i = 0; i < gpRaceData->m_numRacers; ++i) {
            cLegoRacer *racer = gpRaceData->m_racers[i];
            racer->SetIgnorePlayerInputs(0);
            racer->StopPlayerMoving(1);
        }
        m_lightsMgr->Begin(0);
        m_elapsedTime = 0.0f;
        m_state = 1;
        break;

    case 1:
        m_elapsedTime += dt;
        if (m_elapsedTime >= kStartScriptDelay) {
            gTheGameManager.SetCamerasActive();
            m_elapsedTime = 0.0f;
            if (g_raceMgr->m_restartArg) {
                m_state = 3;
                RestartTimersAndObjects();
            } else {
                m_script = GetStartOfRaceScript();
                if (m_script) {
                    m_script->Activate(gpRaceData->m_racers[0], 1);
                    m_state = 2;
                } else {
                    m_state = 3;
                    RestartTimersAndObjects();
                }
            }
        }
        break;

    case 2:
        if (!m_script->IsRunning()) {
            for (i = 0; i < gpRaceData->m_numRacers; ++i) {
                if (gpRaceData->m_racers[i]->m_camera)
                    gpRaceData->m_racers[i]->m_camOneShot = 1;
            }
            m_state = 3;
            RestartTimersAndObjects();
        }
        break;

    case 3:
        m_elapsedTime += dt;
        if (m_elapsedTime >= kStartCountdownDelay) {
            m_lightsMgr->Begin(1);
            m_state = 4;
            m_elapsedTime = 0.0f;
            for (i = 0; i < gpRaceData->m_numRacers; ++i)
                gpRaceData->m_racers[i]->StartSequenceInitiated();
        }
        break;

    case 4:
        for (i = 0; i < gpRaceData->m_numRacers; ++i) {
            cLegoRacer *racer = gpRaceData->m_racers[i];
            if (racer->m_startLinePower == 0.0f) {
                if (racer->GetControlData(0)->m_buttons[1] & 1)
                    racer->m_startLinePower = m_lightsMgr->CalcCurrPossStartLinePower();
            } else if (!(racer->GetControlData(0)->m_buttons[1] & 1)) {
                racer->m_startLinePower = 0.0f;
            }
        }
        if (m_lightsMgr->m_sequence >= 4) {
            for (int j = 0; j < gpRaceData->m_numRacers; ++j) {
                gpRaceData->m_racers[j]->FreezePlayer(0);
                cLegoRacer *racer = gpRaceData->m_racers[j];
                if (racer->m_startLinePower > 0.0f)
                    racer->TurboBoost(racer->m_startLinePower);
            }
            m_elapsedTime = 0.0f;
            m_state = 5;
        }
        break;

    case 5:
        m_elapsedTime += dt;
        if (m_elapsedTime > kStartReleaseDuration)
            m_state = 6;
        break;

    case 6:
        result = 0;
        break;
    }
    return result;
}

// cStartOfRace::End()  (OG 0x004107b0, 0xf bytes) — mark the race ended (state @+0x58 = 6) then tail-call the
// lights manager's (@+0x60) light-reset (End(), 0x00410040).
void cStartOfRace::End()
{
    m_state = 6;
    m_lightsMgr->End();
}

// cStartOfRace::RestartTimersAndObjects()  (OG 0x004107c0, 0x4d bytes) — reinitialise every game object/manager,
// then reset the fixed-timestep frame timer to the start-of-race's seed (@+0x60 of the race manager). The timer
// is a function-local static whose one-time construction (ctor aliases ResetTimer(0)) emits the MSVC magic-static
// guard + atexit(dtor) registration.
void cStartOfRace::RestartTimersAndObjects()
{
    (&gTheGameManager)->ReinitialiseObjectsAndManagers();
    int seed = g_raceMgr->m_restartArg;                     // (*0x00554474) field @+0x60
    GetLoopTimeController().ResetTimer(seed);
}

// cStartOfRace::GetStartOfRaceScript() (PC 0x00410810, PAL 0x002b57f0).
cEventList *cStartOfRace::GetStartOfRaceScript()
{
    if (CmdLine_HasArg("/script")) {
        char script[16];
        CmdLine_GetArgValue("/script", script, sizeof(script) - 1);
        return cEventList::GetEventList(script);
    }

    switch (gpRaceData->m_gameMode) {
    case 6:
        if (gpRaceData->m_track == 5) {
            if (!gTheGameManager.m_storyMgr->HasBossBeenDefeated(gpRaceData->m_world))
                return cEventList::GetEventList("boss_intro");
        } else {
            return cEventList::GetEventList("standard_intro");
        }
        break;
    case 8:
        return cEventList::GetEventList("demo_intro");
    }
    return 0;
}

// cStartLightsManager::GetObjectSize()  (OG 0x0040f390; PS2 cStartLightsManager::GetObjectSize) -- object size.
int cStartLightsManager::GetObjectSize()
{
    return 0xb8;
}

// cStartOfRace::GetObjectSize()  (OG 0x00410380; PS2 cStartOfRace::GetObjectSize) -- object size 0x68.
// ICF/COMDAT-folded body: the identical `mov eax,0x68;ret` for cScreenPrint (screenprint.cpp) folds onto
// this PC address; the linker kept THIS (Race Start.cpp) copy — the fold body sits directly above the
// cStartOfRace scalar-deleting/real dtors at 0x00410390/0x004103b0. cScreenPrint recorded as an alias.
int cStartOfRace::GetObjectSize()
{
    return sizeof(*this);
}

#include "Particles.h"   // gParticleManager @0x0067a318 (VALUE global) + cParticleManager::GetParticle

// cStartLights::Initialise()  (OG 0x0040ed60, 0x4a; PS2 Initialise__12cStartLightsFv 0x2b3240) --
// body-confirmed. Fill the six light slots (+0x04..+0x18) from the particle pool, stopping early if the
// pool runs dry; record how many were obtained at +0x1c, zero any slots not filled, and clear the
// sequence state at +0x24. The particle is stored BEFORE the null test, matching the OG.
void cStartLights::Initialise()
{
    int  i = 0;
    cParticle **p = m_particles;
    do {
        if (*p == 0) {
            cParticle *got = gParticleManager.GetParticle();
            *p = got;
            if (got == 0)
                break;
        }
        i++;
        p++;
    } while (i < 6);
    m_numParticles = i;
    for (int k = i; k < 6; k++)
        m_particles[k] = 0;
    m_state = 0;
}

// cStartLights::Update() (PC 0x0040edb0, PAL 0x002b32e0). The PAL twin gates on all six
// particles, rounds and clamps the brightness byte, then lights the pair selected by the
// containing manager's sequence; the final three sequence values light all six red.
int cStartLights::Update()
{
    if (m_numParticles > 5) {
        float blue = m_brightness * 255.0f;
        if (blue > 0.0f) blue += 0.49999f; else blue -= 0.49999f;
        unsigned blueByte = (unsigned)blue;
        if ((blueByte & 0x80000000) != 0) blueByte = 0;
        else if (blueByte > 255) blueByte = 255;
        unsigned blueTint = ((blueByte * 0xff) >> 8) * 0x01010000;

        float red = m_brightness * 255.0f;
        if (red > 0.0f) red += 0.49999f; else red -= 0.49999f;
        unsigned redByte = (unsigned)red;
        if ((redByte & 0x80000000) != 0) redByte = 0;
        else if (redByte > 255) redByte = 255;
        unsigned redTint = (((redByte * 0xff) >> 8) << 8) |
                           (((redByte * 0xff) >> 8) << 24);

        switch (m_manager->m_sequence) {
        case 0: break;
        case 1: m_particles[0]->m_tint = blueTint; m_particles[1]->m_tint = blueTint; break;
        case 2: m_particles[2]->m_tint = blueTint; m_particles[3]->m_tint = blueTint; break;
        case 3: m_particles[4]->m_tint = blueTint; m_particles[5]->m_tint = blueTint; break;
        case 4:
        case 5:
        case 6:
            m_particles[0]->m_tint = redTint; m_particles[1]->m_tint = redTint;
            m_particles[2]->m_tint = redTint; m_particles[3]->m_tint = redTint;
            m_particles[4]->m_tint = redTint; m_particles[5]->m_tint = redTint;
            break;
        }
    }
    return 1;
}

// cStartLights::SetupLights() (PC 0x0040f0e0, PAL 0x002b3970).
// Place each available light particle around the selected lap checkpoint. The local offsets
// are transformed by that checkpoint's physics rotation matrix before adding its polygon centre.
void cStartLights::SetupLights()
{
    cStartLightsManager *manager = m_manager;
    int material = manager->m_texture;
    float lateral = 0.3f;
    float depth = -2.6f;
    if (gpRaceData->m_mode == 3 && gpRaceData->m_track == 5) {
        lateral = 2.4f;
        depth = -1.3f;
    }

    cCheckPoint *checkpoint = manager->m_checkPoint;
    Vector centre = checkpoint->m_polygon.centre;
    Matrix rotation = *checkpoint->m_physics->GetRotationMat();
    if (0 < m_numParticles) {
      for (int i = 0; i < m_numParticles; ++i) {
        float y = (i & 1) == 0 ? lateral + 0.6f : lateral - 0.6f;
        float x = 0.0f;
        if (i < 2) x = -2.0f;
        if (i > 3) x += 2.0f;
        Vector offset(x, y, depth);
        offset *= rotation;
        cParticle *particle = m_particles[i];
        if (particle != 0) {
            sParticleTex sprite;
            sprite.handle = material;
            sprite.u0 = 0.0f;
            sprite.v0 = 1.0f;
            sprite.u1 = 1.0f;
            sprite.v1 = 0.0f;
            particle->m_tint = 0;
            particle->m_pos = centre;
            particle->m_pos += offset;
            particle->m_f38 = 1.2f;
            particle->m_f3c = 1.2f;
            particle->m_tex = sprite;
            particle->m_mode = eTransparencyType(4);
            particle->m_depthBias = -0.001f;
        }
      }
    }
    m_state = 1;
}

// cStartLights::RenderDirectly(void*)  (PC 0x0040f010, PAL 0x002b3830)
void cStartLights::RenderDirectly(void *)
{
    cParticle **slot = m_particles;
    if (*slot != 0) {
        gpRenderer->SetRenderPipeline(RENDER_PIPELINE_BEGIN_PARTICLES);
        cParticle *lead = *slot;
        float size = lead->m_size;
        float scale = lead->m_f38;
        gpRenderer->SetupParticleRendering(lead->m_tex.handle, lead->m_mode,
                                           scale, size);
        for (int i = 0; i < m_numParticles; ++i, ++slot) {
            if (*slot != 0)
                gpRenderer->RenderParticle(**slot);
        }
        gpRenderer->SetRenderPipeline(RENDER_PIPELINE_END_PARTICLES);
    }
}

// cStartLights::Shutdown()  (PC 0x0040f0a0, PAL 0x002b3900)
void cStartLights::Shutdown()
{
    cParticle **slot = m_particles;
    for (int i = 0; i < m_numParticles; ++i, ++slot) {
        gParticleManager.FreeParticle(*slot);
        *slot = 0;
    }
    m_numParticles = 0;
}

#include "CullingPlanes.h"   // IsSphereInside -- INLINED at every PC call site (proven byte-exact 15u)

// gCurrentCamera (0x00679ef0) is declared with a different pointer type in almost every TU that touches
// it, so CullingPlanes.h deliberately takes the camera as a parameter; this TU keeps its own extern.
extern char *gCurrentCamera;   // 0x00679ef0

// cStartLights::Render()  (OG 0x0040ef50, 0xb7; vtable 0x0052f900 slot 2) -- draw the light bank once
// the sequence is armed, all six slots are live, and the bank survives the camera frustum cull.
//
// SIZE: the cached linear sweep DESYNCS here (it starts 1 byte in). Resolved BY HAND, no re-slice: the
// 64 listed instructions account for 0xb6 of 0xb7, and the epilogue pops FOUR registers (edi/esi/ebx/ecx)
// against only three pushes -- so the missing leading byte is `51 push ecx`, the 1-byte MSVC idiom that
// allocates the single 4-byte stack local this body uses at [esp+12]. pc_size 0xb7 is CORRECT.
//
// SHAPES PINNED FROM --dump-og (branch targets computed by hand from the displacements):
//  (1) FOUR early returns -- state != 1, null slot, count != 6, and the depth guard -- ALL jump to the
//      SAME offset 0xb2, the shared epilogue. Written as four plain `return`s.
//  (2) THE 4-BYTE STACK LOCAL EXISTS ONLY TO CONVERT THE KEY: `mov [esp+12],ebx` then `fild [esp+12]`.
//      That is what `(float)key` costs on VC6 -- int-to-float goes through memory (28c lever).
//  (3) THE CULL LOOP IS IsSphereInside INLINED. Its cursor bias (`lea ecx,[eax+80]`, negative
//      displacements, `lea eax,[ecx-80]` to un-bias) is NOT written here -- 15u measured writing it
//      INERT, VC6 canonicalises straight back to this form. Do not "fix" it.
//  (4) `-radius` folds to the constant at 0x0052f8a0, which ROUND-TRIPS FROM THE IMAGE AS -10.0f -- so
//      the cull radius is a natural 10.0f. (Note: src/circularthing/CircularThing.cpp names this same
//      address `g_ctRound52f8a0 (= 0.49999f)`; that local name is WRONG.)
//  (5) The cull's position argument is RE-DERIVED from slot 0 (`mov edx,[edi+4]` / `add edx,16` appear a
//      SECOND time), never cached across the GetZOrder call.
void cStartLights::Render()
{
    if (*(int *)((char *)this + 0x24) != 1)
        return;
    void *lead = *(void **)((char *)this + 4);
    if (lead == 0)
        return;
    int key = gpRenderer->GetZOrder((const Vector *)((char *)lead + 16));
    if (*(int *)((char *)this + 0x1c) != 6)
        return;
    if ((float)key + 10.0f <= 0.1f)
        return;
    if (!IsSphereInside(10.0f, gCurrentCamera,
                        (const Vector *)((char *)*(void **)((char *)this + 4) + 16)))
        return;
    gpRenderer->device->DrawBatch(4, 0, this, key);
}

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// The runtime-filled .data owner-name buffer at 0x00553888 — NOT a string literal (it lives in .data and is
// non-printable at rest). cCheckPointSupervisor::InitialiseObject 0x004bc050 passes the same buffer.
extern char g_ownerName553888[];   // 0x00553888

// cStartOfRace::InitialiseObject()  (OG 0x004103c0, 0xae bytes; PS2 0x2b4ff0, vtable slot 4) — first time
// through, build the start-lights manager into +0x60. Initialise the base, dispatch the lights manager's
// InitialiseObject (slot 4), then set its persistent flag (0x400000).
//
// SIZE 0xae RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x0041046d, two `90` bytes, next function
// ShutDownObject at the 16-byte-aligned 0x00410470.
//
// The lights manager receives a separate 0x34-byte descriptor. Both builds copy the packed control
// word and two String24 objects before passing the copy to the child constructor.
//
// The head is 2 here — the twin's cObjectControl args are (1,0,0,0,0,0,0), constant-folded by VC6 to a
// single immediate store, exactly as in 13p (where (0,0,0,0,0,0,0) folded to 0).
void cStartOfRace::objSlot4()
{
    if ((m_objControl & 0x800000) == 0) {
        sInitCObject init(2, String24("Start Lights Manager"), String24(g_ownerName553888));
        sInitCObject arg = init;
        void *mem = ::operator new(0xb8);
        cStartLightsManager *mgr = mem ? new (mem) cStartLightsManager(&arg) : 0;
        m_lightsMgr = mgr;
    }
    cObject::InitialiseObject();                    // cObject::InitialiseObject 0x004a2f10
    m_lightsMgr->objSlot4();                        // manager vtable slot 4 (InitialiseObject)
    {
        unsigned int *f = &m_lightsMgr->m_objControl;
        *f = (*f & 0xffbfffff) | 0x400000;
    }
}
