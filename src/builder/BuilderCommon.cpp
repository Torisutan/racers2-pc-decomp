// Builder Common.cpp — cScrollingTextString (PC reconstruction).
// PS2 oracle: Builder Common.cpp. See include/BuilderCommon.h for layout/anchors. Backend: base.

#include "BuilderCommon.h"
#include "Maths.h"        // Quaternion + the extern const PI (CalculateRotationQuat)
#include <string.h>       // strcmp -> inlined by /O2 /Oi to the 2-byte-at-a-time compare (FindOverlayByName)
#include "Secondaries.h"   // cSecondaryManager::ReturnCamera3D (called by ReturnCamera); canonical spine home
#include "MemorySystem.h"  // cMemorySystem::GetMemorySys/GetMemoryHigh (BeginBuild's pool alloc); canonical spine home
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// ---- cStaticOverlayManager (a fixed 128-slot bank of static cOverlay sprites) ----

// cStaticOverlayManager::cStaticOverlayManager()  (OG 0x00460680, 0x2 bytes) — empty; slots/count are
// (re)initialised by Build. Returns this (mov eax,ecx / ret). auto_inline(off) so cScrollingMenu's ctor
// (which embeds one @+0x1ef8) emits a real CALL here instead of inlining this empty body away.
#pragma auto_inline(off)
cStaticOverlayManager::cStaticOverlayManager() {}
#pragma auto_inline(on)

// cScrollingMenu::Show(int page, int flags)  (OG 0x00460e20, 0xea bytes; PS2 0x2735B0-adjacent) — bring the menu
// on screen: point the "icon_background" overlay at texture `page`, show the static-overlay bank, and (unless
// flags != 0) reveal both captions + the 2 arrow icons, reset the selection to tier 0's current item, seed the
// caption text (item id @+0x38, or the fallback @+0x6c when -1), clear the fade state (rate @+0x1ee0 = 1.0f), and
// set up the 3D camera. m_iconsHidden @+0x2308 is set 1 then cleared to 0 in the flags==0 path.
// REIMPLEMENTED — 90.8% skeleton, control-flow 92.3%, 65/65 insns, behaviorally exact. The receiver-first temp
// (bg) and the two-call SetText (tail-merged to push the textId in-branches like the OG) fixed the bulk; the
// residual is pure instruction scheduling: the OG interleaves the SetText constant-arg pushes (`push ebp` for the
// 0/0.0f args) into the item-read/m_currentItem-store gaps, whereas VC6 emits them adjacent to the call. Not
// source-steerable (5 source forms tried).
void cScrollingMenu::Show(int page, int flags)
{
    cOverlay* bg = m_bank.FindOverlayByName("icon_background");
    bg->SetTexturePage(page);
    m_bank.Show();
    m_iconsHidden = 1;
    if (flags == 0) {
        m_text[0]->m_textString->SetVisibility(1);
        m_text[1]->m_textString->SetVisibility(1);
        cOverlay** ic = m_arrows;
        int n = 2;
        do { (*ic)->SetVisibility(1); ic++; n--; } while (n != 0);
        m_iconsHidden = 0;
        m_curTier = 0;
        m_f1ee8 = -1;
        sMenuItemInternal* item = m_tiers[0].curItem[m_tiers[0].curCol];
        m_curItem = item;
        int id = item->textId;
        if (id == -1)
            m_text[0]->SetText(m_tiers[0].textId, 0, 0.0f);
        else
            m_text[0]->SetText(id, 0, 0.0f);
        m_curText = 0;
        m_moveTime = 0.0f;
        m_moveSpeed = 1.0f;
        m_activeMove = 0;
        m_pendingMove = 0;
        SetUpCamera();
    }
}

// cScrollingMenu::Hide()  (OG 0x00460f10, 0xbe bytes; PS2 0x2735B0) — hide the whole scrolling menu: hide the
// static-overlay bank, both caption text-strings, the 0x20 tier-icon overlays (@+0x1d0c), mark every live item in
// m_poolA (@+0x1d90) hidden (flag bit 3 @item+8), destroy the 8 icon car-displays (@m_poolB +0x1e60), hide the 2
// arrow icons (@+0x1eac), and return the borrowed 3D camera. Each array is a walking-ptr down-count loop.
void cScrollingMenu::Hide()
{
    m_bank.Hide();
    m_text[0]->m_textString->SetVisibility(0);
    m_text[1]->m_textString->SetVisibility(0);

    cOverlay** ov = m_tierIcons;
    int n = 0x20;
    do { (*ov)->SetVisibility(0); ov++; n--; } while (n != 0);

    cObject** pa = m_poolA;
    n = 0x32;
    do {
        cObject* item = *pa;
        if (item != 0 && (item->m_objControl & 8) != 8) {
            item->m_objControl |= 8;
            if ((item->m_objControl & 8) == 0)
                item->m_objControl |= 0x2000000;
        }
        pa++;
        n--;
    } while (n != 0);

    cCarDisplay** cd = (cCarDisplay**)m_poolB;
    n = 8;
    do {
        if (*cd != 0)
            (*cd)->DestroyCar();
        cd++;
        n--;
    } while (n != 0);

    cOverlay** ic = m_arrows;
    n = 2;
    do { (*ic)->SetVisibility(0); ic++; n--; } while (n != 0);

    ReturnCamera();
}

// cScrollingMenu::AddItem(sInitScrollingMenuItem& init, int col)  (OG 0x00460b60, 0x16c bytes; PS2 0x273030) —
// allocate a fresh menu item (GetNewItem), link it into the tier's column lists (NewLinkedListEntry), then populate
// it from the descriptor: load the item texture (@it+0x28, -1 if none) and model (@it+0x2c, 0 if none, running
// FindModelParams + a scale/offset seed when present), seed the icon-spin state when a spin model is given
// (@it+0x30..+0x5c), and copy the flat config fields (@it+0x34..+0x50) + the 5-entry per-column id table (@it+0x60).
// Scale reciprocals are `1.0f / init.scale` guarded against 0 / <=0.001.
// REIMPLEMENTED — behaviorally exact (matches the PS2 body field-for-field), but an x87 FP-codegen FLOOR
// (~74.5% skeleton, control-flow 56%): the OG (1) keeps the `1.0f` on the FP stack across the `scale != 0` FCOMP
// (FLD 1.0; FLD scale; FCOMP 0.0; FNSTSW; TEST AH,0x40) and (2) materialises the icon-spin triple {0, scale, 0}
// (@it+0x54..+0x5c) as a stack temp (SUB ESP,0xc + FSTP-to-stack + int reload/store) before copying it in — both
// are MSVC x87 lowerings not reachable from straight C float assignments (ours emits direct int/FP moves, 9 fewer
// insns). Same class as the maths.cpp / RepeatString x87 floors.
void cScrollingMenu::AddItem(sInitScrollingMenuItem& init, int col)
{
    char* q = (char*)&init;
    int f1 = *(int*)(q + 4);
    sMenuItemInternal* item = GetNewItem();
    NewLinkedListEntry(*(int*)(q + 0), item, col);
    char* it = (char*)item;

    if (*(int*)(q + 0xc) == 0)
        *(int*)(it + 0x28) = -1;
    else
        *(int*)(it + 0x28) = gpRenderer->LoadTexture(*(char**)(q + 0xc), 0, -1, 1, 1);

    if (*(int*)(q + 0x10) == 0) {
        *(int*)(it + 0x2c) = 0;
    } else {
        cModel* model = cModel::Read(*(char**)(q + 0x10), 0, 0, 1);
        *(cModel**)(it + 0x2c) = model;
        FindModelParams(model, item);
        float f = g_one52f2d0;
        if (*(float*)(q + 0x24) != g_zero52f2f0)
            f = g_one52f2d0 / *(float*)(q + 0x24);
        *(float*)(it + 0x4c) = f * *(float*)(it + 0x4c);
        *(float*)(it + 0x58) = *(float*)(q + 0x2c) + *(float*)(it + 0x58);
        *(int*)((char*)this + 0x1e5c) = 1;
    }

    if (*(int*)(q + 0x14) == 0) {
        *(int*)(it + 0x30) = 0;
    } else {
        *(int*)(it + 0x30) = *(int*)(q + 0x14);
        if (*(float*)(q + 0x24) <= gBuilderEps_530658)
            *(float*)(it + 0x4c) = 1.0f;
        else
            *(float*)(it + 0x4c) = g_one52f2d0 / *(float*)(q + 0x24);
        *(int*)(it + 0x54) = 0;
        *(float*)(it + 0x58) = *(float*)(q + 0x2c);
        *(int*)(it + 0x5c) = 0;
        *(int*)((char*)this + 0x1e84) = 1;
    }

    *(int*)(it + 0x48) = *(int*)(q + 0x20);
    *(int*)(it + 0x50) = *(int*)(q + 0x28);
    *(int*)(it + 0x34) = *(int*)(q + 0x18);
    *(int*)(it + 0x38) = *(int*)(q + 0x1c);
    *(int*)(it + 0x3c) = *(int*)(q + 8);
    *(int*)(it + 0x40) = f1;
    *(int*)(it + 0x44) = col;

    int* dst = (int*)(it + 0x60);
    int* src = (int*)(q + 0x30);
    int n = 5;
    do { *dst++ = *src++; n--; } while (n != 0);
}

// cScrollingMenu::BeginBuild()  (OG 0x00460a60, 0xa8 bytes; PS2 0x272EA0) — start a menu (re)build: allocate the
// item pool (m_f1d08 records * 0x74 bytes) from the engine high heap, reset the pool cursor + two flags, create
// and Initialise the 2 caption text-strings (@+0x1eec), then reset every tier row's 5 current-selection fields
// (@row+4..+0x14, stride 0x74) to -1 for all 0x40 rows.
// REIMPLEMENTED — 80.4% skeleton, control-flow 100%, behaviorally exact and STRUCTURALLY identical (51/51 insns):
// the alloc, scalar inits, and the 2x new+Initialise loop byte-match exactly (receiver GetMemorySys() evaluated
// into a temp so it precedes the arg pushes; snapshot+pre-advance form for the fill loop). The residual is a
// 3-register permutation confined to the tail -1 fill loop: the OG keeps the store-base snapshot in the callee-
// saved ESI (master ptr in EAX, count in ECX) whereas VC6 keeps the count in ESI (master in ECX, snapshot in EAX).
// Invariant across base/sp5/pack/rtm; not source-steerable (a localised reg-alloc floor).
void cScrollingMenu::BeginBuild()
{
    cMemorySystem* sys = cMemorySystem::GetMemorySys();
    *(int*)((char*)this + 0x1d00) = (int)sys->GetMemoryHigh(
        *(int*)((char*)this + 0x1d08) * 0x74, "Memory for cScrollingMenu");
    *(int*)((char*)this + 0x1d04) = 0;
    *(int*)((char*)this + 0x1e5c) = 0;
    *(int*)((char*)this + 0x1e84) = 0;
    cScrollingTextString** text = (cScrollingTextString**)((char*)this + 0x1eec);
    int n = 2;
    do {
        cScrollingTextString* d = new cScrollingTextString();
        *text = d;
        d->Initialise();
        text++;
        n--;
    } while (n != 0);
    int* row = (int*)((char*)this + 4);
    int i = 0x40;
    do {
        int* r = row;
        row = (int*)((char*)row + 0x74);
        r[0] = -1;
        r[1] = -1;
        r[2] = -1;
        r[3] = -1;
        r[4] = -1;
        i--;
    } while (i != 0);
}

