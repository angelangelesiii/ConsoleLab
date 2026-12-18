// SPDX-License-Identifier: GPL-3.0-or-later
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "icon_resources.h"
#include "window_icon.hpp"

namespace lab::platform {
namespace {

struct WindowIcons {
    HICON large = load(SM_CXICON, SM_CYICON);
    HICON small = load(SM_CXSMICON, SM_CYSMICON);

    ~WindowIcons() {
        if (small)
            DestroyIcon(small);
        if (large)
            DestroyIcon(large);
    }

    static HICON load(int widthMetric, int heightMetric) {
        return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_CONSOLELAB),
                                             IMAGE_ICON, GetSystemMetrics(widthMetric),
                                             GetSystemMetrics(heightMetric), 0));
    }
};

} // namespace

void setWindowIcon(void* handle) {
    if (!handle)
        return;
    auto window = static_cast<HWND>(handle);
    static const WindowIcons icons;
    if (icons.large)
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icons.large));
    if (icons.small)
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icons.small));
}

} // namespace lab::platform
