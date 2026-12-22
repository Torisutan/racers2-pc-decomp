// TGA Reader.cpp — cTGABitmap. PS2 twin TGA Reader.cpp / cTGABitmap. Backend base.

#include "TGAReader.h"
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)
#include "DebugHandling.h"   // Fatal
#include "MathsConstants.h"
#include "File.h"
#include <string.h>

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

// cTGABitmap::SaveFile(const char*)  (OG 0x004f5a10, 0x22b bytes)
// Write the image as a Targa file; a ".MIP" name adds the mip-map settings and gives the palette its alpha.
int cTGABitmap::SaveFile(const char *name)
{
    int opened;
    sBitmapInfo info;
    cFile file(name, kFileWrite, &opened);
    int isMip = 0;
    int len = strlen(name);
    if (len > 4 && strcmp(&name[len - 4], ".MIP") == 0)
        isMip = 1;
    if (opened == 1) {
        sTGAHeader header;
        if (isMip == 1) {
            header.colourMapEntrySize = 32;
            header.idLength = sizeof(info);
        } else {
            header.colourMapEntrySize = 24;
            header.idLength = 0;
        }
        header.colourMapLength = m_numColours;
        header.descriptor = 0;
        header.originY = 0;
        header.originX = 0;
        header.colourMapStart = 0;
        header.bitsPerPixel = bitsPerPixel;
        header.width = m_width;
        header.height = m_height;
        if (bitsPerPixel == 8) {
            header.colourMapType = 1;
            header.imageType = 1;
        } else {
            header.colourMapType = 0;
            header.imageType = 2;
        }
        file.Write(&header, sizeof(header));
        if (isMip == 1) {
            info.m_recommendCompression = m_bit0e9;
            info.m_allowCompression = m_bit0ea;
            info.m_alphaChannel = m_bit0eb;
            info.m_mipMaps = (unsigned char)colorMapType;
            file.Write(&info, sizeof(info));
        }
        if (header.colourMapType == 1) {
            for (int i = 0; i < m_numColours; i++)
                file.Write(&((cBGRA *)buf0)[i], header.colourMapEntrySize >> 3);
        }
        int size = GetSize();
        file.Write(GetBuffer(), size);
        return 1;
    }
    return 0;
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