// cScrollingMenu::AddTier(sInitScrollingMenuTier&)  (OG 0x00460b10, 0x4e bytes; PS2 0x272FC0) — initialise tier
// row `tier.idx` (stride 0x74): zero the 5 per-column list fields (@row+{4,0x18,0x30,0x44,0x58}+col*4) for all 5
// columns via a walking-pointer down-count loop, then clear the tier's current-count (@row+0x2c) and copy 3 config
// ints (@row+0, +0x6c, +0x70) from the descriptor. Down-count reproduces the OG's induction-variable form.
void cScrollingMenu::AddTier(sInitScrollingMenuTier& tier)
{
    sScrollingMenuTier* row = &m_tiers[tier.idx];
    int c = 0;
    do {
        row->head[c] = 0;
        row->tail[c] = 0;
        row->curItem[c] = 0;
        row->count[c] = 0;
        row->enabled[c] = 0;
        c++;
    } while (c < 5);
    row->curCol = 0;
    row->id = tier.id;
    row->textId = tier.textId;
    row->f70 = tier.f70;
}

// cScrollingMenu::cScrollingMenu(int)  (OG 0x004609e0, 0x6d bytes) — seed the menu's scalar state via
// member-init, construct the embedded 128-slot cStaticOverlayManager (m_bank @+0x1ef8, member ctor runs
// after the scalar inits), then zero the three item-record pools. Non-polymorphic (no vptr). PS2 0x272dc0.
cScrollingMenu::cScrollingMenu(int a)
    : m_param(a), m_f1e5c(0), m_f1e84(0), m_f1ebc(0), m_f1ec4(-1), m_curItem(0)
{
    cObject** pa = m_poolA; int na = 0x32; do { *pa++ = 0; } while (--na);
    int* pb = m_poolB; int nb = 8;    do { *pb++ = 0; } while (--nb);
    int* pc = m_poolC; int nc = 8;    do { *pc++ = 0; } while (--nc);
}

// cScrollingMenu::~cScrollingMenu()  (OG 0x00460a50, 0xb bytes; PS2 `~cScrollingMenu` 0x272e50, 68B) --
// tear the menu down by shutting down the embedded overlay bank. The whole body is ONE call, and VC6
// TAIL-CALLS it: `add ecx,0x1ef8` (this -> &m_bank) then `jmp 0x00479030`, with no prologue and no `ret`.
//
// ANCHOR: PS2 Builder Common.cpp runs cScrollingMenu(int) 0x272dc0 -> **~cScrollingMenu 0x272e50** ->
// BeginBuild 0x272ea0, and the PC runs 0x004609e0 -> THIS -> 0x00460a60. Containment holds and no existing
// row claims the name. The +0x1ef8 target is m_bank, ALREADY a declared member of this struct, and the
// ctor above already documents it.
//
// **0x00479030 IS AN ICF-FOLDED EMPTY STUB (one `c3`) SHARED WITH cMenuItem::ShutDown.** That is why tick
// 40c saw the same address reached from cCharacterBuilderManager's dtor on a DIFFERENT class's instance.
// Two classes, one folded no-op -- not a mis-attribution.
//
// EXTENT: 3 bytes of 0x90 leading filler (the ctor ends 0x00460a4d); the body is 11 bytes and there is NO
// terminator byte of its own -- it ends on the `e9` tail jump.
cScrollingMenu::~cScrollingMenu()
{
    // m_bank is destroyed implicitly: ~cStaticOverlayManager (0x00479030) is the tail call.
}

// cScrollingMenu::InitIconCarDisplays()  (OG 0x00462680, 0x54 bytes; PS2 0x275780) — when enabled
// (m_f1e84 != 0), allocate 8 cCarDisplay objects (0xa0 each) into m_poolB, seed each (+4 from the menu-mgr
// singleton @0x554470 +0x74, +8/+0xc = 0), and Initialise it. Body-confirmed = PS2 InitIconCarDisplays.
void cScrollingMenu::InitIconCarDisplays()
{
    if (m_f1e84 != 0) {
        int *p = m_poolB;
        int i = 8;
        do {
            int d = (int)operator new(0xa0);
            if (d != 0) {
                int v = *(int *)(((char *)gTheGameManager.m_secondaryMgr) + 0x74);
                *(int *)(d + 8) = 0;
                *(int *)(d + 4) = v;
                *(int *)(d + 0xc) = 0;
            } else {
                d = 0;
            }
            *p = d;
            ((cCarDisplay *)*p)->Initialise();
            p++;
            i--;
        } while (i != 0);
    }
}

// cStaticOverlayManager::Show()  (OG 0x004608a0, 0x2e bytes) — make every built overlay visible.
// Walking pointer over m_overlays + index vs m_count (re-read each iter; the vcall may alias it).
void cStaticOverlayManager::Show()
{
    for (int i = 0; i < m_count; i++)
        m_overlays[i]->SetVisibility(1);
}

// cStaticOverlayManager::Hide()  (OG 0x004608d0, 0x2e bytes) — hide every built overlay.
void cStaticOverlayManager::Hide()
{
    for (int i = 0; i < m_count; i++)
        m_overlays[i]->SetVisibility(0);
}

// cStaticOverlayManager::Destroy()  (OG 0x00460900, 0x63 bytes) — tear the bank down: clear each id,
// hide + unload its texture + free the overlay, null the slot, then reset the count.
void cStaticOverlayManager::Destroy()
{
    for (int i = 0; i < m_count; i++) {
        m_ids[i] = 0;
        m_overlays[i]->SetVisibility(0);
        gpRenderer->UnloadTexture(*(int *)((char *)m_overlays[i] + 0x30), 1);   // cOverlay m_page @+0x30
        m_overlays[i]->Free();
        m_overlays[i] = 0;
    }
    m_count = 0;
}

// cStaticOverlayManager::FindOverlayByName(char*)  (OG 0x00460970, 0x6f bytes) — return the built overlay whose
// source-id string (m_ids[i] @+0x200) matches `name`, or 0. PC-outlined helper (no PS2 twin: PS2 inlined this
// search into Show/EndBuild). `this` is spilled to the stack across the strcmp (which clobbers ecx) and reloaded
// to index m_overlays on the hit; m_count is hoisted (loop-invariant); strcmp inlines to the 2-byte compare.
cOverlay* cStaticOverlayManager::FindOverlayByName(char* name)
{
    for (int i = 0; i < m_count; i++) {
        if (strcmp(name, (char*)m_ids[i]) == 0)
            return m_overlays[i];
    }
    return 0;
}

// ---- cScrollingMenu (small accessors) ----

// cScrollingMenu::ShowText()  (OG 0x00461150, 0x68 bytes; PS2 0x273A20) — start the caption fade-in: unless a
// fade is already running (m_fadeTimer @+0x1ed0 != 0), flip the shown flag (@+0x1ef4), arm the 5-step timer,
// seed the per-step time (@+0x1ed8 = FADE_TEXT_TIME) and rate (@+0x1edc = 1/FADE_TEXT_TIME), and make both
// caption text-strings (@+0x1eec/+0x1ef0, each a cScrollingTextString wrapping a cTextString) visible.
// The +0x1ed8 float is copied by an int MOV (plain assignment); +0x1edc is FLD 1.0 / FDIV FADE_TEXT_TIME / FSTP.
void cScrollingMenu::ShowText()
{
    if (m_activeMove == 0) {
        m_curText = (m_curText == 0);
        m_activeMove = 5;
        cScrollingTextString* t0 = m_text[0];
        m_moveTime = cScrollingMenuFadeTextTime;
        m_moveRate = 1.0f / cScrollingMenuFadeTextTime;
        t0->m_textString->SetVisibility(1);
        m_text[1]->m_textString->SetVisibility(1);
    }
}

// cScrollingMenu::HideText()  (OG 0x004611c0, 0x68 bytes; PS2 0x273AB0) — start the caption fade-out: flip the
// shown flag (@+0x1ef4), then on the now-selected caption clear its text (SetText(-1,0,0)) and (re-reading the
// flag, since the SetText call clobbers the index) make its cTextString visible, and arm the same 5-step /
// FADE_TEXT_TIME fade as ShowText. The +0x1edc rate FLD is hoisted above the +0x1ed0/+0x1ed8 int stores by MSVC.
void cScrollingMenu::HideText()
{
    int flag = (m_curText == 0);
    m_curText = flag;
    m_text[flag]->SetText(-1, 0, 0.0f);
    m_text[m_curText]->m_textString->SetVisibility(1);
    m_activeMove = 5;
    m_moveTime = cScrollingMenuFadeTextTime;
    m_moveRate = 1.0f / cScrollingMenuFadeTextTime;
}

// cScrollingMenu::SetFont(cFont*)  (OG 0x00461260, 0x30 bytes) — push the font + the fixed TEXT_SCALE into
// both caption text-strings (@+0x1eec / +0x1ef0).
void cScrollingMenu::SetFont(cFont* font)
{
    cScrollingTextString** text = m_text;
    text[0]->SetFontAndSize(font, cScrollingMenuTextScale);
    text[1]->SetFontAndSize(font, cScrollingMenuTextScale);
}

// cScrollingMenu::DoMoveLeft()  (OG 0x00463060, 0x56 bytes; PS2 0x2764C0) — step the icon carousel one notch left:
// slide the current tier's icons by a negative x-offset and advance the caption cross-fade. offset =
// -((0.07+0.08) * m_f1ee0 * (m_f1edc*m_f1ed8)); the product m_f1edc*m_f1ed8 is computed once, spilled, and reused
// as the DoTextCrossFade argument. SetTierIconPositions(tier@+0x1ecc, item@+0x1ec8, offset, 0).
void cScrollingMenu::DoMoveLeft()
{
    float fVar1 = m_moveRate * m_moveTime;
    SetTierIconPositions(m_curTier,
                         m_curItem,
                         -((gBuilderConst_5326a4 + gBuilderConst_5326b0) * m_moveSpeed * fVar1),
                         0.0f);
    DoTextCrossFade(fVar1);
}

