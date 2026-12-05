// RigidPhysics.cpp — cMobilePhysics (rigid-body mobile physics). PS2 twin: Rigid Physics.cpp (LR2.MAP).
// Started from the AppMainLoop frame-refresh init-walk: FUN_004a3580 calls cMobilePhysics::ResetPhysicsValues
// (FUN_004a6190) once per refresh. Names confirmed from the PS2 body @0x00214550. Backend: TBD.

// App vtable view for the GetApp()->IsEditor() gate (slot 5): canonical cApplication.
#include "Application.h"

// Physics reset countdown (PS2 cMobilePhysics gp-static; PC DAT_00549bb0). Reset to 100 at the start of a
// non-editor frame refresh so the rigid-body solver re-settles for that many steps.
extern int gPhysicsResetFrames;   // DAT_00549bb0

// cMobilePhysics — mobile rigid-body physics. Only the static frame-reset hook is modelled here so far.
#include "MobilePhysics.h"   // cMobilePhysics spine (ResetPhysicsValues = FUN_004a6190)
#include "SurfaceManager.h"
#include "Object.h"
#include <math.h>

extern float g_timeStep5790d4;  // 0x005790d4 PAL cMobilePhysics::DeltaTime
extern float g_physScale579118; // 0x00579118 PAL cMobilePhysics::PhysicsDampingConst
extern float g_gravityMag5790cc; // 0x005790cc PAL cMobilePhysics::AccelDueToGravity

const float cMobilePhysics::MaxPhysicsSpeed = 331.0f;                 // 0x0053537c
float cMobilePhysics::MaxPhysicsAngSpeed = 20.0f * PI;                // 0x005790d8
float cMobilePhysics::MaxPhysicsAngSpeedSq = MaxPhysicsAngSpeed * MaxPhysicsAngSpeed; // 0x00579124
float cMobilePhysics::MaxPhysicsSpeedSq = MaxPhysicsSpeed * MaxPhysicsSpeed;          // 0x005790dc

// PC 0x004a6620, PAL 0x00214a80.
int cMobilePhysics::StandardPreparePhysics()
{
    if (m_parentPhysics)
        return AttachedPreparePhysics();
    Vector *force = &m_accumFC;
    Vector *torque = &m_accum108;
    float damping = g_physScale579118;
    torque->x = damping * m_angMomentum.x;
    torque->y = damping * m_angMomentum.y;
    torque->z = damping * m_angMomentum.z;
    damping = g_physScale579118;
    force->x = damping * m_linMomentum.x;
    force->y = damping * m_linMomentum.y;
    force->z = damping * m_linMomentum.z;
    force->y += g_gravityMag5790cc * m_mass;
    if (m_physFlags & 1) {
        *torque = Vector(0.0f, 0.0f, 0.0f);
        *force = Vector(0.0f, 0.0f, 0.0f);
    }
    return 0;
}

// PC 0x004a6480, PAL 0x002148b0.
void cMobilePhysics::StoreCurrentInvI()
{
    Matrix inverse;
    inverse.TransposedDiagMatMul(m_inertia, m_rotMat);
    m_matD8.GetMatMul(m_rotMat, inverse);
}

// PC 0x004a64c0, PAL 0x002148f0.
void cMobilePhysics::UpdateVelAndw()
{
    float invMass = m_invMass;
    m_vel.x = invMass * m_linMomentum.x;
    m_vel.y = invMass * m_linMomentum.y;
    m_vel.z = invMass * m_linMomentum.z;
    m_angVel = m_angMomentum;
    m_angVel *= m_matD8;

    float vz = m_vel.z;
    float vy = m_vel.y;
    float vx = m_vel.x;
    float speedSquared = vx * vx + vy * vy + vz * vz;
    if (MaxPhysicsSpeedSq < speedSquared) {
        float factor = (float)sqrt(MaxPhysicsSpeedSq / speedSquared);
        m_linMomentum.x *= factor;
        m_linMomentum.y *= factor;
        m_linMomentum.z *= factor;
        m_vel.x *= factor;
        m_vel.y *= factor;
        m_vel.z *= factor;
    }
    float wz = m_angVel.z;
    float wy = m_angVel.y;
    float wx = m_angVel.x;
    speedSquared = wx * wx + wy * wy + wz * wz;
    if (speedSquared <= MaxPhysicsAngSpeedSq)
        return;
    float factor = (float)sqrt(MaxPhysicsAngSpeedSq / speedSquared);
    m_angMomentum.x *= factor;
    m_angMomentum.y *= factor;
    m_angMomentum.z *= factor;
    m_angVel.x *= factor;
    m_angVel.y *= factor;
    m_angVel.z *= factor;
}

