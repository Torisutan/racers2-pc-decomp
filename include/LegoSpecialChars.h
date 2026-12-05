#ifndef LR2_LEGOSPECIALCHARS_H
#define LR2_LEGOSPECIALCHARS_H

#include "SpecialChars.h"   // cSpecialCharManager -- the REAL owner of GetSpecialCharIconTextureIndex
                            // 0x004c4ef0 / SetNewSpecialCharIconTexture 0x004c4ed0 /
                            // SetNewSpecialCharString 0x004c4f20 (these were mis-attributed here).

// Lego Special Chars.cpp — cLegoSpecialCharManager: builds/owns the special-character (custom minifig
// head/name) data. PS2 twin Lego Special Chars.cpp / cLegoSpecialCharManager. PC cluster 0x004334a0-
// 0x0043378c (Initialise 0x4334c0, ShutDown 0x433640, LoadTextures 0x433680, UnloadTextures 0x433700).
// Distinct from cSpecialCharManager (Special Chars.cpp). Two heap allocations @+0x9c/+0xa0.

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys (0x4a3ed0) + FreeMemory (0x4a4150)
#include "PlayerName.h"     // sPlayerName (20-byte wide-char name buffer)

#include "Renderer.h"

// Initialise widens the inline token. LoadTextures reads the texture filename pointer at +0x10.
// Member names are inferred from those two callers on PC and PAL.
struct sSCIconDef {
    char        code[16];
    const char* textureName;
    float       aspectRatio;
    float       heightScale;
};
extern sSCIconDef InitSpecialCharIcons[];   // 0x0053fcf0 (PS2 InitSpecialCharIcons)

// The special-char STRING definition table (0x14 stride): an inline code token plus the localisation id
// whose wide text becomes the replacement.
struct sSCStringDef {
    char code[0x10];    // +0x00
    int  stringId;      // +0x10
};                      // 0x14
extern sSCStringDef InitSpecialCharStrings[];   // 0x0053fe10 (PS2 InitSpecialCharStrings)
struct cLegoSpecialCharManager : cSpecialCharManager {
    sSpecialCharIcon*   m_iconData;    // +0x9c
    sSpecialCharString* m_stringData;  // +0xa0

    void Initialise();  // 0x004334c0 (PS2 Initialise__23cLegoSpecialCharManagerFv @0x33e770)
    void ShutDown();    // 0x00433640 (PS2 0x0033e960)  clear state, free the +0xa0/+0x9c heap buffers
    void SetPlayerName(const sPlayerName& name, int idx);  // 0x00433750 (PS2 0x0033eb30)  copy name into slot + register
    void LoadTextures();    // 0x00433680 (PS2 0x0033e9b0)  load every special-char icon texture into its slot
    void UnloadTextures();  // 0x00433700 (PS2 0x0033ea80)  release every special-char icon texture
};

typedef char _chk_lsc_defs[(sizeof(sSCIconDef) == 0x1c && offsetof(sSCIconDef, textureName) == 0x10 &&
                            sizeof(sSCStringDef) == 0x14 && offsetof(sSCStringDef, stringId) == 0x10) ? 1 : -1];
typedef char _chk_lsc_manager[(sizeof(cLegoSpecialCharManager) == 0xa4 && offsetof(cLegoSpecialCharManager, m_iconData) == 0x9c) ? 1 : -1];

// The singleton. TYPE is oracle-attested; the POINTER name is REPO-LOCAL (LR2.MAP exports no data symbol for
// it). Consolidated here 2026-07-31 from include/GameData.h, which declared the same object as
// `sGDNameSink* g_gdNameSink` -- a duplicate view under two wrong names.
extern cLegoSpecialCharManager *g_legoSpecialCharMgr;   // 0x00679b74  [name repo-local, type attested]

#endif // LR2_LEGOSPECIALCHARS_H
