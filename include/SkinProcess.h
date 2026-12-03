#ifndef LR2_SKINPROCESS_H
#define LR2_SKINPROCESS_H

// Skin Process.cpp -- cRenderSkin, the CPU vertex-skinning pass. PS2 twin Skin Process.cpp / cRenderSkin
// (ProcessBlendVertices__11cRenderSkinFv @0x227de0). Fields addressed by raw offset; only the members this
// TU touches are named, the rest stays padding.
//
// NOTE ON THE NAME: src/models/Models.cpp reaches ~cRenderSkin (0x004e8030) through a deliberately uniquely
// named local view, `cModelRenderSkin`, so there is no collision with the canonical struct defined here.

#include "Maths.h"    // Vector, Quaternion, Matrix (Matrix::operator=(const Quaternion&) 0x004a4d30)

// One animated bone, as laid out in the skeleton's bone array (stride 0x48).
struct sSkinBone {
    char       pad00[0x2c];     // +0x00
    Quaternion rot;             // +0x2c  orientation, converted to a Matrix per frame
    Vector     pos;             // +0x3c  translation
};                              // +0x48

// The object hanging off cRenderSkin+0x00 that owns the bone array. Only the two fields read here are named.
struct cSkinSkeleton {
    char       pad000[0x190];   // +0x000
    int        boneCount;       // +0x190
    sSkinBone *bones;           // +0x194
};

// One influence of a bone on a vertex: the bone-local position plus a 8.8 fixed-point weight.
struct sBlendInfluence {
    Vector pos;                 // +0x00  position in that bone's space
    short  weight;              // +0x0c  fixed-point, scaled by 1/256
    short  bone;                // +0x0e  index into the bone array
};                              // +0x10

// A skinned vertex: up to two influences, the blended result, and the live influence count.
struct sBlendVertex {
    sBlendInfluence inf[2];     // +0x00, +0x10
    Vector          out;        // +0x20  written by ProcessBlendVertices
    short           count;      // +0x2c  1 => single bone (fast path), 2 => blended
    short           pad2e;      // +0x2e
};                              // +0x30

struct cModel;
struct cFile;

struct cRenderSkin {
    // PROMOTED here 2026-08-01 from a .cpp-LOCAL definition in src/models/Models.cpp. The spine ratchet
    // caught the collision the moment this header was added, which is exactly what it is for: two
    // definitions of one class is the defect, and the fix is to promote the canonical, never to keep both.
    // Models.cpp needs only the ctor; this TU needs only the layout; both now come from one definition.
    cRenderSkin(cModel *m, cFile &f);   // 0x004e7f10 (parses the SKN0 chunk against the model)

    cSkinSkeleton *skel;        // +0x00
    char           pad04[0x0c - 0x04];
    int            vertexCount; // +0x0c
    char           pad10[0x14 - 0x10];
    int            dirty;       // +0x14  set when the pose changes; cleared by ProcessBlendVertices
    sBlendVertex  *verts;       // +0x18

    void ProcessBlendVertices();    // 0x004e8090
};

#endif // LR2_SKINPROCESS_H
