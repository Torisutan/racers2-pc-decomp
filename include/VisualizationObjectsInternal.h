#ifndef LR2_VISUALIZATIONOBJECTSINTERNAL_H
#define LR2_VISUALIZATIONOBJECTSINTERNAL_H

// Visualization Objects Internal.cpp -- the vertex/triangle "packs" and the vzPhysics transform the debug
// visualiser (Visualization Objects.cpp) builds its meshes with. PS2 oracle: LR2.MAP lists every class and
// method used here in "Visualization Objects Internal.cpp"; PC obj 0x00501de0..0x00502ce9.
//
// Layouts are measured from the PC bodies and agree with the PS2 twins field-for-field (PC has the vptr of
// the render buffers at +0 where the PS2 build has it at the end -- ABI, not layout).

#include "Maths.h"

struct cRGBA;

#include "VertexBuffer.h"
#include "PrimitiveBuffer.h"

struct vzPhysics {
    Vector pos;     // +0x00
    Matrix ori;     // +0x0c
    Vector scale;   // +0x30

    vzPhysics(const Vector &p, const Matrix &o, const Vector &s);   // 0x00502b30
    void InverseTransform(Vector &v);                                // 0x00502bf0
    void Transform(Vector &v, Matrix &m);                            // 0x00502b80
    void Transform(Vector *v);                                       // 0x00502c40
};

struct vzVertexPack {
    Vector        *verts;    // +0x0
    int            strideBytes; // +0x4
    cVertexBuffer *buffer;   // +0x8
    int            elementCount; // +0xc

    vzVertexPack();                                      // 0x005029f0 (vzTrianglePack() folded here)
    void Reset(int elementCount, Vector *verts, int strideBytes);     // 0x005028d0 (vzTrianglePack::Reset folded here)
    void SetBuffer(cVertexBuffer *vertexBuffer);         // 0x00502a10, folded
    void Build(int firstVertex, cRGBA colour, vzPhysics *world, vzPhysics *local); // 0x005028f0
    int  Overflow(int n);                                // 0x00502c90
};

struct vzTrianglePack {
    unsigned short   *tris;     // +0x0
    int               strideBytes; // +0x4
    cPrimitiveBuffer *buffer;   // +0x8
    int               elementCount; // +0xc

    vzTrianglePack();                        // folded with the vertex constructor
    void Reset(int elementCount, unsigned short *tris, int strideBytes); // folded with the vertex Reset
    void SetBuffer(cPrimitiveBuffer *primitiveBuffer); // folded with the vertex SetBuffer
    int  Overflow(int n);                    // 0x00502cc0
    void Build(int baseVertex, int n, int c);   // 0x00502a20
};

// The generic unit meshes (LR2.MAP Viz*Generic__FP6VectorRiPUsRi): fill a vertex and an index array and
// return their counts through the two references.
int VizCubeGeneric(Vector *v, int &numVerts, unsigned short *indices, int &numIndices);       // 0x00501e70
int VizConeGeneric(Vector *v, int &numVerts, unsigned short *indices, int &numIndices);       // 0x00502000
int VizSphereGeneric(Vector *v, int &numVerts, unsigned short *indices, int &numIndices);     // 0x00502180
int VizArrowGeneric(Vector *v, int &numVerts, unsigned short *indices, int &numIndices);      // 0x00502340
int VizCylinderGeneric(Vector *v, int &numVerts, unsigned short *indices, int &numIndices);   // 0x00502550

#endif // LR2_VISUALIZATIONOBJECTSINTERNAL_H
