// Material Point.cpp — cMaterialPoint (a contact/attachment point on a physics body).
// PS2 oracle: Material Point.cpp (LR2.MAP). The class itself is declared in include/BaseForceObjects.h
// (it is embedded by value in cPassiveForceObject), but LR2.MAP gives it its OWN translation unit and the
// PC addresses sit in their own block after the BaseForceObjects cluster, so it gets its own file here.

#include "BaseForceObjects.h"
#include "Maths.h"   // Vector

// A CAST-ONLY view of the contacted body (cMaterialPoint::f00) for the vtable slots this TU dispatches
// through (slot 0 from InitialiseWR, slots 5 and 6 from Initialise). The canonical cAtomPhysics lives in
// MobilePhysics.h and spells only slot 0 there; slots 1..6 are unmodelled, and that header reaches 85 TUs
// across 49 directories -- so the slots are reached HERE by cast instead. Deliberately NOT named
// cAtomPhysics: a same-named second definition would shadow the canonical one.
//
// SLOTS 5 AND 6 ARE ORACLE-NAMED, and the RETURN TYPE picks which is which -- not the slot order.
// LR2.MAP lists exactly two nullary const cAtomPhysics accessors, GetPosition__12cAtomPhysicsCFv and
// GetRotationMat__12cAtomPhysicsCFv (both inlined on PS2 -- they appear in the address-less .mwcats_
// section under Material Point.cpp among others, which is why they are virtual calls here and none
// there). Slot 6's result is handed to Vector::operator*=(const Matrix&), so it is the MATRIX one;
// slot 5's result is a 3-float vector added componentwise to a position, so it is the POSITION one.
// Return types themselves are unattested (LR2.MAP demangles parameters only); a reference is what the
// single returned address supports, and every use here dereferences it.
struct cAtomPhysicsBodyV {
    // SLOT 0 (+0x00). InitialiseWR below dispatches it as `push 0` / `call [edx]` and turns the result
    // into a boolean with neg/sbb/inc. FOUR SIGNALS SAY cAtomPhysics::IsMobile(int) const:
    //   (1) LR2.MAP's IsMobile__12cAtomPhysicsCFi is the class's only one-int const method;
    //   (2) the result is used as a truth value, which is what IsMobile returns;
    //   (3) it feeds +0x28, and the sibling GetWorldVel documents +0x28 != 0 as "detached, reports zero
    //       velocity" -- i.e. the point is inert exactly when the body is NOT mobile;
    //   (4) the oracle lists IsMobile in the ADDRESS-LESS .mwcats_ section under **Material Point.cpp**,
    //       this very TU -- so the PS2 inlined here what the PC dispatches.
    // ⚠ THIS CONTRADICTS THE CANONICAL MODEL and the contradiction is RECORDED, NOT RESOLVED:
    // include/MobilePhysics.h spells cAtomPhysics slot 0 as `virtual ~cAtomPhysics()`. That spelling was
    // chosen (2026-08-06) to make cAtomPhysics work as a secondary base for the @88@ adjustor thunks, not
    // read off a vtable. One of the two is wrong; deciding it needs the vtable itself, which is its own
    // task. Nothing here depends on the answer -- this is a cast-only view and the call is a masked reloc.
    virtual int IsMobile(int a) const;   // slot 0 (+0x00) [name evidenced, slot CONTESTED -- see above]
    virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual const Vector &GetPosition() const;      // slot 5 (+0x14)
    virtual const Matrix &GetRotationMat() const;   // slot 6 (+0x18)
};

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
void cMaterialPoint::GetWorldVel(Vector &out) const
{
    const char *t = (const char *)this;
    if (*(const int *)(t + 0x28) != 0) {
        Vector zero;
        zero.x = 0.0f;
        zero.y = 0.0f;
        zero.z = 0.0f;
        out = zero;
        return;
    }
    const char *o = *(const char *const *)t;
    float rx = *(const float *)(t + 0x1c);
    float ry = *(const float *)(t + 0x20);
    float rz = *(const float *)(t + 0x24);
    out.z = ry * *(const float *)(o + 0xcc) - rx * *(const float *)(o + 0xd0);
    out.x = rz * *(const float *)(o + 0xd0) - ry * *(const float *)(o + 0xd4);
    out.y = rx * *(const float *)(o + 0xd4) - rz * *(const float *)(o + 0xcc);
    out.x = out.x + *(const float *)(o + 0xc0);
    out.y = out.y + *(const float *)(o + 0xc4);
    out.z = *(const float *)(o + 0xc8) + out.z;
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
    char *t = (char *)this;
    char *body = *(char **)t;
    if (*(int *)(t + 0x28) == 0) {
        unsigned int flags = *(unsigned int *)(*(int *)(body + 4) + 8);
        if ((flags >> 3 & 2) == 0 && (flags & 2) == 0) {
            float k = *(float *)(body + 0x124);
            out.x = k * *(float *)(body + 0xfc);
            out.y = k * *(float *)(body + 0x100);
            out.z = k * *(float *)(body + 0x104);

            float rx = *(float *)(t + 0x1c);
            float ry = *(float *)(t + 0x20);
            float rz = *(float *)(t + 0x24);
            out.x = *(float *)(t + 0x10) + out.x;
            out.y = *(float *)(t + 0x14) + out.y;
            out.z = *(float *)(t + 0x18) + out.z;

            // STRUCT COPY: the OG moves all three components with INTEGER movs into the temp before
            // calling operator*=, which is what a Vector assignment looks like -- not three float stores.
            Vector w = *(const Vector *)(body + 0x108);
            w *= *(const Matrix *)(body + 0xd8);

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
            Vector *v = (Vector *)((char *)this + 4);
            *v *= (*(cAtomPhysicsBodyV **)this)->GetRotationMat();
            const Vector &p = (*(cAtomPhysicsBodyV **)this)->GetPosition();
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

        f00 = 0;
        zero.x = 0.0f;
        zero.y = 0.0f;
        zero.z = 0.0f;
        *(Vector *)((char *)this + 4) = zero;
        f28 = 1;
        return;
    }

    f00 = *(const int *)init;
    *(Vector *)((char *)this + 4) = *(const Vector *)((const char *)init + 4);
    if (flag != 0) {
        f28 = 1;
        return;
    }
    f28 = ((*(cAtomPhysicsBodyV **)this)->IsMobile(0) == 0);
}
