#ifndef LR2_SPLINELINKER_H
#define LR2_SPLINELINKER_H

// SplineLinker.cpp -- cSplineLinker: the spline-follow controller a scripted event drives. PS2 oracle:
// SplineLinker.cpp; PC cluster 0x004d6b00-0x004d73f0.
//
// CANONICAL HOME of the type. Before 2026-10-17 the only declaration was a TU-local view inside
// src/events/ScriptedEventList.cpp; adding the real body in src/splinelinker/SplineLinker.cpp made that
// a SECOND definition (tools/spine_audit.py counted `cSplineLinker x2`), so the view was collapsed into
// this header and both TUs include it. Names and signatures are UNCHANGED by that move -- only the
// data members below were added, and every consumer uses cSplineLinker through a pointer.
//
// ONE field is modelled and its offset is MEASURED, not inferred: +0x94 is the store displacement of
// the retail setter 0x004d7260 (`mov eax,[esp+4] / mov [ecx+94h],eax / ret 4`); the field's ROLE comes
// from the oracle method name SetVelocity(float). NO virtuals are declared, so no obj emits a vtable
// for this class (the head below covers the vptr the OG object really has).

struct cSpline;
struct cGeneralMobile;

// cObject-derived [inferred, 02.12.2026]: cEventList::ShutDownObject fires its vtable slot 7 (cObject's
// ShutDownObject slot) then slot 0 (??_G), and Start/End toggle bit 2 of the +8 word -- cObject::m_objControl.
#include "Object.h"
struct cSplineLinker : cObject {
    char  _body58[0x94 - 0x58];   // +0x58  fields no reconstructed body has documented yet
    float velocity;      // +0x94  set by SetVelocity; role from the oracle name, offset from the bytes

    void SetVelocity(float v);   // 0x004d7260 [DONE base, v2 golden]

    // DECLARED ONLY -- no body here, and the names are still [inferred]: the ledger rows for these two
    // addresses carry the oracle names cSplineLinker::StartMotion (0x004d7270) and
    // cSplineLinker::StopMotion (0x004d7300). Renaming is NOT done here (out of scope for this batch) --
    // TODO rename, keep the ledger and the code in step in one write.
    void Start(cSpline *spline, cGeneralMobile *mobile, int a, float v);  // 0x004d7270 [inferred]
    void Stop();                                                          // 0x004d7300 [inferred]
};

#endif // LR2_SPLINELINKER_H
