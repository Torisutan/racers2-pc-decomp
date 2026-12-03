// Special Chars.cpp — cSpecialCharManager (PC reconstruction).
// PS2 oracle: Special Chars.cpp. See include/SpecialChars.h for layout/anchors. Backend: base.

#include "SpecialChars.h"

// cSpecialCharManager::AddSpecialCharIcon(sSpecialCharIcon*)  (OG 0x004c4eb0, 0x14 bytes)
// Append an icon pointer to the icons array.
void cSpecialCharManager::AddSpecialCharIcon(sSpecialCharIcon* icon)
{
    m_icons[m_numIcons++] = icon;
}

// cSpecialCharManager::SetNewSpecialCharIconTexture(int, cTextureRect&)  (OG 0x004c4ed0, 0x1c bytes)
// Overwrite an icon's texture rect (5-dword struct copy).
void cSpecialCharManager::SetNewSpecialCharIconTexture(int index, cTextureRect& rect)
{
    m_icons[index]->rect = rect;
}

// cSpecialCharManager::GetSpecialCharIconTextureIndex(int)  (OG 0x004c4ef0, 0x0d bytes)
int cSpecialCharManager::GetSpecialCharIconTextureIndex(int index)
{
    return m_icons[index]->rect.m[0];
}

// cSpecialCharManager::AddSpecialCharString(sSpecialCharString*)  (OG 0x004c4f00, 0x1d bytes)
void cSpecialCharManager::AddSpecialCharString(sSpecialCharString* str)
{
    m_strings[m_numStrings++] = str;
}

// cSpecialCharManager::SetNewSpecialCharString(int, sSpecialCharString*)  (OG 0x004c4f20, 0x0e bytes)
void cSpecialCharManager::SetNewSpecialCharString(int index, sSpecialCharString* str)
{
    m_strings[index] = str;
}

// cSpecialCharManager::GetSpecialCharIconCode(int)  (OG 0x004c5100, 0x0a bytes)
// Return the icon's code (its inline wide string == the icon pointer itself).
unsigned short* cSpecialCharManager::GetSpecialCharIconCode(int index)
{
    return (unsigned short*)m_icons[index];
}

// cSpecialCharManager::CompareCodeWithString(unsigned short*, unsigned short*, int&)  (OG 0x004c4f30, 0x3b bytes)
// Match `code` as a prefix of `text`. On full-code match, write the matched length and return 1;
// on the first mismatched char return 0. Non-static member whose `this` is unused: the OG passes
// `this` in ecx and cleans 3 stack args (ret 0xc) — modelling it static/__stdcall broke the callers.
// FUNCTIONAL FLOOR (54%, behaviorally exact): MSVC6 spills `text` to a stack slot each iteration
// while the OG keeps it in edx. Not source-steerable (all shapes + all backends spill); a
// register-allocation floor. Keeping it a non-static member is what lets the callers byte-match.
int cSpecialCharManager::CompareCodeWithString(unsigned short* code, unsigned short* text, int& len)
{
    int n = 0;
    for (;;) {
        unsigned short c = *code;
        if (c == 0)
            break;
        unsigned short t = *text;
        ++code;
        ++text;
        if (c != t)
            return 0;
        ++n;
    }
    len = n;
    return 1;
}

// cSpecialCharManager::IsCharASpecialCharIcon(unsigned short*, int&)  (OG 0x004c4f70, 0x50 bytes)
int cSpecialCharManager::IsCharASpecialCharIcon(unsigned short* text, int& len)
{
    for (int i = 0; i < m_numIcons; i++) {
        if (CompareCodeWithString(m_icons[i]->code, text, len))
            return 1;
    }
    return 0;
}

// cSpecialCharManager::GetSpecialCharIconIndex(unsigned short*, int&)  (OG 0x004c50b0, 0x47 bytes)
// FUNCTIONAL FLOOR (92%, behaviorally exact): identical to IsCharASpecialCharIcon (which byte-matches)
// but returns the index `i` instead of 1. That return-value coloring makes the OG hold text in ecx /
// code in eax before the call args, where our build swaps them (text=eax, code=ecx). A one-instruction
// register-allocation floor, not source-steerable.
int cSpecialCharManager::GetSpecialCharIconIndex(unsigned short* text, int& len)
{
    for (int i = 0; i < m_numIcons; i++) {
        if (CompareCodeWithString(m_icons[i]->code, text, len))
            return i;
    }
    return -1;
}

