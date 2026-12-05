#ifndef LR2_VERTEXBUFFERS_H
#define LR2_VERTEXBUFFERS_H

// VertexBuffers.cpp -- the PC vertex/index-buffer compiland (code band 0x4e9420..0x4ea3e0; filename inferred,
// see the TU head). Its globals are declared here once.

// [inferred] gates direct vertex-buffer access. Both OG readers sit inside this compiland's code band:
// 0x004e9d80 (VertexBuffers.cpp) and cPS2PrimitiveBuffer::SetDirectAccess 0x004e9fa0.
extern int gDirectVertexAccess; // 0x00653010

#endif // LR2_VERTEXBUFFERS_H
