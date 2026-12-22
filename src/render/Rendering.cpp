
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
// 0x4ae9d0 / 0x4aeac0 / 0x4aeaf0 / 0x4aeb10 were in DInput.cpp as DirectInput wrappers until 21.12.2026. They are this
// .obj's surface helpers: it runs from the start-up code 0x4ab430 to DirectInput's own at 0x4aecb0, the callers of the
// last three (0x4d94c2..0x4dbf32) pass the renderer in ecx, and vtable slots 9/10/8 with 4/1/2 arguments are
// IDirect3DSurface8::LockRect / UnlockRect / GetDesc.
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
//   cPS2Renderer::SetRenderState        FUN_004adfe0 (OG 0x004adfe0, 0x2a)  device slot 50
//   cPS2Renderer::SetTextureStageState  FUN_004ae310 (OG 0x004ae310, 0x42)  device slot 63
// ============================================================================================

#include "FMemcpy.h"   // fmemcpy -- the OG copies with the jecxz-guarded rep movsd/movsb helper
#include "FMemset.h"   // fmemset -- the engine's fast fill
#include "FMemclear.h" // fmemclear -- the zero-fill twin (GetScreenResolution)
#include <windows.h>
#include <d3d8.h>
#include <string.h>
#include <math.h>
#include "Texture.h"   // cPS2Texture -- the element type of the renderer's 800-entry texture array

#include "PS2Renderer.h"
#include "Maths.h"

int g_hr; // 0x00653078


// Layout guards for the fields split out of padding 2026-11-30 (negative array size = VC6 static assert).
typedef char _chk_rnd_pool[(sizeof(cPS2Texture) == 0xa0) ? 1 : -1];
typedef char _chk_rnd_ib[(sizeof(cPS2PrimitiveBuffer) == 0x30) ? 1 : -1];
typedef char _chk_rnd_xform[(sizeof(sXformSlot) == 0x44) ? 1 : -1];
#include <stddef.h>   // offsetof (header-only; the guards below emit no code)
#include "Rendering.h"
#include "MathsConstants.h"   // TWO_PI: start-up code 0x004dc580 -> 0x0067bc74
#define RND_AT(m, off) typedef char _chk_rnd_##m[(offsetof(cPS2Renderer, m) == (off)) ? 1 : -1]
RND_AT(transforms, 0x53c);
RND_AT(adapterInfo, 0x864);   RND_AT(adapterCount, 0x38d4);
RND_AT(viewportMin, 0x78c); RND_AT(viewportHalfSize, 0x7a4);
RND_AT(pD3D, 0x7ac);          RND_AT(field_7ec, 0x7ec);     RND_AT(field_7f0, 0x7f0);
RND_AT(field_810, 0x810);     RND_AT(pCurObject, 0x820);    RND_AT(resourcePool, 0x38d8);
RND_AT(stageTexPool, 0x22cd8); RND_AT(viewports, 0x24360); RND_AT(field_24570, 0x24570);
RND_AT(field_24598, 0x24598); RND_AT(performance, 0x245e8); RND_AT(counterC6268, 0xc6268);
RND_AT(indexBuffers, 0x8b3e8); RND_AT(field_c626c, 0xc626c); RND_AT(colorOverrideOn, 0xc6274); RND_AT(blendOverrideMode, 0xc628c);
RND_AT(globalLightDirection, 0xc7094); RND_AT(xformSlots, 0xc70a4); RND_AT(rsShadow, 0xc734c);
RND_AT(tssShadow, 0xc7624);   RND_AT(field_c7a2c, 0xc7a2c); RND_AT(field_c7eec, 0xc7eec);
#undef RND_AT

#include "VertexBuffers.h"   // gDirectVertexAccess @0x00653010 (SetDirectAccess)
#include "Camera.h"   // g_screenSize @0x0065307c -- the display-settings block

// FUN_004adfe0 -- write-through render-state cache: skip the device call when the shadow already
// holds `value`. D3DRS enum indexes rsShadow directly. `inline` so callers (SetFogRange /
// EnableDepthBuffer) reproduce the OG's inlined store-then-load schedule. In the OG this method is
// ALSO emitted standalone (FUN_004adfe0) because non-inlined callers exist in other TUs; those are
// out of scope here, so g_keepSetRenderState below takes its address to force the same standalone
// emission and keep the FUN_004adfe0 golden regressible.
inline void cPS2Renderer::SetRenderState(DWord state, DWord value)
{
    if (rsShadow[state] != value) {
        rsShadow[state] = value;
        GetDevice()->SetRenderState((D3DRENDERSTATETYPE)state, value);
    }
}

void (cPS2Renderer::* g_keepSetRenderState)(DWord, DWord) = &cPS2Renderer::SetRenderState;

// FUN_004adba0 [inferred -- PC-only DX8 full render-state reset, no PS2 twin] -- invalidate the render-
// state / texture-stage / sampler shadow caches (fill with the 0x12345678 sentinel), then re-program the
// device to a known default state through the write-through cache. The leading run of SetRenderState()
// calls inlines under the /Ob2 budget; the tail emits as real calls to FUN_004adfe0. THIS is the OG's
// non-inline caller of SetRenderState (why FUN_004adfe0 is emitted standalone). Slots 38/50/73 are
// cRenderer's own virtuals (semantics unconfirmed).
void cPS2Renderer::FlushRenderStates()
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
        if (presentParameters.MultiSampleType != 0)
            SetRenderState(0xa1, 1);
        SetTexCoordTransformStages(1);
        SetZBuffer(1);
        SetTransparency(0);
        ResetTextureStages();
        SetRenderPipeline(eRenderPipeline(0));
    }
}

// [inferred] Cotangent of a half view angle; both projection scales go through it.
inline float Cot(float angle)
{
    float c = (float)cos(angle);
    float s = (float)sin(angle);
    return c / s;
}

// cPS2Renderer::SetProjectionMatrix(float, float, float, float, float, int)  (0x004de2e0, slot 10; PS2 0x00225cb0).
// cCamera::Use passes (fov or altFov, two view angles, near, far, projection mode). Mode 0 is the flat projection:
// `scale` sizes both axes and depth is squeezed to 0.0001. field_80c flips the x axis and with it the cull side.
void cPS2Renderer::SetProjectionMatrix(float scale, float fovX, float fovY, float nearClip, float farClip,
                                       int perspective)
{
    fmemset(&transforms.projection, 0, sizeof(transforms.projection));
    transforms.nearClipDistance = nearClip;
    transforms.farClipDistance = farClip;

    if (perspective) {
        float depth = farClip / (farClip - nearClip);
        transforms.projection._11 = Cot(fovX * 0.5f);
        transforms.projection._22 = Cot(fovY * 0.5f);
        transforms.projection._33 = depth;
        transforms.projection._34 = 1.0f;
        transforms.projection._43 = -(depth * nearClip);
    } else {
        float aspect = g_screenSize->aspect;
        transforms.projection._11 = aspect * scale;
        transforms.projection._22 = scale;
        transforms.projection._33 = 0.0001f;
        transforms.projection._44 = 1.0f;
    }

    SetRenderState(D3DRS_CULLMODE, field_80c != 0 ? D3DCULL_CW : D3DCULL_CCW);
    transforms.projectedPixelScale = transforms.projection._11 * (400.0f * ((float)(unsigned int)g_screenSize->w / 640.0f));
    if (field_80c == 1)
        transforms.projection._11 *= -1.0f;
    pDevice->SetTransform(D3DTS_PROJECTION, &transforms.projection);
}

// 0x004acfb0 [inferred name]. The write-only vertex buffers the renderer fills afresh every frame: for particles and,
// in one of two formats, for terrain. They live in video memory, so they are made again after a device reset.
int cPS2Renderer::CreateDynamicBuffers()
{
    pDevice->CreateVertexBuffer(2048 * sizeof(sParticleVertex), vertexBufferUsage | D3DUSAGE_DYNAMIC,
                                D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1, D3DPOOL_DEFAULT, &particleVB);
    pDevice->CreateVertexBuffer(field_c7edc * 36, vertexBufferUsage | D3DUSAGE_DYNAMIC,
                                D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1, D3DPOOL_DEFAULT, &terrainVB[0]);
    if (UsingHardwareTransformation() == 0)
        pDevice->CreateVertexBuffer(field_c7edc * 28, vertexBufferUsage | D3DUSAGE_DYNAMIC,
                                    D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, D3DPOOL_DEFAULT, &terrainVB[1]);
    return 1;
}

// 0x004ad130 [inferred name]. The number of bits of a colour channel, from its mask shifted down; 0 for anything else.
unsigned int cPS2Renderer::GetChannelBits(unsigned int mask)
{
    switch (mask) {
    case 0x01: return 1;
    case 0x03: return 2;
    case 0x07: return 3;
    case 0x0f: return 4;
    case 0x1f: return 5;
    case 0x3f: return 6;
    case 0x7f: return 7;
    case 0xff: return 8;
    }
    return 0;
}

// 0x004ad2c0 [inferred; PC-only, no PS2 symbol]. Fill adapterInfo with the display adapters whose HAL device has
// every capability the renderer needs; Initialise picks one of them.
int cPS2Renderer::EnumerateAdapters()
{
    D3DCAPS8 caps;
    D3DADAPTER_IDENTIFIER8 identifier;
    int adapters = pD3D->GetAdapterCount();

    adapterCount = 0;
    for (int i = 0; i < adapters; i++) {
        fmemset(&caps, 0, sizeof(caps));
        fmemset(&identifier, 0, sizeof(identifier));
        g_hr = pD3D->GetDeviceCaps(i, D3DDEVTYPE_HAL, &caps);
        if (g_hr == 0) {
            g_hr = pD3D->GetAdapterIdentifier(i, D3DENUM_NO_WHQL_LEVEL, &identifier);
            if (g_hr == 0) {
                sPCAdapterInfo *info = &adapterInfo[adapterCount];
                const DWORD shade = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND;
                const DWORD ops = D3DTEXOPCAPS_SELECTARG2 | D3DTEXOPCAPS_ADD;
                const DWORD cull = D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW;
                const DWORD compare = D3DPCMPCAPS_LESSEQUAL | D3DPCMPCAPS_ALWAYS;
                const DWORD srcBlend = D3DPBLENDCAPS_ZERO | D3DPBLENDCAPS_ONE | D3DPBLENDCAPS_SRCALPHA;
                const DWORD destBlend = D3DPBLENDCAPS_ZERO | D3DPBLENDCAPS_ONE | D3DPBLENDCAPS_SRCCOLOR |
                                        D3DPBLENDCAPS_INVSRCCOLOR | D3DPBLENDCAPS_INVSRCALPHA;
                const DWORD texture = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_MIPMAP;
                const DWORD address = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_CLAMP;

                if (adapterCount < 10 && caps.DeviceType == D3DDEVTYPE_HAL &&
                    (caps.DevCaps & D3DDEVCAPS_HWRASTERIZATION) && (caps.DevCaps & D3DDEVCAPS_DRAWPRIMTLVERTEX) &&
                    (caps.ShadeCaps & shade) == shade && (caps.TextureOpCaps & ops) == ops &&
                    (caps.PrimitiveMiscCaps & cull) == cull && (caps.ZCmpCaps & compare) == compare &&
                    (caps.AlphaCmpCaps & compare) == compare && (caps.SrcBlendCaps & srcBlend) == srcBlend &&
                    (caps.DestBlendCaps & destBlend) == destBlend && (caps.TextureCaps & texture) == texture &&
                    (caps.TextureAddressCaps & address) == address) {
                    info->adapter = i;
                    info->caps = caps;
                    strcpy(info->driver, identifier.Driver);
                    strcpy(info->description, identifier.Description);
                    adapterCount++;
                }
            }
        }
    }
    return 1;
}

// FUN_004dc210 [inferred -- PC-only DX8 caps query, no PS2 twin] -- ask Direct3D whether `fmt` is a
// usable texture format on the current adapter/display mode (IDirect3D8::CheckDeviceFormat, slot 10:
// D3DRTYPE_TEXTURE, Usage 0). Returns the SUCCEEDED() idiom (neg;sbb;inc).
int cPS2Renderer::IsTextureFormatSupported(DWord fmt)
{
    return pD3D->CheckDeviceFormat(pCurObject->adapter, D3DDEVTYPE_HAL, displayMode.Format, 0,
                                   D3DRTYPE_TEXTURE, (D3DFORMAT)fmt) == 0;
}

// FUN_004dc4c0 (cRenderer vtable slot 94) [inferred -- PC-only DX8 caps predicate; PS2 twin
// UseHighResolutionTextures is an empty stub, so this cannot be behaviorally named -- placeholder].
// Reports whether high-resolution textures may be used: true only when video RAM (field_81c) is at
// least 0x9600000 (150 MB), a detail/scheme level (field_4d8) is <= 3, a virtual capability query
// (own vtable slot 97) reports <= 0, and field_814 is at least 0x1000000 (16 M).
int cPS2Renderer::UsesHighResTextures()
{
    if (field_81c < 0x9600000)
        return 0;
    if (field_4d8 >= 4)
        return 0;
    if (GetVideoRAMScheme() > 0)
        return 0;
    return field_814 >= 0x1000000;
}

// FUN_004dc790 [inferred -- PC-only DX8 render-state cache, no PS2 twin] -- set the fog range
// (D3DRS_FOGSTART=36 / D3DRS_FOGEND=37, DWord-encoded floats) through the write-through cache.
void cPS2Renderer::SetFogRange(DWord start, DWord end)
{
    SetRenderState(D3DRS_FOGSTART, start);
    SetRenderState(D3DRS_FOGEND, end);
}

// FUN_004dc7f0 [inferred -- PC-only DX8 render-state cache, no PS2 twin] -- enable/disable the depth
// buffer through the write-through cache: enable -> ZENABLE=1, ZWRITEENABLE=1, ZFUNC=D3DCMP_LESSEQUAL(4);
// disable -> ZENABLE=0, ZWRITEENABLE=0.
void cPS2Renderer::EnableDepthBuffer(int enable)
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
void cPS2Renderer::SetDepthWriteAlways()
{
    SetRenderState(D3DRS_ZWRITEENABLE, 1);
    SetRenderState(D3DRS_ZFUNC, 8);          // D3DCMP_ALWAYS
}

// FUN_004ae010 [inferred -- PC-only DX8 stage reset, no PS2 twin] -- reset all 8 texture stages to
// their default state: unbind the stage texture (device SetTexture, slot 61), mark the stage's
// sampler cache dirty (samplerDirty[stage]=0x12345678), then push a fixed table of default
// texture-stage-states through the write-through cache. The 17 in-loop + 2 post-loop calls are all
// SetTextureStageState(); MSVC's inline budget inlines the leading run and leaves the tail as calls.
void cPS2Renderer::ResetTextureStages()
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
void cPS2Renderer::SetTexCoordTransformStages(int mode)
{
    unsigned int stage;

    if (mode == 1) {
        stage = 0;
        do {
            if ((pCurObject->caps.TextureFilterCaps & 0x2000000) && tssShadow[(stage << 5) | 0x10] != 2) {
                tssShadow[(stage << 5) | 0x10] = 2;
                pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)0x10, 2);
            }
            if ((pCurObject->caps.TextureFilterCaps & 0x200) && tssShadow[(stage << 5) | 0x11] != 2) {
                tssShadow[(stage << 5) | 0x11] = 2;
                pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)0x11, 2);
            }
            stage++;
        } while (stage < 8);
        return;
    }

    stage = 0;
    do {
        if ((pCurObject->caps.TextureFilterCaps & 0x1000000) && tssShadow[(stage << 5) | 0x10] != 1) {
            tssShadow[(stage << 5) | 0x10] = 1;
            pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)0x10, 1);
        }
        if ((pCurObject->caps.TextureFilterCaps & 0x100) && tssShadow[(stage << 5) | 0x11] != 1) {
            tssShadow[(stage << 5) | 0x11] = 1;
            pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)0x11, 1);
        }
        stage++;
    } while (stage < 8);
}

