// skeleton.cpp — cSkeleton. PS2 twin skeleton.cpp / cSkeleton. Backend base.

#include "Skeleton.h"
#include "SkinProcess.h"
#include "Maths.h"       // Vector (SetExternalForce)
#include "GenMobile.h"   // cGeneralMobile::ShutDownObject base teardown (0x4bcef0) + operator delete (0x4a41b0)
#include <math.h>

// Placeholder-virtual view of the render/sub-object cached @cSkeleton+0x1e4: ShutDownObject calls its
// vtable slot 7 (ShutDown, offset 0x1c) then slot 0 (the ??_G scalar-deleting dtor, arg 1). Only the slot
// COUNT/positions matter for the vcalls.
struct cSkelSubObject {
    virtual void *ScalarDtor(int flags);   // slot 0 (offset 0)
    virtual void s1() {} virtual void s2() {} virtual void s3() {}
    virtual void s4() {} virtual void s5() {} virtual void s6() {}
    virtual void ShutDown();               // slot 7 (offset 0x1c)
};

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)

// cSkeleton::SetExternalForce(Vector&)  (OG 0x004c24b0, 0x30 bytes; PS2 0x0021ffc0) — store the external
// force vector @+0x288 (3 dwords) and set the "external force active" flag bit 0x20000 @+0x18c. Body-confirmed
// vs PS2 0x21ffc0. Found via tools/worklist.py.
void cSkeleton::SetExternalForce(Vector &f)
{
    m_externalForce = f;
    m_skelFlags |= 0x20000;
}

// cSkeleton::ShutDownObject()  (OG 0x004c2280, 0x34 bytes; PS2 0x0021fd00) — run the cGeneralMobile base
// teardown (0x4bcef0), shut down the cached sub-object @+0x1e4 (vtable slot 7 ShutDown; then, if non-null,
// slot 0 = its scalar-deleting dtor with flag 1 -> delete it), and free the block @+0x194. Body-confirmed
// vs PS2 0x21fd00 (PS2 uses a 2-level vtable + delete[]; the PC codegen is the byte target). Via worklist.py.
void cSkeleton::ShutDownObject()
{
    ((cGeneralMobile *)this)->ShutDownObject();
    ((cSkelSubObject *)m_animMaster)->ShutDown();
    cSkelSubObject *o = (cSkelSubObject *)m_animMaster;
    if (o != 0)
        o->ScalarDtor(1);
    operator delete(m_animBuf);
}
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cSkeleton::GetObjectSize()  (OG 0x004c1f40; PS2 cSkeleton::GetObjectSize) -- the object size.
int cSkeleton::GetObjectSize()
{
    return 0x2a4;
}

// cRegisterSkeleton::MakeGameObj(int, void*)  (OG 0x004c2d90, 0x25 bytes) — allocate a cSkeleton (0x2a4 = its
// GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x2a4.
void *cRegisterSkeleton::MakeGameObj(int version, void *initData)
{
    cSkeleton *obj = (cSkeleton *)::operator new(0x2a4);
    if (obj != 0)
        return new (obj) cSkeleton(*(sInitSkeleton *)initData);
    return 0;
}

// cRegisterSkeleton::cRegisterSkeleton()  (OG 0x004c2d70, 0x1a bytes; `ret` at 0x004c2d89, then SIX `90`
// before MakeGameObj at 0x004c2d90). ORACLE: LR2.MAP lists gRegisterSkeleton and pRegisterSkeleton in
// `skeleton.cpp`, this TU.
//
// The same 0x1a five-instruction idiom already byte-matched for cRegisterMiniFig (0x0043c590),
// cRegisterFlare (0x0043c5e0) and cRegisterFlareCircle (0x0043c730): run the cClassRegistration base
// ctor with the registry name, then overwrite the base vtable with this class's own.
//
// The pushed literal is at 0x0054a63c and READS "cSkeleton" -- found by searching the image for that
// string and then for the `push` of its address, which is what located this function at all.
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// **THE GLOBAL IS AT 0x0067a3f8 -- NOWHERE NEAR the 0x0056ccb0 registry pool that holds cRegisterMiniFig
// / cRegisterFlare / cRegisterFlareCircle. The registry objects are not pooled together.**
extern int cRegisterSkeleton_vt;     // 0x005365a4 -- slots NOT read

inline cRegisterSkeleton::cRegisterSkeleton()
    : cClassRegistration((char *)"cSkeleton")
{
}

cRegisterSkeleton gRegisterSkeleton;   // 0x0067a3f8

// The 16-byte head-look rotation stored at cSkeleton+0x1bc: a quaternion as {axis Vector, scalar w}.
// TU-LOCAL and uniquely named -- the real `Quaternion` is still only forward-declared in the spine
// (include/Maths.h), and defining it there would touch every TU that includes Maths.h. Evidence that it
// IS a value type: the OG builds the axis in scratch stack slots and copies all FOUR dwords out through
// one base register (`lea edi,[ecx+0x1bc]` then [edi], [edi+4], [edi+8], [edi+0xc]).
struct sSkelHeadQuat {
    Vector v;
    float  w;
    sSkelHeadQuat(const Vector &axis, float scalar) : v(axis), w(scalar) {}
};

