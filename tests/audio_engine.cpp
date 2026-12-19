// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "audio/asio_backend.hpp"
#include "audio/asio_formats.hpp"
#include "audio/audio_backend.hpp"
#include "audio/audio_decoder.hpp"
#include "audio/audio_engine.hpp"
#include "core/console.hpp"
#include "core/stage.hpp"
#include "dsp/console_engine.hpp"
#include "dsp/console_graph.hpp"
#include "dsp/limiter.hpp"
#include "dsp/rt_primitives.hpp"
#include "platform/platform.hpp"

namespace {
constinit thread_local int gNoAllocDepth = 0;
constinit thread_local std::size_t gAllocCount = 0;

void recordAlloc() noexcept {
    if (gNoAllocDepth > 0) {
        ++gAllocCount;
    }
}

void* alignedAlloc(std::size_t size, std::size_t align) {
    const std::size_t a = align < sizeof(void*) ? sizeof(void*) : align;
    void* raw = std::malloc(size + a + sizeof(void*));
    if (!raw) {
        throw std::bad_alloc();
    }
    std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(raw) + sizeof(void*) + a - 1;
    addr &= ~(static_cast<std::uintptr_t>(a) - 1);
    reinterpret_cast<void**>(addr)[-1] = raw;
    return reinterpret_cast<void*>(addr);
}

void alignedFree(void* ptr) noexcept {
    if (ptr) {
        std::free(reinterpret_cast<void**>(ptr)[-1]);
    }
}

bool skipNativeDeviceProbe() noexcept {
#if defined(_WIN32)
    char* value = nullptr;
    size_t valueSize = 0;
    const auto status = _dupenv_s(&value, &valueSize, "CONSOLELAB_SKIP_NATIVE_DEVICE_PROBE");
    const bool skip = status == 0 && value != nullptr && std::strcmp(value, "1") == 0;
    std::free(value);
    return skip;
#else
    const char* value = std::getenv("CONSOLELAB_SKIP_NATIVE_DEVICE_PROBE");
    return value != nullptr && std::strcmp(value, "1") == 0;
#endif
}
} // namespace

#if defined(__GNUC__) && !defined(__clang__)
// GCC misdiagnoses the matching malloc/free pairs in this test's global
// allocation replacements as mismatched new/delete. Keep the exception scoped
// to the harness that counts real-time allocations.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void* operator new(std::size_t size) {
    recordAlloc();
    void* p = std::malloc(size);
    if (!p) {
        throw std::bad_alloc();
    }
    return p;
}

