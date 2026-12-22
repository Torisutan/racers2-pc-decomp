// WindowUtil.h -- globals of this compiland.

#ifndef LR2_WINDOWUTIL_H
#define LR2_WINDOWUTIL_H

#define MAIN_WINDOW_CLASS "Saracen II"   // [inferred name] the window class; main names its mutex the same

int  InitialiseWindows(HINSTANCE instance, WNDPROC procedure, char *commandLine);   // 0x004b4690 [inferred]
int  CreateMainWindow(WNDPROC procedure);                                          // 0x004b46c0 [inferred]
ATOM RegisterMainWindowClass(WNDPROC procedure, UINT background);                  // 0x004b4750 [inferred]
int  OpenMainWindow(int unused, int x, int y, int width, int height, int fullScreen);   // 0x004b4800 [inferred]
void Window_ResizeClient(HWND hwnd);                                               // 0x004b4de0

extern HWND g_resizeTarget;   // 0x00679b80  (target window shared with the EnumChildWindows callback)

#endif // LR2_WINDOWUTIL_H
