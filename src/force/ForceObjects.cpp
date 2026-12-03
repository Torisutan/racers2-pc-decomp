// Force Objects.cpp - cContactForceController. PS2 twin Force Objects.cpp / cContactForceController. Backend base.

#include "ForceObjects.h"
#include "Maths.h"   // Vector -- the contact triple and the zeroed triple both move as whole Vectors
#include "MobilePhysics.h"   // cAtomPhysics::StoreSpecialContact (slot 14) -- the contacted bodies
#include "Object.h"  // cObject::RealDtor -- the base destructor this one chains to

void operator delete(void *p);   // 0x004a41b0

// cContactForceController::GetObjectSize()  (OG 0x004e6730; PS2 cContactForceController::GetObjectSize) -- the object size.
int cContactForceController::GetObjectSize()
{
    return 0x665c;
}

// cContactForceController::ClearAll()  (OG 0x004fbe50, 0xb bytes; PS2 0x002138b0) — reset the active-contact
// count @+0x6658 to 0. Body-confirmed vs PS2 0x2138b0. Found via tools/worklist.py.
void cContactForceController::ClearAll()
{
    *(int *)((char *)this + 0x6658) = 0;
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
    int i = 0;
    if (count > 0) {
        do {
            unsigned short flags = info[i].flags;
            if ((flags & 0x40) == 0) {
                cAtomPhysics *a = info[i].bodyA;
                cAtomPhysics *b = info[i].bodyB;
                // The OG's `test al,32 / jz` FALLS THROUGH into the notify path, so that is the source's
                // `if` body -- the twin's rendering has the arms the other way round.
                if ((flags & 0x20) != 0) {
                    a->StoreSpecialContact(&info[i]);
                    b->StoreSpecialContact(&info[i]);
                } else if ((flags & 2) != 0) {
                    int n = m_count;
                    if (n >= 0x80)    // the OG tests `cmp ecx,128 / jge`, not `> 0x7f`
                        return;
                    // Record pointer FIRST, then bump the count: that leaves `n` dead after the store, so
                    // the OG's `inc ecx` is emitted instead of a preserving `lea edx,[ecx+1]`.
                    cContactForceRecord *rec = &m_records[n];
                    m_count = n + 1;
                    rec->SetupContactPoints(&info[i]);
                    // Whole-Vector moves: the OG builds the zero triple in a stack temp and copies it out,
                    // which is what the 16-byte frame is for (the spilled loop counter plus a Vector).
                    *(Vector *)&rec->cx = *(Vector *)&info[i].cx;
                    *(Vector *)&rec->f5c = Vector(0.0f, 0.0f, 0.0f);
                }
            }
            i++;
        } while (i < count);
    }
}

// cContactForceController::~cContactForceController() [scalar deleting destructor]
// (OG 0x004e6740, 0x39 bytes; PS2 0x00213ac0)
//
// The OG is ONE function: the real destructor is INLINED into the ??_G thunk, unlike
// cCheckPointSupervisor 0x004bc020/0x004bc000 where the two are separate. What MSVC generated from a
// virtual destructor is, element by element, nothing but a vptr restore -- an EMPTY virtual dtor on
// cPassiveForceObject -- so the whole array teardown collapses to a reverse walk storing
// &vt_cPassiveForceObject (0x00531adc) into each record's +0x00. This tree already models that vptr as
// a PLAIN FIELD (BaseForceObjects.h `void *vtable`), so the loop is written out rather than generated:
// giving these classes real virtual destructors would change the layout of a shared spine header to
// serve one TU.
//
// NOTE the controller's OWN vptr store is ABSENT from the OG and is not written here either -- it would
// be dead, because cObject::~cObject (0x004a2ed0) immediately overwrites [this] with the cObject vtable.
//
// The loop runs 0x80 times from +0x6658 downward: 0x6658 - 0x80*0xcc == 0x58, exactly the array base.
void *cContactForceController::ScalarDeletingDtor(char flags)
{
    int i = 0x80;                                        // mov ecx,128 -- BEFORE the lea
    cContactForceRecord *p = (cContactForceRecord *)((char *)this + 0x6658);
    do {
        p = (cContactForceRecord *)((char *)p - 0xcc);   // sub eax,204
        --i;                                             // dec ecx
        p->vtable = (void *)&vt_cPassiveForceObject;     // mov [eax],offset vt
    } while (i != 0);
    ((cObject *)this)->RealDtor();                       // cObject::~ 0x004a2ed0
    if (flags & 1) operator delete(this);
    return this;
}
