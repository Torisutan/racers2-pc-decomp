// MenuItems.cpp — cMenuItem widget base (PC reconstruction). PS2 oracle: Menu Items.cpp.
// See include/MenuItems.h for layout/anchors. Backend: base.

#include "MenuItems.h"
#include "MouseControl.h"     // cMouseControl hit-tests + SetCursorActive — cYesNo/cMenuItem mouse methods
#include "EdgeControlData.h"  // sEdgeControlData (cMenuItem::UpdateArrows analog/analogEdge masks)

// The secondary-controls manager pointer @0x554470; its mouse-control helper lives at +0x7c.
// 0x00554470 is ONE object; the `((char *)g_secondaryManager)` view is kept as a CAST (a cast-only view adds no symbol).
#include "Secondaries.h"   // g_secondaryManager @0x00554470
#include "String24.h"      // 24-byte name buffer + ctor 0x004a2170 -- the sprintf scratch in
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
                           // cStringSelect::Helper_41bbc0 (`sub esp,0x18` IS one String24)

// The CRT sprintf, declared-only (its call is a masked reloc) -- the src/gamecontrol/GameControl.cpp
// precedent. OG 0x00519f9f.
extern "C" int sprintf(char *buf, const char *fmt, ...);

// fabs as an INTRINSIC (the single x87 fabs opcode, not a CRT call) -- cSlider::FindNearestNotchValue
// wants `d9 e1` inline on the value already in ST(0).
extern "C" double fabs(double);
#pragma intrinsic(fabs)
// sin/cos as intrinsics -- cDial::SetDotPosition wants the inline `fsin` / `fcos` opcodes.
extern "C" double sin(double);
extern "C" double cos(double);
#pragma intrinsic(sin, cos)

// Globals cYesNo::Begin needs that this TU does not already reach. The TU-local `extern cBGRA` spelling is
// the established precedent (src/menu/Menu.cpp:124-125, src/nameentry/NameEntry.cpp:90-96) -- 0x00561714 and
// 0x00561238 are ONE object each, named in the PS2 map as NiceRedColour / NiceBlueColour.
// g_menuManager: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
extern cBGRA g_niceRedColour;    // 0x00561714
extern cBGRA g_niceBlueColour;   // 0x00561238

// cMenuItem::cMenuItem(int)  (OG 0x004196f0, 0x27 bytes) — zero the item's fields, store the id @+0x10,
// install the vtable @0 (mid-body, after the +0x24 clear, before +0x4/+0x8). Base class -> single vtable.
// The OG store order IS the C++ construction order: MEMBER INITIALIZERS (+0xc..+0x24, declaration order)
// run before the compiler's vptr store, BODY statements (+0x4/+0x8) after it. No hand vptr store.
cMenuItem::cMenuItem(int a)
    : enabled(0), selection(a), f14(0), f1c(0), f20(0), f24(0)
{
    arrows[0] = 0;
    arrows[1] = 0;
}

// cMenuItem::Begin()  (OG 0x00419740, 0x13 bytes) — arm the item: enabled flag @+0xc, clear the
// three transient fields.
void cMenuItem::Begin()
{
    enabled = 1;
    f1c = 0;
    f20 = 0;
    f24 = 0;
}

// cMenuItem::End()  (OG 0x00419760, 0x16 bytes) — retire the item: selection @+0x10 = -1, clear
// enabled + the three transient fields.
void cMenuItem::End()
{
    selection = -1;
    enabled = 0;
    f1c = 0;
    f20 = 0;
    f24 = 0;
}

// cMenuItem::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x00419a00, 0x2c bytes) — forward the
// clip rectangle to the item's two overlays (@+0x4, +0x8), skipping null slots.
void cMenuItem::SetClipWindow(const sPoint &a, const sPoint &b)
{
    cOverlay **p = arrows;
    int i = 0;
    do {
        if (*p != 0)
            (*p)->SetClipWindow(a, b);
        i++;
        p++;
    } while (i < 2);
}

// cMenuItem::UpdateArrows(const sEdgeControlData&, int)  (OG 0x00419940, 0xb8 bytes; PS2 0x2a7e20) — process
// the item's two arrow overlays (@+0x4/+0x8) for one control frame: no-op (0) unless both arrows exist; if the
// analog edge (flag ? analogEdge : analog) is pressed return its direction (-1/+1); otherwise, if the cursor is
// over an arrow and the mouse claims the click, return that arrow's direction. Body-confirmed == PS2.
// REIMPLEMENTED reg-pressure/structure FLOOR (~50-53% base/pack, behaviorally exact, no golden): the OG is
// register-starved (uses EBP=0 as BOTH `found` and the null-check constant, spills `result` to a stack slot,
// keeps the arrow base in EDI across both loops, returns `(edge&1)?-1:1` branchless via neg/sbb). VC6 colors
// the registers differently + keeps `result` live in a reg for every source shape tried.
int cMenuItem::UpdateArrows(const sEdgeControlData &ec, int flag)
{
    int found = 0;
    cOverlay **arrows = this->arrows;
    int i = 0;
    cOverlay **p = arrows;
    do {
        if (*p == 0)
            return 0;
        i++;
        p++;
    } while (i < 2);

    int result = 0;
    unsigned edge = (flag == 0) ? ec.analog : ec.analogEdge;
    if ((edge & 3) != 0)
        return (edge & 1) ? -1 : 1;

    cMouseControl *mouse = gTheGameManager.m_secondaryMgr->m_mouse;
    if (mouse != 0 && mouse->m_active != 0) {
        int idx = -1;
        p = arrows;
        do {
            if (mouse->IsCursorWithinOverlayBounds(*p) != 0)
                found = idx;
            idx += 2;
            p++;
        } while (idx < 3);
        if (found != 0) {
            mouse->SetCursorActive(1);
            unsigned claim = (flag == 0) ? mouse->m_buttons : mouse->m_buttonsPressed;
            if (claim & 1)
                result = found;
        }
    }
    return result;
}

// cMenuItem::Initialise(cFont*) (OG 0x00416b80; PS2 0x296d30) and cMenuItem::ShutDown() (OG 0x00479030; PS2
// 0x296de0) are defined INLINE in include/MenuItems.h (2026-12-04): LR2.MAP places both, and Update, in
// Menu.cpp rather than Menu Items.cpp, i.e. out-of-line copies of header inlines. This TU still emits them
// (the cMenuItem vtable is instantiated here), so the rows keep their labels.

// cMenuItem::RemoveArrowOverlays()  (OG 0x00419910, 0x24 bytes) — free the item's two arrow overlays
// (@+0x8, @+0x4 walked backward), nulling each slot. Keystone called by every subclass End(). Kept
// out-of-line (auto_inline off) so the already-blessed End goldens still emit a CALL here, not an inline.
#pragma auto_inline(off)
void cMenuItem::RemoveArrowOverlays()
{
    cOverlay **p = &arrows[1];
    int i = 2;
    do {
        if (*p != 0) {
            (*p)->Free();
            *p = 0;
        }
        p--;
        i--;
    } while (i != 0);
}
#pragma auto_inline(on)

// cSlider::cSlider()  (OG 0x0041a2f0, 0x4b bytes) — FUNCTIONAL FLOOR (not byte-matched/recorded): OG zeros the
// fields using TWO zero registers (xor eax; xor ecx; mix of eax/ecx stores) — a register-allocation choice
// the clean single-zero source won't reproduce. Body below is behaviorally exact. (base cMenuItem(-1) +
// vtable 0x530240 mid-body.)
// NAME PROOF (measured from the retail image 2026-10-16; this ctor was misnamed cDial::cDial() until
// then): vtable VA 0x00530240 is stored EXACTLY ONCE in .text, at 0x0041a318 inside this ctor, and this
// ctor has EXACTLY ONE caller, 0x0041c8bc, whose allocation is `push 0x88; call operator new 0x004a4190`
// at 0x0041c8aa -- so the class is cSlider (size 0x88). The real cDial is ctor 0x00419c80 / vtable
// 0x00530220 / size 0x70 (its single allocation pushes 0x70) and is still unimplemented. This is a NAME
// fix only: every offset below was already correct for cSlider, and none of them moved.
cSlider::cSlider()
    : cMenuItem(-1), f48(0), f4c(0), f50(0), f54(0), f58(0), f5c(0), f64(0), f68(0)
{
    texts[0] = 0; texts[1] = 0; texts[2] = 0; overlay[0] = 0;
    overlay[1] = 0; overlay[2] = 0; overlay[3] = 0;
}

