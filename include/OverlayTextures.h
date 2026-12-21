#ifndef LR2_OVERLAYTEXTURES_H
#define LR2_OVERLAYTEXTURES_H

// Overlay Textures.cpp — cOverlayTextureManager, the front-end/HUD overlay-texture loader/cache. PS2 oracle:
// Overlay Textures.cpp. PC cluster ~0x00437350+. Load*/Remove* pairs load or free groups of overlay textures
// (via cRenderer::LoadTexture / UnloadTexture) into a big handle+UV table on the manager. Backend base.
// Located via the texture-path string "Game Data\Frontend\Frontend bits\Misc\Cursors.tga" @0x0054197c.

#include "Renderer.h"                    // cRenderer::LoadTexture (0x4c0b70) / UnloadTexture (0x4c0ee0)
extern const char g_frontendCursorPath[];// 0x0054197c

struct sCharacterInfo;                            // opaque; RemovePlayerFaceTextures uses only its (non-)null-ness
struct sFileName;                                 // 128-byte path holder (include/FileName.h); GetPlayerFaceFileName out-param

// The bodypart manager singleton (@0x00554494), viewed here only for the two base indices
// GetPlayerFaceIndex subtracts: the head base @+0x458 and the face base @+0x470.
struct cOTBodypartBases { char _pad[0x458]; int headBase; char _pad2[0x470 - 0x45c]; int faceBase; };
// 0x00554494 is ONE object; this TU's `cOTBodypartBases` view is kept (it models only the slots/fields this
// consumer uses) but now reaches the canonical global by cast -- a cast-only view adds no symbol.
struct cBodypartManager;
// gBodypartMgr: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// NOTE on GetPlayerFaceIndex (0x004359a0): its `this` is UNUSED, but the OG still ends in `ret 4`,
// i.e. the callee cleans one stacked arg — it is a real __thiscall MEMBER with a dead this, NOT a
// __cdecl free function. Declared inside the class below.

// sOverlayUV / sOverlayTexture moved to include/Overlay.h (03.12.2026): a cOverlay carries one record
// at +0x30 that cHUD copies out of this table whole.
#include "Overlay.h"

struct cOverlayTextureManager {
    unsigned        m_loaded;                     // +0x0000  group-loaded bits (1 HUD, 2 text box, 4 char faces,
                                                  //          8 player faces, 0x10 menu, 0x20 menu box, 0x40 2nd bg,
                                                  //          0x80 circular thing, 0x100 cursor, 0x200 loading)
    sOverlayTexture m_tex[0x118];                 // +0x0004  the record table (ctor loop count 0x118)
    int             m_playerFace[2];              // +0x15e4  live-player face record indices (-1 = empty)

