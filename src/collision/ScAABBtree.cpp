// ScAABBtree.cpp — scAABBtree teardown (PS2 oracle: scAABBtree.cpp per LR2.MAP: __dt__10scAABBtree /
// Reset / GetSubdivisionInfo found in scAABBtree.cpp). PC cluster ~0x00508exx, audited BY ADDRESS. An
// scAABBtree owns tri/vertex heap data (Reset frees + clears it) plus an scMesh sub-object @+8. Backend: base.

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys (0x4a3ed0) / FreeMemory (0x4a4150)
extern void operator delete(void *p);   // 0x004a41b0 (unused here, kept for parity)

#include "ScMesh.h"   // scMesh spine (Delete 0x004fb050 / Reset 0x004fb040)   // scMesh::Delete 0x004fb050 / Reset 0x004fb040 (scMesh @+8)

struct scAABBtree {
    void *buf;         // +0x00  owned index/vertex heap buffer (freed via the memory system)
    void Reset();      // 0x00508e50 — free the tri/vertex heap data + clear the record
    ~scAABBtree();     // 0x00508ec0
};

// scAABBtree::~scAABBtree()  (OG 0x00508ec0, 0x12 bytes; PS2 0x269830, non-virtual RealDtor) — Reset this tree
// (frees its owned heap buffers + clears state) then Delete the embedded scMesh (@+8). this-null-guard +
// op-delete of the tree itself live in the scalar-deleting wrapper. Body-confirmed == PS2 (PS2 inlines the
// Reset body + a second scMesh delete; the PC build outlines Reset and keeps two calls — PC is canonical).
scAABBtree::~scAABBtree()
{
    Reset();
    ((scMesh *)((char *)this + 8))->Delete();
}

// scAABBtree::Reset()  (OG 0x00508e50, 0x64 bytes; PS2 0x269970) — free the owned index/vertex buffer (@+0)
// through the memory system, tear down the embedded scMesh (@+8: Delete then Reset), clear @+0/+4, then zero
// the eight subdivision-state fields (@+0x94..+0xb0). Body-confirmed == PS2 scAABBtree::Reset.
void scAABBtree::Reset()
{
    if (this->buf != 0) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory(this->buf);
    }
    scMesh *mesh = (scMesh *)((char *)this + 8);
    mesh->Delete();
    this->buf = 0;
    *(int *)((char *)this + 4) = 0;
    mesh->Reset();
    *(int *)((char *)this + 0x94) = 0;
    *(int *)((char *)this + 0x98) = 0;
    *(int *)((char *)this + 0x9c) = 0;
    *(int *)((char *)this + 0xa0) = 0;
    *(int *)((char *)this + 0xa4) = 0;
    *(int *)((char *)this + 0xa8) = 0;
    *(int *)((char *)this + 0xac) = 0;
    *(int *)((char *)this + 0xb0) = 0;
}