// cYesNo::cYesNo()  (OG 0x0041b080, 0x37 bytes) — 94.4%, 18 vs 18, CF 100%. **THE OLD FLOOR NOTE NAMED THE
// WRONG INSTRUCTION (tick 20y).** It said: "off by ONE insn: OG materialises -1.0f (0xbf800000) into EAX and
// stores +0x60/+0x64 from it (reg reuse); our build emits an immediate store — an MSVC constant-in-register
// heuristic that source can't force." Measured, the +0x60/+0x64 pair ALIGNS FINE (the `int nf` local already
// produces the register form). The ONLY divergence is the POSITION of `mov [esi+0x68],-1`: the OG puts that
// immediate store between the -1.0f pair and the vptr store, and VC6 puts ours elsewhere. Same displaced-
// immediate mechanism as cWeaponShockwave 0x00489ae0 (20v) and cFoyerManager 0x0043a2f0 (20x), third sighting.
// **20y EXPERIMENT: moving `f68 = -1;` ahead of the two nf stores was INERT -- 94.4% and the identical
// diff both ways** (in 20v the same kind of reorder made the score WORSE, so the behaviour is not even
// consistently source-sensitive). Reverted to OG source order. The init-list lever cannot apply here: cYesNo
// has NO declared members, only `F(offset)` raw casts. (base cMenuItem(-1) + vtable 0x53025c mid-body.)
cYesNo::cYesNo()
    : cMenuItem(-1), m_activeOption(-1)
{
    float nf = -1.0f;            // materialised once and stored twice (as OG)
    m_cursor.x = nf;
    m_cursor.y = nf;
    texts[0] = 0; texts[1] = 0; texts[2] = 0; texts[3] = 0; texts[4] = 0;
}

// cYesNo::~cYesNo()  (OG 0x0041b0c0, 0xb bytes; PS2 __dt__6cYesNoFv 0x002a9a60, out-of-line in Menu Items.cpp)
// -- empty body: the compiler restores vtable 0x0053025c and chains the non-virtual ~cMenuItem 0x00419730.
cYesNo::~cYesNo()
{
}

// cSlider::End()  (OG 0x0041a760, 0x56 bytes) — retire the slider: drop the base arrow overlays, free
// its 3 text strings (from @+0x74 backward) and 4 overlays (from @+0x84 backward), then the base.
void cSlider::End()
{
    cMenuItem::RemoveArrowOverlays();
    cTextString **t = &texts[2];
    int i = 3;
    do {
        if (*t != 0) {
            (*t)->Free();
            *t = 0;
        }
        t--;
        i--;
    } while (i != 0);
    cOverlay **o = &overlay[3];
    int j = 4;
    do {
        if (*o != 0) {
            (*o)->Free();
            *o = 0;
        }
        o--;
        j--;
    } while (j != 0);
    cMenuItem::End();
}

// cSlider::FindMenuItemBounds()  (OG 0x0041aab0, 0xaa bytes) -- extend the item's bounding box to cover
// all seven of the slider's sub-objects. Base-call-then-extend, the family template.
//
// SIZE 0xaa: 6 bytes of leading `90` padding, bare `ret` (no args) at 0x0041ab59, 6 trailing.
// Calls resolved from the OG: 0x00419a30 = cMenuItem::FindMenuItemBounds, 0x004b3f30 =
// cTextString::GetStringBounds, 0x004b2fd0 = cOverlay::GetOverlayBounds.
//
// ONE loop over SEVEN slots from +0x6c stepping 4 -- the 3 text strings then the 4 overlays, exactly the
// layout MenuItems.h records for cSlider. The index is compared against 3 to pick which bounds call to
// make, and empty text strings (word at +4 == 0) are SKIPPED rather than measured. Only the pointer and
// the index are live across the body, which is why the OG needs just ebx/esi/edi.
void cSlider::FindMenuItemBounds()
{
    cMenuItem::FindMenuItemBounds();
    sPoint mn, mx;
    // INDEX INITIALISED FIRST: the OG emits `xor edi,edi` before `lea ebx,[esi+0x6c]`, so the counter
    // must be declared ahead of the walking pointer.
    int i = 0;
    void **slot = subObjects;   // texts[3] then overlay[4], walked as one 7-slot run
    for (; i < 7; i++, slot++) {
        if (i < 3) {
            cTextString *t = (cTextString *)*slot;
            if (t->text[0] == 0)
                continue;
            t->GetStringBounds(mn, mx);
        } else {
            ((cOverlay *)*slot)->GetOverlayBounds(mn, mx);
        }
        if (mn.x < boundsMin.x)
            boundsMin.x = mn.x;
        if (mn.y < boundsMin.y)
            boundsMin.y = mn.y;
        if (mx.x > boundsMax.x)
            boundsMax.x = mx.x;
        if (mx.y > boundsMax.y)
            boundsMax.y = mx.y;
    }
}

// cSlider::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x0041aa50, 0x5a bytes) — clip the base
// item, then the slider's 3 text strings (@+0x6c) and 4 overlays (@+0x78).
void cSlider::SetClipWindow(const sPoint &a, const sPoint &b)
{
    cMenuItem::SetClipWindow(a, b);
    cTextString **t = texts;
    int i = 3;
    do {
        if (*t != 0)
            (*t)->SetClipWindow(a, b);
        t++;
        i--;
    } while (i != 0);
    cOverlay **o = overlay;
    int j = 4;
    do {
        if (*o != 0)
            (*o)->SetClipWindow(a, b);
        o++;
        j--;
    } while (j != 0);
}

