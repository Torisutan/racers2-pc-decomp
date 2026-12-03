#ifndef LR2_CHARACTERBUILDER_H
#define LR2_CHARACTERBUILDER_H

// Character Builder.cpp — cCharacterBuilderManager, the front-end minifig-customisation manager (borrows a
// 3D minifig/camera/lights from the secondary manager, drives a scrolling body-part menu). PS2 oracle:
// Character Builder.cpp / cCharacterBuilderManager (LR2.MAP). PC cluster anchored 2026-07-20 via
// references_to cSecondaryManager::ReturnMiniFig (0x4291e0) -> ReturnMiniFig 0x464a60 (offsets +0x2720/
// +0x271c match PS2). Cluster ~0x464840-0x465xxx. A LARGE object (fields at +0x271c..+0x27ac+).
//
// Borrowed-resource slots (PS2=PC): minifig* @+0x271c / id @+0x2720; camera* @+0x2724 / id @+0x2728;
// ambient* @+0x272c / id @+0x2730; 2 directional lights out @+0x2734/+0x2738 / ids @+0x273c/+0x2740.

#include "Secondaries.h"   // cSecondaryManager (Return*/light-return callees) + cCamera/cLegoMiniFig/... fwd decls

// Embedded sub-object ctors run by the manager ctor (declared-only views; masked relocs).
// cStaticOverlayManager::cStaticOverlayManager() 0x00460680 is include/BuilderCommon.h's own ctor
// (defined in BuilderCommon.cpp). A local cCBMStaticOverlayCtor/cCBStaticOverlayCtor view named it
// `Ctor` -- a duplicate mangled name for it. The call site now uses PLACEMENT NEW, which is how this
// tree already spells construct-on-existing-storage (~40 TUs); collapse 2026-07-30.
#include "BuilderCommon.h"   // cStaticOverlayManager + cScrollingMenu spine      // cStaticOverlayManager::cStaticOverlayManager 0x00460680 (@+0xc)
// cScrollingMenu::cScrollingMenu(int) 0x004609e0 -- same story, same fix (was cCBMScrollingMenuCtor /
// cCBScrollingMenuCtor::Ctor). // cScrollingMenu::cScrollingMenu(int) 0x004609e0 (@+0x410)

// End()'s collaborators. The two embedded sub-objects are hidden through their own Hide(); the borrowed
// overlays/text strings are cleared through the Overlay.cpp value types.
struct cCBStaticOverlayHide { void Hide(); };   // 0x004608d0  cStaticOverlayManager::Hide (@this+0xc)
struct cCBScrollingMenuHide { void Hide(); };   // 0x00460f10  cScrollingMenu::Hide       (@this+0x410)
// cOverlay::SetVisibility(int) 0x004b2e20 is Overlay.h's own method; a cCBOverlay view duplicated it.            // 0x004b2e20 cOverlay::SetVisibility
// cTextString::SetText(int,int,float) 0x004b3b10 is include/Overlay.h's own method (status.json owner
// cTextString/Overlay.cpp); a local cTextString view here was a duplicate mangled name for it
// (alias collapse 2026-07-30).
#include "Overlay.h"   // cTextString (SetText id-overload 0x004b3b10)  // 0x004b3b10 cTextString::SetText
// The NPC-text manager singleton @0x00554490; End() only tests its +0x5c and calls RemoveNPCText.
struct cCBNpcTextMgr { char _pad[0x5c]; int busy; };
// 0x00554490: was `((cCBNpcTextMgr *)g_npcTextMgr)` here, a second symbol on it. The cCBNpcTextMgr VIEW above stays (it is
// the only place +0x5c is named `busy`) and is reached by cast.
#include "NPCText.h"   // cNPCTextManager + g_npcTextMgr @0x00554490
extern "C" void RemoveNPCText_460050(int type);       // 0x00460050 cNPCTextManager::RemoveNPCText(eNPCType)

struct cCharacterBuilderManager {
    cCharacterBuilderManager();   // 0x00463ec0 (build 2 sub-objects + init borrowed-resource slots to -1/0)
    // 0x00463f20 (PS2 `~cCharacterBuilderManager` 0x270cf0, 100B) -- added 40e. Tears the two embedded
    // members down in REVERSE construction order: the cScrollingMenu @+0x410 first, then the
    // cStaticOverlayManager @+0xc. SAFE TO DECLARE: the only other TU that names this class
    // (src/secondaries/Secondaries.cpp) reaches it through a POINTER, never by value and never via
    // `delete` -- so no new destructor calls are generated anywhere. Verified before adding.
    ~cCharacterBuilderManager();
    void Begin(int a);      // 0x004644d0  enter the character builder (PS2 Begin__24cCharacterBuilderManagerFi
                            //             @0x2714b0; PC body uses the +0x274c..+0x27ac field band)
    void ReturnMiniFig();   // 0x00464a60  return borrowed minifig (@+0x271c/+0x2720)
    void ReturnCamera();    // 0x00464d30  return borrowed 3D camera (@+0x2724/+0x2728)
    void SetUpCamera();     // 0x00464c20 (PS2 SetUpCamera__24cCharacterBuilderManagerFv @0x271d90)
    void SetUpMiniFig();    // 0x004648c0 (PS2 SetUpMiniFig__24cCharacterBuilderManagerFv @0x271950)
    void SetUpLights();     // 0x00464aa0 (PS2 SetUpLights__24cCharacterBuilderManagerFv)
    void DrawPartOverlays(float dt);  // 0x00464d70 (PS2 DrawPartOverlays__24cCharacterBuilderManagerFf)
    void ClipOverlayToViewport(struct cOverlay *ov);  // 0x00464ff0 (PS2
    void Initialise(struct cFont *font);  // 0x00463f40 (PS2
                            //   Initialise__24cCharacterBuilderManagerFP5cFont @0x270d60)
    void BuildScrollingMenu();           // 0x00464840 (PS2
                            //   BuildScrollingMenu__24cCharacterBuilderManagerFv)
                            //   ClipOverlayToViewport__24cCharacterBuilderManagerFP8cOverlay)
                            //   borrow a minifig, map saved part choices onto the 4 menu tiers
                            //   borrow the 3D camera, set its viewport/FOV, aim it at the minifig
    void ReturnLights();    // 0x00464bb0  return 2 directional lights (@+0x2740 down) + ambient (@+0x272c/+0x2730)
    void InitScrollingState(int a, float b);  // 0x00465210  seed the part-scroll animation state fields
    void End();             // 0x00464700 (PS2 0x00271710)
};

#endif // LR2_CHARACTERBUILDER_H
