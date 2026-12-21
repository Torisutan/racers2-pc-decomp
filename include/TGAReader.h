// TGA Reader.cpp — cTGABitmap (a loaded Targa image: pixel + colormap buffers). PS2 oracle: TGA Reader.cpp /
// cTGABitmap (LR2.MAP): __ct__10cTGABitmapFv, LoadFile__10cTGABitmapFPCci, ReleaseBitmap__10cTGABitmapFv,
// GetPixelColor__10cTGABitmapFii, __dt__10cTGABitmapFv. Buffers are owned heap allocations returned to the
// memory system on release. Only the fields ReleaseBitmap frees are mapped here.

#ifndef LR2_TGAREADER_H
#define LR2_TGAREADER_H

#include "BGRA.h"

// cBitmap -- the image base cTGABitmap derives from (LR2.MAP 7cBitmap). Its ctor is a HEADER INLINE: LR2.MAP lists
// __ct__7cBitmapFv as `multidef` (emitted in Textures.cpp; __ct__10cTGABitmapFv likewise in Terrain Generic.cpp),
// and the PC inlines it into cTerrain2::GetTerrainHoles 0x004cbd10. Body from PS2 0x0020ded0 and that PC copy:
// both buffers and dimensions 0, depth 0, colormap type 1, the +0x0e bits 0 / 1 / 0 / 1, +0x10 = -1. The PC
// writes the low 8 bits and bit 8 as two stores (and 0xff00, or 0x100), so they are two fields. Names of the
// +0x0e bits and +0x10 are [inferred]-unknown.
struct cBitmap {
    void *buf0;   // +0x00  heap buffer (freed second)
    void *buf4;   // +0x04  heap buffer (freed first)
    short m_width;        // +0x08  [inferred] with bitsPerPixel gives the row stride
    short m_height;       // +0x0a  [inferred] read by GetTerrainHoles as the image height
    unsigned char bitsPerPixel;   // +0x0c  [inferred]
    char  colorMapType;   // +0x0d  TGA colormap-type byte (read+compared, result discarded, in ReleaseBitmap)
    unsigned short m_bits0e : 8;  // +0x0e  ctor 0
    unsigned short m_bit0e8 : 1;  //        ctor 1
    unsigned short m_bit0e9 : 1;  //        ctor 0
    unsigned short m_bit0ea : 1;  //        ctor 1
    unsigned short m_bit0eb : 1;  //        read by cPS2Texture::SelectFormat 0x004db920
    int   m_unk10;                // +0x10  ctor -1
    cBitmap() : buf0(0), buf4(0), m_width(0), m_height(0), bitsPerPixel(0), colorMapType(1)
    {
        m_bits0e = 0;
        m_bit0e8 = 1;
        m_bit0e9 = 0;
        m_bit0ea = 1;
        m_unk10 = -1;
    }
};

struct cTGABitmap : cBitmap {
    cTGABitmap() {}         // header inline (LR2.MAP __ct__10cTGABitmapFv, multidef)

    ~cTGABitmap();          // 0x004f5a00  (PS2 __dt__10cTGABitmapFv 0x211260, ReleaseBitmap inlined there)
    int  LoadFile(const char *name, int flags);   // 0x004f54a0  (PS2 LoadFile__10cTGABitmapFPCci)
    void ReleaseBitmap();   // 0x004f59c0  (PS2 ReleaseBitmap__10cTGABitmapFv 0x2111b0)
    // [inferred] name and inline form. The pixel buffer, chosen by colour-map type with both arms alike (as in
    // GetBitmapData): PS2 ReleaseBitmap 0x002111b0 repeats the choice at each use, the PC keeps one dead compare.
    void *GetBuffer()
    {
        if (colorMapType == 1)
            return buf4;
        else
            return buf4;
    }
    unsigned int GetBitmapData(int x, int y);   // 0x004f5c40
    // 0x004f5cc0 (PS2 GetPixelColor__10cTGABitmapFii). Returns the colour BY VALUE: PC et 12 = hidden result
    // pointer + x + y; the PS2 body fills its result pointer the same way.
    cBGRA GetPixelColor(int x, int y);           // 0x004f5cc0
};

#endif // LR2_TGAREADER_H
