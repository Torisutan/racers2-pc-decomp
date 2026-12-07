// scFile Write.cpp -- the collision-shell binary WRITER (PS2 oracle: scFile Write.cpp). Backend base.
//
// TU created 2026-09-02 tick 220. The oracle puts five Write methods in this compiland --
// cCollisionShell::Write, scShape::Write, scAABBtree::Write, scMesh::Write and scTerrain::Write -- plus a
// file-local fmemcpy helper that appears only in the ADDRESS-LESS symbol list, i.e. the PS2 inlined it.
//
// !! ATTRIBUTION DEBT, recorded rather than silently worked around: cCollisionShell::Write 0x004fab00 is
// already rowed against src/collision/ScShell.cpp, but the oracle files it in scFile Write.cpp, so it
// belongs HERE. One OG .obj is one src file, so that row should migrate to this TU. Not moved in this
// tick because it is REIMPLEMENTED and moving it means re-measuring and re-banking it; doing that as a
// drive-by would break the rule against editing a REIMPLEMENTED row's source without re-banking it.

#include "ScMesh.h"
#include "ScSphere.h"   // scSphere -- scShape::Write copies m_numSpheres * sizeof(scSphere)
// scAABBtree / scTerrain -- the two Write children of scShape::Write. Their declarations live with the
// Read side in scFileRead.h; included from the .cpp so neither header's closure changes.
#include "scFileRead.h"

// The CRT memcpy as an INTRINSIC. VC6 does expand it inline for a RUNTIME size -- verified with a
// standalone probe, which emits shr ecx,2 / rep movsd / and ecx,3 / rep movsb.
#include <string.h>
#pragma intrinsic(memcpy)

// fmemcpy -- the TU's own copy helper. LR2.MAP lists `fmemcpy__FPvPCvi (scFile Write.cpp)` in the
// ADDRESS-LESS symbol list, which is where a helper the PS2 INLINED gets named. PC BODY IS HAND ASM (07.12.2026):
// the OG copies with an EBP frame + jecxz-guarded rep movsd / rep movsb, the inline-asm memcpy idiom, so
// every Write here is FLOOR-NEEDS-ASM until the helper gets a ruling like FloatToInt. This C body (the
// memcpy intrinsic) is the raw-free stand-in meanwhile.
static __forceinline void fmemcpy(void *dst, const void *src, int n)
{
    memcpy(dst, src, n);
}

// scMesh::Write(char*, int&, int)  (OG 0x004fad40, 0x99; PS2 0x00269530) -- serialise the mesh's two
// arrays into the output buffer: the triangles (count @+0xc, stride 0x1c, pointer @+0) followed by the
// vertices (count @+8, stride 0x18, pointer @+4). After each block the running total is advanced through
// the int& and the local cursor moves on. Returns the cursor past both blocks.
// The third parameter is never read in this body; the signature is the family's, shared with
// cCollisionShell::Write / scShape::Write / scAABBtree::Write / scTerrain::Write.
int scMesh::Write(char *buf, int &total, int mode)
{
    char *cur = buf;
    int n = m_numTriangles * sizeof(scTriangle);
    fmemcpy(cur, m_triangles, n);
    cur = buf + n;
    total += n;
    int n2 = m_numVertices * sizeof(scVertex);
    fmemcpy(cur, m_vertices, n2);
    total += n2;
    return (int)cur + n2;
}

// scTerrain::Write(char*, int&, int)  (OG 0x004fade0, 0x1a; PS2 0x00269780) -- the whole body is a
// forward to the owned scMesh at +4, exactly as scTerrain::Read forwards to scMesh::Read at the same
// offset. The OG is six instructions: reload the three arguments, add 4 to this, tail into scMesh::Write.
int scTerrain::Write(char *buf, int &total, int mode)
{
    return m_mesh.Write(buf, total, mode);
}

// scAABBtree::Write(char*, int&, int)  (OG 0x004facd0, 0x5e; PS2 0x00269400) -- copy the node array
// (count @+4, pointer @+0) at STRIDE 2, advance the running total, then hand the advanced cursor to the
// owned scMesh at +8. The stride is not assumed: scAABBtree::Read advances its cursor by the same n*2.
int scAABBtree::Write(char *buf, int &total, int mode)
{
    int n = m_numNodes * sizeof(unsigned short);
    fmemcpy(buf, m_nodes, n);
    total += n;
    return m_mesh.Write(buf + n, total, mode);
}

