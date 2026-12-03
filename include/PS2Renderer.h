#ifndef LR2_PS2RENDERER_H
#define LR2_PS2RENDERER_H

// cPS2Renderer -- the CONCRETE renderer class (PC derived vtable 0x00535554, 103 slots, 0 pure) and its one
// static instance. Kept out of Renderer.h on purpose: Renderer.h reaches ~70 TUs and this view is only
// needed where the instance is addressed DIRECTLY (`mov ecx,0x0058b140; call <slot body>` = a devirtualised
// call on a known-type object, which is what `gMDRenderer.X()` compiles to).
//
// IDENTITY (03.12.2026): the attested pointer gpRenderer (PC 0x00549dfc) is statically initialised to
// 0x0058b140, and PS2 gpRenderer (0x003a1198) to 0x003a7740 = `gMDRenderer` (LR2.MAP, 36064 bytes). So PC
// 0x0058b140 IS gMDRenderer (sibling #4413). The older views of this address -- `sLightTable
// g_lightTable58b140` (PS2Lighting.cpp / LightTable.h), `cVidRenderV` (PlayMovie.cpp) -- and the refuted
// global sibling #4405 (PS2Lights) were the same object seen through local views (open item
// `gmdrenderer-views`). The PC class keeps the PS2 class name because every override name in the PC table is
// transferred from the PS2 cPS2Renderer overrides (see Renderer.h).
//
// The 90 overrides of cRenderer's pure slots are declared so the class is not abstract (MSVC6 C2259 refuses
// even an `extern` object of an abstract class). Signatures are Renderer.h's placeholders: only slot order,
// names and PC argument COUNTS are attested.
#include "Renderer.h"

#include <windows.h>
#include <d3d8.h>      // IDirect3DDevice8 / D3DLIGHT8 (docs/reference/dx8)
#include <stddef.h>    // offsetof (layout guards only)

struct cRenderGroup;
struct sRenderSetup;
struct Vector;

// One record of the PC D3D8 light pool (stride 0x70). PS2's counterpart is sPS2Light (0xf0 in `PS2Lights`).
// Name [inferred]. Field roles from the PC bodies in src/lighting/PS2Lighting.cpp.
struct sPCLight {
    unsigned short flags;   // +0x00  bit 3 = enabled on the device (LightEnable), bit 1 = switched on
    unsigned short slot;    // +0x02  device light index LightEnable gets (zero-extended)
    float          range;   // +0x04  CommitLight's range (point range / 2^31 for directional) [inferred]
    D3DLIGHT8      light;   // +0x08  handed to IDirect3DDevice8::SetLight (0x68 bytes)
};

