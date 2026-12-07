#ifndef LR2_BGRA_H
#define LR2_BGRA_H

// cBGRA -- the 4-byte colour (PS2 class name attested: SetColour__8cOverlayFRC5cBGRA). Split out of
// include/Overlay.h 30.11.2026 so headers that EMBED one (LegoRacer.h's surface-FX record) need not pull in
// the overlay spine. Layout unchanged.
#include "FloatToInt.h"

struct cBGRA {
    unsigned char b, g, r, a;

    // Scale all four channels by a 0..1 factor. NAME ATTESTED: LR2.MAP __amu__5cBGRAFf (PS2 out-of-line copy
    // 0x00291d50): FloatToInt(f * 255), clamp to 0..255 as unsigned, then r, g, b, a each (ch * v) >> 8 --
    // that channel order is the PS2 body's and the PC inlined sites' (cStartLights::Update 0x0040edb0).
    cBGRA &operator*=(float f)
    {
        unsigned v = FloatToInt(f * 255.0f);
        if ((v & 0x80000000) == 0) {
            if (v > 0xff)
                v = 0xff;
        } else {
            v = 0;
        }
        r = (unsigned char)((r * v) >> 8);
        g = (unsigned char)((g * v) >> 8);
        b = (unsigned char)((b * v) >> 8);
        a = (unsigned char)((a * v) >> 8);
        return *this;
    }
};

#endif // LR2_BGRA_H
