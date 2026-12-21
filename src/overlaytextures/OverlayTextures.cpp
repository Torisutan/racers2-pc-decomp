// Overlay Textures.cpp — cOverlayTextureManager (PC reconstruction). PS2 oracle: Overlay Textures.cpp.
// See include/OverlayTextures.h for layout/anchors. Backend base.

#include "OverlayTextures.h"
#include "MathsConstants.h"
#include "MiniFigConstants.h"

// Shared array-construct helpers for the ctor (reloc-masked): ArrayConstruct (0x00401020) calls the element
// ctor `count` times; TrivialElementCtor (0x00409190) is the per-slot POD ctor passed to it.
#include "ArrayConstruct.h"

#include "FileName.h"                    // sFileName (128-byte path buffer) — GetPlayerFaceFileName out-param
#include <string.h>                     // strlen -- VC6 /Oi inlines it as the OG repne scasb (PS2 0x343e90 calls strlen)
#include "PoolConstants.h"
extern "C" int __cdecl sprintf(char *buf, const char *fmt, ...);   // 0x00519f9f (CRT)

// Fn434b00 (OG 0x00434b00, 0x14 bytes) — set a texture record's overlay-quad UV to the default {0, 1.0f,
// 1.0f, 0} @rec+4/+8/+0xc/+0x10 (the handle sits at rec+0, stored by the caller). A __fastcall free helper
// (record pointer in ECX, bare RET); called 5x from LoadHUDTextures right after each LoadTexture. No PS2
// symbol (inlined on PS2). Plain float stores on the typed record: VC6 hoists the repeated 0 / 1.0f bit patterns into
// EDX / EAX by itself (the former int `zero`/`one` locals were unnecessary -- removed 10.12.2026, bytes unchanged).
void __fastcall Fn434b00(cTextureRect *rec)
{
    rec->m_uv[0].u = 0.0f;
    rec->m_uv[0].v = 1.0f;
    rec->m_uv[1].u = 1.0f;
    rec->m_uv[1].v = 0.0f;
}

// cOverlayTextureManager::cOverlayTextureManager()  (OG 0x00434240, 0x60 bytes; PS2 0x00340d10) — m_loaded is cleared
// before the compiler-generated construction of m_tex (cTextureRect's default ctor), so it is in the initialiser
// list; the body marks every record and both player faces empty.
cOverlayTextureManager::cOverlayTextureManager()
    : m_loaded(0)
{
    int i;
    for (i = 0; i < 0x118; i++)
        m_tex[i].m_handle = -1;
    for (i = 0; i < 2; i++)
        m_playerFace[i] = -1;
}

// Two float constants the overlay-quad UV math reads (values irrelevant to the byte-match — the loads are
// reloc-masked; kept `extern` so MSVC can't fold them and must emit the FADD/FSUBR against the global):
//   g_pt49000001_52f404 @0x0052f404 — added to X coords / subtracted from Y coords before scaling (a half-texel bias)
//   g_one52f2d0  @0x0052f2d0 = 1.0f — the V-axis flip base (v = 1.0 - scaledY)

// cOverlayTextureManager::Fn434d90(int a,int b,int c,int d,int slot,float invW,float invH)  (OG 0x00434d90,
// 0x5f bytes) — fill a texture record's overlay-quad UV rectangle from integer pixel coords a,b,c,d scaled by
// invW/invH, with the half-texel bias and the V-flip. Writes rec+8/+0xc/+0x10 (= base[slot*5+2..4]) and the
// next record's handle slot rec+0x14 (= base[slot*5+5]). __thiscall member, RET 0x1c (7 stacked args). No PS2
// symbol (inlined on PS2). The x87 sequence is single-stack/linear (FILD; FADD/FSUB bias; FMUL inv; [FSUBR
// flip]; FSTP) so it byte-matches without scheduling ambiguity; address calc reuses the Fn434e00 two-index shape.
void cOverlayTextureManager::Fn434d90(int a, int b, int c, int d, int slot, float invW, float invH)
{
    m_tex[slot].m_uv[0].u = ((float)a + g_pt49000001_52f404) * invW;
    m_tex[slot].m_uv[0].v = g_one52f2d0 - ((float)b + g_pt49000001_52f404) * invH;
    m_tex[slot].m_uv[1].u = ((float)c - g_pt49000001_52f404) * invW;
    m_tex[slot].m_uv[1].v = g_one52f2d0 - ((float)d - g_pt49000001_52f404) * invH;
}

// cOverlayTextureManager::RemoveCharacterFaceTextures(int world)  (OG 0x00435870, 196B; PS2 0x003425a0) —
// if the character-face group is loaded (flag bit 2 @+0), clear it and free each present face texture: the
// per-world face bitmask (GetWorldCharacterFaceMask) selects which of 13 face slots exist; for each set bit i
// (12..0) a switch maps i to the record index (0x32 + i*4, but i==12 -> 0x61) and UnloadTexture(this[slot*5+1]).
// Real oracle name (RemoveCharacterFaceTextures__22cOverlayTextureManagerFi). GetWorldCharacterFaceMask is
// called reusing ecx=this (it never clobbers ecx before the call), matching the OG's absent thiscall reload.
void cOverlayTextureManager::RemoveCharacterFaceTextures(int world)
{
    if (m_loaded & 4) {
        m_loaded &= ~4u;
        unsigned mask = (unsigned)GetWorldCharacterFaceMask(world);
        int n = 13;
        do {
            int i = n - 1;
            if (mask & (1u << i)) {
                // Cases are written high->low so MSVC lays the case blocks out in the OG's physical order
                // (case 12 at the lowest address down to case 0).
                int slot;
                switch (i) {
                case 12: slot = 0x61; break;
                case 11: slot = 0x5e; break;
                case 10: slot = 0x5a; break;
                case 9:  slot = 0x56; break;
                case 8:  slot = 0x52; break;
                case 7:  slot = 0x4e; break;
                case 6:  slot = 0x4a; break;
                case 5:  slot = 0x46; break;
                case 4:  slot = 0x42; break;
                case 3:  slot = 0x3e; break;
                case 2:  slot = 0x3a; break;
                case 1:  slot = 0x36; break;
                case 0:  slot = 0x32; break;
                }
                gpRenderer->UnloadTexture(m_tex[slot].m_handle, 1);
            }
            n = i;
        } while (n > 0);
    }
}

// cOverlayTextureManager::LoadPlayerFaceTextures(const sCharacterInfo*)  (OG 0x00435b40, 0x7c bytes; PS2
// LoadPlayerFaceTextures__22cOverlayTextureManagerFPC14sCharacterInfo) — when info!=0, record this character's
// face into the first free of two live-player slots (@+0x15e4/+0x15e8, -1 = empty) and LoadPlayerFace it; do
// nothing if both slots are taken. When info==0, load ALL 100..0xa3 face textures once (guarded by flag bit 3).
// PS2 0x3427c0 shape: the early-out tests come first, then a second test of info selects the work.
void cOverlayTextureManager::LoadPlayerFaceTextures(const sCharacterInfo *info)
{
    if (info) {
        if (m_playerFace[0] != -1 && m_playerFace[1] != -1)
            return;
    } else {
        if (m_loaded & 8)
            return;
        m_loaded |= 8;
    }

    if (info) {
        int idx = GetPlayerFaceIndex(info);
        if (m_playerFace[0] == -1)
            m_playerFace[0] = idx;
        else
            m_playerFace[1] = idx;
        LoadPlayerFace(idx);
    } else {
        for (int i = 100; i <= 163; i++)
            LoadPlayerFace(i);
    }
}

