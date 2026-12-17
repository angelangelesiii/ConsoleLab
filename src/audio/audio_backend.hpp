// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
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

} // namespace lab::audio