// cYesNo::Begin(int,const sPoint&,int,int,int,int,int,float,int,int)  (OG 0x0041b0d0, 0x440 bytes;
// PS2 Begin__6cYesNoFiRC6sPointiiiiifii @0x2a9ae0, PS2 size 0x58C). PS2 is the NAMES/LAYOUT oracle only:
// the PC body is 0x14C smaller and NO body-identity claim between the two builds is made.
//
// SHAPE: base Begin; stash +0x10 = a1 and +0x14 = a10 and +0x48 = a3; build ONE 52-byte sTextStringProps
// (layer = a9 ? 11 : 9) and make FIVE text strings from it -- @+0x4c "yes", +0x50 the "/" separator, +0x54
// "no", +0x58/+0x5c the two option labels; clamp each option label to maxWidth and re-SetText it; the two
// localisation ids a5/a4 default to 2/3 when they arrive as -1; colour the yes/no pair from
// g_niceRedColour / g_niceBlueColour (bit 0 of g_menuManager+0x218 SET -> red; the writers of +0x218 are
// cGameManager::LoadFoyer and cGameManager::LoadTrack) and swap the two cTextString+0x228 styleFlags
// (0x40 = wobble) between them by the same a3 test; centre the yes "/" no run on `pos`, drop the two
// option labels 0.05f each, then lay the arrows around the measured pair.
//
// THREE CODEGEN FACTS THE OG SHOWS (measured, do not "clean up"):
//   * MSVC REUSES DEAD ARGUMENT SLOTS as scratch -- a1's slot becomes the 5x GetTextString counter
//     (0x0041b16a), a3's becomes the 3x position-loop counter (0x0041b3fe) and then the right-hand bound
//     (0x0041b484), a8's becomes the white cBGRA, then the summed width (0x0041b377), then the width-array
//     walk pointer (0x0041b3f7), then the left-hand bound (0x0041b471). A reconstruction that declares
//     fresh locals for each of these gets the displacements wrong.
//   * the clamp is FCOM/FNSTSW AX/TEST AH,0x41 + JNZ: the scale-down runs ONLY for width > maxWidth --
//     EQUAL falls through.
//   * an option label that WAS rescaled gets SetText a SECOND time (0x0041b1e7 / 0x0041b244).
void cYesNo::Begin(int id, const sPoint &pos, int t3, int t4, int t5, int t6, int t7,
                   float maxWidth, int layerSelect, int t10)
{
    cMenuItem::Begin();
    cTextString **strs = &texts[0];

    selection = id;
    int layer = 9 + ((layerSelect != 0) ? 2 : 0);
    f14 = t10;
    m_value = t3;

    sPoint scaleVec = {0.0f, 0.0f};   // declared FIRST: the OG zeroes this temp before any props field
    sTextStringProps props;
    props.f20 = 0;
    props.f2c = 0;
    props.f30 = 0;
    props.p10.x = 0.0f;
    props.p10.y = 0.0f;
    scaleVec.x = 1.0f;
    scaleVec.y = 1.0f;
    props.f04 = -1;
    props.f28 = 1.0f;
    props.p18 = scaleVec;
    props.f00 = (int)font;
    props.f24 = layer;

    cTextString **slot = strs;
    int n = 5;
    do {
        *slot = gOverlayMgr.GetTextString(props, -1);
        slot++;
        n--;
    } while (n != 0);

    texts[3]->SetScale(1.0f);
    texts[3]->SetText(t6, 8, 0.0f);
    // The width is HOISTED into a local on purpose: only then does MSVC keep it on the FPU stack, which is
    // what makes the compare FCOM (not FCOMP) and the divide FDIV ST0,ST1 with a later `fstp st(0)`.
    float w58 = texts[3]->cachedWidth;
    if (w58 > maxWidth) {
        texts[3]->SetScale(maxWidth / w58);
        texts[3]->SetText(t6, 8, 0.0f);
    }
    texts[4]->SetScale(1.0f);
    texts[4]->SetText(t7, 8, 0.0f);
    float w5c = texts[4]->cachedWidth;
    if (w5c > maxWidth) {
        texts[4]->SetScale(maxWidth / w5c);
        texts[4]->SetText(t7, 8, 0.0f);
    }

    strs[0]->SetText((t5 == -1) ? 2 : t5, 0, 0.0f);
    texts[1]->SetText((unsigned char *)"/", 0, 0.0f);
    texts[2]->SetText((t4 == -1) ? 3 : t4, 0, 0.0f);

    // The OG genuinely computes the COMPLEMENT (`not ecx; test cl,1`) -- see the same spelling at
    // src/nameentry/NameEntry.cpp HighlightUnderString. Bit 0 SET selects RED.
    cBGRA col;
    if ((~*(unsigned int *)(((char *)gTheGameManager.m_menuMgr) + 0x218) & 1) == 0)
        col = g_niceRedColour;
    else
        col = g_niceBlueColour;

    if (t3 != 0) {
        cBGRA white;
        strs[0]->SetColour(col);
        *(int *)&white = -1;
        texts[2]->SetColour(white);
        strs[0]->styleFlags = 0x40;
        texts[2]->styleFlags = 0;
    } else {
        cBGRA white;
        *(int *)&white = -1;
        strs[0]->SetColour(white);
        texts[2]->SetColour(col);
        texts[2]->styleFlags = 0x40;
        strs[0]->styleFlags = 0;
    }

    float widths[3];
    float total = 0.0f;
    cTextString **q = strs;
    float *w = widths;
    int m = 3;
    do {
        float wid = (*q)->cachedWidth;
        *w = wid;
        total += wid;
        q++;
        w++;
        m--;
    } while (m != 0);

    sPoint p;
    p.x = pos.x;
    p.y = pos.y;
    if (t6 != -1) {
        texts[3]->SetPosition(p, 9);
        p.y = p.y + 0.05f;
    }
    if (t7 != -1) {
        texts[4]->SetPosition(p, 9);
        p.y = p.y + 0.05f;
    }
    p.x = p.x - total * 0.5f;
    cTextString **r = strs;
    float *w2 = widths;
    int k = 3;
    do {
        (*r)->SetPosition(p, -1);
        p.x = p.x + *w2;
        r++;
        w2++;
        k--;
    } while (k != 0);

    // DECLARED IN THIS ORDER -- the OG's slots come out mn @esp+0x28, arrow @esp+0x30, mx @esp+0x38.
    sPoint mn, arrow, mx;
    strs[0]->GetStringBounds(mn, mx);
    float left = mn.x;
    texts[2]->GetStringBounds(mn, mx);
    float right = mx.x;
    // the height term is evaluated FIRST and kept live (OG: fmul, fadd mn.y, ... fstp x, fstp y).
    float h = strs[0]->GetStringHeight() * 0.5f + mn.y;
    arrow.x = (left + right) * 0.5f;
    arrow.y = h;
    // halfWidth is `arrow.x - left`, NOT a recomputed (right-left)*0.5f: the OG reuses the stored
    // arrow.x (fld [esp+0x3c]; fsub [esp+0x94]; fstp [esp]) and emits NO second `fmul [0.5]`.
    SetUpArrowOverlays(arrow, arrow.x - left, layer, 1.0f);

    cMouseControl *mouse = gTheGameManager.m_secondaryMgr->m_mouse;
    if (mouse != 0 && mouse->m_active != 0) {
        mouse->GetCursorPosition(m_cursor);
        GetMouseActiveOption(m_activeOption, mouse);
    }
    ((cMenuItemV *)this)->v0();
}

// cYesNo::End()  (OG 0x0041b510, 0x34 bytes) — drop base arrow overlays, free the 5 text strings
// (@+0x5c backward), then the base.
void cYesNo::End()
{
    cMenuItem::RemoveArrowOverlays();
    cTextString **t = &texts[4];
    int i = 5;
    do {
        if (*t != 0) {
            (*t)->Free();
            *t = 0;
        }
        t--;
        i--;
    } while (i != 0);
    cMenuItem::End();
}

// cYesNo::GetMouseActiveOption(int&, const cMouseControl*)  (OG 0x0041b6f0, 0x49 bytes; PS2 0x2aa3a0) —
// report (via out) which button the mouse cursor overlaps: the "yes" string (@+0x4c) -> 1, the "no" string
// (@+0x54) -> 0, or -1 when neither. Body-confirmed == PS2.
void cYesNo::GetMouseActiveOption(int &out, const cMouseControl *mouse)
{
    out = -1;
    if (mouse->IsCursorWithinStringBounds(texts[0]) != 0) {
        out = 1;
        return;
    }
    if (mouse->IsCursorWithinStringBounds(texts[2]) != 0) {
        out = 0;
    }
}

// cYesNo::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x0041b740, 0x37 bytes) — clip the base
// item, then the 5 text strings (@+0x4c).
void cYesNo::SetClipWindow(const sPoint &a, const sPoint &b)
{
    cMenuItem::SetClipWindow(a, b);
    cTextString **t = &texts[0];
    int i = 5;
    do {
        if (*t != 0)
            (*t)->SetClipWindow(a, b);
        t++;
        i--;
    } while (i != 0);
}

// cOnOff::End()  (OG 0x0041ae40, 0x24 bytes) — drop base arrows, free the single text string (@+0x4c),
// then the base.
void cOnOff::End()
{
    cMenuItem::RemoveArrowOverlays();
    cTextString *&t = m_text;
    if (t != 0) {
        t->Free();
        t = 0;
    }
    cMenuItem::End();
}

// cOnOff::FindMaxOnOffStringBounds(sPoint &mn, sPoint &mx)  (OG 0x0041aee0, 0xed bytes)
//   Measure BOTH captions of the on/off widget and return the union of their bounds. The widget owns a
//   single text string (+0x4c), so it is re-pointed at each caption in turn, measured, and finally put
//   back to whichever caption the current state (+0x48) selects.
//
// SIZE 0xed: `ret 8` (two args) ending at 0x0041afcc with 3 trailing pad bytes.
// Calls resolved from the OG: 0x004b3b10 = cTextString::SetText(int, int, float) -- the ID overload,
// called twice -- and 0x004b3f30 = cTextString::GetStringBounds.
//
// The accumulator starts INVERTED (mn = 1,1 / mx = 0,0) so the first caption always replaces it. Those
// four constants go through stack temps in the OG, which is simply how VC6 assigns a float literal
// through a reference parameter -- it is not a separate local.
// PURE COMPARISON: every float op is fcomp/fnstsw/`test ah`, with `<` on the min pair and `>` on the
// max pair. No fadd/fmul anywhere, which is why this one is tractable while its FindMenuItemBounds
// siblings are not.
void cOnOff::FindMaxOnOffStringBounds(sPoint &mn, sPoint &mx)
{
    // The four seed constants are written through a FUNCTION-SCOPE sPoint temp, not stored as
    // immediates: the OG does `mov [esp+0x18],1.0f; mov eax,[esp+0x18]; mov [edi],eax`. The giveaway is
    // that those temp slots are the very ones GetStringBounds later writes its second out-param into --
    // MSVC reuses the same local, so `b` must be declared at function scope and seeded here.
    sPoint a, b;
    b.x = 1.0f;
    b.y = 1.0f;
    mn = b;
    b.x = 0.0f;
    b.y = 0.0f;
    mx = b;
    for (int i = 0; i < 2; i++) {
        // `test ebx,ebx; sete cl` -- the caption id is (i == 0), so caption 1 is measured first.
        m_text->SetText(i == 0, 1, 0.0f);
        m_text->GetStringBounds(a, b);
        if (a.x < mn.x) mn.x = a.x;
        if (a.y < mn.y) mn.y = a.y;
        if (b.x > mx.x) mx.x = b.x;
        if (b.y > mx.y) mx.y = b.y;
    }
    m_text->SetText(m_state == 0, 1, 0.0f);
}

