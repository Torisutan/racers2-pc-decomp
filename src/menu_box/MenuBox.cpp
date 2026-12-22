// Menu Box.cpp — cMenuBoxManager (fixed bank of 6 cMenuBox widgets). PS2 oracle: Menu Box.cpp.
// See include/MenuBox.h for layout/anchors. Backend base.

#include "MenuBox.h"
#include "Overlay.h"         // sOverlayProps + cOverlay + cBGRA + cOverlayManager::GetOverlay (0x4b33b0)
#include "ArrayConstruct.h"  // ArrayConstruct (0x401020) + TrivialElementCtor (0x409190)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "MenuCtor.h"     // cMenuManager (m_currentMenu/m_nextMenu/m_yesNo*/m_activePlayers/m_items)
#include "MenuItems.h"    // cMenuItem (enabled/f1c/f20/f24)
#include "MessageBox.h"   // cMessageBox (the secondary manager's +0x8c box)
#include "Maths.h"         // PI -- this compiland's private pi slot (0x005301c8) feeds the 2*PI initializer


// =============================================================================================
// Menu Box.cpp load-time scalars: the first SEVEN of the seventeen dynamic initializers in the run
// 0x00417a10..0x00417cf0 (each body has its compiler-generated 5-byte `jmp` thunk 0x10 below it).
// Each writes ONE dword; Menu Box.cpp has no 4-byte (object,local) entry in LR2.MAP, so every name
// here is an ADDRESS-ANCHORED PLACEHOLDER [inferred]. They run at load time because every operand is a
// float OBJECT, not a literal (VC6 does not fold a float const).
//
// DECLARATION ORDER IS LOAD-BEARING: 0x00417ab0/0x00417ae0/0x00417b10 read the destinations of earlier
// initializers, and VC6 emits (and the CRT runs) them in definition order. Shapes are the ledger's:
//   0x00417a10 fld [pi 0x005301c8] / fadd st,st / fstp [0x005611c0]
//   0x00417a30 fld [0x005301d4]=0.5f / fmul [0x0052fa14]=0.15f / fstp [0x00561170]
//   0x00417a60 fld [0x005301d4] / fmul [0x005301d8]=0.35f / fstp [0x0056118c]
//   0x00417a90 mov eax,[0x005301d4] / mov [0x005611d0],eax  (a float copy -> integer mov/mov)
//   0x00417ab0 fld [0x005611d0] / fsub [0x00561170] / fstp [0x00561188]
//   0x00417ae0 fld [0x00561188] / fsub [0x0056118c] / fstp [0x005611a0]
//   0x00417b10 fld [0x005611a0] / fsub [0x0056118c] / fstp [0x005611b0]
// 0x005301d4 / 0x005301d8 sit next to this TU's pi slot (0x005301c8), i.e. in this compiland's own
// .rdata: file-local consts, like PI. 0x0052fa14 is the shared pooled 0.15f literal.
// Ported 2026-12-09 from Shank-Mods/racers2 (menupanel.cpp, reference only), rewritten to this tree's rules.
const float g_twoPi5611c0 = PI + PI;           // 0x005611c0  2*PI, no consumer beyond the run [inferred]
const float g_half5301d4 = 0.5f;               // 0x005301d4  [inferred]
const float g_pt35_5301d8 = 0.35f;             // 0x005301d8  [inferred]
float g_flt561170 = g_half5301d4 * 0.15f;      // 0x00561170  = 0.075f  (init 0x00417a30)
// Operand order is measured, not cosmetic: VC6 loads the RIGHT operand of this object*object product
// first, so `0.35f * 0.5f` is what yields the OG's fld [0.5f] / fmul [0.35f] (reloc_target_check).
float g_flt56118c = g_pt35_5301d8 * g_half5301d4;   // 0x0056118c  = 0.175f  (init 0x00417a60)
// 0x005611d0 -- .bss dword copied straight into cMenuBox::timer (+0x60, a float) by Fn418230. The OG moves
// it with mov/mov, which is exactly what VC6 /O2 emits for a plain float-to-float copy.
float g_flt5611d0 = g_half5301d4;              // 0x005611d0  = 0.5f    (init 0x00417a90)
float g_flt561188 = g_flt5611d0 - g_flt561170;  // 0x00561188  = 0.425f  (init 0x00417ab0)
// 0x005611a0 -- copied into cMenuBox::timer by all three Begin arms (mov/mov, as above). The PS2 twin
// stores the immediate 0x3e800000 (0.25f) there, which is exactly this initializer's value.
float g_flt5611a0 = g_flt561188 - g_flt56118c;  // 0x005611a0  = 0.25f   (init 0x00417ae0)
float g_flt5611b0 = g_flt5611a0 - g_flt56118c;  // 0x005611b0  = 0.075f  (init 0x00417b10)

