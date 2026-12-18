// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/stereo_fx.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lab::dsp {
namespace {

constexpr float kTwoPi = 6.2831853071795864769f;
constexpr float kLnOneThousand = 6.907755278982137f;

struct ReverbProfile {
    std::array<float, 4> delaySeconds;
    std::array<float, 4> diffuserSeconds;
    float dampingHz;
    float allpassCoefficient;
    float outputGain;
};

// Short, mutually incommensurate delay lengths keep the feedback network dense
// without long memory accesses or a high per-sample operation count.
constexpr std::array<ReverbProfile, 8> kReverbProfiles{{
    {{{0.0297f, 0.0337f, 0.0371f, 0.0411f}}, {{0.0029f, 0.0043f, 0.0059f, 0.0077f}}, 7600.0f, 0.66f, 0.72f},
    {{{0.0347f, 0.0389f, 0.0437f, 0.0481f}}, {{0.0033f, 0.0049f, 0.0067f, 0.0089f}}, 5800.0f, 0.69f, 0.67f},
    {{{0.0263f, 0.0301f, 0.0349f, 0.0391f}}, {{0.0023f, 0.0041f, 0.0061f, 0.0083f}}, 9200.0f, 0.72f, 0.74f},
    {{{0.0187f, 0.0221f, 0.0253f, 0.0291f}}, {{0.0019f, 0.0031f, 0.0047f, 0.0067f}}, 6800.0f, 0.58f, 0.72f},
    {{{0.0321f, 0.0367f, 0.0413f, 0.0463f}}, {{0.0027f, 0.0047f, 0.0069f, 0.0091f}}, 11000.0f, 0.68f, 0.69f},
    {{{0.0227f, 0.0281f, 0.0329f, 0.0379f}}, {{0.0021f, 0.0037f, 0.0057f, 0.0079f}}, 4300.0f, 0.73f, 0.76f},
    {{{0.0293f, 0.0341f, 0.0383f, 0.0427f}}, {{0.0029f, 0.0049f, 0.0069f, 0.0087f}}, 3000.0f, 0.65f, 0.71f},
    {{{0.0199f, 0.0233f, 0.0269f, 0.0317f}}, {{0.0017f, 0.0031f, 0.0049f, 0.0069f}}, 7800.0f, 0.61f, 0.75f},
}};

constexpr std::array<float, 3> kEarlyLeftSeconds{{0.0053f, 0.0137f, 0.0241f}};
constexpr std::array<float, 3> kEarlyRightSeconds{{0.0081f, 0.0179f, 0.0293f}};
constexpr std::array<float, 3> kEarlyGains{{0.31f, 0.20f, 0.12f}};

std::size_t powerOfTwoCapacity(double requested) noexcept {
    const double bounded = std::clamp(requested, 64.0, 1'048'576.0);
    const auto minimum = static_cast<std::size_t>(std::ceil(bounded));
    std::size_t capacity = 1;
    while (capacity < minimum) {
        capacity <<= 1u;
    }
    return capacity;
}

float safeSample(float value) noexcept {
    if (!std::isfinite(value) || std::abs(value) < 1.0e-25f) {
        return 0.0f;
    }
    return std::clamp(value, -16.0f, 16.0f);
}

int profileIndex(int program) noexcept {
    if (program >= 0 && program <= 7) {
        return program;
    }
    if (program == 14) {
        return 1; // Modulated hall
    }
    return 2; // Echo plate
}

float valueSafetyLimit(int program, float value) noexcept {
    // The console definition owns the actual parameter bounds. These broad
    // limits only prevent pathological values if a caller bypasses validation.
    float low = 0.0f;
    float high = 1200.0f;
    if (program >= 0 && program <= 6) {
        low = 0.05f;
        high = 12.0f;
    } else if (program == 12 || program == 13) {
        low = 0.01f;
        high = 10.0f;
    } else if (program == 14) {
        high = 100.0f;
    }
    if (!std::isfinite(value)) {
        return (low + high) * 0.5f;
    }
    return std::clamp(value, low, high);
}

} // namespace

void StereoFx::DelayLine::prepare(std::size_t capacity) {
    if (capacity < 2 || (capacity & (capacity - 1)) != 0) {
        capacity = powerOfTwoCapacity(static_cast<double>(capacity));
    }
    samples_.assign(capacity, TaggedSample{});
    writePosition_ = 0;
    mask_ = capacity - 1;
    generation_ = 1;
}

