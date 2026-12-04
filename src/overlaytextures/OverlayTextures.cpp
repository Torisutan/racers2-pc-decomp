// Overlay Textures.cpp — cOverlayTextureManager (PC reconstruction). PS2 oracle: Overlay Textures.cpp.
// See include/OverlayTextures.h for layout/anchors. Backend base.

#include "OverlayTextures.h"

// Shared array-construct helpers for the ctor (reloc-masked): ArrayConstruct (0x00401020) calls the element
// ctor `count` times; TrivialElementCtor (0x00409190) is the per-slot POD ctor passed to it.
#include "ArrayConstruct.h"

#include "FileName.h"                    // sFileName (128-byte path buffer) — GetPlayerFaceFileName out-param
extern "C" int __cdecl sprintf(char *buf, const char *fmt, ...);   // 0x00519f9f (CRT)

// Fn434b00 (OG 0x00434b00, 0x14 bytes) — set a texture record's overlay-quad UV to the default {0, 1.0f,
// 1.0f, 0} @rec+4/+8/+0xc/+0x10 (the handle sits at rec+0, stored by the caller). A __fastcall free helper
// (record pointer in ECX, bare RET); called 5x from LoadHUDTextures right after each LoadTexture. No PS2
// symbol (inlined on PS2). Routing the two reused constants through `zero`/`one` locals makes MSVC hoist
// 0 -> EDX and 1.0f -> EAX exactly like the OG (each is stored twice).
void __fastcall Fn434b00(int *rec)
{
    int zero = 0;
    int one = 0x3f800000;
    rec[1] = zero;   // +4
    rec[2] = one;    // +8
    rec[3] = one;    // +0xc
    rec[4] = zero;   // +0x10
}

// cOverlayTextureManager::cOverlayTextureManager()  (OG 0x00434240, 0x60 bytes) — zero the head word, then over
// the 0x118-record table (stride 0x14 from +0x4) construct each record's 2-element pool (@rec+0x8) and clear its
// head field; a second pass sets each record's head field to -1; finally two trailing -1 fields @+0x15e4/+0x15e8.
cOverlayTextureManager::cOverlayTextureManager()
{
    m_loaded = 0;
    sOverlayTexture *t = m_tex;
    int i = 0x118;
    do {
        t->m_handle = 0;
        ArrayConstruct(t->m_uv, 8, 2, TrivialElementCtor);
        t++;
    } while (--i != 0);
    t = m_tex;
    i = 0x118;
    do {
        t->m_handle = -1;
        t++;
    } while (--i != 0);
    m_playerFace[0] = -1;
    m_playerFace[1] = -1;
}