// cPS2Renderer::SetBackgroundColour(cRGBA)  (OG 0x004ae5c0, slot 7; PS2 0x227460 is a void stub). Build the
// background material: the colour (bytes / 255) as diffuse, ambient and specular with alpha 1, a white
// emissive term and a specular power of 5.
void cPS2Renderer::SetBackgroundColour(cRGBA colour)
{
    D3DMATERIAL8 *mat = &backgroundMaterial;
    memset(mat, 0, sizeof(D3DMATERIAL8));
    mat->Ambient.r = mat->Diffuse.r = mat->Specular.r = colour.r * (1.0f / 255.0f);
    mat->Ambient.g = mat->Diffuse.g = mat->Specular.g = colour.g * (1.0f / 255.0f);
    mat->Ambient.b = mat->Diffuse.b = mat->Specular.b = colour.b * (1.0f / 255.0f);
    mat->Ambient.a = mat->Diffuse.a = mat->Specular.a = 1.0f;
    mat->Emissive.r = 1.0f;
    mat->Emissive.g = 1.0f;
    mat->Emissive.b = 1.0f;
    mat->Emissive.a = 1.0f;
    mat->Power = 5.0f;
}

// cPS2Renderer::CreateViewport(cRect)  (OG 0x004ae360, vtable slot 44; PS2 0x00226f60) -- claim the first
// free viewport slot, define it from the rectangle (own slot 45) and return its index; -1 when all 16 are
// taken (the PS2 build has 4 slots and returns 0).
unsigned int cPS2Renderer::CreateViewport(cRect r)
{
    int i;
    for (i = 0; i < 16; i++) {
        if (viewports[i].header == 0)
            break;
    }
    if (i == 16)
        return (unsigned int)-1;
    viewports[i].header = 1;
    SetViewport(i, r);
    return i;
}

// cPS2Renderer::SetViewport(unsigned int, cRect)  (OG 0x004ae3d0, vtable slot 45; PS2 0x00227010) --
// define viewports[idx].vp: zero the whole D3DVIEWPORT8, then set the X/Y/Width/Height rectangle from
// the args and a fixed depth range (MinZ 0.0, MaxZ 1.0). SetViewport (slot 46) later hands this to the
// device. viewports[] @+0x24360 stride 0x1c, .vp @rec+4 (idx*0x1c materialised as idx*7*4).
void cPS2Renderer::SetViewport(unsigned int viewport, cRect r)
{
    sViewportRec *rec = &viewports[viewport];
    D3DVIEWPORT8 *vp = &rec->vp;
    memset(vp, 0, sizeof(D3DVIEWPORT8));
    vp->X = r.x;
    rec->vp.Y = r.y;
    rec->vp.Width = r.w;
    rec->vp.Height = r.h;
    rec->vp.MinZ = 0.0f;
    rec->vp.MaxZ = 1.0f;
}

// 0x004ae480 [inferred; PC-only, no PS2 symbol]. SetViewport (slot 46) and SetRenderTarget (slot 60) call it with
// the rectangle the device just got: keep that in pixels and rebuild the clip-space -> pixel matrix, the last
// factor of CalculateMatrices (0x004abf00). X/Y/Width/Height are converted as signed ints.
void cPS2Renderer::ApplyViewport(D3DVIEWPORT8 *vp)
{
    viewportMin.x = (float)(int)vp->X;
    viewportMin.y = (float)(int)vp->Y;
    viewportSize.x = (float)(int)vp->Width;
    viewportSize.y = (float)(int)vp->Height;
    viewportHalfSize = viewportSize;
    viewportHalfSize *= 0.5f;
    viewportMax.x = viewportMin.x + viewportSize.x;
    viewportMax.y = viewportMin.y + viewportSize.y;

    fmemset(&transforms.viewport, 0, sizeof(transforms.viewport));
    transforms.viewport._11 = viewportHalfSize.x;
    transforms.viewport._22 = -viewportHalfSize.y;
    transforms.viewport._33 = 1.0f;
    transforms.viewport._44 = 1.0f;
    transforms.viewport._41 = viewportMin.x + viewportHalfSize.x;
    transforms.viewport._42 = viewportMin.y + viewportHalfSize.y;
}

// cPS2Renderer::DeleteViewport(unsigned int)  (OG 0x004ae5a0, vtable slot 47; PS2 0x00227090) -- free viewport
// slot `viewport` by clearing its 4-byte header (viewports[] @+0x24360 stride 0x1c).
void cPS2Renderer::DeleteViewport(unsigned int viewport)
{
    viewports[viewport].header = 0;
}

// FUN_004dc6e0 (cRenderer vtable slot 65) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// enable/disable fog (D3DRS_FOGENABLE=28) through the write-through render-state cache.
void cPS2Renderer::SetFogEnable(int enable)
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
void cPS2Renderer::SetBlendMode(int mode)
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
    case 3:
        SetRenderState(0x13, 5);
        SetRenderState(0x14, 2);
        break;
    case 2:
        SetRenderState(0x13, 2);
        SetRenderState(0x14, 4);
        break;
    case 4:
        SetRenderState(0x13, 2);
        SetRenderState(0x14, 2);
        break;
    case 6:
        SetRenderState(0x13, 1);
        SetRenderState(0x14, 4);
        break;
    case 5:
        SetRenderState(0x13, 1);
        SetRenderState(0x14, 6);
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
void cPS2Renderer::SetStencilOp(int which, int mode, int ref)
{
    if (field_24570 != 1)
        return;

    D3DRENDERSTATETYPE state;
    switch (which) {
    case 0:
        state = D3DRS_STENCILFAIL;
        break;
    case 1:
        state = D3DRS_STENCILZFAIL;
        break;
    case 2:
        state = D3DRS_STENCILPASS;
        break;
    }

    switch (mode) {
    case 0:
        SetRenderState(state, D3DSTENCILOP_KEEP);
        break;
    case 1:
        SetRenderState(state, D3DSTENCILOP_ZERO);
        break;
    case 2:
        SetRenderState(state, D3DSTENCILOP_REPLACE);
        SetRenderState(D3DRS_STENCILREF, ref);
        break;
    case 3:
        SetRenderState(state, D3DSTENCILOP_INCRSAT);
        break;
    case 4:
        SetRenderState(state, D3DSTENCILOP_DECRSAT);
        break;
    case 5:
        SetRenderState(state, D3DSTENCILOP_INVERT);
        break;
    case 6:
        SetRenderState(state, D3DSTENCILOP_INCR);
        break;
    case 7:
        SetRenderState(state, D3DSTENCILOP_DECR);
        break;
    }
}

// cPS2Renderer::SetStencilTestOp(eStencilTestOp)  (0x004deed0, slot 36; PS2 0x2275b0 is a void stub) --
// set D3DRS_STENCILFUNC (0x38) to D3DCMP_(op + 1) through the render-state shadow cache, gated on
// field_24570 == 1. Same case shape as SetStencilOp below.
void cPS2Renderer::SetStencilTestOp(eStencilTestOp op)
{
    int v;

    if (field_24570 != 1)
        return;

    switch (op) {
    case STENCIL_TEST_NEVER:
        if (rsShadow[0x38] == 1)
            return;
        rsShadow[0x38] = 1;
        pDevice->SetRenderState((D3DRENDERSTATETYPE)0x38, 1);
        return;
    case STENCIL_TEST_LESS:
        v = 2;
        if (rsShadow[0x38] == 2)
            return;
        break;
    case STENCIL_TEST_EQUAL:
        v = 3;
        if (rsShadow[0x38] == 3)
            return;
        break;
    case STENCIL_TEST_LESSEQUAL:
        v = 4;
        if (rsShadow[0x38] == 4)
            return;
        break;
    case STENCIL_TEST_GREATER:
        v = 5;
        if (rsShadow[0x38] == 5)
            return;
        break;
    case STENCIL_TEST_NOTEQUAL:
        v = 6;
        if (rsShadow[0x38] == 6)
            return;
        break;
    case STENCIL_TEST_GREATEREQUAL:
        if (rsShadow[0x38] == 7)
            return;
        rsShadow[0x38] = 7;
        pDevice->SetRenderState((D3DRENDERSTATETYPE)0x38, 7);
        return;
    case STENCIL_TEST_ALWAYS:
        v = 8;
        if (rsShadow[0x38] == 8)
            return;
        break;
    default:
        return;
    }

    rsShadow[0x38] = v;
    pDevice->SetRenderState((D3DRENDERSTATETYPE)0x38, v);
}

// FUN_004dee90 (cRenderer vtable slot 35) [inferred -- PC-only DX8, no PS2 twin] -- when field_24570==1,
// reset the per-stage texture-filter state (own vtable slot 37) for stages 0, 1 and 2. Ignores its arg.
void cPS2Renderer::ResetTexFilters(int)
{
    if (field_24570 == 1) {
        SetStencilWriteOp(0, 0, 0);
        SetStencilWriteOp(1, 0, 0);
        SetStencilWriteOp(2, 0, 0);
    }
}

// FUN_004dee20 (cRenderer vtable slot 34) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// set D3DRS 0x34 (rsShadow[0x34]=0xc741c) through the write-through cache: 1 when mode==1 AND the
// field at this+0x24570 is 1, else 0.
void cPS2Renderer::SetState34Guarded(int mode)
{
    if (mode == 1 && field_24570 == 1)
        SetRenderState(0x34, 1);
    else
        SetRenderState(0x34, 0);
}

// FUN_004df220 (cRenderer vtable slot 49) [inferred -- PC-only, no PS2 twin] -- clear the color-override
// enable flag at this+0xc6274 (inverse of SetColorC6274).
void cPS2Renderer::ClearColorC6274()
{
    colorOverrideOn = 0;
}

// FUN_004df230 (cRenderer vtable slot 51) [inferred -- PC-only, no PS2 twin] -- enable the blend-mode
// override (this+0xc6288 = 1) and store the forced mode (this+0xc628c). SetBlendMode consults these.
void cPS2Renderer::SetBlendModeOverride(int mode)
{
    blendOverrideOn = 1;
    blendOverrideMode = mode;
}

// FUN_004df250 (cRenderer vtable slot 52) [inferred -- PC-only, no PS2 twin] -- clear the blend-mode
// override flag at this+0xc6288.
void cPS2Renderer::ClearBlendModeOverride()
{
    blendOverrideOn = 0;
}

// FUN_004db900 (cRenderer vtable slot 71) [inferred -- PC-only, no PS2 twin] -- store `value` into the
// per-stage texture pool at this+0x22cdc (stride 4, indexed by `idx`).
void cPS2Renderer::SetStageTexPool(int idx, int value)
{
    stageTexPool[idx + 1] = value;
}

// FUN_004dc8c0 (cRenderer vtable slot 39) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// set D3DRS 0x2f (rsShadow[0x2f]=0xc7408) through the write-through cache, clamping the value to 0x10.
void cPS2Renderer::SetStateClamp2f(unsigned int v)
{
    if (v > 0x10)
        v = 0x10;
    SetRenderState(0x2f, v);
}

// FUN_004dc960 (cRenderer vtable slot 41) [inferred -- PC-only, no PS2 twin] -- increment the counter at
// this+0xc6268 when `enable` is non-zero, decrement it otherwise.
void cPS2Renderer::AdjustCounterC6268(int enable)
{
    if (enable)
        counterC6268++;
    else
        counterC6268--;
}

// FUN_004dc990 (cRenderer vtable slot 42) [inferred -- PC-only, no PS2 twin] -- true only when
// field_c626c == 3 and the counter at this+0xc6268 is non-zero.
int cPS2Renderer::CheckC626cCounter()
{
    if (field_c626c != 3)
        return 0;
    return 0 < (unsigned int)counterC6268;
}

// FUN_004dc740 (cRenderer vtable slot 66) [inferred -- PC-only DX8 render-state cache, no PS2 twin] --
// set the fog color (D3DRS_FOGCOLOR=34) through the write-through cache, swapping the low three bytes
// of `color` (b0<<16 | b1<<8 | b2) -- an RGB<->BGR reorder into D3DCOLOR order.
void cPS2Renderer::SetFogColor(sFogColor color)
{
    SetRenderState(D3DRS_FOGCOLOR, (((color.b0 << 8) | color.b1) << 8) | color.b2);
}

// FUN_004ae430 (cRenderer vtable slot 46) -- select viewport `idx`: hand the device the cached
// D3DVIEWPORT8, remember the index, and run the follow-up recompute helper.
void cPS2Renderer::SetViewport(int idx)
{
    sViewportRec *rec = &viewports[idx];
    g_hr = pDevice->SetViewport(&rec->vp);
    curViewportIdx = idx;
    ApplyViewport(&rec->vp);
}

// cPS2Renderer::GetScreenResolution(int,int&,int&,int&,int&)  (0x004ad5c0, slot 92; PS2 0x002253c0). Report
// display mode `mode` of the current adapter. PS2 returns its one fixed screen (width, height, depth) and 0
// for the last; the PC enumerates the adapter's modes and returns the refresh rate there. Names of the
// out-params [inferred].
void cPS2Renderer::GetScreenResolution(int mode, int &width, int &height, int &depth, int &refresh)
{
    D3DDISPLAYMODE dm;
    fmemclear(&dm, sizeof(dm));
    pD3D->EnumAdapterModes(pCurObject->adapter, mode, &dm);
    width = dm.Width;
    height = dm.Height;
    refresh = dm.RefreshRate;
    depth = GetFormatBitDepth(dm.Format);
}

// FUN_004ad540 -- D3DFORMAT -> bit-depth lookup (dense switch over 0x14..0x1e). A member (callers pass
// ecx = this) whose body never reads `this`.
//   D3DFMT_R8G8B8(0x14)=24; A8R8G8B8/X8R8G8B8(0x15/0x16)=32; the 16-bit formats(0x17-0x1b,0x1e)=16.
unsigned int cPS2Renderer::GetFormatBitDepth(unsigned int fmt)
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
int cPS2Renderer::Get24570()
{
    return field_24570;
}

// FUN_004ac040 (slot 69) -- pointer to the idx-th 0xa0-stride render-resource record @+0x38d8.
void *cPS2Renderer::GetResourceSlot(int idx)
{
    return &resourcePool[idx];
}

