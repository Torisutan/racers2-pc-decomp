// Bonusgame AI.cpp — cBonusAIObject (the bonus-game AI chaser object). PS2 __vt__14cBonusAIObject;
// PC primary vtable 0x00531fd4. Backend base.
//
// ⛔⛔ t1233: FIVE BODIES LEFT THIS FILE. The ctor 0x0041c310, the destructor 0x0041c420 and its
// auto-emitted ??_G 0x0041c400, InitialiseObject 0x0041c430, ShutDownObject 0x0041c4d0 and the
// ICF-folded GetObjectSize 0x0041c3f0 were reconstructed here as cBonusAIObject methods. **They are
// cMenuManager's**, and they now live in src/menu/MenuCtor.cpp, which carries the evidence: this
// class's vtable (0x00531fd4) points at none of them, an eight-long order-preserving run matches
// LR2.MAP's Menu.cpp .text order, and the field layout is the menu manager's. See
// include/BonusAIObject.h for the corrected slot table.
//
// What remains here is this class's own: its cluster is 0x00454c90..0x00455900, at the head of
// Bonusgame AI.cpp's .obj.

#include "BonusAIObject.h"
#include "GameData.h"       // gpRaceData @0x0053e3c0 -- racer array at +0x28
#include "PoolConstants.h"  // g_zero52f2f0
#include "Maths.h"          // Vector

// Shared with src/minifigs/Minifigs.cpp: the global that suppresses AI/effect updates. Same name AND
// same type in both TUs == one symbol, so the extern is repeated rather than promoted (no attested
// owning header yet -- TODO).
// MEANING SETTLED 2026-08-13: **"a scripted event list is active"**. Its only two writers are
// cEventList::Activate 0x0047fa00 (sets 1) and cEventList::DeActivate 0x0047fb70 (writes edi back) --
// a mirror-image enter/leave pair in Scripted Event List.cpp. See the fuller note in
// src/minifigs/Minifigs.cpp. NOT asserted that DeActivate writes zero: edi's value was never read.
#include "EventList.h"   // cEventList::m_bAnyScriptActive (LR2.MAP static; address on the declaration)

// [inferred] the pose source both the chased target and this object's own body expose: slot 5
// (vtable +0x14) returns the world position, slot 6 (+0x18) the orientation matrix.
struct cBonusPoseSource {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual float *GetPosition();   // slot 5 (vtable +0x14)
    virtual int   *GetMatrix();     // slot 6 (vtable +0x18)
};

// cAIObject -- the AI base cBonusAIObject actually derives from. Its definition was LOCAL here until
// 2026-08-01; promoted to AISystem.h when cCarAIObject::UpdateDesiredPathOffset needed the same
// class and the dup ratchet flagged the collision. Same declaration, one home.
#include "AISystem.h"   // cAIObject::FindQuadrant 0x004b73d0

// cBonusAIObject::ChaseStuff()  (OG 0x004557a0, 0x159; PS2 ChaseStuff__14cBonusAIObjectFv 0x2d30d0) --
// body-confirmed. While updates are enabled (0x00572f94 == 0) and the retarget timer (+0x2b0) has run
// out, latch the player's chase target (racer[0]->+0x1e8->+0x54) into +0x284, then compare the squared
// distance between that target and this object's own body against the leash radius (+0x70). If it is
// inside, take the body's orientation matrix, build the direction to the target, and ask
// cAIObject::FindQuadrant which quadrant it falls in against world-up; quadrant 0 (dead ahead) arms the
// chase -- cooldown +0x258 = 20.0f and state +0x260 = 3.
void cBonusAIObject::ChaseStuff()
{
    char *t = (char *)this;
    if (cEventList::m_bAnyScriptActive == 0 && *(float *)(t + 0x2b0) <= g_zero52f2f0) {
        cBonusPoseSource *target =
            *(cBonusPoseSource **)(*(int *)((int)gpRaceData->m_racers[0] + 0x1e8) + 0x54);
        *(cBonusPoseSource **)(t + 0x284) = target;
        float *tp = target->GetPosition();
        float *sp = ((cBonusPoseSource *)(*(int *)(t + 0x58) + 0x58))->GetPosition();
        Vector v;
        v.x = sp[0];
        v.y = sp[1];
        v.z = sp[2];
        if ((v.x - tp[0]) * (v.x - tp[0]) + (v.y - tp[1]) * (v.y - tp[1])
          + (v.z - tp[2]) * (v.z - tp[2]) <= *(float *)(t + 0x70)) {
            int *m = ((cBonusPoseSource *)(*(int *)(t + 0x58) + 0x58))->GetMatrix();
            Vector axes;
            *(int *)&axes.x = m[2];
            *(int *)&axes.y = m[5];
            *(int *)&axes.z = m[8];
            float *q = (*(cBonusPoseSource **)(t + 0x284))->GetPosition();
            Vector to;
            to.x = q[0];
            to.y = q[1];
            to.z = q[2];
            float *o = ((cBonusPoseSource *)(*(int *)(t + 0x58) + 0x58))->GetPosition();
            to.x = to.x - o[0];
            v.x = 0.0f;
            v.y = 1.0f;
            v.z = 0.0f;
            to.y = to.y - o[1];
            to.z = to.z - o[2];
            if (((cAIObject *)this)->FindQuadrant(axes, to, v) == 0) {
                *(int *)(t + 600) = 0x41a00000;
                *(int *)(t + 0x260) = 3;
            }
        }
    }
}
