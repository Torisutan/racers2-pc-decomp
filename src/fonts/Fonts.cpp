// Fonts.cpp — cFont. PS2 twin Fonts.cpp / cFont. Backend base. See include/Fonts.h.

#include "Fonts.h"
#include "LegoSpecialChars.h"   // cLegoSpecialCharManager singleton @0x00679b74 (icon-width path)

// cFont::GetCharacter(unsigned short, sOverlayProps&, float&)  (OG 0x004c3db0, 0x7a bytes; PS2 0x00230b90) —
// look up the glyph for `ch` (via the char->glyph table @+0x1c30), copy its UV rect into the overlay props
// (@props+0x2c..+0x3c), advance the pen (outWidth = (baseline@+0x2c + glyph advance@+0xc) * scaleX@+0x14), and
// place the glyph quad (props[2]/[3] from the glyph offset * scale + the current pen). Always returns 1.
int cFont::GetCharacter(unsigned short ch, sOverlayProps &props, float &outWidth)
{
    char *base = (char *)this;
    unsigned idx = *(unsigned char *)(base + (ch & 0xffff) + 0x1c30);
    float *g = ((float (*)[7])(base + 0x30))[idx];   // glyph record: 7 floats, stride 0x1c
    float *p = (float *)&props;
    p[0xb] = g[0];
    p[0xc] = g[1];
    p[0xd] = g[2];
    p[0xe] = g[5] + g[1];
    p[0xf] = g[6] + g[2];
    outWidth = (*(float *)(base + 0x2c) + g[3]) * *(float *)(base + 0x14);
    p[2] = g[3] * *(float *)(base + 0x14) + p[0];
    p[3] = g[4] * *(float *)(base + 0x18) + p[1];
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
        outWidth = *(float *)((char *)this + 0x28) * *(float *)((char *)this + 0x14);
        return 1;
    }
    // The singleton is read ONCE into a local: the OG keeps it in ebx across both calls (`mov ecx,ebx`
    // twice) rather than re-loading the global.
    // `this` sits at offset 0, so the base methods are reached by cast (the idiom LegoSpecialChars.h notes).
    cSpecialCharManager *mgr = (cSpecialCharManager *)g_legoSpecialCharMgr;
    if (mgr != 0) {
        if (mgr->IsCharASpecialCharIcon(text, len) != 0) {
            outWidth = mgr->GetSpecialCharIconWidth(text, len, this);
            return 1;
        }
    }
    // Same glyph lookup the sibling GetCharacter uses: char->glyph byte table @+0x1c30, then the glyph
    // records @+0x30 as an array of 7 floats (stride 0x1c); the advance width is g[3] (== record +0x0c).
    char *base = (char *)this;
    unsigned idx = *(unsigned char *)(base + *text + 0x1c30);
    float *g = ((float (*)[7])(base + 0x30))[idx];
    outWidth = (g[3] + *(float *)(base + 0x2c)) * *(float *)(base + 0x14);
    return 1;
}

// ------------------------------------------------------------------------------------------------
// DuplicateFont scaffolding.

// **`sizeof(cFont)` IS 0x1D54, AND THAT IS MEASURED, NOT GUESSED.** DuplicateFont copies the source font
// with a `rep movsd` whose count is the LITERAL 0x755 -- 1877 dwords, exactly 0x1D54 bytes. A `rep movs`
// with no literal count would be an inlined strlen/strcpy and a reject (35d); a LITERAL count is the
// opposite -- it proves the layout (34y). include/Fonts.h models cFont method-only with no data members,
// so the copy goes through a SIZE-ONLY local view: it claims no fields, and no wide header moves
// (Fonts.h reaches src/font, src/fonts, src/overlay and include/TextBox.h).
struct sFontImage { char raw[0x1d54]; };

// 0x004c0ec0 is the ONE-ARGUMENT overload `cRenderer::LoadTexture(int)`, already banked DONE in
// src/textures/Textures.cpp, which records it as bumping the refcount of the (idx, maptype=1) entry.
// **include/Renderer.h DECLARES ONLY THE FIVE-ARGUMENT OVERLOAD @0x004c0b70 -- it even notes in a comment
// that the 1-arg one exists, but never declares it.** cRenderer is already in scope here (Renderer.h
// arrives transitively), so it cannot be re-opened from this .cpp; and adding the missing declaration to
// Renderer.h would re-gate every directory that header reaches, for one call. So this TU casts gpRenderer
// to a .cpp-local view -- the same idiom src/camera/Camera.cpp and src/video/PlayMovie.cpp already use.
// **THE PROPER FIX IS A ONE-LINE DECLARATION IN Renderer.h, BATCHED for the next time that header is
// edited for another reason.**
struct cFontTexRef { int LoadTexture(int idx); };   // 0x004c0ec0, via ((cFontTexRef *)gpRenderer)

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
    int *p;
    int  i;

    *(sFontImage *)this = *(const sFontImage *)&src;
    *(int *)this = mode;
    p = (int *)((char *)this + 0x1d30);
    for (i = 0; i < *(int *)((char *)this + 0x1d50); i++) {
        ((cFontTexRef *)gpRenderer)->LoadTexture(*p);
        p++;
    }
}
