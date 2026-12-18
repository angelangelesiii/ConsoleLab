// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include "core/console.hpp"
#include "core/stage.hpp"
#include "dsp/console_graph.hpp"
#include "dsp/limiter.hpp"
#include "dsp/rt_primitives.hpp"

namespace lab::dsp {

struct TelemetryFrame {
    static constexpr size_t maxSources = 128;
    static constexpr size_t maxStrips = 32;
    static constexpr size_t maxAux = 4;
    static constexpr size_t maxGroups = 2;

    std::array<SourceId, maxSources> sourceIds{};
    std::array<float, maxSources> sourcePeaks{};
    size_t sourceCount = 0;

    std::array<float, maxStrips> stripSig{};
    std::array<float, maxStrips> reductionDb{};
    size_t stripCount = 0;

    std::array<float, maxAux> auxSig{};
    size_t auxCount = 0;

    std::array<float, maxGroups> subL{};
    std::array<float, maxGroups> subR{};
    size_t groupCount = 0;

    float fxSig = 0.0f;
    float returnL = 0.0f;
    float returnR = 0.0f;
    float mainL = 0.0f;
    float mainR = 0.0f;
    float monitorL = 0.0f;
    float monitorR = 0.0f;
    // Separate interval peaks leave the live bar readings above untouched.
    std::array<float, 2> monitorPeaks{};
    float roomL = 0.0f;
    float roomR = 0.0f;
    float phonesL = 0.0f;
    float phonesR = 0.0f;

    bool pflActive = false;
    MonitorSource monitor;
    bool aflActive = false;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    bool limitingActive = false;
    bool outputClipped = false;
    int64_t playheadFrame = 0;
    bool playing = false;
};

namespace detail {

// Wait-free reader / UI-pinned snapshot retention slot.
// The audio thread only loads a raw Entry* and updates an atomic generation counter;
// it never modifies shared_ptr refcounts or runs destructors.
template <typename T>
class SnapshotSlot {
  public:
    struct Entry {
        std::shared_ptr<T> owner;
        T* raw = nullptr;
        uint64_t gen = 0;
    };

    static_assert(std::atomic<const Entry*>::is_always_lock_free);
    static_assert(std::atomic<uint64_t>::is_always_lock_free);

    void reset(std::shared_ptr<T> initial) {
        std::lock_guard<std::mutex> lock(uiMutex_);
        entries_.clear();
        nextGen_ = 0;
        audioCompletedGen_.store(0, std::memory_order_relaxed);
        if (initial) {
            const uint64_t gen = ++nextGen_;
            T* rawPtr = initial.get();
            entries_.push_back(Entry{std::move(initial), rawPtr, gen});
            published_.store(&entries_.back(), std::memory_order_release);
        } else {
            published_.store(nullptr, std::memory_order_release);
        }
    }

    uint64_t publish(std::shared_ptr<T> next) {
        std::lock_guard<std::mutex> lock(uiMutex_);
        const uint64_t gen = ++nextGen_;
        T* rawPtr = next.get();
        entries_.push_back(Entry{std::move(next), rawPtr, gen});
        published_.store(&entries_.back(), std::memory_order_release);
        return gen;
    }

    uint64_t currentGen() const {
        std::lock_guard<std::mutex> lock(uiMutex_);
        return nextGen_;
    }

    const Entry* acquireForAudio() const noexcept {
        return published_.load(std::memory_order_acquire);
    }

    void releaseFromAudio(const Entry* e) noexcept {
        if (e != nullptr) {
            audioCompletedGen_.store(e->gen, std::memory_order_release);
        }
    }

    void reclaim() {
        std::lock_guard<std::mutex> lock(uiMutex_);
        const uint64_t doneGen = audioCompletedGen_.load(std::memory_order_acquire);
        while (entries_.size() > 1) {
            if (doneGen >= entries_[1].gen) {
                entries_.pop_front();
            } else {
                break;
            }
        }
    }

  private:
    mutable std::mutex uiMutex_;
    std::deque<Entry> entries_;
    uint64_t nextGen_ = 0;
    std::atomic<const Entry*> published_{nullptr};
    std::atomic<uint64_t> audioCompletedGen_{0};
};

} // namespace detail

class ConsoleEngine {
  public:
    static constexpr size_t maxTrackChannels = 256;

    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    static_assert(std::atomic<uint8_t>::is_always_lock_free);
    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);

    ConsoleEngine();
    ~ConsoleEngine();

    ConsoleEngine(const ConsoleEngine&) = delete;
    ConsoleEngine& operator=(const ConsoleEngine&) = delete;

    void prepare(std::shared_ptr<ConsoleGraph> graph, double sampleRate, size_t maxBlockSize);
    bool isPrepared() const noexcept { return prepared_.load(std::memory_order_acquire); }
    void swapGraph(std::shared_ptr<ConsoleGraph> nextGraph);
    void setSessionSnapshot(std::shared_ptr<const AudioSessionSnapshot> snap);
    void setPatchSnapshot(std::shared_ptr<const PatchSnapshot> snap);
    void setSessionAndPatch(std::shared_ptr<const AudioSessionSnapshot> session,
                            std::shared_ptr<const PatchSnapshot> patch);

