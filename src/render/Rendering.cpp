
// Rendering.cpp -- the PC / Direct3D8 backend of LR2.MAP's `cRenderer` (the DX8 twin of the PS2
// build's "PS2 Rendering.cpp"). SAME renderer as the PS2 build with a DX8 device swapped in for the
// PS2's VU/VIF/GIF backend, so class + high-level methods carry their real PS2 names; only the leaf
// IDirect3DDevice8 COM calls have no PS2 twin (-> d3d8.h). Byte-match target. Backend base.
//
// SCOPE (2026-07-08 render/textures de-dup, docs/ai/kickoff-textures-render-dedup.md): this TU is the
// Rendering.cpp .obj ONLY -- device-state caches, viewport, format helpers, the tiny vtable accessors,
// and the array-element/sub-object ctors. The cRenderer texture/material surface (AddTexture /
// LoadTexture / SetDelayedTextureLoading / GetTextureBind / GetMaterial / the cMaterial + cBaseTexture
// methods) that a naming session had reconstructed here has moved to its true home,
// src/textures/Textures.cpp; the projected-shadow AddTerrainToShadowList moved to src/shadows/.
// Renamed from PCRendering.cpp to match the OG .obj now that only Rendering.cpp functions remain.
//
// The three "display-mode COM wrapper" helpers this file used to carry (QueryStore8 / QueryOk9 /
// QueryOk10 @ 0x4aeb10 / 0x4aeac0 / 0x4aeaf0) were a mis-attribution: they are the SAME three
// DirectInput device-wrapper forwarders already reconstructed + byte-blessed as
// InputGetDeviceData / InputReadDeviceState / InputPollDevice in src/dinput/DInput.cpp (backend sp5).
// Removed here as duplicates (address audit, 2026-07-08).
//
// ============================================================================================
// ANCHORING (verified in Ghidra, LEGO Racers 2.exe, 2026-07-08)
// --------------------------------------------------------------------------------------------
//  * Class = cRenderer. Ctor FUN_004ab9e0 ends with `*this = &PTR_FUN_00535554`, so the primary
//    vtable base is 0x00535554 and vtable[0] = FUN_004ac130 (the D3D8 device-init: Direct3DCreate8
//    @0x4ac3aa -> IDirect3D8::CreateDevice). cRenderer is a monolithic god-object (~0xc8000 bytes;
//    embeds the VB/IB pools + render-state shadow arrays).
//  * Object fingerprint:
//        this+0x7ac  IDirect3D8*        (= Direct3DCreate8 result, param_1[0x1eb])
//        this+0x7b0  IDirect3DDevice8*  (created device,          param_1[0x1ec])   <- pDevice
//        this+0x820  cRenderObject*-ish current-object ptr (its +0x444 = D3D caps/flags word)
//        this+0xc734c  renderStateShadow[]       (dword per D3DRS; FUN_004adba0 invalidates w/0x12345678)
//        this+0xc75fc  per-stage "sampler dirty" markers (8 dwords)
//        this+0xc761c  cached current SetStreamSource vertex buffer
//        this+0xc7620  cached current SetVertexShader/FVF handle
//        this+0xc7624  textureStageStateShadow[8*32]  (index = (stage<<5)|type)
//
// DX8 IDirect3DDevice8 vtable slot -> method (from docs/reference/dx8/include/d3d8.h; byte-off = slot*4).
// Slots observed across the render cluster (FUN_004ac130 / FUN_004e5f90 / FUN_004adfe0 / FUN_004ae010):
//        +0x10 s4  GetAvailableTextureMem     +0xa8 s42 SetMaterial
//        +0x5c s23 CreateVertexBuffer         +0xc8 s50 SetRenderState          <- FUN_004adfe0
//        +0x60 s24 CreateIndexBuffer          +0xf4 s61 SetTexture
//        +0x100 s64 ValidateDevice            +0xfc s63 SetTextureStageState    <- FUN_004ae310
//        +0x130 s76 SetVertexShader           +0x14c s83 SetStreamSource        +0x154 s85 SetIndices
// IDirect3D8 (this+0x7ac): +0x20 s8 GetAdapterDisplayMode, +0x2c s11 CheckDeviceMultiSampleType,
//        +0x3c s15 CreateDevice.
//
// This TU: the two device render-state cache wrappers (both [inferred] -- pure DX8, no PS2 twin):
//   cRenderer::SetRenderState        FUN_004adfe0 (OG 0x004adfe0, 0x2a)  device slot 50
//   cRenderer::SetTextureStageState  FUN_004ae310 (OG 0x004ae310, 0x42)  device slot 63
// ============================================================================================

#include <windows.h>
#include <d3d8.h>
#include "Texture.h"   // cPS2Texture -- the element type of the renderer's 800-entry texture array

typedef unsigned long DWord;

int g_hr;                                         // last-HRESULT sink @0x00653078 (_DAT_00653078)

// A 4-byte color passed BY VALUE to SetFogColor -- its bytes sit at [esp+4..+7], read individually.
struct sFogColor {
    unsigned char b0, b1, b2, b3;
};

// One viewport slot in cRenderer::viewports[] (stride 0x1c): a 4-byte header then the
// D3DVIEWPORT8 the device is handed.
struct sViewportRec {
    int          header;    // +0x00
    D3DVIEWPORT8 vp;        // +0x04  (0x18 bytes)  -> sizeof 0x1c
};

// A view of the current render object (cRenderer::pCurObject @this+0x820). Only its D3D caps/flags
// word at +0x444 is touched here (bits gate the per-stage texture-coordinate-transform states).
struct cRenderObjectView {
    int   adapter;                                // +0x000  (used as the CheckDeviceFormat adapter ordinal)
    char  _pad[0x420 - 4];
    DWord caps420;                                // +0x420  the D3D adapter caps word. ATTESTED by use:
                                                  //   the adapter scan below reads it at +0xc84 =
                                                  //   +0x864 + 0x420 (1240-byte stride), and the
                                                  //   behaviour-flag block tests bits 0x10000/0x100000
                                                  //   of the same offset. Bit meanings are DX8
                                                  //   D3DCAPS8 flags -- the enum is not included here,
                                                  //   so the two tested bits stay numeric in the code.
    char  _pad1[0x440 - 0x424];
    DWord field_440;                              // +0x440  a second flags word (bit 11 tested by slot 58)
    DWord flags;                                  // +0x444
    char  _pad2[0x45c - 0x448];                   // +0x448
    DWord dim0;                                   // +0x45c  clamped-min operand (e.g. texture width)
    DWord dim1;                                   // +0x460  clamped-min operand (e.g. texture height)
};

// A vtable-LAYOUT view of cRenderer padded to the exact field offsets. Only the members touched
// by this TU are named; the rest is padding so the struct places pDevice/viewports/shadow arrays at
// their real byte offsets (a `pDevice->Method(args)` forwards as `mov reg,[this+0x7b0]; call [reg+slot]`).
// The sub-object embedded at cRenderer+0x245e8 (slot 76 forwards to its method). Size unknown -> only
// its address is used; it is declared before cRenderer so it can be a real member.
struct cSub245e8 {
    void Call(int a);                             // FUN_004dd240 (__thiscall; body not in this TU)
};

// The 0xa0-stride pool at cRenderer+0x38d8 (slot 69 returns &pool[idx]) is the TEXTURE array: the renderer
// ctor 0x004ab9e0 constructs it by calling cPS2Texture::cPS2Texture (0x004abe50) 800 times, stride 0xa0
// (include/Texture.h).

// The renderer's index-buffer class pair (PC/D3D8-only; PS2 has no index buffers, so NO oracle name --
// both names [inferred]). The ctor 0x004ab9e0 builds 5000 of the derived class @+0x8b3e8 (stride 0x30,
// `call 0x004abe30` per element); the static atexit dtor 0x004ab470 tears each down (derived body, then the
// base revert to vtable 0x0053551c and its own body).
//   cIndexBuffer     vtable 0x0053551c: slot 0 dtor 0x004ab560 (frees +0x10 when +0x08 == 1), slots 1..6
//                    PURE (`_purecall` 0x0051a08f).
//   cDX8IndexBuffer  vtable 0x00535538: overrides slots 0..4 and 6 (0x004ab860 / 0x004ab890 / 0x004ab900 /
//                    0x004ab9c0 / 0x004e9fa0 / 0x004ab850) and leaves slot 5 = `_purecall` -- the class is
//                    still abstract, which MSVC6 accepts for a member array (measured: it compiles, and the
//                    OG table carries the purecall). Slot signatures below are placeholders by arg COUNT.
// Field roles from those bodies (all [inferred]): +0x10/+0x14 the system-memory index range (u16), +0x18
// the IDirect3DIndexBuffer8 (slots 11/12 = Lock/Unlock called through it), +0x24/+0x28 the locked
// first/count, +0x2c a flag word (bit 0 cleared by the dtor, bit 2 = dynamic, bit 4 set by slot 3,
// bits 1..2 by slot 4).
struct IDirect3DIndexBuffer8;
struct cIndexBuffer {
    virtual ~cIndexBuffer();                      // slot 0  0x004ab560
    virtual int   Lock(int first, int count) = 0; // slot 1
    virtual void  Unlock(int dirty) = 0;          // slot 2
    virtual void  SetFlag4(int on) = 0;           // slot 3
    virtual void  SetFlags12(int on) = 0;         // slot 4
    virtual void  Slot5() = 0;                    // slot 5  (never overridden on PC)
    virtual void *GetD3DBuffer() = 0;             // slot 6
    int             m_i04;                        // +0x04
    int             m_ownsData;                   // +0x08  1 = m_data is heap memory the dtor frees
    int             m_i0c;                        // +0x0c
    unsigned short *m_data;                       // +0x10
    unsigned short *m_dataEnd;                    // +0x14
    cIndexBuffer() { m_ownsData = 0; }
};
struct cDX8IndexBuffer : cIndexBuffer {
    IDirect3DIndexBuffer8 *m_d3dBuffer;           // +0x18
    unsigned short        *m_lockPtr;             // +0x1c
    void                  *m_i20;                 // +0x20  released through 0x004ea3e0 by the dtor
    int                    m_lockFirst;           // +0x24
    int                    m_lockCount;           // +0x28
    unsigned int           m_bit0 : 1;            // +0x2c bit 0
    unsigned int           m_bit1 : 1;            //        bit 1
    unsigned int           m_bit2 : 1;            //        bit 2  dynamic
    unsigned int           m_bit3 : 1;            //        bit 3
    unsigned int           m_bit4 : 1;            //        bit 4
    unsigned int           m_bit5 : 1;            //        bit 5
    unsigned int           m_bit6 : 1;            //        bit 6
    cDX8IndexBuffer();                            // 0x004abe30 (out of line)
    ~cDX8IndexBuffer();                           // 0x004ab860
    int   Lock(int first, int count);             // 0x004ab890
    void  Unlock(int dirty);                      // 0x004ab900
    void  SetFlag4(int on);                       // 0x004ab9c0
    void  SetFlags12(int on);                     // 0x004e9fa0
    void *GetD3DBuffer();                         // 0x004ab850
};

// One 4x4 transform slot of the array at cRenderer+0xc70a4 (stride 0x44 = 17 dwords): BuildTransformSlot
// (slot 90) writes m[0..16]; m[0], m[4], m[8], m[12] are stored as INTEGER bit patterns (1 / 0 / 0 / 0) and
// m[13..15] get the integer translation copy, so the element type is a 32-bit union of float and int.
union uXformWord { float f; int i; };
struct sXformSlot { uXformWord m[17]; };

struct cRenderer {
    char              _pad0[0x4d0];               // +0x000
    int               field_4d0;                   // +0x4d0  threshold operand (> 9) in slot 100 predicate
    int               field_4d4;                   // +0x4d4  threshold operand (> 8) in slot 100 predicate
    int               field_4d8;                   // +0x4d8  detail/scheme level (<= 3 gates hi-res)
    char              _pad0b[0x57c - 0x4dc];      // +0x4dc
    D3DMATRIX         activeWorld;                 // +0x57c  matrix handed to SetTransform(WORLD) (slot 13)
    char              _pad0c[0x73c - 0x5bc];      // +0x5bc
    D3DMATRIX         storedWorld;                 // +0x73c  the stored world matrix slot 13 commits
    char              _pad0d[0x788 - 0x77c];      // +0x77c
    int               worldPending;                // +0x788  cleared by slot 13 after the commit
    char              _pad0e[0x7ac - 0x78c];      // +0x78c
    IDirect3D8       *pD3D;                        // +0x7ac  the IDirect3D8 factory (Direct3DCreate8)
    IDirect3DDevice8 *pDevice;                    // +0x7b0
    char              _pad1a1[0x7c8 - 0x7b4];     // +0x7b4
    int               field_7c8;                   // +0x7c8  gates SetRenderState(0xa1,1) in FlushRenderStates
    char              _pad1a2[0x7ec - 0x7cc];     // +0x7cc
    int               field_7ec;                   // +0x7ec  capability query result (slot 97 getter)
    DWord             field_7f0;                   // +0x7f0  caps word; slot 102 tests bit 5 (inverted)
    char              _pad1a3[0x804 - 0x7f4];     // +0x7f4
    DWord             displayFormat;               // +0x804  cached adapter display D3DFORMAT
    int               field_808;                   // +0x808  compared < 0x11 (fog-table select) in Flush
    DWord             field_80c;                   // +0x80c  != 0 -> depth-bias mode in Flush; slot 95 setter
    DWord             field_810;                   // +0x810  slot 96 setter
    int               field_814;                   // +0x814  compared >= 0x1000000 (16 M) for hi-res
    char              _pad1b1[0x81c - 0x818];     // +0x818
    int               field_81c;                   // +0x81c  video RAM bytes (>= 0x9600000 = 150 MB)
    cRenderObjectView *pCurObject;                // +0x820  current render object (its +0x444 = flags)
    char              _pad1c[0x38d8 - 0x824];     // +0x824
    // +0x38d8 -- 0xa0-stride resource pool. COUNT [inferred]: 800 records end at 0x22cd8, 4 bytes short of
    // the next attested field; only the base and stride are attested (slot 69).
    cPS2Texture       resourcePool[800];          // +0x38d8 .. 0x22cd8  the texture array (see above)
    char              _pad1d[0x22cdc - 0x22cd8];  // +0x22cd8
    // +0x22cdc -- per-stage texture pool written by slot 71 (stride 4). COUNT [inferred] = 8 D3D stages.
    int               stageTexPool[8];             // +0x22cdc
    char              _pad1e[0x24360 - 0x22cfc];  // +0x22cfc
    sViewportRec      viewports[16];              // +0x24360  (stride 0x1c, ends 0x24520)
    char              _padv[0x24524 - 0x24520];   // +0x24520
    int               curViewportIdx;             // +0x24524
    char              _pad2a[0x24570 - 0x24528];  // +0x24528
    int               field_24570;                 // +0x24570  stencil/feature mode (== 1 gates slots 34/35/37)
    char              _pad2a2[0x24598 - 0x24574]; // +0x24574
    DWord             field_24598;                 // +0x24598  value written to D3DRS 0x8b in Flush
    char              _pad2b[0x245e8 - 0x2459c];  // +0x2459c
    cSub245e8         sub245e8;                    // +0x245e8  (slot 76 forwards to it)
    char              _pad2b2[0x8b3e8 - 0x245e9]; // +0x245e9
    cDX8IndexBuffer   indexBuffers[5000];         // +0x8b3e8 .. 0xc5d68 (ctor loop: 0x1388 x `call 0x004abe30`)
    char              _pad2b3[0xc6268 - 0xc5d68]; // +0xc5d68
    int               counterC6268;                // +0xc6268  slot 41 inc/dec, slot 42 tests > 0 (unsigned)
    DWord             field_c626c;                 // +0xc626c  value written to D3DRS 8 in Flush
    char              _pad2c[0xc6274 - 0xc6270];  // +0xc6270
    int               colorOverrideOn;             // +0xc6274  slot 48 sets 1, slot 49 clears
    float             colorOverride[4];            // +0xc6278  slot 48: byte * g_colorScale per channel
    int               blendOverrideOn;             // +0xc6288  slot 51 sets 1, slot 52 clears
    int               blendOverrideMode;           // +0xc628c  forced mode SetBlendMode uses when on
    char              _pad2d[0xc7094 - 0xc6290];  // +0xc6290
    int               field_c7094[3];              // +0xc7094  sub-structure slot 16 returns the address of
    int               xformDirty;                  // +0xc70a0  slot 90 sets 1
    sXformSlot        xformSlots[10];              // +0xc70a4  stride 0x44; 10 fill exactly to 0xc734c
    DWord             rsShadow[172];              // +0xc734c  renderStateShadow[]  (ends 0xc75fc)
    DWord             samplerDirty[8];            // +0xc75fc  per-stage sampler dirty markers
    DWord             cachedStreamVB;             // +0xc761c  cached SetStreamSource vertex buffer
    DWord             cachedVShader;              // +0xc7620  cached SetVertexShader/FVF handle
    DWord             tssShadow[8 * 32];          // +0xc7624  textureStageStateShadow[] (ends 0xc7a24)
    char              _pad3a[0xc7a2c - 0xc7a24];  // +0xc7a24
    uXformWord        field_c7a2c;                 // +0xc7a2c  slot 74 reads it as float, slot 75 stores a DWord
    char              _pad3b[0xc7eec - 0xc7a30];  // +0xc7a30
    int               field_c7eec;                 // +0xc7eec  slot 86 getter

