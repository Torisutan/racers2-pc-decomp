// Snow.cpp — cWorldSnow (per-camera snow effect) : cEffectRenderer. PS2 __ct__10cWorldSnow @0x26b300.
// PC vtables cEffectRenderer 0x532a3c (shared with Rain), cWorldSnow 0x532ad8. Sibling of cWorldRain; the
// register/manager (cRegisterWorldSnow / cWorldSnowManager) live in the same PC region as Rain's.
//
// HOW LOCATED (PC): 0x46d830 stores 0x532a3c then 0x532ad8; body-confirmed = PS2 cWorldSnow ctor
// (15 flake records @+0x5c stride 0x1c cleared, +0xc = pInit->0x34 & ~1, +0x4c = pInit->0x38, +4 = camera).

#ifndef SNOW_H
#define SNOW_H

struct sInitSnow {
    char pad[0x34];
    int  f34;                      // +0x34  (-> +0xc, masked ~1)
    int  f38;                      // +0x38  (-> +0x4c)
};
struct cCamera;                    // opaque owning camera (cWorldSnow+0x4)

struct cOverlay;
struct sSnowFlake {          // 0x1c bytes; its ctor clears the first dword (the 15-step loop in the cWorldSnow ctor)
    cOverlay *a;             // +0x00  the flake overlay (Render shows/hides it, ShutDown frees it)
    char  pad04[0x14 - 0x04];
    int   visible;           // +0x14  visibility handed to SetVisibility when the camera matches [inferred name]
    char  pad18[0x1c - 0x18];

    sSnowFlake() : a(0) {}   // [inferred] same shape as Rain's cScreenRain() : overlay1(0), overlay2(0)
};

// cEffectRenderer: the ONE shared abstract, vtable-only base (EffectRenderer.h, vtable 0x00532a3c).
// REBASED 15.12.2026: this header used to carry its own cEffectRenderer holding the snow state below plus a
// __forceinline ctor clearing it. The fields are cWorldSnow's own: VC6 runs member initialisers BETWEEN the
// base and the derived vptr stores, exactly as the byte-DONE sibling cWorldRain ctor 0x0046b470 shows
// (base vptr, mem-inits + cScreenRain loop, derived vptr, body), so `: field8(0), fieldc(0)` + the
// sSnowFlake ctor reproduce the retail ctor 0x0046d830 without a stand-in base.
#include "EffectRenderer.h"

// cWorldSnow — the per-camera snow effect. PS2 vtable cWorldSnow::__vt 0x0039bb00 = 2 header + 5 slots
// (cEffectRenderer's five), PC 0x00532ad8.
struct cWorldSnow : cEffectRenderer {
    cCamera  *camera;             // +0x04  (set by the ctor)
    int       field8;             // +0x08  particle buffer ptr (freed by Shutdown)
    int       fieldc;             // +0x0c  particle count (mem-init 0, then pInit->0x34 & ~1)
    int       field10;            // +0x10  texture handle
    int       field14;            // +0x14  texture handle
    char      pad18[0x4c - 0x18]; // +0x18..0x4b
    int       field4c;            // +0x4c  (= pInit->0x38)
    char      pad50[0x5c - 0x50]; // +0x50..0x5b
    sSnowFlake flakes[15];        // +0x5c..0x1ff  (15 * 0x1c)

    cWorldSnow(sInitSnow *pInit, cCamera *cam);   // 0x0046d830 (PS2 0x26b300)
    virtual void Initialise();                    // slot 0  0x0046da20 (PS2 0x26b3c0)
    virtual int  Update();                        // slot 1  0x0046dcd0 (PS2 0x26b780)
    virtual void Render();                        // slot 2  0x0046e340 show/hide the 15 flakes, then draw
    virtual void RenderDirectly(void *pView);     // slot 3  0x0046e3a0 (PS2 0x26c4b0)
    virtual void Shutdown();                      // slot 4  0x0046e5c0
};
typedef char _chk_cWorldSnow_flakes[((unsigned)&((cWorldSnow *)0)->flakes == 0x5c) ? 1 : -1];

// cEffectChild (sub-effect view: Shutdown@4 + inline dtor) + cObjectG (manager base): shared spine.
#include "EffectManagerBase.h"

// cWorldSnowManager — the snow-effect manager. Children @+0x58 / count @+0x68. Size 0xa8. Vtable ~0x532b1c.
struct cWorldSnowManager : cObjectG {
    char          pad04[0x58 - 0x04];  // +0x04..0x57
    cEffectChild *children[4];         // +0x58..0x67
    int           count;               // +0x68
    sInitSnow     m_init;              // +0x6c..0xa7  copy of the spawn block (the children are built from it;
                                       //   InitialiseObject rescales m_init.f34 by camera count and detail)

    virtual void InitialiseObject();          // slot 4 (0x0046e9b0; PS2 0x26cc20)
    virtual void ShutDownObject();            // slot 7 (0x0046eb00)
    // Added 39y. Drives the 4 children through cEffectChild::Render (slot 2). NOTE this is the MANAGER's
    // Render -- distinct from cWorldSnow::Render 0x0046e340, which is the per-camera CHILD's.
    virtual void Render();                    // 0x0046ead0 (PS2 cWorldSnowManager::Render 0x26ceb0)
    // REMOVED 2026-09-03: `void *Helper472dd0(); // 0x00472dd0`. It was never a method of this class and
    // 0x00472dd0 was never a function -- the address is MID-BODY inside cExplosionSmokingDebris (enclosing
    // start 0x00472d60), so a call there would pop the return address into esi. InitialiseObject's first
    // call is `call 004A2DD0` = the already byte-DONE static cObjectList::GetpObjList(), declared in
    // include/ObjectList.h; src/snow/Snow.cpp now calls that. Do not reintroduce this declaration.
    cWorldSnowManager(sInitSnow *pInit);      // 0x0046e920 (declared-only; complex ctor)
};

// cRegisterWorldSnow — the snow factory-registry stub.
struct cRegisterWorldSnow {
    virtual cWorldSnowManager *MakeGameObj(int type, void *pInit);   // 0x0046eb70
};

#endif // SNOW_H
