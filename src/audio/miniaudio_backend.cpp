// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/audio_backend.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <utility>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

#include <miniaudio.h>

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace lab::audio {
namespace {

constexpr size_t kMinScratchFrames = 4096;

std::string encodeDeviceId(const ma_device_id& id) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(&id);
    size_t len = sizeof(ma_device_id);
    while (len > 1 && bytes[len - 1] == 0) {
        --len;
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(3 + len * 2);
    encoded += "ma:";
    for (size_t i = 0; i < len; ++i) {
        encoded.push_back(kHex[(bytes[i] >> 4) & 0x0f]);
        encoded.push_back(kHex[bytes[i] & 0x0f]);
    }
    return encoded;
}

std::string formatMaError(const char* prefix, ma_result res) {
    const char* desc = ma_result_description(res);
    return std::string(prefix) + ": " + (desc != nullptr ? desc : "unknown miniaudio error");
}

} // namespace

struct MiniaudioBackend::Impl {
    mutable std::mutex mutex;
    ma_context context{};
    bool contextInitialized = false;
    ma_device device{};
    bool deviceInitialized = false;

    std::vector<float> scratchL;
    std::vector<float> scratchR;
    AudioCallback callback;
    detail::OutputLiveness output;

    std::atomic<unsigned> activeSampleRate{48000};
    std::atomic<uint64_t> xrunCount{0};
    AudioStatus status{};

    ~Impl() {
        std::lock_guard<std::mutex> lock(mutex);
        stopLocked();
        if (contextInitialized) {
            ma_context_uninit(&context);
            contextInitialized = false;
        }
    }

    bool ensureContextLocked(std::string& errorOut) {
        if (contextInitialized) {
            return true;
        }
        const ma_result res = ma_context_init(nullptr, 0, nullptr, &context);
        if (res != MA_SUCCESS) {
            errorOut = formatMaError("Failed to initialize audio context", res);
            return false;
        }
        contextInitialized = true;
        return true;
    }

    std::string driverNameLocked() const {
#if defined(_WIN32)
        return "WASAPI";
#elif defined(__APPLE__)
        return "CoreAudio";
#else
        if (contextInitialized) {
            if (const char* name = ma_get_backend_name(context.backend); name && *name) {
                return name;
            }
        }
        return "ALSA";
#endif
    }

    void stopLocked() {
        output.disarm();
        if (deviceInitialized) {
            ma_device_stop(&device);
            ma_device_uninit(&device);
            deviceInitialized = false;
        }
        callback = {};
        status.running = false;
    }

    static void notificationCallback(const ma_device_notification* notification) noexcept {
        switch (notification->type) {
        case ma_device_notification_type_stopped:
        case ma_device_notification_type_rerouted:
        case ma_device_notification_type_interruption_began:
            static_cast<Impl*>(notification->pDevice->pUserData)->output.markLost();
            break;
        default:
            break;
        }
    }

    // Real-time audio callback: zero heap allocations, zero locks, zero I/O or logging.
    static void dataCallback(ma_device* pDevice, void* pOutput, const void* /*pInput*/,
                             ma_uint32 frameCount) {
        auto* impl = static_cast<Impl*>(pDevice != nullptr ? pDevice->pUserData : nullptr);
        if (pOutput == nullptr || frameCount == 0) {
            return;
        }

        float* out = static_cast<float*>(pOutput);
        const size_t totalFrames = static_cast<size_t>(frameCount);
        const auto t0 = std::chrono::steady_clock::now();
        if (impl == nullptr || !impl->output.callbackArrived(t0)) {
            std::fill_n(out, totalFrames * 2, 0.0f);
            return;
        }

        const size_t scratchCap = impl->scratchL.size();
        size_t offset = 0;
        while (offset < totalFrames) {
            const size_t chunk = std::min(scratchCap, totalFrames - offset);
            float* bufL = impl->scratchL.data();
            float* bufR = impl->scratchR.data();
            impl->callback(bufL, bufR, chunk);
            float* dst = out + offset * 2;
            for (size_t i = 0; i < chunk; ++i) {
                dst[i * 2] = bufL[i];
                dst[i * 2 + 1] = bufR[i];
            }
            offset += chunk;
        }
        if (!impl->output.active()) {
            std::fill_n(out, totalFrames * 2, 0.0f);
        }
        const auto t1 = std::chrono::steady_clock::now();

        const unsigned sr = impl->activeSampleRate.load(std::memory_order_relaxed);
        if (sr > 0) {
            const double elapsedNs =
                std::chrono::duration<double, std::nano>(t1 - t0).count();
            const double periodNs =
                (static_cast<double>(totalFrames) / static_cast<double>(sr)) * 1.0e9;
            if (elapsedNs > periodNs) {
                impl->xrunCount.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
};

MiniaudioBackend::MiniaudioBackend() : impl_(std::make_unique<Impl>()) {
    impl_->status.driverName = driverName();
    impl_->status.outputPairs = {{0, "Output 1 + 2"}};
    impl_->status.supportedSampleRates = {44100u, 48000u, 88200u, 96000u};
    impl_->status.supportedBufferSizes = {64u, 128u, 256u, 512u, 1024u};
}

MiniaudioBackend::~MiniaudioBackend() = default;

std::string MiniaudioBackend::driverName() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->driverNameLocked();
}

std::vector<AudioDeviceInfo> MiniaudioBackend::enumerateOutputDevices() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    std::string err;
    if (!impl_->ensureContextLocked(err)) {
        return {};
    }

    ma_device_info* playbackInfos = nullptr;
    ma_uint32 playbackCount = 0;
    const ma_result res =
        ma_context_get_devices(&impl_->context, &playbackInfos, &playbackCount, nullptr, nullptr);
    if (res != MA_SUCCESS || playbackInfos == nullptr) {
        return {};
    }

    std::vector<AudioDeviceInfo> devices;
    devices.reserve(playbackCount);
    for (ma_uint32 i = 0; i < playbackCount; ++i) {
        AudioDeviceInfo info;
        info.id = encodeDeviceId(playbackInfos[i].id);
        info.name = playbackInfos[i].name;
        info.isDefault = (playbackInfos[i].isDefault != MA_FALSE);
        devices.push_back(std::move(info));
    }
    return devices;
}

bool MiniaudioBackend::start(const std::string& deviceId, unsigned sampleRate, unsigned bufferSize,
                             int outputPairIndex, AudioCallback callback) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->stopLocked();
    impl_->status.error.clear();
    impl_->status.driverName = impl_->driverNameLocked();
    impl_->status.deviceId = deviceId;
    impl_->status.deviceName.clear();
    impl_->status.outputPairIndex = 0;
    impl_->status.supportsControlPanel = false;
    impl_->status.outputPairs = {{0, "Output 1 + 2"}};
    impl_->status.supportedSampleRates = {44100u, 48000u, 88200u, 96000u};
    impl_->status.supportedBufferSizes = {64u, 128u, 256u, 512u, 1024u};
    (void)outputPairIndex;

    if (!callback) {
        impl_->status.error = "Audio callback must not be null";
        return false;
    }

    std::string ctxError;
    if (!impl_->ensureContextLocked(ctxError)) {
        impl_->status.error = std::move(ctxError);
        return false;
    }

    ma_device_id targetDeviceId{};
    const ma_device_id* pDeviceId = nullptr;
    std::string resolvedName;

    // An explicit endpoint prevents miniaudio's default-device migration in Core Audio
    // and marks the playback stream as immovable in PulseAudio.
    const auto backend = impl_->context.backend;
    const bool pinDefault = backend == ma_backend_wasapi || backend == ma_backend_coreaudio ||
                            backend == ma_backend_pulseaudio;
    if (!deviceId.empty() || pinDefault) {
        ma_device_info* playbackInfos = nullptr;
        ma_uint32 playbackCount = 0;
        const ma_result enumRes = ma_context_get_devices(&impl_->context, &playbackInfos,
                                                         &playbackCount, nullptr, nullptr);
        if (enumRes != MA_SUCCESS) {
            impl_->status.error = formatMaError("Failed to enumerate playback devices", enumRes);
            return false;
        }
        for (ma_uint32 i = 0; i < playbackCount; ++i) {
            const bool matches = deviceId.empty() ? playbackInfos[i].isDefault != MA_FALSE
                                                  : encodeDeviceId(playbackInfos[i].id) == deviceId;
            if (matches) {
                targetDeviceId = playbackInfos[i].id;
                pDeviceId = &targetDeviceId;
                resolvedName = playbackInfos[i].name;
                break;
            }
        }
        if (pDeviceId == nullptr) {
            impl_->status.error = deviceId.empty() ? "No system default audio output device"
                                                   : "Audio output device not found: " + deviceId;
            return false;
        }
    }

    const unsigned reqBufferSize = (bufferSize > 0) ? bufferSize : 256u;
    const size_t initialScratchCap = std::max<size_t>(kMinScratchFrames, reqBufferSize);
    impl_->scratchL.assign(initialScratchCap, 0.0f);
    impl_->scratchR.assign(initialScratchCap, 0.0f);

    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.sampleRate = sampleRate; // 0 = Native OS device rate; >0 requests specific sample rate.
    cfg.periodSizeInFrames = reqBufferSize;
    cfg.playback.pDeviceID = pDeviceId;
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = 2;
    cfg.dataCallback = &Impl::dataCallback;
    cfg.notificationCallback = &Impl::notificationCallback;
    cfg.wasapi.noAutoStreamRouting = MA_TRUE;
    cfg.pUserData = impl_.get();

    impl_->callback = std::move(callback);

    ma_result initRes = ma_device_init(&impl_->context, &cfg, &impl_->device);
    if (initRes != MA_SUCCESS && sampleRate > 0) {
        cfg.sampleRate = 0;
        initRes = ma_device_init(&impl_->context, &cfg, &impl_->device);
    }
    if (initRes != MA_SUCCESS) {
        impl_->callback = {};
        impl_->status.error = formatMaError("Failed to open audio output device", initRes);
        return false;
    }
    impl_->deviceInitialized = true;

    const unsigned actualSampleRate =
        (impl_->device.sampleRate > 0) ? static_cast<unsigned>(impl_->device.sampleRate) : 48000u;
    impl_->activeSampleRate.store(actualSampleRate, std::memory_order_release);

    const size_t devicePeriodCap = static_cast<size_t>(
        std::max(impl_->device.playback.intermediaryBufferCap,
                 impl_->device.playback.internalPeriodSizeInFrames));
    const size_t requiredScratch = std::max(initialScratchCap, devicePeriodCap);
    if (requiredScratch > impl_->scratchL.size()) {
        impl_->scratchL.assign(requiredScratch, 0.0f);
        impl_->scratchR.assign(requiredScratch, 0.0f);
    }

    const unsigned periodFrames =
        std::max(reqBufferSize, impl_->device.playback.internalPeriodSizeInFrames);
    const unsigned nativeRate = impl_->device.playback.internalSampleRate;
    const unsigned timeoutRate = nativeRate > 0 ? std::min(nativeRate, actualSampleRate)
                                                : actualSampleRate;
    impl_->output.arm(periodFrames, timeoutRate);
    const ma_result startRes = ma_device_start(&impl_->device);
    if (startRes != MA_SUCCESS) {
        impl_->stopLocked();
        impl_->status.error = formatMaError("Failed to start audio output device", startRes);
        return false;
    }

    impl_->status.running = true;
    impl_->status.deviceId = deviceId;
    if (impl_->device.playback.name[0] != '\0') {
        impl_->status.deviceName = impl_->device.playback.name;
    } else if (!resolvedName.empty()) {
        impl_->status.deviceName = resolvedName;
    } else {
        impl_->status.deviceName = "System Default";
    }
    impl_->status.sampleRate = actualSampleRate;
    impl_->status.bufferSize = reqBufferSize;
    impl_->status.driverName = impl_->driverNameLocked();
    impl_->status.outputPairIndex = 0;
    impl_->status.outputPairs = {{0, impl_->status.deviceName + " 1 + 2"}};
    impl_->status.inputChannels.clear();
    ma_device_info* captureInfos = nullptr;
    ma_uint32 captureCount = 0;
    if (ma_context_get_devices(&impl_->context, nullptr, nullptr, &captureInfos, &captureCount) ==
            MA_SUCCESS &&
        captureInfos != nullptr) {
        for (ma_uint32 i = 0; i < captureCount; ++i) {
            impl_->status.inputChannels.push_back({static_cast<int>(i), captureInfos[i].name});
        }
    }
    impl_->status.error.clear();
    return true;
}

void MiniaudioBackend::stop() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->stopLocked();
}

