// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/limiter.hpp"
#include <algorithm>
#include <cmath>
#include "dsp/rt_primitives.hpp"

namespace lab::dsp {

void BrickwallLimiter::prepare(double sampleRate, size_t /*maxBlockSize*/) {
    sampleRate_ = std::max(1000.0, sampleRate);
    lookaheadSamples_ = static_cast<size_t>(std::max<long long>(1, std::llround(sampleRate_ * 0.002)));
    delayL_.assign(lookaheadSamples_, 0.0f);
    delayR_.assign(lookaheadSamples_, 0.0f);
    deque_.assign(lookaheadSamples_ + 2, PeakEntry{});
    gainRing_.assign(lookaheadSamples_, 1.0);
    releaseCoeff_ = std::exp(-1.0 / (sampleRate_ * 0.060));
    bypassStep_ = 1.0f / static_cast<float>(std::max<long long>(1, std::llround(sampleRate_ * 0.005)));
    reset();
}

void BrickwallLimiter::reset() noexcept {
    std::fill(delayL_.begin(), delayL_.end(), 0.0f);
    std::fill(delayR_.begin(), delayR_.end(), 0.0f);
    delayPos_ = 0;
    dequeHead_ = 0;
    dequeSize_ = 0;
    sampleIndex_ = 0;
    std::fill(gainRing_.begin(), gainRing_.end(), 1.0);
    gainRingPos_ = 0;
    gainRingSum_ = static_cast<double>(gainRing_.size());
    envGain_ = 1.0;
    wetMix_ = enabled_.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
    primed_ = false;
}

void BrickwallLimiter::setEnabled(bool enabled) noexcept {
    enabled_.store(enabled, std::memory_order_relaxed);
}

bool BrickwallLimiter::enabled() const noexcept {
    return enabled_.load(std::memory_order_relaxed);
}

size_t BrickwallLimiter::latencySamples() const noexcept {
    return lookaheadSamples_;
}

bool BrickwallLimiter::process(float* left, float* right, size_t frames) noexcept {
    if (lookaheadSamples_ == 0 || frames == 0 || left == nullptr || right == nullptr) {
        return false;
    }

    DenormalGuard guard;
    const bool isEnabled = enabled_.load(std::memory_order_relaxed);
    const float targetMix = isEnabled ? 1.0f : 0.0f;
    if (!primed_) {
        wetMix_ = targetMix;
        primed_ = true;
    }
    const size_t dequeCap = deque_.size();
    const size_t gainCap = gainRing_.size();
    const double ceilingD = static_cast<double>(ceiling);
    bool activelyLimiting = false;

    for (size_t i = 0; i < frames; ++i) {
        const float inL = sanitizeSample(left[i]);
        const float inR = sanitizeSample(right[i]);
        const float peakIn = std::max(std::abs(inL), std::abs(inR));

        const float delL = delayL_[delayPos_];
        const float delR = delayR_[delayPos_];
        delayL_[delayPos_] = inL;
        delayR_[delayPos_] = inR;
        if (++delayPos_ == lookaheadSamples_) {
            delayPos_ = 0;
        }

        // Maintain sliding window maximum over [sampleIndex_ - lookaheadSamples_, sampleIndex_].
        while (dequeSize_ > 0 && deque_[dequeHead_].index + lookaheadSamples_ < sampleIndex_) {
            if (++dequeHead_ == dequeCap) {
                dequeHead_ = 0;
            }
            --dequeSize_;
        }
        while (dequeSize_ > 0) {
            const size_t backIdx = (dequeHead_ + dequeSize_ - 1) % dequeCap;
            if (deque_[backIdx].peak <= peakIn) {
                --dequeSize_;
            } else {
                break;
            }
        }
        const size_t pushIdx = (dequeHead_ + dequeSize_) % dequeCap;
        deque_[pushIdx] = PeakEntry{sampleIndex_, peakIn};
        ++dequeSize_;
        ++sampleIndex_;

        const float windowPeak = deque_[dequeHead_].peak;
        const double reqGain =
            (windowPeak > ceiling) ? (ceilingD / static_cast<double>(windowPeak)) : 1.0;

        if (reqGain < envGain_) {
            envGain_ = reqGain;
        } else {
            envGain_ = reqGain + releaseCoeff_ * (envGain_ - reqGain);
        }

        // Boxcar average over L samples turns instantaneous lookahead attack into a smooth ramp
        // that reaches <= reqGain on the exact sample the delayed peak exits the delay line.
        gainRingSum_ -= gainRing_[gainRingPos_];
        gainRing_[gainRingPos_] = envGain_;
        gainRingSum_ += envGain_;
        if (++gainRingPos_ == gainCap) {
            gainRingPos_ = 0;
            double exactSum = 0.0;
            for (double v : gainRing_) {
                exactSum += v;
            }
            gainRingSum_ = exactSum;
        }
        const double limitGain = std::min(1.0, gainRingSum_ / static_cast<double>(gainCap));

        if (wetMix_ < targetMix) {
            wetMix_ = std::min(targetMix, wetMix_ + bypassStep_);
        } else if (wetMix_ > targetMix) {
            wetMix_ = std::max(targetMix, wetMix_ - bypassStep_);
        }

        double effectiveGain = 1.0 + static_cast<double>(wetMix_) * (limitGain - 1.0);
        if (wetMix_ == 1.0f) {
            const double delPeak = static_cast<double>(std::max(std::abs(delL), std::abs(delR)));
            if (delPeak > 0.0 && delPeak * effectiveGain > ceilingD) {
                effectiveGain = ceilingD / delPeak;
            }
        }

        if (isEnabled && effectiveGain < 0.98855) {
            activelyLimiting = true;
        }

        left[i] = static_cast<float>(static_cast<double>(delL) * effectiveGain);
        right[i] = static_cast<float>(static_cast<double>(delR) * effectiveGain);
    }

    return activelyLimiting;
}

} // namespace lab::dsp
