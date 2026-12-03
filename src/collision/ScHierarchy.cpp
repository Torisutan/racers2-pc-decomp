// ScHierarchy.cpp — scChilds, the collision-shell hierarchy node (PS2 oracle: scHierarchy.cpp, per LR2.MAP:
// scChilds::AddCollisionObjects / Read / ctor all found in scHierarchy.cpp). PC cluster ~0x004fa6xx, audited
// BY ADDRESS. scChilds owns a heap array of child cCollisionShells (@+0xc, count @+0x10) plus two scratch
// buffers (@+0, @+4). Backend: base.

#include "CollisionSystem.h"    // cCollisionSystem::FreeMemory (0x4b9890, static), cCollisionShell
#include <string.h>            // memcpy -- the three variable-length copies Write inlines
extern void operator delete(void *p);   // 0x004a41b0 engine op-delete

// scChilds — minimal view; fields accessed by raw offset.
// Offsets used by AddCollisionObjects, read off the OG: physics base @+0x00 (stride 0x30 per child),
// index array @+0x04, CHILD COUNT @+0x08, shell array @+0x0c.
// scChilds is defined (with its data members) in include/CollisionSystem.h since 03.12.2026.
extern void *operator new(unsigned int n);   // 0x004a4190

// scChilds::scChilds()  (OG 0x004fa5e0, 0x13 bytes; PS2 0x335ce0) — zero the five record fields
// (@+0/+4/+8/+0xc/+0x10) and return this. Body-confirmed == PS2 scChilds default ctor.
scChilds::scChilds()
{
    *(int *)this = 0;
    *(int *)((char *)this + 4) = 0;
    *(int *)((char *)this + 8) = 0;
    *(int *)((char *)this + 0xc) = 0;
    *(int *)((char *)this + 0x10) = 0;
}

// scChilds::GetPhysics(int) const  (OG 0x004fa8b0, 0x11 bytes; PS2 GetPhysics__8scChildsCFi 0x00336400)
// -- index the physics-record array based at +0x00. ATTESTED: the oracle names it outright, and the
// consumer domain agrees (cCollisionObject::Update in ScShell.cpp calls it to fetch a child's record).
//
// The `id * 0x30` stride is INDEPENDENT CORROBORATION of the scPhysics size: the OG computes it as
// `lea eax,[eax+eax*2]` / `shl eax,4` (id*3 then <<4 = *48), and 0x30 is exactly the record this TU's
// header comment and ScShell.cpp's scPhysicsView ({Vector pos; char mat[0x24];}) already model.
const scPhysics *scChilds::GetPhysics(int id) const
{
    return (const scPhysics *)(*(char *const *)this + id * 0x30);
}

// scChilds::~scChilds()  (OG 0x004fa600, 0x61 bytes; PS2 0x335d00, non-virtual RealDtor) — release the child-
// shell array (@+0xc, count @+0x10): FreeMemory every child through the collision system (reloading the base +
// count each iteration), op-delete the array, then op-delete the two scratch buffers (@+0, @+4) if present and
// clear the size fields (@+8, @+0x10). this-null-guard + op-delete of scChilds itself live in the scalar-
// deleting wrapper. == PS2 (PS2 renders the buffer frees as delete[] with the alloc-header offset; the PC build
// calls plain operator delete — PC behaviour is canonical).
scChilds::~scChilds()
{
    if (*(cCollisionShell ***)((char *)this + 0xc) != 0) {
        for (int i = 0; i < *(int *)((char *)this + 0x10); i++)
            cCollisionSystem::FreeMemory((*(cCollisionShell ***)((char *)this + 0xc))[i]);
        operator delete(*(void **)((char *)this + 0xc));
    }
    if (*(void **)this != 0)
        operator delete(*(void **)this);
    if (*(void **)((char *)this + 4) != 0)
        operator delete(*(void **)((char *)this + 4));
    *(int *)((char *)this + 8) = 0;
    *(int *)((char *)this + 0x10) = 0;
}

