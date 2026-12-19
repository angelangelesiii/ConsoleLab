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
        case Shape::HighShelf: {
            const bool high = shape == Shape::HighShelf;
            if (db < 0) {
                // A common pole and zero leave a first-order shelving cut.
                const float pivot = high ? 5600.f : 120.f;
                const float root = std::sqrt(a);
                g = std::tan(std::numbers::pi_v<float> * std::min(.475f, pivot / rate)) *
                    (high ? root : 1.f / root);
                k = root + 1.f / root;
                target_.direct = high ? a * a : 1.f;
                target_.band = k * (a - target_.direct);
                target_.low = high ? 1.f - a * a : a * a - 1.f;
                break;
            }

            // Fit a broad maximum at the marking and a second point on the
            // inner skirt. The high band compensates for warping near Nyquist.
            const double warp = g / (.5 * omega);
            const double u = high ? std::min(2.5, warp * std::sqrt(warp)) : 1.65;
            const double skirtHz = high ? std::min(5000., rate / 6.) : 200.;
            const double skirt = std::tan(std::numbers::pi * skirtHz / rate);
            const double ratio = high ? skirt / g : g / skirt;
            const double t = ratio * ratio;
            const double gain = std::min(15., double(db));
            const double fraction = high ? .30 + gain / 90. : .12 + gain / 75.;
            const double logPower = db * (std::numbers::ln10 / 10.);
            const double excess = std::expm1(logPower);
            const double y = std::expm1(logPower * fraction) / excess;
            // Normalized excess power is 1 - (t-1)^2 / ((ut-1)^2 + k^2 ut).
            // Solve for damping, then recover the direct, band and low mixes.
            const double ut = u * t;
            const double k2 = ((t - 1) * (t - 1) / (1 - y) - (ut - 1) * (ut - 1)) / ut;
            const double edge = std::sqrt(1 + excess * (1 - 1 / (u * u)));
            const double band = std::sqrt((1 + excess) * (k2 - 2) + 2 * excess / u + 2 * edge);
            g *= float(high ? 1 / std::sqrt(u) : std::sqrt(u));
            k = float(std::sqrt(k2));
            target_.direct = high ? float(edge) : 1.f;
            target_.band = float(band) - k * target_.direct;
            target_.low = high ? 1.f - float(edge) : float(edge) - 1.f;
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
