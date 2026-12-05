// Car.cpp — cCar. PS2 twin Car.cpp / cCar. Backend base.

#include "Car.h"
#include "ControlData.h"
#include "ControlInterface.h"
#include "SoundEffect.h"
#include "SoundInterface.h"
#include "String24.h"

extern cControlInterface *g_controlInterface; // 0x0054a330

// cCar::GetObjectSize()  (OG 0x004c7c90; PS2 cCar::GetObjectSize) -- the object size.
int cCar::GetObjectSize()
{
    return 0x1b8;
}

// cCar::GetEngineTorque(float, float)  (OG 0x004c7fd0, 0x3e bytes; PS2 0x2210e0, 60B)
//     f * (engine coeff(+0x18c) / max(fabs(revs), 12.0f))
// The engine coefficient at +0x18c is the sibling of steer(+0x190) and brake(+0x194) used just below.
// fabs is done the way MSVC does it on a float lvalue -- clear the sign bit through an int alias -- and
// the 12.0f floor keeps the divisor away from zero at idle.
//
// IDENTIFIED BEFORE MATCHING, on the oracle roster's ORDER: Car.cpp runs InitialiseObject ->
// UpdateObject -> GetEngineTorque -> GetSteerAngle -> GetBrakeTorqueMagnitude, and on PC this function
// is the only thing between the rowed UpdateObject (ends 0x004c7fce) and GetSteerAngle (0x004c8010).
// `ret 8` = two stack args matches (float,float); 62 PC bytes against 60 on PS2.
//
// THE CONSTANT IS A MASKED RELOC OPERAND, so the match score does not verify it: read from the PE,
// 0x00530928 = 0x41400000 = 12.0f, and the literal below must keep its `f` suffix or the 32-bit
// `d8 1d` / `d9 05` operands would widen to the 64-bit `dc`/`dd` forms.
// LEVER (FOUND, and it moved the score 51.9% -> 83.9%): the fabs is an INLINE HELPER TAKEN BY VALUE,
// not a mask applied in place. Written in place (`*(int *)&revs &= mask`) MSVC emits ONE
// read-modify-write `and [esp+8],imm`; the OG instead loads, stores back DEAD, masks in a REGISTER and
// stores again -- which is what inlining a by-value helper looks like, because the inlined parameter
// reuses the caller's slot.
//
// RESIDUAL, 15 insns vs OG 16: the OG additionally copies `mov edx,eax`, keeping the ORIGINAL value
// live in eax alongside the masked value in edx; ours masks in eax. TESTED AND DEAD: writing the helper
// as `float r = x; *(int*)&r &= mask; return r;` to force two live values scored IDENTICALLY (2 LOGIC +
// 1 DELETE, same first divergence) -- MSVC folds the copy away, so that construct is not the lever.
// Reverted per the standing rule that an edit changing nothing is the wrong construct. NOT a floor
// claim: only two shapes have been tried.
static inline float CarFAbs(float x)
{
    *(int *)&x &= 0x7fffffff;
    return x;
}

float cCar::GetEngineTorque(float f, float revs)
{
    revs = CarFAbs(revs);
    if (revs < 12.0f)
        revs = 12.0f;
    return f * (m_f18c / revs);
}

// cCar::GetSteerAngle(float)  (OG 0x004c8010, 0x0a bytes; PS2 0x221120) -- scale the input by the car's steer
// coefficient (+0x190): f * this->0x190.
float cCar::GetSteerAngle(float f)
{
    return f * m_f190;
}

// cCar::GetBrakeTorqueMagnitude(float)  (OG 0x004c8020, 0x0a bytes; PS2 0x221130) -- f * brake coeff(+0x194).
float cCar::GetBrakeTorqueMagnitude(float f)
{
    return f * m_f194;
}

// PC 0x004c8030, PAL 0x00221140.
int cCar::DetachWheels()
{
    cControlData controls;
    for (int i = 0; i < 2; ++i)
        controls.m_axis[i] = 0;
    controls.m_buttons[0] = 0;
    controls.m_buttons[1] = 0;
    g_controlInterface->ReadController(this, &controls, 0, 0);

    if (controls.m_buttons[1] & 8) {
        cSoundInterface::GetSoundSystem(1)->SfxGetSound(this, &String24("Bill"))->Stop();
        cSoundInterface::GetSoundSystem(1)->SfxGetSound(this, &String24("Frank"))->Stop();
        return 1;
    }
    return 0;
}