// Corner and border sizes of each kind of box, as a fraction of the screen.
static const sPoint MenuBoxStandardCornerSize(0.0625f, 0.083333336f);    // 0x005611d8
static const sPoint MenuBoxStandardBorderSize(0.04f, 0.04f);             // 0x00561160
static const sPoint MenuBoxPauseCornerSize(0.125f, 0.16666667f);         // 0x005611b8
static const sPoint MenuBoxPauseBorderSize(0.1f, 0.1f);                  // 0x00561168
static const sPoint MenuBoxViewPortCornerSize(0.03125f, 0.041666668f);   // 0x00561198
static const sPoint MenuBoxViewPortBorderSize(0.01f, 0.01f);             // 0x005611c8
static const sPoint MenuBoxTabCornerSize(0.0625f, 0.083333336f);         // 0x00561178
static const sPoint MenuBoxTabBorderSize(0.02f, 0.02f);                  // 0x005611a8
static const sPoint MenuBoxTabOffset(-0.01f, 0.0f);                      // 0x00561180
static const sPoint MenuBoxShadowOffsetMult(0.015f, 0.015f);             // 0x00561190

// cOverlay view: only Free() is reached from here (masked reloc to cOverlay::Free 0x004b2e00).
struct cMBOverlay { void Free(); };

// cMenuBox::GrabOverlays(int a, int b)  (OG 0x00417fd0, 0x1e7 bytes; PS2 GrabOverlays__8cMenuBoxFii @0x00318be0)
// -- fill the empty slots of the requested overlay banks: the nine pieces of the box and their shadows (a), the nine
// pieces of the tab and theirs (b). Shadows go on layer 5 in half-transparent black.
void cMenuBox::GrabOverlays(int a, int b)
{
    if (a != 0 || b != 0) {
        sOverlayProps op;
        op.clip[0] = sPoint(0.0f, 0.0f);
        op.clip[1] = sPoint(1.0f, 1.0f);
        op.i44 = 7;
        op.colour = cBGRA(0xff, 0xff, 0xff, 0xc8);

        if (a != 0) {
            for (int i = 0; i < 9; i++) {
                if (overlaysA[i] == 0) {
                    overlaysA[i] = gOverlayManager.GetOverlay(op);
                    overlaysA[i]->SetVisibility(0);
                    overlaysA[i]->SetLayer(overlayLayerForBankA);
                }
                if (shadowsA[i] == 0) {
                    shadowsA[i] = gOverlayManager.GetOverlay(op);
                    shadowsA[i]->SetVisibility(0);
                    shadowsA[i]->SetLayer(5);
                    shadowsA[i]->SetColour(cBGRA(0, 0, 0, 0x80));
                }
            }
        }
        if (b != 0) {
            for (int i = 0; i < 9; i++) {
                if (overlaysB[i] == 0) {
                    overlaysB[i] = gOverlayManager.GetOverlay(op);
                    overlaysB[i]->SetVisibility(0);
                    overlaysB[i]->SetLayer(7);
                }
                if (shadowsB[i] == 0) {
                    shadowsB[i] = gOverlayManager.GetOverlay(op);
                    shadowsB[i]->SetVisibility(0);
                    shadowsB[i]->SetLayer(5);
                    shadowsB[i]->SetColour(cBGRA(0, 0, 0, 0x80));
                }
            }
        }
    }
}

// cMenuBox::Initialise()  (OG 0x00417d40, 0xe1; PS2 Initialise__8cMenuBoxFv 0x3189b0) -- body-confirmed.
// Reset the box: the four handle fields (+0x4c, +0x64, +0x68, +0x6c) to -1 and both state blocks
// (+0x50..+0x94 and +0xe0..+0x104) to 0. Written in the TWIN'S SEQUENTIAL FIELD ORDER -- the PC's
// interleaved store schedule is /O2 reordering of exactly this, not a different source shape. The nine
// point members are assigned from sPoint(0,0) temporaries: the OG builds nine {0,0} stack temps (sp5).
void cMenuBox::Initialise()
{
    boxMode = -1;
    owner = 0;
    fadeMode = 0;
    rate = sPoint(0.0f, 0.0f);
    timer = 0;
    cachedMenuType = -1;
    activeStyle = -1;
    pendingStyle = -1;
    posCur = sPoint(0.0f, 0.0f);
    posTarget = sPoint(0.0f, 0.0f);
    sizeCur = sPoint(0.0f, 0.0f);
    sizeTarget = sPoint(0.0f, 0.0f);
    intCur = 0;
    intTarget = 0;
    tabEnabled = 0;
    tabEnabledTarget = 0;
    tabOriginCur = sPoint(0.0f, 0.0f);
    tabOriginTarget = sPoint(0.0f, 0.0f);
    tabSizeCur = sPoint(0.0f, 0.0f);
    tabSizeTarget = sPoint(0.0f, 0.0f);
}

