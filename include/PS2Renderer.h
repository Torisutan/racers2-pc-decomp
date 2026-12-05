#ifndef LR2_PS2RENDERER_H
#define LR2_PS2RENDERER_H

// cPS2Renderer: concrete PC DX8 renderer, derived vtable 0x00535554.
// Shared by the Rendering.cpp owner, lighting, movie and render-setup consumers.
// gpRenderer (0x00549dfc) points to the object at 0x0058b140. PAL gpRenderer points
// to the LR2.MAP-named gMDRenderer at 0x003a7740; sibling #4413 records the identity.
// The former sLightTable/cVidRenderV and local renderer layouts are retired.
// Inferred PC member names retain their addressing evidence below.
//
// The 90 overrides of cRenderer's pure slots are declared so the class is not abstract (MSVC6 C2259 refuses
// even an `extern` object of an abstract class). Renderer.h records the evidence for each slot.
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

#include "Texture.h"
#include "VertexBuffer.h"
#include "TextureBlends.h"
#include "RenderSetupCache.h"
#include "RenderPerformance.h"

typedef unsigned long DWord;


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

// [inferred] One PC adapter record, stride 0x4d8 (1240) in Initialise.
// D3DCAPS8 starts at +0x404: DevCaps +0x420, TextureCaps +0x440,
// TextureFilterCaps +0x444, MaxTextureWidth/Height +0x45c/+0x460,
// TextureOpCaps +0x494, blend-stage/texture counts +0x498/+0x49c.
struct sPCAdapterInfo {
    unsigned int adapter;
    char _unrecovered04[0x400]; // untouched adapter description data
    D3DCAPS8 caps;
};
typedef char _chk_adapter_stride[(sizeof(sPCAdapterInfo) == 1240) ? 1 : -1];
typedef char _chk_adapter_caps[(offsetof(sPCAdapterInfo, caps) == 0x404) ? 1 : -1];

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

