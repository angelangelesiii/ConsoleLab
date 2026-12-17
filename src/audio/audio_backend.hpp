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

struct AudioStatus {
    bool running = false;
    std::string deviceId;
    std::string deviceName;
    unsigned sampleRate = 48000;
    unsigned bufferSize = 256;
    uint64_t xrunCount = 0;
    std::string error;
};

using AudioCallback = std::function<void(float* outL, float* outR, size_t frames)>;

class AudioBackend {
  public:
    virtual ~AudioBackend() = default;
    virtual std::vector<AudioDeviceInfo> enumerateOutputDevices() const = 0;
    virtual bool start(const std::string& deviceId, unsigned bufferSize,
                       AudioCallback callback) = 0;
    virtual void stop() = 0;
    virtual AudioStatus status() const = 0;
    virtual void resetXruns() = 0;
};

class MiniaudioBackend final : public AudioBackend {
  public:
    MiniaudioBackend();
    ~MiniaudioBackend() override;

    MiniaudioBackend(const MiniaudioBackend&) = delete;
    MiniaudioBackend& operator=(const MiniaudioBackend&) = delete;

    std::vector<AudioDeviceInfo> enumerateOutputDevices() const override;
    bool start(const std::string& deviceId, unsigned bufferSize, AudioCallback callback) override;
    void stop() override;
    AudioStatus status() const override;
    void resetXruns() override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lab::audio
