// ================================================================================================
// Play Movie -- the PC video-playback interface.
//
// **THE ORACLE ATTESTS THE CLASS AND ITS METHODS, BUT ONLY THROUGH THE PS2 FILE.** LR2.MAP 704-710
// lists, under "PS2 Play Movie.c":
//
//     GetVideoPlayer__15cVideoInterfaceFv          -> cVideoInterface::GetVideoPlayer()   [static]
//     VideoInterface$1644 (object,local)           -> the function-local static object
//     init$1645 (object,local)                     -> its guard
//     __vt__18cPS2VideoInterface (object,global)   -> the PS2 concrete class's vtable
//     PlayVideo__18cPS2VideoInterfaceFRC9sFileNamei
//     StopVideo__18cPS2VideoInterfaceFv
//     IsVideoPlaying__18cPS2VideoInterfaceCFv
//
// Everything the map lists *below* that block is PS2 hardware -- sceGs*, fmvLib, GSStream -- so the
// PS2 file is platform-specific and the PC has its own counterpart. **THE PC FILE'S NAME AND THE PC
// CONCRETE CLASS'S NAME ARE BOTH UNATTESTED**, so neither is invented here (33y/34n): the file is
// named after the PS2 one minus the platform prefix, and the concrete type is modelled as
// cVideoInterface itself. See "modelling choice" below -- the codegen is identical either way.
//
// **THE VTABLE WAS READ FROM .rdata AND ITS SLOTS RESOLVED BY ADDRESS AGAINST status.json (33q).**
// The vptr stored by GetVideoPlayer is 0x0053496c, and that vtable is exactly THREE slots wide
// (float constants -- PI, 3.6f -- sit immediately on both sides of it):
//
//     slot 0  0x0049a3e0   the real body, in THIS .obj, immediately after the atexit thunk
//     slot 1  0x00479030   the image-wide 1-byte empty stub, ICF-folded across cMenuItem::ShutDown,
//                          cObject::DontUnlinkMe and assorted element dtors -- returns nothing
//     slot 2  0x00473140   a 3-byte `xor eax,eax / ret`, ICF-folded with DirectInput's curve builder
//                          -- returns 0
//
// Three slots, three attested methods. **SLOT 0 IS PINNED BY EVIDENCE:** src/gamecontrol/GameControl.cpp
// (cGameManager::PlayBootVideos, byte-matched) calls `[vtable+0]` with (const sFileName&, int), which
// is PlayVideo's mangled signature exactly. **SLOTS 1 AND 2 ARE INFERRED, NOT PROVEN:** only one of the
// two stubs returns a value, and of the two remaining methods only IsVideoPlaying has a return type,
// so IsVideoPlaying is slot 2 and StopVideo is slot 1. The inference is sound but it is an inference.
// That both are stubs on PC fits a synchronous player -- PlayVideo blocks until the movie ends, so
// there is never anything to stop and never a moment when it reports itself playing.
// ================================================================================================

#include "FileName.h"   // sFileName -- PlayVideo takes one by const reference (from the mangling)

// **MODELLING CHOICE, STATED PLAINLY.** On PS2 the static object is a *derived* cPS2VideoInterface.
// The PC build certainly has its own derived type, but LR2.MAP never names it, and guessing a
// plausible-looking counterpart would be exactly the invention the naming rule forbids. Because the
// vptr is a masked reloc and the ctor inlines to a single vptr store either way, a one-class spelling
// produces byte-identical code to a base+derived spelling. So cVideoInterface is modelled as the
// concrete type here. **THIS CLAIMS NOTHING ABOUT THE REAL HIERARCHY** -- if the PC derived name ever
// turns up in the oracle, splitting this into base + derived is a comment-level change.
class cVideoInterface {
public:
    // Declared-only: none of the three is called from this TU, and a declared-only callee is enough
    // to match its caller (33c and many since). Their addresses are in the block comment above.
    virtual void PlayVideo(const sFileName &name, int notFirst);
    virtual void StopVideo();
    virtual int  IsVideoPlaying() const;