// cOverlayTextureManager::LoadPlayerFace(int idx)  (OG 0x00435a30, 264B; PS2 LoadPlayerFace__22...Fi) — load
// one player-face texture into record `idx` and set its UV rect. The face atlas is 2x2: the low two bits of
// idx pick the quadrant (b0 = (idx&1)<<7 = 0/0x80 as the X pixel origin; b1 = ((idx>>1)&1)<<7 = the Y origin),
// and each coord is scaled by g_pt00390625_5309ec with the shared half-texel bias + V-flip (same UV math as Fn434d90).
// Builds the filename via GetPlayerFaceFileName into a stack sFileName, then LoadTexture -> record+4.
// Real oracle name. The byte-origin spill/reload + the arg-push/x87 interleave is a whole-fn scheduling floor.
void cOverlayTextureManager::LoadPlayerFace(int idx)
{
    sFileName fn;
    GetPlayerFaceFileName(fn, idx);
    unsigned char b0 = (unsigned char)(((idx & 3) & 1) << 7);
    unsigned char b1 = (unsigned char)((((idx & 3) >> 1) & 1) << 7);
    sOverlayTexture *rec = &m_tex[idx];
    rec->m_handle = gpRenderer->LoadTexture(fn.name, 0, -1, 1, 1);
    rec->m_uv[0].u = ((float)b0 + g_pt49000001_52f404) * g_pt00390625_5309ec;
    rec->m_uv[0].v = g_one52f2d0 - ((float)b1 + g_pt49000001_52f404) * g_pt00390625_5309ec;
    rec->m_uv[1].u = ((float)(unsigned char)(b0 + 0x7f) - g_pt49000001_52f404) * g_pt00390625_5309ec;
    rec->m_uv[1].v = g_one52f2d0 - ((float)(unsigned char)(b1 + 0x7f) - g_pt49000001_52f404) * g_pt00390625_5309ec;
}

// cOverlayTextureManager::GetPlayerFaceFileName(sFileName&, int)  (OG 0x00435970, 0x27 bytes) — format the
// player-face texture path "...\Player faces %d.tga" into `out`, where the file number is (idx-100)/4 + 1
// (idx is a face index from GetPlayerFaceIndex, always >=100). Real oracle name; __thiscall member with a
// DEAD this (out=[esp+4], idx=[esp+8], RET 8). Called by LoadPlayerFace/LoadPlayerFaceTextures @0x435a54.
void cOverlayTextureManager::GetPlayerFaceFileName(sFileName &out, int idx)
{
    sprintf(out.name, "Game Data\\HUD\\Text box faces\\Player faces %d.tga", (idx - 100) / 4 + 1);
}

// cOverlayTextureManager::Fn434e00(int slot)  (OG 0x00434e00, 0x2d bytes) — reset a texture record's overlay-
// quad UV to the default {0, 1.0f, 1.0f} and clear the NEXT record's handle. Records are stride 0x14 (5 ints)
// based at `this`; rec = &recs[slot], writes rec+8=0, rec+0xc=1.0f, rec+0x10=1.0f, and recs[slot+1].handle=0.
// __thiscall member (call sites do `mov ecx,esi`). No PS2 symbol (inlined on PS2) -> FUN_-style name kept.
void cOverlayTextureManager::Fn434e00(int slot)
{
    m_tex[slot].m_uv[0].u = 0.0f;
    m_tex[slot].m_uv[0].v = 1.0f;
    m_tex[slot].m_uv[1].u = 1.0f;
    m_tex[slot].m_uv[1].v = 0.0f;
}

// cOverlayTextureManager::GetWorldCharacterFaceMask(int)  (OG 0x00434e70, 0x40 bytes) — dense jump-table
// switch mapping a world id (0..4) to the bitmask of which character-face slots that world uses; default 0x90.
// Real oracle name (.mwcats_ merged; no PS2 body). __thiscall member, `this` UNUSED but RET 4 (callee cleans
// the one int arg), so it must be a member with a dead this. All cases have the identical `return const;`
// shape, so MSVC emits the uniform `cmp eax,4; ja default; jmp [table]` jump table with no case peeling.
// og-size = 0x40 (instructions end at 0x434eb0; the 20-byte jump table + 12 nop pad are data, reloc-masked).
int cOverlayTextureManager::GetWorldCharacterFaceMask(int world)
{
    switch (world) {
    case 0: return 0xfc;
    case 1: return 0x380;
    case 2: return 0x1083;
    case 3: return 0x1c00;
    case 4: return 0xa0a;
    default: return 0x90;
    }
}

// cOverlayTextureManager::LoadTextBoxTextures()  (OG 0x00434bc0, 0x1c2; PS2
// LoadTextBoxTextures__22cOverlayTextureManagerFv 0x341960) -- body-confirmed.
// Load the two text-box textures and fill their handle+UV entries. Guarded by bit 1 of the flag
// word @+0 so it only runs once. The UV constants are written as raw dword bit patterns because
// the OG stores them as IMMEDIATES (mov dword ptr [esi+disp], imm32); MSVC hoists the recurring
// 0x3f6a0a3d into a register by itself. NOTE the PC values differ from the PS2 twin in the low bit
// (PC 0x3f6a0a3d vs PS2 0x3f6a0a3e) -- the two builds computed these UVs slightly differently, so
// the PC listing is the authority here, not the twin.
void cOverlayTextureManager::LoadTextBoxTextures()
{
    if ((m_loaded & 2) == 0) {
        m_loaded |= 2;
        unsigned int h = (unsigned int)gpRenderer->LoadTexture(
            "Game Data\\HUD\\Text Box\\text box.tga", 0, -1, 1, 1);
        m_tex[40].m_handle = h;
        m_tex[40].m_uv[0].u = 0.08578125f;
        m_tex[40].m_uv[0].v = 0.9142187f;
        m_tex[40].m_uv[1].u = 0.41421875f;
        m_tex[40].m_uv[1].v = 0.5857813f;
        m_tex[41].m_handle = h;
        m_tex[41].m_uv[0].u = 0.5701563f;
        m_tex[41].m_uv[0].v = 0.9142187f;
        m_tex[41].m_uv[1].u = 0.8985937f;
        m_tex[41].m_uv[1].v = 0.5857813f;
        m_tex[42].m_handle = h;
        m_tex[42].m_uv[0].u = 0.5701563f;
        m_tex[42].m_uv[0].v = 0.42984375f;
        m_tex[42].m_uv[1].u = 0.8985937f;
        m_tex[42].m_uv[1].v = 0.10140625f;
        m_tex[43].m_handle = h;
        m_tex[43].m_uv[0].u = 0.08578125f;
        m_tex[43].m_uv[0].v = 0.42984375f;
        m_tex[43].m_uv[1].u = 0.41421875f;
        m_tex[43].m_uv[1].v = 0.10140625f;
        m_tex[44].m_handle = h;
        m_tex[44].m_uv[0].u = 0.47640625f;
        m_tex[44].m_uv[0].v = 0.9142187f;
        m_tex[44].m_uv[1].u = 0.5079687f;
        m_tex[44].m_uv[1].v = 0.5857813f;
        m_tex[45].m_handle = h;
        m_tex[45].m_uv[0].u = 0.5701563f;
        m_tex[45].m_uv[0].v = 0.5235937f;
        m_tex[45].m_uv[1].u = 0.8985937f;
        m_tex[45].m_uv[1].v = 0.49203125f;
        m_tex[46].m_handle = h;
        m_tex[46].m_uv[0].u = 0.47640625f;
        m_tex[46].m_uv[0].v = 0.42984375f;
        m_tex[46].m_uv[1].u = 0.5079687f;
        m_tex[46].m_uv[1].v = 0.10140625f;
        m_tex[47].m_handle = h;
        Fn434d90(5, 0x1e, 0x1b, 0x21, 0x2f, 0.015625f, 0.015625f);
        m_tex[48].m_handle = h;
        Fn434d90(0x15, 0x15, 0x2a, 0x2a, 0x30, 0.015625f, 0.015625f);
        h = (unsigned int)gpRenderer->LoadTexture(
            "Game Data\\HUD\\Text Box\\text box arrow.tga", 0, -1, 1, 1);
        m_tex[49].m_handle = h;
        Fn434e00(0x31);
    }
}

