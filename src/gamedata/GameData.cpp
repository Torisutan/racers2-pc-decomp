// Game Data.cpp — sGameData (the top-level game-data singleton, gpGameData @0x53e3bc). Holds the live
// player-name table mirrored on adventure start. Backend base.

#include "PlayerName.h"   // sPlayerName (20-byte name buffer)
#include "GameData.h"
#include "FileName.h"     // sFileName (128-byte path value type; ctor 0x004a2320)
#include "Maths.h"        // Vector (value class, 3 floats)
#include "GameControl.h"  // cGameManager spine (this method is emitted into the Game Data.cpp .obj)
#include "Overlay.h"      // gOverlayManager.specialMgr (+0x2494c = 0x00679b74)

// sGameData::SetPlayerName(const sPlayerName& name, int i)  (OG 0x0040ad30, 0x30 bytes; PS2 0x00325xxx) —
// copy the 20-byte name into the table slot @+0x04+i*0x14 (rep movsd), then, if a special-char manager is
// registered (gOverlayManager.specialMgr, 0x00679b74), forward the name to it. PS2 0x00324cc4 loads
// gOverlayManager+0x2494c and calls cLegoSpecialCharManager::SetPlayerName (0x0033eb30) on it unadjusted:
// the registered manager is the cLegoSpecialCharManager, reached by a single-inheritance downcast.
void sGameData::SetPlayerName(const sPlayerName &name, int i)
{
    m_names[i] = name;
    if (gOverlayManager.specialMgr != 0)
        ((cLegoSpecialCharManager *)gOverlayManager.specialMgr)->SetPlayerName(name, i);
}

// cGameManager::InitialiseRaceData()  (OG 0x0040abc0, 0x69 bytes; PS2 0x00324a90) -- reset the embedded
// race/session block (m_raceData @+0x80ec) to its defaults, in the PS2 store order.
void cGameManager::InitialiseRaceData()
{
    m_raceData.m_mode = 0;
    m_raceData.m_gameMode = 0;
    m_raceData.m_world = 0;
    m_raceData.m_track = 1;
    m_raceData.m_numLaps = 1;
    m_raceData.m_numRacers = 1;
    m_raceData.m_difficulty = 1.0f;
    m_raceData.m_catchUp = 0;
    for (int i = 0; i < 8; i++)
        m_raceData.m_racers[i] = 0;
    m_raceData.m_terrain = 0;
    m_raceData.m_viewportLayout = 0;
    m_raceData.m_numLeagueRaces = 0;
    m_raceData.m_leagueRace = 0;
}

// cGameManager::InitialiseInitRaceData()  (OG 0x0040ac30, 0xfe bytes; PS2 0x00324b60, 276 bytes) —
// seed the 8 per-player race-data records (sRacePlayerRecord, stride 0x344 @+0x4c) with defaults.
// All-integer: the float constants 0.1f / -0.4f are materialised as bit patterns, no x87 at all. The seat
// is ONE Vector copy from the stack Vector, and m_character is reset with the inline zeroing ctor
// (`mov ecx,eax; xor eax,eax` + four stores) -- both read off the OG listing.
void cGameManager::InitialiseInitRaceData()
{
    // Loop-invariant: built ONCE on the stack before the loop, then copied into each record. The OG
    // holds it in three stack slots and re-reads them every iteration.
    // **`i` IS DECLARED AND ZEROED *BEFORE* startOffset ON PURPOSE -- DO NOT FOLD IT BACK INTO THE `for`.**
    // The OG stores startOffset.x from a REGISTER (`xor eax,eax` / `mov [esp+16],eax`, 4 bytes), reusing
    // the same zeroed register it needs for the loop counter. With `for (int i = 0; ...)` the counter is
    // zeroed AFTER the Vector is built, so MSVC has no register-zero to hand and emits an 8-byte immediate
    // store (`mov dword ptr [esp+16],0`) instead. Measured 25f, base: 64.2 -> 66.7 skeleton, 35.0 -> 36.2
    // register-normalized; the immediate store left the diff entirely.
    // This is the 25b/25d constant-materialisation family INVERTED: there the OG used immediates where we
    // loaded a value; here the OG uses a REGISTER where we emitted the immediate. Same axis, both signs.
    int i = 0;
    Vector startOffset(0.0f, 0.1f, -0.4f);

    for (; i < 8; i++) {
        sRacePlayerRecord &r = gpRaceData->m_players[i];
        r.m_playerIndex = i;
        r.m_unk04 = -1;
        r.m_racerKind = 1;
        r.m_control = 2;
        r.m_viewport = -1;
        r.m_racerNumber = i + 1;
        r.m_unk18 = 0;
        r.m_controller = 0;
        if (i == 0)
            r.m_unk18 = 9;
        LoadInCarCreationData(sFileName(g_defaultCarNames[i]), (sBrickCreationWrapper *)&r.m_carData);
        // Flat sequential tail, in the oracle's source order (PS2 +0x360..+0x38c == PC +0x314..+0x340).
        r.m_seat = startOffset;                // +0x314  (0.0f, 0.1f, -0.4f)
        r.m_wheelData = &WheelData[0];   // +0x320
        r.m_character = sCharacterInfo();      // +0x324
        r.m_characterId = 1;                   // +0x334
        r.m_upgrades[0] = 0.0f;                // +0x338
        r.m_upgrades[1] = 0.0f;
        r.m_upgrades[2] = 0.0f;
    }

    gpRaceData->m_players[0].m_control = 1;
    gpRaceData->m_players[0].m_viewport = 0;
}
