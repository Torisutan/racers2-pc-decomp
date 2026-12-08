// Base Force Objects.cpp — cPassiveForceObject. PS2 twin Base Force Objects.cpp. Backend base.

#include "BaseForceObjects.h"
#include "Maths.h"   // Vector + Matrix; operator*=(const Matrix&) @0x004a4e00 is the transform below
#include "MobilePhysics.h"
#include "CollisionSystem.h"
#include "Object.h"   // cObject::m_objControl -- the contacted body owner's control word

// PC 0x004cdb00, PAL 0x002127e0. Lift each contact through its attachment chain.
void cPassiveForceObject::SetupContactPoints(cCollisionInfo *info)
{
    for (int i = 0; i < 2; ++i) {
        cAtomPhysics *body = info->bodies[i];
        const Vector *hitPoint = i == 0 ? &info->hitPoint : &info->secondHitPoint;
        Vector pos = *hitPoint;
        cAtomPhysics *parent = (cAtomPhysics *)body->GetpParentPhysics();
        while (parent) {
            Vector offset;
            ((cMobilePhysics *)body)->GetRelativeAttachedPos(offset);
            pos += offset;
            body = parent;
            parent = (cAtomPhysics *)body->GetpParentPhysics();
        }
        if (body->IsMobile(0) != 0)
            pos.TransposedMatMul(*body->GetRotationMat());
        else
            pos += *body->GetPosition();

        sInitMaterialPoint init;
        init.m_body = body;
        init.m_pos = pos;
        pts[i].InitialiseWR(&init, 0);
    }
}

// PC 0x004cd8c0, PAL 0x00212530.
void cPassiveForceObject::GetWorldVelocityDiff(Vector &out)
{
    Vector other;
    pts[0].GetWorldVel(out);
    pts[1].GetWorldVel(other);
    out.x -= other.x;
    out.y -= other.y;
    out.z -= other.z;
}

// A contacted physics body reached through a force-object's contact record. Slot 0 (vtable byte 0) returns
// whether the body is active; its @+4 sub-object holds the sleep/awake flags @+8. Placeholder-virtual view --
// only slot 0 is exercised. [inferred slot name]
struct cForceContactBody {
    virtual int IsActive(int a);   // vtable slot 0 (byte 0)
    // The body is a cMobilePhysics: the PS2 twin of ApplyForce renders this tail call as
    // TryToSleep__14cMobilePhysicsFv. Declared-only (masked reloc); a direct __thiscall, not a slot.
    void TryToSleep();             // 0x004a6a60
};

// cPassiveForceObject::ForceObjectIsSleeping()  (OG 0x004cd820, 0x47 bytes; PS2 0x212410) — walk the (up to 2)
// contact records @this+4 (stride 0xb ints): a force object is NOT sleeping as soon as a contacted body is
// active AND its flags (@*(body+4)+8) have both the 0x10 and 0x2 bits clear -> return 0; if neither of the two
// records qualifies, return 1 (sleeping). Body-confirmed == PS2 ForceObjectIsSleeping.
int cPassiveForceObject::ForceObjectIsSleeping()
{
    int i = 0;
    cMaterialPoint *pt = pts;
    while (true) {
        cAtomPhysics *body = pt->m_body;
        if (body->IsMobile(0) != 0
            && (body->m_owner->m_control.flag1 | body->m_owner->m_control.editorSleepAll) == 0)
            break;
        i = i + 1;
        pt++;
        if (i >= 2)
            return 1;
    }
    return 0;
}

// cPassiveForceObject::ApplyForce(int)  (OG 0x004cd910, 0x1e2 bytes; PS2 0x2125a0
// ApplyForce__19cPassiveForceObjectFi) -- push this object's stored force vector (@+0x5c) into both contacted
// bodies. For each of the 2 contact records whose +0x28 flag is clear, and whose body's flag word
// (@*(body+4)+8) has both the 0x10 and 0x2 bits clear: accumulate the force into the body's linear
// accumulator (+0xfc..+0x104) and its TORQUE accumulator (+0x108..+0x110) as cross(r, F), where r is the
// contact offset at rec+0x1c..+0x24. The force is NEGATED for the second contact (equal-and-opposite) and
// again when `flip` is set. If anything was applied, any contacted body that is now flagged asleep gets its
// +0xa0 byte set. Finally, when exactly one of the two records is live, that record's body is asked to sleep.
// BODY-CONFIRMED vs the PS2 twin: same guards, same +0x2c stride, same cross-product term order, same
// one-live-record sleep decision. The twin also NAMED the tail callee (TryToSleep__14cMobilePhysicsFv) and
// showed that its two call sites take DIFFERENT bodies (record 0 vs record 1) -- Ghidra had dropped the arg.
void cPassiveForceObject::ApplyForce(int flip)
{
    if (ForceObjectIsSleeping() != 0)
        return;

    int applied = 0;
    int i = 0;
    do {
        if (pts[i].f28 == 0) {
            cMobilePhysics *body = (cMobilePhysics *)pts[i].m_body;
            if ((body->m_owner->m_control.editorSleepAll | body->m_owner->m_control.flag1) == 0) {
                applied = 1;
                Vector f = m_force;
                if (i == 1) {
                    f.x = f.x * -1.0f;
                    f.y = f.y * -1.0f;
                    f.z = f.z * -1.0f;
                }
                if (flip != 0) {
                    f.x = f.x * -1.0f;
                    f.y = f.y * -1.0f;
                    f.z = f.z * -1.0f;
                }
                body->m_accumFC.x = f.x + body->m_accumFC.x;
                body->m_accumFC.y = f.y + body->m_accumFC.y;
                body->m_accumFC.z = f.z + body->m_accumFC.z;
                Vector r = pts[i].m_relPos;
                body->m_accum108.x = (r.y * f.z - r.z * f.y) + body->m_accum108.x;
                body->m_accum108.y = (f.x * r.z - f.z * r.x) + body->m_accum108.y;
                body->m_accum108.z = (f.y * r.x - r.y * f.x) + body->m_accum108.z;
            }
        }
        i = i + 1;
    } while (i < 2);

    if (applied) {
        cMaterialPoint *pt = pts;
        int n = 2;
        do {
            if (pt->f28 == 0
                && (pt->m_body->m_owner->m_control.editorSleepAll | pt->m_body->m_owner->m_control.flag1) != 0)
                ((cMobilePhysics *)pt->m_body)->m_a0 = 1;
            pt++;
            n = n - 1;
        } while (n != 0);
    }

    if (pts[0].f28 == 0) {
        if (pts[1].f28 != 0)
            ((cMobilePhysics *)pts[0].m_body)->TryToSleep();
    } else if (pts[1].f28 == 0) {
        ((cMobilePhysics *)pts[1].m_body)->TryToSleep();
    }
}

