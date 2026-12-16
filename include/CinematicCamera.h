#ifndef LR2_CINEMATICCAMERA_H
#define LR2_CINEMATICCAMERA_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// CinematicCamera.cpp — cCinematicCamera object-registry factory (PS2 twin CinematicCamera.cpp / cRegisterCinematicCamera). cRegisterCinematicCamera::MakeGameObj
// correlated to the PS2 factory by unique object size 0xa4. Backend base.
void operator delete(void *p);   // 0x004a41b0

struct sInitCinematicCamera;
struct Vector;   // GetTrackPosition takes one by const reference; a reference needs no definition here

// The camera's owned spline wrapper (0x30 bytes) hung off cCinematicCamera+0x7c. Its constructor only zeroes
// the field @+0x10 -- MSVC inlines that, which is why the OG shows a bare `[p+0x10] = 0` under a null guard.
#include "CinematicSpline.h"   // canonical cCinematicSpline (owner src/camera/CinematicSpline.cpp)

#include "Maths.h"   // Vector (data members below)

// cObject-derived (02.12.2026): the ctor 0x45b2b0 calls cObject::cObject(eObjType(9), init, 0) and stores
// vtable 0x00532310. Its first own virtuals follow cObject's 20 slots: slot 20 (0x00532360) = 0x0045b4c0
// CanFilmPosition, slot 21 = 0x0045b3c0 `mov edx,[ecx+0x80]; setnz` = PS2 HasTrackSpline__16cCinematicCameraFv
// byte-for-byte. Data from the ctor and the CinematicCamera.cpp bodies; names [inferred] unless noted.
struct cCinematicCamera : cObject {
    Vector m_position;        // +0x58  ctor: init+0x34
    Vector m_direction;       // +0x64  ctor: flattened (y = 0) facing
    Vector m_lookAt;          // +0x70  ctor: m_position + m_direction
    cCinematicSpline *m_spline;   // +0x7c  owned wrapper (SetSpline / GetSpline / ShutDownObject)
    const struct cSpline *m_trackSpline;    // +0x80  SetTrackSpline; HasTrackSpline tests it
    Vector m_trackStart;      // +0x84  SetTrackSpline endpoint A
    Vector m_trackDelta;      // +0x90  SetTrackSpline B - A
    float  m_trackInvLenSq;   // +0x9c  1 / |delta|^2
    int    m_a0;              // +0xa0  ctor: init+0x50

    cCinematicCamera(sInitCinematicCamera &init);   // 0x45b2b0 [declared-only ctor; masked reloc]
    virtual int CanFilmPosition(const Vector &pos);   // slot 20  0x0045b4c0 (body below in the .cpp)
    virtual int HasTrackSpline();                     // slot 21  0x0045b3c0 (PS2 0x0027a340)
    void SetSpline(cSpline *s);     // 0x0045b580 (PS2 0x0027c0d0) new(0x30) wrapper then forward
    int  GetSpline();               // 0x0045b5c0 the owned wrapper @+0x7c
    // 0x0045b4c0 (PS2 0x0027bfa0, 0x128). ORACLE-ATTESTED. Can this camera film that world point?
    // Range-check the squared distance from the camera position (+0x58..+0x60), then flatten the
    // direction to the horizontal plane, normalise it, and require a non-negative dot with the camera
    // forward (+0x64..+0x6c).
    // (CanFilmPosition 0x0045b4c0 is declared above as virtual slot 20.)
    // 0x0045b5d0. NAME [inferred FROM THE BODY, not attested at this address]: the oracle lists an
    // unassigned cCinematicCamera::SetTrackSpline(const cSpline*), and this is the only leading-gap member
    // that takes one pointer, stores it, and precomputes track geometry from it. It is a LEAF (no calls),
    // so the callee-set fingerprint cannot discriminate it -- the body is the whole evidence.
    void SetTrackSpline(const struct cSpline *track);   // 0x0045b5d0 (PS2 SetTrackSpline__16cCinematicCameraFPC7cSpline)
    // 0x0045b660. NAME [inferred from the body, and MUCH better evidenced than SetTrackSpline's]: this is
    // the exact CONSUMER of what SetTrackSpline precomputes -- it reads +0x84..+0x8c (endpoint A),
    // +0x90..+0x98 (the delta) and +0x9c (1/|delta|^2) and nothing else, returning the clamped [0,1]
    // projection of a world point onto the track. The oracle's unassigned
    // cCinematicCamera::GetTrackPosition(const Vector&) is the only candidate with that meaning.
    // Still a LEAF, so the callee set cannot fingerprint it (26j) -- the producer/consumer pairing is the
    // evidence.
    float GetTrackPosition(const Vector &pos);   // 0x0045b660
    void ShutDownObject();          // 0x0045b4a0 (slot 7) base teardown + free the owned block @+0x7c
};
typedef char _chk_cCinematicCamera_size[(sizeof(cCinematicCamera) == 0xa4) ? 1 : -1];   // MakeGameObj new(0xa4)
struct cRegisterCinematicCamera {
    void *MakeGameObj(int version, void *initData);   // 0x45b220  new(0xa4) + cCinematicCamera ctor
};

// cRegisterCinematicTarget -- object-registry factory for cCinematicTarget, a SECOND class registered by
// this same TU (not a cCinematicCamera alias). NEW STRUCT. The cClassRegistration base is proved by the
// file-scope initialiser at 0x0045b260: it pushes the string at 0x005435dc ("cCinematicTarget"), sets ecx
// to the global 0x0056f930, calls the shared base ctor 0x004bd200, and stores the registry vtable
// 0x00532300 at +0.
// ORACLE: LR2.MAP attests cRegisterCinematicTarget, __vt__24cRegisterCinematicTarget and
// MakeGameObj__24cRegisterCinematicTargetFiPv, and the PS2 owner of every cCinematicTarget /
// cRegisterCinematicTarget symbol is CinematicCamera.cpp -- this TU.
// Only the ctor is declared: MakeGameObj 0x0045b280 is not rowed at all, so declaring it would
// overstate what exists.
#include "ClassRegistration.h"

// Points at this compiland's null camera object (0x0056f888); path shots and
// cCinematicOperator::m_pNULLCam take it as their default camera. Name TODO.
extern cCinematicCamera *g_dat_5435c4;   // 0x005435c4

struct cRegisterCinematicTarget : cClassRegistration {
    cRegisterCinematicTarget();      // 0x0045b260  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

// The registry's compiler-emitted vtable: an address claim only (reloc_target_check); no slots read.
extern int cRegisterCinematicTarget_vt;   // 0x00532300

// Registration pointer(s) the link pass calls GetVersionNum (vtable slot 2) through. NAMES ATTESTED:
// LR2.MAP .sdata of this compiland; the PC slot holds the registration object whose ctor registers
// the class named in the comment.
extern cClassRegistration *pRegisterCamera;   // 0x005435bc  (CinematicCamera.cpp, "cCinematicCamera")
extern cClassRegistration *pRegisterCameraTarget;   // 0x005435c0  (CinematicCamera.cpp, "cCinematicTarget")

#endif // LR2_CINEMATICCAMERA_H
