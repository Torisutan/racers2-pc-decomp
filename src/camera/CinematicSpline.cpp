// CinematicSpline.cpp — cCinematicSpline (PS2 oracle owner "CinematicSpline.cpp",
// SLES_504.43). Thin wrapper around a cSpline used by cCinematicOperator path shots.
// PC .obj sits in the tail of the 0x45cxxx-0x45dxxx Cinematic cluster (DISTINCT .obj
// from CinematicOperator.cpp — routed by address, per one-obj-one-src).
//
// Struct: spline (cSpline*) @+0x0; the spline caches its total arc length @+0x68.

#include "CinematicSpline.h"   // canonical layout (this TU is its LR2.MAP owner)
#include "Spline.h"            // cSpline : cObject (m_length @+0x68), shared since 03.12.2026

// cSpline is the shared include/Spline.h type (03.12.2026; GetLength reads its m_length). The length
// recompute SetSpline calls is not named by the oracle, so it stays on this .cpp-local METHOD-ONLY view
// (no data members) instead of inventing a cSpline method name -- TODO once 0x004d1a20 is attested.
struct cSplineLengthView {
    // 0x004d1a20. Sums each segment's length via cSpline::CalculateCurveLength(i, 1.0f, 0, 1) and
    // caches the total at +0x68. Returns the total as a float; SetSpline DISCARDS it.
    // NAME NOT ATTESTED: Splines.cpp has two no-arg length methods and this is the one that actually
    // computes curve lengths (0x004d1a70 merely re-sums cached per-segment floats). The call target is
    // masked by the matcher, so the choice cannot affect codegen — it is a comment, not a blocker.
    float CalculateSplineLength();
};

// PS2 0x27bbf0 / PC 0x45dc60 (6B). Cached total arc length of the underlying spline.
float cCinematicSpline::GetLength()
{
    return spline->m_length;
}

// PS2 SetSpline__16cCinematicSplineFP7cSpline / PC 0x45dc40 (0x12, 6 insns).
// OG: mov eax,ecx / mov ecx,[esp+4] / mov [eax],ecx / call # / fstp st(0) / ret 4
// LOAD-BEARING: the call is on the SPLINE, not on `this` — ecx is loaded with the argument and never
// touched again before the call, and the callee reaches +0x5c/+0x60/+0x68, far outside this 0x30-byte
// object. The trailing `fstp st(0)` is the DISCARDED float return of a plain expression-statement call;
// writing it as a discarded expression is what reproduces that, no trick required.
void cCinematicSpline::SetSpline(cSpline *s)
{
    spline = s;
    ((cSplineLengthView *)s)->CalculateSplineLength();
}
