// Bonus Game Pickups.cpp — cBonusPickup object-registry factory. PS2 twin Bonus Game Pickups.cpp. Backend base.

#include "BonusPickups.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
// placement new now comes from CollisionSystem.h (included here); a second definition is C2084.

// cRegisterBonusPickup::MakeGameObj(int, void*)  (OG 0x496450, 0x25 bytes) — allocate a cBonusPickup (0x1c4) and construct from the
// init data; null on alloc fail. Size-collision assignment disambiguated by: object-type tag 0xa (== PS2 objType 0xa00) + cGeneralMobile base ctor + secondary vptr; size 0x1c4 collides with cAwardDisplay (a cGeneralStatic subtype).
void *cRegisterBonusPickup::MakeGameObj(int version, void *initData)
{
    cBonusPickup *obj = (cBonusPickup *)::operator new(0x1c4);
    if (obj != 0)
        // t287: the parameter is a POINTER to sInitGeneralMobile, not a reference to an invented
        // `sInitBonusPickup` -- LR2.MAP's __ct__12cBonusPickupFP18sInitGeneralMobile settles it. The
        // emitted bytes are unchanged (a reference argument is passed as the same pointer value); this
        // row was re-measured after the change and is still byte-identical.
        return new (obj) cBonusPickup((sInitGeneralMobile *)initData);
    return 0;
}

// ---------------------------------------------------------------------------------------------------
// theBonusPickupRegistration's file-scope dynamic initializer  (OG body 0x00496490, 0x1a; jmp thunk
// 0x00496480, 0x5). The FOURTH initializer pair in this compiland -- t286 banked two, t293 found a
// third with a gap map, and this one sat in the last unexplored hole (0x00496475..0x004964b0).
//
// It is the documented **0x1a registration ctor** shape, matched instruction for instruction:
//   68 <str>            push "cBonusPickup"        (0x00549338, READ FROM THE BYTES)
//   b9 <recv>           mov ecx,0x005781f8         (the receiver)
//   e8 -> 0x004bd200    cClassRegistration::cClassRegistration(char *)
//   c7 05 <dst> <vt>    mov [0x005781f8],0x00534530
//   c3
// 5+5+5+10+1 == 0x1a. **ASSERTION THE VEIN MEMORY DEMANDS: dst == recv -- both are 0x005781f8.** Body
// ends `c3` at 0x004964a9, then six 90s before the @88@ thunk at 0x004964b0.
//
// ATTRIBUTION, and BOTH SIGNALS ARE STATED. (1) ORACLE OWNER: LR2.MAP lists `theBonusPickupRegistration
// (object,local)` AND `__vt__20cRegisterBonusPickup (object,global)` in Bonus Game Pickups.cpp -- this
// TU is the repo's split of that compiland. (2) SANDWICH: MakeGameObj 0x00496450 below and
// cBonusPickup's @88@ thunk 0x004964b0 above, both the same OG compiland. Corroboration: the receiver
// 0x005781f8 is READ at 0x0049a53a (a registry walker) and pointed at by 0x00549334, which the oracle
// names `pRegisterBonusPickup`.
//
// ⭐ SIZE CONFIRMED TWO WAYS: LR2.MAP's `.bss theBonusPickupRegistration` is 0x1c = 28 bytes, and
// cClassRegistration is `int m_vt` + `char m_name[0x18]` = 4 + 24 = 28. The oracle's recorded size and
// the modelled type agree exactly.
//
// The separate local struct (rather than giving BonusPickups.h's cRegisterBonusPickup the
// `: cClassRegistration` base clause) follows the byte-matched cRegisterWorldRainReg precedent in
// src/rain/Rain.cpp: it keeps a DONE factory row's type untouched. **The match cannot confirm the
// string or the vtable -- both operands are masked relocs -- so identity rests on the decoded operands,
// the oracle TU and the dst == recv assertion, not on the score.**
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

extern int cRegisterBonusPickup_vt;     // 0x00534530 -- the registry's own vtable; NO SLOTS READ

struct cRegisterBonusPickupReg : cClassRegistration {
    cRegisterBonusPickupReg();
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

inline cRegisterBonusPickupReg::cRegisterBonusPickupReg()
    : cClassRegistration((char *)"cBonusPickup")
{
}

cRegisterBonusPickupReg theBonusPickupRegistration;   // 0x005781f8  [ORACLE NAME]