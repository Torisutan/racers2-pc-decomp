// Award Display.cpp - cAwardDisplay. PS2 twin Award Display.cpp / cAwardDisplay. Anchored by GetObjectSize = `mov eax,0x1c4; ret`
// (unique @0x004391b0, single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef AWARDDISPLAY_H
#define AWARDDISPLAY_H

#include "LegoBricks.h"   // cGeneralStatic spine -- the real base teardown (PC 0x004bcef0, PS2 0x00303170)

#include "Models.h"   // cModelTracker + the attested global gModelTracker @0x00579168

#include "RenderObject.h"   // cRenderObject::m_model (+0x08) -- the host slot the award model is handed to

// 04.12.2026: a real cGeneralStatic subclass (base subobject 0xb4, asserted in LegoBricks.h); own data from the
// InitialiseObject / ShutDownObject / UpdateObject / IsAwardOn bodies, names [inferred]. Size 0x1c4 = GetObjectSize.
struct cAwardDisplay : cGeneralStatic {
    char   m_modelName[0x80];       // +0x0b4  base model file name (cModel::Read, restored on ShutDown)
    char   m_awardModelName[0x80];  // +0x134  "award earned" model file name
    cModel *m_model;                // +0x1b4  loaded from m_modelName
    cModel *m_awardModel;           // +0x1b8  loaded from m_awardModelName; swapped into the render object when on
    int    m_awardKind;             // +0x1bc  IsAwardOn selector: 0-3 race brick, 4-6 hidden brick, 7 car upgrade
    int    m_shown;                 // +0x1c0  latched once the award model has been swapped in

    // 0x004391e0 (slot 4; PS2 InitialiseObject__13cAwardDisplayFv 0x294630) -- unless flagged out (+0x8 bit
    // 23), load the two award models named at +0xb4 and +0x134 via cModel::Read; then the cGeneralStatic
    // base init; then, if the award is already on, latch it shown and hand the award model to its host.
    void InitialiseObject();
    void ShutDownObject();       // 0x00439250 (PS2 ShutDownObject__13cAwardDisplayFv, slot 7)
    int GetObjectSize();   // 0x004391b0 (PS2 cAwardDisplay::GetObjectSize) -- return 0x1c4
    int UpdateObject(float dt);  // 0x00439290 (PS2 0x294710, slot 6) latch the award-shown model into its host
    int IsAwardOn();             // 0x004392d0 (declared-only; award-active predicate)
};
typedef char _chk_cAwardDisplay_size[(sizeof(cAwardDisplay) == 0x1c4) ? 1 : -1];

#endif // AWARDDISPLAY_H
