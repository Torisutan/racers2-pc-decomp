// screenprint.cpp — cScreenPrint (debug on-screen text printer). PS2 twin screenprint.cpp / cScreenPrint.
// Backend base.

#include "ScreenPrint.h"
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "MathsConstants.h"
#include "DebugHandling.h" // Fatal
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// cScreenPrint::ShutDownObject()  (OG 0x0045f870, 0x2f bytes; PS2 0x00278410, vtable slot 7) — free the 4 debug
// text strings (@+0x58..+0x64, walked BACKWARD from +0x64, null-checked, nulled) then run the cObject base teardown.
void cScreenPrint::ShutDownObject()
{
    cTextString **p = &m_strings[3];
    int i = 4;
    do {
        if (*p != 0) { (*p)->Free(); *p = 0; }
        p--;
        i--;
    } while (i != 0);
    cObject::ShutDownObject();                      // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cScreenPrint::ClearString(int idx)  (OG 0x0045f930, 0x1a bytes; PS2 0x00278560) — blank one debug line:
// fetch string[idx] from the @+0x58 array and, if present, reset it via SetText(-1, 0, 0.0f).
void cScreenPrint::ClearString(int idx)
{
    cTextString *s = m_strings[idx];
    if (s != 0)
        s->SetText(-1, 0, 0.0f);
}

// cScreenPrint::SetStringText(unsigned char *text, int idx)  (OG 0x0045f900, 0x23 bytes) -- set one debug
// line to an ASCII string. THE NAME IS A REPO-LOCAL PLACEHOLDER (see the decl in GameControl.h); ps2_name is
// left EMPTY on the row rather than invented.
//
// SHAPES PINNED FROM THE LISTING:
//  (1) THE ONLY GUARD IS THE FONT, NOT THE STRING. `mov eax,[0x005544c4]; cmp dword ptr [eax],0; jz ret`
//      tests g_legoFontMgr->m_fonts[0] -- the CURRENT font. The +0x58 slot is then dereferenced with NO
//      null check, which is what separates this from ClearString above (`test ecx,ecx` on the slot).
//  (2) ARGUMENT ORDER IS text FIRST: [esp+4] is the pointer that ends up pushed as SetText's first
//      argument, [esp+8] is the index that scales the +0x58 array. `ret 8` = two stack args on __thiscall.
//  (3) `SetText(text, 0, 0.0f)` -- the ASCII overload 0x004b3b70; both trailing arguments are `push 0`
//      (0.0f's bit pattern is a zero dword), so the two `6a 00` are the flags and the float.
void cScreenPrint::SetStringText(unsigned char *text, int idx)
{
    if (gTheGameManager.m_fontMgr->m_fonts[0] != 0)
        m_strings[idx]->SetText(text, 0, 0.0f);
}

// cScreenPrint::FixUpFonts()  (OG 0x0045f8d0, 0x28 bytes; PS2 0x002784f0) — reapply the current global font to all
// 4 debug strings: fetch (void *)g_legoFontMgr->m_fonts[0] once, then for each present string @+0x58..+0x64 call SetFont(font).
void cScreenPrint::FixUpFonts()
{
    void *font = (void *)gTheGameManager.m_fontMgr->m_fonts[0];
    cTextString **ts = m_strings;
    int i = 0;
    do {
        if (*ts != 0)
            (*ts)->SetFont(*(cFont *)font);
        ts++;
        i++;
    } while (i < 4);
}

// cScreenPrint::UpdateObject(float dt)  (OG 0x0045f8a0, 0x2e bytes; PS2 0x00278480) — per-frame: while no debug
// font is loaded ((void *)g_legoFontMgr->m_fonts[0] == 0) blank all 4 lines and report active (1); once a font exists, do nothing (0).
int cScreenPrint::UpdateObject(float dt)
{
    if ((void *)gTheGameManager.m_fontMgr->m_fonts[0] == 0) {
        int i = 0;
        do {
            ClearString(i);
            i++;
        } while (i < 4);
        return 1;
    }
    return 0;
}

extern cOverlayManager gOverlayMgr;   // 0x00655228 -- an OBJECT, not a pointer (`mov ecx,0x655228`)
extern float g_pt69999999_52f6e0;            // 0x0052f6e0  (= 0.7f)   first line's y offset
extern float g_pt04_530388;           // 0x00530388  (= 0.04f)  per-line y step

// cScreenPrint::InitialiseObject()  (OG 0x0045f7a0, 0xcb bytes; PS2 0x00278300, vtable slot 4) -- run the
// cObject base init, then create the four debug text strings into +0x58..+0x64 from a single
// sTextStringProps, stepping the line's y position by 0.04f each time.
//
// SIZE 0xcb RE-DERIVED AND CONFIRMED: `ret` at 0x0045f86a, five `90` bytes, next function
// cScreenPrint::ShutDownObject at the 16-byte-aligned 0x0045f870.
//
// NOT the sInitCObject descriptor vein: `sub esp,0x44` with no String24 constructor and no operator new.
// The frame is one 0x34-byte sTextStringProps plus four loose float slots.
//
// THE STORE-RELOAD "DANCE" IS THE sPoint PAIR ASSIGNMENT documented in include/Overlay.h: assigning a whole
// 8-byte pair from an address-taken temp emits `mov [tmp],imm; mov reg,[tmp]; mov [field],reg` per
// component, while component-wise assignment emits direct stores. Measured per field here:
//   p10 and p18 go through ONE temp (`pt`)  -- the OG reloads ecx/edx from the temp slots for p18;
//   p08 goes through a SECOND temp (`pt2`)  -- its .x is loop-invariant, so the OG hoists it into ebx;
//   f00/f04/f20/f24/f28/f2c/f30 are direct stores.
void cScreenPrint::InitialiseObject()
{
    cObject::InitialiseObject();                    // cObject::InitialiseObject 0x004a2f10

    sTextStringProps props;
    sPoint pt;
    sPoint pt2;
    float  acc;

    // FIELD ORDER MEASURED, NOT ASSUMED. Three orderings were tried (14b):
    //   (a) OG's literal store order (pt2 / pt=0 / p10 / pt=1 / f04 / f20 / f28 / f2c / f30 / p18 / f00 /
    //       f24) -> 54.9% skeleton, CF 66.7%, 48 vs 54 insns;
    //   (b) the int-zero fields FIRST, then the pair temps -> 57.9%, **CF 100.0%**, 53 vs 54;
    //   (c) (a) again with f04 moved -> identical to (a).
    // (b) wins and is what is kept. The reason is the ZERO REGISTER: the OG materialises `xor eax,eax`
    // once at the top and feeds every zero store from it, including the pair temp's. Grouping the integer
    // zeros first is what makes VC6 create that register; with the float zeros first it emits
    // `mov dword ptr [slot],0` immediates and then has to reload them for the pair copy.
    pt2.x = 0.1f;
    props.f00 = 0;
    props.f20 = 0;
    props.f2c = 0;
    props.f30 = 0;
    pt.x = 0.0f;
    pt.y = 0.0f;
    props.p10 = pt;
    pt.x = 1.0f;
    pt.y = 1.0f;
    props.f04 = -1;
    props.f28 = 1.0f;
    props.p18 = pt;
    props.f24 = 0xe;
    acc = 0.0f;

    cTextString **p = m_strings;
    int i = 4;
    do {
        pt2.y = acc + g_pt69999999_52f6e0;
        props.p08 = pt2;
        *p = gOverlayMgr.GetTextString(props, -1);
        acc = acc + g_pt04_530388;
        p++;
        i--;
    } while (i != 0);
}

// PC 0x0045f770, PS2 0x00278280.
cScreenPrint::cScreenPrint(sInitScreenPrint &init) : cObject(9, &init, 0)
{
}

// PC 0x0045f950, PS2 0x002785a0 -- printf into one of the four debug lines.
void cScreenPrint::PrintSpec(int idx, char *format, ...)
{
    char text[0x200];
    va_list args;
    va_start(args, format);
    vsprintf(text, format, args);
    va_end(args);
    if (strlen(text) > sizeof(text))
        Fatal("TempString too small in ScreenPrinter()");
    SetStringText((unsigned char *)text, idx);
}