// cScrollingMenu::DoMoveRight()  (OG 0x004630c0, 0x54 bytes; PS2 0x276530) — mirror of DoMoveLeft with a positive
// x-offset (no FCHS).
void cScrollingMenu::DoMoveRight()
{
    float fVar1 = m_moveRate * m_moveTime;
    SetTierIconPositions(m_curTier,
                         m_curItem,
                         (gBuilderConst_5326a4 + gBuilderConst_5326b0) * m_moveSpeed * fVar1,
                         0.0f);
    DoTextCrossFade(fVar1);
}

// cScrollingMenu::ReturnCamera()  (OG 0x00461110, 0x35 bytes; PS2 0x2739D0) — if a 3D camera is checked out
// (m_cameraSlot @+0x1ec4 != -1), return it to the secondary manager (singleton @0x554470) and clear the slot.
// The slot value read by the guard is reused as the ReturnCamera3D arg (no re-read).
void cScrollingMenu::ReturnCamera()
{
    if (m_f1ec4 != -1) {
        gTheGameManager.m_secondaryMgr->ReturnCamera3D(m_camera, m_f1ec4);
        m_camera = 0;
        m_f1ec4 = -1;
    }
}

// cScrollingMenu::HideIcons()  (OG 0x00461230, 0x2d bytes; PS2 0x273B50) — hide the 2 menu icon overlays (@+0x1eac)
// and set the icons-hidden flag (@+0x2308). Walking pointer + down-count do-while reproduces the OG's ESI-walk /
// EDI-- loop calling cOverlay::SetVisibility(0) on each.
void cScrollingMenu::HideIcons()
{
    cOverlay** p = m_arrows;
    int n = 2;
    do {
        (*p)->SetVisibility(0);
        p++;
        n--;
    } while (n != 0);
    m_iconsHidden = 1;
}

// cScrollingMenu::DoFadeText()  (OG 0x004632f0, 0x16 bytes; PS2 0x276800) — drive the caption cross-fade by the
// current fade progress: DoTextCrossFade(m_fadeTime@+0x1ed8 * m_fadeRate@+0x1edc). The float product is built by
// FLD/FMUL and passed on the stack via the push/fstp idiom; `this` stays in ECX for the thiscall.
void cScrollingMenu::DoFadeText()
{
    DoTextCrossFade(m_moveRate * m_moveTime);
}

// cScrollingMenu::DoTextCrossFade(float)  (OG 0x00463310, 0x7c bytes) — cross-fade the two caption
// strings: the OUTGOING one gets alpha, the INCOMING one gets 255-alpha, both at full white.
//
// The two slots are selected by OPPOSITE expressions off the same field: the first uses
// `(m_cur == 0)` (the `xor eax,eax / test ecx,ecx / setz al` idiom) and the second uses `m_cur`
// itself, so whichever is current gets the complement. Reading m_cur twice is what the OG does --
// it reloads +0x1ef4 before the second index.
//
// Guard: bit 1 of the cTextString flag byte at +0x204. Both SetColour calls go through
// cTextString (m_textString is at offset 0 of cScrollingTextString, hence the OG's `mov ecx,[edi]`).
void cScrollingMenu::DoTextCrossFade(float alpha)
{
    cScrollingTextString *out = m_text[*(int *)((char *)this + 0x1ef4) == 0];
    if ((*(unsigned char *)((char *)out->m_textString + 0x204) & 2) != 0) {
        cBGRA c;
        c.b = 0xff;
        c.g = 0xff;
        c.r = 0xff;
        c.a = (unsigned char)(alpha * 255.0f);
        out->m_textString->SetColour(c);
        cScrollingTextString *in = m_text[*(int *)((char *)this + 0x1ef4)];
        c.a = (unsigned char)(0xff - c.a);
        in->m_textString->SetColour(c);
    }
}

// cScrollingMenu::MakeSureCurrentItemIsEnabled()  (OG 0x00461aa0, 0x6b bytes; PS2 0x2747A0) — if the current
// item (@+0x1ec8) is disabled, retarget it to the nearest enabled+active item along the current column's list.
// col = the current tier's column (@[this + tier*0x74 + 0x2c]); an item is a candidate when its flag bit
// (1<<col in +0x44) is set AND its per-col value (@+0x60+col*4) is negative. Loop 1 scans forward (next @
// +0x14+col*4) from the current item; if that runs off the end, loop 2 scans backward (prev @ +0x00+col*4).
// `col` is kept in one reg (ECX) and scaled in the address (col*4), so index the item fields inline by col*4.
// REIMPLEMENTED — behaviorally exact, control-flow 100% (identical 41-insn spine), but a register-allocation
// FLOOR (~68% skeleton / 37% reg-normalized, invariant across base/sp5/rtm; pack/pack5 worse): the OG relocates
// `this` into the scratch EDX (`mov edx,ecx`) and keeps the current item in EDI, whereas the vendored VC6 does
// the opposite (this->EDI, current->EDX). The transposition changes every modrm byte in the two loops. Not
// source-steerable — swapping the read order of iVar2/col did not flip it.
void cScrollingMenu::MakeSureCurrentItemIsEnabled()
{
    int iVar2 = *(int*)((char*)this + 0x1ec8);
    unsigned int col = *(unsigned int*)((char*)this + 0x2c + *(int*)((char*)this + 0x1ecc) * 0x74);
    unsigned int mask = 1 << col;
    int iVar3 = iVar2;
    do {
        if ((*(unsigned int*)(iVar3 + 0x44) & mask) != 0 && *(int*)(iVar3 + col * 4 + 0x60) < 0)
            break;
        iVar3 = *(int*)(iVar3 + col * 4 + 0x14);
    } while (iVar3 != 0);
    if (iVar3 == 0) {
        do {
            if ((*(unsigned int*)(iVar2 + 0x44) & mask) != 0 &&
                (iVar3 = iVar2, *(int*)(iVar2 + col * 4 + 0x60) < 0))
                break;
            iVar2 = *(int*)(iVar2 + col * 4);
            iVar3 = iVar2;
        } while (iVar2 != 0);
    }
    if (iVar3 != 0)
        *(int*)((char*)this + 0x1ec8) = iVar3;
}

// cScrollingMenu::GetCurrentSelection(sScrollingMenuItem&)  (OG 0x00461b10, 0x63 bytes) — copy the current
// item's fields into the caller's record; return 0 if there's no current item. The item ptr @+0x1ec8 is
// re-read from memory for each field (writing through `out` may alias it); the first field reuses the
// null-check load. Field/store order is the OG's: out[2],out[1],out[0],out[3],out[4],out[5],out[6].
int cScrollingMenu::GetCurrentSelection(sScrollingMenuItem& out)
{
    if (m_curItem == 0)
        return 0;
    out.value = m_curItem->id;
    out.f04 = m_curItem->f40;
    out.type = m_curTier;
    out.texPage = m_curItem->texPage;
    out.f10 = (int)m_curItem->model;
    out.f14 = m_curItem->spin;
    out.scale = m_curItem->scale;
    return 1;
}

// cScrollingMenu::SetCurrList(int list, int col)  (OG 0x00461be0, 0x36 bytes) — if the item at tier[list]
// column[col] exists (per-tier row stride 0x1d ints), record col as the current column of that tier (@+0x2c).
void cScrollingMenu::SetCurrList(int list, int col)
{
    if (m_tiers[list].count[col] != 0)
        m_tiers[list].curCol = col;
}

// cScrollingMenu::NewLinkedListEntry(int tier, sMenuItemInternal* item, int colMask)  (OG 0x004621e0, 0x129 bytes;
// PS2 0x275110) — append `item` to the tail of each column-list named in colMask (5 columns) for tier row `tier`
// (stride 0x74): per column, if the list is empty set head/tail (@row+0x44 / +0x58) to item and seed its self
// links; otherwise link the old tail's next (@tail+0x14+col*4) to item, item's prev (@item+col*4) to the tail,
// and (when the row is circular, @row+0x70 != 0) close the ring through the head; then bump count (@row+4) and
// enabled-count (@row+0x18). item's per-column prev @item+0+col*4, next @item+0x14+col*4.
// REIMPLEMENTED — behaviorally exact but a register-SPILL FLOOR: the OG needs ~7 live values (row base, walking
// row ptr, walking item ptr, col, col*4, head, tail) but x86 has 7 GP regs, so VC6 spills 5 induction/temp values
// to the stack (SUB ESP,0x10 + [ESP+..] slots) and recomputes the row index (LEA [tier*0x1d + col]) at every
// access. The exact spill-slot assignment and index recomputation are compiler-internal and not source-steerable.
void cScrollingMenu::NewLinkedListEntry(int tier, sMenuItemInternal* item, int colMask)
{
    int  row = (int)this + tier * 0x74;
    int* pItem = (int*)item;
    unsigned int col = 0;
    int  col4 = 0;
    int  rowCol = row;      // row + col*4
    int* itemCol = pItem;   // item + col*4
    do {
        if ((colMask & (1 << col)) != 0) {
            if (*(int*)(rowCol + 4) == 0) {
                *(int**)(rowCol + 0x44) = pItem;
                *(int**)(rowCol + 0x58) = pItem;
                if (*(int*)(row + 0x70) == 0) {
                    itemCol[5] = 0;
                    *itemCol = 0;
                } else {
                    itemCol[5] = (int)pItem;
                    *itemCol = (int)pItem;
                }
            } else {
                int tail = *(int*)(rowCol + 0x58);
                int head = *(int*)(rowCol + 0x44);
                *(int**)(tail + col4 + 0x14) = pItem;
                *itemCol = tail;
                if (*(int*)(row + 0x70) == 0) {
                    itemCol[5] = 0;
                } else {
                    *(int**)(head + col4) = pItem;
                    itemCol[5] = head;
                }
                *(int**)(rowCol + 0x58) = pItem;
            }
            *(int*)(rowCol + 4) += 1;
            *(int*)(rowCol + 0x18) += 1;
        }
        col++;
        rowCol += 4;
        itemCol++;
        col4 += 4;
    } while ((int)col < 5);
}