// cMenuBox::ReturnOverlays()  (OG 0x004181c0, 0x4f bytes) -- free both 9-slot overlay banks (@+0xb8 and @+0x24). Each
// slot holds two overlay pointers (@slot+0x24 and @slot+0), walked back-to-front; Free each non-null one and null it.
void cMenuBox::ReturnOverlays()
{
    cMBOverlay **p = (cMBOverlay **)&overlaysB[8];   // last slot of bank B; shadow = p[9] (shadowsB)
    int i = 9;
    do {
        if (p[9] != 0) { p[9]->Free(); p[9] = 0; }
        if (*p != 0) { (*p)->Free(); *p = 0; }
        p--;
    } while (--i != 0);
    p = (cMBOverlay **)&overlaysA[8];                // last slot of bank A; shadow = p[9] (shadowsA)
    i = 9;
    do {
        if (p[9] != 0) { p[9]->Free(); p[9] = 0; }
        if (*p != 0) { (*p)->Free(); *p = 0; }
        p--;
    } while (--i != 0);
}

// cMenuBox::ShutDown()  (OG 0x00417e30, 0x5 bytes) -- tail-call (jmp) to ReturnOverlays: free the overlay banks.
void cMenuBox::ShutDown()
{
    ReturnOverlays();
}

// cMenuBox::Fn418260()  (OG 0x00418260, 0x13 bytes) -- reset the selection id (@+0x4c = -1) and a flag (@+0x54 = 0),
// then clear the box (tail-call ClearMenuBox).
void cMenuBox::Fn418260()
{
    boxMode = -1;
    fadeMode = 0;
    ClearMenuBox();
}

// cMenuBox::ClearMenuBox()  (OG 0x004189a0, 0x6b; PS2 ClearMenuBox__8cMenuBoxFv) -- free the box's overlay
// banks (ReturnOverlays), then reset its scalar state: the two id fields (+0x64/+0x68) to -1 and the rest to 0.
// PS2 0x319740 store order (sizeCur, tabEnabled, tabSizeCur). Both points are assigned from a zeroed sPoint
// temp: the OG writes each 0.0f to a stack slot and reads it back [unevidenced: PS2 stores direct].
void cMenuBox::ClearMenuBox()
{
    ReturnOverlays();
    cachedMenuType = -1;
    activeStyle = -1;
    sPoint t;
    t.x = 0.0f;
    t.y = 0.0f;
    sizeCur = t;
    tabEnabled = 0;
    t.x = 0.0f;
    t.y = 0.0f;
    tabSizeCur = t;
}

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cMenuBoxManager::Initialise()  (OG 0x00419410, 0x59 bytes) — reset the manager's scalar state, then lazily
// create + initialise the 6 cMenuBox slots (allocate 0x108, construct, initialise); finally seed box[1]'s
// field0 to 10.
void cMenuBoxManager::Initialise()
{
    m_field20 = -1;
    m_field24 = -1;
    m_field1c = 0;
    cMenuBox **p = m_boxes;
    int i = 6;
    do {
        if (*p == 0) {
            cMenuBox *mem = (cMenuBox *)::operator new(0x108);
            cMenuBox *b = new (mem) cMenuBox();
            *p = b;
            b->Initialise();
        }
        p++;
    } while (--i);
    *(int *)m_boxes[1] = 10;
}

// cMenuBoxManager::ShutDown()  (OG 0x00419470, 0x47 bytes) — release the +0x1c handle through the global
// release target, then shut down + delete the 6 boxes (walked from box[5] backward), nulling each slot.
void cMenuBoxManager::ShutDown()
{
    int h = m_field1c;
    if (h != 0)
        gTheGameManager.m_overlayTextureMgr->RemoveMenuBoxTextures(h);
    cMenuBox **p = &m_boxes[5];
    int i = 6;
    do {
        if (*p != 0) {
            (*p)->ShutDown();
            if (*p != 0)
                operator delete(*p);
            *p = 0;
        }
        p--;
        i--;
    } while (i != 0);
}

// cMenuBoxManager::Begin(int)  (OG 0x004194c0, 0x2e bytes) — open the manager in `mode` (once): record the
// mode @+0x1c, acquire the handle through the global target, and switch the boxes on.
void cMenuBoxManager::Begin(int mode)
{
    if (m_field1c == 0 && mode != 0) {
        m_field1c = mode;
        gTheGameManager.m_overlayTextureMgr->LoadMenuBoxTextures(mode);   // 0x004360d0 -- was called here under the stale
                                                      // name "Acquire" (renamed in OverlayTextures.h but
                                                      // never updated at this call site), which broke the
                                                      // whole TU's compile and left 8 goldens NOLABEL.
        SwitchOnOff(1);
    }
}

// cMenuBoxManager::End()  (OG 0x004194f0, 0x28 bytes) — close the manager: release the handle, switch the
// boxes off, clear the mode.
void cMenuBoxManager::End()
{
    if (m_field1c != 0) {
        gTheGameManager.m_overlayTextureMgr->RemoveMenuBoxTextures(m_field1c);
        SwitchOnOff(0);
        m_field1c = 0;
    }
}