struct cPS2Renderer : cRenderer {
    virtual int Initialise();   // slot   0  -> PC 0x004ac130
    virtual int Shutdown();   // slot   1  -> PC 0x004ad060
    virtual int SetLoadingState(int);   // slot   2  -> PC 0x004dbab0
    virtual int BeginRendering();   // slot   3  -> PC 0x004dd130
    virtual int FinishRendering();   // slot   4  -> PC 0x004dd230
    virtual int SetBackgroundColour(int);   // slot   7  -> PC 0x004ae5c0
    virtual int EraseBackSurface(int);   // slot   8  -> PC 0x004dc9b0
    virtual int DisplayBackSurface();   // slot   9  -> PC 0x004dfb20
    virtual int SetProjectionMatrix(int, int, int, int, int, int);   // slot  10  -> PC 0x004de2e0
    virtual int SetWorldMatrix(const Matrix *, const Vector *);   // slot  11  -> PC 0x004ddf30
    virtual int SetWorldMatrix(const Quaternion *, const Vector *);   // slot  12  -> PC 0x004de080
    virtual int SetNoWorldMatrix();   // slot  13  -> PC 0x004de110
    virtual int SetViewMatrix(int, int);   // slot  14  -> PC 0x004de160
    virtual int SetupLights(int, int, int, int);   // slot  15  -> PC 0x004bf150
    virtual int GetGlobalLightDirection();   // slot  16  -> PC 0x004abef0
    virtual int CreateVertexBuffer(int, int, int, int);   // slot  17  -> PC 0x004e94b0
    virtual int FinaliseRenderGroup(int);   // slot  18  -> PC 0x004e9db0
    virtual int ProcessAndRenderGeometry(int);   // slot  19  -> PC 0x004dd460
    virtual int ProcessAndRenderGeometryNoSetup(int);   // slot  20  -> PC 0x004dd900
    virtual int ProcessPoint(int, int);   // slot  21  -> PC 0x004dd9f0
    virtual int GetProjectedSize(int, int);   // slot  22  -> PC 0x004ddb30
    virtual int TransformVector(int, int);   // slot  23  -> PC 0x004ddb70
    virtual int TransformAndProject(int, int);   // slot  24  -> PC 0x004ddc00
    virtual int TransformProjectAndScale(int, int);   // slot  25  -> PC 0x004ddce0
    virtual int CalculateMatrices();   // slot  26  -> PC 0x004abf00
    virtual int DoesMapTypeUseAlphaChannel(int);   // slot  27  -> PC 0x004e1f20
    virtual int DoesMapTypeHaveCoordSet(int);   // slot  28  -> PC 0x004e1f50
    virtual int DoesMapTypeModifyVertices(int);   // slot  29  -> PC 0x004e1f80
    virtual int IsEffectAvailable(int);   // slot  30  -> PC 0x00406cd0
    virtual int CreateRenderSetup(int);   // slot  32  -> PC 0x004e24f0
    virtual int CreateBumpMapDirections(int);   // slot  33  -> PC 0x004de460
    virtual int SetStencilBuffer(int);   // slot  34  -> PC 0x004dee20
    virtual int SetStencilWrites(int);   // slot  35  -> PC 0x004dee90
    virtual int SetStencilTestOp(int);   // slot  36  -> PC 0x004deed0
    virtual int SetStencilWriteOp(int, int, int);   // slot  37  -> PC 0x004deff0
    virtual int SetZBuffer(int);   // slot  38  -> PC 0x004dc7f0
    virtual int SetZBufferBias(int);   // slot  39  -> PC 0x004dc8c0
    virtual int SetZBufferWriteOnly();   // slot  40  -> PC 0x004dc900
    virtual int SetSkyBoxClearsZBuffer(int);   // slot  41  -> PC 0x004dc960
    virtual int SkyBoxClearsZBuffer();   // slot  42  -> PC 0x004dc990
    virtual int CreateViewport(int, int, int, int);   // slot  44  -> PC 0x004ae360
    virtual int SetViewport(int, int, int, int, int);   // slot  45  -> PC 0x004ae3d0
    virtual int SetCurrentViewport(int);   // slot  46  -> PC 0x004ae430
    virtual int DeleteViewport(int);   // slot  47  -> PC 0x004ae5a0
    virtual int SetMaterialColourOverride(int);   // slot  48  -> PC 0x004df190
    virtual int RemoveMaterialColourOverride();   // slot  49  -> PC 0x004df220
    virtual int SetTransparency(int);   // slot  50  -> PC 0x004dccc0
    virtual int SetTransparencyOverride(int);   // slot  51  -> PC 0x004df230
    virtual int RemoveTransparencyOverride();   // slot  52  -> PC 0x004df250
    virtual int CreateTexture(int, int, int, int, int, int, int);   // slot  53  -> PC 0x004d9f20
    virtual int CreateMipMaps(int, int, int);   // slot  54  -> PC 0x004da5e0
    virtual int CreateNormalMap(int, int);   // slot  55  -> PC 0x004db650
    virtual int UploadTexture(int, int, int, int);   // slot  56  -> PC 0x004d9cb0
    virtual int RemoveTexture(int);   // slot  57  -> PC 0x004da1e0
    virtual int AreCubeTexturesAvailable();   // slot  58  -> PC 0x004aeb30
    virtual int UploadCubeTexture(int, int, int, int);   // slot  59  -> PC 0x004d9dc0
    virtual int SetRenderTarget(int);   // slot  60  -> PC 0x004dfd80
    virtual int RenderOverlay(int, int);   // slot  61  -> PC 0x004df260
    virtual int RenderTerrain(int);   // slot  62  -> PC 0x004ea690
    virtual int GetTerrainGeometry(int, int, int, int, int, int);   // slot  63  -> PC 0x004eb9d0
    virtual int CreatePrimitiveBuffer(int, int);   // slot  64  -> PC 0x004e9e10
    virtual int SetFog(int);   // slot  65  -> PC 0x004dc6e0
    virtual int SetFogColour(int);   // slot  66  -> PC 0x004dc740
    virtual int SetFogRange(int, int);   // slot  67  -> PC 0x004dc790
    virtual int GetAdditionalVertexFlags(int);   // slot  68  -> PC 0x004aeb50
    virtual int GetTexture(int);   // slot  69  -> PC 0x004ac040
    virtual int CreateAVIVideoFile(int, int);   // slot  70  -> PC 0x004ea460
    virtual int SetupTextureRedirection(int, int);   // slot  71  -> PC 0x004db900
    virtual int SetTextureCoordModifier(int, int);   // slot  72  -> PC 0x004dfd10
    virtual int SetRenderPipeline(int);   // slot  73  -> PC 0x004e0560
    virtual int GetCustomAlpha();   // slot  74  -> PC 0x004ac060
    virtual int SetCustomAlpha(int);   // slot  75  -> PC 0x004ac070
    virtual int GetPerformanceStats(int);   // slot  76  -> PC 0x004ac080
    virtual int GetMaxTextureSize();   // slot  77  -> PC 0x004ac0a0
    virtual int RenderLineList(int, int);   // slot  78  -> PC 0x004e02d0
    virtual int RenderTriangleList(int, int);   // slot  79  -> PC 0x004e03d0
    virtual int RenderPolygon(int);   // slot  80  -> PC 0x004e0db0
    virtual int SetupParticleRendering(int, int, int, int);   // slot  81  -> PC 0x004df6b0
    virtual int RenderParticle(int);   // slot  82  -> PC 0x004df7d0
    virtual int RenderParticleSetup(int);   // slot  83  -> PC 0x004df6e0
    virtual int RenderShadowVolume(int);   // slot  84  -> PC 0x004dffb0
    virtual int RenderShadow();   // slot  85  -> PC 0x004e00d0
    virtual int GetShadowBuffer();   // slot  86  -> PC 0x004ac0d0
    virtual int InitialisePlatformSpecificGeometry(int, int, int, int, int, int);   // slot  87  -> PC 0x004ac0e0
    virtual int DeletePlatformSpecificGeometry(int);   // slot  88  -> PC 0x00403930
    virtual int GetPlatformSpecificGeometry(int, int, int);   // slot  89  -> PC 0x004abdd0
    virtual int SetMapTypeTransform(int, int, int);   // slot  90  -> PC 0x004e18a0
    virtual int GetNumScreenResolutions();   // slot  91  -> PC 0x004ad5a0
    virtual int GetScreenResolution(int, int, int, int, int);   // slot  92  -> PC 0x004ad5c0
    virtual int SetScreenResolution(int, int, int, int);   // slot  93  -> PC 0x004ad640