    void SetRenderState(DWord state, DWord value);
    void SetTextureStageState(DWord stage, DWord type, DWord value);
    void SetTexCoordTransformStages(int mode);
    void ResetTextureStages();
    void FlushRenderStates();
    void SetFogRange(DWord start, DWord end);
    void EnableDepthBuffer(int enable);
    void SetDepthWriteAlways();
    int  IsTextureFormatSupported(DWord fmt);
    int  UsesHighResTextures();                   // slot 94 (hi-res eligibility predicate)
    void SetViewportRect(int idx, DWord x, DWord y, DWord w, DWord h);  // slot 45 (define viewports[idx].vp)
    void ClearViewportHeader(int idx);            // slot 47 (viewports[idx].header = 0)
    void SetFogEnable(int enable);                // slot 65 (D3DRS_FOGENABLE via write-through cache)
    void SetState34Guarded(int mode);             // slot 34 (D3DRS 0x34, gated by mode==1 && field_24570==1)
    void ResetTexFilters(int unused);             // slot 35 (own slot 37 x3 for stages 0/1/2)
    void SetStencilOp(int which, int mode, int ref);  // slot 37 (STENCILFAIL/ZFAIL/PASS op + REF)
    void SetBlendMode(int mode);                  // slot 50 (SRCBLEND/DESTBLEND presets per mode)
    void SetStateClamp2f(unsigned int v);         // slot 39 (D3DRS 0x2f, arg clamped to <= 0x10)
    void AdjustCounterC6268(int enable);          // slot 41 (this+0xc6268 += enable ? 1 : -1)
    int  CheckC626cCounter();                     // slot 42 (field_c626c==3 && this+0xc6268 != 0)
    void ClearColorC6274();                       // slot 49 (this+0xc6274 = 0)
    void SetBlendModeOverride(int mode);          // slot 51 (c6288=1; c628c=mode)
    void ClearBlendModeOverride();                // slot 52 (this+0xc6288 = 0)
    void SetStageTexPool(int idx, int value);     // slot 71 (this[idx*4+0x22cdc] = value)
    void SetFogColor(sFogColor color);            // slot 66 (D3DRS_FOGCOLOR, low-3-byte swap)
    void SetViewport(int idx);
    void ApplyViewport(D3DVIEWPORT8 *vp);         // FUN_004ae480 (tail helper; body not in this TU)
    // Spelled EXACTLY as include/Renderer.h:93 spells it (param 2 `int', NOT the PS2 eMapType -- the
    // spine keeps int there to avoid a spine-wide type edit) so this TU mangles to the SAME symbol
    // instead of minting a second LoadTexture. No effect on the layout of struct cRenderer.
    int   LoadTexture(const char *name, int mapType, int c, int d, int e);  // 0x004c0b70

    // tiny vtable accessors (0x4ac030..0x4ac090 cluster). Field meanings unconfirmed -> local names.
    int   Get24570();                             // slot 31
    void *GetResourceSlot(int idx);               // slot 69 (0xa0-stride pool @+0x38d8)
    float GetC7a2c();                             // slot 74
    void  SetC7a2c(DWord v);                      // slot 75
    void  Fwd245e8(int a);                        // slot 76 (sub-object @+0x245e8 forwarder)
    void *GetC7094Ptr();                          // slot 16 (&this->field_c7094)
    int   SunIsVisibleAt(int a, int b, int c);    // slot 43 (stub -> 0)
    HRESULT EndScene();                           // slot 4  (pDevice->EndScene forwarder)
    int  PresentAndInvalidate();                  // slot 9  (Present + invalidate sampler cache)
    void BuildTransformSlot(int idx, float *mat, int *trans);  // slot 90 (build matrix @+0xc70a4[idx])
    int  Get814Shr20();                           // slot 101 (field_814 >> 0x14)
    void CommitWorldMatrix();                     // slot 13 (copy stored matrix -> device SetTransform)
    void SetColorC6274(sFogColor color);          // slot 48 (unpack RGBA -> 4 floats @+0xc6278)
    DWord CheckArgBit3(int arg);                  // slot 68 (arg&8 + helper() -> 0x10 or 0)
    int  Predicate100();                          // slot 100 (caps-bit + mode + 2 thresholds -> bool)
    DWord GetObjFlagBit11();                      // slot 58 (bit 11 of pCurObject->field_440)
    DWord GetAdapterModeCount();                  // slot 91 (pD3D->GetAdapterModeCount forwarder)
    DWord GetClampedObjMin();                     // slot 77 (min of pCurObject dims, capped at 0x400)
    int   GetC7eec();                             // slot 86 (int getter @+0xc7eec)
    int   DefaultQuery6Arg(int, int, int, int, int, int);  // slot 87 (stub -> 0, 6 args)
    DWord Set80c(DWord v);                        // slot 95 (store @+0x80c, returns v)
    DWord Set810(DWord v);                        // slot 96 (store @+0x810, returns v)
    int   Get7ec();                               // slot 97 (int getter @+0x7ec)
    int   GetBit7f0();                            // slot 102 (bit 5 of @+0x7f0, inverted)
};

// Layout guards for the fields split out of padding 2026-11-30 (negative array size = VC6 static assert).
typedef char _chk_rnd_pool[(sizeof(cPS2Texture) == 0xa0) ? 1 : -1];
typedef char _chk_rnd_ib[(sizeof(cDX8IndexBuffer) == 0x30) ? 1 : -1];
typedef char _chk_rnd_xform[(sizeof(sXformSlot) == 0x44) ? 1 : -1];
#include <stddef.h>   // offsetof (header-only; the guards below emit no code)
#define RND_AT(m, off) typedef char _chk_rnd_##m[(offsetof(cRenderer, m) == (off)) ? 1 : -1]
RND_AT(activeWorld, 0x57c);   RND_AT(storedWorld, 0x73c);   RND_AT(worldPending, 0x788);
RND_AT(pD3D, 0x7ac);          RND_AT(field_7ec, 0x7ec);     RND_AT(field_7f0, 0x7f0);
RND_AT(field_810, 0x810);     RND_AT(pCurObject, 0x820);    RND_AT(resourcePool, 0x38d8);
RND_AT(stageTexPool, 0x22cdc); RND_AT(viewports, 0x24360); RND_AT(field_24570, 0x24570);
RND_AT(field_24598, 0x24598); RND_AT(sub245e8, 0x245e8);   RND_AT(counterC6268, 0xc6268);
RND_AT(indexBuffers, 0x8b3e8); RND_AT(field_c626c, 0xc626c); RND_AT(colorOverrideOn, 0xc6274); RND_AT(blendOverrideMode, 0xc628c);
RND_AT(field_c7094, 0xc7094); RND_AT(xformSlots, 0xc70a4); RND_AT(rsShadow, 0xc734c);
RND_AT(tssShadow, 0xc7624);   RND_AT(field_c7a2c, 0xc7a2c); RND_AT(field_c7eec, 0xc7eec);
#undef RND_AT

// A placeholder-virtual VIEW of cRenderer's OWN vtable (vptr @this+0), so FlushRenderStates can issue
// the three self virtual calls it makes -- slots 38, 50 and 73 -- as `mov edx,[this]; call [edx+slot*4]`.
// Only those three carry a real signature; the rest are padding slots to place them at the right index.
struct cRendererVtblView {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}  virtual void v4() {}
    virtual void v5() {}  virtual void v6() {}  virtual void v7() {}  virtual void v8() {}  virtual void v9() {}
    virtual void v10() {} virtual void v11() {} virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void v15() {} virtual void v16() {} virtual void v17() {} virtual void v18() {} virtual void v19() {}
    virtual void v20() {} virtual void v21() {} virtual void v22() {} virtual void v23() {} virtual void v24() {}
    virtual void v25() {} virtual void v26() {} virtual void v27() {} virtual void v28() {} virtual void v29() {}
    virtual void v30() {}
    virtual int  v31_();                          // slot 31 (Get24570; int result, used by slot 100)
    virtual void v32() {} virtual void v33() {} virtual void v34() {}
    virtual void v35() {} virtual void v36() {}
    virtual void v37_(int a, int b, int c);       // slot 37 (per-stage texture-filter setter, 0x4deff0)
    virtual void v38_(int a);                     // slot 38 (+0x98)  semantics unconfirmed
    virtual void v39() {} virtual void v40() {} virtual void v41() {} virtual void v42() {} virtual void v43() {}
    virtual void v44() {} virtual void v45() {} virtual void v46() {} virtual void v47() {} virtual void v48() {}
    virtual void v49() {}
    virtual void v50_(int a);                     // slot 50 (+0xc8)  semantics unconfirmed
    virtual void v51() {} virtual void v52() {} virtual void v53() {} virtual void v54() {} virtual void v55() {}
    virtual void v56() {} virtual void v57() {} virtual void v58() {} virtual void v59() {} virtual void v60() {}
    virtual void v61() {} virtual void v62() {} virtual void v63() {} virtual void v64() {} virtual void v65() {}
    virtual void v66() {} virtual void v67() {} virtual void v68() {} virtual void v69() {} virtual void v70() {}
    virtual void v71() {} virtual void v72() {}
    virtual void v73_(int a);                     // slot 73 (+0x124)  semantics unconfirmed
    virtual void v74() {} virtual void v75() {} virtual void v76() {} virtual void v77() {} virtual void v78() {}
    virtual void v79() {} virtual void v80() {} virtual void v81() {} virtual void v82() {} virtual void v83() {}
    virtual void v84() {} virtual void v85() {} virtual void v86() {} virtual void v87() {} virtual void v88() {}
    virtual void v89() {} virtual void v90() {} virtual void v91() {} virtual void v92() {} virtual void v93() {}
    virtual void v94() {} virtual void v95() {} virtual void v96() {}
    virtual int  v97();                           // slot 97 (+0x184)  int query, semantics unconfirmed
    virtual void v98() {} virtual void v99() {} virtual void v100() {} virtual void v101() {}
    virtual int  v102_();                         // slot 102 (+0x198) GetBit7f0; int result, used by slot 100
};

#include "Camera.h"   // g_screenSize @0x0065307c -- the display-settings block

// FUN_004adfe0 -- write-through render-state cache: skip the device call when the shadow already
// holds `value`. D3DRS enum indexes rsShadow directly. `inline` so callers (SetFogRange /
// EnableDepthBuffer) reproduce the OG's inlined store-then-load schedule. In the OG this method is
// ALSO emitted standalone (FUN_004adfe0) because non-inlined callers exist in other TUs; those are
// out of scope here, so g_keepSetRenderState below takes its address to force the same standalone
// emission and keep the FUN_004adfe0 golden regressible.
inline void cRenderer::SetRenderState(DWord state, DWord value)
{
    if (rsShadow[state] != value) {
        rsShadow[state] = value;
        pDevice->SetRenderState((D3DRENDERSTATETYPE)state, value);
    }
}

void (cRenderer::* g_keepSetRenderState)(DWord, DWord) = &cRenderer::SetRenderState;

// FUN_004ae310 -- write-through texture-stage-state cache, keyed by (stage<<5)|type. `inline` so the
// compiler treats it the way the OG's class-body member was treated: repeated calls in
// ResetTextureStages inline until the per-caller budget is spent, then emit as real calls.
inline void cRenderer::SetTextureStageState(DWord stage, DWord type, DWord value)
{
    DWord *p = &tssShadow[(stage << 5) | type];
    if (*p != value) {
        *p = value;
        pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)type, value);
    }
}

