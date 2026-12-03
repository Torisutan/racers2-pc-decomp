#ifndef LR2_CLOUDS_H
#define LR2_CLOUDS_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Clouds.cpp — cClouds object-registry factory (PS2 twin Clouds.cpp / cRegisterClouds). cRegisterClouds::MakeGameObj
// correlated to the PS2 factory by unique object size 0x1e8. Backend base.
#include "Renderer.h"   // cRenderer::UnloadTexture (0x4c0ee0)

struct sInitClouds;
// cCloud -- ONE cloud record, DISTINCT FROM cClouds (plural) below. Added 40f for its ctor only; no fields
// are modelled, because the ctor reaches everything it touches by offset and nothing else in the tree names
// this type yet. PS2 `cCloud::cCloud()` 0x2f5930 (80B), defined between cClouds::InitialiseObject and
// cClouds::ShutDownObject on BOTH platforms.
struct cCloud {
    cCloud();   // 0x0046ae60
};

struct cClouds {
    char  pad00[0x1d8];           // +0x00..+0x1d7 (vtable + cloud state)
    void *buf1d8;                 // +0x1d8  cloud vertex buffer (freed on shutdown)
    char  pad1dc[0x1e0 - 0x1dc];  // +0x1dc..+0x1df
    int   tex1e0;                 // +0x1e0  texture handle
    int   tex1e4;                 // +0x1e4  texture handle
    cClouds(sInitClouds &init);   // 0x46a940 [declared-only ctor; masked reloc]
    // 0x0046af00 (slot 6; PS2 UpdateObject__7cCloudsFf 0x2f59f0) -- drift every cloud record by its velocity
    // and wrap x/z back into [-halfWidth, +halfWidth]. Records live at +0x1d8, count at +0x1dc, stride 0x94:
    // position at record+0xc..+0x14, velocity at record+0x18..+0x20. Always returns 0.
    int  UpdateObject(float dt);  // 0x0046af00
    void ShutDownObject();        // 0x46aea0
    void RealDtor();              // 0x46aaa0  ~cClouds()  -- 11B: restore vtable 0x005329ac, tail-jump cObject::~
    void *ScalarDeletingDtor(char flags);  // 0x46aa80  ??_G scalar deleting dtor (vtable slot 0)
};
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterClouds derives from cClassRegistration: its file-scope initializer 0x0046b2a0 runs the base
// ctor with the name "cClouds" (@0x00546fbc) and then overwrites the base vtable with its own
// (0x00532a08). The registry object itself is gRegisterClouds @0x00571640.
struct cRegisterClouds : cClassRegistration {
    cRegisterClouds();                                // 0x0046b2a0  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x46b2c0  new(0x1e8) + cClouds ctor
};

#endif // LR2_CLOUDS_H