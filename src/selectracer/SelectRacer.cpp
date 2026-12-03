// Select Racer.cpp — cMiniFigSelect (front-end character-select menu item). PS2 twin Select Racer.cpp /
// cMiniFigSelect. Backend base (TBD sweep). See include/SelectRacer.h for the anchor + layout.

#include "SelectRacer.h"
#include "Secondaries.h"   // cSecondaryManager spine (the Return*/light-return teardown callees)

// The cSecondaryManager singleton pointer this TU borrows lights/camera/minifig from. Loaded as
// `mov ecx,[0x554470]` in ShutDown/RemoveLights. (A distinct global slot from g_menuManager@0x5544a8;
// the Return* callees confirm it is a cSecondaryManager. TODO reconcile the two slots.)
extern cSecondaryManager *g_secondaryManager;   // 0x00554470

// cMiniFigSelect::AddMiniFig(const sCharacterInfo&)  (OG 0x0042c670, 0x39 bytes; PS2 0x0031edb0) — append
// the character-info record to the selection array (element = this + count*0x10 + 0x4c), copying the four
// dwords, then bump the count @+0xec. PC computes the slot from the current count, copies, then re-reads
// +0xec for the increment (two `mov eax,[ecx+0xec]`).
void cMiniFigSelect::AddMiniFig(const sCharacterInfo &info)
{
    m_miniFigs[m_numMiniFigs] = info;
    m_numMiniFigs += 1;
}

// cMiniFigSelect::GetMiniFigInfo(sCharacterInfo&)  (OG 0x0042ca10, 0x32 bytes; PS2 0x0031f230) — copy the
// current selection's character record (element = this + curr*0x10 + 0x4c) out to `out` (4 dwords), and
// return the current index @+0xf0. Body-confirmed vs PS2 0x31f230.
int cMiniFigSelect::GetMiniFigInfo(sCharacterInfo &out)
{
    out = m_miniFigs[m_curr];
    return m_curr;
}

// The live minifig (@+0xfc) as PickMiniFigParts drives it: 5 non-virtual __thiscall part-setters, called by
// direct reloc. Named per the PS2 map's PickMiniFigParts (head->PickHead, face->PickFace, ...). The PC
// head/face setters are 0x0044f570 (PickHead) / 0x0044f690 (PickFace), matching this call order.
#include "Minifigs.h"   // cLegoMiniFig spine -- the real part-setters. The head/face naming conflict is
                        // RESOLVED there (0x0044f570 == PickHead, 0x0044f690 == PickFace); this TU no
                        // longer keeps a private, swapped view.

// cMiniFigSelect::PickMiniFigParts(int)  (OG 0x0042c810, 0x66 bytes; PS2 0x0031efe0) — apply the character
// record sCharacterInfo[index] (@this + index*0x10 + 0x4c) to the live cLegoMiniFig (@+0xfc): set its head,
// face, expression(0), torso, legs. PS2 inlines this into SetCurrMiniFig.
// REIMPLEMENTED codegen FLOOR: 58.1% skeleton / 90.9% CF (INVARIANT all 5 backends), behaviorally exact. The
// OG spreads the 4 field loads across THREE recomputed bases (EAX=index*0x10 for head@+0x4c; EBX=(index+5)*0x10
// for face@+0x50; EDI=this+index*0x10 for torso@+0x54 / legs@+0x58) using 3 callee-saved regs; a single-record
// base (this+index*0x10+0x4c) compiles to shorter/different code (29 vs 33 insns) and separate per-field
// expressions are worse (51.4%). The OG's `(index+5)*0x10` face-address strength-reduction is not source-
// steerable. No golden.
void cMiniFigSelect::PickMiniFigParts(int index)
{
    sCharacterInfo *rec = &m_miniFigs[index];
    cLegoMiniFig *mf = m_miniFig;
    mf->PickHead(rec->head);
    mf->PickFace(rec->face);
    mf->PickExpression(0);
    mf->PickTorso(rec->torso, 0);
    mf->PickLegs(rec->legs);
}

