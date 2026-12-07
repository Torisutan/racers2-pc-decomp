#ifndef LR2_FLOATTOINT_H
#define LR2_FLOATTOINT_H

// FloatToInt(float) -- the engine's round-to-nearest float->int, a header inline (LR2.MAP: FloatToInt__Ff
// "multidef", .mwcats copies in Snow, Lego Racer, Weapon Nemesis, Explosion Effects, Sunshine, Terrain
// Generic, Weapon Bloodhound, Weapon Oilslick, Bonus Vortex, Weapon Icespikes). Header file name [inferred].
//
// PS2 (out-of-line copy 0x0026cbc0, Snow.cpp): add +-0.49999 by sign, then truncate.
// The PC sites use x87 FISTP under the default round-to-nearest mode. The former inline-asm spelling
// is prohibited by the current source rule, so retain the ordinary signed-bias conversion attested
// by the PS2 body. PC exact-halfway behavior differs; this remains a raw-free FLOOR-NEEDS-ASM.
inline int FloatToInt(float f)
{
    if (f < 0.0f)
        f -= 0.49999f;
    else
        f += 0.49999f;
    return (int)f;
}

#endif