void* operator new[](std::size_t size) {
    return ::operator new(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    recordAlloc();
    return std::malloc(size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    recordAlloc();
    return std::malloc(size);
}

void* operator new(std::size_t size, std::align_val_t align) {
    recordAlloc();
    return alignedAlloc(size, static_cast<std::size_t>(align));
}

void* operator new[](std::size_t size, std::align_val_t align) {
    recordAlloc();
    return alignedAlloc(size, static_cast<std::size_t>(align));
}

void* operator new(std::size_t size, std::align_val_t align, const std::nothrow_t&) noexcept {
    recordAlloc();
    const std::size_t a = static_cast<std::size_t>(align) < sizeof(void*)
                              ? sizeof(void*)
                              : static_cast<std::size_t>(align);
    void* raw = std::malloc(size + a + sizeof(void*));
    if (!raw) {
        return nullptr;
    }
    std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(raw) + sizeof(void*) + a - 1;
    addr &= ~(static_cast<std::uintptr_t>(a) - 1);
    reinterpret_cast<void**>(addr)[-1] = raw;
    return reinterpret_cast<void*>(addr);
}

void* operator new[](std::size_t size, std::align_val_t align, const std::nothrow_t&) noexcept {
    return ::operator new(size, align, std::nothrow);
}

void operator delete(void* ptr) noexcept {
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept {
    std::free(ptr);
}

void operator delete(void* ptr, const std::nothrow_t&) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr, const std::nothrow_t&) noexcept {
    std::free(ptr);
}

void operator delete(void* ptr, std::align_val_t) noexcept {
    alignedFree(ptr);
}

void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept {
    alignedFree(ptr);
}

void operator delete[](void* ptr, std::align_val_t) noexcept {
    alignedFree(ptr);
}

void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept {
    alignedFree(ptr);
}

void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept {
    alignedFree(ptr);
}

void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept {
    alignedFree(ptr);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {
class ScopedNoAlloc {
  public:
    ScopedNoAlloc() noexcept : start_(gAllocCount) { ++gNoAllocDepth; }
    ~ScopedNoAlloc() noexcept(false) {
        --gNoAllocDepth;
        if (!armed_) {
            return;
        }
        if (gAllocCount != start_ && std::uncaught_exceptions() == 0) {
            throw std::runtime_error("Heap allocation detected while ScopedNoAlloc was armed");
        }
    }
    ScopedNoAlloc(const ScopedNoAlloc&) = delete;
    ScopedNoAlloc& operator=(const ScopedNoAlloc&) = delete;

    std::size_t allocations() const noexcept { return gAllocCount - start_; }
    void disarm() noexcept { armed_ = false; }

  private:
    std::size_t start_ = 0;
    bool armed_ = true;
};

void check(bool ok, const char* msg) {
    if (!ok) {
        throw std::runtime_error(msg);
    }
}

void testAllocTrapSelfCheck() {
    ScopedNoAlloc guard;
    volatile std::size_t n = 16;
    std::vector<int> v(n, 42);
    volatile int* volatile ptr = v.data();
    volatile int sink = ptr[0];
    (void)sink;
    const std::size_t allocs = guard.allocations();
    guard.disarm();
    check(allocs > 0, "ScopedNoAlloc must catch heap allocation");
}

void testSpscQueue() {
    lab::dsp::SpscQueue<int, 8> q;
    check(q.empty(), "New SpscQueue must be empty");
    int out = -1;
    check(!q.pop(out), "Pop from empty queue must return false");

    for (int i = 0; i < 8; ++i) {
        check(q.push(100 + i), "Push within capacity must succeed");
    }
    check(!q.empty(), "Queue with items must not be empty");
    check(!q.push(999), "Push into full queue must return false");

    for (int i = 0; i < 8; ++i) {
        check(q.pop(out) && out == 100 + i, "Pop must preserve FIFO order");
    }
    check(q.empty(), "Queue must be empty after draining");
    check(!q.pop(out), "Pop after drain must return false");

    // Wrap-around across 10,000 items.
    int nextWrite = 0;
    int nextRead = 0;
    while (nextRead < 10000) {
        for (int k = 0; k < 5 && nextWrite < 10000; ++k) {
            if (q.push(nextWrite)) {
                ++nextWrite;
            }
        }
        for (int k = 0; k < 3 && nextRead < nextWrite; ++k) {
            check(q.pop(out) && out == nextRead, "Wrap-around FIFO order mismatch");
            ++nextRead;
        }
    }
    check(q.empty(), "Queue must be empty after wrap-around test");

    check(q.push(1) && q.push(2), "Push before clear");
    q.clear();
    check(q.empty() && !q.pop(out), "Clear must empty queue");
}

void testSmoothParam() {
    lab::dsp::SmoothParam p;
    p.reset(0.0f);
    check(p.current() == 0.0f && p.target() == 0.0f, "SmoothParam reset mismatch");

    constexpr double sr = 48000.0;
    constexpr float timeMs = 10.0f;
    p.setTarget(1.0f, sr, timeMs);
    check(p.target() == 1.0f, "SmoothParam target mismatch");

    const std::size_t fiveTauSamples = static_cast<std::size_t>(sr * (5.0 * timeMs * 0.001));
    float prev = p.current();
    for (std::size_t i = 0; i < fiveTauSamples; ++i) {
        const float v = p.next();
        check(std::isfinite(v), "SmoothParam produced non-finite value");
        check(v >= prev && v <= 1.0f, "SmoothParam rising ramp must be monotonic");
        prev = v;
    }
    check(std::abs(p.current() - 1.0f) < 0.01f, "SmoothParam must converge within 1% after 5 * timeMs");

    for (std::size_t i = 0; i < fiveTauSamples * 4; ++i) {
        p.next();
    }
    check(p.current() == 1.0f, "SmoothParam must snap to exact target");

    // Falling ramp + skip check.
    p.setTarget(0.25f, sr, timeMs);
    prev = p.current();
    for (int i = 0; i < 100; ++i) {
        const float v = p.next();
        check(v <= prev && v >= 0.25f, "SmoothParam falling ramp must be monotonic");
        prev = v;
    }
    p.skip(fiveTauSamples * 5);
    check(p.current() == 0.25f, "SmoothParam skip must reach exact target");

    // Non-finite input guard.
    p.setTarget(std::numeric_limits<float>::quiet_NaN(), sr, timeMs);
    check(std::isfinite(p.next()), "SmoothParam must reject NaN target");
}

void testSoftClipAndDenormals() {
    using lab::dsp::DenormalGuard;
    using lab::dsp::sanitizeSample;
    using lab::dsp::softClipAnalog;

    for (float x : {0.0f, 0.25f, -0.25f, 0.71f, -0.71f}) {
        check(softClipAnalog(x) == x, "softClipAnalog must be exact identity for |x| <= 0.71");
    }

    const float y0 = softClipAnalog(0.71f);
    const float y1 = softClipAnalog(0.85f);
    const float y2 = softClipAnalog(1.25f);
    const float y3 = softClipAnalog(2.5f);
    const float y10 = softClipAnalog(10.0f);
    check(y0 < y1 && y1 < y2 && y2 < y3 && y3 <= y10 && y10 < 1.0f,
          "softClipAnalog must be monotonic and strictly < 1.0 at x = 10.0");

    for (float x : {0.8f, 1.5f, 3.0f, 10.0f}) {
        check(softClipAnalog(-x) == -softClipAnalog(x), "softClipAnalog must be odd-symmetric");
    }

    check(softClipAnalog(std::numeric_limits<float>::quiet_NaN()) == 0.0f, "softClipAnalog NaN -> 0");
    check(softClipAnalog(std::numeric_limits<float>::infinity()) == 0.0f, "softClipAnalog Inf -> 0");
    check(sanitizeSample(std::numeric_limits<float>::quiet_NaN()) == 0.0f, "sanitizeSample NaN -> 0");
    check(sanitizeSample(std::numeric_limits<float>::infinity()) == 0.0f, "sanitizeSample Inf -> 0");
    check(sanitizeSample(-std::numeric_limits<float>::infinity()) == 0.0f, "sanitizeSample -Inf -> 0");
    check(sanitizeSample(25.0f) == 16.0f && sanitizeSample(-25.0f) == -16.0f,
          "sanitizeSample clamp [-16, 16]");
    check(sanitizeSample(0.42f) == 0.42f, "sanitizeSample preserves normal range");

    DenormalGuard guard;
    volatile float tiny = 1.0e-30f;
    const float subnormal = tiny * 1.0e-15f;
    check(std::isfinite(subnormal), "DenormalGuard calculation finite");
}

void testBrickwallLimiter() {
    using lab::dsp::BrickwallLimiter;

    constexpr double sr = 48000.0;
    constexpr std::size_t blockFrames = 256;
    constexpr double twoPi = 6.28318530717958647692;

    BrickwallLimiter limiter;
    limiter.prepare(sr, blockFrames);
    const std::size_t latency = limiter.latencySamples();
    check(latency > 0 && latency <= 128, "Unexpected lookahead latency");
    check(limiter.enabled(), "BrickwallLimiter must default to enabled");

    std::vector<float> outL(blockFrames), outR(blockFrames);

    {
        ScopedNoAlloc noAlloc;

        // 1. Enabled + -12 dBFS (0.25f) sine -> process() returns false, steady-state matches delayed input.
        limiter.reset();
        limiter.setEnabled(true);
        std::size_t sampleCounter = 0;
        for (int b = 0; b < 4; ++b) {
            for (std::size_t i = 0; i < blockFrames; ++i) {
                const float s = 0.25f * static_cast<float>(std::sin(twoPi * 1000.0 * sampleCounter / sr));
                outL[i] = s;
                outR[i] = -s;
                ++sampleCounter;
            }
            const bool active = limiter.process(outL.data(), outR.data(), blockFrames);
            check(!active, "-12 dBFS sine must not trigger limiter");
            if (b >= 1) {
                for (std::size_t i = 0; i < blockFrames; ++i) {
                    const std::size_t globalIdx = static_cast<std::size_t>(b) * blockFrames + i;
                    const float expected =
                        0.25f * static_cast<float>(std::sin(twoPi * 1000.0 * (globalIdx - latency) / sr));
                    check(std::abs(outL[i] - expected) < 1e-4f, "Quiet sine L deviated from delayed input");
                    check(std::abs(outR[i] + expected) < 1e-4f, "Quiet sine R deviated from delayed input");
                }
            }
        }

        // 2. Enabled + +6 dBFS (2.0f) sine -> every sample <= 0.945f, returns true.
        limiter.reset();
        limiter.setEnabled(true);
        sampleCounter = 0;
        for (int b = 0; b < 4; ++b) {
            for (std::size_t i = 0; i < blockFrames; ++i) {
                const float s = 2.0f * static_cast<float>(std::sin(twoPi * 440.0 * sampleCounter / sr));
                outL[i] = s;
                outR[i] = 0.5f * s;
                ++sampleCounter;
            }
            const bool active = limiter.process(outL.data(), outR.data(), blockFrames);
            if (b >= 1) {
                check(active, "+6 dBFS sine must report limiting active");
            }
            for (std::size_t i = 0; i < blockFrames; ++i) {
                check(std::abs(outL[i]) <= 0.945f && std::abs(outR[i]) <= 0.945f,
                      "+6 dBFS sine exceeded -0.5 dBFS ceiling");
            }
        }

        // 3. Enabled + sudden single-sample 5.0f impulse on quiet bed -> caught <= 0.945f, zero overshoot.
        limiter.reset();
        limiter.setEnabled(true);
        bool sawAttenuation = false;
        for (int b = 0; b < 3; ++b) {
            for (std::size_t i = 0; i < blockFrames; ++i) {
                const float bed = 0.05f * static_cast<float>(std::sin(twoPi * 300.0 * i / sr));
                outL[i] = bed;
                outR[i] = bed;
            }
            if (b == 0) {
                outL[140] = 5.0f;
                outR[140] = 0.4f; // Verify stereo link scales R alongside L spike.
            }
            if (limiter.process(outL.data(), outR.data(), blockFrames)) {
                sawAttenuation = true;
            }
            for (std::size_t i = 0; i < blockFrames; ++i) {
                check(std::abs(outL[i]) <= BrickwallLimiter::ceiling + 1e-6f,
                      "5.0f impulse overshot -0.5 dBFS ceiling");
                check(std::abs(outR[i]) <= BrickwallLimiter::ceiling + 1e-6f,
                      "Stereo R channel exceeded ceiling during impulse");
            }
        }
        check(sawAttenuation, "5.0f impulse must trigger attenuation report");

        // 4. Disabled + +6 dBFS (2.0f) sine -> passes through > 1.9f and returns false.
        limiter.reset();
        limiter.setEnabled(false);
        check(!limiter.enabled(), "Limiter enabled() must reflect disabled state");
        float maxPass = 0.0f;
        sampleCounter = 0;
        for (int b = 0; b < 3; ++b) {
            for (std::size_t i = 0; i < blockFrames; ++i) {
                const float s = 2.0f * static_cast<float>(std::sin(twoPi * 440.0 * sampleCounter / sr));
                outL[i] = s;
                outR[i] = s;
                ++sampleCounter;
            }
            const bool active = limiter.process(outL.data(), outR.data(), blockFrames);
            check(!active, "Disabled limiter must return false");
            for (std::size_t i = 0; i < blockFrames; ++i) {
                maxPass = std::max(maxPass, std::abs(outL[i]));
            }
        }
        check(maxPass > 1.9f, "Disabled limiter must pass +6 dBFS sine unchanged (> 1.9f)");

        // 5. Mid-sine toggle ON -> OFF -> ON must have bounded max sample-to-sample step (no click).
        limiter.reset();
        limiter.setEnabled(true);
        sampleCounter = 0;
        float prevSample = 0.0f;
        float maxStepDuringToggle = 0.0f;
        float peakWhenOff = 0.0f;
        float peakWhenReenabled = 0.0f;
        for (int b = 0; b < 16; ++b) {
            if (b == 4) {
                limiter.setEnabled(false);
            } else if (b == 10) {
                limiter.setEnabled(true);
            }
            for (std::size_t i = 0; i < blockFrames; ++i) {
                const float s = 2.0f * static_cast<float>(std::sin(twoPi * 440.0 * sampleCounter / sr));
                outL[i] = s;
                outR[i] = s;
                ++sampleCounter;
            }
            limiter.process(outL.data(), outR.data(), blockFrames);
            if (b >= 2) {
                for (std::size_t i = 0; i < blockFrames; ++i) {
                    maxStepDuringToggle = std::max(maxStepDuringToggle, std::abs(outL[i] - prevSample));
                    prevSample = outL[i];
                    if (b == 8) {
                        peakWhenOff = std::max(peakWhenOff, std::abs(outL[i]));
                    } else if (b == 14) {
                        peakWhenReenabled = std::max(peakWhenReenabled, std::abs(outL[i]));
                    }
                }
            } else {
                prevSample = outL[blockFrames - 1];
            }
        }
        // Natural max step of 2.0 * sin(440 Hz @ 48kHz) is ~0.1152; a hard click would jump > 0.8.
        check(maxStepDuringToggle < 0.25f, "Mid-sine toggle produced click discontinuity");
        check(peakWhenOff > 1.9f, "Limiter did not bypass after toggling OFF mid-sine");
        check(peakWhenReenabled <= 0.945f, "Limiter did not re-engage ceiling after toggling ON mid-sine");

        // 6. Non-finite sample guard inside process().
        limiter.reset();
        std::fill(outL.begin(), outL.end(), 0.1f);
        std::fill(outR.begin(), outR.end(), 0.1f);
        outL[10] = std::numeric_limits<float>::quiet_NaN();
        outR[20] = std::numeric_limits<float>::infinity();
        limiter.process(outL.data(), outR.data(), blockFrames);
        for (std::size_t i = 0; i < blockFrames; ++i) {
            check(std::isfinite(outL[i]) && std::isfinite(outR[i]),
                  "BrickwallLimiter must sanitize non-finite input samples");
        }

        // 7. Nested larger impulse inside lookahead window of earlier impulse -> zero overshoot.
        limiter.reset();
        limiter.setEnabled(true);
        std::fill(outL.begin(), outL.end(), 0.0f);
        std::fill(outR.begin(), outR.end(), 0.0f);
        outL[20] = 5.0f;
        outL[20 + latency / 2] = 10.0f;
        check(limiter.process(outL.data(), outR.data(), blockFrames),
              "Nested impulses must report limiting");
        for (std::size_t i = 0; i < blockFrames; ++i) {
            check(std::abs(outL[i]) <= BrickwallLimiter::ceiling + 1e-6f,
                  "Nested impulse overshot ceiling");
        }

        check(noAlloc.allocations() == 0, "Zero allocations allowed in BrickwallLimiter::process");
    }

    // 8. Re-preparing at 96 kHz scales lookahead latency and maintains zero-alloc ceiling protection.
    limiter.prepare(96000.0, 512);
    check(limiter.latencySamples() == 192, "96 kHz lookahead latency must be 192 samples (2 ms)");
    {
        std::vector<float> bufL(512, 0.0f), bufR(512, 0.0f);
        bufL[100] = 4.0f;
        bufR[100] = -4.0f;
        ScopedNoAlloc noAlloc96;
        check(limiter.process(bufL.data(), bufR.data(), bufL.size()),
              "96 kHz 4.0f impulse must report limiting");
        for (std::size_t i = 0; i < bufL.size(); ++i) {
            check(std::abs(bufL[i]) <= BrickwallLimiter::ceiling + 1e-6f &&
                      std::abs(bufR[i]) <= BrickwallLimiter::ceiling + 1e-6f,
                  "96 kHz impulse overshot ceiling");
        }
        check(noAlloc96.allocations() == 0, "Zero allocations at 96 kHz");
    }
}

class SineReader final : public lab::dsp::TrackReader {
  public:
    SineReader(double sampleRate, int64_t frames, unsigned chans, double freqL, float ampL,
               double freqR = 0.0, float ampR = 0.0f)
        : sr_(sampleRate), frames_(frames), chans_(chans), freqL_(freqL), ampL_(ampL),
          freqR_(freqR == 0.0 ? freqL : freqR), ampR_(ampR) {}

    size_t read(unsigned channel, int64_t frame, float* dst, size_t count) const noexcept override {
        if (dst == nullptr || count == 0 || channel >= chans_ || frame >= frames_) {
            return 0;
        }
        constexpr double twoPi = 6.28318530717958647692;
        const double freq = (channel == 0) ? freqL_ : freqR_;
        const float amp = (channel == 0) ? ampL_ : ampR_;
        size_t written = 0;
        for (size_t i = 0; i < count; ++i) {
            const int64_t f = frame + static_cast<int64_t>(i);
            if (f < 0) {
                dst[i] = 0.0f;
            } else if (f >= frames_) {
                break;
            } else {
                dst[i] = (freq == 0.0)
                             ? amp
                             : amp * static_cast<float>(std::sin(twoPi * freq * static_cast<double>(f) / sr_));
                ++written;
            }
        }
        return written;
    }

    int64_t totalFrames() const noexcept override { return frames_; }
    unsigned channels() const noexcept override { return chans_; }

  private:
    double sr_ = 48000.0;
    int64_t frames_ = 0;
    unsigned chans_ = 1;
    double freqL_ = 1000.0;
    float ampL_ = 0.0f;
    double freqR_ = 1000.0;
    float ampR_ = 0.0f;
};

float peakAbs(const std::vector<float>& buf) {
    float p = 0.0f;
    for (float x : buf) {
        p = std::max(p, std::abs(x));
    }
    return p;
}

float dbuScale(float dbu) {
    return std::pow(10.0f, (dbu - 4.0f) / 20.0f);
}

lab::Values quietDeskDefaults(const lab::Layout& board) {
    auto v = board.defaults(true);
    for (const auto& strip : board.strips) {
        v[strip.id + ".main"] = 0.0f;
        v[strip.id + ".level"] = lab::unity;
        v[strip.id + ".gain"] = lab::lineGainUnityPos;
        v[strip.id + ".mic"] = strip.stereo ? 0.0f : 1.0f;
    }
    v["main.level"] = lab::unity;
    v["main.mute"] = 0.0f;
    v["return.main"] = 1.0f;
    v["return.level"] = lab::unity;
    v["fx.level"] = lab::sendUnity;
    return v;
}

void setParamById(lab::dsp::ConsoleEngine& engine, const lab::dsp::ConsoleGraph& graph,
                  const std::string& id, float val) {
    const int idx = graph.findParam(id);
    check(idx >= 0, ("Missing param id: " + id).c_str());
    engine.setParam(static_cast<uint32_t>(idx), val);
}

void pumpBlocks(lab::dsp::ConsoleEngine& engine, std::vector<float>& outL, std::vector<float>& outR,
                int blocks) {
    for (int b = 0; b < blocks; ++b) {
        engine.process(outL.data(), outR.data(), outL.size());
    }
}

void testStripRefresh(const lab::Kit& kit) {
    // Exercise every control binding, including inactive inputs which may be
    // patched after the strip settles. No other strip should lose its cache.
    const auto board = lab::compose(kit.spec, kit.theme);
    auto graph = lab::dsp::compileGraph(kit.spec, board, board.defaults(), 48000, 64);
    for (auto& state : graph->stripStates)
        state.settled = true;
    for (size_t i = 0; i < graph->strips.size(); ++i) {
        const auto& strip = graph->strips[i];
        auto change = [&](int index) {
            if (index < 0)
                return;
            const float value = graph->target(index) > .5f ? .25f : .75f;
            graph->applyParam(static_cast<uint32_t>(index), value, 48000);
            for (size_t j = 0; j < graph->stripStates.size(); ++j)
                check(graph->stripStates[j].settled == (j != i), "Edit must refresh only its own strip");
            graph->stripStates[i].settled = true;
            graph->applyParam(static_cast<uint32_t>(index), value, 48000);
            check(graph->stripStates[i].settled, "Unchanged target should keep cached strip gains");
        };
        for (int index : {strip.gain, strip.level, strip.pan, strip.fx, strip.cut, strip.comp,
                          strip.low, strip.mid, strip.freq, strip.high, strip.mic, strip.pad,
                          strip.phantom, strip.polarity, strip.mute, strip.main, strip.pfl})
            change(index);
        for (int index : strip.sub)
            change(index);
        for (int index : strip.aux)
            change(index);
        for (int index : strip.auxPre)
            change(index);
    }
}

void testZeroAllocProcess(const lab::Kit& kit) {
    constexpr double sr = 48000.0;
    constexpr size_t block = 256;
    const auto board = lab::compose(kit.spec, kit.theme);
    auto v = quietDeskDefaults(board);
    v["ch1.mic"] = 0.0f;
    v["ch1.gain"] = lab::lineGainUnityPos;
    v["ch1.pan"] = 0.5f;
    v["ch1.main"] = 1.0f;

    auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
    lab::dsp::ConsoleEngine engine;
    engine.prepare(graph, sr, block);

    auto reader = std::make_shared<SineReader>(sr, 48000, 1, 1000.0, 0.12589254f);
    auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
    session->sampleRate = sr;
    session->durationFrames = 48000;
    session->tracks.push_back(
        lab::dsp::AudioTrackRef{1, 1.0f, true, 1, {lab::dsp::AudioClipRef{0, 48000, reader}}});

    auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
    patch->strips.resize(board.strips.size());
    patch->strips[0].line = {0, 0, dbuScale(4.0f), false, true, true};

    engine.setSessionSnapshot(session);
    engine.setPatchSnapshot(patch);
    engine.setTransport(true, 0, true, true, 100, 600);

    std::vector<float> outL(block, 0.0f), outR(block, 0.0f);
    const int gainIdx = graph->findParam("ch1.gain");
    const int panIdx = graph->findParam("ch1.pan");
    check(gainIdx >= 0 && panIdx >= 0, "Missing ch1 params");

    {
        ScopedNoAlloc noAlloc;
        for (int b = 0; b < 20; ++b) {
            engine.setParam(static_cast<uint32_t>(gainIdx),
                            lab::lineGainUnityPos + 0.005f * static_cast<float>(b % 4));
            engine.setParam(static_cast<uint32_t>(panIdx), (b % 2 == 0) ? 0.25f : 0.75f);
            if (b == 5) {
                engine.setAudition({lab::AuditionBus::Main, lab::AuditionLegs::LeftOnly});
            } else if (b == 10) {
                engine.setAudition({lab::AuditionBus::Main, lab::AuditionLegs::Stereo});
            } else if (b == 14) {
                engine.setTransport(true, 150, true, true, 100, 600);
            }
            engine.process(outL.data(), outR.data(), block);
            (void)engine.readTelemetry();
        }
        check(noAlloc.allocations() == 0, "Zero allocations allowed in ConsoleEngine::process and RT controls");
    }
    check(peakAbs(outL) > 0.01f && peakAbs(outR) > 0.01f, "Zero-alloc playback must produce audio");
    engine.reclaimRetired();
}

void testAnalogGainStagingAndPhantom(const lab::Kit& kit) {
    constexpr double sr = 48000.0;
    constexpr size_t block = 256;
    constexpr float minus18Dbfs = 0.12589254f;
    const auto board = lab::compose(kit.spec, kit.theme);

    auto runCase = [&](const lab::Values& v, const lab::dsp::ResolvedFeed& xlr,
                       const lab::dsp::ResolvedFeed& line, float amp) {
        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        engine.setLimiterEnabled(false);

        auto reader = std::make_shared<SineReader>(sr, 48000, 1, 1000.0, amp);
        auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
        session->sampleRate = sr;
        session->durationFrames = 48000;
        session->tracks.push_back(
            lab::dsp::AudioTrackRef{1, 1.0f, true, 1, {lab::dsp::AudioClipRef{0, 48000, reader}}});

        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].xlr = xlr;
        patch->strips[0].line = line;

        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        std::vector<float> outL(block), outR(block);
        pumpBlocks(engine, outL, outR, 4); // settle 5 ms fade-in + 2 ms limiter latency
        const auto tel = engine.readTelemetry();
        return std::tuple{peakAbs(outL), peakAbs(outR), tel};
    };

    // 1. +4 dBu into LINE at gain=0.40 (0 dB), pan=0 -> exact 1.0x (-18 dBFS in -> -18 dBFS out).
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;
        auto [pkL, pkR, tel] = runCase(v, {}, {0, 0, dbuScale(4.0f), false, false, true}, minus18Dbfs);
        check(std::abs(pkL - minus18Dbfs) < 1e-3f && pkR < 1e-6f && tel.stripSig[0] < 0.2f &&
                  lab::meterSegments(tel.mainL * 1.001f) == 8,
              "+4 dBu LINE at lineGainUnityPos must yield exact 1.0x unity and 0 dB VU (8 LEDs)");
    }

    // 2. +4 dBu into LINE at gain=0.0 (-20 dB) -> 0.1x.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = 0.0f;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;
        auto res = runCase(v, {}, {0, 0, dbuScale(4.0f), false, false, true}, minus18Dbfs);
        check(std::abs(std::get<0>(res) - 0.1f * minus18Dbfs) < 1e-4f,
              "+4 dBu LINE at 0.0 gain must attenuate by -20 dB (0.1x)");
    }

    // 3. -36 dBu Condenser (requiresPhantom) into MIC: silent when phantom=0; 1.0x unity when phantom=1 & gain=40/72 (+40 dB).
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 1.0f;
        v["ch1.gain"] = 40.0f / lab::micGainMaxDb;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;
        v["ch1.phantom"] = 0.0f;
        const lab::dsp::ResolvedFeed condenser{0, 0, dbuScale(-36.0f), true, true, true};
        auto [pkOff, pkOffR, telOff] = runCase(v, condenser, {}, minus18Dbfs);
        check(pkOff == 0.0f && pkOffR == 0.0f && telOff.stripSig[0] == 0.0f,
              "Condenser mic must output exact 0.0f when +48V is off");

        v["ch1.phantom"] = 1.0f;
        auto resOn = runCase(v, condenser, {}, minus18Dbfs);
        check(std::abs(std::get<0>(resOn) - minus18Dbfs) < 1e-3f,
              "-36 dBu condenser at +40 dB MIC gain with +48V on must reach unity");
    }

    // 4. Non-mic Active DI (requiresPhantom=true) requires ALL FOUR: .xlr, mic==1, balancedXlr==true, phantom==1.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;

        const lab::dsp::ResolvedFeed diBalanced{0, 0, dbuScale(-20.0f), true, true, true};
        const lab::dsp::ResolvedFeed diUnbalanced{0, 0, dbuScale(-20.0f), true, false, true};

        v["ch1.mic"] = 1.0f;
        v["ch1.phantom"] = 0.0f;
        check(std::get<0>(runCase(v, diBalanced, {}, minus18Dbfs)) == 0.0f, "Active DI silent when +48V off");

        v["ch1.phantom"] = 1.0f;
        check(std::get<0>(runCase(v, diUnbalanced, {}, minus18Dbfs)) == 0.0f,
              "Active DI silent when unbalanced");

        v["ch1.mic"] = 0.0f;
        check(std::get<0>(runCase(v, diBalanced, diBalanced, minus18Dbfs)) == 0.0f,
              "Active DI silent on LINE / mic==0");

        v["ch1.mic"] = 1.0f;
        check(std::get<0>(runCase(v, diBalanced, {}, minus18Dbfs)) > 0.01f,
              "Active DI passes audio when patched to balanced XLR with MIC & +48V on");
    }

    // 5. -50 dBu Dynamic Mic: LINE max (1.0 -> +52 dB) is -2 dB below unity; MIC at 54/72 hits 0 dB VU; MIC max (+72 dB) hits +15 dB VU red peak!
    {
        auto v = quietDeskDefaults(board);
        v["ch1.gain"] = 1.0f;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;
        const lab::dsp::ResolvedFeed dyn{0, 0, dbuScale(-50.0f), false, true, true};

        v["ch1.mic"] = 0.0f;
        const float pkLine = std::get<0>(runCase(v, {}, dyn, minus18Dbfs));
        const float expectedLine = minus18Dbfs * std::pow(10.0f, -2.0f / 20.0f);
        check(std::abs(pkLine - expectedLine) < 1e-3f,
              "-50 dBu dynamic mic at max LINE gain (+52 dB) must be -2 dB below unity");

        v["ch1.mic"] = 1.0f;
        v["ch1.gain"] = 54.0f / lab::micGainMaxDb;
        const auto resUnity = runCase(v, dyn, {}, minus18Dbfs);
        check(std::abs(std::get<0>(resUnity) - minus18Dbfs) < 1e-3f &&
                  lab::meterSegments(std::get<2>(resUnity).mainL * 1.001f) == 8,
              "-50 dBu dynamic mic at +54 dB MIC gain must hit 0 dB VU (8 segments)");

        v["ch1.gain"] = 1.0f; // +72 dB max MIC gain -> +18 dB over 0 VU -> drives into red +15 VU peak
        const auto resMax = runCase(v, dyn, {}, minus18Dbfs);
        check(std::get<0>(resMax) > 0.71f && lab::meterSegments(std::get<2>(resMax).mainL) == 12 &&
                  std::get<2>(resMax).stripSig[0] >= 0.71f,
              "-50 dBu dynamic mic at max +72 dB MIC gain must peak red (+15 dB VU / 12 segments)");
    }

    // 6. +4 dBu into MIC at gain=20/72 (+20 dB) on -18 dBFS stem soft-saturates < 1.0f and lights stripSig >= 0.71f; PAD restores -18 dBFS.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 1.0f;
        v["ch1.gain"] = 20.0f / lab::micGainMaxDb;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;
        v["ch1.pad"] = 0.0f;
        const lab::dsp::ResolvedFeed lineInMic{0, 0, dbuScale(4.0f), false, true, true};

        const auto resHot = runCase(v, lineInMic, {}, minus18Dbfs);
        check(std::get<0>(resHot) > 0.85f && std::get<0>(resHot) < 1.0f &&
                  std::get<2>(resHot).stripSig[0] >= 0.71f,
              "Overdriven +4 dBu in MIC must soft-saturate below 1.0f and trigger SIG >= 0.71f");

        v["ch1.pad"] = 1.0f;
        const auto resPad = runCase(v, lineInMic, {}, minus18Dbfs);
        check(std::abs(std::get<0>(resPad) - minus18Dbfs) < 1e-3f &&
                  std::get<2>(resPad).stripSig[0] < 0.2f,
              "Engaging -20 dB PAD must restore clean -18 dBFS level");
    }
}

