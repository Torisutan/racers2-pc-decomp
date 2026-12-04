#ifndef LR2_CLOUDS_H
#define LR2_CLOUDS_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Clouds.cpp — cClouds object-registry factory (PS2 twin Clouds.cpp / cRegisterClouds). cRegisterClouds::MakeGameObj
// correlated to the PS2 factory by unique object size 0x1e8. Backend base.
#include "Renderer.h"   // cRenderer::UnloadTexture (0x4c0ee0)
#include "Maths.h"      // Vector

struct sInitClouds;
// cCloud -- ONE cloud record, DISTINCT FROM cClouds (plural) below. 0x94 bytes: PS2 `cCloud::cCloud()`
// 0x2f5930 walks its member sub-objects up to exactly this+0x94, and cClouds strides its record array by
// 0x94. Position/velocity from PS2 UpdateObject__7cCloudsFf (+0xc / +0x18). Names [inferred].
// The PC ctor row 0x0046ae60 stores at +0/+8/+0x20, which does NOT fit this layout (PS2 stores at
// +0x24/+0x2c/+0x34..): its identity is still open (likely the ctor of a member sub-object), see that row.
struct cCloud {
    char   pad00[0xc];            // +0x00..+0x0b  not yet modelled
    Vector m_pos;                 // +0x0c  drifted by m_vel each frame, x/z wrapped into the field
    Vector m_vel;                 // +0x18
    char   pad24[0x94 - 0x24];    // +0x24..+0x93  not yet modelled (PS2 ctor: int +0x24, short +0x2c, ...)
    cCloud();   // 0x0046ae60
};

struct cClouds : cObject {
    char    pad58[0xb8 - 0x58];   // +0x58..+0xb7  not yet modelled
    float   m_halfWidth;          // +0xb8  clouds wrap within [-m_halfWidth, +m_halfWidth] on x/z
    char    padbc[0x1d8 - 0xbc];  // +0xbc..+0x1d7 not yet modelled
    cCloud *m_clouds;             // +0x1d8  cloud record array (freed on shutdown)
    int     m_numClouds;          // +0x1dc
    int     tex1e0;               // +0x1e0  texture handle
    int     tex1e4;               // +0x1e4  texture handle
    cClouds(sInitClouds &init);   // 0x46a940 [declared-only ctor; masked reloc]
    // 0x0046af00 (slot 6; PS2 UpdateObject__7cCloudsFf 0x2f59f0) -- drift every cloud record by its velocity
    // and wrap x/z back into [-halfWidth, +halfWidth]. Always returns 0.
    int  UpdateObject(float dt);  // 0x0046af00
    void ShutDownObject();        // 0x46aea0
    virtual ~cClouds();           // 0x46aaa0 (+ compiler-generated ??_G 0x46aa80; vtable 0x005329ac)
};
typedef char cClouds_halfWidth_at_0xb8[((unsigned)&((cClouds *)0)->m_halfWidth == 0xb8) ? 1 : -1];
typedef char cClouds_size_0x1e8[(sizeof(cClouds) == 0x1e8) ? 1 : -1];
typedef char cCloud_size_0x94[(sizeof(cCloud) == 0x94) ? 1 : -1];
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterClouds derives from cClassRegistration: its file-scope initializer 0x0046b2a0 runs the base
// ctor with the name "cClouds" (@0x00546fbc) and then overwrites the base vtable with its own
// (0x00532a08). The registry object itself is gRegisterClouds @0x00571640.
struct cRegisterClouds : cClassRegistration {
    cRegisterClouds();                                // 0x0046b2a0  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x46b2c0  new(0x1e8) + cClouds ctor
};

#endif // LR2_CLOUDS_H