// scShape::Write(char*, int&, int)  (OG 0x004fab80, 0x14f; PS2 0x00269000, 0x3f8) -- serialise the shape
// in the SAME ORDER scShape::Read publishes it, with the same four constants that function already
// byte-matches on: an optional 0x100 block at +0, an optional 0x14 block at +4, then count @+0x10 at
// stride 0x14 and count @+0x14 at stride 0x3c, each block advancing both the cursor and the running
// total. Finally it forwards to the two children -- the scAABBtree at +0 and the scTerrain at +4 --
// each guarded by the same non-null test that guarded its block above.
int scShape::Write(char *buf, int &total, int mode)
{
    char *cur = buf;
    if (m_tree != 0) {
        fmemcpy(cur, m_tree, 0x100);
        cur = buf + 0x100;
        total += 0x100;
    }
    if (m_terrain != 0) {
        fmemcpy(cur, m_terrain, sizeof(scTerrain));
        cur += sizeof(scTerrain);
        total += sizeof(scTerrain);
    }
    int n = m_numSpheres * sizeof(scSphere);
    fmemcpy(cur, m_spheres, n);
    cur += n;
    total += n;
    int n2 = m_numBoxes * sizeof(scOBox);
    fmemcpy(cur, m_boxes, n2);
    cur += n2;
    total += n2;
    if (m_tree != 0)
        cur = (char *)m_tree->Write(cur, total, mode);
    if (m_terrain != 0)
        cur = (char *)m_terrain->Write(cur, total, mode);
    return (int)cur;
}

// ---------------------------------------------------------------------------------------------------
// MOVED HERE FROM src/scfileread/scFileRead.cpp AT t1241. The name says Read, but LR2.MAP puts
// scTerrain::Read(char*) in scFile Write.cpp -- PS2 .text 0x00269520, between scAABBtree::Write
// (0x00269400) and scMesh::Write (0x00269530). The PC side holds the SAME five functions in the
// SAME order (0x004fab80 / 0x004facd0 / 0x004fad30 / 0x004fad40 / 0x004fade0), so this body sits
// in the identical slot of a five-long order-preserving run. A method's NAME is not its compiland.
// scTerrain::Read(char*)  (OG 0x004fad30, 0x10) -- the whole body is a forward to the owned scMesh at +4.
// NOTE A GENUINE PC/PS2 DIVERGENCE: the PS2 twin 0x00269520 is EIGHT bytes, i.e. `jr ra` + `nop`, an empty
// stub that cannot contain a call. The PC build really does read the terrain mesh here.
int scTerrain::Read(int cursor)
{
    return m_mesh.Read(cursor);
}

// ---------------------------------------------------------------------------------------------------
// MOVED HERE FROM src/collision/ScShell.cpp AT t1249 -- PAYING THE DEBT THIS FILE'S OWN HEADER
// RECORDED AT TICK 220 (see the top of this file). The oracle:
//
//   16] Write__15cCollisionShellFPcRii (func,global) found in scFile Write.cpp
//
// and the PC ADDRESS agrees independently: 0x004fab00 OPENS this compiland's block. Every rowed body
// below it -- scShape::Write 0x004fab80, scAABBtree::Write 0x004facd0, scTerrain::Read 0x004fad30,
// scMesh::Write 0x004fad40, scTerrain::Write 0x004fade0 -- is scFile Write.cpp, and every rowed body
// above it (0x004fa8f0..0x004faa90) is scFile Read.cpp. It sat 0x23000 from ScShell.cpp's own cluster.
//
// WHY THE DEFERRAL OUTLIVED ~1029 TICKS: the note was prose in a comment, and the ledger row's `owner`
// read `Collision System.cpp` -- A NAME THAT DOES NOT EXIST IN LR2.MAP AT ALL. So the owner-keyed
// sweeps bucketed it to a compiland that is not in the 465-name set and reported nothing, while the
// only record of the debt was a paragraph nothing joins on.
//
// The deferral's stated reason -- "moving it means re-measuring and re-banking it" -- was correct and
// was honoured: the function was measured before the move and again after, in this TU.

#include "CollisionSystem.h"   // cCollisionShell + its Write declaration (0x004fab00); no scShape/
                               // scMesh/scTerrain definitions in its closure, so no clash with the above

// cCollisionShell::Write(char*, int&, int)  (OG 0x004fab00, 0x74 bytes) -- serialise the shell: copy the
// 0x50-byte header, blank the child-pointer slot at +0x4c in the COPY (not in `this`), account for the
// header in the running byte count, then let the embedded scShape (@+0x4) and scChilds (@+0x38) append
// themselves. scShape::Write returns the advanced cursor.
//
// BUILT WITH /Oy- : the OG has a FRAME-POINTER prologue (push ebp / mov ebp,esp, args at [ebp+8..]),
// which /O2 alone cannot produce because /O2 implies /Oy. Per-function flags variant, see the row.
//
// `err` is written then RE-READ (`mov [ebx],0` ... `mov ecx,[ebx]` / `add ecx,0x50`) rather than
// constant-folded, so the source really does assign 0 and then compound-add.
char *cCollisionShell::Write(char *dst, int &err, int size)
{
    err = 0;
    fmemcpy(dst, this, sizeof(cCollisionShell));
    ((cCollisionShell *)dst)->m_unk4c = 0;
    err += sizeof(cCollisionShell);
    char *p = (char *)m_shape.Write(dst + sizeof(cCollisionShell), err, size);
    return m_childs.Write(p, err, size);
}