// cOverlayTextureManager::LoadSecondaryBackGroundTextures()  (OG 0x00436e10, 260B; PS2 0x00343e90) — once
// (flag bit 0x40 @+0), load the 16 secondary-menu background tiles: 4 colours {Blue,Red,Yellow,Orange} x 4
// numbered variants each, into the record table @+0x1238 (stride 0x14, default UV quad {0,1,1,0}). The OG
// sprintf's the path once per colour with a literal '1' then patches the digit char in place for variants 2-4.
// Real oracle name (LoadSecondaryBackGroundTextures__22cOverlayTextureManagerFv). PS2 0x343e90 shape: strlen
// (VC6 /Oi -> the OG repne scasb), an inner record pointer copied from the outer one with BOTH advanced per
// texture. 90.9 (was 64.0). Residual: the OG hoists 1.0f into EBP and pushes a literal 0 for LoadTexture's
// eMapType argument; ours hoists 0 (param 2 is still declared int, see Renderer.h).
void cOverlayTextureManager::LoadSecondaryBackGroundTextures()
{
    if ((m_loaded & 0x40) == 0) {
        m_loaded |= 0x40;
        sFileName fn;
        const char *colors[4] = { "Blue", "Red", "Yellow", "Orange" };
        sOverlayTexture *rec = &m_tex[0xe9];
        for (int ci = 0; ci < 4; ci++) {
            sprintf(fn.name, "Game Data\\Frontend\\Background\\%s\\Back%s1.tga", "PC", colors[ci]);
            int len = strlen(fn.name);
            sOverlayTexture *r = rec;
            for (int n = 0; n < 4; n++) {
                fn.name[len - 5] = (char)('1' + n);
                r->m_handle  = gpRenderer->LoadTexture(fn.name, 0, -1, 1, 1);
                r->m_uv[0].u = 0.0f;
                r->m_uv[0].v = 1.0f;
                r->m_uv[1].u = 1.0f;
                r->m_uv[1].v = 0.0f;
                r++;
                rec++;
            }
        }
    }
}

// cOverlayTextureManager::LoadSecondaryCircularThingTextures()  (OG 0x00436f50, 1013B; PS2 0x00344020) —
// once (flag bit 0x80 @+0), load the 19 "Circular Thing" front-end selector icons. The first 17 seed a full
// texture record (handle + the default UV quad {0, 1, 1, 0}); the last two (world Xalax, exit) store only the
// handle and register the slot via Fn434e00 (0x10a / 0x10b). All literal filenames -- no sprintf.
//
// REIMPLEMENTED (not blessed): operationally exact -- 241/241 instructions, CF 100%, every operand (all 19 real
// asset paths, the register-hoisted 0/1.0f) byte-correct; 93.8% skel (base=sp5=rtm; pack 79%). (10.12.2026: now typed m_tex[k] float stores with literal
// constants; the former `zero`/`one` int-local lever measured unnecessary -- 93.78 either way.) The sole residual
// is instruction SCHEDULING: the OG interleaves each block's next-LoadTexture arg pushes with the current
// block's UV stores across all 19 blocks; our toolchain does so for ~12 blocks then emits pushes-then-stores.
// A scheduler-window floor, not source-steerable.
void cOverlayTextureManager::LoadSecondaryCircularThingTextures()
{
    if ((m_loaded & 0x80) == 0) {
        m_loaded |= 0x80;
        unsigned int h;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\circular thing.tga", 0, -1, 1, 1);
        m_tex[249].m_handle = h; m_tex[249].m_uv[0].u = 0.0f; m_tex[249].m_uv[0].v = 1.0f; m_tex[249].m_uv[1].u = 1.0f; m_tex[249].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\one player icon.tga", 0, -1, 1, 1);
        m_tex[250].m_handle = h; m_tex[250].m_uv[0].u = 0.0f; m_tex[250].m_uv[0].v = 1.0f; m_tex[250].m_uv[1].u = 1.0f; m_tex[250].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\two player icon.tga", 0, -1, 1, 1);
        m_tex[251].m_handle = h; m_tex[251].m_uv[0].u = 0.0f; m_tex[251].m_uv[0].v = 1.0f; m_tex[251].m_uv[1].u = 1.0f; m_tex[251].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\builder icon.tga", 0, -1, 1, 1);
        m_tex[252].m_handle = h; m_tex[252].m_uv[0].u = 0.0f; m_tex[252].m_uv[0].v = 1.0f; m_tex[252].m_uv[1].u = 1.0f; m_tex[252].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\options logo.tga", 0, -1, 1, 1);
        m_tex[253].m_handle = h; m_tex[253].m_uv[0].u = 0.0f; m_tex[253].m_uv[0].v = 1.0f; m_tex[253].m_uv[1].u = 1.0f; m_tex[253].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\load and save icon.tga", 0, -1, 1, 1);
        m_tex[254].m_handle = h; m_tex[254].m_uv[0].u = 0.0f; m_tex[254].m_uv[0].v = 1.0f; m_tex[254].m_uv[1].u = 1.0f; m_tex[254].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Adventure.tga", 0, -1, 1, 1);
        m_tex[255].m_handle = h; m_tex[255].m_uv[0].u = 0.0f; m_tex[255].m_uv[0].v = 1.0f; m_tex[255].m_uv[1].u = 1.0f; m_tex[255].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Arcade.tga", 0, -1, 1, 1);
        m_tex[256].m_handle = h; m_tex[256].m_uv[0].u = 0.0f; m_tex[256].m_uv[0].v = 1.0f; m_tex[256].m_uv[1].u = 1.0f; m_tex[256].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Best Times.tga", 0, -1, 1, 1);
        m_tex[257].m_handle = h; m_tex[257].m_uv[0].u = 0.0f; m_tex[257].m_uv[0].v = 1.0f; m_tex[257].m_uv[1].u = 1.0f; m_tex[257].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Time Attack.tga", 0, -1, 1, 1);
        m_tex[258].m_handle = h; m_tex[258].m_uv[0].u = 0.0f; m_tex[258].m_uv[0].v = 1.0f; m_tex[258].m_uv[1].u = 1.0f; m_tex[258].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Bonus Games.tga", 0, -1, 1, 1);
        m_tex[259].m_handle = h; m_tex[259].m_uv[0].u = 0.0f; m_tex[259].m_uv[0].v = 1.0f; m_tex[259].m_uv[1].u = 1.0f; m_tex[259].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Battle.tga", 0, -1, 1, 1);
        m_tex[260].m_handle = h; m_tex[260].m_uv[0].u = 0.0f; m_tex[260].m_uv[0].v = 1.0f; m_tex[260].m_uv[1].u = 1.0f; m_tex[260].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon League.tga", 0, -1, 1, 1);
        m_tex[261].m_handle = h; m_tex[261].m_uv[0].u = 0.0f; m_tex[261].m_uv[0].v = 1.0f; m_tex[261].m_uv[1].u = 1.0f; m_tex[261].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon Sandy Bay.tga", 0, -1, 1, 1);
        m_tex[262].m_handle = h; m_tex[262].m_uv[0].u = 0.0f; m_tex[262].m_uv[0].v = 1.0f; m_tex[262].m_uv[1].u = 1.0f; m_tex[262].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon Arctic.tga", 0, -1, 1, 1);
        m_tex[263].m_handle = h; m_tex[263].m_uv[0].u = 0.0f; m_tex[263].m_uv[0].v = 1.0f; m_tex[263].m_uv[1].u = 1.0f; m_tex[263].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon Adventurers.tga", 0, -1, 1, 1);
        m_tex[264].m_handle = h; m_tex[264].m_uv[0].u = 0.0f; m_tex[264].m_uv[0].v = 1.0f; m_tex[264].m_uv[1].u = 1.0f; m_tex[264].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon LOM.tga", 0, -1, 1, 1);
        m_tex[265].m_handle = h; m_tex[265].m_uv[0].u = 0.0f; m_tex[265].m_uv[0].v = 1.0f; m_tex[265].m_uv[1].u = 1.0f; m_tex[265].m_uv[1].v = 0.0f;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon Xalax.tga", 0, -1, 1, 1);
        m_tex[266].m_handle = h;
        Fn434e00(0x10a);
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Exit Icon.tga", 0, -1, 1, 1);
        m_tex[267].m_handle = h;
        Fn434e00(0x10b);
    }
}

