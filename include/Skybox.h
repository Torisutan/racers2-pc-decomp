#ifndef LR2_SKYBOX_H
#define LR2_SKYBOX_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "RenderObject.h"   // cRenderObject spine (ShutDown 0x004a9b40 / Initialise 0x004a9880)

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Skybox.cpp — cSkyBox (sky game object, cObject-derived; created by cRegisterSkyBox, object size 0x5c;
// texture handle @+0x58, owned render object @+0x48). PS2 twin Skybox.cpp. Backend base.

// ShutDownObject callees (declared-only, reloc-masked).
extern cRenderer *gpRenderer;                                 // 0x00549dfc gpRenderer

void operator delete(void *p);   // 0x004a41b0

// cSkyBox::~cSkyBox() (RealDtor) callees: the editor-sleep query on the cObject editor field (@this+8), a render
// vcall on gpRenderer (slot 41 / +0xa4), the cObject render-object delete, and the cObject base dtor.
extern int cSkyBox_vt;   // 0x00536dd8 (cSkyBox vtable)
struct cSkyEditorQuery { int GetEditorSleepAll(); };   // 0x004a3140 (thiscall on this+8)
struct cSkyRendererV {   // gpRenderer vtable view; only slot 41 (+0xa4) is pinned
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}  virtual void v4() {}
    virtual void v5() {}  virtual void v6() {}  virtual void v7() {}  virtual void v8() {}  virtual void v9() {}
    virtual void v10() {} virtual void v11() {} virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void v15() {} virtual void v16() {} virtual void v17() {} virtual void v18() {} virtual void v19() {}
    virtual void v20() {} virtual void v21() {} virtual void v22() {} virtual void v23() {} virtual void v24() {}
    virtual void v25() {} virtual void v26() {} virtual void v27() {} virtual void v28() {} virtual void v29() {}
    virtual void v30() {} virtual void v31() {} virtual void v32() {} virtual void v33() {} virtual void v34() {}
    virtual void v35() {} virtual void v36() {} virtual void v37() {} virtual void v38() {} virtual void v39() {}
    virtual void v40() {} virtual void RenderSlot41(int a);   // slot 41 (+0xa4)
};
// The global is gpRenderer, already declared above in this header. `gSkyRendererV` was a second
// symbol on 0x00549dfc; the VIEW TYPE stays, reached by cast (alias collapse 2026-07-30).
struct cSkyObjBase { void DeleteRenderObject();   // 0x004aa530
                     void Dtor(); };               // 0x004a2ed0 cObject::~cObject

struct sInitSkyBox;

struct cSkyBox : cObject {
    cSkyBox(sInitSkyBox &init);  // 0x004e8ea0 [declared-only; masked reloc] called by cRegisterSkyBox::MakeGameObj
    void ShutDownObject();       // 0x004e9360 (slot 7) unload the sky texture + base + shut down the render object
    // Added 39z. Forwards straight to cRenderObject::SetPosition on the owned render object @+0x48.
    void SetPosition(const Vector &pos);  // 0x004e9390 (PS2 cSkyBox::SetPosition(const Vector&) 0x302de0)
    void  RealDtor();                    // 0x004e8f80 ~cSkyBox (vtable 0x536dd8 + editor-gated render call + base)
    void *ScalarDeletingDtor(char flags); // 0x004e8f60 ??_G scalar deleting dtor (vtable slot 0)

    int   m_texture;   // +0x58  sky texture handle (ShutDownObject unloads it); object size 0x5c (03.12.2026)
};
typedef char _chk_cSkyBox_size[(sizeof(cSkyBox) == 0x5c) ? 1 : -1];

#endif // LR2_SKYBOX_H
