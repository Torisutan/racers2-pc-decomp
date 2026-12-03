// Stomper Mech.cpp - cLegoStomperMech. PS2 twin Stomper Mech.cpp / cLegoStomperMech. Anchored by GetObjectSize = `mov eax,0x31c; ret`
// (unique @0x00491aa0, single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef STOMPERMECH_H
#define STOMPERMECH_H

#include "Skeleton.h"   // cSkeleton spine -- the real base ShutDownObject (0x004c2280)

struct sInitLegoStomperMech;

// ShutDownObject callees (declared-only, reloc-masked): un-shadow the mech's render object (@+0x48) and the
// cSkeleton base teardown (cLegoStomperMech is cSkeleton-derived).
#include "RenderObject.h"   // cRenderObject (SetShadowable 0x004aa260, PS2-attested)   // 0x004aa260 cRenderObject::SetShadowable

struct cLegoStomperMech {
    cLegoStomperMech(sInitLegoStomperMech &init); // 0x00491a60 [declared-only ctor; masked reloc]
    int  GetObjectSize();   // 0x00491aa0 (PS2 cLegoStomperMech::GetObjectSize) -- return 0x31c
    void ShutDownObject();       // 0x00493240 (slot 7) un-shadow render obj @+0x48 + cSkeleton base teardown
    int  UpdateObject(float dt);  // 0x00493260 (slot 6) advance the stomp cycle + camera shake
};

// cRegisterLegoStomperMech — object-registry factory for cLegoStomperMech (PS2 cRegisterLegoStomperMech, Stomper Mech.cpp).
// The cClassRegistration BASE is proved by the file-scope initialiser at 0x004933d0: it pushes the string
// at 0x00549194 ("cLegoStomperMech"), sets ecx to the global 0x005773d8, calls the shared base ctor
// 0x004bd200, and stores the registry vtable 0x00534290 at +0.
#include "ClassRegistration.h"
struct cRegisterLegoStomperMech : cClassRegistration {
    cRegisterLegoStomperMech();                       // 0x004933d0  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x004933f0  new(0x31c) + cLegoStomperMech ctor
};

#endif // STOMPERMECH_H
