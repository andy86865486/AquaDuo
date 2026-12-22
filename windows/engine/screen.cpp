#include "screen.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>

namespace aqw {
namespace {
// A window the person uses that covers its whole screen.  Not one: the desktop itself, a window that is hidden or cloaked
// (on another desktop, a suspended app), one that clicks go through or that never takes the focus (an overlay), and a
// maximized window with a title bar, which reaches past the edges of a screen whose taskbar hides itself.
bool covers_screen(HWND h) {
    if (!h || !IsWindowVisible(h) || IsIconic(h)) return false;
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE), style = GetWindowLongPtrW(h, GWL_STYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) return false;
    if (IsZoomed(h) && (style & WS_CAPTION) == WS_CAPTION) return false;
    RECT w; MONITORINFO m{sizeof m};
    if (!GetWindowRect(h, &w) || !GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &m)) return false;
    if (w.left > m.rcMonitor.left || w.top > m.rcMonitor.top || w.right < m.rcMonitor.right || w.bottom < m.rcMonitor.bottom) return false;
    wchar_t cls[64] = L""; GetClassNameW(h, cls, 64);
    if (lstrcmpW(cls, L"Progman") == 0 || lstrcmpW(cls, L"WorkerW") == 0) return false;
    DWORD cloaked = 0; return FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) || !cloaked;
}
}  // namespace

FullScreen full_screen() {
    FullScreen f; QUERY_USER_NOTIFICATION_STATE st{};
    if (FAILED(SHQueryUserNotificationState(&st))) return f;
    if (st == QUNS_RUNNING_D3D_FULL_SCREEN) { f.any = f.front = true; return f; }   // a game that has the screen to itself
    if (st != QUNS_BUSY) return f;
    // in real pixels, each screen at its own scale: otherwise a window's edges and its screen's may be rounded differently
    // (looked up, not linked: Windows 10 has it from version 1607)
    static const auto set_dpi = (DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT))GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext");
    const DPI_AWARENESS_CONTEXT was = set_dpi ? set_dpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE) : nullptr;
    HWND front = GetForegroundWindow(); if (front) front = GetAncestor(front, GA_ROOT);
    f.any = f.front = covers_screen(front);
    if (!f.any) EnumWindows([](HWND h, LPARAM l) -> BOOL { if (!covers_screen(h)) return TRUE; *(bool*)l = true; return FALSE; }, (LPARAM)&f.any);
    if (was) set_dpi(was);
    return f;
}

}  // namespace aqw