// cOnOff::FindMenuItemBounds()  (OG 0x0041b000, 0x75 bytes) -- extend the item's bounding box so it
// covers the widest of the on/off strings. Base-call-then-extend, the same shape cOnOff::End and
// cOnOff::SetClipWindow already use.
//
// SIZE 0x75, not the 136-byte gap: 8 bytes of leading `90` padding, and 11 after the `c3` at 0x0041b074.
// Both callees were resolved from the OG and then pinned by ARITY against the oracle: 0x00419a30 takes
// no args and is the only 0-arg unrowed cMenuItem method, and 0x0041aee0 takes the two lea'd 8-byte
// locals and is the only 2-arg unrowed cOnOff method.
//
// Four float compares in the `fcomp` / `fnstsw ax` / `test ah,1` idiom against +0x28..+0x34. The first
// two branch `jz` (store when the local is SMALLER -- the min corner) and the last two `jnz` (store when
// it is not smaller -- the max corner), which is why the comparison flips direction halfway.
void cOnOff::FindMenuItemBounds()
{
    cMenuItem::FindMenuItemBounds();
    sPoint mn, mx;
    FindMaxOnOffStringBounds(mn, mx);
    if (mn.x < boundsMin.x)
        boundsMin.x = mn.x;
    if (mn.y < boundsMin.y)
        boundsMin.y = mn.y;
    if (mx.x > boundsMax.x)
        boundsMax.x = mx.x;
    if (mx.y > boundsMax.y)
        boundsMax.y = mx.y;
}

// cOnOff::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x0041afd0, 0x28 bytes) — clip base + the
// single text string (@+0x4c).
void cOnOff::SetClipWindow(const sPoint &a, const sPoint &b)
{
    cMenuItem::SetClipWindow(a, b);
    cTextString *t = m_text;
    if (t != 0)
        t->SetClipWindow(a, b);
}

// cOnOff::Update(int &result, const sEdgeControlData &ec)  (OG 0x0041ae70, 0x64 bytes; PS2 0x002a9680)
//   Flip the on/off state on an arrow press: with f14 set any press toggles, otherwise left (-1) selects
//   state 1 and right selects state 0. When the state actually changed, re-caption and report 3.
//   PC reads the selector at +0x14 (PS2 +0x10: the PS2 cMenuItem layout sits 4 bytes lower).
int cOnOff::Update(int &result, const sEdgeControlData &ec)
{
    result = -1;
    int delta = UpdateArrows(ec, 1);
    if (delta == 0)
        return 0;
    int old = m_state;
    // Assign m_state in each arm and re-read it (PS2 shape): a separate local/the delta variable puts the
    // first arm's setne in eax instead of the OG's edx.
    if (f14 != 0)
        m_state = (old != 1);
    else
        m_state = (delta == -1);
    if (m_state != old) {
        m_text->SetText(m_state == 0, 1, 0.0f);
        result = 3;
    }
    return 0;
}

// ---- cDial (ctor 0x00419c80 / vtable 0x00530220 / size 0x70) -------------------------------------
// The dial's sweep, +pi/4 .. -pi/4. Two .rdata floats in the OG (0x005301e8 / 0x005301ec) that are
// loaded and SUBTRACTED at run time (`fld end; fsub start`), i.e. named consts VC6 did not fold.
// Names are role-descriptive; the PS2 build folded them into the literal -1.5708 / 0.7854.
static const float kDialAngleStart = 0.7854f;    // 0x005301e8 (bits 0x3f490ff9 -- NOT pi/4 0x3f490fdb)
static const float kDialAngleEnd   = -0.7854f;   // 0x005301ec (bits 0xbf490ff9)

// LR2.MAP: "DialOverlayPositions (object,local) found in Menu Items.cpp", 0x20 bytes = 4 sPoints. On PC it
// is dynamically initialised (8 dword stores to 0x005611e8..0x00561204, ahead of the 0x00561218 and
// 0x005611e0 initialisers -- the PS2 Positions/Sizes/StringPosition order). SetDotPosition reads [1].y as
// the dot's orbit radius (PS2 DialOverlayPositions+12). TODO: define it here with its initialiser.
extern sPoint DialOverlayPositions[4];

// cDial::cDial()  (OG 0x00419c80, 0x2b bytes; PS2 __ct__5cDialFv 0x002a80f0) -- base cMenuItem(-1), then zero
// the value, step and caption and the four overlays. Shape from the PS2 twin: three plain stores, then an
// INDEX-counted loop over m_overlay (body statements: on PC they follow the compiler's vtable store
// 0x00530220, which is where the OG has them; MSVC unrolls the 4-trip loop into four stores).
cDial::cDial() : cMenuItem(-1)
{
    m_value = 0;
    m_step = 0;
    m_text = 0;
    for (int i = 0; i < 4; i++)
        m_overlay[i] = 0;
}

// cDial::End()  (OG 0x00419fa0, 0x47 bytes; PS2 0x002a8560) -- drop the base arrows, free the caption and
// the four overlays, then the base.
void cDial::End()
{
    cMenuItem::RemoveArrowOverlays();
    if (m_text != 0) {
        m_text->Free();
        m_text = 0;
    }
    cOverlay **o = m_overlay;
    int i = 4;
    do {
        if (*o != 0) {
            (*o)->Free();
            *o = 0;
        }
        o++;
        i--;
    } while (i != 0);
    cMenuItem::End();
}

// cDial::SetDotPosition()  (OG 0x0041a0c0, 0x57 bytes; PS2 0x002a8760) -- angle = lerp(start,end,value);
// the dot (overlay[1]) goes to centre + R*(0.75*sin, cos), R = DialOverlayPositions[1].y.
void cDial::SetDotPosition()
{
    float a = (kDialAngleEnd - kDialAngleStart) * m_value + kDialAngleStart;
    sPoint p;
    // Offset first, centre added after (PS2 order): the OG stores the bare x offset, computes the cos
    // term, then reloads x to add the centre.
    p.x = (float)sin(a) * DialOverlayPositions[1].y * 0.75f;
    p.y = (float)cos(a) * DialOverlayPositions[1].y;
    p.x += m_centre.x;
    p.y += m_centre.y;
    m_overlay[1]->SetPosition(p);
}

// cDial::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x0041a120, 0x45 bytes; PS2 0x002a8820) -- clip
// the base, the caption and the four overlays.
void cDial::SetClipWindow(const sPoint &a, const sPoint &b)
{
    cMenuItem::SetClipWindow(a, b);
    if (m_text != 0)
        m_text->SetClipWindow(a, b);
    cOverlay **o = m_overlay;
    int i = 4;
    do {
        if (*o != 0)
            (*o)->SetClipWindow(a, b);
        o++;
        i--;
    } while (i != 0);
}

// cNumberSelect::End()  (OG 0x0041ba00, 0x24 bytes) — free the single text string (@+0x58).
void cNumberSelect::End()
{
    cMenuItem::RemoveArrowOverlays();
    cTextString *&t = m_text;
    if (t != 0) {
        t->Free();
        t = 0;
    }
    cMenuItem::End();
}