// FUN_004adba0 [inferred -- PC-only DX8 full render-state reset, no PS2 twin] -- invalidate the render-
// state / texture-stage / sampler shadow caches (fill with the 0x12345678 sentinel), then re-program the
// device to a known default state through the write-through cache. The leading run of SetRenderState()
// calls inlines under the /Ob2 budget; the tail emits as real calls to FUN_004adfe0. THIS is the OG's
// non-inline caller of SetRenderState (why FUN_004adfe0 is emitted standalone). Slots 38/50/73 are
// cRenderer's own virtuals (semantics unconfirmed).
void cRenderer::FlushRenderStates()
{
    int i;

    for (i = 0; i < 0xac; i++)  rsShadow[i]     = 0x12345678;
    for (i = 0; i < 0x100; i++) tssShadow[i]    = 0x12345678;
    for (i = 0; i < 8; i++)     samplerDirty[i] = 0x12345678;
    cachedVShader  = 0;
    cachedStreamVB = 0;

    if (pDevice != 0) {
        SetRenderState(8, field_c626c);
        SetRenderState(9, 2);
        SetRenderState(0x2f, 0);
        SetRenderState(0x8d, 0);
        SetRenderState(0x93, 0);
        SetRenderState(0x91, 0);
        SetRenderState(0x92, 0);
        SetRenderState(0x94, 0);
        if (field_808 > 0x10)
            SetRenderState(0x1a, 0);
        else
            SetRenderState(0x1a, g_screenSize->ditherEnable);
        SetRenderState(0x16, field_80c != 0 ? 2 : 3);
        SetRenderState(0x28, 0);
        SetRenderState(0x1d, 0);
        SetRenderState(0x10, 0);
        SetRenderState(0x1c, 0);
        SetRenderState(0x22, 0);
        SetRenderState(0x23, 3);
        SetRenderState(0x24, 0);
        SetRenderState(0x25, 0);
        SetRenderState(0x30, 0);
        SetRenderState(0x8c, 0);
        SetRenderState(0xf, 0);
        SetRenderState(0x18, 0x7f);
        SetRenderState(0x19, 5);
        SetRenderState(0x3a, 0xffffffff);
        SetRenderState(0x3b, 0xffffffff);
        SetRenderState(0x88, 1);
        SetRenderState(0x89, 1);
        SetRenderState(0x3c, 0xffffffff);
        SetRenderState(0x34, 0);
        SetRenderState(0x35, 1);
        SetRenderState(0x36, 1);
        SetRenderState(0x37, 1);
        SetRenderState(0x38, 8);
        SetRenderState(0x39, 0);
        SetRenderState(0x8e, 1);
        SetRenderState(0x8f, 0);
        SetRenderState(0x97, 0);
        SetRenderState(0x98, 0);
        SetRenderState(0x8b, field_24598);
        if (field_7c8 != 0)
            SetRenderState(0xa1, 1);
        SetTexCoordTransformStages(1);
        ((cRendererVtblView *)this)->v38_(1);
        ((cRendererVtblView *)this)->v50_(0);
        ResetTextureStages();
        ((cRendererVtblView *)this)->v73_(0);
    }
}

// FUN_004dc210 [inferred -- PC-only DX8 caps query, no PS2 twin] -- ask Direct3D whether `fmt` is a
// usable texture format on the current adapter/display mode (IDirect3D8::CheckDeviceFormat, slot 10:
// D3DRTYPE_TEXTURE, Usage 0). Returns the SUCCEEDED() idiom (neg;sbb;inc).
int cRenderer::IsTextureFormatSupported(DWord fmt)
{
    return pD3D->CheckDeviceFormat(pCurObject->adapter, D3DDEVTYPE_HAL, (D3DFORMAT)displayFormat, 0,
                                   D3DRTYPE_TEXTURE, (D3DFORMAT)fmt) == 0;
}

// FUN_004dc4c0 (cRenderer vtable slot 94) [inferred -- PC-only DX8 caps predicate; PS2 twin
// UseHighResolutionTextures is an empty stub, so this cannot be behaviorally named -- placeholder].
// Reports whether high-resolution textures may be used: true only when video RAM (field_81c) is at
// least 0x9600000 (150 MB), a detail/scheme level (field_4d8) is <= 3, a virtual capability query
// (own vtable slot 97) reports <= 0, and field_814 is at least 0x1000000 (16 M).
int cRenderer::UsesHighResTextures()
{
    if (field_81c < 0x9600000)
        return 0;
    if (field_4d8 >= 4)
        return 0;
    if (((cRendererVtblView *)this)->v97() > 0)
        return 0;
    return field_814 >= 0x1000000;
}

// FUN_004dc790 [inferred -- PC-only DX8 render-state cache, no PS2 twin] -- set the fog range
// (D3DRS_FOGSTART=36 / D3DRS_FOGEND=37, DWord-encoded floats) through the write-through cache.
void cRenderer::SetFogRange(DWord start, DWord end)
{
    SetRenderState(D3DRS_FOGSTART, start);
    SetRenderState(D3DRS_FOGEND, end);
}

// FUN_004dc7f0 [inferred -- PC-only DX8 render-state cache, no PS2 twin] -- enable/disable the depth
// buffer through the write-through cache: enable -> ZENABLE=1, ZWRITEENABLE=1, ZFUNC=D3DCMP_LESSEQUAL(4);
// disable -> ZENABLE=0, ZWRITEENABLE=0.
void cRenderer::EnableDepthBuffer(int enable)
{
    if (enable == 1) {
        SetRenderState(D3DRS_ZENABLE, 1);
        SetRenderState(D3DRS_ZWRITEENABLE, 1);
        SetRenderState(D3DRS_ZFUNC, 4);
    } else {
        SetRenderState(D3DRS_ZENABLE, 0);
        SetRenderState(D3DRS_ZWRITEENABLE, 0);
    }
}

// FUN_004dc900 [inferred -- PC-only DX8 render-state cache, no PS2 twin] -- force the depth mode used
// for depth-writing overlays: D3DRS_ZWRITEENABLE=1 and D3DRS_ZFUNC=D3DCMP_ALWAYS(8), through the cache.
void cRenderer::SetDepthWriteAlways()
{
    SetRenderState(D3DRS_ZWRITEENABLE, 1);
    SetRenderState(D3DRS_ZFUNC, 8);          // D3DCMP_ALWAYS
}

// FUN_004ae010 [inferred -- PC-only DX8 stage reset, no PS2 twin] -- reset all 8 texture stages to
// their default state: unbind the stage texture (device SetTexture, slot 61), mark the stage's
// sampler cache dirty (samplerDirty[stage]=0x12345678), then push a fixed table of default
// texture-stage-states through the write-through cache. The 17 in-loop + 2 post-loop calls are all
// SetTextureStageState(); MSVC's inline budget inlines the leading run and leaves the tail as calls.
void cRenderer::ResetTextureStages()
{
    int stage;

    if (pDevice == 0)
        return;

    stage = 0;
    do {
        pDevice->SetTexture(stage, 0);
        samplerDirty[stage] = 0x12345678;
        SetTextureStageState(stage, 1, 1);
        SetTextureStageState(stage, 2, 2);
        SetTextureStageState(stage, 3, 1);
        SetTextureStageState(stage, 4, 1);
        SetTextureStageState(stage, 5, 2);
        SetTextureStageState(stage, 6, 1);
        SetTextureStageState(stage, 0xb, 0);
        SetTextureStageState(stage, 0xd, 3);
        SetTextureStageState(stage, 0xe, 3);
        SetTextureStageState(stage, 0x19, 3);
        SetTextureStageState(stage, 0x11, 2);
        SetTextureStageState(stage, 0x10, 2);
        SetTextureStageState(stage, 0x12, 2);
        SetTextureStageState(stage, 0x13, 0);
        SetTextureStageState(stage, 0x14, 0);
        SetTextureStageState(stage, 0xf, 0);
        SetTextureStageState(stage, 0x18, 0);
        stage++;
    } while (stage < 8);

    SetTextureStageState(0, 1, 4);
    SetTextureStageState(0, 4, 4);
}

// FUN_004dc590 [inferred -- PC-only DX8 TSS programming, no PS2 twin] -- program the per-stage
// texture-coordinate-transform states (TEXCOORDINDEX 0x10 / TEXTURETRANSFORMFLAGS 0x11) for all 8
// stages from the current object's D3D caps/flags word, through the write-through TSS cache.
// mode==1: "enable" pass -- gate on flag bits 0x2000000 (stage 0x10) / 0x200 (stage 0x11), value 2.
// otherwise: "restore" pass -- gate on bits 0x1000000 / 0x100, value 1. The flags word is re-read for
// each test (the intervening device vcall may alias). Double-index shadow access lets the compiler
// preserve the slot address in a register across the value re-load.
void cRenderer::SetTexCoordTransformStages(int mode)
{
    unsigned int stage;

    if (mode == 1) {
        stage = 0;
        do {
            if ((pCurObject->flags & 0x2000000) && tssShadow[(stage << 5) | 0x10] != 2) {
                tssShadow[(stage << 5) | 0x10] = 2;
                pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)0x10, 2);
            }
            if ((pCurObject->flags & 0x200) && tssShadow[(stage << 5) | 0x11] != 2) {
                tssShadow[(stage << 5) | 0x11] = 2;
                pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)0x11, 2);
            }
            stage++;
        } while (stage < 8);
        return;
    }

    stage = 0;
    do {
        if ((pCurObject->flags & 0x1000000) && tssShadow[(stage << 5) | 0x10] != 1) {
            tssShadow[(stage << 5) | 0x10] = 1;
            pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)0x10, 1);
        }
        if ((pCurObject->flags & 0x100) && tssShadow[(stage << 5) | 0x11] != 1) {
            tssShadow[(stage << 5) | 0x11] = 1;
            pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)0x11, 1);
        }
        stage++;
    } while (stage < 8);
}

// FUN_004ae3d0 (cRenderer vtable slot 45) [inferred -- PC-only DX8 viewport setup, no PS2 twin] --
// define viewports[idx].vp: zero the whole D3DVIEWPORT8, then set the X/Y/Width/Height rectangle from
// the args and a fixed depth range (MinZ 0.0, MaxZ 1.0). SetViewport (slot 46) later hands this to the
// device. viewports[] @+0x24360 stride 0x1c, .vp @rec+4 (idx*0x1c materialised as idx*7*4).
void cRenderer::SetViewportRect(int idx, DWord x, DWord y, DWord w, DWord h)
{
    sViewportRec *rec = &viewports[idx];
    D3DVIEWPORT8 *vp = &rec->vp;
    memset(vp, 0, sizeof(D3DVIEWPORT8));
    vp->X = x;
    rec->vp.Y = y;
    rec->vp.Width = w;
    rec->vp.Height = h;
    rec->vp.MinZ = 0.0f;
    rec->vp.MaxZ = 1.0f;
}

// FUN_004ae5a0 (cRenderer vtable slot 47) [inferred -- PC-only, no PS2 twin] -- clear the 4-byte
// header of viewport slot `idx` (viewports[idx] @+0x24360 stride 0x1c).
void cRenderer::ClearViewportHeader(int idx)
{
    viewports[idx].header = 0;
}

// FUN_004dc6e0 (cRenderer vtable slot 65) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// enable/disable fog (D3DRS_FOGENABLE=28) through the write-through render-state cache.
void cRenderer::SetFogEnable(int enable)
{
    if (enable == 1)
        SetRenderState(D3DRS_FOGENABLE, 1);
    else
        SetRenderState(D3DRS_FOGENABLE, 0);
}

// FUN_004dccc0 (cRenderer vtable slot 50) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// program the alpha-blend SRCBLEND(0x13)/DESTBLEND(0x14) factors for a blend `mode` (with an override
// from field_c6288/c628c). mode 0 = opaque (alpha-blend off, alpha-test on, zwrite on); non-zero modes
// are translucency presets sharing the "alpha-blend on, alpha-test off, zwrite off" tail. Every write
// goes through the write-through SetRenderState cache; MSVC's /Ob2 budget inlines the leading ones and
// emits the tail (and case 5) as real calls -- the same inline-split behaviour as FlushRenderStates.
void cRenderer::SetBlendMode(int mode)
{
    if (blendOverrideOn == 1)
        mode = blendOverrideMode;

    if (mode == 0) {
        SetRenderState(0x1b, 0);
        SetRenderState(0xf, 1);
        SetRenderState(0xe, 1);
        return;
    }

    switch (mode) {
    case 1:
    case 7:
        SetRenderState(0x13, 5);
        SetRenderState(0x14, 6);
        break;
    case 2:
        SetRenderState(0x13, 2);
        goto lab_dest4;
    case 3:
        SetRenderState(0x13, 5);
        SetRenderState(0x14, 2);
        break;
    case 4:
        SetRenderState(0x13, 2);
        SetRenderState(0x14, 2);
        break;
    case 5:
        SetRenderState(0x13, 1);
        SetRenderState(0x14, 6);
        break;
    case 6:
        SetRenderState(0x13, 1);
    lab_dest4:
        SetRenderState(0x14, 4);
        break;
    }

    SetRenderState(0x1b, 1);
    SetRenderState(0xf, 0);
    SetRenderState(0xe, 0);
}

// FUN_004deff0 (cRenderer vtable slot 37) [inferred -- PC-only DX8, no PS2 twin] -- set a stencil
// operation through the render-state shadow cache (direct device SetRenderState, device slot 50/+0xc8).
// `which` selects the state: 0->STENCILFAIL(0x35), 1->STENCILZFAIL(0x36), 2->STENCILPASS(0x37). `mode`
// selects the D3DSTENCILOP value (0->KEEP(1), 1->ZERO(2), 2->REPLACE(3) [+ STENCILREF(0x39)=ref],
// 3->INCRSAT(4), 4->DECRSAT(5), 5->INVERT(6), 6->INCR(7), 7->DECR(8)). Gated on field_24570==1.
void cRenderer::SetStencilOp(int which, int mode, int ref)
{
    int v;

    if (field_24570 != 1)
        return;

    if (which == 0)      which = 0x35;
    else if (which == 1) which = 0x36;
    else if (which == 2) which = 0x37;

    switch (mode) {
    case 0:
        if (rsShadow[which] == 1)
            return;
        rsShadow[which] = 1;
        pDevice->SetRenderState((D3DRENDERSTATETYPE)which, 1);
        return;
    case 1:
        v = 2;
        if (rsShadow[which] == 2)
            return;
        break;
    case 2:
        if (rsShadow[which] != 3) {
            rsShadow[which] = 3;
            pDevice->SetRenderState((D3DRENDERSTATETYPE)which, 3);
        }
        if (rsShadow[0x39] == (DWord)ref)
            return;
        rsShadow[0x39] = ref;
        pDevice->SetRenderState((D3DRENDERSTATETYPE)0x39, ref);
        return;
    case 3:
        v = 4;
        if (rsShadow[which] == 4)
            return;
        break;
    case 4:
        v = 5;
        if (rsShadow[which] == 5)
            return;
        break;
    case 5:
        v = 6;
        if (rsShadow[which] == 6)
            return;
        break;
    case 6:
        if (rsShadow[which] == 7)
            return;
        rsShadow[which] = 7;
        pDevice->SetRenderState((D3DRENDERSTATETYPE)which, 7);
        return;
    case 7:
        v = 8;
        if (rsShadow[which] == 8)
            return;
        break;
    default:
        return;
    }

    rsShadow[which] = v;
    pDevice->SetRenderState((D3DRENDERSTATETYPE)which, v);
}

