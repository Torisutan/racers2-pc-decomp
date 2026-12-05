#ifndef LR2_APPLICATION_H
#define LR2_APPLICATION_H

// cApplication — the top-level application singleton (reached via GetApp() = FUN_0049a760). PS2 oracle:
// cApplication methods are spread across many .objs (Memory.cpp / Init Engine.cpp / Object Control.cpp /
// Timing.cpp / ...) — a god-object. The PC field-layout OWNER model lives in src/app/Application.cpp
// (explicit m_vtable + m_width/m_height/... fields) and is DEFERRED like the cObject owner.
//
// SPINE HEADER (consumer vtable view). cApplication had 3 definitions: the owner field-model
// (Application.cpp) and two polymorphic vtable-VIEW copies (engine/InitEngine.cpp, object/AppMainLoop.cpp)
// that each vcall a few slots. Unified here as ONE placeholder-virtual view whose only PINNED slots are
// the ones consumers actually call — slot INDEX is what matters, the rest are masked padding. All slot
// indices + names are LR2.MAP-attested.
struct cApplication {
    virtual void v00() {} virtual void v01() {} virtual void v02() {} virtual void v03() {} virtual void v04() {}
    virtual int  IsEditor();                    // slot 5  (byte 0x14)  [AppMainLoop]
    virtual void v06() {}
    virtual int  DoNotProcessAppMainLoop();     // slot 7  (byte 0x1c)  [AppMainLoop]
    virtual void v08() {} virtual void v09() {}
    virtual void EndAppMainLoop();              // slot 10 (byte 0x28)  [AppMainLoop]
    virtual void v11() {} virtual void v12() {} virtual void v13() {} virtual void v14() {} virtual void v15() {}
    virtual void v16() {} virtual void v17() {} virtual void v18() {} virtual void v19() {} virtual void v20() {}
    virtual void v21() {} virtual void v22() {} virtual void v23() {} virtual void v24() {}
    virtual int  GetMaxcObjects();              // slot 25 (byte 0x64)  [Object Control]
    virtual int  AllowListRealloc();            // slot 26 (byte 0x68)  [Object Control]
    virtual void v27() {} virtual void v28() {}
    virtual unsigned int GetInputPhysicsTicks();  // slot 29 (byte 0x74)  [InitEngine]
    virtual void v30() {} virtual void v31() {} virtual void v32() {} virtual void v33() {} virtual void v34() {}
    // PC Models Read calls slot 35; PAL 0x20ad80 / LR2.MAP names the empty base method.
    virtual void RegenerateCollisionData(const char *, struct cModel *) {}
    // The singleton getter, as the STATIC MEMBER it really is (body: LoadWorld.cpp).
    static cApplication *GetApp();   // FUN_0049a760
};


#endif // LR2_APPLICATION_H
