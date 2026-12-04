// Select Car.cpp — cCarSelect (front-end car-select menu item). PS2 twin Select Car.cpp / cCarSelect.
// Backend base (twin of Select Racer.cpp). See include/SelectCar.h for the anchor + layout.

#include "SelectCar.h"
#include "Maths.h"         // Vector / Quaternion value types
#include "BuilderCommon.h" // cCarDisplay cross-TU view (ShutDown/SetNewCar/DestroyCar)
#include "Secondaries.h"   // cSecondaryManager spine (the Return*/light-return teardown callees)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// The default car-display position SetCurrCar hands to cCarDisplay::SetNewCar (a file-scope const Vector).
extern Vector DAT_0056b9d0;   // 0x0056b9d0

// The cSecondaryManager singleton this TU borrows the camera + lights from. Loaded as `mov ecx,[0x554470]`
// (same distinct global slot as Select Racer.cpp — NOT g_menuManager@0x5544a8; the Return* callees pin it).
// g_secondaryManager: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

void operator delete(void *p);            // 0x004a41b0  (the raw deallocator; display is deleted in ShutDown)

// cCarSelect::Initialise(cFont *font)  (OG 0x0042b710, 0x53 bytes, ends 0x0042b762 then thirteen `90`;
// PS2 0x0031dda0, 0x54) — store the menu font at the cMenuItem slot +0x18, then allocate the single
// cCarDisplay (0xa0) this selector owns, seed it from the secondary-manager singleton (+4 <- its +0x74,
// +8/+0xc zeroed) and Initialise it through display@+0x19c.
//
// SAME ALLOCATION SHAPE AS cScrollingMenu::InitIconCarDisplays (src/builder/BuilderCommon.cpp, already
// matched): `operator new` then an INLINE constructor guarded by the compiler's own null test, with the
// explicit `else d = 0;` arm. VC6 DUPLICATES the common tail into both arms -- codegen, not two paths.
//
// TWO SOURCE-SHAPE LEVERS, BOTH FOUND THE HARD WAY (73.1% -> 96.2% -> 100%):
//  1. The singleton read MUST be INLINE in the +4 store. Hoisting it to a named local `int v = ...` made
//     VC6 pick the OTHER register for the shared zero (edx instead of ecx) and cost 7 instructions of
//     diff. A named local for a loaded value is not free -- it can move the whole allocation.
//  2. WRITE THE VALUE-PRODUCING STORE FIRST, not in the OG's emitted order. Source order here is
//     +4 (the loaded value), then the two zero stores; VC6 SINKS the +4 store below the zeros, emitting
//     `load v / +8=0 / +0xc=0 / +4=v`. Writing them in the emitted order instead scores 88.5%.
void cCarSelect::Initialise(cFont *font)
{
    this->font = font;
    m_display = new cCarDisplay;
    m_display->Initialise();
}

// cCarSelect::cCarSelect()  (OG 0x0042b690, 0x7d bytes; PS2 0x0031dd10) — construct the base menu item
// with mode -1, then zero/-1 the selector's own fields (count@+0x18c, curr@+0x190, display@+0x19c, the
// borrowed-camera slot @+0x194/+0x198, the borrowed-ambient slot @+0x1a0/+0x1a4, misc @+0x48/+0x1b8..+0x1c4)
// and free-mark the 2 directional-light slots (out ptrs @+0x1a8, slot ids @+0x1b0 = -1) via a walking ptr.
// The compiler stores this class's vtable (@0x530640) over the base's.
// 2026-12-04: scalars are MEMBER INITIALIZERS (before the compiler's vptr store, as in the OG).
cCarSelect::cCarSelect()
    : cMenuItem(-1), m_isSubItem(0), m_numCars(0), m_curr(0), m_camera(0), m_cameraSlot(-1),
      m_display(0), m_ambientLight(0), m_ambientSlot(-1), m_f1b8(0), m_f1bc(0), m_f1c0(0), m_f1c4(0)
{
    for (int i = 0; i < 2; i++) {
        m_dirLights[i] = 0;
        m_dirLightSlots[i] = -1;
    }
}

// cCarSelect::AddCar(sBrickCreationWrapper*)  (OG 0x0042b900, 0x1d bytes; PS2 0x0031e030) — append the
// car-build wrapper pointer to the array (element = this + count*4 + 0x4c), then bump the count @+0x18c.
// PC reads count once for the store, then re-reads +0x18c for the increment (two `mov eax,[ecx+0x18c]`).
void cCarSelect::AddCar(sBrickCreationWrapper *car)
{
    m_cars[m_numCars] = car;
    m_numCars += 1;
}

