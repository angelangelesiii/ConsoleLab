// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include "audio/audio_backend.hpp"
#include "audio/audio_decoder.hpp"
#include "core/console.hpp"
#include "core/session.hpp"
#include "core/stage.hpp"
#include "dsp/console_engine.hpp"
#include "dsp/console_graph.hpp"

namespace lab::audio {

class AudioEngine {
  public:
    enum class Change { Settings, SelectDevice };
    explicit AudioEngine(std::unique_ptr<AudioBackend> backend = nullptr,
                         size_t conversionBudget = defaultAudioMemoryBudget);
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool start(const Spec& spec, const Layout& layout, const Values& values,
               const std::string& deviceId = "", unsigned bufferSize = 256);
    void stop();
    bool reconfigureDevice(const std::string& deviceId, unsigned bufferSize);
    bool reconfigureAudio(const AudioSettingsConfig& config, Change change = Change::Settings);
    // Control thread only. On loss, quiesce the device and return the last rendered time.
    std::optional<double> pollOutputLoss();

    std::vector<std::string> availableDrivers() const;
    std::vector<AudioDeviceInfo> outputDevices() const;
    AudioStatus status() const;
    void resetXruns();
    bool openControlPanel(void* parentHwnd = nullptr);
    void setOwnerWindow(void* hwnd);
    bool consumeBackendResetRequest();

    void setTestTone(bool on);
    bool testToneEnabled() const;

    void syncTopology(const Spec& spec, const Layout& layout, const Values& values);
    void setControl(const std::string& id, float value);
    void syncAllControls(const Values& values);

    void syncSessionAndPatch(const Session& session, const SourceRegistry& registry,
                             const PatchBay& patchBay, const Layout& layout,
                             bool allowSyncResample = true);

    void sendTransport(bool playing, double seekSeconds, bool doSeek, bool looping, double loopIn,
                       double loopOut);

    void setAudition(AuditionTarget target);
    AuditionTarget audition() const;

    void setOutputGainDb(float db);
    float outputGainDb() const;

    void setLimiterEnabled(bool on);
    bool limiterEnabled() const;

    void clearClip();

    dsp::TelemetryFrame pollTelemetry();
    Snapshot toUiSnapshot(const Spec& spec, const Layout& layout, const TapTempo& tempo,
                          double time) const;
    SourceLevels toSourceLevels() const;

    bool isResampling() const noexcept;

  private:
    struct CachedClip {
        double start = 0.0;
        double length = 0.0;
        double sourceOffset = 0.0;
        std::shared_ptr<const DecodedAudio> audio;
    };

    struct CachedTrack {
        TrackId id = 0;
        float gain = 0.0f;
        bool on = true;
        unsigned channels = 1;
        std::vector<CachedClip> clips;
    };

    struct CachedSession {
        std::vector<CachedTrack> tracks;
        double durationSec = 0.0;
    };

    struct ResampleCacheEntry {
        std::weak_ptr<const DecodedAudio> sourceToken;
        std::shared_ptr<const DecodedAudio> converted;
        bool failed = false;
    };

    struct ResampleJobResult {
        uint64_t jobGen = 0;
        unsigned sampleRate = 48000;
        std::string error;
        std::vector<std::pair<const DecodedAudio*, std::shared_ptr<const DecodedAudio>>> clips;
    };

    bool openOutput(const std::string& deviceId, unsigned sampleRate, unsigned bufferSize,
                    int outputPairIndex);
    void joinResampleJob(bool harvestIfMatching);
    size_t conversionSpace() const noexcept;
    void publishSessionAndPatch(
        const Layout& patchLayout,
        std::vector<std::pair<const DecodedAudio*, std::shared_ptr<const DecodedAudio>>>*
            missingOut,
        bool allowSyncResample = true);
    void kickOffAsyncResample(
        std::vector<std::pair<const DecodedAudio*, std::shared_ptr<const DecodedAudio>>> missing);

    std::unique_ptr<AudioBackend> backend_;
    dsp::ConsoleEngine engine_;

    std::atomic<bool> audioProcessingEnabled_{false};
    std::atomic<uint64_t> audioBlockCount_{0};
    bool selectionRequired_ = false;

    unsigned activeSampleRate_ = 48000;
    unsigned activeBufferSize_ = 256;
    std::string fallbackWarning_;

    bool hasTopology_ = false;
    Spec spec_{};
    Layout layout_{};
    Values values_;
    std::shared_ptr<dsp::ConsoleGraph> activeGraph_;

    bool hasSession_ = false;
    CachedSession lastSession_{};
    SourceRegistry lastRegistry_{};
    PatchBay lastPatchBay_{};
    Layout lastPatchLayout_{};
    std::unordered_map<const DecodedAudio*, ResampleCacheEntry> resampleCache_;
    size_t conversionBudget_;

    uint64_t resampleJobGen_ = 0;
    std::future<ResampleJobResult> resampleFuture_;

    AuditionTarget auditionTarget_{AuditionBus::Main, AuditionLegs::Stereo};
    float outputGainDb_ = 0.0f;
    bool limiterEnabled_ = true;

    bool transportPlaying_ = false;
    bool transportLooping_ = false;
    bool transportDoSeek_ = false;
    double transportSeekSec_ = 0.0;
    double transportLoopInSec_ = 0.0;
    double transportLoopOutSec_ = 0.0;
    uint64_t blockCountAtTransport_ = 0;

    dsp::TelemetryFrame lastTelemetry_{};
};

} // namespace lab::audio
