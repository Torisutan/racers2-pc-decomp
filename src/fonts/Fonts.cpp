// Fonts.cpp — cFont. PS2 twin Fonts.cpp / cFont. Backend base. See include/Fonts.h.

#include "Fonts.h"
#include "SpecialChars.h"   // cSpecialCharManager (IsCharASpecialCharIcon / GetSpecialCharIconWidth)
#include "Renderer.h"       // gpRenderer @0x00549dfc (LoadTexture)
#include "Overlay.h"        // gOverlayManager.specialMgr (+0x2494c = 0x00679b74), the registered manager
#include "MathsConstants.h"

// cFont::GetCharacter(unsigned short, sOverlayProps&, float&)  (OG 0x004c3db0, 0x7a bytes; PS2 0x00230b90) —
// look up the glyph for `ch` (via the char->glyph table @+0x1c30), copy its UV rect into the overlay props
// (@props+0x2c..+0x3c), advance the pen (outWidth = (baseline@+0x2c + glyph advance@+0xc) * scaleX@+0x14), and
// place the glyph quad (props[2]/[3] from the glyph offset * scale + the current pen). Always returns 1.
int cFont::GetCharacter(unsigned short ch, sOverlayProps &props, float &outWidth)
{
    sFontGlyph &g = glyphs[charMap[ch]];
    props.texture.m_handle = g.texture;
    props.texture.m_uv[0].u = g.u;
    props.texture.m_uv[0].v = g.v;
    props.texture.m_uv[1].u = g.du + g.u;
    props.texture.m_uv[1].v = g.dv + g.v;
    outWidth = (baseline + g.width) * scaleX;
    props.corner[1].x = g.width * scaleX + props.corner[0].x;
    props.corner[1].y = g.height * scaleY + props.corner[0].y;
    return 1;
}

// cFont::GetCharacterWidth(unsigned short*, int&, float&)  (OG 0x004c3e30, 0x92; PS2
// GetCharacterWidth__5cFontFPUsRiRf @0x230c40) -- advance width of the character at `text`, in the same
// three cases the renderer distinguishes:
//   * a literal space -> the font's space width (+0x28) scaled by the font scale (+0x14);
//   * a special-char ICON (only asked if the manager singleton exists) -> the manager's own width query,
//     which also consumes the multi-character token via `len`;
//   * anything else -> the glyph's own width, looked up through the char->glyph byte table @+0x1c30 into the
//     glyph records @+0x30 (stride 0x1c, width at +0x0c => +0x3c), plus the inter-character gap (+0x2c),
//     all scaled by the font scale.
// Always returns 1.
int cFont::GetCharacterWidth(unsigned short *text, int &len, float &outWidth)
{
    if (*text == 0x20) {
        // The local's name is [inferred]. Retail finishes this product as a value before storing it (same scheduling as
        // the icon branch's call result); a direct store does not. cTextBox::SplitUpText keeps the same product in a local.
        float width = spaceWidth * scaleX;
        outWidth = width;
        return 1;
    }
    // The singleton is read ONCE into a local: the OG keeps it in ebx across both calls (`mov ecx,ebx`
    // twice) rather than re-loading the global.
    cSpecialCharManager *mgr = gOverlayManager.specialMgr;
    if (mgr != 0) {
        if (mgr->IsCharASpecialCharIcon(text, len) != 0) {
            outWidth = mgr->GetSpecialCharIconWidth(text, len, this);
            return 1;
        }
    }
    // Same glyph lookup the sibling GetCharacter uses: char->glyph byte table @+0x1c30, then the glyph
    // records @+0x30 as an array of 7 floats (stride 0x1c); the advance width is g[3] (== record +0x0c).
    outWidth = (glyphs[charMap[*text]].width + baseline) * scaleX;
    return 1;
}

// cFont::DuplicateFont(int, cFont &)  (OG 0x004c3ed0, 0x4c bytes; PS2 DuplicateFont__5cFontFiR5cFont)
// -- take a copy of `src` and claim a reference on every texture the copy now shares.
//
// `ret 8` = two stack arguments under __thiscall, matching the oracle's signature exactly. The epilogue
// sets no return value, so `void` is right (checked at the epilogue, not inferred from callers -- 35t).
//
// **TWO FIELDS ARE NEW HERE AND ARE OFFSETS ONLY, NOT NAMES: the texture-handle array at +0x1d30 and its
// count at +0x1d50.** The count is the object's LAST dword (+0x1d50 + 4 == 0x1d54 == sizeof), and the
// array has room for exactly 8 handles (0x1d50 - 0x1d30 = 0x20). Neither is named because nothing
// attests a name.
//
// **THE FIRST DWORD IS OVERWRITTEN AFTER THE COPY** -- `*(int *)this = mode` -- so whatever lives at +0
// is per-instance and must not be inherited from the source. The OG loads `mode` before its pushes and
// stores it after the block copy; that is scheduling, not source order.
//
// **THE COUNT IS RE-READ FROM MEMORY EVERY ITERATION** (`mov eax,[ebx+0x1d50]` inside the loop), so it is
// written as a memory expression in the condition rather than hoisted into a local -- read where the OG
// re-reads (34e and on). The `test`/`jle` ahead of the bottom-tested loop is what /O2 makes of a plain
// `for` (35h/35i/35n).
void cFont::DuplicateFont(int mode, cFont &src)
{
    *this = src;
    slot = mode;
    for (int i = 0; i < m_numTextures; i++)
        gpRenderer->LoadTexture(m_textures[i]);
}

// FindFirstPixelInCharacter(int, unsigned char *, int, int, int, int)  (OG 0x004c3460; PS2 0x0022fc10) -- index of the
// first line of a character cell that has a drawn pixel, -1 for an empty cell. A line can be a row or a column: the
// caller passes the step from line to line and from pixel to pixel.
int FindFirstPixelInCharacter(int bitsPerPixel, unsigned char *pixels, int lineStep, int numLines, int pixelStep,
                              int numPixels)
{
    int line = 0;
    switch (bitsPerPixel)
    {
    case 8:
        while (numLines-- > 0)
        {
            unsigned char *pixel = pixels;
            int count = numPixels;
            while (count-- > 0)
            {
                if (*pixel != 0xff)
                    return line;
                pixel += pixelStep;
            }
            pixels += lineStep;
            line++;
        }
        break;
    case 32:
        lineStep *= 4;
        while (numLines-- > 0)
        {
            unsigned char *pixel = pixels;
            int count = numPixels;
            while (count-- > 0)
            {
                if (pixel[3] != 0)
                    return line;
                pixel += pixelStep * 4;
            }
            pixels += lineStep;
            line++;
        }
        break;
    }
    return -1;
}