// Two float constants the overlay-quad UV math reads (values irrelevant to the byte-match — the loads are
// reloc-masked; kept `extern` so MSVC can't fold them and must emit the FADD/FSUBR against the global):
//   g_pt49000001_52f404 @0x0052f404 — added to X coords / subtracted from Y coords before scaling (a half-texel bias)
//   g_one52f2d0  @0x0052f2d0 = 1.0f — the V-axis flip base (v = 1.0 - scaledY)
extern const float g_pt49000001_52f404;   // 0x0052f404
extern float g_one52f2d0;    // 0x0052f2d0 (== 1.0f)
extern const float g_pt00390625_5309ec;   // 0x005309ec — per-face-atlas UV scale (used by LoadPlayerFace)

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
void cOverlayTextureManager::LoadPlayerFaceTextures(const sCharacterInfo *info)
{
    if (info != 0) {
        if (m_playerFace[0] == -1 || m_playerFace[1] == -1) {
            int idx = GetPlayerFaceIndex(info);
            if (m_playerFace[0] == -1) {
                m_playerFace[0] = idx;
                LoadPlayerFace(idx);
            } else {
                m_playerFace[1] = idx;
                LoadPlayerFace(idx);
            }
        }
    } else {
        if ((m_loaded & 8) == 0) {
            m_loaded |= 8;
            int i = 100;
            do {
                LoadPlayerFace(i);
                i++;
            } while (i <= 0xa3);
        }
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
    unsigned int *p = (unsigned int *)this;
    if ((p[0] & 2) == 0) {
        p[0] |= 2;
        unsigned int h = (unsigned int)gpRenderer->LoadTexture(
            "Game Data\\HUD\\Text Box\\text box.tga", 0, -1, 1, 1);
        p[0xc9] = h;
        p[0xca] = 0x3dafae14;
        p[0xcb] = 0x3f6a0a3d;
        p[0xcc] = 0x3ed4147b;
        p[0xcd] = 0x3f15f5c3;
        p[0xce] = h;
        p[0xcf] = 0x3f11f5c3;
        p[0xd0] = 0x3f6a0a3d;
        p[0xd1] = 0x3f660a3d;
        p[0xd2] = 0x3f15f5c3;
        p[0xd3] = h;
        p[0xd4] = 0x3f11f5c3;
        p[0xd5] = 0x3edc147b;
        p[0xd6] = 0x3f660a3d;
        p[0xd7] = 0x3dcfae14;
        p[0xd8] = h;
        p[0xd9] = 0x3dafae14;
        p[0xda] = 0x3edc147b;
        p[0xdb] = 0x3ed4147b;
        p[0xdc] = 0x3dcfae14;
        p[0xdd] = h;
        p[0xde] = 0x3ef3eb85;
        p[0xdf] = 0x3f6a0a3d;
        p[0xe0] = 0x3f020a3d;
        p[0xe1] = 0x3f15f5c3;
        p[0xe2] = h;
        p[0xe3] = 0x3f11f5c3;
        p[0xe4] = 0x3f060a3d;
        p[0xe5] = 0x3f660a3d;
        p[0xe6] = 0x3efbeb85;
        p[0xe7] = h;
        p[0xe8] = 0x3ef3eb85;
        p[0xe9] = 0x3edc147b;
        p[0xea] = 0x3f020a3d;
        p[0xeb] = 0x3dcfae14;
        p[0xec] = h;
        Fn434d90(5, 0x1e, 0x1b, 0x21, 0x2f, 0.015625f, 0.015625f);
        p[0xf1] = h;
        Fn434d90(0x15, 0x15, 0x2a, 0x2a, 0x30, 0.015625f, 0.015625f);
        h = (unsigned int)gpRenderer->LoadTexture(
            "Game Data\\HUD\\Text Box\\text box arrow.tga", 0, -1, 1, 1);
        p[0xf6] = h;
        Fn434e00(0x31);
    }
}

// cOverlayTextureManager::LoadSecondaryBackGroundTextures()  (OG 0x00436e10, 260B; PS2 0x00343e90) — once
// (flag bit 0x40 @+0), load the 16 secondary-menu background tiles: 4 colours {Blue,Red,Yellow,Orange} x 4
// numbered variants each, into the record table @+0x1238 (stride 0x14, default UV quad {0,1,1,0}). The OG
// sprintf's the path once per colour with a literal '1' then patches the digit char in place for variants 2-4.
// Real oracle name (LoadSecondaryBackGroundTextures__22cOverlayTextureManagerFv). REIMPLEMENTED: the stack
// string-table + strlen-scan digit-patch + sprintf/loop scheduling is a whole-fn floor; behaviourally exact.
void cOverlayTextureManager::LoadSecondaryBackGroundTextures()
{
    if ((m_loaded & 0x40) == 0) {
        m_loaded |= 0x40;
        sFileName fn;
        const char *colors[4] = { "Blue", "Red", "Yellow", "Orange" };
        sOverlayTexture *rec = &m_tex[0xe9];
        for (int ci = 0; ci < 4; ci++) {
            sprintf(fn.name, "Game Data\\Frontend\\Background\\%s\\Back%s1.tga", "PC", colors[ci]);
            int len = 0;
            while (fn.name[len])
                len++;
            for (int n = 0; n < 4; n++) {
                fn.name[len - 5] = (char)('1' + n);
                rec->m_handle  = gpRenderer->LoadTexture(fn.name, 0, -1, 1, 1);
                rec->m_uv[0].u = 0.0f;
                rec->m_uv[0].v = 1.0f;
                rec->m_uv[1].u = 1.0f;
                rec->m_uv[1].v = 0.0f;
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
// asset paths, the register-hoisted 0/1.0f) byte-correct; 93.8% skel (base=sp5=rtm; pack 79%). LEVER: routing
// the recurring 0 and 0x3f800000 through `zero`/`one` locals makes MSVC hoist them into EBX/EDI exactly like the
// OG (push ebx for the 0-arg, ebx/edi for the UV stores) -- without it they stay immediates. The sole residual
// is instruction SCHEDULING: the OG interleaves each block's next-LoadTexture arg pushes with the current
// block's UV stores across all 19 blocks; our toolchain does so for ~12 blocks then emits pushes-then-stores.
// A scheduler-window floor, not source-steerable.
void cOverlayTextureManager::LoadSecondaryCircularThingTextures()
{
    unsigned int *p = (unsigned int *)this;
    if ((p[0] & 0x80) == 0) {
        p[0] |= 0x80;
        unsigned int h;
        unsigned int zero = 0;
        unsigned int one = 0x3f800000;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\circular thing.tga", zero, -1, 1, 1);
        p[0x4de] = h; p[0x4df] = zero; p[0x4e0] = one; p[0x4e1] = one; p[0x4e2] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\one player icon.tga", zero, -1, 1, 1);
        p[0x4e3] = h; p[0x4e4] = zero; p[0x4e5] = one; p[0x4e6] = one; p[0x4e7] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\two player icon.tga", zero, -1, 1, 1);
        p[0x4e8] = h; p[0x4e9] = zero; p[0x4ea] = one; p[0x4eb] = one; p[0x4ec] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\builder icon.tga", zero, -1, 1, 1);
        p[0x4ed] = h; p[0x4ee] = zero; p[0x4ef] = one; p[0x4f0] = one; p[0x4f1] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\options logo.tga", zero, -1, 1, 1);
        p[0x4f2] = h; p[0x4f3] = zero; p[0x4f4] = one; p[0x4f5] = one; p[0x4f6] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\load and save icon.tga", zero, -1, 1, 1);
        p[0x4f7] = h; p[0x4f8] = zero; p[0x4f9] = one; p[0x4fa] = one; p[0x4fb] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Adventure.tga", zero, -1, 1, 1);
        p[0x4fc] = h; p[0x4fd] = zero; p[0x4fe] = one; p[0x4ff] = one; p[0x500] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Arcade.tga", zero, -1, 1, 1);
        p[0x501] = h; p[0x502] = zero; p[0x503] = one; p[0x504] = one; p[0x505] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Best Times.tga", zero, -1, 1, 1);
        p[0x506] = h; p[0x507] = zero; p[0x508] = one; p[0x509] = one; p[0x50a] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Time Attack.tga", zero, -1, 1, 1);
        p[0x50b] = h; p[0x50c] = zero; p[0x50d] = one; p[0x50e] = one; p[0x50f] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Bonus Games.tga", zero, -1, 1, 1);
        p[0x510] = h; p[0x511] = zero; p[0x512] = one; p[0x513] = one; p[0x514] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon Battle.tga", zero, -1, 1, 1);
        p[0x515] = h; p[0x516] = zero; p[0x517] = one; p[0x518] = one; p[0x519] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Mode Icon League.tga", zero, -1, 1, 1);
        p[0x51a] = h; p[0x51b] = zero; p[0x51c] = one; p[0x51d] = one; p[0x51e] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon Sandy Bay.tga", zero, -1, 1, 1);
        p[0x51f] = h; p[0x520] = zero; p[0x521] = one; p[0x522] = one; p[0x523] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon Arctic.tga", zero, -1, 1, 1);
        p[0x524] = h; p[0x525] = zero; p[0x526] = one; p[0x527] = one; p[0x528] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon Adventurers.tga", zero, -1, 1, 1);
        p[0x529] = h; p[0x52a] = zero; p[0x52b] = one; p[0x52c] = one; p[0x52d] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon LOM.tga", zero, -1, 1, 1);
        p[0x52e] = h; p[0x52f] = zero; p[0x530] = one; p[0x531] = one; p[0x532] = zero;
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\World Icon Xalax.tga", zero, -1, 1, 1);
        p[0x533] = h;
        Fn434e00(0x10a);
        h = (unsigned int)gpRenderer->LoadTexture("Game Data\\Frontend\\Frontend bits\\Circular Thing\\Exit Icon.tga", zero, -1, 1, 1);
        p[0x538] = h;
        Fn434e00(0x10b);
    }
}

// cOverlayTextureManager::LoadMouseCursorTextures()  (OG 0x00437380, 0x7f bytes) — load the mouse-cursor
// texture once (guarded by flag bit 0x100 @+0), then seed its handle + two overlay-quad UV sets (10 dwords
// @+0x14f4). REIMPLEMENTED NEAR-MATCH (92.9% skel / 100% CF, INVARIANT base/sp5/pack/pack5/rtm): behaviorally
// exact, off by a 4-insn schedule — the OG materialises each reused UV constant (edx/ecx) LAZILY at its first
// use, interleaved with the stores; our VC6 hoists both `mov edx`/`mov ecx` together. Constant-schedule floor.
void cOverlayTextureManager::LoadMouseCursorTextures()
{
    unsigned *f = (unsigned *)this;
    if ((*f & 0x100) == 0) {
        *f |= 0x100;
        int *p = (int *)this;
        int h = gpRenderer->LoadTexture(g_frontendCursorPath, 0, -1, 1, 1);
        p[0x53d] = h;
        p[0x53e] = 0x3d97d70a;
        p[0x53f] = 0x3f7e0a3d;
        p[0x540] = 0x3eea0a3d;
        p[0x541] = 0x3cbeb852;
        p[0x542] = h;
        p[0x543] = 0x3f10fae1;
        p[0x544] = 0x3f7e0a3d;
        p[0x545] = 0x3f73051f;
        p[0x546] = 0x3cbeb852;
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

    unsigned *p = (unsigned *)this;
    unsigned h;
    int *rec;
    if ((*p & 1) == 0) {
        *p |= 1;
// ONE load; the returned handle is stored into all 14 records below (OG: a single call at
// 0x004342c8, then 14 stores of EAX). The .tga name appears once; the UVs differ per record.
        h = gpRenderer->LoadTexture("Game Data\\HUD\\HUD Graphics 1.tga", 0, -1, 1, 1);
        p[0x1] = h;
        p[0x2] = 0x3afae148;
        p[0x3] = 0x3f7f828f;
        p[0x4] = 0x3e8b051f;
        p[0x5] = 0x3f367d71;
        p[0x6] = h;
        p[0x7] = 0x3e8cfae1;
        p[0x8] = 0x3f7f828f;
        p[0x9] = 0x3f0b828f;
        p[0xa] = 0x3f367d71;
        p[0xb] = h;
        p[0xc] = 0x3afae148;
        p[0xd] = 0x3f32828f;
        p[0xe] = 0x3e8f051f;
        p[0xf] = 0x3ed6fae1;
        p[0x10] = h;
        p[0x11] = 0x3e90fae1;
        p[0x12] = 0x3f33828f;
        p[0x13] = 0x3f0f828f;
        p[0x14] = 0x3ed8fae1;
        p[0x15] = h;
        p[0x16] = 0x3afae148;
        p[0x17] = 0x3ed5051f;
        p[0x18] = 0x3e95051f;
        p[0x19] = 0x3dfbeb85;
        p[0x1a] = h;
        p[0x1b] = 0x3e98fae1;
        p[0x1c] = 0x3ed5051f;
        p[0x1d] = 0x3f16828f;
        p[0x1e] = 0x3e01f5c3;
        p[0x92] = h;
        p[0x93] = 0x3ddbeb85;
        p[0x94] = 0x3d94147b;
        p[0x95] = 0x3e160a3d;
        p[0x96] = 0x3d07d70a;
        p[0x6a] = h;
        p[0x6b] = 0x3f177d71;
        p[0x6c] = 0x3f7f828f;
        p[0x6d] = 0x3f47828f;
        p[0x6e] = 0x3f4c7d71;
        p[0x6f] = h;
        p[0x70] = 0x3f4c7d71;
        p[0x71] = 0x3f7e828f;
        p[0x72] = 0x3f7c828f;
        p[0x73] = 0x3f4b7d71;
        p[0x74] = h;
        p[0x75] = 0x3f147d71;
        p[0x76] = 0x3f4a828f;
        p[0x77] = 0x3f44828f;
        p[0x78] = 0x3f177d71;
        p[0x79] = h;
        p[0x7a] = 0x3f4a7d71;
        p[0x7b] = 0x3f49828f;
        p[0x7c] = 0x3f7a828f;
        p[0x7d] = 0x3f167d71;
        p[0x7e] = h;
        p[0x7f] = 0x3f137d71;
        p[0x80] = 0x3f13828f;
        p[0x81] = 0x3f43828f;
        p[0x82] = 0x3ec0fae1;
        p[0x83] = h;
        p[0x84] = 0x3f4d7d71;
        p[0x85] = 0x3f15828f;
        p[0x86] = 0x3f7d828f;
        p[0x87] = 0x3ec4fae1;
        p[0x88] = h;
        p[0x89] = 0x3f277d71;
        p[0x8a] = 0x3ea7051f;
        p[0x8b] = 0x3f77828f;
        p[0x8c] = 0x3d27d70a;

        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers1.tga", 0, -1, 1, 1);
        p[0x9c] = h;
        p[0x9d] = 0x3c8fae14;
        p[0x9e] = 0x3f660a3d;
        p[0x9f] = 0x3e6e0a3d;
        p[0xa0] = 0x3e07d70a;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers1.tga", 0, -1, 1, 1);
        p[0xa1] = h;
        p[0xa2] = 0x3e84fae1;
        p[0xa3] = 0x3f660a3d;
        p[0xa4] = 0x3ef3051f;
        p[0xa5] = 0x3e07d70a;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers1.tga", 0, -1, 1, 1);
        p[0xa6] = h;
        p[0xa7] = 0x3ef8fae1;
        p[0xa8] = 0x3f660a3d;
        p[0xa9] = 0x3f33828f;
        p[0xaa] = 0x3e07d70a;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers1.tga", 0, -1, 1, 1);
        p[0xab] = h;
        p[0xac] = 0x3f387d71;
        p[0xad] = 0x3f660a3d;
        p[0xae] = 0x3f6f828f;
        p[0xaf] = 0x3e07d70a;

        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers2.tga", 0, -1, 1, 1);
        p[0xb0] = h;
        p[0xb1] = 0x3d07d70a;
        p[0xb2] = 0x3f660a3d;
        p[0xb3] = 0x3e83051f;
        p[0xb4] = 0x3e27d70a;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers2.tga", 0, -1, 1, 1);
        p[0xb5] = h;
        p[0xb6] = 0x3e8cfae1;
        p[0xb7] = 0x3f660a3d;
        p[0xb8] = 0x3efb051f;
        p[0xb9] = 0x3e07d70a;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers2.tga", 0, -1, 1, 1);
        p[0xba] = h;
        p[0xbb] = 0x3f017d71;
        p[0xbc] = 0x3f660a3d;
        p[0xbd] = 0x3f38828f;
        p[0xbe] = 0x3e07d70a;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers2.tga", 0, -1, 1, 1);
        p[0xbf] = h;
        p[0xc0] = 0x3f3e7d71;
        p[0xc1] = 0x3f660a3d;
        p[0xc2] = 0x3f75828f;
        p[0xc3] = 0x3e07d70a;

        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers3.tga", 0, -1, 1, 1);
        p[0xc4] = h;
        p[0xc5] = 0x3d2fae14;
        p[0xc6] = 0x3f660a3d;
        p[0xc7] = 0x3ef20a3d;
        p[0xc8] = 0x3e07d70a;
        h = gpRenderer->LoadTexture("Game Data\\Fonts\\numbers3.tga", 0, -1, 1, 1);
        p[0x97] = h;
        p[0x98] = 0x3f04fae1;
        p[0x99] = 0x3f660a3d;
        p[0x9a] = 0x3f73051f;
        p[0x9b] = 0x3e07d70a;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Pause menu system\\pa gold brick icon.tga", 0, -1, 1, 1);
        p[0x1f] = h;
        p[0x20] = 0;
        p[0x21] = 0x3f800000;
        p[0x22] = 0x3f800000;
        p[0x23] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\no weapon.tga", 0, -1, 1, 1);
        p[0x24] = h;
        p[0x25] = 0;
        p[0x26] = 0x3f800000;
        p[0x27] = 0x3f800000;
        p[0x28] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\nemesis.tga", 0, -1, 1, 1);
        p[0x29] = h;
        p[0x2a] = 0;
        p[0x2b] = 0x3f800000;
        p[0x2c] = 0x3f800000;
        p[0x2d] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\shockwave.tga", 0, -1, 1, 1);
        p[0x2e] = h;
        p[0x2f] = 0;
        p[0x30] = 0x3f800000;
        p[0x31] = 0x3f800000;
        p[0x32] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\bloodhound.tga", 0, -1, 1, 1);
        p[0x33] = h;
        p[0x34] = 0;
        p[0x35] = 0x3f800000;
        p[0x36] = 0x3f800000;
        p[0x37] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\corkscrew.tga", 0, -1, 1, 1);
        p[0x38] = h;
        p[0x39] = 0;
        p[0x3a] = 0x3f800000;
        p[0x3b] = 0x3f800000;
        p[0x3c] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\slizer disc.tga", 0, -1, 1, 1);
        p[0x3d] = h;
        p[0x3e] = 0;
        p[0x3f] = 0x3f800000;
        p[0x40] = 0x3f800000;
        p[0x41] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\thunderball.tga", 0, -1, 1, 1);
        p[0x42] = h;
        p[0x43] = 0;
        p[0x44] = 0x3f800000;
        p[0x45] = 0x3f800000;
        p[0x46] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\stealth.tga", 0, -1, 1, 1);
        p[0x47] = h;
        p[0x48] = 0;
        p[0x49] = 0x3f800000;
        p[0x4a] = 0x3f800000;
        p[0x4b] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 01.tga", 0, -1, 1, 1);
        p[0x4c] = h;
        p[0x4d] = 0;
        p[0x4e] = 0x3f800000;
        p[0x4f] = 0x3f800000;
        p[0x50] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 02.tga", 0, -1, 1, 1);
        p[0x51] = h;
        p[0x52] = 0;
        p[0x53] = 0x3f800000;
        p[0x54] = 0x3f800000;
        p[0x55] = 0;

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 03.tga", 0, -1, 1, 1);
        rec = (int *)((char *)this + 0x158); *rec = h; Fn434b00(rec);

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 04.tga", 0, -1, 1, 1);
        rec = (int *)((char *)this + 0x16c); *rec = h; Fn434b00(rec);

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 05.tga", 0, -1, 1, 1);
        rec = (int *)((char *)this + 0x180); *rec = h; Fn434b00(rec);

        h = gpRenderer->LoadTexture("Game Data\\HUD\\Weapon icon targas\\timer 06.tga", 0, -1, 1, 1);
        rec = (int *)((char *)this + 0x194); *rec = h; Fn434b00(rec);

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
        rec = (int *)((char *)this + 0x234); *rec = h; Fn434b00(rec);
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
