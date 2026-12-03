// Rain.cpp — cWorldRain (per-camera rain effect) + cWorldRainManager + shared cEffectRenderer base.
// PS2 oracle: __ct__10cWorldRainFP9sInitRainP7cCamera @0x2f0e70 (Rain.cpp); PC vtables cEffectRenderer 0x532a3c,
// cWorldRain 0x532a28, cWorldRainManager ~0x532a7c. One cWorldRain is created per player camera by the manager.
//
// HOW LOCATED (PC): coverage worklist "mislabeled-tiny orphan" 0x46b470; body-confirmed = PS2 cWorldRain ctor
// (2-vtable install cEffectRenderer->cWorldRain, identical 32-record drop array @+0x50 stride 0x1c cleared
// [0]/[4], [0xf5]=pInit->0x34, [1]=camera). Snow's ctor differs -> definitively Rain.

#ifndef RAIN_H
#define RAIN_H

struct sInitRain {
    char pad[0x34];
    int  f34;                      // +0x34  (raindrop count seed -> cWorldRain +0x3d4)
};
struct cCamera;                    // opaque; the owning player camera (stored at cWorldRain+0x4)

// A single rain drop record (0x1c bytes; the base ctor clears the first two dwords of each).
struct sRainDrop { int a; int b; char pad[0x1c - 8]; };

// cEffectRenderer — abstract render-effect base (RenderDirectly pure -> purecall vtable slots). It owns the
// full effect state; its ctor installs __vt__cEffectRenderer and clears the drop array + the +0x3d0 fields.
// (camera and field3d4 are set by the derived ctor, hence not cleared here.)
struct cEffectRenderer {
    cCamera  *camera;             // +0x04  (set by the derived ctor)
    int       mat8;               // +0x08  material (freed by Shutdown)
    int       texC;               // +0x0c  texture handle
    int       tex10;              // +0x10  texture handle
    int       tex14;              // +0x14  texture handle
    char      pad18[0x50 - 0x18]; // +0x18..0x4f
    sRainDrop drops[32];          // +0x50..0x3cf  (32 * 0x1c); each holds 2 overlay ptrs (a @+0, b @+4)
    int       field3d0;           // +0x3d0  memory buffer (freed by Shutdown)
    int       field3d4;           // +0x3d4  (set by the derived ctor = pInit->f34)
    int       field3d8;           // +0x3d8  standalone overlay ptr
    int       field3dc;           // +0x3dc  render group 2
    int       field3e0;           // +0x3e0  render group 1
    char      pad3e4[0x40c - 0x3e4];

    __forceinline cEffectRenderer();  // installs vtbl @this+0, clears drops[] + field3d0/d8/dc/e0 (inlined into derived ctor)
    virtual void RenderDirectly(void *pView) = 0;   // pure
};

// cWorldRain — the per-camera rain effect (thin derived: installs its vtable + seeds count/camera). Size 0x40c.
struct cWorldRain : cEffectRenderer {
    cWorldRain(sInitRain *pInit, cCamera *cam);   // 0x0046b470 (PS2 0x2f0e70)
    virtual void RenderDirectly(void *pView);     // override (cWorldRain vtable slot)
    void Shutdown();                              // 0x0046d2d0
    void Render();                                // 0x0046cad0 (PS2 Render__10cWorldRainFv 0x2f3190)
};

// cEffectChild (sub-effect view: Update@1/Shutdown@4 + inline dtor) + cObjectG (manager base): shared spine.
#include "EffectManagerBase.h"

// cWorldRainManager — the rain-effect manager (a cObject game object). Holds up to 4 per-camera cWorldRain
// children @+0x58 and their count @+0x68. Size 0xa4. PC vtable 0x00532a6c.
//
// THE +0x6c..0xa3 PADDING IS AN EMBEDDED sInitRain (0x38 bytes = 0xa4 - 0x6c, exactly sizeof(sInitRain)).
// Established 2026-08-14 by InitialiseObject, which passes `&this->init` (`lea ecx,[esi+0x6c]`) straight to
// the cWorldRain ctor and rewrites its f34 in place -- so `*(int *)(this + 0xa0)` in the disassembly IS
// `init.f34` (0x6c + 0x34 = 0xa0), the total raindrop count the manager divides among the cameras.
struct cWorldRainManager : cObjectG {
    char          pad04[0x58 - 0x04];  // +0x04..0x57
    cEffectChild *children[4];         // +0x58..0x67
    int           count;               // +0x68
    sInitRain     init;                // +0x6c..0xa3  (spawn descriptor, reused as each child's descriptor)

    virtual void InitialiseObject();          // slot 4 (0x0046d5d0)
    virtual int  UpdateObject(float dt);      // slot 6 (0x0046d6f0)
    virtual void ShutDownObject();            // slot 7 (0x0046d730)
    cWorldRainManager(sInitRain *pInit);      // 0x0046d540 (declared-only; complex String24/block-copy ctor)
};

// cRegisterWorldRain — the factory-registry stub. MakeGameObj allocates + constructs the manager.
struct cRegisterWorldRain {
    virtual cWorldRainManager *MakeGameObj(int type, void *pInit);   // 0x0046d7a0
};

#endif // RAIN_H
