// Visualization Objects Internal.cpp -- vzVertexPack / vzTrianglePack / vzPhysics.
//
// TU NAMED BY THE ORACLE: LR2.MAP lists every method below as "found in Visualization Objects Internal.cpp".
// PC obj span 0x00501de0..0x00502ce9 -- a DIFFERENT .obj from Visualization Objects.cpp (0x004e83e0..
// 0x004e8e79, src/viz/VisualizationObjects.cpp), hence its own file (one OG .obj = one src file).
// Functions are written in PC address order (/Gy-).
//
// Outstanding bodies include vzVertexPack::Build, cPrimitiveBuffer::StackTriangles
// and vzPhysics::Transform(Vector&,Matrix&). LoadingScreens.cpp owns the folded
// PC entry shared by the two SetBuffer methods.

#include "VisualizationObjectsInternal.h"

// vzVertexPack::Reset(int,Vector*,int)  (OG 0x005028d0, 0x17 bytes; PS2 0x002d4800)
// ICF-folded with vzTrianglePack::Reset(int,unsigned short*,int) -- identical bodies.
void vzVertexPack::Reset(int n, Vector *v, int stride)
{
    elementCount = n;
    verts = v;
    strideBytes = stride;
}

// PAL 0x002d49f0 is a separate method. The PC shares the vertex Reset body.
void vzTrianglePack::Reset(int n, unsigned short *indices, int stride)
{
    elementCount = n;
    tris = indices;
    strideBytes = stride;
}

// vzVertexPack::vzVertexPack()  (OG 0x005029f0, 0x12 bytes; PS2 0x002d47b0)
// ICF-folded with vzTrianglePack::vzTrianglePack().
vzVertexPack::vzVertexPack()
{
    Reset(0, 0, 0);
}

vzTrianglePack::vzTrianglePack()
{
    Reset(0, 0, 0);
}

// The two pack setters share the PC body also emitted for SetLoadingProgress.
void vzVertexPack::SetBuffer(cVertexBuffer *vertexBuffer)
{
    buffer = vertexBuffer;
}

void vzTrianglePack::SetBuffer(cPrimitiveBuffer *primitiveBuffer)
{
    buffer = primitiveBuffer;
}

// vzTrianglePack::Build(int,int,int)  (OG 0x00502a20, 0x66 bytes; PS2 0x002d4a00)
void vzTrianglePack::Build(int baseVertex, int n, int c)
{
    int total = elementCount + n;
    if (total <= buffer->numIndices / 3 && buffer->Open(0, total * 3, 1) == 1) {
        buffer->StackTriangles(tris, elementCount, baseVertex, strideBytes, c);
        buffer->Close(1, 1);
    }
}

// vzPhysics::vzPhysics(const Vector&,const Matrix&,const Vector&)  (OG 0x00502b30, 0x44 bytes; PS2 0x002d4bb0)
vzPhysics::vzPhysics(const Vector &p, const Matrix &o, const Vector &s)
    : pos(p), ori(o), scale(s)
{
}

// vzPhysics::Transform(Vector&,Matrix&)  (OG 0x00502b80, 0x6f bytes)
void vzPhysics::Transform(Vector &v, Matrix &m)
{
    v.x *= scale.x;
    v.y *= scale.y;
    v.z *= scale.z;
    v *= ori;
    v.x += pos.x;
    v.y += pos.y;
    v.z += pos.z;
    Matrix local = m;
    m.GetMatMul(ori, local);
}

// vzPhysics::InverseTransform(Vector&)  (OG 0x00502bf0, 0x49 bytes; PS2 0x002d4d30)
void vzPhysics::InverseTransform(Vector &v)
{
    v.x -= pos.x;
    v.y -= pos.y;
    v.z -= pos.z;
    v.TransposedMatMul(ori);
    v.x /= scale.x;
    v.y /= scale.y;
    v.z /= scale.z;
}

// vzPhysics::Transform(Vector*)  (OG 0x00502c40, 0x49 bytes; PS2 0x002d4dd0)
void vzPhysics::Transform(Vector *v)
{
    v->x *= scale.x;
    v->y *= scale.y;
    v->z *= scale.z;
    *v *= ori;
    v->x += pos.x;
    v->y += pos.y;
    v->z += pos.z;
}

// vzVertexPack::Overflow(int)  (OG 0x00502c90, 0x21 bytes; PS2 0x002d4e70)
int vzVertexPack::Overflow(int n)
{
    return n + elementCount > buffer->GetNumVertices();
}

// vzTrianglePack::Overflow(int)  (OG 0x00502cc0, 0x29 bytes; PS2 0x002d4ec0)
int vzTrianglePack::Overflow(int n)
{
    return n + elementCount > buffer->numIndices / 3;
}

// cPrimitiveBuffer::StackTriangles(unsigned short*,int,int,int,int)  (OG 0x00502a90, 0xa0 bytes; PS2
// StackTriangles__16cPrimitiveBufferFPUsiiii 0x002d4ad0, adjacent to vzTrianglePack::Build, its only caller).
// Appends numTris triangles to the open index stream, rebased by baseVertex; reverseWinding swaps the last two
// corners. The source triangles are walked by a RUNTIME byte stride (strideBytes), as on PS2.
void cPrimitiveBuffer::StackTriangles(unsigned short *tris, int numTris, int baseVertex, int strideBytes,
                                      int reverseWinding)
{
    int i = 0;
    if (i < numTris) do {
        if (reverseWinding == 0) {
            *nextIndex++ = tris[0] + baseVertex;
            *nextIndex++ = tris[1] + baseVertex;
            *nextIndex++ = tris[2] + baseVertex;
        } else {
            *nextIndex++ = tris[0] + baseVertex;
            *nextIndex++ = tris[2] + baseVertex;
            *nextIndex++ = tris[1] + baseVertex;
        }
        i++;
        tris = (unsigned short *)((char *)tris + strideBytes);
    } while (i < numTris);
}
