// SplineSkeleton.cpp - cSplineSkeleton (a cObject-derived game object that drives a cSkeleton along a
// cSpline). PS2 twin: SplineSkeleton.cpp / cSplineSkeleton (LR2.MAP). Fresh TU opened 2026-07-21 from
// tools/worklist.py; every method body-confirmed against its PS2 twin before reconstruction.

#include "SplineSkeleton.h"
#include "Maths.h"      // extern const float PI, Vector
#include "String24.h"   // String24 name buffer + its inlined operator==

// cObject::GetcObject(const String24&, int, cLayerMask*) - the by-name object-instance lookup (PS2
// GetcObject__7cObjectFRC8String24iP10cLayerMask). Compiled __cdecl on PC (three pushed args, `add esp,0xc`
// at the call site), so it is declared as a free function here; the reloc is masked either way.
extern "C" void *GetcObject_004a37f0(const String24 &name, int flag, void *layerMask);   // 0x004a37f0

// The 32-byte all-zero .data global the OG passes to String24::String24(const char*) when it builds the
// "is this name unset?" comparison temp. Its SOURCE NAME IS UNKNOWN (not in LR2.MAP), so it is named after
// its address; all that is established is that it reads as an empty C string.
#include "ScratchName.h"   // the shared staging name buffer @0x00553888

// File-scope 2*PI global with a DYNAMIC initializer (OG 0x004d6af0, 0x0e bytes: `fld <pi>; fadd st,st;
// fstp [0x0067bb3c]`), reached through the 5-byte jump thunk at 0x004d6ae0. Same shape as scPartitioner.cpp's
// gTwoPi (0x004f5490) -- `PI` being an extern const is what forces the doubling to run at load time instead
// of folding to a literal. LR2.MAP lists a `__sinit_SplineSkeleton.cpp` plus two anonymous file-scope objects
// (@1120/@1360) for this .cpp, which is what these two initializers are. The name is [inferred]: the map does
// not name the object. NOTE the OG loads its pi from 0x00536ab4 -- this TU's OWN copy of the constant (it sits
// immediately after this TU's vtables and reads 0x40490fdb) -- not the 0x0053708c copy Maths.h declares; the
// emitted instruction is identical either way because the operand is a masked reloc, so the spine PI is used
// rather than inventing a second PI symbol.
float gSplineSkeletonTwoPi = PI + PI;   // 0x0067bb3c (written once at init, never read back)


// cSplineSkeleton::ResetAnimParams()  (OG 0x004d6aa0, 0x38 bytes; PS2 0x002c6990) - reset the skeleton's
// animation state: cAnimMaster::ResetAnimations() on the skeleton's anim master (+0x8c ->+0x1e4), seed its
// +0x8c from our +0xb8, then clear our +0xbc. Body-confirmed vs PS2 0x2c6990: identical call, identical
// chain, identical offsets on both platforms. The OG RE-DERIVES the skeleton->animMaster chain for the
// store instead of caching it across the call, so the source re-spells it (SPLINESKEL_ANIM twice).
void cSplineSkeleton::ResetAnimParams()
{
    SPLINESKEL_ANIM(this)->ResetAnimations();
    float v = *(float *)((char *)this + 0xb8);
    *(float *)((char *)SPLINESKEL_ANIM(this) + 0x8c) = v;
    *(int *)((char *)this + 0xbc) = 0;
}

