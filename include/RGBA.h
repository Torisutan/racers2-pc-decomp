#ifndef LR2_RGBA_H
#define LR2_RGBA_H

// cRGBA -- the 4-byte colour in r, g, b, a order. Name attested by the PS2 mangling vizSetColour__FRC5cRGBA. It is
// a different type from cBGRA (BGRA.h), which has the opposite channel order. Split out of VisualizationObjects.h
// so that the light classes can embed one.
struct cBGRA;

struct cRGBA {
    unsigned char r, g, b, a;

    // Inline, so LR2.MAP has no symbol for them; the start-up code of vizColour (0x004e84a0) and of
    // CarBuilderAmbLightCol (0x00467790) shows the four byte stores.
    cRGBA() {}
    cRGBA(unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha)
        : r(red), g(green), b(blue), a(alpha) {}
    cRGBA(unsigned int packed) { *this = *(cRGBA *)&packed; }   // [inferred] as in cBGRA: 0x004ec2ee stores one dword
    cRGBA(const cBGRA &c);   // inline in BGRA.h
    cRGBA &operator*=(float f);   // inline in BGRA.h
};

#endif // LR2_RGBA_H
