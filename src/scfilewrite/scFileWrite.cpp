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
// scAABBtree / scTerrain -- the two Write children of scShape::Write. Their declarations live with the
// Read side in scFileRead.h; included from the .cpp so neither header's closure changes.
#include "scFileRead.h"

// The CRT memcpy as an INTRINSIC. VC6 does expand it inline for a RUNTIME size -- verified with a
// standalone probe, which emits shr ecx,2 / rep movsd / and ecx,3 / rep movsb.
#include <string.h>
#pragma intrinsic(memcpy)

// fmemcpy -- the TU's own copy helper. LR2.MAP lists `fmemcpy__FPvPCvi (scFile Write.cpp)` in the
// ADDRESS-LESS symbol list, which is where a helper the PS2 INLINED gets named. Kept because the oracle
// attests it; currently TRANSPARENT -- calling memcpy directly and calling it through this wrapper both
// produce identical code, so the wrapper is not what is costing the residual (see the row's match note).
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
    int n = *(int *)((char *)this + 0xc) * 0x1c;
    fmemcpy(cur, *(void **)this, n);
    cur = buf + n;
    total += n;
    int n2 = *(int *)((char *)this + 8) * 0x18;
    fmemcpy(cur, *(void **)((char *)this + 4), n2);
    total += n2;
    return (int)cur + n2;
}

// scTerrain::Write(char*, int&, int)  (OG 0x004fade0, 0x1a; PS2 0x00269780) -- the whole body is a
// forward to the owned scMesh at +4, exactly as scTerrain::Read forwards to scMesh::Read at the same
// offset. The OG is six instructions: reload the three arguments, add 4 to this, tail into scMesh::Write.
int scTerrain::Write(char *buf, int &total, int mode)
{
    return ((scMesh *)((char *)this + 4))->Write(buf, total, mode);
}

// scAABBtree::Write(char*, int&, int)  (OG 0x004facd0, 0x5e; PS2 0x00269400) -- copy the node array
// (count @+4, pointer @+0) at STRIDE 2, advance the running total, then hand the advanced cursor to the
// owned scMesh at +8. The stride is not assumed: scAABBtree::Read advances its cursor by the same n*2.
int scAABBtree::Write(char *buf, int &total, int mode)
{
    int n = *(int *)((char *)this + 4) * 2;
    fmemcpy(buf, *(void **)this, n);
    total += n;
    return ((scMesh *)((char *)this + 8))->Write(buf + n, total, mode);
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
    if (*(void **)this != 0) {
        fmemcpy(cur, *(void **)this, 0x100);
        cur = buf + 0x100;
        total += 0x100;
    }
    if (*(void **)((char *)this + 4) != 0) {
        fmemcpy(cur, *(void **)((char *)this + 4), 0x14);
        cur += 0x14;
        total += 0x14;
    }
    int n = *(int *)((char *)this + 0x10) * 0x14;
    fmemcpy(cur, *(void **)((char *)this + 8), n);
    cur += n;
    total += n;
    int n2 = *(int *)((char *)this + 0x14) * 0x3c;
    fmemcpy(cur, *(void **)((char *)this + 0xc), n2);
    cur += n2;
    total += n2;
    if (*(void **)this != 0)
        cur = (char *)((scAABBtree *)*(void **)this)->Write(cur, total, mode);
    if (*(void **)((char *)this + 4) != 0)
        cur = (char *)((scTerrain *)*(void **)((char *)this + 4))->Write(cur, total, mode);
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
    return ((scMesh *)((char *)this + 4))->Read(cursor);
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

// scChilds collection @cCollisionShell+0x38 -- declared-only view (scChilds::Write 0x004fa670). scShape
// needs no view here: this TU has the REAL scShape from scFileRead.h, whose Write it already defines.
struct scChildsWriteView { void Write(char *dst, int &err, int size); };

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
void cCollisionShell::Write(char *dst, int &err, int size)
{
    err = 0;
    fmemcpy(dst, this, 0x50);
    *(int *)(dst + 0x4c) = 0;
    err += 0x50;
    char *p = (char *)((scShape *)((char *)this + 4))->Write(dst + 0x50, err, size);
    ((scChildsWriteView *)((char *)this + 0x38))->Write(p, err, size);
}
