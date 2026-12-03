#ifndef LR2_SURFACEMANAGER_H
#define LR2_SURFACEMANAGER_H

// Physical Surface Properties.cpp — cSurfaceManager: fixed-stride surface-record table (stride 0x14,
// records at this+0x58). PS2 oracle: cSurfaceManager (0x32efb0). PC GetpSurface 0x004e7de0 (pattern-
// anchored: `this + idx*0x14 + 0x58`). Name string "cSurfaceManager" @0x54af44 -- an earlier note here
// called it "SurfaceManager" @0x54af45 and "unreferenced"; both are wrong. The string starts one byte
// earlier (the leading 'c' is part of it) and IS referenced: the file-scope initialiser at 0x004e7e00
// pushes 0x0054af44 into cClassRegistration::cClassRegistration.

#include "ClassRegistration.h"

struct cSurface;

class cSurfaceManager {
public:
    int GetObjectSize();              // 0x004e7e80
    cSurface* GetpSurface(int idx);   // 0x004e7de0  return (cSurface*)(this + idx*0x14 + 0x58)
};

// cRegisterSurfaceManager -- object-registry factory for cSurfaceManager (PS2 cRegisterSurfaceManager,
// Physical Surface Properties.cpp). NEW STRUCT. Base proved by the initialiser at 0x004e7e00: string
// 0x0054af44 ("cSurfaceManager"), global 0x006843c0, call 0x004bd200, registry vtable 0x00536cf8 at +0.
// Only the ctor is declared: MakeGameObj 0x004e7e20 is rowed IDENTIFIED with no src, i.e. not yet
// reconstructed, so declaring it would overstate what exists.
struct cRegisterSurfaceManager : cClassRegistration {
    cRegisterSurfaceManager();        // 0x004e7e00  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

#endif // LR2_SURFACEMANAGER_H
