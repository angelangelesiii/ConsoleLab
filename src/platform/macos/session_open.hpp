// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <functional>

namespace lab::platform {
void setSessionOpenHandler(std::function<void(std::filesystem::path)> handler);
}
