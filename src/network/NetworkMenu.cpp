// NetworkMenu.cpp -- cLobbyDetailsDisplay, the race, server and player panels of the network lobby. PS2 oracle:
// Network menu.cpp. See include/NetworkMenu.h. Backend sp5. Not written yet: Begin 0x00425900,
// Update 0x00425dc0, FindRaceDetailsTabBounds 0x00426130.

#include "NetworkMenu.h"
#include "GameControl.h"   // gTheGameManager
#include "MenuCtor.h"      // cMenuManager::GetMaxTrackNameWidth
#include "MathsConstants.h"

// Where the parts of the race panel sit. Names from LR2.MAP.
static const sPoint WorldIconOffset(0.18f, 0.1f);       // 0x00561a10
static const sPoint TrackNameOffset(0.18f, 0.17f);      // 0x00561a20
static const sPoint RaceTypeStringOffset(0.18f, 0.0f);  // 0x00561a08

// Sizes of the three panels. Names [inferred].
static const float RaceDetailsHalfWidth = 0.05f;        // 0x0053042c
static const float RaceDetailsRowHeight = 0.05f;        // 0x00530430
static const float TrackNameScale = 0.5f;               // 0x00530434
static const float PlayerRowHeight = 0.05f;             // 0x0053043c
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