// FUN_004ac060 (slot 74)
float cPS2Renderer::GetC7a2c()
{
    return field_c7a2c.f;   // the DWord slot 75 stores, read back as a float
}

// FUN_004ac070 (slot 75)
void cPS2Renderer::SetC7a2c(DWord v)
{
    field_c7a2c.i = (int)v;
}

// FUN_004ac080 (slot 76) -- forward to the sub-object embedded at this+0x245e8.
void cPS2Renderer::GetPerformanceStats(sGraphicsPerformance &stats)
{
    performance.Read(stats);
}

// cPS2Renderer::ProcessPoint(const Vector&,Vector&)  (0x004dd9f0, slot 21; PS2 0x00311d90). Projects `in`
// to pixels and reports whether it lands on screen. The CalculateMatrices call is the header inline,
// expanded in place (no virtual dispatch), exactly as the OG shows it.
int cPS2Renderer::ProcessPoint(const Vector &in, Vector &out)
{
    cPS2Renderer::CalculateMatrices();
    if (TransformProjectAndScale(in, out) > 0.0f) {
        if (out.x >= 0.0f && out.y >= 0.0f && out.x < g_screenSize->w && out.y < g_screenSize->h)
            return 1;
    }
    return 0;
}

// 0x004ddad0 [inferred name]: out = a * b (row-major 4x4). Never reads `this` (thiscall, ret 0xc).
void sPCTransforms::Multiply(D3DMATRIX *out, const D3DMATRIX *a, const D3DMATRIX *b)
{
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            out->m[i][j] = a->m[i][0] * b->m[0][j];
            out->m[i][j] += a->m[i][1] * b->m[1][j];
            out->m[i][j] += a->m[i][2] * b->m[2][j];
            out->m[i][j] += a->m[i][3] * b->m[3][j];
        }
}

// cPS2Renderer::GetProjectedSize(float,float)  (0x004ddb30, slot 22; PS2 0x002267c0). Screen size of an
// object of `size` at `depth`, the depth clamped to the near clip. PS2 scales by |proj| / (h/2); the PC
// reads the projection's x scale directly and flips its sign in mirrored mode (field_80c == 1).
float cPS2Renderer::GetProjectedSize(float size, float depth)
{
    if (depth < transforms.nearClipDistance)
        depth = transforms.nearClipDistance;
    float scale = transforms.projection._11;
    if (field_80c == 1)
        scale = -scale;
    return size * (scale / depth);
}

// cPS2Renderer::TransformAndProject(const Vector&,Vector&)  (0x004ddc00, slot 24; PS2 0x00311ee0). Run `in`
// through the combined world*view*projection matrix; in front of the eye divide by w and hand back 1/w,
// otherwise hand back w itself (callers test the sign, FlareFX). PS2 does the same on VU0. The matrix is
// read straight off the member each time: a `const D3DMATRIX &` alias reorders VC6's sums (79.0%).
float cPS2Renderer::TransformAndProject(const Vector &in, Vector &out)
{
    out.x = in.x * transforms.worldViewProjection._11
            + in.y * transforms.worldViewProjection._21
            + in.z * transforms.worldViewProjection._31;
    out.y = in.x * transforms.worldViewProjection._12
            + in.y * transforms.worldViewProjection._22
            + in.z * transforms.worldViewProjection._32;
    out.z = in.x * transforms.worldViewProjection._13
            + in.y * transforms.worldViewProjection._23
            + in.z * transforms.worldViewProjection._33;
    float w = in.x * transforms.worldViewProjection._14
              + in.y * transforms.worldViewProjection._24
              + in.z * transforms.worldViewProjection._34;
    out.x += transforms.worldViewProjection._41;
    out.y += transforms.worldViewProjection._42;
    out.z += transforms.worldViewProjection._43;
    w += transforms.worldViewProjection._44;
    if (w > 0.0f) {
        w = 1.0f / w;
        out.x *= w;
        out.y *= w;
        out.z *= w;
    }
    return w;
}

// cPS2Renderer::TransformProjectAndScale(const Vector&,Vector&)  (0x004ddce0, slot 25; PS2 0x00311fe0). The
// same as TransformAndProject through the world-to-screen matrix, so `out` lands in pixels; ProcessPoint
// tests the returned value for > 0.
float cPS2Renderer::TransformProjectAndScale(const Vector &in, Vector &out)
{
    out.x = in.x * transforms.worldToScreen._11
            + in.y * transforms.worldToScreen._21
            + in.z * transforms.worldToScreen._31;
    out.y = in.x * transforms.worldToScreen._12
            + in.y * transforms.worldToScreen._22
            + in.z * transforms.worldToScreen._32;
    out.z = in.x * transforms.worldToScreen._13
            + in.y * transforms.worldToScreen._23
            + in.z * transforms.worldToScreen._33;
    float w = in.x * transforms.worldToScreen._14
              + in.y * transforms.worldToScreen._24
              + in.z * transforms.worldToScreen._34;
    out.x += transforms.worldToScreen._41;
    out.y += transforms.worldToScreen._42;
    out.z += transforms.worldToScreen._43;
    w += transforms.worldToScreen._44;
    if (w > 0.0f) {
        w = 1.0f / w;
        out.x *= w;
        out.y *= w;
        out.z *= w;
    }
    return w;
}

// cPS2Renderer::SetTextureCoordModifier(cTextureBlend*,eTextureModifier)  (0x004dfd10, slot 72; PAL 0x227700
// is an empty platform stub). Picks the stage's coordinate-generation nibble (high 4 bits of m_b6): map
// type 1 -> 3; map type 9 -> 1 when modifier 1 is asked for and the bound texture has flag bit 3, else 3;
// anything else -> 0.
void cPS2Renderer::SetTextureCoordModifier(cTextureBlend *blend, eTextureModifier modifier)
{
    int coord = 0;
    if (blend->m_mapType == 1 || blend->m_mapType == 9) {
        if (blend->m_mapType == 9 && resourcePool[blend->m_state.m_texture].m_bit3 == 1)
            coord = (modifier == 1) ? 0x10 : 0x30;
        else
            coord = 0x30;
    }
    blend->m_state.m_b6 = (blend->m_state.m_b6 & 0xf) | coord;
}

// PC-only statistics implementation (0x004dd240); PAL slot76 is a zeroing stub.
// Names of the report and sampling timestamp are [inferred].
static sGraphicsPerformance g_graphicsPerformance; // 0x0067bc78
static unsigned long g_performanceSampleTime;     // 0x0067bd5c

void cPCPerformanceCounters::Read(sGraphicsPerformance &stats)
{
    unsigned long now = timeGetTime();
    if (g_performanceSampleTime == 0)
        fmemset(&g_graphicsPerformance, 0, sizeof(g_graphicsPerformance));

    if (now - g_performanceSampleTime > 1000) {
        if (g_performanceSampleTime != 0) {
            g_graphicsPerformance.values[0] = (float)(current.frameCount - previous.frameCount);
            g_graphicsPerformance.values[1] = (float)(current.primitiveCount - previous.primitiveCount);
            g_graphicsPerformance.values[2] = g_graphicsPerformance.values[0] > 0.0f
                ? g_graphicsPerformance.values[1] / g_graphicsPerformance.values[0]
                : g_graphicsPerformance.values[1];
            unsigned int textureChanges = 0;
            for (int i = 0; i < 8; ++i)
                textureChanges += current.textureChanges[i].first - previous.textureChanges[i].first;
            g_graphicsPerformance.values[3] = g_graphicsPerformance.values[0] > 0.0f
                ? (float)textureChanges / g_graphicsPerformance.values[0] : (float)textureChanges;
            g_graphicsPerformance.values[5] = g_graphicsPerformance.values[0] > 0.0f
                ? (float)(current.finalCounter.first - previous.finalCounter.first) / g_graphicsPerformance.values[0]
                : (float)(current.finalCounter.first - previous.finalCounter.first);
        }
        previous.primitiveCount = current.primitiveCount;
        previous.frameCount = current.frameCount;
        fmemcpy(previous.stateChanges, current.stateChanges, sizeof(current.stateChanges));
        fmemcpy(previous.textureChanges, current.textureChanges, sizeof(current.textureChanges));
        fmemcpy(&previous.finalCounter, &current.finalCounter, sizeof(current.finalCounter));
        g_performanceSampleTime = now;
    }
    stats = g_graphicsPerformance;
}

// cPS2Renderer::GetGlobalLightDirection() (slot 16) -- return the renderer's three-float direction.
Vector *cPS2Renderer::GetGlobalLightDirection()
{
    return &globalLightDirection;
}

// FUN_004abdd0 (slot 43) -- default virtual, always 0 (3 args cleaned).
int cPS2Renderer::SunIsVisibleAt(float, float, int &)
{
    return 0;
}

// FUN_004de110 (cRenderer vtable slot 13) [inferred -- PC-only DX8, no PS2 twin] -- copy the stored
// 4x4 world matrix (this+0x73c) into the active matrix slot (this+0x57c) and push it to the device
// (IDirect3DDevice8::SetTransform, D3DTS_WORLD, device slot 37 / +0x94), then clear this+0x788.
void cPS2Renderer::CommitWorldMatrix()
{
    memcpy(&transforms.world, &transforms.storedWorld, 0x40);
    pDevice->SetTransform(D3DTS_WORLD, &transforms.world);
    transforms.valid = 0;
}

// [inferred helpers] A D3D matrix from a game rotation (column vectors) and a translation.
static inline float GetElement(const Matrix &matrix, int row, int column) { return matrix.m[row * 3 + column]; }
static inline void SetTransformMatrix(D3DMATRIX *out, const Matrix &rotation, const Vector &position)
{
    out->_11 = GetElement(rotation, 0, 0);
    out->_12 = GetElement(rotation, 1, 0);
    out->_13 = GetElement(rotation, 2, 0);
    out->_21 = GetElement(rotation, 0, 1);
    out->_22 = GetElement(rotation, 1, 1);
    out->_23 = GetElement(rotation, 2, 1);
    out->_31 = GetElement(rotation, 0, 2);
    out->_32 = GetElement(rotation, 1, 2);
    out->_33 = GetElement(rotation, 2, 2);
    out->_41 = position.x;
    out->_42 = position.y;
    out->_43 = position.z;
    out->_34 = 0.0f;
    out->_24 = 0.0f;
    out->_14 = 0.0f;
    out->_44 = 1.0f;
}

// cPS2Renderer::SetWorldMatrix(const Matrix*,const Vector*)  (0x004de080, emitted slot 12; PS2 0x226560).
// (PS2 also builds the inverse.)
void cPS2Renderer::SetWorldMatrix(const Matrix *rotation, const Vector *position)
{
    SetTransformMatrix(&transforms.world, *rotation, *position);
    pDevice->SetTransform(D3DTS_WORLD, &transforms.world);
    transforms.valid = 0;
}

// A free helper (FUN_004e6380, a __cdecl thunk to FUN_004e1c80(0x18)); its identity is unconfirmed, so
// the call is modeled as an extern for CheckArgBit3 (the matcher masks the call reloc).



// FUN_004df190 (cRenderer vtable slot 48) [inferred -- PC-only, no PS2 twin] -- unpack a packed RGBA
// color into four floats at this+0xc6278.. (each byte * g_colorScale) and set the enable flag at
// this+0xc6274.
void cPS2Renderer::SetColorC6274(sFogColor color)
{
    colorOverride.r = (float)color.b0 * g_colorScale;
    colorOverrideOn = 1;                                       // OG schedules this into the ch0 fild gap
    colorOverride.g = (float)color.b1 * g_colorScale;
    colorOverride.b = (float)color.b2 * g_colorScale;
    colorOverride.a = (float)color.b3 * g_colorScale;
}

// MaskToCount(mask)  (OG 0x004ae9d0, 0x46; [inferred])
// Map a full low-bit mask (2^n - 1) to (8 - n), anything else to 0: how many bits a colour channel loses. Its only
// caller, 0x004ae660, passes the shifted channel masks of a texture format.
int MaskToCount(unsigned mask)
{
    switch (mask) {
    case 0x7f: return 1;
    case 0x3f: return 2;
    case 0x1f: return 3;
    case 0x0f: return 4;
    case 0x07: return 5;
    case 0x03: return 6;
    case 0x01: return 7;
    }
    return 0;
}

// 0x004ae660 [inferred name]. The channel masks of a D3D format, and from them how far each channel is shifted and how
// many bits short of eight it is. Formats without colour channels get no masks at all; A8P8 and P8 are apart, because
// retail's switch counts them as two entries (its search starts at 50..52, 0x004ae668).
void sPixelFormat::Initialise(D3DFORMAT format)
{
    switch (format) {
    case D3DFMT_R8G8B8:
        redMask = 0xff0000;
        greenMask = 0xff00;
        blueMask = 0xff;
        alphaMask = 0;
        bitsPerPixel = 24;
        break;
    case D3DFMT_A8R8G8B8:
        redMask = 0xff0000;
        greenMask = 0xff00;
        blueMask = 0xff;
        alphaMask = 0xff000000;
        bitsPerPixel = 32;
        break;
    case D3DFMT_X8R8G8B8:
        redMask = 0xff0000;
        greenMask = 0xff00;
        blueMask = 0xff;
        alphaMask = 0;
        bitsPerPixel = 32;
        break;
    case D3DFMT_R5G6B5:
        redMask = 0xf800;
        greenMask = 0x7e0;
        blueMask = 0x1f;
        alphaMask = 0;
        bitsPerPixel = 16;
        break;
    case D3DFMT_X1R5G5B5:
        redMask = 0x7c00;
        greenMask = 0x3e0;
        blueMask = 0x1f;
        alphaMask = 0;
        bitsPerPixel = 16;
        break;
    case D3DFMT_A1R5G5B5:
        redMask = 0x7c00;
        greenMask = 0x3e0;
        blueMask = 0x1f;
        alphaMask = 0x8000;
        bitsPerPixel = 16;
        break;
    case D3DFMT_A4R4G4B4:
        redMask = 0xf00;
        greenMask = 0xf0;
        blueMask = 0xf;
        alphaMask = 0xf000;
        bitsPerPixel = 16;
        break;
    case D3DFMT_R3G3B2:
        redMask = 0xe0;
        greenMask = 0x1c;
        blueMask = 3;
        alphaMask = 0;
        bitsPerPixel = 8;
        break;
    case D3DFMT_A8:
        redMask = 0;
        greenMask = 0;
        blueMask = 0;
        alphaMask = 0xff;
        bitsPerPixel = 8;
        break;
    case D3DFMT_A8R3G3B2:
        redMask = 0xe0;
        greenMask = 0x1c;
        blueMask = 3;
        alphaMask = 0xff00;
        bitsPerPixel = 16;
        break;
    case D3DFMT_X4R4G4B4:
        redMask = 0xf00;
        greenMask = 0xf0;
        blueMask = 0xf;
        alphaMask = 0;
        bitsPerPixel = 16;
        break;
    case D3DFMT_UNKNOWN:
    case D3DFMT_A8P8:
        redMask = greenMask = blueMask = alphaMask = 0;
        bitsPerPixel = 0;
        break;
    case D3DFMT_P8:
    case D3DFMT_L8:
    case D3DFMT_A8L8:
    case D3DFMT_A4L4:
    case D3DFMT_V8U8:
    case D3DFMT_L6V5U5:
    case D3DFMT_X8L8V8U8:
    case D3DFMT_Q8W8V8U8:
    case D3DFMT_V16U16:
    case D3DFMT_W11V11U10:
    case D3DFMT_UYVY:
    case D3DFMT_YUY2:
    case D3DFMT_DXT1:
    case D3DFMT_DXT2:
    case D3DFMT_DXT3:
    case D3DFMT_DXT4:
    case D3DFMT_DXT5:
    case D3DFMT_D16_LOCKABLE:
    case D3DFMT_D32:
    case D3DFMT_D15S1:
    case D3DFMT_D24S8:
    case D3DFMT_D24X8:
    case D3DFMT_D24X4S4:
    case D3DFMT_D16:
    case D3DFMT_VERTEXDATA:
    case D3DFMT_INDEX16:
    case D3DFMT_INDEX32:
        redMask = greenMask = blueMask = alphaMask = 0;
        bitsPerPixel = 0;
        break;
    }
    int red = redMask;
    int green = greenMask;
    int blue = blueMask;
    redShift = greenShift = blueShift = alphaShift = 0;
    if (red != 0 && green != 0 && blue != 0) {
        while (!(red & 1)) {
            redShift++;
            red >>= 1;
        }
        while (!(green & 1)) {
            greenShift++;
            green >>= 1;
        }
        while (!(blue & 1)) {
            blueShift++;
            blue >>= 1;
        }
    }
    int alpha = alphaMask;
    if (alpha != 0) {
        while (!(alpha & 1)) {
            alphaShift++;
            alpha >>= 1;
        }
    }
    redLoss = MaskToCount(redMask >> redShift);
    greenLoss = MaskToCount(greenMask >> greenShift);
    blueLoss = MaskToCount(blueMask >> blueShift);
    alphaLoss = MaskToCount(alphaMask >> alphaShift);
    bytesPerPixel = bitsPerPixel >> 3;
}

