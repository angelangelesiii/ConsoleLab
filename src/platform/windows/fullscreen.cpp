// SPDX-License-Identifier: GPL-3.0-or-later
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unordered_map>
namespace lab {
void fullscreenWindow(void* handle, bool on) {
    auto hwnd = static_cast<HWND>(handle);
    if (!hwnd)
        return;
    struct SavedState {
        WINDOWPLACEMENT placement{};
        LONG_PTR styles = 0;
    };
    static std::unordered_map<HWND, SavedState> savedStates;
    if (on) {
        SavedState st{};
        st.placement.length = sizeof(st.placement);
        GetWindowPlacement(hwnd, &st.placement);
        st.styles = GetWindowLongPtr(hwnd, GWL_STYLE);
        savedStates[hwnd] = st;
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        const auto& r = mi.rcMonitor;
        SetWindowLongPtr(hwnd, GWL_STYLE, st.styles & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
        SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
    } else {
        auto it = savedStates.find(hwnd);
        if (it == savedStates.end())
            return;
        SetWindowLongPtr(hwnd, GWL_STYLE, it->second.styles);
        SetWindowPlacement(hwnd, &it->second.placement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER);
        savedStates.erase(it);
    }
}
} // namespace lab
