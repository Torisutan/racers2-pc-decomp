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
