#ifndef LR2_BASEFORCEOBJECTS_H
#define LR2_BASEFORCEOBJECTS_H

// Base Force Objects.cpp — cPassiveForceObject / cReactiveForceObject: the base physics force-applier objects
// (each holds up to 2 contact records @this+4, stride 0x2c). PS2 oracle: Base Force Objects.cpp. PC cluster
// ~0x004cd7c0-0x004cdf00.
// cMaterialPoint — a contact record (0x2c bytes). The ctor zero-inits the first four dwords and sets the
// +0x28 "active" flag; Initialise finishes setup. Only the ctor-touched fields are modeled.
// The init descriptor both Initialise and InitialiseWR take. PARAMETER TYPE IS ORACLE-ATTESTED --
// LR2.MAP demangles Initialise__14cMaterialPointFP18sInitMaterialPoint and
// InitialiseWR__14cMaterialPointFP18sInitMaterialPointi -- but nothing in this tree reads a field of
// it yet, so it stays OPAQUE. (Initialise took `void *` here until 2026-09-03; the oracle names the
// type, and a wrong parameter type is a different mangled symbol.)
struct sInitMaterialPoint;

struct cMaterialPoint {
    int  f00, f04, f08, f0c;         // +0x00..+0x0f  (zeroed); f00 is the cAtomPhysics body pointer
                                     // and f04..f0c are a Vector -- see MaterialPoint.cpp.
    char pad10[0x28 - 0x10];         // +0x10..+0x27
    int  f28;                        // +0x28  (set to 1); record ends at 0x2c
    void Initialise(sInitMaterialPoint *init);     // 0x004cde00 (PS2 cMaterialPoint::Initialise)
    // 0x004cdd70 -- ADDITIVE, non-virtual, layout-inert. NAME AND SIGNATURE ORACLE-ATTESTED:
    // InitialiseWR__14cMaterialPointFP18sInitMaterialPointi (Material Point.cpp), which sits
    // IMMEDIATELY BEFORE Initialise in BOTH binaries (PS2 0x00213c10 then 0x00213ca0; PC 0x004cdd70
    // then 0x004cde00) and is the only cMaterialPoint method taking (descriptor*, int) -- exactly the
    // two-argument `(init, 0)` call Initialise makes. [declared-only]
    void InitialiseWR(sInitMaterialPoint *init, int flag);   // 0x004cdd70
    void GetWorldVel(struct Vector &out) const;   // 0x004cdf10 (PS2 0x213ec0)
    // 0x004ce1c0 (PS2 GetWorldAcceleration__14cMaterialPointFR6Vector @0x2140b0). NOT const --
    // the mangling has no C before the F, unlike GetWorldVel above.
    void GetWorldAcceleration(struct Vector &out);
};

extern int vt_cPassiveForceObject;   // 0x00531adc

struct cPassiveForceObject {
    void          *vtable;           // +0x00
    cMaterialPoint pts[2];           // +0x04..+0x5b  (2 contact records, stride 0x2c)
    int            f5c, f60, f64;    // +0x5c..+0x67  (zeroed)
    cPassiveForceObject();           // 0x004cd7c0
    int ForceObjectIsSleeping();   // 0x004cd820 (PS2 0x212410) -- both contact bodies asleep?
    // Push this object's stored force (@+0x5c) into both contacted bodies as linear force + torque.
    // `flip` negates it, as does being the SECOND contact. PS2 ApplyForce__19cPassiveForceObjectFi.
    void ApplyForce(int flip);     // 0x004cd910
    // 0x004cdb00 (PS2 SetupContactPoints__19cPassiveForceObjectFP14cCollisionInfo) -- declared-only.
    void SetupContactPoints(struct cCollisionInfo *info);
};

// cReactiveForceObject — cPassiveForceObject plus a world transform at +0x68 (which is exactly where the
// base ends, +0x64 being its last dword). Declared WITHOUT the matrix field: the only method reconstructed
// so far reaches it by cast, so laying the field out would assert a size this TU has not verified.
struct Vector;
struct cReactiveForceObject : cPassiveForceObject {
    // out = the world-space force whose acceleration along `dir` matches `accel` along `dir`.
    // PS2 GetWorldForceToProduceAccelerationInDirection__20cReactiveForceObjectFR6VectorRC6VectorRC6Vector.
    void GetWorldForceToProduceAccelerationInDirection(Vector &out, const Vector &accel,
                                                       const Vector &dir);   // 0x004cdc60
};

#endif // LR2_BASEFORCEOBJECTS_H