// cNumberSelect::Update(int &result, const sEdgeControlData &ec)  (OG 0x0041ba30, 0x7f bytes)
//   Step the selected number by the arrow input, wrapping or clamping at the bounds, and refresh the
//   displayed text only when the value actually changed.
//
// SIZE 0x7f, not the 140-byte gap: 12 bytes of `90` padding precede it and one follows the `c2 08 00`.
// cNumberSelect::Helper_41b840()  (OG 0x0041b840, 0x53 bytes) -- render the current value at +0x50 as a
// NUL-terminated decimal string into the small char buffer at +0x54, for Update to hand to SetText.
//
// SIZE 0x53 TWO-SIDED: 0x0041b840 .. 0x0041b893, two `ret` exits (0x0041b863 and 0x0041b892), then `90`
// padding. BARE `ret` with ecx live = NULLARY __thiscall, matching the header's declaration.
//
// **THE ORACLE DOES NAME THIS, CONTRARY TO THE NOTE BELOW AND IN include/MenuItems.h: LR2.MAP carries
// `ConvertValueToText__13cNumberSelectFv` -> `cNumberSelect::ConvertValueToText()`, Menu Items.cpp, in
// the ADDRESS-LESS symbol block (the PS2 INLINED it; the PC outlines it -- the same relationship
// cStringSelect::Begin has with its own helper).** The definition is left under the existing
// address-based name ONLY so that this tick touches no header and no call site; **the rename to
// ConvertValueToText is batched, and `ps2_name` on the row already records the attested name.**
//
// **+0x54 IS THE TEXT BUFFER, AND THAT IS CORROBORATED FROM THE OTHER SIDE**: the already-written
// cNumberSelect::Update calls this and then passes `(unsigned char *)m_buf` straight to
// cTextString::SetText. The buffer runs +0x54..+0x57, immediately before the cTextString at +0x58.
//
// The OG computes `v % 10` ONCE, above the `cmp`, and both arms consume it -- a plain common
// subexpression, so it is written in both arms and left for /O2 to hoist. The two arms differ in WHERE
// the ones digit lands: one-digit values write it at buf[0], two-digit values write it at buf[1] and
// then the tens digit at buf[0]. Store order in the high arm is buf[1], buf[2], buf[0] -- source order,
// copied as-is. **NO THREE-DIGIT PATH EXISTS: the value is assumed to be < 100.**
void cNumberSelect::Helper_41b840()
{
    int   v    = m_value;
    char *buf  = m_buf;
    int   ones = v % 10;

    if (v < 10) {
        buf[0] = (char)(ones + '0');
        buf[1] = '\0';
    } else {
        buf[1] = (char)(ones + '0');
        buf[2] = '\0';
        buf[0] = (char)(v / 10 % 10 + '0');
    }
}

// Both early exits (the `jz` after UpdateArrows and the unchanged-value `jz`) converge on the SAME
// `pop esi`, which is why `result = 3` sits INSIDE the changed branch rather than after it.
//
// Call targets resolved from the OG, not guessed: 0x00419940 = cMenuItem::UpdateArrows(ec, 1), and
// 0x004b3b70 = the cTextString::SetText(unsigned char*, int, float) ASCII overload. The third,
// 0x0041b840, has no row and no oracle line -- see the header note; it is deliberately address-named.
//
// The bound fields are written EXACTLY as the OG reads them (+0x48 tested first, +0x4c second, +0x14 as
// the wrap selector) rather than renamed to min/max: the two arms use +0x14 differently -- the low arm
// treats it as a flag choosing +0x4c, while the high arm STORES it -- and inventing names for that
// asymmetry would be guessing at meaning the bytes do not settle.
int cNumberSelect::Update(int &result, const sEdgeControlData &ec)
{
    result = -1;
    int delta = UpdateArrows(ec, 1);
    // EARLY RETURN, not a wrapping `if`: the OG's `jz` after UpdateArrows jumps straight to the shared
    // epilogue, the same landing pad the unchanged-value test uses.
    if (delta == 0)
        return 0;

    int oldv = m_value;
    int lo   = m_lo;
    int v    = delta + oldv;
    m_value = v;
    if (v < lo) {
        m_value =
            f14 ? m_hi : lo;
    } else {
        int hi = m_hi;
        if (v > hi) {
            int w = f14;
            m_value = w ? w : hi;
        }
    }
    int nv = m_value;
    if (nv != oldv) {
        Helper_41b840();
        m_text->SetText(
            (unsigned char *)m_buf, 1, 0.0f);
        result = 3;
    }
    return 0;
}

// cNumberSelect::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x0041bab0, 0x28 bytes) — clip base +
// the single text string (@+0x58).
void cNumberSelect::SetClipWindow(const sPoint &a, const sPoint &b)
{
    cMenuItem::SetClipWindow(a, b);
    cTextString *t = m_text;
    if (t != 0)
        t->SetClipWindow(a, b);
}

// cStringSelect::Helper_41bbc0(int index)  (OG 0x0041bbc0, 0x5d bytes) — push the selected entry into
// the widget's single cTextString: set it from the entry's text id, and when that entry also carries a
// numeric value (>= 0) sprintf the number on as a suffix.
//
// SIZE 0x5d TWO-SIDED: 0x0041bbc0 .. 0x0041bc1d, `ret 4` at 0x0041bc1a, then three `90` to Begin at
// 0x0041bc20. `ret 4` = one pushed argument under __thiscall (`mov esi,ecx`).
//
// **NAME: the deliberately address-based one the header already declares.** MenuItems.h also carries an
// inferred `SetSelectedText(int)` for this same address; that name is NOT attested by the oracle, and
// since the call is a masked reloc a wrong name would be invisible to the matcher, so the address form
// is used and no second definition is written.
//
// **NO LAYOUT IS GUESSED HERE -- every offset is already attested on cStringSelect::Begin's row**: text
// ids @+0x48, per-entry numeric values @+0x70 (-1 = none), entry count @+0x98, selected index @+0x9c,
// the cTextString @+0xa0. The body indexes the first two by the argument and reads the fifth twice.
//
// **THE cTextString POINTER AT +0xa0 IS RE-READ, NOT HOISTED**: the OG loads `[esi+0xa0]` into ecx once
// for SetText and AGAIN after the sprintf for CatText. Read where the OG re-reads (34e and on).
//
// `sub esp,0x18` is the whole local map and 0x18 is exactly sizeof(String24) -- the scratch buffer is
// one String24, constructed INSIDE the guarded arm (its ctor 0x004a2170 is called after the `jl`).
// The format string at 0x0053ecd0 is "%d", read from the bytes.
void cStringSelect::Helper_41bbc0(int index)
{
    m_text
        ->SetText(m_textIds[index], 0xd, 0.0f);

    int value = m_values[index];
    if (value >= 0) {
        String24 buf;
        sprintf(buf.d, "%d", value);
        m_text->CatText((unsigned char *)buf.d, 1);
    }
}

// cStringSelect::End()  (OG 0x0041be00, 0x2a bytes; PS2 0x002aaf00) — free the single text string
// (@+0xa0). Identical to the cNumberSelect twin; +0xa0 needs a disp32, so each of the two accesses
// costs 3 bytes more than the +0x58 form (0x24 -> 0x2a).
void cStringSelect::End()
{
    cMenuItem::RemoveArrowOverlays();
    cTextString *&t = m_text;
    if (t != 0) {
        t->Free();
        t = 0;
    }
    cMenuItem::End();
}

// cStringSelect::Update(int &result, const sEdgeControlData &ec)  (OG 0x0041be30, 0x8f bytes)
//   Step the selected string index at +0x9c by the arrow input, wrapping or clamping against the entry
//   count at +0x98, and notify only when the index actually moved.
//
// SIZE 0x8f: 6 bytes of leading `90` padding after cStringSelect::End, one trailing.
// Calls resolved from the OG: 0x00419940 = cMenuItem::UpdateArrows(ec, 1), and 0x0041bbc0 = the one-arg
// helper declared address-named in the header.
//
// THE TWO ARMS ARE LOWERED DIFFERENTLY BY THE OG AND ARE WRITTEN TO MATCH:
//   * low arm (index went negative) -- a real if/else with a STORE IN EACH ARM
//     (`jz` / `mov [esi+0x9c],ecx` / `jmp` / `mov [esi+0x9c],0`);
//   * high arm (index past the last) -- BRANCHLESS: `neg eax; sbb eax,eax; not eax; and eax,ecx`, which
//     is `wrap ? 0 : last`. That idiom is MSVC's lowering of a ternary whose arms are 0 and a register,
//     so it is written as a ternary here rather than as an if/else.
int cStringSelect::Update(int &result, const sEdgeControlData &ec)
{
    result = -1;
    int delta = UpdateArrows(ec, 1);
    if (delta != 0) {
        int oldv = m_selected;
        int v    = delta + oldv;
        m_selected = v;
        if (v < 0) {
            if (f14)
                m_selected = m_count - 1;
            else
                m_selected = 0;
        } else {
            int last = m_count - 1;
            if (v > last)
                m_selected = f14 ? 0 : last;
        }
        if (m_selected != oldv)
            Helper_41bbc0(m_selected);
        result = 3;
    }
    return 0;
}

