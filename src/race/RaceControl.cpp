// Race Control.cpp — cRaceManager. PS2 twin Race Control.cpp / cRaceManager. Backend base.

#include "RaceControl.h"
#include "Overlay.h"     // cTextString::Free (0x004b3920)
#include "LegoRacer.h"   // cLegoRacer::FreezePlayer 0x004496a0 (behind the cRaceStopRacerView vtable view)
#include "GameControl.h"
#include "ControlData.h"
#include "DemoMode.h"
#include "FileName.h"
#include "GameLoopTimeController.h"
#include "GenMobile.h"
#include "Hud.h"
#include "InputManager.h"
#include "LapTimer.h"
#include "NetworkControl.h"
#include "ScreenFades.h"
#include "Secondaries.h"
#include "SecondaryEffectsManager.h"
#include <string.h>

int CmdLine_HasArg(char *arg);                  // 0x004b4a60

void operator delete(void* p);                  // 0x004a41b0

// cCredits::Stop()  (OG 0x004086a0, 0x3f; PS2 Stop__8cCreditsFv 0x2b26f0) — if the credits are running, free
// each of the `count` line text-strings, then clear the active flag and the count.
void cCredits::Stop()
{
    if (activeFlag != 0) {
        cTextString **p = lines;
        for (int i = 0; i < count; i++) {
            (*p)->Free();
            p++;
        }
        activeFlag = 0;
        count = 0;
    }
}

// cRaceManager::~cRaceManager()  (OG 0x0040ba30, 0x0b bytes) — vtable 0x0052f740 store + jmp ~cObject
// (0x004a2ed0), compiler-emitted from the empty body on the real cObject subclass. ??_G 0x0040ba10 is
// compiler-generated from the virtual dtor.
cRaceManager::~cRaceManager()
{
}

// cRaceManager::GetObjectSize()  (OG 0x0040ba00; PS2 cRaceManager::GetObjectSize) -- the object size.
int cRaceManager::GetObjectSize()
{
    return 0x7c;
}

