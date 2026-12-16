// Walker Skeleton.cpp - cWalkerSkeleton. PS2 twin Walker Skeleton.cpp / cWalkerSkeleton. Backend base.

#include "WalkerSkeleton.h"
#include "AnimMaster.h"   // cAnimMaster::m_elems (ProcessFootsteps)
#include "MathsConstants.h"
#include "MiniFigConstants.h"
#include "RaceStartConstants.h"

struct sSkelBase { void Ctor(sInitSkeleton *init); };   // 0x004c1ee0 shared base ctor (thiscall)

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


#include "FloatToInt.h"   // FloatToInt (attested header inline)
#include "SoundEffect.h"   // cSoundEffect::StartSound (slot 13) on the footstep sounds
#include "PoolConstants.h"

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
        cAnimPlayer *player = m_animMaster->m_elems[leg];
        float time = player->m_frame.time;
        sAnimSlot   *anim   = player->m_entry;
        float rate;
        if (anim != 0)
            rate = anim->frameRate;
        else
            rate = g_30_53156c;
        float now = (g_30_53156c / rate) * time;
        if (m_footsteps.m_stepLatch != 0 && now < m_footsteps.m_stepEndTime)
            m_footsteps.m_stepLatch = 0;
        sWalkerStep *step = &m_footsteps.m_steps[m_footsteps.m_stepIndex];
        int frame = FloatToInt(now);   // dead in retail too (PC 0x00453210 fistp's it, never reads it); PS2 drops it
        if (now >= step->trigger && m_footsteps.m_stepLatch == 0) {
            GetPosition();      // result unused -- PS2 0x34bbd0 makes the same call (secondary base slot 5)
            m_footsteps.m_stepIndex = m_footsteps.m_stepIndex + 1;
            if (m_footsteps.m_stepIndex >= m_footsteps.m_stepCount) {
                m_footsteps.m_stepIndex = 0;
                m_footsteps.m_stepLatch = 1;
                m_footsteps.m_stepEndTime = now;
            }
            if (m_footstepFx != 0) {
                int surface = step->surface;
                if (surface >= 0)
                    m_footsteps.sounds[surface]->StartSound();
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

// cWalkerSkeleton::InitialiseWalkingValues(cLegoRacer*, int)  (OG 0x004524c0, 0xe1 bytes, ret 8;
// PS2 0x0034afd0) -- the walking state is reset to its rest values: the first-contact flag/vector stores
// (+0x2a8, +0x2ac..+0x2b4 = (0,1,0), +0x2b8 forward = 0, +0x2c4 = (0,1,0) copied into +0x2d0, +0x2dc
// last contact = 0), the footstep counters (+0x2f0, +0x2f4 = 1.0f, +0x2f8, +0x2fc = 0), the racer
// (+0x2a4) and the flag argument (+0x2ec).
void cWalkerSkeleton::InitialiseWalkingValues(struct cLegoRacer *racer, int flag)
{
    _unk2a8 = 0;
    m_surfaceNormal.x = 0.0f;
    m_surfaceNormal.y = 1.0f;
    m_surfaceNormal.z = 0.0f;
    m_forwardDir.x = 0.0f;
    m_forwardDir.y = 0.0f;
    m_forwardDir.z = 0.0f;
    m_unk2c4.x = 0.0f;
    m_unk2c4.y = 1.0f;
    m_unk2c4.z = 0.0f;
    m_unk2d0.x = m_unk2c4.x;
    m_unk2d0.y = m_unk2c4.y;
    m_unk2d0.z = m_unk2c4.z;
    m_lastContact.x = 0.0f;
    m_lastContact.y = 0.0f;
    m_lastContact.z = 0.0f;
    _unk2f0 = 0;
    _unk2f4 = 1.0f;
    _unk2f8 = 0;
    m_footstepFx = 0;
    m_msgTarget = racer;
    m_flag2ec = flag;
}
