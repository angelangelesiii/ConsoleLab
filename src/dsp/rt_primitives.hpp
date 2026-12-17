// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
#include <xmmintrin.h>
#elif defined(_M_ARM64)
#include <float.h>
#endif

namespace lab::dsp {

// Lock-free single-producer single-consumer ring buffer with power-of-two capacity.
template <typename T, size_t Capacity>
class SpscQueue {
    static_assert(Capacity > 0 && (Capacity & (Capacity - 1)) == 0,
                  "SpscQueue capacity must be a power of two");
    static_assert(std::atomic<size_t>::is_always_lock_free,
                  "SpscQueue requires lock-free atomic size_t");

  public:
    static constexpr size_t capacity() noexcept { return Capacity; }

    bool push(const T& item) noexcept {
        const size_t w = write_.value.load(std::memory_order_relaxed);
        const size_t r = read_.value.load(std::memory_order_acquire);
        if (w - r >= Capacity) {
            return false;
        }
        buffer_[w & (Capacity - 1)] = item;
        write_.value.store(w + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& out) noexcept {
        const size_t r = read_.value.load(std::memory_order_relaxed);
        const size_t w = write_.value.load(std::memory_order_acquire);
        if (r == w) {
            return false;
        }
        out = buffer_[r & (Capacity - 1)];
        read_.value.store(r + 1, std::memory_order_release);
        return true;
    }

    void clear() noexcept {
        const size_t w = write_.value.load(std::memory_order_acquire);
        read_.value.store(w, std::memory_order_release);
    }

    bool empty() const noexcept {
        return read_.value.load(std::memory_order_acquire) ==
               write_.value.load(std::memory_order_acquire);
    }

  private:
    static constexpr size_t kCacheLineBytes = 64;
    struct CacheLineIndex {
        std::atomic<size_t> value{0};
        unsigned char pad[kCacheLineBytes > sizeof(std::atomic<size_t>)
                              ? kCacheLineBytes - sizeof(std::atomic<size_t>)
                              : 1]{};
    };

    CacheLineIndex write_;
    CacheLineIndex read_;
    std::array<T, Capacity> buffer_{};
};

// One-pole exponential parameter smoother with exact snap-to-target epsilon.
class SmoothParam {
  public:
    void reset(float value) noexcept {
        const double v = std::isfinite(value) ? static_cast<double>(value) : 0.0;
        current_ = v;
        target_ = v;
        alpha_ = 1.0;
    }

    void setTarget(float value, double sampleRate, float timeMs) noexcept {
        target_ = std::isfinite(value) ? static_cast<double>(value) : 0.0;
        if (timeMs <= 0.0f || sampleRate <= 0.0) {
            alpha_ = 1.0;
            return;
        }
        const double samples = sampleRate * (static_cast<double>(timeMs) * 0.001);
        alpha_ = (samples <= 1.0) ? 1.0 : -std::expm1(-1.0 / samples);
    }

    float next() noexcept {
        if (current_ != target_) {
            const double nextVal = current_ + alpha_ * (target_ - current_);
            if (std::abs(target_ - nextVal) <= 1e-6) {
                current_ = target_;
            } else {
                current_ = nextVal;
            }
        }
        return static_cast<float>(current_);
    }

    void skip(size_t n) noexcept {
        if (n == 0 || current_ == target_) {
            return;
        }
        if (alpha_ >= 1.0) {
            current_ = target_;
            return;
        }
        const double decay = std::pow(1.0 - alpha_, static_cast<double>(n));
        const double nextVal = target_ + (current_ - target_) * decay;
        if (std::abs(target_ - nextVal) <= 1e-6) {
            current_ = target_;
        } else {
            current_ = nextVal;
        }
    }

    float current() const noexcept { return static_cast<float>(current_); }
    float target() const noexcept { return static_cast<float>(target_); }