// PC 0x004a67b0, PAL 0x00214b50.
int cMobilePhysics::StandardUpdatePhysics()
{
    if (m_parentPhysics)
        return AttachedUpdatePhysics();
    CheckIfObjectCanSleepNow();
    unsigned control = m_owner->m_objControl;
    if ((control & 0x10) || (control & 2) || (m_physFlags & 1))
        return 0;

    float dt = g_timeStep5790d4;
    m_pos.x += dt * m_vel.x;
    m_pos.y += dt * m_vel.y;
    m_pos.z += dt * m_vel.z;
    dt = g_timeStep5790d4;
    m_linMomentum.x += dt * m_accumFC.x;
    m_linMomentum.y += dt * m_accumFC.y;
    m_linMomentum.z += dt * m_accumFC.z;
    dt = g_timeStep5790d4;
    m_angMomentum.x += dt * m_accum108.x;
    m_angMomentum.y += dt * m_accum108.y;
    m_angMomentum.z += dt * m_accum108.z;

    Quaternion spin = {m_angVel.x, m_angVel.y, m_angVel.z, 0.0f};
    spin *= m_quat;
    float halfTime = g_timeStep5790d4 * 0.5f;
    float halfTimeSquared = g_timeStep5790d4 * g_timeStep5790d4 * 0.5f;
    spin.x *= halfTime;
    spin.y *= halfTime;
    spin.z *= halfTime;
    spin.w *= halfTime;
    float accelerationTime = m_invMass * halfTimeSquared;
    m_pos.x += accelerationTime * m_accumFC.x;
    m_pos.y += accelerationTime * m_accumFC.y;
    m_pos.z += accelerationTime * m_accumFC.z;

    Vector angular = m_accum108;
    angular *= m_matD8;
    Quaternion spinChange = {angular.x, angular.y, angular.z, 0.0f};
    spinChange *= m_quat;
    float spinTime = halfTimeSquared * 0.5f;
    spinChange.x *= spinTime;
    spinChange.y *= spinTime;
    spinChange.z *= spinTime;
    spinChange.w *= spinTime;
    m_quat.x += spinChange.x;
    m_quat.y += spinChange.y;
    m_quat.z += spinChange.z;
    m_quat.w += spinChange.w;
    m_quat.x += spin.x;
    m_quat.y += spin.y;
    m_quat.z += spin.z;
    m_quat.w += spin.w;
    m_quat.Normalise();
    m_rotMat = m_quat;
    StoreCurrentInvI();
    UpdateVelAndw();
    return 1;
}

// PC 0x004a6710. Inlined at the start of PAL StandardUpdatePhysics.
void cMobilePhysics::CheckIfObjectCanSleepNow()
{
    if (m_physFlags & 2) {
        float vz = m_vel.z;
        float vy = m_vel.y;
        float vx = m_vel.x;
        if (vx * vx + vy * vy + vz * vz < 0.01f) {
            float wz = m_angVel.z;
            float wy = m_angVel.y;
            float wx = m_angVel.x;
            if (wx * wx + wy * wy + wz * wz < 0.5f) {
                unsigned &control = m_owner->m_objControl;
                if ((control & 2) != 2)
                    control |= 2;
            }
        }
    }
    m_physFlags &= ~2;
}

// PC 0x004a6a60, PAL 0x00215130.
void cMobilePhysics::TryToSleep()
{
    if (vslot2() != 0) {
        float vz = m_vel.z;
        float vy = m_vel.y;
        float vx = m_vel.x;
        if (vx * vx + vy * vy + vz * vz <= 0.2f) {
            float wz = m_angVel.z;
            float wy = m_angVel.y;
            float wx = m_angVel.x;
            float speed = wx * wx + wy * wy + wz * wz;
            if (speed < 5.0f) {
                m_physFlags |= 2;
                return;
            }
            if (speed < 50.0f) {
                Vector noTorque(0.0f, 0.0f, 0.0f);
                m_angMomentum.x *= 0.7f;
                m_angMomentum.y *= 0.7f;
                m_angMomentum.z *= 0.7f;
                m_angVel.x *= 0.5f;
                m_angVel.y *= 0.5f;
                m_angVel.z *= 0.5f;
                m_accum108 = noTorque;
            }
        }
    }
    m_physFlags &= ~2;
}