void testFullRoutingTruthTable(const lab::Kit& kit) {
    constexpr double sr = 48000.0;
    constexpr size_t block = 256;
    const auto board = lab::compose(kit.spec, kit.theme);
    std::vector<float> outL(block), outR(block);

    auto r1 = std::make_shared<SineReader>(sr, 48000, 1, 1000.0, 0.2f);
    auto r2 = std::make_shared<SineReader>(sr, 48000, 1, 1000.0, 0.2f);
    auto rSilent = std::make_shared<SineReader>(sr, 48000, 1, 1000.0, 0.0f);
    auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
    session->sampleRate = sr;
    session->durationFrames = 48000;
    session->tracks.push_back({1, 1.0f, true, 1, {{0, 48000, r1}}});
    session->tracks.push_back({2, 1.0f, true, 1, {{0, 48000, r2}}});
    session->tracks.push_back({3, 1.0f, true, 1, {{0, 48000, rSilent}}});

    // Follow the same 1 kHz tone through both selectable GEQ paths and the PFL tap.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.main"] = v["ch1.pfl"] = 1.f;
        v["ch1.pan"] = 0.f;
        v["ch1.aux1"] = v["ch1.aux2"] = v["ch1.aux3"] = lab::sendUnity;
        v["geq.main"] = 1.f;
        v["geq3"] = .7f;
        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.f, false, false, true};
        engine.setSessionAndPatch(session, patch);
        engine.setTransport(true, 0, true, false, 0, 0);
        auto read = [&]() {
            pumpBlocks(engine, outL, outR, 10);
            return engine.readTelemetry();
        };
        const auto near = [](float a, float b) { return std::abs(a - b) < .002f; };
        auto tel = read();
        check(tel.monitor.label(board) == "PFL · CH 1", "Live monitor source names the PFL channel");
        check(near(tel.monitorPeaks[0], .2f) && near(tel.monitorPeaks[1], .2f) &&
                  engine.readTelemetry().monitorPeaks[0] == 0.f,
              "Polling a stale frame cannot extend the meter hold");
        check(near(tel.mainL, .399f) && near(tel.auxSig[0], .2f) && near(tel.monitorL, .2f),
              "GEQ on MAIN must leave AUX and PFL flat");
        setParamById(engine, *graph, "geq.main", 0.f);
        tel = read();
        check(near(tel.mainL, .2f) && near(tel.auxSig[0], .399f) && near(tel.auxSig[1], .399f) &&
                  near(tel.auxSig[2], .2f), "GEQ should process only AUX 1 and 2");
        setParamById(engine, *graph, "bypass", 1.f);
        tel = read();
        check(near(tel.auxSig[0], .2f) && near(tel.auxSig[1], .2f), "AUX bypass");
        setParamById(engine, *graph, "geq.main", 1.f);
        setParamById(engine, *graph, "ch1.mid", 1.f / 3.f); // −6 dB on the ±18 dB channel EQ
        tel = read();
        check(near(tel.mainL, .1f) && near(tel.monitorL, .1f) && near(tel.auxSig[2], .1f),
              "Strip EQ precedes PFL and PRE sends even with MAIN GEQ bypassed");
        setParamById(engine, *graph, "ch1.comp", 1.f);
        tel = read();
        check(tel.reductionDb[0] > 6.f, "Gain reduction follows the compressor before EQ");
        setParamById(engine, *graph, "aux1.afl", 1.f);
        setParamById(engine, *graph, "ch2.pfl", 1.f);
        check(read().monitor.label(board) == "PFL · 2 channels", "Multiple PFL overrides AFL");
        setParamById(engine, *graph, "ch1.pfl", 0.f);
        setParamById(engine, *graph, "ch2.pfl", 0.f);
        check(read().monitor.label(board) == "AFL · AUX 1", "Resume AFL after clearing PFL");
        setParamById(engine, *graph, "aux1.afl", 0.f);
        check(read().monitor.label(board) == "MAIN", "Resume MAIN after clearing AFL");
        pumpBlocks(engine, outL, outR, 2);
        setParamById(engine, *graph, "ch1.mute", 1.f);
        tel = read();
        check(tel.monitorL < 1.e-6f && tel.monitorPeaks[0] > .01f && tel.monitorPeaks[1] < 1.e-6f,
              "Keep a short left transient across callbacks without changing the live bar");
        check(read().monitorPeaks[0] < 1.e-6f, "A consumed transient cannot refresh the hold");
        setParamById(engine, *graph, "ch1.mute", 0.f);
        pumpBlocks(engine, outL, outR, 10);
        setParamById(engine, *graph, "ch2.pfl", 1.f);
        tel = read();
        check(tel.monitorPeaks[0] < 1.e-6f && tel.monitorPeaks[1] < 1.e-6f,
              "Switching to a silent PFL discards MAIN peaks including the crossfade");
    }

    // 1. Pre/Post AUX sends under channel mute & fader 0.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;
        v["ch1.subA"] = 1.0f;
        v["ch1.aux1"] = lab::sendUnity; // switchable -> starts POST
        v["ch1.aux1.pre"] = 0.0f;
        v["ch1.aux3"] = lab::sendUnity; // fixed PRE
        v["ch1.fx"] = lab::sendUnity;
        v["ch1.pfl"] = 1.0f;
        v["ch1.mute"] = 1.0f;
        v["ch1.level"] = 0.0f;

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        pumpBlocks(engine, outL, outR, 4);
        const auto tel = engine.readTelemetry();
        check(tel.auxSig[2] > 0.1f && tel.pflActive && tel.monitorL > 0.1f,
              "PRE aux and PFL must stay live when channel is muted and fader is 0");
        check(tel.auxSig[0] < 1e-6f && tel.fxSig < 1e-6f && tel.mainL < 1e-6f && tel.subL[0] < 1e-6f,
              "POST aux, FX, MAIN, and SUB must fall silent when channel is muted / fader is 0");
    }

    // 2. Polarity flip cancellation across MAIN, SUB 1-2, AUX 3, and FX.
    {
        auto v = quietDeskDefaults(board);
        for (auto ch : {"ch1", "ch2"}) {
            v[std::string(ch) + ".mic"] = 0.0f;
            v[std::string(ch) + ".gain"] = lab::lineGainUnityPos;
            v[std::string(ch) + ".pan"] = 0.0f;
            v[std::string(ch) + ".main"] = 1.0f;
            v[std::string(ch) + ".subA"] = 1.0f;
            v[std::string(ch) + ".aux3"] = lab::sendUnity;
            v[std::string(ch) + ".fx"] = lab::sendUnity;
        }
        v["ch2.polarity"] = 1.0f;

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};
        patch->strips[1].line = {1, 0, 1.0f, false, false, true};
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        pumpBlocks(engine, outL, outR, 4);
        const auto tel = engine.readTelemetry();
        check(tel.mainL < 1e-4f && tel.subL[0] < 1e-4f && tel.auxSig[2] < 1e-4f && tel.fxSig < 1e-4f,
              "Polarity flip on identical channel must cancel across MAIN, SUB, AUX, and FX");
    }

    // 3. Stereo strip ch17/18 in LINE mode: L normalizes to R; silent R plug breaks normalization.
    {
        size_t stereoIdx = 0;
        while (stereoIdx < board.strips.size() && !board.strips[stereoIdx].stereo) {
            ++stereoIdx;
        }
        check(stereoIdx < board.strips.size(), "Expected stereo strip");
        const std::string sid = board.strips[stereoIdx].id;

        auto v = quietDeskDefaults(board);
        v[sid + ".mic"] = 0.0f;
        v[sid + ".gain"] = lab::lineGainUnityPos;
        v[sid + ".pan"] = 0.5f;
        v[sid + ".main"] = 1.0f;

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);

        auto patchNorm = std::make_shared<lab::dsp::PatchSnapshot>();
        patchNorm->strips.resize(board.strips.size());
        patchNorm->strips[stereoIdx].line = {0, 0, 1.0f, false, false, true};

        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patchNorm);
        engine.setTransport(true, 0, true, false, 0, 0);
        pumpBlocks(engine, outL, outR, 4);
        check(peakAbs(outL) > 0.1f && std::abs(peakAbs(outL) - peakAbs(outR)) < 1e-5f,
              "Stereo LINE left must normalize to right when right socket is unpatched");

        auto patchBroken = std::make_shared<lab::dsp::PatchSnapshot>(*patchNorm);
        patchBroken->strips[stereoIdx].right = {2, 0, 1.0f, false, false, true};
        engine.setPatchSnapshot(patchBroken);
        pumpBlocks(engine, outL, outR, 4);
        check(peakAbs(outL) > 0.1f && peakAbs(outR) < 1e-6f,
              "Silent right plug must break stereo L-to-R normalization");
    }

    // 4. Split stereo subA independent left/right faders, mute, MAIN assign, and subA.afl when subA.main==0.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.5f;
        v["ch1.main"] = 0.0f;
        v["ch1.subA"] = 1.0f;
        v["subA.main"] = 0.0f;
        v["subA.afl"] = 1.0f;
        v["subA.left.level"] = lab::unity;
        v["subA.right.level"] = 0.0f;

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        pumpBlocks(engine, outL, outR, 4);
        auto tel = engine.readTelemetry();
        check(tel.subL[0] > 0.1f && tel.subR[0] < 1e-6f && tel.mainL < 1e-6f &&
                  tel.aflActive && tel.monitorL > 0.1f && tel.monitorR < 1e-6f,
              "SubA split L/R faders and AFL must operate even with subA.main == 0");

        setParamById(engine, *graph, "subA.right.level", lab::unity);
        setParamById(engine, *graph, "subA.main", 1.0f);
        pumpBlocks(engine, outL, outR, 20);
        tel = engine.readTelemetry();
        check(tel.subR[0] > 0.1f && tel.mainR > 0.1f, "SubA main assign must feed MAIN L/R");

        setParamById(engine, *graph, "subA.mute", 1.0f);
        pumpBlocks(engine, outL, outR, 2);
        tel = engine.readTelemetry();
        check(tel.subL[0] < 1e-6f && tel.subR[0] < 1e-6f && tel.mainL < 1e-6f,
              "SubA mute must silence both sub legs and MAIN contribution");
    }

    // 5. FX OUT stays dry. Only the delayed wet signal reaches return destinations.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.fx"] = lab::sendUnity;
        v["fx.select"] = 8.f / float(kit.spec.effects.size() - 1); // Slapback
        v["fx.value"] = 0.f;
        v["fx.level"] = lab::sendUnity;
        v["return.level"] = lab::unity;
        v["return.main"] = 1.0f;
        v["return.subA"] = 1.0f;
        v["return.aux3"] = lab::sendUnity;
        v["subA.left.level"] = 0.0f; // verify return enters BEFORE sub fader/mute
        v["subA.right.level"] = lab::unity;
        v["subA.main"] = 0.0f;

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        pumpBlocks(engine, outL, outR, 4);
        auto tel = engine.readTelemetry();
        check(std::abs(tel.fxSig - .2f) < 1e-3f && tel.returnL == 0 && tel.mainL == 0,
              "FX OUT precedes the first repeat without dry leakage");
        pumpBlocks(engine, outL, outR, 10);
        tel = engine.readTelemetry();
        check(tel.returnL > .05f && tel.returnR > .05f && tel.mainL == tel.returnL &&
                  tel.subL[0] == 0 && tel.subR[0] == tel.returnR && tel.auxSig[2] > .01f &&
                  std::abs(tel.fxSig - .2f) < 1e-3f, "Wet stereo return routes without feedback");
        setParamById(engine, *graph, "return.mute", 1);
        pumpBlocks(engine, outL, outR, 4);
        tel = engine.readTelemetry();
        check(tel.mainL == 0 && tel.returnR == 0 && tel.fxSig > .1f,
              "Return mute leaves dry FX output active");
    }

    // 6. PFL > AFL > MAIN priority, MAIN untouched, and room/phones local controls.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f; // MAIN L = 0.2, MAIN R = 0
        v["ch2.mic"] = 0.0f;
        v["ch2.gain"] = lab::lineGainUnityPos;
        v["ch2.pan"] = 1.0f;
        v["ch2.aux2"] = lab::sendUnity;
        v["ch2.aux2.pre"] = 1.0f;
        v["room"] = 0.46415888f; // ~1.0x monitorGain
        v["phones"] = 0.46415888f;

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};
        patch->strips[1].line = {1, 0, 1.0f, false, false, true};
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        pumpBlocks(engine, outL, outR, 4);
        auto tel = engine.readTelemetry();
        check(!tel.pflActive && !tel.aflActive && tel.monitorL > 0.15f && tel.monitorR < 1e-5f,
              "Monitor must follow MAIN when no PFL/AFL is active");

        setParamById(engine, *graph, "aux2.afl", 1.0f);
        pumpBlocks(engine, outL, outR, 2);
        tel = engine.readTelemetry();
        check(!tel.pflActive && tel.aflActive && tel.monitorL > 0.15f && tel.monitorR > 0.15f &&
                  tel.mainL > 0.15f && tel.mainR < 1e-5f,
              "AFL must override monitor without altering MAIN L/R");

        setParamById(engine, *graph, "ch1.pfl", 1.0f);
        pumpBlocks(engine, outL, outR, 2);
        tel = engine.readTelemetry();
        check(tel.pflActive && tel.monitorL > 0.15f && tel.monitorR > 0.15f && tel.mainR < 1e-5f,
              "PFL must take priority over AFL while keeping MAIN untouched");

        // Room/phones local controls: ch1 PFL is centered mono (L==R), switch back to MAIN (L=0.2, R=0) to test mono!
        setParamById(engine, *graph, "ch1.pfl", 0.0f);
        setParamById(engine, *graph, "aux2.afl", 0.0f);
        setParamById(engine, *graph, "room.mono", 1.0f);
        pumpBlocks(engine, outL, outR, 2);
        tel = engine.readTelemetry();
        check(std::abs(tel.roomL - 0.1f) < 1e-3f && std::abs(tel.roomR - 0.1f) < 1e-3f &&
                  tel.phonesL > 0.18f && tel.phonesR < 1e-5f,
              "room.mono must sum room L/R only without affecting phones");

        setParamById(engine, *graph, "room.dim", 1.0f);
        pumpBlocks(engine, outL, outR, 2);
        tel = engine.readTelemetry();
        check(std::abs(tel.roomL - 0.01f) < 1e-4f && tel.phonesL > 0.18f,
              "room.dim must attenuate room by -20 dB only");

        setParamById(engine, *graph, "room.mute", 1.0f);
        pumpBlocks(engine, outL, outR, 2);
        tel = engine.readTelemetry();
        check(tel.roomL < 1e-6f && tel.roomR < 1e-6f && tel.phonesL > 0.18f,
              "room.mute must silence room only");

        setParamById(engine, *graph, "phones.mono", 1.0f);
        pumpBlocks(engine, outL, outR, 2);
        tel = engine.readTelemetry();
        check(std::abs(tel.phonesL - 0.1f) < 1e-3f && std::abs(tel.phonesR - 0.1f) < 1e-3f,
              "phones.mono must sum phones L/R independently");

        // Switchable AUX1 PRE vs POST under channel mute + MAIN mute & AFL verification.
        setParamById(engine, *graph, "ch1.aux1", lab::sendUnity);
        setParamById(engine, *graph, "ch1.aux1.pre", 1.0f);
        setParamById(engine, *graph, "ch1.mute", 1.0f);
        pumpBlocks(engine, outL, outR, 12);
        tel = engine.readTelemetry();
        check(tel.auxSig[0] > 0.15f && tel.mainL < 1e-5f,
              "AUX1 switched to PRE must stay live when channel is muted");
        setParamById(engine, *graph, "ch1.mute", 0.0f);
        setParamById(engine, *graph, "main.mute", 1.0f);
        pumpBlocks(engine, outL, outR, 12);
        tel = engine.readTelemetry();
        check(tel.mainL < 1e-5f && !tel.aflActive && tel.monitorL < 1e-5f,
              "MAIN mute must silence MAIN out and default monitor feed");
    }
}

void testOutputAuditioningAndLimiterClipping(const lab::Kit& kit) {
    constexpr double sr = 48000.0;
    constexpr size_t block = 256;
    const auto board = lab::compose(kit.spec, kit.theme);
    std::vector<float> outL(block), outR(block);

    auto rL = std::make_shared<SineReader>(sr, 48000, 1, 1000.0, 0.25f);
    auto rR = std::make_shared<SineReader>(sr, 48000, 1, 500.0, 0.125f);
    auto rHot = std::make_shared<SineReader>(sr, 48000, 1, 440.0, 2.0f); // +6 dBFS
    auto rMinus18 = std::make_shared<SineReader>(sr, 48000, 1, 1000.0, 0.12589254f);
    auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
    session->sampleRate = sr;
    session->durationFrames = 48000;
    session->tracks.push_back({1, 1.0f, true, 1, {{0, 48000, rL}}});
    session->tracks.push_back({2, 1.0f, true, 1, {{0, 48000, rR}}});
    session->tracks.push_back({3, 1.0f, true, 1, {{0, 48000, rHot}}});
    session->tracks.push_back({4, 1.0f, true, 1, {{0, 48000, rMinus18}}});

    // 1. Auditioning matrix checks.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;
        v["ch1.aux1"] = lab::sendUnity;
        v["ch1.aux1.pre"] = 1.0f;
        v["ch2.mic"] = 0.0f;
        v["ch2.gain"] = lab::lineGainUnityPos;
        v["ch2.pan"] = 1.0f;
        v["ch2.main"] = 1.0f;
        v["ch2.subA"] = 1.0f;
        v["subA.main"] = 0.0f;
        v["ch2.pfl"] = 1.0f;
        v["room"] = 0.46415888f;
        v["phones"] = 0.46415888f;
        v["phones.mono"] = 1.0f;

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};
        patch->strips[1].line = {1, 0, 1.0f, false, false, true};
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        engine.setAudition({lab::AuditionBus::Main, lab::AuditionLegs::Stereo});
        pumpBlocks(engine, outL, outR, 4);
        check(std::abs(peakAbs(outL) - 0.25f) < 1e-3f && std::abs(peakAbs(outR) - 0.125f) < 1e-3f,
              "Audition Main/Stereo must carry independent L and R");

        engine.setAudition({lab::AuditionBus::Main, lab::AuditionLegs::LeftOnly});
        pumpBlocks(engine, outL, outR, 3);
        check(std::abs(peakAbs(outL) - 0.25f) < 1e-3f && outL == outR,
              "Audition Main/LeftOnly must be dual-mono L==R");

        engine.setAudition({lab::AuditionBus::SubA, lab::AuditionLegs::RightOnly});
        pumpBlocks(engine, outL, outR, 3);
        check(std::abs(peakAbs(outL) - 0.125f) < 1e-3f && outL == outR,
              "Audition SubA/RightOnly must be dual-mono");

        engine.setAudition({lab::AuditionBus::Aux1, lab::AuditionLegs::Stereo});
        pumpBlocks(engine, outL, outR, 3);
        check(std::abs(peakAbs(outL) - 0.25f) < 1e-3f && outL == outR,
              "Audition Aux1/Stereo must be dual-mono");

        engine.setAudition({lab::AuditionBus::Room, lab::AuditionLegs::Stereo});
        pumpBlocks(engine, outL, outR, 3);
        check(std::abs(peakAbs(outL) - 0.125f) < 1e-3f && std::abs(peakAbs(outR) - 0.125f) < 1e-3f,
              "Audition Room/Stereo must hear active PFL (ch2)");

        engine.setAudition({lab::AuditionBus::Phones, lab::AuditionLegs::Stereo});
        pumpBlocks(engine, outL, outR, 3);
        check(std::abs(peakAbs(outL) - 0.125f) < 1e-3f && outL == outR,
              "Audition Phones/Stereo must hear PFL + phones.mono");

        engine.setAudition({lab::AuditionBus::None, lab::AuditionLegs::Stereo});
        pumpBlocks(engine, outL, outR, 3);
        check(peakAbs(outL) < 1e-6f && peakAbs(outR) < 1e-6f,
              "Audition None must output exact silence");
    }

    // 2. Limiter ON vs OFF + honest clipping + clearClip + output gain +18 dB.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;
        v["ch2.mic"] = 0.0f;
        v["ch2.gain"] = lab::lineGainUnityPos;
        v["ch2.pan"] = 0.0f;
        v["ch2.main"] = 1.0f;

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        // Bypass preamp soft-clip by feeding two 0.99f (-0.1 dBFS -> sum = +6 dBFS) channels through main!
        auto r099 = std::make_shared<SineReader>(sr, 48000, 1, 440.0, 0.99f);
        auto hotSess = std::make_shared<lab::dsp::AudioSessionSnapshot>();
        hotSess->sampleRate = sr;
        hotSess->durationFrames = 48000;
        hotSess->tracks.push_back({1, 1.0f, true, 1, {{0, 48000, r099}}});
        hotSess->tracks.push_back({2, 1.0f, true, 1, {{0, 48000, r099}}});
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};
        patch->strips[1].line = {1, 0, 1.0f, false, false, true};
        // Note: 0.99f -> softClipAnalog(0.99f) = 0.946f per channel, sum = 1.892f (+5.5 dBFS).
        engine.setSessionSnapshot(hotSess);
        engine.setPatchSnapshot(patch);
        engine.setLimiterEnabled(true);
        engine.setTransport(true, 0, true, false, 0, 0);

        pumpBlocks(engine, outL, outR, 4);
        auto tel = engine.readTelemetry();
        check(peakAbs(outL) <= 0.945f && tel.limitingActive && !tel.outputClipped,
              "Limiter ON must hold +5.5 dBFS sum <= -0.5 dBFS with limitingActive and outputClipped == false");

        engine.setLimiterEnabled(false);
        pumpBlocks(engine, outL, outR, 4);
        tel = engine.readTelemetry();
        check(peakAbs(outL) == 1.0f && !tel.limitingActive && tel.outputClipped,
              "Limiter OFF must clamp at 1.0f, set limitingActive=false, and latch outputClipped=true");

        // Silence inputs and clear clip latch.
        setParamById(engine, *graph, "main.mute", 1.0f);
        pumpBlocks(engine, outL, outR, 2);
        engine.clearClip();
        check(!engine.readTelemetry().outputClipped, "clearClip() must reset outputClipped");

        // +18 dB transport output gain boosts -18 dBFS stem cleanly to ~0 dBFS.
        setParamById(engine, *graph, "main.mute", 0.0f);
        setParamById(engine, *graph, "ch2.main", 0.0f);
        auto patch18 = std::make_shared<lab::dsp::PatchSnapshot>();
        patch18->strips.resize(board.strips.size());
        patch18->strips[0].line = {0, 0, 1.0f, false, false, true};
        auto sess18 = std::make_shared<lab::dsp::AudioSessionSnapshot>();
        sess18->sampleRate = sr;
        sess18->durationFrames = 48000;
        sess18->tracks.push_back({4, 1.0f, true, 1, {{0, 48000, rMinus18}}});
        engine.setSessionSnapshot(sess18);
        engine.setPatchSnapshot(patch18);
        engine.setOutputGainDb(18.0f);
        pumpBlocks(engine, outL, outR, 12); // settle 10 ms outputGain smoother
        check(std::abs(peakAbs(outL) - 1.0f) < 0.02f,
              "Transport output gain +18 dB must boost -18 dBFS stem to ~0 dBFS");
    }
}

