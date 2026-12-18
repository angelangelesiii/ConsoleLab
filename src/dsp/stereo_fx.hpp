// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lab::dsp {

// A bounded, mono-in / stereo-wet processor for the console's built-in FX send.
// Call prepare() off the audio thread. The other methods allocate no memory and
// take no locks. Program numbers are zero based and follow studio/console.json.
class StereoFx {
  public:
    static constexpr int programCount = 16;

    // Allocates the delay storage and prepares state. Supported rates are
    // bounded to 8–192 kHz so delay memory remains predictable.
    void prepare(double sampleRate);

    // physicalValue is in the selected program's console-defined units. Changes
    // to a program's value are smoothed; changing programs fades out the old tail,
    // invalidates its delay history in constant time, then fades in the new one.
    void setProgram(int zeroBasedProgram, float physicalValue, float repeats = .36f) noexcept;

    // Process one mono FX send sample to stereo wet outputs.
    void process(float dry, float& wetL, float& wetR) noexcept;

    // Schedules a click-free tail reset at the next audio samples. Delay memory
    // is invalidated by generation counters rather than cleared in the callback.
    void reset() noexcept;

    // Immediately invalidates all history in constant time. Intended for a muted
    // or inactive FX path where preserving a fade is unnecessary.
    void clear() noexcept;

  private:
    struct TaggedSample {
        uint32_t generation = 0;
        float value = 0.0f;
    };

    class DelayLine {
      public:
        void prepare(std::size_t capacity);
        void reset() noexcept;
        float read(float delaySamples) const noexcept;
        void push(float sample) noexcept;

      private:
        std::vector<TaggedSample> samples_;
        std::size_t writePosition_ = 0;
        std::size_t mask_ = 0;
        uint32_t generation_ = 1;
    };

    enum class Transition : uint8_t { Stable, FadeOut, FadeIn };

    void activateRequestedProgram() noexcept;
    void resetCore() noexcept;
    void resetSmallState() noexcept;
    void configureReverb() noexcept;
    float allpass(DelayLine& line, float delaySamples, float input, float coefficient) noexcept;
    void processReverb(float input, float& left, float& right) noexcept;
    void processDelay(float input, float& left, float& right) noexcept;
    void processModulation(float input, float& left, float& right) noexcept;
    void advanceLfo() noexcept;
    float targetFeedback(int program, float physicalValue) const noexcept;

    double sampleRate_ = 48000.0;
    float valueSmoothing_ = 0.0f;
    float feedbackSmoothing_ = 0.0f;
    float fadeStep_ = 1.0f / 960.0f;
    float gateReleaseCoefficient_ = 0.0f;

    std::array<DelayLine, 2> delayLines_;
    DelayLine earlyLine_;
    std::array<DelayLine, 4> fdnLines_;
    std::array<DelayLine, 4> diffuserLines_;

    std::array<float, 4> fdnDelaySamples_{};
    std::array<float, 4> diffuserDelaySamples_{};
    std::array<float, 4> dampedFdn_{};
    float dampingCoefficient_ = 0.35f;
    float feedbackTarget_ = 0.86f;
    float feedbackCurrent_ = 0.86f;
    float repeatsTarget_ = .36f, repeatsCurrent_ = .36f;
    float priorDelayMs_ = 0.f, delayBlend_ = 1.f;
    float sweepDepth_ = 0.f;
    float currentValue_ = 1.2f;
    float activeValueTarget_ = 1.2f;
    float requestedValue_ = 1.2f;
    int activeProgram_ = 0;
    int requestedProgram_ = 0;
    bool hasProcessed_ = false;
    bool prepared_ = false;

    float wetGain_ = 1.0f;
    Transition transition_ = Transition::Stable;
    bool resetRequested_ = false;

    float echoLowL_ = 0.0f;
    float echoLowR_ = 0.0f;
    float gateGain_ = 1.0f;
    float gateHoldSamples_ = 0.0f;
    float lfoSin_ = 0.0f;
    float lfoCos_ = 1.0f;
    uint32_t lfoUpdateCount_ = 0;
};

} // namespace lab::dsp