// cCarSelect::SetCurrCar(int)  (OG 0x0042b920, 0x67 bytes; PS2 0x0031e050) — store curr@+0x190 = index,
// then show that car on the display (@+0x19c) at the default position with the identity orientation.
// REIMPLEMENTED (behaviorally exact, NO golden), but the floor MOVED on 2026-08-29 — see the tick 21 entry
// in docs/ai/phaseb-class-recon-loop.md. The OG builds the identity quaternion by materializing a
// Vector(0,0,0) temp (28-byte frame) and copying its x/y/z back THROUGH MEMORY into the quaternion (a
// non-constant-folded reload: `mov [esp+k],0; mov edx,[esp+k]; mov [esp+0xc+k],edx`).
//
// SHAPES THAT FAIL — VC6 /O2 constant-folds all of them to a 16-byte frame with 4 direct stores:
//   direct field init; Vector v(0,0,0) + copy; a local Quaternion(const Vector&,float) view;
//   and (tried 2026-08-29) a helper taking the Vector BY VALUE — folding survives inlining. 11.5%.
// A `const volatile Vector *` read keeps the reload but forces a pointer register (+`push esi`). 35.3%.
//
// WHAT WORKS STRUCTURALLY: three `volatile float` frame locals. That reproduces the 28-BYTE FRAME and the
// store/reload pairs — 23/23 instructions, control flow 100%, skeleton 69.6% (the folded shapes cannot get
// there at all, since their frame is the wrong size). `volatile` is used here exactly as VPTR_BASE uses it
// in src/events2/ScriptedEvents.cpp: a modelling device that pins codegen the plain source cannot.
// RESIDUE: instruction SCHEDULING around the `+0x190` store — the OG loads the index arg after the first
// store/load pair and stores it to the member late (step 11 of 17); every source ordering tried either
// hoists the load to the top or sinks the whole pair. Not yet byte-identical.
// FILE-LOCAL, and the by-VALUE Vector parameter is the whole point. When this inlines, `v` gets its own
// frame slot initialised from the argument and then READ BACK member by member -- which is exactly the
// non-constant-folded reload the OG emits. Every shape that passes the Vector by REFERENCE, or writes the
// four fields directly, lets VC6 /O2 propagate the constants and collapse the 28-byte frame to 16.
void cCarSelect::SetCurrCar(int index)
{
    m_curr = index;
    volatile float v[3];
    Quaternion rot;
    v[0] = 0.0f;
    rot.x = v[0];
    v[1] = 0.0f;
    rot.y = v[1];
    v[2] = 0.0f;
    rot.z = v[2];
    rot.w = 1.0f;
    m_display->SetNewCar(m_cars[index], DAT_0056b9d0, rot, 1);
}

// cCarSelect::GetCCData(sBrickCreationWrapper*&)  (OG 0x0042bc90, 0x19 bytes; PS2 0x0031e450) — copy the
// current selection's wrapper pointer (element = this + curr*4 + 0x4c) out to `out`, and return the
// current index @+0x190. Body-confirmed vs PS2 0x31e450 (twin of GetMiniFigInfo).
int cCarSelect::GetCCData(sBrickCreationWrapper *&out)
{
    out = m_cars[m_curr];
    return m_curr;
}

// cCarSelect::ShutDown()  (OG 0x0042b770, 0x4e bytes; PS2 0x0031de00) — return the borrowed 3D camera
// (@+0x194, slot @+0x198) to the secondary manager, call RemoveLights, then shut down + delete the
// borrowed car-display (@+0x19c). Body-confirmed vs PS2 0x31de00 (twin of cMiniFigSelect::ShutDown).
void cCarSelect::ShutDown()
{
    if (m_cameraSlot != -1) {
        gTheGameManager.m_secondaryMgr->ReturnCamera3D(m_camera, m_cameraSlot);
        m_cameraSlot = -1;
    }
    RemoveLights();
    m_display->ShutDown();
    operator delete(m_display);
}

// cCarSelect::End()  (OG 0x0042baa0, 0x52 bytes; PS2 0x0031e200) — menu-item teardown: drop the arrow
// overlays (if not a sub-item, +0x48==0), run the base cMenuItem::End, return the borrowed 3D camera
// (@+0x194/+0x198) to cSecondaryManager, RemoveLights, then destroy the current car on the display (@+0x19c)
// WITHOUT deleting the display itself (unlike ShutDown). Body-confirmed vs PS2 0x31e200.
void cCarSelect::End()
{
    if (m_isSubItem == 0)
        RemoveArrowOverlays();
    cMenuItem::End();
    if (m_cameraSlot != -1) {
        gTheGameManager.m_secondaryMgr->ReturnCamera3D(m_camera, m_cameraSlot);
        m_cameraSlot = -1;
    }
    RemoveLights();
    m_display->DestroyCar();
}

// cCarSelect::RemoveLights()  (OG 0x0042bea0, 0x5d bytes; PS2 0x0031e700) — return the borrowed ambient
// light (@+0x1a0, slot @+0x1a4) and the 2 directional lights (out ptrs @+0x1a8/+0x1ac, slot ids @+0x1b0/
// +0x1b4) to the secondary manager, marking each slot -1. The loop walks a single ptr `p` from the slot
// array @+0x1b0, reading its out-ptr at p[-2] (@+0x1a8); down-counter i=2 (matches OG `dec edi; jnz`).
void cCarSelect::RemoveLights()
{
    if (m_ambientSlot != -1) {
        gTheGameManager.m_secondaryMgr->ReturnAmbientLight(m_ambientLight, m_ambientSlot);
        m_ambientSlot = -1;
    }
    for (int i = 0; i < 2; i++) {
        if (m_dirLightSlots[i] != -1) {
            gTheGameManager.m_secondaryMgr->ReturnDirectionalLight(m_dirLights[i], m_dirLightSlots[i]);
            m_dirLightSlots[i] = -1;
        }
    }
}
