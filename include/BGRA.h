#ifndef LR2_BGRA_H
#define LR2_BGRA_H

// cBGRA -- the 4-byte colour (PS2 class name attested: SetColour__8cOverlayFRC5cBGRA). Split out of
// include/Overlay.h 30.11.2026 so headers that EMBED one (LegoRacer.h's surface-FX record) need not pull in
// the overlay spine. Layout unchanged.
struct cBGRA { unsigned char b, g, r, a; };

#endif // LR2_BGRA_H
