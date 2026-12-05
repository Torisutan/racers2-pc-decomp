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

// PC vtable 0x00535488 and PAL cPS2VertexBuffer vtable 0x0039b3d0.
// GetVector(int) occupies slot 21 on PC and slot 22 on PAL.
struct cVertexBuffer {
    virtual void v00();
    virtual int Open(int first, int count, int write, int flags);
    virtual void Close(int write);
    virtual void v03(); virtual void v04(); virtual void v05(); virtual void v06();
    virtual void SetDirectAccess(int enable);
    virtual void v08(); virtual void v09(); virtual void v10();
    virtual int GetVertexSize();
    virtual int GetCapacity_v12();     // GetNumVertices on the PAL vtable
    virtual int GetNumTextureCoords();
    virtual char *GetVertexOffset(int index);
    virtual int GetVectorOffset();
    virtual int GetNormalOffset();
    virtual int GetColourOffset();
    virtual int GetTextureCoordsOffset();
    virtual void SetVertex(int index);
    virtual void SetNextVertex();
    virtual Vector *GetVector();
    virtual Vector *GetVector(int index);
};

// The index buffer a vzTrianglePack writes into (LR2.MAP: SetBuffer__14vzTrianglePackFP16cPrimitiveBuffer).
// Slots 1/2 match Models.cpp's cPrimBufView (+0x4 lock/reserve returning 1, +0x8 finalise(1,1)).
struct cPrimitiveBuffer {
    virtual void v00();
    virtual int  Lock_v01(int a, int count, int c);   // +0x4  returns 1 on success
    virtual void Unlock_v02(int a, int b);            // +0x8
    int numIndices;                                   // +0x4  (PS2 +0x0) -- Overflow/Build use numIndices/3

    char unmodelled08[8];                  // +0x08..0x0f, not accessed here
    unsigned short *indexBase;             // +0x10, PAL +0x0c
    unsigned short *nextIndex;             // +0x14, PAL +0x10

    void StackTriangles(unsigned short *tris, int numTris, int baseVertex, int strideBytes, int reverseWinding); // 0x00502a90
};

struct vzPhysics {
    Vector pos;     // +0x00
    Matrix ori;     // +0x0c
    Vector scale;   // +0x30

    vzPhysics(const Vector &p, const Matrix &o, const Vector &s);   // 0x00502b30
    void InverseTransform(Vector &v);                                // 0x00502bf0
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

    void Reset(int elementCount, unsigned short *tris, int strideBytes); // folded with the vertex Reset
    void SetBuffer(cPrimitiveBuffer *primitiveBuffer); // folded with the vertex SetBuffer
    int  Overflow(int n);                    // 0x00502cc0
    void Build(int baseVertex, int n, int c);   // 0x00502a20
};

#endif // LR2_VISUALIZATIONOBJECTSINTERNAL_H
