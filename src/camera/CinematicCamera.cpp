// CinematicCamera.cpp — cCinematicCamera object-registry factory. PS2 twin CinematicCamera.cpp. Backend base.

#include "CinematicCamera.h"
#include "PoolConstants.h"   // g_one52f2d0 (= 1.0f) -- the numerator of SetTrackSpline's reciprocal
#include "Maths.h"           // Vector -- SetTrackSpline copies its endpoints WHOLE, not field by field
#include "Spline.h"          // cSpline::m_sections -- the track endpoints SetTrackSpline caches
#include "MathsConstants.h"
#include "CinematicDirector.h" // cCinematicDirector::Instance / RegisterCamera
#include "ReverbArea.h"        // EnsureGetcObject 0x004a37f0 (the one shared declaration)
#include <stdio.h>             // sprintf
#include <stdlib.h>            // atoi
#include <string.h>            // strchr

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)

// cRegisterCinematicCamera::MakeGameObj(int, void*)  (OG 0x45b220, 0x25 bytes) — allocate a cCinematicCamera (0xa4) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterCinematicCamera::MakeGameObj by unique object size 0xa4.
void *cRegisterCinematicCamera::MakeGameObj(int version, void *initData)
{
    return new cCinematicCamera((sInitCinematicCamera *)initData);
}

// cCinematicCamera::HasTrackSpline() (OG 0x0045b3c0, PS2 0x0027a340).
int cCinematicCamera::HasTrackSpline()
{
    return m_trackSpline != 0;
}

// The two squared-distance thresholds CanFilmPosition brackets against, and the shared zero it compares the
// dot product to. All three are compared with `fcom`/`fcomp` against MEMORY, not against an immediate,
// which is what says the source names extern const floats rather than literals (same reasoning as
// g_zero52f2f0 in src/ai/AISystem.cpp). The two bounds are the class constants (discovery CinematicCamera.md).
const float cCinematicCamera::MAX_DISTANCE_TO_CAMERA = 12000.0f;   // 0x005322e8 (bits 0x463b8000)
const float cCinematicCamera::MIN_DISTANCE_TO_CAMERA = 40.0f;      // 0x005322ec (bits 0x42200000)

// cCinematicCamera::CanFilmPosition(const Vector&)  (OG 0x0045b4c0, 0xbb bytes, ends 0x0045b57a then five
// `90`; PS2 0x0027bfa0, 0x128) — can this camera film that world point? Take the offset from the camera
// position (+0x58/+0x5c/+0x60), reject it if the squared length falls outside [min, max], then flatten the
// offset to the horizontal plane, normalise it, and require a non-negative dot with the camera forward
// (+0x64/+0x68/+0x6c).
//
// REIMPLEMENTED (behaviourally exact, NO golden) -- best 76.7% skeleton, 59 OG vs 61 ours. Term ORDER is
// recovered correctly (the OG squares dz, then dx, then dy, and the dot runs z, y, x -- the same ordering
// already matched in src/ai/AISystem.cpp), but the residue is genuine FPU-STACK SCHEDULING: the OG keeps
// the y-difference live in st and re-reads it with `fld st(1)` / `fmul st,st(2)`, where VC6 gives us one
// extra `fld st(1)`. Writing the y-difference as a separate float local that never reaches memory (which is
// what the OG's register-only treatment suggests) compiles to the IDENTICAL 76.7% -- so this is not a
// variable-placement problem and no source spelling tried moves it. See the tick 26 entry in
// docs/ai/phaseb-class-recon-loop.md.
//
// The first bound uses FCOM (value stays live for the second test) and the second uses FCOMP (pops), which
// is exactly two successive `if` tests on one local. Vector::Normalise returns float and the OG discards it
// with a bare `fstp st0`, so the call is a plain statement here.
int cCinematicCamera::CanFilmPosition(const Vector &pos)
{
    Vector d = pos;
    d.x -= m_position.x;
    float dy = d.y - m_position.y;
    d.z -= m_position.z;

    float dist2 = d.z * d.z + d.x * d.x + dy * dy;
    int ok;
    if (dist2 > MAX_DISTANCE_TO_CAMERA || dist2 < MIN_DISTANCE_TO_CAMERA) {
        ok = 0;
    } else {
        d.y = 0.0f;
        d.Normalise();
        ok = d.z * m_direction.z + d.y * m_direction.y + d.x * m_direction.x >= g_zero52f2f0;
    }
    return ok;
}

