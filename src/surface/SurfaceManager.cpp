// Physical Surface Properties.cpp — cSurfaceManager::GetpSurface (PC reconstruction).
// PS2 oracle: Physical Surface Properties.cpp. See include/SurfaceManager.h. Backend: base.

#include "SurfaceManager.h"

// cSurfaceManager::GetObjectSize()  (OG 0x004e7e80, 6B) — sizeof cSurfaceManager (vtable slot). PS2 twin
// cSurfaceManager::GetObjectSize @0x32f0a0. `mov eax,imm; ret` is opt/backend-invariant.
int cSurfaceManager::GetObjectSize() { return 0xb58; }

// cSurfaceManager::GetpSurface(int)  (OG 0x004e7de0, 0x0e bytes)
cSurface* cSurfaceManager::GetpSurface(int idx)
{
    return (cSurface*)((char*)this + idx * 0x14 + 0x58);
}

// cRegisterSurfaceManager::cRegisterSurfaceManager()  (OG 0x004e7e00, 0x1a bytes) -- the 0x1a registration
// idiom. Identity is from the DECODED OPERANDS, not the score: 4 of the 5 instructions carry a masked
// reloc, so every member of this idiom byte-matches every other. The pushed string at 0x0054af44 reads
// "cSurfaceManager"; the receiver 0x006843c0 is also the store destination; the call is the shared base
// ctor 0x004bd200; the stored value 0x00536cf8 is the registry's own vtable.
// ATTRIBUTION: sandwiched between rowed src/surface functions, AND corroborated by the oracle -- the PS2
// owner of every cSurfaceManager symbol is "Physical Surface Properties.cpp", which is this TU.
extern int cRegisterSurfaceManager_vt;            // 0x00536cf8 -- slots NOT read

inline cRegisterSurfaceManager::cRegisterSurfaceManager()
    : cClassRegistration((char *)"cSurfaceManager")
{
}

cRegisterSurfaceManager gRegisterSurfaceManager;  // 0x006843c0
