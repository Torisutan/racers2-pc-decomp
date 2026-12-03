// CinematicCamera.cpp — cCinematicCamera object-registry factory. PS2 twin CinematicCamera.cpp. Backend base.

#include "CinematicCamera.h"
#include "PoolConstants.h"   // g_one52f2d0 (= 1.0f) -- the numerator of SetTrackSpline's reciprocal
#include "Maths.h"           // Vector -- SetTrackSpline copies its endpoints WHOLE, not field by field

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cRegisterCinematicCamera::MakeGameObj(int, void*)  (OG 0x45b220, 0x25 bytes) — allocate a cCinematicCamera (0xa4) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterCinematicCamera::MakeGameObj by unique object size 0xa4.
void *cRegisterCinematicCamera::MakeGameObj(int version, void *initData)
{
    cCinematicCamera *obj = (cCinematicCamera *)::operator new(0xa4);
    if (obj != 0)
        return new (obj) cCinematicCamera(*(sInitCinematicCamera *)initData);
    return 0;
}

// The two squared-distance thresholds CanFilmPosition brackets against, and the shared zero it compares the
// dot product to. All three are compared with `fcom`/`fcomp` against MEMORY, not against an immediate,
// which is what says the source names extern const floats rather than literals (same reasoning as
// g_zero52f2f0 in src/ai/AISystem.cpp).
extern float g_12000_5322e8;   // 0x005322e8
extern float g_40_5322ec;   // 0x005322ec
extern float g_zero52f2f0;         // 0x0052f2f0 (= 0.0f; shared pool constant)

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
    d.x -= *(float *)((char *)this + 0x58);
    float dy = d.y - *(float *)((char *)this + 0x5c);
    d.z -= *(float *)((char *)this + 0x60);

    float dist2 = d.z * d.z + d.x * d.x + dy * dy;
    if (dist2 > g_12000_5322e8)
        return 0;
    if (dist2 < g_40_5322ec)
        return 0;

    d.y = 0.0f;
    d.Normalise();

    if (d.z * *(float *)((char *)this + 0x6c)
      + d.y * *(float *)((char *)this + 0x68)
      + d.x * *(float *)((char *)this + 0x64) < g_zero52f2f0)
        return 0;
    return 1;
}

// cCinematicCamera::ShutDownObject()  (OG 0x0045b4a0, 0x1a bytes; PS2 0x0027bf60, vtable slot 7) — run the
// cObject base teardown, then free the owned block @+0x7c if present (plain operator delete, no dtor).
void cCinematicCamera::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    void *p = *(void **)((char *)this + 0x7c);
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
    *(cCinematicSpline **)((char *)this + 0x7c) = p;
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
    return *(int *)((char *)this + 0x7c);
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
    Vector d = pos;
    float dx = d.x - *(float *)((char *)this + 0x84);
    float dy = d.y - *(float *)((char *)this + 0x88);
    float dz = d.z - *(float *)((char *)this + 0x8c);
    float t = (dx * *(float *)((char *)this + 0x90) +
               dy * *(float *)((char *)this + 0x94) +
               dz * *(float *)((char *)this + 0x98)) * *(float *)((char *)this + 0x9c);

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
void cCinematicCamera::SetTrackSpline(const void *track)
{
    // INERT, TRIED 2026-08-15: taking the first destination base BEFORE this store -- matching the OG's
    // `lea edx,[ecx+132] ; mov [ecx+128],esi` order -- changed NOTHING (54.5% either way, identical first
    // divergence). MSVC schedules the lea itself; the source order does not reach it. Reverted rather than
    // left in as an unevidenced "consistency" edit.
    *(const void **)((char *)this + 0x80) = track;

    // LOAD-BEARING: both endpoints are captured as WHOLE-VECTOR ASSIGNMENTS, not field by field. The OG
    // copies each with a lea'd destination base plus three interleaved load/store pairs
    //   lea edx,[ecx+132] ; mov ebx,[eax] ; mov [edi],ebx ; mov ebx,[eax+4] ; mov [edi+4],ebx ; ...
    // which is the struct-copy shape, and it keeps those two lea'd bases (edx and eax) live all the way
    // into the subtraction below -- that is what costs it the extra callee-saved registers.
    Vector *dstA = (Vector *)((char *)this + 0x84);
    Vector *dstB = (Vector *)((char *)this + 0x90);

    *dstA = *(const Vector *)*(const char **)((const char *)track + 0x58);
    *dstB = *(const Vector *)(*(const char **)((const char *)track + 0x58) + 0x20);

    *(float *)((char *)this + 0x90) -= *(float *)((char *)this + 0x84);
    *(float *)((char *)this + 0x94) -= *(float *)((char *)this + 0x88);
    *(float *)((char *)this + 0x98) -= *(float *)((char *)this + 0x8c);

    *(float *)((char *)this + 0x9c) =
        g_one52f2d0 / (*(float *)((char *)this + 0x98) * *(float *)((char *)this + 0x98) +
                       *(float *)((char *)this + 0x94) * *(float *)((char *)this + 0x94) +
                       *(float *)((char *)this + 0x90) * *(float *)((char *)this + 0x90));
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
extern int cRegisterCinematicTarget_vt;             // 0x00532300 -- slots NOT read

inline cRegisterCinematicTarget::cRegisterCinematicTarget()
    : cClassRegistration((char *)"cCinematicTarget")
{
}

cRegisterCinematicTarget gRegisterCinematicTarget;  // 0x0056f930