// FUN_004dee90 (cRenderer vtable slot 35) [inferred -- PC-only DX8, no PS2 twin] -- when field_24570==1,
// reset the per-stage texture-filter state (own vtable slot 37) for stages 0, 1 and 2. Ignores its arg.
void cRenderer::ResetTexFilters(int)
{
    if (field_24570 == 1) {
        ((cRendererVtblView *)this)->v37_(0, 0, 0);
        ((cRendererVtblView *)this)->v37_(1, 0, 0);
        ((cRendererVtblView *)this)->v37_(2, 0, 0);
    }
}

// FUN_004dee20 (cRenderer vtable slot 34) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// set D3DRS 0x34 (rsShadow[0x34]=0xc741c) through the write-through cache: 1 when mode==1 AND the
// field at this+0x24570 is 1, else 0.
void cRenderer::SetState34Guarded(int mode)
{
    if (mode == 1 && field_24570 == 1)
        SetRenderState(0x34, 1);
    else
        SetRenderState(0x34, 0);
}

// FUN_004df220 (cRenderer vtable slot 49) [inferred -- PC-only, no PS2 twin] -- clear the color-override
// enable flag at this+0xc6274 (inverse of SetColorC6274).
void cRenderer::ClearColorC6274()
{
    colorOverrideOn = 0;
}

// FUN_004df230 (cRenderer vtable slot 51) [inferred -- PC-only, no PS2 twin] -- enable the blend-mode
// override (this+0xc6288 = 1) and store the forced mode (this+0xc628c). SetBlendMode consults these.
void cRenderer::SetBlendModeOverride(int mode)
{
    blendOverrideOn = 1;
    blendOverrideMode = mode;
}

// FUN_004df250 (cRenderer vtable slot 52) [inferred -- PC-only, no PS2 twin] -- clear the blend-mode
// override flag at this+0xc6288.
void cRenderer::ClearBlendModeOverride()
{
    blendOverrideOn = 0;
}

// FUN_004db900 (cRenderer vtable slot 71) [inferred -- PC-only, no PS2 twin] -- store `value` into the
// per-stage texture pool at this+0x22cdc (stride 4, indexed by `idx`).
void cRenderer::SetStageTexPool(int idx, int value)
{
    stageTexPool[idx] = value;
}

// FUN_004dc8c0 (cRenderer vtable slot 39) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// set D3DRS 0x2f (rsShadow[0x2f]=0xc7408) through the write-through cache, clamping the value to 0x10.
void cRenderer::SetStateClamp2f(unsigned int v)
{
    if (v > 0x10)
        v = 0x10;
    SetRenderState(0x2f, v);
}

// FUN_004dc960 (cRenderer vtable slot 41) [inferred -- PC-only, no PS2 twin] -- increment the counter at
// this+0xc6268 when `enable` is non-zero, decrement it otherwise.
void cRenderer::AdjustCounterC6268(int enable)
{
    if (enable)
        counterC6268++;
    else
        counterC6268--;
}

// FUN_004dc990 (cRenderer vtable slot 42) [inferred -- PC-only, no PS2 twin] -- true only when
// field_c626c == 3 and the counter at this+0xc6268 is non-zero.
int cRenderer::CheckC626cCounter()
{
    if (field_c626c != 3)
        return 0;
    return 0 < (unsigned int)counterC6268;
}

// FUN_004dc740 (cRenderer vtable slot 66) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// set the fog color (D3DRS_FOGCOLOR=34) through the write-through cache, swapping the low three bytes
// of `color` (b0<<16 | b1<<8 | b2) -- an RGB<->BGR reorder into D3DCOLOR order.
void cRenderer::SetFogColor(sFogColor color)
{
    SetRenderState(D3DRS_FOGCOLOR, (((color.b0 << 8) | color.b1) << 8) | color.b2);
}

// FUN_004ae430 (cRenderer vtable slot 46) -- select viewport `idx`: hand the device the cached
// D3DVIEWPORT8, remember the index, and run the follow-up recompute helper.
void cRenderer::SetViewport(int idx)
{
    sViewportRec *rec = &viewports[idx];
    g_hr = pDevice->SetViewport(&rec->vp);
    curViewportIdx = idx;
    ApplyViewport(&rec->vp);
}

// FUN_004ad540 -- D3DFORMAT -> bit-depth lookup (dense switch over 0x14..0x1e). Pure leaf, no `this`.
//   D3DFMT_R8G8B8(0x14)=24; A8R8G8B8/X8R8G8B8(0x15/0x16)=32; the 16-bit formats(0x17-0x1b,0x1e)=16.
unsigned int __stdcall GetFormatBitDepth(unsigned int fmt)
{
    unsigned int r = 0;
    switch (fmt) {
    case 0x14:
        return 0x18;
    case 0x15:
    case 0x16:
        return 0x20;
    case 0x17:
    case 0x18:
    case 0x19:
    case 0x1a:
    case 0x1b:
    case 0x1e:
        r = 0x10;
    }
    return r;
}

// --- tiny cRenderer vtable accessors (0x4ac030 cluster) ---

// FUN_004ac030 (slot 31)
int cRenderer::Get24570()
{
    return field_24570;
}

// FUN_004ac040 (slot 69) -- pointer to the idx-th 0xa0-stride render-resource record @+0x38d8.
void *cRenderer::GetResourceSlot(int idx)
{
    return &resourcePool[idx];
}

// FUN_004ac060 (slot 74)
float cRenderer::GetC7a2c()
{
    return field_c7a2c.f;   // the DWord slot 75 stores, read back as a float
}

// FUN_004ac070 (slot 75)
void cRenderer::SetC7a2c(DWord v)
{
    field_c7a2c.i = (int)v;
}

// FUN_004ac080 (slot 76) -- forward to the sub-object embedded at this+0x245e8.
void cRenderer::Fwd245e8(int a)
{
    sub245e8.Call(a);
}

// FUN_004abef0 (slot 16) -- pointer to the sub-structure at this+0xc7094.
void *cRenderer::GetC7094Ptr()
{
    return field_c7094;
}

// FUN_004abdd0 (slot 43) -- default virtual, always 0 (3 args cleaned).
int cRenderer::SunIsVisibleAt(int, int, int)
{
    return 0;
}

// FUN_004de110 (cRenderer vtable slot 13) [inferred -- PC-only DX8, no PS2 twin] -- copy the stored
// 4x4 world matrix (this+0x73c) into the active matrix slot (this+0x57c) and push it to the device
// (IDirect3DDevice8::SetTransform, D3DTS_WORLD, device slot 37 / +0x94), then clear this+0x788.
void cRenderer::CommitWorldMatrix()
{
    memcpy(&activeWorld, &storedWorld, 0x40);
    pDevice->SetTransform(D3DTS_WORLD, &activeWorld);
    worldPending = 0;
}

// A free helper (FUN_004e6380, a __cdecl thunk to FUN_004e1c80(0x18)); its identity is unconfirmed, so
// the call is modeled as an extern for CheckArgBit3 (the matcher masks the call reloc).
extern "C" int RenderHelper4e6380();

extern float g_colorScale;   // DAT_005325a0 -- byte->float scale (1/255-ish), shared across the 4 channels

// FUN_004df190 (cRenderer vtable slot 48) [inferred -- PC-only, no PS2 twin] -- unpack a packed RGBA
// color into four floats at this+0xc6278.. (each byte * g_colorScale) and set the enable flag at
// this+0xc6274.
void cRenderer::SetColorC6274(sFogColor color)
{
    colorOverride[0] = (float)color.b0 * g_colorScale;
    colorOverrideOn = 1;                                       // OG schedules this into the ch0 fild gap
    colorOverride[1] = (float)color.b1 * g_colorScale;
    colorOverride[2] = (float)color.b2 * g_colorScale;
    colorOverride[3] = (float)color.b3 * g_colorScale;
}

// FUN_004aeb50 (cRenderer vtable slot 68) [inferred -- PC-only, no PS2 twin] -- returns 0x10 only when
// bit 3 of the argument is set AND the helper reports 1; otherwise 0. Does not use `this`.
DWord cRenderer::CheckArgBit3(int arg)
{
    DWord result = 0;
    if ((arg & 8) && RenderHelper4e6380() == 1)
        result = 0x10;
    return result;
}

// FUN_004aeb70 (cRenderer vtable slot 100) [inferred -- PC-only, no PS2 twin] -- eligibility predicate:
// true only when the slot-102 caps bit (GetBit7f0) is set, the slot-31 mode (Get24570) == 1, and both
// thresholds field_4d0 > 9 and field_4d4 > 8. Both queries are issued through this object's own vtable.
int cRenderer::Predicate100()
{
    if (((cRendererVtblView *)this)->v102_() &&
        ((cRendererVtblView *)this)->v31_() == 1 &&
        field_4d0 > 9 && field_4d4 > 8)
        return 1;
    return 0;
}

// FUN_004e18a0 (cRenderer vtable slot 90) [inferred -- PC-only, no PS2 twin] -- build a 4x4 transform in
// the matrix array at this+0xc70a4 (stride 0x44): transpose-copy the 3x3 `mat` (float FLD/FSTP), copy the
// 3-word translation `trans` (integer), zero the fourth column, set the homogeneous 1s, mark dirty.
void cRenderer::BuildTransformSlot(int idx, float *mat, int *trans)
{
    uXformWord *dst = xformSlots[idx].m;

    dst[1].f  = mat[0];
    dst[2].f  = mat[3];
    dst[3].f  = mat[6];
    dst[5].f  = mat[1];
    dst[6].f  = mat[4];
    dst[7].f  = mat[7];
    dst[9].f  = mat[2];
    dst[10].f = mat[5];
    dst[11].f = mat[8];
    dst[13].i = trans[0];
    dst[14].i = trans[1];
    dst[15].i = trans[2];
    dst[12].i = 0;
    dst[8].i  = 0;
    dst[4].i  = 0;
    dst[16].f = 1.0f;
    dst[0].i  = 1;
    xformDirty = 1;
}

// FUN_004dfb20 (cRenderer vtable slot 9) [inferred -- PC-only DX8, no PS2 twin] -- present the back
// buffer (IDirect3DDevice8::Present, device slot 15 / +0x3c) and invalidate all 8 sampler-dirty markers.
int cRenderer::PresentAndInvalidate()
{
    int i;

    pDevice->Present(0, 0, 0, 0);
    for (i = 0; i < 8; i++)
        samplerDirty[i] = 0x12345678;
    return 1;
}

// FUN_004aec60 (cRenderer vtable slot 101) [inferred -- PC-only, no PS2 twin] -- field_814 >> 20 (signed).
int cRenderer::Get814Shr20()
{
    return field_814 >> 0x14;
}

// FUN_004dd230 (cRenderer vtable slot 4) [inferred -- PC-only DX8, no PS2 twin] -- end the D3D scene
// (IDirect3DDevice8::EndScene, device slot 35 / +0x8c).
HRESULT cRenderer::EndScene()
{
    return pDevice->EndScene();
}

// FUN_004aeb30 (cRenderer vtable slot 58) [inferred -- PC-only, no PS2 twin] -- bit 11 of the current
// render object's second flags word (pCurObject->field_440).
DWord cRenderer::GetObjFlagBit11()
{
    return (pCurObject->field_440 >> 11) & 1;
}

// FUN_004ad5a0 (slot 91) [inferred -- PC-only DX8 caps forwarder, no PS2 twin] -- ask Direct3D how
// many display modes the current adapter supports (IDirect3D8::GetAdapterModeCount, slot 6).
DWord cRenderer::GetAdapterModeCount()
{
    return pD3D->GetAdapterModeCount(pCurObject->adapter);
}

// FUN_004ac0a0 (slot 77) -- forward to the current render object (this+0x820) and return the smaller
// of its two dimension fields (+0x45c / +0x460), capped at 0x400. The unsigned min is materialised
// twice (once to test against 0x400, once as the return value) -- the OG does not CSE it.
DWord cRenderer::GetClampedObjMin()
{
    DWord a = pCurObject->dim0;
    DWord b = pCurObject->dim1;
    if ((b < a ? b : a) < 0x400)
        return b < a ? b : a;
    return 0x400;
}

// FUN_004ac0d0 (slot 86) -- int getter for the field at this+0xc7eec.
int cRenderer::GetC7eec()
{
    return field_c7eec;
}

// FUN_004ac0e0 (slot 87) -- default virtual, always 0 (6 args / 0x18 cleaned).
int cRenderer::DefaultQuery6Arg(int, int, int, int, int, int)
{
    return 0;
}

// FUN_004ac0f0 (slot 95) -- store `v` at this+0x80c and return it.
DWord cRenderer::Set80c(DWord v)
{
    field_80c = v;
    return v;
}

// FUN_004ac100 (slot 96) -- store `v` at this+0x810 and return it.
DWord cRenderer::Set810(DWord v)
{
    field_810 = v;
    return v;
}

// FUN_004ac110 (slot 97) -- int getter for the field at this+0x7ec (the capability query that
// UsesHighResTextures (slot 94) invokes through the vtable).
int cRenderer::Get7ec()
{
    return field_7ec;
}

// FUN_004ac120 (slot 102) -- predicate: bit 5 of the field at this+0x7f0, inverted
// ((~word >> 5) & 1) -- i.e. "bit 5 is clear".
int cRenderer::GetBit7f0()
{
    return (~field_7f0 >> 5) & 1;
}

// FUN_004abe90 / FUN_004abea0 -- array-element constructors handed to the growable-array
// helper (FUN_00401020) in the cRenderer ctor. __fastcall: element ptr in ecx, returns it.
void *__fastcall InitElem2(void *elem)
{
    ((int *)elem)[0] = 0;
    ((int *)elem)[1] = 0;
    return elem;
}

void *__fastcall InitElem7(void *elem)
{
    ((int *)elem)[0] = 7;
    return elem;
}