void StereoFx::DelayLine::reset() noexcept {
    ++generation_;
    if (generation_ == 0) {
        generation_ = 1;
    }
    writePosition_ = 0;
}

float StereoFx::DelayLine::read(float delaySamples) const noexcept {
    if (samples_.empty()) {
        return 0.0f;
    }
    const float maxDelay = static_cast<float>(mask_ > 2 ? mask_ - 1 : 1);
    const float boundedDelay = std::clamp(delaySamples, 1.0f, maxDelay);
    const auto wholeDelay = static_cast<std::size_t>(boundedDelay);
    const float fraction = boundedDelay - static_cast<float>(wholeDelay);
    const std::size_t newerIndex = (writePosition_ - wholeDelay) & mask_;
    const std::size_t olderIndex = (newerIndex - 1u) & mask_;
    const TaggedSample& newer = samples_[newerIndex];
    const TaggedSample& older = samples_[olderIndex];
    const float newerValue = newer.generation == generation_ ? newer.value : 0.0f;
    const float olderValue = older.generation == generation_ ? older.value : 0.0f;
    return newerValue + (olderValue - newerValue) * fraction;
}

void StereoFx::DelayLine::push(float sample) noexcept {
    if (samples_.empty()) {
        return;
    }
    samples_[writePosition_] = TaggedSample{generation_, safeSample(sample)};
    writePosition_ = (writePosition_ + 1u) & mask_;
}

void StereoFx::prepare(double sampleRate) {
    prepared_ = false;
    sampleRate_ = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 48000.0;
    const auto delayCapacity = powerOfTwoCapacity(sampleRate_ * 1.2 + 8.0);
    const auto earlyCapacity = powerOfTwoCapacity(sampleRate_ * 0.040 + 8.0);
    const auto fdnCapacity = powerOfTwoCapacity(sampleRate_ * 0.055 + 8.0);
    const auto diffuserCapacity = powerOfTwoCapacity(sampleRate_ * 0.011 + 8.0);
    for (auto& line : delayLines_) {
        line.prepare(delayCapacity);
    }
    earlyLine_.prepare(earlyCapacity);
    for (auto& line : fdnLines_) {
        line.prepare(fdnCapacity);
    }
    for (auto& line : diffuserLines_) {
        line.prepare(diffuserCapacity);
    }

    valueSmoothing_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.012));
    feedbackSmoothing_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.030));
    fadeStep_ = 1.0f / static_cast<float>(std::max(1.0, std::round(sampleRate_ * 0.020)));
    gateReleaseCoefficient_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.012));

    activeProgram_ = 0;
    requestedProgram_ = 0;
    activeValueTarget_ = 1.2f;
    requestedValue_ = activeValueTarget_;
    currentValue_ = activeValueTarget_;
    feedbackTarget_ = targetFeedback(activeProgram_, activeValueTarget_);
    feedbackCurrent_ = feedbackTarget_;
    configureReverb();
    resetCore();
    resetSmallState();
    transition_ = Transition::Stable;
    resetRequested_ = false;
    wetGain_ = 1.0f;
    hasProcessed_ = false;
    prepared_ = true;
}

void StereoFx::setProgram(int zeroBasedProgram, float physicalValue, float repeats) noexcept {
    const int program = std::clamp(zeroBasedProgram, 0, programCount - 1);
    const float safeValue = valueSafetyLimit(program, physicalValue);
    requestedProgram_ = program;
    requestedValue_ = safeValue;
    repeatsTarget_ = std::isfinite(repeats) ? std::clamp(repeats, 0.f, .75f) : 0.f;

    if (!hasProcessed_) {
        // A startup control snapshot should select its program before sample 1.
        activeProgram_ = program;
        activeValueTarget_ = safeValue;
        currentValue_ = safeValue;
        feedbackTarget_ = targetFeedback(program, safeValue);
        feedbackCurrent_ = feedbackTarget_;
        configureReverb();
        resetCore();
        resetSmallState();
        transition_ = Transition::Stable;
        resetRequested_ = false;
        wetGain_ = 1.0f;
        return;
    }

    if (program == activeProgram_) {
        if ((program == 9 || program == 10 || program == 11 || program == 15) &&
            safeValue != activeValueTarget_) {
            // Crossfade two fixed reads on a tempo change. Sliding a long read head
            // over hundreds of milliseconds produces a conspicuous pitch sweep.
            priorDelayMs_ = currentValue_;
            currentValue_ = safeValue;
            delayBlend_ = 0.f;
        }
        activeValueTarget_ = safeValue;
        feedbackTarget_ = targetFeedback(program, safeValue);
        if (transition_ == Transition::FadeOut && !resetRequested_) {
            transition_ = Transition::FadeIn;
        }
    } else if (transition_ != Transition::FadeOut) {
        transition_ = Transition::FadeOut;
    }
}