// cPassiveForceObject::cPassiveForceObject()  (OG 0x004cd7c0, 0x52; PS2 __ct__19cPassiveForceObjectFv 0x212390)
// -- zero-init the two contact records (@+4, stride 0x2c: clear the first 4 dwords, set the +0x28 active flag),
// clear the three tail dwords (+0x5c/+0x60/+0x64), then Initialise both material points. The vptr store is
// the compiler's (cPassiveForceObject is polymorphic since 04.12.2026).
cPassiveForceObject::cPassiveForceObject()
    : m_force(0.0f, 0.0f, 0.0f)
{
    pts[0].Initialise(0);
    pts[1].Initialise(0);
}

// cReactiveForceObject::GetWorldForceToProduceAccelerationInDirection(Vector&, const Vector&, const Vector&)
// (OG 0x004cdc60, 0x92 bytes; PS2 0x212a80
//  GetWorldForceToProduceAccelerationInDirection__20cReactiveForceObjectFR6VectorRC6VectorRC6Vector)
// Given a desired acceleration and a direction, return the world-space force that produces it along that
// direction: seed `out` with `dir`, push it through this object's world transform @+0x68, then scale `dir`
// by the ratio (accel . dir) / (out . dir).
// BODY-CONFIRMED vs the PS2 twin: same seed-copy, same transform call, same dot-ratio, same final scale.
// The twin is also what NAMED the callee — it renders the transform as `__amu__6VectorFRC6Matrix`, which
// located Vector::operator*=(const Matrix&) at 0x004a4e00 (an address referenced nowhere in the tree until
// now; see Maths.h). The matrix is reached by CAST rather than a declared field: +0x68 is exactly where the
// cPassiveForceObject base ends, but this TU has not verified the matrix's extent.
// NOTE the asymmetric dot orders — numerator x,y,z but denominator x,z,y — reproduced as the OG has them.
void cReactiveForceObject::GetWorldForceToProduceAccelerationInDirection(Vector &out, const Vector &accel,
                                                                        const Vector &dir)
{
    out = dir;
    out *= m_transform;
    Vector v = out;
    float f = (((accel.z)) * dir.z + accel.x * dir.x + accel.y * dir.y) /
              (v.z * dir.z + v.x * dir.x + v.y * dir.y);
    out.x = f * dir.x;
    out.y = f * dir.y;
    out.z = f * dir.z;
}

// File-scope constant initialiser (OG 0x004cd7b0, 0xf bytes) -- fld [0x005368cc] / fadd st(0),st(0) /
// fstp [0x0067b6b0] / ret. 0x005368cc was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067b6b0. `fadd st(0),st(0)` is x + x, never x * 2.0f; VC6 cannot
// fold it because pi is an extern const. Same construction as InitConst67a3cc in
// src/particles/Particles.cpp and InitConst67bc74 in src/render/Rendering.cpp, both byte-DONE.
//
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
//
// TU ATTRIBUTION: this sits exactly on a TU boundary (the row before is src/car/Wheel.cpp, the row
// after is this file), so CONTAINMENT does not settle it. It is placed here by the AFTER-SIDE rule,
// which the three initialisers already banked all obey -- gCarTwoPi 0x004c77c0 (before: Shadows.cpp,
// after+owner: Car.cpp), gTerrain2TwoPi 0x004c8170 (before: Car.cpp, owner: TerrainGeneric.cpp),
// gWheelTwoPi 0x004cc810 (before: TerrainGeneric.cpp, owner: Wheel.cpp). Each TU emits its 2*PI
// initialiser FIRST, so the initialiser lands at the head of that TU's text contribution.
//
// Written as a NAMED function rather than a file-scope global on purpose: the global form makes MSVC
// emit a `$E<n>` thunk whose number shifts every time the TU gains another global, which has already
// broken one golden and armed a second collision. A named function has a stable mangled label.
extern float g_pi5368cc;
extern float g_twopi67b6b0;

void InitConst67b6b0() { g_twopi67b6b0 = g_pi5368cc + g_pi5368cc; }