// FUN_004abeb0 -- the element constructor for the 32-entry, 0xc4-stride array the cRenderer ctor builds
// INLINE (not via the growable-array helper): `mov ecx,ebp / call 0x004abeb0 / add ebp,0xc4 / dec / jnz`
// at 0x004abb19..0x004abb2f, 32 rounds. __fastcall: element in ecx, returned in eax, `c3` = no stack args.
//
// **THE LAYOUT IS PINNED BY THE CALL SITE, NOT GUESSED.** The caller's stride is 0xc4, and the body writes
// four 0x30-byte sub-records (4 * 0x30 = 0xc0) plus one int at +0xc0 -- 0xc4 exactly. Per sub-record:
// eight dwords of 0xffffffff at +0x00..+0x1f, then +0x20 = 0, +0x2c = 1, +0x28 = 0.
// **+0x24 IS NEVER WRITTEN** and must stay unassigned.
//
// The 8-dword fill is a memset, not a hand loop: VC6 expands a constant-size constant-fill memset to
// `mov ecx,8` / `mov eax,pattern` / `rep stosd`, and picks the 3-byte `or eax,-1` over a 5-byte `mov`.
//
// NAME IS OURS -- there is no oracle candidate. Every LR2.MAP compiland covering this area is either a
// PS2-prefixed file (PS2 Rendering.cpp, PS2 Renderer Setup.cpp, ...) or carries no constructor of this
// shape, and the two element-ctors directly above are already recorded as PC-only with no PS2 twin. The
// suffix follows this file's existing size/offset naming habit (InitElem2, SubReset488) and is the
// ELEMENT SIZE. The single direct call site is the only reference to the address in the whole image:
// there is no push of it and no dword pointing at it anywhere, so it is not a callback like its siblings.
// The element InitElemC4 initialises (layout pinned by the 0xc4 caller stride, see above). Field names
// are positional [inferred]; +0x24 is never written by the ctor.
struct sElemC4Sub {
    int mask[8];   // +0x00  filled with 0xffffffff
    int f20;       // +0x20  = 0
    int f24;       // +0x24  (untouched)
    int f28;       // +0x28  = 0
    int f2c;       // +0x2c  = 1
};
struct sElemC4 {
    sElemC4Sub sub[4];   // +0x00 .. +0xc0
    int        fc0;      // +0xc0  = 0
};
typedef char _chk_elemc4[(sizeof(sElemC4) == 0xc4) ? 1 : -1];

void *__fastcall InitElemC4(void *elem)
{
    sElemC4Sub *s = ((sElemC4 *)elem)->sub;
    int n = 4;

    do {
        s->f20 = 0;
        s->f2c = 1;
        s->f28 = 0;
        memset(s->mask, 0xff, 0x20);
        s++;
    } while (--n);

    ((sElemC4 *)elem)->fc0 = 0;
    return elem;
}

// --- FUN_004abde0: NOT a reset helper -- the out-of-line ctor of the renderer's vertex-buffer class
// (vtable 0x00535488, sizeof 0x50), called 5000x by the renderer ctor 0x004ab9e0 for the array @+0x28768
// (stride 0x50). Its siblings 0x004abe30 / 0x004abe50 are now real ctors above (cDX8IndexBuffer,
// cPS2Texture). Still raw: the class has a second, non-polymorphic base at +0x08 (the atexit dtor
// 0x004ab470 converts with a null check `esi ? esi+8 : 0`), a vertex-format record (+0x08..+0x27:
// 0, 0xc, -, 0x18, 0x20, 1, w 0xb, w 0, w 0) -- model it before de-rawing this one.

void *__fastcall SubReset488(void *p)
{
    char *b = (char *)p;
    *(unsigned short *)(b + 0x24) = 0;
    *(unsigned short *)(b + 0x22) = 0;
    *(int *)(b + 0x1c) = 1;
    *(unsigned short *)(b + 0x20) = 0xb;
    *(int *)(b + 0x08) = 0;
    *(int *)(b + 0x0c) = 0xc;
    *(int *)(b + 0x14) = 0x18;
    *(int *)(b + 0x18) = 0x20;
    *(int *)(b + 0x28) = 0;
    *(int *)(b + 0x30) = 0;
    *(int *)(b + 0x3c) = 0;
    *(int *)(b + 0x4c) &= 0xffffffcc;
    *(int *)b = 0x535488;
    return p;
}

// 0x004abe30 -- cDX8IndexBuffer's ctor, out of line (called per element by the renderer ctor). The base
// part (m_ownsData = 0) is cIndexBuffer's inline ctor; its vtable store is dead and dropped.
cDX8IndexBuffer::cDX8IndexBuffer()
{
    m_d3dBuffer = 0;
    m_i20 = 0;
    m_bit0 = 0;
    m_bit1 = 0;
    m_bit2 = 0;
    m_bit5 = 0;
    m_bit6 = 0;
}

// 0x004abe50 -- cPS2Texture's ctor, out of line like PS2 __ct__11cPS2TextureFv. The flag-halfword clear is
// cBaseTexture's inline ctor (four bitfields, one `and word ptr [eax+6],0C000h`); the two dead base
// vtable stores are dropped, as PS2 keeps them.
cPS2Texture::cPS2Texture()
{
    m_bit1 = 0;
    m_bit2 = 0;
    m_bit3 = 0;
    m_d3dTexture = 0;
    m_i98 = 0;
}

// The render/resource-manager singleton pointer @0x00549dfc. NAME IS ORACLE-ATTESTED: LR2.MAP
// carries `gpRenderer` in .sdata owned by PS2 Rendering.cpp -- this TU is its PC twin, so the ONE
// definition belongs here. It previously existed only as ~28 invented per-TU extern names
// (gRenderer / g_renderer / gAIQuadRenderer / gSkyRenderer / ...), none of them oracle-attested.
cRenderer *gpRenderer;                       // 0x00549dfc

// File-scope constant initialiser (OG 0x004dc580, 0xf bytes) -- fld [0x00536ba8] / fadd st(0),st(0) /
// fstp [0x0067bc74] / ret. 0x00536ba8 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067bc74. `fadd st(0),st(0)` is x + x, never x * 2.0f; the PC
// cannot fold it because pi is an extern const.
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders, unlike
// gpRenderer above.
// The owning .obj is settled by CONTAINMENT: this sits between two byte-DONE rows of this file,
// 0x004dc4c0 and 0x004dc590.
extern float g_pi536ba8;
extern float g_twopi67bc74;

void InitConst67bc74() { g_twopi67bc74 = g_pi536ba8 + g_pi536ba8; }

// ---------------------------------------------------------------------------------------------
#include "LightTable.h"   // the sLightTable / sLightHost views + FTOI, shared with the PS2 Lighting TU

// sLightTable::SetColour4dfec0(const float*)  (OG 0x004dfec0, 0xc5) -- MOVED HERE FROM
// src/lighting/PS2Lighting.cpp AT t1290.  Store the float colour, pack it to four bytes, and push the
// packed value to the host ONLY when it changed.  `ret 4` with ecx never reloaded = __thiscall, one
// stack argument, `this` flowing through (32b).
//
// WHY IT IS IN THIS FILE AND NOT THE LIGHTING ONE.  34j put it there because it COMPILES there and
// because its caller cAmbientLight::SetLightInfo (0x004bedb0) lives there -- but a caller does not
// determine a TU.  t1287 measured this address INSIDE this file's marker wall: the nearest TU marker
// below is 0x004dc580 (this file's own, an unnamed 0xf `fadd st,st` body) and the nearest above is
// 0x004e63a0 (World.cpp), and within that wall 0x004dfec0 is immediately bracketed by
// cRenderer::PresentAndInvalidate (0x004dfb20) and cRenderer::BuildTransformSlot (0x004e18a0), with
// 22 of the 39 bodies in the wall belonging to this file in one contiguous run.
// ⚠ THE ORACLE CANNOT CONFIRM ANY OF THAT AND NEVER WILL: this file is the DECLARED PC/DX8 twin of
// PS2 Rendering.cpp, so nothing in the wall is oracle-attested and the row's `owner` is correctly
// EMPTY -- there is no compiland to name (t1287).
//
// The five shapes 31l pinned from the bytes are all still correct and are kept:
//  (1) THE PACK ORDER IS REVERSED -- rgba[0] -> +0x2459a, [1] -> +0x24599, [2] -> +0x24598, [3] -> +0x2459b
//      -- so the dword read back at +0x24598 is [b,g,r,a], a BGRA pack. The byte offsets DESCEND with the
//      index, so they are written out individually and never as an array.
//  (2) each component goes through a named `float` temp: the product is STORED as a float, RELOADED, and
//      only then converted. Multiplying straight into the conversion folds `fmul` into `fistp`.
//  (3) the four float stores are ONE 16-byte struct assignment.
//  (4) the guard reads the PACKED value first and the cached value second, comparing cached-vs-packed.
//  (5) the dispatch is the same __stdcall function-pointer-table shape as 31f/31k, at slot 0xc8 with id
//      0x8b, reached through the member at +0x7b0.
// 0x0052f89c was read rather than assumed: `00 00 7f 43` = 255.0f.
//
// FTOI is a macro and not a function on purpose: only `__asm` DIRECTLY in the body works (the standing
// __ftol lever), and it is what makes the four float->int conversions inline `fistp` rather than
// `__ftol` calls -- 31l mistook that for a `/QIfist` requirement and excluded the body from a TU on
// the strength of it.
void sLightTable::SetColour4dfec0(const float *rgba)
{
    *(sLightVec4 *)((char *)this + 0x24578) = *(const sLightVec4 *)rgba;

    float f;
    int   i;
    f = rgba[0] * 255.0f;  FTOI(i, f);  *((unsigned char *)this + 0x2459a) = (unsigned char)i;
    f = rgba[1] * 255.0f;  FTOI(i, f);  *((unsigned char *)this + 0x24599) = (unsigned char)i;
    f = rgba[2] * 255.0f;  FTOI(i, f);  *((unsigned char *)this + 0x24598) = (unsigned char)i;
    f = rgba[3] * 255.0f;  FTOI(i, f);  *((unsigned char *)this + 0x2459b) = (unsigned char)i;

    // BOTH SIDES OF THE GUARD ARE NAMED LOCALS so the load order is the source's, not the scheduler's:
    // the OG reads the PACKED value first and the CACHED value second, then compares cached-vs-packed.
    int packed = *(int *)((char *)this + 0x24598);
    int cached = *(int *)((char *)this + 0xc7578);
    if (cached != packed) {
        *(int *)((char *)this + 0xc7578) = packed;
        sLightHost *host = *(sLightHost **)((char *)this + 0x7b0);
        host->table->SetColour(host, 0x8b, packed);
    }
}

// ============================================================================================
// cPS2Renderer::Initialise()  --  PC 0x004ac130 (0xbc5 = 3,013 code bytes, then 11 x 0x90 pad),
// __thiscall(this), ret 0. Returns 1 on success, 0 at every failure exit.
//
// NAMING -- read before renaming anything here.
//   * Oracle line LR2.MAP:14118:  `00224D00 000006BC .text cPS2Renderer::Initialise()`
//     (compiland "PS2 Renderer Setup.cpp"), PS2 0x00224d00, 1,724 B. The PC body is 3,013 B; a
//     PC/PS2 mass ratio of 1.75 is normal for this family and is NOT evidence against the pairing.
//   * On PC this is cRenderer's OWN vtable slot 0 (vtable 0x00535554, slot 0 = 0x004ac130), and
//     LR2.MAP contains NO `cRenderer::Initialise'. The coordinator refused that spelling on
//     2026-10-17 (it would mint a symbol the oracle does not contain), so the class prefix kept
//     here is the PS2-only `cPS2Renderer'. `struct cPS2Renderer' below is an EMPTY derivation of
//     this TU's cRenderer view -- identical layout, no new fields -- existing only so the method is
//     spelled the way the oracle spells it. The PC class IS cRenderer; that fact belongs in notes.
//   * The repo's descriptive PC alias for this slot is cRenderer::InitialiseD3D8
//     (src/render/Renderer.cpp: cRendererVtbl::Slot0_InitialiseD3D8). Also not oracle-named.
//   * The DX8 half of this body has NO PS2 twin (it is the PC/DX8 backend), so every DX-shaped
//     constant below is read off the PC bytes and is marked [inferred]; the PS2 twin only
//     cross-attests the platform-neutral parts (the screen-settings block, the /flag overrides).
// ============================================================================================

#include <string.h>      // memset / strcpy -- both are inlined by /O2, as they are in the OG
#include "Application.h" // cApplication::GetApp() + IsEditor() (spine vtable view, slot 5)
#include "RenderGroup.h" // cRenderGroup + sRenderGroupRec (canonical spine header)
#include "ScratchName.h" // DAT_553888 -- the shared staging name buffer

// Raw-field accessors for the cRenderer fields this initialiser touches. Deliberately offset-based:
// the TU-local `struct cRenderer' above is shared by every other golden in this file, so its layout
// is NOT edited here (a layout edit would re-flow all of them).
// CF4 yields `int', NOT DWord: a DWord view makes `(float)CF4(x)' compile to the UNSIGNED
// conversion sequence (a 64-bit zero-extend + `fild qword'), which costs an extra 8-byte scratch
// slot -- the frame grows to 0xf8 and every slot below moves. The OG uses `fild dword', so its
// fields are read as SIGNED ints here. Pointer stores through CF4 are unaffected.
#define CF4(off) (*(int            *)((char *)this + (off)))
#define CF2(off) (*(unsigned short *)((char *)this + (off)))
#define CF2S(off) (*(short            *)((char *)this + (off)))  // SIGNED read -- the queue head
                                                   //   bounds test is cmp word,4 + a SIGNED jge
                                                   //   and the index is movsx'ed from that word
#define CF1(off) (*(unsigned char  *)((char *)this + (off)))

// One slot of the pending-resource queue at this+0xc7f0c (stride 8). Written as a macro rather than a
// local pointer so the address folds into ONE `lea eax,[ebx+edx*8+0xc7f0c]' -- which is what the OG
// emits -- instead of costing a spill slot in the 0xf0-byte frame.
#define QENTRY(ix) (*(sInitQueueEntry *)((char *)this + 0xc7f0c + (ix) * 8))

// The block g_screenSize (0x0065307c) points at; 0x3c bytes. include/Camera.h models the CONSUMER
// side (sScreenSize: w/h at +0/+4, ditherEnable at +0x18); this is the PRODUCER side that
// Initialise() allocates and fills. Only the offsets this function touches carry a role name --
// no oracle line names any field of this block, so the rest are offset-named.
struct sScreenSettings {
    int   width;            // +0x00
    int   height;           // +0x04
    int   bpp;              // +0x08  the PS2 twin stores the SAME offset -> cross-attested
    int   notWindowed;      // +0x0c  = (modeFlag == 0)
    int   f10;              // +0x10
    float aspect;           // +0x14  = (float)height / (float)width -- FIDIV reads the FIELD back
    int   f18;              // +0x18
    int   f1c;              // +0x1c  == 1 -> probe the multisample types
    int   f20;              // +0x20  == 1 -> this+0x2456c = 8
    int   f24;              // +0x24
    int   f28;              // +0x28  == 1 -> hardware vertex processing allowed
    int   f2c;              // +0x2c
    int   f30;              // +0x30  == 1 -> PresentationInterval 1 (else 0x80000000)
    int   f34;              // +0x34  == 1 (with f30) -> BackBufferCount 2
    int   deviceOrdinal;    // +0x38  copy of this+0x7b4
};

