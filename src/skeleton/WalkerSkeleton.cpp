// Walker Skeleton.cpp - cWalkerSkeleton. PS2 twin Walker Skeleton.cpp / cWalkerSkeleton. Backend base.

#include "WalkerSkeleton.h"
#include "AnimMaster.h"   // cAnimMaster::m_elems (ProcessFootsteps)

struct sSkelBase { void Ctor(sInitSkeleton *init); };   // 0x004c1ee0 shared base ctor (thiscall)
extern int cWalkerSkeleton_vt;   // 0x00531e78 primary vtable
extern int cWalkerSkeleton_vt2;  // 0x00531e28 secondary vtable (@+0x58)

// cWalkerSkeleton::cWalkerSkeleton(sInitSkeleton&)  (OG 0x00452460, 0x4a; PS2 __ct__15cWalkerSkeletonFR13sInitSkeleton)
// -- base-construct, seed +0x2e8=1 and zero five state fields, then install the two (MI) vtables.
// t1169: the six seed stores moved OUT of the body and into the MEMBER-INITIALIZER slot (the slot
// helper lives in include/WalkerSkeleton.h). The comment that used to sit here said the byte-match
// "had to be given up" because MSVC installs both vptrs right after the base-ctor call -- true of
// the ctor BODY, and the whole of the ctor vptr-ordering floor rested on that one shape having been
// tested. t1168 measured the member-init slot and found it lands BEFORE the vptr stores, which is
// exactly where retail put these six.
cWalkerSkeleton::cWalkerSkeleton(sInitSkeleton &init)
    : cSkeleton(init), m_seed2e8(this)
{
}

// cWalkerSkeleton::GetObjectSize()  (OG 0x004524b0; PS2 cWalkerSkeleton::GetObjectSize) -- the object size.
int cWalkerSkeleton::GetObjectSize()
{
    return 0x39c;
}

extern float g_30_53156c;   // 0x0053156c (= 30.0f; the reference animation rate)

// [inferred] the walker's own footstep-sound leg, an MI secondary base embedded at +0x58 (its vptr
// lives there): slot 5 (vtable +0x14) plays the step.
struct cWalkerStepSound {
    virtual void v0() {}
    virtual void v1() {}
    virtual void v2() {}
    virtual void v3() {}
    virtual void v4() {}
    virtual void PlayStep();   // slot 5 (vtable +0x14)
};

// [inferred] the per-surface footstep emitters in the +0x30c array: slot 13 (vtable +0x34) fires one.
struct cWalkerStepEmitter {
    virtual void v00() {}
    virtual void v01() {}
    virtual void v02() {}
    virtual void v03() {}
    virtual void v04() {}
    virtual void v05() {}
    virtual void v06() {}
    virtual void v07() {}
    virtual void v08() {}
    virtual void v09() {}
    virtual void v10() {}
    virtual void v11() {}
    virtual void v12() {}
    virtual void Emit();       // slot 13 (vtable +0x34)
};

// cWalkerSkeleton::ProcessFootsteps(int)  (OG 0x00453210, 0x102; PS2
// ProcessFootsteps__15cWalkerSkeletonFi 0x34bbd0) -- body-confirmed.
// Advance the footstep cycle for one leg. The animation is sampled at a reference 30 fps: scale the
// leg's current time (+0x14 of the anim entry) by 30/rate. Clear the "cycle finished" latch (+0x334)
// once time wraps below the recorded end (+0x330). When the scaled time reaches the current step's
// trigger (the 0xc-stride table based at +0x33c) and the latch is clear, play the step sound, advance
// the step index (+0x32c), wrap it at the step count (+0x338) -- setting the latch and recording the
// end time -- and, when footstep effects are enabled (+0x2fc), fire the emitter this step names
// (the surface index at step+8, skipped when negative).
void cWalkerSkeleton::ProcessFootsteps(int leg)
{
    if (m_footsteps.enabled == 0)
        return;
    {
        // The anim player's +0x04 (clip) / +0x14 (time) are not modelled on cAnimElem yet -> still raw.
        char *entry = (char *)m_animMaster->m_elems[leg];
        int   anim  = *(int *)(entry + 4);
        float rate  = g_30_53156c;
        if (anim != 0)
            rate = *(float *)(anim + 0x138);
        float now = (g_30_53156c / rate) * *(float *)(entry + 0x14);
        if (m_stepLatch != 0 && now < m_stepEndTime)
            m_stepLatch = 0;
        sWalkerStep *step = &m_steps[m_stepIndex];
        if (now >= step->trigger && m_stepLatch == 0) {
            ((cWalkerStepSound *)(cMobilePhysics *)this)->PlayStep();
            int next = m_stepIndex + 1;
            m_stepIndex = next;
            if (m_stepCount <= next) {
                m_stepIndex = 0;
                m_stepLatch = 1;
                m_stepEndTime = now;
            }
            if (m_footstepFx != 0) {
                int surface = step->surface;
                if (surface >= 0)
                    ((cWalkerStepEmitter *)m_footsteps.sounds[surface])->Emit();
            }
        }
    }
}


// cWalkerSkeleton::SetForwardDirFromQuat(const Quaternion&)  (OG 0x00452a40, 0x39; PS2 0x0034b4a0)
// -- turn the quaternion into a rotation matrix and keep its THIRD COLUMN as the forward direction.
//
// The 36-byte stack block is a Matrix: the OG does `lea ecx,[esp+8]` on a `sub esp,36` frame and calls
// 0x004a4d30, which include/Maths.h already attests as Matrix::operator=(const Quaternion&). Matrix is
// a row-major 3x3 (float m[9]), so the three reads at matrix +8, +20 and +32 are m[2], m[5] and m[8] --
// the third COLUMN, which is the forward axis. Nothing here was invented: the callee, the type and the
// element layout are all already in the tree.
#include "Maths.h"   // Matrix (row-major 3x3) + Matrix::operator=(const Quaternion&) @0x004a4d30

void cWalkerSkeleton::SetForwardDirFromQuat(const Quaternion &q)
{
    Matrix m;
    m = q;
    // PARKED AT 62.5%, CF 100%, 16 v 16 insns, LOGIC 6 -- and the SIX are exactly the three float
    // copies: the OG moves them through the FPU (fld [esp+12] / fstp [esi+696]) where ours bit-copies
    // them with integer movs. THREE DESTINATION SPELLINGS MEASURED, ALL IDENTICAL at 62.5%: a raw
    // *(float *)(this + 0x2b8), this Vector form, and a float[] form. So the destination TYPE is not the
    // lever. A five-backend sweep is ALSO uniform at 62.5% -- which by the standing rule means the SOURCE
    // SHAPE is still wrong rather than that a floor has been reached.
    // SAME MICRO-PATTERN AS THE PARKED cCarAIObject::DoCheckpointInteraction 0x00458160: extract a
    // matrix COLUMN (m[2], m[5], m[8]) into three floats, OG fld/fstp versus our mov. Solving it once
    // would move BOTH functions.
    Vector *fwd = &m_forwardDir;
    float fx = m.m[2];
    fwd->x = fx;
    float fy = m.m[5];
    fwd->y = fy;
    float fz = m.m[8];
    fwd->z = fz;
}
