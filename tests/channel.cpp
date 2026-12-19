// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/channel.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <numbers>
using namespace lab::dsp;

namespace {
void check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

float response(int rate, ChannelControls controls, float hz, float center = 1000.f) {
    Channel channel;
    channel.prepare(float(rate), true);
    channel.configure(controls, center);
    double input = 0, output = 0;
    for (int i = 0; i < rate / 2; ++i) {
        float x = float(.1 * std::sin(2 * std::numbers::pi * hz * i / rate));
        float l = x, r = 0;
        channel.process(l, r);
        check(r == 0.f, "Stereo histories must be isolated");
        if (i >= rate / 4) {
            input += x * x;
            output += l * l;
        }
    }
    return float(10 * std::log10(output / input));
}
} // namespace

int main() {
    for (int rate : {44100, 48000, 88200, 96000}) {
        check(response(rate, {}, 1000) == 0, "Neutral strip must be transparent");
        check(std::abs(response(rate, {.cut = true}, 100) + 3.01f) < .05f &&
              std::abs(response(rate, {.cut = true}, 50) + 12.30f) < .08f, "100 Hz high-pass slope");
        for (float knob : {0.f, .25f, .75f, 1.f}) {
            const float gain = (knob - .5f) * 36.f;
            check(std::abs(response(rate, {.low = knob}, 120) - gain / 2) < .04f &&
                  std::abs(response(rate, {.high = knob}, 12000) - gain / 2) < .04f,
                  "Channel shelf midpoints at 120 Hz and 12 kHz");
            check(std::abs(response(rate, {.low = knob}, 12) - gain) < .04f &&
                  std::abs(response(rate, {.high = knob}, rate * .49f) - gain) < .04f,
                  "Channel shelf cut and boost reach the calibrated gain");
        }
        for (float hz : {100.f, 300.f, 1000.f, 2500.f, 3000.f, 8000.f}) {
            check(std::abs(response(rate, {.mid = 1}, hz, hz) - 18) < .04f &&
                  std::abs(response(rate, {.mid = 0}, hz, hz) + 18) < .04f, "Bell peak and cut");
        }
        const auto boost = response(rate, {.mid = 1.f}, 1500);
        const auto cut = -response(rate, {.mid = 0.f}, 1500);
        check(boost > cut * 2 && boost / 18 > response(rate, {.mid = .75f}, 1500) / 9 &&
                  cut / 18 < -response(rate, {.mid = .25f}, 1500) / 9,
              "Boosts broaden and cuts narrow as the mid gain moves away from zero");
        const auto onset = response(rate, {.high = 1.f}, 5000);
        check(onset > 1.f && onset < 2.5f && response(rate, {.high = 1.f}, 2000) < .5f &&
                  std::abs(onset + response(rate, {.high = 0.f}, 5000)) < .04f,
              "High shelf rises gently near 5 kHz with a matching cut");
        if (rate == 48000)
            check(std::abs(response(rate, {.high = 2.f / 3.f}, 5000) - .30f) < .03f,
                  "A 6 dB high boost starts with a subtle lift at 5 kHz");
        OneKnob comp;
        comp.prepare(float(rate));
        check(comp.process(.25f) == .25f, "Compressor bypass");
        comp.set(1);
        float peak = 0;
        for (int i = 0; i < rate; ++i) {
            float x = float(std::pow(10., -.9) * std::sin(2 * std::numbers::pi * 1000 * i / rate));
            float y = comp.process(x);
            if (i > rate / 2)
                peak = std::max(peak, std::abs(y));
            if (i == rate / 25)
                check(comp.reductionDb() > 3 && comp.reductionDb() < 8, "Attack envelope");
        }
        check(std::abs(comp.reductionDb() - 9) < .1f && std::abs(peak - .1f) < .002f,
              "0 VU sine at full compression should lose 9 dB and regain 7 dB");
        for (int i = 0; i < rate * 3 / 10; ++i)
            comp.process(0);
        check(comp.reductionDb() > 3 && comp.reductionDb() < 4, "Release envelope");
        comp.set(0);
        for (int i = 0; i < rate / 50; ++i)
            comp.process(.25f);
        check(comp.process(.25f) == .25f && comp.reductionDb() == 0, "Return to bypass");
    }
}