void testDezipperingAndLoopWrapSmoothness(const lab::Kit& kit) {
    constexpr double sr = 48000.0;
    constexpr size_t block = 256;
    const auto board = lab::compose(kit.spec, kit.theme);
    std::vector<float> outL(block), outR(block);

    auto measureMaxStep = [](const std::vector<float>& buf, float& prevTail) {
        float maxStep = 0.0f;
        for (float s : buf) {
            maxStep = std::max(maxStep, std::abs(s - prevTail));
            prevTail = s;
        }
        return maxStep;
    };

    // 1. Mid-sine mute toggle & rapid fader jump 0 -> 1.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;

        auto reader = std::make_shared<SineReader>(sr, 48000, 1, 440.0, 0.25f);
        auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
        session->sampleRate = sr;
        session->durationFrames = 48000;
        session->tracks.push_back({1, 1.0f, true, 1, {{0, 48000, reader}}});
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        engine.setLimiterEnabled(false);
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        pumpBlocks(engine, outL, outR, 4);
        float prev = outL.back();
        float maxMuteStep = 0.0f;
        setParamById(engine, *graph, "ch1.mute", 1.0f);
        for (int b = 0; b < 4; ++b) {
            engine.process(outL.data(), outR.data(), block);
            maxMuteStep = std::max(maxMuteStep, measureMaxStep(outL, prev));
        }
        check(maxMuteStep < 0.05f && peakAbs(outL) < 1e-6f,
              "Mid-sine mute toggle must fade smoothly without click");

        setParamById(engine, *graph, "ch1.level", 0.0f);
        pumpBlocks(engine, outL, outR, 12);
        setParamById(engine, *graph, "ch1.mute", 0.0f);
        pumpBlocks(engine, outL, outR, 2);

        prev = outL.back();
        float maxFaderStep = 0.0f;
        setParamById(engine, *graph, "ch1.level", 1.0f);
        for (int b = 0; b < 12; ++b) {
            engine.process(outL.data(), outR.data(), block);
            maxFaderStep = std::max(maxFaderStep, measureMaxStep(outL, prev));
        }
        check(maxFaderStep < 0.10f && peakAbs(outL) > 0.7f,
              "Rapid fader jump 0 -> 1 must de-zipper smoothly");
    }

    // 2. Tight loop wrap on clip with start > 0 and deliberate ~180 deg phase boundary.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;

        // 440 Hz @ 48 kHz -> period ~109.09 samples; loop length 1036 samples (~9.5 cycles) creates ~180 deg jump!
        auto reader = std::make_shared<SineReader>(sr, 10000, 1, 440.0, 0.25f);
        auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
        session->sampleRate = sr;
        session->durationFrames = 12000;
        session->tracks.push_back({1, 1.0f, true, 1, {{1000, 10000, reader}}});
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        engine.setLimiterEnabled(false);
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 1500, true, true, 1500, 2536);

        pumpBlocks(engine, outL, outR, 2);
        float prev = outL.back();
        float maxLoopStep = 0.0f;
        for (int b = 0; b < 12; ++b) {
            engine.process(outL.data(), outR.data(), block);
            maxLoopStep = std::max(maxLoopStep, measureMaxStep(outL, prev));
        }
        check(maxLoopStep < 0.05f, "Loop wrap crossfade must prevent step click across phase jump");
    }

    // 3. Two rapid seeks in the same block before process(), and pause -> seek -> play within 5 ms.
    {
        auto v = quietDeskDefaults(board);
        v["ch1.mic"] = 0.0f;
        v["ch1.gain"] = lab::lineGainUnityPos;
        v["ch1.pan"] = 0.0f;
        v["ch1.main"] = 1.0f;

        auto reader = std::make_shared<SineReader>(sr, 48000, 1, 440.0, 0.25f);
        auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
        session->sampleRate = sr;
        session->durationFrames = 48000;
        session->tracks.push_back({1, 1.0f, true, 1, {{0, 48000, reader}}});
        auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
        patch->strips.resize(board.strips.size());
        patch->strips[0].line = {0, 0, 1.0f, false, false, true};

        auto graph = lab::dsp::compileGraph(kit.spec, board, v, sr, block);
        lab::dsp::ConsoleEngine engine;
        engine.prepare(graph, sr, block);
        engine.setLimiterEnabled(false);
        engine.setSessionSnapshot(session);
        engine.setPatchSnapshot(patch);
        engine.setTransport(true, 0, true, false, 0, 0);

        pumpBlocks(engine, outL, outR, 4); // settle 5 ms fade-in; playheadFrame == 1024
        float prev = outL.back();

        constexpr double twoPi = 6.28318530717958647692;
        const double curSample = 0.25 * std::sin(twoPi * 440.0 * 1023.0 / sr);
        int64_t seek2 = 20000;
        for (int64_t f = 20000; f < 20120; ++f) {
            const double s = 0.25 * std::sin(twoPi * 440.0 * static_cast<double>(f) / sr);
            if (std::abs(s - curSample) > 0.35) {
                seek2 = f;
                break;
            }
        }

        engine.setTransport(true, 10000, true, false, 0, 0);
        engine.setTransport(true, seek2, true, false, 0, 0);
        float maxRapidSeekStep = 0.0f;
        for (int b = 0; b < 4; ++b) {
            engine.process(outL.data(), outR.data(), block);
            maxRapidSeekStep = std::max(maxRapidSeekStep, measureMaxStep(outL, prev));
        }
        check(maxRapidSeekStep < 0.05f && engine.readTelemetry().playheadFrame >= seek2,
              "Two rapid seeks in same block must crossfade without click discontinuity");

        const int64_t curFrame = engine.readTelemetry().playheadFrame;
        const double pauseCurSample =
            0.25 * std::sin(twoPi * 440.0 * static_cast<double>(curFrame + 63) / sr);
        int64_t seek3 = 30000;
        for (int64_t f = 30000; f < 30120; ++f) {
            const double s = 0.25 * std::sin(twoPi * 440.0 * static_cast<double>(f) / sr);
            if (std::abs(s - pauseCurSample) > 0.35) {
                seek3 = f;
                break;
            }
        }
        std::vector<float> shortL(64), shortR(64);
        engine.setTransport(false, 0, false, false, 0, 0);
        engine.process(shortL.data(), shortR.data(), shortL.size());
        float maxPauseResumeStep = measureMaxStep(shortL, prev);
        engine.setTransport(true, seek3, true, false, 0, 0);
        for (int b = 0; b < 4; ++b) {
            engine.process(outL.data(), outR.data(), block);
            maxPauseResumeStep = std::max(maxPauseResumeStep, measureMaxStep(outL, prev));
        }
        check(maxPauseResumeStep < 0.05f && engine.readTelemetry().playheadFrame >= seek3,
              "Pause -> seek -> play within 5 ms must crossfade without click discontinuity");
    }
}

void testTopologyHotSwapAnd32ChPerf(const lab::Kit& kit) {
    constexpr double sr = 48000.0;
    constexpr size_t block = 256;

    lab::Spec spec32 = kit.spec;
    spec32.inputs = 32;
    spec32.counts = {32, 0}; // 32 mono strips
    spec32.aux = 4;
    const auto board32 = lab::compose(spec32, kit.theme);
    auto v32 = board32.defaults(true);
    for (const auto& s : board32.strips) {
        v32[s.id + ".mic"] = 0.0f;
        v32[s.id + ".gain"] = lab::lineGainUnityPos;
        v32[s.id + ".main"] = 1.0f;
        v32[s.id + ".subA"] = 1.0f;
        v32[s.id + ".subB"] = 1.0f;
        v32[s.id + ".aux1"] = lab::sendUnity;
        v32[s.id + ".aux2"] = lab::sendUnity;
        v32[s.id + ".aux3"] = lab::sendUnity;
        v32[s.id + ".aux4"] = lab::sendUnity;
        v32[s.id + ".fx"] = lab::sendUnity;
        v32[s.id + ".level"] = lab::unity;
    }
    v32["main.level"] = lab::unity;

    auto graph32 = lab::dsp::compileGraph(spec32, board32, v32, sr, block);
    std::weak_ptr<lab::dsp::ConsoleGraph> weak32 = graph32;

    lab::dsp::ConsoleEngine engine;
    engine.prepare(graph32, sr, block);

    auto reader = std::make_shared<SineReader>(sr, 480000, 1, 440.0, 0.02f);
    auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
    session->sampleRate = sr;
    session->durationFrames = 480000;
    auto patch32 = std::make_shared<lab::dsp::PatchSnapshot>();
    patch32->strips.resize(board32.strips.size());
    for (size_t i = 0; i < board32.strips.size(); ++i) {
        session->tracks.push_back({static_cast<lab::TrackId>(i + 1), 1.0f, true, 1, {{0, 480000, reader}}});
        patch32->strips[i].line = {static_cast<int>(i), 0, 1.0f, false, false, true};
    }

    engine.setSessionSnapshot(session);
    engine.setPatchSnapshot(patch32);
    engine.setAudition({lab::AuditionBus::Aux4, lab::AuditionLegs::Stereo});
    engine.setTransport(true, 0, true, true, 0, 480000);

    std::vector<float> outL(block), outR(block);
    pumpBlocks(engine, outL, outR, 4);

    // Performance benchmark: 32 mono strips / 4 aux / 256 samples in Release.
    constexpr int perfBlocks = 1000;
    double elapsedMs = 0.0;
    {
        ScopedNoAlloc noAlloc;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < perfBlocks; ++b) {
            engine.process(outL.data(), outR.data(), block);
        }
        const auto t1 = std::chrono::steady_clock::now();
        elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        check(noAlloc.allocations() == 0, "32-channel process loop must allocate zero bytes");
    }
    const double avgBlockMs = elapsedMs / perfBlocks;
    std::cout << "32-strip 4-aux 256-sample average block time: " << avgBlockMs << " ms\n";
#ifdef NDEBUG
    check(avgBlockMs < 1.0, "32-strip 256-sample Release processing must average < 1.0 ms");
#endif

    // Topology hot-swap: 32-ch / 4-aux (auditioning Aux4) -> 12-ch / 2-aux (must fall back Aux4 -> Main).
    lab::Spec spec12 = kit.spec;
    spec12.inputs = 12;
    spec12.counts = spec12.presets.at(12);
    spec12.aux = 2;
    const auto board12 = lab::compose(spec12, kit.theme);
    auto v12 = quietDeskDefaults(board12);
    v12["ch1.mic"] = 0.0f;
    v12["ch1.gain"] = lab::lineGainUnityPos;
    v12["ch1.pan"] = 0.5f;
    v12["ch1.main"] = 1.0f;
    auto graph12 = lab::dsp::compileGraph(spec12, board12, v12, sr, block);

    auto patch12 = std::make_shared<lab::dsp::PatchSnapshot>();
    patch12->strips.resize(board12.strips.size());
    patch12->strips[0].line = {0, 0, 1.0f, false, false, true};

    std::weak_ptr<const lab::dsp::AudioSessionSnapshot> weakSess = session;
    std::weak_ptr<const lab::dsp::PatchSnapshot> weakPatch = patch32;

    graph32.reset(); // Engine holds the only remaining ownership via SnapshotSlot.
    patch32.reset();
    session.reset();
    auto session12 = std::make_shared<lab::dsp::AudioSessionSnapshot>();
    session12->sampleRate = sr;
    session12->durationFrames = 480000;
    session12->tracks.push_back({1, 1.0f, true, 1, {{0, 480000, reader}}});

    engine.swapGraph(graph12);
    engine.setPatchSnapshot(patch12);
    engine.setSessionSnapshot(session12);
    check(!weak32.expired() && !weakSess.expired() && !weakPatch.expired(),
          "Old snapshots must stay pinned until audio thread observes swap");

    {
        ScopedNoAlloc noAllocSwap;
        pumpBlocks(engine, outL, outR, 4);
        check(noAllocSwap.allocations() == 0, "Audio thread must not delete old graph/snapshots during swap");
    }
    check(!weak32.expired() && !weakSess.expired() && !weakPatch.expired(),
          "Audio thread must never drop last shared_ptr refcount on retired snapshots");

    engine.reclaimRetired();
    check(weak32.expired() && weakSess.expired() && weakPatch.expired(),
          "reclaimRetired() must free old graph, session, and patch off the audio thread");
    check(peakAbs(outL) > 0.01f && engine.audition() == lab::AuditionTarget{lab::AuditionBus::Main, lab::AuditionLegs::Stereo},
          "Aux4 audition must automatically fall back to Main after shrinking to 2 auxes");

    // Odd block size (137 frames) + natural end-of-session + replay without explicit seek.
    auto sessionShort = std::make_shared<lab::dsp::AudioSessionSnapshot>();
    sessionShort->sampleRate = sr;
    sessionShort->durationFrames = 800;
    sessionShort->tracks.push_back({1, 1.0f, true, 1, {{0, 800, reader}}});
    engine.setSessionSnapshot(sessionShort);
    engine.setTransport(true, 0, true, false, 0, 0);
    std::vector<float> oddL(137), oddR(137);
    for (int b = 0; b < 10; ++b) {
        engine.process(oddL.data(), oddR.data(), oddL.size());
    }
    auto telEnd = engine.readTelemetry();
    check(!telEnd.playing && telEnd.playheadFrame == 800,
          "Playback must stop cleanly at session durationFrames");

    engine.setTransport(true, 0, false, false, 0, 0);
    for (int b = 0; b < 3; ++b) {
        engine.process(oddL.data(), oddR.data(), oddL.size());
    }
    auto telReplay = engine.readTelemetry();
    check(telReplay.playing && telReplay.playheadFrame > 0 && telReplay.playheadFrame < 800 &&
              peakAbs(oddL) > 0.005f,
          "Re-pressing Play at end-of-session must rewind to 0 and replay cleanly");
}

void appendLe16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
}

void appendLe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xffu));
}

std::vector<uint8_t> initWavHeader(uint16_t audioFormat, uint16_t channels, unsigned sampleRate,
                                   uint16_t bitsPerSample, int frames) {
    const uint16_t blockAlign = static_cast<uint16_t>(channels * (bitsPerSample / 8u));
    const uint32_t dataBytes = static_cast<uint32_t>(frames) * blockAlign;
    std::vector<uint8_t> bytes;
    bytes.reserve(44u + dataBytes);
    auto pushTag = [&](const char* tag) {
        for (int i = 0; i < 4; ++i) {
            bytes.push_back(static_cast<uint8_t>(tag[i]));
        }
    };
    pushTag("RIFF");
    appendLe32(bytes, 36u + dataBytes);
    pushTag("WAVE");
    pushTag("fmt ");
    appendLe32(bytes, 16u);
    appendLe16(bytes, audioFormat);
    appendLe16(bytes, channels);
    appendLe32(bytes, sampleRate);
    appendLe32(bytes, sampleRate * blockAlign);
    appendLe16(bytes, blockAlign);
    appendLe16(bytes, bitsPerSample);
    pushTag("data");
    appendLe32(bytes, dataBytes);
    return bytes;
}

std::vector<uint8_t> makeStereoWav16(unsigned sampleRate, int frames, double freqL, float ampL,
                                     double freqR, float ampR) {
    auto bytes = initWavHeader(1u, 2u, sampleRate, 16u, frames);
    constexpr double twoPi = 6.28318530717958647692;
    for (int i = 0; i < frames; ++i) {
        const double l = std::clamp(
            static_cast<double>(ampL) * std::sin(twoPi * freqL * static_cast<double>(i) / sampleRate),
            -1.0, 1.0);
        const double r = std::clamp(
            static_cast<double>(ampR) * std::sin(twoPi * freqR * static_cast<double>(i) / sampleRate),
            -1.0, 1.0);
        const auto sL = static_cast<int16_t>(std::llround(l * 32767.0));
        const auto sR = static_cast<int16_t>(std::llround(r * 32767.0));
        appendLe16(bytes, static_cast<uint16_t>(sL));
        appendLe16(bytes, static_cast<uint16_t>(sR));
    }
    return bytes;
}

