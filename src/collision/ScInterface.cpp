// ScInterface.cpp — public cCollisionSystem facade (PC reconstruction). PS2 oracle:
// scInterface.cpp (a DISTINCT .obj from scInterface Implementation.cpp /
// src/collision/ScInterfaceImplementation.cpp, which
// holds the ciCollisionSystem::*Internal implementations). PC cluster 0x004b97f0-0x004b9911.
//
// RENAMED FROM CollisionInterface.cpp AT t1270, on both t1265 assertions enforced by
// `audit_obj_split.py --unnamed`, and with the ZERO-SILENT preference of t1269: all 10 rows
// here are oracle-named and NONE is silent, so the rename claims nothing the oracle has not
// already said. Line 2 above has said "scInterface.cpp" since the file was written -- the
// ELEVENTH time in this run the right name was in the file beside the field contradicting it.
//
// ⚠ FOURTH NEAR-MISS COMPILAND PAIR, AND THE FIRST WITH BOTH HALVES IN ONE DIRECTORY:
// scInterface.cpp (this file) and scInterface Implementation.cpp
// (ScInterfaceImplementation.cpp, renamed at t1250) are DIFFERENT oracle compilands, and
// src/collision/ now holds both. The paragraph above already warned about the distinction;
// after this rename the two FILENAMES differ only by a suffix, so the warning matters more,
// not less. Capitalised `Sc` to match this directory (ScShell, ScMesh, ScOBox,
// ScInterfaceImplementation); resolution is case-insensitive, so the oracle's lowercase
// spelling is preserved in the comment rather than the filename.
//
// Each public method lazily ensures the singleton (CollisionSystem_EnsureInstance, OG 0x004b95e0 —
// builds the ciCollisionSystem instance + partitioner + collision-info globals) and then forwards
// to ciCollisionSystem::*Internal on the global instance pCollisionSystem (*0x00679e34). The methods
// are __cdecl statics (caller-cleaned, `ret`) except ChangeShell, which is a __thiscall MEMBER with a
// dead `this` (invoked on the singleton; PS2 mangling `...F...` = non-static; returns the object) and
// does a direct field-set instead of forwarding. See CollisionSystem.h for the full evidence. Backend: base.

#include "CollisionSystem.h"

ciCollisionSystem *pCollisionSystem;   // OG 0x00679e34

// dupdef1 (2026-10-17): these two globals are DEFINED here because LR2.MAP puts them in this
// compiland. Both TUs that use them keep only the `extern` (Partitioner.h:61, CollisionSystem.h:54).
// Before the trim each had TWO definitions, which is an LNK2005 on a whole-image link (measured 8
// such errors across the tree; see src/partitioner/Unimplemented.cpp for the other six).
scPartitioner *g_pPartitioner;      // OG 0x00679e38 -- MAP-ATTESTED home: LR2.MAP:432 "pPartitioner
                                   // (object,global) found in scInterface.cpp", .sbss row LR2.MAP:23219.

cCollisionInfo *g_pCollisionInfo;  // OG 0x00679e30 -- HOME INFERRED, NOT ATTESTED. The name
                                   // g_pCollisionInfo/pCollisionInfo is ABSENT from LR2.MAP, so this
                                   // placement rests on the .bss adjacency argument, not on a symbol:
                                   // 0x00679e30/34/38 are three adjacent 4-byte pointers and the
                                   // MIDDLE one (pCollisionSystem, just above) is MAP-confirmed
                                   // scInterface.cpp data, with MSVC laying one compiland's .bss
                                   // contiguously. Its PS2 twin is unresolved (pCollisionManager
                                   // LR2.MAP:524/23220, or scPartitionerStatic.cpp's file-static
                                   // pCollInfo). Do not promote this to attested.
                                   // Source: docs/evidence/_audit/dup-definition-adjudication-dupdef1-2026-10-17.md row 3.

// --- lazy singleton builder ---------------------------------------------------------------------
// CollisionSystem_EnsureInstance()  (OG 0x004b95e0, 0xe9 bytes) — build the three collision globals on
// first use: the ciCollisionSystem facade instance (pCollisionSystem, an 8-byte object whose only field is
// its vtable @0x00535fa0), the spatial partitioner (g_pPartitioner = new scPartitioner(0x20, origin, 725,
// 15000, 0x100, 0x80)), and the collision-info scratch record (g_pCollisionInfo, a 0x4c70 block holding two
// scPhysics sub-objects @+0x4c0c/+0x4c3c and three status ints @+0x4c00/04/08). Each block is guarded so it
// is built at most once; the engine `new` is nothrow (returns 0 on OOM), hence the null-store branches.
extern int ciCollisionSystem_vtbl;   // OG 0x00535fa0 (ciCollisionSystem vtable)

