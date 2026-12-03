// Menu.cpp — cMenuManager (front-end menu system). PS2 twin: Menu.cpp / cMenuManager (LR2.MAP).
// PC cluster anchored by FUN_0041dec0 = cMenuManager::CreateMenu(eMenuType,int) (PS2 @0x00298c60, 12220B):
// body-confirmed 2026-07-10 by (a) caller FUN_0041caf0 = cMenuManager::UpdateMenu(float,eMenuControllers,
// sEdgeControlData*,cSecondaryControls*) [PS2 0x2971d0], via cSecondaryControls::IsControllerActive/
// GetEdgeControlData; (b) the switch(eMenuType) 0x00..0x30 page-builder shape with the "Session" menu case
// matching PS2 CreateMenu; (c) this-field layout (depth +0x198, tab phase +0x1a8, highlight +0x228, 5-slot
// column array +0x230). NOTE: the earlier "= CreateMenuItems(eMenuMode)" label was WRONG — CreateMenuItems is
// the 64B PS2 fn @0x00296b50; corrected here. CreateMenu itself (~11KB switch) is NOT reconstructed and its floor claim is UNPROVEN -- the row was never compiled nor alignment-checked (status 0x0041dec0, ledger-fix 2026-10-16).
// LAYOUT: cMenuManager is defined ONCE in include/MenuCtor.h with named members (raw cleanup 27.11.2026).
// The byte-DONE bodies use members only; the F(offset) macro below survives solely for the still-floored
// CreateMenu / SelectMenuItem bodies. Member names are role-descriptive (PS2 carries none). Backend sp5/O2.

#include "MenuCtor.h"   // cMenuManager -- the ONE class definition (layout + every member), shared with MenuCtor.cpp

// cTextString (Overlay.cpp) — on-screen text widget; only SetFont is referenced here. Spine owner.
#include "Overlay.h"   // SetFont(cFont&); cFont stays incomplete here (only a pointer ref is formed)
extern cOverlayManager gOverlayMgr;   // 0x00655228 -- a STATIC OBJECT (`mov ecx,<imm>`), not a pointer
#include "PlayerName.h" // sPlayerName value type (SelectMenuItem case 0x1f name entry) — registered spine home
#include "Point.h"      // sPoint value type (StartYesNoSubMenu forwards it to cYesNo::Begin)
#include "Pause.h"      // cPauseMode g_pauseMode @0x679f88 (FinishMenu tail-calls CleanupPossiblePauseLock)
#include "MenuBox.h"   // cMenuBoxManager::Begin 0x004194c0 (plan row 0: was sMenuSecSub::Begin)

// cOverlay (Overlay.cpp) — the scrolling menu overlay held @cMenuManager+0x268. Spine def in Overlay.h.

#include "EdgeControlData.h"   // sEdgeControlData spine (16 bytes: 4 dword masks) -- needed COMPLETE
                                  // here: UpdateLeftRightMenuItems copies / zeroes a local one by value.

// cMenuItem — the menu-widget base held in cMenuManager::m_items[] (and m_yesNo). TU-local view of the
// Menu Items.cpp class (include/MenuItems.h models it non-polymorphically for that TU).
// VTABLE (vt_cMenuItem 0x00530200; cDial's 0x00530220 lists the six slots): 0 FindMenuItemBounds,
// 1 Initialise(cFont*), 2 ShutDown, 3 End, 4 Update(int&, const sEdgeControlData&), 5 SetClipWindow.
// FIELDS from the base ctor 0x004196f0 (zeroes +0xc/+0x14/+0x1c/+0x20/+0x24, id -> +0x10, +4/+8 = 0),
// Begin 0x00419740 (+0xc = 1) and End 0x00419760 (+0x10 = -1), SetClipWindow 0x00419a00 (two overlays
// at +4/+8), Initialise 0x00416b80 (font -> +0x18).
// ~cMenuItem (0x00419730, non-virtual, restores the base vtable) runs before delete.
struct cMenuItem {
    virtual void FindMenuItemBounds();                                // slot 0
    virtual void Initialise(void *font);                              // slot 1 (+0x04)
    virtual void ShutDown();                                          // slot 2 (+0x08) -- teardown vcall
    virtual void End();                                               // slot 3 (+0x0c) -- RemoveMenu vcall
    virtual int  Update(int *soundOut, const sEdgeControlData &edge); // slot 4 (+0x10) -- per-frame update
    virtual void SetClipWindow(const sPoint &mn, const sPoint &mx);   // slot 5 (+0x14)
    ~cMenuItem();                       // 0x00419730 (declared-only, non-virtual dtor)

    cOverlay *m_arrow[2];               // +0x04/+0x08  up/down arrow overlays
    int       m_active;                 // +0x0c  1 between Begin and End (0 = free slot)
    int       m_id;                     // +0x10  the item's key (-1 after End)
    int       m_wrap;                   // +0x14  ctor-zeroed; toggle/wrap selector
    void     *m_font;                   // +0x18  cFont* stored by Initialise
    int       m_flag1c;                 // +0x1c  transient flags, cleared by ctor/Begin/End
    int       m_flag20;                 // +0x20
    int       m_flag24;                 // +0x24
};

// Local view of cYesNo (the sub-menu owned @cMenuManager+0x20c; Begin forward call + its +0x48 answer).
// Named uniquely to avoid a spine dup with MenuItems.h's cYesNo (this TU doesn't include it).
struct sYesNoView : cMenuItem {
    char pad28[0x48 - 0x28];            // cYesNo fields this TU never touches
    int  m_value;                       // +0x48  the yes/no answer (GetYesNoValue)
    void Begin(int id, const sPoint &pos, int a, int b, int c, int d, int e, float f, int g, int h);  // 0x0041b0d0
};

// text-line widget cleared by RemoveMenu (cTextString::SetText(int,int,float) @0x4b3b10)
// Was a cTextString view of cTextString::SetText(int,int,float) 0x004b3b10 (Overlay.h, included above).  // 0x004b3b10
// (0x00427910, once viewed here as sSecMgr427910::RemoveSecondaryMenu, is cSecondaryManager::SetSoundSettings --
//  include/Secondaries.h -- and is now called on g_secondaryManager directly.)

// cMenuItemSub — the ubiquitous item @+0x20c uses a distinct dtor (FUN_0041b0c0 restores vtable @0x53025c
// then chains the cMenuItem base dtor).
struct cMenuItemSub : cMenuItem {
    ~cMenuItemSub();                    // FUN_0041b0c0 (declared-only, non-virtual dtor)
};

void operator delete(void *p);          // FUN_004a41b0
void *operator new(unsigned int n);     // FUN_004a4190

// Ubiquitous menu-item subclasses (local [inferred] names; distinguished by size + ctor). Each has an
// Initialise(cFont*) at vtable slot 1 (+4). cUbiqItemB is used for two slots (+0x270 and +0x20c).
// cUbiqItemA = cDial (ctor 0x00419c80, size 0x70; value float @+0x48 per include/MenuItems.h cDial).
struct cUbiqItemA : cMenuItem { cUbiqItemA(); char pad28[0x48 - 0x28]; float m_value; char pad4c[0x70 - 0x4c]; }; // ctor 0x419c80
struct cUbiqItemB : cMenuItem { cUbiqItemB(); char pad28[0x6c - 0x28]; };   // ctor 0x41b080 (= cYesNo::cYesNo)
struct cUbiqItemC : cMenuItem { cUbiqItemC(); char pad28[0x60 - 0x28]; };   // ctor 0x426430

// Secondary-only menu items. Most are the plain `new T(); Initialise(font)` form (one generic model here —
// per-slot size/ctor differ). cInlA/B/C model the 3 items whose ctor is
// INLINED (base-init 0x4196f0(-1) + field-zero + manual vtable store, in that order).
struct cSecItem : cMenuItem { cSecItem();  char pad28[0x88 - 0x28]; };

// Value views of the item classes the Get*Value family reads (offsets from include/MenuItems.h, each
// re-measured by the byte-matched getter that reads it):
struct cSliderView : cMenuItem {        // cSlider (items[3..6]); GetSliderValue 0x004237a0 reads +0x54
    char pad28[0x54 - 0x28]; float m_value;
};
struct cOnOffView : cMenuItem {         // cOnOff (items[7]); GetOnOffValue 0x004237e0 reads +0x48
    char pad28[0x48 - 0x28]; int m_state;
};
struct cNumberSelectView : cMenuItem {  // cNumberSelect (items[8]); GetNumberValue 0x00423840 reads +0x50
    char pad28[0x50 - 0x28]; int m_value;
};
struct cStringSelectView : cMenuItem {  // cStringSelect (items[9]); GetStringValue 0x00423870 reads +0x9c
    char pad28[0x9c - 0x28]; int m_selected;
};
struct cLeagueItemView : cMenuItem {    // items[17] (ctor 0x00416b20); UpdateDynamicMenuOptions reads +0x48
    char pad28[0x48 - 0x28]; int m_busy; // non-zero while the widget is still running
};
// The three inline-item "function tables" are the cOnOff / cNumberSelect / cStringSelect VTABLES --
// ORACLE-ATTESTED objects (__vt__6cOnOff, __vt__13cNumberSelect, __vt__13cStringSelect, all "found in
// Menu Items.cpp"), and MenuItems.h declares all three under exactly these names. They used to be spelled
// gSecVt1/2/3 here, which made 0x0052fafc two symbols (gSecVt3 + ControllerConfig.cpp's vt_cStringSelect).
// Renamed 2026-07-30 (alias closure). Kept as a local extern rather than #include "MenuItems.h": a
// same-name/same-type declaration is already ONE symbol, so the include buys no burn-down, and this TU has
// 31 goldens -- not worth the header-collision risk for zero gain.
extern int vt_cOnOff, vt_cNumberSelect, vt_cStringSelect;   // 0x530368 / 0x530350 / 0x52fafc

// The 3 inline-constructed items: plain structs (function table @+0), inline ctor emits base-init(-1) +
// field-zero + table store (last). Initialise is dispatched indirectly through the table (slot 1).
struct cInlItemBase { void BaseInit(int x); };   // base-init calls FUN_004196f0 (thiscall, declared-only; owned by MenuItems.cpp)
struct cInlA : cInlItemBase { void *tbl; char pad04[0x4c - 4]; cTextString *m_text; cInlA(); };   // cOnOff, 0x50
struct cInlB : cInlItemBase { void *tbl; char pad04[0x58 - 4]; cTextString *m_text; cInlB(); };   // cNumberSelect, 0x5c
struct cInlC : cInlItemBase { void *tbl; char pad04[0x98 - 4]; int m_count; int m_selected; cTextString *m_text;
                              char padA4[0xac - 0xa4]; cInlC(); };   // cStringSelect, 0xac
inline cInlA::cInlA() { BaseInit(-1); m_text = 0; tbl = &vt_cOnOff; }
inline cInlB::cInlB() { BaseInit(-1); m_text = 0; tbl = &vt_cNumberSelect; }
inline cInlC::cInlC() { BaseInit(-1); m_count = 0; m_selected = 0; m_text = 0; tbl = &vt_cStringSelect; }

// (The old sMenuSecSub view of g_secondaryManager->m_menuBox is gone: 0x004194f0 is cMenuBoxManager::End and
//  0x004194c0 cMenuBoxManager::Begin -- include/MenuBox.h -- both called on the typed member now.)

// cOverlayTextureManager (g_overlayTexMgr @0x554488). PS2-CONFIRMED (2026-07-19, by body: flag 0x10 guard +
// two UnloadTexture free-loops): FUN_00436070 = cOverlayTextureManager::RemoveMenuTextures(int) — real home
// include/OverlayTextures.h, defined in src/overlaytextures/OverlayTextures.cpp (byte-DONE). Local view kept
// (declared-only) per the cross-TU convention; link-symbol reconciliation to the home type is a phase0 task.
// The local cOverlayTexMgr view is retired: both calls go through the typed g_overlayTexMgr now.

// The receiver of 0x0040b840, taken on &props.rest[3]. NO row and NO oracle line -- ADDRESS-NAMED.
struct sMenuOvSub { void Init_40b840(); };            // 0x0040b840 (declared-only, thiscall no-arg)
// The 5-dword staging block the OG `rep movsd`-copies into props.rest[3..7].
struct sMenuOvStage { int a, b, c, d, e; };

// Menu font-manager pointer (cGameManager font slot @gTheGameManager+0xcc; +4/+8 hold two cFont*).
#include "Secondaries.h"   // g_secondaryManager @0x00554470 (this TU also includes it lower down, after
                          // the first use -- header guard makes the earlier include a no-op there)
#include "Font.h"   // g_legoFontMgr @0x005544c4
#include "OverlayTextures.h"   // g_overlayTexMgr @0x00554488

// Menu title/highlight colours (cBGRA dwords). Per-TU externs of the same globals LeagueTracks.h
// views -- PS2 symbols NiceRedColour / NiceBlueColour.
extern cBGRA g_niceRedColour;    // 0x00561714
extern cBGRA g_niceBlueColour;   // 0x00561238

// Menu fade half-period threshold (fade advances one phase each g_pt5_530284*g_half52f408 seconds).
extern float g_pt5_530284; // 0x00530284 (.data, = 0.5f)
extern float g_half52f408;       // 0x0052f408 (0.5f, shared pool const; per-TU extern per MenuItems.cpp)

// --- CreateMenu (0x0041dec0) support views/externs (2026-10-20 impl run) -------------------
// Unnamed-but-live pointer globals CreateMenu reads (planck9 TODO-3: writers unknown).
extern int *g_p53e3c0;    // 0x0053e3c0 -> 0x0055c4e4 (runtime-filled static buffer; 35 sites)
struct sS3bcView {        // *(0x0053e3bc) -> 0x00554528: object w/ widget slots at +0x20c..+0x214
    char pad0[0x20c];
    void *w20c, *w210, *w214;
};
extern sS3bcView *g_p53e3bc;    // 0x0053e3bc [inferred name: address-derived; struct layout from reads]
// MenuPos globals (LR2.MAP .rodata objects of Menu.cpp; PC values at these VAs):
extern int g_StandardMenuPos[2];        // 0x00561750/.54  {x,y}
extern int g_PauseMenuPos[2];           // 0x00561708/.0c
extern int g_SparkyFoyerMenuPos[2];     // 0x00561720/.24
extern int g_DefaultHelpTextOutMenuPos[2]; // 0x00561728/.2c
// 0x00561700 (the greyed-out colour) is ALREADY declared in this TU as `extern int DAT_00561700`
// (~line 1345). A second name for the same address would mint a second symbol, so CreateMenu's
// tail casts that declaration to cBGRA instead of adding one here.
extern float g_fM18_56123c;             // 0x0056123c (float -0.18f, .data)
// String24 default-name table = function-local static of case 0x0a (guard byte 0x00561248).
// 0x00519f5e = atexit-registration thunk inside the CRT band (declared-only, caller-cleanup).
// 0x00519f9f = 0x00519f70+0x2f, a 5-arg cdecl helper in the VENDORED blob (declared-only).
extern "C" void __cdecl crt_atexit_519f5e(void *);
extern "C" void __cdecl crt_519f9f(int a, int b, int c, void *src, void *dst);
// cApplication vtable local view: only slot 31 (+0x7c) is pinned for this TU. Slot 31 -> 0x00486a70
// (the mov eax,1 / ret ICF hub); LR2.MAP name IsNTSCBuild__12cApplicationCFv (Timing.cpp).
struct sApp31View {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}  virtual void v5() {}  virtual void v6() {}  virtual void v7() {}
    virtual void v8() {}  virtual void v9() {}  virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {} virtual void v14() {} virtual void v15() {}
    virtual void v16() {} virtual void v17() {} virtual void v18() {} virtual void v19() {}
    virtual void v20() {} virtual void v21() {} virtual void v22() {} virtual void v23() {}
    virtual void v24() {} virtual void v25() {} virtual void v26() {} virtual void v27() {}
    virtual void v28() {} virtual void v29() {} virtual void v30() {}
    int IsNTSCBuild() const;   // slot 31
};
extern "C" void *__cdecl GetApp_49a760();   // cApplication::GetApp (DONE, src/loadworld/LoadWorld.cpp)
// Widget Begin views (ledger ps2_name signatures; declared-only, cross-TU convention):
struct sSliderV   { void Begin(int,const sPoint&,float,float,String24*,int,int,float); };   // 0x0041a340
struct sDialV     { void Begin(int,const sPoint&,float,int,float); };                        // 0x00419cb0
struct sOnOffV    { void Begin(int,const sPoint&,int,int,int); };                            // 0x0041acd0
struct sNumSelV   { void Begin(int,const sPoint&,int,int,int,int); };                        // 0x0041b8a0
struct sStrSelV   { void Begin(int,const sPoint&,int*,int,int,int*,int,float,float,int); };  // 0x0041bc20
struct sCtlCfgV   { void Begin(int,const sPoint&,int,const void*,const void*,int); };        // 0x00415930
struct sLobbyV    { void Begin(int,const sPoint&,int); };                                    // 0x00425900
struct sLeagueV   { void Begin(int,const sPoint&,int); };                                    // 0x00416b90
struct sNameEntV  { void Begin(int,const sPoint&,unsigned short*,int); };                    // 0x00424430
struct sPostRaceV { void Begin(int,const sPoint&); };                                        // 0x00426460
struct sCarSelV   { void Begin(int,const sPoint&,float,int,int,int); int  AddCar(void *cc); void SetCurrCar(int); }; // 0x0042b7c0/.2b900/.2b920
struct sFigSelV   { void Begin(int,const sPoint&,float,int,int,int); void AddMiniFig(const void *charInfo); void SetCurrMiniFig(int); }; // 0x0042c510/.2c670/.2c6b0
struct sDemoTimer { void StartTimer(); };   // cDemoManager::StartTimer 0x00406d90 (DONE)
struct sCarLockV  { int IsCarUnlocked(int); };   // cCarLockData 0x0040b390 (REIMPLEMENTED)
struct sTrkLockV  { int IsTrackUnlocked(int,int); int IsBonusUnlocked(int,int); }; // 0x0040b0f0 / 0x0040b1b0
struct sNetCtlV   { void StartClient(); int NeitherServerNorClient(); };  // 0x004938f0 / 0x00493970 (DONE)
struct sCtlIfV    { int ReplayAllowed(); };      // cControlInterface::ReplayAllowed 0x004b9280 (DONE)
struct sSecCtl2V  { int IsControllerActive(int); };  // cSecondaryControls 0x0042b200 (DONE)

// (cMenuManager itself is defined in include/MenuCtor.h -- one definition for both TUs of this compiland.)

// ⛔⛔ CORRECTED AT t1233. This note used to read: "cMenuManager::ShutDownObject (PS2 0x002967e0, vtable
// slot 7) exists on PS2 but on PC it ICF-FOLDS to 0x0041c4d0, which is already reconstructed as
// cBonusAIObject::ShutDownObject in src/bonusgame/BonusgameAI.cpp ... Both this class's vtable slot 7
// and cBonusAIObject's point at the one folded function — do not reconstruct a second copy."
//
// **THERE IS NOTHING TO FOLD WITH.** cBonusAIObject's vtable is 0x00531fd4 and its slot 7 is 0x004a2fe0,
// i.e. cObject::ShutDownObject — it does not override slot 7 at all. 0x0041c4d0 is cMenuManager's outright,
// and so are the ctor 0x0041c310, the dtor 0x0041c420 + its ??_G 0x0041c400, and InitialiseObject
// 0x0041c430. All five were reconstructed under the wrong class and now live, correctly named, in
// **src/menu/MenuCtor.cpp** (view: include/MenuCtor.h), which carries the full evidence.
//
// The one body that IS genuinely ICF-folded between the two classes is GetObjectSize 0x0041c3f0 — both
// objects measure 0x2b4 — and even that is reached at SLOT 20 here and at SLOT 21 there. ⭐ A FOLDED LEAF
// IS THE ONE ADDRESS THAT CANNOT NAME A CLASS; locating a class from one is how this went wrong.

