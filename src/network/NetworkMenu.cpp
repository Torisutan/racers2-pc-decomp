// NetworkMenu.cpp -- cLobbyDetailsDisplay, the race, server and player panels of the network lobby. PS2 oracle:
// Network menu.cpp. See include/NetworkMenu.h. Backend sp5. Not written yet: Begin 0x00425900,
// FindRaceDetailsTabBounds 0x00426130.

#include "NetworkMenu.h"
#include "GameControl.h"   // gTheGameManager
#include "MenuCtor.h"      // cMenuManager::GetMaxTrackNameWidth
#include "MathsConstants.h"
#include "NetworkControl.h"
#include "OverlayTextures.h"

// Where the parts of the race panel sit. Names from LR2.MAP.
static const sPoint WorldIconOffset(0.18f, 0.1f);       // 0x00561a10
static const sPoint TrackNameOffset(0.18f, 0.17f);      // 0x00561a20
static const sPoint RaceTypeStringOffset(0.18f, 0.0f);  // 0x00561a08

// Sizes of the three panels. Names [inferred].
static const float RaceDetailsHalfWidth = 0.05f;        // 0x0053042c
static const float RaceDetailsRowHeight = 0.05f;        // 0x00530430
static const float TrackNameScale = 0.5f;               // 0x00530434
static const float PlayerRowHeight = 0.05f;             // 0x0053043c
static const unsigned char ChatCursorString[] = "-";     // 0x00530448
static const float ServerDetailsWidth = 0.5f;           // 0x0053044c
static const float PlayerDetailsWidth = 0.5f;           // 0x00530450

// The race types the network game offers. [name inferred]
static const int RaceTypeStrings[3] = { 0x68, 0x78, 0x79 };   // 0x00530454

// cLobbyDetailsDisplay::cLobbyDetailsDisplay()  (OG 0x004258d0, 0x28 bytes; PS2 0x0032cdf0)
cLobbyDetailsDisplay::cLobbyDetailsDisplay() : cMenuItem(-1)
{
    for (int i = 0; i < 12; i++)
        m_texts[i] = 0;
    m_overlay = 0;
}

// cLobbyDetailsDisplay::End()  (OG 0x00425d70, 0x4b bytes; PS2 0x0032d480)
void cLobbyDetailsDisplay::End()
{
    if (m_overlay != 0) {
        m_overlay->Free();
        m_overlay = 0;
    }
    for (int i = 11; i >= 0; i--) {
        if (m_texts[i] != 0) {
            m_texts[i]->Free();
            m_texts[i] = 0;
        }
    }
    cMenuItem::End();
}

// cLobbyDetailsDisplay::Update(int &, const sEdgeControlData &)  (OG 0x00425dc0, 0x360 bytes; PS2 0x0032d500) -- fill
// the panel: the players' names with the track and the race type, the line being typed with the cursor behind it, or the
// chat lines.
int cLobbyDetailsDisplay::Update(int &result, const sEdgeControlData &ec)
{
    result = -1;
    cNetworkControl *network = gTheGameManager.m_networkControl;
    int line = 0;
    int i;
    switch (m_mode) {
    case 0: {
        for (i = 0; i < 8; i++) {
            unsigned short *name = (unsigned short *)network->GetPlayerName(i);
            if (name != 0)
                m_texts[line++]->SetText(name, 1, 0.0f);
            else
                m_texts[line++]->SetText((unsigned char *)"---", 1, 0.0f);
        }
        int world = network->m_raceSetting27f4;
        int track = network->m_raceSetting27f8;
        if (world < 0 || world >= 5 || track < 1 || track > 5) {
            m_overlay->SetVisibility(0);
            m_texts[line++]->SetText(-1, 0, 0.0f);
            m_texts[line++]->SetText(-1, 0, 0.0f);
        } else {
            m_overlay->props.texture = gTheGameManager.m_overlayTextureMgr->m_tex[0x106 + world];
            m_overlay->SetVisibility(1);
            int id;
            switch (world) {
            case 1:  id = 0x8d; break;
            case 2:  id = 0x97; break;
            case 3:  id = 0x9c; break;
            case 4:  id = 0xa1; break;
            default: id = 0x92; break;
            }
            m_texts[line++]->SetText(id + track - 1, 9, 0.0f);
            switch (network->m_gameMode) {
            case 0:  id = 0x68; break;
            case 2:  id = 0x78; break;
            case 3:  id = 0x79; break;
            default: id = -1;   break;
            }
            m_texts[line++]->SetText(id, 9, 0.0f);
        }
        break;
    }
    case 1: {
        int typing;
        unsigned short *text = network->m_chat.GetEditLine(typing);
        m_texts[line++]->SetText(text, 8, 0.0f);
        typing = typing && gTheGameManager.m_networkControl->ChatIsOpen();
        if (typing) {
            sPoint oldPosition = m_texts[1]->props.position;
            sPoint position = m_texts[0]->props.position;
            position.x += m_texts[0]->GetStringWidth();
            if (m_texts[1]->text[0] != ChatCursorString[0] || !(oldPosition == position)) {
                m_texts[line]->SetPosition(position, -1);
                m_texts[line]->SetText((unsigned char *)ChatCursorString, 0x48, 0.0f);
            }
        } else {
            m_texts[line++]->SetText(-1, 0, 0.0f);
        }
        break;
    }
    case 2:
        for (i = 0; i < 10; i++) {
            unsigned short *text = network->m_chat.GetChatLine(i);
            m_texts[line++]->SetText(text, 8, 0.0f);
        }
        break;
    }
    return 0;
}

// cLobbyDetailsDisplay::FindMenuItemBounds()  (OG 0x00426330, 0xd9 bytes; PS2 0x0032dc20)
void cLobbyDetailsDisplay::FindMenuItemBounds()
{
    switch (m_mode) {
    case 2:
        boundsMin = m_position;
        boundsMax = m_position;
        boundsMax.x += PlayerDetailsWidth;
        boundsMax.y += PlayerRowHeight * 9.0f;
        boundsMax.y += m_texts[11]->GetStringHeight();
        break;
    case 1:
        boundsMin = m_position;
        boundsMax = m_position;
        boundsMax.x += ServerDetailsWidth;
        boundsMax.y += m_texts[0]->GetStringHeight();
        break;
    case 0:
        boundsMin = m_position;
        boundsMax = m_position;
        boundsMax.x += RaceDetailsHalfWidth + RaceDetailsHalfWidth;
        boundsMax.y += RaceDetailsRowHeight * 8.0f;
        FindRaceDetailsTabBounds(bounds2Min, bounds2Max);
        break;
    }
}
