// SPDX-License-Identifier: GPL-3.0-or-later
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
namespace lab {
void fullscreenWindow(void* handle, bool on) {
    auto hwnd = static_cast<HWND>(handle);
    static WINDOWPLACEMENT saved{};
    static LONG_PTR styles;
    if (on) {
        saved.length = sizeof(saved);
        GetWindowPlacement(hwnd, &saved);
        styles = GetWindowLongPtr(hwnd, GWL_STYLE);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        const auto& r = mi.rcMonitor;
        SetWindowLongPtr(hwnd, GWL_STYLE, styles & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
        SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtr(hwnd, GWL_STYLE, styles);
        SetWindowPlacement(hwnd, &saved);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER);
    }
}
} // namespace lab
