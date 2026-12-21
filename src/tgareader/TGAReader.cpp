// TGA Reader.cpp — cTGABitmap. PS2 twin TGA Reader.cpp / cTGABitmap. Backend base.

#include "TGAReader.h"
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)
#include "DebugHandling.h"   // Fatal
#include "MathsConstants.h"

// cTGABitmap::ReleaseBitmap()  (OG 0x004f59c0, 0x3e; PS2 ReleaseBitmap__10cTGABitmapFv 0x2111b0) -- return the
// two owned image buffers (+0x04 then +0x00) to the memory system, clearing each pointer.
void cTGABitmap::ReleaseBitmap()
{
    if (GetBuffer() != 0) {
        cMemorySystem::GetMemorySys()->FreeMemory(GetBuffer());
        buf4 = 0;
    }
    if (buf0 != 0) {
        cMemorySystem::GetMemorySys()->FreeMemory(buf0);
        buf0 = 0;
    }
}

// cTGABitmap::~cTGABitmap()  (OG 0x004f5a00, 5; PS2 __dt__10cTGABitmapFv 0x211260)
cTGABitmap::~cTGABitmap()
{
    ReleaseBitmap();
}

// cTGABitmap::GetBitmapData(int, int)  (PC 0x004f5c40) -- the raw texel: a palette index or a packed colour.
// Retail reads the rows the same way with and without a palette.
unsigned int cTGABitmap::GetBitmapData(int x, int y)
{
    unsigned char *data;
    int stride;
    if (colorMapType == 1) {
        data = (unsigned char *)buf4;
        stride = m_width * (bitsPerPixel >> 3);
    } else {
        data = (unsigned char *)buf4;
        stride = m_width * (bitsPerPixel >> 3);
    }
    switch (bitsPerPixel >> 3) {
    case 1:
        return data[stride * y + x];
    case 3: {
        cBGRA colour = *(cBGRA *)&data[stride * y + x];
        colour.a = 0xff;
        return *(unsigned int *)&colour;
    }
    case 4:
        return *(unsigned int *)&data[stride * y + x];
    default:
        Fatal("Type of bitmap Unknown.");
        return 0xffffffff;
    }
}

// cTGABitmap::GetPixelColor(int, int)  (PC 0x004f5cc0, 0x7b; PS2 GetPixelColor__10cTGABitmapFii 0x211590) --
// the texel as a colour: a palette entry (+0x00) for 8-bit images, the packed texel for 24/32-bit ones.
cBGRA cTGABitmap::GetPixelColor(int x, int y)
{
    switch (bitsPerPixel >> 3) {
    case 4:
    case 3:
        return cBGRA(GetBitmapData(x, y));
    case 1: {
        cBGRA colour = ((cBGRA *)buf0)[GetBitmapData(x, y)];
        return colour;
    }
    default:
        Fatal("Type of bitmap Unknown.");
        return cBGRA(0xff, 0xff, 0xff, 0xff);
    }
}
