// Object Motion.cpp -- cObjectList per-frame physics/collision step. PS2 twin ".obj" = "Object Motion.cpp"
// (LR2.MAP), which is DISTINCT from "Object Control.cpp"; one-obj-one-file, so cObjectList's motion-step
// methods live here, NOT in src/object/ObjectControl.cpp.
//
// ANCHORED (LR2.MAP, attested oracle names):
//   * StoreOldPQ__11cObjectListFv                 PS2 0x217d20  -> PC FUN_004e6a00 (this file)
//   * MoveAllObjects__11cObjectListFf             PS2 0x217930  -> PC FUN_004e67c0 (float delta)
//   * PassPositionInfoToCollisionSystem__11cObjectListFv  PS2 0x217e70
//   * RespondToCollisions__11cObjectListFRP14cCollisionInfo PS2 0x217f90 -> PC 0x004e6ad0
//   * UpdateCollObjectPosition__7cObjectFv        PS2 0x217d90  -> PC FUN_004e6a30 (declared in ObjectControl.cpp)
//   * ContactController (cContactForceController)  global @bss PS2 0x3d0670 size 0x665c
// The earlier PC-inferred names for this cluster (cObjectList::PostMove / RenderSetup) were fictions;
// FUN_004e6a00 is the ATTESTED StoreOldPQ (body-confirmed vs the PS2 twin: an identical down-counting
// walk of the active object list calling each object's physics StoreOldPQ). RenderSetup(FUN_004e67c0) is
// really MoveAllObjects(float) -- kept under its old name for now (562B REIMPL; reattribution TODO).
#include "ObjectList.h"

#include "ForceObjects.h"   // cContactForceController
#include "CollisionSystem.h"
#include "MobilePhysics.h"
#include "Object.h"

// THE contact-force controller (PS2 .bss `ContactController` 0x3d0670, 0x665c, Object Motion.cpp). Defining it
// here is what emits, in THIS .obj, its dynamic initializer (PC 0x004e66a0/0x004e66c0), the atexit
// registration (0x004e6780) + teardown thunk (0x004e6790), and the vtable's COMDATs
// cContactForceController::GetObjectSize (0x004e6730) and its ??_G scalar-deleting dtor (0x004e6740) --
// which is why those sit just before MoveAllObjects 0x004e67c0 on PC.
cContactForceController ContactController;   // 0x0067dd40

// Derived per-frame ACTIVE list (built by cObjectList::ValidatePhysicalAndCollidables in Object Control.cpp).
extern unsigned int g_activeCount;    // 0x578c00
extern void       **g_activeList;     // 0x578c04
// Derived per-frame COLLIDABLE list (same builder).
extern unsigned int g_collideCount;   // 0x578bfc
extern void       **g_collideList;    // 0x578c08

// cObject view: PassPositionInfoToCollisionSystem calls each collidable's per-object collision-position
// update. UpdateCollObjectPosition (FUN_004e6a30 = cObject::UpdateCollObjectPosition, PS2 0x217d90) is a
// DIRECT __thiscall (declared-only here; body reconstruction is a separate target -- 111B, 5 vcalls).
struct cCollObject {
    void UpdateCollObjectPosition();   // FUN_004e6a30 [declared-only, direct call]
};

// Placeholder-virtual view of each object's physics body (cObject+0x54 -> cAtomPhysics/cMobilePhysics).
// The motion driver calls its vtable slot 16 (byte 0x40) = cMobilePhysics::StoreOldPQ (0x0042f190);
// modelled virtual so the call emits the OG's `mov edx,[phys]; call [edx+0x40]` vcall (a direct call to
// the non-virtual cMobilePhysics::StoreOldPQ declared in MobilePhysics.h would be the WRONG shape here).
struct cMotionPhysics {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14(); virtual void v15();
    virtual void StoreOldPQ();   // slot 16 (byte 0x40)
};

// Object view: only the physics pointer at +0x54 matters to this method.
struct cMotionObject {
    char            _pad[0x54];  // +0x00 .. +0x53
    cMotionPhysics *physics;     // +0x54
};

// cObjectList::StoreOldPQ()  (OG FUN_004e6a00, 42B; PS2 StoreOldPQ__11cObjectListFv 0x217d20) -- walk the
// per-frame active list and snapshot each object's old position/quaternion via its physics body. Operates
// on the file-scope active-list globals (dead `this`). Down-counting UNSIGNED counter (OG guard = JBE).
void cObjectList::StoreOldPQ()
{
    cMotionObject   **list = (cMotionObject **)g_activeList;
    unsigned int      n    = g_activeCount;   // cached: invariant across the physics call -> OG's `jbe` guard
    for (unsigned int i = 0; i < n; i++) {    // MSVC strength-reduces to walking-ptr + down-counter
        cMotionPhysics *phys = list[i]->physics;
        if (phys != 0)
            phys->StoreOldPQ();
    }
}

