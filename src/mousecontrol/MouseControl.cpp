// MouseControl.cpp — cMouseControl, the PC mouse-cursor input handler. PS2 oracle: Mouse Control.cpp. Backend base.
// See include/MouseControl.h.

#include "MouseControl.h"
#include <string.h>
#include "MathsConstants.h"
#pragma intrinsic(memcpy)

// The input-binding record table (each entry 0x14 bytes); the cursor picks one of two "active/inactive" binding
// rows and copies its 5-dword body into the cursor object.
// 0x00554488 is ONE object; the `((char *)g_overlayTexMgr)` view is kept as a CAST (a cast-only view adds no symbol).
#include "OverlayTextures.h"   // g_overlayTexMgr @0x00554488
// cTextString::GetStringBounds 0x004b3f30 and cOverlay::GetOverlayBounds 0x004b2fd0 -- both already
// byte-DONE rows of src/overlay/Overlay.cpp, and both declared (sPoint &mn, sPoint &mx) const, which is
// exactly the two-out-param shape the two hit tests below push.
#include "Overlay.h"
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// cMouseControl::Initialise()  (PS2 0x003338b0, 8 bytes = bare return). No PC address of its own: ICF
// folds it into the shared `c3` at 0x00479030 (owned by the cMenuItem::ShutDown row), which is where
// cSecondaryManager's init calls it. Defined here so a standalone link resolves the call.
void cMouseControl::Initialise()
{
}

// cMouseControl::SetCursorActive(int)  (OG 0x00424160, 0x33 bytes) — if the mouse is live (m_active), copy the
// overlay-texture record for state `active` (0x10c when active, else 0x10d) into the cursor overlay's texture.
void cMouseControl::SetCursorActive(int active)
{
    if (m_active != 0)
        m_cursor->texture = gTheGameManager.m_overlayTextureMgr->m_tex[active ? 0x10c : 0x10d];
}

// The two cursor hit tests. THE OG BODIES ARE BYTE-FOR-BYTE THE SAME EXCEPT FOR ONE CALL TARGET
// (0x004b3f30 vs 0x004b2fd0) -- same 0x75 extent, same stack frame, same four compares -- so one
// reading settles both. Frame (E = esp on entry): the bounds pair lands at E-0x10 / E-8 and the
// cursor position at E-0x18; the four compares are min.x <= pos.x, max.x >= pos.x, min.y <= pos.y,
// max.y >= pos.y, each falling through to the shared `xor eax,eax` on failure.

// cMouseControl::IsCursorWithinStringBounds(const cTextString *) const  (OG 0x004241a0, 0x75 bytes;
// PS2 IsCursorWithinStringBounds__13cMouseControlCFPC11cTextString, Mouse Control.cpp).
int cMouseControl::IsCursorWithinStringBounds(const cTextString *s) const
{
    sPoint mn, mx, pos;

    s->GetStringBounds(mn, mx);
    GetCursorPosition(pos);
    if (mn.x <= pos.x && mx.x >= pos.x && mn.y <= pos.y && mx.y >= pos.y)
        return 1;
    return 0;
}

// cMouseControl::IsCursorWithinOverlayBounds(const cOverlay *) const  (OG 0x00424220, 0x75 bytes;
// PS2 IsCursorWithinOverlayBounds__13cMouseControlCFPC8cOverlay, Mouse Control.cpp).
int cMouseControl::IsCursorWithinOverlayBounds(const cOverlay *o) const
{
    sPoint mn, mx, pos;

    o->GetOverlayBounds(mn, mx);
    GetCursorPosition(pos);
    if (mn.x <= pos.x && mx.x >= pos.x && mn.y <= pos.y && mx.y >= pos.y)
        return 1;
    return 0;
}