    cOverlayTextureManager();                     // 0x00434240 [REIMPL base — store-0 COMDAT artifact + -1 reg-coloring]
    // [inferred], inlined in LoadLoadingScreenTextures
    void SetTextureUVs(int slot, float u0, float v0, float u1, float v1)
    {
        m_tex[slot].m_uv[0].u = u0;
        m_tex[slot].m_uv[0].v = v0;
        m_tex[slot].m_uv[1].u = u1;
        m_tex[slot].m_uv[1].v = v1;
    }
    void LoadMouseCursorTextures();               // 0x00437380
    // Both __thiscall on this class (the call sites do `mov ecx,esi` first). The PC OUTLINES these two
    // UV-table helpers; the PS2 twin inlines their stores. No PS2 symbols, so FUN_ names are kept.
    // NOTE: `slot` is the 5th positional arg, NOT the first (the OG body reads [esp+0x14] for it; the call at
    // 0x434d32 pushes arg1=a=5, arg2=b, arg3=c). The existing call sites were already positionally correct.
    void Fn434d90(int a, int b, int c, int d, int slot, float invW, float invH);   // 0x00434d90
    void Fn434e00(int slot);                      // 0x00434e00
    // Per-world character-face bitmask lookup (which of the 8 face slots exist in a given world). Real
    // oracle name (.mwcats_ merged symbol GetWorldCharacterFaceMask__22cOverlayTextureManagerFi, Overlay
    // Textures.cpp); no standalone PS2 body (merged/inlined on PS2) -> name-only, PC listing is authority.
    // __thiscall member with a DEAD this (RET 4 cleans the one int arg); called by LoadCharacterFaceTextures.
    int  GetWorldCharacterFaceMask(int world);    // 0x00434e70
    void RemoveMouseCursorTextures();             // 0x00437400
    void RemoveSecondaryCircularThingTextures();  // 0x00437350
    void RemoveSecondaryBackGroundTextures();     // 0x00436f20
    void RemoveLoadingScreenTextures(int mode);   // 0x00437770
    void RemoveMenuTextures(int mode);            // 0x00436070
    void RemovePlayerFaceTextures(const sCharacterInfo *info); // 0x00435bc0
    void RemoveCharacterFaceTextures(int world);              // 0x00435870 (PS2 0x003425a0)
    void LoadPlayerFaceTextures(const sCharacterInfo *info);  // 0x00435b40
    int  GetPlayerFaceIndex(const sCharacterInfo *info);       // 0x004359a0 (PS2 0x00342720; dead this)
    // Build "Game Data\HUD\Text box faces\Player faces %d.tga" into `out` from a face index. Real oracle
    // name (GetPlayerFaceFileName__22cOverlayTextureManagerFR9sFileNamei, Overlay Textures.cpp). __thiscall
    // member with a DEAD this (out=[esp+4], idx=[esp+8], RET 8), same dead-this shape as GetPlayerFaceIndex.
    void GetPlayerFaceFileName(sFileName &out, int idx);       // 0x00435970
    void LoadPlayerFace(int idx);                              // 0x00435a30 (PS2 LoadPlayerFace__22...Fi)
    void LoadHUDTextures(int mode);               // 0x004342a0 (PS2 0x00340de0) [IDENTIFIED — big load-list]
    void RemoveHUDTextures(int mode);             // 0x00434b20
    void RemoveTextBoxTextures();                 // 0x00434e30
    // Attested Load* siblings the per-TU views carried (ps2_query cOverlayTextureManager,
    // owner Overlay Textures.cpp):
    void LoadTextBoxTextures();                   // 0x00434bc0 (PS2 0x00341960)
    void LoadSecondaryCircularThingTextures();    // 0x00436f50 (PS2 0x00344020)
    void LoadSecondaryBackGroundTextures();       // 0x00436e10 (PS2 0x00343e90)
    void RemoveMenuBoxTextures(int mode);         // 0x00436af0
    // Big load-lists (IDENTIFIED — located + structure decoded, not reconstructed; each is guarded by the same
    // flag bit its Remove* sibling clears, which is how the address<->name mapping was body-confirmed):
    void LoadCharacterFaceTextures(int world);    // 0x00434ed0 (PS2 0x00341b90) [flag bit 0x4; uses GetWorldCharacterFaceMask]
    void LoadMenuTextures(int mode);              // 0x00435c40 (PS2 0x00342c00) [flag bit 0x10]
    void LoadMenuBoxTextures(int mode);           // 0x004360d0 (PS2 0x00343140) [flag bit 0x20; was mislabeled "Acquire"]
    void LoadLoadingScreenTextures(int mode);     // 0x00437430 (PS2 0x003445e0) [flag bit 0x200]
};
typedef char sOverlayTexture_size_check[sizeof(sOverlayTexture) == 0x14 ? 1 : -1];
typedef char cOverlayTextureManager_size_check[sizeof(cOverlayTextureManager) == 0x15ec ? 1 : -1];

// The overlay-texture manager singleton @0x00554488. TYPE is oracle-attested (class
// cOverlayTextureManager, Overlay Textures.cpp); the NAME is NOT -- LR2.MAP has no data symbol for it,
// so `g_overlayTexMgr` is REPO-LOCAL (TODO: attest). It replaced the per-TU views cOverlayTextureManager
// (GameControl.h) and cOverlayTextureManager (CircularThing.h), which aliased the same slot.
// g_overlayTexMgr: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

#endif // LR2_OVERLAYTEXTURES_H