// cPS2Renderer::LockSurface  (OG 0x004aeac0, 0x27; PC-only, name [inferred])
int cPS2Renderer::LockSurface(const RECT *area, IDirect3DSurface8 *surface, D3DLOCKED_RECT *rect)
{
    if (surface != 0)
        return surface->LockRect(rect, area, 0) == D3D_OK;
    return 0;
}

// cPS2Renderer::UnlockSurface  (OG 0x004aeaf0, 0x12; PC-only, name [inferred])
int cPS2Renderer::UnlockSurface(IDirect3DSurface8 *surface)
{
    return surface->UnlockRect() == D3D_OK;
}

// cPS2Renderer::GetSurfaceDescription  (OG 0x004aeb10, 0x1c; PC-only, name [inferred])
int cPS2Renderer::GetSurfaceDescription(D3DSURFACE_DESC *desc, IDirect3DSurface8 *surface)
{
    g_hr = surface->GetDesc(desc);
    return 1;
}

// The depth buffer formats to try, best first, for a display of up to 16 bits and for a deeper one. Names [inferred].
D3DFORMAT gDepthFormats16[6] = {   // 0x00549e00
    D3DFMT_D16, D3DFMT_D15S1, D3DFMT_D24S8, D3DFMT_D24X4S4, D3DFMT_D32, D3DFMT_D24X8
};
int gNumDepthFormats16 = 6;        // 0x00549e18
D3DFORMAT gDepthFormats32[6] = {   // 0x00549e1c
    D3DFMT_D24S8, D3DFMT_D24X4S4, D3DFMT_D32, D3DFMT_D24X8, D3DFMT_D16, D3DFMT_D15S1
};
int gNumDepthFormats32 = 6;        // 0x00549e34

// 0x004aebb0 [inferred name]. Choose the format of the depth buffer: the first of the list that the adapter supports
// with the display mode. 0 = none.
int cPS2Renderer::ChooseDepthFormat()
{
    D3DFORMAT *formats = gDepthFormats32;
    int count = gNumDepthFormats32;
    if (field_808 <= 16) {
        formats = gDepthFormats16;
        count = gNumDepthFormats16;
    }
    ambientUnknown = 0;
    field_24570 = 0;
    for (int i = 0; i < count; i++) {
        if (pD3D->CheckDeviceFormat(pCurObject->adapter, D3DDEVTYPE_HAL, displayMode.Format, D3DUSAGE_DEPTHSTENCIL,
                                    D3DRTYPE_SURFACE, formats[i]) == D3D_OK) {
            if (formats[i] == D3DFMT_D24S8)
                field_24570 = 1;
            presentParameters.AutoDepthStencilFormat = formats[i];
            return 1;
        }
    }
    return 0;
}

// FUN_004aeb50 (cRenderer vtable slot 68) [inferred -- PC-only, no PS2 twin] -- returns 0x10 only when
// bit 3 of the argument is set AND the helper reports 1; otherwise 0. Does not use `this`.
DWord cPS2Renderer::CheckArgBit3(int arg)
{
    DWord result = 0;
    if ((arg & 8) && IsDotProduct3Available() == 1)
        result = 0x10;
    return result;
}

// FUN_004aeb70 (cRenderer vtable slot 100) [inferred -- PC-only, no PS2 twin] -- eligibility predicate:
// true only when the slot-102 caps bit (GetBit7f0) is set, the slot-31 mode (Get24570) == 1, and both
// thresholds m_detailLevel > 9 and field_4d4 > 8. Both queries are issued through this object's own vtable.
int cPS2Renderer::Predicate100()
{
    if (UsingHardwareTransformation() &&
        IsStencilBufferPresent() == 1 &&
        m_detailLevel > 9 && field_4d4 > 8)
        return 1;
    return 0;
}

// 0x004e18a0. PAL 0x00207260: transpose the 3x3 into the DX8 map transform.
void cPS2Renderer::SetMapTypeTransform(eMapType idx, Matrix &mat, Vector &trans)
{
    sXformSlot &slot = xformSlots[idx];
    SetTransformMatrix(&slot.matrix, mat, trans);
    slot.active = 1;
    xformDirty = 1;
}

// FUN_004dfb20 (cRenderer vtable slot 9) [inferred -- PC-only DX8, no PS2 twin] -- present the back
// buffer (IDirect3DDevice8::Present, device slot 15 / +0x3c) and invalidate all 8 sampler-dirty markers.
int cPS2Renderer::PresentAndInvalidate()
{
    int i;

    pDevice->Present(0, 0, 0, 0);
    for (i = 0; i < 8; i++)
        samplerDirty[i] = 0x12345678;
    return 1;
}

// FUN_004aec60 (cRenderer vtable slot 101) [inferred -- PC-only, no PS2 twin] -- field_814 >> 20 (signed).
int cPS2Renderer::Get814Shr20()
{
    return field_814 >> 0x14;
}

// FUN_004dd230 (cRenderer vtable slot 4) [inferred -- PC-only DX8, no PS2 twin] -- end the D3D scene
// (IDirect3DDevice8::EndScene, device slot 35 / +0x8c).
HRESULT cPS2Renderer::EndScene()
{
    return pDevice->EndScene();
}

// FUN_004aeb30 (cRenderer vtable slot 58) [inferred -- PC-only, no PS2 twin] -- bit 11 of the current
// render object's second flags word (pCurObject->caps.TextureCaps).
DWord cPS2Renderer::GetObjFlagBit11()
{
    return (pCurObject->caps.TextureCaps >> 11) & 1;
}

// FUN_004ad5a0 (slot 91) [inferred -- PC-only DX8 caps forwarder, no PS2 twin] -- ask Direct3D how
// many display modes the current adapter supports (IDirect3D8::GetAdapterModeCount, slot 6).
DWord cPS2Renderer::GetAdapterModeCount()
{
    return pD3D->GetAdapterModeCount(pCurObject->adapter);
}

// FUN_004ac0a0 (slot 77) -- forward to the current render object (this+0x820) and return the smaller
// of its two dimension fields (+0x45c / +0x460), capped at 0x400. The nested __min macros compare twice.
DWord cPS2Renderer::GetClampedObjMin()
{
    return __min(__min(pCurObject->caps.MaxTextureWidth, pCurObject->caps.MaxTextureHeight), 0x400);
}

// FUN_004ac0d0 (slot 86) -- int getter for the field at this+0xc7eec.
cPS2VertexBuffer *cPS2Renderer::GetC7eec()
{
    return field_c7eec;
}

// FUN_004ac0e0 (slot 87) -- default virtual, always 0 (6 args / 0x18 cleaned).
int cPS2Renderer::DefaultQuery6Arg(int, int, int, int, int, int)
{
    return 0;
}

// FUN_004ac0f0 (slot 95) -- store `v` at this+0x80c and return it.
DWord cPS2Renderer::Set80c(DWord v)
{
    field_80c = v;
    return v;
}

// FUN_004ac100 (slot 96) -- store `v` at this+0x810 and return it.
DWord cPS2Renderer::Set810(DWord v)
{
    field_810 = v;
    return v;
}

// FUN_004ac110 (slot 97) -- int getter for the field at this+0x7ec (the capability query that
// UsesHighResTextures (slot 94) invokes through the vtable).
int cPS2Renderer::Get7ec()
{
    return field_7ec;
}

// FUN_004ac120 (slot 102) -- predicate: bit 5 of the field at this+0x7f0, inverted
// ((~word >> 5) & 1) -- i.e. "bit 5 is clear".
int cPS2Renderer::GetBit7f0()
{
    return (~field_7f0 >> 5) & 1;
}

// 0x004abe90. Counter arrays use the compiler's ordinary array construction.
sRenderCounter::sRenderCounter()
{
    first = 0;
    second = 0;
}

// 0x004abdb0. PAL 0x207480 initializes the same five members.
cRenderCache::cRenderCache()
    : lookupTable(0), orderTable(0), pool(0), capacity(0), tableSize(0)
{
}

// 0x004abea0. Node construction initializes the command type to7.
sStateNode::sStateNode()
{
}

// 0x004abeb0. PC-only setup constructor, called for32 elements at renderer+0x25148.
// Each stage has8 unused declarations and an empty command list; m_24 is untouched.
sRenderSetup::sRenderSetup()
{
    m_numStages = 0;
}

// 0x004abde0. Real vertex-buffer constructor; its source-buffer base is inline.
cPS2VertexBuffer::cPS2VertexBuffer()
{
    m_storage = 0;
    m_revision = 0;
    m_bit0 = 0;
    m_bit1 = 0;
    m_openMode = 0;
}

// 0x004abe30 -- cPS2PrimitiveBuffer's ctor, out of line (called per element by the renderer ctor).
// The base part (m_ownsData = 0) is cPrimitiveBuffer's inline ctor; its vtable store is dead and dropped.
cPS2PrimitiveBuffer::cPS2PrimitiveBuffer()
{
    m_d3dBuffer = 0;
    m_allocation = 0;
    m_allocated = 0;
    m_directAccess = 0;
    m_directAccessEnabled = 0;
    m_unknown5 = 0;
    m_unknown6 = 0;
}

// 0x004ab850; PS2 0x227400 returns null for the platform stub.
void *cPS2PrimitiveBuffer::GetHardwareBuffer()
{
    return m_d3dBuffer;
}

// 0x004ab890; PS2 0x227410 is a stub returning 1.
int cPS2PrimitiveBuffer::Open(int first, int count, int)
{
    if (count == 0)
        count = numIndices - first;
    m_openFirst = first;
    m_openCount = count;
    if (m_directAccessEnabled == 1) {
        m_savedIndexBase = indexBase;
        BYTE *data;
        if (m_d3dBuffer->Lock(first, count * 2, &data, 0) != D3D_OK)
            return 0;
        indexBase = (unsigned short *)data - m_openFirst;
    }
    return 1;
}

// 0x004ab900; PS2 0x2269b0 reconstructs triangle adjacency instead of copying
// the PC D3D index range.
void cPS2PrimitiveBuffer::Close(int write, int)
{
    if (write == 1) {
        if (nextIndex - indexBase < m_openCount + m_openFirst)
            nextIndex = indexBase + m_openCount + m_openFirst;
    }
    if (m_directAccessEnabled == 1) {
        m_d3dBuffer->Unlock();
        indexBase = m_savedIndexBase;
        return;
    }
    if (write == 1 && m_d3dBuffer != 0) {
        BYTE *data;
        if (m_d3dBuffer->Lock(m_openFirst, m_openCount * 2, &data, 0) == D3D_OK) {
            fmemcpy(data, indexBase + m_openFirst, m_openCount * 2);
            m_d3dBuffer->Unlock();
        }
    }
}

// 0x004ab9c0; PS2 0x227420 stores this one-bit flag.
void cPS2PrimitiveBuffer::SetModifiable(int value)
{
    m_modifiable = value;
}

// 0x004abe50 -- cPS2Texture's ctor, out of line like PS2 __ct__11cPS2TextureFv. The flag-halfword clear is
// cBaseTexture's inline ctor (four bitfields, one `and word ptr [eax+6],0C000h`); the two dead base
// vtable stores are dropped, as PS2 keeps them.
cPS2Texture::cPS2Texture()
{
    m_bit1 = 0;
    m_bit2 = 0;
    m_bit3 = 0;
    m_d3dTextures[0] = 0;
    m_d3dTextures[1] = 0;
}

// The renderer itself. Its start-up code is 0x004ab440, which calls the constructor 0x004ab9e0 through 0x004ab450 and
// registers the call of the destructor 0x004ab470 (0x004ab460).
cPS2Renderer gMDRenderer;   // 0x0058b140

// The render/resource-manager singleton pointer @0x00549dfc. NAME IS ORACLE-ATTESTED: LR2.MAP
// carries `gpRenderer` in .sdata owned by PS2 Rendering.cpp -- this TU is its PC twin, so the ONE
// definition belongs here. It previously existed only as ~28 invented per-TU extern names
// (gRenderer / g_renderer / gAIQuadRenderer / gSkyRenderer / ...), none of them oracle-attested.
cRenderer *gpRenderer = &gMDRenderer;         // 0x00549dfc

// ---------------------------------------------------------------------------------------------
#include "FloatToInt.h"   // FloatToInt (attested header inline, fld/fistp)

