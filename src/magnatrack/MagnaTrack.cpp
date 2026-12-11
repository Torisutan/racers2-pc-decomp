// MagnaTrack.cpp — cMagnaTrack. PS2 twin MagnaTrack.cpp / cMagnaTrack. Backend base.

#include "MagnaTrack.h"
#include "LegoRacer.h"   // cLegoRacer -- m_flags (+0xd8) / m_surfaceFX.m_surfaceId (+0xf4)

// The per-frame time delta (runtime-written, UNINIT at load), one dword after
// cAtomPhysics::PhysicsDeltaTime @0x005790d0 and very likely another of that class's statics. Address-
// anchored rather than named; declared FLOAT here and in src/firework/FireWorks.cpp so the two references
// are ONE symbol.  [name unidentified]
extern float DAT_005790d4;
// The magna-track strength scale (runtime-written). The PS2 twin has no equivalent factor -- it computes
// the strength as timer*2 flat -- so this multiply is PC-only.  [name unidentified]
extern float DAT_0056ecc8;
// The pooled 1.0f the timer is reset from. The OG LOADS it (`mov eax,[0x00531b04]`) rather than storing an
// immediate, so it must be referenced as a global -- writing `m_timer = 1.0f` emits a 6-byte immediate store
// and loses an instruction. NOTE this is a DIFFERENT 1.0f from the pooled g_one52f2d0 @0x0052f2d0 that the
// clamp compares against; the image holds several.
extern float DAT_00531b04;

// cMagnaTrack::cMagnaTrack()  (OG 0x0044cb80, 0xd; PS2 __11cMagnaTrackFv @0x352770) -- zero the state.
//
// Zeroes m_timer/m_strength/m_target and NOTHING else -- m_up at +0xc is left uninitialised, which is why
// Reset() has to seed it. The OG zeroes via a shared register (`xor ecx,ecx` then three register stores),
// not three 6-byte immediate stores, so the three assignments must be written together as plain zeros.
cMagnaTrack::cMagnaTrack()
{
    m_timer = 0.0f;
    m_strength = 0.0f;
    m_target = 0;
}

// cMagnaTrack::Reset()  (OG 0x0044cb90, 0x43; PS2 Reset__11cMagnaTrackFv @0x352790) -- disarm and re-seed.
//
// Clears the timer and strength, then points m_up back at (0,1,0). The OG builds that Vector as a
// TEMPORARY on the stack (three immediates written to [esp],[esp+4],[esp+8], then read back through
// registers into the member) rather than storing the three constants straight to this+0xc -- that stack
// round-trip is the signature of assigning a constructed temporary, so it must be spelled as one.
void cMagnaTrack::Reset()
{
    m_timer = 0.0f;
    m_strength = 0.0f;
    m_up = Vector(0.0f, 1.0f, 0.0f);
}

// cMagnaTrack::Update()  (OG 0x0044cbe0, 0x7f; PS2 Update__11cMagnaTrackFv @0x3527b0) -- tick the effect.
//
// Whenever the tracked object reports state 100 the effect is (re-)armed: the object's 0x4 flag goes on and
// the timer is reset to a full 1.0. While the timer is running it bleeds down by the frame delta; on
// reaching zero it is clamped to zero and the object's 0x4 flag is cleared. The exposed strength is twice
// the remaining timer (scaled), clamped to 1.0 -- so it holds at full for the first half of the decay and
// then falls off linearly.
void cMagnaTrack::Update()
{
    cLegoRacer *t = m_target;
    if (t->m_surfaceFX.m_surfaceId == 100) {
        t->m_flags = t->m_flags | 4;
        m_timer = DAT_00531b04;
    }
    if (m_timer != 0.0f) {
        m_timer = m_timer - DAT_005790d4;
        if (m_timer < 0.0f) {
            m_timer = 0.0f;
            if (m_target != 0)
                m_target->m_flags = m_target->m_flags & ~4;
        }
        // `t + t`, not `t * 2.0f`: the OG loads the timer FIRST (`fld [ecx]`) and doubles it on the
        // x87 stack. Writing the multiply makes MSVC load the constant 2.0f first instead.
        m_strength = (m_timer + m_timer) * DAT_0056ecc8;
        if (m_strength > 1.0f)
            m_strength = 1.0f;
    }
}