// cObjectList::PassPositionInfoToCollisionSystem()  (OG FUN_004e6aa0, 37B; PS2 0x217e70) -- walk the
// per-frame collidable list and push each object's new position/orientation into the collision system via
// its per-object UpdateCollObjectPosition. On PS2 the per-object body is inlined; PC factored it into a
// direct call to cObject::UpdateCollObjectPosition. Reads the file-scope collide-list globals (dead `this`).
// End-pointer loop: `end = list + count` -> `lea edi,[esi+eax*4]`; `p != end` -> cmp/jnz.
void cObjectList::PassPositionInfoToCollisionSystem()
{
    cCollObject **list = (cCollObject **)g_collideList;
    cCollObject **end  = list + g_collideCount;
    for (cCollObject **p = list; p != end; p++)
        (*p)->UpdateCollObjectPosition();
}

// ---- cObject::UpdateCollObjectPosition (OG FUN_004e6a30, 111B; PS2 UpdateCollObjectPosition__7cObjectFv
// 0x217d90) -- the per-object body PassPositionInfo drives. Compute a collision "state code" from the
// object's physics body, then push its current position/orientation into the attached cCollisionObject.
// Views below are fresh/TU-local (they intentionally do NOT disturb the blessed StoreOldPQ/PassPosition
// goldens above). Physics vtable slots: 0=IsActive(int), 1=GetStateCode(), 5=GetPosition()->Vector*,
// 6=GetRotationMat()->Matrix*. Physics fields: owner@+4, collObj@+8, flags@+0xc.
//
// REIMPLEMENTED (NOT byte-DONE): logic-complete, CONTROL-FLOW 100%, but a REGISTER-ALLOC + INSTRUCTION-
// SELECTION floor at reg-norm 73.6%, INVARIANT across all 5 backends (base/pack/pack5/sp5/rtm). The OG
// build reads owner->flags as `mov eax,[esi+4]; add eax,8; mov eax,[eax]` (materialises owner+8, colours
// the owner pointer to EAX); every VC6 backend folds to `mov ecx,[esi+4]; mov eax,[ecx+8]` (colours to
// ECX) -- a one-instruction + whole-block register-colour cascade no source spelling fixes (tried
// folded/two-step-ptr/char*-cast). LEVER banked: owner->flags is UNSIGNED -- `of>>3` must be a LOGICAL
// shift (`shr`); a signed `int of` emitted `sar` (real logic diff, LOGIC 8->4). Arg order confirmed:
// collObj->Update(*GetPosition() [Vector, slot5], *GetRotationMat() [Matrix, slot6], state) -- MSVC
// right-to-left push reproduces the OG `push &state; call slot6; push; call slot5; push` exactly.
struct Vector;   // reference/param-only (Maths.h value types)
struct Matrix;
struct cUpdObj;  // owner (its collision-eligibility flags live @+8)
struct cUpdCollisionObject { void Update(const Vector &pos, const Matrix &rot, const int &state); }; // FUN_004d7ff0

struct cUpdPhysics {
    virtual int     IsActive(int);        // slot 0 (byte 0x00)
    virtual int     GetStateCode();       // slot 1 (byte 0x04)
    virtual void    v2(); virtual void v3(); virtual void v4();
    virtual Vector *GetPosition();        // slot 5 (byte 0x14)
    virtual Matrix *GetRotationMat();     // slot 6 (byte 0x18)
    cUpdObj            *owner;    // +0x04
    cUpdCollisionObject *collObj; // +0x08
    int                 flags;    // +0x0c
};
struct cUpdObj {
    char _pad08[8];
    int  flags;              // +0x08 (collision-eligibility flags)
    char _pad0c[0x54 - 0x0c];
    cUpdPhysics *physics;    // +0x54
    void UpdateCollObjectPosition();   // FUN_004e6a30
};

void cUpdObj::UpdateCollObjectPosition()
{
    cUpdPhysics *phys = physics;
    int state;
    if (phys->flags & 1) {
        state = -2;
    } else {
        if (phys->IsActive(0) != 0) {
            unsigned int of = phys->owner->flags;   // UNSIGNED: `of>>3` must be `shr` not `sar`
            if ((of & 2) | ((of >> 3) & 2)) {
                state = -1;
                goto haveState;
            }
        }
        state = phys->GetStateCode();
    }
haveState:
    phys->collObj->Update(*phys->GetPosition(), *phys->GetRotationMat(), state);
}

static inline void SetCollisionBody(cPhysicsCollInfo &info, cMobilePhysics &body)
{
    info.linearMomentum = &body.m_linMomentum;
    info.angularMomentum = &body.m_angMomentum;
    info.inverseMass = body.m_invMass;
    info.inverseInertia = &body.m_matD8;
    info.restitution = body.m_restitution;
}

