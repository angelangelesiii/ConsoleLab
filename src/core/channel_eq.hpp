// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace lab::channelEq {
inline constexpr int maxGainDb = 18;
// Printed frequencies identify the broad boost peaks.
inline constexpr float lowHz = 40.f;
inline constexpr float highHz = 15000.f;

constexpr float gainDb(float position) noexcept {
    return (position - .5f) * (2 * maxGainDb);
}
} // namespace lab::channelEq