// cMenuManager::CreateSecondaryOnlyMenuItems()  (OG FUN_0041c890, 0x214; PS2 @0x00296df0, 880B) -- build the
// secondary-player-only menu items with the primary font (+8). Two counted loops of identical items plus a
// run of singly-constructed items; three of them have an INLINED ctor (base-init + field-zero + table store).
// REIMPLEMENTED floor 84.4% (base/pack/pack5/rtm all identical): STRUCTURALLY EXACT -- 186/186 insns,
// control-flow 100%. The only residual is a `this` register-role swap (OG holds `this` in ebp + the
// loop-counter/zero-const in ebx; VC6 does the reverse), the documented cMenuManager reg-alloc floor class.
void cMenuManager::CreateSecondaryOnlyMenuItems()
{
    void *font = (void *)((int *)g_legoFontMgr)[2];
    // loop A: 4 items @+0x278 (new 0x88, ctor 0x41a2f0)
    cMenuItem **p = &m_items[3];
    int i = 4;
    do {
        cSecItem *t = new cSecItem();
        *p = t;
        t->Initialise(font);
        p++;
        i--;
    } while (i != 0);
    // inlined item @+0x288 (new 0x50; field[0x13]=0; table 0x530368)
    cInlA *q1 = new cInlA();
    m_items[7] = (cMenuItem *)q1;
    ((cSecItem *)q1)->Initialise(font);
    // inlined item @+0x28c (new 0x5c; field[0x16]=0; table 0x530350)
    cInlB *q2 = new cInlB();
    m_items[8] = (cMenuItem *)q2;
    ((cSecItem *)q2)->Initialise(font);
    // inlined item @+0x290 (new 0xac; field[0x26/0x27/0x28]=0; table 0x52fafc)
    cInlC *q3 = new cInlC();
    m_items[9] = (cMenuItem *)q3;
    ((cSecItem *)q3)->Initialise(font);
    // out-of-line items @+0x294/+0x298/+0x29c/+0x2a0
    cSecItem *e4 = new cSecItem();
    m_items[10] = e4;
    e4->Initialise(font);
    cSecItem *e5 = new cSecItem();
    m_items[11] = e5;
    e5->Initialise(font);
    cSecItem *e6 = new cSecItem();
    m_items[12] = e6;
    e6->Initialise(font);
    cSecItem *e7 = new cSecItem();
    m_items[13] = e7;
    e7->Initialise(font);
    // loop B: 3 items @+0x2a4 (new 0x88, ctor 0x4258d0)
    cMenuItem **p2 = &m_items[14];
    int j = 3;
    do {
        cSecItem *t = new cSecItem();
        *p2 = t;
        t->Initialise(font);
        p2++;
        j--;
    } while (j != 0);
    // final item @+0x2b0 (new 0xc4, ctor 0x416b20)
    cSecItem *f = new cSecItem();
    m_items[17] = f;
    f->Initialise(font);
}

// cMenuManager::CreateUbiquitousMenuItems()  (OG FUN_0041c750, 0xba; PS2 @0x00296bd0, 340B) -- allocate and
// initialise the four always-present menu items (@+0x26c/+0x270/+0x274/+0x20c) with the primary font (+8).
// Each: `p = new T(); this->slot = p; p->Initialise(font)` (vtable slot 1).
void cMenuManager::CreateUbiquitousMenuItems()
{
    void *font = (void *)((int *)g_legoFontMgr)[2];
    cUbiqItemA *a = new cUbiqItemA();
    m_items[0] = a;
    a->Initialise(font);
    cUbiqItemB *b = new cUbiqItemB();
    m_items[1] = b;
    b->Initialise(font);
    cUbiqItemC *c = new cUbiqItemC();
    m_items[2] = c;
    c->Initialise(font);
    cUbiqItemB *d = new cUbiqItemB();
    m_yesNo = d;
    d->Initialise(font);
}

// cMenuManager::DestroyUbiquitousMenuItems()  (OG FUN_0041c810, 0x74; PS2 @0x00296d40, 152B) -- tear down
// the single always-present item @+0x20c (subclass dtor), then the 3 shared items @+0x274 (down-counted):
// each gets its virtual teardown (vtable slot 2), then delete + null.
void cMenuManager::DestroyUbiquitousMenuItems()
{
    if (m_yesNo != 0) {
        m_yesNo->ShutDown();
        delete (cMenuItemSub *)m_yesNo;
        m_yesNo = 0;
    }
    cMenuItem **p = &m_items[2];
    int i = 3;
    do {
        if (*p != 0) {
            (*p)->ShutDown();
            delete *p;
            *p = 0;
        }
        p--;
        i--;
    } while (i != 0);
}

// cMenuManager::DestroySecondaryOnlyMenuItems()  (OG FUN_0041cab0, 0x3f; PS2 @0x00297160, 108B) -- tear
// down the 15 secondary-player-only menu items @+0x2b0 (down-counted): run each item's virtual teardown
// (vtable slot 2), then delete it and null the slot.
void cMenuManager::DestroySecondaryOnlyMenuItems()
{
    cMenuItem **p = &m_items[17];
    int i = 15;
    do {
        if (*p != 0) {
            (*p)->ShutDown();
            delete *p;
            *p = 0;
        }
        p--;
        i--;
    } while (i != 0);
}

// Was `extern "C" float gFloat_52f2f0;`. Same SPELLING as LegoCar.cpp's, but C linkage made it a genuinely
// different symbol (`_gFloat_52f2f0` vs `?gFloat_52f2f0@@3MB`) -- ONE ADDRESS, ONE NAME, TWO SYMBOLS, which
// is exactly why this phase counts symbols and not names. Collapsed 2026-07-30.
extern float g_zero52f2f0;   // 0x0052f2f0 (= 0.0f; shared pool constant, see PoolConstants.h)

#define F(o)  (*(int *)((char *)this + (o)))

// cMenuManager::GetMaxTrackNameWidth(int, cTextString*)  (OG 0x00423100, 0xb6; PS2
// GetMaxTrackNameWidth__12cMenuManagerFiP11cTextString 0x2a0200) -- body-confirmed.
// Measure the widest track name: for each of the five worlds (or just `which`, when it is not -1), push
// each of that world's track-name string ids through the supplied cTextString and keep the largest
// rendered width (+0x250). World 0 has FOUR names starting at id 0x92; the others have five, based at
// 0x8d / 0x97 / 0x9c / 0xa1. `this` is deliberately unused -- see the declaration.
float cMenuManager::GetMaxTrackNameWidth(int which, cTextString *text)
{
    float widest = 0.0f;
    for (int world = 0; world < 5; world++) {
        if (which == -1 || which == world) {
            int count = 5;
            int base;
            switch (world) {
            case 1:  base = 0x8d; break;
            case 2:  base = 0x97; break;
            case 3:  base = 0x9c; break;
            case 4:  base = 0xa1; break;
            default: base = 0x92; count = 4;
            }
            for (int i = 0; i < count; i++) {
                text->SetText(base + i, 0, 0.0f);
                float w = text->cachedWidth;
                if (w > widest)
                    widest = w;
            }
        }
    }
    return widest;
}

// cMenuManager::GetMenuItem(eMenuItems)  (OG FUN_00420c80, 95B; [inferred])
// FLOOR: switch-table-form (OG direct jmp-table vs MSVC compressed two-level; invariant 5 backends).
int cMenuManager::GetMenuItem(int e)
{
    int span;
    switch (e) {
    case 0: case 1: case 2: case 7: case 8: case 9:
    case 10: case 11: case 12: case 13: case 17:
        span = 1; break;
    case 3:  span = 4; break;
    case 14: span = 3; break;
    default: return 0;
    }
    int end = span - 1 + e;
    if (e <= end) {
        cMenuItem **p = &m_items[e];
        do {
            if ((*p)->m_active == 0) {
                if (end < e) return 0;
                return (int)m_items[e];
            }
            e++; p++;
        } while (e <= end);
    }
    return 0;
}

// cMenuManager::SetActivePlayers(int)  (OG FUN_00422fd0, 26B; [inferred])
// Store v into the current per-page slot (array@0x54 stride 0x14 indexed by field_198) and field_218.
void cMenuManager::SetActivePlayers(int v)
{
    m_stack[m_depth - 1].activePlayers = v;
    m_activePlayers = v;
}

// cMenuManager::SetNextActivePlayers(int)  (OG FUN_00422ff0, 13B; [inferred])
void cMenuManager::SetNextActivePlayers(int v)
{
    m_nextActivePlayers = v;
}

// cMenuManager::FindNumMenuOptions()  (OG FUN_00423060, 45B; [inferred])
// Count how many of the 6 tab entries (@0x230, each a ptr) have a non-zero short at +4.
void cMenuManager::FindNumMenuOptions()
{
    m_numMenuOptions = 0;
    cTextString **p = &m_text[0];
    int n = 6;
    do {
        if ((*p)->text[0] != 0)
            m_numMenuOptions = m_numMenuOptions + 1;
        p++;
        n--;
    } while (n != 0);
}

// cMenuManager::GetParentMenuType()  (OG FUN_004231d0, 40B; [inferred])
// Return the parent menu's type when the parent shares the current menu's controller, else -1.
int cMenuManager::GetParentMenuType()
{
    int i = m_depth;
    if (i < 2)
        return -1;
    if (m_stack[i - 1].controller != m_stack[i - 2].controller)
        return -1;
    return m_stack[i - 2].type;
}

// cMenuManager::GetMenuBounds(sPoint&,sPoint&)  (OG FUN_00423090, 64B; [inferred, LR2.MAP])
int cMenuManager::GetMenuBounds(int *a, int *b)
{
    if (m_fadePhase == 1)
        return 0;
    a[0] = m_menuMin[0];
    a[1] = m_menuMin[1];
    b[0] = m_menuMax[0];
    b[1] = m_menuMax[1];
    return 1;
}

// cMenuManager::GetMenuTabBounds(sPoint&,sPoint&)  (OG FUN_004230d0, 45B; [inferred, LR2.MAP])
void cMenuManager::GetMenuTabBounds(int *a, int *b)
{
    a[0] = m_tabMin[0];
    a[1] = m_tabMin[1];
    b[0] = m_tabMax[0];
    b[1] = m_tabMax[1];
}

// TU-local view of the object table at g_secondaryManager+0x154, indexed by the menu-sound id: the entry
// is dispatched through VTABLE SLOT 13 (+0x34) with ZERO stack args.  The concrete class of the object at
// +0x154 is NOT attested (this body runs no type test -- TODO in
// docs/evidence/menu/evidence-00423000-PlayMenuSound-2026-10-16.md), so the view stays slot-named and
// declared-only.  The 13 leading dummy virtuals place the real method at +0x34; precedent
// src/weapons/WeaponSlizer.cpp:11-19 (cSlizerSoundSys), whose slot 13 preloads a sound bank.
struct sSndSlot154 {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {}
    virtual void s04() {} virtual void s05() {} virtual void s06() {} virtual void s07() {}
    virtual void s08() {} virtual void s09() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {}
    virtual void Slot34();   // vtable +0x34 = slot 13; __thiscall, ZERO stack args
};

// cMenuManager::PlayMenuSound(int)  (OG 0x00423000, 0x19; PS2 0x002A00B0 size 0x24 [LR2.MAP L16594]) --
// DEAD-`this` forwarder: index the object table at g_secondaryManager+0x154 by the sound id and make the
// one virtual call.  BOTH platforms overwrite their own receiver with the fetched table entry (PC
// `mov ecx,[ecx+eax*4+0x154]`, PS2 `lw a0,[v0+0x154]`), which is why the body never touches a member and
// why the row once looked ownerless.  PS2 slot +0x3c = PC +0x34 plus the gcc two-word vtable header.
void cMenuManager::PlayMenuSound(int s)
{
    ((sSndSlot154 *)g_secondaryManager->m_sounds[s])->Slot34();
}

// cMenuManager::IsOptionValid(int)  (OG FUN_00423020, 56B; [inferred])
int cMenuManager::IsOptionValid(int i)
{
    if (i >= 0 && i <= 5 &&
        m_text[i]->text[0] != 0 &&
        (i > 4 || m_optionDisabled[i] == 0))
        return 1;
    return 0;
}

// cMenuManager::GetGrannyMenuType()  (OG FUN_00423200, 40B; [inferred])
int cMenuManager::GetGrannyMenuType()
{
    int i = m_depth;
    if (i < 3)
        return -1;
    if (m_stack[i - 2].controller != m_stack[i - 3].controller)
        return -1;
    return m_stack[i - 3].type;
}

// cMenuManager::GetRootMenuType()  (OG FUN_00423230, 47B; [inferred])
// Walk the menu stack top-down; return the type of the first root record, else -1.
int cMenuManager::GetRootMenuType()
{
    int i = m_depth;
    while (i > 0) {
        i--;
        if (m_stack[i].isRoot != 0)
            return m_stack[i].type;
    }
    return -1;
}

// cMenuManager::ClearMenuStack()  (OG FUN_0041dd30, 30B; PS2 ClearMenuStack @0x298a80 -- body-identical).
// Pop menu-stack entries while the current top's field@0x60 is 0. (Was mislabeled [inferred]
// "PopEmptyStackEntries" / "no standalone symbol" -- corrected: ClearMenuStack IS a standalone PS2 symbol.)
void cMenuManager::ClearMenuStack()
{
    do {
        if (m_depth < 1)
            return;
        m_depth = m_depth - 1;
    } while (m_stack[m_depth].isRoot == 0);
}

// cMenuManager::PushMenu(eMenuType,eMenuControllers,int)  (OG FUN_0041dbf0, 208B; PS2 0x00298890, 324B) --
// push a new record onto the menu stack. Body-confirmed 1:1 against the PS2 twin, which also NAMES the
// callee: SaveMenuData__12cMenuManagerFv == PC 0x00422710 (was [inferred] here).
// The stack is an array of 5-dword (0x14) records based at this+0x58: +0x00 type, +0x04 controller,
// +0x08 the `a` flag, +0x0c cleared, +0x10 the carried focus. The `ctrl == -1` default reads +0x04 of the
// PARENT record -- that is the +0x48 base (0x58 - 0x14 + 0x04), i.e. inherit the caller's controller.
// Depth lives at +0x198 and is RELOADED on every use in the OG, so it is never cached in a local here.
// cMenuManager::PopMenu(int a, int b)  (OG 0x0041dcc0, 0x70 bytes, ends 0x0041dd2f; PS2 0x002989e0, 0x9c)
// — pop `b` levels off the menu stack. Refuses when the stack is shallower than `b`; when `a` is set the
// current menu's data is saved first. After popping, the "menu changed" pair is stamped (+0x1a8 = 1,
// +0x1ac = 0) exactly as PushMenu does, and the active-menu id (+0x1a0) is refreshed from the newly
// exposed stack entry — but only when that entry's +0x60 slot is clear; otherwise it is invalidated to -1.
//
// The depth at +0x198 is RE-READ after the SaveMenuData call rather than cached across it (the OG loads it
// at 0x0041dcc8 and again at 0x0041dcdd), because the call may change it.
void cMenuManager::PopMenu(int a, int b)
{
    if (m_depth < b)
        return;
    if (a != 0)
        SaveMenuData();
    m_depth = m_depth - b;
    m_fadePhase = 1;
    m_fadeTime = 0;
    if (m_depth > 0 && m_stack[m_depth].isRoot == 0)
        m_nextMenu = m_stack[m_depth - 1].type;
    else
        m_nextMenu = -1;
}

void cMenuManager::PushMenu(int type, int ctrl, int a)
{
    if (m_depth > 0)
        SaveMenuData();
    if (ctrl == -1 && m_depth > 0)
        ctrl = m_stack[m_depth - 1].controller;
    m_stack[m_depth].type = type;
    m_stack[m_depth].controller = ctrl;
    m_stack[m_depth].isRoot = a;
    m_stack[m_depth].item = 0;
    if (m_nextActivePlayers != 0)
        m_stack[m_depth].activePlayers = m_nextActivePlayers;
    else
        m_stack[m_depth].activePlayers = m_activePlayers;
    m_depth = m_depth + 1;
    m_fadePhase = 1;
    m_fadeTime = 0;
    m_nextMenu = type;
    m_nextActivePlayers = 0;
}

// cMenuManager::StartMenu(eMenuType,eMenuControllers)  (OG FUN_0041dd50, 40B; PS2 0x298ac0) -- reset the
// pending-cancel field(+0x19c=-1) and highlight(+0x1a4=0), then push the requested menu. On PS2 the whole
// stack-push is inlined; the PC build outlines it into PushMenu (0x41dbf0) and forwards (type,ctrl,1).
void cMenuManager::StartMenu(int type, int ctrl)
{
    m_currentMenu = -1;
    m_selection = 0;
    PushMenu(type, ctrl, 1);
}

// cMenuManager::FinishMenuMode(eMenuType)  (OG FUN_0041dd80, 0x23 bytes, ends 0x0041dda3 then THIRTEEN `90`)
// -- tear the current menu right down and open `type` from a clean stack: remove the live menu, empty the
// stack, then start the requested one with controller 0.
//
// `ret 4` = one argument, and both live call sites in this file already pass a menu type (`FinishMenuMode(1)`).
//
// ALL THREE CALLEES ARE ALREADY WRITTEN AND BANKED IN THIS TU (RemoveMenu 0x00420be0, ClearMenuStack
// 0x0041dd30, StartMenu 0x0041dd50), so nothing new is declared here.
//
// THE FIRST CALL LEAVES ecx ALONE: `push esi` / `mov esi,ecx` / `push 1` / `call` -- ecx is still the entry
// `this`, so RemoveMenu needs no reload, and only the two LATER calls re-load it with `mov ecx,esi`. That is
// the ordinary consequence of the first statement being a plain member call on `this`.
//
// StartMenu's arguments are pushed right-to-left (`push 0` then `push eax`), so the forwarded `type` is
// argument ONE and the literal 0 is the controller.
void cMenuManager::FinishMenuMode(int a)
{
    Method420be0(1);
    ClearMenuStack();
    StartMenu(a, 0);
}

// cMenuManager::RestartMenu(eMenuControllers,eMenuType)  (OG FUN_0041ddb0, 0x8c bytes; PS2 0x298ae0) -- unwind
// the menu stack back to the entry of the requested `type` (when type != -1, walking records of 0x14 stride
// down from depth@+0x198, bailing if a record's field@+8 is set), then re-arm the tab phase (+0x1a8=1,+0x1ac=0)
// and refresh the current-menu-type (+0x1a0)/highlight(+0x1a4). `ctrl` is unused. Body-confirmed == PS2.
void cMenuManager::RestartMenu(int ctrl, int type)
{
    if (type != -1) {
        int depth = m_depth;
        sMenuStackEntry *rec = &m_stack[depth - 1];
        int cur = rec->type;
        while (cur != type) {
            depth--;
            rec--;
            if (depth <= 0)
                return;
            if (rec[1].isRoot != 0)
                return;
            cur = rec->type;
        }
        m_depth = depth;
    }
    m_fadePhase = 1;
    m_fadeTime = 0;
    if (m_depth > 0) {
        int m = m_stack[m_depth - 1].type;
        m_selection = 0;
        m_nextMenu = m;
        return;
    }
    m_nextMenu = -1;
    m_selection = 0;
}

// cMenuManager::GetDialValue(int)  (OG FUN_00423770, 46B; ORACLE-NAMED t1076)
// cMenuManager::NotifyLoadSaveHasFinished(int)  (OG 0x00422620, 0xd5; PS2 0x0029F280 size 0x380
// [LR2.MAP L16585]) -- the yes/no answer to a save/load prompt has come back. Pick the record the menu
// stack is on, t = *[this + 0x44 + this[0x198]*0x14], and finish that menu.  Every arm ends with
// this+0x204 = 0; +0x1d8 = 4 belongs to the 0x2e path only.
//   t == 0x2e -> FinishMenu(1); [0x1d8] = 4; [0x204] = 0
//   t == 0x2b -> FinishMenuMode(1); [0x204] = 0
//   t == 0x2a -> switch ([0x204]): cases 1/3/4 -> granny(0x2e)&&res ? the 0x2e path
//                                        : root(0x2b)&&res ? FinishMenuMode(1) : PopMenu(1,1); [0x204] = 0
//                          case  2       -> res ? the 0x2e path : RestartMenu(0,0x19); [0x204] = 0
//   else      -> [0x204] = 0
// PC BEATS PS2: the PS2 twin INLINES RemoveMenu + the pop loop + the +0x19c..+0x1a8 stores in every arm
// (hence the 0x238 ratio, below this compiland band) and its 0x2a/else leg ends in an inlined SaveMenuData
// where PC factors a PopMenu(1,1) call -- PC's factoring into the byte-DONE FinishMenu/FinishMenuMode/
// PopMenu is what the bytes show, so PC wins (TODO in the packet).
// BYTE-CRITICAL: (a) the OUTER compare chain is emitted from the if/else-if ORDER 0x2a, 0x2b, 0x2e
// (`sub eax,2ah/jz`, `dec/jz`, `sub eax,3/jnz default`, `jmp 0x2e-arm`); (b) the INNER arm must be a real
// `switch` over cases 1..4 with 1/3/4 SHARING one body, so c2 builds the dense 4-entry jump table at
// 0x004226f8 (relocated operands) with the `dec/cmp 3/ja` guard pair, not a compare chain; (c) the
// argument is loaded TWICE -- once into EDI in the 1/3/4 arm (after the GetGrannyMenuType call) and once
// into EAX in the case-2 arm -- never hoisted above the switch, while `push edi` stays unconditional at
// entry (register reservation); (d) [0x1d8] = 4 sits BETWEEN the FinishMenu call and the [0x204] store.
// MSVC tail-shares three labels here: the 0x2b outer arm jumps INTO the root(0x2b) block, the 0x2e outer
// arm jumps INTO the granny block's body, and BOTH defaults land on the [0x204] store that follows
// RestartMenu.  Do not "clarify" that with extra temporaries -- it is the measured layout.
void cMenuManager::NotifyLoadSaveHasFinished(int result)
{
    int t = m_stack[m_depth - 1].type;
    if (t == 0x2a) {
        switch (m_saveLoadState) {
        case 1:
        case 3:
        case 4:
            if (GetGrannyMenuType() == 0x2e && result != 0) {
                FinishMenu(1);
                m_pendingAction = 4;
            } else if (GetRootMenuType() == 0x2b && result != 0) {
                FinishMenuMode(1);
            } else {
                PopMenu(1, 1);
            }
            m_saveLoadState = 0;
            break;
        case 2:
            if (result != 0) {
                FinishMenu(1);
                m_pendingAction = 4;
            } else {
                RestartMenu(0, 0x19);
            }
            m_saveLoadState = 0;
            break;
        default:
            m_saveLoadState = 0;
            break;
        }
    } else if (t == 0x2b) {
        FinishMenuMode(1);
        m_saveLoadState = 0;
    } else if (t == 0x2e) {
        FinishMenu(1);
        m_pendingAction = 4;
        m_saveLoadState = 0;
    } else {
        m_saveLoadState = 0;
    }
}

