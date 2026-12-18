// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/stereo_fx.hpp"

#include <algorithm>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>

namespace {

constexpr double kSampleRate = 48000.0;
constexpr std::size_t kRenderSamples = 90000;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

struct RenderMetrics {
    double energyL = 0.0;
    double energyR = 0.0;
    double lateEnergyL = 0.0;
    double lateEnergyR = 0.0;
    double lateMono = 0.0;
    float peak = 0.0f;
    bool finite = true;
};

RenderMetrics renderImpulse(int program, float physicalValue) {
    lab::dsp::StereoFx fx;
    fx.prepare(kSampleRate);
    fx.setProgram(program, physicalValue);

    RenderMetrics result;
    for (std::size_t i = 0; i < kRenderSamples; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(i == 0 ? 0.8f : 0.0f, left, right);
        result.finite = result.finite && std::isfinite(left) && std::isfinite(right);
        result.peak = std::max(result.peak, std::max(std::abs(left), std::abs(right)));
        result.energyL += std::abs(static_cast<double>(left));
        result.energyR += std::abs(static_cast<double>(right));
        if (i >= static_cast<std::size_t>(kSampleRate * 0.080)) {
            result.lateEnergyL += std::abs(static_cast<double>(left));
            result.lateEnergyR += std::abs(static_cast<double>(right));
            result.lateMono += std::abs(static_cast<double>(left + right)) * .5;
        }
    }
    return result;
}

void testAllPrograms() {
    // One representative physical value per console-defined program, in order.
    constexpr std::array<float, lab::dsp::StereoFx::programCount> values{{
        1.2f, 3.5f, 2.1f, 0.8f, 3.0f, 1.4f, 1.8f, 260.0f,
        90.0f, 420.0f, 480.0f, 340.0f, 0.9f, 0.8f, 52.0f, 310.0f,
    }};

    for (int program = 0; program < lab::dsp::StereoFx::programCount; ++program) {
        const auto metrics = renderImpulse(program, values[static_cast<std::size_t>(program)]);
        check(metrics.finite, "each program must return finite stereo samples");
        check(metrics.peak <= 16.0f, "each program must keep its wet output bounded");
        check(metrics.energyL > 1.0e-4 && metrics.energyR > 1.0e-4,
              "each program must produce an audible stereo response to an impulse");
    }
}

void testReverbStereoTail() {
    constexpr std::array<int, 8> reverbPrograms{{0, 1, 2, 3, 4, 5, 6, 7}};
    constexpr std::array<float, 8> values{{1.6f, 4.0f, 2.4f, 0.9f, 3.5f, 1.4f, 1.7f, 320.0f}};
    for (std::size_t i = 0; i < reverbPrograms.size(); ++i) {
        const auto metrics = renderImpulse(reverbPrograms[i], values[i]);
        check(metrics.lateEnergyL > 1.0e-5 && metrics.lateEnergyR > 1.0e-5,
              "room and hall families must retain audible late mono tails in both channels");
        check(metrics.lateMono > .15 * (metrics.lateEnergyL + metrics.lateEnergyR),
              "Stereo late tails must survive summing to mono");
    }
}

void testIndependentRepeats() {
    for (float feedback : {0.f, .6f}) {
        lab::dsp::StereoFx fx;
        fx.prepare(48000);
        fx.setProgram(11, 250.f, feedback);
        float first = 0, second = 0;
        for (int i = 0; i <= 24004; ++i) {
            float l = 0, r = 0;
            fx.process(i == 0 ? 1.f : 0.f, l, r);
            if (i < 11998)
                check(l == 0 && r == 0, "feedback cannot change the repeat time");
            if (std::abs(i - 12000) < 4)
                first += l;
            if (std::abs(i - 24000) < 4)
                second += r;
        }
        check(first > .49f && std::abs(second - feedback * first) < .001f,
              "bounce repeat count follows feedback independently of timing");
    }
}

void testInitialProgramAndTransitions() {
    lab::dsp::StereoFx fx;
    fx.prepare(kSampleRate);
    fx.setProgram(8, 80.0f);

    double earlyEnergy = 0.0;
    for (std::size_t i = 0; i < static_cast<std::size_t>(kSampleRate * 0.040); ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(i == 0 ? 0.8f : 0.0f, left, right);
        earlyEnergy += std::abs(static_cast<double>(left)) + std::abs(static_cast<double>(right));
    }
    check(earlyEnergy < 1.0e-8,
          "the first sample must use the selected initial slapback program, with no early reverb response");

    fx.clear();
    fx.setProgram(12, 1.1f);
    float previousL = 0.0f;
    float previousR = 0.0f;
    float largestStep = 0.0f;
    for (std::size_t i = 0; i < 2400; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(0.35f, left, right);
        previousL = left;
        previousR = right;
    }

    fx.setProgram(13, 0.7f);
    for (std::size_t i = 0; i < 2400; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(0.35f, left, right);
        largestStep = std::max(largestStep, std::max(std::abs(left - previousL), std::abs(right - previousR)));
        previousL = left;
        previousR = right;
    }
    check(largestStep < 0.20f, "program changes must ramp wet output without a discontinuous jump");
}

void testProgramChangeAndClearRemoveOldTail() {
    lab::dsp::StereoFx fx;
    fx.prepare(kSampleRate);
    fx.setProgram(1, 6.0f);
    for (std::size_t i = 0; i < 12000; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(i == 0 ? 1.0f : 0.0f, left, right);
    }

    fx.setProgram(12, 1.2f);
    for (std::size_t i = 0; i < 4000; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(0.0f, left, right);
    }
    double oldTail = 0.0;
    for (std::size_t i = 0; i < 12000; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(0.0f, left, right);
        oldTail += std::abs(static_cast<double>(left)) + std::abs(static_cast<double>(right));
    }
    check(oldTail < 1.0e-8, "program changes must invalidate the previous program's tail");

    fx.setProgram(1, 6.0f);
    for (std::size_t i = 0; i < 3000; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(0.0f, left, right);
    }
    for (std::size_t i = 0; i < 5000; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(i == 0 ? 0.8f : 0.0f, left, right);
    }
    fx.clear();
    double afterClear = 0.0;
    for (std::size_t i = 0; i < 16000; ++i) {
        float left = 0.0f;
        float right = 0.0f;
        fx.process(0.0f, left, right);
        afterClear += std::abs(static_cast<double>(left)) + std::abs(static_cast<double>(right));
    }
    check(afterClear == 0.0, "clear() must immediately invalidate delay and reverb history");
}

void testSlapbackAndBouncePatterns() {
    {
        lab::dsp::StereoFx fx;
        fx.prepare(kSampleRate);
        fx.setProgram(8, 80.0f);
        double before = 0.0;
        double repeat = 0.0;
        double after = 0.0;
        for (std::size_t i = 0; i < 18000; ++i) {
            float left = 0.0f;
            float right = 0.0f;
            fx.process(i == 0 ? 0.8f : 0.0f, left, right);
            const double energy = std::abs(static_cast<double>(left)) + std::abs(static_cast<double>(right));
            if (i < 3000) {
                before += energy;
            } else if (i >= 3600 && i < 4300) {
                repeat += energy;
            } else if (i >= 7200) {
                after += energy;
            }
        }
        check(before == 0.0, "slapback must not return direct dry signal");
        check(repeat > 1.0e-4, "slapback must produce its delayed repeat");
        check(after == 0.0, "slapback must not feed back into additional repeats");
    }

    {
        lab::dsp::StereoFx fx;
        fx.prepare(kSampleRate);
        fx.setProgram(11, 140.0f);
        double firstLeft = 0.0;
        double firstRight = 0.0;
        double secondRight = 0.0;
        double thirdLeft = 0.0;
        for (std::size_t i = 0; i < 30000; ++i) {
            float left = 0.0f;
            float right = 0.0f;
            fx.process(i == 0 ? 0.8f : 0.0f, left, right);
            const double eL = std::abs(static_cast<double>(left));
            const double eR = std::abs(static_cast<double>(right));
            if (i >= 6600 && i < 6900) {
                firstLeft += eL;
                firstRight += eR;
            } else if (i >= 13200 && i < 13500) {
                secondRight += eR;
            } else if (i >= 20100 && i < 20400) {
                thirdLeft += eL;
            }
        }
        check(firstLeft > 1.0e-4 && firstRight == 0.0,
              "bounce's first echo must start on the left");
        check(secondRight > 1.0e-5, "bounce's second echo must cross to the right");
        check(thirdLeft > 1.0e-6, "bounce's third echo must cross back to the left");
    }
}

void testFiniteStressAndNonfiniteInput() {
    lab::dsp::StereoFx fx;
    fx.prepare(96000.0);
    fx.setProgram(1, 8.0f);
    float left = 0.0f;
    float right = 0.0f;
    fx.process(std::numeric_limits<float>::infinity(), left, right);
    check(std::isfinite(left) && std::isfinite(right), "nonfinite input must not escape into wet output");

    float peak = 0.0f;
    for (std::size_t i = 0; i < 192000; ++i) {
        fx.process(4.0f, left, right);
        check(std::isfinite(left) && std::isfinite(right), "long high-level reverb run must remain finite");
        peak = std::max(peak, std::max(std::abs(left), std::abs(right)));
    }
    check(peak <= 16.0f, "long high-level reverb run must stay within the internal safety bound");
}

} // namespace

int main() {
    testAllPrograms();
    testIndependentRepeats();
    testReverbStereoTail();
    testInitialProgramAndTransitions();
    testProgramChangeAndClearRemoveOldTail();
    testSlapbackAndBouncePatterns();
    testFiniteStressAndNonfiniteInput();
    if (failures != 0) {
        std::cerr << failures << " stereo FX check(s) failed\n";
        return 1;
    }
    std::cout << "Stereo FX checks passed\n";
    return 0;
}
