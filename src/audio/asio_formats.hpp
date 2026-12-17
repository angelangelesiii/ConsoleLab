// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace lab::audio::asio_fmt {

inline float clampUnit(float x) noexcept {
    if (!std::isfinite(x)) {
        return 0.0f;
    }
    return std::clamp(x, -1.0f, 1.0f);
}

inline void writeFloatToInt32LSB(const float* src, void* dst, size_t frames) noexcept {
    if (src == nullptr || dst == nullptr || frames == 0) {
        return;
    }
    auto* out = static_cast<int32_t*>(dst);
    for (size_t i = 0; i < frames; ++i) {
        const double scaled = static_cast<double>(clampUnit(src[i])) * 2147483647.0;
        out[i] = static_cast<int32_t>(std::llround(scaled));
    }
}

inline void writeFloatToInt24LSB(const float* src, void* dst, size_t frames) noexcept {
    if (src == nullptr || dst == nullptr || frames == 0) {
        return;
    }
    auto* out = static_cast<unsigned char*>(dst);
    for (size_t i = 0; i < frames; ++i) {
        const double scaled = static_cast<double>(clampUnit(src[i])) * 8388607.0;
        const uint32_t u = static_cast<uint32_t>(static_cast<int32_t>(std::llround(scaled)));
        out[i * 3 + 0] = static_cast<unsigned char>(u & 0xffu);
        out[i * 3 + 1] = static_cast<unsigned char>((u >> 8) & 0xffu);
        out[i * 3 + 2] = static_cast<unsigned char>((u >> 16) & 0xffu);
    }
}

inline void writeFloatToInt16LSB(const float* src, void* dst, size_t frames) noexcept {
    if (src == nullptr || dst == nullptr || frames == 0) {
        return;
    }
    auto* out = static_cast<int16_t*>(dst);
    for (size_t i = 0; i < frames; ++i) {
        const double scaled = static_cast<double>(clampUnit(src[i])) * 32767.0;
        out[i] = static_cast<int16_t>(std::llround(scaled));
    }
}

inline void writeFloatToFloat32LSB(const float* src, void* dst, size_t frames) noexcept {
    if (src == nullptr || dst == nullptr || frames == 0) {
        return;
    }
    auto* out = static_cast<float*>(dst);
    for (size_t i = 0; i < frames; ++i) {
        out[i] = clampUnit(src[i]);
    }
}

} // namespace lab::audio::asio_fmt