void StereoFx::reset() noexcept {
    requestedProgram_ = activeProgram_;
    requestedValue_ = activeValueTarget_;
    resetRequested_ = true;
    transition_ = Transition::FadeOut;
}

void StereoFx::clear() noexcept {
    hasProcessed_ = false;
    activeProgram_ = requestedProgram_;
    activeValueTarget_ = requestedValue_;
    currentValue_ = activeValueTarget_;
    feedbackTarget_ = targetFeedback(activeProgram_, activeValueTarget_);
    feedbackCurrent_ = feedbackTarget_;
    configureReverb();
    resetCore();
    resetSmallState();
    transition_ = Transition::Stable;
    resetRequested_ = false;
    wetGain_ = 1.0f;
}

void StereoFx::activateRequestedProgram() noexcept {
    activeProgram_ = requestedProgram_;
    activeValueTarget_ = requestedValue_;
    currentValue_ = activeValueTarget_;
    feedbackTarget_ = targetFeedback(activeProgram_, activeValueTarget_);
    feedbackCurrent_ = feedbackTarget_;
    configureReverb();
    resetCore();
    resetSmallState();
    resetRequested_ = false;
    wetGain_ = 0.0f;
    transition_ = Transition::FadeIn;
}

void StereoFx::resetCore() noexcept {
    for (auto& line : delayLines_) {
        line.reset();
    }
    earlyLine_.reset();
    for (auto& line : fdnLines_) {
        line.reset();
    }
    for (auto& line : diffuserLines_) {
        line.reset();
    }
}

void StereoFx::resetSmallState() noexcept {
    repeatsCurrent_ = repeatsTarget_;
    delayBlend_ = 1.f;
    sweepDepth_ = 0.f;
    dampedFdn_.fill(0.0f);
    echoLowL_ = 0.0f;
    echoLowR_ = 0.0f;
    gateGain_ = 1.0f;
    gateHoldSamples_ = 0.0f;
    lfoSin_ = 0.0f;
    lfoCos_ = 1.0f;
    lfoUpdateCount_ = 0;
}

void StereoFx::configureReverb() noexcept {
    const ReverbProfile& profile = kReverbProfiles[static_cast<std::size_t>(profileIndex(activeProgram_))];
    for (std::size_t i = 0; i < fdnDelaySamples_.size(); ++i) {
        fdnDelaySamples_[i] = std::max(2.0f, static_cast<float>(sampleRate_) * profile.delaySeconds[i]);
        diffuserDelaySamples_[i] = std::max(2.0f, static_cast<float>(sampleRate_) * profile.diffuserSeconds[i]);
    }
    dampingCoefficient_ = 1.0f - std::exp(-kTwoPi * profile.dampingHz / static_cast<float>(sampleRate_));
    dampingCoefficient_ = std::clamp(dampingCoefficient_, 0.001f, 1.0f);
}

float StereoFx::allpass(DelayLine& line, float delaySamples, float input, float coefficient) noexcept {
    const float delayed = line.read(delaySamples);
    const float output = delayed - coefficient * input;
    line.push(input + coefficient * output);
    return output;
}

float StereoFx::targetFeedback(int program, float physicalValue) const noexcept {
    float decaySeconds = 1.8f;
    if (program >= 0 && program <= 6) {
        decaySeconds = std::clamp(physicalValue, 0.05f, 12.0f);
    } else if (program == 7) {
        decaySeconds = 0.42f;
    } else if (program == 14) {
        decaySeconds = 2.4f;
    } else if (program == 15) {
        decaySeconds = 2.1f;
    }

    const ReverbProfile& profile = kReverbProfiles[static_cast<std::size_t>(profileIndex(program))];
    const float averageDelay = (profile.delaySeconds[0] + profile.delaySeconds[1] +
                                profile.delaySeconds[2] + profile.delaySeconds[3]) * 0.25f;
    const float feedback = std::exp(-kLnOneThousand * averageDelay / decaySeconds);
    return std::clamp(feedback, 0.0f, program == 5 ? 0.985f : 0.993f);
}

