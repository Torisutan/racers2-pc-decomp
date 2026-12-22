// Force Objects.cpp - cContactForceController. PS2 twin Force Objects.cpp / cContactForceController. Backend base.

#include "ForceObjects.h"
#include "Maths.h"   // Vector -- the contact triple and the zeroed triple both move as whole Vectors
#include "MobilePhysics.h"   // cAtomPhysics::StoreSpecialContact (slot 14) -- the contacted bodies
#include "MathsConstants.h"
#include "ClassRegistration.h"   // cClassRegistration -- the two registration objects at the end

// cContactForceController::ClearAll()  (OG 0x004fbe50, 0xb bytes; PS2 0x002138b0) — reset the active-contact
// count @+0x6658 to 0. Body-confirmed vs PS2 0x2138b0. Found via tools/worklist.py.
void cContactForceController::ClearAll()
{
    m_count = 0;
}

// cContactForceController::AddContacts(cCollisionInfo*, int)  (OG 0x004fbe60, 0xec; PS2
// AddContacts__23cContactForceControllerFP14cCollisionInfoi @0x2138c0) -- consume a run of `count`
// collision records and turn the ones that want a force response into contact-force records.
//
// Per record, keyed off the flag word @+0x48: bit 0x40 skips it entirely; bit 0x20 means "just notify both
// bodies" (a virtual call on each, slot 14); otherwise bit 0x02 claims the next free force record. The bank
// is capped at 0x80 -- and note the cap check RETURNS from the whole function rather than breaking the loop,
// so a full bank drops every remaining record too.
void cContactForceController::AddContacts(cCollisionInfo *info, int count)
{
    for (int i = 0; i < count; i++) {
        if (info[i].flags & 0x40)
            continue;
        cAtomPhysics *a = info[i].bodyA;
        cAtomPhysics *b = info[i].bodyB;
        if (info[i].flags & 0x20) {
            a->StoreSpecialContact(&info[i]);
            b->StoreSpecialContact(&info[i]);
        } else if (info[i].flags & 2) {
            if (m_count >= 0x80)
                return;
            cForceContact *rec = &m_records[m_count++];
            rec->SetupContactPoints(&info[i]);
            rec->normal = info[i].normal;
            rec->m_force = Vector(0.0f, 0.0f, 0.0f);
        }
    }
}

// cForceContact::PreparePhysics()  (OG 0x004fba30, 0x7f bytes; PS2 0x00213450) -- unless both bodies sleep, cache
// what UpdatePhysics needs of the two contact points and the mass matrix, and start from no force.
int cForceContact::PreparePhysics()
{
    if (ForceObjectIsSleeping())
        return 0;
    for (int i = 0; i < 2; i++) {
        pts[i].CacheWorldRelPos();
        pts[i].CacheAccelVec();
    }
    CacheMassMatrix(0);
    m_bc = 1;
    m_force = Vector(0.0f, 0.0f, 0.0f);
    return 0;
}

// cContactForceController::PreparePhysics()  (OG 0x004fbf50, 0x37 bytes; PS2 0x002139e0)
int cContactForceController::PreparePhysics()
{
    for (int i = 0; i < m_count; i++)
        m_records[i].PreparePhysics();
    return 0;
}

// cContactForceController::UpdatePhysics()  (OG 0x004fbf90, 0x37 bytes; PS2 0x00213a50)
int cContactForceController::UpdatePhysics()
{
    for (int i = 0; i < m_count; i++)
        m_records[i].UpdatePhysics();
    return 0;
}

// The two registration objects at the end of this TU (load-time initializers 0x004fbfe0 / 0x004fc010).
// Their vtables 0x00537208 / 0x00537218 hold the shared return-0 stub 0x004038f0 in the MakeGameObj slot.
// Class names from the registered strings; gRegisterX object names are LR2.MAP's (owner ruling 21.12).
struct cRegisterForceSpring : cClassRegistration {
    cRegisterForceSpring() : cClassRegistration((char *)"cForceSpring") {}
    void *MakeGameObj(int version, void *initData) { return 0; }
};
cRegisterForceSpring gRegisterForceSpring;       // 0x006f99b0

struct cRegisterForceUniJoint : cClassRegistration {
    cRegisterForceUniJoint() : cClassRegistration((char *)"cForceUniJoint") {}
    void *MakeGameObj(int version, void *initData) { return 0; }
};
cRegisterForceUniJoint gRegisterForceUniJoint;   // 0x006f9990