// cOverlayTextureManager::LoadMouseCursorTextures() (OG 0x00437380; PS2 0x003444f0): load the cursor once,
// then write the handle and UV pairs into m_tex[0x10c] and m_tex[0x10d] (records at +0x14f4 and +0x1508).
// IDENTIFIED / FLOOR-NEAR-REJECT: 92.9% skeleton, 100% control flow, invariant across base/sp5/pack/pack5/rtm.
// The OG loads the two reused UV constants at their first stores; VC6 hoists both loads before the stores.
void cOverlayTextureManager::LoadMouseCursorTextures()
{
    if ((m_loaded & 0x100) == 0) {
        m_loaded |= 0x100;
        int h = gpRenderer->LoadTexture(g_frontendCursorPath, 0, -1, 1, 1);
        m_tex[0x10c].m_handle = h;
        m_tex[0x10c].m_uv[0].u = 0.07414062f;
        m_tex[0x10c].m_uv[0].v = 0.9923437f;
        m_tex[0x10c].m_uv[1].u = 0.457109362f;
        m_tex[0x10c].m_uv[1].v = 0.02328125f;
        m_tex[0x10d].m_handle = h;
        m_tex[0x10d].m_uv[0].u = 0.5663281f;
        m_tex[0x10d].m_uv[0].v = 0.9923437f;
        m_tex[0x10d].m_uv[1].u = 0.9492969f;
        m_tex[0x10d].m_uv[1].v = 0.02328125f;
    }
}

// cOverlayTextureManager::RemoveSecondaryCircularThingTextures()  (OG 0x00437350, 0x30 bytes) — if loaded
// (flag 0x80), free the group's 19 texture handles (from @+0x14e0 walked backward, stride 0x14).
void cOverlayTextureManager::RemoveSecondaryCircularThingTextures()
{
    if (m_loaded & 0x80) {
        m_loaded &= ~0x80;
        sOverlayTexture *p = &m_tex[0x10b];
        int i = 0x13;
        do {
            gpRenderer->UnloadTexture(p->m_handle, 1);
            p--;
            i--;
        } while (i != 0);
    }
}

// cOverlayTextureManager::RemoveMouseCursorTextures()  (OG 0x00437400, 0x21 bytes) — if loaded (flag 0x100),
// clear the flag and free the cursor texture handle (@+0x1508) via the renderer.
void cOverlayTextureManager::RemoveMouseCursorTextures()
{
    if (m_loaded & 0x100) {
        m_loaded &= ~0x100;
        gpRenderer->UnloadTexture(m_tex[0x10d].m_handle, 1);
    }
}

// cOverlayTextureManager::RemoveSecondaryBackGroundTextures()  (OG 0x00436f20, 0x30 bytes) — if loaded
// (flag 0x40), free the group's 16 texture handles (from @+0x1238 walked FORWARD, stride 0x14).
void cOverlayTextureManager::RemoveSecondaryBackGroundTextures()
{
    if (m_loaded & 0x40) {
        m_loaded &= ~0x40;
        sOverlayTexture *p = &m_tex[0xe9];
        int i = 0x10;
        do {
            gpRenderer->UnloadTexture(p->m_handle, 1);
            p++;
            i--;
        } while (i != 0);
    }
}

// cOverlayTextureManager::RemoveLoadingScreenTextures(int)  (OG 0x00437770, 0x34 bytes) — if loaded (flag
// 0x200), free the group's 10 texture handles (from @+0x15d0 walked backward, stride 0x14). The int arg is
// unused (present in the ABI => RET 4).
void cOverlayTextureManager::RemoveLoadingScreenTextures(int mode)
{
    (void)mode;
    if (m_loaded & 0x200) {
        m_loaded &= ~0x200;
        sOverlayTexture *p = &m_tex[0x117];
        int i = 0xa;
        do {
            gpRenderer->UnloadTexture(p->m_handle, 1);
            p--;
            i--;
        } while (i != 0);
    }
}