int cMobilePhysics::AttachedUpdatePhysics()
{
    return 0;
}

int cMobilePhysics::AttachedPreparePhysics()
{
    return 0;
}

// cMobilePhysics::ResetPhysicsValues()  (OG FUN_004a6190, 0x1b bytes; PS2 0x214550) -- outside the editor,
// arm the physics reset countdown. Static (no `this`); GetApp()->IsEditor() gates it.
void cMobilePhysics::ResetPhysicsValues()
{
    if (cApplication::GetApp()->IsEditor() == 0)
        gPhysicsResetFrames = 100;
}

// cAtomPhysics::GetSurfaceProps()  (PC 0x004a6440, PAL 0x00214810).
// PC slot 20 is cSurfaceManager::GetpSurface. PAL calls it through the named pSurfaceManager.
sPhysicalSurfaceProps *cAtomPhysics::GetSurfaceProps()
{
    cSurfaceManagerBase *manager = cSurfaceManagerBase::pSurfaceManager;
    return manager->GetpSurface(f58);
}

// cAtomPhysics::GetSurfacePropsAtPos(sPhysicalSurfaceProps &, const Vector &, float)
// (OG 0x004a6460, 0x19 bytes, ends 0x004a6479)
// The PC build is a passthrough: it hands back this body's own surface properties and **ignores both the
// position and the radius**. Ten instructions, and they add up exactly: 1+1+5+4+5+2+2+1+1+3 = 25 = 0x19.
//
// **ABSENT FROM GHIDRA'S FUNCTION TABLE** -- found by walking the bytes after GetSurfaceProps above.
//
// **`ret 0xc` = THREE STACK ARGUMENTS, AND THE OUT-REFERENCE IS THE FIRST OF THEM.** The frame arithmetic,
// done rather than eyeballed: at entry `[E+4]`=arg0, `[E+8]`=arg1, `[E+0xc]`=arg2; `push esi` and
// `push edi` shift esp by 8, and **the nullary thiscall between them moves esp by nothing**, so the
// `mov edi,[esp+0xc]` reads `[E+4]` = ARG0. That matches the oracle's signature, which puts the
// `sPhysicalSurfaceProps&` first.
//
// **`rep movsd` with ECX=5 is the 0x14 struct assignment** -- the same size the type's own placeholder
// records, so the copy is spelled as a plain assignment and the count falls out of sizeof.
//
// ECX is never touched before the call, so the entry `this` flows straight through to the nullary
// GetSurfaceProps (the 32b/32p lever).
void cAtomPhysics::GetSurfacePropsAtPos(sPhysicalSurfaceProps &out, const Vector &, float)
{
    out = *GetSurfaceProps();
}

// Provider view for the attached source object @this+0xa4 -- MOVED UP 2026-08-20 (declaration only, emits
// nothing) so cMobilePhysics::GetAttachedPos at 0x004a6e00 can use it; it is the lowest-addressed function
// in this group and source order tracks address order under /Gy-.
struct cAttachedProvider {
    // SLOT 0 RETYPED 2026-08-20 from a `void v0()` placeholder by GetOffsetFromParentVelWS, which calls it
    // with a single 0 argument and branches on the result. Same INDEX, so no other dispatch moved (33l).
    virtual int Slot0(int);
    virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void v4() {}
    // SLOT 5 (+0x14) -- RETYPED from a `void v5()` placeholder by cMobilePhysics::SetAttachedPos
    // (0x004a70c0), which subtracts the returned Vector component-wise; GetAttachedPos ADDS it.
    virtual Vector *GetSourcePos();   // slot 5 (+0x14)
    // SLOT 6 (+0x18) -- RETYPED from `void v6()` by GetAttachedPos, which feeds the result straight to
    // Vector::operator*=(const Matrix&). Same slot INDEX in both cases, so no dispatch moved.
    virtual Matrix *GetSourceMat();   // slot 6 (+0x18)
    virtual void *GetSourceQ();   // slot 7 (+0x1c)
    // FIRST DATA MEMBERS ON THIS VIEW (2026-08-20). Until now it was vtable-only. GetOffsetFromParentVelWS
    // reads six floats off it: +0xc0..+0xc8 as the LINEAR velocity and +0xcc..+0xd4 as the ANGULAR one --
    // identified by checking each FMUL/FSUBP pair against the cross-product component it claims to be.
    // The pad only reserves the offsets the bytes force; NO field between +0x04 and +0xc0 is claimed.
    char pad04[0xc0 - 4];
    Vector v;    // +0xc0  linear velocity
    Vector w;    // +0xcc  angular velocity
};

