// Effects Manager.cpp — cEffectsManager. PS2 twin Effects Manager.cpp / cEffectsManager. Backend base.

#include "EffectsManager.h"
#include "CameraShaker.h"
#include "CarSmoke.h"     // cEffectCarSmoke   (+0x58, new 0x40c)
#include "Sparkles.h"     // cEffectSparkles   (+0x60, new 0x7dc)
#include "Skidmark.h"     // cEffectSkidmarks + cEffectCorkFurrow + cEffectIceCracks (+0x6c/+0x70/+0x74)
#include "DustPuffs.h"    // cEffectDustPuffs  (+0x78, new 0x810)
#include "FlareFX.h"      // cEffectFlares     (+0x84, new 0x1818)
#include "FlameTrail.h"   // cEffectFlameTrails(+0x88, new 0x4440)
#include "Particles.h"    // gParticleManager @0x0067a318 -- the lazy-init guard reads its cObject `active` bit

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cEffectsManager::cEffectsManager(sInitEffectsManager*)  (OG 0x00470c80, 0x27; PS2
// __15cEffectsManagerP19sInitEffectsManager) -- build the cObject base as a category-9 object with no physics,
// then the compiler stores this class's vptr (0x00532c88). The sub-effect pointers are left for
// InitialiseObject. 2026-12-09 Shank-Mods/port1 (shape matches Shank-Mods/racers2, reference only).
cEffectsManager::cEffectsManager(sInitEffectsManager *init)
    : cObject(eObjType(9), (sInitCObject *)init, 0)
{
}

// cEffectsManager::~cEffectsManager()  (OG dtor 0x00470cd0: reset vtbl + tail-call cObject::~cObject; the
// auto-emitted scalar deleting destructor ??_G is at 0x00470cb0). Trivial.
cEffectsManager::~cEffectsManager() {}

// cEffectsManager::InitialiseObject()  (OG 0x00470ce0, slot 4; PS2 cEffectsManager::InitialiseObject
// @0x2cf650) -- build all 13 sub-effects, once. The whole construction block is skipped when the cObject
// "already built" flag (m_objControl bit 0x800000) is set, so a re-init only runs the tail: the base
// cObject init, the explosion manager's Initialise, a Reset of the three skid-trail flavours (note the
// order -- skidmarks, ICE CRACKS, then cork furrow, which is NOT the creation order) and a dust-puff purge.
//
// The compiler inlines the car smoke, sparkles and flares constructors as a field clear and a vptr store.
void cEffectsManager::InitialiseObject()
{
    if ((m_objControl & 0x800000) == 0) {
        if (((cObject *)&gParticleManager)->m_control.active)   // cParticleManager is a cObject (EngineLinking.cpp spelling)
            gParticleManager.InitialiseObject();

        cEffectWind *wd = (cEffectWind *)::operator new(0x3c);
        wind = wd != 0 ? new (wd) cEffectWind() : 0;

        cEffectCarSmoke *cs = (cEffectCarSmoke *)::operator new(0x40c);
        carSmoke = (cEffectChild *)(cs != 0 ? new (cs) cEffectCarSmoke() : 0);
        carSmoke->ev0();

        cEffectSparkles *sp = (cEffectSparkles *)::operator new(0x7dc);
        sparkles = (cEffectChild *)(sp != 0 ? new (sp) cEffectSparkles() : 0);
        sparkles->ev0();

        camShaker = new cEffectCameraShaker;
        camShaker->Initialise();

        cEffectSkidmarks *sk = (cEffectSkidmarks *)::operator new(0x34);
        skidmarks = (cEffectChild *)(sk != 0 ? new (sk) cEffectSkidmarks(0, 0x200, 0x20) : 0);
        skidmarks->ev0();

        cEffectCorkFurrow *cf = (cEffectCorkFurrow *)::operator new(0x34);
        corkFurrow = (cEffectChild *)(cf != 0 ? new (cf) cEffectCorkFurrow() : 0);
        corkFurrow->ev0();

        cEffectIceCracks *ic = (cEffectIceCracks *)::operator new(0x34);
        iceCracks = (cEffectChild *)(ic != 0 ? new (ic) cEffectIceCracks() : 0);
        iceCracks->ev0();

        cEffectDustPuffs *dp = (cEffectDustPuffs *)::operator new(0x810);
        dustPuffs = (cEffectChild *)(dp != 0 ? new (dp) cEffectDustPuffs() : 0);
        dustPuffs->ev0();

        cGeyserE *gy = (cGeyserE *)::operator new(0x24);
        geyser = gy != 0 ? new (gy) cGeyserE() : 0;
        geyser->Initialise();

        cFireworkE *fw = (cFireworkE *)::operator new(0x14);
        firework = fw != 0 ? new (fw) cFireworkE() : 0;
        firework->Initialise();

        cEffectFlares *fl = (cEffectFlares *)::operator new(0x1818);
        flares = (cEffectChild *)(fl != 0 ? new (fl) cEffectFlares() : 0);
        flares->ev0();

        cEffectFlameTrails *ft = (cEffectFlameTrails *)::operator new(0x4440);
        flameTrails = (cEffectChild *)(ft != 0 ? new (ft) cEffectFlameTrails() : 0);
        flameTrails->ev0();

        cExplosionMgrE *ex = (cExplosionMgrE *)::operator new(0xd0);
        explosion = ex != 0 ? new (ex) cExplosionMgrE() : 0;
    }
    cObject::InitialiseObject();
    explosion->Initialise();
    ((cEffectSkidmarks *)skidmarks)->Reset();
    ((cEffectSkidmarks *)iceCracks)->Reset();
    ((cEffectSkidmarks *)corkFurrow)->Reset();
    ((cEffectDustPuffs *)dustPuffs)->FreeAllParticles();
}

// cEffectsManager::UpdateObject(float)  (OG 0x00471080, slot 6; PS2 cEffectsManager::UpdateObject @0x2cfb10)
// -- tick every sub-effect in fixed order (cEffectRenderer subclasses via their virtual Update, the rest via a
// direct Update); returns 1.
int cEffectsManager::UpdateObject(float dt)
{
    wind->Update();
    carSmoke->Update();
    sparkles->Update();
    explosion->Update();
    camShaker->Update(dt);
    skidmarks->Update();
    corkFurrow->Update();
    iceCracks->Update();
    flares->Update();
    geyser->Update();
    firework->Update();
    flameTrails->Update();
    return 1;
}

// cEffectsManager::ShutDownObject()  (OG 0x00470f50, slot 7; PS2 @0x2cf9b0) -- shut down and free every
// sub-effect (reverse-ish creation order), then run the cObject base teardown. The cEffectRenderer subclasses
// use their virtual Shutdown (slot 4) + a raw ::operator delete; the others use direct teardown calls.
void cEffectsManager::ShutDownObject()
{
    explosion->ShutDown();
    ::operator delete(explosion);
    flameTrails->Shutdown();
    ::operator delete(flameTrails);
    flares->Shutdown();
    ::operator delete(flares);
    firework->ShutDownA();
    cFireworkE *fw = firework;
    if (fw) { fw->ShutDownB(); ::operator delete(fw); }
    geyser->ShutDownA();
    cGeyserE *gy = geyser;
    if (gy) { gy->ShutDownB(); ::operator delete(gy); }
    dustPuffs->Shutdown();
    ::operator delete(dustPuffs);
    iceCracks->Shutdown();
    ::operator delete(iceCracks);
    corkFurrow->Shutdown();
    ::operator delete(corkFurrow);
    skidmarks->Shutdown();
    ::operator delete(skidmarks);
    camShaker->Shutdown();
    delete camShaker;
    sparkles->Shutdown();
    ::operator delete(sparkles);
    carSmoke->Shutdown();
    ::operator delete(carSmoke);
    ::operator delete(wind);
    cObject::ShutDownObject();                      // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cEffectsManager::Render()  (OG 0x00471100, slot 12; PS2 cEffectsManager::Render @0x2cfc00) -- render each
// sub-effect (cEffectRenderer subclasses via their virtual Render, slot 2; explosion/geyser/firework direct).
void cEffectsManager::objSlot12()
{
    carSmoke->Render();
    sparkles->Render();
    explosion->Render();
    skidmarks->Render();
    corkFurrow->Render();
    iceCracks->Render();
    flares->Render();
    geyser->Render();
    firework->Render();
    flameTrails->Render();
}