// Scan items[0..0] for one whose field@0x10 == key; return its field@0x48 (float), else default.
float cMenuManager::GetDialValue(int key)
{
    int i = 0;
    cMenuItem **p = &m_items[0];
    do {
        cUbiqItemA *item = (cUbiqItemA *)*p;
        if (item->m_id == key)
            return item->m_value;
        i++;
        p++;
    } while (i < 1);
    return g_zero52f2f0;
}

// cMenuManager::GetSliderValue(int)  (OG FUN_004237a0, 49B; ORACLE-NAMED t1076, by elimination)
// Scan items[3..6] for one whose field@0x10 == key; return its field@0x54 (float), else default.
float cMenuManager::GetSliderValue(int key)
{
    int i = 3;
    cMenuItem **p = &m_items[3];
    do {
        cSliderView *item = (cSliderView *)*p;
        if (item->m_id == key)
            return item->m_value;
        i++;
        p++;
    } while (i < 7);
    return g_zero52f2f0;
}

// cMenuManager::CanCancelMenu()  (OG FUN_0041de40, 41B; [inferred])
int cMenuManager::CanCancelMenu()
{
    if (m_canCancel != 0 && m_depth >= 2 && m_stack[m_depth - 1].isRoot == 0)
        return 1;
    return 0;
}

// Get*Value family — each scans one item category (a single-slot "loop") for field@0x10 == key and returns a
// stored value field, else 0. PS2-confirmed by body-compare (category start index + returned field offset).
// FLOOR: register-role swap — the OG hoists `key` into the callee-saved esi and keeps the item ptr in volatile
// ecx; MSVC/VC6 does the opposite here (item ptr -> esi) and rotates the loop. Not source- or backend-fixable
// (base/sp5/pack/pack5/rtm all ~41-46% skeleton). Functionally equivalent; recorded REIMPLEMENTED.
int cMenuManager::GetOnOffValue(int key)   // FUN_004237e0 (PS2 GetOnOffValue @0x2a0ae0; category idx 7, +0x48)
{
    int i = 7;
    cMenuItem **p = &m_items[7];
    do {
        cOnOffView *item = (cOnOffView *)*p;
        if (item->m_id == key) return item->m_state;      // id +0x10, value +0x48
        i++; p++;
    } while (i < 8);
    return 0;
}
int cMenuManager::GetYesNoValue(int key)   // FUN_00423810 (PS2 GetYesNoValue @0x2a0b20; category idx 1, +0x48)
{
    int i = 1;
    cMenuItem **p = &m_items[1];
    do {
        sYesNoView *item = (sYesNoView *)*p;
        if (item->m_id == key) return item->m_value;      // id +0x10, value +0x48
        i++; p++;
    } while (i < 2);
    return 0;
}
int cMenuManager::GetNumberValue(int key)  // FUN_00423840 (PS2 GetNumberValue @0x2a0b60; category idx 8, +0x50)
{
    int i = 8;
    cMenuItem **p = &m_items[8];
    do {
        cNumberSelectView *item = (cNumberSelectView *)*p;
        if (item->m_id == key) return item->m_value;      // id +0x10, value +0x50
        i++; p++;
    } while (i < 9);
    return 0;
}
int cMenuManager::GetStringValue(int key)  // FUN_00423870 (PS2 GetStringValue @0x2a0ba0; category idx 9, +0x9c)
{
    int i = 9;
    cMenuItem **p = &m_items[9];
    do {
        cStringSelectView *item = (cStringSelectView *)*p;
        if (item->m_id == key) return item->m_selected;   // id +0x10, value +0x9c
        i++; p++;
    } while (i < 10);
    return 0;
}

// cMiniFigSelect's GetMiniFigInfo(sCharacterInfo&) -- 0x0042ca10, ANOTHER compiland (LR2.MAP L18258,
// "Select Racer.cpp"; byte-DONE as cMiniFigSelect::GetMiniFigInfo at src/selectracer/SelectRacer.cpp:26).
// __thiscall, ONE stack arg, RET 4 measured at 0x0042ca3f (the callee cleans), which is what lets this
// body's found-path epilogue pop EDI/ESI correctly after the call.  Local declared-only view avoids a
// SelectRacer.h edge into Menu.cpp, the same way cCarSelectView, sCtrlCfgMenuItem and cNameEntryView
// below avoid theirs.
struct cMiniFigSelectView { int GetMiniFigInfo(void *info); };   // 0x0042ca10

// cMenuManager::GetMiniFigInfo(int,sCharacterInfo&)  (OG 0x004238a0, 0x38, 22 insns; PS2
// GetMiniFigInfo__12cMenuManagerFiR14sCharacterInfo 0x2a0be0 size 0x4c [LR2.MAP L16613]) -- the
// single-slot (i = 0xa, bound 0xb) form of the +0x26c item-scan family: find the items[10] slot
// (this+0x294) whose id (+0x10) matches `key` and ask the item for its character record; the value this
// returns is WHAT THE CALLEE returns (EAX survives the call), -1 when nothing matched.  PC reads the id
// at +0x10, the PS2 twin at +0xc -- the same 4-byte delta the GetNameEntryString packet attests; PC wins.
// BYTE-CRITICAL 1 -- the sentinel is LOOP-CARRIED, not a trailing `return -1;`.  Writing the found arm as
// `return item->GetMiniFigInfo(info);` lets MSVC constant-propagate `result` away and sink its 3-byte
// `or eax,0xffffffff` (0x004238a6, BEFORE the loop) into the not-found block: 39.0% skeleton / 39.0%
// register-normalized / 100% control flow, INVARIANT across pack, sp5, base, pack5, rtm and the
// sp5fe-pack diagnostic, across /O1 /O1s /O2s /O2i /Oy- /Og- /G6 /Og /Ot, and across every loop shape
// tried (do/while, for, index vs pointer, inline vs named temp, declaration order).  Sinking it also
// rotates the WHOLE allocation, because EAX then becomes free for the scan cursor: ours was
// ESI=key/EDX=i/EAX=p against the OG's EDI=key/ESI=i/EDX=p/EAX=result.  Assigning the call result to
// `result` inside the loop makes EAX loop-carried, which forces the cursor into EDX and reproduces the
// OG register roles and the OR-before-loop position exactly.
// BYTE-CRITICAL 2 -- the two epilogues (POP EDI/POP ESI/RET 8 at 0x004238c4 and 0x004238d3) are the
// loop-exhaustion exit and the tail-duplicated `break` exit; both are the same 5 bytes, so the shape
// above keeps them, and the pops only land right because the callee cleans its single argument (RET 4).
// BYTE-CRITICAL 3 -- the -1 is LOAD-BEARING: the only caller, cMenuManager::SaveMenuData at 0x00422a07,
// stores the returned int (including -1) into gpGameData[EDI*4 + 0x7f8c], so it must not be simplified.
int cMenuManager::GetMiniFigInfo(int key, void *info)
{
    int result = -1;
    int i = 0xa;
    cMenuItem **p = &m_items[10];
    do {
        cMenuItem *item = *p;
        if (item->m_id == key) {
            result = ((cMiniFigSelectView *)item)->GetMiniFigInfo(info);
            break;
        }
        i++; p++;
    } while (i < 0xb);
    return result;
}

// cCarSelect's GetCCData(sBrickCreationWrapper*&) -- 0x0042bc90, ANOTHER compiland (LR2.MAP L18243,
// Select Car.cpp; byte-DONE as src/selectcar/goldens/cCarSelect.GetCCData.match).  __thiscall, ONE stack
// arg, RET 4 (the callee cleans).  Local declared-only view avoids a SelectCar.h edge into Menu.cpp, the
// same way sCtrlCfgMenuItem and cNameEntryView below avoid theirs.
struct cCarSelectView { int GetCCData(void *out); };   // 0x0042bc90

// sBrickCreationWrapper as this body needs it: an OPAQUE 756-byte value so the fill is a STRUCT
// ASSIGNMENT and MSVC 6.0 emits `mov ecx,0xbd / rep movsd` instead of a memcpy call.  The size is
// attested twice: include/BrickBuilder.h:124 ("0x2f4 bytes") and the PS2 bank stride of 0xbd ints.
struct CCWrap756 { char b[0x2f4]; };                   // sBrickCreationWrapper

// cMenuManager::GetCCData(int,sBrickCreationWrapper&)  (OG 0x004238e0, 0x52; PS2 0x002A0C30 size 0xf4
// [LR2.MAP L16614]) -- the single-slot (i = 0xb, bound 0xc) form of the +0x26c item-scan family: find the
// items[11] slot (this+0x298) whose id (+0x10) matches `key`, ask the item for its brick-creation wrapper,
// and -- only if the callee handed one back -- copy all 756 bytes into `out`.  Returns the CALLEE's int on
// the found path (EAX survives the call; the found-but-null path re-joins the epilogue at 0x00423903 and
// returns it too) and 0, NOT -1, when nothing matched -- contrast the byte-DONE sibling GetMiniFigInfo,
// which returns -1.  PS2 unrolls the 93-dword copy where PC emits one rep movsd; explained, not hidden.
// BYTE-CRITICAL: the wrapper temp MUST be placed by the compiler in the DEAD ARGUMENT SLOT [esp+0xc] (the
// key is dead after the comparison) -- OG `lea eax,[esp+0xc]` + `mov [esp+0xc],0` + `mov esi,[esp+0xc]`.
// A separately-allocated local forces `sub esp,4` and moves three accesses plus the frame length.  Keep the
// temp inside the if-arm.  ONE `return r;` only: two of them tail-duplicate instead of merging.
int cMenuManager::GetCCData(int key, CCWrap756 &out)
{
    int i = 0xb;
    cMenuItem **p = &m_items[11];
    do {
        cMenuItem *item = *p;
        if (item->m_id == key) {
            CCWrap756 *w = 0;
            int r = ((cCarSelectView *)item)->GetCCData(&w);
            if (w != 0)
                out = *w;                       // 0xbd dwords = 756 B, rep movsd
            return r;
        }
        i++; p++;
    } while (i < 0xc);
    return 0;
}

// The controller-config menu items (the +0x2a0 array) expose GetMapping (cControllerConfig::GetMapping
// 0x00416a80, thiscall). Local view avoids coupling ControllerConfig.h into Menu.cpp.
struct sCtrlCfgMenuItem : cMenuItem {
    char pad28[0x148 - 0x28];
    int  m_type;                        // +0x148  0xe = a controller-config item (GetControllerConfigMapping)
    void GetMapping(void *out);         // 0x00416a80
};

// cNameEntry's GetName() (0x00425460, PS2 0x320cc0) is a declared-only leaf for this caller; a TU-local
// element view avoids coupling NameEntry.h into Menu.cpp (same precedent as sCtrlCfgMenuItem above).
struct cNameEntryView { unsigned short *GetName(); };   // 0x00425460 cNameEntry::GetName (PS2 0x320cc0)

// cMenuManager::GetControllerConfigMapping(int, sLegoControllerMappings&)  (OG FUN_00423980, 0x4b; PS2
// GetControllerConfigMapping__12cMenuManagerFiR23sLegoControllerMappings 0x2a0d90) -- find the +0x2a0 item
// whose id (+0x10) matches `key`; if it is a controller-config item (type +0x148 == 0xe) fill the mapping
// out-struct via GetMapping and return 1, else 0. Returns 1 when nothing matched.
int cMenuManager::GetControllerConfigMapping(int key, void *out)
{
    int i = 0xd;
    cMenuItem **p = &m_items[13];
    do {
        sCtrlCfgMenuItem *item = (sCtrlCfgMenuItem *)*p;
        if (item->m_id == key) {
            if (item->m_type == 0xe) {
                item->GetMapping(out);
                return 1;
            }
            return 0;
        }
        i++; p++;
    } while (i < 0xe);
    return 1;
}

// cMenuManager::GetNameEntryString(int, unsigned short*&)  (OG FUN_00423940, 0x3e; PS2
// GetNameEntryString__12cMenuManagerFiRPUs 0x2a0d30) -- scan the items[12] slot (this+0x29c) for the item
// whose id (+0x10) matches `key`; store its GetName() string through the out-reference and return
// (string != 0), else 0.  NOTE: the declaration spells the 2nd param `unsigned short **out`; the oracle
// spells it `unsigned short *&`.  MSVC 6.0 mangles T** and T*& identically and both emit the same
// `MOV [ECX],EAX` -- leaving ** here is intentional, do NOT "fix" it to &*.
// BYTE-CRITICAL: PC computes the bool from the LOCAL string pointer (XOR/TEST/SETNZ DL fire BEFORE the
// out-store at 0x00423976); the PS2 twin RE-READS *out instead -- PC wins, so `return *out != 0` diverges.
int cMenuManager::GetNameEntryString(int key, unsigned short **out)
{
    int i = 0xc;
    cMenuItem **p = &m_items[12];
    do {
        cMenuItem *item = *p;
        if (item->m_id == key) {
            unsigned short *s = ((cNameEntryView *)item)->GetName();
            *out = s;
            return s != 0;
        }
        i++; p++;
    } while (i < 0xd);
    return 0;
}

// cMenuManager::StartYesNoSubMenu(const sPoint&, int, int, int, int, int)  (OG FUN_00423640, 0x59; PS2
// StartYesNoSubMenu__12cMenuManagerFRC6sPointiiiii 0x2a0880) -- unless a yes/no sub-menu is already up
// (+0x208), open the owned cYesNo (+0x20c) at `pt` (id -1, scale 0.8, flags 1,1) and latch the active
// (+0x208) and dirty (+0x1e4) flags.
void cMenuManager::StartYesNoSubMenu(void *pt, int a, int b, int c, int d, int e)
{
    if (m_yesNoActive == 0) {
        ((sYesNoView *)m_yesNo)->Begin(-1, *(const sPoint *)pt, a, b, c, d, e, 0.8f, 1, 1);
        m_yesNoActive = 1;
        m_yesNoDirty = 1;
    }
}

// cMenuManager::FindMenuMaxStringWidth(float,float)  (OG FUN_00423540, 84B; [inferred, LR2.MAP])
// Max over the 8 tabs of the (active) tab's width@0x250, tab 6 scaled by a, tab 7 by b.
float cMenuManager::FindMenuMaxStringWidth(float a, float b)
{
    float mx = 0.0f;
    int i = 0;
    do {
        cTextString *tab = m_text[i];
        if (tab->text[0] != 0) {
            float w = tab->cachedWidth;
            if (i == 6)
                w = w * a;
            else if (i == 7)
                w = w * b;
            if (mx < w)
                mx = w;
        }
        i++;
    } while (i < 8);
    return mx;
}

// cMenuManager::SetControlsActive(int)  (OG 0x00422f50, 68B) -- NAME ATTESTED 2026-07-29: was the
// invented placeholder `SetFlag1e0_0`. The PS2 twin of cMenuManager::UpdateDynamicMenuOptions
// (0x0029fb40) calls SetControlsActive__12cMenuManagerFi at exactly this call site.
// **ARM ORDER IS LOAD-BEARING — DO NOT NORMALISE TO `if (p2 == 0)` FIRST.** The OG branches `jz` and keeps
// the SET arm out-of-line, so the `!= 0` arm must be written first; the `== 0`-first form scores
// 61.9/CF 85.7 against 76.2/CF 100.0 for this one (measured 24h, sp5). Same shape as SetWaitForKeyPress 0x00422fa0.
// Residual: the OG materialises the -1 argument as `or eax,-1` + `push eax` where VC6 emits the 2-byte
// `push -1`; that is a constant-materialisation difference, not an arm-order one.
void cMenuManager::SetControlsActive(int p2)
{
    unsigned u;
    if (p2 != 0)
        u = m_controlFlags & 0xfffffffe;
    else
        u = m_controlFlags | 1;
    m_controlFlags = u;
    if (m_depth == 0) {
        Update235a0(-1, 1);
        return;
    }
    Update235a0(m_stack[m_depth - 1].item, 1);
}

// cMenuManager::SetWaitForKeyPress(int)  (OG FUN_00422fa0, 44B; PS2 0x002A0000, 128B)
// NAME ATTESTED t647: was the invented placeholder `SetFlag1e0_1`. The PS2 body sets/clears BIT 1 of
// member 0x1e0 from the parameter (`ori 2` / `addiu -3`) and is then followed by an INLINED copy of the
// attested SetControlsActive (PS2 0x0029FFA0) whose leading branch is `bne` where the standalone is
// `beq` -- i.e. the inverted condition, exactly our `SetControlsActive(p2 == 0)`. That inlining is also
// why the raw ratio 0x2c/0x80 = 0.344 sits under the band: subtracting the inlined 0x58 leaves 0x28 of
// its own code against our 0x2c, a ratio of 1.10. The pair is adjacent in the same order on both
// platforms (PS2 0x0029FFA0 then 0x002A0000; PC 0x00422f50 then 0x00422fa0).
// **ARM ORDER IS LOAD-BEARING — DO NOT NORMALISE TO `if (p2 == 0)` FIRST.** The OG falls through to the
// SET arm (`test eax,eax` / `jz` / `or edx,2`), so the `!= 0` arm must be written first; the `== 0`-first
// form scores 21.4/CF 75.0 against 28.6/CF 100.0 for this one (measured 24g, sp5).
// Residual is the eax/edx role swap: the OG parks the param in eax and the flag in edx, we do the reverse,
// which also flips who gets the 2-byte `or al,2` / `and al,253` accumulator forms. Not source-steerable.
void cMenuManager::SetWaitForKeyPress(int p2)
{
    unsigned u;
    if (p2 != 0)
        u = m_controlFlags | 2;
    else
        u = m_controlFlags & 0xfffffffd;
    m_controlFlags = u;
    SetControlsActive(p2 == 0);
}

// cMenuManager::FixUpFonts()  (OG FUN_0041c6d0, 56B; PS2 cMenuManager::FixUpFonts() @0x00296ab0, 148B)
// Re-apply the menu fonts to each of the 14 tab-text-string widgets @+0x230: tab 6 gets the font
// manager's secondary font (+4), every other tab gets the primary font (+8). Skip empty tab slots.
void cMenuManager::FixUpFonts()
{
    void *fontA = (void *)((int *)g_legoFontMgr)[2];   // +8 (primary)
    void *fontB = (void *)((int *)g_legoFontMgr)[1];   // +4 (tab 6)
    int i = 0;
    do {
        void *font = (i == 6) ? fontB : fontA;
        cTextString *tab = m_text[i];
        if (tab != 0)
            tab->SetFont(*(cFont *)font);
        i++;
    } while (i < 0xe);
}

// cMenuManager::ModeShutDown(eMenuMode)  (OG FUN_0041c680, 74B; PS2 cMenuManager::ModeShutDown(eMenuMode)
// @0x00296a40, 108B) -- tear down the active menu mode: free the scrolling overlay @+0x268, shut down the
// secondary-manager sub-object (@*(0x554470)+0x84), run the per-mode teardown dispatch, then drop the
// mode's overlay-texture fonts on g_overlayTexMgr (@0x554488).
void cMenuManager::ModeShutDown(int mode)
{
    cOverlay *ov = m_overlay;
    if (ov != 0) {
        ov->Free();
        m_overlay = 0;
    }
    g_secondaryManager->m_menuBox->End();
    DestroyMenuItems(mode);
    g_overlayTexMgr->RemoveMenuTextures(mode);
}

