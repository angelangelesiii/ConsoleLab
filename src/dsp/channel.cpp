// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/channel.hpp"
#include "core/channel_eq.hpp"
#include <algorithm>
#include <numbers>

namespace lab::dsp {

void ToneBand::configure(Shape shape, float rate, float hz, float db, float q) noexcept {
    if (hz == hz_ && db == db_ && q == q_)
        return;
    const bool first = hz_ < 0;
    const bool wasActive = active();
    hz_ = hz;
    db_ = db;
    q_ = q;
    enabled_ = db != 0.f;
    if (!enabled_ && !wasActive)
        return;

    // Prewarp the center. Correct bell bandwidth for the compression of
    // the upper octaves under the bilinear transform.
    if (enabled_) {
        const float omega = 2.f * std::numbers::pi_v<float> * std::min(.475f, hz / rate);
        float g = std::tan(.5f * omega);
        float k = std::numbers::sqrt2_v<float>;
        const float a = std::pow(10.f, db / 40.f);
        target_ = {};
        switch (shape) {
        case Shape::HighPass:
            target_.band = -k;
            target_.low = -1;
            break;
        case Shape::Bell: {
            const float width = std::asinh(.5f / q);
            k = 2.f * std::sinh(width * std::min(2.f, omega / std::sin(omega))) / a;
            target_.band = k * (a * a - 1.f);
            break;
        }
        case Shape::LowShelf:
            g /= std::sqrt(a);
            target_.band = k * (a - 1.f);
            target_.low = a * a - 1.f;
            break;
        case Shape::HighShelf: {
            // Start lifting gently near 5 kHz while retaining the 12 kHz midpoint.
            constexpr float slope = .75f;
            k = std::sqrt(2.f + (a + 1.f / a) * (1.f / slope - 1.f));
            g *= std::sqrt(a);
            target_.direct = a * a;
            target_.band = k * a * (1.f - a);
            target_.low = 1.f - a * a;
            break;
        }
        }
        target_.a1 = 1.f / (1.f + g * (g + k));
        target_.a2 = g * target_.a1;
        target_.a3 = g * target_.a2;
        if (!wasActive) {
            left_ = right_ = {};
            current_.a1 = target_.a1;
            current_.a2 = target_.a2;
            current_.a3 = target_.a3;
        }
    } else {
        target_ = current_;
        target_.direct = 1;
        target_.band = target_.low = 0;
    }
    if (first) {
        current_ = target_;
        return;
    }
    remaining_ = std::max(1, static_cast<int>(rate * .008f));
    const float step = 1.f / static_cast<float>(remaining_);
    step_ = {(target_.a1 - current_.a1) * step, (target_.a2 - current_.a2) * step,
             (target_.a3 - current_.a3) * step, (target_.direct - current_.direct) * step,
             (target_.band - current_.band) * step, (target_.low - current_.low) * step};
}

float ToneBand::History::tick(float input, const Coefficients& c) noexcept {
    const float delta = input - low;
    const float bp = c.a1 * band + c.a2 * delta;
    const float lp = low + c.a2 * band + c.a3 * delta;
    band = 2.f * bp - band;
    low = 2.f * lp - low;
    if (!std::isfinite(band) || !std::isfinite(low)) {
        band = low = 0;
        return 0;
    }
    return c.direct * input + c.band * bp + c.low * lp;
}

void ToneBand::process(float& left, float& right, bool stereo) noexcept {
    if (!active())
        return;
    if (remaining_ > 0) {
        current_.a1 += step_.a1;
        current_.a2 += step_.a2;
        current_.a3 += step_.a3;
        current_.direct += step_.direct;
        current_.band += step_.band;
        current_.low += step_.low;
        if (--remaining_ == 0)
            current_ = target_;
    }
    left = left_.tick(left, current_);
    if (stereo)
        right = right_.tick(right, current_);
}

void OneKnob::prepare(float rate) noexcept {
    const auto coefficient = [rate](float seconds) { return -std::expm1(-1.f / (seconds * rate)); };
    attack_ = coefficient(.025f);
    release_ = coefficient(.300f);
    rms_ = coefficient(.010f);
    slew_ = 1.f / (.010f * rate);
}

void OneKnob::set(float value) noexcept {
    target_ = std::clamp(value, 0.f, 1.f);
}

float OneKnob::process(float input) noexcept {
    if (!active())
        return input;
    amount_ += std::clamp(target_ - amount_, -slew_, slew_);
    if (amount_ == 0.f) {
        power_ = reduction_ = 0;
        return input;
    }
    // Sine-calibrated RMS with a peak contribution for short transients.
    const float square = input * input;
    power_ += rms_ * (square - power_);
    const float level = 10.f * std::log10(std::max(1.e-16f, std::max(2.f * power_, square)));
    // +22 dBu is the 0 dBFS rail. Use a 6 dB quadratic knee around threshold.
    const float over = level + 30.f * amount_;
    const float excess = over < -3.f ? 0.f : over > 3.f ? over : (over + 3.f) * (over + 3.f) / 12.f;
    const float desired = excess * (1.f - 1.f / (1.f + 3.f * amount_));
    reduction_ += (desired - reduction_) * (desired > reduction_ ? attack_ : release_);
    // Fade out any residual gain reduction during the last part of a bypass ramp.
    const float gainDb = 7.f * amount_ - std::min(1.f, 20.f * amount_) * reduction_;
    return input * std::exp2(gainDb / 6.020599913f);
}

void Channel::prepare(float rate, bool stereo) noexcept {
    rate_ = rate;
    stereo_ = stereo;
    compressor_.prepare(rate);
}

void Channel::configure(const ChannelControls& controls, float midHz) noexcept {
    initialized_ = true;
    controls_ = controls;
    cut_.configure(ToneBand::Shape::HighPass, rate_, 100.f, controls.cut ? 1.f : 0.f);
    compressor_.set(controls.comp);
    low_.configure(ToneBand::Shape::LowShelf, rate_, channelEq::lowHz, channelEq::gainDb(controls.low));
    const float mid = channelEq::gainDb(controls.mid);
    // Both directions meet at neutral. Boosts widen gently and deeper cuts focus in.
    const float q = mid >= 0.f ? .95f - mid / 120.f : .95f - mid * .1f;
    mid_.configure(ToneBand::Shape::Bell, rate_, midHz, mid, q);
    high_.configure(ToneBand::Shape::HighShelf, rate_, channelEq::highHz, channelEq::gainDb(controls.high));
}

void Channel::process(float& left, float& right) noexcept {
    cut_.process(left, right, stereo_);
    if (compressor_.active())
        left = compressor_.process(left);
    low_.process(left, right, stereo_);
    mid_.process(left, right, stereo_);
    high_.process(left, right, stereo_);
    if (!stereo_)
        right = left;
}

} // namespace lab::dsp
