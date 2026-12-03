#ifndef LR2_LOADWORLD_H
#define LR2_LOADWORLD_H

// Load World.cpp — cLayerManager (world layer manager, a cObject-derived game object). PS2 oracle:
// Load World.cpp / cLayerManager (LR2.MAP). Opened 2026-07-15 (GetObjectSize leaf-harvest).
struct sInitLayerManager;
struct String24;   // 24-byte fixed name (full definition below)
struct sFileName;  // 128-byte source-file name buffer (FileName.h); the cLegoWorld ctor copies it in

// cLayerMask — collision-layer bitset (0x20 bytes). Real IsLayerOn/FlipLayer live in ObjectControl.cpp;
// declared-only here so calls emit relocs. IsLayerOn tests bit n; layer bits of a descriptor = field>>5.
#include "LayerMask.h"   // cLayerMask spine (0x20-byte collision-layer bitset; IsLayerOn/FlipLayer)

struct cLayerManager {
    cLayerManager(sInitLayerManager &init);   // 0x004e6540 [declared-only ctor; masked reloc]
    int GetObjectSize();   // 0x004e6600
    int  GetLayerMask(const String24 &name, cLayerMask &out);   // 0x004e6610 (returns 1 if found)
};

// cClassRegister — global object registry (singleton this = 0x0067a1cc). ObjectFactory spawns a game
// object from a world descriptor. Declared-only.
struct cClassRegister {
    // PARAMETER TYPES ARE THE ORACLE'S, not ours: LR2.MAP demangles
    // ObjectFactory__14cClassRegisterFRC8String24iPvi = (const String24&, int, void*, int), PS2
    // 0x00230ec0. The first parameter was written `void *name` until 2026-09-03 -- and a wrong
    // parameter type is a DIFFERENT MANGLED SYMBOL. Passing a reference emits the same address push
    // as the old pointer, so no caller's codegen moves. Return type stays unattested (the map
    // demangles parameters only) and is evidenced by the body: the vcall's result, or 0.
    void *ObjectFactory(const String24 &name, int type, void *data, int flag);   // 0x004bd1b0
    // 0x004bd150 -- ADDITIVE, non-virtual, layout-inert. NAME AND SIGNATURE ORACLE-ATTESTED:
    // GetClassRegistration__14cClassRegisterFRC8String24 (ClassRegister.cpp). Like `Register` below it
    // carries no address of its own because it sits in the map's ADDRESS-LESS symbol list; the PC
    // address is pinned by ObjectFactory's own first call. Returns the registration or null.
    struct cClassRegistration *GetClassRegistration(const String24 &name);   // 0x004bd150 [declared-only]
    // 0x004bd0d0 -- sorted-insert a cClassRegistration into the table at 0x0067a1d0, keeping the count
    // at 0x0067a314. Every cRegisterX ctor reaches it through cClassRegistration's base ctor.
    //
    // NAME IS THE ORACLE'S, AND IT WAS VERY NEARLY INVENTED. This was first written as an address-name,
    // `Fn4bd0d0`, on the reasoning that LR2.MAP gives cClassRegister only ObjectFactory and so the PS2
    // build must have inlined the insert. **That reasoning was wrong, and a bank-script assertion caught
    // it**: asserting the method set of cClassRegister returned `Register`, `GetClassRegistration` and
    // `ObjectFactory`, not `ObjectFactory` alone. `Register__14cClassRegisterFP18cClassRegistration`
    // takes exactly this function's parameter type. It carries no address because it lives in the map's
    // ADDRESS-LESS symbol list -- the second entry class, which names PC functions the PS2 inlined -- so
    // grepping the addressed table alone finds nothing and looks like proof of absence.
    void Register(struct cClassRegistration *reg);
};
extern cClassRegister g_classRegister;   // 0x0067a1cc

// cRegisterLayerManager — object-registry factory for cLayerManager (PS2 cRegisterLayerManager, Layers.cpp).
struct cRegisterLayerManager {
    void *MakeGameObj(int version, void *initData);   // 0x004e6510  new(0x288) + cLayerManager ctor
};

// --- cLegoWorld (Load World.cpp / cLegoWorld : cWorld : cObject, LR2.MAP). The main game-world object.
// Anchored 2026-07-16 via cObject ctor (FUN_004a2e20, eObjType 0x100) + the +0x32f4 String24 layer-mask
// array; PC cluster ~0x49axxx-0x49bxxx. cLegoWorld is a huge object (>0x3460 bytes); methods use
// (char*)this+off casts rather than a full field layout.
#include "String24.h"   // 24-byte fixed name buffer (spine value type; see LoadLayerMask rep-movsd)

// A layer-mask stack entry (stride 0x24): the layer name + bookkeeping. count@+0x1c = #objects the
// layer added to the world object array (used by RemoveLayerMask to unwind).
struct sLayerInfo { String24 name; int f18; int count; int f20; };   // 0x24

// Placeholder-virtual view of cObject to reach vtable slot 0 (the ??_G scalar-deleting dtor) for the
// teardown vcall, without laying out the interface (VC6 rejects a __thiscall fn-ptr typedef).
struct cObjectPV { virtual void ScalarDtor(int flag); };   // slot 0 @ vtable+0

// Placeholder-virtual view of cLayerManager for the ShutDownObject teardown vcalls: slot 7 = its
// ShutDownObject, slot 0 = the scalar-deleting dtor (the `delete m_layerManager` idiom).
struct cLayerManagerV {
    virtual void ScalarDtor(int flag);   // slot 0
    virtual void v1() {} virtual void v2() {} virtual void v3() {}
    // slot 4 = InitialiseObject (cLegoWorld::InitialiseGameObjects vcalls it per object).
    virtual void InitialiseObject() {}
    virtual void v5() {} virtual void v6() {}
    virtual void ShutDownObject();       // slot 7
};

// cObject engine grand-base: the non-virtual base teardown is reached through the cObject spine
// (Object.h) — the former local `cObjectBase` view + empty base class was per-TU link-wiring.
#include "Object.h"   // cObject spine (ShutDownObject 0x004a2fe0)
#include "LoadingScreens.h"   // cLoadingScreensManager -- InitialiseGameObjects reports progress through it

// The loading-screens singleton. TYPE is attested; the POINTER's address is NOT pinned here -- the call is a
// masked reloc so the matcher cannot confirm it, and the PS2 twin reads its `this` from a gp global
// (0x004326c4). NOTE ALSO that 0x00502a10, which LoadingScreens.h attributes to SetLoadingProgress, has ~40
// callers including a RENDERER one (FUN_004e8720) that passes shorts, not a progress fraction -- so that
// address is very likely an ICF FOLD of two identical bodies. The attribution is right for THIS call site.
extern cLoadingScreensManager *g_loadingScreens;   // [address TODO]

struct cLegoWorld {
    cLegoWorld(sFileName &name);                        // 0x0049ae10  world ctor (base + name copy + layer arrays)
    void LoadLayerMask(const String24 &name, int on);   // 0x0049b190  push a layer, spawn its objects
    void InitialiseGameObjects(float from, float to);   // 0x0049b340 (PS2 InitialiseGameObjects__10cLegoWorldFff)
                                                        // -- runs object init while reporting progress from..to
    void RemoveLayerMask(const String24 &name);   // 0x0049b2e0  pop top layer, delete its objects
    void ShutDownObject();                         // 0x0049b120  teardown (vtable slot 7)
    void ShutdownGameObjects();                    // 0x0049b4d0  per-layer: shut down each object on the layer
};

#endif
