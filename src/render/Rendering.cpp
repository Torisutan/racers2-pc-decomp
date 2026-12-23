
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
#include "VertexBuffer.h"
#include "PrimitiveBuffer.h"
#include "Texture.h"   // cPS2Texture -- the element type of the renderer's 800-entry texture array

#include "PS2Renderer.h"
#include "Maths.h"

int g_hr; // 0x00653078


// Layout guards for the fields split out of padding 2026-11-30 (negative array size = VC6 static assert).
LR2_CHECK(sizeof(cPS2Texture) == 0xa0);
LR2_CHECK(sizeof(cPS2PrimitiveBuffer) == 0x30);
LR2_CHECK(sizeof(sXformSlot) == 0x44);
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
RND_AT(ambientBGRA, 0x24598); RND_AT(performance, 0x245e8); RND_AT(counterC6268, 0xc6268);
RND_AT(indexBuffers, 0x8b3e8); RND_AT(field_c626c, 0xc626c); RND_AT(colorOverrideOn, 0xc6274); RND_AT(blendOverrideMode, 0xc628c);
RND_AT(globalLightDirection, 0xc7094); RND_AT(xformSlots, 0xc70a4); RND_AT(rsShadow, 0xc734c);
RND_AT(tssShadow, 0xc7624);   RND_AT(field_c7a2c, 0xc7a2c); RND_AT(field_c7eec, 0xc7eec);
#undef RND_AT

#include "VertexBuffers.h"   // gDirectVertexAccess @0x00653010 (SetDirectAccess)
#include "Camera.h"   // g_screenSize @0x0065307c -- the display-settings block
#include "RenderQuad.h"   // cPolygon and its records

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

    if (pDevice) {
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
        SetRenderState(0x16, GetCullMode());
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
        SetRenderState(D3DRS_AMBIENT, *(DWord *)&ambientBGRA);
        if (presentParameters.MultiSampleType)
            SetRenderState(0xa1, 1);
        SetTexCoordTransformStages(1);
        SetZBuffer(1);
        SetTransparency(0);
    }
    ResetTextureStages();
    SetRenderPipeline(eRenderPipeline(0));
}

// [inferred] Cotangent of a half view angle; both projection scales go through it.
inline float Cot(float angle)
{
    float c = (float)cos(angle);
    float s = (float)sin(angle);
    return c / s;
}

// cPS2Renderer::CreateBumpMapDirections(cRenderGroup&)  (0x004de460, slot 33; an empty stub on PS2, 0x00227570). For a
// group with a bump map: find the directions in which u and v grow on every face, then give each vertex the sum of its
// faces' directions, two unit vectors per vertex. Not needed where the card can do DOTPRODUCT3.
void cPS2Renderer::CreateBumpMapDirections(cRenderGroup &group)
{
    if (IsDotProduct3Available() == 1)
        return;
    group.fc->GetVertexSize();
    Vector s;
    Vector t;
    cTextureBlend *blend = group.m_textureBlends.GetBlend(0);
    unsigned int i;
    float length;
    int uvSet;
    if (blend)
        uvSet = blend->m_state.m_b6 & 15;
    else
        uvSet = 15;
    cVertexBuffer *vertices = group.fc;
    cPrimitiveBuffer *primitives = group.f10;
    if (primitives->m_type != 0 || group.m_bumpVectors != 0)
        return;
    group.m_bumpVectors = (Vector *)cMemorySystem::GetMemorySys()->GetMemoryHigh(group.GetNumVertices() * 2 * sizeof(Vector), "Bump map vectors");
    Vector *faceDirections = (Vector *)cMemorySystem::GetMemorySys()->GetMemory(group.GetNumPrimitives() * 2 * sizeof(Vector), "FaceDirections");
    unsigned short *index = primitives->indexBase;
    Vector *sOut = faceDirections;
    Vector *tOut = faceDirections + group.f0;
    if (vertices->Open(0, group.GetNumVertices(), 0, 0) == 1) {
        for (i = 0; i < group.f0; i++) {
            Vector *p0 = vertices->GetVector(*index);
            cTextureUV *uv0 = vertices->GetTextureCoord(*index++, 0);
            Vector *p1 = vertices->GetVector(*index);
            cTextureUV *uv1 = vertices->GetTextureCoord(*index++, 0);
            Vector *p2 = vertices->GetVector(*index);
            cTextureUV *uv2 = vertices->GetTextureCoord(*index++, 0);
            float dx1 = p0->x - p1->x;
            float dy1 = p0->y - p1->y;
            float dz1 = p0->z - p1->z;
            float du1 = uv0[uvSet].u - uv1[uvSet].u;
            float dv1 = uv0[uvSet].v - uv1[uvSet].v;
            float dx2 = p1->x - p2->x;
            float dy2 = p1->y - p2->y;
            float dz2 = p1->z - p2->z;
            float du2 = uv1[uvSet].u - uv2[uvSet].u;
            float dv2 = uv1[uvSet].v - uv2[uvSet].v;
            s.x = dv2 * dx1 - dx2 * dv1;
            s.y = dv2 * dy1 - dy2 * dv1;
            s.z = dv2 * dz1 - dz2 * dv1;
            t.x = dx2 * du1 - du2 * dx1;
            t.y = dy2 * du1 - du2 * dy1;
            t.z = dz2 * du1 - du2 * dz1;
            if ((length = SquareRoot(s.GetLengthSquared())) > 0.0001f)
                s *= 1.0f / length;
            if ((length = SquareRoot(t.GetLengthSquared())) > 0.0001f)
                t *= 1.0f / length;
            *sOut++ = s;
            *tOut++ = t;
        }
        group.fc->Close(0);
    }
    tOut = faceDirections + group.f0;
    Vector *out = group.m_bumpVectors;
    for (i = 0; i < group.f2; i++) {
        s = Vector(0.0f, 0.0f, 0.0f);
        t = Vector(0.0f, 0.0f, 0.0f);
        index = primitives->indexBase;
        for (unsigned int face = 0; face < group.f0; face++) {
            for (int corner = 0; corner < 3; corner++) {
                if (*index++ == i) {
                    s += faceDirections[face];
                    t += tOut[face];
                }
            }
        }
        if ((length = SquareRoot(s.GetLengthSquared())) > 0.0001f)
            s *= 1.0f / length;
        if ((length = SquareRoot(t.GetLengthSquared())) > 0.0001f)
            t *= 1.0f / length;
        *out++ = s;
        *out++ = t;
    }
    cMemorySystem::GetMemorySys()->FreeMemory(faceDirections);
}

static float gBumpLightAngle;       // 0x0067bd60
static float gBumpMapLightAngle;    // 0x0067bd64

// The texture coordinate set of a map, 15 if the group has no such map. [inferred] The block occurs twice below.
static inline int GetTextureCoordSet(cTextureBlends &blends, int mapType)
{
    cTextureBlend *blend = blends.GetBlend(mapType);
    if (blend)
        return blend->m_state.m_b6 & 15;
    return 15;
}