// cMenuBoxManager::SwitchBoxesOff(int)  (OG 0x004196a8, 0x18 bytes) [inferred] — call each box's 0x418260
// handler across all 6 slots. This is the PC-outlined off-path of SwitchOnOff (tail-jumped into when on==0);
// no distinct PS2 symbol, so [inferred] + anchored by OG address. The int arg is unused (ret 4).
// auto_inline(off) so SwitchOnOff below tail-JMPs here instead of inlining this loop.
#pragma auto_inline(off)
void cMenuBoxManager::SwitchBoxesOff(int)
{
    cMenuBox **p = m_boxes;
    int i = 6;
    do {
        (*p)->Fn418260();
        p++;
        i--;
    } while (i != 0);
}
#pragma auto_inline(on)

// cMenuBoxManager::SwitchOnOff(int)  (OG 0x00419680, 0x25 bytes) — toggle the boxes. If the manager is open
// or turning on: record the on-flag @+0x18; turning ON hands box[0] the secondary-manager (0x417e40),
// turning OFF tail-calls the per-box switch-off loop.
void cMenuBoxManager::SwitchOnOff(int on)
{
    if (m_field1c != 0 || on != 0) {
        m_field18 = on;
        if (on != 0)
            m_boxes[0]->Begin(0, gTheGameManager.m_menuMgr);
        else
            SwitchBoxesOff(0);
    }
}

// cMenuBoxManager::Update(float)  (OG 0x00419520, 0x15c bytes; PS2 Update__15cMenuBoxManagerFf
// 0x0031a4e0) -- the per-frame menu-box dispatcher. While the manager is active (+0x18) and ready (+0x1c):
// when the menu type changes, re-open a box for each eligible menu item and clear the boxes left over;
// when the sub-type changes, shrink/grow boxes 3..5; then reconcile box 2 against the popup state and
// box 1 against the secondary manager; finally tick all six boxes.
// The box index in the first loop starts at 3 (boxes 0..2 are reserved) and advances only on a MATCH,
// while the item pointer walks all 18 entries -- two inductions at different rates, as the OG has it.
void cMenuBoxManager::Update(float dt)
{
    int i;
    if (m_field18 == 0)
        return;
    if (m_field1c == 0)
        return;

    cMenuManager *menu = gTheGameManager.m_menuMgr;
    if (menu->m_currentMenu != m_field20) {
        m_field20 = menu->m_currentMenu;
        int box = 3;
        for (i = 0; i < 18; i++) {
            cMenuItem *item = menu->m_items[i];
            if (item != 0 && item->enabled != 0 && item->f1c != 0) {
                m_boxes[box++]->Begin(1, item);
            }
        }
        for (; box <= 5; box++)
            m_boxes[box]->Fn418260();
    }
    if (menu->m_nextMenu != m_field24) {
        m_field24 = menu->m_nextMenu;
        for (i = 3; i <= 5; i++)
            m_boxes[i]->Fn418230();
    }

    cMenuBox *popup = m_boxes[2];
    if (menu->m_yesNoActive != 0) {
        if (popup->boxMode == -1)
            popup->Begin(2, menu->m_yesNo);
    } else if (popup->boxMode != -1) {
        popup->Fn418260();
    }

    cMessageBox *message = gTheGameManager.m_secondaryMgr->m_messageBox;
    cTextString *text = message->m_str[0];
    int mode = m_boxes[1]->boxMode;
    if (text != 0) {
        if (mode == -1)
            m_boxes[1]->Begin(3, message);
    } else {
        int fade = m_boxes[1]->fadeMode;
        if (mode != -1 && fade != 1 && fade != 2)
            m_boxes[1]->Fn418230();
    }

    for (i = 0; i < 6; i++)
        m_boxes[i]->Update(dt);
}

// cMenuBox::cMenuBox()  (OG 0x00417d10, 0x2b bytes) -- seed the mode word at +0x00 to 6, then clear the
// four parallel 9-slot arrays at +0x04, +0x28, +0x98 and +0xbc.
//
// NOT an eObjType-byval ctor: there is no `push K / mov ecx,esp / call 0x00401410` here and no vtable
// store -- cMenuBox is a plain 0x108-byte value type, and +0x00 is a mode int rather than a vptr.
//
// The OG walks ONE pointer (base +0x28) and reaches the other three arrays by constant displacement
// (-0x24, +0x70, +0x94), which is what four same-index arrays compile to.
cMenuBox::cMenuBox()
{
    overlayLayerForBankA = 6;
    int n = 0;
    do {
        overlaysA[n] = 0;
        shadowsA[n]  = 0;
        overlaysB[n] = 0;
        shadowsB[n]  = 0;
        n++;
    } while (n < 9);
}

// cMenuBox::Fn418230()  (OG 0x00418230, 0x26 bytes) -- PC-ONLY: the PS2 twin inlines this whole body,
// so there is no oracle name and the header's placeholder stands. Guard on the mode at +0x4c:
// -1 means "no box", so do nothing; otherwise mark +0x54 active, and for a non-zero mode also latch
// +0x60 from the global and kick off the shrink/grow animation.
void cMenuBox::Fn418230()
{
    int mode = boxMode;
    if (mode == -1)
        return;
    fadeMode = 1;
    if (mode != 0) {
        fadeMode = 1;
        timer = g_flt5611d0;
        SetUpShrinkGrow(1);
    }
}

