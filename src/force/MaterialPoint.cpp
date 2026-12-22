// Material Point.cpp — cMaterialPoint (a contact/attachment point on a physics body).
// PS2 oracle: Material Point.cpp (LR2.MAP). The class itself is declared in include/BaseForceObjects.h
// (it is embedded by value in cPassiveForceObject), but LR2.MAP gives it its OWN translation unit and the
// PC addresses sit in their own block after the BaseForceObjects cluster, so it gets its own file here.

#include "BaseForceObjects.h"
#include "Maths.h"   // Vector
#include "MathsConstants.h"

#include "Object.h"          // cObject::m_objControl (the body owner's flag word)
#include "MobilePhysics.h"   // cAtomPhysics -- the contacted body: IsMobile (slot 0), GetPosition (slot 5),
                             // GetRotationMat (slot 6). The PS2 twins call the same three slots (+8/+0x1c/+0x20
                             // with its two-entry vtable header); the TU-local cAtomPhysicsBodyV view is retired.

// cMaterialPoint::GetWorldVel(Vector&) const  (OG 0x004cdf10, 0xd5; PS2
// GetWorldVel__14cMaterialPointFR6Vector 0x213ec0) -- body-confirmed.
// The world-space velocity of this contact point: the owner body's angular velocity (+0xcc..+0xd4) CROSSED
// with the point's body-relative offset (+0x1c..+0x24), plus the body's linear velocity (+0xc0..+0xc8).
// A detached point (+0x28 != 0) reports zero.
// **THE ZERO BRANCH MUST USE A LOCAL Vector AND COPY IT OUT - DO NOT WRITE `out.x = 0.0f;` DIRECTLY.**
// The OG stores 0 into three stack locals and reads each BACK before storing to out
// (`mov [esp+4],0` / `mov ecx,[esp+4]` / `mov [eax],ecx` per component). Writing the zeros straight to
// `out` emits one store each and scores 34.0 against 57.1 for this form (measured 24v, base).
// A pointer-based read of the +0x1c offset triple (`const float *r = ...; rx = r[0];`) was ALSO tried and
// is INERT - MSVC folds the pointer away and still emits `fld [ecx+28]` where the OG has `lea edx,[ecx+28]`.
// NOTE the component ORDER: both builds compute and store Z FIRST, then X, then Y, and only afterwards add
// the linear velocity in X, Y, Z order -- and the Z add has its operands the other way round from X and Y.
// PC 0x004cde60, PAL 0x00213da0.
void cMaterialPoint::GetWorldPos(Vector &out)
{
    if (f28 != 0) {
        out = m_pos;
    } else {
        out = m_relPos;
        out += *m_body->GetPosition();
    }
}

// PC 0x004cdec0, PAL 0x00213e40.
void cMaterialPoint::CacheWorldRelPos()
{
    if (f28 != 0) {
        m_relPos = m_pos;
    } else {
        m_relPos = m_pos;
        m_relPos *= *m_body->GetRotationMat();
    }
}

// cMaterialPoint::GetWorldVel(Vector&) const  (OG 0x004cdf10, 0xd5; PS2 0x00213ec0) -- the body's velocity at this
// point: angular velocity x lever arm, plus the linear velocity. Store order z, x, y as in the PS2 twin.
void cMaterialPoint::GetWorldVel(Vector &out) const
{
    if (f28 != 0) {
        out = Vector(0.0f, 0.0f, 0.0f);
        return;
    }
    Vector rel = m_relPos;
    // The body is a cMobilePhysics (cAtomPhysics-derived per the oracle; that inheritance is not modelled
    // in MobilePhysics.h yet, hence the cast).
    const cMobilePhysics *body = (const cMobilePhysics *)m_body;
    float velX = rel.z * body->m_angVel.y - rel.y * body->m_angVel.z;
    float velY = rel.x * body->m_angVel.z - rel.z * body->m_angVel.x;
    out.z = rel.y * body->m_angVel.x - rel.x * body->m_angVel.y;
    out.x = velX;
    out.y = velY;
    out += body->m_vel;
}

// cMaterialPoint::GetWorldAcceleration(Vector&)  (OG 0x004ce1c0, 0x13f bytes; PS2
// GetWorldAcceleration__14cMaterialPointFR6Vector @0x2140b0) -- body-confirmed field for field.
//
// The world-space acceleration this contact point sees. Zero unless the record is live (+0x28 == 0) AND
// the contacted body has neither of two flag bits set -- so a sleeping or disabled body contributes
// nothing rather than being specially cased by the caller.
//
// Otherwise it is the sum of three terms:
//   * the body's linear acceleration (+0xfc..+0x104) scaled by the value at +0x124,
//   * this point's own stored acceleration (+0x10..+0x18),
//   * and the ROTATIONAL term w x r, where w is the body's angular acceleration (+0x108..+0x110)
//     TRANSFORMED INTO WORLD SPACE by the body's matrix at +0xd8 first, and r is this point's offset
//     (+0x1c..+0x24). That transform is why the twin materialises w as a local -- it is passed by
//     reference to Vector::operator*=(const Matrix&) and modified in place.
//
// **THE ZERO TAIL MUST USE A LOCAL Vector AND COPY IT OUT (same shape as the sibling GetWorldVel).**
// Writing `out.x = 0.0f;` straight to the reference scores 34.9 against 40.9 for this form (measured 24w,
// base). PARTIAL TRANSFER ONLY: it produced the store/reload round-trip but NOT the frame -- ours still
// emits no prologue where the OG has `sub esp,24`, and that remains the FIRST DIVERGENCE and the bulk of
// the gap (the OG also spills the three offset components and the transformed w across operator*=).
// NB the mangling has no `C` before the `F` (GetWorldAcceleration__14cMaterialPointFR6Vector), so unlike
// the sibling GetWorldVel this one is NOT const.
void cMaterialPoint::GetWorldAcceleration(Vector &out)
{
    cMobilePhysics *body = (cMobilePhysics *)m_body;   // see GetWorldVel
    if (f28 == 0) {
        unsigned int flags = body->m_owner->m_objControl;
        if ((flags >> 3 & 2) == 0 && (flags & 2) == 0) {
            float k = body->m_invMass;
            out.x = k * body->m_accumFC.x;
            out.y = k * body->m_accumFC.y;
            out.z = k * body->m_accumFC.z;

            float rx = m_relPos.x;
            float ry = m_relPos.y;
            float rz = m_relPos.z;
            out.x = m_accel.x + out.x;
            out.y = m_accel.y + out.y;
            out.z = m_accel.z + out.z;

            // STRUCT COPY: the OG moves all three components with INTEGER movs into the temp before
            // calling operator*=, which is what a Vector assignment looks like -- not three float stores.
            Vector w = body->m_accum108;
            w *= body->m_matD8;

            out.x = (rz * w.y - ry * w.z) + out.x;
            out.y = (w.z * rx - rz * w.x) + out.y;
            out.z = (ry * w.x - rx * w.y) + out.z;
            return;
        }
    }
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    out = zero;
}