// cCar::InitialiseObject()  (OG 0x004c7cb0, 0x6f bytes; PS2 InitialiseObject__4cCarFv 0x00220CC0, vtable
// slot 4) -- run the cGeneralMobile base init, then seed the car's steering/brake block from the config
// object at +0x44 and clear six state fields.
//
// NB BOTH SEQUENCES ARE OUT OF ORDER IN THE OG AND ARE TRANSCRIBED LITERALLY. The copies go
// 0xf8, 0xfc, 0xf0, 0xf4, 0x100 (two pairs, then a single), and the zero stores go
// 0x18c, 0x190, 0x194, 0x1b0, 0x1ac, 0x1b4 -- note 0x1b0 BEFORE 0x1ac. Sorting either into ascending
// order would reorder the emitted stores.
// The config pointer is read from +0x44 ONCE into a register and reused, so it is a LOCAL here.
void cCar::InitialiseObject()
{
    ((cGeneralMobile *)this)->InitialiseObject();   // 0x004bced0 (direct call: the base view is non-virtual)

    char *t = (char *)this;
    const char *cfg = *(const char **)(t + 0x44);

    *(int *)(t + 0x198) = *(const int *)(cfg + 0xf8);
    *(int *)(t + 0x19c) = *(const int *)(cfg + 0xfc);
    *(int *)(t + 0x1a0) = *(const int *)(cfg + 0xf0);
    *(int *)(t + 0x1a4) = *(const int *)(cfg + 0xf4);
    *(int *)(t + 0x1a8) = *(const int *)(cfg + 0x100);

    *(int *)(t + 0x18c) = 0;
    *(int *)(t + 0x190) = 0;
    *(int *)(t + 0x194) = 0;
    *(int *)(t + 0x1b0) = 0;
    *(int *)(t + 0x1ac) = 0;
    *(int *)(t + 0x1b4) = 0;
}

// cCar::RequestKillMotion(float)  (OG 0x004c7ca0, 0xd bytes; PS2 RequestKillMotion__4cCarFf) -- record the
// time at which the car's motion should be killed. The whole body is one store to +0x1b0.
// DISCOVERED 2026-08-07 by walking cCar's primary vtable 0x005366d0 slot by slot: slot 21 held this
// address with no status.json row. Identified by slot correspondence, not by guessing the name -- slot 21
// of cLegoCar's vtable 0x00531604 is 0x004449e0 = cLegoCar::RequestKillMotion(float), byte-matched and
// oracle-named, so slot 21 IS RequestKillMotion.
void cCar::RequestKillMotion(float when)
{
    m_killMotionTime = when;
}

// cCar::GetCameraMode()  (OG 0x004c8150, 6 bytes; PS2 GetCameraMode__4cCarFv 0x002212B0) -- constant.
// Primary vtable slot 16; see include/Car.h for how the name was pinned by elimination.
int cCar::GetCameraMode()
{
    return 2;
}

// cCar::cCar(sInitCar*)  (OG 0x004c7c60, 0x2c bytes) -- BYTE-IDENTICAL (tick 22j, 15v15, backend base).
// The old comment here called this a "DOCUMENTED FLOOR" that "models no reconstructed OG body" in the
// "eObjType-byval ctor floor family". BOTH CLAIMS ARE WITHDRAWN: 20n retired that floor family (a
// declared-only copy ctor on eObjType in include/Object.h makes MSVC build the by-value argument in the
// outgoing slot, which is exactly the OG's `push ecx; mov ecx,esp; push 9; call`), and this body is not a
// scaffold -- the base call plus the two implicit vptr stores ARE the whole OG function. It compiled
// byte-identical with no change; it had simply never been measured.
// The eObjType tag 9 is ATTESTED: the OG encodes it literally as `6a 09` at 0x004c7c6b, feeding the stack
// temp that cGeneralMobileFadable::cGeneralMobileFadable (0x0043f8d0, called at 0x004c7c74) takes BY VALUE.
// Primary vtable 0x005366d0 @+0, secondary 0x00536680 @+0x58. auto_inline(off) keeps /O2 from folding it.
#pragma auto_inline(off)
cCar::cCar(sInitCar *init)
    : cGeneralMobileFadable(eObjType(9), init)
{
}
#pragma auto_inline(on)