// cMenuBox::Begin(eMenuBoxMode mode, void *arg)  (OG 0x00417e40, 0x188 bytes; PS2 0x00318a30, 420B)
// -- open the box in one of three modes, then hand the resulting (grab, param) pair to GrabOverlays and
// clip. Body-confirmed 1:1 against the twin, which names both previously-unrowed callees outright:
// 0x00419090 = GetMenuBoxPosAndSize (6 args, exact type pattern) and 0x004187f0 = SetClipWindow.
//
// ARM ORDER IS 3, 2, 1 -- the twin's source order, and it is also the PC's BODY LAYOUT order (case 3 is
// the dispatch fall-through, then 2, then 1). The PC dispatch is a `dec edx / jz` chain testing 1, 2, 3
// in ASCENDING order purely because `dec` is one byte; that test order is NOT the source order. Reading
// the chain as a switch(1,2,3) would have inverted the arms.
//
// `grab` and `param` are the two locals zeroed in the prologue (`xor eax,eax` / `xor ecx,ecx` before any
// call) and consumed by the single shared tail -- a mode outside 1..3 falls straight through with (0,0).
// Each arm sets `grab = 1` at its END (after SetUpShrinkGrow), which is why it materialises as a scratch
// `mov eax,1` per arm rather than one callee-saved register; the twin hoists it, MSVC duplicates it.
void cMenuBox::Begin(int mode, void *arg)
{
    // The two field stores come FIRST: the OG's `mov [esi+0x4c],edx` precedes its three zeroing xors,
    // and only then does it store +0x50. Declaring the locals ahead of the stores instead makes MSVC
    // read arg2 before arg1 and collapse the two zeros onto one register.
    boxMode = mode;
    owner = arg;
    int param = 0;
    int grab = 0;
    // The twin re-reads the field it just stored rather than using the parameter; MSVC CSEs it back to
    // the incoming register, so both forms produce the same `dec edx` chain.
    switch (boxMode) {
    case 3: {
        pendingStyle = 0;
        tabEnabledTarget = 0;
        GetMenuBoxPosAndSize(pendingStyle,
                             posTarget,
                             sizeTarget,
                             tabOriginTarget,
                             tabSizeTarget,
                             intTarget);
        timer = g_flt5611a0;
        fadeMode = 3;
        SetUpShrinkGrow(3);
        grab = 1;
        param = 0;
        break;
    }
    case 2: {
        pendingStyle = 0;
        tabEnabledTarget = 0;
        overlayLayerForBankA = 10;
        GetMenuBoxPosAndSize(pendingStyle,
                             posTarget,
                             sizeTarget,
                             tabOriginTarget,
                             tabSizeTarget,
                             intTarget);
        timer = g_flt5611a0;
        fadeMode = 3;
        SetUpShrinkGrow(3);
        grab = 1;
        param = 0;
        break;
    }
    case 1: {
        int a = ((cMenuItem *)arg)->f24;
        if (a == 0)
            pendingStyle = 3;
        // The OG loads the WHOLE dword, complements it, then tests bit 0 (`mov ecx,[ecx+0x218]` /
        // `not ecx` / `test cl,1`). Writing the equivalent `(x & 1) == 0` folds to a single
        // `test byte ptr [ecx+0x218],1` and loses three instructions -- the `~` is really in the source.
        // Fall-through arm is the 0 store, so `== 0` (not `!= 0`) is the tested form.
        else if ((~gTheGameManager.m_menuMgr->m_activePlayers & 1) == 0)
            pendingStyle = 0;
        else
            pendingStyle = 1;
        tabEnabledTarget = ((cMenuItem *)arg)->f20;
        overlayLayerForBankA = (a == 0) ? 7 : 6;
        GetMenuBoxPosAndSize(pendingStyle,
                             posTarget,
                             sizeTarget,
                             tabOriginTarget,
                             tabSizeTarget,
                             intTarget);
        timer = g_flt5611a0;
        fadeMode = 3;
        SetUpShrinkGrow(3);
        param = tabEnabledTarget;
        grab = 1;
        break;
    }
    }
    GrabOverlays(grab, param);
    SetClipWindow();
}

