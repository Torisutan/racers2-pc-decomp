#ifndef LR2_BONUSPICKUPS_H
#define LR2_BONUSPICKUPS_H

// Bonus Game Pickups.cpp — cBonusPickup object-registry factory (PS2 twin Bonus Game Pickups.cpp / cRegisterBonusPickup). Object size 0x1c4; assigned
// via ctor disambiguation: object-type tag 0xa (== PS2 objType 0xa00) + cGeneralMobile base ctor + secondary vptr; size 0x1c4 collides with cAwardDisplay (a cGeneralStatic subtype). Backend base.
#include "BonusGamePickups.h"   // cBonusPickup spine (full layout + ctor)
struct cRegisterBonusPickup {
    void *MakeGameObj(int version, void *initData);   // 0x496450  new(0x1c4) + cBonusPickup ctor
};

// The registry's compiler-emitted vtable: an address claim only (reloc_target_check); no slots read.
extern int cRegisterBonusPickup_vt;     // 0x00534530

#endif // LR2_BONUSPICKUPS_H