std::vector<uint8_t> makeMonoWavFloat32WithNonFinite(unsigned sampleRate, int frames) {
    auto bytes = initWavHeader(3u, 1u, sampleRate, 32u, frames);
    for (int i = 0; i < frames; ++i) {
        float s = 0.25f;
        if (i == 10) {
            s = std::numeric_limits<float>::quiet_NaN();
        } else if (i == 20) {
            s = std::numeric_limits<float>::infinity();
        } else if (i == 30) {
            s = -std::numeric_limits<float>::infinity();
        }
        uint32_t bits = 0;
        std::memcpy(&bits, &s, sizeof(bits));
        appendLe32(bytes, bits);
    }
    return bytes;
}

std::vector<uint8_t> makeMonoFlac16(unsigned sampleRate, const std::vector<int16_t>& samples) {
    // Valid 1-frame verbatim 16-bit mono FLAC (supports 48000 Hz, <= 256 samples).
    std::vector<uint8_t> out{'f', 'L', 'a', 'C'};
    // STREAMINFO metadata block (last = 1, type = 0, len = 34).
    out.push_back(0x80);
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(0x22);

    const uint16_t blockSize = static_cast<uint16_t>(samples.size());
    out.push_back(static_cast<uint8_t>(blockSize >> 8));
    out.push_back(static_cast<uint8_t>(blockSize & 0xffu));
    out.push_back(static_cast<uint8_t>(blockSize >> 8));
    out.push_back(static_cast<uint8_t>(blockSize & 0xffu));
    for (int i = 0; i < 6; ++i) {
        out.push_back(0); // unknown min/max frame size
    }
    const uint64_t totalSamples = samples.size();
    const uint64_t infoPacked =
        (static_cast<uint64_t>(sampleRate) << 44) | (0ULL << 41) | (15ULL << 36) | totalSamples;
    for (int shift = 56; shift >= 0; shift -= 8) {
        out.push_back(static_cast<uint8_t>((infoPacked >> shift) & 0xffu));
    }
    for (int i = 0; i < 16; ++i) {
        out.push_back(0); // MD5 unset
    }

    const size_t frameStart = out.size();
    out.push_back(0xFF);
    out.push_back(0xF8);
    // Blocksize code 0110 (8-bit (n-1) in header), sample rate code 1010 (48 kHz).
    out.push_back(0x6A);
    // Channel 0000 (1 ch mono), bps 100 (16-bit), reserved 0.
    out.push_back(0x08);
    // UTF-8 frame index 0.
    out.push_back(0x00);
    // 8-bit blocksize - 1.
    out.push_back(static_cast<uint8_t>(blockSize - 1));

    // CRC-8 (poly 0x07) over frame header bytes.
    uint8_t crc8 = 0;
    for (size_t i = frameStart; i < out.size(); ++i) {
        crc8 ^= out[i];
        for (int b = 0; b < 8; ++b) {
            crc8 = (crc8 & 0x80u) ? static_cast<uint8_t>((crc8 << 1) ^ 0x07u)
                                   : static_cast<uint8_t>(crc8 << 1);
        }
    }
    out.push_back(crc8);

    // Subframe header: verbatim (0x02), 0 wasted bits.
    out.push_back(0x02);
    for (int16_t s : samples) {
        const uint16_t u = static_cast<uint16_t>(s);
        out.push_back(static_cast<uint8_t>(u >> 8));
        out.push_back(static_cast<uint8_t>(u & 0xffu));
    }

    // CRC-16 (poly 0x8005) over entire frame.
    uint16_t crc16 = 0;
    for (size_t i = frameStart; i < out.size(); ++i) {
        crc16 ^= static_cast<uint16_t>(out[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            crc16 = (crc16 & 0x8000u) ? static_cast<uint16_t>((crc16 << 1) ^ 0x8005u)
                                      : static_cast<uint16_t>(crc16 << 1);
        }
    }
    out.push_back(static_cast<uint8_t>(crc16 >> 8));
    out.push_back(static_cast<uint8_t>(crc16 & 0xffu));
    return out;
}

int countRisingZeroCrossings(const std::vector<float>& buf, size_t start, size_t end) {
    int crossings = 0;
    for (size_t i = start + 1; i < end; ++i) {
        if (buf[i - 1] <= 0.0f && buf[i] > 0.0f) {
            ++crossings;
        }
    }
    return crossings;
}

void testSupportedExtensions() {
    using lab::audio::isSupportedAudioExtension;
    check(isSupportedAudioExtension("stem.wav"), ".wav must be supported");
    check(isSupportedAudioExtension("STEM.WAV"), ".WAV must be supported");
    check(isSupportedAudioExtension("dir/track.flac"), ".flac must be supported");
    check(isSupportedAudioExtension("dir/TRACK.FLAC"), ".FLAC must be supported");
    check(isSupportedAudioExtension("vocal.mp3"), ".mp3 must be supported");
    check(isSupportedAudioExtension("vocal.Mp3"), ".Mp3 must be supported");

    check(!isSupportedAudioExtension("notes.txt"), ".txt must not be supported");
    check(!isSupportedAudioExtension("cover.png"), ".png must not be supported");
    check(!isSupportedAudioExtension("loop.ogg"), ".ogg must not be supported");
    check(!isSupportedAudioExtension(""), "empty path must not be supported");
    check(!isSupportedAudioExtension("no_extension"), "extensionless path must not be supported");
}

void testDecodeWavAndResample() {
    constexpr unsigned nativeRate = 44100;
    constexpr unsigned targetRate = 48000;
    constexpr int nativeFrames = 11025; // 0.25 s
    const auto wav = makeStereoWav16(nativeRate, nativeFrames, 1000.0, 0.5f, 500.0, 0.5f);

    const auto res = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "stereo_test", targetRate);
    check(res.track.name == "stereo_test", "Track name must preserve provided name");
    check(res.track.channels == 2, "Decoded stereo WAV must report 2 track channels");
    check(res.track.clips.size() == 1, "Decoded WAV must produce 1 clip");
    check(res.track.clips[0].start == 0.0, "Decoded clip must start at 0");
    check(res.track.clips[0].traces.size() == 2, "Decoded stereo clip must build 2 envelope traces");
    check(res.track.clips[0].audio != nullptr && res.audio != nullptr,
          "Decoded clip must attach non-null audio reader");
    check(res.track.clips[0].audio.get() == res.audio.get(),
          "clip.audio must point to the same DecodedAudio instance");
    check(res.audio->nativeSampleRate == nativeRate, "nativeSampleRate must reflect file sample rate");
    check(res.audio->targetSampleRate == targetRate, "targetSampleRate must match requested rate");
    check(res.audio->channels() == 2 && res.audio->channelCount == 2,
          "DecodedAudio channelCount must be 2");

    const int64_t expectedFrames =
        static_cast<int64_t>(std::llround(static_cast<double>(nativeFrames) * targetRate / nativeRate));
    check(std::abs(res.audio->totalFrames() - expectedFrames) <= 8,
          "Resampled frame count must match round(nativeFrames * 48000 / 44100) +/- 8");
    check(res.audio->frameCount == res.audio->totalFrames(), "frameCount must match totalFrames()");
    check(res.audio->memoryBytes() == static_cast<size_t>(res.audio->totalFrames()) * 2 * sizeof(float),
          "memoryBytes() must match decoded float PCM storage");
    check(std::abs(res.track.clips[0].length -
                   static_cast<double>(res.audio->totalFrames()) / static_cast<double>(targetRate)) < 1e-6,
          "clip.length must match decoded duration");
    check(!res.track.clips[0].traces[0].bins.empty() && !res.track.clips[0].traces[1].bins.empty(),
          "Decoded envelope traces must contain peak bins");
    check(res.track.clips[0].at(0.125, 0) > 0.25f && res.track.clips[0].at(0.125, 1) > 0.25f,
          "Envelope traces must capture non-zero audio peaks");

    const size_t total = static_cast<size_t>(res.audio->totalFrames());
    std::vector<float> fullL(total, 0.0f);
    std::vector<float> fullR(total, 0.0f);
    std::vector<float> scratch(16, 0.0f);

    {
        ScopedNoAlloc noAlloc;
        const size_t gotL = res.audio->read(0, 0, fullL.data(), total);
        const size_t gotR = res.audio->read(1, 0, fullR.data(), total);
        check(gotL == total && gotR == total, "Full channel reads must copy totalFrames()");

        // Negative frame partial overlap: [-5, 11) -> 5 leading zeros + 11 copied frames.
        std::fill(scratch.begin(), scratch.end(), 7.7f);
        const size_t negOverlap = res.audio->read(0, -5, scratch.data(), scratch.size());
        check(negOverlap == 11, "Negative partial overlap must return frames copied");
        for (size_t i = 0; i < 5; ++i) {
            check(scratch[i] == 0.0f, "Frames before 0 must zero-fill");
        }
        for (size_t i = 0; i < 11; ++i) {
            check(scratch[5 + i] == fullL[i], "Frames >= 0 in partial overlap must match PCM");
        }

        // Past-end partial overlap: [total - 6, total + 10) -> 6 copied frames + 10 trailing zeros.
        std::fill(scratch.begin(), scratch.end(), 7.7f);
        const size_t tailOverlap =
            res.audio->read(1, static_cast<int64_t>(total) - 6, scratch.data(), scratch.size());
        check(tailOverlap == 6, "Past-end partial overlap must return frames copied");
        for (size_t i = 0; i < 6; ++i) {
            check(scratch[i] == fullR[total - 6 + i], "Valid tail frames must match PCM");
        }
        for (size_t i = 6; i < scratch.size(); ++i) {
            check(scratch[i] == 0.0f, "Frames past frameCount must zero-fill");
        }

        // Completely out-of-range and invalid channel reads must zero-fill dst and return 0.
        std::fill(scratch.begin(), scratch.end(), 7.7f);
        check(res.audio->read(0, -32, scratch.data(), scratch.size()) == 0,
              "Fully negative read must return 0");
        check(peakAbs(scratch) == 0.0f, "Fully negative read must zero-fill dst");

        std::fill(scratch.begin(), scratch.end(), 7.7f);
        check(res.audio->read(0, static_cast<int64_t>(total) + 10, scratch.data(), scratch.size()) == 0,
              "Fully past-end read must return 0");
        check(peakAbs(scratch) == 0.0f, "Fully past-end read must zero-fill dst");

        std::fill(scratch.begin(), scratch.end(), 7.7f);
        check(res.audio->read(2, 0, scratch.data(), scratch.size()) == 0,
              "Out-of-range channel read must return 0");
        check(peakAbs(scratch) == 0.0f, "Out-of-range channel read must zero-fill dst");

        check(res.audio->read(0, 0, scratch.data(), 0) == 0, "Zero-count read must return 0");
        check(noAlloc.allocations() == 0, "Zero allocations allowed in DecodedAudio::read()");
    }

    check(peakAbs(fullL) > 0.35f && peakAbs(fullR) > 0.35f, "Decoded L and R must be non-zero");
    float maxDiff = 0.0f;
    for (size_t i = 0; i < total; ++i) {
        maxDiff = std::max(maxDiff, std::abs(fullL[i] - fullR[i]));
    }
    check(maxDiff > 0.3f, "Decoded L (1 kHz) and R (500 Hz) channels must remain distinct");
    const int crossL = countRisingZeroCrossings(fullL, 1000, total - 1000);
    const int crossR = countRisingZeroCrossings(fullR, 1000, total - 1000);
    check(crossL > 150 && crossR > 75 && std::abs(crossL - 2 * crossR) <= 4,
          "Decoded L/R frequencies must match 1 kHz vs 500 Hz");

    // Same-rate resample returns identical properties.
    const auto sameRate = lab::audio::resampleDecodedAudio(*res.audio, targetRate);
    check(sameRate != nullptr && sameRate->targetSampleRate == targetRate &&
              sameRate->nativeSampleRate == nativeRate &&
              sameRate->totalFrames() == res.audio->totalFrames(),
          "Same-rate resample must preserve metadata and frame count");

    // Upsample 48 kHz -> 96 kHz.
    const auto upsampled = lab::audio::resampleDecodedAudio(*res.audio, 96000);
    check(upsampled != nullptr && upsampled->targetSampleRate == 96000 &&
              upsampled->nativeSampleRate == nativeRate && upsampled->channels() == 2,
          "Upsampled audio must update targetSampleRate and preserve nativeSampleRate/channels");
    check(std::abs(upsampled->totalFrames() - 2 * res.audio->totalFrames()) <= 16,
          "96 kHz resample frame count must match 2 * 48 kHz frame count +/- 16");

    const size_t upTotal = static_cast<size_t>(upsampled->totalFrames());
    std::vector<float> upL(upTotal, 0.0f);
    std::vector<float> upR(upTotal, 0.0f);
    {
        ScopedNoAlloc noAllocUp;
        check(upsampled->read(0, 0, upL.data(), upTotal) == upTotal, "Upsampled read L");
        check(upsampled->read(1, 0, upR.data(), upTotal) == upTotal, "Upsampled read R");
        check(noAllocUp.allocations() == 0, "Zero allocations allowed in upsampled read()");
    }
    check(peakAbs(upL) > 0.35f && peakAbs(upR) > 0.35f, "Upsampled L and R must be non-zero");
    const int upCrossL = countRisingZeroCrossings(upL, 2000, upTotal - 2000);
    const int upCrossR = countRisingZeroCrossings(upR, 2000, upTotal - 2000);
    check(upCrossL > 150 && upCrossR > 75 && std::abs(upCrossL - 2 * upCrossR) <= 4,
          "Upsampled L/R channels must preserve distinct 1 kHz and 500 Hz signals");

    // Downsample 96 kHz -> 48 kHz and verify anti-aliased frame count & distinct L/R signals.
    const auto downsampled = lab::audio::resampleDecodedAudio(*upsampled, 48000);
    check(downsampled != nullptr && downsampled->targetSampleRate == 48000 &&
              downsampled->nativeSampleRate == nativeRate && downsampled->channels() == 2,
          "Downsampled audio must update targetSampleRate and preserve nativeSampleRate/channels");
    check(std::abs(downsampled->totalFrames() - res.audio->totalFrames()) <= 16,
          "Downsampled 96->48 kHz frame count must match original 48 kHz frame count +/- 16");
    std::vector<float> downL(static_cast<size_t>(downsampled->totalFrames()), 0.0f);
    std::vector<float> downR(static_cast<size_t>(downsampled->totalFrames()), 0.0f);
    check(downsampled->read(0, 0, downL.data(), downL.size()) == downL.size() &&
              downsampled->read(1, 0, downR.data(), downR.size()) == downR.size(),
          "Downsampled reads must return full frame counts");
    check(peakAbs(downL) > 0.30f && peakAbs(downR) > 0.30f,
          "Downsampled L and R must remain non-zero");
    const int downCrossL = countRisingZeroCrossings(downL, 1000, downL.size() - 1000);
    const int downCrossR = countRisingZeroCrossings(downR, 1000, downR.size() - 1000);
    check(downCrossL > 150 && downCrossR > 75 && std::abs(downCrossL - 2 * downCrossR) <= 4,
          "Downsampled L/R must preserve 1 kHz vs 500 Hz signals");

    // Non-finite sample sanitization (32-bit float WAV with NaN, +Inf, -Inf).
    const auto nanWav = makeMonoWavFloat32WithNonFinite(48000, 128);
    const auto nanRes = lab::audio::decodeAudioMemory(nanWav.data(), nanWav.size(), "nan_test", 48000);
    check(nanRes.audio != nullptr && nanRes.audio->totalFrames() == 128,
          "Float32 WAV with non-finite samples must decode");
    for (float s : nanRes.audio->pcm[0]) {
        check(std::isfinite(s), "DecodedAudio must sanitize NaN and Inf samples to finite values");
    }
    check(nanRes.audio->pcm[0][10] == 0.0f && nanRes.audio->pcm[0][20] == 0.0f &&
              nanRes.audio->pcm[0][30] == 0.0f && std::abs(nanRes.audio->pcm[0][0] - 0.25f) < 1e-6f,
          "Non-finite samples must become 0.0f while normal samples stay intact");

    // FLAC memory decode verification.
    std::vector<int16_t> flacSamples(128, 0);
    for (size_t i = 0; i < flacSamples.size(); ++i) {
        flacSamples[i] = static_cast<int16_t>(
            std::llround(16384.0 * std::sin(6.28318530717958647692 * 1000.0 * i / 48000.0)));
    }
    const auto flacBytes = makeMonoFlac16(48000, flacSamples);
    const auto flacRes = lab::audio::decodeAudioMemory(flacBytes.data(), flacBytes.size(), "flac_test", 48000);
    check(flacRes.audio != nullptr && flacRes.track.channels == 1 &&
              flacRes.audio->nativeSampleRate == 48000 && flacRes.audio->totalFrames() == 128,
          "FLAC memory decode must succeed with exact metadata and frame count");
    check(peakAbs(flacRes.audio->pcm[0]) > 0.45f, "FLAC decoded samples must be non-zero");

    // File decode path with Unicode filename.
    struct TempFileGuard {
        std::filesystem::path path;
        ~TempFileGuard() {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    };
    const std::u8string u8Name = u8"consolelab_t\u00ebst_\u03b1\u03b2\u03b3.wav";
    TempFileGuard fileGuard{std::filesystem::temp_directory_path() / std::filesystem::path(u8Name)};
    {
        std::ofstream out(fileGuard.path, std::ios::binary);
        check(out.good(), "Failed to create temporary test WAV file");
        out.write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size()));
        check(out.good(), "Failed to write temporary test WAV file");
    }
    const auto fileRes = lab::audio::decodeAudioFile(fileGuard.path, targetRate);
    check(fileRes.audio != nullptr && fileRes.audio->sourcePath == fileGuard.path,
          "decodeAudioFile must preserve sourcePath");
    check(fileRes.audio->nativeSampleRate == nativeRate && fileRes.audio->targetSampleRate == targetRate &&
              fileRes.audio->totalFrames() == res.audio->totalFrames() && fileRes.track.channels == 2,
          "decodeAudioFile must match decodeAudioMemory output");
}

