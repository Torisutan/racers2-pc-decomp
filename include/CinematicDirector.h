#ifndef LR2_CINEMATICDIRECTOR_H
#define LR2_CINEMATICDIRECTOR_H

// cCinematicDirector — the in-race cinematic-camera director (Meyers singleton). PS2 oracle:
// CinematicDirector.cpp (Instance/Delete/~/SetViewportState/...). SPINE HEADER: was defined identically
// 2x (RaceControl.h, ScriptedEventList.cpp). Unified here.
// The director owns a sub-object @this+0x58 (the 0xc20 block): a stride-0x100 array of viewport records
// (each: +0x04 state, +0x90 replay-speed) plus the shot pool. PC cluster ~0x0045b920-0x0045c6b0;
// ctor 0x0045b920, instance @0x0056f988, vtable 0x0053241c. Home TU: src/cinematicdirector/CinematicDirector.cpp.
#include "Object.h"   // cObject spine — the real base teardown (cObject::ShutDownObject 0x004a2fe0)

struct cCinematicCamera;

struct cCinematicDirectorImp;   // the 0xc20 block @+0x58 (include/CinematicDirectorImp.h)

// A real cObject subclass (03.12.2026; size 0x5c from Instance's operator new(0x5c)). Its out-of-line dtor
// makes the compiler emit the vtable restore (was a hand-written vptr store). Vtable slot vcalls
// (Instance/Delete) still go through cDirVtblView: cObject names its slots objSlotN.
struct cCinematicDirector : cObject {
    cCinematicDirectorImp *m_imp;                   // +0x58
    cCinematicDirector();                           // 0x0045b920 [declared-only; sets vtable + builds sub-obj]
    ~cCinematicDirector();                          // 0x0045b9d0 (vtable 0x0053241c)
    void *ScalarDeletingDtor(char flags);          // 0x0045b9b0 ??_G (vtable slot 0)
    static cCinematicDirector *Instance();          // 0x0045ba20 (Meyers singleton)
    static void Delete();                           // 0x0045ba70 (static teardown of the singleton)
    void SetViewportShot(int shot, void *shotData);  // 0x0045bcc0 (thiscall; shotData = sCinematicShot&)
    void SetViewportState(int stateId, int mode);   // 0x0045bc10 (thiscall)
    int  GetViewportState(int viewport) const;      // 0x0045c210 (PS2 GetViewportState__18cCinematicDirectorCFi)
    void SetViewportReplaySpeed(int viewport, float speed);   // 0x0045bca0
    void RegisterCamera(cCinematicCamera *cam);               // 0x0045bb60
    void ShutDownObject();                          // 0x0045bb20 (slot 7) base + shut down/delete the owned sub-object
    void InitialiseObject();                        // 0x0045baa0 (slot 4) first-time: make shot-pool + base + fill record ptrs
    // 0x0045bcf0 (slot 6; PS2 UpdateObject__18cCinematicDirectorFf 0x279480) -- tick every viewport record
    // in the sub-object's stride-0x100 array (count @sub+0x404); returns 1 if any record was live.
    int  UpdateObject(float dt);
};

// Placeholder-virtual VIEW of the director's cObject-derived vtable (vptr @ +0) for the slot vcalls:
// slot 0 = ??_G scalar-deleting dtor, slot 4 = InitialiseObject, slot 7 = ShutDownObject.
struct cDirVtblView {
    virtual void *Dtor(int flags);   // slot 0
    virtual void v1() {}  virtual void v2() {}  virtual void v3() {}
    virtual void InitialiseObject(); // slot 4
    virtual void v5() {}  virtual void v6() {}
    virtual void ShutDownObject();   // slot 7
};

extern cCinematicDirector *g_cinematicDirector;     // 0x0056f988 (the singleton)
typedef char _chk_cCinDir_imp[((unsigned)&((cCinematicDirector *)0)->m_imp == 0x58) ? 1 : -1];
typedef char _chk_cCinDir_size[(sizeof(cCinematicDirector) == 0x5c) ? 1 : -1];

#endif // LR2_CINEMATICDIRECTOR_H
