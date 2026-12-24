// Rendering.h -- globals of the renderer's two compilands, Rendering.cpp and PCRendererSetup.cpp.

#ifndef LR2_RENDERING_H
#define LR2_RENDERING_H

extern "C" void    *gHwnd;          // 0x0067a4a0 the main window handle         [inferred]
extern HWND         DAT_0067a4a4;   // 0x0067a4a4 the focus window handle        [unnamed]
extern char         DAT_0067a4ac[]; // 0x0067a4ac the render-device name buffer   [unnamed]
extern unsigned int DAT_0067a4ec;   // 0x0067a4ec operand handed to FUN_004b46c0 [unnamed]


void MultiplyMatrix(D3DMATRIX &a, const D3DMATRIX &b);         // 0x004ddeb0 [inferred] a = a * b
void CreateRotation(const Vector &angles, D3DMATRIX *matrix);  // 0x004dddc0 [inferred]
extern int g_hr;                         // 0x00653078
extern D3DMATRIX gEnvMapFlip;            // 0x0054add0 [inferred] identity with y negated
extern D3DFORMAT gDepthFormats16[6]; // 0x00549e00 [inferred]
extern int       gNumDepthFormats16; // 0x00549e18 [inferred]
extern D3DFORMAT gDepthFormats32[6]; // 0x00549e1c [inferred]
extern int       gNumDepthFormats32; // 0x00549e34 [inferred]
extern IDirect3DSurface8 *gScreenTarget; // 0x0067bd68 [inferred] render target replaced by SetRenderTarget
extern D3DVIEWPORT8 *gScreenViewport;    // 0x0067bd6c [inferred] its viewport
extern D3DTRANSFORMSTATETYPE gTextureTransforms[8]; // 0x0054ae10 [inferred] D3DTS_TEXTURE0..7
extern D3DMATRIX gSphereMapTransform;  // 0x0054ae30 [inferred] scale 0.25, offset 0.5
extern D3DMATRIX gSphereMapTransform2; // 0x0054ae70 [inferred] scale 0.5, offset 0.5

extern D3DPRIMITIVETYPE gD3DPrimitiveTypes[6]; // 0x00536bac [inferred name], indexed by ePrimitiveType

// FUN_004adfe0 -- write-through render-state cache: skip the device call when the shadow already
// holds `value`. D3DRS enum indexes rsShadow directly. `inline` so callers (SetFogRange /
// SetZBuffer) reproduce the OG's inlined store-then-load schedule. In the OG this method is
// ALSO emitted standalone (FUN_004adfe0) because non-inlined callers exist in other TUs; those are
// out of scope here, so g_keepSetRenderState in PCRendererSetup.cpp takes its address to force the same standalone
// emission and keep the FUN_004adfe0 golden regressible.
inline void cPS2Renderer::SetRenderState(DWord state, DWord value)
{
    if (rsShadow[state] != value) {
        rsShadow[state] = value;
        GetDevice()->SetRenderState((D3DRENDERSTATETYPE)state, value);
    }
}

#endif // LR2_RENDERING_H
