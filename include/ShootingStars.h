#ifndef LR2_SHOOTINGSTARS_H
#define LR2_SHOOTINGSTARS_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Shooting Stars.cpp — cShootingStars, a cObject-derived sky effect. PS2 twin Shooting Stars.cpp /
// cShootingStars. Only ShutDownObject reconstructed so far; fields addressed by raw offset.
#include "Renderer.h"   // cRenderer::UnloadMaterial (0x4c1050)

// ORACLE-ATTESTED init-block type: LR2.MAP 13393 carries
// `.mwcats___ct__14cShootingStarsFP18sInitShootingStars`, i.e. cShootingStars::cShootingStars takes a
// **POINTER** to sInitShootingStars, not a reference. Forward-declared only; NO LAYOUT IS CLAIMED.
struct sInitShootingStars;

struct cShootingStars {
    char  pad00[0x94];            // +0x00..+0x93 (vtable + star state)
    void *renderGroup;           // +0x94  render primitive/group (torn down + freed)
    void *buffer;                // +0x98  owned buffer (freed)
    char  pad9c[0xa8 - 0x9c];    // +0x9c..+0xa7
    int   material;              // +0xa8  material handle (UnloadMaterial)
    // 0x00479060 [declared-only]. THE ADDRESS IS INFERRED from the factory's call displacement
    // (0x00479b8d - 0xb2d); the signature is the oracle's. Nothing else about the body is claimed.
    cShootingStars(sInitShootingStars *init);
    void ShutDownObject();       // 0x004794d0
    void Render();               // 0x00479a90 -- enqueue the star batch on the render context
};

#endif // LR2_SHOOTINGSTARS_H