    // **THE EMPTY DTOR IS LOAD-BEARING, NOT DECORATION.** A user-declared destructor makes the class
    // non-trivial, which is what makes VC6 register the object with atexit at all. That registration
    // is the `push <thunk>` / `call 0x00519f5e` pair in the body below, and the thunk it pushes
    // (0x0049a3d0) is a BARE `ret` in the OG -- an empty dtor that inlined away to nothing. Delete
    // this line and the atexit half of the function disappears.
    // It is deliberately NON-virtual: the vtable is three slots wide and all three are accounted for.
    ~cVideoInterface() {}

    static cVideoInterface *GetVideoPlayer();   // 0x0049a390
};

// cVideoInterface::GetVideoPlayer()  (OG 0x0049a390, 0x33 bytes; PS2 GetVideoPlayer__15cVideoInterfaceFv)
//
// A textbook VC6 Meyers singleton, and the shape is a reusable tell: **a guard bit + a single vptr
// store + an atexit registration whose thunk is a bare `ret` + `mov eax,<object>` is a function-local
// static of a class with virtuals and an empty dtor.** The guard idiom (`mov al,1` / `test al,cl` /
// `mov dl,cl` / `or dl,al`) is VC6's own; it is not written in the source.
//
// The local is named after the oracle's `VideoInterface$1644`, whose `$NNNN` suffix is the PS2
// compiler's disambiguator for a function-local static -- so the source spelling is `VideoInterface`.
cVideoInterface *cVideoInterface::GetVideoPlayer()
{
    static cVideoInterface VideoInterface;
    return &VideoInterface;
}

// ================================================================================================
// PlayVideo scaffolding. **THREE OF THE FIVE CALLEES WERE ALREADY IN THE TREE** -- grepping every
// absolute address before declaring anything is what made this a one-tick write.
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys() 0x004a3ed0 + ReadAllMemory() 0x004a4530
#include "Renderer.h"       // the cRenderer spine and the attested singleton gpRenderer @0x00549dfc

// A .cpp-local vtable view of the renderer, named by vtable OFFSET -- the src/camera/Camera.cpp idiom
// (`((cCamSysMgr *)gpRenderer)->SetViewTransform(...)`). Renderer.h models cRenderer by FIELDS and
// declares no virtuals, so casting a local view onto gpRenderer is how this TU reaches slots 8 and 9
// without touching a header that a dozen directories depend on (34q/34x/34z).
// **BOTH SLOT NAMES ARE POSITIONAL, NOT SEMANTIC** -- nothing here attests what they do. The pairing
// (one taking a mode, one nullary, run four times back to back) reads like a present/flip cycle
// draining the swap chain, but that is a guess and is deliberately not baked into the names.
struct cVidRenderV {
    virtual int  v00(); virtual int v04(); virtual int v08(); virtual int v0c();
    virtual int  v10(); virtual int v14(); virtual int v18(); virtual int v1c();
    virtual void v20(int mode);   // vtable +0x20 (slot 8)
    virtual void v24();           // vtable +0x24 (slot 9)
};

// 0x0058b140 -- an OBJECT, not a pointer (the OG reaches it with `mov ecx,0x0058b140`, the 32z tell).
// src/lighting/PS2Lighting.cpp (named Lighting.cpp until t1258) already names it
// `g_lightTable58b140` and already declares it `extern
// sLightTable`. **THE TYPE NAME IS REPEATED VERBATIM ON PURPOSE** so the mangled symbol is the same one
// Lighting.cpp refers to; only the single method reached from here is declared (34x/34z).
// **CAVEAT, STATED RATHER THAN GLOSSED: 0x004e1e60 sits far from lighting's own 0x004bf7xx cluster, so
// it may well belong to a BASE of this object rather than to sLightTable itself.** Nothing here can
// tell the difference -- `mov ecx,<object>` plus one pushed argument is identical either way -- and the
// address is UNATTESTED in LR2.MAP, so it keeps an address-based placeholder name (33y/34n).
struct sLightTable { void Fn4e1e60(int mode); };
extern sLightTable g_lightTable58b140;

