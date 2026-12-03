#ifndef LR2_SCMESH_H
#define LR2_SCMESH_H

// scMesh — the collision-geometry record owned by scTerrain (@scTerrain+4) and by an scAABBtree node
// (@node+8). PS2 oracle: scMesh.cpp (LR2.MAP attests scMesh::Delete / scMesh::Reset there); PC cluster
// ~0x004fb0xx, audited BY ADDRESS. An scMesh owns two heap buffers (@+0 vertices, @+4 indices).
//
// SPINE HOME, created 2026-07-30 (alias closure). The definition previously lived .cpp-LOCAL in
// src/collision/ScMesh.cpp, so the two consuming TUs could not reach it and each invented its own view --
// `scMeshDelView` (ScAABBtree.cpp: Delete + Reset) and `scTerrainMeshView` (ScTerrain.cpp: Delete +
// Allocate). Between them that minted FOUR duplicate mangled names for three real functions. Promoting the
// canonical here is what makes the collapse possible at all; a .cpp-local canonical is not reachable, so
// "there is no home" is itself the blocker, not a reason to leave the aliases.
//
// Allocate is declared here from the ScTerrain.cpp view's own attribution (`scMesh::Allocate 0x004fb080`);
// it has no reconstructed body yet, so it stays declared-only.
// scVertex is oracle-attested as a TYPE (__defctor__8scVertexFv in scMesh.cpp) and is 0x18 bytes, two
// Vector triples -- see the canonical definition in src/collision/ScMesh.cpp. Only a POINTER to it is
// needed here, so a forward declaration is enough and no layout is asserted.
#include "Maths.h"    // Vector -- scVertex holds two of them

// scVertex -- oracle-attested as a TYPE (LR2.MAP: __defctor__8scVertexFv in scMesh.cpp,
// Interpolate__8scVertexFRC8scVertexRC8scVertexf in scTriangle.cpp). 0x18 bytes, two Vector triples.
//
// PROMOTED here 2026-09-02 tick 219 from its TU-local home in src/collision/ScMesh.cpp. It had to move:
// scTriangle::ResetIndices does real POINTER ARITHMETIC over this type -- the OG divides a pointer delta
// by 0x18 with the 0x2aaaaaab reciprocal -- so a second consumer needs the COMPLETE type, not a forward
// declaration. Writing that arithmetic on ints instead would let the compiler cancel the divide against
// the re-multiply and emit something else entirely. This header is the documented spine home, so the
// canonical moves here rather than a second TU-local view being minted (see the note at the top).
struct scVertex {
    Vector m_a;
    Vector m_b;
};