// cScrollingMenu::SetItemEnabled(int tier, int id, int enable, int col)  (OG 0x00461c20, 0x98 bytes; PS2 0x2749f0)
// Walk the (tier,col) row's item list; for the item whose id (@+0x3c) matches, flip its enable bit (1<<col in the
// flag word @+0x44) to `enable`, and when that actually changes state, bump the tier row's enabled-count (@+0x18)
// by delta = enable?+1:-1. `delta` is precomputed branchlessly (neg/sbb/and 2/dec); the row index (tier*0x1d+col)
// addresses the this-relative fields while `col` addresses the item's next-pointer (@+0x14+col*4); count (@+4) is
// re-read each iteration; the loop counter spills to the stack under register pressure. The `1<<col` mask is only
// used inside the match, so it is computed there (MSVC sinks it into the conditional).
// REIMPLEMENTED — behaviorally exact, control-flow 85.7% (right structure, all branchless idioms reproduced:
// delta neg/sbb/and2/dec, bit-test bool normalize, count re-read, counter-on-stack), but a register-allocation
// FLOOR (~35% skeleton, invariant base/sp5/rtm; pack worse): the OG colors this=EBX / rowidx=EBP / count=EAX /
// item=EDX and pushes EBX,EBP,ESI+EDI, whereas VC6 colors this=EDI / rowidx=EBX / count=EDX / item=EAX and
// pushes EBX,ESI,EDI+EBP — a full 6-register transposition that changes nearly every modrm byte. Two source
// read-order reorderings did not flip it (same class as MakeSureCurrentItemIsEnabled).
void cScrollingMenu::SetItemEnabled(int tier, int id, int enable, int col)
{
    int idx = tier * 0x1d + col;
    int item = *(int*)((char*)this + 0x44 + idx * 4);
    int delta = enable ? 1 : -1;
    for (int i = 0; i < *(int*)((char*)this + 4 + idx * 4); i++) {
        if (*(int*)(item + 0x3c) == id) {
            unsigned int mask = 1 << col;
            if (enable != ((*(unsigned int*)(item + 0x44) & mask) != 0))
                *(int*)((char*)this + 0x18 + idx * 4) += delta;
            if (enable == 0)
                *(unsigned int*)(item + 0x44) &= ~mask;
            else
                *(unsigned int*)(item + 0x44) |= mask;
        }
        item = *(int*)(item + col * 4 + 0x14);
    }
}

// cScrollingMenu::GetNewItem()  (OG 0x004621b0, 0x25 bytes) — bump-allocate the next item from the pool:
// index @+0x1d04, base @+0x1d00, stride 0x74 (idx*0x74 strength-reduces to an LEA chain).
// REIMPLEMENTED — behaviorally exact, but a register-allocation FLOOR (~20% skeleton, CF 100%, invariant
// across all 5 backends + 3 source shapes): the OG keeps `this` in ECX for a LATE store of idx+1, which
// forces the pool base into a spilled ESI (push/pop esi); the vendored VC6 instead does the idx+1 store
// EARLY, freeing ECX to reuse for the base — no ESI spill. Not source-steerable.
sMenuItemInternal* cScrollingMenu::GetNewItem()
{
    int idx = *(int*)((char*)this + 0x1d04);
    *(int*)((char*)this + 0x1d04) = idx + 1;
    return (sMenuItemInternal*)(*(int*)((char*)this + 0x1d00) + idx * 0x74);
}

// cScrollingMenu::FindTierItemWithId(int tier, int id, int col)  (OG 0x00462310, 0x3f bytes; PS2 0x275200)
// Walk the (tier,col) row's item list (head @[this+0x44+idx*4], length @[this+4+idx*4], next @[item+0x14+col*4]),
// returning the first item whose id (@+0x3c) matches; 0 if none / empty. `col` lives in one reg (EDI) reused by
// the row-index calc and the next-pointer stride; the count-guarded do-while reproduces the OG's TEST/JLE + JL loop.
sMenuItemInternal* cScrollingMenu::FindTierItemWithId(int tier, int id, int col)
{
    sMenuItemInternal* item = m_tiers[tier].head[col];
    int count = m_tiers[tier].count[col];
    for (int i = 0; i < count; i++) {
        if (item->id == id)
            return item;
        item = item->next[col];
    }
    return 0;
}

// cScrollingMenu::SetDefaultSelection(int tier, int id, int col)  (OG 0x00461b80, 0x5b bytes; PS2 0x274900)
// If a menu item exists at (tier,col) (per-tier row stride 0x1d ints, guard @+4), resolve the item to make
// current: id==-1 picks the item recorded at [ [this+0x30+idx*4] + 0x14 + col*4 ], otherwise
// FindTierItemWithId searches the tier list; store it at [this+0x30+idx*4] and, if this tier is the current
// one (@+0x1ecc), also set the current-item ptr (@+0x1ec8). `idx` is a single local so MSVC keeps it in one
// reg (EBX) reused by the guard/load/store, matching the OG's [ESI+EBX*4+disp] addressing.
void cScrollingMenu::SetDefaultSelection(int tier, int id, int col)
{
    if (m_tiers[tier].count[col] != 0) {
        sMenuItemInternal* item;
        if (id == -1)
            item = m_tiers[tier].curItem[col]->next[col];
        else
            item = FindTierItemWithId(tier, id, col);
        m_tiers[tier].curItem[col] = item;
        if (m_curTier == tier)
            m_curItem = item;
    }
}

// cScrollingTextString::cScrollingTextString()  (OG 0x00463870, 0x10 bytes)
cScrollingTextString::cScrollingTextString()
{
    m_textString = 0;
    m_scale = 1.0f;
}

// cScrollingTextString::Initialise()  (OG 0x00463880, 0x7d bytes; bare `ret` at 0x004638fc, three `90`,
// next function 0x00463900) -- build this string's cTextString through the overlay manager.
//
// **THE WHOLE THING WAS ALREADY SCAFFOLDED; NOTHING NEW WAS MODELLED.** Every piece resolved by grepping
// the addresses first: 0x00655228 is `gOverlayMgr` (declared in BuilderCommon.h, and reached the way the
// 32z tell predicts -- `mov ecx,<immediate>`, an OBJECT not a pointer); 0x004b3470 is
// `cOverlayManager::GetTextString(const sTextStringProps &, int)` (declared in Overlay.h); and
// src/bonusgame/BonusgameAI.cpp already calls it as `gOverlayMgr.GetTextString(props, -1)` with the
// same -1 slot.
//
// **THE FRAME ARITHMETIC MATCHES BonusgameAI.cpp's RECORDED ANALYSIS EXACTLY: `sub esp,0x3c` = an
// 8-byte sPoint temp at S+0x8 plus sizeof(sTextStringProps) == 0x34 at S+0x10.** Nothing else is on the
// frame. `lea ecx,[esp+0x10]` takes the props address, confirming the split.
//
// **AND Overlay.h ALREADY RECORDS THE PER-SITE PAIR CHOICE FOR THIS EXACT FUNCTION -- "Initialise: p18
// via temp, p10 component" -- WHICH THE BYTES CONFIRM INDEPENDENTLY:** p10.x and p10.y are two separate
// stores of the CSE'd zero, while p18.x/p18.y are loaded back out of the 8-byte temp after it is filled
// with 1.0f, i.e. a whole-pair assignment. p08 is never written at all, so it is left uninitialised --
// deliberately not zeroed here.
//
// The zero is CSE'd into edi and reused for every zero field including the float ones (34b/34c/34r).
void cScrollingTextString::Initialise()
{
    sTextStringProps props;
    sPoint            t;

    props.p10.y = 0.0f;
    t.x = 0.0f;
    t.y = 0.0f;
    props.p10.x = 0.0f;
    t.x = 1.0f;
    t.y = 1.0f;
    props.f00 = 0;
    props.f04 = -1;
    props.f20 = 0;
    props.f24 = 0;
    props.f28 = 1.0f;
    props.f2c = 0;
    props.f30 = 0;
    props.p18 = t;
    m_width = 0.0f;
    m_textString = gOverlayMgr.GetTextString(props, -1);
}

// cScrollingTextString::ShutDown()  (OG 0x00463900, 0x15 bytes)
void cScrollingTextString::ShutDown()
{
    if (m_textString != 0) {
        m_textString->Free();
        m_textString = 0;
    }
}

// cScrollingTextString::SetFontAndSize(cFont*, float)  (OG 0x004639a0, 0x25 bytes)
void cScrollingTextString::SetFontAndSize(cFont* font, float size)
{
    m_textString->SetFont(*font);
    m_textString->SetScale(size);
    m_scale = size;
}

// cScrollingTextString::ScrollBy(float*)  (OG 0x00463920, 0x73 bytes) — Update's outlined scroll-step:
// advance the text position by `delta`, clamp x against +/- m_width, push to cTextString.
void cScrollingTextString::ScrollBy(float* delta)
{
    sPoint p = m_textString->position;
    p.x += delta[0];
    p.y += delta[1];
    if (-m_width >= p.x)
        p.x = 0.0f;
    if (p.x >= m_width)
        p.x = 0.0f;
    m_textString->SetPosition(p, 0xffffffff);
}

// cScrollingTextString::Update(float)  (OG 0x00463af0, 0x28 bytes)
void cScrollingTextString::Update(float dt)
{
    float delta[2];
    delta[0] = gScrollSpeed * dt;
    delta[1] = 0.0f;
    ScrollBy(delta);
}

// cScrollingTextString::RepeatString(unsigned short*, int, float)  (OG 0x00463a60, 0x82 bytes)
// Set the string, then append it enough times to fill the scroll width.
// [2026-09-03 tick 227] THE "TOOLCHAIN-CONFIG FLOOR" BELOW WAS WRONG AND IS NOW REFUTED: 72.5 -> 86.5,
// control flow 84.2 -> 94.1, by writing the conversion as inline __asm fld/fistp in the body. The old
// note had the DIAGNOSIS exactly right -- the OG inlines fistp, we emitted an __ftol CALL -- but it
// tested only /QIfist and concluded the toolchain could not be steered. A compiler SWITCH was never the
// lever; SOURCE-LEVEL __asm is. See memory ftol-inline-asm-lever.
//   (original note, kept for the record) FUNCTIONAL FLOOR (~73%, behaviorally exact): the OG inlines the
//   (int)(numerator/width+bias) float->int as an FISTP (store-temp/reload/fistp, forcing an EBP frame);
//   the vendored VC6 toolchain emits an __ftol library CALL instead. /QIfist did not flip it across
//   base/pack/pack5 -- a toolchain-config floor.
// REMAINING (53 v 51): the OG keeps `count` in a register (xor edi,edi) and parks the float temp in an
// argument home slot; ours does the reverse. Same two-slot swap as scPartitionerStatic::Add. Declaring
// the temp at function scope instead of block scope is INERT -- measured, both 86.5.
void cScrollingTextString::RepeatString(unsigned short* str, int arg, float f)
{
    m_textString->SetText(str, arg, f);
    m_textString->SetScale(m_scale);
    float width = *(float*)((char*)m_textString + 0x250);
    m_width = width;
    int count = 0;
    if (width > gRepeatWidthThreshold) {
        float t = g_one52f2d0 / width + gRepeatRoundBias;
        __asm { fld   t
                fistp count }
    }
    while (count > 0) {
        m_textString->CatText(str, 0);
        m_textString->SetScale(m_scale);
        count--;
    }
}

// cScrollingTextString::SetText(int, int, float)  (OG 0x004639d0, 0x83 bytes)
// -1 clears; otherwise look the id up in the string table and repeat it. Then home x to 0.
// FUNCTIONAL FLOOR (~77%, control-flow 100%, behaviorally exact): the tail `sPoint p = pos; p.x = 0;
// SetPosition(p,-1)` block schedules the arg pushes vs the p.x=0 store differently than the OG (which
// defers the p.x store past the &p push). Instruction-scheduling floor, not source-steerable.
void cScrollingTextString::SetText(int textId, int arg, float f)
{
    if (textId == -1) {
        m_textString->SetText(textId, 0, 0);
    } else {
        if (gStringTable->GetString(textId, *(unsigned short **)&textId) == 0)
            return;
        RepeatString((unsigned short*)textId, arg, f);
    }
    sPoint p = m_textString->position;
    p.x = 0.0f;
    m_textString->SetPosition(p, 0xffffffff);
    m_textString->SetScale(m_scale);
}