// Function-local static scratch position (@0x00579108, guard byte @0x005790c8): trivial ctor, declared
// dtor whose thunk at 0x004a6eb0 is a BARE `ret`. Same static-local-guard shape as the two below.
struct sAttachedPos { ~sAttachedPos(); char pad[0xc]; };

// cMobilePhysics::GetAttachedPos() const  (OG 0x004a6e00, 0xa8 bytes, ends 0x004a6ea8 then EIGHT `90`)
// Transform this body's attached offset (@+0x7c) out of the attached source object's frame and back into
// world space: copy it to a local, rotate by the source's matrix (provider slot 6), then add the source's
// position (provider slot 5). Result lands in the shared scratch and its address is returned.
//
// **`sub esp,0xc` IS THE LOCAL Vector, AND THE THREE `mov` COPIES IN / THREE `fadd` OUT CONFIRM IT** --
// the copy from +0x7c is three plain dword moves (a whole-Vector assignment), the accumulate is three
// `fld`/`fadd`/`fstp` triples.
//
// **THIS FUNCTION CONFIRMS Maths.h's ADDRESS FOR `Vector::operator*=(const Matrix&)`: it calls 0x004a4e00,
// exactly what that header documents.** SetAttachedPos's tail call is 0x004a4e50 -- a DIFFERENT function,
// so the TU-local `sVecOp::Fn4a4e50` there is right to stay separate.
//
// The OG reloads `[this+0xa4]` for BOTH provider dispatches, and `pop esi` lands in the middle of the
// x87 accumulate -- both transcribed rather than tidied (32f).
Vector *cMobilePhysics::GetAttachedPos() const
{
    Vector v = m_relPos;
    v *= *m_parentPhysics->GetRotationMat();
    const Vector *o = m_parentPhysics->GetPosition();
    v.x += o->x;
    v.y += o->y;
    v.z += o->z;
    static sAttachedPos g;
    *(Vector *)&g = v;
    return (Vector *)&g;
}

// cMobilePhysics::GetRelativeAttachedPos(Vector &)  (OG 0x004a6ec0, 0x33 bytes, ends 0x004a6ef3 then
// THIRTEEN `90`) -- the out-param sibling of GetAttachedPos directly above: same attached offset (@+0x7c),
// same rotation by the attached source object's matrix (provider slot 6), but it stops there. No source
// POSITION is added and no static is touched, so the result is the offset expressed in the source object's
// frame -- which is exactly what the oracle's name says.
//
// **NAMED BY THE ORACLE, NOT BY PC INFERENCE**: LR2.MAP has
// `GetRelativeAttachedPos__14cMobilePhysicsFR6Vector (func,global) found in Rigid Physics.cpp` at PS2
// 0x002157A0, and lists it immediately AFTER cMobilePhysics::GetAttachedPos -- the same neighbour order as
// the PC addresses. `FR6Vector` (no `C`) = a NON-const member taking `Vector&`, and the PC body agrees:
// `ret 4` for the one stack argument, and no `const` on the receiver.
//
// `mov edx,esi` / `mov ecx,esi` are the same out-param pointer reused as the copy destination and then as
// the operator's receiver; only ONE provider dispatch happens here, so there is no reload to transcribe.
void cMobilePhysics::GetRelativeAttachedPos(Vector &out)
{
    out = m_relPos;
    out *= *m_parentPhysics->GetRotationMat();
}