// cMenuManager::CreateMenuItems(eMenuMode)  (OG FUN_0041c710, 0x1b + pad; PS2 @0x00296b50, 64B) -- build
// the always-present (ubiquitous) menu items, plus the secondary-player-only items in mode 0.
void cMenuManager::CreateMenuItems(int mode)
{
    CreateUbiquitousMenuItems();
    if (mode == 0)
        CreateSecondaryOnlyMenuItems();
}

// cMenuManager::DestroyMenuItems(eMenuMode)  (OG FUN_0041c730, 0x1b + pad; PS2 @0x00296b90, 52B) -- mirror
// of CreateMenuItems: destroy the secondary-only items first (mode 0), then the ubiquitous items.
void cMenuManager::DestroyMenuItems(int mode)
{
    if (mode == 0)
        DestroySecondaryOnlyMenuItems();
    DestroyUbiquitousMenuItems();
}

// cMenuManager::Method420be0(int)  (OG FUN_00420be0, 156B) -- RemoveMenu: on p2==0 run the state-conditional
// teardown for menu states {0xd,0xe,0x27,0x26}, else save menu data; then reset the 14 update slots, clear the
// 14 text lines, hide the scrolling overlay (+0x268), and teardown (slot 3) each of the 18 item widgets (+0x26c).
void cMenuManager::Method420be0(int p2)
{
    if (p2 != 0) {
        SaveMenuData();
    } else {
        int st = m_currentMenu;
        if (st == 0xd || st == 0xe || st == 0x27 || st == 0x26)
            g_secondaryManager->SetSoundSettings();   // 0x00427910 (was the [inferred] view sSecMgr427910::RemoveSecondaryMenu)
    }
    int i;
    for (i = 0; i < 0xe; i++)
        Update235a0(i, 0);
    cTextString **t = &m_text[0];
    for (i = 0xe; i != 0; i--) {
        (*t)->SetText(-1, 0, 0.0f);
        t++;
    }
    cOverlay *ov = m_overlay;
    if (ov != 0)
        ov->SetVisibility(0);
    cMenuItem **p = &m_items[0];
    for (i = 0x12; i != 0; i--) {
        if (*p != 0)
            (*p)->End();
        p++;
    }
}

// cMenuManager::FinishMenu(int)  (OG FUN_0041de70, 69B; PS2 0x298bc0) -- remove the current menu, optionally
// clear the whole stack, reset the tab phase(+0x1a8=1,+0x1ac=0)/current-menu-type(+0x1a0=-1), then release any
// pause lock. On PS2 the stack-clear is inlined as a pop-loop; the PC build outlines it into ClearMenuStack.
// (Was mislabelled [inferred] "Reset" -- confirmed FinishMenu via the CleanupPossiblePauseLock tail-call.)
void cMenuManager::FinishMenu(int p2)
{
    Method420be0(1);
    if (p2 != 0)
        ClearMenuStack();
    m_fadePhase = 1;
    m_fadeTime = 0;
    m_nextMenu = -1;
    g_pauseMode.CleanupPossiblePauseLock();
}

// ===========================================================================
// cMenuManager::SelectMenuItem()  (OG FUN_00420d30, 0x16f5=5877B; PS2 SelectMenuItem @0x0029be40, 13348B).
// The front-end menu-action state machine. Given the current menu page (outer switch on the tab type stored
// @this + depth*0x14 + 0x44, values 0x00..0x30 -> a DIRECT jmp[eax*4] table) and the highlighted item value
// (inner switch @this + depth*0x14 + 0x50, values 0..5), dispatch the menu transition: PushMenu / PopMenu /
// RestartMenu / Reset, the story/adventure hooks, network host/join start-stop, save-game, player-name entry,
// and the car-colour (CC) picker. Body-confirmed vs PS2 SelectMenuItem (identical nested switch, PushMenu /
// PlayMenuSound / gMenuData writes). depth = this+0x198.
//
// Callees into other subsystems are thiscall-on-a-global-singleton on the OG (Ghidra hides the ecx load);
// modeled here as `gX->M(args)` view calls -- the loaded-global address + call target are masked in the
// instruction skeleton, so the exact singleton/name is immaterial for the byte-match. Names below are
// [inferred] from role + the PS2 SelectMenuItem callee inventory; home/convention reconciliation is a
// phase-0 task. Transcribed near-verbatim from the OG (goto tails preserved) to reproduce the code folding.
//
// gMenuRunData (*(char**)0x53e3c0) and gGameData (*(char**)0x53e3bc) are POINTERS (indirect); confirmed by
// disasm `mov reg,[0x53e3c0]; mov ...,[reg+disp]`. gGM5544b0/gGM554474 likewise hold object pointers.

// These three macros used to dereference RAW VAs, which in the standalone build read unmapped memory
// instead of a global -- a latent crash, invisible to the unresolved-symbol count. All three addresses now
// have canonical symbols, so they are re-based onto them; each macro keeps its existing `char **` view, so
// no use site below changes. Declared locally by name+type rather than pulling three owner headers into
// this 31-golden TU: the mangling is identical (?gpGameData@@3PAUsGameData@@A,
// ?g_raceMgr@@3PAUcRaceManager@@A, ?g_menuStateObj@@3PADA) so this costs NO extra symbol, and all three are
// already referenced by other TUs. Same technique as the vt_* externs earlier in this file. (2026-07-30)
struct sGameData;
extern sGameData *gpGameData;     // 0x0053e3bc  ORACLE-ATTESTED (LR2.MAP .sdata, Game Control.cpp); GameData.h
struct cRaceManager;
extern cRaceManager *g_raceMgr;   // 0x00554474  canonical RaceControl.h -- the race manager, not a "secondary" mgr
extern char *g_menuStateObj;      // 0x005544b0  already declared further down in THIS file (~line 1640)
#define GDp     (*(char **)&gpGameData)                   // gGameData object pointer
#define GM5544b0 (*(char **)&g_menuStateObj)              // menu session/state object pointer
#define GM554474 (*(char **)&g_raceMgr)                   // cRaceManager singleton pointer

// CALLEE ATTRIBUTION (2026-07-19, FINAL -- by PS2 BODY-CORRELATION, the correct method). Names/homes come from
// the PS2 function whose BODY matches each PC callee (NOT caller-case-position, which mismapped several; and NOT
// runtime semantics -- a ported fn keeps its source name/home even where the PC BODY diverges). Confirmed:
//   0x4293f0 = cSecondaryManager::SetMemoryCardSlot  -- PC body BYTE-IDENTICAL to PS2 0x2a5b90 (store this+0x240).
//              (PC retains the name though it has no physical card; the slot index lives at +0x240 either way.)
//   0x429370 = cSecondaryManager::SaveGame  -- PC body = PS2 0x2a57c0 PREFIX (+0x58=4,+0x5c=1, cond SaveStoryData
//              via 0x411740, clear 0x277c buffer); PC OMITS the trailing PS2 memory-card message-box UI.
//   0x4293b0 = cSecondaryManager::LoadGame  -- PC body = PS2 0x2a5ac0 PREFIX (+0x58=3, clear buffer); UI dropped.
//   0x406d60 = cDemoManager::Sleep  -- PC body BYTE-IDENTICAL to PS2 0x351250 (+0x60=const; if+0x64 Free()+null; +0x58=0).
//   0x416fe0 = cLeagueTracks::SetControlsActive -- PC body BYTE-IDENTICAL to PS2 0x335540 (this+0x48=n; if n {..}).
//   0x4114f0/0x411e90/0x411670 = cStoryManager AwardCarBonus/SetTargetJumpPoint/StartAdventure (body-consistent).
// STILL [inferred] (no confirmed PS2 body-twin located yet): the 0x493xxx race-lobby cluster (0x4939c0/0x493930/
// 0x4943b0/0x4938b0/0x4937f0) -- League Tracks/cNetworkControl lobby helpers, exact names TODO.
// Addresses written "og 0x......" (NOT "// FUN_") so the dup-checker does not read them as Menu.cpp def-marks.
// Singleton calls use LOCAL NON-SPINE VIEWS via a global pointer (the `mov ecx,[global]; call` skeleton is
// address-masked) -- the convention StoryControl.h uses for cross-TU singletons; spine_audit stays green. Only
// the VALUE type sPlayerName uses its spine home (PlayerName.h).
struct cSecCtrlV  { int AreControllersPresent(int n); };  // og 0x00406cd0 (cSecondaryControls; this=*(((char *)g_secondaryManager)+0x78); disasm)
struct cGameDataV { void SetPlayerName(const sPlayerName &n, int slot); };  // og 0x0040ad30 (sGameData::SetPlayerName; this=gGameData; disasm)
struct cDemoV     { void Sleep(); };                      // og 0x00406d60 (cDemoManager::Sleep; body-identical PS2 0x351250)
#include "Secondaries.h"   // cSecondaryManager spine (SaveGame/LoadGame/SetMemoryCardSlot are
                          // attested + already DONE in src/secondaries/Secondaries.cpp)
struct cLeagueV   { int SetControlsActive(int n); };      // og 0x00416fe0 (cLeagueTracks::SetControlsActive; body-identical PS2 0x335540)
struct cStoryMgrV { void SetTargetJumpPoint(int n); };    // og 0x00411e90 (cStoryManager; bounded setter this+0x1dec; body-consistent)
// Was a cTextString view of the same cTextString::SetText id-overload; its `int` return was discarded at both
// call sites, so the real void-returning method is an exact fit.// og 0x004b3b10 (cTextString::SetText(int,int,float); Ghidra-named)
struct cTextColV  { void SetColour(void *bgra); };         // og 0x004b3df0 (cTextString::SetColour; stores this+0x20c)
struct cRacerSndV { void PlaySound(int snd); };            // og 0x0044abd0 (cLegoRacer::PlaySound; cSoundInterface::GetSoundSystem)
extern "C" void AwardCarBonus(int type);   // og 0x004114f0 -- cStoryManager::AwardCarBonus (free on PC; if Get(0x410f50)<10 Set(0x410f10))
extern "C" void StartAdventure();          // og 0x00411670 -- cStoryManager::StartAdventure (free on PC; clears story session+0xc)
// [inferred] 0x493xxx race-lobby cluster -- body-twin not yet located:
#include "NetworkControl.h"   // cNetworkControl -- the 0x493xxx cluster this TU used to model as an
                              // all-[inferred] `cNetworkControl` view. status.json ps2_name attests every address:
                              // 0x004937f0 StartServer, 0x004938b0 StopServer, 0x00493930 StopClient,
                              // 0x004939c0 ConnectToServer(int), 0x004943b0 ServerStartingPreRace.
// Net-host object @0x00549fbc (net vtable): placeholder-virtual view; slot 0x3c=idx15, 0x40=idx16.
struct cNetHostV {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void v4() {} virtual void v5() {} virtual void v6() {} virtual void v7() {}
    virtual void v8() {} virtual void v9() {} virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void SetHostFlag(int on);   // +0x3c
    virtual int  IsHosting();           // +0x40
};
// this->0x2b0 object: placeholder-virtual view; slot 0x10 = idx4 (two-arg getter).
struct cObj2b0V { virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
                  virtual void Get10(void *a, void *b);
                  // slot 5 (+0x14) -- SetClipWindow's optional third target. Slot number only; the object's
                  // own name for it is not asserted here.
                  virtual void Slot14(const sPoint &mn, const sPoint &mx); };

// cMenuManager::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x00423710, 0x5c bytes, ends 0x0042376c
// then FOUR `90`) -- push one clip rectangle into every widget the menu draws through.
//
// BOTH CALLEES ARE ALREADY BYTE-MATCHED IN src/overlay/Overlay.cpp AND BOTH ARE LITERALLY NAMED
// SetClipWindow: cTextString::SetClipWindow (0x004b3ee0) for the five text lines at +0x254, and
// cOverlay::SetClipWindow (0x004b3090) for the scrolling overlay at +0x268. That pins this function's own
// name and both parameter types without any inference.
//
// THE FIVE TEXT LINES ARE A COUNTED do/while OVER A WALKING POINTER (`lea esi,[ecx+0x254]`, `mov ebp,5`,
// `add esi,4` / `dec ebp` / `jnz`) -- MSVC builds that from the plain loop. `this` is spilled to the
// `push ecx` slot before the loop because esi is the cursor, and reloaded from it afterwards.
//
// THE THIRD TARGET IS DOUBLE-GUARDED: the @+0x2b0 widget must be non-null AND its own +0xc must be
// non-zero before slot 5 (+0x14) is dispatched. Both guards jump to the SAME epilogue, so the arms fall
// through in source order.
void cMenuManager::SetClipWindow(const sPoint &mn, const sPoint &mx)
{
    cTextString **line = &m_text[9];
    int n = 5;
    do {
        (*line)->SetClipWindow(mn, mx);
        line++;
        n--;
    } while (n != 0);

    m_overlay->SetClipWindow(mn, mx);

    cMenuItem *w = m_items[17];
    if (w != 0 && w->m_active != 0)
        w->SetClipWindow(mn, mx);
}

extern "C" cSecondaryManager    *gSecMgr;     // cSecondaryManager singleton
extern "C" cDemoV      *gDemo;       // cDemoManager singleton
extern "C" cLeagueV    *gLeague;     // cLeagueTracks singleton
extern "C" cStoryMgrV  *gStoryMgr;   // cStoryManager (SetTargetJumpPoint)
extern "C" cRacerSndV  *gRacerSnd;   // cLegoRacer (PlaySound, case 0x30)
extern "C" cNetworkControl     *gLobby;      // race lobby [inferred cluster]
extern "C" cTextString      *gMenuText;   // cTextString message widget (case 0x17)
extern "C" cTextColV   *gColourText; // cTextString colour target (case 0x1a)
// The colour value four SetColour calls below used to pass BY RAW ADDRESS (`(void *)0x00561700`) -- an
// address unmapped in the standalone build, so SetColour would have read bad memory. Defined in
// src/data/IntConstants.cpp; zero at load (0x00561700 is past .data's raw end 0x00554000). Its sibling
// call sites in the same switch pass `&local` after storing -1, which is what identifies this as the
// colour that is 0 where they use -1. Kept as a LOCAL extern rather than including IntConstants.h: a
// same-name/same-type declaration mangles identically, so it costs no symbol and avoids adding a header
// to a 31-golden TU (the deliberate vt_cOnOff precedent). Name is the address on purpose -- the ROLE is
// evidenced, the NAME is not.
extern int DAT_00561700;
// 0x00549fbc is the object include/NetworkControl.h owns as cNetManager. This TU used to reach it through
// `extern "C" cNetHostV *gNetHost` -- and because extern "C" gives the plain `_gNetHost` linkage rather
// than a mangled name, that was unambiguously a SECOND symbol on the address (alias collapse, 2026-07-30).
// Forward-declared with `struct` to match NetworkControl.h's own keyword (a `class`/`struct` mismatch
// mangles as V vs U and would silently mint a third symbol); the cNetHostV vtable view above is retained
// for slots 0x3c/0x40 and reached by cast, which declares no global.
struct cNetManager;                  // fwd -- the real class @0x00549fbc (NetworkControl.h owns it)
extern cNetManager     *g_netManager;   // 0x00549fbc net host object
extern "C" int  ControllerActive(int n);          // cSecondaryControls::IsControllerActive (static-form, case 0x1a)
extern "C" int  RandState();                      // og 0x004b99b0 (cRandomWrapper::GetRandomWrapper, case 0x1a)

