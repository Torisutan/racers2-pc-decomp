// Platform Specific Accelerator.cpp -- the accelerator singleton (PC reconstruction).
// PS2 oracle compiland: Platform Specific Accelerator.cpp.

#include "PlatformSpecificAccelerator.h"
#include "MathsConstants.h"

// GetPlatformSpecificAccelerator()  (OG 0x004f5d60, 0x33 bytes; PS2 0x0031aa60) -- the lazily built
// function-local static (guard byte 0x006e4e80, object 0x006e4e88, atexit dtor 0x004f5dc0).
cPlatformSpecificAccelerator *GetPlatformSpecificAccelerator()
{
    static cPCPlatformSpecificAccelerator accelerator;
    return &accelerator;
}