// cPS2Renderer::CreateBumpMapCoords(cRenderGroup&)  (0x004de990) [inferred name], PC only. With dot-product blending the
// light direction goes into the vertex colours, otherwise into the texture coordinates of the bump map (map type 3).
// Open (journal bumpcoords-getblend-budget): the original calls GetBlend for the base map and for the texture and
// expands it only for the bump map's coordinate set; here all three are expanded.
void cPS2Renderer::CreateBumpMapCoords(cRenderGroup &group)
{
    if (IsDotProduct3Available() == 1) {
        cVertexBuffer *vertices = group.GetVertexBuffer();
        int numVertices = vertices->GetNumVertices();
        Matrix world;
        world.Set(0, 0, transforms.world._11);
        world.Set(1, 0, transforms.world._12);
        world.Set(2, 0, transforms.world._13);
        world.Set(0, 1, transforms.world._21);
        world.Set(1, 1, transforms.world._22);
        world.Set(2, 1, transforms.world._23);
        world.Set(0, 2, transforms.world._31);
        world.Set(1, 2, transforms.world._32);
        world.Set(2, 2, transforms.world._33);
        Vector light;
        light.x = sinf(gBumpLightAngle);
        light.y = 1.0f;
        light.z = cosf(gBumpLightAngle);
        light.Normalise();
        gBumpLightAngle += 0.02f;
        Vector normal;
        Matrix toLight;
        toLight.CreateReorientationMatrix(Vector(0.0f, 1.0f, 0.0f), light);
        Matrix rotation;
        rotation.GetMatMul(toLight, world);
        vertices->SetDirectAccess(1);
        if (vertices->Open(0, numVertices, 0, 0) == 1) {
            vertices->SetVertex(0);
            for (int i = 0; i < numVertices; i++) {
                normal = *vertices->GetNormal();
                normal *= rotation;
                cBGRA colour;
                colour.r = FloatToInt(normal.x * 127.0f + 128.0f);
                colour.g = FloatToInt(normal.z * 127.0f + 128.0f);
                colour.b = FloatToInt(normal.y * 127.0f + 128.0f);
                vertices->SetColour(colour);
                vertices->SetNextVertex();
            }
            vertices->Close(1);
        }
        vertices->SetDirectAccess(0);
    } else {
        Vector *directions = group.m_bumpVectors;
        cTextureBlends &blends = group.m_textureBlends;
        int baseSet = GetTextureCoordSet(blends, 0);
        int bumpSet = GetTextureCoordSet(blends, 3);
        cVertexBuffer *vertices = group.GetVertexBuffer();
        Matrix world;
        world.Set(0, 0, transforms.world._11);
        world.Set(1, 0, transforms.world._21);
        world.Set(2, 0, transforms.world._31);
        world.Set(0, 1, transforms.world._12);
        world.Set(1, 1, transforms.world._22);
        world.Set(2, 1, transforms.world._32);
        world.Set(0, 2, transforms.world._13);
        world.Set(1, 2, transforms.world._23);
        world.Set(2, 2, transforms.world._33);
        if (baseSet == 15 || bumpSet == 15 || directions == 0)
            return;
        cTextureBlend *blend = group.m_textureBlends.GetBlend(3);
        cPS2Texture *texture = &resourcePool[stageTexPool[1 + (blend ? blend->m_state.m_texture : -1)]];
        float texelU = 1.0f / texture->m_width;
        float texelV = 1.0f / texture->m_height;
        Vector light;
        light.x = sinf(gBumpMapLightAngle);
        light.y = 1.0f;
        light.z = cosf(gBumpMapLightAngle);
        light.Normalise();
        gBumpMapLightAngle += 0.002f;
        light *= world;
        if (vertices->Open(0, group.GetNumVertices(), 0, 0) == 1) {
            vertices->SetVertex(0);
            for (unsigned int i = 0; i < group.f2; i++) {
                float u = light.Dot(*directions++);
                float v = light.Dot(*directions++);
                cTextureUV uv = *vertices->GetTextureCoord(baseSet);
                uv.u += u * texelU;
                uv.v += v * texelV;
                vertices->SetTextureCoord(bumpSet, uv);
                vertices->SetNextVertex();
            }
            group.GetVertexBuffer()->Close(1);
        }
    }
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

    SetRenderState(D3DRS_CULLMODE, GetCullMode());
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
                                D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1, D3DPOOL_DEFAULT, &terrainVB0);
    if (UsingHardwareTransformation() == 0)
        pDevice->CreateVertexBuffer(field_c7edc * 28, vertexBufferUsage | D3DUSAGE_DYNAMIC,
                                    D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, D3DPOOL_DEFAULT, &terrainVB1);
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
    mat->Ambient.r = mat->Diffuse.r = mat->Specular.r = colour.r / 255.0f;
    mat->Ambient.g = mat->Diffuse.g = mat->Specular.g = colour.g / 255.0f;
    mat->Ambient.b = mat->Diffuse.b = mat->Specular.b = colour.b / 255.0f;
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

