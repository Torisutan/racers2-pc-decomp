// tu_004d62b0.cpp - the still-unidentified half of the PC cluster 0x004d62b0-0x004d78b0.
//
// 2026-07-21 CORRECTION: this cluster is NOT one .obj. LR2.MAP puts only cSplineSkeleton +
// cRegisterSplineSkeleton in SplineSkeleton.cpp, and the cluster's FIRST class was identified as exactly
// that -- ctor 0x004d62b0 is an exact body match for PS2 __ct__15cSplineSkeletonFP19sInitSplineSkeleton
// (eObjType 7 / PS2 0x700, vtable 0x536a54, String24 ctors at +0x58/+0x70, the same zeroed fields and the
// same init+0x64/+0x68/+0x6c/+0x70 -> +0xac/+0xb0/+0xb4/+0xb8 copies). So the cluster is (at least) TWO
// .objs, and the cSplineSkeleton half -- ctor 0x4d62b0, methods 0x4d64d0-0x4d6aa0, factory 0x4d6a00 --
// MOVED OUT to src/splineskeleton/SplineSkeleton.cpp.
//
// What is left here is the SIBLING class B: another cObject-derived game object of the SAME size (0xc0),
// also with two String24 model-name fields and a transform:
//   * class B  ctor FUN_004d6b00 (eObjType 9, vtable 0x536ac0) - factory MakeGameObj FUN_004d7360
// Only the factory is reconstructed (clean 37-byte template - object size 0xc0 read directly from the OG
// `push 0xc0`; the ctor call is a masked reloc). The ctor itself hits the cObject by-value-eObjType
// materialization floor (see src/reverb/cReverbArea.cpp) and is declared-only. Backend base.
// TODO: name class B. It is a near-twin of cSplineSkeleton, so the likely candidates are the neighbouring
// spline classes in LR2.MAP -- correlate by PS2 ctor BODY (eObjType 9 + the init-blob offsets it reads),
// NOT by size and NOT by address ordering (that ordering is what mis-attributed 0x4d7360 first time round).

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

struct sInitObj;   // opaque spawn descriptor

// class B (eObjType 9) - the one class this file still owns.
struct cObj4d6b00 { cObj4d6b00(sInitObj &init); };   // FUN_004d6b00
struct cRegister4d7360 { void *MakeGameObj(int version, void *initData); };   // FUN_004d7360

// cRegister4d7360::MakeGameObj(int, void*)  (OG FUN_004d7360, 0x4d7360, 0x1d bytes) — allocate class B
// (0xc0) and construct from the init data; null on alloc fail.
void *cRegister4d7360::MakeGameObj(int version, void *initData)
{
    cObj4d6b00 *obj = (cObj4d6b00 *)::operator new(0xc0);
    if (obj != 0)
        return new (obj) cObj4d6b00(*(sInitObj *)initData);
    return 0;
}
