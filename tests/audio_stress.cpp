// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <barrier>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>
#include "core/console.hpp"
#include "dsp/console_engine.hpp"

namespace {
constinit thread_local bool inCallback = false;
constinit thread_local size_t callbackHeapOperations = 0;

void countHeapOperation() noexcept {
    if (inCallback) {
        ++callbackHeapOperations;
    }
}
} // namespace

#if defined(__GNUC__) && !defined(__clang__)
// GCC reports the replacement allocation functions' matching malloc/free as mismatched.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

void* operator new(size_t size) {
    countHeapOperation();
    if (auto* ptr = std::malloc(std::max(size, size_t{1}))) {
        return ptr;
    }
    throw std::bad_alloc();
}

void* operator new[](size_t size) { return ::operator new(size); }

void* operator new(size_t size, std::align_val_t alignment) {
    const auto align = static_cast<size_t>(alignment);
    if (size > std::numeric_limits<size_t>::max() - align - sizeof(void*)) {
        throw std::bad_alloc();
    }
    auto* raw = ::operator new(size + align + sizeof(void*));
    void* ptr = static_cast<char*>(raw) + sizeof(void*);
    size_t available = size + align;
    ptr = std::align(align, size, ptr, available);
    static_cast<void**>(ptr)[-1] = raw;
    return ptr;
}

void* operator new[](size_t size, std::align_val_t alignment) {
    return ::operator new(size, alignment);
}

void operator delete(void* ptr) noexcept {
    if (ptr != nullptr) {
        countHeapOperation();
        std::free(ptr);
    }
}

