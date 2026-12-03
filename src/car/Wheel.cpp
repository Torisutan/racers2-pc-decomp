// Wheel.cpp — cWheel. PS2 twin Wheel.cpp / cWheel. Backend base.

#include "Wheel.h"
#include "Maths.h"   // Vector (the +0x240/+0x268 fields are Vector value-type assignments)
#include "CollisionSystem.h"   // cCollisionInfo::flags (PreventCollisionImpulse) + the engine operator
                               // new (OG 0x004a4190) and placement new, formerly declared locally here

// File-scope 2*PI global with a DYNAMIC initializer (OG 0x004cc810, 0xf bytes:
// `fld <pi>; fadd st,st; fstp <gWheelTwoPi>`). Same construction as gSplineSkeletonTwoPi in
// src/splineskeleton/SplineSkeleton.cpp (0x004d6af0, byte-matched): `PI` being an extern const is what
// forces the doubling to run at load time instead of folding to a literal.
//
// DEFINED HERE, BEFORE gRegisterWheel, TO PRESERVE THE OG'S INITIALISER ORDER: the image runs this one
// at 0x004cc810 and the cRegisterWheel initialiser at 0x004cd730, and MSVC numbers the `$E` thunks by
// definition order within the object file.
//
// The OG loads its pi from 0x00536804 -- this TU's OWN copy of the constant (it reads 0x40490fdb) --
// not the copy Maths.h declares; the emitted instruction is identical either way because the operand is
// a masked reloc, so the spine PI is reused rather than inventing a second symbol. The name is
// [inferred]: LR2.MAP does not name the object. Destination 0x0067b6ac.
float gWheelTwoPi = PI + PI;   // 0x0067b6ac

// cWheel::GetObjectSize()  (OG 0x004cc930; PS2 cWheel::GetObjectSize) -- the object size.
int cWheel::GetObjectSize()
{
    return 0x294;
}

#define F(o)  (*(unsigned int *)((char *)this + (o)))

// cWheel::InitialiseObject()  (OG 0x004cc940, 0xcc; PS2 InitialiseObject__6cWheelFv 0x221d70, vtable slot 4) --
// run the cGeneralMobile base init, set the wheel's category bits (+0x08), clear the per-frame contact/force
// state, seed the ground-distance sentinels (+0x268/+0x26c/+0x270 = -100223.0) and copy +0x228 -> +0x264.
void cWheel::InitialiseObject()
{
    ((cGeneralMobile *)this)->InitialiseObject();   // cGeneralMobile::InitialiseObject 0x004bced0 (real base)
    F(0x08) = (F(0x08) & 0xffe03fff) | 0x2000;
    *(Vector *)((char *)this + 0x240) = Vector(0.0f, 0.0f, 0.0f);
    F(0x23c) = 0;
    F(0x258) = 0;
    F(0x25c) = 0;
    F(0x260) = 0;
    F(0x280) = 0;
    F(0x1f4) = 0;
    F(0x27c) = 0;
    F(0x278) = 0;
    F(0x274) = 0;
    F(0x284) = 0;
    F(0x264) = F(0x228);
    *(Vector *)((char *)this + 0x268) = Vector(-99999.0f, -99999.0f, -99999.0f);
}

// cRegisterWheel::MakeGameObj(int, void*)  (OG 0x004cd750, 0x25 bytes) — allocate a cWheel (0x294 = its
// GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x294.
void *cRegisterWheel::MakeGameObj(int version, void *initData)
{
    cWheel *obj = (cWheel *)::operator new(0x294);
    if (obj != 0)
        return new (obj) cWheel(*(sInitWheel *)initData);
    return 0;
}

// cWheel::cWheel(sInitWheel&)  (OG 0x004cc820) -- DOCUMENTED FLOOR, not a match candidate; its only job
// here is to force MSVC to emit cWheel's vtable so the `@88@` adjustor thunks 0x004cd780/0x004cd790 exist.
// The eObjType argument 9 is ATTESTED, not guessed: the OG encodes it literally as `6a 09` (push 9) at
// 0x004cc82d, feeding a stack temp that cGeneralMobileFadable::cGeneralMobileFadable (0x0043f8d0, called at
// 0x004cc836) takes BY VALUE -- the known eObjType-byval ctor floor family. The OG then constructs a
// cPassiveForceObject base at +0x18c (`lea ebx,[esi+18ch]` / call 0x004cd7c0), which Wheel.h deliberately
// does not model, so that part is absent here.
// auto_inline(off) is LOAD-BEARING: cRegisterWheel::MakeGameObj above is byte-matched and calls this ctor
// through placement new, so letting /O2 inline it would destroy that match.
#pragma auto_inline(off)
cWheel::cWheel(sInitWheel &init)
    : cGeneralMobileFadable(eObjType(9), &init)
{
}
#pragma auto_inline(on)

