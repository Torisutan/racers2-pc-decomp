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

// cMenuBox::GrabOverlays(int a, int b)  (OG 0x00417fd0, 0x1e4 bytes; PS2 GrabOverlays__8cMenuBoxFii @0x00318be0)
// -- if either bank is requested, build a common sOverlayProps (all-zero geometry, unit scale @p18, colour
// 0xc8ffffff, layer field 7) and lazily fill each empty slot of the two 9-slot overlay banks: bank A (@this+0x4,
// requested by a) and its shadow B (@this+0x28); then bank A (@this+0x98, requested by b) and shadow B (@+0xbc).
// A-slots get SetLayer(*this) [bank1] / SetLayer(7) [bank2]; every shadow B-slot gets SetLayer(5) + a black
// half-alpha SetColour({0,0,0,0x80}). All overlays come from gOverlayManager.GetOverlay(props).
//
// REIMPLEMENTED (not blessed): behaviourally exact, 96.1% skel / 98% CF (base). Every branch, loop, call and
// field value matches; the residual is MSVC's exact scheduling of the sOverlayProps value-init "dance" -- the
// documented props-builder floor. LEVER captured: the sPoint pairs must be WHOLE-pair assignments from ONE
// reused, rebuilt `pt` temp (p10 as a whole pair, not component, jumped 77->94.7%); the tail colour f[10] is
// stored LAST. What remains is a zero-store encoding split (`mov [f],imm` vs `mov [f],ebx`) and the second
// pair batch's sub-instruction interleave, neither steerable from C. See DemoMode.cpp for the same idiom.
void cMenuBox::GrabOverlays(int a, int b)
{
    if (a != 0 || b != 0) {
        sOverlayProps op;
        *(int *)&op.f[10] = -1;
        *(int *)&op.f[11] = 0;
        ArrayConstruct((char *)&op + 0x30, 8, 2, TrivialElementCtor);
        sPoint pt;
        pt.x = 0.0f; pt.y = 0.0f;
        op.p08 = pt;
        op.p00 = pt;
        pt.x = 1.0f; pt.y = 1.0f;
        op.p18 = pt;
        pt.x = 0.0f; pt.y = 0.0f;
        op.p10 = pt;
        cBGRA propCol; propCol.b = 0xff; propCol.g = 0xff; propCol.r = 0xff; propCol.a = 0xc8;
        *(int *)&op.f[16] = 0;
        *(int *)&op.f[18] = 0;
        *(int *)&op.f[19] = 0;
        op.layer = 0;
        *(int *)&op.f[17] = 7;
        *(cBGRA *)&op.f[10] = propCol;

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
                    cBGRA c; c.b = 0; c.g = 0; c.r = 0; c.a = 0x80;
                    shadowsA[i]->SetColour(c);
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
                    cBGRA c; c.b = 0; c.g = 0; c.r = 0; c.a = 0x80;
                    shadowsB[i]->SetColour(c);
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
    // TWO SEPARATE EARLY RETURNS, not one combined `&&` guard: that is the twin's shape and it changes
    // the whole branch layout (a combined guard cost 24 CONTROL_FLOW diffs / CF 71%).
    cMenuManager *mm = gTheGameManager.m_menuMgr;
    if (m_field18 == 0)
        return;
    if (m_field1c == 0)
        return;
    {
        if (mm->m_currentMenu != m_field20) {
            m_field20 = mm->m_currentMenu;
            int idx = 3;
            cMenuItem **item = mm->m_items;
            int n = 0x12;
            do {
                cMenuItem *it = *item;
                if (it != 0 && it->enabled != 0 && it->f1c != 0) {
                    m_boxes[idx]->Begin(1, it);
                    idx++;
                }
                item++;
                n--;
            } while (n != 0);
            if (idx < 6) {
                do {
                    m_boxes[idx]->Fn418260();
                    idx++;
                } while (idx < 6);
            }
        }
        if (mm->m_nextMenu != m_field24) {
            m_field24 = mm->m_nextMenu;
            int i = 3;
            do {
                m_boxes[i]->Fn418230();
                i++;
            } while (i < 6);
        }
        if (mm->m_yesNoActive == 0) {
            if (m_boxes[2]->boxMode != -1)
                m_boxes[2]->Fn418260();
        } else if (m_boxes[2]->boxMode == -1) {
            m_boxes[2]->Begin(2, mm->m_yesNo);
        }
        cTextString *sec = gTheGameManager.m_secondaryMgr->m_messageBox->m_str[0];
        if (sec == 0) {
            int sel = m_boxes[1]->boxMode;
            int st  = m_boxes[1]->fadeMode;
            if (sel != -1 && st != 1 && st != 2)
                m_boxes[1]->Fn418230();
        } else if (m_boxes[1]->boxMode == -1) {
            m_boxes[1]->Begin(3, gTheGameManager.m_secondaryMgr->m_messageBox);
        }
        int k = 6;
        cMenuBox **b = m_boxes;
        do {
            (*b)->Update(dt);
            b++;
            k--;
        } while (k != 0);
    }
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