AudioStatus MiniaudioBackend::status() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    AudioStatus out = impl_->status;
    if (impl_->deviceInitialized) {
        out.running = (ma_device_is_started(&impl_->device) != MA_FALSE);
        if (!out.running) {
            impl_->output.markLost();
        }
    }
    if (outputLost()) {
        out.running = false;
        out.error = "Audio output disconnected";
    }
    out.xrunCount = impl_->xrunCount.load(std::memory_order_relaxed);
    return out;
}

bool MiniaudioBackend::outputLost() const noexcept {
    return impl_->output.lost();
}

void MiniaudioBackend::resetXruns() {
    impl_->xrunCount.store(0, std::memory_order_relaxed);
}

MultiDriverBackend::MultiDriverBackend(std::vector<std::unique_ptr<AudioBackend>> drivers)
    : drivers_(std::move(drivers)) {}

MultiDriverBackend::~MultiDriverBackend() {
    stop();
}

AudioBackend* MultiDriverBackend::active() const {
    if (drivers_.empty() || activeIndex_ >= drivers_.size()) {
        return nullptr;
    }
    return drivers_[activeIndex_].get();
}

std::vector<std::string> MultiDriverBackend::availableDrivers() const {
    std::vector<std::string> names;
    names.reserve(drivers_.size());
    for (const auto& d : drivers_) {
        if (d) {
            names.push_back(d->driverName());
        }
    }
    return names;
}

