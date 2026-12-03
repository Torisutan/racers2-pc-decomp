#ifndef LR2_LEGOSPECIALCHARS_H
#define LR2_LEGOSPECIALCHARS_H

#include "SpecialChars.h"   // cSpecialCharManager -- the REAL owner of GetSpecialCharIconTextureIndex
                            // 0x004c4ef0 / SetNewSpecialCharIconTexture 0x004c4ed0 /
                            // SetNewSpecialCharString 0x004c4f20 (these were mis-attributed here).

// Lego Special Chars.cpp — cLegoSpecialCharManager: builds/owns the special-character (custom minifig
// head/name) data. PS2 twin Lego Special Chars.cpp / cLegoSpecialCharManager. PC cluster ~0x004335xx-
// 0x004337xx (Initialise ~0x433540, ShutDown 0x433640, LoadTextures 0x433680, UnloadTextures 0x433700).
// Distinct from cSpecialCharManager (Special Chars.cpp). Two heap allocations @+0x9c/+0xa0.

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys (0x4a3ed0) + FreeMemory (0x4a4150)
#include "PlayerName.h"     // sPlayerName (20-byte wide-char name buffer)

// The render god-object (gpRenderer @0x549dfc); UnloadTexture releases a texture, LoadTexture loads one by name.
#include "Renderer.h"   // cRenderer spine -- LoadTexture 0x004c0b70 / UnloadTexture 0x004c0ee0
// 0x00549dfc is the cRenderer god-object singleton. This TU's view type is kept (it encodes the slots
// this consumer uses) but reaches the ONE canonical global by cast -- a cast-only view adds no symbol.
struct cRenderer;
extern cRenderer *gpRenderer;   // 0x00549dfc (the canonical name for this object)
extern int g_specialCharIconCount;    // 0x0053fe08  live special-char icon count
// The special-char icon definition table (0x1c stride). CORRECTED 2026-07-31 by
// cLegoSpecialCharManager::Initialise 0x004334c0, which widens the texture name by reading BYTES AT def+0
// (`lea` of the record, no pointer load) -- so `name` is an INLINE ARRAY, not a `char *`, and the table
// starts at 0x0053fcf0 rather than 0x0053fd00. width/ratio sit at +0x14/+0x18.
struct sSCIconDef {
    char  name[0x14];   // +0x00  source texture name (inline)
    float width;        // +0x14  scaled by 0.75 into the icon record
    int   ratio;        // +0x18
};                      // 0x1c
extern sSCIconDef g_specialCharIcons[];   // 0x0053fcf0 (PS2 InitSpecialCharIcons)

// The special-char STRING definition table (0x14 stride): an inline code token plus the localisation id
// whose wide text becomes the replacement.
struct sSCStringDef {
    char code[0x10];    // +0x00
    int  stringId;      // +0x10
};                      // 0x14
extern sSCStringDef g_specialCharStrings[];   // 0x0053fe10 (PS2 InitSpecialCharStrings)
extern int          g_specialCharStringCount; // 0x0053fed8
// A texture-rect record passed to SetNewSpecialCharIconTexture (0x14 bytes): a texture handle, an int, a u/v
// scale pair (floats), and a flag. UnloadTextures sets only the handle (-1); LoadTextures fills the whole rect.
struct cLSCTextureRect { int handle; int b; float u; float v; int flag; };

struct cLegoSpecialCharManager {
    char  _pad0[0x54];
    int   m_f54;        // +0x54  active-count/state (cleared on shutdown)
    char  _pad1[0x40];
    int   m_f98;        // +0x98  active-count/state (cleared on shutdown)
    void *m_bufA;       // +0x9c  heap buffer
    void *m_bufB;       // +0xa0  heap buffer: the sSpecialCharString array SetPlayerName indexes
                        //        (stride 0x40; the name is copied into the +0x20 `replacement` field)

    void Initialise();  // 0x004334c0 (PS2 Initialise__23cLegoSpecialCharManagerFv @0x33e770)
    void ShutDown();    // 0x00433640 (PS2 0x0033e960)  clear state, free the +0xa0/+0x9c heap buffers
    void SetPlayerName(const sPlayerName& name, int idx);  // 0x00433750 (PS2 0x0033eb30)  copy name into slot + register
    void LoadTextures();    // 0x00433680 (PS2 0x0033e9b0)  load every special-char icon texture into its slot
    void UnloadTextures();  // 0x00433700 (PS2 0x0033ea80)  release every special-char icon texture
    // base cSpecialCharManager methods (declared-only, reloc-masked; `this` at offset 0):
};

// The singleton. TYPE is oracle-attested; the POINTER name is REPO-LOCAL (LR2.MAP exports no data symbol for
// it). Consolidated here 2026-07-31 from include/GameData.h, which declared the same object as
// `sGDNameSink* g_gdNameSink` -- a duplicate view under two wrong names.
extern cLegoSpecialCharManager *g_legoSpecialCharMgr;   // 0x00679b74  [name repo-local, type attested]

#endif // LR2_LEGOSPECIALCHARS_H