// 0x004dfec0. PC-only ambient-colour upload; the PS2 light writes gPS2AmbLight instead.
// D3DCOLORVALUE is four floats; D3DCOLOR is packed BGRA in little-endian memory.
// Names inferred from cAmbientLight's caller and the D3DRS_AMBIENT device operation.
void cPS2Renderer::SetAmbientColour(const float *rgba)
{
    ambientColour = *(const D3DCOLORVALUE *)rgba;
    ambientBGRA.r = FloatToInt(rgba[0] * 255.0f);
    ambientBGRA.g = FloatToInt(rgba[1] * 255.0f);
    ambientBGRA.b = FloatToInt(rgba[2] * 255.0f);
    ambientBGRA.a = FloatToInt(rgba[3] * 255.0f);
    SetRenderState(D3DRS_AMBIENT, field_24598);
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
//     LR2.MAP contains NO `cPS2Renderer::Initialise'. The coordinator refused that spelling on
//     2026-10-17 (it would mint a symbol the oracle does not contain), so the class prefix kept
//     here is the PS2-only `cPS2Renderer'. `struct cPS2Renderer' below is an EMPTY derivation of
//     this TU's cRenderer view -- identical layout, no new fields -- existing only so the method is
//     spelled the way the oracle spells it. The PC class IS cRenderer; that fact belongs in notes.
//   * The repo's descriptive PC alias for this slot is cPS2Renderer::InitialiseD3D8
//     (src/render/Renderer.cpp: cRendererVtbl::Slot0_InitialiseD3D8). Also not oracle-named.
//   * The DX8 half of this body has NO PS2 twin (it is the PC/DX8 backend), so every DX-shaped
//     constant below is read off the PC bytes and is marked [inferred]; the PS2 twin only
//     cross-attests the platform-neutral parts (the screen-settings block, the /flag overrides).
// ============================================================================================

#include "Application.h" // cApplication::GetApp(): GetGraphicsSettings/GetAppName/IsEditor/RenderingOptions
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
    virtual cVertexBuffer *v17_(unsigned flags, int vertices, int uvCount, int dynamic); // slot 17, PAL 0x223bf0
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
    virtual cPS2PrimitiveBuffer *v64_(ePrimitiveType type, int numIndices); // slot 64, PAL 0x226850
    virtual void v65() {} virtual void v66() {} virtual void v67() {} virtual void v68() {}
    virtual void *v69_(void *a);                    // slot 69 (byte 0x114) [inferred] fed
                                                    //   this+0x22cd8 (the texture just loaded)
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


extern void FPUSetLowPrecisionMode();                      // FUN_004e7b10. The name is
                                                           //   src/object/AppMainLoop.cpp's existing
                                                           //   one -- reused so the address keeps ONE
                                                           //   symbol instead of minting a second.
extern void FUN_004e7b30();                                // 0x004e7b30 [inferred] its sibling
extern void FUN_004e7b40();                                // 0x004e7b40 [inferred] restores the saved FPU control word (Shutdown)
extern void FUN_004b46c0(unsigned int a);                  // 0x004b46c0 [inferred] fed DAT_0067a4ec

int  CmdLine_HasArg(char *arg);                            // 0x004b4a60 (src/platform/CmdLine.cpp)
int  CmdLine_GetArgInt(char *arg);                         // 0x004b4b30 (src/platform/CmdLine.cpp)


// The oracle-named holder. EMPTY base => the layout is exactly cRenderer's; see the NAMING block.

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
    int            notWindowed; // [ebp-0x20]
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
    const sAppGraphicsSettings &def = cApplication::GetApp()->GetGraphicsSettings();   // slot 32
    int           dev;
    int           n;
    int           i;
    sScreenSettings *scr;
    D3DPRESENT_PARAMETERS *pp = (D3DPRESENT_PARAMETERS *)((char *)this + 0x7b8);
    cRenderGroup *rg = (cRenderGroup *)rgRaw;
    width  = def.width;                                        // 0x004ac1a4
    height = def.height;
    bpp    = def.bpp;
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

    strcpy(DAT_0067a4ac, cApplication::GetApp()->GetAppName());   // 0x004ac1f2 the window title

    // Command-line overrides. The eight literals were read out of the retail image at 0x00549e38..
    // 0x00549e80 (not guessed): /options /windowed /wireframe /device /hz /bpp /height /width.
    if (CmdLine_HasArg("/width"))  width  = CmdLine_GetArgInt("/width");
    if (CmdLine_HasArg("/height")) height = CmdLine_GetArgInt("/height");
    if (CmdLine_HasArg("/bpp"))    bpp    = CmdLine_GetArgInt("/bpp");
    if (CmdLine_HasArg("/hz"))     hz     = CmdLine_GetArgInt("/hz");
    if (CmdLine_HasArg("/device")) CF4(0x7b4) = CmdLine_GetArgInt("/device");
    if (CmdLine_HasArg("/wireframe")) CF4(0xc626c) = 2;     // the D3DRS 8 value FlushRenderStates uses

    // modeFlag: the editor is ALWAYS windowed; otherwise "/windowed" decides. 0x004ac2e3
    modeFlag = (cApplication::GetApp()->IsEditor() != 0) ? 1 : CmdLine_HasArg("/windowed");

    SCR.width       = width;                               // 0x004ac309
    SCR.bpp         = bpp;
    SCR.height      = height;
    notWindowed      = (modeFlag == 0);
    SCR.notWindowed = notWindowed;
    // The divisor is the FIELD, not the local -- the OG's FIDIV reads [scr+0] back after storing it.
    SCR.aspect      = (float)height / (float)SCR.width;
    SCR.deviceOrdinal = CF4(0x7b4);

    if (CmdLine_HasArg("/options")) cApplication::GetApp()->RenderingOptions();   // 0x004ac350

    vertexBufferUsage = (SCR.f20 == 1) ? D3DUSAGE_WRITEONLY : 0; // 0x004ac39b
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
    if (EnumerateAdapters() == 0) goto fail;                 // 0x004ac3de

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
    pCurObject = (sPCAdapterInfo *)((char *)this + 0x864 + (unsigned)i * 1240);   // 0x004ac443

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
        if (cApplication::GetApp()->IsEditor() == 0) {                         // 0x004ac4c4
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
    if (pCurObject->caps.DevCaps & 0x10000) {
        if (SCR.f28 == 1) {
            CF4(0x7f0) = 0x40;                              // D3DCREATE_HARDWARE_VERTEXPROCESSING
            if (pCurObject->caps.DevCaps & 0x100000)
                CF4(0x7f0) = 0x50;                          // | D3DCREATE_PUREDEVICE
        } else {
            CF4(0x7f0) = 0x20;                              // D3DCREATE_SOFTWARE_VERTEXPROCESSING
        }
    } else {
        CF4(0x7f0) = 0x20;
    }
    if (cApplication::GetApp()->IsEditor()) CF4(0x7f0) |= 4;                   // D3DCREATE_MULTITHREADED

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

    // FloatToInt(0.0f), then four identical byte writes and one dword read-back. The OG parks the
    // float in the dead [ebp-20] slot; aliasing notWindowed to reproduce that (55.0) was a raw
    // type-pun, the plain helper call measures 54.1.
    intScratch = FloatToInt(0.0f);
    {
        unsigned char *packed = (unsigned char *)&modeFlag + 3;      // [ebp-15h] .. [ebp-18h]
        packed[ 0] = (unsigned char)intScratch;
        packed[-1] = (unsigned char)intScratch;
        packed[-2] = (unsigned char)intScratch;
        packed[-3] = (unsigned char)intScratch;
        vt->v7_(*(int *)(packed - 3));                      // 0x004ac954  the dword at [ebp-18h]
    }
    renderSetupCache.Initialise(); // 0x004ac95a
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
    // The 4x4 staging texture is opaque white.
    fmemset(fillBuf, -1, 64);

    cInitTexObjView *texObj;
    texObj = (cInitTexObjView *)vt->v69_((void *)CF4(0x22cd8));  // 0x004aca85
    texObj->v9_(&desc);                                     // 0x004aca91

    cVertexBuffer *vb;
    vb = vt->v17_(1, 12000, 0, 1);                     // 0x004aca9c
    CF4(0xc7eec) = (unsigned int)vb;
    vb->SetDirectAccess(1);                                // 0x004acaa9

    cPS2PrimitiveBuffer *ib;
    ib = vt->v64_(PRIMITIVE_TYPE_0, 18000);           // 0x004acab7
    CF4(0xc7ef0) = (unsigned int)ib;
    if (ib->Open(0, 18000, 1) == 1) {                       // 0x004acac6
        unsigned short *w = ib->indexBase;                  // +0x10
        for (i = 0; i < 3000; i++) {                        // 3000 quads, 6 indices each
            *w++ = (unsigned short)(i * 4);
            *w++ = (unsigned short)(i * 4 + 1);
            *w++ = (unsigned short)(i * 4 + 2);
            *w++ = (unsigned short)(i * 4 + 1);
            *w++ = (unsigned short)(i * 4 + 3);
            *w++ = (unsigned short)(i * 4 + 2);
        }
        ib->Close(1, 1);                                    // 0x004acb20
    }

    cPS2PrimitiveBuffer *ib2;
    ib2 = vt->v64_(PRIMITIVE_TYPE_0, 0xc00);          // 0x004acb2e
    CF4(0xc7efc) = (unsigned int)ib2;
    if (ib2->Open(0, 0xc00, 1) == 1) {
        unsigned short *w2 = ib2->indexBase;
        for (i = 0; i < 512; i++) {                         // 512 quads, same pattern
            *w2++ = (unsigned short)(i * 4);
            *w2++ = (unsigned short)(i * 4 + 1);
            *w2++ = (unsigned short)(i * 4 + 2);
            *w2++ = (unsigned short)(i * 4 + 1);
            *w2++ = (unsigned short)(i * 4 + 3);
            *w2++ = (unsigned short)(i * 4 + 2);
        }
        ib2->Close(1, 1);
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
    rg->f0 = 0;   rg->f2 = 0;   rg->f4 = 0;   rg->m_flags.m_all = 0;    // 0x004acc0e..0x004acc1d  four WORD stores
    rg->f8 = 0;   rg->fc = 0;   rg->f10 = 0;                 // 0x004acc20..0x004acc2a  three DWORDs
    rg->m_textureBlends.m_b6 = 0;                                             // 0x004acc2d
    cTextureBlend *rec;
    rec = rg->m_textureBlends.m_blends;                         // 0x004acc31  the loop walks a POINTER and
    for (i = 0; i < 4; i++) {                                //   counts down -- 0x004acc36..0x004acc4c
        rec->m_mapType = -1;                                    //   lea/mov ecx,4 + add eax,8 + dec/jnz,
        rec->m_state.m_texture  = -1;                                    //   with the base register aimed at +6 so
        rec->m_state.m_b6     = 0xf;                                   //   the two byte stores stay 3 bytes long.
        rec->m_state.m_b7     = 3;
        rec++;
    }
    rg->m_textureBlends.m_b7 = 1;                                             // 0x004acc52
    rg->m_textureBlends.m_count = 1;                                             // 0x004acc59
    rg->m_textureBlends.m_blends[0].m_mapType = 0;                                  // 0x004acc5c  slot 0 of the just-built
    rg->m_textureBlends.m_blends[0].m_state.m_texture  = 0;                                  //   record set is then overwritten
    rg->m_textureBlends.m_blends[0].m_state.m_b6     = 0;
    rg->m_textureBlends.m_blends[0].m_state.m_b7     = 0;
    rg->m_textureBlends.m_mapTypes = 1;                                             // 0x004acc70
    vt->v32_(rg);                                            // 0x004acc75  call [edx+128], ecx = this
    if (field_c7ed4 == 1) th->FUN_004acfb0();                // 0x004acc7b  [inferred] one-shot notify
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

// 0x004aec70. [inferred] PC device-capability query, no PAL twin.
int cPS2Renderer::IsMultiTextureAvailable()
{
    if (!(pCurObject->caps.DevCaps & D3DDEVCAPS_SEPARATETEXTUREMEMORIES) &&
        pCurObject->caps.MaxTextureBlendStages >= 2 &&
        pCurObject->caps.MaxSimultaneousTextures >= 2)
        return 1;
    return 0;
}


#include "Particles.h"

// 0x004df6b0. PAL 0x002c9950: PC binds state through DX8 and ignores the sizes.
void cPS2Renderer::SetupParticleRendering(int texture, eTransparencyType mode, float, float)
{
    FlushParticles();
    SetTransparency(mode);
    PrepareMovieTexture(texture);
}

// 0x004df6e0. PAL 0x002ca180 uses the same calls after a platform-specific depth test.
void cPS2Renderer::RenderParticleSetup(cParticle &particle)
{
    float width = particle.m_f38;
    float height = particle.m_size;
    SetupParticleRendering(particle.m_tex.m_handle, particle.m_mode, width, height);
    RenderParticle(particle);
}

// 0x004df760. [inferred] Flush batched particle quads, then discard/relock their VB.
// This is a PC DX8 operation; the PS2 setup uses its GS stream instead.
HRESULT g_particleDrawResult; // 0x0067bd58
void cPS2Renderer::FlushParticles()
{
    if (particleVertexCount != 0) {
        particleVB->Unlock();
        g_particleDrawResult = pDevice->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0,
            particleVertexCount, 0, particleVertexCount >> 1);
        particleVertexCount = 0;
        particleVB->Lock(0, 0x10000, &particleData, D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK);
    }
}

// cPS2Renderer::RenderLineList(Vector*,int)  (0x004e02d0, slot 78; PS2 0x227740 is a void stub). Draw `count`
// points as `count / 2` unlit, untextured, unblended position-only lines with z-bias 2, then restore bias and
// lighting.
void cPS2Renderer::RenderLineList(Vector *points, int count)
{
    cachedStreamVB = 0;
    if (cachedVShader != D3DFVF_XYZ) {
        cachedVShader = D3DFVF_XYZ;
        pDevice->SetVertexShader(D3DFVF_XYZ);
    }
    PrepareMovieTexture(-1);
    SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    SetRenderState(D3DRS_LIGHTING, 0);
    SetZBufferBias(2);
    g_particleDrawResult = pDevice->DrawPrimitiveUP(D3DPT_LINELIST, count / 2, points, sizeof(Vector));
    SetZBufferBias(0);
    SetRenderState(D3DRS_LIGHTING, 1);
}

// cPS2Renderer::SetRenderPipeline(eRenderPipeline)  (0x004e0560, slot 73; PS2 0x00227190, PS2 Renderer Setup.cpp).
// PS2 shape: END_CURRENT (14) maps the open pipeline (odd) to its closing one (+1), anything else returns
// without recording; then one switch over the pipeline; every handled path records it. The PC adds the 9/10 pair
// and cases 11..13; PS2 Begin/FinishParticleRendering (PS2 Particles.cpp, another TU) are cases 5/6 written in
// place. The SetRenderState / SetStreamSource expansions vs calls are the inline budget, not the source.
void cPS2Renderer::SetRenderPipeline(eRenderPipeline pipeline)
{
    static eRenderPipeline LastType;   // 0x0067bd70; PS2 LastType$2960 (guarded local)
    static DWord stencilRef;                  // 0x0067bd74 [inferred name] PC-only, pipelines 11/12

    if (pipeline == RENDER_PIPELINE_END_CURRENT) {
        switch (LastType) {
        case 1: pipeline = (eRenderPipeline)2; break;
        case 3: pipeline = (eRenderPipeline)4; break;
        case 5: pipeline = (eRenderPipeline)6; break;
        case 7: pipeline = (eRenderPipeline)8; break;
        case 9: pipeline = (eRenderPipeline)10; break;
        default: return;
        }
    }

    switch (pipeline) {
    case 1:
        SetZBuffer(0);
        if (field_c7ec8 == 0)
            SetStencilWrites(0);
        SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
        SetRenderState(D3DRS_SPECULARENABLE, 0);
        SetRenderState(D3DRS_LIGHTING, 0);
        PrepareMovieTexture(-1);
        break;
    case 2:
        SetRenderState(D3DRS_LIGHTING, 1);
        SetZBuffer(1);
        break;
    case 3: {
        cPS2VertexBuffer *vb = field_c7eec;
        SetStreamSource((IDirect3DVertexBuffer8 *)vb->GetHardwareBuffer(), vb->GetVertexSize(), vb->m_storage->fvf);
        GetDevice()->SetIndices((IDirect3DIndexBuffer8 *)field_c7ef0->GetHardwareBuffer(), 0);
        PrepareMovieTexture(-1);
        SetRenderState(D3DRS_SPECULARENABLE, 0);
        SetRenderState(D3DRS_LIGHTING, 0);
        SetRenderState(D3DRS_ZWRITEENABLE, 0);
        if (field_c7ec8 == 0) {
            SetRenderState(D3DRS_STENCILENABLE, 1);
            SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
            SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
            SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
            SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_INCR);
        }
        SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
        SetRenderState(D3DRS_ALPHATESTENABLE, 0);
        SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO);
        SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        break;
    }
    case 4:
        if (field_c7ec8 == 0) {
            SetRenderState(D3DRS_STENCILENABLE, 0);
            SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
            SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
            SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
            SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
        }
        SetRenderState(D3DRS_LIGHTING, 1);
        break;
    case RENDER_PIPELINE_BEGIN_PARTICLES:
        SetNoWorldMatrix();
        SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        SetRenderState(D3DRS_SPECULARENABLE, 0);
        SetRenderState(D3DRS_LIGHTING, 0);
        SetStreamSource(particleVB, 0x20, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1);
        transforms.Calculate();
        GetDevice()->SetIndices((IDirect3DIndexBuffer8 *)field_c7efc->GetHardwareBuffer(), 0);
        particleVB->Lock(0, 0x10000, &particleData, D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK);
        break;
    case RENDER_PIPELINE_END_PARTICLES:
        FlushParticles();
        particleVB->Unlock();
        SetRenderState(D3DRS_LIGHTING, 1);
        SetRenderState(D3DRS_CULLMODE, field_80c != 0 ? D3DCULL_CW : D3DCULL_CCW);
        break;
    case 7:
        SetRenderState(D3DRS_SPECULARENABLE, 0);
        SetRenderState(D3DRS_LIGHTING, 0);
        SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        SetNoWorldMatrix();
        PrepareMovieTexture(-1);
        break;
    case 8:
        SetRenderState(D3DRS_CULLMODE, field_80c != 0 ? D3DCULL_CW : D3DCULL_CCW);
        SetRenderState(D3DRS_LIGHTING, 1);
        field_c7a24 = -1;
        break;
    case 9:
        SetZBuffer(0);
        SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
        break;
    case 10:
        SetRenderState(D3DRS_CULLMODE, field_80c != 0 ? D3DCULL_CW : D3DCULL_CCW);
        SetZBuffer(1);
        break;
    case 11:
        field_c7ec8 = 1;
        stencilRef = 0;
        SetRenderState(D3DRS_STENCILENABLE, 1);
        SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
        SetRenderState(D3DRS_STENCILREF, stencilRef);
        SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
        SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
        SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
        SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
        break;
    case 12:
        SetRenderState(D3DRS_STENCILREF, ++stencilRef);
        break;
    case 13:
        SetRenderState(D3DRS_CULLMODE, field_80c != 0 ? D3DCULL_CW : D3DCULL_CCW);
        SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
        break;
    }
    LastType = pipeline;
}