void testDecodeErrorAndBudget() {
    auto expectRuntimeError = [&](auto&& fn, const char* msg) {
        bool threw = false;
        try {
            fn();
        } catch (const std::runtime_error&) {
            threw = true;
        }
        check(threw, msg);
    };

    const auto wav = makeStereoWav16(44100, 4410, 1000.0, 0.4f, 500.0, 0.4f);

    // 1. Truncated WAV header & header-only zero-frame WAV.
    expectRuntimeError(
        [&] { lab::audio::decodeAudioMemory(wav.data(), 24, "trunc_hdr", 48000); },
        "Truncated WAV header must throw std::runtime_error");
    expectRuntimeError(
        [&] {
            auto zeroDataWav = makeStereoWav16(44100, 0, 1000.0, 0.4f, 500.0, 0.4f);
            lab::audio::decodeAudioMemory(zeroDataWav.data(), zeroDataWav.size(), "zero_frames", 48000);
        },
        "Zero-frame WAV must throw std::runtime_error");

    // 2. Random garbage bytes.
    std::vector<uint8_t> garbage(512);
    uint32_t seed = 0x12345678u;
    for (auto& b : garbage) {
        seed = seed * 1664525u + 1013904223u;
        b = static_cast<uint8_t>((seed >> 24) & 0xffu);
    }
    expectRuntimeError(
        [&] { lab::audio::decodeAudioMemory(garbage.data(), garbage.size(), "garbage", 48000); },
        "Random garbage bytes must throw std::runtime_error");

    // 3. Zero-length / null buffer.
    expectRuntimeError(
        [&] { lab::audio::decodeAudioMemory(nullptr, 0, "null_buf", 48000); },
        "Zero-length null buffer must throw std::runtime_error");
    expectRuntimeError(
        [&] { lab::audio::decodeAudioMemory(wav.data(), 0, "zero_len", 48000); },
        "Zero-length buffer must throw std::runtime_error");

    // 4. Tiny memory budget & existing-usage budget exhaustion.
    expectRuntimeError(
        [&] { lab::audio::decodeAudioMemory(wav.data(), wav.size(), "tiny_budget", 48000, 0, 64); },
        "Valid WAV exceeding maxBudgetBytes=64 must throw std::runtime_error");
    expectRuntimeError(
        [&] {
            lab::audio::decodeAudioMemory(wav.data(), wav.size(), "used_budget", 48000, 1000, 2000);
        },
        "Valid WAV exceeding remaining budget must throw std::runtime_error");

    // 5. Invalid sample rate & missing file.
    expectRuntimeError(
        [&] { lab::audio::decodeAudioMemory(wav.data(), wav.size(), "bad_rate_low", 4000); },
        "Sample rate < 8000 must throw std::runtime_error");
    expectRuntimeError(
        [&] { lab::audio::decodeAudioMemory(wav.data(), wav.size(), "bad_rate_high", 800000); },
        "Sample rate > 768000 must throw std::runtime_error");
    expectRuntimeError(
        [&] {
            lab::audio::decodeAudioFile(std::filesystem::temp_directory_path() / "nonexistent_consolelab.wav",
                                        48000);
        },
        "Missing file must throw std::runtime_error");

    // 6. Resample budget exceeded.
    const auto valid = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "ok", 48000);
    expectRuntimeError(
        [&] { lab::audio::resampleDecodedAudio(*valid.audio, 96000, 64); },
        "Resampling exceeding maxBudgetBytes must throw std::runtime_error");
}

void testDecodedAudioInConsoleEngine(const lab::Kit& kit) {
    constexpr unsigned nativeRate = 44100;
    constexpr unsigned targetRate = 48000;
    constexpr size_t block = 256;
    const auto wav = makeStereoWav16(nativeRate, 11025, 1000.0, 0.5f, 500.0, 0.25f);
    const auto res = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "engine_stem", targetRate);

    const auto board = lab::compose(kit.spec, kit.theme);
    auto v = quietDeskDefaults(board);
    v["ch1.mic"] = 0.0f;
    v["ch1.gain"] = lab::lineGainUnityPos;
    v["ch1.pan"] = 0.0f;
    v["ch1.main"] = 1.0f;
    v["ch2.mic"] = 0.0f;
    v["ch2.gain"] = lab::lineGainUnityPos;
    v["ch2.pan"] = 1.0f;
    v["ch2.main"] = 1.0f;

    auto graph = lab::dsp::compileGraph(kit.spec, board, v, targetRate, block);
    lab::dsp::ConsoleEngine engine;
    engine.prepare(graph, targetRate, block);
    engine.setLimiterEnabled(false);

    auto session = std::make_shared<lab::dsp::AudioSessionSnapshot>();
    session->sampleRate = targetRate;
    session->durationFrames = res.audio->totalFrames();
    session->tracks.push_back(lab::dsp::AudioTrackRef{
        1, 1.0f, true, 2, {lab::dsp::AudioClipRef{0, res.audio->totalFrames(), res.audio}}});

    auto patch = std::make_shared<lab::dsp::PatchSnapshot>();
    patch->strips.resize(board.strips.size());
    patch->strips[0].line = {0, 0, 1.0f, false, false, true};
    patch->strips[1].line = {0, 1, 1.0f, false, false, true};

    engine.setSessionSnapshot(session);
    engine.setPatchSnapshot(patch);
    engine.setTransport(true, 0, true, false, 0, 0);

    std::vector<float> outL(block, 0.0f), outR(block, 0.0f);
    pumpBlocks(engine, outL, outR, 4);
    {
        ScopedNoAlloc noAlloc;
        engine.process(outL.data(), outR.data(), block);
        check(noAlloc.allocations() == 0,
              "ConsoleEngine::process with DecodedAudio TrackReader must allocate zero bytes");
    }
    check(peakAbs(outL) > 0.4f && peakAbs(outR) > 0.2f && peakAbs(outL) > peakAbs(outR) * 1.5f,
          "ConsoleEngine must play back decoded stereo TrackReader L/R channels accurately");
}

class NullAudioBackend final : public lab::audio::AudioBackend {
  public:
    struct CapturedAudio {
        std::vector<float> left;
        std::vector<float> right;
    };

    explicit NullAudioBackend(std::string driver = "WASAPI", bool controlPanel = false)
        : driverName_(std::move(driver)), supportsControlPanel_(controlPanel) {
        status_.driverName = driverName_;
        status_.supportsControlPanel = supportsControlPanel_;
        status_.outputPairs = {{0, "Out 1 + 2"}, {1, "Out 3 + 4"}, {2, "Out 5 + 6"}};
        status_.inputChannels = {{0, "In 1"}, {1, "In 2"}, {2, "In 3"}};
        status_.supportedSampleRates = {44100u, 48000u, 88200u, 96000u};
        status_.supportedBufferSizes = {64u, 128u, 256u, 512u, 1024u};
    }

    void setDeviceConfig(unsigned sampleRate, unsigned bufferSize = 256) {
        configuredSampleRate_ = sampleRate;
        configuredBufferSize_ = bufferSize;
    }

    void setFailDeviceId(std::string id) { failDeviceId_ = std::move(id); }
    void setFailAll(bool failAll) { failAll_ = failAll; }
    void disconnect() { disconnected_ = true; }
    bool outputLost() const noexcept override { return disconnected_; }
    void triggerResetRequest() { resetPending_.store(true, std::memory_order_release); }
    int controlPanelOpenedCount() const { return controlPanelOpened_; }

    std::string driverName() const override { return driverName_; }

    std::vector<lab::audio::AudioDeviceInfo> enumerateOutputDevices() const override {
        return {
            {"", "System Default", true},
            {"usb-interface", "USB Studio Interface", false},
        };
    }

    bool start(const std::string& deviceId, unsigned sampleRate, unsigned bufferSize,
               int outputPairIndex, lab::audio::AudioCallback callback) override {
        stop();
        status_.error.clear();
        status_.driverName = driverName_;
        status_.supportsControlPanel = supportsControlPanel_;
        if (failAll_ || (!deviceId.empty() && deviceId == failDeviceId_)) {
            status_.running = false;
            status_.deviceId = deviceId;
            status_.deviceName.clear();
            status_.error = "Mock backend rejected device: " +
                            (deviceId.empty() ? std::string("<default>") : deviceId);
            return false;
        }
        callback_ = std::move(callback);
        status_.running = true;
        status_.deviceId = deviceId;
        status_.deviceName = deviceId.empty() ? "System Default" : deviceId;
        status_.sampleRate = sampleRate > 0 ? sampleRate : configuredSampleRate_;
        status_.bufferSize = bufferSize > 0 ? bufferSize : configuredBufferSize_;
        status_.outputPairIndex = std::max(0, outputPairIndex);
        return true;
    }

    void stop() override {
        status_.running = false;
        disconnected_ = false;
        resetPending_.store(false);
        callback_ = {};
    }

    lab::audio::AudioStatus status() const override { return status_; }

    void resetXruns() override { status_.xrunCount = 0; }
    bool consumeResetRequest() override { return resetPending_.exchange(false, std::memory_order_acq_rel); }
    bool supportsControlPanel() const override { return supportsControlPanel_; }
    bool openControlPanel(void* /*parentHwnd*/ = nullptr) override {
        if (!supportsControlPanel_) {
            return false;
        }
        ++controlPanelOpened_;
        return true;
    }

    CapturedAudio pumpBlocks(size_t blocks) {
        check(status_.running && callback_, "NullAudioBackend must be running before pumpBlocks");
        const size_t block = status_.bufferSize;
        CapturedAudio out;
        out.left.resize(blocks * block, 0.0f);
        out.right.resize(blocks * block, 0.0f);

        {
            ScopedNoAlloc noAlloc;
            for (size_t b = 0; b < blocks; ++b) {
                callback_(out.left.data() + b * block, out.right.data() + b * block, block);
            }
            check(noAlloc.allocations() == 0,
                  "AudioBackend callback must perform zero heap allocations");
        }
        return out;
    }

  private:
    std::string driverName_ = "WASAPI";
    bool supportsControlPanel_ = false;
    int controlPanelOpened_ = 0;
    unsigned configuredSampleRate_ = 48000;
    unsigned configuredBufferSize_ = 256;
    std::string failDeviceId_;
    bool failAll_ = false;
    bool disconnected_ = false;
    std::atomic<bool> resetPending_{false};
    lab::audio::AudioCallback callback_;
    lab::audio::AudioStatus status_;
};

void testAudioEngineLifecycleAndPlayback(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    auto v = quietDeskDefaults(board);
    v["ch1.mic"] = 0.0f;
    v["ch1.gain"] = lab::lineGainUnityPos;
    v["ch1.pan"] = 0.5f;
    v["ch1.main"] = 1.0f;
    v["ch1.level"] = lab::unity;
    v["main.level"] = lab::unity;

    auto backend = std::make_unique<NullAudioBackend>();
    backend->setDeviceConfig(48000, 256);
    auto* rawBackend = backend.get();

    lab::audio::AudioEngine engine(std::move(backend));
    check(engine.start(kit.spec, board, v, "", 256), "AudioEngine::start must succeed");
    check(engine.status().running && engine.status().sampleRate == 48000 &&
              engine.status().bufferSize == 256,
          "AudioEngine status must reflect 48000 Hz / 256 frames");

    const auto wav = makeStereoWav16(44100, 44100, 1000.0, 0.5f, 1000.0, 0.5f);
    auto decoded = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "stem1", 48000);
    lab::Session session;
    session.append({decoded.track});
    const lab::TrackId trackId = session.tracks.at(0).id;

    lab::SourceRegistry reg;
    reg.sync(session, 0);
    lab::PatchBay bay;
    check(bay.connect({{trackId, 0}, "ch1.line"}, reg, board), "Patch Track 1 -> ch1.line");

    engine.syncSessionAndPatch(session, reg, bay, board);
    engine.sendTransport(true, 0.0, true, false, 0.0, 10.0);

    const auto captured = rawBackend->pumpBlocks(10);
    check(peakAbs(captured.left) > 0.1f && peakAbs(captured.right) > 0.1f,
          "AudioEngine playback must produce non-zero stereo output");

    const auto tel = engine.pollTelemetry();
    check(tel.playheadFrame == 2560, "10 blocks of 256 frames must advance playhead to 2560");

    const auto srcLevels = engine.toSourceLevels();
    check(srcLevels.at({trackId, 0}) > 0.1f, "toSourceLevels must report active track peak > 0.1");

    lab::TapTempo tempo;
    tempo.restart(0.0);
    const auto snap = engine.toUiSnapshot(kit.spec, board, tempo, 0.02);
    check(snap.lamps.at("fx.beat") == 0.f, "Reverb keeps the TAP lamp dark");
    engine.setControl("fx.select", .6f);
    check(engine.toUiSnapshot(kit.spec, board, tempo, .02).lamps.at("fx.beat") == 1.f &&
              engine.toUiSnapshot(kit.spec, board, tempo, .2).lamps.at("fx.beat") == 0.f &&
              engine.toUiSnapshot(kit.spec, board, tempo, .375).lamps.at("fx.beat") == 1.f,
          "Tap blinks immediately on a compatible echo without manual input");
    check(snap.lamps.at("ch1.sig") > 0.1f && snap.lamps.at("ch1.gr") == 0.0f,
          "toUiSnapshot must populate strip .sig and .gr");
    check(snap.lamps.at("main.l") > 0.1f && snap.lamps.at("L") > 0.1f &&
              snap.lamps.at("R") > 0.1f,
          "toUiSnapshot must populate main.l, L, and R");
    check(snap.lamps.contains("aux1.sig") && snap.lamps.contains("aux1.l") &&
              snap.lamps.contains("aux1.r") && snap.lamps.contains("subA.sig") &&
              snap.lamps.contains("subA.l") && snap.lamps.contains("subA.r") &&
              snap.lamps.contains("fx.sig") && snap.lamps.contains("return.sig") &&
              snap.lamps.contains("room") && snap.lamps.contains("room.l") &&
              snap.lamps.contains("room.r") && snap.lamps.contains("phones") &&
              snap.lamps.contains("phones.l") && snap.lamps.contains("phones.r"),
          "toUiSnapshot must include all meter keys read by Paint::draw()");

    // Loss takes precedence over a queued reset. Replugging, changing the buffer
    // or selecting a missing device must never route the stem to the speakers.
    engine.setTestTone(true);
    rawBackend->triggerResetRequest();
    rawBackend->disconnect();
    const auto pausedAt = engine.pollOutputLoss();
    check(pausedAt && std::abs(*pausedAt - 2560.0 / 48000.0) < 1e-8,
          "Loss captures the last rendered position");
    check(!engine.status().running && !engine.testToneEnabled() && !engine.pollOutputLoss(),
          "Loss stops the device and tone exactly once");
    lab::audio::AudioSettingsConfig cfg;
    cfg.bufferSize = 512;
    check(!engine.reconfigureAudio(cfg) && !engine.status().running,
          "Buffer changes cannot reopen a lost output");
    rawBackend->setFailDeviceId("missing");
    check(!engine.reconfigureDevice("missing", 256) && !engine.status().running,
          "Failed recovery cannot open the default device");
    check(engine.reconfigureDevice("usb-interface", 256), "Manual recovery opens chosen device");
    const auto held = rawBackend->pumpBlocks(4);
    const auto recovered = engine.pollTelemetry();
    check(!recovered.playing && recovered.playheadFrame == 2560 &&
              peakAbs(held.left) == 0 && peakAbs(held.right) == 0,
          "Recovery is paused, with no previous audio or test tone");
    engine.sendTransport(true, *pausedAt, false, false, 0.0, 10.0);
    check(peakAbs(rawBackend->pumpBlocks(4).left) > 0.1f, "Play resumes the recovered session");
    rawBackend->disconnect();
    check(engine.pollOutputLoss().has_value() && engine.reconfigureDevice("", 256) &&
              engine.status().deviceId.empty() && peakAbs(rawBackend->pumpBlocks(1).left) == 0,
          "The user may choose System Default explicitly after a second loss");
}

void testAudioEngineSampleRateSwitch(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    auto v = quietDeskDefaults(board);
    v["ch1.mic"] = 0.0f;
    v["ch1.gain"] = lab::lineGainUnityPos;
    v["ch1.pan"] = 0.5f;
    v["ch1.main"] = 1.0f;
    v["ch1.level"] = lab::unity;
    v["main.level"] = lab::unity;

    auto backend = std::make_unique<NullAudioBackend>();
    backend->setDeviceConfig(48000, 256);
    auto* rawBackend = backend.get();

    lab::audio::AudioEngine engine(std::move(backend));
    check(engine.start(kit.spec, board, v, "", 256), "Start at 48 kHz");

    const auto wav = makeStereoWav16(44100, 44100, 1000.0, 0.5f, 500.0, 0.5f);
    auto decoded = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "rate_switch", 48000);
    lab::Session session;
    session.append({decoded.track});
    const lab::TrackId trackId = session.tracks.at(0).id;

    lab::SourceRegistry reg;
    reg.sync(session, 0);
    lab::PatchBay bay;
    check(bay.connect({{trackId, 0}, "ch1.line"}, reg, board), "Patch Track 1 -> ch1.line");

    engine.syncSessionAndPatch(session, reg, bay, board);
    engine.sendTransport(true, 0.0, true, false, 0.0, 10.0);
    const auto initialOut = rawBackend->pumpBlocks(4);
    check(peakAbs(initialOut.left) > 0.1f, "Must play cleanly at 48 kHz before switch");

    // Pan hard left right before switching sample rates to verify latest control values persist.
    engine.setControl("ch1.pan", 0.0f);

    rawBackend->setDeviceConfig(96000, 256);
    check(engine.reconfigureDevice("", 256), "reconfigureDevice to 96 kHz must succeed");
    check(engine.status().sampleRate == 96000, "Status must report 96000 Hz");

    for (int i = 0; i < 400; ++i) {
        (void)engine.pollTelemetry();
        if (!engine.isResampling()) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(!engine.isResampling(), "Background re-resample must complete within timeout");

    const auto switchedOut = rawBackend->pumpBlocks(10);
    const auto tel = engine.pollTelemetry();
    check(peakAbs(switchedOut.left) > 0.1f && peakAbs(switchedOut.right) < 1e-4f,
          "96 kHz switch must produce clean non-zero audio and preserve latest pan=0 control");
    check(tel.playheadFrame >= 2560 + 2048 - 8,
          "Playhead must resume at scaled 96 kHz frame position and advance cleanly");
}

