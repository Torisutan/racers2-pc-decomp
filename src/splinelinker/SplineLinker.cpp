// SplineLinker.cpp -- PS2 oracle: SplineLinker.cpp (cSplineLinker + cRegisterSplineLinker).
// Backend: base. PC cluster 0x004d6b00-0x004d73f0; the ledger already homes this compiland's other
// members here (cSplineLinker ctor 0x004d6b00, InitialiseObject 0x004d6c00, UpdateObject 0x004d6e30,
// FollowSpline 0x004d6e60, StartMotion 0x004d7270, StopMotion 0x004d7300). Only SetVelocity is
// reconstructed so far.
//
// The class itself lives in include/SplineLinker.h (the canonical definition, shared with
// src/events/ScriptedEventList.cpp, whose StartSplineLinker calls SetVelocity through a
// cSplineLinker pointer read out of its own object at +0xa1c.
#include "SplineLinker.h"
#include "MathsConstants.h"

// cSplineLinker::SetVelocity(float)  (OG 0x004d7260, 0xd bytes; PS2 0x2c72e0 size 0x8) -- one-line
// setter, `ret 4` matching the single float argument LR2.MAP gives. The retail body is a raw DWORD
// copy (`mov eax,[esp+4] / mov [ecx+94h],eax / ret 4`) rather than an fld/fstp pair, and a plain
// float-to-float member assignment is what produces it: measured with --dump-ours on both spellings,
// the natural `velocity = v;` and a bit-copy `*(int *)&velocity = *(int *)&v;` come out byte-identical,
// so the natural one is kept.
void cSplineLinker::SetVelocity(float v)
{
    velocity = v;
}

// cSplineLinker::cSplineLinker(sInitSplineLinker*)  (OG 0x004d6b00, 0xf1; PS2 0x2c6a70) -- cObject type 9,
// no spline or mobile yet, the descriptor's velocity and five tuning fields copied in; then the flag word
// is built from the descriptor: 4 when it asks to start, plus 2 / 8 for non-zero +0xa0 / +0xa4, plus 0x10.
cSplineLinker::cSplineLinker(sInitSplineLinker *init)
    : cObject(eObjType(9), init, 0), m_spline(0), m_mobile(0), velocity(init->velocity),
      m_fa0(init->fa0), m_fa4(init->fa4), m_fa8(init->fa8), m_fac(init->fac), m_fb0(init->fb0)
{
    m_state = 0;
    m_flags = 0;
    if (init->startFlag)
        m_flags = 4;
    if (m_fa0 != 0.0f)
        m_flags |= 2;
    if (m_fa4 != 0.0f)
        m_flags |= 8;
    if (init->flag10)
        m_flags |= 0x10;
}

cRegisterSplineLinker gRegisterSplineLinker;   // 0x0067bb20

// cRegisterSplineLinker::MakeGameObj(int, void*)  (OG 0x004d7360, 0x25; PS2 0x002c7430) -- build a
// cSplineLinker from the spawn descriptor.
void *cRegisterSplineLinker::MakeGameObj(int version, void *initData)
{
    return new cSplineLinker((sInitSplineLinker *)initData);
}