// cRaceManager::ShutDownObject()  (OG 0x0040baf0, 0x2c bytes; PS2 0x2ab590) -- tear down the
// sub-object @+0x6c (Cleanup() then the deleting-dtor with flag 1), null it, then chain to the
// cObject base ShutDownObject.
void cRaceManager::ShutDownObject()
{
    if (m_startOfRace != 0) {
        m_startOfRace->objSlot7();                          // virtual ShutDownObject (vtbl +0x1c)
        delete m_startOfRace;                               // null test + vtbl slot 0, flag 1
        m_startOfRace = 0;
    }
    cObject::ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// 0x0040bb20, PAL 0x002ab600. PC additionally loads and saves ControlData.dat.
int cRaceManager::objSlot6(float dt)
{
    m_elapsedTime += dt;
    cCredits *credits = gTheGameManager.m_credits;

    switch (m_state) {
    case 0: {
        gTheGameManager.m_secondaryFxMgr->m_effect->ScreenFade(2, 1.0f);
        const int gameMode = gpRaceData->m_gameMode;
        m_checkPoints->m_numLaps = gpRaceData->m_numLaps;
        m_checkPoints->m_wrapLaps = gameMode == 5;
        m_racer = 0;
        g_mobileReplayChecker.SetMobileReplayCheckerMode(m_restartArg == 0 ? 1 : 2);
        if (CmdLine_HasArg("/loadcontroldata")) {
            g_controlInterface->LoadControlData(0, sFileName("ControlData.dat"));
            m_restartArg = 1;
        }
        if (m_restartArg == 0 && gpRaceData->m_gameMode == 6)
            gTheGameManager.m_storyMgr->SetStoryRaceDifficulty();

        GetLoopTimeController().ResetTimer(m_restartArg);
        gTheGameManager.ReinitialiseObjectsAndManagers();
        SetCinematicsEnabled(m_restartArg != 0 || gpRaceData->m_gameMode == 8);
        if (gpRaceData->m_mode == 2)
            g_netManager->SetBroadcastingControlData(1);

        int i;
        for (i = 0; i < gpRaceData->m_numRacers; i++) {
            gTheGameManager.SetHumanInputRecorded(gpRaceData->m_racers[i], m_restartArg == 0);
            gpRaceData->m_racers[i]->SetIgnoreControllerInputs(0);
        }
        for (i = 0; i < gpRaceData->m_numRacers; i++) {
            if (gpRaceData->m_racers[i]->m_racerControl == 1)
                gTheGameManager.m_hudMgr->StartHUDOfMode7(gpRaceData->m_racers[i]);
        }

        cSoundInterface::GetSoundSystem(1)->MasterPauseSounds(0);
        gTheGameManager.PlayMusic(1, gpRaceData->m_track == 5 ? 3 : 1);
        m_startOfRace->m_state = 0;
        m_startOfRace->m_elapsedTime = 0.0f;
        m_state = 1;
        m_elapsedTime = 0.0f;
        m_checkPoints->ResetTimers();
        GetLoopTimeController().ResetTimer(m_restartArg);
        break;
    }

    case 1:
        if (m_startOfRace->m_state == 5) {
            if (m_restartArg == 0 && gpRaceData->m_gameMode != 8)
                g_inputManager->Reset(1);
            m_checkPoints->ResetTimers();
            m_checkPoints->StartTimers();
            m_elapsedTime = 0.0f;
            m_state = gpRaceData->m_gameMode == 8 ? 3 : 2;
            gTheGameManager.PlayMusic(1, gpRaceData->m_track == 5 ? 4 : 2);
        }
        break;

    case 2: {
        AdjustDynamicCatchup();
        if (gpRaceData->m_gameMode == 5 && (gpRaceData->m_racers[0]->m_checkPointInfo->m_flags & 4)) {
            float lastLap = gpRaceData->m_racers[0]->m_checkPointInfo->m_timer->m_lastLap;
            sBestTime *best = gpGameData->m_bestTimes.GetBestLapTime(gpRaceData->m_world, gpRaceData->m_track);
            if (best->time < 0.0f || lastLap < best->time) {
                sBestTime record;
                memcpy(record.holderName, &gpGameData->m_names[0], sizeof(record.holderName));
                record.time = lastLap;
                gpGameData->m_bestTimes.SetBestLapTime(gpRaceData->m_world, gpRaceData->m_track, record);
            }
        }

        int pending = 0;
        for (int i = 0; i < gpRaceData->m_numRacers; i++) {
            cLegoRacer *racer = gpRaceData->m_racers[i];
            if (racer->m_racerControl == 1 || racer->m_racerControl == 3) {
                if (racer->m_checkPointInfo->m_lap > racer->m_checkPointInfo->m_numLaps) {
                    cNetworkControl *network = gTheGameManager.m_networkControl;
                    if ((network->m_serverState >= 7 && network->m_serverState <= 9) ||
                        (network->m_clientState >= 9 && network->m_clientState <= 11)) {
                        network->NetworkRacerFinished(racer->m_networkPlayerId);
                    } else {
                        gTheGameManager.SetHumanInputRecorded(racer, 0);
                        racer->SetRacerControl(2);
                    }
                } else {
                    pending++;
                }
            } else if (racer->m_cameraMode == 5) {
                pending++;
            }
        }

        if (pending == 0 || (m_restartArg != 0 &&
            gTheGameManager.m_secondaryMgr->GetButtonPressed(-1) &&
            (gTheGameManager.m_credits == 0 || gTheGameManager.m_credits->activeFlag == 0))) {
            m_state = 4;
            SetCinematicsEnabled(1);
            g_inputManager->Reset(0);
            for (int i = 0; i < gpRaceData->m_numRacers; i++)
                gTheGameManager.SetHumanInputRecorded(gpRaceData->m_racers[i], 0);
            if (CmdLine_HasArg("/savecontroldata"))
                g_controlInterface->SaveControlData(0, sFileName("ControlData.dat"));

            if (m_restartArg == 0) {
                m_elapsedTime = 0.0f;
                m_bossRace = PriorToUpdatingCarUpgradeStatusDecideWhetherOrNotToPlayEndOfRaceScripts();
                m_racer = gTheGameManager.m_secondaryMgr->InformRaceHasFinished();
            } else {
                gTheGameManager.m_secondaryMgr->StartMenu(0x29);
                m_state = 8;
                m_elapsedTime = 5.0f;
            }

            if (gpRaceData->m_mode == 2) {
                for (int i = 0; i < gpRaceData->m_numRacers; i++) {
                    gpRaceData->m_racers[i]->SetRacerControl(2);
                    if (gTheGameManager.m_networkControl->m_netMode == 1)
                        m_state = 5;
                }
            }
        }
        break;
    }

    case 12:
        if (gTheGameManager.m_credits != 0 && gTheGameManager.m_credits->activeFlag == 0) {
            credits->InitText();
            credits->activeFlag = 1;
            float firstLineY = credits->firstLineY;
            float currentY = credits->lines[0]->position.y;
            for (int i = 0; i < credits->count; i++) {
                sPoint movement;
                movement.x = 0.0f;
                movement.y = firstLineY + 1.0f - currentY;
                credits->lines[i]->MovePosition(movement);
                credits->lines[i]->SetVisibility(0);
            }
        }
        m_state = 0;
        break;

    case 3:
        AdjustDynamicCatchup();
        if (gTheGameManager.m_secondaryMgr->GetButtonPressed(-1) || m_elapsedTime > 60.0f ||
            gpRaceData->m_racers[0]->m_checkPointInfo->m_lap >
            gpRaceData->m_racers[0]->m_checkPointInfo->m_numLaps) {
            m_elapsedTime = 0.0f;
            m_state = 9;
            gTheGameManager.m_secondaryFxMgr->m_effect->ScreenFade(3, 3.0f);
            gTheGameManager.m_demoMgr->Sleep();
        }
        break;

    case 5:
        AdjustDynamicCatchup();
        if (gTheGameManager.m_networkControl->CanEndRace()) {
            m_elapsedTime = 0.0f;
            m_state = 4;
        }
        break;

    case 4:
        AdjustDynamicCatchup();
        if (m_elapsedTime >= 5.0f) {
            if (gpRaceData->m_mode == 2 && gTheGameManager.m_networkControl->m_netMode == 2)
                m_state = 8;
            else
                m_state = 6;
            m_restartArg = 0;
            m_elapsedTime = 0.0f;
        }
        break;

    case 6:
        AdjustDynamicCatchup();
        if (CheckHumanRacersForButtonPress(-1)) {
            if (m_restartArg == 0)
                AdjustDynamicDifficulty();
            m_eventList = 0;
            if (m_racer != 0)
                m_eventList = GetEndOfRaceScript(m_racer->m_raceResult == 1);

            gTheGameManager.m_hudMgr->ClearAllHUDs();
            if (m_eventList == 0) {
                gTheGameManager.m_secondaryMgr->StartMenu(0x29);
                SetCinematicsEnabled(0);
                m_state = 8;
            } else {
                StopRacersAndWeapons();
                m_eventList->Activate(gpRaceData->m_racers[0], 1);
                m_state = 7;
            }
        }
        break;

    case 7:
        if (!m_eventList->IsRunning()) {
            gTheGameManager.m_hudMgr->ClearAllHUDs();
            for (int i = 0; i < gpRaceData->m_numRacers; i++) {
                cLegoRacer *racer = gpRaceData->m_racers[i];
                racer->FreezePlayer(1);
                racer->SetIgnoreControllerInputs(1);
            }
            if (gTheGameManager.m_storyMgr->DoINeedToPlayTheCredits()) {
                RestartRace(1);
            } else {
                gTheGameManager.m_secondaryMgr->StartMenu(0x29);
                SetCinematicsEnabled(0);
                m_state = 8;
            }
        }
        break;

    case 8:
        AdjustDynamicCatchup();
        break;

    case 9:
        if (m_elapsedTime > 3.0f)
            QuitRace(1);
        break;
    }
    return 1;
}

// PAL 0x002b2ed0. PC folds this with the identical cBattleManager helper.
int cRaceManager::CheckHumanRacersForButtonPress(int button)
{
    int i = 0;
    if (gpRaceData->m_numRacers > 0) {
        do {
            if (gpRaceData->m_players[i].m_control == 1) {
                const cControlData *ctrl = gpRaceData->m_racers[i]->GetControlData(1);
                if (button & ((ctrl->m_buttons[0] << 8) | ctrl->m_buttons[1]))
                    return 1;
            }
            i++;
        } while (i < gpRaceData->m_numRacers);
    }
    return gTheGameManager.m_secondaryMgr->GetButtonPressed(1);
}

// cRaceManager::SetCinematicsEnabled(int)  (OG 0x0040eb00, 0x39 bytes; PS2 0x2b31a0) -- toggle the
// cinematic director's viewport(s). `this` unused (dead this). Viewport 1 only when race mode == 1.
void cRaceManager::SetCinematicsEnabled(int en)
{
    int state = (en != 0);
    cCinematicDirector* d = cCinematicDirector::Instance();
    d->SetViewportState(0, state);
    if (gpRaceData->m_mode == 1)
        d->SetViewportState(1, state);
}

// cRaceManager::RestartRace(int)  (OG 0x0040e830, 0x3d bytes; PS2 0x2b2c40) -- store the flag,
// end the current race, fade the sound out, then set the next state to the credits(0xc)/normal(0)
// entry depending on whether the credits are due.
void cRaceManager::RestartRace(int arg)
{
    m_restartArg = arg;
    EndRace(0);
    cSoundSystem* ss = (cSoundSystem*)cSoundInterface::GetSoundSystem(1);   // same singleton, FadeOut view
    ss->FadeOut(2);
    int credits = gTheGameManager.m_storyMgr->DoINeedToPlayTheCredits();
    m_state = credits ? 0xc : 0;
}

// cRaceManager::QuitRace(int)  (OG 0x0040e8e0, 0x81 bytes; PS2 0x2b2d90) -- end the race and, when
// still mid-race (phase 6) and not a forced quit-from-results, advance to the credits phase (7).
void cRaceManager::QuitRace(int arg)
{
    int is8 = (m_state == 8);
    EndRace(1);
    if (gpRaceData->m_gameMode == 6) {
        if (!is8 || arg == 0) {
            gpRaceData->m_gameMode = 7;
            int cval = gpRaceData->m_world;
            gTheGameManager.m_gameMode = 2;
            gTheGameManager.m_stateStarted = 0;
            gTheGameManager.m_pendingWorld = cval;
            return;
        }
        gTheGameManager.m_gameMode = 2;
        gTheGameManager.m_stateStarted = 0;
        return;
    }
    gTheGameManager.m_gameMode = 2;
    gTheGameManager.m_stateStarted = 0;
}

// cRaceManager::QuitRaceToBonus(int)  (OG 0x0040e970, 0x46 bytes; PS2 0x2b2e60) -- end the race and
// jump to the bonus screen (phase 4). `this` unused (dead this).
void cRaceManager::QuitRaceToBonus(int arg)
{
    EndRace(1);
    gpRaceData->m_track = arg + 1;
    gpRaceData->m_gameMode = 4;
    int cval = gpRaceData->m_world;
    gTheGameManager.m_gameMode = 2;
    gTheGameManager.m_stateStarted = 0;
    gTheGameManager.m_pendingWorld = cval;
}

// cRaceManager::NextRace(int,int,int)  (OG 0x0040e870, 0x70 bytes; PS2 0x2b2ca0) -- advance to the
// given track (p1=world, p2=race, p3=optional index). If it's the same track, just restart it;
// otherwise end the race and stage the new track. (PC factors the same-track path into RestartRace.)
void cRaceManager::NextRace(int p1, int p2, int p3)
{
    if (p3 != -1)
        gpRaceData->m_numLaps = p3;
    if (p1 == gpRaceData->m_world && p2 == gpRaceData->m_track) {
        RestartRace(0);
        return;
    }
    EndRace(1);
    gpRaceData->m_world = p1;
    gpRaceData->m_track = p2;
    gTheGameManager.m_pendingWorld = p1;
    gTheGameManager.m_gameMode = 2;
    gTheGameManager.m_stateStarted = 0;
}

// cRaceManager::GetEndOfRaceScript(int won)  (OG 0x0040e9c0, 0x5a bytes; PS2 0x2b2f90) -- pick the
// end-of-race cinematic script (boss win/lose or standard win) for the current race phase.
cEventList *cRaceManager::GetEndOfRaceScript(int won)
{
    if (gpRaceData->m_gameMode == 6) {
        if (gpRaceData->m_world == 0 || gpRaceData->m_track == 5) {
            if (m_bossRace != 0)
                return cEventList::GetEventList(won ? "boss_win" : "boss_lose");
        } else if (won != 0) {
            return cEventList::GetEventList("standard_win");
        }
    }
    return 0;
}

// cRaceManager::PriorToUpdating...DecideWhetherOrNotToPlayEndOfRaceScripts()  (OG 0x0040ea20, 0x58
// bytes; PS2 0x2b3050) -- `this` unused. Decide whether the end-of-race scripts should play.
int cRaceManager::PriorToUpdatingCarUpgradeStatusDecideWhetherOrNotToPlayEndOfRaceScripts()
{
    sRaceData* rc = gpRaceData;
    cStoryManager* sm = gTheGameManager.m_storyMgr;
    if (rc->m_storyActive == 0)
        return 1;
    if (rc->m_world == 0) {
        cGoldenBrickAwards* gb = (cGoldenBrickAwards*)((char*)sm + 0x1df4);
        return gb->HasGoldenBrickRace(rc->m_world, rc->m_track) == 0;
    }
    if (rc->m_track == 5
        && sm->HasBossBeenDefeated(rc->m_world) != 0
        && rc->m_world != 4)
        return 0;
    return 1;
}

// The per-race sound loader is cStartLightsManager::LoadStartSounds (0x0040f7e0, PS2 0x2b4290), reached via
// m_startOfRace->m_lightsMgr; on PC the actual (huge) sound-loading body lives there, so this is a forwarder.

// cRaceManager::LoadSoundsThatNeedLoadingLastCosOfThePoxyPCSoundEngineGrrrrrrr()  (OG 0x0040eb40, 0xb bytes;
// PS2 0x2b3200) — tail-forward to the race sound-loader (@(+0x6c)->(+0x60)). On PS2 this method inlines the
// whole String24/sound-effect setup; the PC build outlines it into 0x0040f7e0 and just forwards. == PS2 (head).
void cRaceManager::LoadSoundsThatNeedLoadingLastCosOfThePoxyPCSoundEngineGrrrrrrr()
{
    m_startOfRace->m_lightsMgr->LoadStartSounds();
}


// cRaceManager::RemoveSoundsThatNeedLoadingLastCosOfThePoxyPCSoundEngineGrrrrrrr()  (OG 0x0040eb50, 0xb bytes;
// PS2 0x2b3210) — tail-forward to the race sound-remover (@(+0x6c)->(+0x60), 0x0040fb70). Sibling of the Load
// forwarder; the PC outlines the real body and just forwards. == PS2 head.
void cRaceManager::RemoveSoundsThatNeedLoadingLastCosOfThePoxyPCSoundEngineGrrrrrrr()
{
    m_startOfRace->m_lightsMgr->RemoveStartSounds();
}

#include "WeaponsManager.h"   // cWeaponsManager + g_weaponsManager @0x005544a4

// A racer as seen by StopRacersAndWeapons: two vtable slots (+0x5c SetVelocity, +0x64 Stop) plus the
// non-virtual cLegoRacer::FreezePlayer (0x004496a0). The 26 declared-only virtuals reproduce the exact
// call byte-offsets (0x5c/4 = slot 23, 0x64/4 = slot 25).
struct cRaceStopRacerView {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}  virtual void v5() {}  virtual void v6() {}  virtual void v7() {}
    virtual void v8() {}  virtual void v9() {}  virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {} virtual void v14() {} virtual void v15() {}
    virtual void v16() {} virtual void v17() {} virtual void v18() {} virtual void v19() {}
    virtual void v20() {} virtual void v21() {} virtual void v22() {}
    virtual void SetVelocity(void *vec, int flag);   // slot 23  (+0x5c)
    virtual void v24() {}                               // slot 24
    virtual void Stop();                              // slot 25  (+0x64)
    void FreezePlayer(int a);                         // cLegoRacer::FreezePlayer 0x004496a0
};