void StereoFx::processReverb(float input, float& left, float& right) noexcept {
    const ReverbProfile& profile = kReverbProfiles[static_cast<std::size_t>(profileIndex(activeProgram_))];
    const float dry = safeSample(input);

    float earlyL = 0.0f;
    float earlyR = 0.0f;
    for (std::size_t tap = 0; tap < kEarlyGains.size(); ++tap) {
        earlyL += earlyLine_.read(static_cast<float>(sampleRate_) * kEarlyLeftSeconds[tap]) * kEarlyGains[tap];
        earlyR += earlyLine_.read(static_cast<float>(sampleRate_) * kEarlyRightSeconds[tap]) * kEarlyGains[tap];
    }
    earlyLine_.push(dry);

    float diffused = dry;
    for (std::size_t i = 0; i < diffuserLines_.size(); ++i) {
        diffused = allpass(diffuserLines_[i], diffuserDelaySamples_[i], diffused,
                           profile.allpassCoefficient);
    }

    std::array<float, 4> delayed{};
    for (std::size_t i = 0; i < fdnLines_.size(); ++i) {
        const float read = fdnLines_[i].read(fdnDelaySamples_[i]);
        dampedFdn_[i] += dampingCoefficient_ * (read - dampedFdn_[i]);
        if (!std::isfinite(dampedFdn_[i]) || std::abs(dampedFdn_[i]) < 1.0e-25f) {
            dampedFdn_[i] = 0.0f;
        }
        delayed[i] = dampedFdn_[i];
    }

    const float sum0 = 0.5f * (delayed[0] + delayed[1] + delayed[2] + delayed[3]);
    const float sum1 = 0.5f * (delayed[0] - delayed[1] + delayed[2] - delayed[3]);
    const float sum2 = 0.5f * (delayed[0] + delayed[1] - delayed[2] - delayed[3]);
    const float sum3 = 0.5f * (delayed[0] - delayed[1] - delayed[2] + delayed[3]);
    constexpr float inputGain = 0.35f;
    const float feed = diffused * inputGain;
    fdnLines_[0].push(feed + feedbackCurrent_ * sum0);
    fdnLines_[1].push(-feed + feedbackCurrent_ * sum1);
    fdnLines_[2].push(feed + feedbackCurrent_ * sum2);
    fdnLines_[3].push(-feed + feedbackCurrent_ * sum3);

    // Independent output vectors avoid a mono input collapsing to opposite-
    // polarity late tails. Different weightings also decorrelate the stereo image.
    float revL = 0.30f * (delayed[0] + 0.61f * delayed[1] - 0.42f * delayed[2] - 0.17f * delayed[3]);
    float revR = 0.30f * (-0.19f * delayed[0] + 0.31f * delayed[1] + 0.72f * delayed[2] - 0.45f * delayed[3]);
    const float earlyGain = activeProgram_ == 3 || activeProgram_ == 7 ? 0.58f :
                            activeProgram_ == 2 || activeProgram_ == 6 ? 0.18f : 0.34f;
    revL = profile.outputGain * revL + earlyGain * earlyL;
    revR = profile.outputGain * revR + earlyGain * earlyR;

    if (activeProgram_ == 5) {
        const float springTone = 0.24f * (delayed[0] - delayed[1] + delayed[2] - delayed[3]);
        revL += springTone;
        revR -= springTone * 0.68f;
    }

    if (activeProgram_ == 7) {
        if (std::abs(dry) > 0.0015f) {
            gateHoldSamples_ = currentValue_ * static_cast<float>(sampleRate_) * 0.001f;
            gateGain_ = 1.0f;
        } else if (gateHoldSamples_ > 0.0f) {
            gateHoldSamples_ = std::max(0.0f, gateHoldSamples_ - 1.0f);
        } else {
            gateGain_ += gateReleaseCoefficient_ * (0.0f - gateGain_);
            gateGain_ = safeSample(gateGain_);
        }
        revL *= gateGain_;
        revR *= gateGain_;
    }

    left = safeSample(revL);
    right = safeSample(revR);
}