// cMenuBox::SetUpShrinkGrow(eMenuBoxFadeMode)  (OG 0x00418a10, 0x180 bytes; PS2 0x00319790) -- pick the
// target/current size pair and speed for the fade mode, then rate = (target - current) * speed. Modes 3/4 first
// snap a collapsed axis to its target; mode 3 also promotes the pending box state. Switch shape from the PS2
// twin; the 0.01f compare constant is inline there (literal-float-pool lever).
void cMenuBox::SetUpShrinkGrow(int mode)
{
    sPoint target;
    sPoint current;
    float speed;
    switch (mode) {
    case 1:
        target = sPoint(0.0f, tabSizeCur.y);
        current = tabSizeCur;
        speed = 1.0f / g_flt561170;
        break;
    case 2:
        target = sPoint(sizeCur.x, 0.0f);
        current = sizeCur;
        speed = 1.0f / g_flt56118c;
        break;
    case 3:
        if (sizeCur.y < 0.01f)
            sizeCur.x = sizeTarget.x;
        target = sizeTarget;
        current = sizeCur;
        speed = 1.0f / g_flt56118c;
        activeStyle = pendingStyle;
        posCur = posTarget;
        intCur = intTarget;
        tabEnabled = tabEnabledTarget;
        tabOriginCur = tabOriginTarget;
        break;
    case 4:
        if (tabSizeCur.x < 0.01f)
            tabSizeCur.y = tabSizeTarget.y;
        target = tabSizeTarget;
        current = tabSizeCur;
        speed = 1.0f / g_flt561170;
        break;
    default:
        return;
    }
    rate = target;
    rate.x -= current.x;
    rate.y -= current.y;
    rate *= speed;
}

// cMenuBox::GetNextMenuType(int&, int&)  (OG 0x00418fd0, 0xb3 bytes; PS2 0x00319df0) -- classify the menu
// manager's next menu (owner is the cMenuManager for this box mode) into a box style, and hand back its
// +0x1dc value. Shape from the PS2 twin's if-chain.
int cMenuBox::GetNextMenuType(int &type, int &arg)
{
    cMenuManager *menu = (cMenuManager *)owner;
    int next = menu->m_nextMenu;
    if (next >= 1 && next <= 0x22) {
        if (menu->m_activePlayers & 1)
            type = 0;
        else
            type = 1;
    } else if ((next >= 0x23 && next <= 0x28) || next == 0x29) {
        type = 2;
    } else if (next == 0x2b || next == 0x2d || next == 0x2e || next == 0x2f || next == 0x30) {
        type = 0;
    } else if (next == 0x2a) {
        type = 0;
    } else {
        type = -1;
    }
    arg = menu->m_unk1dc;
    return next;
}

// cMenuBox::SetClipWindow()  (OG 0x004187f0, 0x196 bytes; PS2 0x00319520) -- clip the menu, menu item or message
// box this box frames to the area inside the box's border.
void cMenuBox::SetClipWindow()
{
    sPoint topLeft = sizeCur;
    topLeft *= -0.5f;
    topLeft += posCur;
    sPoint bottomRight = topLeft;
    bottomRight += sizeCur;

    sPoint border;
    switch (activeStyle) {
    default:
        border = MenuBoxStandardBorderSize;
        break;
    case 3:
        border = MenuBoxViewPortBorderSize;
        break;
    case 2:
        border = MenuBoxPauseBorderSize;
        break;
    }
    topLeft += border;
    bottomRight -= border;

    switch (boxMode) {
    case 0: {
        cMenuManager *menu = (cMenuManager *)owner;
        menu->SetMenuClipWindow(topLeft, bottomRight);
        if (tabEnabled != 0) {
            sPoint tabTopLeft = tabOriginCur;
            sPoint tabBottomRight = tabTopLeft;
            tabBottomRight += tabSizeCur;
            menu->SetClipWindow(tabTopLeft, tabBottomRight);
        }
        break;
    }
    case 1:
    case 2:
        ((cMenuItem *)owner)->SetClipWindow(topLeft, bottomRight);
        break;
    case 3:
        ((cMessageBox *)owner)->SetClipWindow(topLeft, bottomRight);
        break;
    }
}

// cMenuBox::GetMenuBoxPosAndSize(int, sPoint&, sPoint&, sPoint&, sPoint&, int&)  (0x00419090, PS2 0x00319f30) -- where a box
// of this style goes and how big it is: the bounds of what it frames plus the border, and the same for the menu's tab.
// Returns 0 while the menu has no bounds yet.
int cMenuBox::GetMenuBoxPosAndSize(int style, sPoint &pos, sPoint &size, sPoint &tabPos, sPoint &tabSize, int &out)
{
    if (style != -1) {
        sPoint border;
        switch (style) {
        default:
            border = MenuBoxStandardBorderSize;
            break;
        case 3:
            border = MenuBoxViewPortBorderSize;
            break;
        case 2:
            border = MenuBoxPauseBorderSize;
            break;
        }

        sPoint topLeft(1.0f, 1.0f);
        sPoint bottomRight(0.0f, 0.0f);
        sPoint tabTopLeft(1.0f, 1.0f);
        sPoint tabBottomRight(0.0f, 0.0f);
        int hasTab = 0;
        switch (boxMode) {
        case 0: {
            cMenuManager *menu = (cMenuManager *)owner;
            if (menu->GetMenuBounds(topLeft, bottomRight) == 0)
                return 0;
            if (menu->m_unk1dc != 0) {
                hasTab = 1;
                menu->GetMenuTabBounds(tabTopLeft, tabBottomRight);
            }
            out = menu->m_unk1ec;
            break;
        }
        case 1:
        case 2: {
            cMenuItem *item = (cMenuItem *)owner;
            topLeft = item->boundsMin;
            bottomRight = item->boundsMax;
            if (item->f20 != 0) {
                hasTab = 1;
                tabTopLeft = item->bounds2Min;
                tabBottomRight = item->bounds2Max;
            }
            out = style == 3;
            break;
        }
        case 3:
            ((cMessageBox *)owner)->GetBounds(topLeft, bottomRight);
            out = 0;
            break;
        }

        topLeft -= border;
        bottomRight += border;
        pos = topLeft;
        pos += bottomRight;
        pos *= 0.5f;
        size = bottomRight;
        size -= topLeft;

        if (hasTab != 0) {
            tabPos = tabTopLeft;
            tabSize = tabBottomRight;
            tabSize -= tabPos;
            tabPos += MenuBoxTabOffset;
            tabSize.x -= MenuBoxTabOffset.x;
            tabPos.y -= MenuBoxTabBorderSize.y;
            tabSize += MenuBoxTabBorderSize;
            tabSize.y += MenuBoxTabBorderSize.y;
        } else {
            tabPos = sPoint(0.0f, 0.0f);
            tabSize = sPoint(0.0f, 0.0f);
        }
    } else {
        pos = sPoint(0.0f, 0.0f);
        size = sPoint(0.0f, 0.0f);
        tabPos = sPoint(0.0f, 0.0f);
        tabSize = sPoint(0.0f, 0.0f);
        out = 0;
    }
    return 1;
}