// cPS2Renderer::RenderShadowVolume(int)  (0x004dffb0, slot 84; PS2 0x227780 is a void stub). Two-pass stencil
// shadow volume over the bound buffers when the stencil buffer is in use: front faces decrement, back faces
// increment (cull order flipped in mirrored mode); `count` vertices, count / 2 triangles.
void cPS2Renderer::RenderShadowVolume(int count)
{
    if (field_24570 != 1)
        return;
    g_particleDrawResult = pDevice->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, count, 0, count >> 1);
    SetRenderState(D3DRS_CULLMODE, field_80c != 0 ? D3DCULL_CCW : D3DCULL_CW);
    if (field_c7ec8 == 0)
        SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_DECR);
    g_particleDrawResult = pDevice->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, count, 0, count >> 1);
    SetRenderState(D3DRS_CULLMODE, field_80c != 0 ? D3DCULL_CW : D3DCULL_CCW);
    if (field_c7ec8 == 0)
        SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_INCR);
}

// cPS2Renderer::RenderShadow()  (0x004e00d0, slot 85; PS2 0x227790 is a void stub). Darken the pixels the shadow volumes
// have marked in the stencil buffer: one rectangle over the whole viewport.
void cPS2Renderer::RenderShadow()
{
    if (field_24570 != 1)
        return;
    sScreenVertex vertices[4];
    for (int i = 0; i < 4; i++) {
        vertices[i].z = (1.0f - transforms.nearClipDistance * 10.0f) * transforms.projection._33;
        vertices[i].rhw = 10.0f;
        vertices[i].diffuse = cBGRA(255, 255, 255, 48);
        vertices[i].specular = cBGRA(0, 0, 0, 0);
        vertices[i].uv.u = 0.0f;
        vertices[i].uv.v = 0.0f;
    }
    vertices[0].x = vertices[2].x = viewportMin.x;
    vertices[1].x = vertices[3].x = viewportSize.x + viewportMin.x;
    vertices[0].y = vertices[1].y = viewportMin.y;
    vertices[2].y = vertices[3].y = viewportSize.y + viewportMin.y;
    SetZBuffer(0);
    if (field_c7ec8 == 0) {
        SetRenderState(D3DRS_STENCILREF, 1);
        SetRenderState(D3DRS_STENCILFUNC, D3DCMP_LESSEQUAL);
        SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
    }
    SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    SetStreamSource(0, sizeof(sScreenVertex), D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1);
    g_particleDrawResult = pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(sScreenVertex));
    SetZBuffer(1);
}

// cPS2Renderer::Shutdown()  (0x004ad060, slot 1; PS2 0x227450 is a void stub). Release every live vertex
// and index buffer, the 16 viewports, the D3D device and factory, restore the FPU and cursor, free the
// display-settings block.
void cPS2Renderer::Shutdown()
{
    int i;
    FUN_004ec2c0(0);
    for (i = 0; i < 5000; i++) {
        cVertexBuffer *vb = &vertexBuffers[i];
        if (vertexBuffers[i].m_storage != 0)
            vb->Delete();
    }
    for (i = 0; i < 5000; i++) {
        cPrimitiveBuffer *ib = &indexBuffers[i];
        if (indexBuffers[i].m_allocated)
            ib->Delete();
    }
    for (i = 0; i < 16; i++)
        DeleteViewport(i);
    if (pDevice != 0) {
        pDevice->Release();
        pDevice = 0;
    }
    if (pD3D != 0) {
        pD3D->Release();
        pD3D = 0;
    }
    FUN_004e7b40();
    if (field_7f4 == 1)
        ShowCursor(1);
    if (g_screenSize != 0) {
        delete g_screenSize;
        g_screenSize = 0;
    }
}

// cPS2Renderer::RemoveTexture(int)  (0x004da1e0, slot 57; PS2 0x35d950 frees VRAM instead). Release both D3D
// textures of a resource slot, as cube or plain textures by the slot's m_bit3.
void cPS2Renderer::RemoveTexture(int texture)
{
    if (texture != -1) {
        cPS2Texture &tex = resourcePool[texture];
        for (int i = 0; i < 2; i++) {
            if (tex.m_d3dTextures[i] != 0) {
                if (tex.m_bit3 == 1)
                    ((IDirect3DCubeTexture8 *)tex.m_d3dTextures[i])->Release();
                else
                    ((IDirect3DTexture8 *)tex.m_d3dTextures[i])->Release();
                tex.m_d3dTextures[i] = 0;
            }
        }
    }
}

// ---- PC texture formats, 0x004d8800..0x004dc56b (no PS2 twins; names [inferred] unless a slot is given) ----
#include "TGAReader.h"
#include <stdlib.h>     // atoi

// 0x004d8800. Append one format the device accepts.
void cPS2Renderer::AddTextureFormat(D3DFORMAT format)
{
    sTextureFormat *entry = &formatTable[formatCount];
    if (formatCount < 64) {
        entry->format = format;
        entry->compressed = 0;
        entry->pixels.Initialise(format);
        ++formatCount;
    }
}

// 0x004d8840. Collect the usable texture formats, then pick one per texture type.
int cPS2Renderer::InitialiseTextureFormats()
{
    D3DFORMAT formats[13] = {
        D3DFMT_R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A1R5G5B5,
        D3DFMT_A4R4G4B4, D3DFMT_X4R4G4B4, D3DFMT_DXT1, D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5
    };
    int i;
    for (i = 0; i < 13; ++i) {
        D3DFORMAT format = formats[i];
        if (pD3D->CheckDeviceFormat(pCurObject->adapter, D3DDEVTYPE_HAL, displayMode.Format, 0,
                                    D3DRTYPE_TEXTURE, format) == D3D_OK)
            AddTextureFormat(format);
    }
    for (i = 0; i < 8; ++i) {
        compressedFormats[i] = &formatTable[ChooseTextureFormat(i, 1, 0)];
        textureFormats[i] = &formatTable[ChooseTextureFormat(i, 0, compressedFormats[i]->compressed)];
    }
    return 1;
}

// 0x004d9030. Mip levels down to a smaller side of 4 texels, the full-size level not counted.
int cPS2Renderer::GetMipLevels(int width, int height)
{
    int size = (unsigned)width < (unsigned)height ? width : height;
    int levels = 0;
    while (size >= 4) {
        size >>= 1;
        ++levels;
    }
    return levels;
}

// 0x004d9050. Create the system-memory texture, in the format of the texture's type.
int cPS2Renderer::CreateSystemTexture(cPS2Texture *texture, int useCompressed)
{
    if (texture->m_bit3 == 1 || texture->m_bit2 == 1)
        useCompressed = 0;
    if (texture->m_bit2 == 1) {
        texture->m_convertFormat = 0;
    } else {
        sTextureFormat *format = textureFormats[texture->m_format];
        sTextureFormat *videoFormat;
        if (useCompressed == 1)
            videoFormat = compressedFormats[texture->m_format];
        else
            videoFormat = format;
        texture->m_convertFormat = videoFormat != format;
        if (texture->m_bit3 == 1)
            gTextureResult = pDevice->CreateCubeTexture(texture->m_width, texture->m_mipLevels, 0, format->format,
                                                        D3DPOOL_SYSTEMMEM, (IDirect3DCubeTexture8 **)&texture->m_d3dTextures[0]);
        else
            gTextureResult = pDevice->CreateTexture(texture->m_width, texture->m_height, texture->m_mipLevels, 0,
                                                    format->format, D3DPOOL_SYSTEMMEM, (IDirect3DTexture8 **)&texture->m_d3dTextures[0]);
        if (gTextureResult != D3D_OK)
            return 0;
    }
    return 1;
}

// 0x004d9ae0. Bring a texture size to powers of two between 4 and the device limit (at most 1024), square
// when the device needs that.
void cPS2Renderer::ClampTextureSize(int *width, int *height, int)
{
    int limit = pCurObject->caps.MaxTextureHeight < 0x400 ? pCurObject->caps.MaxTextureHeight : 0x400;
    *width = *width > 4 ? *width : 4;
    *height = *height > 4 ? *height : 4;
    *width = Power2(*width < limit ? *width : limit);
    *height = Power2(*height < limit ? *height : limit);
    if (pCurObject->caps.TextureCaps & D3DPTEXTURECAPS_SQUAREONLY)
        *width = *height = *width > *height ? *width : *height;
}

// 0x004d9cb0 (slot 56).
int cPS2Renderer::UploadTexture(int texture, cTGABitmap &bitmap, eMapType, const char *)
{
    SetupTextureRedirection(texture, texture);
    cPS2Texture *tex = &resourcePool[texture];
    if (InitialiseTexture(tex, bitmap.m_width, bitmap.m_height, (unsigned char)bitmap.colorMapType, 0,
                          bitmap.bitsPerPixel, 0) == 0)
        return 0;
    tex->SelectFormat(bitmap, field_81c);
    int compressed;
    if (GetVideoRAMScheme() >= 5 || field_4d8 >= 6)
        compressed = bitmap.m_bit0ea;
    else
        compressed = bitmap.m_bit0e9;
    if (field_4d8 == 1 && GetVideoRAMScheme() <= 1)
        compressed = 0;
    if (CreateSystemTexture(tex, compressed) == 0) {
        tex->Remove();
        tex->m_inUse = 0;
        return 0;
    }
    if (field_c7ed4 == 1)
        CreateVideoTexture(tex);
    PrepareBitmap(bitmap);
    if (UploadMipLevels(tex, bitmap, 0) == 0)
        return 0;
    tex->UpdateVideoTexture();
    return 1;
}

// 0x004d9f20 (slot 53). An empty texture for the game to draw into.
int cPS2Renderer::CreateTexture(eBitmapType type, int texture, int width, int height, int mipLevels,
                                int &hasAlpha, int noSystemCopy)
{
    SetupTextureRedirection(texture, texture);
    cPS2Texture *tex = &resourcePool[texture];
    if (InitialiseTexture(tex, width, height, mipLevels, noSystemCopy, 0, 0) == 0)
        return 0;
    hasAlpha = 0;
    switch (type) {
    case 2:
        tex->m_format = 3;
        break;
    case 1:
        tex->m_format = 7;
        if (textureFormats[tex->m_format]->format == D3DFMT_A8R8G8B8)
            hasAlpha = 1;
        break;
    case 0:
        tex->m_format = 7;
        break;
    }
    if (CreateSystemTexture(tex, 0) == 0) {
        tex->Remove();
        tex->m_inUse = 0;
        return 0;
    }
    if (field_c7ed4 == 1)
        CreateVideoTexture(tex);
    return 1;
}

// 0x004da490 (slot 7). Lock the top level of the system copy.
int cPS2Texture::Lock(void **pixels, int, int *pitch)
{
    IDirect3DSurface8 *surface;
    D3DLOCKED_RECT rect;
    ((IDirect3DTexture8 *)m_d3dTextures[0])->GetSurfaceLevel(0, &surface);
    if (gMDRenderer.LockSurface(0, surface, &rect) == 0) {
        surface->Release();
        return 0;
    }
    *pixels = rect.pBits;
    *pitch = rect.Pitch;
    surface->Release();
    return 1;
}

// 0x004da500 (slot 8). Unlock and pass the change on to the video copy.
void cPS2Texture::Unlock(int)
{
    IDirect3DSurface8 *surface;
    ((IDirect3DTexture8 *)m_d3dTextures[0])->GetSurfaceLevel(0, &surface);
    gMDRenderer.UnlockSurface(surface);
    surface->Release();
    UpdateVideoTexture();
}

