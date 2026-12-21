// Pause Mode.cpp -- LEGO Racers 2's side of the pause mode: when to pause and what the pause menu does.

#include "PauseMode.h"
#include "GameControl.h"
#include "RaceControl.h"
#include "BattleManager.h"
#include "BonusGames.h"
#include "Foyer.h"
#include "EventList.h"
#include "LegoRacer.h"
#include "NetworkControl.h"
#include "Overlay.h"
#include "ReverbArea.h"
#include "ScreenFades.h"
#include "Secondaries.h"
#include "SecondaryControls.h"
#include "SecondaryEffectsManager.h"
#include "LegoCheats.h"
#include "MathsConstants.h"
#include "RaceStartConstants.h"
#include "MiniFigConstants.h"

// cLegoPauseDetector::UpdateObject(float) (PC 0x0040b4e0, PS2 0x002db500): pause when a player or the
// keyboard asks for it, as long as the current game state allows it.
int cLegoPauseDetector::UpdateObject(float dt)
{
    if (gpRaceData->m_mode == 2)
        return 0;
    if (g_pauseMode.m_active)
        return 0;
    if (g_pauseMode.IsPauseTimeBlockOn())
        return 0;

    int ret = 0;
    int canPause = 0;
    switch (gTheGameManager.m_gameMode) {
    case 4:
        if (gTheGameManager.m_raceMgr->m_restartArg == 0 && gTheGameManager.m_raceMgr->m_state >= 1
            && gTheGameManager.m_raceMgr->m_state <= 2 && gpRaceData->m_gameMode != 8)
            canPause = 1;
        break;
    case 5:
        if (gTheGameManager.m_battleMgr->m_state == 3)
            canPause = 1;
        break;
    case 6:
        if (gTheGameManager.m_bonusGameMgr->statePhase == 2)
            canPause = 1;
        break;
    case 3:
        if (gTheGameManager.m_foyerMgr->m_state == 1 && gTheGameManager.m_secondaryMgr->m_state != 2)
            canPause = 1;
        break;
    }
    if (cEventList::m_bAnyScriptActive)
        canPause = 0;
    if (gTheGameManager.m_secondaryFxMgr->m_effect->m_state != 0)
        canPause = 0;

    if (gTheGameManager.m_secondaryMgr->m_state == 9 && canPause) {
        int pressed = 0;
        cObject *presser = 0;
        for (int i = 0; i < gpRaceData->m_numRacers; i++) {
            cLegoRacer *racer = gpRaceData->m_racers[i];
            if (racer && racer->m_raceResult == 1
                && (((sEdgeControlData *)racer->GetEdgeControlData(0))->buttonEdge & 0x200)) {
                pressed = 1;
                presser = racer;
                break;
            }
        }
        cSecondaryManager *secondaries = gTheGameManager.m_secondaryMgr;
        if (secondaries->m_controls->KeyboardPauseButtonPressed()) {
            pressed = 1;
            presser = secondaries;
        }
        if (pressed) {
            g_pauseMode.PauseGame(presser);
            ret = 1;
        }
    }
    return ret;
}

// cLegoPauseController::ShutDown() (PC 0x0040b680, PS2 0x002db780)
void cLegoPauseController::ShutDown()
{
    if (m_overlay) {
        m_overlay->Free();
        m_overlay = 0;
    }
    cPauseModeController::ShutDown();
}

// cLegoPauseController::UpdatePauseMode(float) (PC 0x0040b6a0, PS2 0x002db7d0): the base controller ticks
// first; a network game hands the frame to its network control, a local game drives the secondary menus.
void cLegoPauseController::UpdatePauseMode(float dt)
{
    cPauseModeController::UpdatePauseMode(dt);
    if (gTheGameManager.m_networkControl->m_netMode == 3) {
        cSecondaryManager *secondaries = gTheGameManager.m_secondaryMgr;
        if (secondaries->m_state == 3 || secondaries->m_state == 4)
            secondaries->UpdateLoadSave(dt);
        else
            secondaries->UpdateMenu(0, dt);
    } else {
        gTheGameManager.m_networkControl->UpdateObject(dt);
    }
}

// cLegoPauseController::BeginPauseMode(cObject*) (PC 0x0040b6f0, PS2 0x002db870): clear the controls, open
// the pause menu and put the dark overlay layer over the game.
void cLegoPauseController::BeginPauseMode(cObject *obj)
{
    cPauseModeController::BeginPauseMode(obj);
    m_controls.buttons = 0;
    m_controls.buttonEdge = 0;
    m_controls.analog = 0;
    m_controls.analogEdge = 0;
    gTheGameManager.m_secondaryMgr->StartMenu(gTheGameManager.m_gameMode == 3 ? 0x23 : 0x24);
    if (!m_overlay) {
        sOverlayProps props;
        props.corner[0].x = 0;
        props.corner[0].y = 0;
        props.corner[1].x = 1;
        props.corner[1].y = 1;
        props.clip[0].x = 0;
        props.clip[0].y = 0;
        props.clip[1].x = 1;
        props.clip[1].y = 1;
        props.colour = 0x80ffffff;
        props.texture.m_handle = -1;
        props.texture.m_uv[0].u = 0;
        props.texture.m_uv[0].v = 1;
        props.texture.m_uv[1].u = 1;
        props.texture.m_uv[1].v = 0;
        props.angle = 0;
        props.i44 = 5;
        props.flags = 0;
        props.layer = 0;
        m_overlay = gOverlayManager.GetOverlay(props);
    }
    m_overlay->SetLayer(0);
    gTheGameManager.m_reverbAreaMgr->EnterPauseMode();
    g_controlInterface->field68 = 0;
}

// cLegoPauseController::EndPauseMode() (PC 0x0040b850, PS2 0x002dba30): the mirror cheat may have been
// toggled in the pause menu, so pass it on to the renderer and the controls.
void cLegoPauseController::EndPauseMode()
{
    gTheGameManager.m_reverbAreaMgr->ExitPauseMode();
    if (m_overlay) {
        m_overlay->Free();
        m_overlay = 0;
    }
    g_pauseMode.SetTimeBlock(0.3f);
    int mirrored = (gTheGameManager.m_secondaryMgr->m_cheatDetector->activeCheats >> 11) & 1;
    gpRenderer->SetMirrored(mirrored);
    g_controlInterface->field68 = mirrored;
    cPauseModeController::EndPauseMode();
}