// cStringSelect::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x0041bec0, 0x2b bytes; PS2
// 0x002ab0c0) — clip base + the single text string (@+0xa0).
void cStringSelect::SetClipWindow(const sPoint &a, const sPoint &b)
{
    cMenuItem::SetClipWindow(a, b);
    cTextString *t = m_text;
    if (t != 0)
        t->SetClipWindow(a, b);
}

// float pool constants for cSlider::SetMessageText (declared-only; masked-reloc memory loads).
// SliderSize -- the slider's notch size, DEFINED here (it used to be a declared-only
// `extern float g_slider56120c` naming only the +4 half).
//
// ORACLE: LR2.MAP names it outright -- "SliderSize (object,local) found in Menu Items.cpp" and
// "0038B2D8 00000008 .rodata SliderSize (Menu Items.cpp)". So the NAME, the OWNING FILE and the
// SIZE (8 bytes = two floats) are all attested, not inferred. PS2 puts it in .rodata; the PC build
// initialises it at load time instead, which is why 0x0041a2d0 exists.
//
// The initialiser is `1.0f/32.0f, 1.0f/24.0f` -- both divisions fold to the exact stored immediates
// (0x3d000000 and 0x3d2aaaab), but a float division is not a constant-expression to VC6, so the
// object gets a dynamic initialiser that stores the two folded values. That is the whole reason a
// POD `sPoint` with literal-looking values needs an initialiser function at all.
// The TYPE is an inference, the OBJECT is not. Two spellings were tried and rejected against the OG:
//   `sPoint SliderSize = { 1.0f/32.0f, 1.0f/24.0f };`   -> VC6 STATICALLY initialises it (no `$E` at all)
//   `sPoint SliderSize = { kW, kH };` with file-scope `static const float` -> dynamic init, but it
//                                       LOADS from the consts (4 insns) instead of storing immediates
// Dynamic initialisation AND folded immediates together is the signature of a CONSTRUCTOR called with
// constant arguments, so the OG type had one. Modelled TU-locally rather than by adding a ctor to the
// shared POD `sPoint`, which would make it non-POD and change every aggregate init and every local
// `sPoint p;` in the tree -- including the one in SetMessageText just below.
struct sSliderSize {
    float x, y;
    sSliderSize(float a, float b) { x = a; y = b; }
};
sSliderSize SliderSize(1.0f / 32.0f, 1.0f / 24.0f);   // 0x00561208 (.x) / 0x0056120c (.y)
extern float g_half52f408;     // 0x0052f408  (0.5f, shared)
extern float g_slider301f8;    // 0x005301f8
extern float g_scale301f4;     // 0x005301f4  (0.35f, the SetScale arg)

// cSlider::SetMessageText()  (OG 0x0041ac50, 0x7e bytes; PS2 0x002a92b0) -- when the slider owns a text-
// element array (@+0x68), pick the notch nearest the current value (@+0x54) via FindNearestNotchValue,
// set that element's text on the message string (@+0x74), scale it, and
// re-anchor it to (@+0x48, @+0x4c + SliderSize.y*0.5). Body-confirmed == PS2 SetMessageText.
//   [2026-09-02 tick 215] The callee was named FindClosestNotch here, and the out-param was spelled
//   `char out[4]`. Both wrong: the oracle name is FindNearestNotchValue and the parameter is a float&.
//   `char[4]` decayed to the declared `void *` and pushed the same address, so this function stayed
//   byte-identical while carrying an invented name and a wrong type -- the call reloc is masked.
void cSlider::SetMessageText()
{
    if (f68 != 0) {
        float out;
        int idx = FindNearestNotchValue(f54, out);
        texts[2]->SetText((unsigned char *)f68[idx].d, 1, 0);
        texts[2]->SetScale(g_scale301f4);
        sPoint p;
        p.x = f48;
        *(int *)&p.y = *(int *)&f4c;
        p.y = g_half52f408 * SliderSize.y + g_slider301f8 + p.y;   // ORDER LOAD-BEARING: VC6 emits FLD <right> / FMUL <left>; the OG fld's SliderSize.y (0x0056120c) and fmuls g_half52f408 (0x0052f408)
        texts[2]->SetPosition(p, -1);
    }
}


// The two pool constants the notch walk runs between. Both are MEMORY operands in the OG (`fld` from
// 0x0052f2f0, `fcom` against 0x00530258), which per the src/ai/AISystem.cpp precedent means the source
// names extern const floats rather than writing literals.
extern float g_zero52f2f0;     // 0x0052f2f0  (= 0.0f, shared pool constant)
extern float g_one52f2d0;      // 0x0052f2d0  (= 1.0f, shared pool constant -- cSlider::FindMouseSliderVal
                               // returns it as a MEMORY operand, not an immediate; sibling 0x0041a810
                               // spells the same value as an immediate)
extern float g_1pt00100005_530258;  // 0x00530258  (= 1.001f, the walk's inclusive upper bound)

// cSlider::FindNearestNotchValue(float, float&)  (OG 0x0041abf0, 0x55 bytes; PS2 0x002a91d0) -- walk the
// notch positions from 0.0 upwards in steps of the notch step (@+0x58) while the position stays <= 1.001,
// and keep the one whose distance from the target is smallest. Returns that notch's INDEX and writes its
// VALUE through the reference. The initial best distance is 1000.0f, larger than any distance the walk can
// produce, so the first notch always wins the first comparison.
int cSlider::FindNearestNotchValue(float target, float &out)
{
    float v = g_zero52f2f0;
    int besti = 0;
    int i = 0;
    float best = 1000.0f;
    out = 0.0f;
    do {
        float d = (float)fabs(v - target);
        if (d < best) {
            besti = i;
            out = v;
            best = d;
        }
        v += f58;
        i++;
    } while (v <= g_1pt00100005_530258);
    return besti;
}

// cSlider::SetSliderPosition()  (OG 0x0041a7c0, 0x41 bytes; 18 insns, ZERO branches, bare `ret`) -- put the
// knob overlay where the current value says it belongs: x = (SPAN @+0x50 - SliderSize.x) * (VALUE @+0x5c -
// 0.5) + anchor x @+0x48, y = anchor @+0x4c copied verbatim, handed to overlay[3] (@+0x84)->SetPosition.
// NAME: LR2.MAP:10396 `SetSliderPosition__7cSliderFv (Menu Items.cpp)` is ADDRESSLESS in the oracle, so the
// row keeps ps2_addr empty BY DESIGN. Called from cSlider::Begin 0x0041a5d3 once and cSlider::Update
// 0x0041a9d1/0x0041aa01/0x0041aa31 three times -- setup then every change. Not a vtable slot.
//   SHAPES the bytes force (all measured, evidence-0041a7c0-SetSliderPosition-2026-10-16.md s.3/s.8):
//   * p.x is RE-READ from its own stack slot (`fadd dword ptr [esp]`), so the source adds `+ p.x` and NOT
//     `+ f48` -- the latter makes VC6 emit `fadd dword ptr [ecx+48h]`, a strict-skeleton byte failure.
//   * both halves of the point land as dword copies (VC6 folds an address-taken float copy to mov/mov --
//     the byte-DONE SetMessageText 0x0041ac50 golden shows the same fold at [esi+72h]/[esi+76h]).
//   * the @+0x50 factor must be computed FIRST (the OG fld/fsub pair at 0x0041a7c2 comes before the
//     @+0x5c pair). MEASURED on this box: VC6 /O2 evaluates the RIGHT operand of `*` first, so the
//     @+0x5c factor is written LEFTMOST to get the OG's emission order. Commutative, bit-identical.
void cSlider::SetSliderPosition()
{
    sPoint p;
    *(int *)&p.x = *(int *)&f48;
    *(int *)&p.y = *(int *)&f4c;
    p.x = (f5c - g_half52f408) * (f50 - SliderSize.x) + p.x;
    overlay[3]->SetPosition(p);
}

