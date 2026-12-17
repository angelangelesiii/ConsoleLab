// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lab::dsp {

// Stereo-linked lookahead brickwall safety limiter (-0.5 dBFS ceiling).
class BrickwallLimiter {
  public:
    static constexpr float ceiling = 0.94406088f;

    void prepare(double sampleRate, size_t maxBlockSize);
    void reset() noexcept;
    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept;
    size_t latencySamples() const noexcept;
    bool process(float* left, float* right, size_t frames) noexcept;

  private:
    struct PeakEntry {
        uint64_t index = 0;
        float peak = 0.0f;
    };

    double sampleRate_ = 48000.0;
    size_t lookaheadSamples_ = 0;
    std::vector<float> delayL_;
    std::vector<float> delayR_;
    size_t delayPos_ = 0;

    std::vector<PeakEntry> deque_;
    size_t dequeHead_ = 0;
    size_t dequeSize_ = 0;
    uint64_t sampleIndex_ = 0;

    std::vector<double> gainRing_;
    size_t gainRingPos_ = 0;
    double gainRingSum_ = 0.0;
    double envGain_ = 1.0;
    double releaseCoeff_ = 0.0;

    std::atomic<bool> enabled_{true};
    float wetMix_ = 1.0f;
    float bypassStep_ = 1.0f;
    bool primed_ = false;
};

} // namespace lab::dsp
