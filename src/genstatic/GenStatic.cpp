// GenStatic.cpp — cGeneralStatic, the base for static (non-mobile) game objects. PS2 twin GenStatic.cpp /
// cGeneralStatic (LR2.MAP). Its ShutDownObject is the shared base teardown that many static-object subclasses
// (cLegoBrickObject, cBonusVortex, cGoldenBrick, ...) chain to via their own slot-7 ShutDownObject. Backend base.

#include "LegoBricks.h"   // cGeneralStatic view (declared-only receiver; m_renderObj sub-object @+0x48)

#include "RenderObject.h"   // cRenderObject spine (ShutDown 0x004a9b40 / Initialise 0x004a9880)

// Base init/teardown callees (declared-only, reloc-masked thiscalls).

// cGeneralStatic::ShutDownObject()  (OG 0x004bcef0, 0x12 bytes; PS2 0x00303170) — run the cObject base
// shutdown, then shut down the owned render object (@+0x48).
void cGeneralStatic::ShutDownObject()
{
    ((cObject *)this)->ShutDownObject();
    ((cRenderObject *)((void *)cObject::m_renderObject))->ShutDown();
}

// cGeneralStatic::InitialiseObject()  (OG 0x004a3de0, 0x14 bytes; PS2 0x00303140) — initialise the owned render
// object (@+0x48) first, then run the cObject base init.
void cGeneralStatic::InitialiseObject()
{
    ((cRenderObject *)((void *)cObject::m_renderObject))->Initialise();
    ((cObject *)this)->InitialiseObject();
}


// cGeneralStatic::~cGeneralStatic()  (OG 0x004a3db0, 0x30 bytes) -- MI base dtor, the STATIC twin of
// cGeneralMobile::~cGeneralMobile (0x004bcea0): install cGeneralStatic's own vtables (primary 0x005352ec @+0,
// secondary derived 0x0053529c @+0x58), free the owned render object (cObject::DeleteRenderObject 0x004aa530,
// this in ecx), RESTORE the shared base secondary interface vtable (0x00531c3c @+0x58 -- the same
// cFadableBase_vt58 cGeneralMobile/cCamera/cTerrain2 restore) via the branchless `this ? this+0x58 : 0`
// null-guard, then CALL the cObject base dtor 0x004a2ed0. auto_inline(off) keeps it out-of-line so the three
// subclass destructors that chain it emit a real masked-reloc CALL.
//
// This is what cLegoBrickObject/cThePits/cWeaponPickup each used to reach through a private `BaseDtor()`
// forwarder: the body was simply never reconstructed, so the forwarder had nothing to resolve to.
extern int cGeneralStatic_vt;           // 0x005352ec  primary
extern int cGeneralStatic_vt58;         // 0x0053529c  derived secondary @+0x58
extern int cFadableBase_vt58;           // 0x00531c3c  base secondary vtable restored before the base dtor
#pragma auto_inline(off)
void cGeneralStatic::RealDtor()
{
    *(int **)this = &cGeneralStatic_vt;
    *(int **)((char *)this + 0x58) = &cGeneralStatic_vt58;
    ((cObject *)this)->DeleteRenderObject();   // FUN_004aa530 (ecx = this, preserved from entry)
    *(int **)(this ? (char *)this + 0x58 : (char *)0) = &cFadableBase_vt58;
    ((cObject *)this)->RealDtor();             // cObject::~ 0x004a2ed0 (real base destructor)
}
#pragma auto_inline(on)

// ---------------------------------------------------------------------------------------------------
// cGeneralStatic::cGeneralStatic(eObjType, sInitGeneralStatic*)  (OG 0x004a3cd0, 0xda = 218 bytes,
// terminator `c2 08 00` at 0x004a3da7 then three 0x90 before RealDtor at 0x004a3db0 -- SIZE VERIFIED AT
// THE TERMINATOR). The declaration already exists in include/LegoBricks.h, so no header edit.
//
// 2026-09-03: FOUR LOCAL PLACEHOLDERS RETIRED IN FAVOUR OF THE CANONICAL MATHS TYPES. This file used to
// declare `sGenStaticQuat`/`sGenStaticVec` POD views plus `sGenStaticQOps::Fn4a5310` and
// `sGenStaticMtx::SetFromQuat`, with the note "declared locally rather than using Maths.h's
// Quaternion/Vector: the sizes are what matter here and Maths.h is not in this TU". The sizes were
// right, but BOTH CALLEES ARE CANONICAL MATHS METHODS THAT WERE ALREADY DECLARED:
//   0x004a5310 = Quaternion::Normalise()            (Maths.h; returns float, which the OG discards
//                                                    with a bare `fstp st0` -- that is what the
//                                                    declared float return produces)
//   0x004a4d30 = Matrix::operator=(const Quaternion&) (Maths.h; PS2 0x002e39f0)
// Including Maths.h costs nothing here and removes two invented names. Codegen is unchanged -- the
// struct sizes are identical (Quaternion 4 dwords, Vector 3) and both calls are masked relocs; the ctor
// was re-measured across the change (42.2 pct skeleton / 92.3 CF, 76 OG insns vs 71, unmoved).
#include "Maths.h"   // Quaternion / Vector / Matrix -- the real types behind this ctor's block copies

// STILL A PLACEHOLDER: 0x004aa410 is unrowed and unnamed in the oracle, so it keeps its address-name.
struct sGenStaticSelf { void Fn4aa410(void *a, void *b, void *c, int d); };   // 0x004aa410

cGeneralStatic::cGeneralStatic(eObjType type, sInitGeneralStatic *init)
    // The third base-ctor argument is the cAtomPhysics subobject at +0x58, reached through the SAME
    // branchless null-guard RealDtor above already uses byte-matched in this file.
    : cObject(type, (sInitCObject *)init,
              (cAtomPhysics *)(this ? (char *)this + 0x58 : (char *)0))
{
    char *b = (char *)this;
    char *ini = (char *)init;

    // this+0x64 is cleared of bit 0 and bit 1 in TWO SEPARATE STORES with the block copies in between --
    // that separation is in the OG, not an artifact.
    int flags = *(int *)(b + 0x64) & ~1;
    *(int **)(b + 0x5c) = (int *)this;
    *(int *)(b + 0x64) = flags;
    flags &= ~2;
    *(int *)(b + 0x60) = 0;

    *(Quaternion *)(b + 0x68) = *(const Quaternion *)(ini + 0x40);
    *(Vector *)(b + 0x78) = *(const Vector *)(ini + 0x34);
    *(int *)(b + 0xa8) = *(int *)(ini + 0x50);
    *(int *)(b + 0xac) = *(int *)(ini + 0x54);
    *(int *)(b + 0x64) = flags;
    *(int *)(b + 0xb0) = *(int *)(ini + 0x58);

    // The INTERMEDIATE secondary vptr, installed before the two calls and overwritten by the derived
    // pair at the end. Same base interface vtable RealDtor restores.
    *(int **)(b + 0x58) = &cFadableBase_vt58;

    ((Quaternion *)(b + 0x68))->Normalise();
    *(Matrix *)(b + 0x84) = *(const Quaternion *)(b + 0x68);

    *(int **)b = &cGeneralStatic_vt;
    *(int **)(b + 0x58) = &cGeneralStatic_vt58;
    ((sGenStaticSelf *)this)->Fn4aa410(ini + 0x5c, b + 0x78, b + 0x68, 0);
}