// cScrollingMenu::EndBuild()  (OG 0x00460cd0, 0x144 bytes; PS2 EndBuild__14cScrollingMenuFv 0x00273220)
// -- finish building the scrolling icon menu. First COMPACT the 64 item rows: each row (stride 0x74) has
// its 5-dword header at +0x30 overwritten from +0x44, i.e. the rows shift up by one 5-dword slot. Then
// load the icon sheet, run the four icon/arrow builders in the twin's order, build the static overlay
// bank from the props table, cache the "icon_background" overlay's texture page, and finally reset both
// caption strings (white, the standard position, layer 6, hidden).
// Body-confirmed 1:1 vs PS2 0x273220 -- that twin NAMES all six callees. NOTE the twin INLINES the
// strcmp search for "icon_background" that the PC build outlines into cStaticOverlayManager::
// FindOverlayByName (0x00460970); the PC therefore contains no scan loop of its own.
void cScrollingMenu::EndBuild()
{
    // Counter declared BEFORE the row pointer: the OG emits `mov edi,0x40` then `lea edx,[esi+0x30]`.
    int rows = 0x40;
    char *row = (char *)this + 0x30;
    do {
        int *p = (int *)row;
        int k = 5;
        do {
            *p = p[5];
            p++;
        } while (--k != 0);
        row += 0x74;
    } while (--rows != 0);

    m_iconTex = gpRenderer->LoadTexture(g_scrollIconTexPath, 0, -1, 1, 1);

    InitIconOverlays();
    InitIconObjects();
    InitIconCarDisplays();
    InitArrows();

    m_bank.Build((sInitOverlayProps *)&g_scrollIconProps, g_scrollIconPropsCount);
    cOverlay *bg = m_bank.FindOverlayByName("icon_background");
    m_iconBgPage = *(int *)((char *)bg + 0x30);

    cBGRA white;
    white.b = 0xff;
    white.g = 0xff;
    white.r = 0xff;
    white.a = 0xff;
    sPoint pos;
    pos.x = 0.0f;
    pos.y = cScrollingMenuTextYPos;

    m_text[0]->m_textString->SetColour(white);
    m_text[1]->m_textString->SetColour(white);
    m_text[0]->m_textString->SetPosition(pos, -1);
    m_text[1]->m_textString->SetPosition(pos, -1);
    m_text[0]->m_textString->SetLayer(6);
    m_text[1]->m_textString->SetLayer(6);
    m_text[0]->m_textString->SetVisibility(0);
    m_text[1]->m_textString->SetVisibility(0);
}

// cScrollingMenu::CalculateRotationQuat(Quaternion&, int)  (OG 0x004637f0, 0x74 bytes; PS2 0x276f20
// CalculateRotationQuat__14cScrollingMenuFR10Quaternioni) -- build the quaternion for a rotation of `deg`
// degrees about the Y axis. DEAD-THIS on PC: the OG takes (out, deg) with no `this` in ecx, so it is
// modelled as a free function here (the cLegoUniqueBlocks::FindStringInString precedent).
// BODY-CONFIRMED vs the PS2 twin, which is what revealed the SOURCE SHAPE: this is the generic axis-angle
// construction with the axis hardcoded to (0,1,0) -- the twin still shows `0.0f * s`, `1.0f * s` and
// `s * 0.0f` as real multiplies, and MSVC folds them on PC into "store 0, store s, store the same 0".
// Constants read out of the exe: 0x00532688 = PI (a second instance alongside Maths.h's extern @0x0053708c;
// reloc operands are masked, so referencing either matches), 0x005326f4 = 1/360, 0x0052f408 = 0.5f.
// PI is an EXTERN CONST, which is exactly why the OG computes 2*PI as a RUNTIME `PI + PI` instead of
// folding it -- the same reason Maths.h records for scPartitioner.cpp's `gTwoPi = PI + PI`.
extern "C" double sin(double);
extern "C" double cos(double);
#pragma intrinsic(sin, cos)

void cScrollingMenu::CalculateRotationQuat(Quaternion &out, int deg)
{
    float half = (float)(deg % 0x168) * (1.0f / 360.0f) * (PI + PI) * 0.5f;
    float s = (float)sin(half);
    Quaternion q;
    q.x = 0.0f;
    q.y = s;
    q.z = 0.0f;
    q.w = (float)cos(half);
    out = q;
}

// cScrollingMenu::Update(float)  (OG 0x00461de0, 0x315; PS2 Update__14cScrollingMenuFf 0x274c40)
// -- body-confirmed. One frame of the scrolling-menu animation. Returns 0 while a move is still running,
// 1 on the frame it completes.
//
// Always ticks the two scrolling text strings (+0x1eec) and resets the four per-frame "high-water" cursors
// the draw pass fills in: overlays (+0x1d8c -> array +0x1d0c, 0x20 slots), icons (+0x1e58 -> +0x1d90, 0x32),
// car displays (+0x1e80 -> +0x1e60, 8) and text strings (+0x1ea8 -> +0x1e88, 8).
//
// While the timer at +0x1ed8 still has time left it runs the active move's per-frame animator (the code at
// +0x1ed0 picks one of five DoX) and then, UNLESS that move is the text cross-fade (5), releases everything
// the draw pass did not claim. When the timer expires it re-lays the tier icons, releases the unclaimed
// objects again, restores the text visibility and texture pages, clears the active move, and commits any
// pending move queued at +0x1ed4.
//
// THE FOUR RELEASE LOOPS ARE WRITTEN TWICE, once per branch -- the twin duplicates them identically, so this
// is the source's own shape rather than MSVC tail-duplication.
int cScrollingMenu::Update(float dt)
{
    char *t = (char *)this;

    int i = 0;
    do {
        ((cScrollingTextString **)(t + 0x1eec))[i]->Update(dt);
        i++;
    } while (i < 2);

    *(int *)(t + 0x1d8c) = 0;
    *(int *)(t + 0x1e58) = 0;
    *(int *)(t + 0x1e80) = 0;
    *(int *)(t + 0x1ea8) = 0;

    // Timer on the LEFT: the OG emits fld [esi+7896] then fcomp against dt. The mirrored spelling swaps
    // both the fld/fcomp operands and the fnstsw mask (test ah,65/jnz vs test ah,1/jz).
    if (*(float *)(t + 0x1ed8) > dt) {
        *(float *)(t + 0x1ed8) = *(float *)(t + 0x1ed8) - dt;
        switch (*(int *)(t + 0x1ed0)) {
        case 1: DoMoveLeft();  break;
        case 2: DoMoveRight(); break;
        case 3: DoMoveUp();    break;
        case 4: DoMoveDown();  break;
        case 5: DoFadeText();  break;
        }
        if (*(int *)(t + 0x1ed0) != 5) {
            int n = *(int *)(t + 0x1d8c);
            if (n < 0x20) {
                cOverlay **p = (cOverlay **)(t + 0x1d0c + n * 4);
                n = 0x20 - n;
                do { (*p)->SetVisibility(0); p++; n--; } while (n != 0);
            }
            n = *(int *)(t + 0x1e58);
            if (n < 0x32) {
                char **p = (char **)(t + 0x1d90 + n * 4);
                n = 0x32 - n;
                do {
                    char *ic = *p;
                    if (ic != 0 && ((unsigned char)*(unsigned *)(ic + 8) & 8) != 8)
                        *(unsigned *)(ic + 8) = *(unsigned *)(ic + 8) | 8;
                    p++; n--;
                } while (n != 0);
            }
            n = *(int *)(t + 0x1e80);
            if (n < 8) {
                cCarDisplay **p = (cCarDisplay **)(t + 0x1e60 + n * 4);
                n = 8 - n;
                do { if (*p != 0) (*p)->DestroyCar(); p++; n--; } while (n != 0);
            }
            n = *(int *)(t + 0x1ea8);
            if (n < 8) {
                cTextString **p = (cTextString **)(t + 0x1e88 + n * 4);
                n = 8 - n;
                do { if (*p != 0) { (*p)->Free(); *p = 0; } p++; n--; } while (n != 0);
            }
        }
        return 0;
    }

    if (*(int *)(t + 0x2308) == 0)
        SetTierIconPositions(*(int *)(t + 0x1ecc), *(sMenuItemInternal **)(t + 0x1ec8), 0.0f, 0.0f);

    int n = *(int *)(t + 0x1d8c);
    if (n < 0x20) {
        cOverlay **p = (cOverlay **)(t + 0x1d0c + n * 4);
        n = 0x20 - n;
        do { (*p)->SetVisibility(0); p++; n--; } while (n != 0);
    }
    n = *(int *)(t + 0x1e58);
    if (n < 0x32) {
        char **p = (char **)(t + 0x1d90 + n * 4);
        n = 0x32 - n;
        do {
            char *ic = *p;
            if (ic != 0 && ((unsigned char)*(unsigned *)(ic + 8) & 8) != 8)
                *(unsigned *)(ic + 8) = *(unsigned *)(ic + 8) | 8;
            p++; n--;
        } while (n != 0);
    }
    n = *(int *)(t + 0x1e80);
    if (n < 8) {
        cCarDisplay **p = (cCarDisplay **)(t + 0x1e60 + n * 4);
        n = 8 - n;
        do { if (*p != 0) (*p)->DestroyCar(); p++; n--; } while (n != 0);
    }
    n = *(int *)(t + 0x1ea8);
    if (n < 8) {
        cTextString **p = (cTextString **)(t + 0x1e88 + n * 4);
        n = 8 - n;
        do { if (*p != 0) { (*p)->Free(); *p = 0; } p++; n--; } while (n != 0);
    }

    // The visible text string is picked by the INVERSE of the flag at +0x1ef4 (`(flag != 0) ^ 1`).
    ((cTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4) == 0]->SetVisibility(0);
    *(int *)(t + 0x1ed0) = 0;
    i = 0;
    do {
        ((cOverlay **)(t + 0x1eac))[i]->SetTexturePage(*(int *)(t + 0x1eb4));
        i++;
    } while (i < 2);

    switch (*(int *)(t + 0x1ed4)) {
    case 1:
        MoveLeft();
        *(int *)(t + 0x1ed4) = 0;
        return 1;
    case 2:
        MoveRight();
        *(int *)(t + 0x1ed4) = 0;
        return 1;
    case 3:
        MoveUp();
        *(int *)(t + 0x1ed4) = 0;
        return 1;
    case 4:
        MoveDown(-1);
    }
    *(int *)(t + 0x1ed4) = 0;
    return 1;
}