// cOverlayTextureManager::RemoveMenuTextures(int)  (OG 0x00436070, 0x5f bytes) — if loaded (flag 0x10), clear
// the flag then free two texture runs: when mode==0 the 8 handles @+0xdec (backward, stride 0x14), then always
// the 7 handles @+0xd4c (backward, stride 0x14).
void cOverlayTextureManager::RemoveMenuTextures(int mode)
{
    if (m_loaded & 0x10) {
        m_loaded &= ~0x10;
        if (mode == 0) {
            sOverlayTexture *p = &m_tex[0xb2];
            int i = 8;
            do {
                gpRenderer->UnloadTexture(p->m_handle, 1);
                p--;
                i--;
            } while (i != 0);
        }
        sOverlayTexture *q = &m_tex[0xaa];
        int j = 7;
        do {
            gpRenderer->UnloadTexture(q->m_handle, 1);
            q--;
            j--;
        } while (j != 0);
    }
}

// cOverlayTextureManager::RemovePlayerFaceTextures(const sCharacterInfo*)  (OG 0x00435bc0, 0x7f bytes) — when
// info!=0, free the (up to 2) live player-face slots recorded @+0x15e8/+0x15e4 (indices into the handle table,
// stride 5, handle @+4), marking each spent (-1); when info==0 and loaded (flag 8), free all 64 character-face
// handles @+0xcc0 (backward, stride 0x14).
void cOverlayTextureManager::RemovePlayerFaceTextures(const sCharacterInfo *info)
{
    if (info != 0) {
        if (m_playerFace[0] == -1)
            return;
        int *s = &m_playerFace[1];
        int i = 2;
        do {
            if (*s != -1) {
                gpRenderer->UnloadTexture(m_tex[*s].m_handle, 1);
                *s = -1;
            }
            s -= 1;
            i--;
        } while (i != 0);
    } else {
        if (m_loaded & 8) {
            m_loaded &= ~8;
            sOverlayTexture *p = &m_tex[0xa3];
            int i = 0x40;
            do {
                gpRenderer->UnloadTexture(p->m_handle, 1);
                p--;
                i--;
            } while (i != 0);
        }
    }
}

// cOverlayTextureManager::LoadHUDTextures(int)  (OG 0x004342a0, 0x847 = 2119 B code-only; PS2 0x00340de0) --
// once (flag bit 1 @+0), load the HUD overlay set into the record table @+4 (stride 0x14). 27 LoadTexture
// calls into 40 record slots, 181 stores total:
//   * ONE "HUD Graphics 1.tga" load whose single handle is stored 14x (slots 0x0-0x5, 0x15-0x1b, 0x1d), each
//     record carrying its own UV quad;
//   * 10 digit-atlas quads, ONE load each: numbers1.tga x4 (0x1f-0x22), numbers2.tga x4 (0x23-0x26),
//     numbers3.tga x2 (0x27, 0x1e);
//   * the gold-brick icon (0x6) and 10 weapon icons (0x7-0x10), one load each, all the default {0,1,1,0} quad;
//   * 4 weapon icons (timer 03-06 -> slots 0x11-0x14), one load each, handle-only: their UVs come from the
//     outlined helper Fn434b00;
//   * last a per-world track map -> slot 0x1c + Fn434b00.
// The map name is built in two FUNCTION-LOCAL statics: when gpRaceData+8 == 3 a fixed Bonus-Games path, else a
// 4-case + default switch on gpRaceData+0xc picks the world string, which is strcpy'd (MSVC INLINED it:
// repne scasb + rep movsd/movsb, no CRT call) and sprintf'd as "Game Data\HUD\Maps\%s%d.tga" with
// gpRaceData+0x10. Real oracle name (LoadHUDTextures__22cOverlayTextureManagerFi, LR2.MAP:18675). The int arg
// is DEAD but must exist so the epilogue is `ret 4`. UV constants are raw dword bit patterns because the OG
// stores them as imm32 (same convention as LoadTextBoxTextures above). All values measured from the retail
// image; the row prose "~13 UV records"/"15x weapon icons" was off -- measured 14 and 14 (evidence sec 0.3).
//
// strcpy as an MSVC intrinsic so the inlined repne-scasb/rep-movs shape is emitted instead of a CRT call.
// Placed HERE (not at the top of the file) so its codegen effect cannot reach the blessed functions above.
extern "C" char *strcpy(char *dst, const char *src);
#pragma intrinsic(strcpy)

// gpRaceData @0x0053e3c0 viewed for the three words this loader reads. The field NAMES are TODO -- no oracle
// field names exist; the disassembly only shows [EDX+8] / [EDX+0xc] / [EDX+0x10] at 0x00434a34..0x00434a8b.
// Observed roles, each cited elsewhere in-tree: +0xc is the world/track slot (src/award/AwardDisplay.cpp:62),
// +8 the mode and +0x10 the stage (src/ai/CarAI.cpp:95). These names are OFFSET-derived, deliberately not semantic.
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
// (sRaceDataHudView retired 03.12.2026: gpRaceData is the typed sRaceData, include/RaceData.h.)