// cMaterialPoint::Initialise(sInitMaterialPoint*)  (OG 0x004cde00, 0x51 bytes; PS2
// Initialise__14cMaterialPointFP18sInitMaterialPoint @0x00213ca0) -- forward the descriptor to
// InitialiseWR with flag 0, then, if the record came out live (+0x28 != 0), lift the point's
// body-relative offset at +0x04 into world space: rotate it by the body's matrix and add the body's
// position. A null descriptor does nothing at all.
//
// NOTE THE BODY POINTER IS RE-READ. The OG loads `[this]` fresh before EACH vtable dispatch rather
// than keeping it in the callee-saved register it already has -- so it is not cached in a local here.
// Only `&this->f04` is hoisted (the OG's `lea esi,[edi+4]`, computed once before the first call).
// NOTE ALSO the operand order of the three adds: the OG loads the BODY POSITION first and adds the
// point's own component to it, the same asymmetry the sibling GetWorldVel documents for its Z add.
void cMaterialPoint::Initialise(sInitMaterialPoint *init)
{
    if (init != 0) {
        InitialiseWR(init, 0);
        if (f28 != 0) {
            Vector *v = &m_pos;
            *v *= *m_body->GetRotationMat();
            const Vector &p = *m_body->GetPosition();
            v->x = p.x + v->x;
            v->y = p.y + v->y;
            v->z = p.z + v->z;
        }
    }
}

// cMaterialPoint::InitialiseWR(sInitMaterialPoint*, int)  (OG 0x004cdd70, 0x88 bytes; PS2
// InitialiseWR__14cMaterialPointFP18sInitMaterialPointi @0x00213c10) -- seed the record from the
// descriptor. A NULL descriptor zeroes the body pointer and the +0x04 offset vector and parks the record
// inert (+0x28 = 1). Otherwise copy the body pointer and the offset vector straight out of the
// descriptor, and set +0x28: forced inert when the caller passes a non-zero `flag`, otherwise inert
// exactly when the body is NOT mobile -- the sense the sibling GetWorldVel documents for +0x28.
//
// THE NULL BRANCH WRITES ITS ZEROS THROUGH THREE STACK SLOTS AND READS EACH BACK before storing to
// +0x04..+0x0c -- the same local-Vector-then-copy-out shape GetWorldVel needs above, for the same reason.
// Assigning the three components straight through a pointer emits the stores without the reload.
void cMaterialPoint::InitialiseWR(sInitMaterialPoint *init, int flag)
{
    if (init == 0) {
        Vector zero;

        m_body = 0;
        zero.x = 0.0f;
        zero.y = 0.0f;
        zero.z = 0.0f;
        m_pos = zero;
        f28 = 1;
        return;
    }

    m_body = init->m_body;
    m_pos = init->m_pos;
    if (flag != 0) {
        f28 = 1;
        return;
    }
    f28 = (m_body->IsMobile(0) == 0);
}

// [inferred] A diagonal matrix with the same value in all three places.
inline void SetDiagonal(Matrix &matrix, float value)
{
    for (unsigned int row = 0; row < 3; row++) {
        for (unsigned int column = 0; column < 3; column++) {
            if (row == column)
                matrix.m[row * 3 + column] = value;
            else
                matrix.m[row * 3 + column] = 0.0f;
        }
    }
}

// PC 0x004ce300, PS2 0x00214210 -- how the point answers an impulse: the body's inverse inertia seen from the
// lever arm, plus its inverse mass. A point with no mobile body does not answer at all.
void cMaterialPoint::GetEffectiveInvMassMatrix(Matrix &out)
{
    if (f28 != 0) {
        SetDiagonal(out, 0.0f);
    } else {
        Vector arm = m_relPos;
        const cMobilePhysics *body = (const cMobilePhysics *)m_body;   // see GetWorldVel
        Matrix skew;
        skew.CreateSkewSymTransSquared(arm);
        out.GetMatMul(body->m_matD8, skew);
        float invMass = body->m_invMass;
        out.m[0] += invMass;
        out.m[4] += invMass;
        out.m[8] += invMass;
    }
}
