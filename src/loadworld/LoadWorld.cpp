// Load World.cpp — the full PS2 "Load World.cpp" translation unit (LR2.MAP). One .obj on BOTH platforms:
// the PS2 map interleaves all four classes in one contiguous .text block (0x26a0d0-0x26b210), and the PC
// exe mirrors it (0x49a610-0x49b8c0 contiguous). This file owns:
//   * cLayerManager / cRegisterLayerManager + cLegoWorld  (world + layer-mask objects)      -- below
//   * cApplication / cLegoRacer2Application                (the engine application singleton) -- second half
// Unified 2026-07-19 from the former src/app/Application.cpp (a prior-session split of the same TU; the
// cApplication local definition is the registered spine deferred_owner). Backend base. See include/LoadWorld.h.

#include "LoadWorld.h"
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys()->FreeMemory (teardown)
#include "Object.h"         // eObjType (spine) + cObject base ctor (0x4a2e20) for the cLegoWorld ctor
#include "FileName.h"       // sFileName value type (128B name buffer) — the ctor's source-name copy

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new
void operator delete(void *p);

// The path separator is ONE pooled 2-byte entry at 0x0053f9d0 in the image (nine measured
// references; see src/file/FileSupportGeneric.cpp). Homed in src/data/StringConstants.cpp so
// the text is defined once instead of minting a TU-private copy here.
extern char g_backslash53f9d0[];   // 0x0053f9d0                                 // 0x004a41b0 (engine op-delete)

// cWorld / cLegoWorld vtables (masked-reloc externs). cLegoWorld : cWorld : cObject — the ctor installs
// the cWorld vtable mid-way, then the final cLegoWorld vtable.
extern void *cWorld_vtable;      // 0x00534b18  (cWorld intermediate)
extern void *cLegoWorld_vtable;  // 0x00534ac8  (cLegoWorld final)

// Construct-view of the cObject grand-base ctor (FUN_004a2e20, PS2 cObject::cObject 0x215d50; the
// eObjType is passed BY VALUE). cWorld is a thin intermediate (vtable only, no ctor body), so the ctor
// chains straight to cObject. The view avoids laying out cObject's fields under the offset model.
struct cObjectCtorView { void Construct(eObjType type, sInitCObject *init, cAtomPhysics *phys); };  // 0x004a2e20

// Direct-call view of String24's default ctor (FUN_004a2170) — the OG's layer-name loop calls it
// UNCONDITIONALLY; `new (p) String24()` would add a placement-new null-guard the OG lacks.
struct String24CtorView { void Construct(); };   // 0x004a2170 = String24::String24()

// cLayerManager::GetObjectSize()  (OG 0x004e6600, 6B) — sizeof cLayerManager (vtable slot). PS2 twin
// cLayerManager::GetObjectSize @0x26b200. `mov eax,imm; ret` is opt/backend-invariant.
int cLayerManager::GetObjectSize() { return 0x288; }

// cRegisterLayerManager::MakeGameObj(int, void*)  (OG 0x004e6510, 0x25 bytes) — allocate a cLayerManager (0x288
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x288.
void *cRegisterLayerManager::MakeGameObj(int version, void *initData)
{
    cLayerManager *obj = (cLayerManager *)::operator new(0x288);
    if (obj != 0)
        return new (obj) cLayerManager(*(sInitLayerManager *)initData);
    return 0;
}

extern "C" void *memset(void *, int, unsigned int);
#pragma intrinsic(memset)

// int/pointer field access on the huge cLegoWorld object via byte offset (Menu.cpp offset-macro style).
#define WI(o) (*(int *)((char *)this + (o)))

// cLegoWorld::LoadLayerMask(const String24&, int)  (OG 0x0049b190, 0x147 bytes) — push a new layer onto the
// mask stack: record the layer name + the current objCount (f18) + the requested on/off (f20) into the top
// stack entry, resolve the named layer mask (cLayerManager::GetLayerMask), force bit 0xfd to the requested
// state, then walk the world's object descriptors (+0xe0, count +0xdc): for each whose layer bit (desc+0x24
// >>5) is enabled in the mask, spawn it via the class registry and append to objArr (+0x32e8/objCount +0x32e4)
// unless the factory returned the sentinel 1. Finally store how many objects this layer added (count = objCount
// - f18) and bump the stack depth. Correlated to PS2 LoadLayerMask__10cLegoWorld @0x26a9f0 (identical body).
// REIMPLEMENTED reg-alloc FLOOR: 84.0% skeleton / 100% control-flow, 94/94 insns, INVARIANT across all 5
// backends (base/sp5/pack/pack5/rtm). Behaviorally exact. Residual = whole-function register coloring
// (objArr<->objCount ecx/edx swap in the append/compare) + instruction-selection in the ObjectFactory arg
// eval (OG `lea ecx,[desc+4]; mov eax,[desc+0x20]` vs MSVC `mov ecx,[desc+0x20]; add eax,4`) — no source
// shape steers it. Same floor class as the twin cObject::GetcObject (ObjectControl.cpp, documented 88.9%).
void cLegoWorld::LoadLayerMask(const String24 &name, int on)
{
    ((sLayerInfo *)((char *)this + 0x32f4))[WI(0x32f0)].name = name;
    ((sLayerInfo *)((char *)this + 0x32f4))[WI(0x32f0)].f18 = WI(0x32e4);
    ((sLayerInfo *)((char *)this + 0x32f4))[WI(0x32f0)].f20 = on;

    cLayerMask mask;
    memset(&mask, 0, sizeof(mask));
    ((cLayerManager *)WI(0x32e0))->GetLayerMask(name, mask);
    if (mask.IsLayerOn(0xfd) != on)
        mask.FlipLayer(0xfd);

    char **walker = (char **)((char *)this + 0xe0);
    for (int i = 0; i < WI(0xdc); i++) {
        char *field24 = *walker + 0x24;
        unsigned char bit = (unsigned char)(*(unsigned int *)field24 >> 5);
        if (mask.IsLayerOn(bit)) {
            char *desc = *walker;
            // The descriptor's name field at +4 IS a String24 -- ObjectFactory's first parameter is the
            // oracle's `const String24&`, so the cast makes the existing pointer arithmetic explicit.
            // Same address push, so codegen is unchanged.
            void *o = g_classRegister.ObjectFactory(*(const String24 *)(desc + 4),
                                                    *(int *)(desc + 0x20), field24, 1);
            ((void **)WI(0x32e8))[WI(0x32e4)] = o;
            if (((void **)WI(0x32e8))[WI(0x32e4)] != (void *)1)
                WI(0x32e4)++;
        }
        walker++;
    }

    ((sLayerInfo *)((char *)this + 0x32f4))[WI(0x32f0)].count =
        WI(0x32e4) - ((sLayerInfo *)((char *)this + 0x32f4))[WI(0x32f0)].f18;
    WI(0x32f0)++;
}

