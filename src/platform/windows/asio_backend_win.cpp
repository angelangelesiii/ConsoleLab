// SPDX-License-Identifier: GPL-3.0-or-later
// ASIO is a trademark and software of Steinberg Media Technologies GmbH.
#include "audio/asio_backend.hpp"

#if defined(_WIN32) && defined(CONSOLE_HAS_ASIO)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "iasiodrv.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include "audio/asio_formats.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace lab::audio {
namespace {

struct AsioRegistryEntry {
    std::string clsidStr;
    std::string description;
    CLSID clsid{};
};

std::string wideToUtf8(const wchar_t* wstr) {
    if (wstr == nullptr || *wstr == L'\0') {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) {
        return {};
    }
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

bool readRegStringW(HKEY key, const wchar_t* valueName, std::wstring& out) {
    DWORD type = 0;
    DWORD bytes = 0;
    if (RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t)) {
        return false;
    }
    std::wstring buf(bytes / sizeof(wchar_t) + 1, L'\0');
    if (RegQueryValueExW(key, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()),
                         &bytes) != ERROR_SUCCESS) {
        return false;
    }
    buf.resize(wcslen(buf.c_str()));
    out = std::move(buf);
    return !out.empty();
}

bool equalsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::vector<AsioRegistryEntry> queryAsioRegistry() {
    std::vector<AsioRegistryEntry> entries;
    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_READ | KEY_WOW64_64KEY,
                      &root) != ERROR_SUCCESS) {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_READ, &root) !=
            ERROR_SUCCESS) {
            return entries;
        }
    }

    DWORD index = 0;
    wchar_t subkeyName[256];
    for (;;) {
        DWORD nameLen = static_cast<DWORD>(std::size(subkeyName));
        const LONG rc = RegEnumKeyExW(root, index++, subkeyName, &nameLen, nullptr, nullptr,
                                      nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (rc != ERROR_SUCCESS) {
            continue;
        }
        HKEY sub = nullptr;
        if (RegOpenKeyExW(root, subkeyName, 0, KEY_READ, &sub) != ERROR_SUCCESS) {
            continue;
        }
        std::wstring clsidW;
        std::wstring descW;
        const bool hasClsid = readRegStringW(sub, L"CLSID", clsidW);
        if (!readRegStringW(sub, L"Description", descW)) {
            descW = subkeyName;
        }
        RegCloseKey(sub);

        if (!hasClsid) {
            continue;
        }
        CLSID clsid{};
        if (FAILED(CLSIDFromString(clsidW.c_str(), &clsid))) {
            continue;
        }
        AsioRegistryEntry e;
        e.clsidStr = wideToUtf8(clsidW.c_str());
        e.description = wideToUtf8(descW.c_str());
        e.clsid = clsid;
        if (!e.clsidStr.empty() && !e.description.empty()) {
            entries.push_back(std::move(e));
        }
    }

    RegCloseKey(root);
    std::sort(entries.begin(), entries.end(), [](const AsioRegistryEntry& a,
                                                 const AsioRegistryEntry& b) {
        const size_t n = std::min(a.description.size(), b.description.size());
        for (size_t i = 0; i < n; ++i) {
            const int ca = std::tolower(static_cast<unsigned char>(a.description[i]));
            const int cb = std::tolower(static_cast<unsigned char>(b.description[i]));
            if (ca != cb) {
                return ca < cb;
            }
        }
        return a.description.size() < b.description.size();
    });
    return entries;
}

bool isSupportedAsioSampleType(ASIOSampleType type) noexcept {
    switch (type) {
    case ASIOSTInt32LSB:
    case ASIOSTInt24LSB:
    case ASIOSTInt16LSB:
    case ASIOSTFloat32LSB:
    case ASIOSTFloat64LSB:
    case ASIOSTInt32LSB24:
    case ASIOSTInt32LSB20:
    case ASIOSTInt32LSB18:
    case ASIOSTInt32LSB16:
        return true;
    default:
        return false;
    }
}