int cMenuManager::SelectMenuItem()
{
    volatile int ret;                              // local_88: MEMORY-RESIDENT result slot
                                                   // (OG reads mov eax,[esp+0x10] at 89 of ~96 epilogues and
                                                   // writes it 6x; `volatile` is load-bearing -- a plain int is
                                                   // constant-folded straight back into mov eax,imm by /O2)
                                                   // (OG reads mov eax,[esp+0x10] at 89 of ~96 epilogues and
                                                   // writes it 6x; declared FIRST so MSVC6 tiles it at [esp+0x10])
    int iVar6 = 0;                                   // ebx: 0, live from the depth-compare on (cmp ecx,ebx)
    int depth = F(0x198);
    if (depth == iVar6)
        return 0;
    int item = ((int *)this)[depth * 5 + 0x14];     // @this + depth*0x14 + 0x50
    int uVar7 = 1;
    int iVar4;
    bool bVar11;
    cSecCtrlV *sc = *(cSecCtrlV **)(((char *)g_secondaryManager) + 0x78);
    ret = uVar7;                                   // the single mov [esp+0x10],1 (OG 0x00420d73)
    int local_80[26];
    // THE OG FRAME IS 136 B (sub esp,88h) AND IT IS LOAD-BEARING: ret(4) + local_80[26](104)
    // + local_84(4) + local_18[24](24) = 136 exactly. Declaring local_84 / local_18 at function scope
    // costs a 4 B phantom gap plus a 20 B spill slot and drives MSVC to `sub esp,160`, so BOTH are
    // declared in the smallest block that covers their uses (see each site). Do not hoist them back.

    switch (((int *)this)[depth * 5 + 0x11]) {      // @this + depth*0x14 + 0x44
    case 0:
        switch (item) {
        case 0: case 1: case 2: case 3:
            goto switchD_00420d7d_default;
        }
        break;
    case 1:
        switch (item) {
        case 0:
            iVar4 = sc->AreControllersPresent(1);
            if (iVar4 != 0) { PushMenu(2, -1, 0); gDemo->Sleep(); return ret; }
            break;
        case 1:
            iVar4 = sc->AreControllersPresent(3);
            if (iVar4 != 0) { PushMenu(0x13, -1, 0); gDemo->Sleep(); return ret; }
            break;
        case 2: PushMenu(0x18, -1, 0); gDemo->Sleep(); return ret;
        case 3: PushMenu(5, -1, 0);    gDemo->Sleep(); return ret;
        case 4: PushMenu(6, -1, 0);    gDemo->Sleep(); return ret;
        case 5:
            F(0x214) = 0;
            local_80[7] = 0x3f000000;
            local_80[8] = 0x3f000000;
            StartYesNoSubMenu(local_80 + 7, 0, -1, -1, 0x348, 0x1b);
            gDemo->Sleep();
            return ret;
        default:
            gDemo->Sleep();
            ret = 0;
            return ret;
        }
        PlayMenuSound(2);
        gDemo->Sleep();
        ret = 0;
        return ret;
    case 2:
        switch (item) {
        case 0:
switchD_004212cc_caseD_3:
            gpRaceData->m_storyActive = 1;
            PushMenu(0x19, -1, 0);
            return ret;
        case 1:
switchD_004212cc_caseD_0:
            gpRaceData->m_gameMode = 0;
LAB_00420f40:
            PushMenu(0x1b, -1, 0);
            return ret;
        case 2: gpRaceData->m_gameMode = -1; PushMenu(0x1b, -1, 0); return ret;
        case 3: gpRaceData->m_gameMode = 5;  PushMenu(0x1b, -1, 0); return ret;
        case 4:
            gpRaceData->m_gameMode = 4;
LAB_00420fb7:
            PushMenu(0x1b, -1, 0);
            return ret;
        case 5: goto switchD_004213b8_caseD_5;
        default: break;
        }
    case 3:
        if (item == 0) { PushMenu(0x13, -1, 0); return ret; }
        if (item == 1) { PushMenu(0x14, -1, 0); return ret; }
        bVar11 = item == 5;
        goto LAB_004211f8;
    case 4:
        if (item == 0) goto LAB_00421d26;
        if (item == 1) goto LAB_00420fb7;
        bVar11 = item == 5;
        goto LAB_004211f8;
    case 5:
        switch (item) {
        case 0: PushMenu(8, -1, 0);  return ret;
        case 1: PushMenu(9, -1, 0);  return ret;
        case 2: PushMenu(10, -1, 0); return ret;
        case 3: PushMenu(0xb, -1, 0); return ret;
        case 4: PushMenu(0xc, -1, 0); return ret;
        case 5: goto switchD_004213b8_caseD_5;
        }
        break;
    case 6:
        if (item == 0) { F(0x204) = 1; PushMenu(0x2a, -1, 0); return ret; }
        if (item == 1) goto LAB_0042203b;
        bVar11 = item == 5;
        goto LAB_004211f8;
    case 7:
        if (-1 < item) {
            if (item < 2) { gSecMgr->SetMemoryCardSlot(item + 1); PushMenu(0x2a, -1, 0); return ret; }
LAB_004211f5:
            bVar11 = item == 5;
            goto LAB_004211f8;
        }
        break;
    case 8:
        switch (item) {
        case 0: PushMenu(0xd, -1, 0); return ret;
        case 1: PushMenu(0xe, -1, 0); return ret;
        case 2: PushMenu(0xf, -1, 0); return ret;
        case 5: goto switchD_004213b8_caseD_5;
        }
        break;
    case 9:
        if (-1 < item) {
            if (item < 2) {
                iVar4 = sc->AreControllersPresent(item + 1);
                if (iVar4 != 0) { F(0x21c) = item + 1; goto LAB_004211ad; }
                goto LAB_004211ce;
            }
            goto LAB_004211f5;
        }
        break;
    case 10:
        if ((-1 < item) && (3 < item)) goto LAB_004211f5;
        break;
    case 0xb:
        if (item == 0) {
            iVar4 = GetRootMenuType();
            if (iVar4 == 0xb) { FinishMenuMode(1); return ret; }
            goto LAB_004211ff;
        }
        break;
    case 0xc: case 0xd: case 0xe: case 0xf: case 0x12: case 0x26: case 0x27:
        bVar11 = item == 0;
        goto LAB_004211f8;
    case 0x10:
        if (item == 0) {
LAB_004211ad:
            PushMenu(0x11, -1, 0);
            return ret;
        }
        if (item == 1) { PushMenu(0x12, -1, 0); return ret; }
        bVar11 = item == 5;
        goto LAB_004211f8;
    case 0x11:
        if ((item == 0) &&
            (iVar4 = GetControllerConfigMapping(0, GDp + (~(unsigned)F(0x218) & 1) * 0xac + 0xb4),
             iVar4 != 0)) {
            PopMenu(1, 1);
            return ret;
        }
        break;
    case 0x13:
        switch (item) {
        case 0: goto switchD_004212cc_caseD_0;
        case 1:
            iVar4 = sc->AreControllersPresent(1);
            if (iVar4 != 0) {
                gpRaceData->m_gameMode = 2;
                F(0x21c) = 1;
                PushMenu(0x1f, -1, 0);
                gpRaceData->m_numLeagueRaces = 0;
                gpRaceData->m_leagueRace = 0;
                return ret;
            }
            goto LAB_004211ce;
        case 2:
switchD_004213b8_caseD_2:
            gpRaceData->m_gameMode = 3;
            goto LAB_00420f40;
        case 3: goto switchD_004212cc_caseD_3;
        case 4: gpRaceData->m_gameMode = 4; PushMenu(0x1b, -1, 0); return ret;
        case 5: goto switchD_004213b8_caseD_5;
        }
        break;
    case 0x14:
        if (item == 0) {
            PushMenu(0x15, -1, 0);
            *(int *)(GM5544b0 + 0x5c) = 1;
            *(int *)(GM5544b0 + 0x60) = 0;
            return ret;
        }
        if (item == 1) {
            PushMenu(0x1f, -1, 0);
            *(int *)(GM5544b0 + 0x5c) = 2;
            *(int *)(GM5544b0 + 0x64) = 0;
            return ret;
        }
        bVar11 = item == 5;
        goto LAB_004211f8;
    case 0x15:
        switch (item) {
        case 0: gpRaceData->m_gameMode = 0; PushMenu(0x1b, -1, 0); return ret;
        case 1: gpRaceData->m_gameMode = 2; goto LAB_00421e08;
        case 2: goto switchD_004213b8_caseD_2;
        case 5: goto switchD_004213b8_caseD_5;
        }
        break;
    case 0x16:
        if (-1 < item) {
            if (item < 5) {
                iVar4 = gLobby->ConnectToServer(item);
                if (iVar4 == 0) return ret;
                PushMenu(0x17, -1, 0);
                return ret;
            }
            if (item == 5) { gLobby->StopClient(); goto switchD_004213b8_caseD_5; }
        }
        break;
    case 0x17:
        if (((*(int *)(GM5544b0 + 0x60) == 2) || (*(int *)(GM5544b0 + 0x64) == 4)) &&
            (*(int *)(GM5544b0 + 0x2a84) != 0))
            return ret;
        switch (item) {
        case 0: gLobby->ServerStartingPreRace(); return ret;
        case 1:
            iVar4 = ((cNetHostV *)g_netManager)->IsHosting();
            ((cNetHostV *)g_netManager)->SetHostFlag(iVar4 == 0);
            ret = 0;
            if (iVar4 != 0) { gMenuText->SetText(0x10b, 0x41, 0); return ret; }
            gMenuText->SetText(0xf3, 0x41, 0);
            return ret;
        case 2:
            *(int *)(GM5544b0 + 0x2a84) = 1;
            SetControlsActive(0);
            return ret;
        case 5:
            if (*(int *)(GM5544b0 + 0x5c) != 1) { gLobby->StopClient(); PopMenu(1, 1); return ret; }
            gLobby->StopServer();
            PopMenu(1, 1);
            return ret;
        }
        break;
    case 0x18:
        if (-1 < item) {
            if (item < 2) {
                iVar4 = sc->AreControllersPresent(item + 1);
                if (iVar4 != 0) { F(0x21c) = item + 1; PushMenu(4, -1, 0); return ret; }
                goto LAB_004211ce;
            }
            goto LAB_004211f5;
        }
        break;
    case 0x19:
        if (item == 0) { StartAdventure(); PushMenu(0x1f, -1, 0); return ret; }
        if (item == 1) {
            F(0x214) = 1;
            local_80[0xb] = 0x3f000000;
            local_80[0xc] = 0x3f0ccccd;
            StartYesNoSubMenu(local_80 + 0xb, 0, -1, -1, 0x1b, -1);
            return ret;
        }
        bVar11 = item == 5;
LAB_004211f8:
        if (bVar11) {
switchD_004213b8_caseD_5:
LAB_004211ff:
            PopMenu(1, 1);
            return ret;
        }
        break;
    case 0x1a:
        switch (item) {
        case 0:
            iVar4 = sc->AreControllersPresent(3);
            if (iVar4 != 0) {
                F(0x214) = 2;
                local_80[9] = 0x3f000000;
                local_80[10] = 0x3f000000;
                StartYesNoSubMenu(local_80 + 9, 1, -1, -1, 0x1b, -1);
                return ret;
            }
            goto LAB_004211ce;
        case 1:
            if (9 < gpRaceData->m_numLeagueRaces) return ret;
            gpRaceData->m_leagueRace = gpRaceData->m_numLeagueRaces;
            PushMenu(0x1b, 0, 0);
            return ret;
        case 2:
            iVar4 = gpRaceData->m_numLeagueRaces;
            if (0 < iVar4) {
                if ((F(0x1e0) & 1) == 0) {
                    gLeague->SetControlsActive(1);
                    SetControlsActive(0);
                } else {
                    int local_84;                     // scope 1 of 3 -- see the decl note above
                    iVar4 = *(int *)(F(0x2b0) + 0x4c);
                    gpRaceData->m_numLeagueRaces = gpRaceData->m_numLeagueRaces + -1;
                    if (iVar4 < gpRaceData->m_numLeagueRaces) {
                        do {
                            iVar4 = iVar4 + 1;
                            gpRaceData->m_leagueKind[iVar4 - 1]  = gpRaceData->m_leagueKind[iVar4];
                            gpRaceData->m_leagueTrack[iVar4 - 1] = gpRaceData->m_leagueTrack[iVar4];
                            gpRaceData->m_leagueLaps[iVar4 - 1]  = gpRaceData->m_leagueLaps[iVar4];
                        } while (iVar4 < gpRaceData->m_numLeagueRaces);
                    }
                    local_80[0x15] = 0;
                    local_80[0x14] = 0;
                    local_80[0x13] = 0;
                    local_80[0x12] = 0;
                    ((cObj2b0V *)F(0x2b0))->Get10(&local_84, local_80 + 0x12);
                }
                iVar4 = gpRaceData->m_numLeagueRaces;
            }
            if (iVar4 != 0) {
                F(0x1f4) = 0;
                local_80[4] = -1;
                gColourText->SetColour(local_80 + 4);
                F(0x200) = 0;
                local_80[3] = -1;
                gColourText->SetColour(local_80 + 3);
                return ret;
            }
            ((int *)this)[(F(0x198) + 4) * 5] = 1;
            Update235a0(2, 0);
            Update235a0(1, 1);
            F(0x1f0) = 1;
            gColourText->SetColour(&DAT_00561700);
            F(0x1f8) = 1;
            gColourText->SetColour(&DAT_00561700);
            F(0x1fc) = 1;
            gColourText->SetColour(&DAT_00561700);
            return ret;
        case 3:
            if (0 < gpRaceData->m_numLeagueRaces) {
                if ((F(0x1e0) & 1) == 0) { gLeague->SetControlsActive(1); SetControlsActive(0); return ret; }
                gpRaceData->m_leagueRace = *(int *)(F(0x2b0) + 0x4c);
                PushMenu(0x1b, 0, 0);
                return ret;
            }
        case 4:
            if (gpRaceData->m_numLeagueRaces < 10) {
                char local_18[24];                // the only block that touches it
                local_80[0] = 0;
                local_80[1] = 0;
                local_80[0xd] = 0;
                local_80[0xe] = 0;
                local_80[0xf] = 0;
                local_80[0x10] = 0;
                local_80[0x11] = 0;
                do {
                    iVar4 = 0;
                    int iVar2;
                    if (iVar6 == 0) {
                        int local_84 = 0;           // scope 2 of 3
                        int *piVar9 = local_80 + 0xd;
                        do {
                            iVar2 = ControllerActive(iVar4);
                            if (iVar2 != 0) { *piVar9 = iVar4; local_84 = local_84 + 1; piVar9 = piVar9 + 1; }
                            iVar4 = iVar4 + 1;
                            iVar2 = local_84;
                        } while (iVar4 < 5);
                    } else {
                        iVar2 = (local_80[0] != 0) + 4;
                    }
                    iVar4 = RandState();
                    int iVar5 = *(int *)(iVar4 + 0x3c) * *(int *)(iVar4 + 0x34) + *(int *)(iVar4 + 0x38);
                    *(int *)(iVar4 + 0x3c) = iVar5;
                    local_80[iVar6] = (int)((unsigned)(iVar5 >> 8 & 0xffffff) * iVar2) >> 0x18;
                    iVar6 = iVar6 + 1;
                } while (iVar6 < 2);
                gpRaceData->m_leagueKind[gpRaceData->m_numLeagueRaces] = local_80[local_80[0] + 0xd];
                gpRaceData->m_leagueTrack[gpRaceData->m_numLeagueRaces] = local_80[1] + 1;
                iVar4 = gpRaceData->m_numLeagueRaces;
                gpRaceData->m_leagueLaps[iVar4] =
                    ((char *)0x0053ee64)[gpRaceData->m_leagueKind[iVar4] * 5 + gpRaceData->m_leagueTrack[iVar4]];
                gpRaceData->m_numLeagueRaces = gpRaceData->m_numLeagueRaces + 1;
                local_80[0x19] = 0;
                local_80[0x18] = 0;
                local_80[0x17] = 0;
                local_80[0x16] = 0;
                ((cObj2b0V *)F(0x2b0))->Get10(local_18, local_80 + 0x16);
                if (gpRaceData->m_numLeagueRaces < 10) {
                    F(0x1f0) = 0;
                    local_80[6] = -1;
                    gColourText->SetColour(local_80 + 6);
                    F(0x1f8) = 0;
                    local_80[5] = -1;
                    gColourText->SetColour(local_80 + 5);
                    F(0x1fc) = 0;
                    local_80[2] = -1;
                    gColourText->SetColour(local_80 + 2);
                    return ret;
                }
            }
            ((int *)this)[(F(0x198) + 4) * 5] = 0;
            Update235a0(4, 0);
            Update235a0(0, 1);
            F(0x200) = 1;
            F(0x1f4) = 1;
            gColourText->SetColour(&DAT_00561700);
            return ret;
        case 5:
            if (gpRaceData->m_mode != 2) { RestartMenu(0, 0x13); return ret; }
            RestartMenu(0, 0x15);
            return ret;
        }
        break;
    case 0x1b:
        if (-1 < item) {
            if (item < 5) {
                int uVar1;
                switch (item) {
                case 1:  uVar1 = 2; break;
                case 2:  uVar1 = 3; break;
                case 3:  uVar1 = 1; break;
                case 4:  uVar1 = 4; break;
                default: uVar1 = 0;
                }
                if (gpRaceData->m_gameMode == 2)
                    gpRaceData->m_leagueKind[gpRaceData->m_leagueRace] = uVar1;
                else
                    gpRaceData->m_world = uVar1;
                *(int *)(GDp + 0x7f9c) = uVar1;
                if (gpRaceData->m_gameMode != 3) {
                    if (gpRaceData->m_gameMode == 4) { PushMenu(0x1e, -1, 0); return ret; }
                    iVar4 = GetParentMenuType();
                    if (iVar4 != 4) { PushMenu(0x1c, -1, 0); return ret; }
                    FinishMenu(0);
                    F(0x1d8) = 3;
                    return ret;
                }
                goto LAB_00421cbc;
            }
            goto LAB_004211f5;
        }
        break;
    case 0x1c:
        if (-1 < item) {
            if (item < 5) {
                if (gpRaceData->m_gameMode == -1) return ret;
                item = item + 1;
                if (gpRaceData->m_gameMode == 2) {
                    iVar4 = gpRaceData->m_leagueKind[gpRaceData->m_leagueRace];
                    gpRaceData->m_leagueTrack[gpRaceData->m_leagueRace] = item;
                } else {
                    iVar4 = gpRaceData->m_world;
                    gpRaceData->m_track = item;
                }
                *(int *)(GDp + iVar4 * 4 + 0x7fa0) = item;
                if (gpRaceData->m_gameMode != 5) { PushMenu(0x1d, -1, 0); return ret; }
                PushMenu(0x1f, -1, 0);
                return ret;
            }
            goto LAB_004211f5;
        }
        break;
    case 0x1d:
        if (item == 0) {
            if (gpRaceData->m_gameMode == 2) {
                SaveMenuData();
                gpRaceData->m_leagueRace = gpRaceData->m_leagueRace + 1;
                if (gpRaceData->m_numLeagueRaces < gpRaceData->m_leagueRace) gpRaceData->m_numLeagueRaces = gpRaceData->m_leagueRace;
                RestartMenu(0, 0x1a);
                return ret;
            }
LAB_00421cbc:
            iVar4 = sc->AreControllersPresent(1);
joined_r0x00421e06:
            if (iVar4 != 0) {
LAB_00421e08:
                F(0x21c) = uVar7;
                PushMenu(0x1f, -1, 0);
                return ret;
            }
            goto LAB_004211ce;
        }
        break;
    case 0x1e:
        if (-1 < item) {
            if (item < 2) { gpRaceData->m_track = item + 1; goto LAB_00421cbc; }
            goto LAB_004211f5;
        }
        break;
    case 0x1f:
        int local_84;                             // scope 3 of 3 (also &local_84 below)
        ret = 0;
        if (item != 0)
            return ret;
        iVar4 = GetNameEntryString(0, (unsigned short **)&local_84);
        if (iVar4 == 0)
            return ret;
        {
            unsigned uVar3 = ~(unsigned)F(0x218) & 1;
            sPlayerName pn((const unsigned short *)local_84);   // og 0x0040af30 sPlayerName::sPlayerName(ushort*)
            ((cGameDataV *)GDp)->SetPlayerName(pn, uVar3);
        }
        if (gpRaceData->m_storyActive == 0) { PushMenu(0x20, -1, 0); return ret; }
LAB_00421d26:
        FinishMenu(0);
        F(0x1d8) = 2;
        return ret;
    case 0x20:
        if (item == 0) {
            if ((gpRaceData->m_gameMode == 4) && (gpRaceData->m_world == 0)) {
                int *puVar8 = *(int **)(((char *)g_secondaryManager) + 0x234);
                int *puVar10 = (int *)&gpRaceData->m_players[~(unsigned)F(0x218) & 1].m_carData;
                for (iVar4 = 0xbd; iVar4 != 0; iVar4 = iVar4 + -1) {
                    *puVar10 = *puVar8;
                    puVar8 = puVar8 + 1;
                    puVar10 = puVar10 + 1;
                }
                PushMenu(0x22, -1, 0);
                return ret;
            }
            PushMenu(0x21, -1, 0);
            return ret;
        }
        break;
    case 0x21:
        if (item == 0) {
            uVar7 = 2;
            if (gpRaceData->m_gameMode != 2) { PushMenu(0x22, -1, 0); return ret; }
            if ((gpRaceData->m_mode != 1) || (F(0x218) != 1)) {
                F(0x21c) = F(0x218) | 1;
                PushMenu(0x1a, -1, 0);
                return ret;
            }
            iVar4 = sc->AreControllersPresent(2);
            goto joined_r0x00421e06;
        }
        break;
    case 0x22:
        if (item == 0) {
            iVar4 = GetYesNoValue(0);
            if (iVar4 == 0) {
                if ((gpRaceData->m_gameMode != 2) && ((gpRaceData->m_mode != 2) || (*(int *)(GM5544b0 + 0x5c) != 2))) {
                    RestartMenu(0, 0x1b);
                    return ret;
                }
                RestartMenu(0, 0x1f);
                return ret;
            }
            bVar11 = true;
            if ((gpRaceData->m_mode == 1) && (F(0x218) == 1)) {
                bVar11 = false;
                iVar4 = sc->AreControllersPresent(2);
                if (iVar4 == 0) {
                    ret = 0;
                    PlayMenuSound(2);
                } else {
                    F(0x21c) = 2;
                    PushMenu(0x1f, -1, 0);
                }
            }
            if (gpRaceData->m_mode == 2) {
                if (*(int *)(GM5544b0 + 0x5c) != 1) { PushMenu(0x16, -1, 0); return ret; }
                iVar4 = gLobby->StartServer();
                if (iVar4 == 0) return ret;
                PushMenu(0x17, -1, 0);
                return ret;
            }
            if (!bVar11) return ret;
            iVar4 = sc->AreControllersPresent(F(0x218) | 1);
            if (iVar4 != 0) {
                F(0x218) = F(0x218) | 1;
                FinishMenu(1);
                F(0x1d8) = 1;
                return ret;
            }
            goto LAB_004211ce;
        }
        break;
    case 0x23:
        switch (item) {
        case 0:
            uVar7 = F(0x218);
LAB_00422077:
            iVar4 = sc->AreControllersPresent(uVar7);
            if (iVar4 != 0) {
LAB_00422086:
                PopMenu(1, 1);
                F(0x1d8) = 7;
                return ret;
            }
            goto LAB_004211ce;
        case 1: PushMenu(0x25, -1, 0); return ret;
        case 2:
switchD_00422069_caseD_1:
            PushMenu(0x26, -1, 0);
            return ret;
        case 3:
switchD_00422069_caseD_2:
            PushMenu(0x27, -1, 0);
            return ret;
        case 4:
            iVar4 = gpRaceData->m_storyActive;
LAB_00422014:
            if (iVar4 != 0) { F(0x204) = 4; PushMenu(0x2a, -1, 0); return ret; }
LAB_0042203b:
            F(0x204) = 3;
            PushMenu(0x2a, -1, 0);
            return ret;
        case 5:
switchD_00422069_caseD_5:
            PushMenu(0x28, -1, 0);
            return ret;
        }
        break;
    case 0x24:
        switch (item) {
        case 0: uVar7 = F(0x218); goto LAB_00422077;
        case 1: goto switchD_00422069_caseD_1;
        case 2: goto switchD_00422069_caseD_2;
        case 3: iVar4 = gpRaceData->m_storyActive; goto LAB_00422014;
        case 5: goto switchD_00422069_caseD_5;
        }
        break;
    case 0x25:
        if (item == 0) {
            iVar4 = GetYesNoValue(0);
            if (iVar4 != 0) {
                iVar4 = sc->AreControllersPresent(F(0x218));
                if (iVar4 != 0) { FinishMenu(1); F(0x1d8) = 8; return ret; }
                goto LAB_004211ce;
            }
            goto switchD_004213b8_caseD_5;
        }
        break;
    case 0x28:
        if (item == 0) {
            iVar4 = GetYesNoValue(0);
            if (iVar4 != 0) {
LAB_004222b4:
                FinishMenu(1);
                F(0x1d8) = 0xd;
                return ret;
            }
            goto LAB_004211ff;
        }
        break;
    case 0x29:
        switch (item) {
        case 0:
            iVar4 = sc->AreControllersPresent(F(0x218));
            if (iVar4 != 0) { PopMenu(1, 1); F(0x1d8) = 9; return ret; }
            break;
        case 1:
            iVar4 = sc->AreControllersPresent(F(0x218));
            if (iVar4 != 0) { PopMenu(1, 1); F(0x1d8) = 8; return ret; }
            break;
        case 2: PopMenu(1, 1); F(0x1d8) = 0xc; return ret;
        case 3:
switchD_004221f4_caseD_3:
            PopMenu(1, 1);
            F(0x1d8) = 10;
            return ret;
        default: goto switchD_00420d7d_caseD_2c;
        case 5:
            if (gpRaceData->m_storyActive == 0) goto LAB_004222b4;
            goto switchD_00422069_caseD_5;
        }
LAB_004211ce:
        PlayMenuSound(2);
        ret = 0;
        return ret;
    case 0x2a:
        if (item == 0) {
            iVar4 = GetYesNoValue(0);
            if (iVar4 != 0) {
                if ((F(0x204) != 1) && (F(0x204) != 2)) { gSecMgr->SaveGame(); return ret; }
                goto LAB_004221ba;
            }
            goto switchD_004213b8_caseD_5;
        }
        break;
    case 0x2b:
        if (item == 0) {
            iVar4 = GetYesNoValue(0);
            if (iVar4 == 0) { FinishMenuMode(1); return ret; }
            F(0x204) = 1;
LAB_004221ba:
            gSecMgr->LoadGame();
            return ret;
        }
        break;
    case 0x2c:
        break;
    case 0x2d:
        if (item == 0) goto LAB_00422086;
        if (item == 1) { F(0x204) = 4; PushMenu(0x2a, -1, 0); return ret; }
        if (item == 2) goto switchD_004221f4_caseD_3;
        break;
    case 0x2e:
        if (item == 0) {
            iVar4 = GetYesNoValue(0);
            if (iVar4 != 0) { F(0x204) = 4; gSecMgr->SaveGame(); return ret; }
LAB_004223a5:
            FinishMenu(1);
            F(0x1d8) = 4;
            return ret;
        }
        break;
    case 0x2f:
        if ((-1 < item) && (item < 4)) {
            if (item == 1)      uVar7 = 0xb;
            else if (item == 2) uVar7 = 9;
            else if (item == 3) uVar7 = 0xc;
            else                uVar7 = 10;
            gStoryMgr->SetTargetJumpPoint(uVar7);
            goto LAB_004223a5;
        }
        break;
    case 0x30:
        if ((-1 < item) && (item < 3)) {
            AwardCarBonus(item);
            if ((int)gpRaceData->m_racers[0] != 0) gRacerSnd->PlaySound(5);
            FinishMenu(1);
            F(0x1d8) = 0xb;
            ret = 0;
            return ret;
        }
        break;
    default:
        goto switchD_00420d7d_default;
    }
switchD_00420d7d_caseD_2c:
    ret = 0;
switchD_00420d7d_default:
    return ret;
}