// cLegoWorld::RemoveLayerMask(const String24&)  (OG 0x0049b2e0, 0x60 bytes) — pop the top layer-mask
// off the stack (--layerCount@+0x32f0) and tear down the objects that layer added to the world's object
// array (objArr@+0x32e8, objCount@+0x32e4), unwinding `count` (layer[idx].count@+0x3310+idx*0x24) of
// them via each object's vtable slot 0 (scalar-deleting dtor). The String24& arg is unused (PS2 body
// ignores it) but keeps the __thiscall RET 4. Correlated to PS2 RemoveLayerMask__10cLegoWorld @0x26abd0.
void cLegoWorld::RemoveLayerMask(const String24 &name)
{
    int idx = --WI(0x32f0);
    int n = ((sLayerInfo *)((char *)this + 0x32f4))[idx].count;
    for (int i = 0; i < n; i++) {
        int oi = --WI(0x32e4);
        cObjectPV *o = ((cObjectPV **)WI(0x32e8))[oi];
        if (o != 0)
            o->ScalarDtor(1);
        ((cObjectPV **)WI(0x32e8))[WI(0x32e4)] = 0;
    }
}

// cLegoWorld::ShutdownGameObjects()  (OG 0x0049b4d0, 0xc3 bytes) — walk the layer-mask stack from the top
// down; for each layer, resolve its mask (cLayerManager::GetLayerMask), force bit 0xfd to the layer's stored
// on/off (f20), then walk the world object array (@+0x32ec, count @+0x32e4) backward and, for every object
// whose own layer bit (obj+8 >> 5) is on in the mask, call the object's ShutDownObject (vtable slot 7).
// Correlated to PS2 ShutdownGameObjects__10cLegoWorld @0x26aeb0 (PC iterates the +0x32ec array / obj-layer @+8).
void cLegoWorld::ShutdownGameObjects()
{
    int count = WI(0x32f0);
    sLayerInfo *layer = (sLayerInfo *)((char *)this + 0x32d0 + count * 0x24);
    while (count > 0) {
        cLayerMask mask;
        memset(&mask, 0, sizeof(mask));
        ((cLayerManager *)WI(0x32e0))->GetLayerMask(layer->name, mask);
        if ((int)mask.IsLayerOn(0xfd) != layer->f20)
            mask.FlipLayer(0xfd);

        int oc = WI(0x32e4);
        cLayerManagerV **p = (cLayerManagerV **)WI(0x32ec) + oc - 1;
        while (oc > 0) {
            cLayerManagerV *obj = *p;
            if (mask.IsLayerOn((unsigned char)((unsigned int)*(int *)((char *)obj + 8) >> 5)))
                obj->ShutDownObject();          // vtable slot 7
            p--;
            oc--;
        }
        layer = (sLayerInfo *)((char *)layer - 0x24);
        count--;
    }
}

// cLegoWorld::ShutDownObject()  (OG 0x0049b120, 0x64 bytes; vtable slot 7) — world teardown. If a
// cLayerManager was created (+0x32e0): run its ShutDownObject (slot 7) then delete it (slot 0). Then free
// the object-name/handle buffer @+0xd8, run the cObject base teardown, and free the two layer-mask object
// arrays @+0x32ec and @+0x32e8. Correlated to PS2 ShutDownObject__10cLegoWorld @0x26a8f0 (identical body).
void cLegoWorld::ShutDownObject()
{
    cLayerManagerV *lm = (cLayerManagerV *)WI(0x32e0);
    if (lm != 0) {
        lm->ShutDownObject();               // slot 7
        lm = (cLayerManagerV *)WI(0x32e0);  // OG reloads +0x32e0 before the delete
        if (lm != 0)
            lm->ScalarDtor(1);              // slot 0 (delete m_layerManager)
    }
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(*(void **)((char *)this + 0xd8));
    ((cObject *)this)->ShutDownObject();
    ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(*(void **)((char *)this + 0x32ec));
    ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(*(void **)((char *)this + 0x32e8));
}