// scChilds::AddCollisionObjects(cCollisionObject*, int&)  (OG 0x004fa7f0, 0xbd bytes; PS2 0x003362e0, 288B)
// -- register every child shell with the collision system under `parent`, returning a freshly allocated
// array of the resulting cCollisionObjects and reporting the count through `outCount`. For each child:
// look the shell up through the index array (@+0x04) into the shell array (@+0x0c), Add it against the
// parent's cAtomPhysics (@+0x34), back-link the parent at obj+0x84, store the child ordinal into the
// 31-bit bitfield at obj+0x88 (the `(x ^ v) & 0x7fffffff ^ x` idiom MSVC emits for a bitfield assign),
// and push the parent's transform down via the scPhysics Update overload -- the group id (@+0x40) goes
// through a LOCAL because that parameter is `const int&`. Body-confirmed 1:1 against the twin, which
// names all three callees (operator new, cCollisionSystem::Add, cCollisionObject::Update).
void **scChilds::AddCollisionObjects(cCollisionObject *parent, int &outCount)
{
    int n = *(int *)((char *)this + 8);
    if (n == 0) {
        outCount = 0;
        return 0;
    }
    outCount = n;
    void **arr = (void **)operator new(n * 4);
    int i = 0;
    int off = 0;
    do {
        void *obj = cCollisionSystem::Add(
            *(cCollisionShell **)(*(char **)((char *)this + 0xc)
                                  + *(int *)(*(char **)((char *)this + 4) + i * 4) * 4),
            *(cAtomPhysics **)((char *)parent + 0x34));
        arr[i] = obj;
        *(cCollisionObject **)((char *)obj + 0x84) = parent;
        *(unsigned int *)((char *)obj + 0x88) =
            (*(unsigned int *)((char *)obj + 0x88) ^ (unsigned int)i) & 0x7fffffff
            ^ *(unsigned int *)((char *)obj + 0x88);
        int group = *(int *)((char *)parent + 0x40);
        ((cCollisionObject *)obj)->Update(*(const scPhysics *)((char *)parent + 4),
                                          *(const scPhysics *)(*(char **)this + off), group);
        i++;
        off += 0x30;
    } while (i < *(int *)((char *)this + 8));
    return arr;
}

// ---------------------------------------------------------------------------------------------------
// scChilds::Read(char*)  (OG 0x004fa790)
//
// MOVED HERE FROM src/scfileread/scFileRead.cpp AT t1241, AND RENAMED. It was spelled
// `cCollisionShell::LinkChildren(int)` -- a wrong CLASS and a wrong NAME, both inferred.
//
// THE SIX-LONG ORDER-PRESERVING RUN SETTLES IT, function for function against LR2.MAP:
//     0x004fa5e0 scChilds::scChilds            PS2 0x00335CE0
//     0x004fa600 scChilds::~scChilds           PS2 0x00335D00
//     0x004fa670 scChilds::Write               PS2 0x00335DE0
//     0x004fa790 scChilds::Read                PS2 0x00336220   <- this body
//     0x004fa7f0 scChilds::AddCollisionObjects PS2 0x003362E0
//     0x004fa8b0 scChilds::GetPhysics          PS2 0x00336400
// and the TU marker at 0x004fa5d0 (a shared-header 2*PI constant) opens this compiland while the
// next one, 0x004fa8e0, opens scFile Read.cpp -- so 0x004fa790 is inside scHierarchy.cpp outright.
//
// THE BODY AGREES WITH THIS FILE'S OWN VIEW: it walks a shell array @+0xc with a count @+0x10 and
// a 0x30-stride physics base @+0x00, which is exactly what scChilds is documented as owning above,
// and its caller reaches it as `cCollisionShell + 0x38` -- where scChilds sits.
//
// SIGNATURE KEPT AS `int Read(int)`, NOT the oracle's `Read(char*)`: changing parameter or return
// types can change codegen, and this body is REIMPLEMENTED against the OG. The oracle spelling is
// recorded here instead. Its caller (cCollisionShell::Read, byte-DONE) now calls through a
// declaration-only scChilds view in scFileRead.cpp.
int scChilds::Read(int base)
{
    if (*(int *)((char *)this + 0x10) == 0)
        return base;
    *(int *)this = base;
    base = *(int *)((char *)this + 8) * 0x30 + base;
    *(int *)((char *)this + 4) = base;
    base = base + *(int *)((char *)this + 8) * 4;
    *(int *)((char *)this + 0xc) = base;
    base = base + *(int *)((char *)this + 0x10) * 4;
    int i = 0;
    do {
        *(int *)(*(int *)((char *)this + 0xc) + i * 4) = base;
        base = ((cCollisionShell *)*(int *)(*(int *)((char *)this + 0xc) + i * 4))->Read((char *)base);
        i++;
    } while (i < *(int *)((char *)this + 0x10));
    return base;
}