// cSkeleton::HeadOverride(int)  (OG 0x004c26e0, 0x84 bytes; PS2 HeadOverride__9cSkeletonFi 0x00220240)
// -- turn the head look-override on or off. Only acts while the head bone index (+0x198) is valid.
// Enabling resets the look rotation to IDENTITY (axis 0,0,0 / w 1.0f) at +0x1bc, sets the override flag
// (+0x1b4 = 1) and the blend weight (+0x1cc = 1.0f); disabling just clears the flag.
// Body-confirmed 1:1 vs PS2 0x220240. Same 16-byte quaternion-by-value shape that byte-matched in
// cLegoCarBrick::GetInitOrientation 0x00440070 -- the axis is a Vector VALUE, not three loose stores.
void cSkeleton::HeadOverride(int on)
{
    if (m_headBone >= 0) {
        if (on != 0) {
            *(sSkelHeadQuat *)&m_headLook =
                sSkelHeadQuat(Vector(0.0f, 0.0f, 0.0f), 1.0f);
            m_headMode = 1;
            m_headBlend = 1.0f;
            return;
        }
        m_headMode = 0;
    }
}

// cSkeleton::SetHeadMaxViewAngle(float) (OG 0x004c2770, PAL 0x002202d0).
void cSkeleton::SetHeadMaxViewAngle(float degrees)
{
    m_headMaxViewCos = cosf(PI * degrees / 180.0f);
}

// cSkeleton::SetSkeletonDisplayOff(int)  (OG 0x004c1e10, 0x5d bytes, 28 instructions; PS2
// cSkeleton::SetSkeletonDisplayOff(int) 0x0021F6D0 size 0xE8 -- LR2.MAP:14011, compiland skeleton.cpp,
// (func,global) LR2.MAP:2758; ratio 0x5d/0xE8 = 0.40). __thiscall, one stack arg (`ret 4`).
// Clears or sets the display bit 8 of the flag word @+8 and bit 2 of the flag word @+0x18c, and in the
// OFF path also raises 0x2000000 in @+8. Both arms end in their own `ret 4`, which is why the +0x18c
// read-modify-write appears TWICE in the body rather than once after the if/else.
// The flag word is read BEFORE the branch (`mov eax,[ecx+8]` sits between the `test eax,eax` and the
// `jz`), so the load is hoisted above the if.
// The `test al,8 / store / jnz` trio inside each arm is the tree's documented redundant-test-store idiom
// (same shape as cLegoMiniFig::ChangeMiniFigMode 0x0044f6e0 and tu_00487860): the assignment result is
// re-tested after being stored, and the 0x2000000 block that follows is REACHED in the OFF path (the
// re-test is always false after the bit was cleared) and NEVER reached in the ON path (always true after
// the bit was set). Both facts are visible in the branch polarities and are reproduced here deliberately.
// BYTE-IDENTICAL 06.12.2026: that whole idiom is the inlined cObjectControl::SetSleepingRender(int) (LR2.MAP
// address-less inline) on bitfield m_control.sleepRender, value first -- see cHUDManager::SetHUDArrowEnabled.
void cSkeleton::SetSkeletonDisplayOff(int on)
{
    if (on) {
        unsigned int sleep = 1;
        if (m_control.sleepRender != sleep) {
            m_control.sleepRender = sleep;
            if (m_control.sleepRender == 0)
                m_objControl |= 0x2000000;
        }
        m_skelFlags |= 4;
    } else {
        unsigned int sleep = 0;
        if (m_control.sleepRender != sleep) {
            m_control.sleepRender = sleep;
            if (m_control.sleepRender == 0)
                m_objControl |= 0x2000000;
        }
        m_skelFlags &= ~4u;
    }
}
// cSkeleton::UpdateObject(float)  (OG 0x004c1da0, 0x66; PS2 UpdateObject__9cSkeletonFf 0x21f640,
// vtable slot 6) -- body-confirmed. Do nothing unless the skeleton is enabled (flag bit 0 of the
// word at +0x18c); otherwise rebuild it for this frame, recompute the head point when the head
// mode (+0x1b4) is 1, mark it updated (bit 1), and if an attached sub-object (+0x284) exists poke
// its +0x14 and set bit 13. Returns 0 when disabled, 1 otherwise.
int cSkeleton::UpdateObject(float dt)
{
    if ((*(unsigned char *)&m_skelFlags & 1) == 0)
        return 0;
    RefreshSkeletonForNewFrame();
    if (m_headMode == 1)
        CalculateHeadPoint(dt);
    m_skelFlags |= 2;
    if (m_attachment != 0) {
        m_attachment->dirty = 1;
        m_skelFlags |= 0x2000;
    }
    return 1;
}