void cOverlayTextureManager::LoadHUDTextures(int mode)
{
    (void)mode;   // DEAD: pushed by the caller at 0x00432ee9, never read here; needed for `ret 4`

    // STATIC, not stack: the OG pushes their absolute addresses (push 0x56be90 @0x00434a99,
    // mov edi,0x56bfb0 @0x00434a7a). PS2 attests both as LOCAL .bss objects OF THIS FUNCTION:
    //   LR2.MAP:24117 `  0048B770 00000100 .bss    EntireName$1630	(Overlay Textures.cpp)`
    //   LR2.MAP:24118 `  0048B870 00000018 .bss    MapName$1631	(Overlay Textures.cpp)`
    // TODO: the PC sizes are UNATTESTED (both sit past the 0x00554000 file-backed limit -> read() is None).
    // On PC they are 0x120 apart (0x0056bfb0 - 0x0056be90), which matches neither 0x100 nor 0x18, so these are
    // the PS2 PER-SYMBOL sizes, NOT a PC-attested layout; they are not assumed to be adjacent.
    static char EntireName[0x100];   // TODO: PC size unattested
    static char MapName[0x18];       // TODO: PC size unattested
    unsigned h;
    if ((m_loaded & 1) == 0) {
        m_loaded |= 1;
// ONE load; the returned handle is stored into all 14 records below (OG: a single call at
// 0x004342c8, then 14 stores of EAX). The .tga name appears once; the UVs differ per record.
        h = gpRenderer->LoadTexture("Game Data\\HUD\\HUD Graphics 1.tga", 0, -1, 1, 1);
        m_tex[0].m_handle = h;
        m_tex[0].m_uv[0].u = 0.0019140625f;
        m_tex[0].m_uv[0].v = 0.9980859f;
        m_tex[0].m_uv[1].u = 0.27152345f;
        m_tex[0].m_uv[1].v = 0.7128516f;
        m_tex[1].m_handle = h;
        m_tex[1].m_uv[0].u = 0.27535155f;
        m_tex[1].m_uv[0].v = 0.9980859f;
        m_tex[1].m_uv[1].u = 0.5449609f;
        m_tex[1].m_uv[1].v = 0.7128516f;
        m_tex[2].m_handle = h;
        m_tex[2].m_uv[0].u = 0.0019140625f;
        m_tex[2].m_uv[0].v = 0.69730467f;
        m_tex[2].m_uv[1].u = 0.27933595f;
        m_tex[2].m_uv[1].v = 0.4198828f;
        m_tex[3].m_handle = h;
        m_tex[3].m_uv[0].u = 0.28316405f;
        m_tex[3].m_uv[0].v = 0.7012109f;
        m_tex[3].m_uv[1].u = 0.5605859f;
        m_tex[3].m_uv[1].v = 0.42378905f;
        m_tex[4].m_handle = h;
        m_tex[4].m_uv[0].u = 0.0019140625f;
        m_tex[4].m_uv[0].v = 0.4160547f;
        m_tex[4].m_uv[1].u = 0.2910547f;
        m_tex[4].m_uv[1].v = 0.12300781f;
        m_tex[5].m_handle = h;
        m_tex[5].m_uv[0].u = 0.29878905f;
        m_tex[5].m_uv[0].v = 0.4160547f;
        m_tex[5].m_uv[1].u = 0.58792967f;
        m_tex[5].m_uv[1].v = 0.12691407f;
        m_tex[29].m_handle = h;
        m_tex[29].m_uv[0].u = 0.10738281f;
        m_tex[29].m_uv[0].v = 0.07230469f;
        m_tex[29].m_uv[1].u = 0.14652343f;
        m_tex[29].m_uv[1].v = 0.03316406f;
        m_tex[21].m_handle = h;
        m_tex[21].m_uv[0].u = 0.59175783f;
        m_tex[21].m_uv[0].v = 0.9980859f;
        m_tex[21].m_uv[1].u = 0.7793359f;
        m_tex[21].m_uv[1].v = 0.7987891f;
        m_tex[22].m_handle = h;
        m_tex[22].m_uv[0].u = 0.7987891f;
        m_tex[22].m_uv[0].v = 0.99417967f;
        m_tex[22].m_uv[1].u = 0.98636717f;
        m_tex[22].m_uv[1].v = 0.79488283f;
        m_tex[23].m_handle = h;
        m_tex[23].m_uv[0].u = 0.5800391f;
        m_tex[23].m_uv[0].v = 0.79105467f;
        m_tex[23].m_uv[1].u = 0.76761717f;
        m_tex[23].m_uv[1].v = 0.59175783f;
        m_tex[24].m_handle = h;
        m_tex[24].m_uv[0].u = 0.7909766f;
        m_tex[24].m_uv[0].v = 0.7871484f;
        m_tex[24].m_uv[1].u = 0.97855467f;
        m_tex[24].m_uv[1].v = 0.5878516f;
        m_tex[25].m_handle = h;
        m_tex[25].m_uv[0].u = 0.57613283f;
        m_tex[25].m_uv[0].v = 0.5762109f;
        m_tex[25].m_uv[1].u = 0.7637109f;
        m_tex[25].m_uv[1].v = 0.37691405f;
        m_tex[26].m_handle = h;
        m_tex[26].m_uv[0].u = 0.80269533f;
        m_tex[26].m_uv[0].v = 0.5840234f;
        m_tex[26].m_uv[1].u = 0.9902734f;
        m_tex[26].m_uv[1].v = 0.38472655f;
        m_tex[27].m_handle = h;
        m_tex[27].m_uv[0].u = 0.65425783f;
        m_tex[27].m_uv[0].v = 0.32621095f;
        m_tex[27].m_uv[1].u = 0.9668359f;
        m_tex[27].m_uv[1].v = 0.04097656f;

        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers1.tga", 0, -1, 1, 1);
        m_tex[31].m_handle = h;
        m_tex[31].m_uv[0].u = 0.017539062f;
        m_tex[31].m_uv[0].v = 0.8985937f;
        m_tex[31].m_uv[1].u = 0.23246093f;
        m_tex[31].m_uv[1].v = 0.13265625f;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers1.tga", 0, -1, 1, 1);
        m_tex[32].m_handle = h;
        m_tex[32].m_uv[0].u = 0.25972655f;
        m_tex[32].m_uv[0].v = 0.8985937f;
        m_tex[32].m_uv[1].u = 0.47464845f;
        m_tex[32].m_uv[1].v = 0.13265625f;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers1.tga", 0, -1, 1, 1);
        m_tex[33].m_handle = h;
        m_tex[33].m_uv[0].u = 0.48628905f;
        m_tex[33].m_uv[0].v = 0.8985937f;
        m_tex[33].m_uv[1].u = 0.7012109f;
        m_tex[33].m_uv[1].v = 0.13265625f;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers1.tga", 0, -1, 1, 1);
        m_tex[34].m_handle = h;
        m_tex[34].m_uv[0].u = 0.7206641f;
        m_tex[34].m_uv[0].v = 0.8985937f;
        m_tex[34].m_uv[1].u = 0.9355859f;
        m_tex[34].m_uv[1].v = 0.13265625f;

        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers2.tga", 0, -1, 1, 1);
        m_tex[35].m_handle = h;
        m_tex[35].m_uv[0].u = 0.03316406f;
        m_tex[35].m_uv[0].v = 0.8985937f;
        m_tex[35].m_uv[1].u = 0.25589845f;
        m_tex[35].m_uv[1].v = 0.16390625f;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers2.tga", 0, -1, 1, 1);
        m_tex[36].m_handle = h;
        m_tex[36].m_uv[0].u = 0.27535155f;
        m_tex[36].m_uv[0].v = 0.8985937f;
        m_tex[36].m_uv[1].u = 0.49027345f;
        m_tex[36].m_uv[1].v = 0.13265625f;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers2.tga", 0, -1, 1, 1);
        m_tex[37].m_handle = h;
        m_tex[37].m_uv[0].u = 0.50582033f;
        m_tex[37].m_uv[0].v = 0.8985937f;
        m_tex[37].m_uv[1].u = 0.72074217f;
        m_tex[37].m_uv[1].v = 0.13265625f;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers2.tga", 0, -1, 1, 1);
        m_tex[38].m_handle = h;
        m_tex[38].m_uv[0].u = 0.7441016f;
        m_tex[38].m_uv[0].v = 0.8985937f;
        m_tex[38].m_uv[1].u = 0.9590234f;
        m_tex[38].m_uv[1].v = 0.13265625f;

        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers3.tga", 0, -1, 1, 1);
        m_tex[39].m_handle = h;
        m_tex[39].m_uv[0].u = 0.042890623f;
        m_tex[39].m_uv[0].v = 0.8985937f;
        m_tex[39].m_uv[1].u = 0.47273436f;
        m_tex[39].m_uv[1].v = 0.13265625f;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers3.tga", 0, -1, 1, 1);
        m_tex[30].m_handle = h;
        m_tex[30].m_uv[0].u = 0.5194531f;
        m_tex[30].m_uv[0].v = 0.8985937f;
        m_tex[30].m_uv[1].u = 0.9492969f;
        m_tex[30].m_uv[1].v = 0.13265625f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Pause menu system\\pa gold brick icon.tga", 0, -1, 1, 1);
        m_tex[6].m_handle = h;
        m_tex[6].m_uv[0].u = 0.0f;
        m_tex[6].m_uv[0].v = 1.0f;
        m_tex[6].m_uv[1].u = 1.0f;
        m_tex[6].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\no weapon.tga", 0, -1, 1, 1);
        m_tex[7].m_handle = h;
        m_tex[7].m_uv[0].u = 0.0f;
        m_tex[7].m_uv[0].v = 1.0f;
        m_tex[7].m_uv[1].u = 1.0f;
        m_tex[7].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\nemesis.tga", 0, -1, 1, 1);
        m_tex[8].m_handle = h;
        m_tex[8].m_uv[0].u = 0.0f;
        m_tex[8].m_uv[0].v = 1.0f;
        m_tex[8].m_uv[1].u = 1.0f;
        m_tex[8].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\shockwave.tga", 0, -1, 1, 1);
        m_tex[9].m_handle = h;
        m_tex[9].m_uv[0].u = 0.0f;
        m_tex[9].m_uv[0].v = 1.0f;
        m_tex[9].m_uv[1].u = 1.0f;
        m_tex[9].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\bloodhound.tga", 0, -1, 1, 1);
        m_tex[10].m_handle = h;
        m_tex[10].m_uv[0].u = 0.0f;
        m_tex[10].m_uv[0].v = 1.0f;
        m_tex[10].m_uv[1].u = 1.0f;
        m_tex[10].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\corkscrew.tga", 0, -1, 1, 1);
        m_tex[11].m_handle = h;
        m_tex[11].m_uv[0].u = 0.0f;
        m_tex[11].m_uv[0].v = 1.0f;
        m_tex[11].m_uv[1].u = 1.0f;
        m_tex[11].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\slizer disc.tga", 0, -1, 1, 1);
        m_tex[12].m_handle = h;
        m_tex[12].m_uv[0].u = 0.0f;
        m_tex[12].m_uv[0].v = 1.0f;
        m_tex[12].m_uv[1].u = 1.0f;
        m_tex[12].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\thunderball.tga", 0, -1, 1, 1);
        m_tex[13].m_handle = h;
        m_tex[13].m_uv[0].u = 0.0f;
        m_tex[13].m_uv[0].v = 1.0f;
        m_tex[13].m_uv[1].u = 1.0f;
        m_tex[13].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\stealth.tga", 0, -1, 1, 1);
        m_tex[14].m_handle = h;
        m_tex[14].m_uv[0].u = 0.0f;
        m_tex[14].m_uv[0].v = 1.0f;
        m_tex[14].m_uv[1].u = 1.0f;
        m_tex[14].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 01.tga", 0, -1, 1, 1);
        m_tex[15].m_handle = h;
        m_tex[15].m_uv[0].u = 0.0f;
        m_tex[15].m_uv[0].v = 1.0f;
        m_tex[15].m_uv[1].u = 1.0f;
        m_tex[15].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 02.tga", 0, -1, 1, 1);
        m_tex[16].m_handle = h;
        m_tex[16].m_uv[0].u = 0.0f;
        m_tex[16].m_uv[0].v = 1.0f;
        m_tex[16].m_uv[1].u = 1.0f;
        m_tex[16].m_uv[1].v = 0.0f;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 03.tga", 0, -1, 1, 1);
        m_tex[17].m_handle = h; Fn434b00(&m_tex[17]);

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 04.tga", 0, -1, 1, 1);
        m_tex[18].m_handle = h; Fn434b00(&m_tex[18]);

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 05.tga", 0, -1, 1, 1);
        m_tex[19].m_handle = h; Fn434b00(&m_tex[19]);

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 06.tga", 0, -1, 1, 1);
        m_tex[20].m_handle = h; Fn434b00(&m_tex[20]);

        // The track map: the 27th LoadTexture. The OG loads gpRaceData ONCE into EDX and uses it for all three
        // fields; the +8 test is done first and jumps OUT to the Bonus-Games branch, which is what the
        // `!= 3` shape below asks MSVC for (cmp / je to the tail-placed branch).
        sRaceData *rd = gpRaceData;
        if (rd->m_gameMode != 3) {
            const char *world;
            switch (rd->m_world) {
                case 1:  world = "arctic";    break;   // 0x0053e784
                case 2:  world = "adventure"; break;   // 0x0054014c
                case 3:  world = "mars";      break;   // 0x0053e774 -- retail reads "mars"; the row prose said
                                                       // "lom" and is WRONG (evidence sec 0.2)
                case 4:  world = "carcraze";  break;   // 0x0053e768
                default: world = "sandy";     break;   // 0x0053e760
            }
            strcpy(MapName, world);
            sprintf(EntireName, "Game Data\HUD\Maps\%s%d.tga", MapName, rd->m_track);
        } else {
            sprintf(EntireName, "Game Data\HUD\Bonus Games\Map.tga");   // 0x0054010c, 2 args
        }
        h = gpRenderer->LoadTexture(EntireName, 0, -1, 1, 1);
        m_tex[28].m_handle = h; Fn434b00(&m_tex[28]);
    }
}

