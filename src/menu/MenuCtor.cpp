// Menu.cpp, OBJECT-SIDE HEAD — cMenuManager's ctor / destructor / ??_G / InitialiseObject /
// ShutDownObject / GetObjectSize (OG 0x0041c310..0x0041c4d0). PS2 twin Menu.cpp / cMenuManager.
// Backend base.
//
// MOVED HERE FROM src/bonusgame/BonusgameAI.cpp AT t1233, WITH THE CLASS RENAMED. The bodies were
// reconstructed as cBonusAIObject and four of them were byte-DONE with green goldens; they are
// cMenuManager's. include/MenuCtor.h carries the three anchors that settle it — the other class's
// vtable does not point at any of them (only GetObjectSize is genuinely shared, an ICF fold of two
// classes that both measure 0x2b4), an eight-long order-preserving run against LR2.MAP's Menu.cpp
// .text order, and the field layout.
//
// ⛔ A GREEN GOLDEN COULD NOT SEE THIS. The codegen was right the whole time; only the class on it
// was wrong (t539: a golden validates the COMPOSITION of your names, not any one of them).
//
// WHY A SECOND FILE FOR ONE COMPILAND: src/menu/Menu.cpp declares a flat, non-polymorphic TU-local
// `struct cMenuManager`, and making it polymorphic to host these five virtual bodies would move
// every offset in that 1991-line file. Same split convention as FoyerCtor.cpp / NPCTextCtor.cpp /
// RaceControlCtor.cpp / WeaponsManagerCtor.cpp / LayerManagerCtor.cpp — and these five are the HEAD
// of Menu.cpp's .obj, so the split is at the right end.

#include "MenuCtor.h"

// cMenuManager::cMenuManager(sInitMenuManager*)  (OG 0x0041c310, 0xd6; PS2 @0x00296580, 0x124) -- cObject base
// with eObjType(9), every menu-state field to its idle default (no menu, nothing pending, all 3 players'
// worth of active-player bits = 3, highlight -1), then the 14 owned text strings and 18 item slots cleared.
#pragma auto_inline(off)
cMenuManager::cMenuManager(sInitMenuManager *init)
    : cObject(eObjType(9), init, 0), m_depth(0), m_currentMenu(-1), m_nextMenu(-1), m_selection(0),
      m_fadePhase(0), m_pendingAction(0), m_unk1dc(0), m_controlFlags(0), m_canCancel(0), m_unk1ec(0),
      m_saveLoadState(0), m_yesNoActive(0), m_yesNo(0), m_unk210(0), m_unk214(-1), m_activePlayers(3),
      m_nextActivePlayers(0), m_unk220(-1.0f), m_unk224(-1.0f), m_highlight(-1), m_numMenuOptions(0),
      m_overlay(0)
{
    int i;
    for (i = 0; i < 14; i++)
        m_text[i] = 0;
    for (i = 0; i < 18; i++)
        m_items[i] = 0;
}

// cMenuManager::~cMenuManager()  (OG 0x0041c420; PS2 __dt__12cMenuManagerFv @0x002966b0, 0x60) -- trivial:
// reinstate this class's vtable then chain to the cObject base dtor (tail call). The scalar deleting
// destructor ??_G (slot 0, 0x0041c400) wraps it.
cMenuManager::~cMenuManager()
{
}
#pragma auto_inline(on)

// cMenuManager::GetObjectSize()  (slot 20; OG 0x0041c3f0) -- the object's size.
//
// ⛔ THIS BODY IS AN ICF FOLD AND CANNOT NAME A CLASS BY ITSELF. cBonusAIObject is also 0x2b4 bytes, so
// its `mov eax,0x2b4; ret` folded onto this one; its vtable 0x00531fd4 reaches it at SLOT 21 while
// cMenuManager reaches it at SLOT 20. It is emitted here because this is the .obj it physically sits in
// (0x0041c3f0 is inside Menu.cpp's contribution, between the ctor and the ??_G).
int cMenuManager::GetObjectSize()
{
    return 0x2b4;
}

// cMenuManager::ShutDownObject()  (slot 7; OG 0x0041c4d0; PS2 ShutDownObject__12cMenuManagerFv @0x002967e0,
// 0x5c) -- release the 14 owned text-string handles at handles[] (+0x230), highest index first, then run
// the cObject base teardown.
void cMenuManager::ShutDownObject()   // = ShutDownObject (cObject vtable slot 7)
{
    cAIHandle **p = &handles[13];
    int n = 14;
    do {
        (*p)->Free();
        p--;
    } while (--n);
    cObject::ShutDownObject();
}