// ---------------------------------------------------------------------------------------------------
// scChilds::Write(char *, int &, int)  (OG 0x004fa670, 0x112 bytes; PS2 Write__8scChildsFPcRii 0x00335DE0)
//
// Third entry of the six-long scHierarchy.cpp run documented above the Read body. Serialise the node into
// the caller's buffer: append the physics-record blob (@+0x00, count @+0x08, stride 0x30), then the index
// array (@+0x04, same count, stride 4), then the child-shell pointer array (@+0xc, count @+0x10, stride 4),
// advancing the running total THROUGH THE int& after every block, then hand the buffer to each child shell
// (@+0xc[i]) via cCollisionShell::Write and add what each one reported.
//
// MEASURED, NOT ASSUMED:
//   * The guard is on +0x10 (the CHILD count), not +0x08. When it is zero the function returns the
//     INCOMING buffer untouched -- the early path joins the epilogue AFTER the ESI/EDI pops, with EAX
//     already loaded from [ebp+8].
//   * +0x08 and +0x10 are TWO DIFFERENT counts (physics records vs shells). The aside on the
//     AddCollisionObjects row that "+0x10 looks wrong" is settled here: both counts are real and this
//     body reads each in its own role.
//   * `mode` (arg3) is never read here -- only forwarded to the child. The signature is the family's.
//   * The shell-array base is RELOADED from [ebx+0xc] every iteration (not hoisted), and so is the loop
//     bound from [ebx+0x10]. Matched literally.
//   * Return value = the advanced cursor, held in a LOCAL SLOT and read once in the epilogue.
//
// BUILD VARIANT: /Oy-. The prologue is frame-pointer based (args read as [ebp+8]/[ebp+10]/[ebp+10], two
// locals at [ebp-4]/[ebp-8]) which /O2 alone cannot produce -- the same conclusion as the sibling
// cCollisionShell::Write 0x004fab00, whose row pins /Oy- for the same reason.
//
// NOT BYTE-MATCHED -- see the row's match note. The OG wraps BOTH halves of every one of the three copies
// with a zero-guard (`e3 02` JECXZ between `shr ecx,2` and `rep movsd`, `74 02` JZ between `and ecx,3` and
// `rep movsb`); the vendored toolchain emits the guard-free expansion of a variable-length memcpy at every
// optimisation level, backend and spelling tried, so the strict skeleton cannot align. Banked as the
// functional-equivalence floor, in the same class as its measured siblings 0x004fad40 / 0x004facd0 /
// 0x004fab80 / 0x004fab00.

// cCollisionShell::Write is declared `void` on the cCollisionShell spine (include/CollisionSystem.h:194),
// but this caller CONSUMES its return -- the OG stores EAX after the call as the new cursor, and the
// callee ends in a TAIL call to scChilds::Write, which returns the advanced cursor. Rather than edit the
// spine (a shared header, 1 TU family re-gate) for one call site, this TU reaches the same address through
// a cast-only declared-only view with the return type this call site needs -- the idiom scFileWrite.cpp
// (scChildsWriteView) and ScShell.cpp (scShapeDelView) already use. A cast-only view adds no symbol and no
// layout. TODO(coordinator): the spine's `void` on cCollisionShell::Write is arguable -- its own body
// returns scChilds::Write's cursor.
struct cCollisionShellWriter { char *Write(char *dst, int &made, int mode); };

char *scChilds::Write(char *buf, int &total, int mode)
{
    char *cur = buf;                      // the early-out path hands the INCOMING buffer back
    if (*(int *)((char *)this + 0x10) != 0) {
        int n = *(int *)((char *)this + 8);

        int size = n * 0x30;              // physics records, stride 0x30
        memcpy(cur, *(const void **)this, size);
        cur = cur + size;
        total += size;

        size = n * 4;                     // index array, stride 4
        memcpy(cur, *(const void **)((char *)this + 4), size);
        cur = cur + size;
        total += size;

        size = *(int *)((char *)this + 0x10) * 4;   // the shell pointer array itself
        memcpy(cur, *(const void **)((char *)this + 0xc), size);
        cur = cur + size;
        total += size;

        for (int i = 0; i < *(int *)((char *)this + 0x10); i++) {
            int made;
            cCollisionShell *child = (*(cCollisionShell ***)((char *)this + 0xc))[i];
            cur = ((cCollisionShellWriter *)child)->Write(cur, made, mode);
            total += made;
        }
    }
    return cur;
}