// cMenuManager::HighlightItem(int, int)  (OG 0x004235a0, 0x91 bytes; PS2 0x002a0750) — recolour menu item
// `index` (cTextString* array @+0x230) and set or clear its highlight bit 0x40 @item+0x228. Unselected
// items go opaque white; selected items take NiceRedColour when the red-theme flag @+0x218 bit 0 is set,
// NiceBlueColour otherwise, and additionally get the highlight bit when the menu has more than one option
// (@+0x22c) and the no-highlight flag @+0x1e0 bit 0 is clear. Body-confirmed vs PS2 0x2a0750 (flag word
// PS2 +0x224 / PC +0x228 — the same shift as cLeagueTracks::HighlightString, whose shape this mirrors).
void cMenuManager::HighlightItem(int index, int selected)
{
    cTextString *item = m_text[index];

    cBGRA colour;
    if (selected == 0) {
        *(int *)&colour = -1;          // opaque white as one dword, matching the OG store
        item->SetColour(colour);
    } else {
        if (((unsigned)m_activePlayers & 1) != 0)
            colour = g_niceRedColour;
        else
            colour = g_niceBlueColour;
        item->SetColour(colour);

        if (m_numMenuOptions > 1 && (m_controlFlags & 1) == 0) {
            item->styleFlags |= 0x40;
            return;
        }
    }

    item->styleFlags &= ~0x40;
}

// cMenuManager::SetMenuClipWindow(const sPoint&, const sPoint&)  (OG 0x004236a0, 109B; PS2 0x002a0900) --
// clip the whole menu to [mn,mx]: apply cTextString::SetClipWindow to the first 8 tab-text widgets (@+0x230),
// then to every eligible item widget (@+0x26c array, 18 slots) via its virtual slot 5. An item is eligible
// when it exists, its +0xc field is set, and its +0x24/+0x1c/+0x20 fields are all clear.
void cMenuManager::SetMenuClipWindow(const sPoint &mn, const sPoint &mx)
{
    cTextString **t = &m_text[0];
    int i = 8;
    do {
        (*t)->SetClipWindow(mn, mx);
        t++;
        i--;
    } while (i != 0);

    cMenuItem **p = &m_items[0];
    i = 0x12;
    do {
        cMenuItem *it = *p;
        if (it != 0 &&
            it->m_active != 0 &&
            it->m_flag24 == 0 &&
            it->m_flag1c == 0 &&
            it->m_flag20 == 0)
            it->SetClipWindow(mn, mx);
        p++;
        i--;
    } while (i != 0);
}

// cMenuManager::UpdateMenuFade(float)  (OG 0x0041d100, 211B; PS2 0x002979d0) -- advance the between-menu fade
// timer (accumulator @+0x1ac, phase @+0x1a8). Each call adds dt to the accumulator; once a half-period
// (g_pt5_530284*g_half52f408) elapses in phase 1, tear the old menu down (Method420be0(0)) and, if a
// menu is stacked (+0x198>0) with a real type (+0x1a0!=-1), create the next one, then enter phase 2. When a
// second half-period elapses in phase 2, reset the fade and return the pending action (+0x1d8); else return 0.
//
// REIMPLEMENTED (not blessed): behaviourally exact, 84.1% skel (base=sp5; pack 78%). The x87 fade math (the
// FST-keep-alive `accum >= dur*half` compare via FXCH/FCOMPP, the phase-2 `dur*half <= accum` FCOMP) all
// matches; the residual is purely that the OG materialises 0 once in a callee-saved reg (EDI) and reuses it
// for the Method420be0(0) arg, the `+0x198 > 0` compare, the three phase-2 resets and `return 0`, where our
// VC6 emits immediates (`push 0`, `mov [f],0`, `test eax,eax`). A register-zero-materialisation floor.
int cMenuManager::UpdateMenuFade(float dt)
{
    float accum = dt + m_fadeTime;
    m_fadeTime = accum;
    if (m_fadePhase == 1) {
        if (accum >= g_pt5_530284 * g_half52f408) {
            Method420be0(0);
            if (m_depth > 0) {
                int mt = m_nextMenu;
                m_currentMenu = mt;
                if (mt != -1)
                    CreateMenu(mt, m_stack[m_depth - 1].item);
            }
            m_fadePhase = 2;
            m_fadeTime = m_fadeTime - g_pt5_530284 * g_half52f408;
        }
    }
    if (m_fadePhase == 2) {
        if (g_pt5_530284 * g_half52f408 <= m_fadeTime) {
            int ret = m_pendingAction;
            m_fadePhase = 0;
            m_fadeTime = 0;
            m_pendingAction = 0;
            return ret;
        }
    }
    return 0;
}

// cMenuManager::UpdateLeftRightMenuItems(const sEdgeControlData &, int &, int &)
// (OG 0x00422b30, 0x129 bytes; PS2 UpdateLeftRightMenuItems__12cMenuManagerFRK16sEdgeControlDataRiS3_
//  0x0029f8f0, 0x244 -- the PS2 inlines both callees, PC wins) -- body-confirmed.
//
// Walk the 18 item widgets @+0x26c and drive each one that exists and whose +0xc "enabled" field is set,
// by calling its virtual slot 4 with a per-iteration sEdgeControlData. The widget that carries the
// CURRENT item id (item+0x10 == the id below) gets the real edge data; every other widget is driven with a
// zeroed frame. So the left/right arrows only move the one widget the cursor is on.
//
// The id comes out of the menu-stack record family (5-dword / 0x14-stride records, the same family the
// PushMenu/PopMenu comments document): this + (depth + 4) * 0x14 -- which is the same address as the
// +0x50 base other members of this TU spell, but the OG materialises it as (depth+4)*5 with the *4 folded
// into the SIB scale, so it is spelled that way here. The PopMenu gate reads +0x4c + depth * 0x14, i.e.
// the sibling field of the SAME record.
//
// Slot 4 return codes: 1 = "the widget wants out" (pop the menu unless the record gate is set, in which
// case the value reported back is 2), 2 = "selected" (run SelectMenuItem). Any other code just falls
// through. The `flagOut` reference is stamped 1 on every iteration that reached a widget, and `valueOut`
// only when the widget reported a value (it is re-initialised to -1 EVERY iteration, not once).
// Both guard targets land on the loop-tail increment: a missing/disabled widget SKIPS the iteration (the
// counter still ticks, the walk continues, and the epilogue is single) -- see the guard note in the body.
int cMenuManager::UpdateLeftRightMenuItems(const sEdgeControlData &edge, int &flagOut, int &valueOut)
{
    int ret = 0;
    int result;
    sEdgeControlData data;
    int id = m_stack[m_depth - 1].item;
    cMenuItem **p;
    int i;

    p = &m_items[0];
    i = 18;
    flagOut = 0;
    // Zero-filled HIGH member first -- the OG stores the four dwords in DESCENDING order (0x28, 0x24,
    // 0x20, 0x1c), which is what writing them in that order does; the aggregate form {0,0,0,0} comes out
    // ascending and diverges. Same descending order as the else-branch below.
    data.analogEdge = 0;
    data.analog = 0;
    data.buttonEdge = 0;
    data.buttons = 0;
    valueOut = -1;

    do {
        cMenuItem *item = *p;
        if (item != 0 && item->m_active != 0) {
            // The OG skips a missing/disabled widget to the loop-tail increment (p++/i--), i.e. it SKIPS the item and
            // keeps walking: both guards are a continue, NOT a break/return (measured 2026-10-18 -- the old reak
            // spelled the jump to the epilogue, +18 on both displacements, i.e. it stopped the whole walk early).
            if (item->m_id == id)
                data = edge;
            else {
                data.analogEdge = 0;
                data.analog = 0;
                data.buttonEdge = 0;
                data.buttons = 0;
            }
            result = -1;
            int r = item->Update(&result, data);
            // A REAL `switch`, not if/else-if: the OG lowers codes 1 and 2 as the DEC/JZ -- DEC/JNZ chain
            // (`dec eax; jz; dec eax; jnz`), MSVC's switch form for a small case set (same tell as
            // UpdateDynamicMenuOptions' subtract chain). An if/else-if emits `cmp eax,1` and diverges.
            switch (r) {
            case 1:
                if (m_stack[m_depth - 1].isRoot == 0) {
                    PopMenu(1, 1);
                    ret = 1;
                } else {
                    result = 2;
                }
                break;
            case 2:
                SelectMenuItem();
                ret = 1;
                break;
            }
            flagOut = 1;
            if (result != -1)
                valueOut = result;
        }
        p++;
        i--;
    } while (i != 0);
    return ret;
}

// The object the 0x1a arm drives (@this+0x2b0): same slot-4 update, plus two fields read by offset.
// 0x005544b0 is the session/state object the 0x17 arm consults before re-enabling the controls.
extern char *g_menuStateObj;   // 0x005544b0
// TU-local view of that object (cNetworkControl -- SelectMenuItem calls its StartClient /
// NeitherServerNorClient on the same pointer), reduced to the three words the 0x17 arm reads. The
// pointer stays declared `char *` because LoadWorld.cpp shares the symbol; the view is reached by cast.
// Roles not attested: +0x60 == 2 / +0x64 == 4 mark a session in flight, +0x2a84 is non-zero while it runs.
struct sNetStateView {
    char pad0[0x60];                    // net-state words this TU does not read here
    int  m_60;                          // +0x60
    int  m_64;                          // +0x64
    char pad68[0x2a84 - 0x68];
    int  m_2a84;                        // +0x2a84
};

// cMenuManager::UpdateDynamicMenuOptions(const sEdgeControlData&)  (OG 0x00422c60, 0xf9 bytes; PS2
// 0x0029fb40) -- per-frame update for the menu types that own live widgets. Runs only while a menu is up
// (+0x198) and not suspended (+0x1a8), then dispatches on the menu type (+0x19c):
//   0x16 -> rebuild the network-sessions list
//   0x17 -> update the three widgets @+0x2a4, then re-enable the controls unless the state object says a
//           network session is mid-flight
//   0x1a -> update the single widget @+0x2b0; select on result 2, play the sound it reports, and
//           re-enable the controls once the widget reports idle (+0x48 == 0)
// The three cases are SPARSE (0x16/0x17/0x1a) so MSVC emits a compare CHAIN, not a jump table.
// NOTE the sound out-parameter is a plain LOCAL; MSVC places it in the dead `edge` parameter's home slot,
// which is why Ghidra renders the read-back as a sourceless `unaff_ESI`.
void cMenuManager::UpdateDynamicMenuOptions(const sEdgeControlData &edge)
{
    if (m_depth != 0 && m_fadePhase == 0) {
        // A REAL `switch`, not an if/else-if chain: the OG lowers the sparse cases with a SUBTRACT chain
        // (`sub eax,22; jz; dec eax; jz; sub eax,3; jnz`), which is MSVC's switch form. An if/else-if
        // emits `cmp eax,22` per arm instead and diverges from instruction 10 onward.
        switch (m_currentMenu) {
        case 0x16:
            SetUpNetworkSessionsMenu();
            break;
        case 0x17: {
            int sound;
            cMenuItem **p = &m_items[14];
            int n = 3;
            do {
                if ((*p)->m_active != 0)
                    (*p)->Update(&sound, edge);
                p++;
                n--;
            } while (n != 0);
            if ((m_controlFlags & 1) != 0 &&
                ((((sNetStateView *)g_menuStateObj)->m_60 != 2 &&
                  ((sNetStateView *)g_menuStateObj)->m_64 != 4) ||
                 ((sNetStateView *)g_menuStateObj)->m_2a84 == 0)) {
                SetControlsActive(1);
            }
            break;
        }
        case 0x1a: {
            int sound;
            cLeagueItemView *w = (cLeagueItemView *)m_items[17];
            if (w->Update(&sound, edge) == 2)
                SelectMenuItem();
            if (sound != -1)
                PlayMenuSound(sound);
            if ((m_controlFlags & 1) != 0 &&
                w->m_busy == 0) {
                SetControlsActive(1);
            }
            break;
        }
        }
    }
}

// cMenuManager::ModeInitialise(eMenuMode)  (OG 0x0041c500, 0x172 bytes) -- bring up a menu mode: load the
// mode's overlay textures, build its items, start the menu-box sub-object, then create the scrolling
// overlay @+0x268 from a locally-built sOverlayProps and hide it.
//
// FRAME (settled from the bytes, 16r): `sub esp,0x78; push ebx; push esi` then `push edi` BEFORE the first
// call, so every body offset is relative to E-0x84. **props sits at [esp+0x30] = E-0x54 and sOverlayProps
// is 0x54, so it spans exactly E-0x54..E** -- confirmed because the two stores made while `push edx` is
// pending land on props+0x48 and props+0x50, and props+0x50 IS `int layer` in include/Overlay.h.
//
// The sPoint members take CONSTRUCTED TEMPORARIES (`props.pNN = sPoint(a, b)`), which is what produces the
// `mov [scratch],imm; mov reg,[scratch]; mov [member],reg` triples the row mis-read as a scheduling floor.
// rest[] starts at +0x20, so rest[2] is props+0x28 and rest[3..7] is the 5-dword `rep movsd` destination.
void cMenuManager::ModeInitialise(int mode)
{
    g_overlayTexMgr->LoadMenuTextures(mode);
    CreateMenuItems(mode);
    g_secondaryManager->m_menuBox->Begin((mode != 0) + 1);

    sOverlayProps props;
    *(int *)&props.rest[2] = -1;
    ((sMenuOvSub *)&props.rest[3])->Init_40b840();

    // TWO scratch temporaries, alternating: the OG uses two scratch pairs ([esp+0x0c]/[esp+0x10] and
    // [esp+0x14]/[esp+0x18]) and its frame is 8 bytes larger than a single temporary produces.
    sPoint t0, t1;
    t0.x = 0.0f; t0.y = 0.0f; props.p00 = t0;
    t1.x = 0.0f; t1.y = 0.0f; props.p08 = t1;
    t0.x = 0.0f; t0.y = 0.0f; props.p10 = t0;
    t1.x = 1.0f; t1.y = 1.0f; props.p18 = t1;

    sMenuOvStage stage;
    stage.a = -1;
    stage.b = 0;
    stage.c = 0;
    stage.d = 0;
    stage.e = 0;
    *(sMenuOvStage *)&props.rest[3] = stage;

    props.rest[8] = 0.0f;
    props.rest[9] = 0.0f;
    *(int *)&props.rest[10] = 1;
    props.layer = 8;

    F(0x268) = (int)gOverlayMgr.GetOverlay(props);
    ((cOverlay *)F(0x268))->SetVisibility(0);
}

// ============================================================================================
// cMenuManager::CreateMenu(eMenuType,int) -- 0x0041dec0, 0x2c0c B (largest single fn in the tree)
// Transcribed 2026-10-20 from the retail image (capstone 5.0.7 linear decode, controls pass) plus
// docs/evidence/menu/evidence-0041dec0-CreateMenu-body-walk-planck9-2026-10-19.md (inherited: extent
// 0x2c0c, 3011 insns, 49 cases 0x00..0x30, tables AFTER body, 305 direct + 3 vtable calls).
// eMenuType enumerator names are NOT attested (planck9 TODO-2) -> numeric cases, do not invent names.
// ============================================================================================
#define TX(o)     (*(cTextString **)&F(o))                       // this-relative cTextString* slot
#define ST(o, id) TX(o)->SetText((id), 0, 0.0f)                  // the 181-site SetText idiom
#define STC(o, p) TX(o)->SetText((unsigned char *)(p), 0, 0.0f)  // SetText(uchar*,int,float) 0x4b3b70
#define CAT(o, p) TX(o)->CatText((unsigned char *)(p), 1)        // CatText(uchar*,int) 0x4b3d00
#define POS_ST(px, py) { sp.x = (px); sp.y = (py); F(0x1b0) = *(int *)&sp.x; F(0x1b4) = *(int *)&sp.y; }
// NOTE the parameter names: with (x, y) the preprocessor also rewrote sp.x / sp.y in the body
// (sp.(0.5f) = ...) -- MSVC6 reported C2143/C2106 at every POS_ST site. Params must not be member names.
// [inferred] unnamed .data layout floats read by the prologue (pool rule: local extern here):
extern float g_f530294, g_f530298, g_f53029c, g_f5302a0, g_f5302a4, g_f5302a8; // 0.06/.06/.1/.5/.7/.7
extern void *g_p5544c0;   // 0x005544c0 -> cDemoManager    [inferred] (case 0x01 StartTimer receiver)
extern void *g_p554484;   // 0x00554484 obj, gate field +0x1e34 (case 0x19) [TODO writer/name]
extern void *g_p5544b0;   // 0x005544b0 -> cNetworkControl-ish obj (cases 0x03 gate +0x58, 14, 16)
extern int  *g_p554450;   // 0x00554450 flag that picks SetText target +0x24c vs +0x250 (case 0x2a) [inferred]
extern void *g_p554470;   // 0x00554470 car-name table base, entries at +0x180 (case 0x21) [inferred]
extern void *g_p55447c;   // 0x0055447c obj, gate field +0xe4 (cases 0x24/0x28) [TODO writer/name]
extern int  *g_p554494;   // 0x00554494 mini-fig source object, bound ptrs at +0x458..+0x470 (case 0x20) [inferred]
extern void *g_p54a330;   // 0x0054a330 cControlInterface (ReplayAllowed, case 0x29) [inferred]
extern int   g_679fe0;    // 0x00679fe0 gate read as the FIRST thing case 0x28 does [inferred name; role unknown]
// 0x0053ee34..0x0053ee64: twelve consecutive dwords the car-select arm (case 0x21) reads as five
// (count, set) pairs plus a table pointer at +0x53ee5c and a count at +0x53ee64. One extern block,
// address-derived name -- the split into g_carInfo[]/g_unlockIds[] is ours, not the OG's.
extern int g_carInfo[12];       // 0x0053ee34 + 4*k  (k = 0..11); g_carInfo[10] = 0x0053ee5c, [11] = 0x0053ee64
// Per-TU float views of the .rodata/.data layout constants this function adds to the six already
// declared above. Values deliberately NOT restated -- retail owns them.
extern float g_f52f3c8, g_f52f440, g_f52fa10, g_f52fa60, g_f52fb1c;
extern float g_f530388, g_f530390, g_f5303a0;
extern cBGRA g_MenuTitleColours[];  // 0x00561748, indexed by the +0x20 frame guard (TAIL) [inferred]
struct sYesNoV { void Begin(int,const sPoint&,int,int,int,int,int,float,int,int); }; // cYesNo::Begin 0x0041b0d0

