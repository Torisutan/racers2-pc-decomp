// Golden Brick.cpp - cGoldenBrick. PS2 twin Golden Brick.cpp / cGoldenBrick. Backend base.

#include "GoldenBrick.h"
#include "StoryControl.h"   // g_storyMgr @0x554484 + cStoryManager::UnregisterGoldenBrick (0x411230)

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

#define GB(o) (*(int *)((char *)this + (o)))

// cGoldenBrick base-ctor scaffolding. On PS2 the base is one call cGeneralStatic::cGeneralStatic(eObjType,
// sInitGeneralStatic*); the PC build constructs the eObjType value-class temp inline (its ctor 0x00401410 does
// id = category<<8, so eObjType(9) == 0x900, matching the PS2 arg) and passes it by value to the base ctor
// 0x004a3cd0. eObjType is the shared cObject type tag (include/Object.h).
// 0x004a3cd0 is cGeneralStatic::Construct, already declared in LegoBricks.h. This TU used to invent
// `struct cGeneralStaticCtorView { void CtorBase(eObjType, sInitGeneralStatic *); }` for it -- one function
// under two class names, so a duplicate mangled symbol. Collapsed 2026-07-30 (alias closure).
#include "LegoBricks.h"   // cGeneralStatic::Construct 0x004a3cd0 (+ the sInitGeneralStatic fwd decl)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
extern int cGoldenBrick_vt;     // 0x00530f3c  primary vtable (scalar-deleting dtor)
extern int cGoldenBrick_vt58;   // 0x00530eec  secondary interface vtable @+0x58

// cGoldenBrick::cGoldenBrick(sInitGoldenBrick&)  (OG 0x0043b4e0, 0x5a bytes; PS2 0x351300) — construct a
// collectable golden-brick: run the cGeneralStatic base ctor with eObjType(9)=0x900 + the init data, zero the
// runtime fields (+0xb4/+0xb8/+0xc4/+0x108/+0x124 then +0xbc/+0xc0), and install the two vtables (+0 primary,
// +0x58 secondary). Body-confirmed == PS2 cGoldenBrick ctor.
// 20s: the base is now NAMED IN THE MEM-INITIALIZER LIST (cGoldenBrick really does derive from
// cGeneralStatic -- sizeof(cGeneralStatic) == 0xb4 and the first own-field store is at exactly +0xb4).
// That makes the compiler emit BOTH vptr stores itself, in the OG's position, and it splits the field
// stores into two register-allocation regions: the five init-list members are stored BEFORE the vptrs
// (20r's rule) out of one zeroed register, and the two body assignments AFTER them out of a second.
cGoldenBrick::cGoldenBrick(sInitGoldenBrick &init)
    : cGeneralStatic(eObjType(9), (sInitGeneralStatic *)&init)
    , m_state(0)
    , m_alpha(0)
    , m_subObject(0)
    , m_108(0)
    , m_124(0)
{
    m_model0 = 0;
    m_model1 = 0;
}

// cGoldenBrick::ShutDownObject()  (OG 0x0043b8c0, 0xc0 bytes; slot 7) — full teardown: base teardown, free
// the brick's texture (@+0x120), free + null every particle in the pooled array (@+0x11c, count @+0x118)
// then release the array itself, delete the two cached models (@+0xc0, @+0xbc, walked backward), scalar-
// delete the sub-object @+0xc4 (vtable slot 0), and finally, if the game-manager singleton exists,
// unregister this brick from it. Body-confirmed vs PS2 0x351770.
void cGoldenBrick::ShutDownObject()
{
    ((cGeneralStatic *)this)->ShutDownObject();   // cGeneralStatic::ShutDownObject PC 0x004bcef0 / PS2 0x00303170
    gpRenderer->UnloadTexture(GB(0x120), 1);
    for (int i = 0; i < GB(0x118); ) {
        gParticleManager.FreeParticle((cParticle *)((int *)GB(0x11c))[i]);
        i++;
        ((int *)GB(0x11c))[i - 1] = 0;
    }
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory((void *)GB(0x11c));
    int *m = (int *)((char *)this + 0xc0);
    int j = 2;
    do {
        if (*m != 0) {
            gModelTracker.DeleteModel((cModel *)*m);
            *m = 0;
        }
        m--;
        j--;
    } while (j != 0);
    if (GB(0xc4) != 0) {
        ((cGBSubObject *)GB(0xc4))->ScalarDtor(1);
        GB(0xc4) = 0;
    }
    if (gTheGameManager.m_storyMgr != 0)
        gTheGameManager.m_storyMgr->UnregisterGoldenBrick(this);
}

// cGoldenBrick::GetObjectSize()  (OG 0x0043b540; PS2 cGoldenBrick::GetObjectSize) -- the object size.
int cGoldenBrick::GetObjectSize()
{
    return 0x128;
}