// cMenuBox::SetUpMenuBoxOverlays(int, const sPoint&, const sPoint&, int)  (0x00418ba0, PS2 0x003199a0) -- lay the nine
// pieces of the box, or of its tab, around the given point, each with its shadow. The pieces are, as in the texture
// records, the four corners clockwise from the top left, then the top, right, bottom and left edge, and the middle.
void cMenuBox::SetUpMenuBoxOverlays(int style, const sPoint &centre, const sPoint &size, int tab)
{
    sPoint corner;
    sPoint topLeft;
    cOverlay **overlays;
    cOverlay **shadows;
    int texture;
    if (tab != 0) {
        corner = MenuBoxTabCornerSize;
        overlays = overlaysB;
        shadows = shadowsB;
        topLeft = centre;
        texture = style == 1 ? 0xe0 : 0xd7;
    } else {
        switch (style) {
        default:
            corner = MenuBoxStandardCornerSize;
            break;
        case 3:
            corner = MenuBoxViewPortCornerSize;
            break;
        case 2:
            corner = MenuBoxPauseCornerSize;
            break;
        }
        overlays = overlaysA;
        shadows = shadowsA;
        topLeft = size;
        topLeft *= -0.5f;
        topLeft += centre;
        switch (style) {
        default:
            texture = 0xb3;
            break;
        case 3:
            texture = 0xce;
            break;
        case 2:
            texture = 0xc5;
            break;
        case 1:
            texture = 0xbc;
            break;
        }
    }

    float half = size.x * 0.5f;
    if (corner.x > half)
        corner.x = half;
    half = size.y * 0.5f;
    if (corner.y > half)
        corner.y = half;

    sPoint position(0.0f, 0.0f);
    sPoint partSize(0.0f, 0.0f);
    sPoint inner(size.x - corner.x * 2.0f, size.y - corner.y * 2.0f);
    sPoint shadowOffset = size;
    shadowOffset.x *= MenuBoxShadowOffsetMult.x;
    shadowOffset.y *= MenuBoxShadowOffsetMult.y;
    cOverlayTextureManager *textures = gTheGameManager.m_overlayTextureMgr;

    for (int i = 0; i < 9; i++, overlays++, shadows++) {
        switch (i) {
        case 1:
            position.x += size.x - corner.x;
            break;
        case 2:
            position.y += size.y - corner.y;
            break;
        case 3:
            position.x -= size.x - corner.x;
            break;
        case 4:
            position = topLeft;
            position.x += corner.x;
            partSize.x = inner.x;
            partSize.y = corner.y;
            break;
        case 5:
            position = topLeft;
            position.x += size.x - corner.x;
            position.y += corner.y;
            partSize.x = corner.x;
            partSize.y = inner.y;
            break;
        case 6:
            position = topLeft;
            position.x += corner.x;
            position.y += size.y - corner.y;
            partSize.x = inner.x;
            partSize.y = corner.y;
            break;
        case 7:
            position = topLeft;
            position.y += corner.y;
            partSize.x = corner.x;
            partSize.y = inner.y;
            break;
        case 8:
            position = topLeft;
            position += corner;
            partSize = inner;
            break;
        default:
            position = topLeft;
            partSize = corner;
            break;
        }

        (*overlays)->SetPosition(position);
        (*overlays)->SetSize(partSize);
        (*overlays)->props.texture = textures->m_tex[texture + i];
        (*overlays)->SetVisibility(1);
        if (intCur != 0)
            (*overlays)->SetAlpha(0xc8);
        else
            (*overlays)->SetAlpha(0xff);

        sPoint shadowPosition = position;
        shadowPosition += shadowOffset;
        (*shadows)->SetPosition(shadowPosition);
        (*shadows)->SetSize(partSize);
        (*shadows)->props.texture = textures->m_tex[texture + i];
        (*shadows)->SetVisibility(1);
    }
}