void cMenuManager::CreateMenu(int type, int a1)
{
    sPoint sp;                       // the staging pair (frame +0x10/+0x14; hottest locals, 152 uses)
    int  id;                         // shared SetText id carrier (cases 0x04/0x06/0x10 merge point)
    float f30 = g_fM18_56123c;       // -0.18f          (prologue +0x30)
    float f34 = g_f530298;           //  0.06f slot A   (+0x34)
    float f40 = g_f530294;           //  0.06f slot B   (+0x40)  -- rule 12: address is the requirement
    float f44 = g_f53029c;           //  0.1f           (+0x44)
    float f5c = g_f5302a0;           //  0.5f           (+0x5c)
    float f60 = g_f5302a4;           //  0.7f slot A    (+0x60)
    float f64 = g_f5302a8;           //  0.7f slot B    (+0x64)
    int   helpX = g_DefaultHelpTextOutMenuPos[0];   // +0xa8
    int   helpY = g_DefaultHelpTextOutMenuPos[1];   // +0xac
    int   guard;                     // -1 sentinel (+0x20): title-colour guard in the tail
    float fA, fB;                    // x87 staging
    int   depth = F(0x198);
    int   dead;                        // sink for the OG's writes to the arg2 REGISTER: the tail
                                       // reloads arg2 with mov ebx,[esp+10Ch] (0x00420955), so those
                                       // stores never reach the highlight logic. Writing them to a1
                                       // would CHANGE behaviour, not just codegen.

    F(0x218) = F(0x54 + 20 * depth);              // lea eax,[depth+depth*4]; mov eax,[esi+eax*4+54h]
                                               // -> row stride 20 B at +0x50, column 1. The tail
                                               // writes the SAME row back at +0x50 + 20*depth.
    F(0x1b0) = g_StandardMenuPos[0];
    F(0x1b4) = g_StandardMenuPos[1];
    if (type >= 0x23 && type <= 0x28) {          // pre-switch range test -- lives OUTSIDE the switch
        F(0x1b0) = g_PauseMenuPos[0];
        F(0x1b4) = g_PauseMenuPos[1];
    }
    F(0x228) = -1;                               // highlight
    F(0x1dc) = 0; F(0x1ec) = 0; F(0x1e0) = 0; F(0x1e8) = 1;   // 0x0041df9d..0x0041dfb5
    F(0x1f0) = 0; F(0x1f4) = 0; F(0x1f8) = 0; F(0x1fc) = 0; F(0x200) = 0;  // the five option flags
    switch (type) {
    case 0x00:
        POS_ST(0.5f, 0.5f);
        ST(0x230, 0x1de); ST(0x234, 0x1df); ST(0x238, 0x5); ST(0x23c, 0x1e0);
        g_p53e3c0[1] = 0; g_p53e3c0[0] = -1; g_p53e3c0[2] = -1;
        SetActivePlayers(3);
        goto TAIL;
    case 0x01:
        F(0x1ec) = 1;
        ST(0x248, 0x8c); fA = 0.0f;
        ST(0x230, 0x64); ST(0x234, 0x65); ST(0x238, 0x11); ST(0x23c, 0xf);
        ST(0x240, 0x66); ST(0x244, 0x34b); ST(0x250, 0xa8);
        g_p53e3c0[1] = 0; g_p53e3c0[0] = -1; g_p53e3c0[2] = -1;
        SetActivePlayers(3);
        ((sDemoTimer *)g_p5544c0)->StartTimer();
        goto TAIL;
    case 0x02:
        F(0x1ec) = 1;
        ST(0x248, 0x64); fA = 0.0f;
        ST(0x230, 0x67); ST(0x234, 0x68); ST(0x238, 0x69); ST(0x23c, 0x6a);
        ST(0x240, 0x141); ST(0x244, 6); ST(0x250, 0xa8);
        g_p53e3c0[1] = 0; g_p53e3c0[0] = 0; g_p53e3c0[2] = -1;
        SetActivePlayers(1);
        goto TAIL;
    case 0x03:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0x65); fA = 0.0f;
        ST(0x230, 0x75); ST(0x234, 0x77);
        if (*(int *)((char *)g_p5544b0 + 0x58) != 7) F(0x1f4) = 0;
        ST(0x244, 6); ST(0x250, 0xa8);
        g_p53e3c0[0] = -1; g_p53e3c0[2] = -1;
        SetActivePlayers(3);
        goto TAIL;
    case 0x04:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0x11); fA = 0.0f;
        ST(0x230, 0x12);
        id = 0x13; goto SET234;
    case 0x05:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0xf); fA = 0.0f;
        ST(0x230, 0x7b); ST(0x234, 0x7c); ST(0x238, 0x7a);
        if (!((sApp31View *)GetApp_49a760())->IsNTSCBuild()) ST(0x23c, 0x23d);
        ST(0x240, 0xa);
        goto SET244;
    case 0x06:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0x66); fA = 0.0f;
        ST(0x230, 0x83);
        id = 0x19; goto SET234;
    case 0x07:
        POS_ST(0.5f, 0.5f);
        id = (F(0x204) == 1 || F(0x204) == 2) ? 0x19 : 0x83;
        ST(0x248, id);
        ST(0x230, 0x31e); CAT(0x230, 0x53ec80);
        ST(0x234, 0x31e); CAT(0x234, 0x53ed44);
        ST(0x244, 6);
        id = (GetParentMenuType() == 6 || GetParentMenuType() == 0x19) ? 8 : 7;
        ST(0x230 + 4 * id, 0xa8);
        dead = (*(int *)((char *)g_secondaryManager + 0x240) == 2);  // dead: see the `dead` note
        goto TAIL;
    case 0x08:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0x7b); fA = 0.0f;
        ST(0x230, 9); ST(0x234, 8); ST(0x238, 0x20c); ST(0x244, 6); ST(0x250, 0xa8);
        goto TAIL;
    case 0x09:
        POS_ST(0.5f, 0.5f);
        fA = 0.0f;
        goto SET18_248;              // shared entry 0x0041f288 inside the case-0x18 body
    case 0x0a: {
        // Options/options-2 page: 4 sliders bound to GetMenuItem(3) with widgets off g_p53e3bc.
        // [NAMED GAP 0a-x87] the interleaved float staging chain (e624..e8c8) is transcribed
        // best-effort; closing check: esp-delta-tracked re-walk next run.
        POS_ST(0.375f, 0.4f);
        ST(0x248, 0x7a);
        ST(0x230, 0x32c); ST(0x234, 0x32d); ST(0x238, 0x33f); ST(0x23c, 0x80);
        ST(0x244, 6); ST(0x250, 0xa8);
        fA = FindMenuMaxStringWidth(1.0f, f5c) * g_half52f408 - 0.08f + f34 + f40 + 0.06f;
        {
            int it; sSliderV *w; int c; String24 nm;
            it = GetMenuItem(3);
            if (it) { w = *(sSliderV **)((char *)g_p53e3bc + 0x20c);
                c = *(int *)((char *)g_p53e3bc + 0x20c);
                if (w) w->Begin(0x398, *(sPoint *)g_p53e3bc, (float)(c - 1) * 0.111111f,
                                0.111345f, &nm, 0x399, 0, 0.3f); }
            it = GetMenuItem(3);
            if (it) { w = *(sSliderV **)((char *)g_p53e3bc + 0x210);
                c = *(int *)((char *)g_p53e3bc + 0x210);
                if (w) w->Begin(0x20d, *(sPoint *)g_p53e3bc, (float)(c - 1) * 0.111111f,
                                0.111345f, &nm, 0x20f, 1, 0.3f); }
            it = GetMenuItem(3);
            if (it) { w = *(sSliderV **)((char *)g_p53e3bc + 0x214);
                c = *(int *)((char *)g_p53e3bc + 0x214);
                if (w) w->Begin(0x20d, *(sPoint *)g_p53e3bc, (float)(c - 1) * 0.111111f,
                                0.25f, &nm, 0x20f, 2, 0.3f); }
            it = GetMenuItem(3);
            if (!it) goto TAIL;
            {   // fn-local static String24[50] + secondary-list triple scan (case-0a tail):
                static String24 s_names50[50];   // 0x00561250, guard byte 0x00561248. Declared HERE,
                                         // not at the top of the function: a function-scope static makes
                                         // MSVC6 hoist the guard test to entry (insn #0, ahead of
                                         // `sub esp,0F4h`), and the atexit registration 0x00519f5e
                                         // belongs to this arm.
                int np = *(int *)((char *)g_secondaryManager + 0x4bc);
                if (np <= 1) { ST(0x23c, -1); goto TAIL; }
                int k = 0;   // [TODO 0a-scan] e7fe..e876 scan predicate untranscribed
                float inv = 1.0f / (float)(np - 1);
                // [NAMED GAP 0a-slider] 0x0041e8c3 pushes EIGHT args (cSlider::Begin(int,const sPoint&,
                //  float,float,String24*,int,int,float)); the two float args are (1/(np-1)) and a
                //  fild/fmul pair whose source form is still untranscribed, so both keep the
                //  placeholder expressions here rather than an invented closed form.
                ((sSliderV *)it)->Begin(3, sp, inv * f40, inv, &s_names50[0], 0x20d, 0x20f, 0.3f);
            }
        }
        goto TAIL;
    }
    case 0x0b: {
        POS_ST(0.5f, 0.5f);
        ST(0x230, 0x23d);
        id = GetRootMenuType();
        ST(0x250, id < 11 ? 0x1b2 : 0xb7);
        int item = GetMenuItem(9);
        id = item;
        if (!item) goto TAIL;
        float *tab = (float *)((unsigned long)(((sApp31View *)GetApp_49a760())->IsNTSCBuild()
                                               ? 0x5302f0 : 0x5302b0));
        int n = ((sApp31View *)GetApp_49a760())->IsNTSCBuild() ? 257 : 8;   // [TODO confirm 257]
        int k = 0;
        while (k < n && *(int *)((char *)g_p53e3bc + 0xb0) != *(int *)&tab[k * 2]) k++;
        if (k == n) k = 0;
        int picks[12];
        for (int i = 0; i < n; i++) picks[i] = (int)tab[i * 2 + 1];   // [TODO picks bounds: OG writes ESP+0xd0..]
        ((sStrSelV *)item)->Begin(0, *(sPoint *)&sp, picks, n, k, 0, 1, 1.0f, -1.0f, 1);
        goto TAIL;
    }
    case 0x0c:
        POS_ST(0.5f, 0.5f);
        ST(0x230, 0xa); ST(0x250, 0xb2);
        { int item = GetMenuItem(7);
          if (!item) goto TAIL;
          sp.x = 0.5f; sp.y = 0.44f;
          ((sOnOffV *)item)->Begin(0, sp, *(int *)((char *)g_p53e3bc + 0xa4), 1, 1); }
        goto TAIL;
    case 0x0d:
        sp.x = 0.5f; sp.y = 0.44f; F(0x1b0) = *(int *)&sp.x; F(0x1b4) = *(int *)&sp.y;
        F(0x1dc) = 1;
        ST(0x230, 9); ST(0x250, 0x1c);
        { int item = GetMenuItem(0);
          if (!item) goto TAIL;
          ((sDialV *)item)->Begin(0, sp, *(int *)((char *)g_p53e3bc + 0x9c), 2,
                                  (float)F(0x1b4) + 0.06f + 0.1f + 0.06f); }
        goto TAIL;
    case 0x0e:
        sp.x = 0.5f; sp.y = 0.44f; F(0x1b0) = *(int *)&sp.x; F(0x1b4) = *(int *)&sp.y;
        F(0x1dc) = 1;
        ST(0x230, 8); ST(0x250, 0x1c);
        { int item = GetMenuItem(0);
          if (!item) goto TAIL;
          ((sDialV *)item)->Begin(0, sp, *(int *)((char *)g_p53e3bc + 0x98), 1,
                                  (float)F(0x1b4) + 0.06f + 0.1f + 0.06f); }
        goto TAIL;
    case 0x0f:
        POS_ST(0.5f, 0.5f);
        ST(0x230, 0x20c); ST(0x250, 0xb2);
        { int item = GetMenuItem(9);
          if (!item) goto TAIL;
          int arr1[3] = { 0x20d, 0x20e, 0x20f };
          sp.x = 0.5f; sp.y = 0.44f;
          ((sStrSelV *)item)->Begin(0, sp, arr1, 3, 0, (int *)0, 1, 1.0f, -1.0f, 1); }
        goto TAIL;
    case 0x10:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0xaa); fA = 0.0f;
        ST(0x230, 0x7d);
        id = 0xab;
    SET234:
        TX(0x234)->SetText(id, 0, 0.0f);
    SET244:
        ST(0x244, 6); ST(0x250, 0xa8);
        goto TAIL;
    case 0x11:
        sp.x = 0.5f; sp.y = 0.37f; F(0x1b0) = *(int *)&sp.x; F(0x1b4) = *(int *)&sp.y;
        F(0x1e8) = 0;
        ST(0x230, 0x7d);
        { int item = GetMenuItem(0xd);
          if (!item) goto TAIL;
          int idx = ((F(0x218) & 1) == 0) ? 1 : 0;   // [TODO: not edx=not;and1 shape]
          ((sCtlCfgV *)item)->Begin(0, sp, idx, 0, 0, 1); }
        goto TAIL;
    case 0x12:
        POS_ST(0.5f, 0.5f);
        ST(0x230, 0xab); ST(0x250, 0xb2);
        { int item = GetMenuItem(7);
          if (!item) goto TAIL;
          sp.x = 0.5f; sp.y = 0.44f;
          ((sOnOffV *)item)->Begin(0, sp, *(int *)((char *)g_p53e3bc + 0xa8 + 4 * (F(0x218) ^ 1 & 1)), 1, 1); }
        goto TAIL;
    case 0x13:
        ST(0x248, 0x75); fA = 0.0f; F(0x1ec) = 1;
        ST(0x230, 0x68); ST(0x234, 0x78); ST(0x238, 0x79); ST(0x244, 6); ST(0x250, 0xa8);
        g_p53e3c0[1] = 0; g_p53e3c0[0] = 1; g_p53e3c0[2] = -1;
        SetActivePlayers(3);
        goto TAIL;
    case 0x14:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0x77); fA = 0.0f;
        ST(0x230, 0xb4); ST(0x234, 0xb3); ST(0x244, 6); ST(0x250, 0xa8);
        g_p53e3c0[0] = 2; g_p53e3c0[2] = -1;
        SetActivePlayers(1);
        ((sNetCtlV *)g_p5544b0)->NeitherServerNorClient();
        goto TAIL;
    case 0x15:
        F(0x1ec) = 1;
        ST(0x248, 0xb4); fA = 0.0f;
        ST(0x230, 0x68); ST(0x234, 0x78); ST(0x238, 0x79); ST(0x244, 6); ST(0x250, 0xa8);
        g_p53e3c0[0] = 2; g_p53e3c0[2] = -1;
        goto TAIL;
    case 0x16:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0xf0); fA = 0.0f;
        STC(0x230, 0x53ed28); STC(0x234, 0x53ed1c); STC(0x238, 0x53ed10);
        STC(0x23c, 0x53ed04); STC(0x240, 0x53ecf8); ST(0x244, 6); ST(0x250, 0xa8);
        SetUpNetworkSessionsMenu();
        ((sNetCtlV *)g_p5544b0)->StartClient();
        goto TAIL;
    case 0x17:
        sp.x = 0.8f; sp.y = 0.78f; F(0x1b0) = *(int *)&sp.x; F(0x1b4) = *(int *)&sp.y;
        F(0x1e8) = 0;
        ST(0x248, 0xf1); fA = 0.0f;
        if (*(int *)((char *)g_p5544b0 + 0x5c) == 1) { ST(0x230, 0xf2); ST(0x234, 0xf3); }
        ST(0x238, 0xf4); ST(0x244, 6); ST(0x250, 0xa8);
        { int item = GetMenuItem(0xe);
          if (item) {
              sp.x = 0.68f; sp.y = 0.07f;
              ((sLobbyV *)item)->Begin(-1, sp, 0);
              *(int *)((char *)item + 0x1c) = 1; *(int *)((char *)item + 0x24) = 1;
              item = GetMenuItem(0xe);
              if (item) {
                  sp.x = 0.84f; sp.y = 0.07f;
                  ((sLobbyV *)item)->Begin(-1, sp, 1);
                  *(int *)((char *)item + 0x1c) = 1; *(int *)((char *)item + 0x24) = 1;
              } else goto TAIL;
              item = GetMenuItem(0xe);
              if (item) {
                  sp.x = 0.22f; sp.y = 0.07f;
                  ((sLobbyV *)item)->Begin(-1, sp, 2);
                  *(int *)((char *)item + 0x1c) = 1; *(int *)((char *)item + 0x24) = 1;
              }
          } }
        goto TAIL;
    case 0x18:
        POS_ST(0.5f, 0.5f);
    SET18_248:                       // shared entry 0x0041f288 -- case 0x09 joins mid-body here
        ST(0x248, 0x11);
        ST(0x230, 0xa9); CAT(0x230, 0x53ec80);
        ST(0x234, 0xa9); CAT(0x234, 0x53ed44);
        ST(0x244, 6);    ST(0x250, 0xa8);
        SetActivePlayers(3);
        goto TAIL;
    case 0x19:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0x67); fA = 0.0f;
        ST(0x230, 0xac); ST(0x234, 0x340); ST(0x244, 6); ST(0x250, 0xa8);
        if (*(int *)((char *)g_p554484 + 0x1e34) != 1) F(0x1f4) = 1;
        goto TAIL;
    case 0x1a: {
        int v, item;
        POS_ST(0.32f, 0.5f);
        F(0x1dc) = 1;
        ST(0x248, 0x78); ST(0x230, 0xf2); ST(0x234, 0x11a); ST(0x238, 0x11b);
        ST(0x23c, 0x72); ST(0x240, 0x11c); ST(0x244, 6);    ST(0x250, 0xa8);
        v = g_p53e3c0[0x1a6c / 4];
        if (!v)            { F(0x1f0) = 1; F(0x1f8) = 1; F(0x1fc) = 1; dead = 1; }
        else if (v >= 10)  { F(0x1f4) = 1; F(0x200) = 1;             dead = 0; }
        item = GetMenuItem(0x11);
        if (!item) goto TAIL;
        sp.x = 0.73f; sp.y = 0.35f;
        ((sLeagueV *)item)->Begin(-1, sp, 1);
        *(int *)((char *)item + 0x24) = 1;
        goto TAIL;
    }
    case 0x1b: {
        // OG maps controller k -> option slot with a dec/neg chain: 0->3, 1->0, 2->1, else->0.
        static const int kMap[5] = { 3, 0, 1, 0, 0 };
        int k, v;
        F(0x1ec) = 1;
        ST(0x248, 0x6b); ST(0x230, 0x84); ST(0x234, 0x86); ST(0x238, 0x87);
        ST(0x23c, 0x85); ST(0x240, 0x88); ST(0x244, 6);    ST(0x250, 0xa8);
        for (k = 0; k < 5; k++)
            if (!ControllerActive(k)) F(0x1f0 + 4 * kMap[k]) = 1;
        v = *(int *)((char *)g_p53e3bc + 0x7f9c) - 1;
        switch (v) {
        case 0:  v = 3; break;
        case 1:  v = 0; break;
        case 2:  v = 2; break;
        case 3:  v = 4; break;
        default: v = 0; break;
        }
        if (F(0x1f0 + 4 * v) == 0) dead = v;   // dead: the tail reloads arg2 from [esp+10Ch]
        goto TAIL;
    }
    case 0x1c: {
        int idx, start_id, cnt, i, e;
        sTrkLockV *lock = (sTrkLockV *)((char *)g_p53e3bc + 0x220);
        POS_ST(0.42f, 0.5f);
        F(0x1dc) = 1;
        idx = (g_p53e3c0[2] == 2) ? g_p53e3c0[g_p53e3c0[0x1a70 / 4] + 0x1a78 / 4]
                                  : g_p53e3c0[3];
        switch (idx - 1) {
        case 0:  start_id = 0x8d; cnt = 5; break;
        case 1:  start_id = 0x97; cnt = 5; break;
        case 2:  start_id = 0x9c; cnt = 5; break;
        case 3:  start_id = 0xa1; cnt = 5; break;
        default: start_id = 0x92; cnt = 4; break;
        }
        ST(0x248, (g_p53e3c0[2] == -1) ? 0x69 : 0x6c);
        for (i = 0; i < cnt; i++) ST(0x230 + 4 * i, start_id + i);
        ST(0x244, 6); ST(0x250, 0xa8);
        for (i = 0; i < cnt; i++)
            if (!lock->IsTrackUnlocked(idx, i + 1)) F(0x1f0 + 4 * i) = 1;
        e = *(int *)((char *)g_p53e3bc + idx * 4 + 0x7fa0);   // [NAMED GAP 1c-e] index form UNRECHECKED
        if (F(0x1ec + 4 * e) == 0) dead = e - 1;   // dead: the tail reloads arg2 from [esp+10Ch]
        goto TAIL;
    }
    case 0x1d: {
        int *buf = g_p53e3c0;
        int edx, edi, val, item;
        POS_ST(0.5f, 0.5f);
        ST(0x230, 0xb); ST(0x250, 0xb2);
        item = GetMenuItem(8);
        if (!item) goto TAIL;
        if (buf[2] == 2) { int i = buf[0x1a70 / 4]; edx = buf[i + 0x1a78 / 4]; edi = buf[i + 0x1aa0 / 4]; }
        else            { edx = buf[3]; edi = buf[4]; }
        edx += 2;
        val = *(int *)((char *)g_p53e3bc + (edi + edx * 4) * 4 + edx * 4);  // [NAMED GAP 1d-idx]
        sp.x = 0.5f; sp.y = 0.44f;
        ((sNumSelV *)item)->Begin(0, sp, val, 1, 5, 1);
        goto TAIL;
    }
    case 0x1e: {
        int p;
        sTrkLockV *lock = (sTrkLockV *)((char *)g_p53e3bc + 0x220);
        POS_ST(0.5f, 0.5f);
        F(0x1dc) = 1;
        ST(0x248, 0xb0); ST(0x230, 0xad); ST(0x234, 0xae); ST(0x244, 6); ST(0x250, 0xa8);
        for (p = 0; p < 2; p++)
            if (!lock->IsBonusUnlocked(g_p53e3c0[3], p)) F(0x1f0 + 4 * p) = 1;
        goto TAIL;
    }
    case 0x1f: {
        int item, flag;
        POS_ST(0.5f, 0.36f);
        F(0x1e8) = 0;
        ST(0x230, 0xb6); ST(0x250, 0xb1);
        item = GetMenuItem(0xc);
        if (!item) goto TAIL;
        flag = (~F(0x218)) & 1;
        sp.x = 0.5f; sp.y = 0.25f;
        ((sNameEntV *)item)->Begin(0, sp, *(unsigned short **)((char *)g_p53e3bc + 20 * flag + 4), 1);
        goto TAIL;
    }
    case 0x20: {
        int item, k;
        POS_ST(0.5f, 0.36f);
        ST(0x230, 0x6e); ST(0x250, 0xb2);
        item = GetMenuItem(0xa);
        if (!item) goto TAIL;
        sp.x = 0.5f; sp.y = 0.3f;
        ((sFigSelV *)item)->Begin(0, sp, 1.0f, 0, 1, 1);
        *(int *)((char *)item + 0x1c) = 1;
        // [NAMED GAP 20-walk] The OG walks four bound pointers taken from *(0x00554494)+0x458/0x460/0x468/
        // 0x470 (each minus 8, three of them expressed relative to the fourth), calls AddMiniFig 8 times
        // with a 4-dword record and advances the base ONE BYTE per iteration; then 2 more calls off
        // *(0x0053e3bc)+0x7f6c at stride 0x10. Transcribed literally -- the source-level shape is NOT
        // established, so this arm is the weakest in the function.
        {   int  *mp = g_p554494;
            char *q    = reinterpret_cast<char *>((unsigned long)mp[0x470 / 4]) - 8;
            long  d458 = (long)(reinterpret_cast<char *>((unsigned long)mp[0x458 / 4])
                               - reinterpret_cast<char *>((unsigned long)mp[0x470 / 4]));
            long  d460 = (long)(reinterpret_cast<char *>((unsigned long)mp[0x460 / 4])
                               - reinterpret_cast<char *>((unsigned long)mp[0x470 / 4]));
            long  d468 = (long)(reinterpret_cast<char *>((unsigned long)mp[0x468 / 4])
                               - reinterpret_cast<char *>((unsigned long)mp[0x470 / 4]));
            for (k = 0; k < 8; k++) {
                char *rec[4];
                rec[0] = q + d458; rec[1] = q; rec[2] = q + d460; rec[3] = q + d468;
                ((sFigSelV *)item)->AddMiniFig(rec);
                q++;
            }
            for (k = 0; k < 0x20; k += 0x10)
                ((sFigSelV *)item)->AddMiniFig((char *)g_p53e3bc + 0x7f6c + k);
        }
        ((sFigSelV *)item)->SetCurrMiniFig(
            *(int *)((char *)g_p53e3bc + 0x7f8c + ((~F(0x218)) & 1) * 4));
        goto TAIL;
    }
    case 0x21: {
        int  item, i, j, eax, total = 0, flag = 1;
        int  counts[5], sets[5];
        POS_ST(0.5f, 0.36f);
        ST(0x230, 0x6d); ST(0x250, 0xb2);
        item = GetMenuItem(0xb);
        if (!item) goto TAIL;
        for (i = 0; i < 5; i++) { counts[i] = 0; sets[i] = 0; }
        eax = 0;
        if (g_p53e3c0[2] == 4 && g_p53e3c0[3] == 0) {
            eax = 1; flag = 0; counts[0] = 0x2d; sets[0] = 1;
        } else {
            counts[0] = g_carInfo[5]; counts[1] = g_carInfo[7]; counts[2] = g_carInfo[8];
            counts[3] = g_carInfo[6]; counts[4] = g_carInfo[9];
            sets[0]   = g_carInfo[0]; sets[1]   = g_carInfo[2]; sets[2]   = g_carInfo[3];
            sets[3]   = g_carInfo[1]; sets[4]   = g_carInfo[4];
        }
        sp.x = 0.5f; sp.y = 0.3f;
        ((sCarSelV *)item)->Begin(0, sp, 1.0f, eax, 1, 1);
        *(int *)((char *)item + 0x1c) = 1;
        for (i = 0; i < 5; i++) {
            char **src = (char **)((char *)g_p554470 + counts[i] * 4 + 0x180);
            total += sets[i];
            for (j = 0; j < sets[i]; j++) ((sCarSelV *)item)->AddCar(src[j]);
        }
        if (flag) {
            sCarLockV *lock = (sCarLockV *)((char *)g_p53e3bc + 0x240);
            char      *cc   = (char *)g_p53e3bc + 0x94c;
            char      **names = (char **)((char *)g_p554470 + 0x180);
            int        n     = g_carInfo[11];
            for (i = 0; i < 0x28; i++) { ((sCarSelV *)item)->AddCar(cc); cc += 0x2f4; }
            for (i = 0; i < n; i++) {
                int id = ((int *)(unsigned long)g_carInfo[10])[i];  // table ptr stored at 0x0053ee5c
                if (lock->IsCarUnlocked(id)) { ((sCarSelV *)item)->AddCar(names[id]); total++; }
            }
        }
        { int cur = *(int *)((char *)g_p53e3bc + 0x7f94 + ((~F(0x218)) & 1) * 4);
          if (cur >= total) cur = 0;
          ((sCarSelV *)item)->SetCurrCar(cur); }
        goto TAIL;
    }
    case 0x22: {
        int   item, edi;
        char *rec;
        int   acc;
        POS_ST(0.4f, 0.36f);
        if (!(g_p53e3c0[0] == 2 && *(int *)((char *)g_p5544b0 + 0x5c) == 2)) F(0x1dc) = 1;
        edi = (~F(0x218)) & 1;
        TX(0x230)->SetText((unsigned short *)((char *)g_p53e3bc + 20 * edi + 4), 0, 0.0f);
        ST(0x250, 0xb7);
        // [NAMED GAP 22-idx] the record stride 0x344 is measured (lea/shl/add chain), the record TYPE is not.
        acc  = (edi + (edi + edi * 2) * 4) << 4;
        acc += edi;
        rec  = (char *)g_p53e3c0 + acc * 4 + 0x4c;
        item = GetMenuItem(0xa);
        if (item) {
            sp.x = *(float *)&F(0x1b0) + g_f52fa60; sp.y = *(float *)&F(0x1b4) + g_f530390;
            ((sFigSelV *)item)->Begin(-1, sp, 0.5f, 1, 0, 1);
            ((sFigSelV *)item)->AddMiniFig(rec + 0x324);
            ((sFigSelV *)item)->SetCurrMiniFig(0);
            *(int *)((char *)item + 0x1c) = 1;
        }
        item = GetMenuItem(0xb);
        if (item) {
            sp.x = *(float *)&F(0x1b0) - g_f52f3c8; sp.y = *(float *)&F(0x1b4) - g_f530298;
            ((sCarSelV *)item)->Begin(-1, sp, 0.5f, 1, 1, 1);
            ((sCarSelV *)item)->AddCar(rec + 0x20);
            ((sCarSelV *)item)->SetCurrCar(0);
            *(int *)((char *)item + 0x1c) = 1;
        }
        item = GetMenuItem(1);
        if (item) {
            sp.x = 0.4f; sp.y = 0.36f;
            ((sYesNoV *)item)->Begin(0, sp, 1, -1, -1, 0xb8, -1, 0.8f, 0, 1);
            *(int *)((char *)item + 0x1c) = 1;
            *(int *)((char *)item + 0x24) = 1;
        }
        goto TAIL;
    }
    // ---- pause-menu family 0x23..0x28 (the prologue already swapped in g_PauseMenuPos) ----
    case 0x23: {
        int v = g_p53e3c0[2];
        ST(0x248, 0x16); fA = 1.0f;                    // 0x23..0x28 stage +0x2c = 1 (fA family marker)
        ST(0x230, 0x17); ST(0x234, 0x18); ST(0x238, 8); ST(0x23c, 9);
        if (g_p53e3c0[1] != 0 && v == 7) ST(0x240, 0x19);
        ST(0x244, (v == 3) ? 0x33c : (v == 4) ? 0x33b : (v == 2) ? 0x3a3 : 0x239);
        goto TAIL;
    }
    case 0x24:
        ST(0x248, 0x16); fA = 1.0f;
        ST(0x230, 0x17); ST(0x234, 8); ST(0x238, 9); ST(0x23c, 0x19);
        ST(0x244, (*(int *)((char *)g_p55447c + 0xe4) != 0) ? 0x23a : 0x247);
        goto TAIL;
    case 0x25: {
        int item;
        ST(0x248, 0x16); fA = 1.0f;
        ST(0x230, 0x18); ST(0x24c, 0x1c);              // 0x24c is a slot only this family touches
        item = GetMenuItem(1);
        if (!item) goto TAIL;
        sp.x = *(float *)&F(0x1b0);                    // [NAMED GAP 25-pos] x-term of the staged pair
        sp.y = *(float *)&F(0x1b4) + g_f530388;
        ((sYesNoV *)item)->Begin(0, sp, 0, -1, -1, 0x1b, -1, 0.8f, 0, 1);
        fB = *(float *)((char *)item + 0x34) - *(float *)((char *)item + 0x2c) + g_f5303a0;
        f44 = fB;                                      // slot +0x44 is the TAIL line-spacing step
        goto TAIL;
    }
    case 0x26: {
        int item;
        ST(0x248, 0x16); fA = 1.0f;
        ST(0x230, 8); ST(0x24c, 0x1c);
        item = GetMenuItem(0);
        if (!item) goto TAIL;
        sp.x = *(float *)&F(0x1b0);
        sp.y = *(float *)&F(0x1b4) + f40 + f44 + f40;   // 0.06 + 0.1 + 0.06 (measured staging)
        ((sDialV *)item)->Begin(0, sp, *(float *)((char *)g_p53e3bc + 0x98), 1, 0.0f);
        f44 = *(float *)((char *)item + 0x34) - *(float *)((char *)item + 0x2c) + g_f52fa10;
        goto TAIL;
    }
    case 0x27: {
        int item;
        ST(0x248, 0x16); fA = 1.0f;
        ST(0x230, 9); ST(0x24c, 0x1c);
        item = GetMenuItem(0);
        if (!item) goto TAIL;
        sp.x = *(float *)&F(0x1b0);
        sp.y = *(float *)&F(0x1b4) + f40 + f44 + f40;
        ((sDialV *)item)->Begin(0, sp, *(float *)((char *)g_p53e3bc + 0x9c), 2, 0.0f);
        f44 = *(float *)((char *)item + 0x34) - *(float *)((char *)item + 0x2c) + g_f52fa10;
        goto TAIL;
    }
    case 0x28: {
        // [NAMED GAP 28-id] the OG id chain has a FOURTH nested switch whose jump table is the
        // post-body table at 0x00420bb0 (index v-2, span 6). The table contents are outside the decoded
        // body and were NOT read this run, so the chain below stops at the 0x23/0x24 arms.
        int v = g_p53e3c0[2], id, item;
        ST(0x248, 0x16); fA = 1.0f;
        if (g_679fe0 == 0) goto TAIL;                  // [NAMED GAP 28-gate] role of 0x005679fe0 unknown
        id = (v == 3) ? 0x33c : (v == 4) ? 0x33b : (v == 2) ? 0x3a3 : 0x239;
        ST(0x230, id); ST(0x24c, 0x1c);
        item = GetMenuItem(1);
        if (!item) goto TAIL;
        sp.x = *(float *)&F(0x1b0);
        sp.y = *(float *)&F(0x1b4);
        ((sYesNoV *)item)->Begin(0, sp, 0, -1, -1, (id == 0x23a) ? 0x1b : -1,
                                 (id == 0x23a) ? 0x348 : 0x1b, 0.8f, 0, 1);
        f44 = *(float *)((char *)item + 0x34) - *(float *)((char *)item + 0x2c) + g_f5303a0;
        goto TAIL;
    }
    case 0x2a: {
        int item, id, slot;
        if (GetRootMenuType() == 0x2d) { sp.x = g_SparkyFoyerMenuPos[0]; sp.y = g_SparkyFoyerMenuPos[1]; }
        else { sp.x = 0.5f; sp.y = 0.45f; }
        F(0x1b0) = *(int *)&sp.x; F(0x1b4) = *(int *)&sp.y;
        { int t = F(0x204);
          id = (t == 2) ? 0x340 : (t == 1) ? 0x83 : 0x119; }
        ST(0x230, id);
        slot = (*g_p554450 != 0) ? 0x24c : 0x250;
        ST(slot, 0x1c);
        item = GetMenuItem(1);
        if (!item) goto TAIL;
        sp.x = *(float *)&F(0x1b0);
        sp.y = *(float *)&F(0x1b4) + f40 + f34 + f30 + g_f52fb1c;
        ((sYesNoV *)item)->Begin(0, sp, 0, -1, -1, 0x1b, -1, 0.8f, 0, 1);
        f44 = *(float *)((char *)item + 0x34) - *(float *)((char *)item + 0x2c) + g_f5303a0;
        goto TAIL;
    }
    case 0x2b: {
        int item;
        POS_ST(0.5f, 0.5f);
        ST(0x230, 0x83);
        item = GetMenuItem(1);
        if (!item) goto TAIL;
        sp.x = *(float *)&F(0x1b0);
        sp.y = *(float *)&F(0x1b4) + f34 + f30 + g_f5303a0;
        ((sYesNoV *)item)->Begin(0, sp, 0, -1, -1, -1, -1, 0.8f, 0, 1);
        goto TAIL;
    }
    case 0x29: {
        int *buf = g_p53e3c0;
        int v, id, item;
        sCtlIfV *ctl;
        POS_ST(0.5f, 0.5f);
        guard = 1;                                     // title-colour index read by the TAIL
        v = buf[2];
        ST(0x248, (v == 4) ? 0x39a : (v == 3) ? 0x39b : 0x63);
        if (buf[1] != 0) ST(0x230, 0x14c);
        if (buf[3] != 0) ST(0x23c, 0x23b);
        v = buf[2];
        if (v == 2) {
            if (buf[0x1a70 / 4] < buf[0x1a6c / 4]) ST(0x230, 0x13f);
            item = GetMenuItem(2);
            if (item) {
                sp.x = *(float *)&F(0x1b0);
                sp.y = *(float *)&F(0x1b4) + f40 * g_f52f440 + f34 + f30 + g_f52f3c8;
                ((sPostRaceV *)item)->Begin(-1, sp);
                *(int *)((char *)item + 0x1c) = 1;
                *(int *)((char *)item + 0x24) = 1;
            }
        }
        // 0x004206c6 is a dead `sub ecx,3 / je / dec ecx` pair -- both arms fall through to the same
        // SetText, i.e. MSVC kept the condition of an inlined test whose result nobody read.
        ST(0x234, 0x238);
        v = buf[2];
        if (v != 3 && v != 4 && buf[0] != 2) {
            ctl = (sCtlIfV *)g_p54a330;
            if (ctl->ReplayAllowed()) ST(0x238, 0x62);
        }
        if (buf[1] != 0) ST(0x244, 0x23a);
        else             ST(0x244, (buf[2] == 4) ? 0x33b : 7);
        goto TAIL;
    }
    case 0x2c:
    default:                                           // 0x0041dfb7 `cmp eax,30h / ja 0x0042090f`
        goto TAIL;
    case 0x2d:
        sp.x = g_SparkyFoyerMenuPos[0]; sp.y = g_SparkyFoyerMenuPos[1];
        F(0x1b0) = *(int *)&sp.x; F(0x1b4) = *(int *)&sp.y;
        ST(0x230, 0x17); ST(0x234, 0x19); ST(0x238, 0x23b);
        goto TAIL;
    case 0x2e: {
        int item;
        POS_ST(0.5f, 0.5f);
        ST(0x230, 0x19);
        item = GetMenuItem(1);
        if (!item) goto TAIL;
        sp.x = *(float *)&F(0x1b0);
        sp.y = *(float *)&F(0x1b4) + f34 + f30 + g_f52fb1c;
        ((sYesNoV *)item)->Begin(0, sp, 0, -1, -1, -1, -1, 0.8f, 0, 1);
        goto TAIL;
    }
    case 0x2f:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0x14e);
        ST(0x230, 0x86); ST(0x234, 0x87); ST(0x238, 0x85); ST(0x23c, 0x88);
        goto TAIL;
    case 0x30:
        POS_ST(0.5f, 0.5f);
        ST(0x248, 0x1da);
        ST(0x230, 0x1db); ST(0x234, 0x1dc); ST(0x238, 0x1dd);
        goto TAIL;
    }