// cMiniFigSelect::ShutDown()  (OG 0x0042c4b0, 0x5c bytes; PS2 0x0031eb40) — hand the borrowed 3D camera
// (@+0xf4, slot @+0xf8) and minifig (@+0xfc, slot @+0x100) back to the secondary manager, marking each
// slot free (-1), then release the lights.
void cMiniFigSelect::ShutDown()
{
    if (m_cameraSlot != -1) {
        g_secondaryManager->ReturnCamera3D(m_camera, m_cameraSlot);
        m_cameraSlot = -1;
    }
    if (m_miniFigSlot != -1) {
        g_secondaryManager->ReturnMiniFig(m_miniFig, m_miniFigSlot);
        m_miniFigSlot = -1;
    }
    RemoveLights();
}

// cMiniFigSelect::End()  (OG 0x0042c7a0, 0x6f bytes, ends 0x0042c80e then one `90`; PS2 0x0031ef50, 0x90)
// — the menu-item teardown: drop the arrow overlays when this is not a sub-item (+0x48 == 0), run the
// cMenuItem base End, then perform exactly the camera(+0xf4/+0xf8) and minifig(+0xfc/+0x100) release that
// ShutDown does, and finish with RemoveLights. It is the sibling of cCarSelect::End (0x0042bd80).
//
// The FIRST call needs no `mov ecx,esi`: ecx still holds the entry `this` at that point, so VC6 reuses it.
// The base End that follows clobbers ecx, which is why only that one reloads. The two Return* blocks differ
// in scheduling in the OG (the first loads the singleton BEFORE the lea, the second after) -- that is MSVC
// scheduling one identical source shape two ways, not two different sources.
void cMiniFigSelect::End()
{
    if (m_isSubItem == 0)
        RemoveArrowOverlays();
    cMenuItem::End();
    if (m_cameraSlot != -1) {
        g_secondaryManager->ReturnCamera3D(m_camera, m_cameraSlot);
        m_cameraSlot = -1;
    }
    if (m_miniFigSlot != -1) {
        g_secondaryManager->ReturnMiniFig(m_miniFig, m_miniFigSlot);
        m_miniFigSlot = -1;
    }
    RemoveLights();
}

// cMiniFigSelect::RemoveLights()  (OG 0x0042cc40, 0x5c bytes; PS2 in the ShutDown/End cluster) — return the
// borrowed ambient light (@+0x104, slot @+0x108) and the 2 directional lights (out array @+0x10c, slot array
// @+0x114) to the secondary manager, marking each slot free. The loop walks the slot pointer (base +0x114,
// stride 4) and reaches each out ptr at slot-8.
// BYTE-DONE 03.12.2026 as a plain indexed loop over m_dirLights/m_dirLightSlots. The older note here
// recorded a 72.7% "reg-alloc floor" for a slot-pointer walker spelling (`slot - 2` to reach the light);
// with real members the natural loop compiles to the OG's exact sequence, so that floor was the raw
// spelling's, not the compiler's.
void cMiniFigSelect::RemoveLights()
{
    if (m_ambientSlot != -1) {
        g_secondaryManager->ReturnAmbientLight(m_ambientLight, m_ambientSlot);
        m_ambientSlot = -1;
    }
    for (int i = 0; i < 2; i++) {
        if (m_dirLightSlots[i] != -1) {
            g_secondaryManager->ReturnDirectionalLight(m_dirLights[i], m_dirLightSlots[i]);
            m_dirLightSlots[i] = -1;
        }
    }
}

// cMiniFigSelect::SetCurrMiniFig(int)  (OG 0x0042c6b0, 0x13 bytes; PS2 0x0031edf0) — set the current
// selection index @+0xf0, then apply that record's minifig parts. PS2 inlines PickMiniFigParts into
// SetCurrMiniFig; PC keeps it out-of-line (0x42c810 = cMiniFigSelect::PickMiniFigParts, PS2 0x31efe0).
void cMiniFigSelect::SetCurrMiniFig(int index)
{
    m_curr = index;
    PickMiniFigParts(index);
}

