#ifndef LR2_SPECIALCHARS_H
#define LR2_SPECIALCHARS_H

// Special Chars.cpp — cSpecialCharManager: the special-character icon/string lookup table used by
// the text/overlay renderer to substitute inline glyph icons (e.g. "~~X", "~~O") and named-string
// tokens inside wide-char strings. PS2 oracle: Special Chars.cpp (LR2.MAP, 0x2e50d0-0x2e5510).
// PC cluster 0x004c4eb0-0x004c5160. Anchored via cLegoSpecialCharManager::Initialise (FUN_004334c0),
// which reads the InitSpecialCharIcons/InitSpecialCharStrings tables (0x0053fcf0 / ...) and feeds
// Add*/SetNew* per entry. PC layout is +4 vs PS2 (vptr at +0x00 on PC; PS2 had none).
//
// cSpecialCharManager fields (PC):
//   +0x00 vptr
//   +0x04 sSpecialCharIcon*   m_icons[20]
//   +0x54 int                 m_numIcons
//   +0x58 sSpecialCharString* m_strings[16]
//   +0x98 int                 m_numStrings
// size 0x9c.

struct cTextureRect {          // 5 dwords copied wholesale by SetNewSpecialCharIconTexture
    int m[5];                  // 0x14 bytes
};

struct sSpecialCharIcon {
    unsigned short code[16];   // +0x00  inline wide-char code (e.g. L"~~X")
    cTextureRect   rect;       // +0x20  rect.m[0] == texture index (0xffffffff until set)
    float          width;      // +0x34
    float          ratio;      // +0x38
};                             // 0x3c

struct sSpecialCharString {
    unsigned short code[16];        // +0x00  inline wide-char code token
    unsigned short replacement[16]; // +0x20  wide-char replacement string
};

struct cFont;                  // opaque; width query reads +0x18 and +0x20 (both float)

// cTextString — text overlay string; GetScale() @0x004b3ea0, its font/glyph rect ptr sits at +0x208 (PC).
#include "Overlay.h"   // cTextString (spine owner: Overlay.cpp); this TU uses GetScale() 0x004b3ea0

// sOverlayProps — overlay geometry block written by SetSpecialCharOverlayInfo (floats at [1..3], [0xb..0xf]).
// CANONICAL DEFINITION now lives in Overlay.h (included above): this copy declared it `float f[16]` = 0x40,
// but GetOverlay reads +0x50. Removed 2026-08-01 rather than kept alongside -- two definitions of one type
// is the defect, and the smaller one was the wrong one.

struct cSpecialCharManager {
public:
    void*               __vftable;   // +0x00
    sSpecialCharIcon*   m_icons[20]; // +0x04
    int                 m_numIcons;  // +0x54
    sSpecialCharString* m_strings[16]; // +0x58
    int                 m_numStrings;  // +0x98

    void AddSpecialCharIcon(sSpecialCharIcon* icon);               // 0x004c4eb0
    void SetNewSpecialCharIconTexture(int index, cTextureRect& rect); // 0x004c4ed0
    int  GetSpecialCharIconTextureIndex(int index);               // 0x004c4ef0
    void AddSpecialCharString(sSpecialCharString* str);           // 0x004c4f00
    void SetNewSpecialCharString(int index, sSpecialCharString* str); // 0x004c4f20
    unsigned short* GetSpecialCharIconCode(int index);            // 0x004c5100

    int CompareCodeWithString(unsigned short* code, unsigned short* text, int& len); // 0x004c4f30 (this unused)

    int IsCharASpecialCharIcon(unsigned short* text, int& len);   // 0x004c4f70
    int GetSpecialCharIconIndex(unsigned short* text, int& len);  // 0x004c50b0
    int IsCharASpecialCharString(unsigned short* text, int& len, unsigned short*& out); // 0x004c5110

    float GetSpecialCharIconWidth(int index, cFont* font);        // 0x004c5090
    float GetSpecialCharIconWidth(unsigned short* text, int& len, cFont* font); // 0x004c5030
    void  SetSpecialCharOverlayInfo(int index, cTextString* ts, sOverlayProps& props, float& outW); // 0x004c4fc0
};

// NOTE (2026-07-31): the object at 0x00679b74 is the cLegoSpecialCharManager singleton -- declared in
// LegoSpecialChars.h, NOT here. include/GameData.h used to carry a second, misnamed view of it
// (`sGDNameSink` with a method "SetName"); both names were wrong and it has been retired. LR2.MAP settles it:
// SetPlayerName__23cLegoSpecialCharManagerFRC11sPlayerNamei calls SetNewSpecialCharString__19c... -- i.e.
// registering a player name IS registering a special-char replacement string, which is how names reach
// localised text. LegoSpecialChars.h had the method correctly named all along.

#endif // LR2_SPECIALCHARS_H