void StereoFx::processDelay(float input, float& left, float& right) noexcept {
    const float dry = safeSample(input);
    const float paramMs = std::max(1.0f, currentValue_);
    const float baseSamples = paramMs * static_cast<float>(sampleRate_) * 0.001f;
    float leftDelay = baseSamples;
    float rightDelay = baseSamples * 1.11f;
    if (activeProgram_ == 8 || activeProgram_ == 11) {
        leftDelay = baseSamples;
        rightDelay = baseSamples;
    }

    float delayedL = delayLines_[0].read(leftDelay);
    float delayedR = delayLines_[1].read(rightDelay);
    if (delayBlend_ < 1.f) {
        const float old = priorDelayMs_ * float(sampleRate_) * .001f;
        delayedL = std::lerp(delayLines_[0].read(old), delayedL, delayBlend_);
        delayedR = std::lerp(delayLines_[1].read(activeProgram_ == 11 ? old : old * 1.11f),
                             delayedR, delayBlend_);
        delayBlend_ = std::min(1.f, delayBlend_ + fadeStep_);
    }
    float inputL = dry;
    float inputR = dry;
    float wetGain = 0.82f;
    repeatsCurrent_ += feedbackSmoothing_ * (repeatsTarget_ - repeatsCurrent_);
    const float feedback = activeProgram_ == 8 ? 0.f : repeatsCurrent_;

    if (activeProgram_ == 8) { // Slapback: one quick, lightly softened repeat.
        inputL *= 0.84f;
        inputR *= 0.84f;
        wetGain = 0.93f;
    } else if (activeProgram_ == 9) { // Tape echo: darker, rounded repeats.
        const float tone = 0.20f;
        echoLowL_ += tone * (delayedL - echoLowL_);
        echoLowR_ += tone * (delayedR - echoLowR_);
        inputL *= 0.72f;
        inputR *= 0.72f;
        delayLines_[0].push(inputL + feedback * echoLowL_);
        delayLines_[1].push(inputR + feedback * echoLowR_);
        left = safeSample(wetGain * delayedL);
        right = safeSample(wetGain * delayedR);
        return;
    } else if (activeProgram_ == 10) { // Stereo cross-feedback delay.
        inputL *= 0.76f;
        inputR *= 0.76f;
        delayLines_[0].push(inputL + feedback * delayedR);
        delayLines_[1].push(inputR + feedback * delayedL);
        left = safeSample(wetGain * delayedL);
        right = safeSample(wetGain * delayedR);
        return;
    } else if (activeProgram_ == 11) { // Alternating ping-pong bounce.
        inputL *= 0.62f;
        inputR = 0.0f;
        delayLines_[0].push(inputL + feedback * delayedR);
        delayLines_[1].push(inputR + feedback * delayedL);
        left = safeSample(wetGain * delayedL);
        right = safeSample(wetGain * delayedR);
        return;
    } else { // Echo Plate; this path is also sent through the plate network.
        inputL *= 0.68f;
        inputR *= 0.68f;
        delayLines_[0].push(inputL + feedback * delayedL);
        delayLines_[1].push(inputR + feedback * delayedR);
        left = safeSample(0.46f * delayedL);
        right = safeSample(0.46f * delayedR);
        return;
    }

    delayLines_[0].push(inputL + feedback * delayedL);
    delayLines_[1].push(inputR + feedback * delayedR);
    left = safeSample(wetGain * delayedL);
    right = safeSample(wetGain * delayedR);
}

void StereoFx::advanceLfo() noexcept {
    const float rateHz = activeProgram_ == 14 ? 0.72f : std::clamp(currentValue_, 0.01f, 10.0f);
    const float increment = kTwoPi * rateHz / static_cast<float>(sampleRate_);
    const float oldSin = lfoSin_;
    lfoSin_ += increment * lfoCos_;
    lfoCos_ -= increment * oldSin;
    if (++lfoUpdateCount_ >= 1024u) {
        lfoUpdateCount_ = 0;
        const float magnitude = std::sqrt(lfoSin_ * lfoSin_ + lfoCos_ * lfoCos_);
        if (magnitude > 1.0e-6f) {
            const float inverse = 1.0f / magnitude;
            lfoSin_ *= inverse;
            lfoCos_ *= inverse;
        } else {
            lfoSin_ = 0.0f;
            lfoCos_ = 1.0f;
        }
    }
}

