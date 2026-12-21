// Snow.cpp — cWorldSnow (per-camera snow effect) : cEffectRenderer. PS2 __ct__10cWorldSnow @0x26b300.
// PC vtables cEffectRenderer 0x532a3c (shared with Rain), cWorldSnow 0x532ad8. Sibling of cWorldRain; the
// register/manager (cRegisterWorldSnow / cWorldSnowManager) live in the same PC region as Rain's.
//
// HOW LOCATED (PC): 0x46d830 stores 0x532a3c then 0x532ad8; body-confirmed = PS2 cWorldSnow ctor
// (15 flake records @+0x5c stride 0x1c cleared, +0xc = pInit->0x34 & ~1, +0x4c = pInit->0x38, +4 = camera).

#ifndef SNOW_H
#define SNOW_H

#include "Object.h"        // cObject, sInitCObject
#include "ScratchName.h"

struct sInitSnow : sInitCObject {  // 0x3c; same shape as Rain's sInitRain
    int  f34;                      // +0x34  (-> +0xc, masked ~1)
    int  f38;                      // +0x38  (-> +0x4c)

    sInitSnow() : sInitCObject(0, String24("NoName"), String24(DAT_553888)) {}
};
struct cCamera;                    // opaque owning camera (cWorldSnow+0x4)

struct cOverlay;
struct sSnowFlake {          // 0x1c bytes; its ctor clears the first dword (the 15-step loop in the cWorldSnow ctor)
    cOverlay *a;             // +0x00  the flake overlay (Render shows/hides it, ShutDown frees it)
    int   m_i04;             // +0x04  Reset 0
    int   m_i08;             // +0x08  Reset 0
    int   m_i0c;             // +0x0c  Reset 0
    int   m_life;            // +0x10  Reset 150 to 250 [inferred]
    int   visible;           // +0x14  visibility handed to SetVisibility when the camera matches [inferred name]
    float m_turn;            // +0x18  Reset -1 to 1 [inferred]

    float RandomPosition();  // 0x0046d7f0 [inferred name]
    void  Reset(float aspect);   // 0x0046d880 [inferred name]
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
    ~cWorldSnow() {}
    float RandomOffset();                         // 0x0046d9e0 [inferred name]
    virtual void Initialise();                    // slot 0  0x0046da20 (PS2 0x26b3c0)
    virtual int  Update();                        // slot 1  0x0046dcd0 (PS2 0x26b780)
    virtual void Render();                        // slot 2  0x0046e340 show/hide the 15 flakes, then draw
    virtual void RenderDirectly(void *pView);     // slot 3  0x0046e3a0 (PS2 0x26c4b0)
    virtual void Shutdown();                      // slot 4  0x0046e5c0
};
typedef char _chk_cWorldSnow_flakes[((unsigned)&((cWorldSnow *)0)->flakes == 0x5c) ? 1 : -1];

// cWorldSnowManager — one cWorldSnow per player camera. Vtable 0x00532af4 (slots as cWorldRainManager's).
struct cWorldSnowManager : cObject {
    cWorldSnow *children[4];                    // +0x58
    int         count;                          // +0x68
    sInitSnow   m_init;                         // +0x6c  copy of the spawn block; InitialiseObject rescales
                                                //        m_init.f34 by camera count and detail

    cWorldSnowManager(sInitSnow *pInit);        // 0x0046e920
    virtual void InitialiseObject();            // slot 4   0x0046e9b0 (PS2 0x26cc20)
    virtual int  ReInitialisable() { return 0; } // slot 5
    virtual int  UpdateObject(float dt);        // slot 6   folded with cWorldRainManager's at 0x0046d6f0 (PS2 0x26ce40)
    virtual void ShutDownObject();              // slot 7   0x0046eb00 (PS2 0x26cf20)
    virtual void Render();                      // slot 12  0x0046ead0 (PS2 0x26ceb0)
};
typedef char sInitSnow_size[(sizeof(sInitSnow) == 0x3c) ? 1 : -1];
typedef char cWorldSnowManager_size[(sizeof(cWorldSnowManager) == 0xa8) ? 1 : -1];

// cRegisterWorldSnow — the snow factory-registry stub.
struct cRegisterWorldSnow {
    virtual cWorldSnowManager *MakeGameObj(int type, void *pInit);   // 0x0046eb70
};

// Registration pointer(s) the engine/game link pass calls GetVersionNum (vtable slot 2) through.
// NAMES ATTESTED: LR2.MAP .sdata pRegisterX; PC slot value read from the image = &gRegisterX.
struct cClassRegistration;
extern cClassRegistration *pRegisterWorldSnow;   // 0x0054714c  (Snow.cpp)

// Compiler-emitted vtable(s): address claims only (reloc_target_check).
extern int cRegisterWorldSnow_vt;      // 0x00532b44 -- slots NOT read

#endif // SNOW_H