// cLegoWorld::cLegoWorld(sFileName&)  (OG 0x0049ae10, 0x6e bytes; PS2 __ct__10cLegoWorldFR9sFileName
// 0x26a340) — construct the world object: cObject base ctor with eObjType(1) (=> id 0x100), copy the
// 0x80-byte source-file name to +0x58, install the cWorld intermediate vtable, zero the layer bookkeeping
// (+0xdc/+0x32e0/+0x32e4/+0x32f0), default-construct the 10-entry layer-name String24 array (+0x32f4,
// stride 0x24 = sLayerInfo), then install the final cLegoWorld vtable. Correlated to PS2 (identical body).
// **BYTE-IDENTICAL 2026-08-14 (tick 21a) -- AND IT ALREADY WAS BEFORE THIS TICK TOUCHED ANYTHING.** The
// floor note here read: "REIMPLEMENTED reg-alloc FLOOR: 87.7% skeleton / 88.9% control-flow ... SOLE
// residual = the eObjType-by-value construction: the OG builds the eObjType temp IN-PLACE in the outgoing
// arg slot whereas VC6 gives it a named frame slot and copies it out -- a copy-elision the toolchain won't
// perform ... the register cascade drags reg-normalized to ~33%. Not source-controllable. No golden."
// **Every part of that is dead.** The declared-only eObjType copy ctor added in tick 20d makes MSVC build
// the temp in place, which is exactly the construction the note called impossible. Measured cold this tick:
// **37 vs 37 instructions, skeleton / reg-norm / control-flow all 100.0%, PASS.** The source was not
// changed; only the golden was blessed. A spine change nine ticks earlier had silently closed this and
// nobody re-measured.
cLegoWorld::cLegoWorld(sFileName &name)
{
    ((cObjectCtorView *)this)->Construct(eObjType(1), 0, 0);   // cObject base ctor; eObjType(1) => 0x100
    *(sFileName *)((char *)this + 0x58) = name;                // copy the source-file name (0x80 bytes)
    *(void **)this = &cWorld_vtable;                           // cWorld vtable (intermediate)
    WI(0xdc)   = 0;
    WI(0x32e0) = 0;
    WI(0x32e4) = 0;
    WI(0x32f0) = 0;
    char *p = (char *)this + 0x32f4;                           // the 10-entry layer-name array (stride 0x24)
    int i = 10;
    do {
        ((String24CtorView *)p)->Construct();
        p += 0x24;
    } while (--i != 0);
    *(void **)this = &cLegoWorld_vtable;                       // final cLegoWorld vtable
}

// ==================================================================================================
// ===== cApplication / cLegoRacer2Application  (same Load World.cpp TU; was src/app/Application.cpp) =
// ==================================================================================================
//
// Entry chain: WinMainCRTStartup (0x51a33b) -> WinMain (0x4c3040) -> cApplication::GetApp() drives the
// window + main frame loop.  GetApp() constructs a *cLegoRacer2Application* singleton at 0x578648
// (guard byte @0x578774) and returns it as a base cApplication*.
//
// TWO vtables, resolved 2026-07-10 by comparing the PS2 __vt slot BODIES (not just slot order):
//   * 0x00534994 = cLegoRacer2Application::__vt (the derived game app; PS2 __vt @0x39b8a0)
//   * 0x00534a2c = cApplication::__vt          (the engine base;       PS2 __vt @0x39ba00)
// The derived vtable inherits the base's 38-slot order and OVERRIDES: LoadConfigFile(0), SaveConfigFile(1),
// ~dtor(2), GetVersionNumber(3), GetAppName(11), DrawOverdrawMap(13), WindowProcessor(14),
// PerformPre/PostEngineInit(17/18),
// memGetHeapSize(19), memGetMaxMallocs(20), GetMaxcObjects(25), GetPhysicsFPS(28), GetInputPhysicsTicks(29),
// IsNTSCBuild(31), RenderingOptions(36), RenderInBackground(37), plus the PC-only GetMainIconHandle(15) and
// SetGraphicsSettings(33).  Everything else is
// inherited from cApplication (e.g. GetvizMaxIndices/Vertices, MessageIsNotASpecialCase, GetSecondsPerFrame).
//
// ALL 38 SLOTS ARE NOW ORACLE-ATTESTED (2026-08-12b) by joining the PS2 __vt (2-dword zero header + 38
// slots) to the PC tables slot-for-slot; the full map lives in docs/ai/phaseb-class-recon-loop.md.
// Consequences recorded there: slot 36 is RenderingOptions (which NAMES 0x0049a800's dialog), and the
// derived bodies for the pure-stub slots are ICF-folded onto SHARED hubs (0x004038d0 `ret`,
// 0x004038e0 `ret 8`, 0x00403910 `xor eax,eax; ret`, 0x00403920 / 0x00486a70 `mov eax,1; ret`) --
// those hubs are NOT this class's functions and must never be defined here as such.
//
// The vtable is modelled as a plain +0 field written explicitly (not a C++ virtual) because the OG ctor
// installs it AFTER the field stores -- MSVC's automatic vtable-first placement would mis-order it.  A
// user-declared (non-virtual) dtor on the derived class keeps it non-trivial so GetApp's function-static
// still emits the atexit(dtor) registration the OG has.  Backend base.

extern void *const g_cLegoRacer2ApplicationVtable;   // 0x00534994 (derived; base cApplication::__vt @0x534a2c)
extern void *const g_cApplicationVtable;             // 0x00534a2c (the engine base's own __vt)

// Display config triple (width/height/bpp) held at cApplication+0x04 (== m_width/m_height/m_bpp).
// The 3-arg ctor is INLINE (field init) -- SaveConfigFile's guarded function-local static inlines it
// into the guard block as three constant stores (matching the OG); the out-of-line copy the OG also
// emits (sAppGraphicsSettings::sAppGraphicsSettings(int,int,int)) is another caller's concern.
struct sAppGraphicsSettings {
    int width; int height; int bpp;
    sAppGraphicsSettings(int w, int h, int b) : width(w), height(h), bpp(b) {}
};

// Placeholder-virtual view of the app vtable for the methods that make a __thiscall vcall on the singleton
// / themselves (VC6 rejects __thiscall on a fn-ptr).  Slots match the confirmed __vt order:
// [1]=SaveConfigFile, [28]=GetPhysicsFPS.
struct cApplicationVtbl {
    virtual void v00() {}                     virtual void SaveConfigFile();  // [1]
    virtual void v02() {} virtual void v03() {} virtual void v04() {} virtual void v05() {}
    virtual void v06() {} virtual void v07() {} virtual void v08() {} virtual void v09() {}
    virtual void v10() {} virtual void v11() {} virtual void v12() {} virtual void v13() {}
    virtual void v14() {} virtual void v15() {} virtual void v16() {} virtual void v17() {}
    virtual void v18() {} virtual void v19() {} virtual void v20() {} virtual void v21() {}
    virtual void v22() {} virtual void v23() {} virtual void v24() {} virtual void v25() {}
    virtual void v26() {} virtual void v27() {}
    virtual int  GetPhysicsFPS();           // [28] (byte 0x70)
};

