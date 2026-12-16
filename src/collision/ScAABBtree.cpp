// ScAABBtree.cpp — scAABBtree teardown (PS2 oracle: scAABBtree.cpp per LR2.MAP: __dt__10scAABBtree /
// Reset / GetSubdivisionInfo found in scAABBtree.cpp). PC cluster ~0x00508exx, audited BY ADDRESS. An
// scAABBtree owns tri/vertex heap data (Reset frees + clears it) plus an scMesh sub-object @+8. Backend: base.

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys (0x4a3ed0) / FreeMemory (0x4a4150)
extern void operator delete(void *p);   // 0x004a41b0 (unused here, kept for parity)

#include "ScMesh.h"   // scMesh spine (Delete 0x004fb050 / Reset 0x004fb040)   // scMesh::Delete 0x004fb050 / Reset 0x004fb040 (scMesh @+8)

#include "scFileRead.h"   // scAABBtree (shared definition: members @+0/+4/+8 and the subdivision state)
#include "MathsConstants.h"

// The triangles gathered by the last box query.
scList16 scAABBtree::TriList;   // 0x006fdfd8

// scAABBtree::~scAABBtree()  (OG 0x00508ec0, 0x12 bytes; PS2 0x269830, non-virtual RealDtor) — Reset this tree
// (frees its owned heap buffers + clears state) then Delete the embedded scMesh (@+8). this-null-guard +
// op-delete of the tree itself live in the scalar-deleting wrapper. Body-confirmed == PS2 (PS2 inlines the
// Reset body + a second scMesh delete; the PC build outlines Reset and keeps two calls — PC is canonical).
scAABBtree::~scAABBtree()
{
    Reset();
    m_mesh.Delete();
}

// scAABBtree::Reset()  (OG 0x00508e50, 0x64 bytes; PS2 0x269970) — free the owned index/vertex buffer (@+0)
// through the memory system, tear down the embedded scMesh (@+8: Delete then Reset), clear @+0/+4, then zero
// the eight subdivision-state fields (@+0x94..+0xb0). Body-confirmed == PS2 scAABBtree::Reset.
void scAABBtree::Reset()
{
    if (m_nodes != 0) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory(m_nodes);
    }
    m_mesh.Delete();
    m_nodes = 0;
    m_numNodes = 0;
    m_mesh.Reset();
    m_axisFlags = 0;
    m_numAxes = 0;
    m_min.x = 0;
    m_min.y = 0;
    m_min.z = 0;
    m_max.x = 0;
    m_max.y = 0;
    m_max.z = 0;
}
