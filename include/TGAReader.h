// TGA Reader.cpp — cTGABitmap (a loaded Targa image: pixel + colormap buffers). PS2 oracle: TGA Reader.cpp /
// cTGABitmap (LR2.MAP): __ct__10cTGABitmapFv, LoadFile__10cTGABitmapFPCci, ReleaseBitmap__10cTGABitmapFv,
// GetPixelColor__10cTGABitmapFii, __dt__10cTGABitmapFv. Buffers are owned heap allocations returned to the
// memory system on release. Only the fields ReleaseBitmap frees are mapped here.

#ifndef LR2_TGAREADER_H
#define LR2_TGAREADER_H

struct cTGABitmap {
    void *buf0;   // +0x00  heap buffer (freed second)
    void *buf4;   // +0x04  heap buffer (freed first)
    char  pad08[0x0d - 0x08];
    char  colorMapType;   // +0x0d  TGA colormap-type byte (read+compared, result discarded, in ReleaseBitmap)

    ~cTGABitmap();          // 0x004f5a00  (PS2 __dt__10cTGABitmapFv 0x211260, ReleaseBitmap inlined there)
    void ReleaseBitmap();   // 0x004f59c0  (PS2 ReleaseBitmap__10cTGABitmapFv 0x2111b0)
};

#endif // LR2_TGAREADER_H