void testAudioEngineDeviceOpenFailure(const lab::Kit& kit) {
    using Liveness = lab::audio::detail::OutputLiveness;
    Liveness output;
    output.arm(256, 48000);
    const auto first = Liveness::Clock::now();
    check(output.callbackArrived(first), "An uninterrupted stream can render");
    check(!output.callbackArrived(first + std::chrono::seconds(2)) && output.lost(),
          "A stalled stream cannot make sound on a late callback");
    check(!output.callbackArrived(first + std::chrono::milliseconds(2010)),
          "Callbacks alone cannot clear output loss");
    output.disarm();
    output.markLost();
    check(!output.lost() && !output.active(), "Intentional teardown is not a disconnect");
    output.arm(256, 48000);
    output.markLost();
    check(output.lost() && !output.callbackArrived(Liveness::Clock::now()),
          "Reroute notifications silence the stream immediately");

    const auto board = lab::compose(kit.spec, kit.theme);
    const auto v = quietDeskDefaults(board);

    auto backend = std::make_unique<NullAudioBackend>();
    backend->setDeviceConfig(48000, 256);
    backend->setFailDeviceId("missing-usb-dac");
    auto* rawBackend = backend.get();

    lab::audio::AudioEngine engine(std::move(backend));
    check(engine.start(kit.spec, board, v, "", 256), "Start on System Default");
    check(engine.status().running && engine.status().error.empty(),
          "Default start must have no error");

    check(!engine.reconfigureDevice("missing-usb-dac", 256),
          "A missing named device requires another explicit choice");
    check(!engine.status().running && !engine.status().error.empty(),
          "A rejected device reports an error and stays offline");

    rawBackend->setFailAll(true);
    check(!engine.reconfigureDevice("", 256),
          "reconfigureDevice must return false when even System Default fails");
    const auto failStatus = engine.status();
    check(!failStatus.running && !failStatus.error.empty(),
          "Failed open must leave running=false with non-empty error");

    // Headless POSIX CTest uses NullAudioBackend and avoids host audio services.
    if (!skipNativeDeviceProbe()) {
        lab::audio::MiniaudioBackend realBackend;
        (void)realBackend.enumerateOutputDevices();
        check(!realBackend.start("nonexistent-consolelab-device-id", 256,
                                 [](float*, float*, size_t) {}),
              "MiniaudioBackend must reject unknown explicit deviceId");
        check(!realBackend.status().running && !realBackend.status().error.empty(),
              "MiniaudioBackend failed start must set non-empty error");
        realBackend.stop();
    }
}

void testAudioEngineTopologyShrinkAuditionFallback(const lab::Kit& kit) {
    lab::Spec spec4 = kit.spec;
    spec4.aux = 4;
    const auto board4 = lab::compose(spec4, kit.theme);
    const auto v4 = quietDeskDefaults(board4);

    auto backend = std::make_unique<NullAudioBackend>();
    backend->setDeviceConfig(48000, 256);

    lab::audio::AudioEngine engine(std::move(backend));
    check(engine.start(spec4, board4, v4, "", 256), "Start with 4 auxes");
    engine.setAudition({lab::AuditionBus::Aux4, lab::AuditionLegs::Stereo});
    check(engine.audition() == lab::AuditionTarget{lab::AuditionBus::Aux4, lab::AuditionLegs::Stereo},
          "Audition must select Aux4 on 4-aux console");

    lab::Spec spec2 = kit.spec;
    spec2.aux = 2;
    const auto board2 = lab::compose(spec2, kit.theme);
    engine.syncTopology(spec2, board2, quietDeskDefaults(board2));
    check(engine.audition() == lab::AuditionTarget{lab::AuditionBus::Main, lab::AuditionLegs::Stereo},
          "Shrinking to 2 auxes must reconcile Aux4 audition back to Main Stereo");
}

void testAudioEngineCalibrationAndControls(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    auto v = quietDeskDefaults(board);
    v["ch1.mic"] = 1.0f;
    v["ch1.phantom"] = 0.0f;
    v["ch1.gain"] = 40.0f / lab::micGainMaxDb; // +40 dB in MIC mode
    v["ch1.pan"] = 0.0f;
    v["ch1.main"] = 1.0f;
    v["ch1.level"] = lab::unity;
    v["main.level"] = lab::unity;

    auto backend = std::make_unique<NullAudioBackend>();
    backend->setDeviceConfig(96000, 256);
    auto* rawBackend = backend.get();

    lab::audio::AudioEngine engine(std::move(backend));
    check(engine.outputDevices().size() == 2, "outputDevices must enumerate backend devices");
    check(engine.start(kit.spec, board, v, "", 256), "Start at 96 kHz");
    check(engine.status().sampleRate == 96000, "Must report 96 kHz device rate");

    // Decode a 44.1 kHz WAV at 48 kHz, then sync into 96 kHz engine (triggers on-the-fly resample).
    const auto wav = makeStereoWav16(44100, 44100, 1000.0, 0.12589254f, 1000.0, 0.12589254f);
    auto decoded = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "condenser_stem", 48000);
    lab::Session session;
    session.append({decoded.track});
    const lab::TrackId trackId = session.tracks.at(0).id;

    lab::SourceRegistry reg;
    reg.sync(session, 0);
    // Apply -36 dBu phantom condenser properties.
    reg.sources.at({trackId, 0}).properties = lab::presets[1];

    lab::PatchBay bay;
    check(bay.connect({{trackId, 0}, "ch1.xlr"}, reg, board), "Patch condenser -> ch1.xlr");

    engine.syncSessionAndPatch(session, reg, bay, board);
    engine.sendTransport(true, 0.0, true, false, 0.0, 10.0);

    // With +48V off, phantom condenser must be silent.
    auto outOff = rawBackend->pumpBlocks(4);
    check(peakAbs(outOff.left) == 0.0f && peakAbs(outOff.right) == 0.0f,
          "Phantom-powered source must remain silent when ch1.phantom == 0");

    // Enable +48V and verify -36 dBu + 40 dB gain reaches -18 dBFS (~0.126).
    engine.setControl("ch1.phantom", 1.0f);
    auto outOn = rawBackend->pumpBlocks(6);
    check(std::abs(peakAbs(outOn.left) - 0.12589f) < 0.01f && peakAbs(outOn.right) < 1e-5f,
          "Enabled +48V must pass calibrated -36 dBu condenser level to ch1 L");

    // Verify syncTopology + setControl followed immediately by sample-rate switch does not wedge params.
    auto vSync = v;
    vSync["ch1.phantom"] = 1.0f;
    engine.syncTopology(kit.spec, board, vSync);
    engine.setControl("ch1.pan", 1.0f); // Pan hard right before pumping a block, then switch rate.

    rawBackend->setDeviceConfig(48000, 256);
    check(engine.reconfigureDevice("", 256), "Switch 96 kHz -> 48 kHz must succeed");
    // Original 48 kHz clip was already in resampleCache_, so no async resample should be pending.
    check(!engine.isResampling(),
          "Switching back to original 48 kHz sample rate must reuse cached audio immediately");

    auto out48 = rawBackend->pumpBlocks(6);
    check(peakAbs(out48.right) > 0.08f && peakAbs(out48.left) < 1e-4f,
          "Latest setControl(ch1.pan=1) before rate switch must apply cleanly after switch");

    // Verify Track::on, trimmed Clip::sourceOffset, outputGainDb, limiterEnabled, clearClip, and resetXruns.
    session.tracks[0].on = false;
    engine.syncSessionAndPatch(session, reg, bay, board);
    auto outMuted = rawBackend->pumpBlocks(4);
    float tailPeakR = 0.0f;
    for (size_t i = outMuted.right.size() - 256; i < outMuted.right.size(); ++i) {
        tailPeakR = std::max(tailPeakR, std::abs(outMuted.right[i]));
    }
    check(tailPeakR < 1e-6f && engine.pollTelemetry().mainR < 1e-6f,
          "Track OFF in Session must silence playback");

    session.tracks[0].on = true;
    // Trim left edge of clip by 0.25s and verify AudioEngine still plays cleanly at trimmed offset.
    check(session.trimClipLeft(0, 0, 0.25), "Trim left edge of decoded audio clip");
    engine.syncSessionAndPatch(session, reg, bay, board);
    engine.sendTransport(true, 0.25, true, false, 0.0, 10.0);
    auto outTrimmed = rawBackend->pumpBlocks(6);
    check(peakAbs(outTrimmed.right) > 0.05f, "Trimmed clip must play audio at trimmed start time");
    // Verify decoded audio waveform envelope populates true RMS alongside peak extrema.
    {
        const lab::Peak p = session.tracks[0].clips[0].traces[0].range(0.1, 0.4);
        const float maxAbs = std::max(-p.low, p.high);
        check(p.rms > 0.01f && p.rms <= maxAbs + 1e-4f,
              "Decoded audio envelope must populate true RMS <= peak");
    }
    // Verify hidden source is silenced in AudioEngine real-time playback.
    reg.sources.at({session.tracks[0].id, 0}).hidden = true;
    engine.syncSessionAndPatch(session, reg, bay, board);
    auto outHidden = rawBackend->pumpBlocks(4);
    float hiddenTailR = 0.0f;
    for (size_t i = outHidden.right.size() * 3 / 4; i < outHidden.right.size(); ++i) {
        hiddenTailR = std::max(hiddenTailR, std::abs(outHidden.right[i]));
    }
    check(hiddenTailR < 1e-6f && engine.pollTelemetry().mainR < 1e-6f,
          "Hidden source must be disabled/silent in AudioEngine");
    reg.sources.at({session.tracks[0].id, 0}).hidden = false;
    check(session.trimClipLeft(0, 0, 0.0), "Restore clip start");
    engine.syncSessionAndPatch(session, reg, bay, board);
    engine.sendTransport(true, 0.0, true, false, 0.0, 10.0);
    engine.setLimiterEnabled(false);
    check(!engine.limiterEnabled(), "limiterEnabled() must reflect false");
    engine.setControl("main.level", 1.0f); // +10 dB above unity to push > 0 dBFS
    engine.setOutputGainDb(18.0f);
    check(engine.outputGainDb() == 18.0f, "outputGainDb() must reflect +18 dB");
    (void)rawBackend->pumpBlocks(8); // drive > 1.0f so clip latches
    check(engine.pollTelemetry().outputClipped, "Clip must latch when limiter disabled and > 0 dBFS");
    engine.clearClip();
    check(!engine.pollTelemetry().outputClipped, "clearClip() must clear latched clip");
    engine.resetXruns();
    check(engine.status().xrunCount == 0, "resetXruns() must clear xrun count");
    engine.stop();
    check(!engine.status().running, "stop() must mark backend not running");
}

void testAudioEngineStereoLiveBreakNormalization(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    auto v = quietDeskDefaults(board);
    const std::string stereoId = "ch17/18";
    const bool hasStereoStrip = std::any_of(board.strips.begin(), board.strips.end(),
                                            [&](const auto& s) { return s.id == stereoId && s.stereo; });
    check(hasStereoStrip, "Expected ch17/18 stereo strip");
    v[stereoId + ".mic"] = 0.0f;
    v[stereoId + ".gain"] = lab::lineGainUnityPos;
    v[stereoId + ".pan"] = 0.5f;
    v[stereoId + ".main"] = 1.0f;
    v[stereoId + ".level"] = lab::unity;
    v["main.level"] = lab::unity;

    auto backend = std::make_unique<NullAudioBackend>();
    backend->setDeviceConfig(48000, 256);
    auto* rawBackend = backend.get();

    lab::audio::AudioEngine engine(std::move(backend));
    check(engine.start(kit.spec, board, v, "", 256), "Start AudioEngine for stereo norm test");

    const auto wav = makeStereoWav16(48000, 48000, 1000.0, 0.4f, 500.0, 0.4f);
    auto decoded = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "stereo_norm_src", 48000);
    lab::Session session;
    session.append({decoded.track});
    const lab::TrackId trackId = session.tracks.at(0).id;

    lab::SourceRegistry reg;
    reg.sync(session, 1); // Includes Live {0, 0}.
    lab::PatchBay bay;
    check(bay.connect({{trackId, 0}, stereoId + ".line"}, reg, board, true),
          "Patch decoded track L -> ch17/18.line");

    engine.syncSessionAndPatch(session, reg, bay, board);
    engine.sendTransport(true, 0.0, true, false, 0.0, 10.0);
    const auto normOut = rawBackend->pumpBlocks(6);
    check(peakAbs(normOut.left) > 0.2f && peakAbs(normOut.right) > 0.2f,
          "Unpatched ch17/18.right must normalize L to R");

    check(bay.connect({{0, 0}, stereoId + ".right"}, reg, board, true),
          "Patch silent Live source {0, 0} -> ch17/18.right");
    engine.syncSessionAndPatch(session, reg, bay, board);
    (void)rawBackend->pumpBlocks(2); // Drain 2 ms limiter lookahead latency from prior blocks.
    const auto brokenOut = rawBackend->pumpBlocks(4);
    const auto tel = engine.pollTelemetry();
    check(peakAbs(brokenOut.left) > 0.2f && peakAbs(brokenOut.right) == 0.0f && tel.mainR == 0.0f,
          "Silent Live source {0, 0} in ch17/18.right must break L-to-R normalization (L > 0, R == 0)");
}

void testAudioEngineNanOutputGainPreservesUnity(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    auto v = quietDeskDefaults(board);
    v["ch1.mic"] = 0.0f;
    v["ch1.gain"] = lab::lineGainUnityPos;
    v["ch1.pan"] = 0.5f;
    v["ch1.main"] = 1.0f;
    v["ch1.level"] = lab::unity;
    v["main.level"] = lab::unity;

    auto backend = std::make_unique<NullAudioBackend>();
    backend->setDeviceConfig(48000, 256);
    auto* rawBackend = backend.get();

    lab::audio::AudioEngine engine(std::move(backend));
    check(engine.start(kit.spec, board, v, "", 256), "Start AudioEngine for NaN output gain test");
    engine.setLimiterEnabled(false);

    const auto wav = makeStereoWav16(48000, 48000, 1000.0, 0.4f, 1000.0, 0.4f);
    auto decoded = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "unity_stem", 48000);
    lab::Session session;
    session.append({decoded.track});
    const lab::TrackId trackId = session.tracks.at(0).id;

    lab::SourceRegistry reg;
    reg.sync(session, 0);
    lab::PatchBay bay;
    check(bay.connect({{trackId, 0}, "ch1.line"}, reg, board, true), "Patch track -> ch1.line");

    engine.syncSessionAndPatch(session, reg, bay, board);
    engine.sendTransport(true, 0.0, true, false, 0.0, 10.0);
    const auto unityOut = rawBackend->pumpBlocks(8);
    float unityTailPeak = 0.0f;
    for (size_t i = unityOut.left.size() - 256; i < unityOut.left.size(); ++i) {
        unityTailPeak = std::max(unityTailPeak, std::abs(unityOut.left[i]));
    }
    check(unityTailPeak > 0.1f, "Unity baseline must produce non-zero audio");

    engine.setOutputGainDb(std::numeric_limits<float>::quiet_NaN());
    check(engine.outputGainDb() == 0.0f, "NAN outputGainDb must sanitize to 0.0f");
    const auto afterNanOut = rawBackend->pumpBlocks(12);
    float afterNanTailPeak = 0.0f;
    for (size_t i = afterNanOut.left.size() - 256; i < afterNanOut.left.size(); ++i) {
        afterNanTailPeak = std::max(afterNanTailPeak, std::abs(afterNanOut.left[i]));
    }
    check(afterNanTailPeak > 0.1f && std::abs(afterNanTailPeak - unityTailPeak) < 1e-3f,
          "NAN outputGainDb must keep audio output at unity rather than muting");
}

void testAudioEngineResampleFailureSafety(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    const auto v = quietDeskDefaults(board);

    auto backend = std::make_unique<NullAudioBackend>();
    backend->setDeviceConfig(96000, 256);
    auto* rawBackend = backend.get();

    lab::audio::AudioEngine engine(std::move(backend));
    check(engine.start(kit.spec, board, v, "", 256), "Start at 96 kHz");

    auto badAudio = std::make_shared<lab::audio::DecodedAudio>();
    badAudio->nativeSampleRate = 48000;
    badAudio->targetSampleRate = 48000;
    badAudio->channelCount = 1;
    badAudio->frameCount = 64;
    badAudio->pcm.resize(1); // Corrupt length causes resampleDecodedAudio to throw.

    lab::Clip badClip;
    badClip.start = 0.0;
    badClip.length = 64.0 / 48000.0;
    badClip.audio = badAudio;
    lab::Track badTrack;
    badTrack.name = "bad_clip";
    badTrack.channels = 1;
    badTrack.clips.push_back(std::move(badClip));

    lab::Session session;
    session.append({std::move(badTrack)});
    lab::SourceRegistry reg;
    reg.sync(session, 0);
    lab::PatchBay bay;
    check(bay.connect({{session.tracks.at(0).id, 0}, "ch1.line"}, reg, board, true),
          "Patch corrupt track -> ch1.line");

    engine.syncSessionAndPatch(session, reg, bay, board);
    check(engine.status().error.find("Audio resample failed") != std::string::npos,
          "Failed synchronous resample must record warning in status().error without throwing");
    engine.sendTransport(true, 0.0, true, false, 0.0, 1.0);
    const auto silentOut = rawBackend->pumpBlocks(4);
    check(peakAbs(silentOut.left) == 0.0f && peakAbs(silentOut.right) == 0.0f,
          "Failed resample clip must remain silent");

    rawBackend->setDeviceConfig(48000, 256);
    check(engine.reconfigureDevice("", 256), "Switch to 48 kHz");
    check(engine.status().error.empty(), "Reconfigure clears prior warning");

    rawBackend->setDeviceConfig(96000, 256);
    check(engine.reconfigureDevice("", 256), "Switch to 96 kHz triggers async resample");
    for (int i = 0; i < 400; ++i) {
        (void)engine.pollTelemetry();
        if (!engine.isResampling()) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(!engine.isResampling(), "Async resample job must finish");
    check(engine.status().error.find("Audio resample failed") != std::string::npos,
          "A failed async conversion must report the reason without retrying on every tick");
}

void testConversionBudget(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    const auto wav = makeStereoWav16(48000, 4800, 440., 0.25f, 440., 0.25f);
    const auto a = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "one", 48000);
    const auto b = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "two", 48000);
    // Room for one conversion to 96 kHz, including filter padding, but never two.
    for (const bool synchronous : {false, true}) {
        auto backend = std::make_unique<NullAudioBackend>();
        backend->setDeviceConfig(96000, 256);
        lab::audio::AudioEngine engine(std::move(backend), 85000);
        check(engine.start(kit.spec, board, quietDeskDefaults(board)), "Conversion budget device");
        lab::Session session;
        lab::SourceRegistry registry;
        lab::PatchBay bay;
        auto sync = [&] {
            registry.sync(session, 0);
            engine.syncSessionAndPatch(session, registry, bay, board, synchronous);
        };
        auto finish = [&] {
            for (int i = 0; engine.isResampling() && i < 500; ++i) {
                (void)engine.pollTelemetry();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            check(!engine.isResampling(), "Background conversion must settle");
        };
        session.append({a.track, a.track});
        sync();
        if (synchronous)
            check(engine.status().error.empty(), "Duplicate clips share one conversion");
        // Edit while the background result has not yet been collected.
        session.append({b.track});
        sync();
        finish();
        check(engine.status().error.find("memory budget") != std::string::npos,
              "Distinct clips must share a single conversion budget");
        lab::audio::AudioSettingsConfig config;
        config.sampleRate = 48000;
        check(engine.reconfigureAudio(config) && engine.status().error.empty() &&
                  !engine.isResampling(), "Returning to native audio drops stale conversions");
    }
}