// 0x004da540 (slot 9). Copy a bitmap into the top level.
void cPS2Texture::UploadBitmap(cTGABitmap &bitmap)
{
    IDirect3DSurface8 *surface;
    D3DLOCKED_RECT rect;
    int level = 0;
    sTextureFormat *format = gMDRenderer.textureFormats[m_format];
    ((IDirect3DTexture8 *)m_d3dTextures[0])->GetSurfaceLevel(0, &surface);
    if (m_bit5 == 1)
        level = 1;
    if (gMDRenderer.LockSurface(0, surface, &rect) == 1) {
        gMDRenderer.CopyBitmap(level, bitmap, format, rect);
        gMDRenderer.UnlockSurface(surface);
    }
    surface->Release();
    UpdateVideoTexture();
}

// 0x004dabe0. The first decimal number that follows `key` in `text`.
int FindNumberAfter(const char *text, const char *key, int *number)
{
    char digits[260] = "";
    char *end = digits;
    const char *p = strstr(text, key);
    if (p != 0) {
        p += strlen(key);
        while (*p != 0) {
            while (*p >= '0' && *p <= '9')
                *end++ = *p++;
            if (end > digits) {
                *end = 0;
                *number = atoi(digits);
                return 1;
            }
            ++p;
        }
    }
    return 0;
}

// 0x004db5c0 [inferred name]. The entry of a 256-colour palette closest to a colour, among those that are as opaque.
unsigned char cPS2Renderer::FindNearestColour(const cBGRA *palette, cBGRA colour)
{
    unsigned int best = 0xffffffff;
    int nearest;
    colour.a = (colour.a & 0x80) ? 0xff : 0;
    for (unsigned int i = 0; i < 256; i++, palette++) {
        if (colour.a == palette->a) {
            unsigned int distance = (colour.r - palette->r) * (colour.r - palette->r) +
                                    (colour.g - palette->g) * (colour.g - palette->g) +
                                    (colour.b - palette->b) * (colour.b - palette->b);
            if (best > distance) {
                best = distance;
                nearest = i;
            }
        }
    }
    return nearest;
}

// 0x004db920. The format follows the bitmap depth; cards under 100 MB get at most 16 bits.
void cPS2Texture::SelectFormat(cTGABitmap &bitmap, int videoMemory)
{
    int depth = bitmap.bitsPerPixel;
    switch (depth) {
    default:
        m_format = 3;
        break;
    case 24:
        m_format = 2;
        break;
    case 16:
        m_format = 1;
        break;
    case 8:
        m_format = 0;
        break;
    }
    if (videoMemory < 0x6400000 && m_format > 1)
        m_format = 1;
    if (bitmap.m_bit0eb)
        m_format |= 4;
}

// 0x004db9c0. Release everything in video memory: the video textures, the hardware vertex and index
// buffers and the three dynamic vertex buffers.
void cPS2Renderer::ReleaseDeviceResources()
{
    int i;
    for (i = 0; i < 800; ++i) {
        if (resourcePool[i].m_inUse)
            resourcePool[i].ReleaseTexture(1);
    }
    for (i = 0; i < 128; ++i) {
        if (vertexStorage[i].allocated)
            vertexStorage[i].ReleaseHardwareBuffer();
    }
    for (i = 0; i < 5000; ++i) {
        if (indexBuffers[i].m_allocated) {
            indexBuffers[i].ReleaseHardwareBuffer();
            indexBuffers[i].m_directAccessEnabled = 0;
        }
    }
    for (i = 0; i < 5000; ++i)
        vertexBuffers[i].m_bit1 = 0;
    if (terrainVB[0] != 0) {
        terrainVB[0]->Release();
        terrainVB[0] = 0;
    }
    if (terrainVB[1] != 0) {
        terrainVB[1]->Release();
        terrainVB[1] = 0;
    }
    if (particleVB != 0) {
        particleVB->Release();
        particleVB = 0;
    }
}

// cPS2Renderer::SetLoadingState(eRendererLoadingState)  (OG 0x004dbab0, 0x121 bytes, slot 2; PS2 0x00224870). 0 = a
// level is about to load, 1 = draw while it loads, 2 = it is loaded: put everything into video memory, giving up detail
// until it fits.
int cPS2Renderer::SetLoadingState(int state)
{
    if (field_c7ed4 == 0) {
        switch (state) {
        case 0:
            ReleaseDeviceResources();
            field_c7ecc = 1;
            resourcesReady = 0;
            break;
        case 1:
            field_c7ecc = 1;
            resourcesReady = 1;
            break;
        case 2:
            if (resourcesReady == 1)
                ReleaseDeviceResources();
            CopyDefaultSkyBox();
            CreateDynamicBuffers();
            while (!CreateDeviceResources()) {
                ReleaseDeviceResources();
                if (DegradeVideoRAMScheme() == 1) {
                    if (pDevice->TestCooperativeLevel() == D3DERR_DEVICELOST)
                        return 1;
                    pDevice->Reset(&presentParameters);
                    pDevice->TestCooperativeLevel();
                    RestoreLights();
                    FlushRenderStates();
                }
                if (GetVideoRAMScheme() == 8)
                    return 0;
                CreateDynamicBuffers();
            }
            resourcesReady = 1;
            field_c7ecc = 0;
            break;
        }
    }
    return 1;
}

// [inferred] The face of a D3D cube map for a sky box side.
static inline D3DCUBEMAP_FACES GetCubeFace(int face)
{
    switch (face) {
    case 0: return D3DCUBEMAP_FACE_POSITIVE_X;
    case 1: return D3DCUBEMAP_FACE_NEGATIVE_X;
    case 2: return D3DCUBEMAP_FACE_POSITIVE_Y;
    case 3: return D3DCUBEMAP_FACE_NEGATIVE_Y;
    case 4: return D3DCUBEMAP_FACE_POSITIVE_Z;
    case 5: return D3DCUBEMAP_FACE_NEGATIVE_Z;
    }
    return D3DCUBEMAP_FACE_POSITIVE_X;
}

// 0x004d9610 [inferred name]. Drop the largest level of the system copy: a new texture of half the size takes over the
// levels that are left. Done once per texture.
void cPS2Texture::HalveSize()
{
    if (m_bit5 == 1 || m_mipLevels < 2)
        return;
    m_width >>= 1;
    m_height >>= 1;
    SetMipLevels(m_mipLevels - 1);
    m_bit5 = 1;
    IDirect3DSurface8 *surfaces[2];     // the old level and the new one
    D3DLOCKED_RECT rects[2];
    int i, j, y;
    if (m_bit3 == 1) {
        IDirect3DCubeTexture8 *oldCube = (IDirect3DCubeTexture8 *)m_d3dTextures[0];
        gMDRenderer.CreateSystemTexture(this, m_convertFormat);
        if (oldCube != 0) {
            for (i = 0; i < 6; i++) {
                D3DCUBEMAP_FACES cubeFace = GetCubeFace(i);
                for (j = 0; j < m_mipLevels; j++) {
                    oldCube->GetCubeMapSurface(cubeFace, j + 1, &surfaces[0]);
                    ((IDirect3DCubeTexture8 *)m_d3dTextures[0])->GetCubeMapSurface(cubeFace, j, &surfaces[1]);
                    if (gMDRenderer.LockSurface(0, surfaces[0], &rects[0]) == 1) {
                        if (gMDRenderer.LockSurface(0, surfaces[1], &rects[1]) == 1) {
                            for (y = (m_height >> j) - 1; y >= 0; y--)
                                fmemcpy((char *)rects[1].pBits + rects[1].Pitch * y,
                                        (char *)rects[0].pBits + rects[0].Pitch * y, rects[0].Pitch);
                            gMDRenderer.UnlockSurface(surfaces[1]);
                        }
                        gMDRenderer.UnlockSurface(surfaces[0]);
                    }
                    surfaces[1]->Release();
                    surfaces[0]->Release();
                }
            }
            oldCube->Release();
        }
    } else {
        IDirect3DTexture8 *oldTexture = (IDirect3DTexture8 *)m_d3dTextures[0];
        gMDRenderer.CreateSystemTexture(this, m_convertFormat);
        if (oldTexture != 0) {
            for (i = 0; i < m_mipLevels; i++) {
                oldTexture->GetSurfaceLevel(i + 1, &surfaces[0]);
                ((IDirect3DTexture8 *)m_d3dTextures[0])->GetSurfaceLevel(i, &surfaces[1]);
                if (gMDRenderer.LockSurface(0, surfaces[0], &rects[0]) == 1) {
                    if (gMDRenderer.LockSurface(0, surfaces[1], &rects[1]) == 1) {
                        for (y = (m_height >> i) - 1; y >= 0; y--)
                            fmemcpy((char *)rects[1].pBits + rects[1].Pitch * y,
                                    (char *)rects[0].pBits + rects[0].Pitch * y, rects[0].Pitch);
                        gMDRenderer.UnlockSurface(surfaces[1]);
                    }
                    gMDRenderer.UnlockSurface(surfaces[0]);
                }
                surfaces[1]->Release();
                surfaces[0]->Release();
            }
            oldTexture->Release();
        }
    }
}

// 0x004dc510 (slot 98).
void cPS2Renderer::SetVideoRAMScheme(int scheme)
{
    field_7ec = scheme;
    for (int i = 0; i < 8; ++i) {
        compressedFormats[i] = &formatTable[ChooseTextureFormat(i, 1, 0)];
        textureFormats[i] = &formatTable[ChooseTextureFormat(i, 0, compressedFormats[i]->compressed)];
    }
}

// ---- frame set-up and drawing helpers, 0x004dd0b0..0x004dffad ----

// 0x004dd130 (slot 3). 0 = nothing can be drawn: in the background, or the device is lost.
int cPS2Renderer::BeginRendering()
{
    if (resourcesReady != 0
        && (cApplication::GetApp()->RenderInBackground() != 0
            || (GetForegroundWindow() == (HWND)gHwnd && !IsIconic((HWND)gHwnd)))) {
        HRESULT result = pDevice->TestCooperativeLevel();
        if (result != D3DERR_DEVICELOST) {
            if (result == D3DERR_DEVICENOTRESET) {
                ReleaseDeviceResources();
                if (pDevice->Reset(&presentParameters) == D3D_OK) {
                    RestoreLights();
                    CreateDynamicBuffers();
                    CreateDeviceResources();
                }
                pDevice->TestCooperativeLevel();
                FlushRenderStates();
            }
            if (pDevice->BeginScene() == D3D_OK) {
                specularEnabled = m_detailLevel > 3 || UsingHardwareTransformation() == 1;
                PrepareDefaultTexture();
                return 1;
            }
        }
    }
    return 0;
}

// 0x004dd8d0 [inferred name].
void cPS2VertexBuffer::GetStreamInfo(sStreamInfo *info)
{
    info->buffer = m_storage->buffer;
    info->firstVertex = m_storageFirst;
    info->stride = GetVertexSize();
    info->fvf = m_storage->fvf;
}

// 0x004df720 [inferred name]. Room for one particle quad.
sParticleVertex *cPS2Renderer::AllocateParticleVertices()
{
    if (particleVertexCount + 4 > 0x800)
        FlushParticles();
    sParticleVertex *vertices = (sParticleVertex *)particleData + particleVertexCount;
    particleVertexCount += 4;
    return vertices;
}

// 0x004dfb60 [inferred name]. Hand the texture matrix of a blend's map type to the device: the map-type
// transform, combined for environment maps with the camera rotation (cube) or the sphere-map scale (flat).
void cPS2Renderer::ApplyTextureTransform(cTextureBlend *blend, int stage)
{
    sXformSlot *slot = 0;
    if (xformDirty == 1) {
        slot = &xformSlots[blend->m_mapType];
        slot->active = 1;
    }
    if (blend->m_mapType == 1 || blend->m_mapType == 9) {
        D3DMATRIX matrix;
        if (resourcePool[blend->m_state.m_texture].m_bit3 == 1) {
            if (slot != 0) {
                fmemcpy(&matrix, &transforms.envMapTransform, sizeof(matrix));
                MultiplyMatrix(matrix, slot->matrix);
                pDevice->SetTransform(gTextureTransforms[stage], &matrix);
            } else {
                pDevice->SetTransform(gTextureTransforms[stage], &transforms.envMapTransform);
            }
        } else {
            if (slot != 0) {
                fmemcpy(&matrix, &gSphereMapTransform2, sizeof(matrix));
                MultiplyMatrix(matrix, slot->matrix);
                pDevice->SetTransform(gTextureTransforms[stage], &matrix);
            } else {
                pDevice->SetTransform(gTextureTransforms[stage], &gSphereMapTransform);
            }
        }
    } else if (slot != 0) {
        pDevice->SetTransform(gTextureTransforms[stage], &slot->matrix);
    }
}

// 0x004dff90 [inferred name].
DWord cPS2Renderer::GetStageFactorColour()
{
    return stageFactorColour;
}

// 0x004dffa0 [inferred name].
DWord cPS2Renderer::GetInverseStageFactorColour()
{
    return ~stageFactorColour & 0xffffff;
}

// ---- 0x004ada60..0x004e055c, more PC bodies ----
#include "Textures.h"      // cMaterial
#include "File.h"
#include <d3dx8tex.h>

D3DMATRIX gEnvMapFlip = {            // 0x0054add0
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, -1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 1.0f
};
IDirect3DSurface8 *gScreenTarget;    // 0x0067bd68
D3DVIEWPORT8 *gScreenViewport;       // 0x0067bd6c

// 0x004ada60 [inferred name]. The display mode of the wanted depth and refresh rate (0 = any) that comes
// closest to the wanted size without passing it; the size found goes back to the caller.
int cPS2Renderer::FindDisplayMode(int *width, int *height, int *bitDepth, int *refreshRate)
{
    D3DDISPLAYMODE best;
    D3DDISPLAYMODE mode;
    int count = pD3D->GetAdapterModeCount(pCurObject->adapter);
    int smallest = 0x7fffffff;
    for (int i = 0; i < count; i++) {
        fmemclear(&mode, sizeof(mode));
        pD3D->EnumAdapterModes(pCurObject->adapter, i, &mode);
        if (*bitDepth == (int)GetFormatBitDepth(mode.Format) && (int)mode.Width <= *width && (int)mode.Height <= *height &&
            (*refreshRate == 0 || (int)mode.RefreshRate == *refreshRate)) {
            int difference = (*width - mode.Width) + (*height - mode.Height);
            if (smallest > difference) {
                smallest = difference;
                best = mode;
            }
        }
    }
    if (smallest == 0x7fffffff)
        return 0;
    *width = best.Width;
    *height = best.Height;
    field_808 = *bitDepth;
    displayMode = best;
    return 1;
}

