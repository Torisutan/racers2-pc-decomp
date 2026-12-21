// Wind.cpp — cEffectWind (ambient wind effect, a plain non-polymorphic sub-effect owned by cEffectsManager
// @+0x5c, new 0x3c). PS2 twin Wind.cpp / cEffectWind (ctor __ct__11cEffectWind @0x2cfce0). Ctor FUN_0047b230.
// See [[effects-manager-family]]. Offsets shared with PS2.

#ifndef WIND_H
#define WIND_H

#include "Maths.h"   // Vector

// cEffectWind — only the fields the ctor touches are modelled. No vtable (created inline by InitialiseObject).
struct cEffectWind {
    int   field0;    // +0x00
    int   field4;    // +0x04
    int   field8;    // +0x08
    char  padc[0x18 - 0x0c];
    int   field18;   // +0x18
    int   field1c;   // +0x1c
    int   field20;   // +0x20
    Vector gust;     // +0x24  [inferred name]: GetGust output vector (PS2 GetGust returns &this->+0x24)
    float gustScale; // +0x30  (5.0f)
    float gustBias;  // +0x34  (0.5f)
    int   field38;   // +0x38
    // size 0x3c

    cEffectWind();   // 0x0047b230 (PS2 __ct__11cEffectWind)
    Vector &GetGust(float amount);   // 0x0047b400 (thiscall, ret 4; PS2 GetGust__11cEffectWindFf 0x2cff90)
    void Update();   // 0x0047b260 (thiscall)
};

#endif // WIND_H
