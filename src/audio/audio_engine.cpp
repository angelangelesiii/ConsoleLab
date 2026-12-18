// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/audio_engine.hpp"
#include "audio/asio_backend.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <unordered_set>
#include <utility>

namespace lab::audio {
namespace {

int64_t secondsToFrames(double seconds, unsigned sampleRate) noexcept {
    if (!std::isfinite(seconds) || seconds <= 0.0 || sampleRate == 0) {
        return 0;
    }
    return static_cast<int64_t>(std::llround(seconds * static_cast<double>(sampleRate)));
}

} // namespace

AudioEngine::AudioEngine(std::unique_ptr<AudioBackend> backend, size_t conversionBudget)
    : backend_(backend ? std::move(backend) : createDefaultAudioBackend()),
      conversionBudget_(conversionBudget) {}

AudioEngine::~AudioEngine() {
    stop();
}

bool AudioEngine::openOutput(const std::string& deviceId, unsigned sampleRate,
                             unsigned bufferSize, int outputPairIndex) {
    fallbackWarning_.clear();
    audioProcessingEnabled_.store(false, std::memory_order_release);

    auto callback = [this](float* outL, float* outR, size_t frames) {
        if (!audioProcessingEnabled_.load(std::memory_order_acquire)) {
            if (outL != nullptr && frames > 0) {
                std::fill_n(outL, frames, 0.0f);
            }
            if (outR != nullptr && frames > 0) {
                std::fill_n(outR, frames, 0.0f);
            }
            return;
        }
        audioBlockCount_.fetch_add(1, std::memory_order_relaxed);
        engine_.process(outL, outR, frames);
    };

    // An empty ID denotes a deliberate System Default request. Never retry a
    // rejected device on a different endpoint while a session might be playing.
    return backend_->start(deviceId, sampleRate, bufferSize, outputPairIndex, callback);
}

void AudioEngine::joinResampleJob(bool harvestIfMatching) {
    if (!resampleFuture_.valid()) {
        return;
    }
    ResampleJobResult result = resampleFuture_.get();
    if (harvestIfMatching && result.jobGen == resampleJobGen_ &&
        result.sampleRate == activeSampleRate_) {
        for (auto& [key, resampled] : result.clips) {
            auto it = resampleCache_.find(key);
            if (it != resampleCache_.end() && !it->second.sourceToken.expired()) {
                it->second.failed = !resampled;
                if (!resampled)
                    fallbackWarning_ = result.error;
                it->second.converted = std::move(resampled);
            }
        }
    }
}

size_t AudioEngine::conversionSpace() const noexcept {
    size_t remaining = conversionBudget_;
    for (const auto& [id, entry] : resampleCache_) {
        if (entry.converted)
            remaining -= std::min(remaining, entry.converted->memoryBytes());
    }
    return remaining;
}

void AudioEngine::publishSessionAndPatch(
    const Layout& patchLayout,
    std::vector<std::pair<const DecodedAudio*, std::shared_ptr<const DecodedAudio>>>* missingOut,
    bool allowSyncResample) {
    // Retain only current-session conversions. Other snapshots own their own readers.
    std::unordered_set<const DecodedAudio*> needed;
    for (const auto& track : lastSession_.tracks)
        for (const auto& clip : track.clips)
            if (clip.audio && clip.audio->targetSampleRate != activeSampleRate_)
                needed.insert(clip.audio.get());
    std::erase_if(resampleCache_, [&](const auto& item) {
        return !needed.contains(item.first) || item.second.sourceToken.expired();
    });
    size_t remaining = conversionSpace();

    auto sessionSnap = std::make_shared<dsp::AudioSessionSnapshot>();
    sessionSnap->sampleRate = static_cast<double>(activeSampleRate_);

    std::unordered_map<TrackId, int> trackIdToIndex;
    int64_t maxClipEndFrame = 0;

    for (const auto& track : lastSession_.tracks) {
        dsp::AudioTrackRef tr;
        tr.id = track.id;
        tr.channels = track.channels;
        tr.linearGain = std::pow(10.0f, track.gain / 20.0f);
        tr.active = track.on;

        bool hasDecodedClip = false;
        for (const auto& clip : track.clips) {
            if (!clip.audio) {
                continue;
            }
            const auto& srcAudio = clip.audio;
            hasDecodedClip = true;

            std::shared_ptr<const DecodedAudio> reader;
            if (srcAudio->targetSampleRate == activeSampleRate_) {
                reader = srcAudio;
            } else {
                auto& entry = resampleCache_[srcAudio.get()];
                if (entry.sourceToken.lock().get() != srcAudio.get()) {
                    entry.sourceToken = srcAudio;
                    entry.converted.reset();
                    entry.failed = false;
                }

                if (entry.converted || entry.failed) {
                    reader = entry.converted;
                } else if (missingOut != nullptr) {
                    const bool alreadyQueued = std::any_of(
                        missingOut->begin(), missingOut->end(),
                        [&](const auto& item) { return item.first == srcAudio.get(); });
                    if (!alreadyQueued) {
                        missingOut->emplace_back(srcAudio.get(), srcAudio);
                    }
                } else if (allowSyncResample) {
                    try {
                        auto resampled = resampleDecodedAudio(*srcAudio, activeSampleRate_, remaining);
                        remaining -= resampled->memoryBytes();
                        entry.converted = resampled;
                        reader = std::move(resampled);
                    } catch (const std::exception& e) {
                        entry.failed = true;
                        const std::string warn =
                            std::string("Audio resample failed: ") + e.what();
                        if (fallbackWarning_.empty()) {
                            fallbackWarning_ = warn;
                        } else if (fallbackWarning_.find(warn) == std::string::npos) {
                            fallbackWarning_ += "; " + warn;
                        }
                    }
                }
            }

            if (reader) {
                const int64_t startFrame = secondsToFrames(clip.start, activeSampleRate_);
                const int64_t offsetFrame = std::clamp(
                    secondsToFrames(clip.sourceOffset, activeSampleRate_), int64_t(0),
                    reader->totalFrames());
                const int64_t availFrames = std::max<int64_t>(0, reader->totalFrames() - offsetFrame);
                const int64_t scaledLen = secondsToFrames(clip.length, activeSampleRate_);
                const int64_t lengthFrames =
                    std::min(availFrames, std::max<int64_t>(0, scaledLen));
                if (lengthFrames > 0) {
                    tr.clips.push_back(
                        dsp::AudioClipRef{startFrame, lengthFrames, reader, offsetFrame});
                    maxClipEndFrame = std::max(maxClipEndFrame, startFrame + lengthFrames);
                }
            }
        }

        if (hasDecodedClip) {
            const int idx = static_cast<int>(sessionSnap->tracks.size());
            trackIdToIndex.emplace(tr.id, idx);
            sessionSnap->tracks.push_back(std::move(tr));
        }
    }

    const int64_t sessionDurFrames = secondsToFrames(lastSession_.durationSec, activeSampleRate_);
    sessionSnap->durationFrames = std::max(maxClipEndFrame, sessionDurFrames);

    auto patchSnap = std::make_shared<dsp::PatchSnapshot>();
    patchSnap->stripIds.reserve(patchLayout.strips.size());
    patchSnap->strips.resize(patchLayout.strips.size());

    auto resolveSocket = [&](const std::string& socketId) -> dsp::ResolvedFeed {
        dsp::ResolvedFeed feed{};
        const SourceId sid = lastPatchBay_.at(socketId);
        if (!lastPatchBay_.cables.contains(sid)) {
            return feed;
        }
        const auto srcIt = lastRegistry_.sources.find(sid);
        if (srcIt == lastRegistry_.sources.end() || srcIt->second.hidden) {
            return feed;
        }
        feed.connected = true;
        if (sid.live()) {
            return feed;
        }
        const auto trkIt = trackIdToIndex.find(sid.track);
        if (trkIt == trackIdToIndex.end()) {
            return feed;
        }
        const auto& tr = sessionSnap->tracks[static_cast<size_t>(trkIt->second)];
        if (sid.channel >= tr.channels) {
            return feed;
        }
        const Properties& p = srcIt->second.properties;
        feed.trackIndex = trkIt->second;
        feed.channel = sid.channel;
        feed.sourceScale = std::pow(10.0f, (p.dbu - 4.0f) / 20.0f);
        feed.requiresPhantom = p.requiresPhantom;
        feed.balancedXlr = (p.balanced && p.connector == Connector::Xlr);
        return feed;
    };

    for (size_t i = 0; i < patchLayout.strips.size(); ++i) {
        const auto& strip = patchLayout.strips[i];
        patchSnap->stripIds.push_back(strip.id);
        patchSnap->strips[i].xlr = resolveSocket(strip.id + ".xlr");
        patchSnap->strips[i].line = resolveSocket(strip.id + ".line");
        if (strip.stereo) {
            patchSnap->strips[i].right = resolveSocket(strip.id + ".right");
        }
    }

    engine_.setSessionAndPatch(std::move(sessionSnap), std::move(patchSnap));
}

void AudioEngine::kickOffAsyncResample(
    std::vector<std::pair<const DecodedAudio*, std::shared_ptr<const DecodedAudio>>> missing) {
    if (missing.empty()) {
        return;
    }
    const uint64_t jobGen = ++resampleJobGen_;
    const unsigned targetRate = activeSampleRate_;
    resampleFuture_ = std::async(
        std::launch::async,
        [jobGen, targetRate, remaining = conversionSpace(), sources = std::move(missing)]()
            mutable -> ResampleJobResult {
            ResampleJobResult res;
            res.jobGen = jobGen;
            res.sampleRate = targetRate;
            res.clips.reserve(sources.size());
            for (const auto& [key, src] : sources) {
                if (!src) {
                    continue;
                }
                try {
                    auto resampled = resampleDecodedAudio(*src, targetRate, remaining);
                    remaining -= resampled->memoryBytes();
                    res.clips.emplace_back(key, std::move(resampled));
                } catch (const std::exception& e) {
                    res.error = std::string("Audio resample failed: ") + e.what();
                    res.clips.emplace_back(key, nullptr);
                }
            }
            return res;
        });
}

bool AudioEngine::start(const Spec& spec, const Layout& layout, const Values& values,
                        const std::string& deviceId, unsigned bufferSize) {
    joinResampleJob(false);
    backend_->stop();

    spec_ = spec;
    layout_ = layout;
    values_ = values;
    hasTopology_ = true;
    if (!hasSession_) {
        lastPatchLayout_ = layout;
    }

    const bool opened = openOutput(deviceId, 0, bufferSize, 0);
    selectionRequired_ = !opened;
    const AudioStatus st = backend_->status();

    resampleCache_.clear();
    activeSampleRate_ = (opened && st.sampleRate > 0) ? st.sampleRate : 48000u;
    activeBufferSize_ = (opened && st.bufferSize > 0) ? st.bufferSize
                                                      : (bufferSize > 0 ? bufferSize : 256u);

    activeGraph_ = dsp::compileGraph(spec_, layout_, values_,
                                     static_cast<double>(activeSampleRate_), activeBufferSize_);
    auditionTarget_ = reconcileAudition(auditionTarget_, spec_);
    engine_.prepare(activeGraph_, static_cast<double>(activeSampleRate_), activeBufferSize_);
    engine_.setAudition(auditionTarget_);
    engine_.setOutputGainDb(outputGainDb_);
    engine_.setLimiterEnabled(limiterEnabled_);

    if (hasSession_) {
        std::vector<std::pair<const DecodedAudio*, std::shared_ptr<const DecodedAudio>>> missing;
        publishSessionAndPatch(lastPatchLayout_, &missing);
        if (!missing.empty()) {
            kickOffAsyncResample(std::move(missing));
        }
    }

    if (opened) {
        audioProcessingEnabled_.store(true, std::memory_order_release);
    }
    return opened;
}

void AudioEngine::stop() {
    audioProcessingEnabled_.store(false, std::memory_order_release);
    joinResampleJob(false);
    backend_->stop();
    fallbackWarning_.clear();
}

bool AudioEngine::reconfigureDevice(const std::string& deviceId, unsigned bufferSize) {
    AudioSettingsConfig cfg;
    cfg.driver = backend_->driverName();
    cfg.deviceId = deviceId;
    cfg.sampleRate = 0;
    cfg.bufferSize = bufferSize;
    cfg.outputPairIndex = 0;
    cfg.outputGainDb = outputGainDb_;
    cfg.limiterEnabled = limiterEnabled_;
    return reconfigureAudio(cfg, Change::SelectDevice);
}

std::optional<double> AudioEngine::pollOutputLoss() {
    if (!audioProcessingEnabled_.load(std::memory_order_acquire) || !backend_->outputLost()) {
        return std::nullopt;
    }
    audioProcessingEnabled_.store(false, std::memory_order_release);
    backend_->stop();
    engine_.setTestTone(false);
    selectionRequired_ = true;
    const auto frame = engine_.readTelemetry().playheadFrame;
    transportPlaying_ = false;
    transportDoSeek_ = true;
    transportSeekSec_ = static_cast<double>(frame) / activeSampleRate_;
    return transportSeekSec_;
}

bool AudioEngine::reconfigureAudio(const AudioSettingsConfig& config, Change change) {
    // A settings event can arrive between the loss notification and the next UI tick.
    pollOutputLoss();
    audioProcessingEnabled_.store(false, std::memory_order_release);
    backend_->stop();

    if (!config.driver.empty()) {
        if (auto* multi = dynamic_cast<MultiDriverBackend*>(backend_.get())) {
            if (!multi->selectDriver(config.driver)) {
                selectionRequired_ = true;
                return false;
            }
        }
    }
    // Changing driver while offline updates the enumeration, but opens no device.
    if (selectionRequired_ && change != Change::SelectDevice) {
        return false;
    }
    joinResampleJob(true);

    const unsigned prevSampleRate = activeSampleRate_;
    const uint64_t processedBlocks = audioBlockCount_.load(std::memory_order_acquire);
    const dsp::TelemetryFrame tel = engine_.readTelemetry();
    const bool useTelemetryState = (processedBlocks > blockCountAtTransport_);
    const bool wasPlaying = !selectionRequired_ && (useTelemetryState ? tel.playing : transportPlaying_);
    const double resumeSec =
        useTelemetryState
            ? static_cast<double>(tel.playheadFrame) / static_cast<double>(prevSampleRate)
            : (transportDoSeek_
                   ? transportSeekSec_
                   : static_cast<double>(tel.playheadFrame) / static_cast<double>(prevSampleRate));
    const bool hadSeek = transportDoSeek_ || (resumeSec > 0.0);

    if (!openOutput(config.deviceId, config.sampleRate, config.bufferSize, config.outputPairIndex)) {
        selectionRequired_ = true;
        engine_.setTestTone(false);
        return false;
    }

    const AudioStatus st = backend_->status();
    const unsigned newSampleRate = (st.sampleRate > 0) ? st.sampleRate : 48000u;
    const unsigned newBufferSize =
        (st.bufferSize > 0) ? st.bufferSize : (config.bufferSize > 0 ? config.bufferSize : 256u);

    setOutputGainDb(config.outputGainDb);
    setLimiterEnabled(config.limiterEnabled);

    // Reset fades, queued commands and limiter history before unmuting a new output.
    if (selectionRequired_ || newSampleRate != prevSampleRate ||
        newBufferSize != activeBufferSize_ || !engine_.isPrepared()) {
        if (newSampleRate != prevSampleRate)
            resampleCache_.clear();
        activeSampleRate_ = newSampleRate;
        activeBufferSize_ = newBufferSize;

        if (hasTopology_) {
            activeGraph_ = dsp::compileGraph(
                spec_, layout_, values_, static_cast<double>(activeSampleRate_), activeBufferSize_);
            auditionTarget_ = reconcileAudition(auditionTarget_, spec_);
            engine_.prepare(activeGraph_, static_cast<double>(activeSampleRate_),
                            activeBufferSize_);
            engine_.setAudition(auditionTarget_);
            engine_.setOutputGainDb(outputGainDb_);
            engine_.setLimiterEnabled(limiterEnabled_);

            if (wasPlaying || hadSeek || transportLooping_) {
                sendTransport(wasPlaying, resumeSec, hadSeek, transportLooping_,
                              transportLoopInSec_, transportLoopOutSec_);
            }
        }

        if (hasSession_) {
            std::vector<std::pair<const DecodedAudio*, std::shared_ptr<const DecodedAudio>>>
                missing;
            publishSessionAndPatch(lastPatchLayout_, &missing);
            if (!missing.empty()) {
                kickOffAsyncResample(std::move(missing));
            }
        }
    } else {
        activeBufferSize_ = newBufferSize;
    }

    selectionRequired_ = false;
    audioProcessingEnabled_.store(true, std::memory_order_release);
    return true;
}

std::vector<std::string> AudioEngine::availableDrivers() const {
    if (const auto* multi = dynamic_cast<const MultiDriverBackend*>(backend_.get())) {
        return multi->availableDrivers();
    }
    return {backend_->driverName()};
}

bool AudioEngine::openControlPanel(void* parentHwnd) {
    return backend_->openControlPanel(parentHwnd);
}

void AudioEngine::setOwnerWindow(void* hwnd) {
    backend_->setOwnerWindow(hwnd);
}

bool AudioEngine::consumeBackendResetRequest() {
    return backend_->consumeResetRequest();
}

void AudioEngine::setTestTone(bool on) {
    engine_.setTestTone(on);
}

bool AudioEngine::testToneEnabled() const {
    return engine_.testToneEnabled();
}

std::vector<AudioDeviceInfo> AudioEngine::outputDevices() const {
    return backend_->enumerateOutputDevices();
}

AudioStatus AudioEngine::status() const {
    AudioStatus st = backend_->status();
    if (st.error.empty() && !fallbackWarning_.empty()) {
        st.error = fallbackWarning_;
    }
    return st;
}

void AudioEngine::resetXruns() {
    backend_->resetXruns();
}

void AudioEngine::syncTopology(const Spec& spec, const Layout& layout, const Values& values) {
    engine_.reclaimRetired();
    spec_ = spec;
    layout_ = layout;
    values_ = values;
    hasTopology_ = true;

    auto nextGraph = dsp::compileGraph(spec_, layout_, values_,
                                       static_cast<double>(activeSampleRate_), activeBufferSize_);
    activeGraph_ = nextGraph;
    auditionTarget_ = reconcileAudition(auditionTarget_, spec_);
    engine_.swapGraph(std::move(nextGraph));
    engine_.setAudition(auditionTarget_);
}

void AudioEngine::setControl(const std::string& id, float value) {
    values_[id] = value;
    if (activeGraph_) {
        const int idx = activeGraph_->findParam(id);
        if (idx >= 0) {
            engine_.setParam(static_cast<uint32_t>(idx), value);
        }
    }
}

void AudioEngine::syncAllControls(const Values& values) {
    values_ = values;
    if (!activeGraph_) {
        return;
    }
    for (uint32_t idx = 0; idx < static_cast<uint32_t>(activeGraph_->paramIds.size()); ++idx) {
        const auto it = values_.find(activeGraph_->paramIds[idx]);
        if (it != values_.end()) {
            engine_.setParam(idx, it->second);
        }
    }
}

void AudioEngine::syncSessionAndPatch(const Session& session, const SourceRegistry& registry,
                                      const PatchBay& patchBay, const Layout& layout,
                                      bool allowSyncResample) {
    engine_.reclaimRetired();
    if (allowSyncResample) {
        joinResampleJob(true);
        ++resampleJobGen_;
    }

    // Copy only lightweight audio references (never deep-copy waveform Envelope vectors).
    CachedSession cached;
    cached.durationSec = session.duration();
    cached.tracks.reserve(session.tracks.size());
    for (const auto& track : session.tracks) {
        CachedTrack ct;
        ct.id = track.id;
        ct.gain = track.gain;
        ct.on = track.on;
        ct.channels = track.channels;
        ct.clips.reserve(track.clips.size());
        for (const auto& clip : track.clips) {
            if (!clip.audio) {
                continue;
            }
            ct.clips.push_back(CachedClip{
                clip.start,
                clip.length,
                clip.sourceOffset,
                std::static_pointer_cast<const DecodedAudio>(clip.audio),
            });
        }
        cached.tracks.push_back(std::move(ct));
    }

    lastSession_ = std::move(cached);
    lastRegistry_ = registry;
    lastPatchBay_ = patchBay;
    lastPatchLayout_ = layout;
    hasSession_ = true;

    if (allowSyncResample) {
        publishSessionAndPatch(lastPatchLayout_, nullptr, true);
    } else {
        std::vector<std::pair<const DecodedAudio*, std::shared_ptr<const DecodedAudio>>> missing;
        publishSessionAndPatch(lastPatchLayout_, &missing, false);
        if (!missing.empty() && !resampleFuture_.valid()) {
            kickOffAsyncResample(std::move(missing));
        }
    }
}

void AudioEngine::sendTransport(bool playing, double seekSeconds, bool doSeek, bool looping,
                                double loopIn, double loopOut) {
    transportPlaying_ = playing;
    transportLooping_ = looping;
    if (doSeek) {
        transportSeekSec_ = std::max(0.0, seekSeconds);
    }
    transportDoSeek_ = doSeek;
    transportLoopInSec_ = std::max(0.0, loopIn);
    transportLoopOutSec_ = std::max(transportLoopInSec_, loopOut);
    blockCountAtTransport_ = audioBlockCount_.load(std::memory_order_acquire);

    const int64_t seekFrame = secondsToFrames(seekSeconds, activeSampleRate_);
    const int64_t inFrame = secondsToFrames(loopIn, activeSampleRate_);
    const int64_t outFrame = secondsToFrames(loopOut, activeSampleRate_);
    engine_.setTransport(playing, seekFrame, doSeek, looping, inFrame, outFrame);
}

void AudioEngine::setAudition(AuditionTarget target) {
    if (hasTopology_) {
        target = reconcileAudition(target, spec_);
    }
    auditionTarget_ = target;
    engine_.setAudition(target);
}

AuditionTarget AudioEngine::audition() const {
    return auditionTarget_;
}

void AudioEngine::setOutputGainDb(float db) {
    outputGainDb_ = std::isfinite(db) ? std::clamp(db, -96.0f, 18.0f) : 0.0f;
    engine_.setOutputGainDb(outputGainDb_);
}

float AudioEngine::outputGainDb() const {
    return outputGainDb_;
}

void AudioEngine::setLimiterEnabled(bool on) {
    limiterEnabled_ = on;
    engine_.setLimiterEnabled(on);
}

bool AudioEngine::limiterEnabled() const {
    return limiterEnabled_;
}

void AudioEngine::clearClip() {
    engine_.clearClip();
    lastTelemetry_.outputClipped = false;
}

dsp::TelemetryFrame AudioEngine::pollTelemetry() {
    engine_.reclaimRetired();

    if (resampleFuture_.valid() &&
        resampleFuture_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        joinResampleJob(true);
        if (hasSession_) {
            // An edit may have added another source while the worker was busy.
            decltype(ResampleJobResult::clips) pending;
            publishSessionAndPatch(lastPatchLayout_, &pending, false);
            kickOffAsyncResample(std::move(pending));
        }
    }

    lastTelemetry_ = engine_.readTelemetry();
    return lastTelemetry_;
}

Snapshot AudioEngine::toUiSnapshot(const Spec& spec, const Layout& layout, const TapTempo& tempo,
                                   double time) const {
    Snapshot out;
    auto& lamps = out.lamps;
    lamps["fx.beat"] = tempo.lamp(spec, values_, time);

    for (size_t i = 0; i < layout.strips.size(); ++i) {
        const std::string& id = layout.strips[i].id;
        const float sig =
            (i < lastTelemetry_.stripCount) ? lastTelemetry_.stripSig[i] : 0.0f;
        lamps[id + ".sig"] = sig;
        lamps[id + ".gr"] = i < lastTelemetry_.stripCount
                                  ? std::clamp(lastTelemetry_.reductionDb[i] / 6.f, 0.f, 1.f)
                                  : 0.f;
    }

    for (int a = 0; a < spec.aux; ++a) {
        const std::string aid = auxName(a);
        const float sig = (static_cast<size_t>(a) < lastTelemetry_.auxCount)
                              ? lastTelemetry_.auxSig[static_cast<size_t>(a)]
                              : 0.0f;
        lamps[aid + ".sig"] = sig;
        lamps[aid + ".l"] = sig;
        lamps[aid + ".r"] = sig;
    }

    for (size_t g = 0; g < spec.groups.size(); ++g) {
        const std::string gid = "sub" + spec.groups[g];
        const float l = (g < lastTelemetry_.groupCount) ? lastTelemetry_.subL[g] : 0.0f;
        const float r = (g < lastTelemetry_.groupCount) ? lastTelemetry_.subR[g] : 0.0f;
        lamps[gid + ".sig"] = std::max(l, r);
        lamps[gid + ".l"] = l;
        lamps[gid + ".r"] = r;
    }

    lamps["fx.sig"] = lastTelemetry_.fxSig;
    lamps["fx.l"] = lastTelemetry_.fxSig;
    lamps["fx.r"] = lastTelemetry_.fxSig;

    lamps["return.sig"] = std::max(lastTelemetry_.returnL, lastTelemetry_.returnR);
    lamps["return.l"] = lastTelemetry_.returnL;
    lamps["return.r"] = lastTelemetry_.returnR;

    lamps["main.sig"] = std::max(lastTelemetry_.mainL, lastTelemetry_.mainR);
    lamps["main.l"] = lastTelemetry_.mainL;
    lamps["main.r"] = lastTelemetry_.mainR;

    lamps["L"] = lastTelemetry_.monitorL;
    lamps["R"] = lastTelemetry_.monitorR;
    out.listening = lastTelemetry_.pflActive;
    out.afl = lastTelemetry_.aflActive;
    out.monitor = lastTelemetry_.monitor;
    out.monitorPeaks = lastTelemetry_.monitorPeaks;

    lamps["room.l"] = lastTelemetry_.roomL;
    lamps["room.r"] = lastTelemetry_.roomR;
    lamps["room"] = std::max(lastTelemetry_.roomL, lastTelemetry_.roomR);

    lamps["phones.l"] = lastTelemetry_.phonesL;
    lamps["phones.r"] = lastTelemetry_.phonesR;
    lamps["phones"] = std::max(lastTelemetry_.phonesL, lastTelemetry_.phonesR);

    return out;
}

SourceLevels AudioEngine::toSourceLevels() const {
    SourceLevels levels;
    const size_t count = std::min(lastTelemetry_.sourceCount, dsp::TelemetryFrame::maxSources);
    for (size_t i = 0; i < count; ++i) {
        levels[lastTelemetry_.sourceIds[i]] = lastTelemetry_.sourcePeaks[i];
    }
    return levels;
}

bool AudioEngine::isResampling() const noexcept {
    return resampleFuture_.valid();
}

} // namespace lab::audio