  private:
    double current_ = 0.0;
    double target_ = 0.0;
    double alpha_ = 1.0;
};

// RAII guard enabling Flush-To-Zero / Denormals-Are-Zero for audio callbacks.
class DenormalGuard {
  public:
    DenormalGuard() noexcept {
#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
        prevCsr_ = _mm_getcsr();
        unsigned int mask = 0x8000u;
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
        mask |= 0x0040u;
#endif
        _mm_setcsr(prevCsr_ | mask);
#elif defined(__aarch64__)
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(prevFpcr_));
        const uint64_t next = prevFpcr_ | (uint64_t{1} << 24);
        __asm__ __volatile__("msr fpcr, %0" : : "r"(next));
#elif defined(_M_ARM64)
        _controlfp_s(&prevFpcr_, 0, 0);
        unsigned int updated = 0;
        _controlfp_s(&updated, _DN_FLUSH, _MCW_DN);
#endif
    }

    ~DenormalGuard() noexcept {
#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
        _mm_setcsr(prevCsr_);
#elif defined(__aarch64__)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(prevFpcr_));
#elif defined(_M_ARM64)
        unsigned int unused = 0;
        _controlfp_s(&unused, prevFpcr_, _MCW_DN);
#endif
    }

    DenormalGuard(const DenormalGuard&) = delete;
    DenormalGuard& operator=(const DenormalGuard&) = delete;

  private:
#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
    unsigned int prevCsr_ = 0;
#elif defined(__aarch64__)
    uint64_t prevFpcr_ = 0;
#elif defined(_M_ARM64)
    unsigned int prevFpcr_ = 0;
#endif
};

inline float sanitizeSample(float x) noexcept {
    if (!std::isfinite(x)) {
        return 0.0f;
    }
    return std::clamp(x, -16.0f, 16.0f);
}

inline float softClipAnalog(float x) noexcept {
    if (!std::isfinite(x)) {
        return 0.0f;
    }
    const float mag = std::abs(x);
    if (mag <= 0.71f) {
        return x;
    }
    constexpr float kMaxAnalogRail = 1.0f - 0.5f * std::numeric_limits<float>::epsilon();
    const float shaped = std::min(kMaxAnalogRail, 0.71f + 0.29f * std::tanh((mag - 0.71f) / 0.29f));
    return (x < 0.0f) ? -shaped : shaped;
}

// Calibrated -18 dBFS (0 dB VU) 1 kHz stereo test oscillator with click-free 10 ms fade.
class TestToneGenerator {
  public:
    static constexpr float amplitude = 0.12589254f; // 10^(-18 / 20)
    static constexpr double frequencyHz = 1000.0;

    void prepare(double sampleRate) noexcept {
        sampleRate_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0) ? sampleRate : 48000.0;
        phaseInc_ = 6.28318530717958647692 * frequencyHz / sampleRate_;
        fadeStep_ = 1.0f / std::max(1.0f, static_cast<float>(sampleRate_ * 0.01)); // 10 ms linear fade
        phase_ = 0.0;
        gain_ = 0.0f;
        enabled_.store(false, std::memory_order_relaxed);
    }

    void setEnabled(bool on) noexcept { enabled_.store(on, std::memory_order_release); }

    bool enabled() const noexcept { return enabled_.load(std::memory_order_acquire); }

    void addStereo(float* outL, float* outR, size_t frames) noexcept {
        if (outL == nullptr || outR == nullptr || frames == 0) {
            return;
        }
        const bool wantOn = enabled_.load(std::memory_order_acquire);
        if (!wantOn && gain_ <= 0.0f) {
            return;
        }
        constexpr double kTwoPi = 6.28318530717958647692;
        for (size_t i = 0; i < frames; ++i) {
            if (wantOn) {
                gain_ = std::min(1.0f, gain_ + fadeStep_);
            } else {
                gain_ = std::max(0.0f, gain_ - fadeStep_);
                if (gain_ <= 0.0f) {
                    phase_ = 0.0;
                    break;
                }
            }
            const float sample = static_cast<float>(std::sin(phase_)) * amplitude * gain_;
            outL[i] += sample;
            outR[i] += sample;
            phase_ += phaseInc_;
            if (phase_ >= kTwoPi) {
                phase_ -= kTwoPi;
            }
        }
    }

  private:
    double sampleRate_ = 48000.0;
    double phase_ = 0.0;
    double phaseInc_ = 6.28318530717958647692 * frequencyHz / 48000.0;
    float fadeStep_ = 1.0f / 480.0f;
    float gain_ = 0.0f;
    std::atomic<bool> enabled_{false};
};

} // namespace lab::dsp
