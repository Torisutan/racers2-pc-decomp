// IntConstants.cpp -- definitions for the OG's integer data globals.
//
// Third slice of the bucket-C data work, after PoolConstants.cpp (floats) and StringConstants.cpp. Each
// value was read from docs/reference/LR2/'LEGO Racers 2.exe' at the address the declaration records.
//
// The candidate list needed heavy filtering, and the filters matter more than the yield:
//   * 68 `extern int X;` symbols are VTABLES (cCamera_vt, cObject_vtable, ...). The code does
//     `*(int **)this = &X;`, so it needs the address of a REAL vtable; defining `int X = <slot0>;` would
//     link and then point every object's vptr at a lone 4-byte int. Those stay in bucket B.
//   * some addresses are inside .text (e.g. 0x00409190, the TrivialElementCtor function -- instruction
//     bytes, not a data global; it was once mis-declared `extern int gVBDesc`).
//   * some values ARE image addresses (0x004xxxxx-0x006xxxxx): pointers held in int-typed globals. Writing
//     the number would hardcode an OG address into a standalone build.
//   * UNINIT: the image stores nothing at that VA.
//
// Several of the survivors are float bit-patterns held in int-typed globals (the OG copies them with an
// integer MOV, never x87) -- e.g. 0x3dcccccd = 0.1f, 0x3f4ccccd = 0.8f. Keeping them as ints is exactly
// what the OG does.

#include "IntConstants.h"

int DAT_005320b4 = 1036831949;   // 0x005320b4  0x3dcccccd  (= 0.1f as float bits)
int gNPCCount0 = 27;   // 0x543c80  0x0000001b
int gNPCCount1 = 9;   // 0x543ca8  0x00000009
int gNPCCount2 = 8;   // 0x543ccc  0x00000008
int gNPCCount3 = 8;   // 0x543cf0  0x00000008
int gNPCCount4 = 16;   // 0x543d34  0x00000010
int gNPCCountDef = 1;   // 0x543d38  0x00000001
int g_SlizerTexture0 = -1;   // 0x00548c80  0xffffffff
int g_SlizerTexture1 = -1;   // 0x00548c84  0xffffffff
int g_frameStarted = 1;   // 0x005499c0  0x00000001
int g_garageCarName = 1061997773;   // 0x005328f8  0x3f4ccccd  (= 0.8f as float bits)
int g_garageCarSub = -1093874483;   // 0x005328fc  0xbecccccd
int g_preBuiltCarName = 1067030938;   // 0x005327d0  0x3f99999a  (= 1.2f as float bits)
int g_preBuiltCarSub = 0;   // 0x005327d4  0x00000000
int g_reverbValue = 1;   // 0x0054225c  0x00000001
int g_scrollIconPropsCount = 3;   // 0x005448c4  0x00000003
int g_soundAtexitOnce = 1;   // 0x00549f50  0x00000001
int g_specialCharIconCount = 10;   // 0x0053fe08  0x0000000a
// ZERO AT LOAD, not read from the image: 0x00554460 is past .data's raw end (0x00554000), so the image
// stores nothing there and the loader zero-fills it -- which is exactly what cSecondaryManager::Begin
// expects when it tests `== 0` for "the CD check has not run yet". (Before the iter-36 fix to
// read_data_consts.py this address reported a bogus 0xbff0f0f0 scraped from the next section.)
// g_cdCheckDone: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
// Also zero at load (0x00561700 is likewise past 0x00554000). Menu.cpp passes its ADDRESS to
// cTextString::SetColour, whose other call sites in the same switch pass `&local` after storing -1 --
// so this is the colour value that is 0 where the siblings use -1. Name deliberately left as the
// address (cf. DAT_005320b4 above): the ROLE is evidenced, the NAME is not. TODO attest.
int DAT_00561700 = 0;   // 0x00561700  UNINIT -> 0