std::string safeAsioString(const char* buf, size_t maxLen) {
    if (buf == nullptr) {
        return {};
    }
    size_t len = 0;
    while (len < maxLen && buf[len] != '\0') {
        ++len;
    }
    return std::string(buf, len);
}

void writeAsioChannelBuffer(ASIOSampleType type, const float* src, void* dst,
                            size_t frames) noexcept {
    if (dst == nullptr || frames == 0) {
        return;
    }
    switch (type) {
    case ASIOSTInt32LSB:
        asio_fmt::writeFloatToInt32LSB(src, dst, frames);
        break;
    case ASIOSTInt24LSB:
        asio_fmt::writeFloatToInt24LSB(src, dst, frames);
        break;
    case ASIOSTInt16LSB:
        asio_fmt::writeFloatToInt16LSB(src, dst, frames);
        break;
    case ASIOSTFloat32LSB:
        asio_fmt::writeFloatToFloat32LSB(src, dst, frames);
        break;
    case ASIOSTFloat64LSB: {
        auto* out = static_cast<double*>(dst);
        for (size_t i = 0; i < frames; ++i) {
            out[i] = static_cast<double>(asio_fmt::clampUnit(src[i]));
        }
        break;
    }
    case ASIOSTInt32LSB24: {
        auto* out = static_cast<int32_t*>(dst);
        for (size_t i = 0; i < frames; ++i) {
            out[i] = static_cast<int32_t>(
                std::llround(static_cast<double>(asio_fmt::clampUnit(src[i])) * 8388607.0));
        }
        break;
    }
    case ASIOSTInt32LSB20: {
        auto* out = static_cast<int32_t*>(dst);
        for (size_t i = 0; i < frames; ++i) {
            out[i] = static_cast<int32_t>(
                std::llround(static_cast<double>(asio_fmt::clampUnit(src[i])) * 524287.0));
        }
        break;
    }
    case ASIOSTInt32LSB18: {
        auto* out = static_cast<int32_t*>(dst);
        for (size_t i = 0; i < frames; ++i) {
            out[i] = static_cast<int32_t>(
                std::llround(static_cast<double>(asio_fmt::clampUnit(src[i])) * 131071.0));
        }
        break;
    }
    case ASIOSTInt32LSB16: {
        auto* out = static_cast<int32_t*>(dst);
        for (size_t i = 0; i < frames; ++i) {
            out[i] = static_cast<int32_t>(
                std::llround(static_cast<double>(asio_fmt::clampUnit(src[i])) * 32767.0));
        }
        break;
    }
    default:
        // Unsupported formats are rejected during start() before createBuffers().
        break;
    }
}

bool isValidAsioBufferSize(long size, long minSz, long maxSz, long prefSz, long gran) {
    if (size <= 0 || size < minSz || size > maxSz) {
        return false;
    }
    if (minSz == maxSz) {
        return size == minSz;
    }
    if (gran == 0) {
        return size == prefSz;
    }
    if (gran == -1) {
        // Power-of-two steps starting from minSz.
        for (long v = minSz; v > 0 && v <= maxSz; v *= 2) {
            if (v == size) {
                return true;
            }
            if (v > maxSz / 2) {
                break;
            }
        }
        return size == prefSz;
    }
    if (gran > 0) {
        return ((size - minSz) % gran) == 0;
    }
    return size == prefSz;
}

} // namespace

struct AsioBackend::Impl {
    mutable std::mutex driverMutex;
    mutable std::mutex statusMutex;
    AudioStatus status;

    IASIO* driver = nullptr;
    HWND ownerHwnd = nullptr;
    bool comOwned = false;
    bool buffersCreated = false;
    bool postOutput = false;

    std::array<ASIOBufferInfo, 2> bufferInfos{};
    std::array<ASIOSampleType, 2> channelTypes{ASIOSTInt32LSB, ASIOSTInt32LSB};
    long activeBufferCount = 0;
    size_t bufferSize = 256;