void StereoFx::processModulation(float input, float& left, float& right) noexcept {
    const float dry = safeSample(input);
    advanceLfo();
    const float sr = float(sampleRate_);
    const bool flanger = activeProgram_ == 13;
    const bool hall = activeProgram_ == 14;
    const float rate = hall ? .72f : std::max(.01f, currentValue_);
    // Limit the delay slope (and therefore pitch deviation) even at the fast end.
    // Smooth depth separately so a quick rate change never jumps the read position.
    const float maxDepth = hall ? .0011f * currentValue_ * .01f : flanger ? .00165f : .00135f;
    const float depth = std::min(maxDepth, (flanger ? .0048f : .0055f) / (kTwoPi * rate));
    sweepDepth_ += feedbackSmoothing_ * (depth - sweepDepth_);
    const float excursion = sweepDepth_ * sr;
    const float base = (flanger ? .00205f : .016f) * sr;
    const float a = delayLines_[0].read(base + excursion * lfoSin_);
    const float b = delayLines_[1].read(base + excursion * lfoCos_);
    if (flanger) {
        // Short, gently damped regeneration. Mixing the return with the dry
        // channel creates moving comb notches without a second dry path.
        echoLowL_ += .58f * (a - echoLowL_);
        echoLowR_ += .58f * (b - echoLowR_);
        delayLines_[0].push(.64f * dry + .42f * echoLowL_);
        delayLines_[1].push(.64f * dry + .42f * echoLowR_);
        left = safeSample(a);
        right = safeSample(b);
        return;
    }
    const float c = delayLines_[0].read(.023f * sr - .72f * excursion * lfoCos_);
    const float d = delayLines_[1].read(.0245f * sr - .72f * excursion * lfoSin_);
    delayLines_[0].push(dry);
    delayLines_[1].push(dry);
    const float l = .54f * a + .35f * c;
    const float r = .54f * b + .35f * d;
    if (hall)
        processReverb(.38f * (l + r), left, right);
    else {
        left = safeSample(l);
        right = safeSample(r);
    }
}

void StereoFx::process(float dry, float& wetL, float& wetR) noexcept {
    const float input = safeSample(dry);
    if (!prepared_) {
        wetL = 0.0f;
        wetR = 0.0f;
        return;
    }
    hasProcessed_ = true;
    currentValue_ += valueSmoothing_ * (activeValueTarget_ - currentValue_);
    feedbackCurrent_ += feedbackSmoothing_ * (feedbackTarget_ - feedbackCurrent_);

    float coreL = 0.0f;
    float coreR = 0.0f;
    if (activeProgram_ <= 7 || activeProgram_ == 14 || activeProgram_ == 15) {
        if (activeProgram_ == 15) {
            float echoL = 0.0f;
            float echoR = 0.0f;
            processDelay(input, echoL, echoR);
            processReverb(0.32f * input + 0.70f * (echoL + echoR), coreL, coreR);
            coreL = safeSample(coreL + 0.50f * echoL);
            coreR = safeSample(coreR + 0.50f * echoR);
        } else if (activeProgram_ == 14) {
            processModulation(input, coreL, coreR);
        } else {
            processReverb(input, coreL, coreR);
        }
    } else if (activeProgram_ >= 8 && activeProgram_ <= 11) {
        processDelay(input, coreL, coreR);
    } else {
        processModulation(input, coreL, coreR);
    }

    if (transition_ == Transition::FadeOut) {
        wetL = safeSample(coreL * wetGain_);
        wetR = safeSample(coreR * wetGain_);
        wetGain_ = std::max(0.0f, wetGain_ - fadeStep_);
        if (wetGain_ <= 0.0f) {
            activateRequestedProgram();
        }
    } else if (transition_ == Transition::FadeIn) {
        wetGain_ = std::min(1.0f, wetGain_ + fadeStep_);
        wetL = safeSample(coreL * wetGain_);
        wetR = safeSample(coreR * wetGain_);
        if (wetGain_ >= 1.0f) {
            transition_ = Transition::Stable;
        }
    } else {
        wetL = coreL;
        wetR = coreR;
    }
}

} // namespace lab::dsp