// ---------------------------------------------------------------------------------------------
#include "Camera.h"   // cRect / cCamera / g_screenSize -- SetUpCamera's viewport + aim calls

// The IconObject camera block at 0x00570cxx, named off the PS2 twin. Declared here rather than in a
// header because nothing else in the tree reads them yet.
extern float  g_IconObjectCamViewPortSize[2];   // 0x00570c58 (x), 0x00570c5c (y)
extern float  g_IconObjectCamViewPortPos[2];    // 0x00570c88 (x), 0x00570c8c (y)
extern Vector g_IconObjectCentrePos;            // 0x00570cc8
extern Vector g_IconObjectCamOffset;            // 0x00570cd8
extern Vector g_IconObjectCamUp;                // 0x00570c70
// 0x005326a0 = 80.0f. It MUST be an extern float, not a literal: the OG copies it with
// `fld [0x5326a0]` + `fstp [ecx+0x1a4]`, and a literal compiles to `mov dword ptr [ecx+0x1a4],imm`
// instead (the 15g lever). The sibling at 0x00464c20 folds its FOV into a literal -- per-call-site
// choices do not transfer (Rule 6).
extern float  g_IconObjectCamFov;               // 0x005326a0  = 80.0f

// cScrollingMenu::SetUpCamera()  (OG 0x00460fd0, 0x131; PS2 SetUpCamera__14cScrollingMenuFv @0x273740)
//
// Check out the 3D camera if we are not already holding one, size its viewport as fractions of the
// screen, set a 80-degree FOV, make it active, and aim it at the icon carousel.
//
// SIZE 0x131 CONFIRMED: bare `ret` at 0x00461100, FIFTEEN `90` bytes, next function at 0x00461110.
// **BARE `ret` = ZERO stack args**, `this` in ECX.
//
// *** THE ROW'S "TRIAGE FLOOR" VERDICT DID NOT SURVIVE READING THE BODY ON THE NARROW RULE. There is
// NO FXCH, NO FLD STn and NO argument reduction anywhere here -- every FP sequence holds exactly ONE
// live ST slot (`fld const / fmul mem / fstp temp`, then `fld temp / fistp int`). It was rejected for
// being "conversion-dense", which 14q retired and 15f settled with a byte match. ***
//
// *** ALSO CORRECTED: the row's notes claim the source rounds with
// `if (0.0f < v) v += 0.49999f; else v -= 0.49999f`. THE PC LISTING CONTAINS NO FCOM, NO BRANCH AND NO
// 0.49999f -- it is a plain truncating `fistp`. That is a PS2-twin detail; the PC listing drives
// (Rule 5). Following the note would have produced four bogus compare/branch pairs. ***
//
// Shape taken from the BYTE-MATCHED sibling cCharacterBuilderManager::SetUpCamera (0x00464c20): the same
// shared float temp stored and reloaded four times, the same `cRect(rx, ry, rw, rh)` temporary built
// straight into the outgoing argument area, and the same rh/rw/ry/rx computation order. The inline
// fld/fistp is the established 32-bit-fistp lever in this tree, not a shortcut.
//
// Unlike the sibling, this one GUARDS the checkout (`cmp [this+0x1ec4],-1`), takes its viewport
// fractions from globals rather than literals, and passes the up-vector as a GLOBAL by const-ref --
// which is why the OG pushes its address (`push 0x570c70`) instead of a local's.
void cScrollingMenu::SetUpCamera()
{
    char *t = (char *)this;
    // NOT cached in a local: the OG re-reads the camera pointer at ALL FOUR dispatches
    // (`mov ecx,[esi+0x1ec0]` four separate times) and computes its address INSIDE the guard. Caching
    // it hoists the `lea` out of the `if` and forces the handle through a register before the compare
    // (the OG compares memory directly). Rule 6 / the 14v lever.
    if (*(int *)(t + 0x1ec4) == -1)
        *(int *)(t + 0x1ec4) = gTheGameManager.m_secondaryMgr->GetCamera3D(*(cCamera **)(t + 0x1ec0));

    float fw = (float)g_screenSize->w;
    float fh = (float)g_screenSize->h;
    int rh, rw, ry, rx;

    { float f = g_IconObjectCamViewPortSize[1] * fh; __asm { fld   f
                                                             fistp rh } }
    { float f = g_IconObjectCamViewPortSize[0] * fw; __asm { fld   f
                                                             fistp rw } }
    { float f = g_IconObjectCamViewPortPos[1]  * fh; __asm { fld   f
                                                             fistp ry } }
    { float f = g_IconObjectCamViewPortPos[0]  * fw; __asm { fld   f
                                                             fistp rx } }

    (*(cCamera **)(t + 0x1ec0))->SetDimensions(cRect(rx, ry, rw, rh));
    *(float *)((char *)*(cCamera **)(t + 0x1ec0) + 0x1a4) = 80.0f;
    (*(cCamera **)(t + 0x1ec0))->SetCameraActive();

    Vector eye = g_IconObjectCentrePos;
    Vector at  = g_IconObjectCentrePos;
    eye.x = eye.x + g_IconObjectCamOffset.x;
    eye.y = eye.y + g_IconObjectCamOffset.y;
    eye.z = eye.z + g_IconObjectCamOffset.z;
    (*(cCamera **)(t + 0x1ec0))->PointAtThereFromHere(eye, at, g_IconObjectCamUp);
}

// ---------------------------------------------------------------------------------------------
// The sub-object at sOverlayProps+0x2c. The OG runs 0x0040b840 on it with `lea ecx,[props+0x2c]`
// before the loop. A real constructor cannot be bound to a fixed address, and the matcher masks call
// reloc operands, so it is modelled as a declared-only Init() -- that emits the same
// `lea ecx,<addr>; call <masked reloc>` shape the OG has.
struct cOverlayTexRef { void Init(); };   // 0x0040b840 [declared-only]

// cStaticOverlayManager::Build(sInitOverlayProps*, int)  (OG 0x00460690, 0x20b; PS2 0x2729e0) -- build one
// cOverlay per descriptor: fill a local sOverlayProps, load the texture, ask the overlay manager for a
// sprite, record it and its source id, set its layer, and start it hidden.
//
// SIZE 0x20b CONFIRMED: `ret 8` at 0x00460898 (3 bytes), FIVE `90` bytes, next function at 0x004608a0.
// **`ret 8` = TWO stack args**, matching the declared signature.
//
// *** esp REGIONS -- THE MID-BODY PUSH IS CONDITIONAL. `sub esp,0x84` + three pushes (ebx/ebp/edi) gives
// REGION A at esp = orig-0x90; a FOURTH push (esi) at 0x0046072f sits INSIDE the `count > 0` branch,
// giving REGION B at orig-0x94 for the whole loop. Both regions were anchored to a known argument and
// both check out: region A `[esp+0x98]` = orig+8 = the count, region B `[esp+0x98]` = orig+4 = the array.
// The identical text resolves to a DIFFERENT argument in each region. ***
//
// *** THE LOCAL `props` SITS AT orig-0x54 AND SPANS orig-0x54..orig-1 -- EXACTLY 0x54 BYTES, matching
// include/Overlay.h's model, with `layer` (+0x50) landing on the last dword written. That exact fit is
// what pins both the base and the size, and it corrected this row's own evidence line twice: the struct
// is 0x54 (not 0x50) and the sub-object ctor is at +0x2c (not +0x28). props+0x28 is a separate field --
// the COLOUR, defaulted to -1 and overwritten per item, which the loop confirms independently. ***
//
// The single sPoint temp reused for (0,0) and then (1,1) is the store-reload "dance" Overlay.h's own
// comment describes for value-type members -- which is why the pairs are assigned WHOLE here rather than
// component by component.
void cStaticOverlayManager::Build(sInitOverlayProps *init, int count)
{
    sOverlayProps props;
    char *pb = (char *)&props;

    m_count = 0;
    *(int *)(pb + 0x28) = -1;
    ((cOverlayTexRef *)(pb + 0x2c))->Init();

    // 16t MEASURED BOTH VARIANTS OF THE SECOND-TEMPORARY LEVER, BOTH REJECTED:
    //   * a second temp with SEQUENTIAL lifetime is INERT -- VC6 coalesces it into this slot, frame stays 92.
    //   * a second temp with OVERLAPPING lifetime DOES add 8 (frame 92 -> 100, mechanism confirmed) but
    //     measured WORSE: 43.2% -> 41.5%, LOGIC 86 -> 100. The OG's 40 extra frame bytes are NOT temporaries.
    sPoint tmp;
    tmp.x = 0.0f;
    tmp.y = 0.0f;
    props.p00 = tmp;
    props.p08 = tmp;
    props.p10 = tmp;
    tmp.x = 1.0f;
    tmp.y = 1.0f;
    props.p18 = tmp;
    *(int *)(pb + 0x40) = 0;
    *(int *)(pb + 0x44) = 0;
    *(int *)(pb + 0x48) = 0;
    *(int *)(pb + 0x4c) = 0;
    props.layer = 0;

    if (count > 0) {
        do {
            // Read before the LoadTexture call, exactly as the OG orders it.
            *(float *)(pb + 0x30) = init->uv1x;
            *(float *)(pb + 0x34) = init->uv1y;
            *(float *)(pb + 0x38) = init->uv2x;
            *(float *)(pb + 0x3c) = init->uv2y;
            *(cBGRA *)(pb + 0x28) = init->colour;
            *(int *)(pb + 0x2c) = gpRenderer->LoadTexture(init->texName, 0, -1, 1, 1);

            props.p00 = init->pos;
            props.p08 = init->size;
            props.rest[0] = init->uv0.x;   // +0x20
            props.rest[1] = init->uv0.y;   // +0x24
            *(int *)(pb + 0x40) = init->d34;
            *(int *)(pb + 0x44) = init->d38;
            *(int *)(pb + 0x48) = init->d3c;

            // m_count is RE-READ at every use, and the overlay is re-read out of the array rather than
            // kept in a local -- both are what the OG does (Rule 6).
            m_overlays[m_count] = gOverlayMgr.GetOverlay(props);
            m_overlays[m_count]->SetLayer(init->layer);
            m_ids[m_count] = init->id;
            m_overlays[m_count]->SetVisibility(0);
            m_count++;
            init++;
        } while (--count);
    }
}