// cCar::ZeroKineticEnergy()  (OG 0x004c80d0, 0x7f bytes; PS2 ZeroKineticEnergy__4cCarFv 0x00221250)
//
// Override of cMobilePhysics slot 19 (secondary-only virtual), so `this` is the +0x58 subobject: the four
// physics Vectors are the base members at [ecx+0xcc/0xc0/0xb4/0xa8] and m_f18c is [ecx+0x134]. The OG
// DUPLICATES the base's zeroing rather than calling it.
//
// BYTE-IDENTICAL since 30.11.2026. The former "96.8% scheduling floor" (the +0x134 store hoisted out of
// the epilogue) was NOT a floor: it was the non-virtual primary-`this` model. As a real slot-19 override
// written against members, VC6 emits the retail schedule with no further source change.
void cCar::ZeroKineticEnergy()
{
    Vector z(0.0f, 0.0f, 0.0f);
    m_angVel      = z;   // [ecx+0xcc] -- `this` is the +0x58 subobject (slot-19 override)
    m_vel         = z;   // [ecx+0xc0]
    m_angMomentum = z;   // [ecx+0xb4]
    m_linMomentum = z;   // [ecx+0xa8]
    m_f18c = 0.0f;       // [ecx+0x134] = +0x18c
}

// File-scope 2*PI global with a DYNAMIC initializer (OG 0x004c77c0, 0xf bytes:
// `fld <pi>; fadd st,st; fstp <gCarTwoPi>`). Same construction as gSplineSkeletonTwoPi 0x004d6af0 and
// gWheelTwoPi 0x004cc810, both byte-matched: `PI` being an extern const is what forces the doubling to
// run at load time instead of folding to a literal.
//
// DEFINED BEFORE gRegisterCar TO PRESERVE THE OG'S INITIALISER ORDER -- the image runs this one at
// 0x004c77c0 and the cRegisterCar initialiser at 0x004c77e0, and MSVC numbers the `$E` thunks by
// definition order within the object file.
//
// The OG loads its pi from 0x00536664, this TU's OWN copy of the constant (it reads 0x40490fdb), not
// the copy Maths.h declares; the emitted instruction is identical either way because the operand is a
// masked reloc, so the spine PI is reused rather than inventing a second symbol. The name is
// [inferred]: LR2.MAP does not name the object. Destination 0x0067b640.
float gCarTwoPi = PI + PI;   // 0x0067b640

// cRegisterCar::cRegisterCar()  (OG 0x004c77e0, 0x1a bytes; `ret` at 0x004c77f9, then SIX 0x90 to the
// 16-aligned 0x004c7800.) The twentieth instance of the 0x1a registration idiom, in the absolute-
// addressing encoding: `68 <imm32>` string (5B) + `b9 <imm32>` receiver (5B) + `e8 <rel32>` base call
// (5B) + `c7 05 <abs32> <imm32>` vtable store (10B)... 5+5+5+10+1 == 0x1a.
//
// EVERY OPERAND WAS DECODED FROM THE BYTES, because the score cannot confirm any of them -- four of the
// five instructions carry masked relocs, so every registration initialiser in the image byte-matches
// every other one. Identity here rests on the decoded operands, not on the match:
//   push 0x0054a774  -- the string there READS "cCar"
//   mov  ecx,0x0067b648  -- gRegisterCar, the global this initialiser constructs
//   call 0x004bd200  -- cClassRegistration::cClassRegistration
//   mov  dword ptr [0x0067b648],0x00536670  -- the REGISTRY's own vtable; no cCar vtable is involved
// ORACLE: LR2.MAP attests __vt__12cRegisterCar and MakeGameObj__12cRegisterCarFiPv in Car.cpp, this TU.
// The ctor itself has no oracle address row (inlined on PS2), so the name comes from the class, not a
// symbol. cRegisterCar::MakeGameObj is NOT reconstructed here (PS2 size 0x780 -- a separate target).
extern int cRegisterCar_vt;      // 0x00536670 -- slots NOT read

inline cRegisterCar::cRegisterCar()
    : cClassRegistration((char *)"cCar")
{
}

cRegisterCar gRegisterCar;    // 0x0067b648