// cPS2Renderer::TransformVector(const Vector&,Vector&)  (0x004ddb70, slot 23; PS2 0x00311e70). Takes a point into view
// space with the world*view matrix. Inline assembly: the matrix is read off the global renderer, not `this`, and the three
// sums run side by side on the x87 stack. The next two functions do the same sums in C++, one after the other.
void cPS2Renderer::TransformVector(const Vector &in, Vector &out)
{
    __asm {
        mov   edx, in
        mov   eax, out
        fld   dword ptr [edx]
        fmul  gMDRenderer.transforms.worldView._11
        fld   dword ptr [edx]
        fmul  gMDRenderer.transforms.worldView._12
        fld   dword ptr [edx]
        fmul  gMDRenderer.transforms.worldView._13
        fld   dword ptr [edx+4]
        fmul  gMDRenderer.transforms.worldView._21
        fld   dword ptr [edx+4]
        fmul  gMDRenderer.transforms.worldView._22
        fld   dword ptr [edx+4]
        fmul  gMDRenderer.transforms.worldView._23
        fxch  st(2)
        faddp st(5), st
        faddp st(3), st
        faddp st(1), st
        fld   dword ptr [edx+8]
        fmul  gMDRenderer.transforms.worldView._31
        fld   dword ptr [edx+8]
        fmul  gMDRenderer.transforms.worldView._32
        fld   dword ptr [edx+8]
        fmul  gMDRenderer.transforms.worldView._33
        fxch  st(2)
        faddp st(5), st
        faddp st(3), st
        faddp st(1), st
        fxch  st(2)
        fadd  gMDRenderer.transforms.worldView._41
        fxch  st(1)
        fadd  gMDRenderer.transforms.worldView._42
        fxch  st(2)
        fadd  gMDRenderer.transforms.worldView._43
        fxch  st(1)
        fstp  dword ptr [eax]
        fstp  dword ptr [eax+8]
        fstp  dword ptr [eax+4]
    }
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
            g_graphicsPerformance.values[0] = (float)(frameCount - previousFrameCount);
            g_graphicsPerformance.values[1] = (float)(primitiveCount - previousPrimitiveCount);
            g_graphicsPerformance.values[2] = g_graphicsPerformance.values[0] > 0.0f
                ? g_graphicsPerformance.values[1] / g_graphicsPerformance.values[0]
                : g_graphicsPerformance.values[1];
            unsigned int changes = 0;
            for (int i = 0; i < 8; ++i)
                changes += textureChanges[i].first - previousTextureChanges[i].first;
            g_graphicsPerformance.values[3] = g_graphicsPerformance.values[0] > 0.0f
                ? (float)changes / g_graphicsPerformance.values[0] : (float)changes;
            g_graphicsPerformance.values[5] = g_graphicsPerformance.values[0] > 0.0f
                ? (float)(finalCounter.first - previousFinalCounter.first) / g_graphicsPerformance.values[0]
                : (float)(finalCounter.first - previousFinalCounter.first);
        }
        previousPrimitiveCount = primitiveCount;
        previousFrameCount = frameCount;
        fmemcpy(previousStateChanges, stateChanges, sizeof(stateChanges));
        fmemcpy(previousTextureChanges, textureChanges, sizeof(textureChanges));
        fmemcpy(&previousFinalCounter, &finalCounter, sizeof(finalCounter));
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
//
// The copy is inline assembly (owner-approved 22.12.2026, this function only, pinned in tools/user_rulings.py): retail
// keeps both pointers in the frame (0x004de121, 0x004de12a), then runs `mov ecx,10h / mov edi,[dest] / mov esi,[source] /
// rep movsd`. For an assignment or memcpy of 0x40 bytes VC6 loads esi and edi directly and makes no ebp frame, and
// fmemcpy has the jecxz guards and the byte tail that are missing here.
void cPS2Renderer::CommitWorldMatrix()
{
    D3DMATRIX *source = &transforms.storedWorld;
    D3DMATRIX *dest = &transforms.world;
    __asm {
        mov   ecx, 10h
        mov   edi, dest
        mov   esi, source
        rep   movsd
    }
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

// cPS2Renderer::SetWorldMatrix(const Quaternion*,const Vector*)  (0x004ddf30, emitted slot 11; PS2 0x2266c0, which makes a Matrix and
// calls the other overload). The sums are those of Matrix::operator=(const Quaternion &), written straight into the world matrix.
void cPS2Renderer::SetWorldMatrix(const Quaternion *rotation, const Vector *position)
{
    const Quaternion &q = *rotation;
    float w2 = 2.0f * q.w;
    float xx = 2.0f * q.x * q.x;
    float yy = 2.0f * q.y * q.y;
    float zz = 2.0f * q.z * q.z;
    float wx = w2 * q.x;
    float wy = w2 * q.y;
    float wz = w2 * q.z;
    float xy = 2.0f * (q.x * q.y);
    float xz = 2.0f * (q.x * q.z);
    float yz = 2.0f * (q.y * q.z);
    transforms.world._11 = 1.0f - yy - zz;
    transforms.world._21 = xy - wz;
    transforms.world._31 = xz + wy;
    transforms.world._12 = xy + wz;
    transforms.world._22 = 1.0f - xx - zz;
    transforms.world._32 = yz - wx;
    transforms.world._13 = xz - wy;
    transforms.world._23 = yz + wx;
    transforms.world._33 = 1.0f - xx - yy;
    transforms.world._41 = position->x;
    transforms.world._42 = position->y;
    transforms.world._43 = position->z;
    transforms.world._44 = 1.0f;
    transforms.world._34 = 0.0f;
    transforms.world._24 = 0.0f;
    transforms.world._14 = 0.0f;
    pDevice->SetTransform(D3DTS_WORLD, &transforms.world);
    transforms.valid = 0;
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
// color into four floats at this+0xc6278.. (each byte / 255) and set the enable flag at this+0xc6274.
void cPS2Renderer::SetColorC6274(sFogColor color)
{
    colorOverrideOn = 1;
    colorOverride.r = color.b0 * (1.0f / 255.0f);
    colorOverride.g = color.b1 * (1.0f / 255.0f);
    colorOverride.b = color.b2 * (1.0f / 255.0f);
    colorOverride.a = color.b3 * (1.0f / 255.0f);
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
// Names inferred from cAmbientLight's caller and the D3DRS_AMBIENT device operation.
void cPS2Renderer::SetAmbientColour(const sColour &colour)
{
    ambientColour = colour;
    ambientBGRA.r = FloatToInt(colour.r * 255.0f);
    ambientBGRA.g = FloatToInt(colour.g * 255.0f);
    ambientBGRA.b = FloatToInt(colour.b * 255.0f);
    ambientBGRA.a = FloatToInt(colour.a * 255.0f);
    SetRenderState(D3DRS_AMBIENT, *(DWord *)&ambientBGRA);
}

#include "Application.h" // cApplication::GetApp(): GetGraphicsSettings/GetAppName/IsEditor/RenderingOptions
#include "RenderGroup.h" // cRenderGroup + sRenderGroupRec (canonical spine header)
#include "ScratchName.h" // DAT_553888 -- the shared staging name buffer
#include "TGAReader.h"   // cBitmap -- the white 4 x 4 texture

#include "FPUControl.h"   // FPUSaveState / FPUSetLowPrecisionMode / FPURestoreState
extern void FUN_004b46c0(unsigned int a);                  // 0x004b46c0 [inferred] fed DAT_0067a4ec

int  CmdLine_HasArg(char *arg);                            // 0x004b4a60 (src/platform/CmdLine.cpp)
int  CmdLine_GetArgInt(char *arg);                         // 0x004b4b30 (src/platform/CmdLine.cpp)

// [inferred names] The last member of sScreenSize and two of its inlines. They stand here because one more member or
// inline in Camera.h changes cLegoMechRacer::SetupFootsteps 0x00446790 or cLegoMiniFig::SetupLegodudeFootsteps 0x00450e70.
struct sScreenSettings : sScreenSize {
    // Expanded in PC 0x004ac130: the ten stores, then the pointer or 0 goes to g_screenSize. PS2 has them too.
    sScreenSettings()
    {
        m_unknown10 = 0;
        ditherEnable = 1;
        antiAliasing = 0;
        writeOnlyVBs = 1;
        largeVertexStorage = 1;
        hardwareTransformAndLighting = 1;
        nVidia = 0;
        vSync = 1;
        tripleBuffer = 0;
        adapter = 0;
    }
    int adapter;            // +0x38  the adapter asked for on the command line
};
LR2_CHECK(sizeof(sScreenSettings) == 0x3c);   // PC and PS2 allocate 0x3c


// 0x004ab9e0, no PS2 counterpart. The element constructors the compiler calls from here follow it, 0x004abdb0..0x004abeb0.
cPS2Renderer::cPS2Renderer()
    : pD3D(0), pDevice(0), field_7ec(0), field_80c(0), field_810(-1), field_814(0), vertexBufferUsage(0), field_24570(0),
      field_245e4(0), counterC6268(0), field_c626c(D3DFILL_SOLID), specularEnabled(1), colorOverrideOn(0), blendOverrideOn(0),
      lightPoolTail(0), globalLightDirection(0.0f, -1.0f, 0.0f), xformDirty(0), cachedStreamVB(0), cachedVShader(0),
      field_c7a24(-1), field_c7a2c(1.0f), field_c7ec0(0), field_c7ec8(0), field_c7ecc(1), resourcesReady(0),
      field_c7ed4(0), field_c7ed8(-1), terrainVB0(0), terrainVB1(0), field_c7ee8(0), field_c7eec(0), field_c7ef0(0),
      particleVertexCount(0), particleVB(0), field_c7efc(0)
{
    int i;
    for (i = 0; i < 32; i++)
        lights[i].slot = i;
    for (i = 0; i < 800; i++)
        stageTexPool[i + 1] = i;
    for (i = 0; i < 16; i++)
        textureAddressModes[i] = D3DTADDRESS_CLAMP;
    textureAddressModes[1] = D3DTADDRESS_WRAP;
    textureAddressModes[2] = D3DTADDRESS_WRAP;
    textureAddressModes[4] = D3DTADDRESS_MIRROR;
    textureAddressModes[8] = D3DTADDRESS_MIRROR;
    if (cApplication::GetApp()->IsEditor()) {
        field_c7ed4 = 1;
        field_c7ecc = 1;
        resourcesReady = 1;
    }
}

// cPS2Renderer::Initialise() -- PC 0x004ac130, renderer vtable slot 0; PS2 0x00224d00 (LR2.MAP). The screen settings are
// shared with the PS2 twin, the Direct3D 8 part is PC-only, so its member names are [inferred].
// This compiler places locals whose address is taken by their names: Width, Height and BPP are spelled as the PS2 debug
// data spells members (cRect, sScreenResStore), Hz follows them [inferred].
int cPS2Renderer::Initialise()
{
    sAppGraphicsSettings settings = cApplication::GetApp()->GetGraphicsSettings();
    int Width = settings.width;
    int Height = settings.height;
    int BPP = settings.bpp;
    int Hz = 60;
    deviceOrdinal = -1;

    MEMORYSTATUS memory;
    fmemclear(&memory, sizeof(memory));
    GlobalMemoryStatus(&memory);
    field_81c = memory.dwTotalPhys;

    g_screenSize = new sScreenSettings;
    strcpy(DAT_0067a4ac, cApplication::GetApp()->GetAppName());

    if (CmdLine_HasArg("/width"))
        Width = CmdLine_GetArgInt("/width");
    if (CmdLine_HasArg("/height"))
        Height = CmdLine_GetArgInt("/height");
    if (CmdLine_HasArg("/bpp"))
        BPP = CmdLine_GetArgInt("/bpp");
    if (CmdLine_HasArg("/hz"))
        Hz = CmdLine_GetArgInt("/hz");
    if (CmdLine_HasArg("/device"))
        deviceOrdinal = CmdLine_GetArgInt("/device");
    if (CmdLine_HasArg("/wireframe"))
        field_c626c = D3DFILL_WIREFRAME;

    int windowed;
    if (cApplication::GetApp()->IsEditor())
        windowed = 1;
    else
        windowed = CmdLine_HasArg("/windowed");
    SetScreenMode(g_screenSize, Width, Height, BPP, windowed == 0);
    ((sScreenSettings *)g_screenSize)->adapter = deviceOrdinal;
    if (CmdLine_HasArg("/options"))
        cApplication::GetApp()->RenderingOptions();

    vertexBufferUsage = g_screenSize->writeOnlyVBs == 1 ? D3DUSAGE_WRITEONLY : 0;
    FUN_004b46c0(DAT_0067a4ec);
    if (windowed == 0)
        ShowCursor(FALSE);
    FPUSaveState();
    FPUSetLowPrecisionMode();

    pD3D = Direct3DCreate8(D3D_SDK_VERSION);
    if (pD3D == 0 || EnumerateAdapters() == 0 || adapterCount < 1)
        return 0;

    // The first adapter with hardware transform and lighting, unless the command line names one.
    int adapter;
    for (adapter = 0; adapter < adapterCount; adapter++)
        if (adapterInfo[adapter].caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT)
            break;
    if (adapter == adapterCount)
        adapter = 0;
    if (deviceOrdinal != -1 && deviceOrdinal < adapterCount)
        adapter = deviceOrdinal;
    deviceOrdinal = adapter;
    pCurObject = &adapterInfo[adapter];

    if (windowed == 1) {
        D3DDISPLAYMODE mode;
        pD3D->GetAdapterDisplayMode(0, &mode);
        Width = mode.Width;
        Height = mode.Height;
        BPP = GetFormatBitDepth(mode.Format);
        Hz = mode.RefreshRate;
        FindDisplayMode(&Width, &Height, &BPP, &Hz);
        RECT area;
        GetClientRect(DAT_0067a4a4, &area);
        displayMode.Width = area.right;
        displayMode.Height = area.bottom;
        if (cApplication::GetApp()->IsEditor() == 0)
            SetScreenMode(g_screenSize, area.right, area.bottom, BPP, 0);
        pCurObject->adapter = 0;
    } else if (FindDisplayMode(&Width, &Height, &BPP, &Hz) != 1) {
        Hz = 0;
        if (FindDisplayMode(&Width, &Height, &BPP, &Hz) != 1) {
            BPP = 16;
            if (FindDisplayMode(&Width, &Height, &BPP, &Hz) != 1)
                return 0;
        }
    }

    if ((pCurObject->caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) && g_screenSize->hardwareTransformAndLighting == 1) {
        field_7f0 = D3DCREATE_HARDWARE_VERTEXPROCESSING;
        if (pCurObject->caps.DevCaps & D3DDEVCAPS_PUREDEVICE)
            field_7f0 = D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE;
    } else {
        field_7f0 = D3DCREATE_SOFTWARE_VERTEXPROCESSING;
    }
    if (cApplication::GetApp()->IsEditor())
        field_7f0 |= D3DCREATE_MULTITHREADED;

    fmemclear(&presentParameters, sizeof(presentParameters));
    presentParameters.Windowed = windowed;
    presentParameters.EnableAutoDepthStencil = TRUE;
    presentParameters.hDeviceWindow = DAT_0067a4a4;
    presentParameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    presentParameters.MultiSampleType = D3DMULTISAMPLE_NONE;
    presentParameters.BackBufferWidth = displayMode.Width;
    presentParameters.BackBufferHeight = displayMode.Height;
    presentParameters.BackBufferFormat = displayMode.Format;
    ChooseDepthFormat();

    if (windowed == 1) {
        field_7f4 = 0;
        presentParameters.BackBufferCount = 1;
        g_hr = pD3D->CreateDevice(pCurObject->adapter, D3DDEVTYPE_HAL, DAT_0067a4a4, field_7f0, &presentParameters, &pDevice);
        if (g_hr != D3D_OK)
            return 0;
    } else {
        field_7f4 = 1;
        if (g_screenSize->antiAliasing == 1) {
            if (pD3D->CheckDeviceMultiSampleType(pCurObject->adapter, D3DDEVTYPE_HAL, displayMode.Format, windowed, D3DMULTISAMPLE_2_SAMPLES) == D3D_OK)
                presentParameters.MultiSampleType = D3DMULTISAMPLE_2_SAMPLES;
            else if (pD3D->CheckDeviceMultiSampleType(pCurObject->adapter, D3DDEVTYPE_HAL, displayMode.Format, windowed, D3DMULTISAMPLE_3_SAMPLES) == D3D_OK)
                presentParameters.MultiSampleType = D3DMULTISAMPLE_3_SAMPLES;
            else if (pD3D->CheckDeviceMultiSampleType(pCurObject->adapter, D3DDEVTYPE_HAL, displayMode.Format, windowed, D3DMULTISAMPLE_4_SAMPLES) == D3D_OK)
                presentParameters.MultiSampleType = D3DMULTISAMPLE_4_SAMPLES;
        }
        presentParameters.FullScreen_RefreshRateInHz = displayMode.RefreshRate;
        presentParameters.FullScreen_PresentationInterval = g_screenSize->vSync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
        if (g_screenSize->tripleBuffer == 1 && g_screenSize->vSync == 1)
            presentParameters.BackBufferCount = 2;
        else
            presentParameters.BackBufferCount = 1;
        g_hr = pD3D->CreateDevice(pCurObject->adapter, D3DDEVTYPE_HAL, DAT_0067a4a4, field_7f0, &presentParameters, &pDevice);
        if (g_hr != D3D_OK) {
            // The mode did not work: fall back to 640 x 480 in 16 bits.
            Width = 640;
            Height = 480;
            BPP = 16;
            Hz = 0;
            if (FindDisplayMode(&Width, &Height, &BPP, &Hz) != 1)
                return 0;
            presentParameters.BackBufferWidth = displayMode.Width;
            presentParameters.BackBufferHeight = displayMode.Height;
            presentParameters.BackBufferFormat = displayMode.Format;
            g_hr = pD3D->CreateDevice(pCurObject->adapter, D3DDEVTYPE_HAL, DAT_0067a4a4, field_7f0, &presentParameters, &pDevice);
            if (g_hr != D3D_OK)
                return 0;
        }
        SetScreenMode(g_screenSize, displayMode.Width, displayMode.Height, BPP, windowed == 0);
    }

    field_814 = pDevice->GetAvailableTextureMem();
    fmemclear(&transforms.storedWorld, sizeof(transforms.storedWorld));
    transforms.storedWorld._11 = 1.0f;
    transforms.storedWorld._22 = 1.0f;
    transforms.storedWorld._33 = 1.0f;
    transforms.storedWorld._44 = 1.0f;
    DetectNVidia();
    if (InitialiseTextureFormats() == 0)
        return 0;

    defaultViewport = CreateViewport(cRect(0, 0, displayMode.Width, displayMode.Height));
    if (defaultViewport == -1)
        return 0;
    SetCurrentViewport(defaultViewport);
    FlushRenderStates();
    cRGBA black;
    black.r = black.g = black.b = black.a = FloatToInt(0.0f);
    SetBackgroundColour(black);
    renderSetupCache.Initialise();
    FlushRenderStates();
    pDevice->LightEnable(31, TRUE);
    pDevice->LightEnable(31, FALSE);
    for (int i = 0; i < 4; i++) {
        EraseBackSurface(7);
        DisplayBackSurface();
    }

    // Texture 0 is a white 4 x 4 bitmap.
    cBitmap bitmap;
    int hasAlpha;
    stageTexPool[0] = LoadTexture(DAT_553888, 0, -1, 0, 1);
    CreateTexture(BITMAP_TYPE_1, stageTexPool[0], 4, 4, 1, hasAlpha, 0);
    unsigned char pixels[4 * 4 * 4];
    bitmap.m_unk10 = 1;
    bitmap.m_numColours = 0;
    bitmap.m_width = 4;
    bitmap.m_height = 4;
    bitmap.bitsPerPixel = 32;
    bitmap.buf4 = pixels;
    fmemset(pixels, -1, sizeof(pixels));
    ((cPS2Texture *)GetTexture(stageTexPool[0]))->UploadBitmap((cTGABitmap &)bitmap);

    field_c7eec = (cPS2VertexBuffer *)CreateVertexBuffer(1, 12000, 0, 1);
    field_c7eec->SetDirectAccess(1);
    field_c7ef0 = CreatePrimitiveBuffer(PRIMITIVE_TYPE_0, 3000 * 6);
    if (field_c7ef0->Open(0, 3000 * 6, 1) == 1) {
        unsigned short *index = field_c7ef0->indexBase;
        for (int quad = 0; quad < 3000; quad++) {
            *index++ = (unsigned short)((quad << 2) + 0);
            *index++ = (unsigned short)((quad << 2) + 1);
            *index++ = (unsigned short)((quad << 2) + 2);
            *index++ = (unsigned short)((quad << 2) + 1);
            *index++ = (unsigned short)((quad << 2) + 3);
            *index++ = (unsigned short)((quad << 2) + 2);
        }
        field_c7ef0->Close(1, 1);
    }
    field_c7efc = CreatePrimitiveBuffer(PRIMITIVE_TYPE_0, 512 * 6);
    if (field_c7efc->Open(0, 512 * 6, 1) == 1) {
        unsigned short *index = field_c7efc->indexBase;
        for (int quad = 0; quad < 512; quad++) {
            *index++ = (unsigned short)((quad << 2) + 0);
            *index++ = (unsigned short)((quad << 2) + 1);
            *index++ = (unsigned short)((quad << 2) + 2);
            *index++ = (unsigned short)((quad << 2) + 1);
            *index++ = (unsigned short)((quad << 2) + 3);
            *index++ = (unsigned short)((quad << 2) + 2);
        }
        field_c7efc->Close(1, 1);
    }
    FUN_004ec2c0(1);

    field_c7f04.m_mapTypes = 0;
    field_c7f04.m_count = 0;
    field_c7f04.m_b7 = 2;
    field_c7f04.AddBlend(0, -1, 0, 0);
    field_c7f04.AddBlend(4, -1, 1, 0);

    cRenderGroup group;
    group.m_textureBlends.Clear();
    group.m_textureBlends.AddBlend(0, 0, 0, 0);
    CreateRenderSetup(group);
    if (field_c7ed4 == 1)
        CreateDynamicBuffers();
    return 1;
}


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
        SetRenderState(D3DRS_CULLMODE, GetCullMode());
        break;
    case 7:
        SetRenderState(D3DRS_SPECULARENABLE, 0);
        SetRenderState(D3DRS_LIGHTING, 0);
        SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        SetNoWorldMatrix();
        PrepareMovieTexture(-1);
        break;
    case 8:
        SetRenderState(D3DRS_CULLMODE, GetCullMode());
        SetRenderState(D3DRS_LIGHTING, 1);
        field_c7a24 = -1;
        break;
    case 9:
        SetZBuffer(0);
        SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
        break;
    case 10:
        SetRenderState(D3DRS_CULLMODE, GetCullMode());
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
        SetRenderState(D3DRS_CULLMODE, GetCullMode());
        SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
        break;
    }
    LastType = pipeline;
}

// [inferred] The vertices of a polygon that already is in screen space.
struct sPolygonScreenVertex {
    float      x, y, z, rhw;
    cBGRA      diffuse;
    cTextureUV uv;
};
struct sPolygonScreenVertex2 {
    float      x, y, z, rhw;
    cBGRA      diffuse;
    cTextureUV uv, uv2;
};

// sRenderQuad setters (declared in RenderQuad.h, see the note there).
inline void sRenderQuad::SetTexture(int material, const cTextureUV &low, const cTextureUV &high)
{
    m_material = material;
    v[0].u = low.u;
    v[1].u = high.u;
    v[2].u = low.u;
    v[3].u = high.u;
    v[0].v = low.v;
    v[1].v = low.v;
    v[2].v = high.v;
    v[3].v = high.v;
}
inline void sRenderQuad::SetCorners(const sPoint &low, const sPoint &high)
{
    v[0].pos.x = low.x;
    v[1].pos.x = high.x;
    v[2].pos.x = low.x;
    v[3].pos.x = high.x;
    v[0].pos.y = low.y;
    v[1].pos.y = low.y;
    v[2].pos.y = high.y;
    v[3].pos.y = high.y;
}
inline void sRenderQuad::SetDepth(float z)
{
    v[0].pos.z = z;
    v[1].pos.z = z;
    v[2].pos.z = z;
    v[3].pos.z = z;
}

// cPS2Renderer::EraseBackSurface(unsigned int)  (0x004dc9b0, slot 8; PS2 0x00227470, PS2 Renderer Setup.cpp, empty there).
// Bit 0 = colour, 1 = depth, 2 = stencil. Bit 3 clears by drawing a black quad over the whole target instead of calling Clear.
// The retail code never releases the surface that GetRenderTarget returns.
// PackColour [inferred name]: retail converts blue, green, red, alpha, the order in which VC6 evaluates the arguments of a
// call (a, r, g, b). Written as one expression the order is the other way round.
static inline DWord PackColour(int a, int r, int g, int b)
{
    return ((((a << 8) | r) << 8 | g) << 8) | b;
}

int cPS2Renderer::EraseBackSurface(unsigned int what)
{
    if (what & 8) {
        sRenderQuad quad;
        IDirect3DSurface8 *surface;
        D3DSURFACE_DESC desc;
        GetDevice()->GetRenderTarget(&surface);
        surface->GetDesc(&desc);
        SetRenderPipeline(eRenderPipeline(7));
        SetZBuffer(0);
        SetRenderState(D3DRS_ZWRITEENABLE, (what >> 1) & 1);
        if ((what & 4) && field_24570 == 1) {
            SetRenderState(D3DRS_STENCILENABLE, 1);
            SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
            SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_ZERO);
        } else {
            SetRenderState(D3DRS_STENCILENABLE, 0);
        }
        quad.m_kind = 6;
        quad.m_mode = 0;
        quad.SetDepth(transforms.farClipDistance);
        quad.SetColour(cBGRA(0xff000000));
        quad.SetCorners(sPoint(0.0f, 0.0f), sPoint((float)(int)desc.Width, (float)(int)desc.Height));
        quad.SetTexture(-1, cTextureUV(0.0f, 0.0f), cTextureUV(0.0f, 0.0f));
        RenderPolygon(quad);
        SetZBuffer(1);
        SetRenderPipeline(eRenderPipeline(8));
        return 1;
    }

    DWord flags = 0;
    if (what & 1)
        flags = D3DCLEAR_TARGET;
    if (what & 2)
        flags |= D3DCLEAR_ZBUFFER;
    if ((what & 4) && field_24570 == 1)
        flags |= D3DCLEAR_STENCIL;
    if (flags != 0) {
        SetCurrentViewport(defaultViewport);
        g_particleDrawResult = GetDevice()->Clear(0, 0, flags, PackColour(FloatToInt(backgroundMaterial.Ambient.a * 255.0f), FloatToInt(backgroundMaterial.Ambient.r * 255.0f), FloatToInt(backgroundMaterial.Ambient.g * 255.0f), FloatToInt(backgroundMaterial.Ambient.b * 255.0f)), 1.0f, 0);
        if (g_particleDrawResult != 0)
            return 0;
    }
    return 1;
}

