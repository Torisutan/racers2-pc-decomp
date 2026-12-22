// Rendering.h -- globals of this compiland.

#ifndef LR2_RENDERING_H
#define LR2_RENDERING_H

extern "C" void    *gHwnd;          // 0x0067a4a0 the main window handle         [inferred]
extern HWND         DAT_0067a4a4;   // 0x0067a4a4 the focus window handle        [unnamed]
extern char         DAT_0067a4ac[]; // 0x0067a4ac the render-device name buffer   [unnamed]
extern unsigned int DAT_0067a4ec;   // 0x0067a4ec operand handed to FUN_004b46c0 [unnamed]

extern float g_colorScale;   // 0x005325a0 -- byte->float scale (1/255-ish), shared across the 4 channels

void MultiplyMatrix(D3DMATRIX &a, const D3DMATRIX &b);         // 0x004ddeb0 [inferred] a = a * b
int  ReadBitmapInfo(const char *name, struct sBitmapInfo *info);  // 0x004da9f0 [inferred]
int  FindNumberAfter(const char *text, const char *key, int *number); // 0x004dabe0 [inferred]
extern HRESULT gTextureResult; // 0x0067bb6c [inferred] result of the last texture creation
void CreateRotation(const Vector &angles, D3DMATRIX *matrix);  // 0x004dddc0 [inferred]
extern D3DCUBEMAP_FACES gCubeFaces[6];    // 0x0054acdc [inferred] D3DCUBEMAP_FACE_POSITIVE_X .. NEGATIVE_Z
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

#endif // LR2_RENDERING_H