// The OG never caches the settings block in a LOCAL. After the initial store it re-reads the global
// every time it needs the block: `mov reg,dword ptr [0x65307c]` at 0x004ac30c / 0x004ac341 /
// 0x004ac36b / 0x004ac4ce / 0x004ac570 / 0x004ac6af / 0x004ac75b / 0x004ac77a / 0x004ac871 -- 9
// reloads, and no stack slot in the 0xf0 frame ever holds the pointer. A local `scr` stays live
// across calls, so MSVC6 homes it in a slot: that is the second extra live dword that keeps our
// frame at sub esp,0f4h instead of the OG sub esp,0f0h.
#define SCR (*(sScreenSettings *)g_screenSize)

// TU-local view of cApplication's vtable for the THREE slots this function calls that
// include/Application.h has not pinned (11 / 32 / 36). The spine header is in flight, so they are
// pinned HERE rather than edited into it. Roles are read off the call sites -- [inferred].
struct cAppInitView {
    virtual void v00() {} virtual void v01() {} virtual void v02() {} virtual void v03() {}
    virtual void v04() {} virtual int  IsEditor() {}   // slot 5 (byte 0x14) -- pinned by the spine
    virtual void v06() {} virtual void v07() {} virtual void v08() {} virtual void v09() {}
    virtual void v10() {}
    virtual char *v11_();                              // slot 11 (byte 0x2c) [inferred] the device
                                                       //   name string, strcpy'd into DAT_0067a4ac
    virtual void v12() {} virtual void v13() {} virtual void v14() {} virtual void v15() {}
    virtual void v16() {} virtual void v17() {} virtual void v18() {} virtual void v19() {}
    virtual void v20() {} virtual void v21() {} virtual void v22() {} virtual void v23() {}
    virtual void v24() {} virtual void v25() {} virtual void v26() {} virtual void v27() {}
    virtual void v28() {} virtual void v29() {} virtual void v30() {} virtual void v31() {}
    virtual int *v32_();                               // slot 32 (byte 0x80) [inferred] the default
                                                       //   display settings -> {w, h, bpp}
    virtual void v33() {} virtual void v34() {} virtual void v35() {}
    virtual void v36_();                               // slot 36 (byte 0x90) [inferred] the
                                                       //   display-options UI, gated on "/options"
};

// Placeholder-virtual VIEW of cRenderer's own vtable, for the slots Initialise() calls on itself
// (7, 8, 9, 17, 32, 44, 46, 53, 64, 69). A SEPARATE view from cRendererVtblView above so no existing
// golden in this file can be perturbed by a signature change. Only the ten slots used here carry a
// signature; the rest are padding so each lands on its real slot index. Slot roles are read off the
// call sites only -- all [inferred].
struct cRendererInitSlots {
    virtual void v00() {}  virtual void v01() {}  virtual void v02() {}  virtual void v03() {}
    virtual void v04() {}  virtual void v05() {}  virtual void v06() {}
    virtual void v7_(int a);                        // slot 7  (byte 0x1c) [inferred] one-dword sink,
                                                    //   fed the float->int conversion of 0.0f
    virtual void v8_(int a);                        // slot 8  (byte 0x20) [inferred] fed 7, x4
    virtual void v9_();                             // slot 9  (byte 0x24) [inferred] paired w/ slot 8
    virtual void v10() {} virtual void v11() {} virtual void v12() {} virtual void v13() {}
    virtual void v14() {} virtual void v15() {} virtual void v16() {}
    virtual void *v17_(int a, int b, int c, int d); // slot 17 (byte 0x44) [inferred] (1,12000,0,1)
                                                    //   -> a vertex-buffer-like object
    virtual void v18() {} virtual void v19() {} virtual void v20() {} virtual void v21() {}
    virtual void v22() {} virtual void v23() {} virtual void v24() {} virtual void v25() {}
    virtual void v26() {} virtual void v27() {} virtual void v28() {} virtual void v29() {}
    virtual void v30() {} virtual void v31() {}
    virtual void v32_(void *group);                 // slot 32 (byte 0x80) [inferred] takes a
                                                    //   cRenderGroup by pointer
    virtual void v33() {} virtual void v34() {} virtual void v35() {} virtual void v36() {}
    virtual void v37() {} virtual void v38() {} virtual void v39() {} virtual void v40() {}
    virtual void v41() {} virtual void v42() {} virtual void v43() {}
    virtual int  v44_(int a, int b, int c, int d);  // slot 44 (byte 0xb0) [inferred] (0,0,w,h) ->
                                                    //   a viewport index, -1 = failure
    virtual void v45() {}
    virtual void v46_(int a);                       // slot 46 (byte 0xb8) [inferred] fed that index
    virtual void v47() {} virtual void v48() {} virtual void v49() {} virtual void v50() {}
    virtual void v51() {} virtual void v52() {}
    virtual void v53_(int a, void *b, int c, int d, int e, int *f, int g);
                                                    // slot 53 (byte 0xd4) [inferred] (1,tex,4,4,1,
                                                    //   &out,0) -- out param never read afterwards
    virtual void v54() {} virtual void v55() {} virtual void v56() {} virtual void v57() {}
    virtual void v58() {} virtual void v59() {} virtual void v60() {} virtual void v61() {}
    virtual void v62() {} virtual void v63() {}
    virtual void *v64_(int a, int b);               // slot 64 (byte 0x100) [inferred] (0,size) ->
                                                    //   an index-buffer-like object
    virtual void v65() {} virtual void v66() {} virtual void v67() {} virtual void v68() {}
    virtual void *v69_(void *a);                    // slot 69 (byte 0x114) [inferred] fed
                                                    //   this+0x22cd8 (the texture just loaded)
};

// The object cRenderer slot 64 returns: three vtable slots and a WORD pointer at +0x10 that the
// fill loops write quads through. Type is NOT attested -- `cInitBufView' is a placeholder.
struct cInitBufView {
    virtual void v0() {}
    virtual int  v1_(int a, int b, int c);          // slot 1 (0,size,1) -> 1 when the lock succeeded
    virtual int  v2_(int a, int b);                 // slot 2 (1,1) -> the unlock
    char _pad[0x10 - 0x04];
    unsigned short *data;                           // +0x10
};

// The object cRenderer slot 17 returns (only slot 7 is called on it). NOT attested.
struct cInitVBView {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void v4() {} virtual void v5() {} virtual void v6() {}
    virtual int  v7_(int a);                        // slot 7, called with 1
};

// The object cRenderer slot 69 returns (only slot 9 is called on it). NOT attested.
struct cInitTexObjView {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void v4() {} virtual void v5() {} virtual void v6() {} virtual void v7() {}
    virtual void v8() {}
    virtual int  v9_(void *desc);                   // slot 9, called with &desc
};
// The 0x14-byte descriptor handed to the slot-69 object's slot 9 right after the texture load.
// EVERY field here is [inferred]: no oracle line names this struct, nothing else in the image builds
// one, and the two consumers (slot 53 / slot 9) are unnamed. The names are offsets on purpose --
// there is no evidence for anything better.
struct sInitTexDesc {
    unsigned int   d00;      // +0x00  0
    unsigned int   d04;      // +0x04  0, then the address of the 0x40-byte fill buffer
    unsigned short w08;      // +0x08  0, then 4
    unsigned short w0a;      // +0x0a  0, then 4
    unsigned char  b0c;      // +0x0c  0, then 0x20
    unsigned char  b0d;      // +0x0d  1
    unsigned short w0e;      // +0x0e  a flag word -- see the uninitialised-read note below
    unsigned int   d10;      // +0x10  -1 for the LoadTexture, then 1
};

// One slot of the 4-entry queue at this+0xc7f0c (stride 8), plus its head word at +0xc7f08 and the
// bitmask at +0xc7f04. [inferred] -- nothing else in the image touches this block in this TU.
struct sInitQueueEntry {
    int            id;      // +0x00  0 on the first entry, 4 on the second
    unsigned short w04;     // +0x04  -1 on both
    unsigned char  b06;     // +0x06  0 on the first, 1 on the second
    unsigned char  b07;     // +0x07  0 on both
};

// Declared-only bindings for the OG addresses this function calls with `ecx = this'. The bodies live
// in other .objs, so every call below is a masked reloc. The member NAMES are the Ghidra
// placeholders -- nothing is invented -- and each role comment is read off THIS call site only.
struct cRendererInitThunks {
    int  FUN_004ad2c0();                                   // [inferred] adapter/backend probe; 0 = abort
    int  FUN_004ada60(int *w, int *h, int *bpp, int *hz);  // [inferred] select an adapter mode for the
                                                           //   requested (w,h,bpp,hz) and write
                                                           //   this+0x7f8 / +0x7fc / +0x804 / +0x800;
                                                           //   1 = a mode was found. May clamp the
                                                           //   request through the pointers.
    void FUN_004aebb0();                                   // [inferred] pre-CreateDevice setup
    void FUN_004acd00();                                   // [inferred] post-create setup
    int  FUN_004d8840();                                   // [inferred] 0 = abort
    void FUN_004acfb0();                                   // [inferred] gated on this+0xc7ed4 == 1
    void FUN_004ec2c0(int a);                              // [inferred] called with 1
};

struct cSub25148 { void FUN_004e1960(); };                 // sub-object at this+0x25148 [inferred]

extern void FPUSetLowPrecisionMode();                      // FUN_004e7b10. The name is
                                                           //   src/object/AppMainLoop.cpp's existing
                                                           //   one -- reused so the address keeps ONE
                                                           //   symbol instead of minting a second.
extern void FUN_004e7b30();                                // 0x004e7b30 [inferred] its sibling
extern void FUN_004b46c0(unsigned int a);                  // 0x004b46c0 [inferred] fed DAT_0067a4ec

int  CmdLine_HasArg(char *arg);                            // 0x004b4a60 (src/platform/CmdLine.cpp)
int  CmdLine_GetArgInt(char *arg);                         // 0x004b4b30 (src/platform/CmdLine.cpp)

extern HWND         DAT_0067a4a4;   // the focus window handle        [unnamed]
extern char         DAT_0067a4ac[]; // the render-device name buffer   [unnamed]
extern unsigned int DAT_0067a4ec;   // operand handed to FUN_004b46c0 [unnamed]

// The oracle-named holder. EMPTY base => the layout is exactly cRenderer's; see the NAMING block.
struct cPS2Renderer : cRenderer {
    int Initialise();                                      // 0x004ac130
};

