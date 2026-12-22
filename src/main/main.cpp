// main.cpp -- the Windows entry point, its window procedure and the program's Windows data (PS2 twin: main.cpp).
// Its .obj is 0x004c2fc0..0x004c343f: opened by its start-up code, closed by that of Fonts.cpp, and it holds main
// (0x004c3040, LR2.MAP main.cpp), which is not written yet.
#include "WindowsInfo.h"
#include <mmsystem.h>
#include "MathsConstants.h"
#include "Application.h"
#include "Camera.h"             // g_screenSize
#include "InitEngine.h"
#include "SoundInterface.h"

sWindowsInfo gWindowsInfo;   // 0x0067a4a0

// OG 0x004c3020 [inferred]
int ShutdownGame()
{
    gWindowsInfo.running = 0;
    ShutdownEngine();
    return 0;
}

// Ends the program without the system's error box. (OG 0x004c32b0) [inferred]
LONG WINAPI ExceptionFilter(EXCEPTION_POINTERS *info)
{
    return EXCEPTION_EXECUTE_HANDLER;
}

// The window keeps the size of the screen mode. (OG 0x004c33b0) [inferred]
int OnGetMinMaxInfo(HWND hwnd, MINMAXINFO *info)
{
    info->ptMinTrackSize.x = g_screenSize->w;
    info->ptMinTrackSize.y = g_screenSize->h;
    info->ptMaxTrackSize.x = g_screenSize->w;
    info->ptMaxTrackSize.y = g_screenSize->h;
    return 0;
}

// The CD player reports the end of a track. (OG 0x004c33f0) [inferred]
void OnMciNotify(WPARAM result, LPARAM device)
{
    switch (result) {
    case MCI_NOTIFY_SUCCESSFUL:
        cSoundInterface::GetSoundSystem(1)->CdPlayTrack(-1);
        break;
    case MCI_NOTIFY_SUPERSEDED:
    case MCI_NOTIFY_ABORTED:
    case MCI_NOTIFY_FAILURE:
        return;
    }
}

// OG 0x004c32c0 [inferred]
LRESULT CALLBACK WindowProcedure(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    int result = cApplication::GetApp()->WindowProcessor((unsigned int)hwnd, message, wParam, lParam);
    if (result == 0)
        return result;
    switch (message) {
    case WM_GETMINMAXINFO:
        OnGetMinMaxInfo(hwnd, (MINMAXINFO *)lParam);
        return 0;
    case WM_CLOSE:
        ShutdownGame();
        DestroyWindow(gWindowsInfo.hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case WM_SYSCOMMAND:
        if (wParam == SC_SCREENSAVE || wParam == SC_MONITORPOWER)
            return 0;
        break;
    case MM_MCINOTIFY:
        OnMciNotify(wParam, lParam);
        return 0;
    case WM_POWERBROADCAST:
        return BROADCAST_QUERY_DENY;
    }
    return DefWindowProc(hwnd, message, wParam, lParam);
}
