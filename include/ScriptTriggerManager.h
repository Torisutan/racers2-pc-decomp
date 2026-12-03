#ifndef LR2_SCRIPTTRIGGERMANAGER_H
#define LR2_SCRIPTTRIGGERMANAGER_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Script Trigger Manager.cpp — cTriggerManager (Meyers singleton; force-feedback + trigger overlays/particles).
// PS2 twin Script Trigger Manager.cpp / cTriggerManager. cObject-derived. Canonical home for the cTriggerManager
// struct (was a local declared-only view in ScriptedEventList.cpp — now included from there). Backend base.

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopObjectSounds (slot 16) — ShutDownObject
#include "Particles.h"        // gParticleManager (0x0067a318) + FreeParticle (0x004bd590)

// ShutDownObject / SetFFEffectEnabled callees (uniquely-named declared-only views, reloc-masked).
#include "Overlay.h"   // cOverlay::Free 0x004b2e00 / SetVisibility 0x004b2e20
                       // (the former cTMOverlay view; its `SetVisible` was an inferred name)

// The force-feedback sub-object @cTriggerManager+0x78: slot 13 enables / slot 14 disables the effect.
struct cTMFFSub {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void v4() {}  virtual void v5() {}  virtual void v6() {}
    // slot 7 (+0x1c) -- RESOLVED 2026-08-14 from cTriggerManager::SetFFSoundPitch 0x0047e7c0, which is
    // nothing but `this->ffSub->SetPitch(pitch)`. Naming a placeholder virtual is layout-inert.
    virtual void SetPitch(float pitch);
    virtual void v8() {}  virtual void v9() {}  virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void EnableEffect();   // slot 13 (+0x34)
    virtual void DisableEffect();                      // slot 14 (+0x38)
};
extern cRenderer *gpRenderer;                               // 0x00549dfc gpRenderer

// Placeholder-virtual view of cTriggerManager's cObject-derived vtable — the slots the singleton bootstrap
// (Instance) and teardown (Delete) vcall are pinned: slot 0 scalar-dtor, slot 4 InitialiseObject, slot 7 ShutDown.
struct cTMVtblView {
    virtual void ScalarDtor(char flags);   // slot 0 (+0x00)
    virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void InitialiseObject();       // slot 4 (+0x10)
    virtual void v5() {} virtual void v6() {}
    virtual void ShutDownObject();         // slot 7 (+0x1c)
};

struct cTriggerManager {
    cTriggerManager();                      // FUN_0047e2f0 [declared-only default ctor; masked reloc]
    static cTriggerManager *Instance();     // FUN_0047e360 Meyers singleton
    static void Delete();                   // FUN_0047e3b0 (static) shut down + scalar-delete the singleton, null it
    void SetFFEffectEnabled(int enabled);   // FUN_0047e770 thiscall [declared-only]
    void SetFFSoundPitch(float pitch);      // 0x0047e7c0 thiscall [declared-only]
    // 0x0047e680 (vtable slot 6; PS2 UpdateObject__15cTriggerManagerFf 0x2d9c30) -- advance the trigger
    // ripple: accumulate dt into +0x64, drive a sine off it, fold the |result| into the +0x68 phase wrapped
    // to [0,1), then scroll the three trigger overlays (+0x6c..+0x74) a third of a cycle apart. Returns 1.
    int  UpdateObject(float dt);            // 0x0047e680
    void ShutDownObject();       // 0x0047e620 (slot 7) base + free 3 overlays + stop sounds + unload texture + free particle
    void  RealDtor();                    // 0x0047e350 ~cTriggerManager (restore vtable 0x005331f0 + cObject base dtor)
    void  BaseDtor();                    // 0x004a2ed0 cObject::~cObject (declared-only; masked reloc)
    void *ScalarDeletingDtor(char flags); // 0x0047e330 ??_G scalar deleting dtor (vtable slot 0)
};

extern cTriggerManager *g_triggerManager;   // 0x00572d08 (the singleton)

#endif // LR2_SCRIPTTRIGGERMANAGER_H