// cMobilePhysics::GetOffsetFromParentVelWS(Vector &, Vector &)  (OG 0x004a6f00, 0xe2 bytes, ends
// 0x004a6fe2 then FOURTEEN `90` -- 0xf0 is the padded STRIDE, not the size)
// World-space velocity of a point offset from the parent body: rotate the offset into world space, then
// v_point = v_linear + w x r. Oracle-named (`GetOffsetFromParentVelWS`, PS2 0x00215800), listed between
// GetRelativeAttachedPos and GetAttachedMat -- exactly the PC order.
//
// **`ret 8` = two reference arguments, and `offset` is the FIRST**: the guard's `push 0` and the slot-0
// dispatch sit before the reads, so `[esp+0x14]`/`[esp+0x18]` are arg0/arg1 respectively.
//
// **THE GUARD IS PROVIDER SLOT 0 CALLED WITH A SINGLE 0.** When it returns false the OG zeroes BOTH a
// local Vector AND the out-param -- the local's three stores are DEAD (nothing reads them), which is what
// a constructed zero Vector assigned out produces.
//
// **THE CROSS PRODUCT IS w x r, NOT r x w**, and each component was verified against its FMUL/FSUBP pair
// rather than assumed: x = r.z*w.y - r.y*w.z, y = r.x*w.z - r.z*w.x, z = r.y*w.x - r.x*w.y.
void cMobilePhysics::GetOffsetFromParentVelWS(Vector &offset, Vector &velWS)
{
    // NOT HOISTED: the OG holds `this` in esi and RE-READS `[esi+0xa4]` at each use, the same pattern
    // 33l/33m transcribed rather than tidied (the 32f rule).
    if (m_parentPhysics->IsMobile(0) == 0) {
        Vector zero(0.0f, 0.0f, 0.0f);
        velWS = zero;
        return;
    }
    Vector r = offset;
    cMobilePhysics *p = m_parentPhysics;
    r *= *p->GetRotationMat();
    // THE CROSS PRODUCT IS COMPUTED AND STORED IN FULL BEFORE THE LINEAR VELOCITY IS ADDED -- the OG keeps
    // all three components on the x87 stack, stores them, and only then folds in `v` (the 33m
    // accumulate-then-copy-out shape). Writing `cross + v` per component in one expression schedules the
    // first `fadd [esi+0xc0]` far too early.
    // SOURCE ORDER x, y, z IS CORRECT AND WAS MEASURED: reordering the stores to the OG's emitted z, x, y
    // made it WORSE (90.1 -> 79.4). The OG's order is a SCHEDULER artifact of keeping cross.x on the x87
    // stack and spilling cross.y, not a source-level reordering -- do not chase it again.
    velWS.x = r.z * p->m_angVel.y - r.y * p->m_angVel.z;
    velWS.y = r.x * p->m_angVel.z - r.z * p->m_angVel.x;
    velWS.z = r.y * p->m_angVel.x - r.x * p->m_angVel.y;
    velWS.x += p->m_vel.x;
    velWS.y += p->m_vel.y;
    velWS.z += p->m_vel.z;
}

// Function-local scratch matrix (@0x005790e0): trivial ctor, non-trivial dtor -> its only init glue is the
// MSVC6 static-local guard byte (@0x0057911c) that atexit-registers the dtor thunk (@0x004a7030) exactly once.
struct sAttachedMat { ~sAttachedMat(); void BuildFromQ(void *q); char pad[0x40]; };   // BuildFromQ = 0x004a4d30

// cMobilePhysics::GetAttachedMat() const  (OG 0x004a6ff0, 0x3f bytes) -- rebuild the shared scratch matrix from
// this body's attached quaternion (GetAttachedQ) and return it; the static's dtor is lazily atexit-registered.
Matrix *cMobilePhysics::GetAttachedMat() const
{
    static sAttachedMat g;
    g.BuildFromQ(GetAttachedQ());
    return (Matrix *)&g;
}

// (cAttachedProvider is declared above, before GetAttachedPos -- the lowest-addressed user of it.)