// ---------------------------------------------------------------------------------------------
// Two file-scope reciprocals, each emitted as its OWN load-time initialiser. They run at load time
// for the same reason the 2*PI family does: every operand is an extern `float` OBJECT, not a
// literal, so the expression is not a constant-expression and VC6 cannot fold it into .data. Both
// destinations live in .bss (the PE has no raw bytes for them), which is consistent.
//
// ATTRIBUTION -- two independent signals, as the standing rule requires. The oracle-owner signal is
// NOT available here (these are anonymous file-scope floats; there is no class name to look up), so
// the second signal is the CONSUMER: both destinations are read by cScrollingMenu::SetTierIconPositions
// 0x00462890, a rowed function of THIS TU (0x00570cc0 at 0x00462978 and 0x00462f07, 0x00570c7c at
// 0x004627e5). Signal one is the sandwich: nearest rowed non-initialiser on both sides is this file.
//
// Names are ADDRESS-ANCHORED PLACEHOLDERS [INFERRED]. The OG objects are anonymous, and a role name
// taken from the single consumer would be a fiction -- the same reasoning already applied to
// g_half52f408 / g_one52f2d0 in PoolConstants.h.
//
// Declared TU-locally rather than in PoolConstants.h, following this file's own precedent for the
// 0x00570cxx block: "nothing else in the tree reads them yet". DEFERRED: promote if a second
// consumer appears.
extern float g_pt115_5326a8;   // 0x005326a8  = 0.115f
extern float g_pt03_5326ac;   // 0x005326ac  = 0.03f

// 0x00462130 (0x19): fld [5326a8]; fsub [5326a4]; fdivr [52f2d0]; fstp [570cc0]
// `fdivr m32` computes m32/st, so the dividend is the 1.0f and the divisor is the difference.
float gBuilderRecip_570cc0 = g_one52f2d0 / (g_pt115_5326a8 - gBuilderConst_5326a4);

// 0x00462160 (0x13): fld [52f2d0]; fdiv [5326ac]; fstp [570c7c]
float gBuilderRecip_570c7c = g_one52f2d0 / g_pt03_5326ac;
// =============================================================================================
// cScrollingMenu -- the four navigation/initialisation bodies queued 2026-10-21 (row band
// 0x00461410..0x004635c0). Evidence packet:
// docs/evidence/buildercommon/evidence-00461410-004615a0-004618d0-004624c0-00463390-004635c0-scrollingmenu-2026-10-21-ev-readonly-46.md
//
// EVERY offset below is read out of the retail listing; the field NAMES are offset-honest because
// LR2.MAP attests no field names for cScrollingMenu (it attests the method names only). The style is
// the one this file already uses for this class -- raw byte-offset casts, sMenuItemInternal stays opaque.
//
// Pool scalars this band needs and the tree did not yet name. Value+address names only -- the MAP
// candidates (LEFT_RIGHT_TIME / UP_DOWN_TIME) are tree-adjacency inference, so they stay TODO.
extern float g_pt3_5326c0;      // 0x005326c0  (bits 0x3e99999a = 0.3f)  TODO MAP name
extern float g_pt4_5326c4;      // 0x005326c4  (bits 0x3ecccccd = 0.4f)  TODO MAP name
extern float g_pt24_5326e4;     // 0x005326e4  (bits 0x3e75c28f = 0.24f) referenced ONLY by FindModelParams
extern float g_4pt166_5326e0;   // 0x005326e0  (bits 0x40855556 = 4.1666665f) ditto
extern float g_f55_5326ec;      // 0x005326ec  (bits 0x425c0000 = 55.0f)
extern float g_f69_5326f0;      // 0x005326f0  (bits 0x428a0000 = 69.0f)
extern float g_1over128_53166c; // 0x0053166c  (bits 0x3c000000 = 1/128)
extern float g_pt19_5326bc;     // 0x005326bc  (bits 0x3e428f5c = 0.19f)
extern float g_pt002_5326e8;    // 0x005326e8  (bits 0x3b03126f = 0.002f)
extern float g_three52f440;     // 0x0052f440  (bits 0x40400000 = 3.0f)  already extern in 2 other TUs
extern float gAnalogThreshLo;   // 0x0052fb14  (bits 0xbf000000 = -0.5f)  canonical extern: include/PoolConstants.h

// cScrollingMenu::ARROW_SIZE (LR2.MAP, Builder Common.cpp, 8 bytes) = PC 0x00570c60 / 0x00570c64.
// Its load-time value is written by the dynamic initializer 0x00462190 (its OWN ledger row, not this
// one -- minting a second body for it is forbidden). Both slots are ABOVE 0x00554000, so the image
// holds NO bytes for them: reading them cold would model as adding zero. Values measured out of the
// initializer's own immediate operands: 0x3d5bf488 = 0.0537f and 0x3dfaacda = 0.1224f.
float gArrowSize_570c60[2] = { 0.053700000047683716f, 0.1223999959230423f };

// cScrollingMenu::MoveLeft()  (OG 0x00461410, 0x187 bytes; PS2 name attested MAP:6752, address block ABSENT)
// -- scroll the carousel one step LEFT.
//
// GUARD: an active move (@+0x1ed0 != 0) means "already scrolling": arm the pending direction (@+0x1ed4) with
// 1 (left) only when nothing is pending yet, and return 0 either way. No active move -> do the work and
// return 1. THE RETURN VALUE IS REAL: the OG materialises 0 in the guard epilogue (xor eax,eax between the
// pops) and keeps eax = 1 live from BEFORE the store to +0x1ed0 into both tail epilogues, so the PC signature
// is int, not void (MSVC mangling does not encode a return type, so LR2.MAP neither confirms nor denies it).
//
// THE WALK: row = this + index*0x74 (the triple-LEA 8x- - + *4 = 29 dwords = 0x74, four independent
// sightings in this band). Column = row+0x2c. prev-link = item+col*4, next-link = item+0x14+col*4 (MoveLeft
// walks prev, MoveRight next -- the ONLY list-field difference between the twins). Candidate test: its
// enable bit (1<<col @+0x44) is set AND its per-column value @+0x60+col*4 is >= 0; a candidate with a
// non-negative @+0x60 also raises the "moved" flag. BOTH the mask and the moved flag are MEMORY-RESIDENT
// in the sub-esp-8 frame (3 stores / 2 reloads across the calls) -- a register-only translation loses 5 ops.
//
// THE CAPTION CROSS-FADE: the item's text id is @+0x38 with -1 = "no caption", in which case the row's
// fallback id @row+0x6c is used instead -- but ONLY if the item we scrolled AWAY from also had a caption;
// if both are -1 neither caption is touched. The caption slot toggles via sete on @+0x1ef4 and is RE-READ
// from memory for the second (SetVisibility) call.
//
// THE COMMIT: active move @+0x1ed0 = 1, duration @+0x1ed8 = 0.3f (copied by an int MOV pair, exactly like
// ShowText @+0x1ed8), rate @+0x1edc = 1.0f/0.3f, and the speed scale @+0x1ee0 = 2.0f when an item actually
// changed the caption, else 1.0f (inline immediates, NOT pool reads).
int cScrollingMenu::MoveLeft()
{
    char *t = (char *)this;
    if (*(int *)(t + 0x1ed0) != 0) {
        if (*(int *)(t + 0x1ed4) == 0)
            *(int *)(t + 0x1ed4) = 1;
        return 0;
    }
    int  idx   = *(int *)(t + 0x1ecc);
    int  from  = *(int *)(t + 0x1ec8);
    int  moved = 0;
    char *row  = (char *)this + idx * 0x74;
    int  col   = *(int *)(row + 0x2c);
    int  cand  = *(int *)(from + col * 4);
    if (cand == 0)
        return 0;
    unsigned mask = 1 << col;
    int v60;
    for (;;) {
        v60 = *(int *)(cand + col * 4 + 0x60);
        if (v60 >= 0) {
            moved = 1;
        }
        if ((*(unsigned int *)(cand + 0x44) & mask) != 0) {
            if (v60 < 0)
                break;
        }
        cand = *(int *)(cand + col * 4);
        if (cand == 0)
            return 0;
    }
    if (cand == 0)
        return 0;
    *(int *)(t + 0x1ec8) = cand;
    if (*(int *)(cand + 0x38) != -1) {
        *(int *)(t + 0x1ef4) = (*(int *)(t + 0x1ef4) == 0);
        ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->SetText(*(int *)(cand + 0x38), 0, 0.0f);
        ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->m_textString->SetVisibility(1);
    } else if (*(int *)(from + 0x38) != -1) {
        *(int *)(t + 0x1ef4) = (*(int *)(t + 0x1ef4) == 0);
        ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->SetText(*(int *)(row + 0x6c), 0, 0.0f);
        ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->m_textString->SetVisibility(1);
    }
    (*(cOverlay **)(t + 0x1eac))->SetTexturePage(*(int *)(t + 0x1eb8));
    *(int *)(t + 0x1ed0) = 1;
    *(float *)(t + 0x1ed8) = g_pt3_5326c0;
    *(float *)(t + 0x1edc) = g_one52f2d0 / g_pt3_5326c0;
    if (moved) {
        *(float *)(t + 0x1ee0) = 2.0f;
    } else {
        *(float *)(t + 0x1ee0) = 1.0f;
    }
    return 1;
}

// cScrollingMenu::MoveRight()  (OG 0x004615a0, 0x192 bytes; PS2 name attested MAP:6754, address block ABSENT)
// -- the mirror of MoveLeft. NOT a fold and not one shared helper: four measured divergences, each with both
// addresses. (1) direction 2 vs 1: 0x004615bd / 0x0046142d, and the commit stores the IMMEDIATE 2 at +0x1ed0
// (0x004616da) where MoveLeft reuses its live eax = 1; (2) next-link +0x14 vs prev-link +0x00:
// 0x004615f5 + 0x00461628 / 0x00461465 + 0x00461497; (3) the overlay it re-pages is +0x1eb0 (0x004616c9), not
// +0x1eac (0x00461537); (4) eax = 1 is materialised PER EPILOGUE (0x00461711 and 0x00461728) because the
// committed value 2 is a different constant -- the direct consequence of (1), which is why writing the two
// bodies from one shape reproduces both schedules. Pool reads are the SAME two slots by ADDRESS (0x0052f2d0,
// 0x005326c0), which per rule 12 proves nothing; PS2 sizes are equal (0x238) while both PC size and PS2
// address differ.
int cScrollingMenu::MoveRight()
{
    char *t = (char *)this;
    if (*(int *)(t + 0x1ed0) != 0) {
        if (*(int *)(t + 0x1ed4) == 0)
            *(int *)(t + 0x1ed4) = 2;
        return 0;
    }
    int  idx   = *(int *)(t + 0x1ecc);
    int  from  = *(int *)(t + 0x1ec8);
    int  moved = 0;
    char *row  = (char *)this + idx * 0x74;
    int  col   = *(int *)(row + 0x2c);
    int  cand  = *(int *)(from + col * 4 + 0x14);
    if (cand == 0)
        return 0;
    unsigned mask = 1 << col;
    int v60;
    for (;;) {
        v60 = *(int *)(cand + col * 4 + 0x60);
        if (v60 >= 0) {
            moved = 1;
        }
        if ((*(unsigned int *)(cand + 0x44) & mask) != 0) {
            if (v60 < 0)
                break;
        }
        cand = *(int *)(cand + col * 4 + 0x14);
        if (cand == 0)
            return 0;
    }
    if (cand == 0)
        return 0;
    *(int *)(t + 0x1ec8) = cand;
    if (*(int *)(cand + 0x38) != -1) {
        *(int *)(t + 0x1ef4) = (*(int *)(t + 0x1ef4) == 0);
        ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->SetText(*(int *)(cand + 0x38), 0, 0.0f);
        ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->m_textString->SetVisibility(1);
    } else if (*(int *)(from + 0x38) != -1) {
        *(int *)(t + 0x1ef4) = (*(int *)(t + 0x1ef4) == 0);
        ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->SetText(*(int *)(row + 0x6c), 0, 0.0f);
        ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->m_textString->SetVisibility(1);
    }
    (*(cOverlay **)(t + 0x1eb0))->SetTexturePage(*(int *)(t + 0x1eb8));
    *(int *)(t + 0x1ed0) = 2;
    *(float *)(t + 0x1ed8) = g_pt3_5326c0;
    *(float *)(t + 0x1edc) = g_one52f2d0 / g_pt3_5326c0;
    if (moved) {
        *(float *)(t + 0x1ee0) = 2.0f;
    } else {
        *(float *)(t + 0x1ee0) = 1.0f;
    }
    return 1;
}