// cSplineSkeleton::StartMotion()  (OG 0x004d6530, 0x65 bytes; PS2 0x002c6480) - begin the spline motion:
// with both the skeleton (+0x8c) and the spline (+0x88) present, seed the motion speed
// (+0x98 = +0xb4 * +0x90 * 0.01f), clear flag bit 0x20 in +0x9c, then set bit 0 of the skeleton's
// +0x54 sub-object flags from its slot-0 virtual call. Body-confirmed vs PS2 0x2c6480: same guard, same
// product, same 0.01 scale (PC pool constant @0x0052f3bc reads 0x3c23d70a = 0.01f), same bit ops. The
// sub-object offsets differ by platform (PC skeleton+0x54 / flags +0xc, PS2 +0x50 / flags +0x8) and the
// vtable slot differs by the PS2's 2-slot prefix -- PC wins for the PC deliverable.
void cSplineSkeleton::StartMotion()
{
    char *b = (char *)this;
    if (*(void **)(b + 0x8c) != 0 && *(void **)(b + 0x88) != 0) {
        *(float *)(b + 0x98) = *(float *)(b + 0xb4) * *(float *)(b + 0x90) * 0.01f;
        *(unsigned int *)(b + 0x9c) &= 0xffffffdf;
        cSkeletonMotionSub *s = *(cSkeletonMotionSub **)(*(char **)(b + 0x8c) + 0x54);
        int on = 1;
        if (s->Slot0(0) == 0)
            on = 0;
        s->m_bit0 = on;
    }
}

// cSplineSkeleton::StopMotion()  (OG 0x004d65a0, 0x2e bytes; PS2 0x002c6540) - the inverse of StartMotion:
// with both the skeleton (+0x8c) and the spline (+0x88) present, clear bit 0 of the skeleton sub-object's
// flags and set flag bit 0x20 in +0x9c. Body-confirmed vs PS2 0x2c6540 (same guard, same two bit ops; the
// PS2 twin reaches the sub-object at skeleton+0x50 and its flag byte at +0x8, PC at +0x54 / +0xc).
// REIMPLEMENTED FLOOR (66.7%, functionally exact, 10 of 14 instructions identical): a register-role swap in
// the bit-clear. The OG moves the sub-object pointer into EDX and loads the flag word into EAX, which lets it
// narrow the mask to `and al,0FEh` (2 bytes); every shape tried here keeps the pointer in EAX (reusing the
// skeleton's register) and the value in EDX, so the mask stays 32-bit. Not steerable: 5 source shapes (named
// guard local / inline expression / explicit load-mask-store / statement swap / bitfield container typed
// unsigned char|short|int -- the last probed in isolation) and all 5 back-ends give the identical 66.7%.
// Same floor class as the CalculateCheckSum accumulator/counter swap. Not blessed.
void cSplineSkeleton::StopMotion()
{
    char *b = (char *)this;
    if (*(void **)(b + 0x8c) != 0 && *(void **)(b + 0x88) != 0) {
        cSkeletonMotionSub *s = *(cSkeletonMotionSub **)(*(char **)(b + 0x8c) + 0x54);
        s->m_bit0 = 0;
        *(unsigned int *)(b + 0x9c) |= 0x20;
    }
}

// cSplineSkeleton::SetSplineAndSkeleton(cSpline*, cSkeleton*)  (OG 0x004d64d0, 0x53 bytes; PS2 0x002c63f0) -
// bind the pair: store the spline (+0x88) and skeleton (+0x8c), set bit 0 of the skeleton sub-object's flags
// from its slot-0 virtual call (the same idiom as StartMotion), then seed +0x90 from the spline's +0x68.
// Body-confirmed vs PS2 0x2c63f0: identical stores, identical bit idiom, identical +0x68 -> +0x90 copy. The
// OG RE-LOADS this+0x88 for the last copy rather than reusing the argument register.
void cSplineSkeleton::SetSplineAndSkeleton(cSpline *spline, cSkeleton *skel)
{
    char *b = (char *)this;
    *(void **)(b + 0x88) = spline;
    *(void **)(b + 0x8c) = skel;
    cSkeletonMotionSub *s = *(cSkeletonMotionSub **)((char *)skel + 0x54);
    int on = 1;
    if (s->Slot0(0) == 0)
        on = 0;
    s->m_bit0 = on;
    float v = *(float *)(*(char **)(b + 0x88) + 0x68);
    *(float *)(b + 0x90) = v;
}

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cRegisterSplineSkeleton::MakeGameObj(int, void*)  (OG 0x004d6a00, 0x25 bytes; PS2 0x002c69d0) - allocate a
// cSplineSkeleton (0xc0) and construct it from the init blob; null on alloc fail. Body-confirmed vs PS2
// 0x2c69d0 (same size, same null-guard; the ctor takes the init blob BY POINTER per the PS2 mangling
// __ct__15cSplineSkeletonFP19sInitSplineSkeleton).
// DISAMBIGUATION (the 0xc0 object size alone is ambiguous -- cAIQuad and the 0x4d6b00 sibling class are also
// 0xc0): this factory is pinned by its CTOR ADDRESS. It calls 0x004d62b0, which is an exact body match for the
// PS2 cSplineSkeleton ctor -- eObjType 7 (PS2 0x700), vtable 0x536a54, two String24 ctors at +0x58/+0x70,
// zeroes +0x88/+0x8c/+0x94/+0xa0/+0xa4/+0xa8, copies init+0x64/+0x68/+0x6c/+0x70 into +0xac/+0xb0/+0xb4/+0xb8,
// then +0xbc = 0, +0x98 = 0, +0x9c = 2. The NEIGHBOURING factory 0x004d7360 is NOT ours: it calls ctor
// 0x004d6b00 (eObjType 9, vtable 0x536ac0), a same-size SIBLING class that is still unidentified and stays in
// src/unknown/tu_004d62b0.cpp.
void *cRegisterSplineSkeleton::MakeGameObj(int version, void *initData)
{
    cSplineSkeleton *obj = (cSplineSkeleton *)::operator new(0xc0);
    if (obj != 0)
        return new (obj) cSplineSkeleton((sInitSplineSkeleton *)initData);
    return 0;
}

