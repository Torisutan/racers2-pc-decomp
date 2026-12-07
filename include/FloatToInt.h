#ifndef LR2_FLOATTOINT_H
#define LR2_FLOATTOINT_H

// FloatToInt(float) -- float-to-int conversion, a header inline (LR2.MAP: FloatToInt__Ff
// "multidef", .mwcats copies in Snow, Lego Racer, Weapon Nemesis, Explosion Effects, Sunshine, Terrain
// Generic, Weapon Bloodhound, Weapon Oilslick, Bonus Vortex, Weapon Icespikes). Header file name [inferred].
//
// PS2 (out-of-line copy 0x0026cbc0, Snow.cpp): add +-0.49999 by sign, then truncate.
// PC call sites use direct x87 FISTP conversion. Ordinary C++ is required by the current source rules;
// VC6 lowers it through its conversion helper, so direct-FISTP call-site goldens remain FLOOR-NEEDS-ASM.
inline int FloatToInt(float f)
{
    int value = f;
    return value;
}

#endif
