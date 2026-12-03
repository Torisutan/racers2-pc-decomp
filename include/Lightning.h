#ifndef LR2_LIGHTNING_H
#define LR2_LIGHTNING_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Lightning.cpp — cLightning object-registry factory (PS2 twin Lightning.cpp / cRegisterLightning). cRegisterLightning::MakeGameObj
// correlated to the PS2 factory by unique object size 0x20c0. Backend base.
struct sInitLightning;

// A single lightning-bolt record (0x7f8 stride); owns a render group @+0x7c8 torn down by sLightningBolt::Free.
struct sLightningBolt {
    char pad00[0x7c8];
    void *rg7c8;              // +0x7c8  render group
    char pad7cc[0x7f8 - 0x7cc];
    void Free();              // 0x004fd600  ( if(rg7c8){ Teardown; delete; rg7c8=0; } )
    // 0x004fd580 -- the per-bolt call cLightning::RenderDirectly makes on every ACTIVE bolt (added 40g).
    // **UNROWED AND UNATTESTED**: no status.json row and no PS2 name; the call operand is a masked reloc,
    // so the match says nothing about it. Address-anchored placeholder, NOT an invented semantic name.
    void Fn4fd580();          // 0x004fd580 [name ours]
};

struct cLightning {
    char   pad00[0x58];          // +0x0000..+0x57
    sLightningBolt bolts[4];     // +0x0058  (stride 0x7f8) -> ends +0x2038
    char   pad2038[0x2084 - 0x2038];
    int    count;                // +0x2084  active bolt count
    char   pad2088[0x20a8 - 0x2088];
    int    mat20a8;              // +0x20a8  material
    int    tex20ac;              // +0x20ac  texture
    int    tex20b0;              // +0x20b0  texture
    int    field20b4;            // +0x20b4
    int    particle20b8;         // +0x20b8  particle
    int    particle20bc;         // +0x20bc  particle
    char   pad20c0[0x20c0 - 0x20c0];
    cLightning(sInitLightning &init);   // 0x4fd630 [declared-only ctor; masked reloc]
    void ShutDownObject();              // 0x004fdc10  slot 7
    int  UpdateObject(float dt);        // 0x004fda30 (slot 6; PS2 0x371a90) tick every bolt + reroll the flicker
    void Render();                      // 0x004fdb20 (slot 12 of vtable 0x00537244) submit up to three batches
    // 0x004fdbd0 (slot 13 of vtable 0x00537244; PS2 `RenderDirectly__10cLightningFPv` 0x371cf0, 168B) -- added 40g. The `ctx`
    // argument is ACCEPTED AND IGNORED, exactly as in cEffectSparkles::RenderDirectly.
    void RenderDirectly(void *ctx);     // 0x004fdbd0
};
// cLightningThread -- one animated bolt path. Layout read off UpdateBezier: TWO point buffers at +0x000
// and +0x180 (0x180 = 32 Vectors each) selected by the index at +0x608; the live point array at +0x300;
// the per-point delta at +0x480; the interpolation countdown at +0x600 and its reload at +0x604; and the
// owner/config pointer at +0x60c (its +0x50 is the point COUNT, its +0x5c the scatter SPREAD).
struct cLightningThread {
    char _pad[0x610];
    void UpdateBezier(int rebuild);   // 0x004fcba0 (PS2 UpdateBezier__16cLightningThreadFi @0x370be0)
    void Update();                    // 0x004fce60 (PS2 Update__16cLightningThreadFv @0x370f40)
    // 0x004fd400 (PS2 UpdateVertexBuffer__16cLightningThreadFv @0x371570) -- fill the four ribbon
    // vertices per spine point. Guarded by the done-flag at +0x7c4.
    void UpdateVertexBuffer();        // 0x004fd400
};

// **THE cClassRegistration BASE IS REQUIRED, NOT COSMETIC (36x, as 36u/36v/36w):** the dynamic
// initializer at 0x004fdcc0 runs the base ctor 0x004bd200 with the name "cLightning" (@0x0054b9a0) and
// then overwrites the installed vtable with this class's own (0x00537294) at the global 0x006f99d0.
// Without the base there is no `m_vt` to overwrite and no ctor to call. cRegisterLightning has NO data
// members of its own, so this adds the base's 0x1c bytes and nothing else. **Lightning.h has exactly ONE
// includer (src/lightning/Lightning.cpp), so the blast radius is a single dir -- counted before editing.**
#include "ClassRegistration.h"   // cClassRegistration + its ctor 0x004bd200 (declared-only)

struct cRegisterLightning : cClassRegistration {
    cRegisterLightning();                             // 0x004fdcc0  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x4fdce0  new(0x20c0) + cLightning ctor
};

#endif // LR2_LIGHTNING_H