void operator delete[](void* ptr) noexcept { ::operator delete(ptr); }
void operator delete(void* ptr, size_t) noexcept { ::operator delete(ptr); }
void operator delete[](void* ptr, size_t) noexcept { ::operator delete(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept {
    if (ptr != nullptr) {
        ::operator delete(static_cast<void**>(ptr)[-1]);
    }
}
void operator delete[](void* ptr, std::align_val_t align) noexcept { ::operator delete(ptr, align); }
void operator delete(void* ptr, size_t, std::align_val_t align) noexcept {
    ::operator delete(ptr, align);
}
void operator delete[](void* ptr, size_t, std::align_val_t align) noexcept {
    ::operator delete(ptr, align);
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {
using namespace lab::dsp;
constexpr size_t maxFrames = 1024;
constexpr float unwritten = 2.0f;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

class SampleReader final : public TrackReader {
  public:
    explicit SampleReader(std::vector<float> samples) : samples_(std::move(samples)) {}

    size_t read(unsigned channel, int64_t frame, float* dst, size_t count) const noexcept override {
        if (channel != 0 || frame < 0 || frame >= totalFrames()) {
            return 0;
        }
        const auto offset = static_cast<size_t>(frame);
        const size_t n = std::min(count, samples_.size() - offset);
        std::copy_n(samples_.data() + offset, n, dst);
        return n;
    }

    int64_t totalFrames() const noexcept override { return static_cast<int64_t>(samples_.size()); }
    unsigned channels() const noexcept override { return 1; }

  private:
    std::vector<float> samples_;
};

struct Callback {
    std::array<float, maxFrames + 2> left{};
    std::array<float, maxFrames + 2> right{};

    double run(ConsoleEngine& engine, size_t frames) {
        std::fill_n(left.begin(), frames + 2, unwritten);
        std::fill_n(right.begin(), frames + 2, unwritten);
        const auto start = std::chrono::steady_clock::now();
        inCallback = true;
        engine.process(left.data() + 1, right.data() + 1, frames);
        inCallback = false;
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    void verify(size_t frames, const TelemetryFrame& telemetry, float ceiling) const {
        check(left.front() == unwritten && left[frames + 1] == unwritten &&
                  right.front() == unwritten && right[frames + 1] == unwritten,
              "callback wrote outside the supplied output buffers");
        float peakL = 0.0f;
        float peakR = 0.0f;
        for (size_t i = 1; i <= frames; ++i) {
            const float l = std::abs(left[i]);
            const float r = std::abs(right[i]);
            check(l <= ceiling && r <= ceiling, "callback output was unwritten, nonfinite or out of range");
            peakL = std::max(peakL, l);
            peakR = std::max(peakR, r);
        }
        check(telemetry.outPeakL == peakL && telemetry.outPeakR == peakR,
              "output telemetry did not describe the complete callback");
    }
};

void checkBadSamples(const lab::Kit& kit) {
    constexpr int64_t length = 4096;
    const auto layout = lab::compose(kit.spec, kit.theme);
    auto values = layout.defaults(true);
    const auto& strip = layout.strips.front().id;
    values[strip + ".mic"] = 0.0f;
    values[strip + ".main"] = 1.0f;
    values[strip + ".pan"] = 0.0f;
    values[strip + ".gain"] = lab::lineGainUnityPos;
    values[strip + ".level"] = lab::unity;
    values["main.level"] = lab::unity;

    ConsoleEngine engine;
    engine.prepare(compileGraph(kit.spec, layout, values, 48000.0, maxFrames), 48000.0, maxFrames);
    const auto clean = std::make_shared<SampleReader>(std::vector<float>(length, 0.25f));
    std::vector<float> bad(length, std::numeric_limits<float>::denorm_min());
    for (size_t i = 0; i < bad.size(); i += 4) {
        bad[i] = std::numeric_limits<float>::quiet_NaN();
        bad[i + 1] = std::numeric_limits<float>::infinity();
        bad[i + 2] = -std::numeric_limits<float>::infinity();
    }
    const auto invalid = std::make_shared<SampleReader>(std::move(bad));
    auto session = std::make_shared<AudioSessionSnapshot>();
    session->durationFrames = length;
    session->tracks.push_back({1, 1.0f, true, 1, {{0, length, clean}, {0, length, invalid}}});
    auto patch = std::make_shared<PatchSnapshot>();
    patch->strips.resize(layout.strips.size());
    patch->strips.front().line = {0, 0, 1.0f, false, false, true};
    engine.setSessionAndPatch(std::move(session), std::move(patch));
    engine.setTransport(true, 0, true, false, 0, 0);
    Callback callback;
    callback.run(engine, maxFrames);
    callback.run(engine, maxFrames);
    const auto telemetry = engine.readTelemetry();
    callback.verify(maxFrames, telemetry, 1.0f);
    check(telemetry.sourcePeaks[0] == 0.25f, "invalid clip samples polluted the source meter");
    for (size_t i = 1; i <= maxFrames; ++i) {
        check(std::abs(callback.left[i] - 0.25f) < 1e-5f,
              "invalid clip samples erased a valid overlapping clip");
    }
    engine.setTransport(true, length - 2, true, false, 0, 0);
    callback.run(engine, 1);
    engine.setTransport(false, length / 3, true, false, 0, 0);
    callback.run(engine, 1);
    const auto stopped = engine.readTelemetry();
    check(!stopped.playing && stopped.playheadFrame == length / 3,
          "natural end interrupted a pending stop-and-seek");
}

void checkSnapshotHandoff(const lab::Kit& kit) {
    constexpr size_t callbacks = 32;
    constexpr int64_t length = maxFrames * (callbacks + 4);
    const auto layout = lab::compose(kit.spec, kit.theme);
    auto values = layout.defaults(true);
    const auto& id = layout.strips.front().id;
    values[id + ".mic"] = 0.0f;
    values[id + ".main"] = 1.0f;
    values[id + ".pan"] = 0.0f;
    values[id + ".gain"] = lab::lineGainUnityPos;
    values[id + ".level"] = lab::unity;
    const auto reader = std::make_shared<SampleReader>(std::vector<float>(length, 0.25f));

    std::array<std::shared_ptr<const AudioSessionSnapshot>, 2> sessions;
    std::array<std::shared_ptr<const PatchSnapshot>, 2> patches;
    for (size_t i = 0; i < sessions.size(); ++i) {
        auto session = std::make_shared<AudioSessionSnapshot>();
        session->durationFrames = length;
        if (i == 1) {
            session->tracks.push_back({1, 1.0f, true, 1, {}});
        }
        session->tracks.push_back({i + 2, 1.0f, true, 1, {{0, length, reader}}});
        sessions[i] = session;
        auto patch = std::make_shared<PatchSnapshot>();
        patch->strips.resize(layout.strips.size());
        for (const auto& strip : layout.strips) {
            patch->stripIds.push_back(strip.id);
        }
        patch->strips.front().line = {static_cast<int>(i), 0, 1.0f, false, false, true};
        patches[i] = patch;
    }

    auto first = compileGraph(kit.spec, layout, values, 48000.0, maxFrames);
    std::weak_ptr<ConsoleGraph> retired = first;
    const uint32_t level = static_cast<uint32_t>(first->findParam(id + ".level"));
    ConsoleEngine engine;
    engine.prepare(std::move(first), 48000.0, maxFrames);
    engine.setSessionAndPatch(sessions[0], patches[0]);
    engine.setTransport(true, 0, true, false, 0, 0);
    Callback callback;
    callback.run(engine, maxFrames);

    std::barrier step(2);
    std::array<TelemetryFrame, callbacks> observations{};
    size_t workerHeapOperations = 0;
    std::jthread audio([&] {
        Callback audioCallback;
        for (size_t i = 0; i < callbacks; ++i) {
            step.arrive_and_wait();
            audioCallback.run(engine, maxFrames);
            observations[i] = engine.readTelemetry();
            step.arrive_and_wait();
        }
        workerHeapOperations = callbackHeapOperations;
    });
    for (size_t i = 0; i < callbacks; ++i) {
        auto graph = compileGraph(kit.spec, layout, values, 48000.0, maxFrames);
        engine.setParam(level, 0.0f); // Update tagged for the previous graph.
        step.arrive_and_wait();
        engine.swapGraph(std::move(graph));
        engine.setParam(level, lab::unity);
        engine.setSessionAndPatch(sessions[i % sessions.size()], patches[i % patches.size()]);
        engine.reclaimRetired();
        step.arrive_and_wait();
    }
    audio.join();
    check(workerHeapOperations == 0, "snapshot handoff caused callback heap operations");
    for (const auto& telemetry : observations) {
        check(telemetry.sourceCount == 1 || telemetry.sourceCount == 2,
              "concurrent snapshot publication corrupted source telemetry");
        // The old fader command may be applied just before the swap starts.
        // Either complete session/patch pair must still deliver the same preamp peak.
        check(std::abs(telemetry.stripSig[0] - 0.25f) < 1e-5f,
              "callback read a session with an unrelated patch");
    }
    engine.reclaimRetired();
    check(retired.expired(), "superseded graph stayed pinned after a later callback completed");

    auto stalePatch = std::make_shared<PatchSnapshot>(*patches[0]);
    std::swap(stalePatch->stripIds[0], stalePatch->stripIds[1]);
    engine.setSessionAndPatch(sessions[0], std::move(stalePatch));
    callback.run(engine, maxFrames);
    check(engine.readTelemetry().stripSig[0] == 0.0f,
          "a patch built for a different strip order routed audio");
    engine.setSessionAndPatch(sessions[0], patches[0]);
    callback.run(engine, maxFrames);
    check(std::abs(engine.readTelemetry().stripSig[0] - 0.25f) < 1e-5f,
          "the matching replacement patch did not restore its signal");
}

void runRate(ConsoleEngine& engine, const lab::Kit& kit, unsigned rate, size_t configuredPeriod,
             bool processing = true) {
    auto spec = kit.spec;
    spec.inputs = spec.presets.rbegin()->first;
    spec.counts = {spec.inputs, 0};
    spec.aux = spec.maxAux;
    const auto layout = lab::compose(spec, kit.theme);
    auto values = layout.defaults(true);
    auto patch = std::make_shared<PatchSnapshot>();
    patch->strips.resize(layout.strips.size());
    auto session = std::make_shared<AudioSessionSnapshot>();
    session->durationFrames = rate;
    session->sampleRate = rate;
    std::vector<float> pcm(rate);
    for (size_t i = 0; i < pcm.size(); ++i) {
        const double phase = 6.283185307179586 * 113.0 * static_cast<double>(i) / rate;
        pcm[i] = 0.025f * static_cast<float>(std::sin(phase));
    }
    const auto reader = std::make_shared<SampleReader>(std::move(pcm));
    for (size_t i = 0; i < layout.strips.size(); ++i) {
        const auto& id = layout.strips[i].id;
        patch->stripIds.push_back(id);
        values[id + ".mic"] = 0.0f;
        values[id + ".main"] = 1.0f;
        values[id + ".gain"] = lab::lineGainUnityPos;
        values[id + ".level"] = lab::unity;
        for (int aux = 0; aux < spec.aux; ++aux) {
            values[id + "." + lab::auxName(aux)] = lab::sendUnity;
        }
        values[id + ".fx"] = lab::sendUnity;
        if (processing) {
            values[id + ".cut"] = 1.f;
            values[id + ".hi"] = .6f;
            values[id + ".mid"] = .35f;
            values[id + ".low"] = .57f;
            if (!layout.strips[i].stereo)
                values[id + ".comp"] = .58f;
        }
        const auto trackId = static_cast<lab::TrackId>(i + 1);
        session->tracks.push_back({trackId, 1.0f, true, 1, {{0, rate, reader}}});
        patch->strips[i].line = {static_cast<int>(i), 0, 1.0f, false, false, true};
    }
    values["fx.level"] = lab::sendUnity;
    values["return.level"] = lab::unity;
    values["return.main"] = processing ? 1.f : 0.f;
    for (size_t i = 0; processing && i < spec.bands.size(); ++i)
        values["geq" + std::to_string(i)] = (i % 2 == 0) ? .6f : .4f;
    const auto graph = compileGraph(spec, layout, values, rate, configuredPeriod);
    engine.prepare(graph, rate, configuredPeriod);
    engine.setSessionAndPatch(session, patch);
    engine.setAudition({lab::AuditionBus::Main, lab::AuditionLegs::Stereo});
    engine.setLimiterEnabled(true);
    engine.setOutputGainDb(12.0f);
    engine.clearClip();

    std::vector<uint32_t> faders;
    for (const auto& strip : layout.strips) {
        const int level = graph->findParam(strip.id + ".level");
        check(level >= 0, "stress rig is missing a channel fader");
        faders.push_back(static_cast<uint32_t>(level));
    }
    const int mute = graph->findParam(layout.strips.front().id + ".mute");
    check(mute >= 0, "stress rig is missing a channel mute");
    const int64_t loopIn = rate / 10;
    const int64_t loopOut = rate / 2;
    engine.setTransport(true, loopIn, true, true, loopIn, loopOut);

    constexpr size_t blocks = 1024;
    const std::array<size_t, 10> sizes{1, 63, 64, 65, 127, 128, 256, 511, 1024, configuredPeriod};
    std::array<double, blocks> deadlinePercent{};
    std::vector<double> configuredDeadlinePercent;
    configuredDeadlinePercent.reserve(blocks);
    double worstUs = 0.0;
    size_t totalFrames = 0;
    bool sawLimiting = false;
    bool sawClip = false;
    Callback callback;

    for (size_t block = 0; block < blocks; ++block) {
        const size_t frames = sizes[block % sizes.size()];
        const bool limiterEnabled = block < blocks / 2;
        engine.setLimiterEnabled(limiterEnabled);
        if (block % 5 == 0) {
            const size_t strip = (block / 5) % faders.size();
            engine.setParam(faders[strip], block % 10 == 0 ? 0.66f : lab::unity);
        }
        if (block % 29 == 0) {
            engine.setParam(static_cast<uint32_t>(mute), block % 58 == 0 ? 1.0f : 0.0f);
        }
        if (block % 47 == 0) {
            const auto program = (block / 47) % spec.effects.size();
            engine.setParam(static_cast<uint32_t>(graph->fxReturn.select),
                            float(program) / float(spec.effects.size() - 1));
            engine.setParam(static_cast<uint32_t>(graph->master.route), float(program % 2));
            engine.setParam(static_cast<uint32_t>(graph->strips.front().freq), float(program % 2));
        }
        if (block % 79 == 0) {
            const auto seek = loopIn + static_cast<int64_t>(block) * 13 % (loopOut - loopIn);
            engine.setTransport(true, seek, true, true, loopIn, loopOut);
        }
        if (block % 101 == 0) {
            const auto legs = block % 202 == 0 ? lab::AuditionLegs::Stereo : lab::AuditionLegs::LeftOnly;
            engine.setAudition({lab::AuditionBus::Main, legs});
        }
        if (block % 203 == 0) {
            engine.setSessionAndPatch(session, patch);
            engine.swapGraph(compileGraph(spec, layout, values, rate, configuredPeriod));
            engine.reclaimRetired();
        }
        const double elapsed = callback.run(engine, frames);
        deadlinePercent[block] = elapsed * static_cast<double>(rate) * 100.0 / static_cast<double>(frames);
        if (frames == configuredPeriod) {
            configuredDeadlinePercent.push_back(deadlinePercent[block]);
        }
        worstUs = std::max(worstUs, elapsed * 1e6);
        totalFrames += frames;
        const auto telemetry = engine.readTelemetry();
        const float ceiling = limiterEnabled ? BrickwallLimiter::ceiling + 1e-6f : 1.0f;
        callback.verify(frames, telemetry, ceiling);
        check(telemetry.playing && telemetry.playheadFrame >= loopIn && telemetry.playheadFrame < loopOut,
              "playhead escaped the loop during stress playback");
        check(telemetry.sourceCount == layout.strips.size() && telemetry.stripCount == layout.strips.size(),
              "stress telemetry lost a track or strip");
        sawLimiting |= telemetry.limitingActive;
        sawClip |= telemetry.outputClipped;
    }
    check(sawLimiting && sawClip, "stress rig did not exercise both limiting and hardware clipping");
    engine.setTransport(false, loopIn, true, false, 0, 0);
    callback.run(engine, maxFrames);
    callback.run(engine, maxFrames);
    const auto stopped = engine.readTelemetry();
    callback.verify(maxFrames, stopped, 1.0f);
    check(!stopped.playing && stopped.playheadFrame == loopIn &&
              stopped.outPeakL == 0.0f && stopped.outPeakR == 0.0f,
          "stop-and-seek did not settle at the target with silent output");
    engine.reclaimRetired();

    // Keep the mixed workload intact. Separate fixed per-call costs from work
    // proportional to frame count, after timing so reporting cannot affect it.
    std::vector<double> oneFrame, multiFrame;
    for (size_t i = 0; i < blocks; ++i) {
        auto& bucket = sizes[i % sizes.size()] == 1 ? oneFrame : multiFrame;
        bucket.push_back(deadlinePercent[i]);
    }
    auto p99 = [](std::vector<double>& samples) {
        std::sort(samples.begin(), samples.end());
        return samples[(samples.size() - 1) * 99 / 100];
    };
    std::sort(deadlinePercent.begin(), deadlinePercent.end());
    std::sort(configuredDeadlinePercent.begin(), configuredDeadlinePercent.end());
    std::cout << (processing ? "Active " : "Neutral ") << rate << " Hz, " << configuredPeriod
              << " configured frames, " << blocks
              << " callbacks, " << totalFrames << " frames, mixed p50/p95/p99 deadline use "
              << deadlinePercent[(blocks - 1) * 50 / 100] << "%/"
              << deadlinePercent[(blocks - 1) * 95 / 100] << "%/"
              << deadlinePercent[(blocks - 1) * 99 / 100] << "%, configured p95 "
              << configuredDeadlinePercent[(configuredDeadlinePercent.size() - 1) * 95 / 100]
              << "%, single-frame p99 " << p99(oneFrame) << "%, multi-frame p99 " << p99(multiFrame)
              << "%, max " << worstUs << " us\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) {
            return 2;
        }
        const auto kit = lab::readKit(argv[1]);
        checkBadSamples(kit);
        checkSnapshotHandoff(kit);
        ConsoleEngine engine;
        std::cout << std::fixed << std::setprecision(2);
        runRate(engine, kit, 44100, 128);
        runRate(engine, kit, 48000, 256, false);
        runRate(engine, kit, 48000, 256);
        runRate(engine, kit, 88200, 512);
        runRate(engine, kit, 96000, 1024);
        check(callbackHeapOperations == 0, "audio callback performed C++ heap operations");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