    // Pre-allocated audio scratch buffers (never resized in RT callbacks).
    std::vector<float> scratchL;
    std::vector<float> scratchR;
    AudioCallback callback;

    enum class ResetState { none, requested, consumed };
    static_assert(std::atomic<ResetState>::is_always_lock_free);
    detail::OutputLiveness output;
    std::atomic<ResetState> reset{ResetState::none};
    std::atomic<uint64_t> xruns{0};

    ASIOCallbacks callbacks{};

    void requestReset() noexcept {
        if (output.active()) {
            auto expected = ResetState::none;
            reset.compare_exchange_strong(expected, ResetState::requested,
                                          std::memory_order_acq_rel);
        }
    }

    void processBufferSwitch(long doubleBufferIndex) noexcept {
        if (output.stopped()) {
            return;
        }
        if (doubleBufferIndex < 0 || doubleBufferIndex > 1 || bufferSize == 0) {
            return;
        }

        const bool deliver = output.callbackArrived(detail::OutputLiveness::Clock::now()) &&
                             reset.load(std::memory_order_acquire) == ResetState::none;
        if (deliver) {
            callback(scratchL.data(), scratchR.data(), bufferSize);
        }
        if (!deliver || !output.active() ||
            reset.load(std::memory_order_acquire) != ResetState::none) {
            std::fill_n(scratchL.data(), bufferSize, 0.0f);
            std::fill_n(scratchR.data(), bufferSize, 0.0f);
        }

        if (activeBufferCount >= 1) {
            writeAsioChannelBuffer(channelTypes[0], scratchL.data(),
                                   bufferInfos[0].buffers[doubleBufferIndex], bufferSize);
        }
        if (activeBufferCount >= 2) {
            writeAsioChannelBuffer(channelTypes[1], scratchR.data(),
                                   bufferInfos[1].buffers[doubleBufferIndex], bufferSize);
        }

        if (postOutput && driver != nullptr) {
            const auto result = driver->outputReady();
            if (result == ASE_HWMalfunction || result == ASE_NotPresent) {
                output.markLost();
            }
        }
    }
    static inline std::atomic<Impl*> activeImpl{nullptr};

    static void bufferSwitchCb(long doubleBufferIndex, ASIOBool /*directProcess*/) {
        if (auto* impl = activeImpl.load(std::memory_order_acquire)) {
            impl->processBufferSwitch(doubleBufferIndex);
        }
    }

    static ASIOTime* bufferSwitchTimeInfoCb(ASIOTime* params, long doubleBufferIndex,
                                            ASIOBool /*directProcess*/) {
        if (auto* impl = activeImpl.load(std::memory_order_acquire)) {
            impl->processBufferSwitch(doubleBufferIndex);
        }
        return params;
    }

    static void sampleRateDidChangeCb(ASIOSampleRate sRate) {
        if (auto* impl = activeImpl.load(std::memory_order_acquire)) {
            // The ASIO SDK uses a zero rate for lost external clock or unknown rate.
            if (!std::isfinite(sRate) || sRate <= 0.0) {
                impl->output.markLost();
            } else {
                impl->requestReset();
            }
        }
    }

    static long asioMessageCb(long selector, long value, void* /*message*/, double* /*opt*/) {
        auto* impl = activeImpl.load(std::memory_order_acquire);
        switch (selector) {
        case kAsioSelectorSupported:
            switch (value) {
            case kAsioEngineVersion:
            case kAsioResetRequest:
            case kAsioResyncRequest:
            case kAsioLatenciesChanged:
            case kAsioSupportsTimeInfo:
            case kAsioOverload:
                return 1L;
            default:
                return 0L;
            }
        case kAsioEngineVersion:
            return 2L;
        case kAsioSupportsTimeInfo:
            return 1L;
        case kAsioResetRequest:
            if (impl) {
                impl->requestReset();
            }
            return 1L;
        case kAsioResyncRequest:
        case kAsioOverload:
            if (impl) {
                impl->xruns.fetch_add(1, std::memory_order_relaxed);
            }
            return 1L;
        case kAsioLatenciesChanged:
            return 1L;
        default:
            return 0L;
        }
    }
};