// cPS2Renderer::CreateNormalMap(const char*, cTGABitmap&)  (0x004db650, slot 55; PS2 0x00227670, PS2 Renderer Setup.cpp, empty
// there). Save a normal map made from the slopes of a height image: the palette brightness of an 8-bit one, the alpha of a
// 32-bit one. The 8-bit path does not wrap at the right edge, as in retail.
int cPS2Renderer::CreateNormalMap(const char *name, cTGABitmap &bitmap)
{
    cTGABitmap normalMap;
    if (bitmap.bitsPerPixel != 8 && bitmap.bitsPerPixel != 32)
        return 0;
    int width = bitmap.GetWidth();
    int height = bitmap.GetHeight();
    normalMap = bitmap;
    normalMap.SetNumColours(0);
    normalMap.bitsPerPixel = 32;
    normalMap.buf0 = 0;
    normalMap.buf4 = cMemorySystem::GetMemorySys()->GetMemory(width * height * 4, "Temporary normal map");
    cBGRA *palette = (cBGRA *)bitmap.buf0;
    cBGRA *out = (cBGRA *)normalMap.GetData();
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float here;
            float right;
            float below;
            if (bitmap.bitsPerPixel == 8) {
                unsigned char *pixel = (unsigned char *)bitmap.GetBuffer();
                pixel += y * width + x;
                int index = pixel[0];
                here = (palette[index].r + palette[index].g + palette[index].b) / 765.0f;
                index = pixel[1];
                right = (palette[index].r + palette[index].g + palette[index].b) / 765.0f;
                index = ((unsigned char *)bitmap.GetBuffer())[(y + 1) % height * width + x];
                below = (palette[index].r + palette[index].g + palette[index].b) / 765.0f;
            } else if (bitmap.bitsPerPixel == 32) {
                cBGRA *pixels = (cBGRA *)bitmap.GetBuffer();
                here = pixels[y * width + x].a * (1.0f / 255.0f);
                right = pixels[y * width + (x + 1) % width].a * (1.0f / 255.0f);
                below = ((cBGRA *)bitmap.GetBuffer())[(y + 1) % height * width + x].a * (1.0f / 255.0f);
            }
            sPoint delta;
            delta.x = (here - right) * 10.0f;
            delta.y = (here - below) * 10.0f;
            float scale = 1.0f / (float)sqrt(delta.x * delta.x + delta.y * delta.y + 1.0f);
            Vector normal;
            normal.Set(-(delta.x * scale), delta.y * scale, scale);
            out->r = FloatToInt(normal.x * 127.0f + 128.0f);
            out->g = FloatToInt(normal.y * 127.0f + 128.0f);
            out->b = FloatToInt(normal.z * 127.0f + 128.0f);
            out->a = 255;
            out++;
        }
    }
    normalMap.SaveFile(name);
    return 1;
}

