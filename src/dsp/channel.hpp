// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cmath>

namespace lab::dsp {

// Two integrators per leg. Both legs use the same coefficient ramp.
class ToneBand {
  public:
    enum class Shape { HighPass, LowShelf, Bell, HighShelf };
    void configure(Shape shape, float rate, float hz, float db, float q = 1.f) noexcept;
    bool active() const noexcept { return enabled_ || remaining_ > 0; }
    void clearHistory() noexcept { left_ = right_ = {}; }
    void process(float& left, float& right, bool stereo = true) noexcept;

  private:
    struct Coefficients {
        float a1 = 0, a2 = 0, a3 = 0, direct = 1, band = 0, low = 0;
    } current_, target_, step_;
    struct History {
        float band = 0, low = 0;
        float tick(float input, const Coefficients& c) noexcept;
    } left_, right_;
    float hz_ = -1, db_ = 0, q_ = 0;
    int remaining_ = 0;
    bool enabled_ = false;
};

class OneKnob {
  public:
    void prepare(float rate) noexcept;
    void set(float value) noexcept;
    float process(float input) noexcept;
    float reductionDb() const noexcept { return reduction_; }
    bool active() const noexcept { return amount_ > 0 || target_ > 0; }
    void clearHistory() noexcept { power_ = reduction_ = 0; }

  private:
    float attack_ = 0, release_ = 0, rms_ = 0, slew_ = 0;
    float amount_ = 0, target_ = 0, power_ = 0, reduction_ = 0;
};

struct ChannelControls {
    bool cut = false;
    float comp = 0, low = .5f, mid = .5f, freq = .5f, high = .5f;
    bool operator==(const ChannelControls&) const = default;
};

class Channel {
  public:
    void prepare(float rate, bool stereo) noexcept;
    bool changed(const ChannelControls& controls) const noexcept {
        return !initialized_ || !(controls == controls_);
    }
    void configure(const ChannelControls& controls, float midHz) noexcept;
    void process(float& left, float& right) noexcept;
    float reductionDb() const noexcept { return compressor_.reductionDb(); }
    void clearHistory() noexcept {
        cut_.clearHistory();
        compressor_.clearHistory();
        low_.clearHistory();
        mid_.clearHistory();
        high_.clearHistory();
    }

  private:
    float rate_ = 48000;
    bool stereo_ = false, initialized_ = false;
    ChannelControls controls_;
    ToneBand cut_, low_, mid_, high_;
    OneKnob compressor_;
};

} // namespace lab::dsp