// scTriangle -- oracle-attested as a TYPE (scTriangle.cpp owns RayIntersect/Intersect overloads and a
// pTrianglesArray global). STRIDE 0x1c, proved from the bytes four times over: scMesh::Read scales its
// triangle count by 0x1c to advance the cursor; scMesh::ResetTriangleIndices walks the array with
// `add ebx,0x1c`; scMesh::RayIntersect forms an element address as base + idx*28 (`lea edx,[eax*8];
// sub edx,eax; lea ecx,[eax+edx*4]` at 0x004fb41f-0x004fb42b); and MSVC's signed divide-by-28 magic
// 0x92492493 sits at 0x0050b804 and 0x0050c34c (emulated byte-exactly: it computes 4*(n/28) for
// n = 0x1c*i, zero mismatches over i = 0..65535, so it is a /28 and NOT the "/112" algebra an
// earlier packet claimed).
//
// FIELDS SPELLED 2026-10-18 (queue spine-sccoll-sctriangle-layout-scmesh) from two INDEPENDENT T2
// evidence runs, each of which cites the instruction that proves each offset:
//   docs/evidence/collision/evidence-0050b4a0-scTriangle-Intersect-sphere-2026-10-18-tri2.md  section 7.4
//   docs/evidence/collision/evidence-0050bfd0-scTriangle-RayIntersect-cCollisionInfo-2026-10-18-tri3.md  s9
// NO GAP REMAINS: 3 pointers + Vector + float = 0x1c exactly, which is why the `char _pad[0x1c]`
// placeholder could be REPLACED rather than shrunk. The edit is ADDITIVE: sizeof(scTriangle) is 0x1c
// before and 0x1c after -- proven with the toolchain (VC6 negative-array-size typedef assert, with
// non-vacuity controls asserting 0x18 and 0x20 FAIL), not by hand arithmetic. MEMBER NAMES are
// [inferred] from role; only the offsets, the types and the read/write directions are attested.
struct scTriangle {
    scVertex *v0;       // +0x00  dereferenced at [v+0x00/04/08] as a position Vector (0x0050c0c7, 0x0050c0cb)
    scVertex *v1;       // +0x04  (0x0050c088)
    scVertex *v2;       // +0x08  (0x0050c17c, 0x0050c254). That the trio is three POINTERS and not three
                         //        embedded Vectors is proven by indexing them as [this+idx*4] at
                         //        0x0050b8b7 / 0x0050b8cb, and by the plane-slot scan that derefs each
                         //        element and compares its three dwords at 0x0050b989-0x0050b994.
    Vector    normal;   // +0x0c..+0x14  the PLANE NORMAL N: `lea esi,[ebx+0xc]` at 0x0050bfe5, kept live to
                         //        the tail and used as N in the cross/dot chain 0x0050b54f-0x0050b577 and as
                         //        the source of both contact-record normal writes (0x0050c314, 0x0050c368).
    float     planeK;   // +0x18  the PLANE CONSTANT K: the plane is dot(N,X) = K, so the signed distance of
                         //        P is K - dot(N,P). PROVEN as a FLOAT READ on BOTH platforms --
                         //        `fsubr dword ptr [ebx+0x18]` at 0x0050bff4 (the fsubr form is what makes
                         //        it K - dot and not dot - K), and the PS2 twin renders `param_1[6] - dot`.
                         //        UNPROVEN: the STORE site is unread (FL-5), so "plane constant" is a role
                         //        INFERRED from the formula that consumes it. Do not treat it as attested.
    // 0x004fa9e0 (PS2 ResetIndices__10scTriangleFP8scVertexP8scVertex, ADDRESS-LESS list, scFile Read.cpp
    // -- the PS2 inlined it, which is why the call tree shows no child here). Rebases the triangle's three
    // vertex pointers (@+0/+4/+8) from the OLD array base onto the NEW one, dividing each delta by
    // sizeof(scVertex) = 0x18 via the 0x2aaaaaab reciprocal. Arg order is proved by the caller: it pushes
    // the old base first and the new base second, so the NEW base is argument one. [declared-only]
    void ResetIndices(scVertex *newBase, scVertex *oldBase);
};

// scCollEdgeSlot -- one slot of scColl's EDGE array. Stride 0x10 is PROVEN (`shl ecx,4` at 0x0050bcb6
// sizes the index, and scColl::FindEdgeWithPoint 0x0050bbd7-0x0050bbeb scans from base +0x00 stepping
// `add ecx,0x10`, comparing [ecx] against [ecx+4]). The pair is ORDERED, not a min/max pair:
// scColl::FindEdge 0x0050bf06-0x0050bf10 compares v0 then v1 in that order.
struct scCollEdgeSlot {
    scVertex *v0;        // +0x00  while the slot is IN USE. When the slot is FREE this same dword holds
                         //        the next-free index (`mov edx,[ecx+esi]` 0x0050bcb9). The in-use/free
                         //        UNION spelling is UNPROVEN -- either renders the same instructions.
    scVertex *v1;        // +0x04  (`mov [eax],ebx` + `mov [eax+4],edi` at 0x0050bcd4 / 0x0050bcd6)
    char      pad08[8];  // +0x08  UNPROVEN GAP: the stride is 0x10 but NOTHING in any rowed row reads or
                         //        writes +0x08 or +0x0c. Named padding, not a field. Do not invent one.
};