// cRaceManager::StopRacersAndWeapons()  (OG 0x0040ea80, 0x72 bytes; PS2 0x2b30f0) — deactivate all weapons,
// then for every racer (@((cRaceContext *)gpRaceData)+0x28, count @+0x18) call its stop vcall (vtable +0x64), freeze the
// player, and zero its velocity via the set-velocity vcall (vtable +0x5c, zero vector, flag 1). == PS2.
void cRaceManager::StopRacersAndWeapons()
{
    gTheGameManager.m_weaponsMgr->DeActivateAllWeapons();
    for (int i = 0; i < RaceData()->m_numRacers; i++) {
        cRaceStopRacerView *racer = (cRaceStopRacerView *)RaceData()->m_racers[i];
        racer->Stop();
        ((cLegoRacer *)racer)->FreezePlayer(1);   // 0x004496a0 attested
        int v[3] = {0, 0, 0};
        racer->SetVelocity(v, 1);
    }
}

#include "StoryControl.h"   // g_storyMgr @0x00554484 -- the dynamic-difficulty scalar lives at +0x1e28

extern float g_pt03_52f734;    // 0x0052f734 (= 0.03f)  difficulty step
extern float g_99999997952_52f79c;    // 0x0052f79c (= 1e+11f) "no minimum seen yet" sentinel

