// League Tracks.cpp — cLeagueTracks (front-end league track-select menu item; cMenuItem-family selector,
// twin of cCarSelect). PS2 twin League Tracks.cpp / cLeagueTracks. Backend base (twin of Select Car.cpp).
// See include/LeagueTracks.h for the anchor + layout.

#include "LeagueTracks.h"

// cLeagueTracks::cLeagueTracks()  (OG 0x00416b20, 0x57 bytes; PS2 0x00334ec0) — base cMenuItem(-1), then
// zero/-1 the selector's own fields (+0x48=0, +0x4c=-1, +0xac=0, +0xb8/+0xbc=-1.0f, +0xc0=-1), store this
// class's vtable (@0x52fb44) over the base's, and zero the two 10-entry cTextString* arrays (@+0x5c/+0x84).
// Twin of cCarSelect::cCarSelect — same manual-vtable-store lever (the OG defers the vptr store to after
// the scalar inits; C++ auto-vptr lands early). Body-confirmed vs PS2 0x334ec0.
// REIMPLEMENTED near-match FLOOR (no golden), behaviorally exact. 87% under base (best; pack 82.6%). SOLE
// residual = the OG HOISTS the shared `mov eax,0xbf800000` (-1.0f) constant load to the top (next to the
// zero reg), before the field stores; VC6 emits it just before the two float stores for every source shape
// tried (named local, int-store, float-first order). A 1-load scheduling floor, invariant across backends.
cLeagueTracks::cLeagueTracks() : cMenuItem(-1)
{
    char *b = (char *)this;
    *(int *)(b + 0x48) = 0;
    *(int *)(b + 0x4c) = -1;
    *(int *)(b + 0xac) = 0;
    *(float *)(b + 0xb8) = -1.0f;
    *(float *)(b + 0xbc) = -1.0f;
    *(int *)(b + 0xc0) = -1;
    *(int *)b = (int)&vt_cLeagueTracks;   // manual vtable store (OG's late placement, after scalars)
    int *p = (int *)(b + 0x84);
    int i = 10;
    do {
        p[-10] = 0;   // +0x5c array
        *p = 0;       // +0x84 array
        p = p + 1;
        i = i - 1;
    } while (i != 0);
}

// cLeagueTracks::SetControlsActive(int)  (OG 0x00416fe0, 0x25 bytes; PS2 0x00335540) — set the active flag
// @+0x48; when activating, reset the selection idx @+0x4c, (re)build the track strings, and set the flag
// @+0x58. Body-confirmed vs PS2 0x335540.
void cLeagueTracks::SetControlsActive(int active)
{
    char *b = (char *)this;
    *(int *)(b + 0x48) = active;
    if (active != 0) {
        *(int *)(b + 0x4c) = 0;
        SetTrackStrings();
        *(int *)(b + 0x58) = 1;
    }
}

// cLeagueTracks::GetMouseActiveOption(int&, const cMouseControl*)  (OG 0x00417410, 0x40 bytes; PS2 0x00335af0)
// — return (via `out`) the index of the first track string (@+0x5c array, 10 entries) whose bounds contain
// the mouse cursor, or -1 if none. Body-confirmed vs PS2 0x335af0.
void cLeagueTracks::GetMouseActiveOption(int &out, const cMouseControl *mouse)
{
    // BYTE-MATCH under the `pack` backend (was a documented reg-alloc floor at 39% on base — cracked
    // 2026-07-25 by dropping the `char *b = this` local AND flipping backend base->pack, which reproduces
    // the OG's i=ESI/ptr=EDI assignment + duplicated epilogue). Prior "every source shape" note never tried pack.
    out = -1;
    int i = 0;
    cTextString **p = (cTextString **)((char *)this + 0x5c);
    do {
        if (mouse->IsCursorWithinStringBounds(*p) != 0) {
            out = i;
            return;
        }
        i = i + 1;
        p = p + 1;
    } while (i < 10);
}

