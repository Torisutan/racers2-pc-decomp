// Name Entry.cpp — cNameEntry. PS2 twin Name Entry.cpp / cNameEntry. Backend base.

#include "NameEntry.h"
#include "Overlay.h"        // cTextString (the char-grid cells @+0x104) + cOverlay (the special buttons @+0x1cc)
#include "MouseControl.h"   // canonical cMouseControl cursor hit-tests (0x4241a0 / 0x424220)

// cNameEntry::GetMouseActiveChar(int&, int&, const cMouseControl*)  (OG 0x00425480, 0xdd bytes; PS2 0x320ce0)
// Return (via row/col out-refs) the char-grid cell the mouse cursor is over: a 5x10 grid of cTextString* @+0x104
// (only its active cells, flagged by cell+4 != 0), or a special button (row 5) from the 3 cOverlay* @+0x1cc
// (button 0 gated on <8 players, button 2 gated on !=0 players). -1/-1 when the cursor is over nothing.
void cNameEntry::GetMouseActiveChar(int &row, int &col, const cMouseControl *mouse)
{
    row = -1;
    col = -1;
    if (m_player < 8) {
        int r = 0;
        cTextString **rowBase = m_grid[0];
        for (; r < 5; ) {
            int c = 0;
            cTextString **p = rowBase;
            for (; c < 10; ) {
                cTextString *cell = *p;
                if (cell->text[0] != 0 && mouse->IsCursorWithinStringBounds(cell) != 0) {
                    row = r;
                    col = c;
                    break;
                }
                c++;
                p++;
            }
            if (row != -1)
                break;
            r++;
            rowBase += 10;
        }
    }
    if (row != -1)
        return;
    for (int i = 0; i < 3; i++) {
        cOverlay *btn = m_buttons[i];
        if (btn != 0 && (i != 0 || m_player < 8)
                     && (i != 2 || m_player != 0)
                     && mouse->IsCursorWithinOverlayBounds(btn) != 0) {
            row = 5;
            col = i;
            return;
        }
    }
}

extern "C" void *memset(void *, int, unsigned);
#pragma intrinsic(memset)

// cNameEntry::cNameEntry()  (OG 0x004243b0, 0x71 bytes; PS2 0x31f870) — construct the name-entry widget:
// base cMenuItem(-1); init the cursor/selection scalars (+0x1e8/+0x1ec = -1.0f, +0x1f0/+0x1f4/+0x1f8 = -1);
// store the cNameEntry vtable (over the base's); then zero the character grid (50 dwords @+0x104), the
// +0x1cc/+0x1d0/+0x1d4 slots, and the two 8-entry arrays @+0x5c and @+0x7c. PC flattens the PS2's nested
// zero loops into a single 50-count sweep (PC wins for bytes). Body-confirmed == PS2 ctor.
// FLOOR (REIMPLEMENTED, no golden): 78.1% skeleton, 100% control-flow, behaviorally exact (invariant across
// all 5 backends). Two reg-alloc/schedule residuals: (1) the OG hoists the rep-stosd count `mov ecx,50` above
// the -1 scalar stores; MSVC materializes it at the loop. (2) the OG reuses the rep-stosd fill eax=0 for the
// +0x1cc/+0x1d0/+0x1d4 stores then repurposes eax as the loop-2 pointer (forcing edx for the loop-2 fill);
// MSVC colors the +0x1cc stores with a fresh edx. Ctor field-init banked-store floor class (cf. cRenderGroup).
// 2026-12-04: the scalars are MEMBER INITIALIZERS (before the compiler's vptr store -- the OG's late
// position); no hand vptr store now that cMenuItem is polymorphic.
cNameEntry::cNameEntry()
    : cMenuItem(-1), m_1e8(-1.0f), m_1ec(-1.0f), m_1f0(-1), m_1f4(-1), m_1f8(-1)
{

    cTextString **p = m_grid[0];   // MSVC folds this counted zero-fill to rep stosd (eax=0 stays live)
    for (int i = 0x32; i != 0; i--)
        *p++ = 0;

    m_buttons[0] = 0;
    m_buttons[1] = 0;
    m_buttons[2] = 0;

    for (int j = 0; j < 8; j++) {
        m_slots5c[j] = 0;
        m_nameStrings[j] = 0;
    }
}