// Function-local scratch types for SetAttachedPos below. sPosMat is the 0x24 (3x3) matrix built by
// 0x004a4d30 -- the SAME callee sAttachedMat::BuildFromQ uses, but this one is a PLAIN STACK LOCAL with no
// dtor (the OG's epilogue is `pop`/`pop`/`add esp,0x24`/`ret 4`, with no destructor call), so it must not
// reuse sAttachedMat. sVecOp is the Vector-side operator at 0x004a4e50 -- UNROWED AND UNNAMED; it is NOT
// Maths.h's `Vector::operator*=(const Matrix&)`, which that header addresses at 0x004a4e00.
struct sPosMat { void BuildFromQ(const void *q); char pad[0x24]; };   // BuildFromQ = 0x004a4d30
struct sVecOp  { void Fn4a4e50(const void *m); };                     // 0x004a4e50, thiscall on a Vector
// Function-local static scratch quaternion (@0x00579130): trivial ctor / non-trivial dtor; Fn4a5500 = 0x004a5500.
struct sAttachedQ { ~sAttachedQ(); void Fn4a5500(void *arg); int q[4]; };

// cMobilePhysics::GetAttachedQ() const  (OG 0x004a7040, 0x6c bytes) -- copy the attached source object's
// quaternion (provider slot 7) into the shared scratch quaternion, post-process it (Fn4a5500 with this+0x88),
// and return it; the static's dtor is lazily atexit-registered on first call.
Quaternion *cMobilePhysics::GetAttachedQ() const
{
    static sAttachedQ g;
    int *q = (int *)m_parentPhysics->GetQuaternion();
    void *arg = (void *)&m_relQuat;
    g.q[0] = q[0];
    g.q[1] = q[1];
    g.q[2] = q[2];
    g.q[3] = q[3];
    g.Fn4a5500(arg);
    return (Quaternion *)&g;
}

// cMobilePhysics::SetAttachedPos(const Vector&)  (OG 0x004a70c0, 0x6c bytes, then ONE `90`) -- store the
// world position into this body's attached-position slot (@+0x7c), rebase it to the attached source object's
// own position, then rotate the offset into that object's frame.
//
// **`sub esp,0x24` + `ret 4` = THISCALL WITH ONE STACK ARGUMENT**, matching MobilePhysics.h's declaration.
// The 0x24 frame is exactly the matrix local -- no other locals exist.
//
// **THE 0x24 STACK LOCAL IS A MATRIX AND THE CALLEE PROVES IT**: `push <slot-7 result>` / `lea ecx,[esp+0xc]`
// / `call 0x004a4d30` is Matrix::operator=(const Quaternion&), the same callee GetAttachedMat's scratch uses,
// and Maths.h's Matrix is 3x3 row-major = 0x24. Size and callee corroborate.
//
// **THE PROVIDER IS DISPATCHED TWICE AND THE OG RELOADS `[this+0xa4]` BOTH TIMES** -- two separate
// `mov ecx,[edi+0xa4]` / `mov <r>,[ecx]` pairs, not one cached pointer. Transcribed as two reads (32f).
//
// The three `fld`/`fsub`/`fstp` triples are a component-wise subtract on the Vector at +0x7c; the initial
// copy of the argument is three plain dword moves, so it is a whole-Vector assignment, not float arithmetic.
// Both maths callees are __thiscall and clean their own argument, which keeps esp balanced across the pair.
void cMobilePhysics::SetAttachedPos(const Vector &p)
{
    Vector *v = &m_relPos;
    *v = p;
    const Vector *o = m_parentPhysics->GetPosition();
    v->x -= o->x;
    v->y -= o->y;
    v->z -= o->z;
    sPosMat m;
    m.BuildFromQ(m_parentPhysics->GetQuaternion());
    ((sVecOp *)v)->Fn4a4e50(&m);
}

// cMobilePhysics::SetAttachedQ(const Quaternion&)  (OG 0x004a7130, 0x58 bytes) -- store the CONJUGATE of the
// attached source object's quaternion into this body's attached-Q slot (@+0x88): copy the 4 components (integer
// movs), negate x/y/z (FCHS), keep w, then post-process via Fn4a5500 with the passed quaternion.
void cMobilePhysics::SetAttachedQ(const Quaternion &q)
{
    int *src = (int *)m_parentPhysics->GetQuaternion();
    float *dst = (float *)&m_relQuat;
    int *cur = (int *)dst;
    cur[0] = src[0];
    cur[1] = src[1];
    cur[2] = src[2];
    cur[3] = src[3];
    dst[0] = -dst[0];
    dst[1] = -dst[1];
    dst[2] = -dst[2];
    ((int *)dst)[3] = ((int *)dst)[3];
    ((sAttachedQ *)dst)->Fn4a5500((void *)&q);
}
