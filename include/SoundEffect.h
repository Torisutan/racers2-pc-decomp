// Sound Engine.cpp -- cSoundEffect, ONE playing/playable sound handle as the sound system hands it out.
// PS2 class name ATTESTED: LR2.MAP:22115 `0039D480 00000048 .vtables cSoundEffect::__vt (Sound Engine.cpp)`.
// The PC object is reached only through its vtable here; NO data member is modelled (none is read by any
// reconstructed body). Unified 30.11.2026 from four TU-local views in src/car/LegoCar.cpp that all
// described the same object: sCarSoundSlots (slot 14), cBrickSoundObj (slot 13), sPitFixView (slot 13)
// and cCarSoundObjVT (slots 2/6/7/14) -- every receiver is a cLegoCar::soundObjects[] entry, the handle
// cSoundInterface slot 17 (+0x44) returns.
//
// SLOT NAMES ARE REPO-LOCAL. The PS2 vtable blob is zero at every slot read here (pure-virtual
// placeholders, measured imp7 2026-10-17), so no oracle name exists. Play/Stop are named from use:
//   slot 13 (+0x34) fires the one-shot sounds (attach/detach brick, pit hum, chassis broken);
//   slot 14 (+0x38) is what cLegoCar::StopSounds 0x00445160 calls on each looping handle.
// Slots 2/6/7 keep index names; their retail operands are documented at the InitialiseObject call sites.
// DECLARED-ONLY, no ctor: no vtable is emitted by any TU that includes this.

#ifndef LR2_SOUNDEFFECT_H
#define LR2_SOUNDEFFECT_H

struct cSoundEffect {
    virtual void v00(); virtual void v01();
    virtual void slot2(unsigned int mask);   // slot  2 (+0x08)  0x5C0/0x580/0x1C0/0x180 at init
    virtual void v03(); virtual void v04(); virtual void v05();
    virtual void slot6(float a, float b);    // slot  6 (+0x18)  0,0 / 0.7,0.7 / 0.9,0.9 at init
    virtual void slot7(float v);             // slot  7 (+0x1c)  0 or 1.0f at init
    virtual void v08(); virtual void v09(); virtual void v10(); virtual void v11(); virtual void v12();
    virtual void Play();                     // slot 13 (+0x34)  [name from use]
    virtual void Stop();                     // slot 14 (+0x38)  [name from use]
};

#endif // LR2_SOUNDEFFECT_H