// cApplication -- engine application base. Layout: vtable@0, width@4, height@8, bpp@0xc, field@0x10.
// struct, not class: include/Application.h declares this same type as a struct, and MSVC mangles
// struct as U and class as V -- a keyword mismatch makes cApplication::GetApp TWO DIFFERENT symbols.
struct cApplication {
public:
    void *m_vtable;   // +0x00
    int   m_width;    // +0x04
    int   m_height;   // +0x08
    int   m_bpp;      // +0x0c
    int   m_field10;  // +0x10

    static cApplication *GetApp();                            // FUN_0049a760 (cApplication::GetApp, static)

    // slot 2 (byte 0x08) -- the MSVC scalar-deleting destructor. cApplication's own destructor body is
    // EMPTY and gets inlined here, so this restores the base vtable and (conditionally) frees; there is
    // no call out to a separate real dtor, unlike most ??_G in this tree.
    void *ScalarDeletingDtor(char flags);                     // FUN_0049a6b0 slot 2

    // Getters genuinely defined by cApplication (same body in BOTH vtables -> inherited by the derived).
    int          MessageIsNotASpecialCase(void *msg) const;   // FUN_0049a640 slot 8  (byte 0x20)
    unsigned int GetvizMaxIndices() const;                    // FUN_0049a650 slot 23 (byte 0x5c)
    unsigned int GetvizMaxVertices() const;                   // FUN_0049a660 slot 24 (byte 0x60)
    float        GetSecondsPerFrame() const;                  // FUN_0049a670 slot 30 (byte 0x78)

    // Base defaults for the slots the derived cLegoRacer2Application overrides (these bodies back the
    // 0x534a2c vtable; the derived shadows them via name-hiding). PC .obj cluster @0x49a6d0-0x49a740.
    const char  *GetAppName() const;                          // FUN_0049a6d0 slot 11 -- "NextGen Game" (engine codename)
    int          WindowProcessor(unsigned int, unsigned int, unsigned int, unsigned int) const;  // FUN_0049a6e0 slot 14 (stub)
    unsigned int memGetHeapSize() const;                      // FUN_0049a6f0 slot 19 -- 0x1c00000
    unsigned int memGetMaxMallocs() const;                    // FUN_0049a700 slot 20 -- 0x2000
    int          GetMaxcObjects() const;                      // FUN_0049a710 slot 25 -- 0x400
    int          GetPhysicsFPS() const;                       // FUN_0049a720 slot 28 -- 0x3c (60 Hz base)
    int          GetInputPhysicsTicks() const;                // FUN_0049a730 slot 29 -- 2
    void         SetGraphicsSettings(const sAppGraphicsSettings &s, int apply);  // FUN_0049a740 slot 33 (copy-only)
    float        GetVersionNumber() const;                    // FUN_004ba130 slot 3 -- engine-base default
};

// cLegoRacer2Application -- the concrete PC game application (vtable 0x534994). Overrides the base getters
// with game-specific values (30 Hz physics, 25 MiB heap, "LEGO Racers 2", etc.).
class cLegoRacer2Application : public cApplication {
public:
    cLegoRacer2Application();                                 // FUN_0049a610 (installs 0x534994; PS2 inlined into GetApp)
    // Non-virtual; its presence is what makes GetApp's function-local static non-trivial, so MSVC emits
    // the atexit(dtor thunk) registration the OG has. DEFINED INLINE on purpose: the OG's thunk at
    // 0x0049a7a0 is a single `mov dword ptr [<static>],<base vtable> ; ret`, i.e. the body is INLINED
    // into the thunk. Left declared-only, the thunk would instead emit `mov ecx,<static> / call <dtor>`.
    ~cLegoRacer2Application() { m_vtable = (void *)&g_cApplicationVtable; }
    void         LoadConfigFile();                            // FUN_0049b5d0 slot 0 (ctor callee)
    void         SaveConfigFile();                            // FUN_0049b780 slot 1 -- write the config record
    const char  *GetAppName() const;                          // FUN_0049a7d0 slot 11 (byte 0x2c)
    int          GetPhysicsFPS() const;                       // FUN_0049a690 slot 28 (byte 0x70) -- 30 Hz
    int          DrawOverdrawMap() const;                     // FUN_0049a6a0 slot 13 (byte 0x34)
    unsigned int memGetMaxMallocs() const;                    // FUN_0049a7b0 slot 20 (byte 0x50)
    int          GetMaxcObjects() const;                      // FUN_0049a7c0 slot 25 (byte 0x64)
    unsigned int memGetHeapSize() const;                      // FUN_0049a7e0 slot 19 (byte 0x4c) -- 25 MiB (PS2: 31)
    float        GetVersionNumber() const;                    // FUN_0049adb0 slot 3  (byte 0x0c)
    int          GetMainIconHandle() const;                   // FUN_0049a7f0 slot 15 (byte 0x3c) -- PC-only override
    void         SetGraphicsSettings(const sAppGraphicsSettings &s, int apply);  // FUN_0049b5a0 slot 33 -- PC-only override
    int          WindowProcessor(unsigned int, unsigned int, unsigned int, unsigned int) const;  // FUN_00493550 slot 14 -- PC-only override
};

// The menu/session state object the WM_CHAR path consults, already named in src/menu/Menu.cpp.
extern char *g_menuStateObj;   // 0x005544b0

// cKeyboardBuffer as slot 14 uses it: a DIRECT (non-virtual) thiscall on the buffer embedded at
// g_menuStateObj+0xdc0. Reconstructed and byte-matched elsewhere as cKeyboardBuffer::WriteChar(unsigned
// short) in src/network/NetworkHelper.cpp (0x00494f40, DONE) -- per-TU view here, declared-only.
struct cAppKeyboardBuffer { void WriteChar(unsigned short ch); };   // 0x00494f40

// ===== cApplication (base) =========================================================================

// cApplication::MessageIsNotASpecialCase(void*) const  (OG FUN_0049a640, slot 8) -- always true.
int cApplication::MessageIsNotASpecialCase(void *msg) const { return 1; }

