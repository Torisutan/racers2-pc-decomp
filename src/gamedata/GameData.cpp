// Game Data.cpp — sGameData (the top-level game-data singleton, gpGameData @0x53e3bc). Holds the live
// player-name table mirrored on adventure start. Backend base.

#include "PlayerName.h"   // sPlayerName (20-byte name buffer)
#include "GameData.h"
#include "FileName.h"     // sFileName (128-byte path value type; ctor 0x004a2320)
#include "Maths.h"        // Vector (value class, 3 floats)
#include "GameControl.h"  // cGameManager spine (this method is emitted into the Game Data.cpp .obj)

// sGameData::SetPlayerName(const sPlayerName& name, int i)  (OG 0x0040ad30, 0x30 bytes; PS2 0x00325xxx) —
// copy the 20-byte name into the table slot @+0x04+i*0x14 (rep movsd), then, if the live name sink exists
// (@0x679b74), forward the name to it.
void sGameData::SetPlayerName(const sPlayerName &name, int i)
{
    m_names[i] = *(const sGDName *)&name;
    if (g_legoSpecialCharMgr != 0)
        g_legoSpecialCharMgr->SetPlayerName(name, i);
}

// cGameManager::InitialiseInitRaceData()  (OG 0x0040ac30, 0xfe bytes; PS2 0x00324b60, 276 bytes) —
// seed the 8 per-player race-data records with defaults. Each record is at gpRaceData + i*0x344 + 0x4c
// (raw-offset addressing, the house style for gpRaceData). All-integer: the float constants 0.1f /
// -0.4f are materialised as bit patterns, so there is no x87 in this function at all.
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
        int *p = (int *)&gpRaceData->m_players[i];
        p[0] = i;
        p[1] = -1;
        p[2] = 1;
        p[3] = 2;
        p[4] = -1;
        p[5] = i + 1;
        p[6] = 0;
        p[7] = 0;
        if (i == 0)
            p[6] = 9;
        LoadInCarCreationData(sFileName(g_defaultCarNames[i]), (sBrickCreationWrapper *)(p + 8));
        // Flat sequential tail, in the oracle's source order (PS2 +0x360..+0x38c == PC p+0x314..+0x340).
        *(Vector *)(p + 0xc5) = startOffset;   // +0x314  (0.0f, 0.1f, -0.4f)
        p[0xc8] = (int)&g_defaultWheelData;    // +0x320
        p[0xc9] = 0;                           // +0x324
        p[0xca] = 0;                           // +0x328
        p[0xcb] = 0;                           // +0x32c
        p[0xcc] = 0;                           // +0x330
        p[0xcd] = 1;                           // +0x334
        p[0xce] = 0;                           // +0x338
        p[0xcf] = 0;                           // +0x33c
        p[0xd0] = 0;                           // +0x340
    }

    gpRaceData->m_players[0].m_control = 1;
    gpRaceData->m_players[0].m_viewport = 0;
}
