// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>
#include "dsp/limiter.hpp"
#include "dsp/rt_primitives.hpp"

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
} // namespace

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
} // namespace

int main(int, char**) {
    try {
        testAllocTrapSelfCheck();
        testSpscQueue();
        testSmoothParam();
        testSoftClipAndDenormals();
        testBrickwallLimiter();
        std::cout << "RT primitives and brickwall safety limiter tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
