// cSpinner.cpp — cSpinner object-registry factory. PS2 twin cSpinner.cpp. Backend base.

#include "Spinner.h"
#include <math.h>
#include "Maths.h"          // Vector / Quaternion + their Normalise (0x004a4c80 / 0x004a5310)
#include "MobilePhysics.h"  // cAtomPhysics::PhysicsDeltaTime @0x005790d0 [NAME ATTESTED]
#include "MathsConstants.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cRegisterSpinner::MakeGameObj(int, void*)  (OG 0x4d7860, 0x25 bytes) — allocate a cSpinner (0x90) and construct from the
// init data; null on alloc fail. Size-collision assignment disambiguated by: object-type tag 0xd (== PS2 objType 0xd00, unique to cSpinner in the 0x90 pair with cAmbientLight).
void *cRegisterSpinner::MakeGameObj(int version, void *initData)
{
    cSpinner *obj = (cSpinner *)::operator new(0x90);
    if (obj != 0)
        return new (obj) cSpinner(*(sInitSpinner *)initData);
    return 0;
}
// cSpinner::ShutDownObject()  (OG 0x004ba270, 0x05 bytes; PS2 0x002fea90, vtable slot 7) — cSpinner owns no
// teardown of its own, so it tail-calls (jmp) the cObject base ShutDownObject.
void cSpinner::ShutDownObject()
{
    cObject::ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cRegisterSpinner::cRegisterSpinner()  (OG 0x004d7840, 0x1a bytes; `ret` at 0x004d7859, then SIX `90`
// before MakeGameObj at 0x004d7860). ORACLE: LR2.MAP lists gRegisterSpinner and pRegisterSpinner in
// `cSpinner.cpp`, this TU.
//
// The same 0x1a five-instruction idiom already byte-matched for cRegisterMiniFig (0x0043c590),
// cRegisterFlare (0x0043c5e0), cRegisterFlareCircle (0x0043c730) and cRegisterSkeleton (0x004c2d70):
// run the cClassRegistration base ctor with the registry name, then overwrite the base vtable with this
// class's own.
//
// The pushed literal is at 0x0054acd0 and READS "cSpinner" -- located by searching the image for that
// string and then for the `push` of its address, which is how this function was found at all.
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration that this is the right class: MakeGameObj immediately after pushes 0x90, which is the
// object size this header already records for cSpinner.
extern int cRegisterSpinner_vt;      // 0x00536b84 -- slots NOT read

inline cRegisterSpinner::cRegisterSpinner()
    : cClassRegistration((char *)"cSpinner")
{
}

cRegisterSpinner gRegisterSpinner;   // 0x0067bb40

// cSpinner::CalculateRotationQuat()  (OG 0x004d7460, 0xa1; PS2 0x002FE680, 0xd8) -- turn the spin rate
// into this step's rotation quaternion. Tail-jumped to by cSpinnerEvent::Execute (byte-DONE, t195),
// which is why an e8-only caller scan shows only the one e8 call site at 0x004d756a.
//
// THE THREE CONSTANTS DECODE AND THE FORMULA EXPLAINS ITSELF: 0x00536b20 is PI, 0x00530f90 is 1/60,
// and the .data global 0x005790d0 is cAtomPhysics::PhysicsDeltaTime (NAME ATTESTED, MobilePhysics.h).
// So the angle is rate * 2*PI / 60 * dt -- i.e. the member at +0x64 is a rate in REVOLUTIONS PER
// MINUTE, converted to radians turned during this physics step.
//
// LAYOUT (now real members of cSpinner : cObject, include/Spinner.h, 07.12.2026):
//   +0x58  Vector     spin axis, normalised in place here
//   +0x64  float      spin rate, RPM
//   +0x68  float      angle for this step, radians
//   +0x6c  Quaternion the rotation, normalised before returning
//
// 07.12.2026: de-rawed onto members with PS2-style member-wise quaternion stores (72.2). The 78.0 below
// came from a `*(Vector *)q = v` type pun with no dev-source evidence, so it was not kept.
// (history) REIMPLEMENTED, NOT BLESSED: 78.0 percent skeleton, CONTROL FLOW 100 percent, OG 52 insns vs ours 48.
// THE RESIDUAL HAS ONE ROOT CAUSE WITH THREE CASCADES. The OG reserves 16 bytes of locals -- the Vector
// copy (12) plus a slot for the cosine (4) -- and ours reserves 12, because VC6 keeps the cosine in ST0
// and stores it straight to +0x0c instead of spilling it and copying the slot as integers. That one
// missing slot then shifts the register allocation (the OG parks the quaternion pointer in esi, ours in
// eax) and drops the OG store-then-reload pair. Six w-placement spellings were tried (late, early,
// separate declaration and assignment, via a float cast, and member-wise stores instead of the
// whole-Vector copy); the whole-Vector copy is worth 6 points over member-wise, but NO spelling of `w`
// moved the frame size.
//
// STILL UNRESOLVED, and worth stating precisely rather than hiding: the OG doubles with `fadd st,st`
// and then multiplies by a SEPARATE 1/60 constant, while we fold the two into one constant. Three
// arithmetic spellings were compared -- `* 2.0f / 60.0f` (78.0), `(r + r) / 60.0f` (76.5), and a split
// across two statements (74.5). The scores MOVE, so this axis is live and it is not a floor; it simply
// has not been solved yet.
void cSpinner::CalculateRotationQuat()
{
    m_angle = 3.1415927f * m_spinValue * 2.0f / 60.0f * cAtomPhysics::PhysicsDeltaTime;
    m_axis.Normalise();

    float h = m_angle * 0.5f;
    float s = (float)sin(h);
    Vector v = m_axis;
    v.x = v.x * s;
    v.y = v.y * s;
    v.z = v.z * s;
    float w = (float)cos(h);
    m_rotation.x = v.x;
    m_rotation.y = v.y;
    m_rotation.z = v.z;
    m_rotation.w = w;
    m_rotation.Normalise();
}
