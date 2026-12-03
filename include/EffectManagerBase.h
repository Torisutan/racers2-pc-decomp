#ifndef LR2_EFFECTMANAGERBASE_H
#define LR2_EFFECTMANAGERBASE_H

#include "Object.h"   // cObject spine -- the real base methods (InitialiseObject 0x004a2f10 / ShutDownObject 0x004a2fe0)

// [inferred] placeholder-virtual VIEWS shared by the effect-manager family (Effects Manager.cpp,
// Rain.cpp, Snow.cpp). NOT IN ORACLE (vtable-index views of real engine classes), so [inferred].
// Only the slots the managers actually vcall are pinned; the rest are dummy padding so each real
// call's slot INDEX stays exact. Unified 2026-07-18 (was defined 3x, one per effect header).

// cObjectG — the managers' minimal cObject game-object base. InitialiseObject@4, UpdateObject@6,
// ShutDownObject@7, Render@12; baseShutDown is the non-virtual cObject teardown (FUN_004a2fe0).
// (Fullest view: Rain/Snow only vcall through slot 7, so the extra slots 8..12 are inert for them.)
struct cObjectG {
    virtual ~cObjectG();            // slot 0
    virtual void gv1(); virtual void gv2(); virtual void gv3();
    virtual void InitialiseObject();          // slot 4
    virtual void gv5();
    virtual int  UpdateObject(float dt);      // slot 6
    virtual void ShutDownObject();            // slot 7
    virtual void gv8(); virtual void gv9(); virtual void gv10(); virtual void gv11();
    virtual void Render();                    // slot 12
};

// cEffectChild — a per-camera sub-effect as the manager vcalls it: Update@1, Render@2, Shutdown@4.
// The non-virtual inline dtor reproduces the `delete child` teardown (vptr-reset + operator delete)
// used by cWorldRainManager/cWorldSnowManager::ShutDownObject; it is inert for the effects manager,
// which frees carSmoke via an explicit `::operator delete` (no dtor call).
struct cEffectChild {
    virtual void ev0();             // slot 0
    virtual void Update();          // slot 1 (vtable +0x04)
    virtual void Render();          // slot 2 (vtable +0x08)
    virtual void ev3();             // slot 3
    virtual void Shutdown();        // slot 4 (vtable +0x10)
    ~cEffectChild() {}              // non-virtual: `delete` inlines vptr-reset + operator delete
};

#endif // LR2_EFFECTMANAGERBASE_H