// cRegisterWheel::cRegisterWheel()  (OG 0x004cd730, 0x1a bytes; `ret` at 0x004cd749, then SIX `90` before
// cRegisterWheel::MakeGameObj at 0x004cd750 -- the +0x20 spacing, CONFIRMED FROM THE BYTES.)
// ORACLE: LR2.MAP 1697 places gRegisterWheel in `Wheel.cpp`, this TU; the .bss line at 23701 gives the
// object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// The nineteenth instance of the 0x1a registration idiom and the TENTH in the absolute-addressing encoding:
// `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is BACKWARD here (0x004cd73f - 0x1053f == 0x004bd200); direction carries no meaning.
//
// The pushed literal is at 0x0054aa98 and READS "cWheel".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// **THE MATCH CANNOT CONFIRM WHICH FUNCTION THIS IS EITHER.** Four of the five instructions are masked
// relocs, so every registration initialiser in the image byte-matches every other one (measured 37m).
// Identity here rests on FACTORY-0x20, the oracle TU, the decoded operands, and the COFF symbol +
// relocation tables -- NOT on the score.
//
// The runtime object address 0x0067b690 is taken from `mov ecx,<imm32>`, not from the .bss line. The stored
// vtable 0x005368bc is the REGISTRY's own; no cWheel vtable is involved and NO SLOTS WERE READ.
//
// Corroboration independent of the codegen: MakeGameObj at +0x20 opens `push 0x294` (imm32 form), the
// cWheel object size this file's byte-matched factory and cWheel::GetObjectSize both record.
extern int cRegisterWheel_vt;      // 0x005368bc -- slots NOT read

inline cRegisterWheel::cRegisterWheel()
    : cClassRegistration((char *)"cWheel")
{
}

cRegisterWheel gRegisterWheel;    // 0x0067b690

// cWheel::PreventCollisionImpulse(cCollisionInfo*)  (OG 0x004cca60, 0x16 bytes)
//
// The cLegoWheel twin (0x0044c040) plus one guard: only stamp the contact record when the wheel has a
// parent object. RESOLVED 30.11.2026 (U-1): the retail `[ecx-0x18]` is `this` = the +0x58 subobject of a
// slot-13 override, so the guard reads primary +0x40 = cObject::m_objParent.
//
// The `jz` SKIPS the store (it jumps when the guard word is zero), so the store is the fall-through.
int cWheel::PreventCollisionImpulse(cCollisionInfo *info)
{
    if (m_objParent)
        info->flags = 32;
    return 0;
}

// cWheel::ZeroKineticEnergy()  (OG 0x004cd6a0, 0x7f bytes; PS2 ZeroKineticEnergy__6cWheelFv 0x00222a90)
//
// Override of cMobilePhysics slot 19 (secondary-only virtual), so `this` is the +0x58 subobject: same
// shape as cCar::ZeroKineticEnergy 0x004c80d0 and the base 0x0042f240, with the trailing store to m_f260
// (+0x260, emitted [ecx+0x208]). BYTE-IDENTICAL since 30.11.2026 -- the former "96.8% scheduling floor"
// came from compiling it as a non-virtual primary-`this` member, not from the source shape.
void cWheel::ZeroKineticEnergy()
{
    Vector z(0.0f, 0.0f, 0.0f);
    m_angVel      = z;   // [ecx+0xcc] -- `this` is the +0x58 subobject (slot-19 override)
    m_vel         = z;   // [ecx+0xc0]
    m_angMomentum = z;   // [ecx+0xb4]
    m_linMomentum = z;   // [ecx+0xa8]
    m_f260 = 0.0f;       // [ecx+0x208] = +0x260
}
