// WindowUtil.cpp -- PC-only Win32 window-geometry / style helpers (LR2, PC).
// Cluster 0x004b4b30-0x004b4c40, a thin platform module of GetWindowRect/GetWindowLong wrappers used by
// the windowed-mode resize logic. No PS2 oracle (PS2 has no HWND) -> descriptive LOCAL names + TODO on
// the exact class/owner. Backend base.

#include <windows.h>

int  Window_ScreenRectToClient(HWND hwnd, RECT *r);  // FUN_004b4e80 (defined below)
int  Window_SetWidth(HWND hwnd, int width);          // FUN_004b4c40 (defined below)
int  Window_SetHeight(HWND hwnd, int height);        // FUN_004b4cd0 (defined below)

extern HWND g_resizeTarget;   // 0x00679b80  (target window shared with the EnumChildWindows callback)

// FUN_004b4b80 -- window outer width.
int Window_GetWidth(HWND hwnd)
{
    RECT r;
    GetWindowRect(hwnd, &r);
    return r.right - r.left;
}

// FUN_004b4bb0 -- window outer height.
int Window_GetHeight(HWND hwnd)
{
    RECT r;
    GetWindowRect(hwnd, &r);
    return r.bottom - r.top;
}

// FUN_004b4be0 -- window left edge (screen coords).
LONG Window_GetLeft(HWND hwnd)
{
    RECT r;
    GetWindowRect(hwnd, &r);
    return r.left;
}

// FUN_004b4c00 -- window top edge (screen coords).
LONG Window_GetTop(HWND hwnd)
{
    RECT r;
    GetWindowRect(hwnd, &r);
    return r.top;
}

// FUN_004b4c20 -- fetch the window's parent handle (GWL_HWNDPARENT).
LONG Window_GetParent(HWND hwnd)
{
    return GetWindowLongA(hwnd, GWL_HWNDPARENT);
}

// FUN_004b4c30 -- fetch the window style bits (GWL_STYLE).
LONG Window_GetStyle(HWND hwnd)
{
    return GetWindowLongA(hwnd, GWL_STYLE);
}

// FUN_004b4d60 -- EnumChildWindows callback: union the client-space rects of hwnd's direct children
// into the accumulator RECT passed via lParam (min left/top, max right/bottom).
BOOL CALLBACK Window_EnumChildProc(HWND child, LPARAM lp)
{
    if (GetParent(child) == g_resizeTarget) {
        RECT r;
        GetWindowRect(child, &r);
        Window_ScreenRectToClient(GetParent(child), &r);
        RECT *acc = (RECT *)lp;
        if (r.bottom > acc->bottom)
            acc->bottom = r.bottom;
        if (r.right > acc->right)
            acc->right = r.right;
        if (r.left < acc->left)
            acc->left = r.left;
        if (r.top < acc->top)
            acc->top = r.top;
    }
    return TRUE;
}

// FUN_004b4de0 -- resize the window so its client area exactly bounds all direct child windows.
// NEAR-MATCH FLOOR (95.5% skel / 100% CF): off by ONE instruction — the OG computes the height
// (bottom-top) before Window_SetWidth and preserves it in edi (`mov edi,eax`) across that call; our
// MSVC proves `acc` is unmodified by SetWidth and defers the subtraction, saving the preserve. A
// scheduling difference the source can't force. (Inlining GetMenu fixed the separate menu!=0 bool
// idiom -> neg/sbb/neg, 62%->95.5%.)
void Window_ResizeClient(HWND hwnd)
{
    RECT acc;
    acc.bottom = 0;
    acc.top = 0;
    acc.left = 0;
    acc.right = 0;
    g_resizeTarget = hwnd;
    if (EnumChildWindows(hwnd, Window_EnumChildProc, (LPARAM)&acc)) {
        DWORD style = GetWindowLongA(hwnd, GWL_STYLE);
        DWORD exStyle = GetWindowLongA(hwnd, GWL_EXSTYLE);
        AdjustWindowRectEx(&acc, style, GetMenu(hwnd) != 0, exStyle);
        int h = acc.bottom - acc.top;
        Window_SetWidth(hwnd, acc.right - acc.left);
        Window_SetHeight(hwnd, h);
    }
}

// FUN_004b4c40 -- resize the window to a new outer width, keeping its position and height. For a child
// window the current screen rect is first mapped into the parent's client space. No-op if width matches.
int Window_SetWidth(HWND hwnd, int width)
{
    if (Window_GetWidth(hwnd) == width)
        return 0;
    RECT r;
    GetWindowRect(hwnd, &r);
    if (Window_GetStyle(hwnd) & WS_CHILD) {
        if (Window_GetParent(hwnd) != 0)
            Window_ScreenRectToClient((HWND)Window_GetParent(hwnd), &r);
    }
    MoveWindow(hwnd, r.left, r.top, width, r.bottom - r.top, TRUE);
    return 1;
}

// FUN_004b4cd0 -- resize the window to a new outer height, keeping its position and width.
int Window_SetHeight(HWND hwnd, int height)
{
    if (Window_GetHeight(hwnd) == height)
        return 0;
    RECT r;
    GetWindowRect(hwnd, &r);
    if (Window_GetStyle(hwnd) & WS_CHILD) {
        if (Window_GetParent(hwnd) != 0)
            Window_ScreenRectToClient((HWND)Window_GetParent(hwnd), &r);
    }
    MoveWindow(hwnd, r.left, r.top, r.right - r.left, height, TRUE);
    return 1;
}

// FUN_004b4e80 -- convert a screen-space RECT (both corners) into client space, in place. Returns 1.
int Window_ScreenRectToClient(HWND hwnd, RECT *r)
{
    POINT tl;
    POINT br;
    tl.x = r->left;
    tl.y = r->top;
    br.x = r->right;
    br.y = r->bottom;
    ScreenToClient(hwnd, &tl);
    ScreenToClient(hwnd, &br);
    r->bottom = br.y;
    r->right = br.x;
    r->top = tl.y;
    r->left = tl.x;
    return 1;
}