// cScrollingMenu::MoveDown(int)  (OG 0x004618d0, 0x1c5 bytes; PS2 MAP:6758 name AND address block 0x00274510
// size 0x00000290, Builder Common.cpp) -- step the selection DOWN one tier-row (or to the row the current
// item names, when step == -1).
//
// FRAME TRAP: there is NO `sub esp` -- the frame is exactly push ebp / push esi / push edi, so the caller's
// int sits at [esp+0x10] and is read EXACTLY ONCE into edi (0x004618fd); every later use is register-based.
// BOTH exits are `ret 4`, i.e. the arg is callee-cleaned: the signature must keep exactly one int arg.
//
// The guard has NO zeroing epilogue (unlike its left/right siblings): the busy case jumps straight to the
// shared epilogue at 0x00461a8f, and eax at the `ret` is whatever the last load left. The declaration is
// void and no caller reads it, so do NOT add a return value -- and do not "clean up" eax either.
//
// WALK: with step == -1 the current item must be enabled in the current column AND must name a next row
// (@item+0x40 != -1); then the (index,item) pair is snapshotted at +0x1ee8/+0x1ee4 and the item is filed in
// its row's per-column saved slot (row(index)+0x30 + col*4). The loop then retargets +0x1ecc/+0x1ec8 from
// that saved array while the row's enabled-count (row+0x18 + col*4) is <= 1, and -- only when the secondary
// manager's +0x58 is not 6 and step == -1 -- writes the OLD index into row(newIndex)+0x00 first.
// The column is RE-READ from row+0x2c twice (once for the saved item, once for the counter), which is what
// the listing does at 0x004619d6 and again through the pointer at 0x004619ea.
//
// DIFFERENCE FROM THE LEFT/RIGHT TWINS: the speed scale @+0x1ee0 is 1.0f UNCONDITIONALLY (0x00461a7f), and
// the duration pair comes from slot 0x005326c4 (0.4f), NOT the left/right slot 0x005326c0 (0.3f) --
// different addresses, different values, so the constant must not be borrowed between the two paths.
void cScrollingMenu::MoveDown(int step)
{
    char *t = (char *)this;
    if (*(int *)(t + 0x1ed0) != 0) {
        if (*(int *)(t + 0x1ed4) == 0)
            *(int *)(t + 0x1ed4) = 4;
        return;
    }
    if (step == -1) {
        unsigned mask = 1 << *(int *)(t + 0x2c + *(int *)(t + 0x1ecc) * 0x74);
        int item = *(int *)(t + 0x1ec8);
        if ((*(unsigned int *)(item + 0x44) & mask) == 0)
            return;
        if (*(int *)(item + 0x40) == step)
            return;
    }
    *(int *)(t + 0x1ee8) = *(int *)(t + 0x1ecc);
    *(int *)(t + 0x1ee4) = *(int *)(t + 0x1ec8);
    *(int *)(t + (*(int *)(t + *(int *)(t + 0x1ecc) * 29 * 4 + 0x2c)
                     + *(int *)(t + 0x1ecc) * 29) * 4 + 0x30) = *(int *)(t + 0x1ec8);
    for (;;) {
        int next = (step == -1) ? *(int *)(*(int *)(t + 0x1ec8) + 0x40) : step;
        if (next == -1)
            break;
        if (*(int *)((char *)gTheGameManager.m_secondaryMgr + 0x58) != 6) {
            if (step == -1)
                *(int *)(t + next * 29 * 4) = *(int *)(t + 0x1ecc);
        }
        *(int *)(t + 0x1ecc) = next;
        *(int *)(t + 0x1ecc) = next;
        *(int *)(t + 0x1ec8) = *(int *)(t + (*(int *)(t + next * 29 * 4 + 0x2c)
                                             + next * 29) * 4 + 0x30);
        if (*(int *)(t + (*(int *)(t + next * 29 * 4 + 0x2c)
                         + next * 29) * 4 + 0x18) > 1)
            break;
    }
    MakeSureCurrentItemIsEnabled();
    *(int *)(t + 0x1ef4) = (*(int *)(t + 0x1ef4) == 0);
    {
        int id = *(int *)(*(int *)(t + 0x1ec8) + 0x38);
        if (id != -1) {
            ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->SetText(id, 0, 0.0f);
        } else {
            int r = *(int *)(t + 0x1ecc) * 29;
            ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->SetText(*(int *)(t + r * 4 + 0x6c), 0, 0.0f);
        }
    }
    ((cScrollingTextString **)(t + 0x1eec))[*(int *)(t + 0x1ef4)]->m_textString->SetVisibility(1);
    *(int *)(t + 0x1ed0) = 4;
    *(float *)(t + 0x1ed8) = g_pt4_5326c4;
    *(float *)(t + 0x1edc) = g_one52f2d0 / g_pt4_5326c4;
    *(float *)(t + 0x1ee0) = 1.0f;
}

// cScrollingMenu::FindModelParams(cModel*, sMenuItemInternal*)  (OG 0x00463390, 0x1bf bytes;
// PS2 MAP:6532 name only, address block ABSENT; PS2 0x002768F0 size 0x2B0 comes from the row, not the
// address block) -- fit an icon box around a loaded model: walk every child render object's vertices,
// keep the componentwise MIN/MAX, and hand the caller back the negated AABB centre plus a y-size scale.
//
// FRAME TRAP (the byte-critical fact): the prologue is ONLY `sub esp,0x1c`. The four callee-saved pushes
// happen LATER, INSIDE the `count > 0` guard (0x004633d5-0x004633d8) and are popped at 0x004634bd-0x004634c0.
// So the same six accumulator slots carry TWO esp numbering schemes, and the `count <= 0` path reaches the
// tail with the PRE-PUSH numbering. If the pushes hoist, every displacement from the first tail read
// (0x004634c1) shifts by 0x10 -- which is this function's predicted first divergence.
//
// The six accumulators are initialised by INLINE imm32 stores: +FLT_MAX (0x7f7fffff) into the three MIN
// slots and -FLT_MAX (0xff7fffff) into the three MAX slots -- not pool reads. The MIN update is the
// `test ah,1 / je skip` form and the MAX update is `test ah,0x41 / jne skip`; the two masks must stay
// distinct and each component is FLD'd twice (once per compare).
//
// ZERO direct calls, FIVE vtable slots -- the only member of the batch like that, so byte identity here
// rests on the five DISPLACEMENTS (+0x30 / +0x04 / +0x4c / +0x58 / +0x08, each validated by its pushed
// arity), never on call targets. The class owning them is NOT attested (Ghidra was down for the evidence
// run), so the view below is a placeholder-virtual whose slot NAMES are offsets, per the AISystem.h
// precedent. Do not read the names as attestations.
struct sModelChildList;   // opaque: the cModel+0x0c container, reached by raw offset

struct cModelChildView {  // PLACEHOLDER view -- only the DISPLACEMENTS and ARITIES are attested
    virtual int  slot30();                       // +0x30 arity 0 -> per-child element count
    virtual void slot04(int, int, int, int);     // +0x04 arity 4, called with (0, count, 0, 0)
    virtual void slot4c(int);                    // +0x4c arity 1, the element index
    virtual float *slot58();                     // +0x58 arity 0 -> three floats {x,y,z}
    virtual void slot08(int);                    // +0x08 arity 1, called with 0 (per-child end step)
};

void cScrollingMenu::FindModelParams(cModel *model, sMenuItemInternal *item)
{
    int      nList = *(int *)((char *)*(sModelChildList **)((char *)model + 0x0c) + 0x08);
    float   minx = 3.4028234663852886e+38f, miny = 3.4028234663852886e+38f, minz = 3.4028234663852886e+38f;
    float   maxx = -3.4028234663852886e+38f, maxy = -3.4028234663852886e+38f, maxz = -3.4028234663852886e+38f;

    if (nList > 0) {
        for (int off = 0; nList > 0; nList--) {
            char    *recs  = *(char **)((char *)*(sModelChildList **)((char *)model + 0x0c) + 0x10);
            cModelChildView *child = *(cModelChildView **)(recs + off + 0x0c);
            int n = child->slot30();
            child->slot04(0, n, 0, 0);
            for (int j = 0; j < n; j++) {
                child->slot4c(j);
                float *v = child->slot58();
                if (v[0] > maxx) maxx = v[0];
                if (v[0] < minx) minx = v[0];
                if (v[1] > maxy) maxy = v[1];
                if (v[1] < miny) miny = v[1];
                if (v[2] > maxz) maxz = v[2];
                if (v[2] < minz) minz = v[2];
            }
            child->slot08(0);
            off += 0x3c;
        }
    }
    float sizey = maxy - miny;
    if (sizey > g_pt24_5326e4)
        *(float *)((char *)item + 0x4c) = sizey * g_4pt166_5326e0;
    else
        *(float *)((char *)item + 0x4c) = 1.0f;
    *(float *)((char *)item + 0x54) = minx;
    *(float *)((char *)item + 0x58) = miny;
    *(float *)((char *)item + 0x5c) = minz;
    *(float *)((char *)item + 0x54) = maxx + *(float *)((char *)item + 0x54);
    *(float *)((char *)item + 0x58) = maxy + *(float *)((char *)item + 0x58);
    *(float *)((char *)item + 0x5c) = maxz + *(float *)((char *)item + 0x5c);
    *(float *)((char *)item + 0x54) = gAnalogThreshLo * *(float *)((char *)item + 0x54);
    *(float *)((char *)item + 0x58) = gAnalogThreshLo * *(float *)((char *)item + 0x58);
    *(float *)((char *)item + 0x5c) = gAnalogThreshLo * *(float *)((char *)item + 0x5c);
}