// Uniquely-named construction views: the real `struct scPhysics` lives in ScPhysics.cpp, so a second
// definition here would trip the spine dup ratchet. Model the two sub-objects (and the enclosing 0x4c70
// record) with distinct names — the ctor call still emits the same (masked) reloc to scPhysics::scPhysics.
struct ciCollisionSystemBuild {         // 8-byte facade instance: only field is the vtable @+0
    void *vtbl;
    int   pad;
    ciCollisionSystemBuild() { vtbl = (void *)&ciCollisionSystem_vtbl; }
};
struct scPhysicsCI { scPhysicsCI(); char pad[0x30]; };   // 0x30 = 3 scalars + 3x3 matrix; ctor @0x004f50e0
struct cCollisionInfoBuild {
    char        pad[0x4c00];
    int         status, f4c04, f4c08;   // +0x4c00 / +0x4c04 / +0x4c08
    scPhysicsCI phys1, phys2;           // +0x4c0c / +0x4c3c
    int         tail;                   // +0x4c6c -> total 0x4c70
    cCollisionInfoBuild() { status = 0; f4c04 = 0; f4c08 = 0; }
};

void CollisionSystem_EnsureInstance()
{
    if (pCollisionSystem == 0)
        pCollisionSystem = (ciCollisionSystem *)new ciCollisionSystemBuild;
    if (g_pPartitioner == 0)
        g_pPartitioner = new scPartitioner(0x20, Vector(0.0f, 0.0f, 0.0f), 725.0f, 15000, 0x100, 0x80);
    if (g_pCollisionInfo == 0)
        g_pCollisionInfo = (cCollisionInfo *)new cCollisionInfoBuild;
}

// cCollisionSystem::FixUpPointers(cCollisionShell*)  (OG 0x004b97f0, 0x16 bytes)
void *cCollisionSystem::FixUpPointers(cCollisionShell *shell)
{
    CollisionSystem_EnsureInstance();
    return pCollisionSystem->FixUpPointersInternal(shell);
}

// cCollisionSystem::Add(cCollisionShell*, cAtomPhysics*)  (OG 0x004b9810, 0x1b bytes)
void *cCollisionSystem::Add(cCollisionShell *shell, cAtomPhysics *atom)
{
    CollisionSystem_EnsureInstance();
    return pCollisionSystem->AddInternal(shell, atom);
}

// cCollisionSystem::DisableCollisions(cCollisionObject*)  (OG 0x004b9830, 0x16 bytes)
void cCollisionSystem::DisableCollisions(cCollisionObject *obj)
{
    CollisionSystem_EnsureInstance();
    pCollisionSystem->DisableObjectInternal(obj);
}

// cCollisionSystem::EnableCollisions(cCollisionObject*)  (OG 0x004b9850, 0x11 bytes)
// NB: no EnsureInstance call in the OG (its sibling Disable has one) — matched verbatim.
void cCollisionSystem::EnableCollisions(cCollisionObject *obj)
{
    pCollisionSystem->EnableObjectInternal(obj);
}

// cCollisionSystem::Delete(cCollisionObject*&)  (OG 0x004b9870, 0x16 bytes)
int cCollisionSystem::Delete(cCollisionObject *&obj)
{
    CollisionSystem_EnsureInstance();
    return pCollisionSystem->DeleteInternal(obj);
}

// cCollisionSystem::FreeMemory(cCollisionShell*&)  (OG 0x004b9890, 0x16 bytes)
int cCollisionSystem::FreeMemory(cCollisionShell *&shell)
{
    CollisionSystem_EnsureInstance();
    return pCollisionSystem->FreeMemoryInternal(shell);
}

// cCollisionSystem::AddTerrain(cTerrain2*)  (OG 0x004b98b0, 0x16 bytes)
void *cCollisionSystem::AddTerrain(cTerrain2 *terrain)
{
    CollisionSystem_EnsureInstance();
    return pCollisionSystem->AddTerrainInternal(terrain);
}

// cCollisionSystem::GenerateBoundingBox(cCollisionShell*&, cCollisionObject**, int, const Vector*, const Vector*)
// (OG 0x004b98d0, 0x2c bytes)
void cCollisionSystem::GenerateBoundingBox(cCollisionShell *&shell, cCollisionObject **objs,
                                           int count, const Vector *mn, const Vector *mx)
{
    CollisionSystem_EnsureInstance();
    pCollisionSystem->GenerateBoundingBoxInternal(shell, objs, count, mn, mx);
}

// cCollisionSystem::ChangeShell(cCollisionObject*, cCollisionShell*)  (OG 0x004b9900, 0x14 bytes)
// __thiscall MEMBER with a dead `this` (callers invoke it on pCollisionSystem), returning the object;
// direct field-set (obj->shell at +0), no forward. Null obj is a no-op. See the header for the evidence
// that this is NOT the `static __stdcall` it was previously modelled as.
cCollisionObject *cCollisionSystem::ChangeShell(cCollisionObject *obj, cCollisionShell *shell)
{
    if (obj == 0)
        return 0;
    *(cCollisionShell **)obj = shell;
    return obj;
}