// cCinematicCamera::ShutDownObject()  (OG 0x0045b4a0, 0x1a bytes; PS2 0x0027bf60, vtable slot 7) — run the
// cObject base teardown, then free the owned block @+0x7c if present (plain operator delete, no dtor).
void cCinematicCamera::ShutDownObject()
{
    cObject::ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    void *p = m_spline;
    if (p != 0)
        operator delete(p);
}
// cCinematicCamera::SetSpline(cSpline*)  (OG 0x0045b580, 0x40 bytes; PS2 0x0027c0d0) -- allocate the owned
// 0x30-byte cCinematicSpline wrapper into +0x7c and forward the spline to it. The wrapper's ctor only zeroes
// its +0x10, and MSVC inlines it under the operator-new null guard; the +0x7c store and the forward are then
// branch-duplicated by the compiler (the else path stores a constant 0). Body-confirmed 1:1 against the twin,
// which names the callee cCinematicSpline::SetSpline. `this+0x7c` is RE-READ for the forwarding call rather
// than reusing the allocation register -- the twin does the same.
void cCinematicCamera::SetSpline(cSpline *s)
{
    cCinematicSpline *p = new cCinematicSpline;
    m_spline = p;
    p->SetSpline(s);
}

// cCinematicCamera::GetSpline()  (OG 0x0045b5c0, 0x04 bytes) -- the camera's bound spline wrapper @+0x7c,
// i.e. the read side of SetSpline directly above.
// MOVED HERE 2026-08-15 from src/cinematicdirector/CinematicDirector.cpp, where it had been defined as a
// TU-local view `cCinCameraSpline::GetSpline`. The oracle keeps FOUR separate cinematic TUs and places every
// cCinematicCamera member in CinematicCamera.cpp, so the definition belongs beside its sibling SetSpline
// (CLAUDE.md: one OG .obj = one src/ file). The `cCinCameraSpline` view in include/CinematicDirector.h is
// KEPT -- CinematicDirector.cpp still calls through it, which is the project's declared-only-view idiom.
int cCinematicCamera::GetSpline()
{
    return (int)m_spline;
}

// cCinematicCamera::GetTrackPosition(const Vector&)  (OG 0x0045b660, 0x8f bytes) -- project a world point
// onto the bound track and return where it falls along it, clamped to [0,1]. This is the direct CONSUMER of
// what SetTrackSpline precomputed below: endpoint A @+0x84..+0x8c, the delta @+0x90..+0x98, and
// 1/|delta|^2 @+0x9c.
// LOAD-BEARING CLAMP SHAPE: the OG's two bounds are NOT symmetric -- the low bound is an EARLY RETURN of
// the constant, while the high bound ASSIGNS and falls through to the shared return. Writing both as
// assignments, or both as returns, would not pin the OG's branch arms (26c).
float cCinematicCamera::GetTrackPosition(const Vector &pos)
{
    // THE 12-BYTE FRAME IS A BY-VALUE COPY OF THE PARAMETER, not of the differences. The OG stores
    // v.x/v.y/v.z into [esp],[esp+4],[esp+8] UNMODIFIED and only then flds each slot and fsubs the
    // endpoint -- so the local is the vector itself. (The 2026-08-15 experiment named the
    // DIFFERENCES, which the x87 stack keeps in registers -- that is why it was inert.)
    // The three differences go into a Vector built in one go: the OG computes all three before the
    // first multiply (held on the x87 stack), which the constructor form reproduces; scalar locals let
    // VC6 compute each difference late. Residue: one fld scheduled one slot later.
    Vector d = pos;
    Vector e(d.x - m_trackStart.x, d.y - m_trackStart.y, d.z - m_trackStart.z);
    float t = (e.x * m_trackDelta.x + e.y * m_trackDelta.y + e.z * m_trackDelta.z) * m_trackInvLenSq;

    if (t < g_zero52f2f0)
        return g_zero52f2f0;
    if (t > g_one52f2d0)
        t = g_one52f2d0;
    return t;
}

// cCinematicCamera::SetTrackSpline(const cSpline*)  (OG 0x0045b5d0, 0x8e bytes) -- bind a camera track and
// precompute the geometry the shot solver needs: cache the track's two endpoints, the delta between them,
// and the reciprocal of its squared length.
//   +0x80        the track pointer itself
//   +0x84..+0x8c endpoint A, read from track->+0x58 at +0x00..+0x08
//   +0x90..+0x98 endpoint B (track->+0x58 at +0x20..+0x28), then made into B-A IN PLACE
//   +0x9c        1.0f / |B-A|^2   (the divisor is summed z*z + y*y + x*x, in THAT order)
// NAME [inferred from the body] -- see the note in include/CinematicCamera.h. This is a LEAF, so there is no
// callee set to fingerprint it with; the store pattern is the whole evidence.
// The track pointer is RE-READ from +0x80 for the second endpoint rather than reused, and the delta is
// computed by subtracting into the already-stored B slots -- both are what the OG does.
void cCinematicCamera::SetTrackSpline(const cSpline *track)
{
    // 07.12.2026: endpoints are the first two sections' start points (cSpline::m_sections, stride 0x20).
    m_trackSpline = track;
    m_trackStart = track->m_sections[0].a;
    m_trackDelta = track->m_sections[1].a;
    m_trackDelta -= m_trackStart;   // inline Vector::operator-= (Maths.h)

    m_trackInvLenSq = g_one52f2d0 / m_trackDelta.GetLengthSquared();
}

