// Font.cpp — cLegoFontManager (Lego font-slot manager). PS2 twin Font.cpp / cLegoFontManager.
// Backend base.

#include "Font.h"
#include "Fonts.h"   // cFont::Load / cFont::DuplicateFont (declared-only; owner is Fonts.cpp)

extern void *operator new(unsigned int size);   // engine op-new wrapper (OG 0x004a4190)

// THE FONT TABLE. ORACLE-NAMED: LR2.MAP `LegoFontInitData (object,global) found in Font.cpp`,
// `.data` 112 bytes = 4 rows of stride 0x1c -- the same 4 slots cLegoFontManager owns. The VALUES
// are read out of the image at 0x0053fa20 and the table has no WRITE xref, so they are genuine
// initialisers:
//   0  0x0053fab0 "game data\\fonts\\small_font.tga"   -1   0  30  1   1.0   0.7
//   1  0x0053fa90 "game data\\fonts\\normal_font.tga"  -1   1  60  1   1.0   0.7
//   2  0x00553888 (empty buffer)                        0  -1  30  1   1.0   1.0
//   3  0x00553888 (empty buffer)                        1  -1  60  1  -1.0   0.3
// Rows 0/1 load from file (dupSource -1); rows 2/3 duplicate rows 0/1 and LoadFonts never reads
// `name` on that branch, which is why the OG points both of them at ONE .data object at 0x00553888
// that is all zeros at load -- an empty string. "" reproduces that (empty, and both rows share one
// address), and the two loaded names are the exact bytes found in .rdata.
sLegoFontInit LegoFontInitData[4] = {
    { "game data\\fonts\\small_font.tga",  -1,  0, 30, 1,  1.0f, 0.7f },
    { "game data\\fonts\\normal_font.tga", -1,  1, 60, 1,  1.0f, 0.7f },
    { "",                                   0, -1, 30, 1,  1.0f, 1.0f },
    { "",                                   1, -1, 60, 1, -1.0f, 0.3f },
};   // 0x0053fa20  (LR2.MAP .data 0x386930, 112 bytes)


// cLegoFontManager::cLegoFontManager()  (OG 0x0042ce60, 0x12 bytes; PS2 0x0035db50) — a plain (no-vtable)
// manager whose ctor simply nulls its 4 cFont* slots (@+0x00..+0x0c). MSVC unrolls the PS2 zero-loop.
cLegoFontManager::cLegoFontManager()
{
    for (int i = 0; i < 4; i++)
        m_fonts[i] = 0;
}

// cLegoFontManager::ShutDown()  (OG 0x0042ce80, 0x64 bytes; PS2 0x0035dbe0) — free every loaded font: for each
// of the 4 slots (walked backward from +0xc), if a cFont is present, unload each of its live textures via the
// renderer (backward), then operator-delete the font and null the slot.
void cLegoFontManager::ShutDown()
{
    cLFMFont **slot = &m_fonts[3];
    int count = 4;
    do {
        cLFMFont *font = *slot;
        if (font != 0) {
            int i = font->m_texCount - 1;
            if (i >= 0) {
                int *tex = &font->m_textures[i];
                int n = i + 1;
                do {
                    gpRenderer->UnloadTexture(*tex, 1);
                    tex--;
                    n--;
                } while (n != 0);
            }
            operator delete(font);
            *slot = 0;
        }
        slot--;
        count--;
    } while (count != 0);
}

// cLegoFontManager::DestroyFonts(eLegoFontMode mode)  (OG 0x0042d020, 0x8e bytes; PS2 0x0035de70) — free the fonts
// in the slot range picked by mode (mode 0 -> [0..3], mode 2 -> [1..1], else -> [0..2]); same per-font texture
// unload + delete + null as ShutDown, walked from the top slot downward.
void cLegoFontManager::DestroyFonts(int mode)
{
    int lo, hi;
    switch (mode) {
    case 0:  lo = 0; hi = 3; break;
    case 2:  lo = 1; hi = 1; break;
    default: lo = 0; hi = 2; break;
    }
    cLFMFont **slot = &m_fonts[hi];
    for (int j = hi; j >= lo; j--) {
        cLFMFont *font = *slot;
        if (font != 0) {
            int i = font->m_texCount - 1;
            if (i >= 0) {
                int *tex = &font->m_textures[i];
                int n = i + 1;
                do {
                    gpRenderer->UnloadTexture(*tex, 1);
                    tex--;
                    n--;
                } while (n != 0);
            }
            operator delete(font);
            *slot = 0;
        }
        slot--;
    }
}