// cOverlayTextureManager::RemoveHUDTextures(int)  (OG 0x00434b20, 0x91 bytes) — if loaded (flag 1), free the
// HUD texture set: single @+4, then 10 @+0x310 (backward), single @+0x7c, then 14 @+0x90 (forward), single
// @+0x234. All stride 0x14. The int arg is unused (RET 4).
void cOverlayTextureManager::RemoveHUDTextures(int mode)
{
    (void)mode;
    if (m_loaded & 1) {
        m_loaded &= ~1;
        gpRenderer->UnloadTexture(m_tex[0].m_handle, 1);
        sOverlayTexture *p = &m_tex[0x27];
        int i = 0xa;
        do {
            gpRenderer->UnloadTexture(p->m_handle, 1);
            p--;
            i--;
        } while (i != 0);
        gpRenderer->UnloadTexture(m_tex[6].m_handle, 1);
        sOverlayTexture *q = &m_tex[7];
        int j = 0xe;
        do {
            gpRenderer->UnloadTexture(q->m_handle, 1);
            q++;
            j--;
        } while (j != 0);
        gpRenderer->UnloadTexture(m_tex[0x1c].m_handle, 1);
    }
}

// cOverlayTextureManager::RemoveTextBoxTextures()  (OG 0x00434e30, 0x37 bytes) — if loaded (flag 2), free the
// two text-box texture handles @+0x324 (index 0xc9) and @+0x3d8 (index 0xf6).
void cOverlayTextureManager::RemoveTextBoxTextures()
{
    if (m_loaded & 2) {
        m_loaded &= ~2;
        gpRenderer->UnloadTexture(m_tex[0x28].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0x31].m_handle, 1);
    }
}

