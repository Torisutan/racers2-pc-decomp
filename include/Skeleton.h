// skeleton.cpp — cSkeleton. PS2 twin skeleton.cpp / cSkeleton. Anchored by GetObjectSize = `mov eax,0x2a4; ret` (unique @0x004c1f40,
// single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#include "GenMobile.h"   // cGeneralMobileFadable -- the ATTESTED base (ctor 0x0043f8d0)
#ifndef SKELETON_H
#define SKELETON_H

#include "Maths.h"   // Vector / Quaternion (value members below)

// A SIZE-ONLY view of the 0x80-byte block cSkeleton's ctor copies out of sInitSkeleton (+0xf0) into the
// object (+0x204). It claims NO fields -- only the size, measured from the OG's `rep movsd` count
// (ecx = 0x20 literal dwords = 0x80 bytes). (Moved here from Skeleton.cpp as `sSkelInitCopy`.)
struct sSkelInitBlock { char raw[0x80]; };

// sInitSkeleton -- the skeleton spawn descriptor (oracle name: __ct__9cSkeletonFR13sInitSkeleton). PARTIAL
// VIEW: only the 0x80-byte block at +0xf0 that cSkeleton's ctor copies is attested on PC; the leading bytes
// are the base (cGeneralMobileFadable) init data, handed on by address, and the TOTAL size is not known --
// nothing takes sizeof(sInitSkeleton) or holds one by value.
struct sInitSkeleton {
    char           _unk00[0xf0];    // base init data (passed on as a whole; not read field-wise here)
    sSkelInitBlock skelBlock;       // +0xf0  -> cSkeleton::m_initBlock
};

// The optional attachment hanging off cSkeleton+0x284. Only its +0x14 dirty flag is attested
// (cSkeleton::UpdateObject stores 1 there); the rest is not read by any reconstructed body.
struct sSkelAttachment {
    char _unk00[0x14];
    int  m_dirty;            // +0x14
};

// **BASE CHAIN ATTESTED 2026-08-06: `cSkeleton : cGeneralMobileFadable`.** Proven from the OG ctor
// 0x004c1ee0, whose base-ctor call `e8 d5d9f7ff` targets 0x0043f8d0 = cGeneralMobileFadable's ctor, and
// which stores primary 0x00536550 @+0 and secondary 0x00536500 @+0x58. Those two vtable addresses are
// independently confirmed: cSkeleton::GetObjectSize 0x004c1f40 (byte-matched) sits at .rdata 0x005365a0
// = 0x00536550 + 0x50 (slot 20). Nothing here is inferred.
// Slot 18 of 0x00536500 holds cGeneralMobileFadable's dtor thunk 0x00493440, i.e. cSkeleton does NOT
// override the destructor on PC -- so NO destructor is declared here. (LR2.MAP attests
// @88@__dt__9cSkeletonFv on PS2; the PC build folds it onto the base's.)
struct cSkeleton : cGeneralMobileFadable {
    // slots 11/12 -> the `@88@` thunks 0x00493420 / 0x00493430, attested by LR2.MAP as
    // @88@UpdatePhysics__9cSkeletonFv / @88@PreparePhysics__9cSkeletonFv. Declared-only: the real bodies
    // are not reconstructed and each thunk's jmp operand is a masked reloc.
    virtual int UpdatePhysics();        // slot 11 -> @88@ thunk 0x00493420
    virtual int PreparePhysics();       // slot 12 -> @88@ thunk 0x00493430
    cSkeleton(sInitSkeleton &init);   // 0x004c1ee0 [declared-only ctor; masked reloc]
    int GetObjectSize();   // 0x004c1f40 (PS2 cSkeleton::GetObjectSize) -- return 0x2a4
    void HeadOverride(int i);   // 0x004c26e0 (thiscall)
    void SetHeadMaxViewAngle(float degrees);   // 0x004c2770
    void SetExternalForce(Vector &f);   // 0x004c24b0  store f @+0x288 + set flag bit 0x20000 @+0x18c
    void ShutDownObject();              // 0x004c2280  base teardown + shut down/free the @+0x1e4 sub-object + delete @+0x194
    void SetSkeletonDisplayOff(int on); // 0x004c1e10 (PS2 cSkeleton::SetSkeletonDisplayOff(int) 0x0021F6D0,
                                        // skeleton.cpp; LR2.MAP:14011 + (func,global) LR2.MAP:2758) -- clear/set
                                        // the display bit 8 @+8 and bit 2 @+0x18c. Non-virtual: the PC caller
                                        // 0x0044f6e0 (cLegoMiniFig::ChangeMiniFigMode) calls it DIRECTLY.
    int  UpdateObject(float dt);        // 0x004c1da0 (PS2 0x21f640, vtable slot 6)
    void RefreshSkeletonForNewFrame();  // 0x004c22c0 [declared-only]
    void CalculateHeadPoint(float dt);  // 0x004c2790 [declared-only]
    // 0x004c2b60 [declared-only] -- ORACLE-NAMED: PS2 cLegoMiniFig::PositionFigHead 0x0028f170 calls
    // GetHeadPosAndOrient__9cSkeletonFR6VectorR10Quaternion. ADDED 27.11.2026, non-virtual: no layout change.
    void GetHeadPosAndOrient(Vector &pos, struct Quaternion &orient);