// cApplication::GetvizMaxIndices() const  (OG FUN_0049a650, slot 23) -- viz index-buffer cap.
unsigned int cApplication::GetvizMaxIndices() const { return 0xffff; }

// cApplication::GetvizMaxVertices() const  (OG FUN_0049a660, slot 24) -- viz vertex-buffer cap.
unsigned int cApplication::GetvizMaxVertices() const { return 0x8000; }

// cApplication::GetSecondsPerFrame() const  (OG FUN_0049a670, slot 30) -- 1.0 / physics FPS.
// GetPhysicsFPS is called virtually (slot 28) on the live singleton -> the derived override (30 Hz), so
// 1/30 s.  The int result is bounced through a stack temp (the PUSH/POP ECX) for the FILD, then
// reverse-divided into 1.0 (FDIVR @0x52f2d0 == 1.0f).
float cApplication::GetSecondsPerFrame() const
{
    return 1.0f / (float)((cApplicationVtbl *)GetApp())->GetPhysicsFPS();
}

// --- cApplication base defaults (shadowed by cLegoRacer2Application overrides) --------------------

// cApplication::GetAppName() const  (OG FUN_0049a6d0, slot 11) -- the engine's internal base app name.
const char *cApplication::GetAppName() const { return "NextGen Game"; }

// cApplication::WindowProcessor(uint,uint,uint,uint) const  (OG FUN_0049a6e0, slot 14) -- base stub.
int cApplication::WindowProcessor(unsigned int, unsigned int, unsigned int, unsigned int) const { return 1; }

// cApplication::memGetHeapSize() const  (OG FUN_0049a6f0, slot 19) -- base heap size.
unsigned int cApplication::memGetHeapSize() const { return 0x1c00000; }

// cApplication::memGetMaxMallocs() const  (OG FUN_0049a700, slot 20) -- base allocator handle cap.
unsigned int cApplication::memGetMaxMallocs() const { return 0x2000; }

// cApplication::GetMaxcObjects() const  (OG FUN_0049a710, slot 25) -- base object-list capacity.
int cApplication::GetMaxcObjects() const { return 0x400; }

// cApplication::GetPhysicsFPS() const  (OG FUN_0049a720, slot 28) -- base physics rate (60 Hz).
int cApplication::GetPhysicsFPS() const { return 0x3c; }

// cApplication::GetInputPhysicsTicks() const  (OG FUN_0049a730, slot 29) -- base input tick rate.
int cApplication::GetInputPhysicsTicks() const { return 2; }

// cApplication::SetGraphicsSettings(const sAppGraphicsSettings&, int)  (OG FUN_0049a740, slot 33) --
// base: copy the 12-byte display triple into m_width/m_height/m_bpp (this+4); the apply flag is ignored
// (the derived override adds the SaveConfigFile call).
// cApplication::GetVersionNumber() const  (OG 0x004ba130, 7 bytes; base-vtable slot 3) -- the engine
// base's default version, 0.0; cLegoRacer2Application overrides it with 0.901 at 0x0049adb0.
//
// ANCHORED 17k BY VTABLE SLOT. `references_to` on the shared ??_G 0x0049a6b0 gives both tables; the
// oracle-attested assignment (LoadWorld.cpp:204) is 0x00534994 = cLegoRacer2Application::__vt and
// 0x00534a2c = cApplication::__vt, and slot 3 of the BASE table is 0x004ba130.
//
// **tu_gaps reported this as 12 bytes -- that is the PS2 size. The PC body is SEVEN bytes**
// (`d9 05 f0f25200` fld [0x0052f2f0] + `c3`), then `90` padding to the next function at 0x004ba140.
// 0x0052f2f0 is the already-resolved 0.0f constant, so the return value is read from the listing, not
// guessed.
//
// *** ICF FOLD-ALIAS -- DELIBERATELY NOT GIVEN ITS OWN status.json ROW. *** This body compiles
// BYTE-IDENTICAL to the OG (measured 17k: 2 insns, 100.0/100.0/100.0, PASS), but 0x004ba130 is ALREADY
// owned by src/camera/Camera.cpp as cCamera::GetRequiredQuatInterpolant (DONE, golden
// src/camera/goldens/GetRequiredQuatInterpolant.match). `--bless` correctly refused under the
// double-reconstruction guard: one OG .obj = one src file. A bare `fld <0.0f>; ret` is a fold magnet, so
// the linker collapsed cApplication's version default onto a camera helper. The definition is kept here
// because it is the correct source for this TU and it verifies; the ADDRESS stays registered once,
// under Camera.cpp.
float cApplication::GetVersionNumber() const
{
    return 0.0f;
}

void cApplication::SetGraphicsSettings(const sAppGraphicsSettings &s, int apply)
{
    *(sAppGraphicsSettings *)&m_width = s;
}

// cApplication::GetApp()  (OG FUN_0049a760, 0x33 bytes)
// The application singleton: first call constructs the global cLegoRacer2Application instance and registers
// its teardown.  MSVC lowers the function-static to a guard-byte check + ctor call + atexit(dtor thunk).
cApplication *cApplication::GetApp()
{
    static cLegoRacer2Application app;
    return &app;
}

// ===== cLegoRacer2Application (derived) ============================================================

// cLegoRacer2Application::cLegoRacer2Application()  (OG FUN_0049a610, 0x2e bytes)
// Seed the default 640x480x32 display config, install the vtable, then load the config file.
cLegoRacer2Application::cLegoRacer2Application()
{
    m_width = 0x280;    // 640
    m_height = 0x1e0;   // 480
    m_bpp = 0x20;       // 32
    m_field10 = 0;
    m_vtable = (void *)&g_cLegoRacer2ApplicationVtable;
    LoadConfigFile();
}

// cLegoRacer2Application::GetAppName() const  (OG FUN_0049a7d0, 0x06 bytes) -- the window/app title.
const char *cLegoRacer2Application::GetAppName() const { return "LEGO Racers 2"; }