// [inferred] The two coordinates of a point turned about the origin.
static inline float TurnedX(float x, float y, float s, float c)
{
    float along = x * c;
    float across = y * s;
    return along - across;
}
static inline float TurnedY(float x, float y, float s, float c)
{
    float along = y * c;
    float across = x * s;
    return across + along;
}

// cPS2Renderer::RenderOverlay(sOverlayProps &, cTextureBlends &)  (0x004df260, slot 61; PS2 0x00260280). Draw one overlay
// as a textured rectangle, cut to its clip window or turned about its centre.
// The angle is tested as an integer (0x004df3db). Near: `centre += half` loads centre.y first in retail (0x004df439), half.y here.
void cPS2Renderer::RenderOverlay(sOverlayProps &props, cTextureBlends &blends)
{
    sScreenVertex vertices[4];
    sOverlayProps clipped;
    sOverlayProps *overlay = &props;
    if (overlay->corner[0].x < overlay->clip[0].x || overlay->corner[0].y < overlay->clip[0].y ||
        overlay->corner[1].x > overlay->clip[1].x || overlay->corner[1].y > overlay->clip[1].y) {
        clipped = *overlay;
        if (ClipOverlay(clipped) == 0)
            return;
        overlay = &clipped;
    }
    int transparency = overlay->i44;
    if (transparency == 7 && overlay->colour.a == 255)
        transparency = 0;
    SetTransparency(transparency);
    SetRenderState(D3DRS_ZWRITEENABLE, 0);
    renderSetupCache.ApplyStage(blends, 0);
    if (*(int *)&overlay->angle != 0) {
        float angle = -overlay->angle;
        float s = (float)sin(angle);
        float c = (float)cos(angle);
        sPoint half = overlay->corner[1];
        half -= overlay->corner[0];
        half *= 0.5f;
        sPoint centre = overlay->corner[0];
        centre += half;
        centre.x *= viewportSize.x;
        centre.y *= viewportSize.y;
        centre += viewportMin;
        half.x *= viewportSize.x;
        half.y *= viewportSize.y;
        vertices[0].x = TurnedX(-half.x, -half.y, s, c) + centre.x;
        vertices[0].y = TurnedY(-half.x, -half.y, s, c) + centre.y;
        vertices[1].x = TurnedX(half.x, -half.y, s, c) + centre.x;
        vertices[1].y = TurnedY(half.x, -half.y, s, c) + centre.y;
        vertices[2].x = TurnedX(-half.x, half.y, s, c) + centre.x;
        vertices[2].y = TurnedY(-half.x, half.y, s, c) + centre.y;
        vertices[3].x = TurnedX(half.x, half.y, s, c) + centre.x;
        vertices[3].y = TurnedY(half.x, half.y, s, c) + centre.y;
    } else {
        vertices[0].x = overlay->corner[0].x * viewportSize.x + viewportMin.x;
        vertices[0].y = overlay->corner[0].y * viewportSize.y + viewportMin.y;
        vertices[1].x = overlay->corner[1].x * viewportSize.x + viewportMin.x;
        vertices[1].y = overlay->corner[0].y * viewportSize.y + viewportMin.y;
        vertices[2].x = overlay->corner[0].x * viewportSize.x + viewportMin.x;
        vertices[2].y = overlay->corner[1].y * viewportSize.y + viewportMin.y;
        vertices[3].x = overlay->corner[1].x * viewportSize.x + viewportMin.x;
        vertices[3].y = overlay->corner[1].y * viewportSize.y + viewportMin.y;
    }
    vertices[0].uv = overlay->texture.m_uv[0];
    vertices[1].uv.u = overlay->texture.m_uv[1].u;
    vertices[1].uv.v = overlay->texture.m_uv[0].v;
    vertices[2].uv.u = overlay->texture.m_uv[0].u;
    vertices[2].uv.v = overlay->texture.m_uv[1].v;
    vertices[3].uv = overlay->texture.m_uv[1];
    for (int i = 0; i < 4; i++) {
        vertices[i].z = 1.0f;
        vertices[i].rhw = 1.0f;
        vertices[i].diffuse = overlay->colour;
        vertices[i].specular = cBGRA(0, 0, 0, 0);
    }
    SetStreamSource(0, sizeof(sScreenVertex), D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1);
    g_particleDrawResult = pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(sScreenVertex));
}