    void setParam(uint32_t paramIndex, float value) noexcept;
    void setAudition(AuditionTarget target) noexcept;
    AuditionTarget audition() const noexcept;
    void setOutputGainDb(float db) noexcept;
    void setLimiterEnabled(bool on) noexcept;
    void setTestTone(bool on) noexcept;
    bool testToneEnabled() const noexcept;
    void clearClip() noexcept;
    void setTransport(bool playing, int64_t seekFrame, bool doSeek, bool looping, int64_t loopIn,
                      int64_t loopOut) noexcept;

    void process(float* outL, float* outR, size_t frames) noexcept;
    TelemetryFrame readTelemetry() const noexcept;
    void reclaimRetired();

  private:
    struct ParamCmd {
        uint64_t graphGen = 0;
        uint32_t index = 0;
        float value = 0.0f;
    };

    struct TransportCmd {
        bool playing = false;
        int64_t seekFrame = 0;
        bool doSeek = false;
        bool looping = false;
        int64_t loopIn = 0;
        int64_t loopOut = 0;
    };

    void drainCommands(ConsoleGraph* graph, uint64_t activeGraphGen,
                       const AudioSessionSnapshot* session) noexcept;
    void readTracksSubBlock(const AudioSessionSnapshot* session, size_t n,
                            TelemetryFrame& telemetry) noexcept;
    void processSubBlock(ConsoleGraph& graph, const AudioSessionSnapshot* session,
                         const PatchSnapshot* patch, float* outL, float* outR, size_t n,
                         TelemetryFrame& telemetry) noexcept;
    void publishTelemetry(const TelemetryFrame& frame) noexcept;

    struct SessionPatchSnapshot {
        std::shared_ptr<const AudioSessionSnapshot> session;
        std::shared_ptr<const PatchSnapshot> patch;
    };

    double sampleRate_ = 48000.0;
    size_t maxBlockSize_ = 256;
    size_t fadeSamples_ = 240;
    std::atomic<bool> prepared_{false};

    detail::SnapshotSlot<ConsoleGraph> graphSlot_;
    detail::SnapshotSlot<const SessionPatchSnapshot> sessionPatchSlot_;
    std::mutex uiSnapshotMutex_;
    std::shared_ptr<const AudioSessionSnapshot> uiSession_;
    std::shared_ptr<const PatchSnapshot> uiPatch_;
    std::atomic<uint64_t> uiGraphGen_{0};

    SpscQueue<ParamCmd, 4096> paramQueue_;
    SpscQueue<TransportCmd, 64> transportQueue_;
    std::atomic<uint32_t> desiredAudition_{0};
    std::atomic<bool> auditionDirty_{false};
    bool hasPendingParam_ = false;
    ParamCmd pendingParam_{};

    // Audio-thread transport & crossfade state.
    int64_t playheadFrame_ = 0;
    bool playingActive_ = false;
    bool requestedPlaying_ = false;
    bool looping_ = false;
    int64_t loopIn_ = 0;
    int64_t loopOut_ = 0;
    LinearRamp playGain_;
    LinearRamp tailGain_;
    bool clearingTails_ = false;
    bool pendingStopSeek_ = false;
    int64_t pendingStopFrame_ = 0;
    int64_t xfadeOldFrame_ = 0;
    size_t xfadeTotal_ = 0;
    size_t xfadeRemaining_ = 0;

    // Audition state.
    AuditionTarget currentAudition_{AuditionBus::Main, AuditionLegs::Stereo};
    AuditionTarget prevAudition_{AuditionBus::Main, AuditionLegs::Stereo};
    LinearRamp auditionFade_;
    bool auditionPrimed_ = false;
    std::atomic<uint32_t> publishedAudition_{0};

    // Final output stage.
    std::atomic<float> requestedOutputLinear_{1.0f};
    SmoothParam outputGain_;
    TestToneGenerator testTone_;
    BrickwallLimiter limiter_;
    std::atomic<bool> outputClipLatched_{false};

    // Pre-allocated audio-thread scratch buffers (zero runtime allocations).
    std::array<std::array<float, ConsoleGraph::subBlockSize>, maxTrackChannels> trackScratch_{};
    std::array<uint16_t, maxTrackChannels> trackChanOffsets_{};
    size_t activeTrackChanCount_ = 0;
    std::array<float, ConsoleGraph::subBlockSize> clipTemp_{};
    std::array<float, ConsoleGraph::subBlockSize> xfadeTemp_{};
    std::array<float, ConsoleGraph::subBlockSize> playGainTemp_{};

    // Lock-free triple buffer for TelemetryFrame publication.
    mutable std::mutex telemetryReadMutex_;
    std::array<TelemetryFrame, 3> telemetryBuffers_{};
    uint8_t telemetryWriteIdx_ = 0;
    mutable uint8_t telemetryReadIdx_ = 1;
    mutable std::atomic<uint8_t> telemetryState_{2};
};

} // namespace lab::dsp