int cPS2Renderer::Initialise()
{
    // Locals in the OG's frame order. MSVC assigns frame slots top-down in declaration order, so
    // this list IS the OG layout: 8 dwords (-4..-20), the 0x14-byte descriptor (-34), the 0x3c-byte
    // render group (-70), MEMORYSTATUS (-90), D3DDISPLAYMODE (-a0), RECT (-b0) and the 0x40-byte
    // fill buffer (-f0) -- 0xf0 bytes, exactly the OG's `sub esp,0f0h'.
    int            bpp;         // [ebp-0x04]
    int            width;       // [ebp-0x08]
    int            hz;          // [ebp-0x0c]
    int            height;      // [ebp-0x10]
    int            outParam;    // [ebp-0x14] slot-53 out param; the OG never writes it first
    int            modeFlag;    // [ebp-0x18] != 0 -> windowed (editor, or "/windowed")
    int            intScratch;  // [ebp-0x1c] the FILD / FISTP operand
    int            notWindowed; // [ebp-0x20] ALSO the float-0.0 the FTOI reads: see below
    sInitTexDesc   desc;        // [ebp-0x34]
    char           rgRaw[0x3c]; // [ebp-0x70] a cRenderGroup -- deliberately NOT declared as one
    MEMORYSTATUS   ms;          // [ebp-0x90]
    D3DDISPLAYMODE dm;          // [ebp-0xa0]
    RECT           rc;          // [ebp-0xb0]
    char           fillBuf[0x40];  // [ebp-0xf0]

    cRendererInitThunks *th = (cRendererInitThunks *)this;
    cRendererInitSlots  *vt = (cRendererInitSlots  *)this;
    // The OG does NOT cache the cApplication pointer: it re-enters GetApp() at every use site.
    // Measured: "call 0x0049a760" appears 6x in this body, at 0x004ac13e / 0x004ac1f2 / 0x004ac2e3 /
    // 0x004ac35c / 0x004ac4b8 / 0x004ac5aa, each one immediately feeding a vtable dispatch. A cached
    // local keeps the pointer live across calls, so MSVC6 homes it in a stack slot; that homed dword
    // is the extra live object the OG does not have, and it is what pushed our frame from the OG's
    // sub esp,0f0h to sub esp,0f4h (evidence packet s10(d): frame map + liveness windows).
#define APP() ((cAppInitView *)cApplication::GetApp())
    int          *def = APP()->v32_();        // app vtable slot 32 -> the default settings block
    int           dev;
    int           n;
    int           i;
    sScreenSettings *scr;
    D3DPRESENT_PARAMETERS *pp = (D3DPRESENT_PARAMETERS *)((char *)this + 0x7b8);
    cRenderGroup *rg = (cRenderGroup *)rgRaw;
    width  = def[0];                                        // 0x004ac1a4
    height = def[1];
    bpp    = def[2];
    hz     = 60;
    CF4(0x7b4) = -1;                                        // no device ordinal requested yet

    // Total physical RAM. MEMORYSTATUS (not the EX form): dwTotalPhys is the DWORD at +8, which is
    // the offset the OG reads, and sizeof is the 0x20 it zeroes.
    // Total physical RAM -- the OG zeroes the 0x20-byte MEMORYSTATUS with the fill macro.
    // The OG's fill is the game's own memset MACRO expansion -- the generic guarded form (size in edx,
    // value broadcast, dst homed to a stack slot and reloaded, jecxz/jz-guarded rep stosd + rep stosb).
    // /O2's memset INTRINSIC refuses to emit this for a constant size (it takes the constant-count fast
    // path: `mov ecx,N/4 / rep stosd'), so the expansion is spelled the way src/dinput/DInput.cpp:337-362
    // already spells the same macro -- that TU hit the identical floor and solved it with hand asm.
    void *pMs = &ms;
    __asm {
        mov edx, 32
        mov eax, 0
        mov ecx, edx
        mov edi, pMs
        shr ecx, 2
        jecxz f1d
        rep stosd
    f1d:
        mov ecx, edx
        and ecx, 3
        jz  f1b
        rep stosb
    f1b:
    }

    GlobalMemoryStatus(&ms);                                // kernel32, via the IAT
    CF4(0x81c) = ms.dwTotalPhys;

    // The shared display-settings block. The PS2 twin performs the SAME ten stores into its
    // gpScreenSettings, which is what makes these offsets (not the values) cross-attested.
    scr = (sScreenSettings *)operator new(0x3c);            // 0x004ac1cc
    if (scr != 0) {
        scr->f10 = 0;  scr->f18 = 1;  scr->f1c = 0;  scr->f20 = 1;  scr->f24 = 1;
        scr->f28 = 1;  scr->f2c = 0;  scr->f30 = 1;  scr->f34 = 0;  scr->deviceOrdinal = 0;
        g_screenSize = (sScreenSize *)scr;
    } else {
        g_screenSize = 0;
    }

    strcpy(DAT_0067a4ac, APP()->v11_());                    // 0x004ac1f2 the device/title name

    // Command-line overrides. The eight literals were read out of the retail image at 0x00549e38..
    // 0x00549e80 (not guessed): /options /windowed /wireframe /device /hz /bpp /height /width.
    if (CmdLine_HasArg("/width"))  width  = CmdLine_GetArgInt("/width");
    if (CmdLine_HasArg("/height")) height = CmdLine_GetArgInt("/height");
    if (CmdLine_HasArg("/bpp"))    bpp    = CmdLine_GetArgInt("/bpp");
    if (CmdLine_HasArg("/hz"))     hz     = CmdLine_GetArgInt("/hz");
    if (CmdLine_HasArg("/device")) CF4(0x7b4) = CmdLine_GetArgInt("/device");
    if (CmdLine_HasArg("/wireframe")) CF4(0xc626c) = 2;     // the D3DRS 8 value FlushRenderStates uses

    // modeFlag: the editor is ALWAYS windowed; otherwise "/windowed" decides. 0x004ac2e3
    modeFlag = (APP()->IsEditor() != 0) ? 1 : CmdLine_HasArg("/windowed");

    SCR.width       = width;                               // 0x004ac309
    SCR.bpp         = bpp;
    SCR.height      = height;
    notWindowed      = (modeFlag == 0);
    SCR.notWindowed = notWindowed;
    // The divisor is the FIELD, not the local -- the OG's FIDIV reads [scr+0] back after storing it.
    SCR.aspect      = (float)height / (float)SCR.width;
    SCR.deviceOrdinal = CF4(0x7b4);

    if (CmdLine_HasArg("/options")) APP()->v36_();           // 0x004ac350 the options dialog

    CF4(0x2456c) = (SCR.f20 == 1) ? 8 : 0;                 // 0x004ac39b [inferred] an 8/0 selector
    FUN_004b46c0(DAT_0067a4ec);                             // 0x004ac3ab
    if (modeFlag == 0) ShowCursor(0);                       // 0x004ac3b8
    FUN_004e7b30();                                         // 0x004ac3bd
    FPUSetLowPrecisionMode();                               // 0x004ac3c2

    pD3D = Direct3DCreate8(0x78);                           // 0x004ac3cc  D3D_SDK_VERSION
    // ONE shared failure exit. Measured: the OG body has exactly TWO `ret` (0x004ac6a3 and
    // 0x004accf4) and EIGHT branches into a single early-exit block at 0x004ac69b (from
    // 0x004ac3b7 / 0x004ac3c6 / 0x004ac3d5 / 0x004ac558 / 0x004ac811 / 0x004ac865 / 0x004ac8fb
    // and 0x004ac934 -- the last two jump BACKWARD to it). Nine separate `return 0;` statements
    // instead make MSVC6 /O2 emit nine copies of the `pop edi; pop esi; pop ebx; mov esp,ebp;
    // pop ebp; ret` epilogue: 9x6 = 54 instructions against the OG's 6, which is the whole
    // 929-vs-880 instruction surplus. Funnelling reproduces the OG shape (goto is already the
    // idiom used by `created:` below).
    if (pD3D == 0) goto fail;
    if (th->FUN_004ad2c0() == 0) goto fail;                  // 0x004ac3de

    n = (int)CF4(0x38d4);                                   // 0x004ac3e9  adapter count
    if (n < 1) goto fail;

    // Pick the adapter: the first entry whose caps bit 0x10000 is set, wrapping to 0 when none is;
    // a /device override wins when it is in range. The caps live at element +0x420 of a 1240-byte
    // stride, i.e. the array at this+0xc84 IS the array at this+0x864 offset by +0x420 -- one array
    // of 1240-byte render objects, scanned through its caps word.
    for (i = 0; i < n; i++) {
        if (*(unsigned int *)((char *)this + 0xc84 + (unsigned)i * 1240) & 0x10000) break;
    }
    if (i == n) i = 0;
    dev = (int)CF4(0x7b4);
    if (dev != -1 && dev < n) i = dev;
    CF4(0x7b4) = i;
    pCurObject = (cRenderObjectView *)((char *)this + 0x864 + (unsigned)i * 1240);   // 0x004ac443

    if (modeFlag == 1) {
        // ---- windowed: take the desktop mode, then the client rect of the focus window ----
        pD3D->GetAdapterDisplayMode(0, &dm);                // 0x004ac451  slot 8
        width  = (int)dm.Width;
        height = (int)dm.Height;
        bpp    = (int)GetFormatBitDepth(dm.Format);
        hz     = (int)dm.RefreshRate;
        th->FUN_004ada60(&width, &height, &bpp, &hz);      // 0x004ac48e  result discarded here
        GetClientRect(DAT_0067a4a4, &rc);                   // 0x004ac4a5
        CF4(0x7f8) = (int)rc.right;
        CF4(0x7fc) = (int)rc.bottom;
        if (APP()->IsEditor() == 0) {                         // 0x004ac4c4
            SCR.width       = rc.right;
            SCR.height      = rc.bottom;
            SCR.bpp         = bpp;
            SCR.notWindowed = 0;
            SCR.aspect      = (float)rc.bottom / (float)SCR.width;
        }
        pCurObject->adapter = 0;                            // 0x004ac509  windowed is always adapter 0
    } else {
        // ---- fullscreen: ask for the mode, then retry with hz free, then with 16bpp too ----
        if (th->FUN_004ada60(&width, &height, &bpp, &hz) == 1) goto mode_chosen;   // 0x004ac515
        hz = 0;
        if (th->FUN_004ada60(&width, &height, &bpp, &hz) == 1) goto mode_chosen;   // 0x004ac537
        bpp = 0x10;
        if (th->FUN_004ada60(&width, &height, &bpp, &hz) != 1) goto fail;           // 0x004ac559
    }

mode_chosen:
    // Behaviour flags: hardware+pure vertex processing when the object's caps word says so AND the
    // settings block allows it, software otherwise; +4 (multithreaded) for the editor. 0x004ac55e
    if (pCurObject->caps420 & 0x10000) {
        if (SCR.f28 == 1) {
            CF4(0x7f0) = 0x40;                              // D3DCREATE_HARDWARE_VERTEXPROCESSING
            if (pCurObject->caps420 & 0x100000)
                CF4(0x7f0) = 0x50;                          // | D3DCREATE_PUREDEVICE
        } else {
            CF4(0x7f0) = 0x20;                              // D3DCREATE_SOFTWARE_VERTEXPROCESSING
        }
    } else {
        CF4(0x7f0) = 0x20;
    }
    if (APP()->IsEditor()) CF4(0x7f0) |= 4;                   // D3DCREATE_MULTITHREADED

    // Zero the D3DPRESENT_PARAMETERS embedded at this+0x7b8 (0x34 = the DX8.0 sizeof).
    // The OG's fill is the game's own memset MACRO expansion -- the generic guarded form (size in edx,
    // value broadcast, dst homed to a stack slot and reloaded, jecxz/jz-guarded rep stosd + rep stosb).
    // /O2's memset INTRINSIC refuses to emit this for a constant size (it takes the constant-count fast
    // path: `mov ecx,N/4 / rep stosd'), so the expansion is spelled the way src/dinput/DInput.cpp:337-362
    // already spells the same macro -- that TU hit the identical floor and solved it with hand asm.
    void *pPp;                                  // declared un-initialized so the `goto fail'
                                                   //   funnel does not skip an initialization
    pPp = pp;
    __asm {
        mov edx, 52
        mov eax, 0
        mov ecx, edx
        mov edi, pPp
        shr ecx, 2
        jecxz f2d
        rep stosd
    f2d:
        mov ecx, edx
        and ecx, 3
        jz  f2b
        rep stosb
    f2b:
    }

    pp->Windowed               = modeFlag;
    pp->EnableAutoDepthStencil = 1;
    pp->hDeviceWindow          = DAT_0067a4a4;
    pp->SwapEffect             = D3DSWAPEFFECT_DISCARD;     // 1
    pp->BackBufferFormat       = (D3DFORMAT)CF4(0x804);
    pp->MultiSampleType        = (D3DMULTISAMPLE_TYPE)0;
    pp->BackBufferWidth        = CF4(0x7f8);
    pp->BackBufferHeight       = CF4(0x7fc);

    th->FUN_004aebb0();                                     // 0x004ac625

    if (modeFlag == 1) {
        CF4(0x7f4) = 0;                                     // windowed flag for the rest of the engine
        pp->BackBufferCount = 1;
        g_hr = pD3D->CreateDevice(pCurObject->adapter, D3DDEVTYPE_HAL, DAT_0067a4a4,
                                  CF4(0x7f0), pp, &pDevice);   // 0x004ac654  slot 15
        if (g_hr == 0) goto created;
fail:
        // ONE shared failure exit, AT THE OG'S OWN POSITION. Measured: the OG body has exactly
        // two ret (0x004ac6a3 and 0x004accf4); its return-0 block is at 0x004ac69b, immediately
        // after this windowed-CreateDevice guard, reached HERE by fall-through and by EIGHT
        // branches from 0x004ac3b7 / 3c6 / 3d5 / 558 / 811 / 865 / 8fb / 934. Nine inline
        // return 0 statements make MSVC6 /O2 emit nine copies of the epilogue (54 insns vs 6).
        // With the label at the END of the function instead, MSVC picks a different canonical
        // block and tail-DUPLICATES one copy at this fall-through site: measured 888 insns and
        // THREE ret (2 return-0 blocks) vs the OG 880 and TWO. Here the label is fall-through
        // reachable ONLY from the failing guard above, so it cannot turn the success path into
        // an early return 0 (the earlier mid-body attempt that deleted 3 of the 77 calls was in
        // UNGUARDED straight-line code).
        return 0;
    }

    // ---- fullscreen ----
    CF4(0x7f4) = 1;                                         // 0x004ac663
    if (SCR.f1c == 1) {                                    // 0x004ac671  multisampling wanted
        // Three UNROLLED probes (2, 3, 4) -- not a loop: each success stores and leaves. 0x004ac68b
        if (pD3D->CheckDeviceMultiSampleType(pCurObject->adapter, D3DDEVTYPE_HAL,
                (D3DFORMAT)CF4(0x804), modeFlag, (D3DMULTISAMPLE_TYPE)2) == 0) {
            pp->MultiSampleType = (D3DMULTISAMPLE_TYPE)2;
        } else if (pD3D->CheckDeviceMultiSampleType(pCurObject->adapter, D3DDEVTYPE_HAL,
                (D3DFORMAT)CF4(0x804), modeFlag, (D3DMULTISAMPLE_TYPE)3) == 0) {
            pp->MultiSampleType = (D3DMULTISAMPLE_TYPE)3;
        } else if (pD3D->CheckDeviceMultiSampleType(pCurObject->adapter, D3DDEVTYPE_HAL,
                (D3DFORMAT)CF4(0x804), modeFlag, (D3DMULTISAMPLE_TYPE)4) == 0) {
            pp->MultiSampleType = (D3DMULTISAMPLE_TYPE)4;
        }
    }
    pp->FullScreen_RefreshRateInHz = CF4(0x800);             // 0x004ac722
    pp->FullScreen_PresentationInterval = (SCR.f30 == 1) ? 1u : 0x80000000u;   // 0x004ac728  D3DPRESENT_INTERVAL_*
    pp->BackBufferCount = (SCR.f34 == 1 && SCR.f30 == 1) ? 2 : 1;  // 0x004ac745

    g_hr = pD3D->CreateDevice(pCurObject->adapter, D3DDEVTYPE_HAL, DAT_0067a4a4,
                              CF4(0x7f0), pp, &pDevice);    // 0x004ac768
    if (g_hr == 0) goto created;

    // ---- CreateDevice failed: fall back to 640x480x16 @ any refresh, once more ----  0x004ac776
    width  = 640;
    height = 480;
    bpp    = 0x10;
    hz     = 0;
    if (th->FUN_004ada60(&width, &height, &bpp, &hz) != 1) goto fail;
    pp->BackBufferHeight = CF4(0x7fc);
    pp->BackBufferWidth  = CF4(0x7f8);
    pp->BackBufferFormat = (D3DFORMAT)CF4(0x804);
    g_hr = pD3D->CreateDevice(pCurObject->adapter, D3DDEVTYPE_HAL, DAT_0067a4a4,
                              CF4(0x7f0), pp, &pDevice);    // 0x004ac7cc
    if (g_hr != 0) goto fail;

    // the settings block now reports what was ACTUALLY created
    SCR.width       = CF4(0x7f8);                          // 0x004ac7e0
    SCR.height      = CF4(0x7fc);
    SCR.bpp         = bpp;                                 // the local, not the cached field
    SCR.notWindowed = notWindowed;                         // the value saved back at 0x004ac32f
    SCR.aspect      = (float)CF4(0x7fc) / (float)SCR.width;

created:
    CF4(0x814) = (int)pDevice->GetAvailableTextureMem();     // 0x004ac898  device slot 4
    // Zero the four 0x14-stride records at this+0x73c (0x40 = 64 of the 4*0x14 = 80 block).
    // The OG's fill is the game's own memset MACRO expansion -- the generic guarded form (size in edx,
    // value broadcast, dst homed to a stack slot and reloaded, jecxz/jz-guarded rep stosd + rep stosb).
    // /O2's memset INTRINSIC refuses to emit this for a constant size (it takes the constant-count fast
    // path: `mov ecx,N/4 / rep stosd'), so the expansion is spelled the way src/dinput/DInput.cpp:337-362
    // already spells the same macro -- that TU hit the identical floor and solved it with hand asm.
    void *pRec;
    pRec = (char *)this + 0x73c;
    __asm {
        mov edx, 64
        mov eax, 0
        mov ecx, edx
        mov edi, pRec
        shr ecx, 2
        jecxz f3d
        rep stosd
    f3d:
        mov ecx, edx
        and ecx, 3
        jz  f3b
        rep stosb
    f3b:
    }

    *(float *)((char *)this + 0x73c) = 1.0f;
    *(float *)((char *)this + 0x750) = 1.0f;
    *(float *)((char *)this + 0x764) = 1.0f;
    *(float *)((char *)this + 0x778) = 1.0f;
    th->FUN_004acd00();                                     // 0x004ac8d0
    if (th->FUN_004d8840() == 0) goto fail;                  // 0x004ac8d8

    i = vt->v44_(0, 0, (int)CF4(0x7f8), (int)CF4(0x7fc));   // 0x004ac8e7  make the default viewport
    CF4(0x24520) = (unsigned int)i;
    if (i == -1) goto fail;
    vt->v46_(i);                                            // 0x004ac911  select it
    FlushRenderStates();                                    // 0x004ac916  this TU, 0x004adba0

    // float 0.0f -> int, then four identical byte writes and one dword read-back. The OG reuses the
    // [ebp-20] slot for the float and the [ebp-18] slot (dead by now) for the four bytes, so BOTH
    // are written through the locals that own those slots -- that is what makes the field
    // displacements come out as [ebp-1Ch] / [ebp-15h..18h] like the OG's.
    notWindowed = 0;
    FTOI(intScratch, dword ptr [notWindowed]);
    {
        unsigned char *packed = (unsigned char *)&modeFlag + 3;      // [ebp-15h] .. [ebp-18h]
        packed[ 0] = (unsigned char)intScratch;
        packed[-1] = (unsigned char)intScratch;
        packed[-2] = (unsigned char)intScratch;
        packed[-3] = (unsigned char)intScratch;
        vt->v7_(*(int *)(packed - 3));                      // 0x004ac954  the dword at [ebp-18h]
    }
    ((cSub25148 *)((char *)this + 0x25148))->FUN_004e1960(); // 0x004ac95a
    FlushRenderStates();                                    // 0x004ac962
    // 0x1f has NO name in the DX8 D3DRENDERSTATETYPE enum (the enum skips 31) -- literal on purpose.
    pDevice->SetRenderState((D3DRENDERSTATETYPE)0x1f, 1);   // 0x004ac967  device slot 46
    pDevice->SetRenderState((D3DRENDERSTATETYPE)0x1f, 0);   // 0x004ac97a
    for (i = 4; i != 0; i--) {                              // 0x004ac988
        vt->v8_(7);
        vt->v9_();
    }

    // 0x004ac9bb. The flag word is modified from a FOUR-BYTE read of STACK GARBAGE: [ebp-26h] covers
    // w0e AND the low half of d10, and d10 is only written at 0x004ac9f8 -- i.e. AFTER this read. The
    // OG really does mask/or bits of uninitialised memory here; it is reproduced because the result
    // is stored back into w0e, which the slot-9 consumer reads. (Only bits 8..15 of the garbage
    // survive the first mask, so the value is stable for a given caller frame, not random per run.)
    unsigned int flagBits;
    flagBits = *(unsigned int *)&desc.w0e;
    flagBits &= 0xff00;
    desc.d00 = 0;
    desc.d04 = 0;
    desc.w08 = 0;
    desc.w0a = 0;
    desc.b0c = 0;
    desc.b0d = 1;
    flagBits |= 0x100;
    flagBits &= ~0x200u;
    flagBits |= 0x400;
    *(unsigned short *)&desc.w0e = (unsigned short)flagBits;
    desc.d10 = -1;
    void *tex;
    tex = (void *)LoadTexture(DAT_553888, 0, -1, 0, 1);   // 0x004c0b70 (cRenderer method)
    CF4(0x22cd8) = (unsigned int)tex;                       // 0x004aca2a
    vt->v53_(1, tex, 4, 4, 1, &outParam, 0);                // 0x004aca41

    desc.w0e &= 0xfe00;                                     // 0x004aca46
    desc.d04 = (unsigned int)fillBuf;                       // 0x004aca5b  the pixel data follows
    desc.w08 = 4;
    desc.w0a = 4;
    desc.b0c = 0x20;
    desc.d10 = 1;
    // Fill the 0x40-byte staging texture with 0xff (the value is BROADCAST from a byte here,
    //   unlike the three zero-fills above -- the OG's macro does the shl/or chain when the value
    //   is not a literal 0).
    // The OG's fill is the game's own memset MACRO expansion -- the generic guarded form (size in edx,
    // value broadcast, dst homed to a stack slot and reloaded, jecxz/jz-guarded rep stosd + rep stosb).
    // /O2's memset INTRINSIC refuses to emit this for a constant size (it takes the constant-count fast
    // path: `mov ecx,N/4 / rep stosd'), so the expansion is spelled the way src/dinput/DInput.cpp:337-362
    // already spells the same macro -- that TU hit the identical floor and solved it with hand asm.
    void *pFill;
    pFill = fillBuf;
    __asm {
        mov edx, 64
        mov ecx, -1
        and ecx, 0ffh
        mov eax, ecx
        shl ecx, 8
        or  eax, ecx
        shl ecx, 8
        or  eax, ecx
        shl ecx, 8
        or  eax, ecx
        mov ecx, edx
        mov edi, pFill
        shr ecx, 2
        jecxz f4d
        rep stosd
    f4d:
        mov ecx, edx
        and ecx, 3
        jz  f4b
        rep stosb
    f4b:
    }

    cInitTexObjView *texObj;
    texObj = (cInitTexObjView *)vt->v69_((void *)CF4(0x22cd8));  // 0x004aca85
    texObj->v9_(&desc);                                     // 0x004aca91

    cInitVBView *vb;
    vb = (cInitVBView *)vt->v17_(1, 12000, 0, 1);      // 0x004aca9c
    CF4(0xc7eec) = (unsigned int)vb;
    vb->v7_(1);                                             // 0x004acaa9

    cInitBufView *ib;
    ib = (cInitBufView *)vt->v64_(0, 18000);          // 0x004acab7
    CF4(0xc7ef0) = (unsigned int)ib;
    if (ib->v1_(0, 18000, 1) == 1) {                        // 0x004acac6  lock
        unsigned short *w = ib->data;                       // +0x10
        for (i = 0; i < 3000; i++) {                        // 3000 quads, 6 indices each
            *w++ = (unsigned short)(i * 4);
            *w++ = (unsigned short)(i * 4 + 1);
            *w++ = (unsigned short)(i * 4 + 2);
            *w++ = (unsigned short)(i * 4 + 1);
            *w++ = (unsigned short)(i * 4 + 3);
            *w++ = (unsigned short)(i * 4 + 2);
        }
        ib->v2_(1, 1);                                      // 0x004acb20  unlock
    }

    cInitBufView *ib2;
    ib2 = (cInitBufView *)vt->v64_(0, 0xc00);         // 0x004acb2e
    CF4(0xc7efc) = (unsigned int)ib2;
    if (ib2->v1_(0, 0xc00, 1) == 1) {
        unsigned short *w2 = ib2->data;
        for (i = 0; i < 512; i++) {                         // 512 quads, same pattern
            *w2++ = (unsigned short)(i * 4);
            *w2++ = (unsigned short)(i * 4 + 1);
            *w2++ = (unsigned short)(i * 4 + 2);
            *w2++ = (unsigned short)(i * 4 + 1);
            *w2++ = (unsigned short)(i * 4 + 3);
            *w2++ = (unsigned short)(i * 4 + 2);
        }
        ib2->v2_(1, 1);
    }
    th->FUN_004ec2c0(1);                                    // 0x004acb9c

    // ---- 0x004acb9e: the two-entry "pending resource" queue at this+0xc7f04 / +0xc7f08 / +0xc7f0c --
    // [inferred] A 4-entry ring of sInitQueueEntry (stride 8) with a WORD head at +0xc7f08 and a dirty
    // bitmask at +0xc7f04. No oracle line names any of it, and nothing else in THIS TU touches it, so
    // every name here stays descriptive. Two entries are pushed (ids 0 and 4) and a marker byte at
    // +0xc7f0b is set to 2.
    // The OG's bounds test is a 16-BIT compare (`cmp cx,4' + a signed jge) whose index is then
    // `movsx'ed from that same word -- so the head is read as a WORD and never widened. CF2 everywhere
    // is what reproduces that; a DWord read would emit movzx+cmp and cost two skeleton slots.
    CF4(0xc7f04) = 0;                                        // 0x004acba2  clear the bitmask
    CF2(0xc7f08) = 0;                                        // 0x004acbae  rewind the head
    CF1(0xc7f0b) = 2;                                        // 0x004acbb7  TODO value from the masked
                                                             //   immediate in the OG dump
    if (CF2S(0xc7f08) < 4) {                                 // 0x004acbb3  first push, id 0
        int qIdx = CF2S(0xc7f08);
        CF2(0xc7f08) = (unsigned short)(qIdx + 1);           // 0x004acbc3  head++ BEFORE the slot write
        QENTRY(qIdx).id  = 0;
        QENTRY(qIdx).w04 = (unsigned short)-1;
        QENTRY(qIdx).b06 = 0;
        QENTRY(qIdx).b07 = 0;
        CF4(0xc7f04) |= 1;                                   // 0x004acbe5
    }
    if (CF2S(0xc7f08) < 4) {                                 // 0x004acbea  second push, id 4
        int qIdx = CF2S(0xc7f08);
        CF2(0xc7f08) = (unsigned short)(qIdx + 1);           // 0x004acc00
        QENTRY(qIdx).id  = 4;
        QENTRY(qIdx).w04 = (unsigned short)-1;
        QENTRY(qIdx).b06 = 1;
        QENTRY(qIdx).b07 = 0;
        CF4(0xc7f04) |= 0x10;                                // 0x004acc08  the OG folds this to or al,16
    }

    // ---- 0x004acc0e: a cRenderGroup built on the stack and handed to cRenderer slot 32 -----------
    // This block IS the INLINE BODY of cRenderGroup::cRenderGroup. include/RenderGroup.h:36-49 records
    // why the ctor cannot be spelled here: the spine DECLARES it with no body, so `cRenderGroup rg;'
    // compiles to a CALL the OG does not have (the OG inlines it -- that ctor is the out-of-line copy
    // at 0x004a8e70). rgRaw is therefore 0x3c raw bytes and the field stores are written out. The
    // destructor IS called (0x004accd0), which is what a real local would have done at the scope exit.
    rg->f0 = 0;   rg->f2 = 0;   rg->f4 = 0;   rg->f6 = 0;    // 0x004acc0e..0x004acc1d  four WORD stores
    rg->f8 = 0;   rg->fc = 0;   rg->f10 = 0;                 // 0x004acc20..0x004acc2a  three DWORDs
    rg->f1a = 0;                                             // 0x004acc2d
    sRenderGroupRec *rec;
    rec = rg->recs;                         // 0x004acc31  the loop walks a POINTER and
    for (i = 0; i < 4; i++) {                                //   counts down -- 0x004acc36..0x004acc4c
        rec->handle = -1;                                    //   lea/mov ecx,4 + add eax,8 + dec/jnz,
        rec->flags  = 0xffff;                                //   with the base register aimed at +6 so
        rec->b6     = 0xf;                                   //   the two byte stores stay 3 bytes long.
        rec->b7     = 3;
        rec++;
    }
    rg->f1b = 1;                                             // 0x004acc52
    rg->f18 = 1;                                             // 0x004acc59
    rg->recs[0].handle = 0;                                  // 0x004acc5c  slot 0 of the just-built
    rg->recs[0].flags  = 0;                                  //   record set is then overwritten
    rg->recs[0].b6     = 0;
    rg->recs[0].b7     = 0;
    rg->f14 = 1;                                             // 0x004acc70
    vt->v32_(rg);                                            // 0x004acc75  call [edx+128], ecx = this
    if (CF4(0xc7ed4) == 1) th->FUN_004acfb0();                // 0x004acc7b  [inferred] one-shot notify
    rg->~cRenderGroup();                                      // 0x004accd0  direct thiscall (non-virtual)

    return 1;
}