// The two named highlight colours (PS2 symbols NiceRedColour / NiceBlueColour).
// 0x00561714 is ONE object; the `g_niceRedColour` view is kept as a CAST (a cast-only view adds no symbol).
#include "LeagueTracks.h"   // g_niceRedColour @0x00561714
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
// 0x00561238 is likewise ONE object. This TU spelled it `g_neNiceBlueColour`, which minted a second
// symbol there (link-closure alias collapse, 2026-07-30); it now uses the canonical name that
// src/menu/Menu.cpp declares. Same name AND same type in both TUs == one symbol, so the extern is
// simply repeated rather than promoted to a header (no attested owning header for it yet -- TODO).
extern cBGRA g_niceBlueColour;   // 0x00561238

// The cMENU manager singleton POINTER at 0x005544a8 (NOT the secondary manager -- see Secondaries.h).
// Only its flags word @+0x218 is needed here; bit 0 selects the red highlight over the blue.
struct cNEMenuMgr { char pad_0[0x218]; unsigned int flags; };   // +0x218
// g_menuManager: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// cNameEntry::HighlightUnderString(int)  (OG 0x00424d10, 0x55 bytes; PS2 0x320520) -- recolour the player's
// name text under the char grid: white (0xffffffff) when not highlighted, otherwise NiceRed if the menu
// manager's flag bit 0 is set else NiceBlue. The name strings are an 8-entry cTextString* array @+0x7c
// indexed by the player slot @+0x9c (both confirmed by the ctor's zero-fill above), guarded < 8.
// Body-confirmed 1:1 against the twin, which names the local `cBGRA` and the callee
// cTextString::SetColour(const cBGRA&) 0x004b3df0.
void cNameEntry::HighlightUnderString(int on)
{
    cBGRA col;
    *(int *)&col = -1;
    if (on != 0) {
        // The OG genuinely computes the COMPLEMENT (`not edx; test dl,1`) rather than testing the bit
        // directly -- semantically identical to the twin's `(flags & 1) == 0 -> blue`, but the `not` only
        // appears if the source spells it this way.
        if ((~((cNEMenuMgr *)gTheGameManager.m_menuMgr)->flags & 1) == 0)
            col = g_niceRedColour;
        else
            col = g_niceBlueColour;
    }
    if (m_player < 8)
        m_nameStrings[m_player]->SetColour(col);
}

// cNameEntry::HighlightActiveChars(int)  (OG 0x00424c80, 0x90; PS2 0x320400) -- body-confirmed.
// Tint whatever the cursor is currently over. The colour is picked exactly as in
// HighlightUnderString above (white when not highlighted, else NiceRed/NiceBlue on the menu
// manager's flag bit 0, via the same `not`-then-test idiom). Row 5 is the special-button row: those
// are cOverlays in the +0x1cc array, and column 2 -- the OK button -- takes an ALPHA instead of a
// colour (0xff when active, 0x7f when not). Every other cell is a cTextString in the +0x104 grid,
// indexed row * 0x28 + col * 4.
void cNameEntry::HighlightActiveChars(int active)
{
    cBGRA col;
    *(int *)&col = -1;
    if (active != 0) {
        if ((~((cNEMenuMgr *)gTheGameManager.m_menuMgr)->flags & 1) == 0)
            col = g_niceRedColour;
        else
            col = g_niceBlueColour;
    }
    if (m_cursorRow == 5) {
        cOverlay *ov = m_buttons[m_cursorCol];
        if (m_cursorCol == 2)
            ov->SetAlpha((unsigned char)(active != 0 ? 0xff : 0x7f));
        else
            ov->SetColour(col);
    } else {
        m_grid[m_cursorRow][m_cursorCol]->SetColour(col);
    }
}
