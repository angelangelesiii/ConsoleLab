// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "audio/audio_backend.hpp"

namespace lab::audio {

// Groups raw hardware output channel names into readable stereo pairs
// (e.g. {"DM3 1", "DM3 2"} -> "DM3 1 + 2", {"Main L", "Main R"} -> "Main L + Main R").
std::vector<ChannelPairInfo> buildStereoChannelPairs(const std::vector<std::string>& channelNames);

// Creates the platform-default AudioBackend (WASAPI + ASIO on Windows when enabled;
// platform miniaudio backend otherwise).
std::unique_ptr<AudioBackend> createDefaultAudioBackend();

#if defined(_WIN32) && defined(CONSOLE_HAS_ASIO)
// Native Windows Steinberg ASIO backend (uses GPLv3 ASIO SDK COM interface directly).
// ASIO is a trademark and software of Steinberg Media Technologies GmbH.
class AsioBackend final : public AudioBackend {
  public:
    AsioBackend();
    ~AsioBackend() override;

    AsioBackend(const AsioBackend&) = delete;
    AsioBackend& operator=(const AsioBackend&) = delete;

    using AudioBackend::start;
    std::string driverName() const override { return "ASIO"; }
    std::vector<AudioDeviceInfo> enumerateOutputDevices() const override;
    bool start(const std::string& deviceId, unsigned sampleRate, unsigned bufferSize,
               int outputPairIndex, AudioCallback callback) override;
    void stop() override;
    AudioStatus status() const override;
    bool outputLost() const noexcept override;
    void resetXruns() override;
    bool supportsControlPanel() const override { return true; }
    bool openControlPanel(void* parentHwnd = nullptr) override;
    bool consumeResetRequest() override;
    void setOwnerWindow(void* hwnd) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
#endif

} // namespace lab::audio