// cOverlayTextureManager::RemoveMenuBoxTextures(int)  (OG 0x00436af0, 0x31b bytes) — if loaded (flag 0x20),
// free the menu-box textures. mode==1: the 27-handle set [0x489..0x407] then [0x3ad]; mode==2: the 8-handle set
// [0x402..0x3df] then [0x3da]. The last-handle free is a SHARED call site after the branch; the [0x380] base
// texture is always freed last (a mode other than 1/2 skips straight to it). Early-returns when not loaded.
void cOverlayTextureManager::RemoveMenuBoxTextures(int mode)
{
    if ((m_loaded & 0x20) == 0)
        return;
    m_loaded &= ~0x20;
    if (mode == 1) {
        gpRenderer->UnloadTexture(m_tex[0xe8].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xe7].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xe6].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xe5].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xe4].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xe3].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xe2].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xe1].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xe0].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xdf].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xde].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xdd].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xdc].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xdb].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xda].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd9].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd8].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd7].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd6].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd5].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd4].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd3].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd2].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd1].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xd0].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xcf].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xce].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xbc].m_handle, 1);
    } else if (mode == 2) {
        gpRenderer->UnloadTexture(m_tex[0xcd].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xcc].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xcb].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xca].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xc9].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xc8].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xc7].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xc6].m_handle, 1);
        gpRenderer->UnloadTexture(m_tex[0xc5].m_handle, 1);
    }
    gpRenderer->UnloadTexture(m_tex[0xb3].m_handle, 1);
}

// cOverlayTextureManager::GetPlayerFaceIndex(const sCharacterInfo*)  (OG 0x004359a0, 0x8e bytes;
// PS2 0x00342720) — map a character's head/face selection to the slot index of its loaded face texture.
// Both selections are re-based against the bodypart manager's current bases (@+0x458 / +0x470), shifted
// by 8, and clamped to 0 when out of 0..7; the head index then goes through a fixed remap table.
// DEAD THIS: the twin never touches `this`, but the OG still ends in `ret 4` (callee-cleans the one
// stacked arg), so it is a real __thiscall member with a dead this — declaring it __cdecl emits a bare
// `ret` and cannot match. Body-confirmed vs PS2 0x342720 — PS2 computes (table[h] - 1) * 8 + 100, which is the same
// value as the OG's table[h] * 8 + 0x5c (MSVC folded the -1 into the constant).
int cOverlayTextureManager::GetPlayerFaceIndex(const sCharacterInfo *info)
{
    // Interleaved exactly as the OG emits it: the arg load must NOT be hoisted above the first table
    // store, which a `= { ... }` initializer followed by the computations does.
    int remap[8];
    remap[0] = 7;
    int head = (*(const int *)info - ((cOTBodypartBases *)gTheGameManager.m_bodypartMgr)->headBase) + 8;
    remap[1] = 6;
    int face = (((const int *)info)[1] - ((cOTBodypartBases *)gTheGameManager.m_bodypartMgr)->faceBase) + 8;
    remap[2] = 4;
    remap[3] = 3;
    remap[4] = 2;
    remap[5] = 5;
    remap[6] = 1;
    remap[7] = 8;

    // `>= 8`, NOT `> 7`: the OG emits `cmp eax,8 / jl`; `> 7` emits `cmp eax,7 / jle`.
    if (head < 0 || head >= 8)
        head = 0;
    if (face < 0 || face >= 8)
        face = 0;

    return face + (remap[head] - 1) * 8 + 100;
}


#include "GameData.h"   // gpGameData->m_language

// cOverlayTextureManager::LoadLoadingScreenTextures(int)  (OG 0x00437430, 0x301 bytes, then the two jump tables; PS2
// 0x003445e0) -- once (flag 0x200): the world's background in four quarters, the loading bar's three parts, the word
// "Loading" in the player's language and the two equaliser bricks.
void cOverlayTextureManager::LoadLoadingScreenTextures(int world)
{
    if ((m_loaded & 0x200) == 0) {
        m_loaded |= 0x200;
        sFileName path;
        const char *worldName;
        switch (world) {
        case 0:  worldName = "Sandy bay"; break;
        case 1:  worldName = "Arctic"; break;
        case 2:  worldName = "Dino Valley"; break;
        case 3:  worldName = "Mars"; break;
        case 4:  worldName = "xalax"; break;
        default: worldName = "Frontend"; break;
        }

        sprintf(path.name, "Game Data\\Frontend\\Frontend bits\\Loading Screens\\Backgrounds\\%s\\Loading %s 01.tga", "PC", worldName);
        int len = strlen(path.name);
        for (int i = 0; i < 4; i++) {
            path.name[len - 5] = (char)('1' + i);
            m_tex[0x10e + i].m_handle = gpRenderer->LoadTexture(path.name, 0, -1, 1, 1);
            SetTextureUVs(0x10e + i, 0.0f, 1.0f, 1.0f, 0.0f);
        }

        sprintf(path.name, "Game Data\\Frontend\\Frontend bits\\Loading Screens\\Loading bar %s.tga", worldName);
        m_tex[0x112].m_handle = gpRenderer->LoadTexture(path.name, 0, -1, 1, 1);
        SetTextureUVs(0x112, 0.00765625f, 0.9923437f, 0.46109375f, 0.02328125f);
        m_tex[0x113].m_handle = gpRenderer->LoadTexture(path.name, 0, -1, 1, 1);
        SetTextureUVs(0x113, 0.49203125f, 0.9923437f, 0.49234375f, 0.02328125f);
        m_tex[0x114].m_handle = gpRenderer->LoadTexture(path.name, 0, -1, 1, 1);
        SetTextureUVs(0x114, 0.5232813f, 0.9923437f, 0.9767187f, 0.02328125f);

        const char *language;
        switch (gpGameData->m_language) {
        case 0:  language = "Danish"; break;
        case 1:  language = "Dutch"; break;
        case 4:  language = "French"; break;
        case 5:  language = "German"; break;
        case 6:  language = "Italian"; break;
        case 7:  language = "Spanish"; break;
        case 8:  language = "Swedish"; break;
        default: language = "English"; break;
        }
        sprintf(path.name, "Game Data\\Frontend\\Frontend bits\\Loading Screens\\Loading languages\\Loading word %s.tga", language);
        m_tex[0x115].m_handle = gpRenderer->LoadTexture(path.name, 0, -1, 1, 1);
        SetTextureUVs(0x115, 0.0f, 1.0f, 1.0f, 0.0f);

        sprintf(path.name, "Game Data\\Frontend\\Frontend bits\\Loading Screens\\equaliser %s.tga", worldName);
        m_tex[0x116].m_handle = gpRenderer->LoadTexture(path.name, 0, -1, 1, 1);
        SetTextureUVs(0x116, 0.00765625f, 0.8985937f, 0.9767187f, 0.7264063f);
        m_tex[0x117].m_handle = gpRenderer->LoadTexture(path.name, 0, -1, 1, 1);
        SetTextureUVs(0x117, 0.00765625f, 0.7110937f, 0.9767187f, 0.6951563f);
    }
}