// cSlider::FindMouseSliderVal()  (OG 0x0041ab60, 0x82 bytes; 41 insns, 2 jcc, THREE exits, each with its
// own `add esp,10h; ret`; returns a FLOAT) -- which fraction of the slider's span the cursor sits at.
// PS2 FindMouseSliderVal__7cSliderFv 0x002A9130 (LR2.MAP:16712) agrees field for field. Private helper:
// its only two callers are 0x0041a8b5 and 0x0041a8f5, both inside cSlider::Update.
//   NO null guard on the mouse pointer: PC retail dereferences [[g_secondaryManager]+0x7c] directly here,
//   unlike sibling 0x0041a810 which checks both the pointer and its first dword. PC retail wins -- adding a
//   defensive check would change the control flow. 0x00424130 cMouseControl::GetCursorPosition is a
//   PRE-EXISTING link gap (IDENTIFIED, no body in src; already called from two byte-DONE bodies in
//   src/mousecontrol/MouseControl.cpp); this row neither creates nor fixes that.
//   SHAPES the bytes force (evidence-0041ab60-FindMouseSliderVal-2026-10-16.md s.3/s.8):
//   * the span is DUPLICATED on the x87 stack (`fld st(0)`), so `span` is computed once and reused;
//   FLOOR (MEASURED 2026-10-16, 39/41 insns, skeleton 95.1, register-normalized 95.1, CONTROL FLOW 100):
//   the ONE residual pair is the shape of that multiply. OG: `fld st(0); fmul dword ptr [g_half52f408]`
//   (duplicate the stack temp, fold the constant). Ours: `fld dword ptr [g_half52f408]; fmul st,st(1)`
//   (load the constant, multiply by the temp). Same operands, same result, same stack afterwards -- an
//   x87 OPERAND-SELECTION choice, not logic. It is INVARIANT under 15 source spellings (either operand
//   order, a hoisted product local, a const float alias, redundant (float) casts, split `lo`/`hi`
//   statements) and under ALL SIX backends (sp5/base/pack/pack5/rtm AND the mixed sp5fe-pack, which stays
//   diverged) -- so by the mixed-backend test the divergence is in the C1 front-end's tree, not c2:
//   source-shaping cannot fix it. Class: `x87-operandsel`. NO golden blessed (bless needs 100).
//   A literal `0.5f` instead of the extern was NOT tried as a fix: it would mint a second .rdata slot for
//   0.5 instead of citing the existing home g_half52f408 (0x0052f408), which is forbidden.
//   * `min` is stored-and-kept (`fst [esp]`), `max = min + span` (`fadd st,st(1)`), and the then-dead `span`
//     local dies with a whole `fstp st(0)` instruction;
//   * the divide uses the RECOMPUTED denominator (hi - lo), read back from both slots -- not `span`;
//   * three `return` statements (three epilogues), not one result local with a single exit.
float cSlider::FindMouseSliderVal()
{
    cMouseControl *mouse = gTheGameManager.m_secondaryMgr->m_mouse;
    sPoint cursor;
    mouse->GetCursorPosition(cursor);
    float span = f50 - SliderSize.x;
    float lo = f48 - span * g_half52f408;
    float hi = lo + span;
    if (cursor.x <= lo)
        return g_zero52f2f0;
    if (cursor.x >= hi)
        return g_one52f2d0;
    return (cursor.x - lo) / (hi - lo);
}



// cMenuItem::~cMenuItem()  (OG FUN_00419730, 7 bytes) -- the base destructor is just the vtable restore:
// store cMenuItem's own vtable (0x00530200) at +0 and return. Subclass destructors chain here after
// restoring their own vtable.
//
// OUT OF LINE behind auto_inline(off): this is CALLED (cStringSelect/cNumberSelect teardown chains to it),
// and an inline body would be inlined at those sites, deleting the call the OG makes -- the iter-49 lesson.
#pragma auto_inline(off)
cMenuItem::~cMenuItem()
{
}
#pragma auto_inline(on)
// cStringSelect::Begin(...)  (OG 0x0041bc20, 0x1d4; PS2 Begin__13cStringSelectFiRC6sPointPiiiPiiffi
// @0x2aac70) -- arm a string-select widget: copy the caller's entry table in, build its cTextString, place
// it, and (for multi-entry widgets) put the up/down arrows either side.
//
// The PC build is materially simpler than the twin here: the twin INLINES "set the text, and if this entry
// has a value >= 0 sprintf it on as a suffix", while the PC OUTLINES that whole block into
// cStringSelect::SetSelectedText 0x0041bbc0 -- so this function contains no sprintf at all.
void cStringSelect::Begin(int a, const sPoint &pos, int *texts, int count, int b, int *values,
                          int centred, float c, float d, int e)
{
    ((cMenuItem *)this)->Begin();
    selection = a;
    m_selected = b;
    // `i` is declared HERE, between the +0x9c and +0x14 stores -- that is where the OG initialises it.
    int i = 0;
    f14 = e;
    m_count = count;

    if (count > 0) {
        int *dstv = m_values;
        int *srcv = values;
        do {
            dstv[-10] = texts[srcv - values];
            if (values == 0)
                *dstv = -1;
            else
                *dstv = *srcv;
            i++;
            srcv++;
            dstv++;
        } while (i < m_count);
    }

    m_refWidth = d;
    m_scale = c;

    sTextStringProps props;
    props.f00 = (int)font;
    props.f04 = -1;
    props.p10.x = 0; props.p10.y = 0;
    props.p18.x = 1.0f; props.p18.y = 1.0f;
    props.f20 = 0;
    props.f24 = 9;
    props.f28 = 1.0f;
    props.f2c = 0;
    props.f30 = 0;
    m_text = gOverlayMgr.GetTextString(props, -1);

    m_text->SetScale(m_scale);
    SetSelectedText(m_selected);
    m_text->SetPosition(pos, -1);
    ((cMenuItemV *)this)->v0();

    float w = boundsMax.x;
    sPoint p;
    p.x = pos.x;
    p.y = pos.y;
    float lo = boundsMin.x;
    if (centred == 0) {
        p.x = (w - lo) * 0.5f + p.x;
        m_text->SetPosition(p, -1);
    }
    if (m_count > 1) {
        sPoint q;
        q.y = p.y;
        q.x = p.x;
        q.y = m_text->GetStringHeight() * 0.5f + q.y;
        SetUpArrowOverlays(q, (w - lo) * 0.5f, -1, m_scale);
    }
    ((cMenuItemV *)this)->v0();
}

// cNumberSelect::FindMenuItemBounds()  (OG 0x0041bae0, 0xd5 bytes) -- measure the widget at its WIDEST
// possible number, not its current one: save the value at +0x50, force it to the upper bound at +0x4c,
// re-render, measure THAT, then restore and re-render. Base-call-then-extend, the family template.
//
// SIZE 0xd5 re-derived from the bytes: bare `c3` (zero args) at 0x0041bbb4, 11 `90` to 0x0041bbc0.
// Calls resolved from the OG: 0x00419a30 = cMenuItem::FindMenuItemBounds, 0x0041b840 = Helper_41b840,
// 0x004b3b70 = cTextString::SetText(unsigned char*,int,float), 0x004b3ec0 = GetStringHeight (byte-DONE).
//
// TWO SHAPES THE BYTES DICTATE, both counter-intuitive -- do not "clean up":
//   * the text string at +0x58 is RE-READ at all three use sites (`mov ecx,[esi+0x58]` x3). Caching it
//     in a local is wrong here, even though that is the tidier spelling.
//   * both points are assigned from the position at +0x210 FIRST, and the width at +0x250 is added to
//     mx.x IN PLACE afterwards -- the OG loads x/y once each and stores four times, then reloads mx.x.
// Only +0x54 (the formatted-digits buffer fed to SetText) is hoisted, matching the single `lea edi`.
void cNumberSelect::FindMenuItemBounds()
{
    cMenuItem::FindMenuItemBounds();

    int saved = m_value;
    m_value = m_hi;
    Helper_41b840();
    unsigned char *buf = (unsigned char *)m_buf;
    m_text->SetText(buf, 1, 0.0f);

    sPoint mn, mx;
    float w = m_text->cachedWidth;
    mx = m_text->position;
    mn = m_text->position;
    mx.x = mx.x + w;   // `+=` MEASURED INERT (exactly 95.8%, same composition) -- reverted
    float bottom = m_text->GetStringHeight() + mx.y;

    if (mn.x < boundsMin.x)
        boundsMin.x = mn.x;
    if (mn.y < boundsMin.y)
        boundsMin.y = mn.y;
    if (mx.x > boundsMax.x)
        boundsMax.x = mx.x;
    if (bottom > boundsMax.y)
        boundsMax.y = bottom;

    m_value = saved;
    Helper_41b840();
    m_text->SetText(buf, 1, 0.0f);
}