// TU-scope CursorActivePointOffset -- PC 0x005619d0 / 0x005619d4, the pair of floats that
// GetCursorPosition adds to the raw cursor position. ORACLE NAME: docs/reference/LR2.MAP:21585
// `0038C220 00000008 .rodata CursorActivePointOffset (Mouse Control.cpp)` -- 8 bytes, TU-LOCAL.
// THIS IS NOT A POOL CONSTANT AND NOT A COMPILE-TIME CONSTANT. Both dwords live in `.data` PAST the
// raw file end (.data is raw-backed only to 0x00554000): read_data_consts.read() returns None there,
// i.e. the image stores NO value and both dwords are ZERO at load. Their values come from this
// compiland's static initializer, ledger row 0x00423ea0 (0x15, IDENTIFIED, no src), measured from
// retail: `c7 05 d0 19 56 00 00 00 c0 3b` mov [0x005619d0],3bc00000h / `c7 05 d4 19 56 00 ab aa aa 3b`
// mov [0x005619d4],3baaaaabh / `c3` ret. So GetCursorPosition must READ them from memory; baking the
// literals into the body would claim an instruction sequence the OG does not have.
// TWO THINGS ARE UNRESOLVED AND LEFT SO HERE, deliberately, rather than papered over:
//  * There is NO .data address-pinning mechanism anywhere in src/ or include/ (measured: zero hits
//    for `data_seg`, `#pragma section`, or a linker .def/.rsp), so this static is faithful in NAME,
//    SIZE, VALUES and ROLE but NOT in address. A per-function diff is unaffected -- the operand is a
//    6-byte `d9 05 <dir32>` reloc, which the byte layer length-verifies -- but the eventual
//    standalone link for the 0x005619c0/c8/d0/d8 group is the link-spine owner's call, not this TU's.
//  * Whether the OG source spelled the object `const` (which is what would make MSVC 6 emit that
//    separate init function at 0x00423ea0) or a POD with constant initializers is NOT attested.
//    Defining the values here makes row 0x00423ea0 behaviourally redundant; it stays IDENTIFIED
//    either way and must NOT be marked body-ed by this row.
static sPoint CursorActivePointOffset = { 0.005859375f, 0.00520833349f };

// cMouseControl::GetCursorPosition(sPoint &out) const  (OG 0x00424130, 0x2b bytes; PS2 0x00333CA0
// GetCursorPosition__13cMouseControlCFR6sPoint -- LR2.MAP:18540; PC 43 / PS2 64 B. The `C` in the
// mangled name is the `const`, `FR6sPoint` is a non-const sPoint&; `ret 4` at 0x00424158 confirms ONE
// stack dword, then five 0x90 pads up to SetCursorActive @0x00424160.)
// THE OUT-PARAM IS MEMORY-RESIDENT -- the two floats are stored RAW through the reference, then
// read-modify-written IN MEMORY (`fld [off] / fadd [eax] / fstp [eax]`; `out.x`/`out.y` never live in
// a register). That is why this body is deliberately FOUR statements -- two raw copies, then two `+=`.
// Folding either pair into `out.x = raw + off` shortens the body and diverges at 0x00424142.
// STATEMENT ORDER MATTERS TOO: the OG loads the cursor-state pointer at this+0x4 BEFORE the argument
// slot (`mov ecx,[ecx+0x4]` then `mov eax,[esp+0x4]`), and the y term re-reads THROUGH that same
// pointer (`mov ecx,[ecx+0x8]`) without reloading it -- hence one `cur` variable, two reads.
// this+0x4 is m_cursor, the cOverlay Begin 0x00423ec0 creates (2026-12-04; was a cast view); its
// pos (+0x4/+0x8) is what the PC body FP-adds out of and the PS2 twin reads as floats.
void cMouseControl::GetCursorPosition(sPoint &out) const
{
    const cOverlay *cur = m_cursor;

    out.x = cur->pos.x;
    out.y = cur->pos.y;
    out.x += CursorActivePointOffset.x;
    out.y += CursorActivePointOffset.y;
}