// cSpecialCharManager::IsCharASpecialCharString(unsigned short*, int&, unsigned short*&)  (OG 0x004c5110, 0xb0 bytes)
// On a matched string token, copy its replacement wide string out through `out` (advancing it).
int cSpecialCharManager::IsCharASpecialCharString(unsigned short* text, int& len, unsigned short*& out)
{
    for (int i = 0; i < m_numStrings; i++) {
        if (CompareCodeWithString(m_strings[i]->code, text, len)) {
            unsigned short* rep = m_strings[i]->replacement;
            while (*rep != 0) {
                *out = *rep;
                out++;
                rep++;
            }
            return 1;
        }
    }
    return 0;
}

// cSpecialCharManager::GetSpecialCharIconWidth(int, cFont*)  (OG 0x004c5090, 0x1a bytes)
// FUNCTIONAL FLOOR (62%, behaviorally exact): the OG x87 chain multiplies the two font terms first
// (fld font+0x20; fmul font+0x18) then the two icon terms; our MSVC6 schedules the register-resident
// icon operand first (icon is already in eax). Same product, x87 operand-order floor — unmoved by
// expression shape or backend sweep.
float cSpecialCharManager::GetSpecialCharIconWidth(int index, cFont* font)
{
    sSpecialCharIcon* icon = m_icons[index];
    return *(float*)((char*)font + 0x20) * *(float*)((char*)font + 0x18) * icon->ratio * icon->width;
}

// cSpecialCharManager::GetSpecialCharIconWidth(unsigned short*, int&, cFont*)  (OG 0x004c5030, 0x59 bytes)
// Scan the icons for one whose code prefixes `text`; on a hit return its rendered width, else 0.
// FUNCTIONAL FLOOR (90%, behaviorally exact, control-flow 100%): identical x87 operand-order floor as
// the sibling GetSpecialCharIconWidth(int,cFont*) — the OG multiplies the two font terms first
// (fld font+0x20; fmul font+0x18) then the icon terms, but MSVC6 schedules the register-resident icon
// operand (edi) first. Invariant across all 5 backends (sp5/base/pack/pack5/rtm). Not source-steerable.
float cSpecialCharManager::GetSpecialCharIconWidth(unsigned short* text, int& len, cFont* font)
{
    for (int i = 0; i < m_numIcons; i++) {
        sSpecialCharIcon* icon = m_icons[i];
        if (CompareCodeWithString(icon->code, text, len))
            return *(float*)((char*)font + 0x20) * *(float*)((char*)font + 0x18) * icon->ratio * icon->width;
    }
    return 0.0f;
}

// cSpecialCharManager::SetSpecialCharOverlayInfo(int, cTextString*, sOverlayProps&, float&)  (OG 0x004c4fc0)
// Position/size an inline glyph icon within a text overlay: compute its width (out), advance the pen and
// copy the icon's texture rect into the overlay props.
void cSpecialCharManager::SetSpecialCharOverlayInfo(int index, cTextString* ts, sOverlayProps& props, float& outW)
{
    sSpecialCharIcon* icon = m_icons[index];
    float scale = ts->GetScale();
    cFont* font = *(cFont**)((char*)ts + 0x208);
    float fw = *(float*)((char*)font + 0x20) * *(float*)((char*)font + 0x18);
    float iw = fw * icon->ratio;
    outW = iw * icon->width;
    props.f[1] = props.f[1] + scale * (fw - iw) * 0.5f;
    props.f[2] = props.f[0] + outW;
    props.f[3] = props.f[1] + iw;
    *(cTextureRect*)&props.f[0xb] = icon->rect;
}

// File-scope constant initialiser (OG 0x004c4ea0, 0xf bytes) -- fld [0x005365ec] / fadd st(0),st(0) /
// fstp [0x0067a690] / ret. 0x005365ec was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067a690. `fadd st(0),st(0)` is x + x, never x * 2.0f; VC6 cannot
// fold it because pi is an extern const. Eleventh instance of the shape.
//
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
//
// TU ATTRIBUTION: this sits ON a TU boundary (the row before is src/terrain/TerrainCollision.cpp), so
// containment settles nothing. Placed here by the AFTER-SIDE rule under its 0x10-proximity guard, checked
// BOTH ways: the next rowed function is 0x004c4eb0, exactly 0x10 later (this 0xf body plus its single
// 0x90 pad runs straight into it), AND no other unrowed member of the family resolves to that same
// next-row. One 2*PI global per TU, and none is yet claimed for this src. An inference from consistent
// cases, not an attested fact.
//
// Written as a NAMED function, not a file-scope global: the global form emits a `$E<n>` thunk whose
// number shifts when the TU gains another global. A named function has a stable mangled label.
extern float g_pi5365ec;
extern float g_twopi67a690;

void InitConst67a690() { g_twopi67a690 = g_pi5365ec + g_pi5365ec; }