// cLeagueTracks::HighlightString(int, int)  (OG 0x00417230, 0xc9 bytes; PS2 0x00335840) — recolour the
// two cTextStrings of row `index` (the name array @+0x5c and the subtitle array @+0x84, both 10 entries)
// and set or clear their highlight bit 0x40 @str+0x228. Selected rows take NiceRedColour and get the bit;
// unselected rows are opaque white if the league is unlocked (index < gpRaceData+0x1a6c) and 200-alpha
// white if it is still locked. Body-confirmed vs PS2 0x335840 (the flag word is PS2 +0x224 / PC +0x228).
void cLeagueTracks::HighlightString(int index, int selected)
{
    char *b = (char *)this;
    cTextString *name = *(cTextString **)(b + 0x5c + index * 4);
    cTextString *sub  = *(cTextString **)(b + 0x84 + index * 4);

    cBGRA colour;
    int highlighted = 0;
    if (selected != 0) {
        highlighted = 1;
        colour = g_niceRedColour;
    } else if (index >= gpRaceData->m_numLeagueRaces) {
        // LOCKED is the fall-through arm: the OG emits `jl` to the white branch, so the comparison
        // must be written `>=` with the dimmed case first. Writing `<` first emits `jge` and diverges.
        cBGRA dim;
        dim.b = 0xff;
        dim.g = 0xff;
        dim.r = 0xff;
        dim.a = 0xc8;
        colour = dim;
    } else {
        *(int *)&colour = -1;               // opaque white as one dword, matching the OG store
    }

    name->SetColour(colour);
    sub->SetColour(colour);

    if (highlighted) {
        *(unsigned int *)((char *)name + 0x228) |= 0x40;
        *(unsigned int *)((char *)sub + 0x228) |= 0x40;
    } else {
        *(unsigned int *)((char *)name + 0x228) &= ~0x40u;
        *(unsigned int *)((char *)sub + 0x228) &= ~0x40u;
    }
}

// 0x0052fb30 = 0.4f and 0x0052fb2c = 0.025f are float GLOBALS, not literals. The OG passes the scale as
// `mov eax,[0x52fb30]; push eax` -- a LOAD then a push -- where a literal compiles to `push 3ECCCCCDh`;
// and it loads the row pitch with `fld [0x52fb2c]` BEFORE its addend. This is the same global-vs-literal
// question 15i left open on 0x005326a0, and the push form is what makes it decidable here.
extern float g_leagueRowScale;   // 0x0052fb30 = 0.4f
extern float g_pt025_52fb2c;   // 0x0052fb2c = 0.025f