// cLegoRacer2Application::GetPhysicsFPS() const  (OG FUN_0049a690, slot 28) -- fixed physics rate (30 Hz).
int cLegoRacer2Application::GetPhysicsFPS() const { return 0x1e; }

// cLegoRacer2Application::DrawOverdrawMap() const  (OG FUN_0049a6a0, slot 13) -- returns the m_field10 flag.
int cLegoRacer2Application::DrawOverdrawMap() const { return m_field10; }

// cLegoRacer2Application::memGetMaxMallocs() const  (OG FUN_0049a7b0, slot 20) -- allocator handle cap.
unsigned int cLegoRacer2Application::memGetMaxMallocs() const { return 0x6d60; }

// cLegoRacer2Application::GetMaxcObjects() const  (OG FUN_0049a7c0, slot 25) -- master object-list capacity.
int cLegoRacer2Application::GetMaxcObjects() const { return 0x5dc; }

// cLegoRacer2Application::memGetHeapSize() const  (OG FUN_0049a7e0, slot 19) -- game heap size (25 MiB).
unsigned int cLegoRacer2Application::memGetHeapSize() const { return 0x1900000; }

// cLegoRacer2Application::GetVersionNumber() const  (OG FUN_0049adb0, slot 3) -- version 0.901 as a float
// (const @0x534ac4 == 0x3f66a7f0; verified 0.901f packs to f0a7663f so the .rdata const pool byte-matches).
float cLegoRacer2Application::GetVersionNumber() const { return 0.901f; }

// cLegoRacer2Application::GetMainIconHandle() const  (OG FUN_0049a7f0, slot 15) -- main-window icon id.
// PC-only override (PS2 inherits cApplication::GetMainIconHandle).
int cLegoRacer2Application::GetMainIconHandle() const { return 0x65; }

// cLegoRacer2Application::WindowProcessor(uint,uint,uint,uint) const  (OG FUN_00493550, slot 14, 0x51 bytes)
// -- the PC-only derived override of the base stub at 0x0049a6e0 (which just `return 1`). It exists to feed
// typed characters into the in-game keyboard buffer, so the name-entry / network chat fields receive text.
//
// ANCHORED by the PS2/PC vtable join (tick 2026-08-12b): derived slot 14. TWO independent confirmations
// beyond the slot itself: (1) `references_to 0x00493550` returns EXACTLY ONE referent, 0x005349cc, which is
// precisely 0x00534994 + 14*4 -- so this body belongs to cLegoRacer2Application alone and is not a shared
// fold; and (2) the OG ends `ret 0x10` = four stack args, matching the oracle signature
// WindowProcessor(unsigned int,unsigned int,unsigned int,unsigned int) const argument-for-argument.
//
// The two dead-looking range tests (`< 7` and `<= 8`) are NOT dead source: they are what a SWITCH lowers to
// when the low cases share the default's body. WM_SETFOCUS(7)/WM_KILLFOCUS(8) are real case labels whose
// bodies just `break` to the same `return 1`, so MSVC merged their target and kept the range test.
// `this` is never touched -- correct for a const method that only reads a global.
int cLegoRacer2Application::WindowProcessor(unsigned int hWnd, unsigned int uMsg,
                                            unsigned int wParam, unsigned int lParam) const
{
    if (uMsg < 7)
        return 1;
    if (uMsg <= 8)
        return 1;
    if (uMsg != 0x102)
        return 1;

    if (g_menuStateObj != 0 &&
        (*(int *)(g_menuStateObj + 0x60) == 2 || *(int *)(g_menuStateObj + 0x64) == 4) &&
        *(void **)(g_menuStateObj + 0x2a84) != 0) {
        ((cAppKeyboardBuffer *)(g_menuStateObj + 0xdc0))->WriteChar((unsigned short)wParam);
        return 0;
    }
    return 1;
}

// cLegoRacer2Application::SetGraphicsSettings(const sAppGraphicsSettings&, int)  (OG FUN_0049b5a0, slot 33)
// PC-only override: copy the 12-byte display triple into m_width/m_height/m_bpp (this+4), then if `apply`
// re-run the config (virtual slot 1 = SaveConfigFile).
void cLegoRacer2Application::SetGraphicsSettings(const sAppGraphicsSettings &s, int apply)
{
    *(sAppGraphicsSettings *)&m_width = s;
    if (apply)
        ((cApplicationVtbl *)this)->SaveConfigFile();
}

// ===== cLegoRacer2Application::LoadConfigFile ======================================================

#include <string.h>   // strcat -> inlined by /O2 /Oi to the OG's scasb+rep-movs append form

// File subsystem — cFile / cFileCat (+ SetMounted) / sFileName / sDirectoryName from the spine header.
// Unified 2026-07-19 (was local thin cFile/cFileCat copies); cFile now carries the real ~cFile (0x4a22d0)
// this TU's config loader relies on for scope-exit teardown, so File.h is a drop-in for the local models.
#include "File.h"

// User-profile path builder, a global object @0x5543f8 whose BuildPath writes
// "<My Documents>\Games\LEGO Racers 2" into `out` and ignores `this`. FUN_0040a7d0.
#include "GameControl.h"   // cGameManager + gTheGameManager @0x005543f8 (object, not pointer)

// cFile is the spine type from File.h (above). FileExists is a free helper (not in File.h).
int FileExists(const char *name);            // FUN_004a2300 (DONE)

// File-scope char* globals: "Saved Games" sub-dir + the config file name. Dereferenced (compile to
// `mov edi,[imm32]`), unlike the inline separator literal `mov edi,imm32`.
extern char *g_savedGamesDir;    // 0x00549788
extern char *g_configFileName;   // 0x0054978c

// The 16-byte on-disk config record: magic + display triple.
struct sConfigRecord { int magic; int width; int height; int bpp; };