// cRaceManager::AdjustDynamicDifficulty()  (OG 0x0040e490, 0x1ac; PS2 0x2b2760) -- body-confirmed.
// Rubber-banding. Walk every racer (count gpRaceData+0x18, object array +0x28, per-racer record array
// +0x58 stride 0x344) and reach its lap-time block through racer->+0x120 ->+0x40. The HUMAN racer
// (record flag == 1) contributes only its best combined time (+0x5c + +0x60), tracked as the minimum
// with its index; every AI racer instead contributes the MIN and MAX of its recorded lap times
// (count +0x78, array +0x7c) to two running sums, and is counted. Afterwards, if any AI raced, the
// human's own MEAN lap time is compared against those two AI means: faster than the AI minimum-mean
// nudges the difficulty UP by 0.03, slower than the AI maximum-mean nudges it DOWN by 0.03, and in
// between leaves it alone. The scalar is g_storyMgr+0x1e28.
// DEAD-THIS: neither build passes anything -- `this` is never touched.
void cRaceManager::AdjustDynamicDifficulty()
{
    // **`bestHum` MUST BE A SOURCE LITERAL, NOT THE POOLED GLOBAL g_99999997952_52f79c - DO NOT "TIDY" IT BACK.**
    // The OG initialises this slot with an IMMEDIATE store (`mov dword ptr [esp+16],<1e11 bits>`, 8 bytes);
    // reading the pooled global instead costs a `mov eax,[#]` load plus a register store. Measured 25b, base:
    // 50.4 -> 52.1 skeleton and **27.5 -> 54.4 register-normalized (+26.9)** -- almost all of this row's
    // long-recorded "substance still differs" gap was this ONE initialiser.
    // NOTE the asymmetry, measured: the SECOND use of the same constant (`float mn` in the AI leg, below)
    // is INERT as a literal -- VC6 pools a float literal anyway once the value has to reach an x87 register,
    // so only a slot initialised by a direct memory store can tell the two apart. That one stays as the
    // global because nothing in the OG distinguishes them there.
    int   i       = 0;
    float bestHum = 1e11f;
    int   aiCount = 0;
    int   humIdx  = -1;
    if (gpRaceData->m_numRacers > 0) {
        sRacePlayerRecord *flag = gpRaceData->m_players;
        int *racer = (int *)gpRaceData->m_racers;
        float sumMin = g_zero52f2f0;
        float sumMax = g_zero52f2f0;
        do {
            int rec = *(int *)(*(int *)(*racer + 0x120) + 0x40);
            if (flag->m_control == 1) {
                if (*(float *)(rec + 0x60) + *(float *)(rec + 0x5c) < bestHum) {
                    bestHum = *(float *)(rec + 0x60) + *(float *)(rec + 0x5c);
                    humIdx  = i;
                }
            } else {
                int   n  = *(int *)(rec + 0x78);
                float mx = 0.0f;
                if (n > 0) {
                    aiCount++;
                    float mn = g_99999997952_52f79c;
                    if (n > 0) {
                        float *p = *(float **)(rec + 0x7c);
                        do {
                            if (mx < *p)
                                mx = *p;
                            if (*p < mn)
                                mn = *p;
                            p++;
                            n--;
                        } while (n != 0);
                    }
                    sumMin = mn + sumMin;
                    sumMax = sumMax + mx;
                }
            }
            i++;
            racer++;
            flag++;
        } while (i < gpRaceData->m_numRacers);
        if (aiCount != 0) {
            int rec = *(int *)(*(int *)((int)gpRaceData->m_racers[humIdx] + 0x120) + 0x40);
            int n   = *(int *)(rec + 0x78);
            if (n != 0) {
                float sum = g_zero52f2f0;
                if (n > 0) {
                    float *p = *(float **)(rec + 0x7c);
                    int    k = n;
                    do {
                        sum = sum + *p;
                        p++;
                        k--;
                    } while (k != 0);
                }
                float step = g_pt03_52f734;
                if (sumMin / (float)aiCount <= sum / (float)n) {
                    step = g_zero52f2f0;
                    if (sumMax / (float)aiCount < sum / (float)n)
                        step = -g_pt03_52f734;
                }
                *(float *)((char *)gTheGameManager.m_storyMgr + 0x1e28) =
                    step + *(float *)((char *)gTheGameManager.m_storyMgr + 0x1e28);
            }
        }
    }
}


extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// The runtime-filled .data owner-name buffer at 0x00553888 -- NOT a string literal. The same buffer is passed
// by cCheckPointSupervisor::InitialiseObject 0x004bc050 and cStartOfRace::InitialiseObject 0x004103c0.
extern char g_ownerName553888[];   // 0x00553888

// cRaceManager::InitialiseObject()  (OG 0x0040ba40, 0xa2 bytes; PS2 0x2ab400, vtable slot 4) -- run the cObject
// base init, then build the cStartOfRace into +0x6c from an sInitStartOfRace descriptor, run its own
// InitialiseObject (vtable slot 4) and mark it with flag 0x400000.
//
// SIZE 0xa2 RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x0040bae1, fourteen `90` bytes, next function
// cRaceManager::ShutDownObject at the 16-byte-aligned 0x0040baf0.
//
// PAL passes a separate copy of the object descriptor to __ct__12cStartOfRaceFP16sInitStartOfRace.
// PC copies the same thirteen dwords.
//
// THE TWO PLACES THIS DIFFERS FROM ITS SIBLING, both read straight off the listing:
//   * the base init runs FIRST and UNCONDITIONALLY -- there is no `& 0x800000` first-time guard here;
//   * the slot-4 vcall goes through the value the ctor just returned (`mov edx,[eax]`, with the store to
//     +0x6c already done), NOT a reload -- so the child is a NAMED LOCAL used directly, while the closing
//     flag set re-reads +0x6c, exactly as the OG does.
void cRaceManager::InitialiseObject()
{
    cObject::InitialiseObject();                    // cObject::InitialiseObject 0x004a2f10
    sInitCObject init(2, String24("Start of Race Manager"), String24(g_ownerName553888));
    sInitStartOfRace arg(init);
    void *mem = ::operator new(0x68);
    cStartOfRace *sor = mem ? new (mem) cStartOfRace(&arg) : 0;
    m_startOfRace = sor;
    sor->objSlot4();                                // cStartOfRace vtable slot 4 (0x004103c0)
    {
        unsigned int *f = &m_startOfRace->m_objControl;
        *f = (*f & 0xffbfffff) | 0x400000;
    }
}