// PC 0x004e6ad0, PAL 0x00217f90 (Object Motion.cpp).
int cObjectList::RespondToCollisions(cCollisionInfo *&contacts)
{
    if (!pCollisionSystem)
        return 0;

    int count = pCollisionSystem->FindCollision(contacts);
    cCollisionInfo *contact = contacts;
    for (int remaining = count; remaining > 0; --remaining, ++contact) {
        cAtomPhysics *a = contact->bodyA;
        cAtomPhysics *b = contact->bodyB;
        if (!a->IsMobile(1)) {
            contact->SwapObjects(0, a, b);
            b = a;
            a = contact->bodyA;
        }

        contact->secondHitPoint = *a->GetPosition();
        const Vector &positionB = *b->GetPosition();
        contact->secondHitPoint.x -= positionB.x;
        contact->secondHitPoint.y -= positionB.y;
        contact->secondHitPoint.z -= positionB.z;
        contact->secondHitPoint += contact->hitPoint;
        float depth = contact->dist;
        contact->secondHitPoint.x += depth * contact->normal.x;
        contact->secondHitPoint.y += depth * contact->normal.y;
        contact->secondHitPoint.z += depth * contact->normal.z;
    }

    for (unsigned pass = 0; pass < 2; ++pass) {
        contact = contacts;
        int appliedImpulse = 0;
        for (int remaining = count; remaining > 0; --remaining, ++contact) {
            cAtomPhysics *a = contact->bodyA;
            cAtomPhysics *b = contact->bodyB;
            // The dispatcher put the responsive mobile first. The spine models
            // cMobilePhysics and its cAtomPhysics prefix as separate types.
            cMobilePhysics *mobileA = (cMobilePhysics *)a;
            cMobilePhysics *mobileB = (cMobilePhysics *)b;
            const Vector &rA = contact->hitPoint;
            const Vector &wA = mobileA->m_angVel;
            Vector &velocity = contact->impulse;
            velocity.x = wA.y * rA.z - wA.z * rA.y;
            velocity.y = wA.z * rA.x - wA.x * rA.z;
            velocity.z = wA.x * rA.y - wA.y * rA.x;
            velocity += mobileA->m_vel;
            if (b->IsMobile(0)) {
                const Vector &rB = contact->secondHitPoint;
                const Vector &wB = mobileB->m_angVel;
                Vector velocityB(wB.y * rB.z - wB.z * rB.y,
                                 wB.z * rB.x - wB.x * rB.z,
                                 wB.x * rB.y - wB.y * rB.x);
                velocityB += mobileB->m_vel;
                velocity.x -= velocityB.x;
                velocity.y -= velocityB.y;
                velocity.z -= velocityB.z;
            }

            float normalSpeed = contact->normal.z * velocity.z + contact->normal.y * velocity.y + contact->normal.x * velocity.x;
            if (normalSpeed <= -0.15f) {
                contact->flags = 1;
                a->flags &= ~2;
                b->flags &= ~2;
            } else if (normalSpeed >= 0.3f) {
                contact->flags = 0x10;
            } else {
                contact->flags = 2;
            }

            int preventA = 0;
            if (a->PreventCollisionImpulse(contact))
                preventA = 1;
            int preventB = b->PreventCollisionImpulse(contact);
            if (!preventB && !preventA) {
                a->CollisionEffectCallBack(contact);
                b->CollisionEffectCallBack(contact);
                if (contact->flags == 1) {
                    appliedImpulse = 1;
                    cPhysicsCollInfo infoA;
                    SetCollisionBody(infoA, *mobileA);
                    if (!b->IsMobile(0)) {
                        cCollisionPhysics::MoveEmbeddedObject(mobileA, *contact);
                        infoA.restitution *= b->m_restitution;
                        cCollisionPhysics::TrackCollisionImpulse(infoA, *contact);
                        a->CollisionCallBack(contact, infoA);
                    } else if (!b->IsMobile(1)) {
                        cCollisionPhysics::MoveEmbeddedObject(mobileA, *contact);
                        cPhysicsCollInfo infoB;
                        SetCollisionBody(infoB, *mobileB);
                        cCollisionPhysics::ObjectCollisionImpulse(infoA, infoB, *contact);
                        a->CollisionCallBack(contact, infoA);
                        b->CollisionCallBack(contact, infoB);
                    } else {
                        cCollisionPhysics::MoveEmbeddedMobiles(mobileA, mobileB, *contact);
                        cPhysicsCollInfo infoB;
                        SetCollisionBody(infoB, *mobileB);
                        cCollisionPhysics::ObjectCollisionImpulse(infoA, infoB, *contact);
                        a->CollisionCallBack(contact, infoA);
                        b->CollisionCallBack(contact, infoB);
                        mobileB->m_linMomentum += infoB.v14;
                        mobileB->m_angMomentum += infoB.v20;
                        mobileB->UpdateVelAndw();
                    }
                    mobileA->m_linMomentum += infoA.v14;
                    mobileA->m_angMomentum += infoA.v20;
                    mobileA->UpdateVelAndw();
                    if (a->m_owner->m_objControl & 2)
                        a->m_owner->m_objControl &= ~2;
                    if (b->m_owner->m_objControl & 2)
                        b->m_owner->m_objControl &= ~2;
                }
            } else {
                contact->flags &= 0x40;
            }
        }
        if (!appliedImpulse)
            break;
    }
    return count;
}