#include "Overlay.h"   // sTextStringProps + cOverlayManager::GetTextString (0x004b3470) + cTextString

// The overlay/text-string manager is an OBJECT AT 0x00655228, not a pointer to one -- the OG sets the
// receiver with `mov ecx,0x655228` (the immediate itself). Declared locally, as BuilderCommon.h /
// DemoMode.h / MenuItems.h each do.
extern cOverlayManager gOverlayMgr;   // 0x00655228

// cMenuManager::InitialiseObject()  (slot 4; OG 0x0041c430, 0x94; PS2 InitialiseObject__12cMenuManagerFv
// @0x00296710, 0xc8) -- run the cObject base init, build one sTextStringProps on the stack, and fill all 14
// owned handles at +0x230 with text strings created from it.
//
// SIZE 0x94 CONFIRMED: `ret` at 0x0041c4c3, twelve `90` bytes, ShutDownObject at 0x0041c4d0.
//
// *** THE ROW CALLED THIS A FLOOR ("reg-alloc + stack-struct floor") BUT RECORDED NO SCORE -- IT WAS NEVER
// ATTEMPTED. *** The "stack-descriptor" is a plain sTextStringProps and the "create loop" is the ordinary
// pointer-walk do/while this TU's own ShutDownObject already uses.
//
// FRAME ARITHMETIC IS EXACT AND IDENTIFIES BOTH LOCALS: `sub esp,0x3c` = 8 (an sPoint temp at S+0x8) +
// 0x34 (sizeof sTextStringProps at S+0x10). Nothing else.
//
// *** THIS SITE ASSIGNS **BOTH** PAIRS THROUGH THE ADDRESS-TAKEN TEMP, AND LEAVES p08 UNSET. *** Overlay.h
// records that the whole-pair-from-temp vs component-wise choice is MEASURED PER SITE (StateActive:
// p08+p18 via temp, p10 component; Initialise: p18 via temp, p10 component; Begin: both component). Here
// the listing shows `mov [tmp],imm; mov reg,[tmp]; mov [field],reg` for p10 AND p18, reusing the SAME
// 8-byte temp -- and +0x08/+0x0c are never written at all, so p08 is genuinely left uninitialised.
//
// THE HANDLES ARE cTextString*. MenuCtor.h models handles[] as `cAIHandle *` from an [inferred] view built
// off ShutDownObject alone; GetTextString's return type settles what they really are. NOT renamed here --
// ShutDownObject is byte-DONE against cAIHandle::Free, and the rule is to resolve an inferred view in place
// rather than rename byte-DONE source. Recorded, cast at the call site.
//
// ⭐ AND FOURTEEN TEXT STRINGS IS ITSELF EVIDENCE OF THE CLASS: src/menu/Menu.cpp's own view names five
// text lines at +0x254 and an overlay at +0x268. A bonus-game AI chaser owning fourteen text strings was
// the tell nobody read.
void cMenuManager::InitialiseObject()   // = InitialiseObject (cObject vtable slot 4)
{
    cObject::InitialiseObject();

    sTextStringProps props;
    sPoint t;

    // MEASURED: moving `props.f00 = 0;` to AFTER `props.p18 = t;` -- the obvious fix for the one remaining
    // ordering diff -- collapses the whole block: 90.0% -> 46.6%, CF 100% -> 66.7%, 40 insns -> 33. VC6
    // folds the two pair assignments together once f00 no longer separates them. Declaration order is
    // correct; the residual is scheduling, not source order.
    props.f00 = 0;
    props.f04 = -1;
    t.x = 0.0f;
    t.y = 0.0f;
    props.p10 = t;
    t.x = 1.0f;
    t.y = 1.0f;
    props.p18 = t;
    props.f20 = 0;
    props.f24 = 9;
    props.f28 = 1.0f;
    props.f2c = 0;
    props.f30 = 0;

    cAIHandle **p = &handles[0];
    int n = 14;
    do {
        *p = (cAIHandle *)gOverlayMgr.GetTextString(props, -1);
        p++;
    } while (--n);
}