// scColl -- the BOUNDED CONTACT SET that the scMesh / scTriangle Intersect overloads accumulate into.
// PS2 mangling `R6scColl` (LR2.MAP:14283 Intersect__10scTriangleCFRC8scSpherefR6scColl). The type existed
// in NO header and NO .cpp before 2026-10-18 (measured: zero matches for "scColl" across include/*.h and
// src/), which is exactly why rows 0x0050b4a0, 0x0050c410, 0x0050ba00 and 0x0050bc70 were unimplementable.
//
// EVERY OFFSET BELOW IS PROVEN BY AN INSTRUCTION cited in
// docs/evidence/collision/evidence-0050b4a0-scTriangle-Intersect-sphere-2026-10-18-tri2.md section 7.2,
// read off the access bytes of six rowed scColl:: rows, and the TILING CLOSES EXACTLY IN SIX PLACES --
// which is what makes this a measurement rather than a guess:
//   +0x000 + 32*0x10 = +0x200     +0x200 + 32*4   = +0x280      +0x280 + 16*4    = +0x2c0
//   +0x2d0 + 32*0x4c = +0xc50     +0xc50 + 16*0x4c = +0x1110    +0x1110 + 32*0x4c = +0x1a90
//
// IT IS NOT cCollisionInfo AND THE TWO MUST NEVER BE MERGED. Tri3 section 8.2 proves distinctness four
// ways: (1) DISJOINT FIELD SURFACES -- of the 304 instructions in 0x0050bfd0, which takes a single
// contact record, not ONE uses an scColl displacement (its largest non-frame displacement is 0x4a);
// (2) INCOMPATIBLE SIZES -- the record's proven tail is 0x4c while scColl's proven floor is 0x1a9c;
// (3) DIFFERENT PROTOCOL -- the record is a closest-hit accumulator threaded through a triangle loop,
// scColl is a capped and deduping contact set; (4) THE ORACLE MIXES BOTH CLASSES IN ONE SIGNATURE:
// scColl::RemoveSpuriousCollisions(cCollisionInfo*,int&) (MAP:7422, PC row 0x004f9cb0).
struct scColl {
    scCollEdgeSlot edges[32];   // +0x000  EDGE slots, cap 32 (`cmp eax,0x20` + jge reject at 0x0050bca3)
    scVertex      *points[32];  // +0x200  POINT slots, cap 32 (`cmp ebp,0x20` at 0x0050b9a1). Written as the
                                //         scVertex* while in use (0x0050b9e3); FindPoint 0x0050bc06-0x0050bc17
                                //         compares pointer IDENTITY and returns -1 (`or eax,0xffffffff`) when
                                //         absent. Same UNPROVEN in-use/free union note as scCollEdgeSlot::v0.
    scTriangle    *planes[16];  // +0x280  PLANE slots, cap 16 (`cmp eax,0x10` + jge at 0x0050ba1a). Typed
                                //         scTriangle* because 0x0050b989-0x0050b994 derefs each element and
                                //         compares its three vertex pointers.
    int            edgeFreeHead;   // +0x2c0  signed, < 0 means empty (read 0x0050bca8, `jl` 0x0050bcb2, written 0x0050bcbc)
    int            pointFreeHead;  // +0x2c4  (read 0x0050b9be, `jl` 0x0050b9c8, written 0x0050b9d3; the plane
                                   //         holder recycles a freed index onto it at 0x0050ba3c-0x0050ba49)
    int            planeFreeHead;  // +0x2c8  (read 0x0050bab2, pop/write 0x0050bac0-0x0050bacd)
    int            pad2cc;         // +0x2cc  UNPROVEN GAP. Searched exhaustively (all 11 rows whose ps2_name
                                   //         contains "scColl::", both PC-local record holders, and both
                                   //         callers): ZERO reads and ZERO writes of +0x2cc. The candidates
                                   //         are a 4th free-list head no row touches, or alignment padding
                                   //         before the 0x4c array at +0x2d0. It CANNOT be closed from PC
                                   //         bytes, so it is named padding -- NOT a field.
    char           edgeRecords[32 * 0x4c];   // +0x2d0   [inferred] These three arrays HOLD cCollisionInfo
    char           planeRecords[16 * 0x4c];   // +0xc50  objects. The 0x4c record map measured on this side
    char           pointRecords[32 * 0x4c];   // +0x1110 (+0x00 Vector, +0x0c Vector, +0x18 Vector, +0x24
                                   //         float, +0x4a WORD, stride 0x4c) is byte-for-byte the map tri3
                                   //         measured on a parameter the oracle TYPES `cCollisionInfo&`,
                                   //         including the same two idioms at the same offsets. That the
                                   //         arrays are TYPED cCollisionInfo in the source is NOT PROVEN
                                   //         (tri3 8.2; FL-4 would close it), so they stay BYTE ARRAYS here
                                   //         and record +0x28..+0x49 (34 bytes) stays an UNPROVEN GAP
                                   //         instead of being filled with plausible fields.
    int            planeCount;  // +0x1a90  cap 16 (0x0050ba10 read, 0x0050ba1a cmp, 0x0050bad4 write)
    int            edgeCount;   // +0x1a94  cap 32 (0x0050bc9d read, 0x0050bca3 cmp, 0x0050bcc4 write)
    int            pointCount;  // +0x1a98  cap 32 (0x0050b916 read, 0x0050b9a1 cmp, 0x0050b9dd write,
                                //         0x0050ba4f `dec` on the plane holder's recycle path)
};                              // 0x1a9c IS A PROVEN FLOOR, NOT A PROVEN sizeof: the highest proven
                                //         member is +0x1a98 + 4 and NOTHING bounds what the OG may place
                                //         after it. No type embeds scColl by value anywhere yet -- every
                                //         call site passes it by reference (`push` of the object), so an
                                //         understated tail cannot move any frame. If a by-value embed is
                                //         ever added, this floor must be re-measured first.