// cMenuItem::FindMenuItemBounds()  (OG 0x00419a30, 0x133 bytes) -- the FAMILY BASE: reset the item's two
// bounding boxes to inverted extremes, then widen the first one over the item's own two overlays.
//
// **SIZE 0x133, RE-DERIVED FROM THE BYTES.** tu_gaps reports 264 -- that is the PS2 size. The PC body ends
// on a bare `ret` at 0x00419b62 (`pop edi/esi/ebp/ebx; add esp,0x1c`), followed by 13 bytes of `90`.
//
// ANCHORED: three derived overrides already reconstructed in this file open with a literal
// `cMenuItem::FindMenuItemBounds();` -- cSlider (0x0041aab0, DONE), cOnOff (0x0041b000, DONE) and
// cNumberSelect (0x0041bae0, REIMPLEMENTED). The call site is byte-verified from three directions, and
// arity pins the symbol (it is the only 0-arg unrowed cMenuItem method).
//
// TWO BOXES, NOT ONE. The OG writes +0x28/+0x2c = 1.0f, +0x30/+0x34 = 0.0f, then +0x38/+0x3c = 1.0f,
// +0x40/+0x44 = 0.0f -- min corners set to 1 and max corners to 0, i.e. an EMPTY/INVERTED box that any
// subsequent measurement widens. That is exactly why every derived override then compare-and-replaces
// against +0x28..+0x34. The store order is INTERLEAVED (+0x40 lands before +0x3c) because the values come
// through two reused scratch slots -- the constructed-temporary dance -- not because the fields are out of
// order.
//
// The compare block is the same idiom byte-DONE cOnOff::FindMenuItemBounds uses: `fcomp` + `fnstsw ax`,
// with `test ah,1` + jz for the two MIN corners and `test ah,0x41` + jnz for the two MAX corners, which is
// why the sense flips halfway. The not-taken max arm pops the live value with a bare `fstp st0`.
//
// 0x004b2fb0 is cOverlay::GetSize(sPoint&) (include/Overlay.h; LR2.MAP-attested). It used to be called
// through an address-named TU-local view `cMenuItemOv::GetBounds_4b2fb0`; replaced 2026-11-30.

// 0x004b3ec0 is cTextString::GetStringHeight() (include/Overlay.h); the address-named view cTextStringH was
// replaced 2026-11-30.

void cMenuItem::FindMenuItemBounds()
{
    // FOUR separate temps, one per write, so each value round-trips its own frame slot.
    sPoint t0, t1, t2, t3;
    t0.x = 1.0f; t0.y = 1.0f;
    boundsMin = t0;
    t1.x = 0.0f; t1.y = 0.0f;
    boundsMax = t1;
    t2.x = 1.0f; t2.y = 1.0f;
    bounds2Min = t2;
    t3.x = 0.0f; t3.y = 0.0f;
    bounds2Max = t3;

    // Exactly TWO slots, from this+4; the counter lives in a stack slot in the OG.
    int n = 2;
    cOverlay **slot = arrows;
    do {
        cOverlay *ov = *slot;
        if (ov != 0) {
            float ox = ov->pos.x;
            float oy = ov->pos.y;
            // ONE point, not a min/max pair: the OG lea's a single slot (esp+0x24) as the out-param and
            // then reads x at +0x24 and y at +0x28. The SAME point is compared against both the min and
            // the max corners -- a point-wise bbox extension. Modelling it as two points (first attempt,
            // 37.2%) added a local and shifted the whole frame.
            sPoint b;
            ov->GetSize(b);
            float px = b.x + ox;
            float py = b.y + oy;
            if (px < boundsMin.x)
                boundsMin.x = px;
            if (py < boundsMin.y)
                boundsMin.y = py;
            if (px > boundsMax.x)
                boundsMax.x = px;
            if (py > boundsMax.y)
                boundsMax.y = py;
        }
        slot++;
        n--;
    } while (n != 0);
}

// cYesNo::FindMenuItemBounds()  (OG 0x0041b780) -- extend the item's bounding box over all FIVE of the
// yes/no text strings. Base-call-then-extend, the family template, and the closest analogue is cSlider's
// version above: same empty-string skip, same four-compare block, minus the overlay branch (cYesNo has
// 5 text strings @+0x4c and no overlays, per include/MenuItems.h).
//
// Calls resolved from the OG: 0x00419a30 = cMenuItem::FindMenuItemBounds (reconstructed above this tick
// series), 0x004b3ec0 = a cTextString float getter -- **NOT GetStringBounds 0x004b3f30**, which is 0x70
// further on and takes two out-params; this one takes none and returns in st(0).
//
// The per-string geometry uses the fields tick 16h already established on cTextString: the sPoint pair at
// +0x210/+0x214 and the width float at +0x250. The OG loads x and y, folds the width into x with
// `fadd st,st(1)`, calls the getter, and folds ITS result into y -- so the max corner is
// (x + width, y + <getter>) while the min corner is the raw (x, y).
void cYesNo::FindMenuItemBounds()
{
    cMenuItem::FindMenuItemBounds();

    cTextString **slot = &texts[0];
    int n = 5;
    do {
        cTextString *t = *slot;
        // Empty strings are SKIPPED, not measured -- the same `cmp word [t+4],0` guard cSlider uses.
        if (*(unsigned short *)((char *)t + 4) != 0) {
            float x = t->position.x;
            float y = t->position.y;
            float x2 = x + t->cachedWidth;
            float y2 = t->GetStringHeight() + y;
            if (x < boundsMin.x)
                boundsMin.x = x;
            if (y < boundsMin.y)
                boundsMin.y = y;
            if (x2 > boundsMax.x)
                boundsMax.x = x2;
            if (y2 > boundsMax.y)
                boundsMax.y = y2;
        }
        slot++;
        n--;
    } while (n != 0);
}

// cStringSelect::FindMenuItemBounds()  (OG 0x0041bef0) -- measure the widget at its WIDEST: step every
// entry, let the helper install that entry's text, and extend the box over each. Base-call-then-extend,
// the family template; the closest analogue is cNumberSelect::FindMenuItemBounds above (same
// widest-of-all-entries idea) rather than cYesNo's fixed five-string walk.
//
// Calls resolved from the OG: 0x00419a30 = cMenuItem::FindMenuItemBounds (the base, reconstructed this
// tick series and CALLED FIRST, before the count is even loaded); 0x0041bbc0 = cStringSelect::Helper_41bbc0,
// already declared in include/MenuItems.h as taking the new index; 0x004b3ec0 = the same no-arg
// float getter cYesNo::FindMenuItemBounds uses (NOT GetStringBounds 0x004b3f30).
//
// Fields are the ones the header already records: entry count @+0x98, the cTextString @+0xa0. The
// reference width at **+0xa8** is read only here.
//
// CENTRING: when the entry's own width ([t+0x250]) is LESS than the reference width at +0xa8, the OG
// folds half the slack into x -- `fld [this+0xa8]; fsub st,st(1); fld st(0); fmul [0x0052f408]` with
// 0x0052f408 = 0.5f, the already-resolved constant. Wider entries are used as-is. That is why the whole
// block sits behind a `fcom`/`test ah,1` guard rather than running unconditionally.
void cStringSelect::FindMenuItemBounds()
{
    cMenuItem::FindMenuItemBounds();

    int count = m_count;
    int i = 0;
    if (count > 0) {
        do {
            Helper_41bbc0(i);
            cTextString *t = m_text;
            float x = t->position.x;
            float y = t->position.y;
            float h = t->GetStringHeight();
            float w = t->cachedWidth;
            float ref = m_refWidth;
            // NO else-arm: the OG's `jz` after the width compare lands ON the merge instruction, so both
            // paths fall into one expression with a value left live on the FP stack. Spelling this as
            // if/else materialised a second arm and cost CONTROL_FLOW 5 / CF 88.0% (17s).
            float wide = w;
            if (w < ref) {
                // Narrow entry: centre it inside the reference width.
                x = x - (ref - w) * 0.5f;
                wide = ref;
            }
            float x2 = x + wide;
            float y2 = y + h;
            if (x < boundsMin.x)
                boundsMin.x = x;
            if (y < boundsMin.y)
                boundsMin.y = y;
            if (x2 > boundsMax.x)
                boundsMax.x = x2;
            if (y2 > boundsMax.y)
                boundsMax.y = y2;
            i++;
        } while (i < count);
    }
}