AsioBackend::AsioBackend() : impl_(std::make_unique<Impl>()) {
    impl_->status.driverName = "ASIO";
    impl_->status.supportsControlPanel = true;
    impl_->status.supportedSampleRates = {44100u, 48000u, 88200u, 96000u};
    impl_->status.supportedBufferSizes = {64u, 128u, 256u, 512u, 1024u};
}

AsioBackend::~AsioBackend() {
    stop();
}

std::vector<AudioDeviceInfo> AsioBackend::enumerateOutputDevices() const {
    const auto entries = queryAsioRegistry();
    std::vector<AudioDeviceInfo> out;
    out.reserve(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        AudioDeviceInfo info;
        info.id = entries[i].clsidStr;
        info.name = entries[i].description;
        info.isDefault = (i == 0);
        out.push_back(std::move(info));
    }
    return out;
}

bool AsioBackend::start(const std::string& deviceId, unsigned sampleRate, unsigned bufferSize,
                        int outputPairIndex, AudioCallback callback) {
    std::lock_guard<std::mutex> driverLock(impl_->driverMutex);
    auto stopLocked = [&]() {
        impl_->output.disarm();
        if (impl_->driver != nullptr) {
            (void)impl_->driver->stop();
            if (impl_->buffersCreated) {
                (void)impl_->driver->disposeBuffers();
                impl_->buffersCreated = false;
            }
        }
        AsioBackend::Impl* self = impl_.get();
        Impl::activeImpl.compare_exchange_strong(self, nullptr, std::memory_order_acq_rel);
        if (impl_->driver != nullptr) {
            impl_->driver->Release();
            impl_->driver = nullptr;
        }
        if (impl_->comOwned) {
            CoUninitialize();
            impl_->comOwned = false;
        }
        impl_->activeBufferCount = 0;
        impl_->postOutput = false;
        impl_->callback = nullptr;
        impl_->reset.store(Impl::ResetState::none, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(impl_->statusMutex);
        impl_->status.running = false;
        impl_->status.driverName = "ASIO";
        impl_->status.supportsControlPanel = true;
    };
    stopLocked();

    auto setError = [&](const std::string& msg) -> bool {
        std::lock_guard<std::mutex> lock(impl_->statusMutex);
        impl_->status.running = false;
        impl_->status.driverName = "ASIO";
        impl_->status.supportsControlPanel = true;
        impl_->status.error = msg;
        return false;
    };

    if (!callback) {
        return setError("Audio callback must not be null");
    }

    const auto entries = queryAsioRegistry();
    if (entries.empty()) {
        return setError("No ASIO drivers installed on this system");
    }

    std::vector<const AsioRegistryEntry*> candidates;
    if (deviceId.empty()) {
        candidates.reserve(entries.size());
        for (const auto& e : entries) {
            candidates.push_back(&e);
        }
    } else {
        for (const auto& e : entries) {
            if (equalsIgnoreCase(e.clsidStr, deviceId) ||
                equalsIgnoreCase(e.description, deviceId)) {
                candidates.push_back(&e);
                break;
            }
        }
    }
    if (candidates.empty()) {
        return setError("ASIO driver not found: " + deviceId);
    }

    std::string lastError;
    for (const AsioRegistryEntry* chosen : candidates) {
        const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        impl_->comOwned = (comHr == S_OK || comHr == S_FALSE);

        IASIO* drv = nullptr;
        const HRESULT createHr = CoCreateInstance(chosen->clsid, nullptr, CLSCTX_INPROC_SERVER,
                                                  chosen->clsid, reinterpret_cast<void**>(&drv));
        if (FAILED(createHr) || drv == nullptr) {
            if (impl_->comOwned) {
                CoUninitialize();
                impl_->comOwned = false;
            }
            lastError = "Failed to create ASIO driver instance (" + chosen->description + ")";
            continue;
        }
        impl_->driver = drv;

        auto failCandidate = [&](const std::string& msg) {
            lastError = msg;
            stopLocked();
        };

        HWND sysHandle = impl_->ownerHwnd != nullptr ? impl_->ownerHwnd : GetDesktopWindow();
        if (drv->init(sysHandle) != ASIOTrue) {
            char errBuf[128]{};
            drv->getErrorMessage(errBuf);
            const std::string drvMsg = safeAsioString(errBuf, sizeof(errBuf));
            failCandidate(drvMsg.empty() ? ("ASIO init failed for " + chosen->description) : drvMsg);
            continue;
        }

        long numIn = 0;
        long numOut = 0;
        if (drv->getChannels(&numIn, &numOut) != ASE_OK || numOut <= 0) {
            failCandidate("ASIO driver reported no output channels (" + chosen->description + ")");
            continue;
        }

        std::vector<std::string> outNames;
        outNames.reserve(static_cast<size_t>(numOut));
        for (long c = 0; c < numOut; ++c) {
            ASIOChannelInfo ci{};
            ci.channel = c;
            ci.isInput = ASIOFalse;
            if (drv->getChannelInfo(&ci) == ASE_OK) {
                outNames.push_back(safeAsioString(ci.name, sizeof(ci.name)));
            } else {
                outNames.push_back("Out " + std::to_string(c + 1));
            }
        }
        const auto outputPairs = buildStereoChannelPairs(outNames);

        std::vector<InputChannelInfo> inputChannels;
        if (numIn > 0) {
            inputChannels.reserve(static_cast<size_t>(numIn));
            for (long c = 0; c < numIn; ++c) {
                ASIOChannelInfo ci{};
                ci.channel = c;
                ci.isInput = ASIOTrue;
                InputChannelInfo info;
                info.index = static_cast<int>(c);
                if (drv->getChannelInfo(&ci) == ASE_OK) {
                    info.name = safeAsioString(ci.name, sizeof(ci.name));
                }
                if (info.name.empty()) {
                    info.name = "In " + std::to_string(c + 1);
                }
                inputChannels.push_back(std::move(info));
            }
        }

        long minSz = 64;
        long maxSz = 2048;
        long prefSz = 256;
        long gran = -1;
        if (drv->getBufferSize(&minSz, &maxSz, &prefSz, &gran) != ASE_OK || prefSz <= 0) {
            failCandidate("Failed to query ASIO buffer sizes (" + chosen->description + ")");
            continue;
        }

        std::vector<unsigned> supportedBufs;
        for (long cand : {64L, 128L, 256L, 512L, 1024L, 2048L}) {
            if (isValidAsioBufferSize(cand, minSz, maxSz, prefSz, gran)) {
                supportedBufs.push_back(static_cast<unsigned>(cand));
            }
        }
        if (std::find(supportedBufs.begin(), supportedBufs.end(), static_cast<unsigned>(prefSz)) ==
            supportedBufs.end()) {
            supportedBufs.push_back(static_cast<unsigned>(prefSz));
        }
        std::sort(supportedBufs.begin(), supportedBufs.end());

        long chosenBuf = prefSz;
        if (bufferSize > 0) {
            const long req = static_cast<long>(bufferSize);
            if (isValidAsioBufferSize(req, minSz, maxSz, prefSz, gran)) {
                chosenBuf = req;
            } else if (!supportedBufs.empty()) {
                unsigned best = supportedBufs.front();
                long bestDiff = std::abs(static_cast<long>(best) - req);
                for (unsigned cand : supportedBufs) {
                    const long diff = std::abs(static_cast<long>(cand) - req);
                    if (diff < bestDiff) {
                        bestDiff = diff;
                        best = cand;
                    }
                }
                chosenBuf = static_cast<long>(best);
            }
        }

        std::vector<unsigned> supportedRates;
        for (unsigned r : {44100u, 48000u, 88200u, 96000u}) {
            if (drv->canSampleRate(static_cast<ASIOSampleRate>(r)) == ASE_OK) {
                supportedRates.push_back(r);
            }
        }
        if (sampleRate > 0 &&
            drv->canSampleRate(static_cast<ASIOSampleRate>(sampleRate)) == ASE_OK) {
            (void)drv->setSampleRate(static_cast<ASIOSampleRate>(sampleRate));
        }
        ASIOSampleRate actualRateD = 0.0;
        if (drv->getSampleRate(&actualRateD) != ASE_OK || actualRateD <= 0.0) {
            actualRateD = (sampleRate > 0) ? static_cast<ASIOSampleRate>(sampleRate) : 48000.0;
        }
        const unsigned actualRate = static_cast<unsigned>(std::llround(actualRateD));
        if (supportedRates.empty()) {
            supportedRates.push_back(actualRate);
        }

        const int maxPair = std::max(0, static_cast<int>(outputPairs.size()) - 1);
        const int clampedPair = std::clamp(outputPairIndex, 0, maxPair);
        const long chL = static_cast<long>(clampedPair) * 2;
        const bool hasStereo = (chL + 1 < numOut);

        impl_->activeBufferCount = hasStereo ? 2 : 1;
        impl_->bufferInfos[0] = {};
        impl_->bufferInfos[0].isInput = ASIOFalse;
        impl_->bufferInfos[0].channelNum = chL;
        if (hasStereo) {
            impl_->bufferInfos[1] = {};
            impl_->bufferInfos[1].isInput = ASIOFalse;
            impl_->bufferInfos[1].channelNum = chL + 1;
        }

        bool formatSupported = true;
        for (long i = 0; i < impl_->activeBufferCount; ++i) {
            ASIOChannelInfo ci{};
            ci.channel = impl_->bufferInfos[static_cast<size_t>(i)].channelNum;
            ci.isInput = ASIOFalse;
            if (drv->getChannelInfo(&ci) == ASE_OK) {
                if (!isSupportedAsioSampleType(ci.type)) {
                    formatSupported = false;
                    break;
                }
                impl_->channelTypes[static_cast<size_t>(i)] = ci.type;
            } else {
                impl_->channelTypes[static_cast<size_t>(i)] = ASIOSTInt32LSB;
            }
        }
        if (!formatSupported) {
            failCandidate("Unsupported ASIO sample format (" + chosen->description + ")");
            continue;
        }

        impl_->bufferSize = static_cast<size_t>(chosenBuf);
        impl_->scratchL.assign(impl_->bufferSize, 0.0f);
        impl_->scratchR.assign(impl_->bufferSize, 0.0f);
        impl_->callback = callback;
        impl_->xruns.store(0, std::memory_order_relaxed);

        impl_->callbacks.bufferSwitch = &Impl::bufferSwitchCb;
        impl_->callbacks.sampleRateDidChange = &Impl::sampleRateDidChangeCb;
        impl_->callbacks.asioMessage = &Impl::asioMessageCb;
        impl_->callbacks.bufferSwitchTimeInfo = &Impl::bufferSwitchTimeInfoCb;

        AsioBackend::Impl* expectedNull = nullptr;
        if (!Impl::activeImpl.compare_exchange_strong(expectedNull, impl_.get(),
                                                      std::memory_order_acq_rel)) {
            failCandidate("Another ASIO stream is already active");
            break;
        }

        if (drv->createBuffers(impl_->bufferInfos.data(), impl_->activeBufferCount, chosenBuf,
                               &impl_->callbacks) != ASE_OK) {
            failCandidate("Failed to create ASIO audio buffers (" + chosen->description + ")");
            continue;
        }
        impl_->buffersCreated = true;
        impl_->postOutput = (drv->outputReady() == ASE_OK);

        impl_->output.arm(static_cast<unsigned>(chosenBuf), actualRate);
        if (drv->start() != ASE_OK) {
            failCandidate("Failed to start ASIO audio stream (" + chosen->description + ")");
            continue;
        }

        {
            std::lock_guard<std::mutex> lock(impl_->statusMutex);
            impl_->status.running = true;
            impl_->status.driverName = "ASIO";
            impl_->status.deviceId = chosen->clsidStr;
            impl_->status.deviceName = chosen->description;
            impl_->status.sampleRate = actualRate;
            impl_->status.bufferSize = static_cast<unsigned>(chosenBuf);
            impl_->status.outputPairIndex = clampedPair;
            impl_->status.supportsControlPanel = true;
            impl_->status.outputPairs = outputPairs;
            impl_->status.inputChannels = std::move(inputChannels);
            impl_->status.supportedSampleRates = std::move(supportedRates);
            impl_->status.supportedBufferSizes = std::move(supportedBufs);
            impl_->status.xrunCount = 0;
            impl_->status.error.clear();
        }
        return true;
    }

    return setError(lastError.empty() ? "No working ASIO device available" : lastError);
}

void AsioBackend::stop() {
    if (!impl_) {
        return;
    }
    std::lock_guard<std::mutex> driverLock(impl_->driverMutex);
    impl_->output.disarm();

    if (impl_->driver != nullptr) {
        (void)impl_->driver->stop();
        if (impl_->buffersCreated) {
            (void)impl_->driver->disposeBuffers();
            impl_->buffersCreated = false;
        }
    }

    AsioBackend::Impl* self = impl_.get();
    Impl::activeImpl.compare_exchange_strong(self, nullptr, std::memory_order_acq_rel);

    if (impl_->driver != nullptr) {
        impl_->driver->Release();
        impl_->driver = nullptr;
    }

    if (impl_->comOwned) {
        CoUninitialize();
        impl_->comOwned = false;
    }

    impl_->activeBufferCount = 0;
    impl_->postOutput = false;
    impl_->callback = nullptr;
    impl_->reset.store(Impl::ResetState::none, std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(impl_->statusMutex);
    impl_->status.running = false;
    impl_->status.driverName = "ASIO";
    impl_->status.supportsControlPanel = true;
}

AudioStatus AsioBackend::status() const {
    std::lock_guard<std::mutex> lock(impl_->statusMutex);
    AudioStatus st = impl_->status;
    if (outputLost()) {
        st.running = false;
        st.error = "ASIO audio output disconnected";
    }
    st.xrunCount = impl_->xruns.load(std::memory_order_relaxed);
    return st;
}

bool AsioBackend::outputLost() const noexcept {
    return impl_->output.lost();
}

void AsioBackend::resetXruns() {
    impl_->xruns.store(0, std::memory_order_relaxed);
}

bool AsioBackend::openControlPanel(void* /*parentHwnd*/) {
    std::lock_guard<std::mutex> driverLock(impl_->driverMutex);
    if (impl_->driver == nullptr) {
        return false;
    }
    return impl_->driver->controlPanel() == ASE_OK;
}

bool AsioBackend::consumeResetRequest() {
    if (outputLost()) {
        return false;
    }
    auto expected = Impl::ResetState::requested;
    return impl_->reset.compare_exchange_strong(expected, Impl::ResetState::consumed,
                                                std::memory_order_acq_rel);
}

void AsioBackend::setOwnerWindow(void* hwnd) {
    std::lock_guard<std::mutex> driverLock(impl_->driverMutex);
    impl_->ownerHwnd = static_cast<HWND>(hwnd);
}

} // namespace lab::audio

#endif // defined(_WIN32) && defined(CONSOLE_HAS_ASIO)
