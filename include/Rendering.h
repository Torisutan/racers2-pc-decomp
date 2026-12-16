// Rendering.h -- globals of this compiland.

#ifndef LR2_RENDERING_H
#define LR2_RENDERING_H

extern float g_pi536ba8;      // 0x00536ba8 (= pi) [inferred name]
extern float g_twopi67bc74;    // 0x0067bc74 (= pi + pi, set at init) [inferred name]
extern HWND         DAT_0067a4a4;   // 0x0067a4a4 the focus window handle        [unnamed]
extern char         DAT_0067a4ac[]; // 0x0067a4ac the render-device name buffer   [unnamed]
extern unsigned int DAT_0067a4ec;   // 0x0067a4ec operand handed to FUN_004b46c0 [unnamed]

extern float g_colorScale;   // 0x005325a0 -- byte->float scale (1/255-ish), shared across the 4 channels

#endif // LR2_RENDERING_H
