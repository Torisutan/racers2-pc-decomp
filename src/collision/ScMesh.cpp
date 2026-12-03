// ScMesh.cpp — scMesh teardown (PS2 oracle: scMesh.cpp per LR2.MAP: Delete/Reset found in scMesh.cpp).
// PC cluster ~0x004fb0xx, audited BY ADDRESS. An scMesh owns two heap buffers (@+0 vertices, @+4 indices).
// Backend: base.

extern void operator delete(void *p);   // 0x004a41b0 engine op-delete

#include "ScMesh.h"   // scMesh spine (this TU is its LR2.MAP home; definition moved to the header)
#include "Maths.h"    // Vector -- scVertex holds two of them

// scMesh::Delete()  (OG 0x004fb050, 0x2b bytes; PS2 0x261100) — op-delete the two owned heap buffers (@+4
// then @+0) if present, then Reset the record. Body-confirmed == PS2 (PS2 renders the frees as delete[] with
// the alloc-header offset + inlines Reset; the PC build calls plain operator delete + the out-of-line Reset).
void scMesh::Delete()
{
    if (*(void **)((char *)this + 4) != 0)
        operator delete(*(void **)((char *)this + 4));
    if (*(void **)this != 0)
        operator delete(*(void **)this);
    Reset();
}

// scMesh::Reset()  (OG 0x004fb040, 0xe bytes; PS2 0x2610e0) — zero the four record fields (in OG store order
// @+0, +4, +0xc, +8). Body-confirmed == PS2 (inlined into Delete on PS2).
void scMesh::Reset()
{
    *(int *)this = 0;
    *(int *)((char *)this + 4) = 0;
    *(int *)((char *)this + 0xc) = 0;
    *(int *)((char *)this + 8) = 0;
}

// scVertex now lives in ScMesh.h, this TU's spine header, PROMOTED there 2026-09-02 tick 219. The old
// note here said TU-local cost no header closure and Allocate was its only consumer; a second consumer
// then appeared (scTriangle::ResetIndices in scFile Read.cpp) that needs the COMPLETE type for pointer
// arithmetic, so keeping it local would have meant a duplicate view -- exactly what ScMesh.h exists to
// prevent. Same definition, same layout; this TU is unchanged.

// scMesh::Allocate(int, int)  OG 0x004fb080 size 0xf8; oracle Allocate__6scMeshFii, scMesh.cpp
// (confirmed by enumerating the class's whole method set, not by grepping the addressed table).
// Release what the mesh owns, allocate the index and vertex buffers, zero the vertices.
// Callees all rowed DONE: scMesh::Delete 0x004fb050 and operator new 0x004a4190 twice.
//
// THE ZEROES COME FROM TWO HOISTED TEMPORARIES, not from a per-element constructor. Hand-written
// stores scored 19.0 percent and an explicit per-element default constructor 19.8, because VC6 folds
// both; two loop-invariant Vector temporaries declared before the loop reach 33.3 and put the six
// zeroes in stack slots, which is what the OG does.
//
// AND `nTris--` IS DEAD BUT REAL, which took three ticks to settle. Tracking esp through the four
// pushes shows the decrement writes the PARAMETER's own stack slot, and that slot is later reused as
// the loop counter and overwritten before the loop runs. So the store is never observed -- VC6 simply
// does not eliminate a dead store to a parameter. It is a genuine source statement, not a
// misreading, and the body can be believed.
void scMesh::Allocate(int nVerts, int nTris)
{
    Delete();

    void *idx = ::operator new(nTris * 28);
    if (idx != 0)
        nTris--;
    else
        idx = 0;
    *(void **)((char *)this + 0) = idx;

    scVertex *verts = (scVertex *)::operator new(nVerts * 0x18);
    if (verts == 0) {
        *(int *)((char *)this + 4) = 0;
        return;
    }

    int i = nVerts - 1;
    if (i >= 0) {
        scVertex *p = verts;
        i++;
        Vector za(0.0f, 0.0f, 0.0f);
        Vector zb(0.0f, 0.0f, 0.0f);
        do {
            p->m_a = za;
            p->m_b = zb;
            p++;
        } while (--i != 0);
    }
    *(int *)((char *)this + 4) = nVerts;
}