// cRegisterSplineSkeleton::ConvertInitDataToNewFormat(void*, unsigned&, int, unsigned)
// (OG 0x004d6a30, 0x6e bytes; PS2 0x002c6900) - upgrade an old spawn-descriptor blob to the current 0x74-byte
// format: version 3 only needs the +0x70 scale defaulting to 1.0f; version 2 additionally zeroes +0x64/+0x68/
// +0x6c. Both refuse (return 0) when the caller's buffer is smaller than 0x74; any other version returns 0.
// Body-confirmed vs PS2 0x2c6900: same two versions, same 0x74 size gate, same fields, same 1.0f default.
// `this` is dead (the OG reads all four arguments off the stack and never touches ecx).
int cRegisterSplineSkeleton::ConvertInitDataToNewFormat(void *data, unsigned int &size, int version,
                                                        unsigned int avail)
{
    switch (version) {
    case 3:
        if (avail < 0x74)
            return 0;
        size = 0x74;
        *(float *)((char *)data + 0x70) = 1.0f;
        return 1;
    case 2:
        if (avail < 0x74)
            return 0;
        size = 0x74;
        *(int *)((char *)data + 0x64) = 0;
        *(int *)((char *)data + 0x68) = 0;
        *(int *)((char *)data + 0x6c) = 0;
        *(float *)((char *)data + 0x70) = 1.0f;
        return 1;
    }
    return 0;
}

// The file-scope object-registry global `RegisterSplineSkeleton` (LR2.MAP lists it as an object in
// SplineSkeleton.cpp) and its DYNAMIC INITIALIZER (OG 0x004d69e0, 0x1a bytes, reached through the 5-byte jump
// thunk at 0x004d69d0): run the cClassRegistration base ctor with the registry name "cSplineSkeleton" -- the
// literal the OG passes lives at 0x0054aca8 and reads exactly that, which independently confirms this whole
// cluster's identification -- then overwrite the base vtable with cRegisterSplineSkeleton's own (0x00536aa4,
// whose slot 1 is MakeGameObj 0x004d6a00 and slot 3 ConvertInitDataToNewFormat 0x004d6a30).
extern int cRegisterSplineSkeleton_vt;      // 0x00536aa4

inline cRegisterSplineSkeleton::cRegisterSplineSkeleton()
    : cClassRegistration((char *)"cSplineSkeleton")
{
}

cRegisterSplineSkeleton RegisterSplineSkeleton;   // 0x0067bb00

