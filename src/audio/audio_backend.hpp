// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lab::audio {

struct AudioDeviceInfo {
    std::string id;
    std::string name;
    bool isDefault = false;
};

struct ChannelPairInfo {
    int index = 0;
    std::string name;
};

struct InputChannelInfo {
    int index = 0;
    std::string name;
};

// Plain value struct holding user audio preferences (ready for save/load, presets, undo/redo).
struct AudioSettingsConfig {
    std::string driver;
    std::string deviceId;
    unsigned sampleRate = 48000;
    unsigned bufferSize = 256;
    int outputPairIndex = 0;
    std::vector<int> enabledInputs;
    float outputGainDb = 0.0f;
    bool limiterEnabled = true;
};

struct AudioStatus {
    bool running = false;
    std::string driverName;
    std::string deviceId;
    std::string deviceName;
    unsigned sampleRate = 48000;
    unsigned bufferSize = 256;
    int outputPairIndex = 0;
    bool supportsControlPanel = false;
    std::vector<ChannelPairInfo> outputPairs;
    std::vector<InputChannelInfo> inputChannels;
    std::vector<unsigned> supportedSampleRates;
    std::vector<unsigned> supportedBufferSizes;
    uint64_t xrunCount = 0;
    std::string error;
};

using AudioCallback = std::function<void(float* outL, float* outR, size_t frames)>;

class AudioBackend {
  public:
    virtual ~AudioBackend() = default;
    virtual std::string driverName() const = 0;
    virtual std::vector<AudioDeviceInfo> enumerateOutputDevices() const = 0;
    virtual bool start(const std::string& deviceId, unsigned sampleRate, unsigned bufferSize,
                       int outputPairIndex, AudioCallback callback) = 0;
    bool start(const std::string& deviceId, unsigned bufferSize, AudioCallback callback) {
        return start(deviceId, 0, bufferSize, 0, std::move(callback));
    }
    virtual void stop() = 0;
    virtual AudioStatus status() const = 0;
    // Nonblocking control-thread poll. A lost stream stays muted until an explicit start or stop.
    virtual bool outputLost() const noexcept { return false; }
    virtual void resetXruns() = 0;
    virtual bool supportsControlPanel() const { return false; }
    virtual bool openControlPanel(void* /*parentHwnd*/ = nullptr) { return false; }
    virtual bool consumeResetRequest() { return false; }
    virtual void setOwnerWindow(void* /*hwnd*/) {}
};

class MiniaudioBackend final : public AudioBackend {
  public:
    MiniaudioBackend();
    ~MiniaudioBackend() override;

    MiniaudioBackend(const MiniaudioBackend&) = delete;
    MiniaudioBackend& operator=(const MiniaudioBackend&) = delete;

    using AudioBackend::start;
    std::string driverName() const override;
    std::vector<AudioDeviceInfo> enumerateOutputDevices() const override;
    bool start(const std::string& deviceId, unsigned sampleRate, unsigned bufferSize,
               int outputPairIndex, AudioCallback callback) override;
    void stop() override;
    AudioStatus status() const override;
    bool outputLost() const noexcept override;
    void resetXruns() override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Orchestrates multiple AudioBackend drivers (e.g. WASAPI + ASIO on Windows) cleanly.
class MultiDriverBackend final : public AudioBackend {
  public:
    explicit MultiDriverBackend(std::vector<std::unique_ptr<AudioBackend>> drivers);
    ~MultiDriverBackend() override;

    MultiDriverBackend(const MultiDriverBackend&) = delete;
    MultiDriverBackend& operator=(const MultiDriverBackend&) = delete;

    std::vector<std::string> availableDrivers() const;
    bool selectDriver(const std::string& driverName);
    std::string activeDriverName() const;

    using AudioBackend::start;
    std::string driverName() const override { return activeDriverName(); }
    std::vector<AudioDeviceInfo> enumerateOutputDevices() const override;
    bool start(const std::string& deviceId, unsigned sampleRate, unsigned bufferSize,
               int outputPairIndex, AudioCallback callback) override;
    void stop() override;
    AudioStatus status() const override;
    bool outputLost() const noexcept override;
    void resetXruns() override;
    bool supportsControlPanel() const override;
    bool openControlPanel(void* parentHwnd = nullptr) override;
    bool consumeResetRequest() override;
    void setOwnerWindow(void* hwnd) override;

  private:
    AudioBackend* active() const;
    std::vector<std::unique_ptr<AudioBackend>> drivers_;
    size_t activeIndex_ = 0;
};

namespace detail {

// Owned by one hardware stream. The control thread arms it before starting the device and
// disarms it before teardown. Notifications and the callback only touch lock-free state.
class OutputLiveness {
  public:
    using Clock = std::chrono::steady_clock;

    void arm(unsigned periodFrames, unsigned sampleRate) noexcept {
        using Seconds = std::chrono::duration<double>;
        const double period = static_cast<double>(periodFrames) / std::max(1u, sampleRate);
        const auto timeout = std::chrono::duration_cast<Clock::duration>(
            Seconds(std::max(1.0, 8 * period)));
        timeout_.store(timeout.count(), std::memory_order_relaxed);
        lastCallback_.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
        state_.store(State::active, std::memory_order_release);
    }

    void disarm() noexcept { state_.store(State::stopped, std::memory_order_release); }
    bool active() const noexcept { return state_.load(std::memory_order_acquire) == State::active; }
    bool stopped() const noexcept {
        return state_.load(std::memory_order_acquire) == State::stopped;
    }

    void markLost() const noexcept {
        State expected = State::active;
        state_.compare_exchange_strong(expected, State::lost, std::memory_order_acq_rel);
    }

    bool callbackArrived(Clock::time_point now) noexcept {
        if (active() && !checkTimeout(now)) {
            lastCallback_.store(now.time_since_epoch().count(), std::memory_order_relaxed);
        }
        return active();
    }

    bool lost() const noexcept {
        if (active()) {
            checkTimeout(Clock::now());
        }
        return state_.load(std::memory_order_acquire) == State::lost;
    }

  private:
    enum class State { stopped, active, lost };
    static_assert(std::atomic<State>::is_always_lock_free);
    static_assert(std::atomic<Clock::rep>::is_always_lock_free);

    bool checkTimeout(Clock::time_point now) const noexcept {
        const auto last = Clock::duration(lastCallback_.load(std::memory_order_relaxed));
        const auto timeout = Clock::duration(timeout_.load(std::memory_order_relaxed));
        if (now.time_since_epoch() - last <= timeout) {
            return false;
        }
        markLost();
        return true;
    }

    mutable std::atomic<State> state_{State::stopped};
    std::atomic<Clock::rep> lastCallback_{0};
    std::atomic<Clock::rep> timeout_{0};
};

} // namespace detail

} // namespace lab::audio