    // ===== DATA MEMBERS (skeleton spine run 27.11.2026; was a storage-less "declared-only view") =====
    // Extent PROVEN: base cGeneralMobileFadable ends at +0x180 (cObject 0x58 + cMobilePhysics 0x128; the
    // Fadable subclass adds no data), and GetObjectSize 0x004c1f40 returns 0x2a4. Offsets read from the PC
    // ctor 0x004c1ee0 (+0x1e4 = 0, +0x18c = 0, 0x80-byte copy init+0xf0 -> +0x204) and from every PC body
    // that reads them (this TU, Walker Skeleton.cpp, Minifigs.cpp, AnimMaster.cpp, SplineSkeleton.cpp).
    // Names are repo-local; `_unkNNN` blocks are bytes no reconstructed body reads by this class (TODO).
    char           _unk180[0x18c - 0x180];  // +0x180
    unsigned int   m_skelFlags;     // +0x18c  bit0 enabled, bit1 updated this frame, bit2 display, bit 0x400
                                    //         skip physics prep, 0x2000 attachment dirty, 0x4000 reset anims
                                    //         (cAnimMaster::UpdateObject), 0x20000 external force active
    int            m_animBufSize;   // +0x190  per-player anim buffer size (cAnimMaster::InitialiseObject)
    void          *m_animBuf;       // +0x194  block freed by ShutDownObject
    int            m_headBone;      // +0x198  head bone index; < 0 = no head (HeadOverride)
    Vector         m_headTarget;    // +0x19c  head look-at target (cLegoMiniFig ModeInit* write it)
    char           _unk1a8[0x1b4 - 0x1a8];  // +0x1a8
    int            m_headMode;      // +0x1b4  1 = head override active (HeadOverride / UpdateObject)
    float          m_headMaxViewCos; // +0x1b8  [inferred] dot-product cutoff in CalculateHeadPoint
    Quaternion     m_headLook;      // +0x1bc  head look rotation (HeadOverride resets it to identity)
    float          m_headBlend;     // +0x1cc  head override blend weight (1.0f when enabled)
    char           _unk1d0[0x1e4 - 0x1d0];  // +0x1d0
    struct cAnimMaster *m_animMaster;   // +0x1e4  owned anim master (ctor 0; ShutDownObject deletes it;
                                        //         its own m_owner points back here)
    char           _unk1e8[0x204 - 0x1e8];  // +0x1e8
    sSkelInitBlock m_initBlock;     // +0x204  0x80 bytes copied from sInitSkeleton+0xf0 by the ctor
    struct sSkelAttachment *m_attachment;   // +0x284  optional attachment (UpdateObject marks it dirty)
    Vector         m_externalForce; // +0x288  SetExternalForce
    char           _unk294[0x2a4 - 0x294];  // +0x294
};

typedef char cSkeleton_size_is_0x2a4[(sizeof(cSkeleton) == 0x2a4) ? 1 : -1];
typedef char cSkeleton_flags_at_0x18c[((unsigned)&((cSkeleton *)0)->m_skelFlags == 0x18c) ? 1 : -1];
typedef char cSkeleton_headLook_at_0x1bc[((unsigned)&((cSkeleton *)0)->m_headLook == 0x1bc) ? 1 : -1];
typedef char cSkeleton_anim_at_0x1e4[((unsigned)&((cSkeleton *)0)->m_animMaster == 0x1e4) ? 1 : -1];
typedef char cSkeleton_init_at_0x204[((unsigned)&((cSkeleton *)0)->m_initBlock == 0x204) ? 1 : -1];
typedef char cSkeleton_force_at_0x288[((unsigned)&((cSkeleton *)0)->m_externalForce == 0x288) ? 1 : -1];

// cRegisterSkeleton — object-registry factory for cSkeleton (PS2 cRegisterSkeleton, skeleton.cpp).
//
// **THE cClassRegistration BASE IS REQUIRED, NOT COSMETIC (36u):** the dynamic initializer at
// 0x004c2d70 runs the base ctor 0x004bd200 with the name "cSkeleton" (@0x0054a63c) and then overwrites
// the installed vtable with this class's own (0x005365a4) at the global 0x0067a3f8. Without the base
// there is no `m_vt` to overwrite and no ctor to call. The struct has NO data members of its own, so
// this adds the base's 0x1c bytes and nothing else; nobody default-constructs it or takes its sizeof.
#include "ClassRegistration.h"   // cClassRegistration + its ctor 0x004bd200 (declared-only)

struct cRegisterSkeleton : cClassRegistration {
    cRegisterSkeleton();                              // 0x004c2d70  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x004c2d90  new(0x2a4) + cSkeleton ctor
};

#endif // SKELETON_H
