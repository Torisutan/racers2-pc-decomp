// Shooting Stars.cpp — cShootingStars sky effect. PS2 twin Shooting Stars.cpp. Backend base.

#include "ShootingStars.h"

extern void operator delete(void *p);   // 0x004a41b0
extern cRenderer *gpRenderer;            // *(cRenderer**)0x00549dfc

// The render group (+0x94) is torn down through its shared teardown helper (0x004a7cc0) before being freed.
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// cShootingStars::ShutDownObject()  (OG 0x004794d0, 0x61; PS2 ShutDownObject__14cShootingStarsFv 0x36cff0,
// vtable slot 7) -- tear down + free the render group (+0x94), free the star material (+0xa8), free the owned
// buffer (+0x98), then run the cObject base teardown.
void cShootingStars::ShutDownObject()
{
    void *rg = renderGroup;
    if (rg != 0) {
        ((cRenderGroup *)rg)->~cRenderGroup();
        operator delete(rg);
        renderGroup = 0;
    }
    gpRenderer->UnloadMaterial(material);
    void *buf = buffer;
    if (buf != 0) {
        operator delete(buf);
        buffer = 0;
    }
    cObject::ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cShootingStars::Render()  (OG 0x00479a90, 0x29 bytes) -- hand the star batch to the render context.
//
// SIZE RE-DERIVED before matching (the row carried a pc_size while ALSO saying the function end was not
// determined): the body ends on `ret` at 0x00479ab8 with 0x00479ab9 onward as 0x90 padding = exactly 0x29.
//
// The idiom is already in the tree -- src/effects/FlameTrail.cpp does the same call with the same mask
// expression. `dev` is a LOCAL because the OG loads gpRenderer->device ONCE and then uses it four times
// (field1c, field14, the vtable, and the receiver), which is exactly when a local changes codegen.
// This one passes mode 5 (FlameTrail passes 4) and does NOT subtract the trailing 1 that FlameTrail does.
void cShootingStars::Render()
{
    cRenderCache *cache = (cRenderCache *)gpRenderer->device;
    cache->Add((eRenderType)5, 0, this, (cache->tableSize - 1) << cache->field14);
}

// gRegisterShootingStars' file-scope dynamic initializer  (OG 0x00479b50, 0x1a bytes; `ret` at 0x00479b69,
// then SIX `90` before the factory at 0x00479b70 -- the +0x20 spacing, CONFIRMED FROM THE BYTES.)
// ORACLE: LR2.MAP 8804 places gRegisterShootingStars in `Shooting Stars.cpp`, this TU; the .bss line at
// 24191 gives the object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// **FIRST OF THE NINE STRUCT-LESS REGISTRIES.** There is no cRegisterShootingStars anywhere in include/ or
// src/, so FACTORY-0x20 had nothing to anchor on. It was found the other way round: STRING search for
// "cShootingStars" (-> 0x0054790c), then a hex search for `68 0c 79 54 00`, which landed here -- and the
// +0x20 spacing then CONFIRMED the factory rather than locating it. The string is the entry point when the
// factory is unknown.
//
// The twenty-second instance of the 0x1a registration idiom and the THIRTEENTH in the absolute-addressing
// encoding: `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is forward (0x00479b5f + 0x436a1 == 0x004bd200); direction carries no meaning.
//
// The pushed literal is at 0x0054790c and READS "cShootingStars".
// **The match cannot confirm the string, nor WHICH FUNCTION this is: four of the five instructions are
// masked relocs (37m). Identity rests on the string search that found it, the oracle TU, the decoded
// operands and the COFF relocation table.**
//
// The runtime object address 0x00572710 is taken from `mov ecx,<imm32>`. The stored vtable 0x005330e4 is
// the REGISTRY's own; NO SLOTS WERE READ.
//
// The factory at +0x20 (0x00479b70, UNROWED) opens `push 0xb4`, so cShootingStars is 0xb4 bytes.
// **THAT SIZE IS SHARED WITH cThePits, SO IT CORROBORATES NOTHING ON ITS OWN (37k)** -- it is recorded as
// an observation, not as identification.
//
// Written .cpp-LOCAL because the registry class exists in NO header (37a's case, not 37o/37p's virtual
// one); the object carries the oracle-attested name.
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

extern int cRegisterShootingStars_vt;      // 0x005330e4 -- slots NOT read

struct cRegisterShootingStarsReg : cClassRegistration {
    cRegisterShootingStarsReg();
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

inline cRegisterShootingStarsReg::cRegisterShootingStarsReg()
    : cClassRegistration((char *)"cShootingStars")
{
}

cRegisterShootingStarsReg gRegisterShootingStars;    // 0x00572710

// cRegisterShootingStars::MakeGameObj(int, void *)  (OG 0x00479b70, 0x25 bytes; the `ret 8` of the NULL
// tail is at 0x00479b92, then ELEVEN `90` -- READ FROM THE BYTES.)
//
// The seventeen-times-matched ALLOCATING form, and the twin is exact this time: cRegisterClouds::MakeGameObj
// (0x0046b2c0) is also 0x25 and has the same twelve instructions. Both exit tails are separate
// (`ret 8` after the ctor call, then a standalone `xor eax,eax` / `ret 8`), which is MSVC duplicating the
// epilogue rather than tail-merging -- so `return 0;` costs nothing here (37b).
//
// **0xb4 IS THE ALLOCATION SIZE, AND IT IS SHARED WITH cThePits, SO IT IDENTIFIES NOTHING ON ITS OWN
// (37k)** -- the identification rests on the oracle TU and on this factory sitting at initialiser+0x20.
//
// **THE CTOR TAKES A POINTER, NOT A REFERENCE.** LR2.MAP 13393 spells it
// `__ct__14cShootingStarsFP18sInitShootingStars` = cShootingStars::cShootingStars(sInitShootingStars *).
// The two spellings are codegen-identical here (both push the address), so the match cannot tell them
// apart; the ORACLE decides, and the pointer form is what is written.
//
// The ctor address 0x00479060 is INFERRED from the call displacement (0x00479b8d - 0xb2d) and is UNROWED.
// It is below cShootingStars::InitialiseObject (0x00479100, rowed IDENTIFIED at 0x387), so it does not
// land inside a rowed body (37c/37u).
extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

struct cRegisterShootingStars {
    void *MakeGameObj(int version, void *initData);   // 0x00479b70
};

void *cRegisterShootingStars::MakeGameObj(int version, void *initData)
{
    cShootingStars *obj = (cShootingStars *)::operator new(0xb4);
    if (obj != 0)
        return new (obj) cShootingStars((sInitShootingStars *)initData);
    return 0;
}

// UNNAMED file-scope dynamic initialiser  (OG 0x00479bb0, 0xf bytes; `c3` at 0x00479bbe, ONE `90`, next
// function at 0x00479bc0). Reached through the CRT thunk at 0x00479ba0 (`e9 0b 00 00 00` + five `90`),
// the same thunk mechanism as the registry initialiser's -- so this TU emits TWO of them.
//
// FOUND BY READING PAST THE FACTORY'S PADDING rather than by any search. It sits contiguously after
// MakeGameObj + its 11 bytes of padding + the thunk, so it belongs to this same .obj.
//
// `FADD ST0,ST0` IS `x + x`, NOT `2.0f * x` -- the 29u/29y distinction. 0x005330f4 was READ FROM THE
// IMAGE and holds 0x40490fdb = 3.14159274f, i.e. a pi copy DISTINCT from g_pi531038 (src/flare) and
// g_pi53333c (src/events). The PC computes the full turn at RUNTIME because pi is an extern const it
// cannot constant-fold -- the same reason BuilderCommon.cpp:841 records.
//
// **NEITHER GLOBAL IS ORACLE-NAMED.** LR2.MAP's Shooting Stars.cpp data symbols are @1461, @1462, @1577,
// @1856 and pRegisterShootingStars -- all compiler-generated locals, none matching a float pair. The
// names below are OUR address-anchored placeholders, exactly as ScriptedEventList.cpp does for its twin.
extern float g_3pt14159274_5330f4;       // 0x005330f4 (= 3.14159274f), read from the image
float g_twopi57272c = 0.0f;    // 0x0057272c (= pi + pi)

void InitConst57272c()
{
    g_twopi57272c = g_3pt14159274_5330f4 + g_3pt14159274_5330f4;
}

#include "Textures.h"
#include "VisualizationObjectsInternal.h"
#include "MobilePhysics.h"
#include "MemorySystem.h"
#include "FMemcpy.h"   // fmemcpy -- the OG copies with the jecxz-guarded rep movsd/movsb helper
#include <string.h>

// PC 0x00479100 / PAL 0x0036cc50. The star constructor and render-group
// constructors are real C++ members; the compiler owns the array loop.
void cShootingStars::InitialiseObject()
{
    cMaterialProps props;
    cObject::InitialiseObject();
    buffer = new cShootingStar[init.numStars];
    props.props.m_colour0 = sColour(0, 0, 0, 0);
    props.props.m_colour10 = sColour(0, 0, 0, 0);
    props.props.m_colour20 = sColour(0, 0, 0, 0);
    props.props.m_lightColour = sColour(0, 0, 0, 0);
    props.props.m_unknown40 = 0;
    props.props.m_blendMode = 1;
    material = gpRenderer->LoadMaterial(&props, 1);
    renderGroup = new cRenderGroup;
    int count = init.numStars;
    renderGroup->f4 = (unsigned short)material;
    renderGroup->f0 = 0;
    renderGroup->f2 = 0;
    renderGroup->fc = (cVertexBuffer *)gpRenderer->CreateVertexBuffer(0xd, count * 4, 1, 1);
    renderGroup->f10 = (cPrimitiveBuffer *)gpRenderer->CreatePrimitiveBuffer(PRIMITIVE_TYPE_0, count * 6);
    cTextureBlends &blends = renderGroup->m_textureBlends;
    blends.m_mapTypes = 0;
    blends.m_count = 0;
    blends.m_b7 = 1;
    cTextureBlends &newBlends = renderGroup->m_textureBlends;
    if (newBlends.m_count < 4) {
        cTextureBlend &blend = newBlends.m_blends[newBlends.m_count++];
        blend.m_mapType = 0;
        blend.m_state.m_texture = 0xffff;
        blend.m_state.m_b6 = 0;
        blend.m_state.m_b7 = 0;
        newBlends.m_mapTypes |= 1;
    }
    renderGroup->m_flag5 = 1;
    renderGroup->m_flag6 = 1;
    cPrimitiveBuffer *buffer = renderGroup->f10;
    if (buffer->Open(0, count * 6, 1) == 1) {
        unsigned short *indices = (unsigned short *)cMemorySystem::GetMemorySys()->GetMemory(
            count * 12, "Temp indices");
        short base = 0;
        unsigned short *p = indices;
        for (int i = 0; i < init.numStars; ++i) {
            *p++ = base;
            *p++ = base+1;
            *p++ = base+2;
            *p++ = base+1;
            *p++ = base+3;
            *p++ = base+2;
            base += 4;
        }
        fmemcpy(buffer->nextIndex, indices, count * 12);
        buffer->nextIndex += count * 6;
        cMemorySystem::GetMemorySys()->FreeMemory(indices);
        buffer->Close(1, 1);
    }
    colour = cRGBA(0, 0xb0, 0xff, 0);
    direction = Vector(1, 0, 0);
    spawnThreshold = 1.0f - init.rate / ((float)cAtomPhysics::PhysicsFPS * 0.25f);
    gpRenderer->FinaliseRenderGroup(*renderGroup);
}