// ---- KNOWN RESIDUALS vs the OG (measured 2026-10-17, base backend, /nologo /c /O2 /Gd /Gy- /GF- /Zl) --
// Body: 915 instructions ours vs 880 OG; exact-skeleton-line multiset overlap 54.2% of the OG. The
// harness's LCS never re-aligns after instruction #2 (`sub esp,240' OG vs 244 ours), so the printed
// skeleton similarity (32.9%) is a PHASE-SHIFT ARTIFACT, not a claim that two thirds of the body is
// wrong -- control-flow similarity is 85.8% and, e.g., the first fill site matches 13 instructions
// 1:1. Everything below is a toolchain floor, not a logic gap, and each is listed with its evidence.
//
//  1. STACK-SLOT LAYOUT (the dominant one). The OG's frame is 0xf0 and its slot order is exactly its
//     declaration order (locals -4..-32, desc -52, cRenderGroup -112, MEMORYSTATUS -144,
//     D3DDISPLAYMODE -160, RECT -176, fill buffer -240). Ours is 0xf8 and MSVC put `outParam' at -56
//     instead of -20, which pushes the cRenderGroup/MEMORYSTATUS/RECT blocks down by 34/36/36. Tried
//     and REJECTED by measurement: initialising outParam (=0 and =-1) to pin its slot, a hoisted
//     `int *pOut = &outParam', reordering the declarations, and all five compile back-ends. MSVC 6
//     hands out stack slots by liveness, not by declaration, and this function's live set is not the
//     OG's (its modeFlag/notWindowed/intScratch live in REGISTERS -- its -24/-28/-32 are compiler
//     temps: a memset-dest homing slot, the FILD/FISTP temp and the float-0.0 temp -- which is why the
//     OG fits in 0xf0 with eight int slots and we do not). Reproducing it would need the OG's exact
//     source shape for those three values, which the bytes do not determine. Per AGENTS.md this is the
//     "pack does not help => deep allocation floor" class: base/sp5/rtm give identical output (32.9%),
//     pack/pack5/sp5fe-pack are worse (14.2%, diverging at the prologue).
//  2. The four fill sites are NOT residual: they are the game's own guarded memset-macro expansion and
//     are reproduced 1:1 (see the asm blocks above; same spelling as src/dinput/DInput.cpp:337-362).
//     The /O2 memset INTRINSIC cannot be talked into emitting this shape -- the constant-count fast
//     path is what it always takes -- so this is a documented asm exception, not casual asm.
//  3. The render-state flag chain at 0x004ac9bb: the OG keeps `and eax,0ff00h / or ah,1 / and ax,0fdffh
//     / or ah,4'; /O2 folds a plain mask chain into `and ecx,0fd00h / or ch,5' (~3 instructions). Left
//     as the source-level spelling because the folded form is what the source means.
//  4. Unattested and therefore NOT claimed: the object types behind cRenderer vtable slots 17/64/69,
//     every FUN_ callee, DAT_0067a4a4 / DAT_0067a4ac / DAT_0067a4ec, render state 0x1f (no DX8 enum
//     name -- the enum skips 31), the semantics of the deliberate uninitialised 4-byte read of
//     desc.w0e, and the immediates carried off the masked disassembly (this+0x7b4=-1, 0x7f0 = 0x20 /
//     0x40 / 0x50, the 0x7c8 multisample probes 2/3/4, 0x7c4, 0x7f4, 0xc626c=2, 0xc7f0b=2, the caps
//     mask 0x10000 and the queue-entry ids 0/4).