// ---------------------------------------------------------------------------------------------------
// sCreditsString::FitToScreenWidth()  (OG 0x0040e450, 0x3e bytes) -- shrink an over-wide credits line
// so it fits. The string width lives at cTextString+0x250 (BuilderCommon.h records the same offset as
// m_stringWidth, read by raw offset there too), and 0x0052f3f4 is a pooled 0.9f -- a THIRD one, distinct
// from PoolConstants.h's g_pt9_532068 and g_pt9_532730.
//
// Both call displacements resolved by hand: `e8 2a5a0a00` -> 0x004b3ea0 cTextString::GetScale (DONE),
// `e8 c5590a00` -> 0x004b3e50 cTextString::SetScale (REIMPLEMENTED). The first needs no ecx setup
// because ecx still holds m_text from the null test; the second RE-READS m_text because the call
// clobbered ecx -- so the member is written out at each use rather than cached in a local.
extern float g_pt89999998_52f3f4;   // 0x0052f3f4 (= 0.9f)

struct sTextStringProps;

struct sCreditsString {
    cTextString *m_text;     // +0x00
    void  FitToScreenWidth();
    float Helper40e430();    // 0x0040e430 -- role clear, name not attested; see the definition
    // 0x0040e360 -- place one credits line. `this[-1]` is used, so sCreditsString is an ARRAY element.
    void  Helper40e360(int slot, const sTextStringProps &props, float yGap, int useGivenY);
};

// sCreditsString::<unnamed> (OG 0x0040e430, 0x20 bytes) -- the line's bottom edge: its baseline Y at
// cTextString+0x214 (BuilderCommon.h records +0x210/+0x214 as the position pair) plus its rendered
// height. Returns the POOLED 0.0f when there is no string. 21x rowed this deliberately UNNAMED, so it
// keeps a positional name; the class is the same one-member sCreditsString the 29s match established.
// Call displacement `e8 7a5a0a00` from +0x16 resolves to 0x004b3ec0 cTextString::GetStringHeight.
float sCreditsString::Helper40e430()
{
    if (m_text == 0)
        return g_zero52f2f0;                                   // `fld [0x0052f2f0]`, not `fldz`
    return m_text->GetStringHeight() + m_text->position.y;
}

void sCreditsString::FitToScreenWidth()
{
    if (m_text != 0) {
        float w = m_text->cachedWidth;
        if (w > g_pt89999998_52f3f4)
            m_text->SetScale(m_text->GetScale() / w * g_pt89999998_52f3f4);
    }
}

// ---------------------------------------------------------------------------------------------------
// sCreditsString::Helper40e360()  (OG 0x0040e360, 0xc6 bytes) -- place one credits line: stack it under
// the previous line's bottom edge, create its cTextString through gOverlayMgr, clamp the scale, then
// SetText / SetVisibility / SetPosition. Body 0x0040e360..0x0040e425; padding from 0x0040e426.
//
// FOUR STACK ARGUMENTS (`ret 0x10`). The order is fixed by the push order at the GetTextString call:
// `push ebx` then `push edi` puts EDI first, and Overlay.h:131 declares
// `GetTextString(const sTextStringProps &props, int slot)` -- so EDI is the PROPS (arg2) and EBX is the
// SLOT (arg1). EDI is read as [esp+0x18] at frame depth 16 (entry+8 = arg2); EBX is read as [esp+0x18]
// again LATER, after `push ebx` deepens the frame to 20 (entry+4 = arg1).
//
// THIS FUNCTION INLINES BOTH ALREADY-BANKED SIBLINGS IN THIS FILE, and they are written here as the same
// expressions rather than re-derived:
//   * the `prev ? prev->GetStringHeight() + prev->[+0x214] : g_zero52f2f0` computation IS 29t's
//     Helper40e430 -- but applied to `this[-1]`, the PREVIOUS array element;
//   * the `if (w > 0.9f) SetScale(GetScale() / w * 0.9f)` clamp IS 29s's FitToScreenWidth, on the same
//     third-pooled 0.9f (g_pt89999998_52f3f4).
// `fst` (not `fstp`) at 0x0040e3cb spills the width AND keeps it for the compare, which is 29s's tell
// that `w` is a named local reused -- so it is one here too.
//
// `[esi-4]` PROVES sCreditsString IS AN ARRAY ELEMENT: the previous line is `this[-1]`, not a member.
//
// THE OG CALLS SetText UNCONDITIONALLY ON A POSSIBLY-NULL m_text. The `jz` at 0x0040e3c3 skips only the
// scale clamp and lands on 0x0040e3f6, which re-reads m_text and calls SetText regardless; only the
// SetVisibility/SetPosition pair below is guarded by a second null test. That is a latent null-deref in
// the original and it is REPRODUCED, not fixed (28y).
//
// The two dwords from `sub esp,8` are an sPoint seeded from props+0x8/+0xc; the computed Y is written
// back into it before `lea eax,[esp+8]` hands its address to SetPosition.
extern cOverlayManager gOverlayMgr;   // 0x00655228 (canonical; include/BuilderCommon.h:41)

void sCreditsString::Helper40e360(int slot, const sTextStringProps &props, float yGap, int useGivenY)
{
    sPoint pt = *(const sPoint *)((const char *)&props + 8);
    float y;
    if (useGivenY == 0) {
        // written out at each use, NOT cached: the OG consumes [esi-4] as the call receiver and then
        // RE-READS it for the +0x214 add, which is what keeps it out of a callee-saved register.
        if (this[-1].m_text == 0)
            y = g_zero52f2f0;
        else
            y = this[-1].m_text->GetStringHeight()
              + this[-1].m_text->position.y;
    } else {
        y = pt.y;
    }
    pt.y = y + yGap;
    m_text = gOverlayMgr.GetTextString(props, slot);
    if (m_text != 0) {
        // yGap is dead once pt.y consumed it, and the OG reuses ITS home slot for the width -- the
        // 30d-narrowed spill lever, which applies here because both are floats.
        yGap = m_text->cachedWidth;
        if (yGap > g_pt89999998_52f3f4)
            m_text->SetScale(m_text->GetScale() / yGap * g_pt89999998_52f3f4);
    }
    m_text->SetText(slot, 9, 0.0f);
    if (m_text != 0) {
        m_text->SetVisibility(0);
        m_text->SetPosition(pt, -1);
    }
}