// cLegoFontManager::LoadFonts(eLegoFontMode)  (OG 0x0042cef0, 0x12a; PS2
// LoadFonts__16cLegoFontManagerF13eLegoFontMode @0x35dca0) -- load the font slots the given mode needs.
// The mode picks an inclusive slot RANGE: mode 0 -> [0,3] (everything), mode 2 -> [1,1] (just the one),
// anything else -> [0,2]. Slots already populated are skipped, so this is re-entrant.
//
// Each row of LegoFontInitData is either a real load (dupSource == -1: allocate a cFont and cFont::Load it
// from the named data blob) or a clone of an already-loaded slot (cFont::DuplicateFont). Either way the
// slot then caches the source dataIndex and the font gets its two scale metrics and its mode.
//
// The two metrics are the PC's fold of the twin's DIVISIONS: PS2 divides the row's size by 640.0 and 480.0,
// the PC multiplies by 0x00530698 and 0x00530694 -- read as 0.00156250002f and 0.00208333344f, i.e. exactly
// 1/640 and 1/480. MSVC will not turn `x / 640.0f` into a reciprocal multiply on its own (1/640 is not
// exactly representable), so the source must have spelled it as a multiply; it is written that way here.
void cLegoFontManager::LoadFonts(int mode)
{
    // A real switch, not an if/else chain: the OG dispatches with a chained `sub eax,N` / `jz`, which is
    // MSVC's switch-on-small-values form. And `mode` itself becomes the upper bound -- the OG writes the
    // range end back into the incoming parameter slot rather than allocating a second local.
    int start;
    switch (mode) {
    case 0:
        start = 0;
        mode = 3;
        break;
    case 2:
        start = 1;
        mode = 1;
        break;
    default:
        start = 0;
        mode = 2;
        break;
    }

    // **THE ROW WALKER `e` IS DELIBERATELY BIASED +8 INTO THE sLegoFontInit ROW AND MUST STAY THAT WAY.**
    // It points at the row's `dataIndex` (+0x08), so the fields are reached as e[-8] (name), e[-4]
    // (dupSource), e[0] (dataIndex), e[+4] (a), e[+8] (b), e[+12] (mode), e[+16] (size) -- which is
    // exactly the OG's addressing: `[esi-8]..[esi+8]`. Walking a plain `sLegoFontInit *e` instead makes
    // MSVC address the row as [esi]..[esi+16] and costs 9.4 points (75.0 vs 84.4 skeleton, measured 25e,
    // base) -- it also accounted for ALL SIX remaining control-flow diffs, which went to zero.
    // The struct field names are lost here; that is the price, and the offsets above are the mapping.
    //
    // SIGNED guard: the OG's early exit is `cmp eax,edx / jg`, not an unsigned compare. And the switch
    // result and the loop counter are TWO variables in the OG (`mov ebp,eax` copies one into the other),
    // not one -- collapsing them into a single local changes which register the loop induction lives in.
    if (start <= mode) {
        int lo = start;
        cLFMFont **slot = &m_fonts[lo];
        char *e = (char *)&LegoFontInitData[lo] + 8;
        do {
            if (*slot == 0) {
                cFont *f;
                if (*(int *)(e - 4) == -1) {
                    f = (cFont *)::operator new(0x1d54);
                    if (f != 0)
                        f->Load(lo, *(char **)(e - 8), LegoFontData[*(int *)e],
                                *(int *)(e + 4), *(int *)(e + 8));
                    *slot = (cLFMFont *)f;
                    *(int *)(slot + 4) = *(int *)e;
                } else {
                    f = (cFont *)::operator new(0x1d54);
                    if (f != 0)
                        f->DuplicateFont(2, *(cFont *)m_fonts[*(int *)(e - 4)]);
                    *slot = (cLFMFont *)f;
                    *(int *)(slot + 4) = LegoFontInitData[*(int *)(e - 4)].dataIndex;
                }
                float sz = *(float *)(e + 16);
                char *fp = (char *)*slot;
                *(float *)(fp + 0x14) = *(float *)(e + 16) * (1.0f / 640.0f);
                *(float *)(fp + 0x18) = sz * (1.0f / 480.0f);
                *(int *)((char *)*slot + 0x2c) = *(int *)(e + 12);
            }
            lo = lo + 1;
            e += 0x1c;
            slot++;
        } while ((int)lo <= (int)mode);
    }
}
