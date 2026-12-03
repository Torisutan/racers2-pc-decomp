
#include "Object.h"   // cObject spine -- the real base methods (InitialiseObject 0x004a2f10 / ShutDownObject 0x004a2fe0)
// SplineSkeleton.cpp - cSplineSkeleton. PS2 oracle: LR2.MAP attests SplineSkeleton.cpp owning
// cSplineSkeleton (__ct__15cSplineSkeletonFP19sInitSplineSkeleton, __vt__15cSplineSkeleton,
// InitialiseObject/UpdateObject/ResetAnimParams/SetSplineAndSkeleton/StartMotion/StopMotion) plus its
// cRegisterSplineSkeleton factory. A cObject-derived game object that drives a cSkeleton along a cSpline.
//
// Fields (only what an implemented method touches; offsets are PC, confirmed equal to the PS2 twin):
//   +0x88  cSpline*    - the spline (null-checked by StartMotion together with +0x8c)
//   +0x8c  cSkeleton*  - the driven skeleton. Its +0x1e4 is the skeleton's cAnimMaster back-pointer,
//                        independently attested by cAnimMaster's ctor (AnimMaster.h: "sets owner+0x1e4
//                        = this") and by cSkeleton::ShutDownObject freeing the @+0x1e4 sub-object.
//   +0xb8  float       - the anim parameter seeded into cAnimMaster+0x8c by ResetAnimParams (x87 fld/fstp)
//   +0xbc  int         - cleared by ResetAnimParams [inferred type: the OG store is `mov dword ptr,0`,
//                        which is the same encoding for an int 0 and a float 0.0f]

#ifndef SPLINESKELETON_H
#define SPLINESKELETON_H

#include "AnimMaster.h"   // cAnimMaster::ResetAnimations (the skeleton's @+0x1e4 sub-object)

// The cSkeleton sub-object at skeleton+0x54 that StartMotion pokes. Its CLASS NAME IS UNKNOWN -- neither
// LR2.MAP nor the PS2 twin names it (the PS2 code reaches the same object at skeleton+0x50 and its flag byte
// at +0x8, PC at +0xc). Modelled as a placeholder-virtual view: only vtable slot 0 and the bit-0 flag are
// used. [inferred] the flag is a 1-bit BITFIELD: the OG's `(x ^ b) & 1 ^ x` store is MSVC's canonical
// single-bit bitfield assignment, and the PS2 twin writes the same bit as `x & 0xfe | b`.
struct cSkeletonMotionSub {
    virtual int Slot0(int arg);   // vtable slot 0 (PS2 calls the same method via its slot 2 = PC slot 0 + 8)
    int _pad4;                    // +0x04
    int _pad8;                    // +0x08
    unsigned int m_bit0 : 1;      // +0x0c bit 0
    unsigned int _rest : 31;
};

// Both attested by LR2.MAP (__vt__7cSpline / cSkeleton in skeleton.cpp); declared here only so
// SetSplineAndSkeleton carries its PS2-attested parameter TYPES (a byte-matching body can still have a
// wrong signature -- the mangled name is what pins it for cross-TU linking).
struct cSpline;
struct cSkeleton;
struct sInitSplineSkeleton;   // the factory's init blob (PS2 __ct__15cSplineSkeletonFP19sInitSplineSkeleton takes it BY POINTER)

struct cSplineSkeleton {
    // CTOR ADDRESS CORRECTED 2026-10-15: the header used to pin this at 0x004d6b00, which is a
    // DIFFERENT, still-unidentified sibling class (eObjType 9, vtable 0x00536ac0, lives in
    // src/unknown/tu_004d62b0.cpp -- see SplineSkeleton.cpp:112-118). Ours is 0x004d62b0: exact body match
    // to PS2 __ct__15cSplineSkeletonFP19sInitSplineSkeleton (0x2c60a0, 0x118), eObjType 7, vtable
    // 0x00536a54, and it sits immediately before InitialiseObject 0x004d6350 exactly as the PS2 ctor sits
    // before InitialiseObject 0x2c61c0.
    cSplineSkeleton(sInitSplineSkeleton *init);   // 0x004d62b0 [declared-only ctor; masked reloc]
    void InitialiseObject();  // 0x004d6350 (vtable slot 4; PS2 InitialiseObject__15cSplineSkeletonFv @0x002c61c0)
    void ResetAnimParams();   // 0x004d6aa0 (PS2 ResetAnimParams__15cSplineSkeletonFv @0x002c6990)
    void StartMotion();       // 0x004d6530 (PS2 StartMotion__15cSplineSkeletonFv     @0x002c6480)
    void StopMotion();        // 0x004d65a0 (PS2 StopMotion__15cSplineSkeletonFv      @0x002c6540)
    void SetSplineAndSkeleton(cSpline *spline, cSkeleton *skel);   // 0x004d64d0
                              // (PS2 SetSplineAndSkeleton__15cSplineSkeletonFP7cSplineP9cSkeleton @0x002c63f0)
};

// this->skeleton(+0x8c)->animMaster(+0x1e4). The OG re-derives this chain per use (it reloads +0x8c after
// the call rather than caching the pointer), so the source spells it out at each use site.
#define SPLINESKEL_ANIM(o) (*(cAnimMaster **)(*(char **)((char *)(o) + 0x8c) + 0x1e4))

// cClassRegistration lives in its own header now -- it is the common base of EVERY cRegisterX object, and
// gained a second consumer (cRegisterWeaponPickup) in tick 32d. Definition unchanged.
#include "ClassRegistration.h"

// cRegisterSplineSkeleton - the object-registry factory for cSplineSkeleton (LR2.MAP attests
// cRegisterSplineSkeleton + MakeGameObj__23cRegisterSplineSkeletonFiPv in SplineSkeleton.cpp).
struct cRegisterSplineSkeleton : cClassRegistration {
    cRegisterSplineSkeleton();                       // file-scope global's ctor, inlined into the .cpp's $E init
    void *MakeGameObj(int version, void *initData);   // 0x004d6a00  new(0xc0) + cSplineSkeleton ctor (vtable slot 1)
    int   ConvertInitDataToNewFormat(void *data, unsigned int &size, int version, unsigned int avail);
                                                     // 0x004d6a30 (vtable slot 3; PS2
                                                     // ConvertInitDataToNewFormat__23cRegisterSplineSkeletonFPvRUiiUi @0x002c6900)
};

#endif // SPLINESKELETON_H