// One PC map-transform slot at +0xc70a4: active flag followed by the DX8 matrix.
// PAL SetMapTypeTransform (0x207260) transposes a 3x3 into the same conceptual record.
union uXformWord { float f; int i; }; // retained for the unrelated scalar field_c7a2c
struct sXformSlot { int active; D3DMATRIX matrix; };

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
    virtual int SetWorldMatrix(const Matrix *, const Vector *);   // emitted slot 12 -> PC 0x004de080 (MSVC reverses overload group)
    virtual int SetWorldMatrix(const Quaternion *, const Vector *);   // emitted slot 11 -> PC 0x004ddf30
    virtual int SetNoWorldMatrix();   // slot  13  -> PC 0x004de110
    virtual int SetViewMatrix(int, int);   // slot  14  -> PC 0x004de160
    virtual void SetupLights(const Vector *, float, int, cActiveLights &); // slot 15 -> PC 0x004bf150; PAL 0x223560
    virtual int GetGlobalLightDirection();   // slot  16  -> PC 0x004abef0
    virtual cVertexBuffer *CreateVertexBuffer(unsigned, int, int, int); // slot 17 -> PC 0x004e94b0
    virtual void FinaliseRenderGroup(cRenderGroup &); // slot 18 -> PC 0x004e9db0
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
    virtual void CreateRenderSetup(cRenderGroup &); // slot 32 -> PC 0x004e24f0
    virtual void CreateBumpMapDirections(cRenderGroup &); // slot 33 -> PC 0x004de460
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
    virtual void SetTextureCoordModifier(cTextureBlend *, eTextureModifier); // slot 72 -> PC 0x004dfd10; PAL 0x227700
    virtual void SetRenderPipeline(eRenderPipeline);   // slot 73, PC 0x004e0560
    virtual int GetCustomAlpha();   // slot  74  -> PC 0x004ac060
    virtual int SetCustomAlpha(int);   // slot  75  -> PC 0x004ac070
    virtual void GetPerformanceStats(sGraphicsPerformance &); // slot 76, PC 0x004ac080
    virtual int GetMaxTextureSize();   // slot  77  -> PC 0x004ac0a0
    virtual int RenderLineList(int, int);   // slot  78  -> PC 0x004e02d0
    virtual int RenderTriangleList(int, int);   // slot  79  -> PC 0x004e03d0
    virtual int RenderPolygon(int);   // slot  80  -> PC 0x004e0db0
    virtual void SetupParticleRendering(int, eTransparencyType, float, float); // slot 81, PC 0x004df6b0
    virtual void RenderParticle(cParticle &);   // slot 82, PC 0x004df7d0
    virtual void RenderParticleSetup(cParticle &);   // slot  83  -> PC 0x004df6e0
    virtual int RenderShadowVolume(int);   // slot  84  -> PC 0x004dffb0
    virtual int RenderShadow();   // slot  85  -> PC 0x004e00d0
    virtual int GetShadowBuffer();   // slot  86  -> PC 0x004ac0d0
    virtual int InitialisePlatformSpecificGeometry(int, int, int, int, int, int);   // slot  87  -> PC 0x004ac0e0
    virtual int DeletePlatformSpecificGeometry(int);   // slot  88  -> PC 0x00403930
    virtual int GetPlatformSpecificGeometry(int, int, int);   // slot  89  -> PC 0x004abdd0
    virtual void SetMapTypeTransform(eMapType, Matrix &, Vector &);   // slot  90  -> PC 0x004e18a0
    virtual int GetNumScreenResolutions();   // slot  91  -> PC 0x004ad5a0
    virtual int GetScreenResolution(int, int, int, int, int);   // slot  92  -> PC 0x004ad5c0
    virtual int SetScreenResolution(int, int, int, int);   // slot  93  -> PC 0x004ad640

    // ---- non-virtual PC/DX8 members reached directly on gMDRenderer ----
    // 0x004aec70 -- 1 when the device can multitexture: D3DCAPS8 (@+0x820 -> caps) DevCaps lacks 0x4000
    // (D3DDEVCAPS_SEPARATETEXTUREMEMORIES) and MaxTextureBlendStages / MaxSimultaneousTextures are both > 1.
    // [name inferred from the caps fields; no PS2 twin -- PC-only]
    int  IsMultiTextureAvailable();
    int  IsDotProduct3Available(); // 0x004e6380 [inferred], forwards to the setup cache
    // 0x004e5f90 -- try a freshly built render setup on the D3D8 device (+0x7b0); 0 = rejected.
    // [name inferred; PC-only, the PS2 CreateRenderSetup is an 8-byte stub]
    int  DrawCommitGeometry(sRenderSetup *setup, cRenderGroup *rg, int flag);

    // PC-only texture-stage setup used by movie playback (0x004e1e60).
    // [inferred] Body resets stages, binds a stage texture and selects clamped coordinates.
    void PrepareMovieTexture(int mode);
    void PrepareDefaultTexture(); // 0x004e1fa0 [inferred], reset two-stage modulation
    // [inferred] 0x004dfec0, float RGBA input cached as D3DRS_AMBIENT.
    void SetAmbientColour(const float *rgba);

    // PC-only format helpers [inferred names]. Allocation 0x4ea080 calls both
    // with gMDRenderer in ECX, proving non-static renderer members.
    unsigned GetVertexFVF(unsigned flags, int uvCount); // 0x4e9fd0
    int TryAllocateVertexBuffer(unsigned flags, int vertices, int uvCount, int dynamic, cPS2VertexBuffer *); // PC 0x4e9420 [inferred]
    sPCVertexStorage *AllocateVertexStorage(unsigned flags, int vertices, int uvCount, int dynamic); // PC 0x4e9640 [inferred]
    int GetFVFVertexSize(unsigned fvf);                 // 0x4ea000

    // ---- PC D3D8 light pool (the PS2 Lighting.cpp TU, src/lighting/PS2Lighting.cpp) ----
    // PC-only helpers with no PS2 twin (PS2 writes its own `PS2Lights` pool inline); names [inferred].
    sPCLight *LookupLight(int id);                                         // 0x004bf840
    void GetD3DLight(int id, D3DLIGHT8 **out);                             // 0x004bf7a0
    void CommitLight(int id, const Vector *pos, const Vector *dir, float range);  // 0x004bf7c0

    // DX8 data from Rendering.cpp; field roles remain inferred where noted.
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
    sPCAdapterInfo *pCurObject;                // +0x820  current render object (its +0x444 = flags)
    char              _pad1c[0x38d8 - 0x824];     // +0x824
    // +0x38d8 -- 0xa0-stride resource pool. COUNT [inferred]: 800 records end at 0x22cd8, 4 bytes short of
    // the next attested field; only the base and stride are attested (slot 69).
    cPS2Texture       resourcePool[800];          // +0x38d8 .. 0x22cd8  the texture array (see above)

    // +0x22cd8 -- default texture followed by 800 texture redirections.
    // Constructor 0x4ab9e0 initializes entries 1..800 to their texture indices;
    // 0x4e1fa0 reads entry 0 and slot 71 writes texture+1.
    int               stageTexPool[801];           // +0x22cd8 .. 0x2395c
    char              _pad1e[0x24360 - 0x2395c];  // +0x2395c
    sViewportRec      viewports[16];              // +0x24360  (stride 0x1c, ends 0x24520)
    char              _padv[0x24524 - 0x24520];   // +0x24520
    int               curViewportIdx;             // +0x24524
    char              _pad2a[0x2456c - 0x24528];  // +0x24528
    DWord             vertexBufferUsage;           // +0x2456c, D3DUSAGE_WRITEONLY selector [inferred]
    int               field_24570;                 // +0x24570  stencil/feature mode (== 1 gates slots 34/35/37)
    int               ambientUnknown;              // +0x24574 [inferred, role unknown]
    D3DCOLORVALUE      ambientColour;               // +0x24578
    char              _pad24588[0x24598 - 0x24588];
    union {
        DWord field_24598;                        // +0x24598 D3DRS_AMBIENT
        struct { unsigned char b, g, r, a; } ambientBGRA;
    };
    char              _pad2b[0x245e8 - 0x2459c];  // +0x2459c
    cPCPerformanceCounters performance;            // +0x245e8 .. 0x25148
    cRenderSetupCache renderSetupCache;              // +0x25148
    cTextureBlends    textureBlends;              // +0x28740 .. 0x28768
    cPS2VertexBuffer  vertexBuffers[5000];         // +0x28768 .. 0x8a1e8
    sPCVertexStorage  vertexStorage[128];          // +0x8a1e8 .. 0x8b3e8
    cDX8IndexBuffer   indexBuffers[5000];         // +0x8b3e8 .. 0xc5d68 (ctor loop: 0x1388 x `call 0x004abe30`)
    char              _pad2b3[0xc6268 - 0xc5d68]; // +0xc5d68
    int               counterC6268;                // +0xc6268  slot 41 inc/dec, slot 42 tests > 0 (unsigned)
    DWord             field_c626c;                 // +0xc626c  value written to D3DRS 8 in Flush
    char              _pad2c[0xc6274 - 0xc6270];  // +0xc6270
    int               colorOverrideOn;             // +0xc6274  slot 48 sets 1, slot 49 clears
    float             colorOverride[4];            // +0xc6278  slot 48: byte * g_colorScale per channel
    int               blendOverrideOn;             // +0xc6288  slot 51 sets 1, slot 52 clears
    int               blendOverrideMode;           // +0xc628c  forced mode SetBlendMode uses when on
    sPCLight          lights[32];                  // +0xc6290
    int               lightPoolTail;               // +0xc7090 [inferred, role unknown]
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
    char              _pad3b[0xc7ec4 - 0xc7a30];  // +0xc7a30
    int               field_c7ec4;                // +0xc7ec4, render-setup cache mode
    char              _unknownC7ec8[0xc7ed4 - 0xc7ec8];
    int               field_c7ed4;                // +0xc7ed4, gates immediate hardware-buffer creation
    char              _pad3c[0xc7eec - 0xc7ed8];
    int               field_c7eec;                 // +0xc7eec  slot 86 getter
    int               _unknownC7ef0;
    int               particleVertexCount;         // +0xc7ef4 [inferred]
    IDirect3DVertexBuffer8 *particleVB;              // +0xc7ef8
    int               _unknownC7efc;
    BYTE             *particleData;                // +0xc7f00 Lock output



    // Existing PC helper names [inferred]; shared ownership replaces the local class.
    // [inferred inline helper] Identical cached texture binding in 0x4e1e60/0x4e1fa0.
    void BindTextureHandle(int stage, int texture)
    {
        if (samplerDirty[stage] != texture) {
            samplerDirty[stage] = texture;
            pDevice->SetTexture(stage, (IDirect3DBaseTexture8 *)resourcePool[texture].m_i98);
        }
    }

    void FlushParticles(); // 0x004df760 [inferred]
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
    // tiny vtable accessors (0x4ac030..0x4ac090 cluster). Field meanings unconfirmed -> local names.
    int   Get24570();                             // slot 31
    void *GetResourceSlot(int idx);               // slot 69 (0xa0-stride pool @+0x38d8)
    float GetC7a2c();                             // slot 74
    void  SetC7a2c(DWord v);                      // slot 75
    void *GetC7094Ptr();                          // slot 16 (&this->field_c7094)
    int   SunIsVisibleAt(int a, int b, int c);    // slot 43 (stub -> 0)
    HRESULT EndScene();                           // slot 4  (pDevice->EndScene forwarder)
    int  PresentAndInvalidate();                  // slot 9  (Present + invalidate sampler cache)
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
// FUN_004ae310 -- write-through texture-stage-state cache, keyed by (stage<<5)|type. `inline` so the
// compiler treats it the way the OG's class-body member was treated: repeated calls in
// ResetTextureStages inline until the per-caller budget is spent, then emit as real calls.
inline void cPS2Renderer::SetTextureStageState(DWord stage, DWord type, DWord value)
{
    DWord *p = &tssShadow[(stage << 5) | type];
    if (*p != value) {
        *p = value;
        pDevice->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)type, value);
    }
}

typedef char _chk_ps2r_cache[(offsetof(cPS2Renderer, renderSetupCache) == 0x25148) ? 1 : -1];
typedef char _chk_ps2r_vertices[(offsetof(cPS2Renderer, vertexBuffers) == 0x28768) ? 1 : -1];
typedef char _chk_ps2r_storage[(offsetof(cPS2Renderer, vertexStorage) == 0x8a1e8) ? 1 : -1];
typedef char _chk_ps2r_indices[(offsetof(cPS2Renderer, indexBuffers) == 0x8b3e8) ? 1 : -1];
typedef char _chk_ps2r_dev[(offsetof(cPS2Renderer, pDevice) == 0x7b0) ? 1 : -1];
typedef char _chk_ps2r_lights[(offsetof(cPS2Renderer, lights) == 0xc6290) ? 1 : -1];
typedef char _chk_pclight[(sizeof(sPCLight) == 0x70) ? 1 : -1];

extern cPS2Renderer gMDRenderer;   // 0x0058b140 (PS2 0x003a7740)

#endif // LR2_PS2RENDERER_H
