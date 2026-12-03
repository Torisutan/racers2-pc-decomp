// Skybox.cpp — cSkyBox (sky game object). PS2 twin Skybox.cpp / cSkyBox. Backend base.

#include "Skybox.h"
#include "Object.h"   // cObject::DeleteRenderObject 0x004aa530
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190, DONE)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cSkyBox::SetPosition(const Vector &)  (OG 0x004e9390, 0x10 bytes; PS2 `SetPosition__7cSkyBoxFRC6Vector`
// 0x302de0, 8B) -- move the sky by forwarding straight to the owned render object @+0x48. A pure one-line
// forwarder: no guard, no store of its own.
//
// EXTENT: 11 bytes of 0x90 leading filler (ShutDownObject ends 0x004e9385, entry is 0x004e9390); ends
// `c2 04 00` at +0xd, so the CODE EXTENT is 0x10.
// **THE HOLE HOLDS A SECOND THING: a 5-byte `e9 0b 00 00 00` jmp thunk at 0x004e93a0** targeting
// 0x004e93b0 (cRegisterSkyBox::cRegisterSkyBox, already rowed). That is NOT part of this function and is
// deliberately left unrowed -- see the 39u multi-function-hole hazard.
//
// ANCHOR: PS2 Skybox.cpp runs ShutDownObject 0x302da0 -> SetPosition 0x302de0 -> ReInitialisable 0x302df0,
// and the PC runs 0x004e9360 -> 0x004e9390; the signature agrees (one pointer argument, `ret 4`), and the
// callee is the already-declared cRenderObject::SetPosition 0x004a9d90 on the +0x48 render object that this
// TU's ShutDownObject already uses. Checked per the 39x rule: no existing row claims cSkyBox::SetPosition.
void cSkyBox::SetPosition(const Vector &pos)
{
    ((cRenderObject *)((void *)((cObject *)this)->m_renderObject))->SetPosition(pos);
}

// cSkyBox::ShutDownObject()  (OG 0x004e9360, 0x25 bytes; PS2 0x00302da0, vtable slot 7) — unload the sky texture
// (@+0x58), run the cObject base teardown, then shut down the owned render object (@+0x48).
void cSkyBox::ShutDownObject()
{
    gpRenderer->UnloadTexture(*(int *)((char *)this + 0x58), 1);
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    ((cRenderObject *)((void *)((cObject *)this)->m_renderObject))->ShutDown();
}

// cSkyBox::~cSkyBox() [scalar deleting destructor]  (OG 0x004e8f60, 0x1e bytes; PS2 0x003027f0 merged) — MSVC ??_G
// thunk (vtable slot 0): run ~cSkyBox() (RealDtor 0x004e8f80), then operator delete(this) iff the deleting flag
// (hidden arg bit0) is set.
void *cSkyBox::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1) operator delete(this);
    return this;
}

// cSkyBox::~cSkyBox()  (OG 0x004e8f80, PS2 0x003027f0) — restore the vtable (0x00536dd8), and unless the editor
// has everything asleep, issue the render vcall (gpRenderer slot 41); then delete the render object and chain the
// cObject base dtor.
void cSkyBox::RealDtor()
{
    *(int **)this = &cSkyBox_vt;
    if (((cSkyEditorQuery *)&((cObject *)this)->m_objControl)->GetEditorSleepAll() == 0)
        ((cSkyRendererV *)gpRenderer)->RenderSlot41(0);
    ((cObject *)this)->DeleteRenderObject();   // 0x004aa530 attested
    ((cSkyObjBase *)this)->Dtor();
}

// cRegisterSkyBox::cRegisterSkyBox()  (OG 0x004e93b0, 0x1a bytes; `ret` at 0x004e93c9, then SIX `90`
// before cRegisterSkyBox::MakeGameObj at 0x004e93d0). ORACLE: LR2.MAP 8114/8117 list gRegisterSkyBox and
// pRegisterSkyBox in `Skybox.cpp`, this TU.
//
// The ninth instance of the 0x1a registration idiom (cRegisterMiniFig 0x0043c590, cRegisterFlare
// 0x0043c5e0, cRegisterFlareCircle 0x0043c730, cRegisterSkeleton 0x004c2d70, cRegisterSpinner
// 0x004d7840, cRegisterSea 0x004ff860, cRegisterLightning 0x004fdcc0, cRegisterWaterFall 0x004cfe10,
// cRegisterSteamPoint 0x004d0af0): run the cClassRegistration base ctor with the registry name, then
// overwrite the base vtable with this class's own.
//
// **cRegisterSkyBox WAS NEVER DECLARED ANYWHERE -- include/Skybox.h only MENTIONS it in a prose comment
// (line 10). A comment is not a declaration, so unlike 36u-36z no header edit is forced and the struct
// is declared HERE, .cpp-locally (the cFlare.cpp case). PROMOTE it to the header only if a second TU
// ever needs it.**
//
// The pushed literal is at 0x0054aff8 and READS "cSkyBox".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj immediately after opens `6a 5c` -- `push 0x5c`,
// the cSkyBox object size this header already records. **NOTE THE SHORT FORM: 0x5c fits in a byte so
// MSVC emits `6a imm8`, not the `68 imm32` every previous factory in this vein used (0x90, 0x150,
// 0x260, 0x4dc, 0x20c0 all needed 4 bytes).**
//
// **MakeGameObj 0x004e93d0 IS UNROWED AND UNWRITTEN** -- the first registry in this vein whose factory
// was not already DONE.
extern int cRegisterSkyBox_vt;       // 0x00536e2c -- slots NOT read

struct cRegisterSkyBox : cClassRegistration {
    cRegisterSkyBox();                                // 0x004e93b0  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x004e93d0  new(0x5c) -- NOT YET WRITTEN
};

inline cRegisterSkyBox::cRegisterSkyBox()
    : cClassRegistration((char *)"cSkyBox")
{
}

cRegisterSkyBox gRegisterSkyBox;     // 0x006844e0

// cRegisterSkyBox::MakeGameObj(int, void*)  (OG 0x004e93d0, 0x22 bytes; terminator at 0x004e93f2, then
// padding). ORACLE: LR2.MAP 8120/17916 name it in `Skybox.cpp`; PS2 0x00302e00 size 0x104.
//
// **SIZE 0x22, NOT THE 0x25 THE OTHER FIVE FACTORIES HAD -- AND THE DIFFERENCE IS EXACTLY THE THREE
// BYTES SAVED BY `6a 5c` (push imm8) OVER `68 <imm32>`. Same source shape, shorter encoding, because
// 0x5c fits in a byte (37a).** The two exit tails are separate: `ret 8` at 0x004e93ea for the success
// path and `xor eax,eax` / `ret 8` at 0x004e93ed for the null path -- MSVC duplicates the epilogue
// rather than branching to a shared one.
//
// `ret 8` confirms the two stack arguments independently of the oracle mangling. `add esp,4` after the
// allocator call confirms operator new is __cdecl (it is 0x004a4190, already DONE).
void *cRegisterSkyBox::MakeGameObj(int version, void *initData)
{
    cSkyBox *obj = (cSkyBox *)::operator new(0x5c);
    if (obj != 0)
        return new (obj) cSkyBox(*(sInitSkyBox *)initData);
    return 0;
}