// 0x004d9160 [inferred name]. Create the video copy of a texture: a render target when there is no system
// copy, else a texture in the video format of its type.
int cPS2Renderer::CreateVideoTexture(cPS2Texture *texture)
{
    if (texture->m_d3dTextures[0] != 0 && texture->m_d3dTextures[1] == 0) {
        HRESULT result;
        if (texture->m_bit2 == 1) {
            if (texture->m_bit3 == 1)
                result = pDevice->CreateCubeTexture(texture->m_width, texture->m_mipLevels, D3DUSAGE_RENDERTARGET,
                                                    GetDisplayFormat(), D3DPOOL_DEFAULT,
                                                    (IDirect3DCubeTexture8 **)&texture->m_d3dTextures[1]);
            else
                result = pDevice->CreateTexture(texture->m_width, texture->m_height, texture->m_mipLevels,
                                                D3DUSAGE_RENDERTARGET, GetDisplayFormat(), D3DPOOL_DEFAULT,
                                                (IDirect3DTexture8 **)&texture->m_d3dTextures[1]);
            if (result != D3D_OK)
                return 0;
        } else {
            sTextureFormat *format;
            if (texture->m_convertFormat == 1)
                format = compressedFormats[texture->m_format];
            else
                format = textureFormats[texture->m_format];
            if (texture->m_bit3 == 1)
                result = pDevice->CreateCubeTexture(texture->m_width, texture->m_mipLevels, 0, format->format,
                                                    D3DPOOL_DEFAULT, (IDirect3DCubeTexture8 **)&texture->m_d3dTextures[1]);
            else
                result = pDevice->CreateTexture(texture->m_width, texture->m_height, texture->m_mipLevels, 0,
                                                format->format, D3DPOOL_DEFAULT, (IDirect3DTexture8 **)&texture->m_d3dTextures[1]);
            if (result != D3D_OK)
                return 0;
        }
    }
    return 1;
}

// 0x004d9dc0 (slot 59). One face of a cube texture; the first face creates it, square.
int cPS2Renderer::UploadCubeTexture(int texture, cTGABitmap &bitmap, const char *, int face)
{
    cPS2Texture *tex;
    SetupTextureRedirection(texture, texture);
    if (face == 0) {
        tex = &resourcePool[texture];
        if (InitialiseTexture(tex, bitmap.m_width, bitmap.m_height, (unsigned char)bitmap.colorMapType, 0,
                              bitmap.bitsPerPixel, 1) == 0)
            return 0;
        if (tex->m_width > tex->m_height)
            tex->m_height = tex->m_width;
        if (tex->m_width < tex->m_height)
            tex->m_width = tex->m_height;
        tex->SelectFormat(bitmap, field_81c);
        int compressed;
        if (GetVideoRAMScheme() >= 5 || field_4d8 >= 6)
            compressed = bitmap.m_bit0ea;
        else
            compressed = bitmap.m_bit0e9;
        if (field_4d8 == 1 && GetVideoRAMScheme() <= 1)
            compressed = 0;
        if (CreateSystemTexture(tex, compressed) == 0) {
            tex->Remove();
            tex->m_inUse = 0;
            return 0;
        }
        if (field_c7ed4 == 1)
            CreateVideoTexture(tex);
    } else {
        tex = &resourcePool[texture];
    }
    PrepareBitmap(bitmap);
    if (UploadMipLevels(tex, bitmap, face) == 0)
        return 0;
    tex->UpdateVideoTexture();
    return 1;
}

// 0x004da020 [inferred name]. Bring the video copy up to date, through a temporary in its own format when
// that differs from the system copy's.
void cPS2Texture::UpdateVideoTexture()
{
    if (m_d3dTextures[1] == 0 || m_bit2)
        return;
    if (m_bit3 == 1) {
        for (int i = 0; i < 6; i++)
            ((IDirect3DCubeTexture8 *)m_d3dTextures[0])->AddDirtyRect(gCubeFaces[i], 0);
    } else {
        ((IDirect3DTexture8 *)m_d3dTextures[0])->AddDirtyRect(0);
    }
    if (m_convertFormat == 1) {
        IDirect3DTexture8 *texture;
        IDirect3DSurface8 *surface;
        IDirect3DSurface8 *destination;
        IDirect3DSurface8 *source;
        D3DSURFACE_DESC desc;
        HRESULT result;
        ((IDirect3DTexture8 *)m_d3dTextures[1])->GetSurfaceLevel(0, &surface);
        surface->GetDesc(&desc);
        surface->Release();
        if (m_bit3 == 1)
            result = gMDRenderer.pDevice->CreateCubeTexture(m_width, m_mipLevels, 0, desc.Format, D3DPOOL_SYSTEMMEM,
                                                            (IDirect3DCubeTexture8 **)&texture);
        else
            result = gMDRenderer.pDevice->CreateTexture(m_width, m_height, m_mipLevels, 0, desc.Format,
                                                        D3DPOOL_SYSTEMMEM, &texture);
        if (result == D3D_OK) {
            for (int i = 0; i < m_mipLevels; i++) {
                ((IDirect3DTexture8 *)m_d3dTextures[0])->GetSurfaceLevel(i, &source);
                texture->GetSurfaceLevel(i, &destination);
                D3DXLoadSurfaceFromSurface(destination, 0, 0, source, 0, 0, D3DX_FILTER_NONE, 0);
                destination->Release();
                source->Release();
            }
            gMDRenderer.pDevice->UpdateTexture(texture, m_d3dTextures[1]);
            texture->Release();
        }
    } else {
        gMDRenderer.pDevice->UpdateTexture(m_d3dTextures[0], m_d3dTextures[1]);
    }
}

// 0x004da5e0 (slot 54). Make the .MIP file of an image: the image with its smaller copies behind it, as many as the
// .BIF file asks for (100 = all). The same goes into a .NOMIP file that says it holds one level only.
int cPS2Renderer::CreateMipMaps(const char *name, const char *extension, cTGABitmap &source)
{
    cTGABitmap bitmap;
    sBitmapInfo info;
    char fileName[260];
    int i;
    strcpy(fileName, name);
    for (i = strlen(fileName); i >= 0; i--) {
        if (fileName[i] == '.') {
            strcpy(&fileName[i], extension);
            strupr(fileName);
            break;
        }
    }
    info.m_allowCompression = 1;
    info.m_recommendCompression = 1;
    info.m_mipMaps = 100;
    ReadBitmapInfo(name, &info);

    bitmap = source;
    int size;
    if (bitmap.m_width < bitmap.m_height)
        size = bitmap.m_width;
    else
        size = bitmap.m_height;
    int levels = 0;
    while (size > 0) {
        size >>= 1;
        levels++;
    }
    bitmap.SetMipMaps(levels);
    int wanted = info.m_mipMaps;
    if (strstr(name, "_PACKED") && wanted == 100)
        wanted = 0;
    if (wanted != 100) {
        if ((unsigned char)bitmap.colorMapType > wanted + 1)
            bitmap.SetMipMaps(wanted + 1);
    }
    bitmap.SetAllowCompression(info.GetAllowCompression());
    bitmap.SetRecommendCompression(info.GetRecommendCompression());
    bitmap.SetAlphaChannel(info.GetAlphaChannel());

    if (source.buf0 == 0) {
        bitmap.buf0 = 0;
    } else {
        bitmap.buf0 = cMemorySystem::GetMemorySys()->GetMemory(256 * sizeof(cBGRA), "MipMap Palette");
        fmemcpy(bitmap.buf0, source.buf0, 256 * sizeof(cBGRA));
    }
    bitmap.buf4 = cMemorySystem::GetMemorySys()->GetMemory(bitmap.GetSize(), "MipMap Bitmap");
    fmemclear(bitmap.GetData(), bitmap.GetSize());
    fmemcpy(bitmap.GetData(), source.GetPixels(), source.GetSize());

    if (bitmap.m_bit0eb == 1 && bitmap.bitsPerPixel == 8) {
        // The brightest channel becomes the alpha.
        for (i = 0; i < 256; i++) {
            cBGRA *colour = (cBGRA *)bitmap.buf0 + i;
            unsigned char alpha = colour->r > colour->g ? colour->r : colour->g;
            alpha = alpha > colour->b ? alpha : colour->b;
            colour->a = alpha;
        }
    }
    for (i = 1; i < (unsigned char)bitmap.colorMapType; i++)
        CreateMipLevel(i, bitmap);
    bitmap.SaveFile(fileName);

    for (i = strlen(fileName); i > 0; i--)
        if (fileName[i] == '.')
            break;
    bitmap.colorMapType = 1;
    strcpy(&fileName[i], ".NOMIP");
    bitmap.SaveFile(fileName);
    return 1;
}

// 0x004da9f0 [inferred name]. Mip-map settings from "<name>.BIF", or from "ALL FILES.BIF" of its directory.
int ReadBitmapInfo(const char *name, sBitmapInfo *info)
{
    int found = 0;
    char fileName[260];
    strcpy(fileName, name);
    int i;
    for (i = strlen(fileName); i >= 0; i--)
        if (fileName[i] == '.')
            break;
    if (i > 0) {
        strcpy(&fileName[i], ".BIF");
        if (!FileExists(fileName)) {
            for (i = strlen(fileName); i >= 0; i--)
                if (fileName[i] == '\\')
                    break;
            strcpy(&fileName[i + 1], "ALL FILES.BIF");
        }
        if (FileExists(fileName) == 1) {
            int opened;
            cFile file(fileName, kFileRead, &opened);
            if (opened == 1) {
                int number;
                int size = file.Size();
                char *text = (char *)cMemorySystem::GetMemorySys()->GetMemory(size + 1, "Temporary bitmap info");
                file.Read(text, size, 0);
                text[size] = 0;
                strupr(text);
                if (FindNumberAfter(text, "MIP MAPS", &number) == 1)
                    info->m_mipMaps = number;
                if (FindNumberAfter(text, "RECOMMEND COMPRESSION", &number) == 1)
                    info->m_recommendCompression = number;
                if (FindNumberAfter(text, "ALLOW COMPRESSION", &number) == 1)
                    info->m_allowCompression = number;
                if (FindNumberAfter(text, "ALPHA CHANNEL", &number) == 1)
                    info->m_alphaChannel = number;
                cMemorySystem::GetMemorySys()->FreeMemory(text);
                found = 1;
            }
        }
    }
    return found;
}

// 0x004dcf30 [inferred name]. Set the device up for a render group's material: its animator runs, a colour
// override replaces the three lit colours, and specular lighting needs a specular power.
void cPS2Renderer::ApplyMaterial(cRenderGroup &group)
{
    cMaterial *material = GetMaterial((short)group.f4);
    if (xformDirty == 1) {
        for (int i = 0; i < 9; i++)
            xformSlots[i].active = 0;
        xformDirty = 0;
    }
    material->Animate(0);
    material->GetDeviceMaterial(&currentMaterial);
    if (colorOverrideOn == 1) {
        currentMaterial.Power = 0.0f;
        currentMaterial.Ambient = colorOverride;
        currentMaterial.Diffuse = colorOverride;
        currentMaterial.Emissive = colorOverride;
        SetRenderState(D3DRS_EMISSIVEMATERIALSOURCE, 0);
        SetRenderState(D3DRS_COLORVERTEX, 0);
    }
    pDevice->SetMaterial(&currentMaterial);
    SetRenderState(D3DRS_SPECULARENABLE, *(int *)&currentMaterial.Power == 0 ? 0 : specularEnabled);
    SetTransparency(material->props.m_blendMode);
}

// 0x004dd0b0 [inferred name]. The same for a material by itself, without the colour override.
void cPS2Renderer::ApplyMaterial(int index)
{
    cMaterial *material = GetMaterial(index);
    material->GetDeviceMaterial(&currentMaterial);
    pDevice->SetMaterial(&currentMaterial);
    SetRenderState(D3DRS_SPECULARENABLE, *(int *)&currentMaterial.Power == 0 ? 0 : specularEnabled);
    SetTransparency(material->props.m_blendMode);
}

// 0x004ddeb0. a = a * b
void MultiplyMatrix(D3DMATRIX &a, const D3DMATRIX &b)
{
    D3DMATRIX product;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            product.m[i][j] = a.m[i][0] * b.m[0][j];
            product.m[i][j] += a.m[i][1] * b.m[1][j];
            product.m[i][j] += a.m[i][2] * b.m[2][j];
            product.m[i][j] += a.m[i][3] * b.m[3][j];
        }
    fmemcpy(&a, &product, sizeof(product));
}

// 0x004de160 (slot 14; PS2 0x00226710). The camera's inverse as the view matrix, and its rotation, turned a
// quarter and mirrored, as the texture matrix of environment maps.
void cPS2Renderer::SetViewMatrix(const Matrix *rotation, const Vector *position)
{
    Matrix inverse;
    inverse.Transpose(*rotation);
    Vector origin;
    origin.x = -position->x;
    origin.y = -position->y;
    origin.z = -position->z;
    origin *= inverse;
    SetTransformMatrix(&transforms.view, inverse, origin);
    pDevice->SetTransform(D3DTS_VIEW, &transforms.view);
    D3DMATRIX *envMap = &transforms.envMapTransform;
    origin = Vector(0.0f, 0.0f, 0.0f);
    SetTransformMatrix(envMap, *rotation, origin);
    D3DMATRIX turn;
    CreateRotation(Vector(0.0f, PI * 0.5f, 0.0f), &turn);
    MultiplyMatrix(*envMap, turn);
    MultiplyMatrix(*envMap, gEnvMapFlip);
}

// 0x004dfd80 (slot 60). Draw into a texture; 0 goes back to the screen and its viewport.
void cPS2Renderer::SetRenderTarget(cTexture *texture)
{
    IDirect3DSurface8 *depth;
    pDevice->GetDepthStencilSurface(&depth);
    if (texture == 0) {
        pDevice->SetRenderTarget(gScreenTarget, depth);
        pDevice->SetViewport(gScreenViewport);
        ApplyViewport(gScreenViewport);
        gScreenTarget = 0;
        gScreenViewport = 0;
    } else {
        IDirect3DSurface8 *surface;
        D3DVIEWPORT8 viewport;
        if (gScreenTarget == 0)
            pDevice->GetRenderTarget(&gScreenTarget);
        if (gScreenViewport == 0)
            gScreenViewport = &viewports[curViewportIdx].vp;
        ((IDirect3DTexture8 *)((cPS2Texture *)texture)->m_d3dTextures[1])->GetSurfaceLevel(0, &surface);
        pDevice->SetRenderTarget(surface, depth);
        viewport.X = 0;
        viewport.Y = 0;
        viewport.Width = texture->m_width;
        viewport.Height = texture->m_height;
        viewport.MinZ = 0.0f;
        viewport.MaxZ = 1.0f;
        pDevice->SetViewport(&viewport);
        ApplyViewport(&viewport);
    }
}

// 0x004e03d0 (slot 79). Draw `count` vertices (position and normal) as plain white triangles.
void cPS2Renderer::RenderTriangleList(Vector *vertices, int count)
{
    SetStreamSource(0, 0, D3DFVF_XYZ | D3DFVF_NORMAL);
    PrepareMovieTexture(-1);
    cMaterial *material = GetMaterial(0);
    material->GetDeviceMaterial(&currentMaterial);
    D3DCOLORVALUE black = { 0.0f, 0.0f, 0.0f, 0.0f };
    D3DCOLORVALUE white = { 1.0f, 1.0f, 1.0f, 1.0f };
    currentMaterial.Ambient = black;
    currentMaterial.Diffuse = white;
    currentMaterial.Emissive = black;
    pDevice->SetMaterial(&currentMaterial);
    SetRenderState(D3DRS_SPECULARENABLE, 0);
    SetRenderState(D3DRS_COLORVERTEX, 0);
    SetTransparency(0);
    g_particleDrawResult = pDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, count / 3, vertices, 2 * sizeof(Vector));
}