    // ---- non-virtual PC/DX8 members reached directly on gMDRenderer ----
    // 0x004aec70 -- 1 when the device can multitexture: D3DCAPS8 (@+0x820 -> caps) DevCaps lacks 0x4000
    // (D3DDEVCAPS_SEPARATETEXTUREMEMORIES) and MaxTextureBlendStages / MaxSimultaneousTextures are both > 1.
    // [name inferred from the caps fields; no PS2 twin -- PC-only]
    int  IsMultiTextureAvailable();
    // 0x004e5f90 -- try a freshly built render setup on the D3D8 device (+0x7b0); 0 = rejected.
    // [name inferred; PC-only, the PS2 CreateRenderSetup is an 8-byte stub]
    int  DrawCommitGeometry(sRenderSetup *setup, cRenderGroup *rg, int flag);

    // ---- PC D3D8 light pool (the PS2 Lighting.cpp TU, src/lighting/PS2Lighting.cpp) ----
    // PC-only helpers with no PS2 twin (PS2 writes its own `PS2Lights` pool inline); names [inferred].
    sPCLight *LookupLight(int id);                                         // 0x004bf840
    void GetD3DLight(int id, D3DLIGHT8 **out);                             // 0x004bf7a0
    void CommitLight(int id, const Vector *pos, const Vector *dir, float range);  // 0x004bf7c0

    // ---- data (only what PC bodies address; pads cover bytes nothing reconstructed touches yet) ----
    char              _pad4d4[0x7b0 - 0x4d4];         // +0x4d4 (cRenderer's modelled data ends at +0x4d4: m_detailLevel @+0x4d0)
    IDirect3DDevice8 *pDevice;                        // +0x7b0  (0x0058b8f0 when addressed off gMDRenderer)
    char              _pad7b4[0xc6290 - 0x7b4];       // +0x7b4
    // +0xc6290 -- 32 light records. COUNT [inferred] from PS2 (cLight::CreateLight scans 0x20 PS2Lights) and
    // from the PC gap to the next field Rendering.cpp's view names (+0xc7094 = 32 * 0x70 + 4).
    sPCLight          lights[32];                     // +0xc6290 .. +0xc7090
};
typedef char _chk_ps2r_dev[(offsetof(cPS2Renderer, pDevice) == 0x7b0) ? 1 : -1];
typedef char _chk_ps2r_lights[(offsetof(cPS2Renderer, lights) == 0xc6290) ? 1 : -1];
typedef char _chk_pclight[(sizeof(sPCLight) == 0x70) ? 1 : -1];

extern cPS2Renderer gMDRenderer;   // 0x0058b140 (PS2 0x003a7740)

#endif // LR2_PS2RENDERER_H