// cLeagueTracks::SetTrackStrings()  (OG 0x00417010, 0x200; PS2 SetTrackStrings__13cLeagueTracksFv
// @0x335580) -- fill the ten league-table rows: a track-name string id per row, the lap count formatted
// as two ASCII digits in the second column, both scaled and positioned down a running cursor, and the
// selected row highlighted.
//
// *** SIZE 0x200 CONFIRMED BY A NON-STANDARD MECHANISM: THERE IS NO `90` PADDING RUN. The bare `ret` is
// at 0x0041720f and the switch's 5-ENTRY JUMP TABLE occupies 0x00417210..0x00417223 immediately after it
// (targets 0x417105/0x41710c/0x417113/0x41711a/0x417121). Size = (0x0041720f + 1) - 0x00417010 = 0x200.
// A padding scan would run straight past the end into the table. BARE `ret` = ZERO stack args. ***
//
// *** esp TRAP: `sub esp,0x30` runs at the top but the FOUR PUSHES (ebx/ebp/esi/edi) land ~0x6e bytes
// into the body at 0x0041707e, so the identical text `[esp+0x20]` means orig-0x10 BEFORE them and
// orig-0x20 AFTER. Verified twice: head `[esp+0x14]` == body `[esp+0x24]` == the row count, and head
// `[esp+0x1c]` == body `[esp+0x2c]` == `this`. Every offset below was read with the body split at that
// address. ***
//
// FRAME (0x30, exact): orig-0x30..-0x2d = the 4-byte digit buffer; -0x2c = the selected row; -0x28 = the
// loop index; -0x24/-0x20/-0x18 = the three based-addressing constants; -0x1c = the row count; -0x14 =
// `this`; -0x10/-0xc = p1 and -8/-4 = p2, two sPoints.
//
// The OG reaches the gpRaceData arrays through preloaded (K - this) constants added to a cursor walking
// `this + 0x84 + i*4`. That is VC6 CSE-ing the index against a cursor it already needs for the two string
// arrays -- an addressing artifact, not a source-level variable (14w) -- so the natural indexed form is
// written here.
//
// TRIAGE: every FP chain holds exactly ONE live ST slot; no FXCH, no FLD STn, no argument reduction.
void cLeagueTracks::SetTrackStrings()
{
    char *b = (char *)this;

    int count = gpRaceData->m_numLeagueRaces;

    // ASSIGNED THEN COMPUTED, not one expression: the OG copies the member into the local with an
    // INTEGER mov (the 14r float copy) and only then does `fsubr` FROM THAT SLOT. Collapsing it to a
    // single expression makes VC6 `fsubr [ecx+0x50]` straight off the member instead.
    sPoint p1, p2;
    p1.x = *(float *)(b + 0x50);
    p1.x = p1.x - *(float *)(b + 0xb4) * 0.5f;
    p1.y = *(float *)(b + 0x54);
    p2.x = p1.x;
    p2.x = *(float *)(b + 0xb0) * 0.5f + p1.x;
    p2.y = *(float *)(b + 0x54);

    // Assigned then conditionally overwritten -- the OG stores [this+0x4c] first and only replaces it
    // with -1 when [this+0x48] is zero. A ternary emits the branch the other way round.
    int sel = *(int *)(b + 0x4c);
    if (*(int *)(b + 0x48) == 0)
        sel = -1;

    for (int i = 0; i < 10; i++) {
        cTextString *name = *(cTextString **)(b + 0x5c + i * 4);
        cTextString *sub  = *(cTextString **)(b + 0x84 + i * 4);

        // INVERTED: the OG's `cmp ebx,ecx / jl <process>` jumps TO the process arm, so the "-------"
        // arm is the FALL-THROUGH and must come first in the source (the 14r/15a branch-arm lever).
        if (i >= count) {
            name->SetText((unsigned char *)"-------", 1, 0.0f);
            sub->SetText(-1, 0, 0.0f);
        } else {
            // The arms add one MORE than the per-world bases because the track index is decremented
            // first (`dec eax` precedes the switch).
            int id = gpRaceData->m_leagueTrack[i] - 1;
            switch (gpRaceData->m_leagueKind[i]) {
            case 0:  id += 0x92; break;
            case 1:  id += 0x8d; break;
            case 2:  id += 0x97; break;
            case 3:  id += 0x9c; break;
            case 4:  id += 0xa1; break;
            default: id = -1;    break;
            }
            name->SetText(id, 1, 0.0f);

            int laps = gpRaceData->m_leagueLaps[i];
            char buf[4];
            buf[0] = ' ';
            buf[3] = 0;
            buf[1] = (char)(laps / 10 % 10 + '0');
            buf[2] = (char)(laps % 10 + '0');
            sub->SetText((unsigned char *)buf, 4, 0.0f);
        }

        name->SetScale(g_leagueRowScale);
        sub->SetScale(g_leagueRowScale);
        name->SetPosition(p1, -1);
        p1.y = g_pt025_52fb2c + p1.y;
        sub->SetPosition(p2, -1);
        p2.y = p1.y;
        HighlightString(i, i == sel);
    }
}
