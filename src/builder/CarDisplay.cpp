// Car Display.cpp -- the cCarDisplay translation unit (PC reconstruction).
// PS2 oracle compiland: Car Display.cpp. Split out of BuilderCommon.cpp at t249: that file held 46
// rows of *Builder Common.cpp* (ending at 0x00463af0) and these 2 of *Car Display.cpp*
// (0x0046a4a0, 0x0046a880) -- a clean tail in ADDRESS space, though the bodies sat mid-file.
// A third row of this compiland, cCarDisplay::Initialise 0x0046a2e0, is IDENTIFIED with no source
// yet; it belongs HERE when implemented, not in BuilderCommon.cpp.
// cCarDisplay comes from the shared include/BuilderCommon.h; cCarDisplayChildV is the TU-LOCAL
// placeholder-virtual view and moved with its only user. Backend base /O2.

#include "BuilderCommon.h"
#include "LegoBricks.h"    // cGeneralStatic (m_wheels) + cLegoBrickObject::Deactivate (0x00403d50)
#include "MemorySystem.h"  // cMemorySystem::GetMemorySys()->FreeMemory (ShutDown stage 3)

// Per-TU placeholder-virtual view of the display's child objects: only slot 0 (the MSVC scalar
// deleting destructor) and slot 7 (ShutDownObject) are reached, so the intervening slots are
// unnamed placeholders rather than an invented interface.
struct cCarDisplayChildV {
    virtual void ScalarDtor(int flag);   // slot 0  (+0x00)
    virtual void v1(); virtual void v2(); virtual void v3();
    virtual void v4(); virtual void v5(); virtual void v6();
    virtual void ShutDownObject();       // slot 7  (+0x1c)
};

extern "C" void DestroyALegoBrick(void *brick);   // 0x004042a0 (cLegoBrickUtils::DestroyALegoBrick)

// cCarDisplay::ShutDown()  (OG 0x0046a4a0, 0x5e bytes) -- tear the display down in three stages.
//
// (1) The 36 child objects at +0x10..+0x9c are walked BACKWARDS as a 9x4 nest, not a flat 36 -- the OG
// really does keep two counters (EBP=9 outer, EDI=4 inner) with the pointer decrementing by 4 through
// both. Each child is ShutDownObject()'d (slot 7) and then, if still non-null, deleted via slot 0 with
// the deleting flag set.
// (2) The 36 brick pointers in the block at +0x00 are freed backwards BY BYTE OFFSET (0x8c down to 0,
// `jns` on the sign), and the block base is RE-READ each iteration because DestroyALegoBrick is a call.
// (3) The block itself goes back to the memory system.
void cCarDisplay::ShutDown()
{
    for (int i = 8; i >= 0; i--)
        for (int j = 3; j >= 0; j--) {
            m_wheels[i][j]->ShutDownObject();          // ShutDownObject (slot 7)
            if (m_wheels[i][j] != 0)
                delete m_wheels[i][j];
        }

    for (int k = 35; k >= 0; k--)
        DestroyALegoBrick(m_bricks[k]);
    cMemorySystem *mem = cMemorySystem::GetMemorySys();
    mem->FreeMemory(m_bricks);
}


// cCarDisplay::DestroyCar()  (OG 0x0046a880, 0x5d bytes; PS2 DestroyCar__11cCarDisplayFv 0x00321e00) --
// hide all 36 child display objects (+0x10..+0x9c) by setting their "inactive" flag bit, then deactivate
// every brick currently in the display block (backwards, count at +0x8) and zero the two counters at
// +0x8/+0xc. Called by cCarDisplay::SetNewCar 0x0046a8e0 before a rebuild.
//
// SIZE 0x5d RE-DERIVED AND CONFIRMED: `ret` at 0x0046a8dc, three `90` bytes, next function
// cCarDisplay::SetNewCar at the 16-byte-aligned 0x0046a8e0.
//
// *** THIS ROW WAS TRIAGED OUT ON 2026-08-07 AS A "KNOWN-UNSTEERABLE IDIOM" AND THAT WAS WRONG. ***
// The triage cited the precedent in src/minifigs/Minifigs.cpp (cLegoMiniFig::ChangeMiniFigMode), which
// documents `if ((f & 8) != 8) f |= 8;` collapsing to a plain or+store. But look at what that precedent
// actually wrote: `if ((*flags & 8) != 8) *flags |= 8;` -- and NOTHING ELSE. It omitted the second half of
// the construct. The OG emits `or al,8; test al,8; mov [ecx],eax; jnz; or eax,0x2000000; mov [ecx],eax`,
// i.e. the flag is written and then IMMEDIATELY RE-TESTED, with a second flag set on the branch that can
// never be taken. Writing that re-test literally -- the rule established at ticks 13l/13n/13t -- reproduces
// the whole sequence exactly. The idiom is steerable; the earlier source form was simply incomplete.
//
// THE INNER TEST KEEPS ITS REDUNDANT MASK: `(*f & 8) != 8` emits `mov ebx,eax; and ebx,8; cmp bl,8`, and
// the set `(*f & 0xfffffff7) | 8` folds to a bare `or al,8` because the mask is the exact complement.
//
// THE NEST IS REAL: two counters (9 outer, 4 inner) over ONE continuously-walking pointer -- the OG never
// re-bases it, so the 36 children are visited flat even though the loop is written 9x4. Same shape as
// cCarDisplay::ShutDown above, which walks the identical array backwards.
void cCarDisplay::DestroyCar()
{
    for (int i = 0; i < 9; i++)
        for (int j = 0; j < 4; j++) {
            unsigned int &ctl = m_wheels[i][j]->m_objControl;   // the cObjectControl word (bitfields: journal objcontrol-bitfields)
            if ((ctl & 8) != 8) {
                ctl = (ctl & 0xfffffff7) | 8;
                if ((ctl & 8) == 0)
                    ctl = ctl | 0x2000000;
            }
        }

    for (int k = m_numBricks - 1; k >= 0; k--)
        m_bricks[k]->Deactivate();
    m_numBricks = 0;
    m_car = 0;
}