// cRegisterCinematicTarget::cRegisterCinematicTarget()  (OG 0x0045b260, 0x1a bytes; `ret` at 0x0045b279,
// then SIX 0x90 to the 16-aligned 0x0045b280.) The 0x1a registration idiom, same shape and same base
// callee as the banked cRegisterCar 0x004c77e0 / cRegisterAISupervisor 0x004b6c60 / cRegisterThrusterMobile
// 0x00452330.
//
// IDENTITY IS FROM THE DECODED OPERANDS, NOT THE SCORE: 4 of the 5 instructions carry a masked reloc, so
// every member of this idiom byte-matches every other. Pushed string 0x005435dc reads "cCinematicTarget";
// receiver 0x0056f930 is also the store destination; call 0x004bd200 is cClassRegistration's ctor; the
// stored 0x00532300 is the registry's own vtable.
//
// ATTRIBUTION, both signals required and both satisfied: the initialiser is SANDWICHED (nearest rowed
// non-initialiser on BOTH sides is this file -- cRegisterCinematicCamera::MakeGameObj 0x0045b220 before,
// cCinematicCamera::ShutDownObject 0x0045b4a0 after), AND the oracle's PS2 owner for every
// cCinematicTarget symbol is CinematicCamera.cpp. The second signal is not optional: tick 120 found a
// sandwiched initialiser whose oracle owner named a different file, and it was left unrowed.
//
// This TU has exactly ONE dynamic initialiser, so there is no `$E` label to mis-pair.

inline cRegisterCinematicTarget::cRegisterCinematicTarget()
    : cClassRegistration((char *)"cCinematicTarget")
{
}

cRegisterCinematicTarget register_target;  // 0x0056f930 (NAME ATTESTED: PS2 register_target)

// cCinematicCamera::cCinematicCamera(sInitCinematicCamera*)  (OG 0x0045b2b0, 0x104 bytes; PS2 0x0027bc10)
// Face along the init rotation's z column; look-at = position + that facing; then flatten the facing to the
// horizontal plane and normalise it. The three control-word setters are cObject inlines, written out as the
// PS2 twin has them (set bit 2; set bit 3 with its dead `or 0x2000000`, cf. LegoCar.cpp GO_LIMP_FLAGS; set bit 1).
cCinematicCamera::cCinematicCamera(sInitCinematicCamera *init)
    : cObject(9, init, 0), m_spline(0), m_trackSpline(0), m_a0(init->a0)
{
    Matrix m;
    m = init->quat;
    float x = m.m[2];
    float y = m.m[5];
    float z = m.m[8];
    Vector &dir = m_direction;
    dir.x = x;
    dir.y = y;
    dir.z = z;
    m_position = init->pos;
    m_lookAt = init->pos;
    m_lookAt += m_direction;
    m_direction.y = 0.0f;
    m_direction.Normalise();

    unsigned int f = m_objControl;
    if ((f & 4) != 4)
        m_objControl = f | 4;
    f = m_objControl;
    if ((f & 8) != 8) {
        f = f | 8;
        m_objControl = f;
        if (!(f & 8))
            m_objControl = f | 0x2000000;
    }
    f = m_objControl;
    if ((f & 2) != 2)
        m_objControl = f | 2;
}

// cCinematicCamera::InitialiseObject()  (OG 0x0045b3d0, 0xce bytes; PS2 0x0027be50, slot 4)
// Unless already initialised (control bit 23): register with the director (m_a0 == 0), then find this
// camera's spline and track by the number after the space in its own name ("cine_spline%i"/"cine_track%i").
void cCinematicCamera::InitialiseObject()
{
    if (!(m_objControl & 0x800000)) {
        if (m_a0 == 0) {
            cCinematicDirector *director = cCinematicDirector::Instance();
            director->RegisterCamera(this);
        }
        char *space = strchr(m_objName.d, ' ');
        int n = space ? atoi(space + 1) : 0;
        char name[0x40];
        sprintf(name, "cine_spline%i", n);
        cObject *obj = EnsureGetcObject(String24(name), 0, 0);
        if (obj)
            SetSpline((cSpline *)obj);
        sprintf(name, "cine_track%i", n);
        obj = EnsureGetcObject(String24(name), 0, 0);
        if (obj)
            SetTrackSpline((const cSpline *)obj);
    }
    cObject::InitialiseObject();
}
