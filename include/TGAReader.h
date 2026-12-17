// TGA Reader.cpp — cTGABitmap (a loaded Targa image: pixel + colormap buffers). PS2 oracle: TGA Reader.cpp /
// cTGABitmap (LR2.MAP): __ct__10cTGABitmapFv, LoadFile__10cTGABitmapFPCci, ReleaseBitmap__10cTGABitmapFv,
// GetPixelColor__10cTGABitmapFii, __dt__10cTGABitmapFv. Buffers are owned heap allocations returned to the
// memory system on release. Only the fields ReleaseBitmap frees are mapped here.

#ifndef LR2_TGAREADER_H
#define LR2_TGAREADER_H

#include "BGRA.h"

struct cTGABitmap {
    void *buf0;   // +0x00  heap buffer (freed second)
    void *buf4;   // +0x04  heap buffer (freed first)
    short m_width;        // +0x08  [inferred] with bitsPerPixel gives the row stride
    short m_height;       // +0x0a  [inferred] not read by the reconstructed bodies
    unsigned char bitsPerPixel;   // +0x0c  [inferred]
    char  colorMapType;   // +0x0d  TGA colormap-type byte (read+compared, result discarded, in ReleaseBitmap)

    ~cTGABitmap();          // 0x004f5a00  (PS2 __dt__10cTGABitmapFv 0x211260, ReleaseBitmap inlined there)
    int  LoadFile(const char *name, int flags);   // 0x004f54a0  (PS2 LoadFile__10cTGABitmapFPCci)
    void ReleaseBitmap();   // 0x004f59c0  (PS2 ReleaseBitmap__10cTGABitmapFv 0x2111b0)
    unsigned int GetBitmapData(int x, int y);   // 0x004f5c40
    // 0x004f5cc0 (PS2 GetPixelColor__10cTGABitmapFii). Returns the colour BY VALUE: PC et 12 = hidden result
    // pointer + x + y; the PS2 body fills its result pointer the same way.
    cBGRA GetPixelColor(int x, int y);           // 0x004f5cc0
};

#endif // LR2_TGAREADER_H