// cRegisterGoldenBrick::MakeGameObj(int, void*)  (OG 0x0043b4b0, 0x25 bytes) — allocate a cGoldenBrick
// (0x128 = its GetObjectSize) and construct it from the init data; null on allocation failure. Correlated to
// the PS2 cRegisterGoldenBrick::MakeGameObj by unique object size 0x128 (== cGoldenBrick::GetObjectSize).
void *cRegisterGoldenBrick::MakeGameObj(int version, void *initData)
{
    cGoldenBrick *obj = (cGoldenBrick *)::operator new(0x128);
    if (obj != 0)
        return new (obj) cGoldenBrick(*(sInitGoldenBrick *)initData);
    return 0;
}

// cGoldenBrick::GoldenBrickCollected()  (OG 0x0043c190, 0x8 bytes; PS2 0x003525c0) — the brick was collected:
// kick off the fade-out (StartFade(0), which sets the fade state @+0xb4=3 and clears the alpha @+0xb8).
void cGoldenBrick::GoldenBrickCollected()
{
    StartFade(0);
}

#include "Random.h"   // cRandqfloat -- the multidef float RNG; the linker homed its copy in THIS compiland

// cRandqfloat::rand()  (OG 0x0043bcb0, 0x27 bytes, ends 0x0043bcd7 then NINE `90`; PS2
// rand__11cRandqfloatFv, listed multidef) -- one step of the bit-stuffed LCG, returning a float in [0, 1).
//
// **HOMED HERE BY ADDRESS, NOT BY TOPIC (the 32m rule).** The RNG has nothing to do with golden bricks, but
// LR2.MAP marks this symbol MULTIDEF -- it is emitted into several TUs and the linker keeps ONE copy -- and
// 0x0043bcb0 lands between cGoldenBrick::UpdateObject (0x0043b980) and cGoldenBrick::Render (0x0043bce0),
// both of which this file owns. The surviving copy is this compiland's, so the definition goes here.
// Random.h itself is unchanged: the stream fields are reached by offset cast, so no layout is claimed and
// none of Random.h's many other includers is disturbed.
//
// Stream layout, already documented in src/random/Random.cpp: +0 multiplier, +4 increment, +8 exponent
// or-bits, +0xc mantissa and-mask, +0x10 current seed.
//
// THE ENTRY `push ecx` IS A PLAIN 4-BYTE LOCAL, not an argument slot and not a `this` spill (the next
// instruction is `mov eax,[ecx]`, not `mov ecx,esp`) -- it is the scratch word the bit-pun stores through
// before `fld` reads it back as a float.
//
// The pooled 1.0f at 0x0052f2d0 is the ONLY constant in the expression, so the 31p lever applies and it is
// written as a LITERAL: that is what produces `fld [esp]` / `fsub [pool]` rather than the reverse order.
//
// **RESIDUAL: 12 of 14 instructions are byte-identical; the two that differ are the imul's operand
// PLACEMENT.** The OG loads the MULTIPLIER into the register and uses the SEED as the memory operand
// (`mov eax,[ecx]` ... `imul eax,[ecx+0x10]`); we get the mirror image. Register-normalized equals skeleton
// (85.7 both), so by the 32a rule this is operand pairing, not allocation. THREE source spellings were
// tried and ALL emitted identically -- `s[0] * s[4]`, `s[4] * s[0]`, and hoisting both `s[0]` and `s[1]`
// into named locals first. **MSVC canonicalises which side of an integer `imul` reaches the register, and
// source order does not steer it.** The one lever left untried is giving cRandqfloat REAL NAMED FIELDS
// instead of this int-array cast; that is a layout claim on a header included by a dozen directories, so
// it is a deliberate decision rather than a probe.
float cRandqfloat::rand()
{
    int *s = (int *)this;
    s[4] = s[0] * s[4] + s[1];
    int bits = (s[3] & s[4]) | s[2];
    return *(float *)&bits - 1.0f;
}

// cGoldenBrick::StartFade(int fade)  (OG 0x0043c140, 0x42 bytes; PS2 0x003524d0) — begin a fade: fade in (fade!=0)
// makes the brick visible (helper sets the vis bits), state @+0xb4 = 2, alpha @+0xb8 = 1.0f; fade out (fade==0)
// sets state @+0xb4 = 3 and clears the alpha @+0xb8. The vis-bit helper is cGoldenBrick::SwitchVisOnOff(int)
// (ORACLE-ATTESTED t322, PS2 0x00352400) -- ICF-folded with cBonusVortex::SwitchVisOnOff onto 0x00439b50.
void cGoldenBrick::StartFade(int fade)
{
    if (fade != 0) {
        SwitchVisOnOff(1);
        *(int *)((char *)this + 0xb4) = 2;
        *(unsigned int *)((char *)this + 0xb8) = 0x3f800000;
    } else {
        *(int *)((char *)this + 0xb4) = 3;
        *(int *)((char *)this + 0xb8) = 0;
    }
}
