// CinematicSpline.cpp — cCinematicSpline (PS2 oracle owner "CinematicSpline.cpp",
// SLES_504.43). Thin wrapper around a cSpline used by cCinematicOperator path shots.
// PC .obj sits in the tail of the 0x45cxxx-0x45dxxx Cinematic cluster (DISTINCT .obj
// from CinematicOperator.cpp — routed by address, per one-obj-one-src).
//
// Struct: spline (cSpline*) @+0x0; the spline caches its total arc length @+0x68.

#include "CinematicSpline.h"   // canonical layout (this TU is its LR2.MAP owner)
#include "Spline.h"            // cSpline : cObject (m_length @+0x68), shared since 03.12.2026
#include "MathsConstants.h"

// PS2 0x27bbf0 / PC 0x45dc60 (6B). Cached total arc length of the underlying spline.
float cCinematicSpline::GetLength()
{
    return spline->m_length;
}

// PC 0x0045dc40, PAL 0x0027bbe0. Rebuild the length cache when attaching the spline.
void cCinematicSpline::SetSpline(cSpline *s)
{
    spline = s;
    s->CalculateSplineLength();
}
// PC 0x0045dc70, PAL 0x0027bc00 (a bare tail-jump into the spline's own method).
void cCinematicSpline::GetPointAtDistance(Vector &out, float distance, int &section)
{
    spline->GetPointAtDistance(out, distance, section);
}