// ---------------------------------------------------------------------------------------------------
// cRaceManager::AdjustDynamicCatchup()  (OG 0x0040e640, 0xe5 bytes) -- rubber-banding. Find the min and
// max race progress across the field, take the midpoint, and give every racer a speed multiplier at
// +0x128 of `clamp(mid - progress, -0.25, +0.25) * 0.8 + 1.1`, i.e. 0.9 when furthest ahead and 1.3 when
// furthest behind. `ret` at 0x0040e724 with eleven `90`s before 0x0040e730, so 0xe5 is exact.
//
// `this` IS DEAD. `mov ecx,[0x0053e3c0]` overwrites ecx before it is ever read, so the method ignores its
// receiver entirely and works off the gpRaceData block (28a, 29b, 29m). gpRaceData's NAME IS ATTESTED and
// already declared in RaceControl.h:38.
//
// CONSTANTS -- three were already named in the tree, three are new and were read from the image:
//     0x0052f408  g_half52f408      0.5f     [PoolConstants.h:36]
//     0x0052f49c  g_quarter52f49c   0.25f    [PoolConstants.h:56]
//     0x0052f3f8  g_pt8_52f3f8      0.8f     [PoolConstants.h:63]
//     0x0052f7a0  1.1f      new
//     0x0052f7a4  -0.25f    new
//     0x0052f7a8  99999.9f  new -- the "no minimum yet" sentinel. NOT the same as this TU's existing
//                 g_99999997952_52f79c (1e+11f @ 0x0052f79c): different address, different value, so a second
//                 sentinel, declared separately rather than reused.
// -1.0f is NOT pooled: the OG writes it as `mov dword ptr [esp+8],0xbf800000`, an integer immediate into
// a float slot (28g), so the source seeds `hi` with a literal.
//
// LOOP 1 keeps `lo` on the x87 stack across the whole loop and `hi` in a stack slot -- that asymmetry is
// the allocator's, and it falls out of the two comparisons being written in this order.
// LOOP 2 RE-READS gpRaceData EVERY ITERATION (`mov ecx,[0x0053e3c0]` at the bottom, then `cmp esi,
// [ecx+0x18]`), so the global is written out at each use rather than cached -- the same re-read lever
// that carried 30f.
extern float g_half52f408;       // 0x0052f408 (= 0.5f)      canonical in PoolConstants.h:36
extern float g_quarter52f49c;    // 0x0052f49c (= 0.25f)     canonical in PoolConstants.h:56
extern float g_pt8_52f3f8;       // 0x0052f3f8 (= 0.8f)      canonical in PoolConstants.h:63
extern float g_1pt10000002_52f7a0;      // 0x0052f7a0 (= 1.1f)
extern float g_negpt25_52f7a4;     // 0x0052f7a4 (= -0.25f)
extern float g_99999pt8984375_52f7a8;  // 0x0052f7a8 (= 99999.9f)  "no minimum seen yet" sentinel

void cRaceManager::AdjustDynamicCatchup()
{
    if (gpRaceData->m_catchUp == 0)
        return;
    float lo = g_99999pt8984375_52f7a8;
    float hi = -1.0f;
    int n = gpRaceData->m_numRacers;
    int i;
    if (n > 0) {
        char **p = (char **)gpRaceData->m_racers;
        i = n;
        do {
            char *s = *(char **)(*p + 0x120);
            float cur = (float)*(int *)(s + 0x2c) + *(float *)(s + 0x34);
            if (cur > hi)
                hi = cur;
            if (cur < lo)
                lo = cur;
            p++;
            i--;
        } while (i != 0);
    }
    float mid = (lo + hi) * g_half52f408;
    for (i = 0; i < gpRaceData->m_numRacers; i++) {
        char *r = (char *)gpRaceData->m_racers[i];
        char *s = *(char **)(r + 0x120);
        float d = mid - ((float)*(int *)(s + 0x2c) + *(float *)(s + 0x34));
        if (d < g_negpt25_52f7a4)
            d = g_negpt25_52f7a4;
        else if (d > g_quarter52f49c)
            d = g_quarter52f49c;
        *(float *)(r + 0x128) = d * g_pt8_52f3f8 + g_1pt10000002_52f7a0;
    }
}