// 0x00499500 -- the function that actually plays the movie. **UNROWED AND UNATTESTED**, so it keeps an
// address-based name. It lives in the same 0x00499450..0x0049a490 gap as this .obj. It is __cdecl,
// which is read off the frame and not assumed: the caller pushes two arguments and cleans them itself
// with `add esp,8` (contrast 0x0040a600 in GameControl.cpp, which pushes two and cleans neither).
//
// **35t READ IT AND REJECTED IT FOR RECONSTRUCTION -- 0x416 bytes (`ret` at 0x00499915), `sub esp,0x34c`,
// and COM-heavy. It is the DIRECTSHOW graph builder, and that is now evidence rather than inference:**
//   - `CoCreateInstance` via the IAT at 0x0052f2ac with CLSID @**0x00534cc8** -> {E436EBB3-524F-11CE-
//     9F53-0020AF0BA770}, which is **CLSID_FilterGraph**, the DirectShow Filter Graph Manager,
//     requesting IID @0x00534b68 -> {56A868A9-0AD4-11CE-B03A-0020AF0BA770} = **IID_IGraphBuilder**.
//     (**35t first wrote this address as 0x0053ecc8, which was wrong.** 0x0053ecc8 is a COMMAND-LINE
//     ARGUMENT string: the body passes it to 0x004b4a60, already banked as `CmdLine_HasArg` in
//     src/platform/CmdLine.cpp, and sets a flag from the result. The GUID value was read correctly;
//     only the address citation was wrong. 35u corrected it here, in the row and in the tick doc.)
//   - A second CoCreateInstance takes CLSID @0x00534cb8 -> {336475D0-942A-11CE-A870-00AA002FEAB5}
//     (**GUID RECORDED VERBATIM; ITS NAME IS NOT ASSERTED HERE**) for IID @0x00534bf8 ->
//     {56A86895-0AD4-11CE-B03A-0020AF0BA770}.
//   - 0x00534b68..0x00534c08 is a TABLE OF TEN CONSECUTIVE DirectShow IIDs -- the PC video stack's whole
//     COM vocabulary sits there. Mine it before hand-identifying any interface in this subsystem.
// This settles the project-facts claim that the PC middleware is DX8 + DirectShow + WINMM: the movie
// path is plain DirectShow, with no Bink or other third-party decoder anywhere in the body.
//
// **THE RETURN TYPE IS int, NOT void** -- `mov eax,1` immediately precedes the epilogue. 35s declared it
// `void` because PlayVideo discards the result, and the match was byte-identical either way (a __cdecl
// caller that ignores eax cannot tell). Corrected here so the next reader does not inherit the error.
int Fn499500(const sFileName &name, int notFirst);

// cVideoInterface::PlayVideo(const sFileName &, int)  (OG 0x0049a3e0, 0x87 bytes; vtable 0x0053496c
// slot 0; PS2 PlayVideo__18cPS2VideoInterfaceFRC9sFileNamei)
//
// **`ret 8` INDEPENDENTLY CONFIRMS 35r's SLOT-0 PIN:** eight bytes of stack arguments with `this` in
// ecx is exactly (const sFileName&, int) under __thiscall, which is what the mangling says and what
// GameControl.cpp's byte-matched PlayBootVideos passes to `[vtable+0]`. Two independent lines of
// evidence, agreeing.
//
// **THE BODY NEVER TOUCHES `this`** -- it is a __thiscall that ignores its own object (35n). Everything
// it works on is a global.
//
// Shape: an identical four-iteration renderer cycle brackets the call on both sides, with a memory
// -system check and a flag at +0x20 in between. The flag is raised for exactly the duration of the
// movie, which reads like "the player is about to do something the memory system should not police",
// but that reading is not attested and is not in the names.
//
// **gpRenderer IS RE-READ FROM MEMORY AT EVERY ONE OF THE FOUR CALL SITES**, twice per loop iteration.
// Hoisting it into a local would be the natural C and would cost the match -- read where the OG
// re-reads (34e/34p/34u and on).
void cVideoInterface::PlayVideo(const sFileName &name, int notFirst)
{
    int i;

    for (i = 4; i != 0; i--) {
        ((cVidRenderV *)gpRenderer)->v20(7);
        ((cVidRenderV *)gpRenderer)->v24();
    }

    g_lightTable58b140.Fn4e1e60(-1);

    cMemorySystem::GetMemorySys()->ReadAllMemory();
    *(int *)((char *)cMemorySystem::GetMemorySys() + 0x20) = 1;
    Fn499500(name, notFirst);
    *(int *)((char *)cMemorySystem::GetMemorySys() + 0x20) = 0;

    for (i = 4; i != 0; i--) {
        ((cVidRenderV *)gpRenderer)->v20(7);
        ((cVidRenderV *)gpRenderer)->v24();
    }
}
