#ifndef LR2_RENDERQUAD_H
#define LR2_RENDERQUAD_H

// The 0x70-byte textured-quad record handed to sRenderContext::DrawBatch in mode 3. SHARED by cQuadRing
// (Laser.cpp, 8 records) and cExplosionBlastRing (24 records @+0x08): both lay out 4 vertices at stride
// 0x18 after a 0x10-byte header, both construct the vertex array with ArrayConstruct(rec+0x10, 0x18, 4)
// and store 2 at +0x00. Type and member NAMES are ours [inferred]; cBGRA is PS2-attested
// (cQuadRing::Build(const cVectorRing&,const cVectorRing&,const cBGRA&)).
#include "Maths.h"
#include "BGRA.h"

struct sQuadVertex {
    Vector pos;               // +0x00
    cBGRA  colour;            // +0x0c  (alpha = +0x0f)
    float  u, v;              // +0x10 / +0x14
};
typedef char _chk_quadvtx[(sizeof(sQuadVertex) == 0x18) ? 1 : -1];

struct sRenderQuad {
    int         m_kind;       // +0x00  ctor stores 2 (both owners)
    int         m_mode;       // +0x04  BlastRing::Initialise 4, cQuadRing::Build 1
    int         _unk08;       // +0x08
    int         m_material;   // +0x0c  BlastRing: material handle (-1 = none); the ctor clears its high half
    sQuadVertex v[4];         // +0x10
};
typedef char _chk_renderquad[(sizeof(sRenderQuad) == 0x70) ? 1 : -1];

#endif // LR2_RENDERQUAD_H