struct scSphere;   // include/ScSphere.h
struct scOBox;     // include/CollisionSystem.h

struct scMesh {
    // DATA MEMBERS spelled 2026-11-27 (matcher-4, scTerrain batch). ADDITIVE: no TU embeds scMesh by value
    // or takes sizeof it (all consumers reach it through a pointer), and every existing member body keeps its
    // own access form, so no codegen moves. Offsets/roles are the ones this header already attests:
    // triangle pointer @+0 / vertex pointer @+4 (scMesh::Delete frees both), vertex count @+8 and triangle
    // count @+0xc (scMesh::Write, scMesh::Read strides 0x18 / 0x1c; scTerrain::Build stores 0x5a / 0x90 to
    // them right after Allocate(nVerts = 0x5a, nTris = 0x90)).
    scTriangle *m_triangles;     // +0x00
    scVertex   *m_vertices;      // +0x04
    int         m_numVertices;   // +0x08
    int         m_numTriangles;  // +0x0c

    // 0x004fb2c0 (PS2 Intersect__6scMeshFR8scSphereR6scColl 0x00261410) [declared-only]. Return value is
    // passed straight through by scTerrain::Intersect(scSphere&,scColl&), so it is a value (int).
    int  Intersect(scSphere &s, scColl &c);
    // 0x004fb380 (PS2 Intersect__6scMeshFR6scOBoxR6scColl 0x00261510) [declared-only]
    int  Intersect(scOBox &b, scColl &c);

    void Reset();                 // 0x004fb040  clear the four record fields (@+0/+4/+8/+0xc)
    void Delete();                 // 0x004fb050  op-delete the two owned buffers, then Reset
    void Allocate(int a, int b);   // 0x004fb080  [declared-only; masked reloc]
    // 0x004faa90 (PS2 Read__6scMeshFPc 0x00268dd0, scFile Read.cpp). Named 2026-09-02 tick 217 from the
    // oracle CALL TREE, which gives scAABBtree::Read exactly two children -- scMesh::Read and
    // GetSubdivisionInfo -- and PC scAABBtree::Read 0x004fa9a0 makes exactly two calls, to this and to
    // 0x00508ee0. Its two callers are the two owners this header already names: scAABBtree::Read passes
    // `this+8` and scTerrain::Read passes `this+4`, matching the +8 / +4 ownership recorded above.
    // ADDITIVE and NON-VIRTUAL, so it cannot move a layout.
    int  Read(int cursor);         // 0x004faa90
    // 0x004fad40 (PS2 Write__6scMeshFPcRii 0x00269530, 0x248, scFile Write.cpp). Named 2026-09-02 tick
    // 220 from the oracle CALL TREE, which the PC binary reproduces edge-for-edge:
    //   16] cCollisionShell::Write  PC 0x004fab00 (rowed)
    //    17] scShape::Write          PC 0x004fab80 (rowed) -- calls EXACTLY the two below
    //        [was written `~0x004fabd0` until 2026-09-03. That approximation was 0x50 INTO the
    //         function's own body (extent 0x14f), i.e. a mid-body address of the same kind the t265/t266
    //         phantom sweep found -- the exact start was already rowed. Tilde retired.]
    //     18] scAABBtree::Write       PC 0x004facd0 -+- both call ONLY 0x004fad40
    //     18] scTerrain::Write        PC 0x004fade0 -+
    //      19] scMesh::Write           PC 0x004fad40
    // Independently: ret 0xc fixes three stack args matching (char*,int&,int), and the body is a thiscall
    // over an scMesh reading exactly this class's four fields -- triangle count @+0xc and pointer @+0,
    // vertex count @+8 and pointer @+4 -- copying each array at the SAME strides scMesh::Read publishes
    // them with, 0x1c and 0x18.
    int  Write(char *buf, int &total, int mode);   // 0x004fad40
    // 0x004faa50 (PS2 ResetTriangleIndices__6scMeshFP8scVertex). Named 2026-09-02 tick 218 from the
    // oracle's ADDRESS-LESS symbol list, which is where a PC function the PS2 INLINED gets named -- and
    // that is exactly why the call tree shows scMesh::Read with no children. The list entry is filed
    // under scFile Read.cpp, this TU, and its arity (one scVertex*) matches the OG's `ret 4`.
    // Walks the triangle array (count @+0xc, stride 0x1c) rebasing each triangle's vertex pointers.
    // ADDITIVE and NON-VIRTUAL, so it cannot move a layout.
    void ResetTriangleIndices(scVertex *v);   // 0x004faa50 [declared-only]
};

#endif // LR2_SCMESH_H
