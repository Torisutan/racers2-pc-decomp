// Lego Special Chars.cpp — cLegoSpecialCharManager (special-character builder). PS2 twin Lego Special Chars.cpp.
// Backend base.

#include "LegoSpecialChars.h"

// cLegoSpecialCharManager::ShutDown()  (OG 0x00433640, 0x36 bytes; PS2 0x0033e960) — clear the two active-count
// fields (@+0x54/+0x98) then return both owned heap buffers (@+0xa0, @+0x9c) to the engine memory system.
void cLegoSpecialCharManager::ShutDown()
{
    m_f98 = 0;
    m_f54 = 0;
    cMemorySystem *ms1 = cMemorySystem::GetMemorySys();
    ms1->FreeMemory(m_bufB);
    cMemorySystem *ms2 = cMemorySystem::GetMemorySys();
    ms2->FreeMemory(m_bufA);
}

// cLegoSpecialCharManager::UnloadTextures()  (OG 0x00433700, 0x47 bytes; PS2 0x0033ea80) — for every live special-
// char icon (high index first), release its texture through the renderer and reset its slot to the empty (-1) rect.
void cLegoSpecialCharManager::UnloadTextures()
{
    cLSCTextureRect rect;
    rect.handle = -1;
    for (int i = g_specialCharIconCount - 1; i >= 0; i--) {
        gpRenderer->UnloadTexture(((cSpecialCharManager *)this)->GetSpecialCharIconTextureIndex(i), 1);
        ((cSpecialCharManager *)this)->SetNewSpecialCharIconTexture(i, *(cTextureRect *)&rect);
    }
}

// cLegoSpecialCharManager::LoadTextures()  (OG 0x00433680, 0x7a bytes; PS2 0x0033e9b0) — for every special-char
// icon, load its source texture through the renderer and store the resulting handle (plus the fixed full-UV rect
// {0,1,1,0}) into the icon's slot via SetNewSpecialCharIconTexture.
void cLegoSpecialCharManager::LoadTextures()
{
    cLSCTextureRect rect;
    rect.handle = 0;
    rect.b = 0;
    rect.u = 1.0f;
    rect.v = 1.0f;
    rect.flag = 0;
    if (g_specialCharIconCount > 0) {
        sSCIconDef *icon = g_specialCharIcons;
        int i = 0;
        do {
            rect.handle = (int)gpRenderer->LoadTexture(icon->name, 0, -1, 1, 1);
            ((cSpecialCharManager *)this)->SetNewSpecialCharIconTexture(i, *(cTextureRect *)&rect);
            icon++;
            i++;
        } while (i < g_specialCharIconCount);
    }
}

// cLegoSpecialCharManager::SetPlayerName(const sPlayerName& name, int idx)  (OG 0x00433750, 0x3c bytes; PS2
// 0x0033eb30) — copy the wide-char name into this player's record (@ this->0xa0 + idx*0x40, name field @+0x20)
// then register it as the special-char string for that slot.
void cLegoSpecialCharManager::SetPlayerName(const sPlayerName &name, int idx)
{
    char *rec = *(char **)((char *)this + 0xa0) + idx * 0x40;
    const unsigned short *s = (const unsigned short *)&name;
    unsigned short *d = (unsigned short *)(rec + 0x20);
    do {
        *d = *s;
        d++;
    } while (*s++ != 0);
    ((cSpecialCharManager *)this)->SetNewSpecialCharString(idx, (sSpecialCharString *)rec);
}

#include "StringTable.h"   // cLocalisationStringsManager *gStringTable @0x00679b70
#include "GameData.h"      // sGameData *gpGameData @0x0053e3bc -- m_names[i] feeds SetPlayerName
#include "BuilderCommon.h" // cOverlayManager gOverlayMgr @0x00655228 (RegisterSpecialCharManager)

// cLegoSpecialCharManager::Initialise()  (OG 0x004334c0, 0x179; PS2
// Initialise__23cLegoSpecialCharManagerFv @0x33e770) -- build both special-char tables and publish them.
//
// Two high-memory blocks are taken up front, sized from the two definition-table counts: one
// sSpecialCharIcon per icon (0x3c) and one sSpecialCharString per string (0x40). Each icon record gets its
// texture name WIDENED from the ASCII definition, its texture rect invalidated (-1), its width scaled by
// 0.75 and its ratio copied, then it is registered with the base manager. Each string record likewise gets
// its code token widened, and its replacement text pulled from the localisation table by id -- a string
// that fails to resolve is simply not registered. The first two player names are then installed as
// special-char strings, and finally the whole manager is published to the overlay manager.
void cLegoSpecialCharManager::Initialise()
{
    m_bufA = cMemorySystem::GetMemorySys()->GetMemoryHigh(g_specialCharIconCount * 0x3c,
                                                          "Special Char Icons");
    m_bufB = cMemorySystem::GetMemorySys()->GetMemoryHigh(g_specialCharStringCount << 6,
                                                          "Special Char Strings");

    sSpecialCharIcon *icon = (sSpecialCharIcon *)m_bufA;
    sSCIconDef *idef = g_specialCharIcons;
    for (int i = 0; i < g_specialCharIconCount; i++) {
        const char *src = idef->name;
        unsigned short *d = icon->code;
        char c;
        do {
            *d = (unsigned char)*src;
            c = *src;
            d++;
            src++;
        } while (c != 0);
        icon->rect.m[0] = -1;
        icon->width = idef->width * 0.75f;
        icon->ratio = *(float *)&idef->ratio;
        ((cSpecialCharManager *)this)->AddSpecialCharIcon(icon);
        idef++;
        icon = (sSpecialCharIcon *)((char *)icon + 0x3c);
    }

    sSpecialCharString *str = (sSpecialCharString *)m_bufB;
    sSCStringDef *sdef = g_specialCharStrings;
    for (int j = 0; j < g_specialCharStringCount; j++) {
        const char *src = sdef->code;
        unsigned short *d = str->code;
        char c;
        do {
            *d = (unsigned char)*src;
            c = *src;
            d++;
            src++;
        } while (c != 0);
        unsigned short *text;
        if (gStringTable->GetString(sdef->stringId, text) != 0) {
            unsigned short *r = str->replacement;
            unsigned short w;
            do {
                *r = *text;
                w = *text;
                r++;
                text++;
            } while (w != 0);
            ((cSpecialCharManager *)this)->AddSpecialCharString(str);
        }
        sdef++;
        str = (sSpecialCharString *)((char *)str + 0x40);
    }

    for (int k = 0; k < 2; k++)
        SetPlayerName(*(const sPlayerName *)&gpGameData->m_names[k], k);

    gOverlayMgr.RegisterSpecialCharManager((cSpecialCharManager *)this);
}
