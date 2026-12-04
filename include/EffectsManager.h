// Effects Manager.cpp — cEffectsManager (top-level in-race effects manager). PC vtable 0x00532c88, size 0x8c.
// Owns 13 sub-effects at fixed offsets +0x58..+0x88 (see effects-manager-family memory). UpdateObject ticks
// each: the cEffectRenderer subclasses via their virtual slot 1 (Update); the others via a direct Update call.

#ifndef EFFECTSMANAGER_H
#define EFFECTSMANAGER_H

// cObjectG (manager base) + cEffectChild (sub-effect view): shared spine (Update@1, Render@2, Shutdown@4).
#include "EffectManagerBase.h"

// The non-cEffectRenderer sub-effects, ticked/rendered/torn down via direct (non-virtual) calls.
#include "Wind.h"   // cEffectWind spine (Update @0x0047b260)
// TODO(collapse): cExplosionMgrE is a DUPLICATE VIEW of the canonical cExplosionManager in Explosion.h --
// same addresses (Update 0x00473bf0, Render 0x00473c60) and that header already declares the ctor 0x004731f0.
// Folding this view into the canonical type is metric-POSITIVE (drops duplicate externals) and codegen-neutral
// (every call here is a masked reloc), but it retitles externals in three already-blessed functions, so it
// belongs in its own pass rather than inside a TU tick.
struct cExplosionMgrE { void Update(); void Render(); void ShutDown();     // 73bf0 / 73c60 / 73c80
                        cExplosionMgrE(); void Initialise(); };            // 4731f0 / 473250
struct cCamShaker     { void Update(float dt); void ShutDown();            // 46fb50 / 79030
                        // The shake-record count @+0x680; the ctor (inlined at the single construction site
                        // in InitialiseObject) only clears it. cEffectCameraShaker::Initialise compiled to an
                        // EMPTY body on PC and was ICF-FOLDED onto the shared empty stub at 0x00479030 --
                        // which is why CheckPoint.h and ControlGeneric.h both point other names at that same
                        // address. It is called for its (absent) effect; the call itself is what must match.
                        char pad0[0x680];   // 0x20 shake records @stride 0x34 (see CameraShaker.h)
                        int  count680;      // +0x680 live shake count
                        inline cCamShaker() { count680 = 0; }
                        void Initialise(); };                              // 479030 (ICF-folded empty stub)
// TODO(promote): cEffectGeyser and cFireWorkManager are the CANONICAL types but are declared .cpp-LOCAL in
// src/geyser/Geyser.cpp and src/firework/FireWorks.cpp, so these E-views exist only because this TU cannot
// reach them. Promoting both to headers would let the ctor/Initialise externals below carry their real
// mangled names; until then they are view-named. Same defect class as the tick-59 sMapGrid promotion.
struct cGeyserE       { void Update(); void Render(); void ShutDownA(); void ShutDownB(); // 78070/78090/78050/78010
                        cGeyserE(); void Initialise(); };                  // 477fd0 / 478030
struct cFireworkE     { void Update(); void Render(); void ShutDownA(); void ShutDownB(); // 75af0/75b20/75ad0/75a90
                        cFireworkE(); void Initialise(); };                // 475a50 / 475ab0

struct cEffectsManager : cObjectG {
    char           pad04[0x58 - 0x04];  // +0x04..0x57
    cEffectChild  *carSmoke;            // +0x58
    cEffectWind   *wind;                // +0x5c
    cEffectChild  *sparkles;            // +0x60
    cExplosionMgrE *explosion;          // +0x64
    cCamShaker    *camShaker;           // +0x68
    cEffectChild  *skidmarks;           // +0x6c
    cEffectChild  *corkFurrow;          // +0x70
    cEffectChild  *iceCracks;           // +0x74
    cEffectChild  *dustPuffs;           // +0x78 (torn down via slot 4; not ticked in UpdateObject)
    cGeyserE      *geyser;              // +0x7c
    cFireworkE    *firework;            // +0x80
    cEffectChild  *flares;              // +0x84
    cEffectChild  *flameTrails;         // +0x88

    virtual void InitialiseObject();          // slot 4 (0x00470ce0)
    virtual int UpdateObject(float dt);       // slot 6 (0x00471080)
    virtual void ShutDownObject();            // slot 7 (0x00470f50)
    virtual void Render();                    // slot 12 (0x00471100)
    virtual ~cEffectsManager();               // slot 0 dtor (0x00470cd0), ??_G (0x00470cb0)
};

// The in-race effects-manager singleton (one definition; was six per-TU `char *` spellings until 03.12.2026).
// g_effectsManager: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

#endif // EFFECTSMANAGER_H
