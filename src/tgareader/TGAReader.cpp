// TGA Reader.cpp — cTGABitmap. PS2 twin TGA Reader.cpp / cTGABitmap. Backend base.

#include "TGAReader.h"
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)
#include "MathsConstants.h"

// cTGABitmap::ReleaseBitmap()  (OG 0x004f59c0, 0x3e; PS2 ReleaseBitmap__10cTGABitmapFv 0x2111b0) -- return the
// two owned image buffers (+0x04 then +0x00) to the memory system, clearing each pointer.
void cTGABitmap::ReleaseBitmap()
{
    if (buf4 != 0) {
        cMemorySystem::GetMemorySys()->FreeMemory(buf4);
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