TAIL:
    FindNumMenuOptions();
    {
        cBGRA *grey = (cBGRA *)&DAT_00561700;          // 0x0042092a pushes &0x00561700
        cBGRA  plain;                                   // 0x00420935 stores -1 in a local and pushes &local
        int    i;
        *(int *)&plain = -1;
        for (i = 0; i < 5; i++)
            TX(0x230 + 4 * i)->SetColour(F(0x1f0 + 4 * i) ? *grey : plain);
    }
    {
        int sel = a1;
        if (F(0x22c)) {
            if (!IsOptionValid(a1)) {
                for (;;) {
                    sel++;
                    if (sel > 5) sel = 0;
                    if (sel == a1) break;
                    if (IsOptionValid(sel)) break;
                }
            }
        }
        F(0x50 + 20 * depth) = sel;                    // (depth+4)*5 dwords -- the row's highlight column
        HighlightItem(F(0x50 + 20 * depth), 1);
    }
    {
        sPoint p;
        p.x = *(float *)&F(0x1b0);
        p.y = *(float *)&F(0x1b4);
        ((cTextString *)F(0x248))->SetScale(f5c);
        ((cTextString *)F(0x248))->SetPosition(p, 1);
        if (guard >= 0)
            ((cTextString *)F(0x248))->SetColour(g_MenuTitleColours[guard]);
        p.y = *(float *)&F(0x1b4) + f34;
        for (int i = 0; i < 5; i++) {
            cTextString *w = (cTextString *)F(0x230 + 4 * i);
            if (*(short *)((char *)w + 4) != 0) { w->SetPosition(p, 1); p.y += f40; }
        }
        ((cTextString *)F(0x244))->SetPosition(p, 1);
        ((cTextString *)F(0x24c))->SetScale(f60);
        ((cTextString *)F(0x24c))->SetPosition(p, 1);
        ((cTextString *)F(0x250))->SetScale(f64);
        { sPoint hp; hp.x = *(float *)&helpX; hp.y = *(float *)&helpY;
          ((cTextString *)F(0x250))->SetPosition(hp, 1); }
    }
    FindMenuBounds();
    UpdateMenuTab(1);
}