// cSplineSkeleton::InitialiseObject()  (OG 0x004d6350, 0x175 bytes; PS2 0x002c61c0) - resolve the two model
// names carried in the spawn blob into live objects. Copy the spline name (init+0x34) and skeleton name
// (init+0x4c) into +0x58/+0x70, clear both object pointers, then for each name in turn: if it equals the empty
// name, give up and just set flag bit 0x20; otherwise look the object up by name. With both resolved, set bit 0
// of the skeleton sub-object's flags from its slot-0 vcall, seed +0x90 from the spline's +0x68 and
// +0x98 = that * +0xb4 * 0.01f, mark +0xbc = 1, reset the anim params when the skeleton has an anim master
// (+0x1e4), and zero the +0xa0 Vector. Body-confirmed vs PS2 0x2c61c0: same order, same fields, same guards.
// REIMPLEMENTED FLOOR 99.2% (119 of 120 instructions identical, control flow 100%): a ONE-INSTRUCTION x87
// SCHEDULE difference. The OG interleaves `mov [ebp+0xbc],1` between the two `fmul`s; MSVC here always sinks
// that independent integer store into the slot right after the `fld` (filling the FPU load latency). Six
// source shapes give the identical 99.2% -- store before / between / after the two float statements, the
// product split into a named `scaled` temp, the second float read back from the just-stored +0x90 field
// instead of the local, and a `volatile` store (which scores WORSE, 98.3%) -- and all five back-ends agree,
// so this is not a back-end question. Same class as cSecondaryManager::GetAmbientLight's LCG-cmp floor.
// Not blessed.
// LEVERS that got it from 0% to 99.2% and are worth reusing:
//   * the "empty name?" temporaries must be NAMED LOCALS in their own scopes -- writing the comparison
//     against an unnamed `String24(...)` temporary makes MSVC use the ctor's RETURN value as the compare
//     base (and peel the first field load above the ctor call), costing an extra frame slot; a named local
//     gives the OG's `lea <tmp>; sub <tmp>,<field>` base-difference form and lets both temps share one slot.
//   * the two `flags |= 0x20; return;` exits must be written OUT IN FULL at both sites (not a shared
//     `goto`): duplicated in source, MSVC cross-jumps them into the OG's single tail plus a `jmp`; written
//     as one `goto` target it instead DUPLICATES the tail at the second site.
void cSplineSkeleton::InitialiseObject()
{
    ((cObject *)this)->InitialiseObject();          // cObject::InitialiseObject 0x004a2f10 (real base init)
    char *b = (char *)this;
    char *init = *(char **)(b + 0x44);
    *(String24 *)(b + 0x58) = *(String24 *)(init + 0x34);
    *(String24 *)(b + 0x70) = *(String24 *)(init + 0x4c);
    *(void **)(b + 0x8c) = 0;
    *(void **)(b + 0x88) = 0;
    {
        String24 t(DAT_553888);
        if (!(*(String24 *)(b + 0x58) == t))
            goto haveSpline;
    }
    *(unsigned int *)(b + 0x9c) |= 0x20;
    return;
haveSpline:
    *(void **)(b + 0x88) = GetcObject_004a37f0(*(String24 *)(b + 0x58), 1, 0);
    {
        String24 t(DAT_553888);
        if (!(*(String24 *)(b + 0x70) == t))
            goto haveSkeleton;
    }
    *(unsigned int *)(b + 0x9c) |= 0x20;
    return;
haveSkeleton:
    *(void **)(b + 0x8c) = GetcObject_004a37f0(*(String24 *)(b + 0x70), 1, 0);
    {
        cSkeletonMotionSub *sub = *(cSkeletonMotionSub **)(*(char **)(b + 0x8c) + 0x54);
        int on = 1;
        if (sub->Slot0(0) == 0)
            on = 0;
        sub->m_bit0 = on;
        *(float *)(b + 0x90) = *(float *)(*(char **)(b + 0x88) + 0x68);
        *(float *)(b + 0x98) = *(float *)(b + 0x90) * *(float *)(b + 0xb4) * 0.01f;
        *(int *)(b + 0xbc) = 1;
        if (*(void **)(*(char **)(b + 0x8c) + 0x1e4) != 0)
            ResetAnimParams();
        *(Vector *)(b + 0xa0) = Vector(0.0f, 0.0f, 0.0f);
    }
}