// cPS2Renderer::RenderPolygon(cPolygon&)  (0x004e0db0, slot 80; PS2 0x00349cf0, Render Polygon.cpp). Draw one polygon as a
// triangle strip. The PC has eight kinds: triangle or quad, one or two textures, in the world or in screen space.
// field_c7a24 remembers which of the four vertex formats is set.
void cPS2Renderer::RenderPolygon(cPolygon &polygon)
{
    switch (polygon.m_kind) {
    case 0: {
        sRenderTri &poly = (sRenderTri &)polygon;
        if (poly.m_flags.m_bits & 0x80) {
            BindTextureHandle(0, stageTexPool[poly.m_material + 1]);
        } else {
            SetTransparency(poly.m_mode);
            PrepareMovieTexture(poly.m_material);
        }
        if (field_c7a24 != 4) {
            field_c7a24 = 4;
            SetStreamSource(0, sizeof(sQuadVertex), D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        }
        pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 1, poly.v, sizeof(sQuadVertex));
        break;
    }
    case 1: {
        sRenderPoly2 &poly = (sRenderPoly2 &)polygon;
        if (field_c7a24 != 5) {
            field_c7a24 = 5;
            SetStreamSource(0, sizeof(sQuadVertex2), D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2);
        }
        if (poly.m_flags.m_bits & 0x80) {
            BindTextureHandle(0, stageTexPool[poly.m_texture + 1]);
            BindTextureHandle(1, stageTexPool[poly.m_texture2 + 1]);
            pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 1, poly.v, sizeof(sQuadVertex2));
        } else {
            SetTransparency(poly.m_mode);
            field_c7f04.m_blends[0].m_state.m_texture = poly.m_texture;
            field_c7f04.m_blends[1].m_state.m_texture = poly.m_texture2;
            field_c7f04.m_blends[1].m_mapType = poly.m_mapType;
            int stage = 0;
            while (renderSetupCache.ApplyStage(field_c7f04, stage++) == 1)
                pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 1, poly.v, sizeof(sQuadVertex2));
        }
        break;
    }
    case 2: {
        sRenderQuad &poly = (sRenderQuad &)polygon;
        if (poly.m_flags.m_bits & 0x80) {
            BindTextureHandle(0, stageTexPool[poly.m_material + 1]);
        } else {
            SetTransparency(poly.m_mode);
            PrepareMovieTexture(poly.m_material);
        }
        if (field_c7a24 != 4) {
            field_c7a24 = 4;
            SetStreamSource(0, sizeof(sQuadVertex), D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        }
        pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, poly.v, sizeof(sQuadVertex));
        break;
    }
    case 3: {
        sRenderPoly2 &poly = (sRenderPoly2 &)polygon;
        if (field_c7a24 != 5) {
            field_c7a24 = 5;
            SetStreamSource(0, sizeof(sQuadVertex2), D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2);
        }
        if (poly.m_flags.m_bits & 0x80) {
            BindTextureHandle(0, stageTexPool[poly.m_texture + 1]);
            BindTextureHandle(1, stageTexPool[poly.m_texture2 + 1]);
            pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, poly.v, sizeof(sQuadVertex2));
        } else {
            SetTransparency(poly.m_mode);
            field_c7f04.m_blends[0].m_state.m_texture = poly.m_texture;
            field_c7f04.m_blends[1].m_state.m_texture = poly.m_texture2;
            field_c7f04.m_blends[1].m_mapType = poly.m_mapType;
            int stage = 0;
            while (renderSetupCache.ApplyStage(field_c7f04, stage++) == 1)
                pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, poly.v, sizeof(sQuadVertex2));
        }
        break;
    }
    case 4: {
        static sPolygonScreenVertex vertices[3];   // 0x0067bd00
        sRenderTri &poly = (sRenderTri &)polygon;
        if (poly.m_flags.m_bits & 0x80) {
            BindTextureHandle(0, stageTexPool[poly.m_material + 1]);
        } else {
            SetTransparency(poly.m_mode);
            PrepareMovieTexture(poly.m_material);
        }
        if (field_c7a24 != 0) {
            field_c7a24 = 0;
            SetStreamSource(0, sizeof(sPolygonScreenVertex), D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        }
        for (int i = 0; i < 3; i++) {
            vertices[i].x = poly.v[i].pos.x;
            vertices[i].y = poly.v[i].pos.y;
            vertices[i].z = (1.0f - transforms.nearClipDistance / poly.v[i].pos.z) * transforms.projection._33;
            vertices[i].rhw = 1.0f / poly.v[i].pos.z;
            vertices[i].diffuse = poly.v[i].colour;
            vertices[i].uv.u = poly.v[i].uv.u;
            vertices[i].uv.v = poly.v[i].uv.v;
        }
        pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 1, vertices, sizeof(sPolygonScreenVertex));
        break;
    }
    case 5: {
        static sPolygonScreenVertex2 vertices[3];   // 0x0067bc08
        sRenderPoly2 &poly = (sRenderPoly2 &)polygon;
        if (field_c7a24 != 1) {
            field_c7a24 = 1;
            SetStreamSource(0, sizeof(sPolygonScreenVertex2), D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX2);
        }
        for (int i = 0; i < 3; i++) {
            vertices[i].x = poly.v[i].pos.x;
            vertices[i].y = poly.v[i].pos.y;
            vertices[i].z = (1.0f - transforms.nearClipDistance / poly.v[i].pos.z) * transforms.projection._33;
            vertices[i].rhw = 1.0f / poly.v[i].pos.z;
            vertices[i].diffuse = poly.v[i].colour;
            vertices[i].uv = poly.v[i].uv;
            vertices[i].uv2 = poly.v[i].uv2;
        }
        if (poly.m_flags.m_bits & 0x80) {
            BindTextureHandle(0, stageTexPool[poly.m_texture + 1]);
            BindTextureHandle(1, stageTexPool[poly.m_texture2 + 1]);
            pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 1, vertices, sizeof(sPolygonScreenVertex2));
        } else {
            SetTransparency(poly.m_mode);
            field_c7f04.m_blends[0].m_state.m_texture = poly.m_texture;
            field_c7f04.m_blends[1].m_state.m_texture = poly.m_texture2;
            field_c7f04.m_blends[1].m_mapType = poly.m_mapType;
            int stage = 0;
            while (renderSetupCache.ApplyStage(field_c7f04, stage++) == 1)
                pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 1, vertices, sizeof(sPolygonScreenVertex2));
        }
        break;
    }
    case 6: {
        static sPolygonScreenVertex vertices[4];   // 0x0067bc90
        sRenderQuad &poly = (sRenderQuad &)polygon;
        if (poly.m_flags.m_bits & 0x80) {
            BindTextureHandle(0, stageTexPool[poly.m_material + 1]);
        } else {
            SetTransparency(poly.m_mode);
            PrepareMovieTexture(poly.m_material);
        }
        if (field_c7a24 != 0) {
            field_c7a24 = 0;
            SetStreamSource(0, sizeof(sPolygonScreenVertex), D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        }
        for (int i = 0; i < 4; i++) {
            vertices[i].x = poly.v[i].pos.x;
            vertices[i].y = poly.v[i].pos.y;
            vertices[i].z = (1.0f - transforms.nearClipDistance / poly.v[i].pos.z) * transforms.projection._33;
            vertices[i].rhw = 1.0f / poly.v[i].pos.z;
            vertices[i].diffuse = poly.v[i].colour;
            vertices[i].uv.u = poly.v[i].u;
            vertices[i].uv.v = poly.v[i].v;
        }
        pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(sPolygonScreenVertex));
        break;
    }
    case 7: {
        static sPolygonScreenVertex2 vertices[4];   // 0x0067bb78
        sRenderPoly2 &poly = (sRenderPoly2 &)polygon;
        if (field_c7a24 != 1) {
            field_c7a24 = 1;
            SetStreamSource(0, sizeof(sPolygonScreenVertex2), D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX2);
        }
        for (int i = 0; i < 4; i++) {
            vertices[i].x = poly.v[i].pos.x;
            vertices[i].y = poly.v[i].pos.y;
            vertices[i].z = (1.0f - transforms.nearClipDistance / poly.v[i].pos.z) * transforms.projection._33;
            vertices[i].rhw = 1.0f / poly.v[i].pos.z;
            vertices[i].diffuse = poly.v[i].colour;
            vertices[i].uv = poly.v[i].uv;
            vertices[i].uv2 = poly.v[i].uv2;
        }
        if (poly.m_flags.m_bits & 0x80) {
            BindTextureHandle(0, stageTexPool[poly.m_texture + 1]);
            BindTextureHandle(1, stageTexPool[poly.m_texture2 + 1]);
            pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(sPolygonScreenVertex2));
        } else {
            SetTransparency(poly.m_mode);
            field_c7f04.m_blends[0].m_state.m_texture = poly.m_texture;
            field_c7f04.m_blends[1].m_state.m_texture = poly.m_texture2;
            field_c7f04.m_blends[1].m_mapType = poly.m_mapType;
            int stage = 0;
            while (renderSetupCache.ApplyStage(field_c7f04, stage++) == 1)
                pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(sPolygonScreenVertex2));
        }
        break;
    }
    }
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
    SetRenderState(D3DRS_CULLMODE, GetCullMode());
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
    float depth = 0.1f;   // [inferred name]
    for (int i = 0; i < 4; i++) {
        vertices[i].z = (1.0f - transforms.nearClipDistance / depth) * transforms.projection._33;
        vertices[i].rhw = 1.0f / depth;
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
    FPURestoreState();
    if (field_7f4 == 1)
        ShowCursor(1);
    if (g_screenSize != 0) {
        delete g_screenSize;
        g_screenSize = 0;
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

#include "Textures.h"      // cMaterial

// 0x00536bac [inferred name]. The Direct3D primitive type of each ePrimitiveType.
D3DPRIMITIVETYPE gD3DPrimitiveTypes[6] = {
    D3DPT_TRIANGLELIST, D3DPT_TRIANGLESTRIP, D3DPT_TRIANGLEFAN, D3DPT_LINELIST, D3DPT_LINESTRIP, D3DPT_POINTLIST
};

// 0x004dd8d0 [inferred name]. Inline: ProcessAndRenderGeometryNoSetup expands it, ProcessAndRenderGeometry calls the copy
// emitted right behind it.
inline void cPS2VertexBuffer::GetStreamInfo(sStreamInfo *info)
{
    info->buffer = m_storage->buffer;
    info->firstVertex = m_storageFirst;
    info->stride = GetVertexSize();
    info->fvf = m_storage->fvf;
}

// [inferred name, inlining evidence only] Bind a vertex buffer and an index buffer, through the stream cache.
inline void cPS2Renderer::SetBuffers(cPS2VertexBuffer *vertices, cPrimitiveBuffer *primitives)
{
    sStreamInfo stream;
    vertices->GetStreamInfo(&stream);
    if (cachedStreamVB != stream.buffer) {
        cachedStreamVB = stream.buffer;
        GetDevice()->SetStreamSource(0, stream.buffer, stream.stride);
        if (cachedVShader != stream.fvf) {
            cachedVShader = stream.fvf;
            GetDevice()->SetVertexShader(stream.fvf);
        }
    }
    GetDevice()->SetIndices((IDirect3DIndexBuffer8 *)primitives->GetHardwareBuffer(), stream.firstVertex);
}

// [inferred names, inlining evidence only; owner ruling 23.12.2026] The two parts of ProcessAndRenderGeometry that retail
// expands as functions of their own: the render states a group's flags ask for, and the passes of its texture set-up.
inline void cPS2Renderer::SetGroupFlags(sRenderGroupFlags flags)
{
    groupFlags = flags;
    if (flags.m_flag8)
        SetRenderState(D3DRS_CLIPPING, 0);
    if (flags.m_all & 0xfeff) {
        if (flags.m_flag5)
            SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        if (flags.m_flag6)
            SetRenderState(D3DRS_LIGHTING, 0);
        if (flags.m_noZTest)
            SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
        if (flags.m_flag4)
            SetRenderState(D3DRS_ZWRITEENABLE, 0);
        if (flags.m_flag0)
            SetRenderState(D3DRS_ZBIAS, 2);
        if (flags.m_flag9) {
            SetRenderState(D3DRS_EMISSIVEMATERIALSOURCE, D3DMCS_COLOR1);
            SetRenderState(D3DRS_COLORVERTEX, 1);
        }
    }
}

inline void cPS2Renderer::DrawPasses(cRenderGroup &group, cPrimitiveBuffer *primitives)
{
    if (group.GetMapTypes() & 8)
        CreateBumpMapCoords(group);
    sRenderSetup *setup = renderSetupCache.Lookup(group.GetMapTypes());
    int numStages = setup->m_numStages;
    for (int i = 0; i < numStages; i++) {
        if (setup->m_stages[i].Apply(group.m_textureBlends) == 1)
            GetDevice()->DrawIndexedPrimitive(gD3DPrimitiveTypes[primitives->GetType()], 0, group.GetNumVertices(), 0, group.GetNumPrimitives());
    }
}

// cPS2Renderer::ProcessAndRenderGeometry(cRenderGroup&)  (0x004dd460, slot 19; PS2 0x002040b0, where the set-up is a
// vector-unit upload). Set the render states the group's flags ask for, draw every pass of its texture set-up, then once
// more as a wireframe in the material's light colour if flag 1 is set, and put the states back.
void cPS2Renderer::ProcessAndRenderGeometry(cRenderGroup &group)
{
    cPS2VertexBuffer *vertices = (cPS2VertexBuffer *)group.GetVertexBuffer();
    cPrimitiveBuffer *primitives = group.GetPrimitiveBuffer();
    SetGroupFlags(group.m_flags);
    ApplyMaterial(group);
    SetBuffers(vertices, primitives);
    if (!group.GetFlags().m_flag2)
        DrawPasses(group, primitives);
    if (group.GetFlags().m_flag1) {
        cMaterial *material = GetMaterial((short)group.f4);
        sColour colour = material->props.m_lightColour;
        cRGBA packed;
        packed.r = FloatToInt(colour.r * 255.0f);
        packed.g = FloatToInt(colour.g * 255.0f);
        packed.b = FloatToInt(colour.b * 255.0f);
        packed.a = FloatToInt((1.0f - material->GetTransparency()) * 255.0f);
        SetMaterialColourOverride(*(int *)&packed);
        SetRenderState(D3DRS_FILLMODE, D3DFILL_WIREFRAME);
        ApplyMaterial(group);
        PrepareMovieTexture(-1);
        GetDevice()->DrawIndexedPrimitive(gD3DPrimitiveTypes[primitives->GetType()], 0, group.GetNumVertices(), 0, group.GetNumPrimitives());
        RemoveMaterialColourOverride();
        RemoveTransparencyOverride();
        SetRenderState(D3DRS_FILLMODE, field_c626c);
    }
    if (groupFlags.m_all) {
        if (groupFlags.m_all & 0x20)
            SetRenderState(D3DRS_CULLMODE, GetCullMode());
        if (groupFlags.m_all & 0x40)
            SetRenderState(D3DRS_LIGHTING, 1);
        if (groupFlags.m_all & 8)
            SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        if (groupFlags.m_all & 0x10)
            SetRenderState(D3DRS_ZWRITEENABLE, 1);
        if (groupFlags.m_all & 1)
            SetRenderState(D3DRS_ZBIAS, 0);
        if (groupFlags.m_all & 0x200) {
            SetRenderState(D3DRS_EMISSIVEMATERIALSOURCE, 0);
            SetRenderState(D3DRS_COLORVERTEX, 0);
        }
    }
    SetRenderState(D3DRS_CLIPPING, 1);
}

// cPS2Renderer::ProcessAndRenderGeometryNoSetup(cRenderGroup&)  (0x004dd900, slot 20; PS2 0x00203d40). Draw a group with
// the render states as they are.
void cPS2Renderer::ProcessAndRenderGeometryNoSetup(cRenderGroup &group)
{
    cPS2VertexBuffer *vertices = (cPS2VertexBuffer *)group.GetVertexBuffer();
    cPrimitiveBuffer *primitives = group.GetPrimitiveBuffer();
    SetBuffers(vertices, primitives);
    D3DPRIMITIVETYPE type = gD3DPrimitiveTypes[primitives->GetType()];
    g_particleDrawResult = GetDevice()->DrawIndexedPrimitive(type, 0, group.GetNumVertices(), 0, group.GetNumPrimitives());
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

D3DMATRIX gEnvMapFlip = {            // 0x0054add0
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, -1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 1.0f
};
IDirect3DSurface8 *gScreenTarget;    // 0x0067bd68
D3DVIEWPORT8 *gScreenViewport;       // 0x0067bd6c

// cPS2Renderer::SetScreenResolution(int, int, int, int)  (0x004ad640, slot 93; PS2 0x002253f0, PS2 Renderer Setup.cpp,
// just returns 1). Full screen only: switch to the display mode, reset the device, show the loading picture while the
// device objects are made again, and step the video memory scheme down until they fit. 0 when even the last one fails.
int cPS2Renderer::SetScreenResolution(int width, int height, int bitDepth, int refreshRate)
{
    if (g_screenSize->fullScreen == 1) {
        while (refreshRate != -1) {
            if (FindDisplayMode(&width, &height, &bitDepth, &refreshRate) == 1) {
                presentParameters.BackBufferWidth = displayMode.Width;
                presentParameters.BackBufferHeight = displayMode.Height;
                presentParameters.BackBufferFormat = displayMode.Format;
                ChooseDepthFormat();
                SetScreenMode(g_screenSize, displayMode.Width, displayMode.Height, field_808, g_screenSize->fullScreen);
                SetViewport(defaultViewport, cRect(0, 0, displayMode.Width, displayMode.Height));
                break;
            }
            if (refreshRate == 0)
                refreshRate = -1;
            else if (refreshRate > 0)
                refreshRate = 0;
        }
        ReleaseDeviceResources();
        while (1) {
            if (pDevice->TestCooperativeLevel() == D3DERR_DEVICELOST)
                return 1;
            pDevice->Reset(&presentParameters);
            pDevice->TestCooperativeLevel();
            FlushRenderStates();
            sOverlayProps props;
            cTextureBlends blends;
            props.texture = sOverlayTexture(field_810, cTextureUV(0.0f, 1.0f), cTextureUV(1.0f, 0.0f));
            props.corner[0] = sPoint(0.375f, 0.47f);
            props.corner[1] = sPoint(0.625f, 0.53f);
            blends.Clear();
            blends.AddBlend(0, field_810, 0, 0);
            if (field_810 != -1 && resourcePool[field_810].m_inUse) {
                CreateVideoTexture(&resourcePool[field_810]);
                resourcePool[field_810].UpdateVideoTexture();
            }
            for (int i = 0; i < 4; i++) {
                EraseBackSurface(7);
                if (field_810 != -1) {
                    SetRenderPipeline((eRenderPipeline)9);
                    RenderOverlay(props, blends);
                    SetRenderPipeline((eRenderPipeline)10);
                }
                DisplayBackSurface();
            }
            if (field_810 != -1 && resourcePool[field_810].m_inUse)
                resourcePool[field_810].ReleaseVideoTexture();
            RestoreLights();
            CreateDynamicBuffers();
            if (CreateDeviceResources() == 1)
                break;
            ReleaseDeviceResources();
            if (DegradeVideoRAMScheme() == 0)
                break;
        }
        FlushRenderStates();
        if (GetVideoRAMScheme() == 8)
            return 0;
    }
    return 1;
}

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
        currentMaterial.Ambient = *(D3DCOLORVALUE *)&colorOverride;
        currentMaterial.Diffuse = *(D3DCOLORVALUE *)&colorOverride;
        currentMaterial.Emissive = *(D3DCOLORVALUE *)&colorOverride;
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

// 0x004dddc0 [inferred name], no PS2 counterpart. A rotation about the three axes as a D3D matrix, the elements of
// Matrix::RotAnglesToMatrix 0x004a4f60.
void CreateRotation(const Vector &angles, D3DMATRIX *matrix)
{
    float sx = sinf(angles.x), cx = cosf(angles.x);
    float sy = sinf(angles.y), cy = cosf(angles.y);
    float sz = sinf(angles.z), cz = cosf(angles.z);
    float sysx = sy * sx;
    float sycx = sy * cx;
    matrix->_11 = cz * cy;
    matrix->_12 = -(sz * cy);
    matrix->_13 = sy;
    matrix->_21 = (sysx * cz) + (sz * cx);
    matrix->_22 = (cz * cx) - (sysx * sz);
    matrix->_23 = -(cy * sx);
    matrix->_31 = (sz * sx) - (sycx * cz);
    matrix->_32 = (sycx * sz) + (cz * sx);
    matrix->_33 = (cy * cx);
    matrix->_14 = 0.0f;
    matrix->_24 = 0.0f;
    matrix->_34 = 0.0f;
    matrix->_41 = 0.0f;
    matrix->_42 = 0.0f;
    matrix->_43 = 0.0f;
    matrix->_44 = 1.0f;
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
