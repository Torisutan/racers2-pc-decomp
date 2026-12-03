// Secondary Effects Manager.cpp — cSecondaryEffectsManager clean virtuals (PC reconstruction).
// PS2 oracle: Secondary Effects Manager.cpp. See include/SecondaryEffectsManager.h. Backend: base.

#include "SecondaryEffectsManager.h"

// cSecondaryEffectsManager::InitialiseObject()  (OG 0x00478f90, 0x50 bytes)
void cSecondaryEffectsManager::InitialiseObject()
{
    ((cObject *)this)->InitialiseObject();   // cObject::InitialiseObject 0x004a2f10
    sEffect* e = (sEffect*)::operator new(0x18);
    if (e != 0) {
        e->a = 0;
        e->b = 0;
        e->scale = 1.0f;
        *(sEffect**)((char*)this + 0x58) = e;
        e->Init();
        return;
    }
    *(sEffect**)((char*)this + 0x58) = e;   // e == 0 on the alloc-fail path
    e->Init();
}

// cSecondaryEffectsManager::ShutDownObject()  (OG 0x00478fe0, 0x50 bytes)
void cSecondaryEffectsManager::ShutDownObject()
{
    ((sEffect*)*(void**)((char*)this + 0x58))->ShutDown();
    if (*(void**)((char*)this + 0x58) != 0)
        ::operator delete(*(void**)((char*)this + 0x58));
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cSecondaryEffectsManager::~cSecondaryEffectsManager()  (OG 0x00478f80, 0x0b bytes) — restore the vtable
// (0x00533024) @+0 then tail-call (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps the body
// out-of-line so the ??_G thunk emits a real masked-reloc CALL.
extern int cSecondaryEffectsManager_vt;   // 0x00533024
#pragma auto_inline(off)
void cSecondaryEffectsManager::RealDtor()
{
    *(int **)this = &cSecondaryEffectsManager_vt;
    ((cObject *)this)->RealDtor();   // cObject::~ 0x004a2ed0 (real base destructor)
}
#pragma auto_inline(on)

// cSecondaryEffectsManager::~cSecondaryEffectsManager() [scalar deleting destructor]  (OG 0x00478f60,
// 0x1e bytes) — MSVC ??_G thunk (vtable slot 0): run ~cSecondaryEffectsManager() (RealDtor 0x00478f80),
// then operator delete(this) iff the deleting flag (hidden arg bit0) is set.
void* cSecondaryEffectsManager::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1) ::operator delete(this);
    return this;
}


// ⛔⛔ 0x00478d00 MOVED TO src/screenfades/ScreenFades.cpp AT t1243, AND RENAMED.
// It was defined here as `sEffect::ShutDown()`. **`sEffect` DOES NOT EXIST IN LR2.MAP** -- the
// only hits are substrings of IsEffectAvailable -- while `ReturnOverlay__18cEffectScreenFadesFv`
// IS attested (PS2 0x00344A20, 0x38, Screen Fades.cpp). The body calls cOverlay::Free and nulls
// the pointer: it RETURNS THE OVERLAY.
//
// ⭐ THE OLD COMMENT WAS RIGHT ABOUT THE STRUCTURE AND WRONG ABOUT THE NAME: 0x00478be0 IS
// a `jmp` thunk into 0x00478d00 (`e9 1b 01 00 00`), and the name was taken from the THUNK end.
// THE TWO CALLERS SPLIT ALONG THE TWO NAMES: this file's ShutDownObject (0x00478fe0) calls the
// THUNK 0x00478be0, while cEffectScreenFades::ScreenFade (0x00478dd0) calls the BODY directly.
// So the call below is Shutdown's, and it stays -- only the DEFINITION left.
//
// AND `sEffect` IS cEffectScreenFades: this manager allocates 0x18 bytes at +0x58, which is
// exactly cEffectScreenFades's size, and calls 0x00478d20 on it -- the ledger's
// cEffectScreenFades::Update(float). The view below is kept TU-local and declaration-only.

// cSecondaryEffectsManager::UpdateObject(float dt)  (OG 0x00479010, 0x15 bytes) -- forward the frame time
// to the owned sEffect at +0x58 and report success. The whole body is
// `mov eax,[esp+4]; mov ecx,[ecx+0x58]; push eax; call 0x00478d20; mov eax,1; ret 4`, so the effect
// pointer is loaded straight into ecx as the callee's `this` with no null check -- the same +0x58 field
// InitialiseObject fills and ShutDownObject tears down.
int cSecondaryEffectsManager::UpdateObject(float dt)
{
    ((sEffect *)*(void **)((char *)this + 0x58))->Update_478d20(dt);
    return 1;
}