// (The 0x80-byte block's size-only view is sSkelInitBlock in include/Skeleton.h since 27.11.2026.)

// cSkeleton::cSkeleton(sInitSkeleton&)  (OG 0x004c1ee0, ret 4) -- base-construct the cGeneralMobileFadable
// subobject with an eObjType(9) tag, clear +0x1e4 and +0x18c, copy 0x20 dwords from init+0xf0 to this+0x204,
// then install both vtables (primary 0x00536550 @+0, secondary 0x00536500 @+0x58).
//
// **DOCUMENTED FLOOR, no golden** -- this is the known eObjType-by-value constructor floor: the OG builds
// the eObjType(9) temp DIRECTLY in the outgoing argument slot (`push ecx; mov ecx,esp; push 9; call`),
// which MSVC will not reproduce from a mem-initializer (disproved on cLegoBrickObject 0x00403890).
// It is reconstructed anyway because DEFINING it is what makes MSVC emit cSkeleton's vtable, and that
// vtable is what emits the two byte-matched `@88@` thunks 0x00493420 / 0x00493430.
cSkeleton::cSkeleton(sInitSkeleton &init)
    : cGeneralMobileFadable(eObjType(9), &init)
{
    m_animMaster = 0;
    // THE OG COPIES WITH `rep movsd`, ecx = 0x20 (LITERAL) -- i.e. 0x80 bytes, NO branch. An explicit
    // per-dword `for` loop emits a real loop instead and costs the whole control-flow spine (28.0%
    // skeleton, CF 66.7, 14 control-flow diffs). A SIZE-ONLY struct copy is what makes VC6 emit
    // `rep movsd`; that lowering was established on every backend in 36e. The view claims no fields.
    m_initBlock = init.skelBlock;
    m_skelFlags = 0;
}

// cSkeleton::PreparePhysics()  (OG 0x004c26c0, 0x16 bytes; PS2 PreparePhysics__9cSkeletonFv) -- vtable
// slot 9. Unless bit 0x400 of the flags dword at +0x18c is set, hand off to the physics sub-object at
// +0x58; otherwise report nothing prepared.
// DISCOVERED 2026-08-07 by walking cSkeleton's primary vtable 0x00536550 (slot 9 had no row), and
// confirmed by the SELF-VERIFYING check: this class's already-banked `@88@` thunk 0x00493430 decodes as
// `sub ecx,0x58; jmp 0x004c26c0`, i.e. it jumps here, and LR2.MAP names that thunk
// @88@PreparePhysics__9cSkeletonFv.
// The flag is read as a DWORD on purpose: the OG loads `mov eax,[ecx+18ch]` and then tests `ah,4`, which
// is what MSVC emits for a dword-wide `& 0x400`. Testing the byte at +0x18d instead would emit
// `test byte ptr [ecx+18dh],4` and lose the dword load.
int cSkeleton::PreparePhysics()
{
    // ARM ORDER IS LOAD-BEARING: the OG's FALL-THROUGH is the tail-call, with `jnz` skipping to the
    // return-0. Writing it the other way round (`if (flag) return 0;` first) makes MSVC emit `jz` and swap
    // the arms -- 57% skeleton, 33% control-flow.
    if ((m_skelFlags & 0x400) == 0)
        return StandardPreparePhysics();
    return 0;
}

// File-scope constant initialiser (OG 0x004c1d90, 0xf bytes) -- fld [0x005364f4] / fadd st(0),st(0) /
// fstp [0x0067a3f0] / ret. 0x005364f4 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067a3f0. `fadd st(0),st(0)` is x + x, never x * 2.0f; VC6 cannot
// fold it because pi is an extern const. Same construction as InitConst67a3cc (Particles.cpp),
// InitConst67bc74 (Rendering.cpp), InitConst67b6b0 (BaseForceObjects.cpp), InitConst67a3dc (LapTimer.cpp).
//
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
//
// TU ATTRIBUTION: every 2*PI initialiser sits ON a TU boundary (the row before this one is
// src/laptimer/LapTimer.cpp), so containment cannot settle it. Placed here by the AFTER-SIDE rule under
// its 0x10-proximity guard: the next rowed function is 0x004c1da0, exactly 0x10 later (this 0xf body
// plus its single 0x90 pad), so this is the head of Skeleton.cpp's text. THE GUARD IS WHAT MAKES THIS
// SAFE -- 0x004c1cc0 shares the same next-row at distance 0xe0 and would otherwise claim this TU too,
// and a TU has exactly one 2*PI global. An inference from consistent cases, not an attested fact.
//
// Written as a NAMED function, not a file-scope global: the global form emits a `$E<n>` thunk whose
// number shifts when the TU gains another global. This TU's cRegisterSkeleton initialiser is `_$E5`,
// and keeping it stable is exactly why the named form is used here.
extern float g_pi5364f4;
extern float g_twopi67a3f0;

void InitConst67a3f0() { g_twopi67a3f0 = g_pi5364f4 + g_pi5364f4; }