bool MultiDriverBackend::selectDriver(const std::string& name) {
    for (size_t i = 0; i < drivers_.size(); ++i) {
        if (drivers_[i] && drivers_[i]->driverName() == name) {
            if (i != activeIndex_) {
                if (auto* cur = active()) {
                    cur->stop();
                }
                activeIndex_ = i;
            }
            return true;
        }
    }
    return false;
}

std::string MultiDriverBackend::activeDriverName() const {
    auto* cur = active();
    return cur ? cur->driverName() : std::string{};
}

std::vector<AudioDeviceInfo> MultiDriverBackend::enumerateOutputDevices() const {
    auto* cur = active();
    return cur ? cur->enumerateOutputDevices() : std::vector<AudioDeviceInfo>{};
}

bool MultiDriverBackend::start(const std::string& deviceId, unsigned sampleRate,
                               unsigned bufferSize, int outputPairIndex, AudioCallback callback) {
    auto* cur = active();
    return cur ? cur->start(deviceId, sampleRate, bufferSize, outputPairIndex, std::move(callback))
               : false;
}

void MultiDriverBackend::stop() {
    if (auto* cur = active()) {
        cur->stop();
    }
}

AudioStatus MultiDriverBackend::status() const {
    auto* cur = active();
    return cur ? cur->status() : AudioStatus{};
}

bool MultiDriverBackend::outputLost() const noexcept {
    const auto* cur = active();
    return cur != nullptr && cur->outputLost();
}

void MultiDriverBackend::resetXruns() {
    if (auto* cur = active()) {
        cur->resetXruns();
    }
}

bool MultiDriverBackend::supportsControlPanel() const {
    auto* cur = active();
    return cur ? cur->supportsControlPanel() : false;
}

bool MultiDriverBackend::openControlPanel(void* parentHwnd) {
    auto* cur = active();
    return cur ? cur->openControlPanel(parentHwnd) : false;
}

bool MultiDriverBackend::consumeResetRequest() {
    auto* cur = active();
    return cur ? cur->consumeResetRequest() : false;
}

void MultiDriverBackend::setOwnerWindow(void* hwnd) {
    for (const auto& d : drivers_) {
        if (d) {
            d->setOwnerWindow(hwnd);
        }
    }
}

} // namespace lab::audio