// cMiniFigSelect::cMiniFigSelect()  (OG 0x0042c410, 0xa0 bytes; PS2 0x0031ea70) — base cMenuItem(-1), then
// zero the 10-entry sCharacterInfo array @+0x4c (stride 0x10) and the selector's own fields: count@+0xec,
// curr@+0xf0, camera@+0xf4, +0xf8=-1, live minifig@+0xfc, +0x100=-1, ambient light@+0x104, +0x108=-1, and
// +0x11c..+0x128; store this class's vtable (@0x530670) over the base's; finally clear the two paired
// 2-entry directional-light arrays (objects @+0x10c = 0, ids @+0x114 = -1). Same manual-vtable-store lever
// as cLeagueTracks::cLeagueTracks — the OG defers the vptr store until after the scalar inits, where the
// C++ automatic vptr store would land immediately after the base ctor.
cMiniFigSelect::cMiniFigSelect() : cMenuItem(-1)
{
    m_isSubItem = 0;
    sCharacterInfo *p = m_miniFigs;
    int i = 10;
    do {
        p->head = 0;
        p->face = 0;
        p->torso = 0;
        p->legs = 0;
        p = p + 1;
        i = i - 1;
    } while (i != 0);
    m_numMiniFigs = 0;
    m_curr = 0;
    m_camera = 0;
    m_cameraSlot = -1;
    m_miniFig = 0;
    m_miniFigSlot = -1;
    m_ambientLight = 0;
    m_ambientSlot = -1;
    m_f11c = 0;
    m_f120 = 0;
    m_f124 = 0;
    m_f128 = 0;
    vptr = &vt_cMiniFigSelect;   // RAW (explicit vptr store): open item vptr-cMenuItem -- needs a polymorphic cMenuItem
    int *q = m_dirLightSlots;
    int j = 2;
    do {
        q[-2] = 0;    // +0x10c m_dirLights[k] -- the OG reaches it off the slot walker
        *q = -1;      // +0x114 m_dirLightSlots[k]
        q = q + 1;
        j = j - 1;
    } while (j != 0);
}

// cMiniFigSelect::Update(int&, const sEdgeControlData&)  (OG 0x0042c6d0, 0xc8 bytes; PS2 0x0031ee00) —
// step the highlighted character by the arrow delta, skipping any slot whose 4 part indices are not all
// valid (>= 0), and stop early if the walk returns to where it started. Wrap behaviour is governed by the
// flag @+0x14: underflow goes to the last slot when wrapping (else clamps to 0), overflow goes to 0 when
// wrapping (else clamps to the last slot) — the OG compiles the overflow case BRANCHLESSLY
// (neg/sbb/not/and). Reports 3 through `out` when the selection actually moved. Body-confirmed vs PS2.
int cMiniFigSelect::Update(int &out, const sEdgeControlData &ec)
{
    out = -1;
    if (m_isSubItem != 0)
        return 0;

    int delta = UpdateArrows(ec, 1);
    if (delta == 0)
        return 0;

    int start = m_curr;
    int idx = start;
    do {
        idx = idx + delta;
        m_curr = idx;
        if (idx < 0) {
            m_curr =
                f14 ? m_numMiniFigs - 1 : 0;
        } else {
            int last = m_numMiniFigs - 1;
            if (idx > last)
                m_curr = f14 ? 0 : last;
        }
        idx = m_curr;
        const sCharacterInfo *rec = &m_miniFigs[idx];
        if (rec->head >= 0 && rec->face >= 0 && rec->torso >= 0 && rec->legs >= 0)
            break;
    } while (idx != start);

    if (m_curr != start) {
        PickMiniFigParts(m_curr);
        out = 3;
    }
    return 0;
}