void testTestToneGenerator() {
    lab::dsp::TestToneGenerator tone;
    tone.prepare(48000.0);
    std::vector<float> l(512, 0.0f), r(512, 0.0f);
    {
        ScopedNoAlloc noAlloc;
        tone.addStereo(l.data(), r.data(), l.size());
        check(noAlloc.allocations() == 0, "Disabled TestToneGenerator must allocate zero bytes");
    }
    check(peakAbs(l) == 0.0f && peakAbs(r) == 0.0f, "Disabled TestToneGenerator must output silence");

    tone.setEnabled(true);
    check(tone.enabled(), "enabled() must reflect true");
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    {
        ScopedNoAlloc noAlloc;
        tone.addStereo(l.data(), r.data(), l.size());
        check(noAlloc.allocations() == 0, "Active TestToneGenerator must allocate zero bytes");
    }
    // Check smooth fade-in (first sample near 0) and steady-state calibrated -18 dBFS amplitude (~0.1259).
    check(std::abs(l[0]) < 0.01f, "TestToneGenerator must fade in smoothly without step click");
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    tone.addStereo(l.data(), r.data(), l.size());
    const float pkL = peakAbs(l);
    const float pkR = peakAbs(r);
    check(std::abs(pkL - lab::dsp::TestToneGenerator::amplitude) < 0.002f &&
              std::abs(pkR - lab::dsp::TestToneGenerator::amplitude) < 0.002f,
          "TestToneGenerator must hit calibrated -18 dBFS (0.1259) peak on L and R");

    tone.setEnabled(false);
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    tone.addStereo(l.data(), r.data(), l.size());
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    tone.addStereo(l.data(), r.data(), l.size());
    check(peakAbs(l) == 0.0f && peakAbs(r) == 0.0f, "TestToneGenerator must fade smoothly back to silence");
}

void testConsoleEngineTestTone(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    const auto v = quietDeskDefaults(board);
    auto graph = lab::dsp::compileGraph(kit.spec, board, v, 48000.0, 256);
    lab::dsp::ConsoleEngine engine;
    engine.prepare(graph, 48000.0, 256);
    engine.setLimiterEnabled(false);
    engine.setAudition({lab::AuditionBus::None, lab::AuditionLegs::Stereo});

    std::vector<float> outL(256, 0.0f), outR(256, 0.0f);
    engine.setTestTone(true);
    check(engine.testToneEnabled(), "ConsoleEngine::testToneEnabled must be true");
    {
        ScopedNoAlloc noAlloc;
        pumpBlocks(engine, outL, outR, 6);
        check(noAlloc.allocations() == 0, "ConsoleEngine::process with TestTone must allocate zero bytes");
    }
    const auto tel = engine.readTelemetry();
    check(std::abs(peakAbs(outL) - lab::dsp::TestToneGenerator::amplitude) < 0.005f &&
              std::abs(tel.outPeakL - lab::dsp::TestToneGenerator::amplitude) < 0.005f,
          "TestTone must emit calibrated -18 dBFS tone to hardware output and move output meter even when unpatched");

    engine.setTestTone(false);
    pumpBlocks(engine, outL, outR, 6);
    check(peakAbs(outL) == 0.0f && peakAbs(outR) == 0.0f, "Disabling TestTone must return to silence");
}

void testAsioSampleFormatPacking() {
    const std::array<float, 6> src{0.0f, 1.0f, -1.0f, 0.5f, 2.5f, std::numeric_limits<float>::quiet_NaN()};

    std::array<int32_t, 6> i32{};
    std::array<unsigned char, 18> i24{};
    std::array<int16_t, 6> i16{};
    std::array<float, 6> f32{};
    {
        ScopedNoAlloc noAlloc;
        lab::audio::asio_fmt::writeFloatToInt32LSB(src.data(), i32.data(), src.size());
        lab::audio::asio_fmt::writeFloatToInt24LSB(src.data(), i24.data(), src.size());
        lab::audio::asio_fmt::writeFloatToInt16LSB(src.data(), i16.data(), src.size());
        lab::audio::asio_fmt::writeFloatToFloat32LSB(src.data(), f32.data(), src.size());
        check(noAlloc.allocations() == 0, "ASIO sample format packing must allocate zero bytes");
    }

    check(i32[0] == 0 && i32[1] == 2147483647 && i32[2] == -2147483647 &&
              std::abs(i32[3] - 1073741824) <= 1 && i32[4] == 2147483647 && i32[5] == 0,
          "Int32LSB packing and NaN/clamping must be exact");

    auto unpack24 = [&](size_t idx) -> int32_t {
        const uint32_t b0 = i24[idx * 3 + 0];
        const uint32_t b1 = i24[idx * 3 + 1];
        const uint32_t b2 = i24[idx * 3 + 2];
        uint32_t u = b0 | (b1 << 8) | (b2 << 16);
        if (u & 0x800000u)
            u |= 0xff000000u;
        return static_cast<int32_t>(u);
    };
    check(unpack24(0) == 0 && unpack24(1) == 8388607 && unpack24(2) == -8388607 &&
              std::abs(unpack24(3) - 4194304) <= 1 && unpack24(4) == 8388607 && unpack24(5) == 0,
          "Int24LSB packing and NaN/clamping must be exact");

    check(i16[0] == 0 && i16[1] == 32767 && i16[2] == -32767 && std::abs(i16[3] - 16384) <= 1 &&
              i16[4] == 32767 && i16[5] == 0,
          "Int16LSB packing and NaN/clamping must be exact");

    check(f32[0] == 0.0f && f32[1] == 1.0f && f32[2] == -1.0f && f32[3] == 0.5f && f32[4] == 1.0f &&
              f32[5] == 0.0f,
          "Float32LSB packing and NaN/clamping must be exact");
}

void testMultiDriverBackendAndSettingsConfig(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    const auto v = quietDeskDefaults(board);

    auto wasapi = std::make_unique<NullAudioBackend>("WASAPI", false);
    wasapi->setDeviceConfig(48000, 256);
    auto asio = std::make_unique<NullAudioBackend>("ASIO", true);
    asio->setDeviceConfig(48000, 128);
    auto* rawAsio = asio.get();

    std::vector<std::unique_ptr<lab::audio::AudioBackend>> drivers;
    drivers.push_back(std::move(wasapi));
    drivers.push_back(std::move(asio));
    auto multi = std::make_unique<lab::audio::MultiDriverBackend>(std::move(drivers));

    lab::audio::AudioEngine engine(std::move(multi));
    const auto names = engine.availableDrivers();
    check(names.size() == 2 && names[0] == "WASAPI" && names[1] == "ASIO",
          "AudioEngine must expose all registered drivers");
    check(engine.start(kit.spec, board, v, "", 256), "Start on default WASAPI driver");
    check(engine.status().driverName == "WASAPI" && !engine.status().supportsControlPanel,
          "Initial status must reflect WASAPI without control panel");

    lab::audio::AudioSettingsConfig cfg;
    cfg.driver = "ASIO";
    cfg.deviceId = "usb-interface";
    cfg.sampleRate = 96000;
    cfg.bufferSize = 128;
    cfg.outputPairIndex = 2;
    check(engine.reconfigureAudio(cfg), "Switch driver to ASIO with 96 kHz, 128 buf, pair 2");
    const auto st = engine.status();
    check(st.running && st.driverName == "ASIO" && st.sampleRate == 96000 && st.bufferSize == 128 &&
              st.outputPairIndex == 2 && st.supportsControlPanel,
          "Status must reflect active ASIO driver, rate, buffer size, and output pair");
    check(engine.openControlPanel(), "ASIO driver control panel must open");
    check(rawAsio->controlPanelOpenedCount() == 1, "Control panel call must reach active ASIO backend");

    engine.setTestTone(true);
    const auto out = rawAsio->pumpBlocks(14);
    check(std::abs(peakAbs(out.left) - lab::dsp::TestToneGenerator::amplitude) < 0.005f,
          "AudioEngine::setTestTone must drive calibrated -18 dBFS tone through active driver");
    engine.setTestTone(false);
}

void testDefaultBackendAsioAndPlatform() {
    // Nested STA guards must be safe on the main thread (Windows OLE/COM + ASIO + IFileOpenDialog).
    {
        lab::platform::ComStaGuard outer;
        lab::platform::ComStaGuard inner;
    }

    // Pure ASIO stereo output pair formatter (deterministic even without hardware ASIO drivers).
    const auto dm3Pairs = lab::audio::buildStereoChannelPairs(
        {"DM3 1", "DM3 2", "DM3 3", "DM3 4", "DM3 5", "DM3 6"});
    check(dm3Pairs.size() == 3 && dm3Pairs[0].index == 0 && dm3Pairs[0].name == "DM3 1 + 2" &&
              dm3Pairs[1].index == 1 && dm3Pairs[1].name == "DM3 3 + 4" &&
              dm3Pairs[2].index == 2 && dm3Pairs[2].name == "DM3 5 + 6",
          "Numbered channels with shared prefix must format as '<Prefix> 1 + 2'");

    const auto namedPairs =
        lab::audio::buildStereoChannelPairs({"Main Out L", "Main Out R", "Phones"});
    check(namedPairs.size() == 2 && namedPairs[0].name == "Main Out L + Main Out R" &&
              namedPairs[1].name == "Phones",
          "Distinct channel names and odd trailing channel must format cleanly");

    const auto defBackend = lab::audio::createDefaultAudioBackend();
    check(defBackend != nullptr, "createDefaultAudioBackend() must never return null");

    lab::audio::AudioEngine defaultEngine;
    const auto drivers = defaultEngine.availableDrivers();
    check(!drivers.empty(), "Default AudioEngine must expose at least one audio driver");

#if defined(_WIN32) && defined(CONSOLE_HAS_ASIO)
    check(drivers.size() >= 2 && drivers[0] == "WASAPI" && drivers[1] == "ASIO",
          "Windows build with CONSOLE_ASIO must expose WASAPI and ASIO drivers");

    lab::audio::AsioBackend asio;
    check(asio.driverName() == "ASIO" && asio.supportsControlPanel(),
          "AsioBackend must report driverName 'ASIO' and supportsControlPanel == true");
    const auto devs = asio.enumerateOutputDevices();
    for (const auto& d : devs) {
        check(!d.id.empty() && !d.name.empty(), "Enumerated ASIO devices must have id and name");
    }
    const bool started = asio.start("nonexistent-asio-driver-id", 48000, 128, 0,
                                    [](float*, float*, size_t) {});
    check(!started, "Opening a nonexistent ASIO driver must fail cleanly");
    const auto st = asio.status();
    check(!st.running && st.driverName == "ASIO" && st.supportsControlPanel && !st.error.empty(),
          "Failed ASIO open must populate diagnostic error and keep running == false");
    asio.resetXruns();
    asio.stop();
#endif
}

void testAuditRegressions(const lab::Kit& kit) {
    const auto board = lab::compose(kit.spec, kit.theme);
    auto v = quietDeskDefaults(board);
    v["ch1.mic"] = 0.0f;
    v["ch1.gain"] = lab::lineGainUnityPos;
    v["ch1.main"] = 1.0f;
    v["ch1.level"] = lab::unity;
    v["main.level"] = lab::unity;

    // 1. CRIT-01: resampleCache_ must release DecodedAudio once removed from Session (no memory leak).
    // 2. HIGH-07: empty Session (durationFrames == 0) must stop playback cleanly.
    // 3. HIGH-01: backend reset requests must forward through AudioEngine::consumeBackendResetRequest().
    {
        auto backend = std::make_unique<NullAudioBackend>("ASIO", true);
        backend->setDeviceConfig(48000, 256);
        auto* raw = backend.get();
        lab::audio::AudioEngine engine(std::move(backend));
        check(engine.start(kit.spec, board, v, "", 256), "Start engine for regression checks");

        const auto wav = makeStereoWav16(44100, 4410, 440.0, 0.5f, 440.0, 0.5f);
        auto decoded = lab::audio::decodeAudioMemory(wav.data(), wav.size(), "leak_test", 44100);
        std::weak_ptr<const lab::audio::DecodedAudio> weakSrc = decoded.audio;
        check(!weakSrc.expired(), "DecodedAudio alive before sync");

        lab::Session session;
        session.append({std::move(decoded.track)});
        decoded.audio.reset();
        lab::SourceRegistry reg;
        reg.sync(session, 0);
        lab::PatchBay bay;
        check(bay.connect({{session.tracks.at(0).id, 0}, "ch1.line"}, reg, board, true),
              "Patch 44.1 kHz track to ch1.line");
        // Sync at 48 kHz populates resampleCache_ for this 44.1 kHz clip.
        engine.syncSessionAndPatch(session, reg, bay, board);
        raw->pumpBlocks(2);

        // Remove the track and re-sync; the cached 48 kHz resample and source audio must be freed.
        session.tracks.clear();
        ++session.revision;
        reg.sync(session, 0);
        bay.reconcile(reg, board);
        engine.syncSessionAndPatch(session, reg, bay, board);
        raw->pumpBlocks(2);
        // Pump one more empty publish so SnapshotSlot drops retired snapshot cleanly.
        engine.syncSessionAndPatch(session, reg, bay, board);
        check(weakSrc.expired(),
              "CRIT-01 regression: resampleCache_ must not retain strong refs to removed DecodedAudio");

        // Empty session must stop playback instead of remaining stuck in playing == true.
        engine.sendTransport(true, 0.0, true, false, 0.0, 0.0);
        raw->pumpBlocks(2);
        const auto tel = engine.pollTelemetry();
        check(!tel.playing, "HIGH-07 regression: playback on empty session must stop cleanly");

        // Backend reset request forwarding.
        check(!engine.consumeBackendResetRequest(), "No reset pending initially");
        raw->triggerResetRequest();
        check(engine.consumeBackendResetRequest(), "Pending reset must be reported once");
        check(!engine.consumeBackendResetRequest(), "Reset request must clear after consumption");
    }

    // 4. PERF-04: BrickwallLimiter transient accuracy & disabled flag honesty.
    {
        lab::dsp::BrickwallLimiter lim;
        lim.prepare(48000.0, 128);
        std::vector<float> l(128, 0.0f), r(128, 0.0f);
        l[10] = 4.0f;
        r[10] = -4.0f;
        const bool activeOn = lim.process(l.data(), r.data(), l.size());
        const float peak = std::max(peakAbs(l), peakAbs(r));
        check(peak <= lab::dsp::BrickwallLimiter::ceiling + 1e-4f,
              "BrickwallLimiter must clamp sudden transient cleanly within ceiling");
        check(activeOn, "BrickwallLimiter must report active limiting on hot transient");

        lim.setEnabled(false);
        std::fill(l.begin(), l.end(), 4.0f);
        std::fill(r.begin(), r.end(), 4.0f);
        const bool activeOff = lim.process(l.data(), r.data(), l.size());
        check(!activeOff,
              "Disabled BrickwallLimiter must report process() == false");
    }

    // 5. HIGH-02 / HIGH-03: reconfigureAudio() prepares an unprepared engine and applies outputGainDb/limiterEnabled.
    {
        auto backend = std::make_unique<NullAudioBackend>("WASAPI", false);
        backend->setDeviceConfig(48000, 256);
        backend->setFailAll(true);
        auto* raw = backend.get();
        lab::audio::AudioEngine engine(std::move(backend));
        check(!engine.start(kit.spec, board, v, "", 256),
              "Initial start fails when device is unavailable");

        raw->setFailAll(false);
        lab::audio::AudioSettingsConfig cfg;
        cfg.driver = "WASAPI";
        cfg.sampleRate = 48000;
        cfg.bufferSize = 256;
        cfg.outputGainDb = -12.0f;
        cfg.limiterEnabled = false;
        check(engine.reconfigureAudio(cfg, lab::audio::AudioEngine::Change::SelectDevice),
              "reconfigureAudio must recover and prepare engine after failed initial start");
        check(!engine.limiterEnabled(), "reconfigureAudio must apply limiterEnabled");
        check(std::abs(engine.outputGainDb() - (-12.0f)) < 1e-4f,
              "reconfigureAudio must apply outputGainDb (-12 dB)");
        engine.setTestTone(true);
        const auto out = raw->pumpBlocks(8);
        check(std::abs(peakAbs(out.left) - lab::dsp::TestToneGenerator::amplitude) < 0.005f,
              "Prepared engine after failed initial start must output calibrated test tone");
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) {
            return 2;
        }
        const lab::Kit kit = lab::readKit(argv[1]);
        testAllocTrapSelfCheck();
        testSpscQueue();
        testSmoothParam();
        testSoftClipAndDenormals();
        testBrickwallLimiter();
        testStripRefresh(kit);
        testZeroAllocProcess(kit);
        testAnalogGainStagingAndPhantom(kit);
        testFullRoutingTruthTable(kit);
        testOutputAuditioningAndLimiterClipping(kit);
        testDezipperingAndLoopWrapSmoothness(kit);
        testTopologyHotSwapAnd32ChPerf(kit);
        testSupportedExtensions();
        testDecodeWavAndResample();
        testDecodeErrorAndBudget();
        testDecodedAudioInConsoleEngine(kit);
        testAudioEngineLifecycleAndPlayback(kit);
        testAudioEngineSampleRateSwitch(kit);
        testAudioEngineDeviceOpenFailure(kit);
        testAudioEngineTopologyShrinkAuditionFallback(kit);
        testAudioEngineCalibrationAndControls(kit);
        testAudioEngineStereoLiveBreakNormalization(kit);
        testAudioEngineNanOutputGainPreservesUnity(kit);
        testAudioEngineResampleFailureSafety(kit);
        testConversionBudget(kit);
        testTestToneGenerator();
        testConsoleEngineTestTone(kit);
        testAsioSampleFormatPacking();
        testMultiDriverBackendAndSettingsConfig(kit);
        testDefaultBackendAsioAndPlatform();
        testAuditRegressions(kit);
        std::cout << "All DSP primitives, ConsoleGraph, ConsoleEngine, AudioDecoder, and AudioEngine tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