// ---------------------------------------------------------------------------------------------------
// cRaceManager::EndRace(int destroyTrack)  (OG 0x0040e730, 0xff bytes) -- tear the race down: free the
// pooled text strings, clear the HUDs and the random wrapper, reset checkpoints, end the start-of-race
// sequence, drop the battle overlay in mode 2, stop and freeze every racer, deactivate all weapons, shut
// the effects manager, then optionally destroy the track and always stop the music.
//
// SIZE IS TWO-SIDED EXACT: `ret 4` at 0x0040e82c ending 0x0040e82e, ONE `90`, then
// cRaceManager::RestartRace at 0x0040e830. 0xff.
//
// PICKED BY CALLEE-DENSITY, WHICH IS THE POINT: FIFTEEN of the sixteen absolute addresses in this body
// were ALREADY NAMED in the tree before I wrote a line -- gpRaceData, g_weaponsManager, gTheGameManager
// (an OBJECT at 0x005543f8, not a pointer: the OG does `mov ecx,0x5543f8`), the cHUDManager singleton and
// ClearAllHUDs, cTextString::Free, cRandomWrapper::GetRandomWrapper, ResetCheckPointSystem,
// cStartOfRace::End, cLegoRacer::FreezePlayer, cWeaponsManager::DeActivateAllWeapons,
// cGameManager::DestroyTrack and StopMusic, the effects-manager singleton, and the cBattleView pointer
// whose slot 33 (+0x84) this calls. Only 0x005544d0 was unknown.
//
// gpRaceData IS RE-READ AFTER EVERY CALL -- four times in the racer loop alone -- so it is written out at
// each use rather than cached, the same lever that carried 30f and appears in 30g.
//
// THE EPILOGUE IS SHRINK-WRAPPED PAST THE LAST BRANCH: `mov eax,[esp+0x10]` reads the argument, then all
// three registers are popped, and only THEN is the argument tested. So the `if (destroyTrack)` guard sits
// after the restores, which is why the argument is read into a local before the final two calls.
// 0x005544d0 holds a cCredits* (above): EndRace's guarded free-loop over count(+0)/lines(+4)/activeFlag(+0x2ec)
// is cCredits::Stop's exact layout, inlined with an extra null test. [type inferred from that layout]
// gRaceTextPool554d0: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

struct sRandomWrapperView { int pad[0x12]; int f48; };            // +0x48 cleared
extern sRandomWrapperView *GetRandomWrapper();                    // 0x004b99b0

struct sHudMgrView   { void ClearAllHUDs(); };                    // 0x00433090
// gHudMgr554480: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
struct sBattleView   { virtual void v0(); virtual void v1(); virtual void v2(); virtual void v3();
                       virtual void v4(); virtual void v5(); virtual void v6(); virtual void v7();
                       virtual void v8(); virtual void v9(); virtual void v10(); virtual void v11();
                       virtual void v12(); virtual void v13(); virtual void v14(); virtual void v15();
                       virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
                       virtual void v20(); virtual void v21(); virtual void v22(); virtual void v23();
                       virtual void v24(); virtual void v25(); virtual void v26(); virtual void v27();
                       virtual void v28(); virtual void v29(); virtual void v30(); virtual void v31();
                       virtual void v32(); virtual void EndBattle(int a); };   // slot 33 = +0x84
extern sBattleView   *gBattleView549fbc;                          // 0x00549fbc
struct sEffectsMgrView { virtual void e0(); virtual void e1(); virtual void e2(); virtual void e3();
                         virtual void ShutDown(); };              // slot 4 = +0x10
// gEffectsMgr55449c: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
struct sRacerStopView  { virtual void r0(); virtual void r1(); virtual void r2(); virtual void r3();
                         virtual void r4(); virtual void r5(); virtual void r6(); virtual void r7();
                         virtual void r8(); virtual void r9(); virtual void r10(); virtual void r11();
                         virtual void r12(); virtual void r13(); virtual void r14(); virtual void r15();
                         virtual void r16(); virtual void r17(); virtual void r18(); virtual void r19();
                         virtual void r20(); virtual void r21(); virtual void r22(); virtual void r23();
                         virtual void r24(); virtual void r25(); virtual void r26(); virtual void r27();
                         virtual void StopRacing();
                       };                                          // slot 28 = +0x70
struct sGameMgrView  { void DestroyTrack(); void StopMusic(); };  // 0x00409e50 / 0x0040a3b0
extern sGameMgrView  gTheGameManagerObj;                          // OBJECT at 0x005543f8

void cRaceManager::EndRace(int destroyTrack)
{
    // CACHED, unlike gpRaceData below: the OG loads this ONCE into a callee-saved register
    // (`mov esi,[0x005544d0]`) and reaches +0x2ec / +0 / +4 through it. Per-global choice, read off the
    // listing rather than generalised from the re-read lever.
    cCredits *pool = gTheGameManager.m_credits;
    if (pool != 0 && pool->activeFlag != 0) {
        int i = 0;
        cTextString **p = pool->lines;
        while (i < pool->count) {
            (*p)->Free();
            p++;
            i++;
        }
        pool->activeFlag = 0;
        pool->count = 0;
    }
    GetRandomWrapper()->f48 = 0;
    ((sHudMgrView *)gTheGameManager.m_hudMgr)->ClearAllHUDs();
    m_checkPoints->ResetCheckPointSystem();
    m_startOfRace->End();
    if (RaceData()->m_mode == 2)
        gBattleView549fbc->EndBattle(0);
    int n = 0;
    while (n < RaceData()->m_numRacers) {
        ((sRacerStopView *)RaceData()->m_racers[n])->StopRacing();
        RaceData()->m_racers[n]->FreezePlayer(1);
        n++;
    }
    m_state = 10;
    gTheGameManager.m_weaponsMgr->DeActivateAllWeapons();
    ((sEffectsMgrView *)gTheGameManager.m_effectsMgr)->ShutDown();
    if (destroyTrack)
        gTheGameManagerObj.DestroyTrack();
    gTheGameManagerObj.StopMusic();
}


// ---------------------------------------------------------------------------------------------------
// cCredits::InitText()  --  OG 0x0040c460 .. 0x0040e35d (0x1efe = 7934 bytes, 2437 instructions).
// ORACLE LR2.MAP:16752 `002AC060 00006600 .text cCredits::InitText() (Race Control.cpp)` -- NAME and
// compiland ATTESTED (its neighbours UpdateObject 0x0040ab60 and FitToScreenWidth 0x0040e450 both
// reproduce in PC link order, so the body belongs in THIS file).  NOT IMPLEMENTED: see queue item
// impl-0040c460-inittext and docs/evidence/credits/ for the measured frame/unit/constant tables.