// cLegoRacer2Application::LoadConfigFile()  (OG FUN_0049b5d0, slot 0, 0x1a9 bytes, FPO/no frame).
// Seed 640x480x16 defaults, build "<profile>\Games\LEGO Racers 2\<sep>Saved Games<sep><cfg>", and if that
// file is exactly 16 bytes with the magic 0xc0f1c0f1, override width/height/bpp from it. EBX = this+4.
void cLegoRacer2Application::LoadConfigFile()
{
    // The display triple lives at &m_width (this+4); the OG keeps that address in a callee-saved base
    // (EBX) across every call and writes the triple through it -- model it as an sAppGraphicsSettings*.
    sAppGraphicsSettings *gfx = (sAppGraphicsSettings *)&m_width;
    gfx->width  = 0x280;
    gfx->height = 0x1e0;
    gfx->bpp    = 0x10;

    cFileCat::GetFileCat()->SetMounted(1, 1);

    sDirectoryName dir;
    gTheGameManager.BuildPath(dir.path, 0);
    strcat(dir.path, g_backslash53f9d0);
    strcat(dir.path, g_savedGamesDir);
    strcat(dir.path, g_backslash53f9d0);
    strcat(dir.path, g_configFileName);

    if (FileExists(dir.path)) {
        cFile f(dir.path, kFileRead, 0);
        if (f.Size() == 0x10) {
            sConfigRecord rec;
            rec.width  = 0x280;
            rec.height = 0x1e0;
            rec.bpp    = 0x20;
            f.Read(&rec, 0x10, 1);
            f.CloseFile();
            if (rec.magic == (int)0xc0f1c0f1) {
                gfx->width  = rec.width;
                gfx->height = rec.height;
                gfx->bpp    = rec.bpp;
            }
        }
    }

    cFileCat::GetFileCat()->SetMounted(1, 0);
}

// ===== cLegoRacer2Application::SaveConfigFile =======================================================

// CreateDirectoryA via the import table (CALL dword ptr [__imp__CreateDirectoryA] @0x0052f134) -- the
// save path must exist before the file is opened for writing (unlike LoadConfigFile, which only reads).
extern "C" __declspec(dllimport) int __stdcall
CreateDirectoryA(const char *path, void *securityAttributes);

// The on-disk config header magic: a file-scope int laid out immediately before the display triple so a
// single 16-byte Write emits {magic, width, height, bpp}. 0x00578760.
extern int g_configMagic;

// cLegoRacer2Application::SaveConfigFile()  (OG FUN_0049b780, slot 1, 0x1b0 bytes, FPO frame 0x98).
// Twin of LoadConfigFile: mount the catalog, rebuild "<profile>\Games\LEGO Racers 2\<sep>Saved Games",
// create that directory, append "<sep><cfg>", stamp the magic + live display triple into the 16-byte
// record, and write it out.  EBX = this+4 (the display triple), same base-pointer idiom as LoadConfigFile.
void cLegoRacer2Application::SaveConfigFile()
{
    cFileCat::GetFileCat()->SetMounted(1, 1);

    sDirectoryName dir;
    gTheGameManager.BuildPath(dir.path, 0);
    strcat(dir.path, g_backslash53f9d0);
    strcat(dir.path, g_savedGamesDir);
    CreateDirectoryA(dir.path, 0);
    strcat(dir.path, g_backslash53f9d0);
    strcat(dir.path, g_configFileName);

    // First-call default (640x480x32); a guarded function-local static of class type -> the ctor call +
    // atexit(dtor thunk) the OG emits.  Its fields are then overwritten with the live display settings.
    static sAppGraphicsSettings settings(0x280, 0x1e0, 0x20);
    g_configMagic = (int)0xc0f1c0f1;
    // Memberwise copy of the live display triple @this+4 -> OG advances the this-base (add ebx,4) and
    // copies [ebx]/[ebx+4]/[ebx+8]; a field-by-field read folds the +4 into each disp instead.
    settings = *(sAppGraphicsSettings *)&m_width;

    cFile f(dir.path, kFileWrite, 0);
    f.Write(&g_configMagic, 0x10);
    f.CloseFile();

    cFileCat::GetFileCat()->SetMounted(1, 0);
}

#include <string.h>
#pragma intrinsic(strcmp, memcpy)

// cLayerManager::GetLayerMask [declared-only] -- the body moved to src/loadworld/Layers.cpp at t1263
// (that file was LayerManagerCtor.cpp until the same edit renamed it). LR2.MAP attests
// `GetLayerMask__13cLayerManagerFRC8String24R10cLayerMask (func,global) found in Layers.cpp`, and a
// (func,global) symbol is out-of-line in exactly ONE compiland. This TU keeps only the CALLS, which
// resolve through the declaration in LoadWorld.h:17.

