// Rendering.h -- globals of this compiland.

#ifndef LR2_RENDERING_H
#define LR2_RENDERING_H

extern float g_pi536ba8;      // 0x00536ba8 (= pi) [inferred name]
extern float g_twopi67bc74;    // 0x0067bc74 (= pi + pi, set at init) [inferred name]
extern "C" void    *gHwnd;          // 0x0067a4a0 the main window handle         [inferred]
extern HWND         DAT_0067a4a4;   // 0x0067a4a4 the focus window handle        [unnamed]
extern char         DAT_0067a4ac[]; // 0x0067a4ac the render-device name buffer   [unnamed]
extern unsigned int DAT_0067a4ec;   // 0x0067a4ec operand handed to FUN_004b46c0 [unnamed]

extern float g_colorScale;   // 0x005325a0 -- byte->float scale (1/255-ish), shared across the 4 channels

void MultiplyMatrix(D3DMATRIX &a, const D3DMATRIX &b);         // 0x004ddeb0 [inferred] a = a * b
int  FindNumberAfter(const char *text, const char *key, int *number); // 0x004dabe0 [inferred]
extern HRESULT gTextureResult; // 0x0067bb6c [inferred] result of the last texture creation
extern D3DTRANSFORMSTATETYPE gTextureTransforms[8]; // 0x0054ae10 [inferred] D3DTS_TEXTURE0..7
extern D3DMATRIX gSphereMapTransform;  // 0x0054ae30 [inferred] scale 0.25, offset 0.5
extern D3DMATRIX gSphereMapTransform2; // 0x0054ae70 [inferred] scale 0.5, offset 0.5

#endif // LR2_RENDERING_H