// The absolute value by clearing the sign bit, as the helpers in Car.cpp and ScMesh.cpp do. [inferred]
static inline float FloatAbs(float value)
{
    int magnitude = *(int *)&value & 0x7fffffff;
    return *(float *)&magnitude;
}

// cMenuBox::Update(float)  (0x00418280, PS2 0x00318f30) -- start an animation when the framed menu changes or the framed
// message box grows, then run the phases the frame reaches: tab closing (1), box closing (2), box opening (3), tab
// opening (4). The timer runs down over all four; each phase uses its share of the frame's time.
void cMenuBox::Update(float dt)
{
    if (boxMode == -1)
        return;

    if (boxMode == 0) {
        int next = GetNextMenuType(pendingStyle, tabEnabledTarget);
        if (next != cachedMenuType && gTheGameManager.m_menuMgr->m_selection != 0) {
            cachedMenuType = next;
            fadeMode = 1;
            timer = g_flt5611d0;
            SetUpShrinkGrow(1);
        }
    } else if (boxMode == 3 || boxMode == 2) {
        if (((cMessageBox *)owner)->m_str[0] != 0) {
            sPoint newPos;
            sPoint newSize;
            GetMenuBoxPosAndSize(pendingStyle, newPos, newSize, tabOriginTarget, tabSizeTarget, intTarget);
            sPoint pos;
            sPoint size;
            if (fadeMode == 0) {
                pos = posCur;
                size = sizeCur;
            } else {
                pos = posTarget;
                size = sizeTarget;
            }
            if (FloatAbs(pos.x - newPos.x) > 0.0001f || FloatAbs(pos.y - newPos.y) > 0.0001f
                || FloatAbs(size.x - newSize.x) > 0.0001f || FloatAbs(size.y - newSize.y) > 0.0001f) {
                posTarget = newPos;
                sizeTarget = newSize;
                timer = g_flt5611a0;
                fadeMode = 3;
                SetUpShrinkGrow(3);
            }
        }
    }

    timer -= dt;
    int oldFadeMode = fadeMode;
    float time;

    if (fadeMode == 1) {
        time = dt;
        if (timer < g_flt561188)
            time = timer - g_flt561188 + dt;
        if (tabEnabled != 0) {
            sPoint step = rate;
            step *= time;
            tabSizeCur += step;
            if (tabSizeCur.x < 0.0f)
                tabSizeCur.x = 0.0f;
            if (tabSizeCur.y < 0.0f)
                tabSizeCur.y = 0.0f;
            SetUpMenuBoxOverlays(activeStyle, tabOriginCur, tabSizeCur, 1);
        }
        dt -= time;
        if (timer <= g_flt561188) {
            fadeMode = 2;
            SetUpShrinkGrow(2);
        }
    }

    if (fadeMode == 2) {
        time = dt;
        if (timer < g_flt5611a0)
            time = timer - g_flt5611a0 + dt;
        if (activeStyle != -1) {
            sPoint step = rate;
            step *= time;
            sizeCur += step;
            if (sizeCur.x < 0.0f)
                sizeCur.x = 0.0f;
            if (sizeCur.y < 0.0f)
                sizeCur.y = 0.0f;
            SetUpMenuBoxOverlays(activeStyle, posCur, sizeCur, 0);
        }
        dt -= time;
        if (timer <= g_flt5611a0) {
            if (boxMode == 0) {
                if (GetMenuBoxPosAndSize(pendingStyle, posTarget, sizeTarget, tabOriginTarget, tabSizeTarget, intTarget) != 0) {
                    fadeMode = 3;
                    SetUpShrinkGrow(3);
                    ReturnOverlays();
                    GrabOverlays(pendingStyle != -1, tabEnabledTarget);
                }
            } else {
                Fn418260();
            }
        }
    }

    if (fadeMode == 3) {
        time = dt;
        if (timer < g_flt5611b0)
            time = timer - g_flt5611b0 + dt;
        if (activeStyle != -1) {
            sPoint step = rate;
            step *= time;
            sizeCur += step;
            SetUpMenuBoxOverlays(activeStyle, posCur, sizeCur, 0);
        }
        dt -= time;
        if (timer <= g_flt5611b0) {
            fadeMode = 4;
            SetUpShrinkGrow(4);
        }
    }

    if (fadeMode == 4) {
        time = dt;
        if (timer < 0.0f)
            time = dt + timer;
        if (tabEnabled != 0) {
            sPoint step = rate;
            step *= time;
            tabSizeCur += step;
            SetUpMenuBoxOverlays(activeStyle, tabOriginCur, tabSizeCur, 1);
        }
        if (timer <= 0.0f)
            fadeMode = 0;
    }

    if (oldFadeMode != 0)
        SetClipWindow();
}