// cLegoWorld::InitialiseGameObjects(float, float)  (OG 0x0049b340, 0x188; PS2
// InitialiseGameObjects__10cLegoWorldFff @0x26ac90) -- run every world object's InitialiseObject while
// driving the loading bar from `from` to `to`.
//
// Three phases. First the spawn-order array (@+0x32e8) is copied into the working array (@+0x32ec). That
// copy is then INSERTION-SORTED by each object's priority key -- `*(int *)(obj+4) >> 8`, i.e. the field's
// top 24 bits -- so objects initialise in dependency order rather than spawn order. Finally the layer-mask
// stack is walked: for each layer, resolve its mask, force bit 0xfd to the layer's stored on/off state, and
// initialise every object whose own layer bit (obj+8 >> 5) is on in that mask, advancing the progress bar by
// one step per object actually initialised.
void cLegoWorld::InitialiseGameObjects(float from, float to)
{
    int n = WI(0x32e4);
    int *dst = (int *)WI(0x32ec);
    int *src = (int *)WI(0x32e8);
    if (n > 0) {
        do {
            int v = *src;
            src++;
            *dst = v;
            dst++;
            n--;
        } while (n != 0);
    }

    int i = 0;
    if (WI(0x32e4) > 0) {
        do {
            int obj = *(int *)(WI(0x32ec) + i * 4);
            int *p = (int *)(WI(0x32ec) + i * 4);
            // Shift ONCE, into the local: the OG computes `sar edx,8` for this object's key and keeps it,
            // re-shifting only the neighbour each iteration. Written as `(a>>8) < (b>>8)` inside the
            // condition, MSVC rewrites BOTH sides into a masked compare (`and reg,0xffffff00`), which is
            // order-equivalent but not the OG's instruction stream.
            int key = *(int *)(obj + 4) >> 8;
            int j = i;
            while (j > 0 && key < (*(int *)(p[-1] + 4) >> 8)) {
                j--;
                *p = p[-1];
                p--;
            }
            *p = obj;
            i++;
        } while (i < WI(0x32e4));
    }

    // The step is written back into the `to` parameter -- the OG reuses the by-value argument as scratch.
    to = to - from;
    if (WI(0x32e4) != 0)
        to = to / (float)WI(0x32e4);

    int lc = WI(0x32f0);
    sLayerInfo *layer = (sLayerInfo *)((char *)this + 0x32f4);
    if (lc > 0) {
        do {
            cLayerMask mask;
            memset(&mask, 0, sizeof(mask));
            ((cLayerManager *)WI(0x32e0))->GetLayerMask(layer->name, mask);
            if ((int)mask.IsLayerOn(0xfd) != layer->f20)
                mask.FlipLayer(0xfd);

            int oc = WI(0x32e4);
            cLayerManagerV **q = (cLayerManagerV **)WI(0x32ec);
            if (oc > 0) {
                do {
                    cLayerManagerV *obj = *q;
                    if (mask.IsLayerOn((unsigned char)((unsigned int)*(int *)((char *)obj + 8) >> 5))) {
                        obj->InitialiseObject();          // vtable slot 4
                        from = from + to;
                        g_loadingScreens->SetLoadingProgress(from);
                        g_loadingScreens->Update(0);
                    }
                    q++;
                    oc--;
                } while (oc != 0);
            }
            layer = (sLayerInfo *)((char *)layer + 0x24);
            lc--;
        } while (lc != 0);
    }
}

// cFile::UserFunc_GetFileSysMode()  (OG 0x0049ada0, 6 bytes; PS2 0x0026A280) -- the title's answer to
// the engine's "which file-system mode?" question. Anchored by THREE agreeing signals: (1) all four
// callers are file-system code (cFileCat::cFileCat, cCompressedArchive::cCompressedArchive,
// WriteErrorMessage, plus one unrowed site); (2) the oracle files it under Load World.cpp and the PC
// address sits inside the Load World cluster; (3) PS2 order 0x26a280 -> 0x26a2d0 matches PC order
// 0x0049ada0 -> 0x0049adc0 -- it is immediately before TimeBar_UserFunc_SetParams on BOTH platforms.
// Not a virtual: it appears in neither the base (0x00534a2c) nor the derived (0x00534994) app vtable.
int cFile::UserFunc_GetFileSysMode()
{
    return 3;
}

// TimeBar_UserFunc_SetParams(float&,int&,sFileName&)  (OG 0x0049adc0, 0x43 bytes; PS2 0x0026A2D0) --
// the user-supplied parameter hook the time-bar system calls to fetch its display settings: a scale,
// a mode flag, and the font texture to draw with. __cdecl (plain function, not a method): the OG ends
// on a bare `c3` and the three out-params sit at [esp+4]/[esp+8]/[esp+0xc].
//
// The float store is `mov dword ptr [ecx],0x42855555` -- an INTEGER immediate move, not an x87 store,
// because the value is a compile-time constant. 0x42855555 is exactly 66.666664f.
void TimeBar_UserFunc_SetParams(float &scale, int &flag, sFileName &font)
{
    flag = 0;
    scale = 66.666664f;
    font = sFileName("game data\\fonts\\print_font.tga");
}

// cApplication::~cApplication() [scalar deleting destructor]  (??_G, OG 0x0049a6b0, 0x20 bytes) --
// slot 2 of the base vtable 0x00534a2c. Anchored by the SELF-VERIFYING vtable test: the vtable this
// function installs contains six already-rowed cApplication:: methods (0x49a640, 0x49a650, 0x49a6d0,
// 0x49a6e0, 0x49a6f0, 0x49a700) and no cLegoRacer2Application ones, so 0x00534a2c is cApplication's.
//
// Unlike most ??_G here there is NO call to a separate real destructor: cApplication's dtor body is
// empty, so MSVC inlines it and only the vtable restore survives. The vtable is written as a plain
// field store because this TU models cApplication non-polymorphically (m_vtable at +0).
void *cApplication::ScalarDeletingDtor(char flags)
{
    m_vtable = (void *)&g_cApplicationVtable;
    if (flags & 1)
        operator delete(this);
    return this;
}

// --- PC-only Win32 dialog helper (no PS2 oracle; the PS2 build has no such code) ------------------
// Named by ADDRESS, not by purpose: the dialog's resource id is 0x66 and its procedure lives at
// 0x0049a820, but nothing in the tree or the oracle attests what the dialog IS. TODO: name it once
// the resource or the DLGPROC body identifies it.

extern "C" void *ghInstance;   // DAT_0067a4a8 (module instance; same global DInput.cpp declares)

// The dialog procedure at 0x0049a820 -- `ret 0x10` (4-arg __stdcall DLGPROC) and it dispatches on
// uMsg-0x110 (WM_INITDIALOG) then WM_COMMAND. Declared-only; not reconstructed here.
extern "C" int __stdcall DlgProc_0049a820(void *hwnd, unsigned int msg, unsigned int wp, long lp);

// dllimport is REQUIRED, not cosmetic: it emits `call dword ptr [__imp__DialogBoxParamA]` (ff 15),
// which is what the OG does. Without it VC6 routes through a jump thunk and emits `e8` instead.
extern "C" __declspec(dllimport) int __stdcall
DialogBoxParamA(void *hInst, const char *tmpl, void *parent, void *proc, long initParam);

int RunDialog_0049a800(void)
{
    return DialogBoxParamA(ghInstance, (const char *)0x66, 0, (void *)DlgProc_0049a820, 0);
}
