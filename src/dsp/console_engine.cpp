// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/console_engine.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace lab::dsp {
namespace {

constexpr float kHalfPi = 1.57079632679489661923f;

inline uint32_t packAudition(AuditionTarget t) noexcept {
    return static_cast<uint32_t>(t.bus) | (static_cast<uint32_t>(t.legs) << 16);
}

inline AuditionTarget unpackAudition(uint32_t v) noexcept {
    return AuditionTarget{static_cast<AuditionBus>(v & 0xffffu),
                          static_cast<AuditionLegs>((v >> 16) & 0xffffu)};
}

inline float faderTaper(float v) noexcept {
    const float c = std::clamp(v, 0.0f, 1.0f);
    return (c <= 0.0f) ? 0.0f : std::pow(10.0f, lab::db(c) / 20.0f);
}

inline float sendTaper(float v) noexcept {
    const float c = std::clamp(v, 0.0f, 1.0f);
    return (c <= 0.0f) ? 0.0f : lab::sendGain(c);
}

inline float monTaper(float v) noexcept {
    const float c = std::clamp(v, 0.0f, 1.0f);
    return 3.162278f * c * std::sqrt(c);
}

inline float micTaper(float v) noexcept {
    return std::pow(10.0f, lab::preampGainDb(v, true) / 20.0f);
}

inline float lineTaper(float v) noexcept {
    return std::pow(10.0f, lab::preampGainDb(v, false) / 20.0f);
}

inline float panLeft(float v) noexcept { return std::cos(v * kHalfPi); }
inline float panRight(float v) noexcept { return std::sin(v * kHalfPi); }

inline float paramAt(ConsoleGraph& g, int idx, float fallback, size_t skipCount) noexcept {
    if (idx < 0 || static_cast<size_t>(idx) >= g.paramSmoothers.size()) {
        return fallback;
    }
    auto& p = g.paramSmoothers[static_cast<size_t>(idx)];
    if (p.current() == p.target()) {
        p.skip(skipCount);
        return p.target();
    }
    return p.next();
}

inline bool paramSettled(const ConsoleGraph& g, int idx) noexcept {
    if (idx < 0 || static_cast<size_t>(idx) >= g.paramSmoothers.size()) {
        return true;
    }
    const auto& p = g.paramSmoothers[static_cast<size_t>(idx)];
    return p.current() == p.target();
}

inline float paramNext(ConsoleGraph& g, int idx, float fallback) noexcept {
    if (idx < 0 || static_cast<size_t>(idx) >= g.paramSmoothers.size()) {
        return fallback;
    }
    return g.paramSmoothers[static_cast<size_t>(idx)].next();
}

inline float paramSettledVal(ConsoleGraph& g, int idx, float fallback, size_t n) noexcept {
    if (idx < 0 || static_cast<size_t>(idx) >= g.paramSmoothers.size()) {
        return fallback;
    }
    auto& p = g.paramSmoothers[static_cast<size_t>(idx)];
    p.skip(n);
    return p.target();
}

// Recheck only strips that received an edit or are still moving. The patch,
// input signal, filter histories and meters remain live on every sub-block.
void refreshStrip(ConsoleGraph& g, const StripIndices& si, StripState& st,
                  size_t auxCount, size_t groupCount, size_t n) noexcept {
    const ChannelControls controls{g.target(si.cut) > .5f, g.target(si.comp),
                                   g.target(si.low, .5f), g.target(si.mid, .5f),
                                   g.target(si.freq, .5f), g.target(si.high, .5f)};
    if (st.channel.changed(controls))
        st.channel.configure(controls, si.freq < 0 ? 2500.f : g.spec.frequency(controls.freq));

    if (st.micMix.active() || st.padGain.active() || st.phantomMix.active() ||
        st.polaritySign.active() || st.muteGain.active() || st.mainAssign.active() ||
        st.pflGain.active() || !paramSettled(g, si.gain) || !paramSettled(g, si.level) ||
        !paramSettled(g, si.pan) || !paramSettled(g, si.fx))
        return;
    for (size_t grp = 0; grp < groupCount; ++grp)
        if (st.subAssign[grp].active())
            return;
    for (size_t a = 0; a < auxCount; ++a)
        if (st.auxPreMix[a].active() || !paramSettled(g, si.aux[a]))
            return;

    const float gain = paramSettledVal(g, si.gain, lab::lineGainUnityPos, n);
    const float pan = paramSettledVal(g, si.pan, .5f, n);
    st.mic.at(gain, micTaper);
    st.line.at(gain, lineTaper);
    st.panLeft.at(pan, panLeft);
    st.panRight.at(pan, panRight);
    st.level.at(paramSettledVal(g, si.level, 0.f, n), faderTaper);
    st.fx.at(paramSettledVal(g, si.fx, 0.f, n), sendTaper);
    for (size_t a = 0; a < auxCount; ++a)
        st.aux[a].at(paramSettledVal(g, si.aux[a], 0.f, n), sendTaper);
    st.settled = true;
}

// Accumulate into a cleared segment. Overlapping clips share this destination.
void mixTrackSegment(const AudioTrackRef& track, unsigned channel, int64_t frameStart, float* dst,
                     size_t count, float* clipTemp) noexcept {
    if (!track.active || track.linearGain == 0.0f || count == 0 || channel >= track.channels) {
        return;
    }
    const int64_t segEnd = frameStart + static_cast<int64_t>(count);
    for (const auto& clip : track.clips) {
        if (!clip.reader || clip.lengthFrames <= 0 || channel >= clip.reader->channels()) {
            continue;
        }
        const int64_t clipEnd = clip.startFrame + clip.lengthFrames;
        const int64_t ovStart = std::max(frameStart, clip.startFrame);
        const int64_t ovEnd = std::min(segEnd, clipEnd);
        if (ovStart >= ovEnd) {
            continue;
        }
        const size_t dstOff = static_cast<size_t>(ovStart - frameStart);
        const size_t ovCount = static_cast<size_t>(ovEnd - ovStart);
        const int64_t localFrame = clip.sourceOffsetFrame + (ovStart - clip.startFrame);
        const size_t got = clip.reader->read(channel, localFrame, clipTemp, ovCount);
        const size_t valid = std::min(got, ovCount);
        for (size_t i = 0; i < valid; ++i) {
            const float sum = dst[dstOff + i] + clipTemp[i] * track.linearGain;
            // Preserve the contributions of other clips when a sample or gain is invalid.
            if (std::isfinite(sum)) {
                dst[dstOff + i] = sum;
            }
        }
    }
}

void selectAuditionSample(AuditionTarget target, const ConsoleGraph& g, size_t k, float& outL,
                          float& outR) noexcept {
    auto legSelect = [&](float l, float r) noexcept {
        switch (target.legs) {
        case AuditionLegs::Stereo:
            outL = l;
            outR = r;
            break;
        case AuditionLegs::LeftOnly:
            outL = l;
            outR = l;
            break;
        case AuditionLegs::RightOnly:
            outL = r;
            outR = r;
            break;
        }
    };

    switch (target.bus) {
    case AuditionBus::None:
        outL = 0.0f;
        outR = 0.0f;
        break;
    case AuditionBus::Main:
        legSelect(g.mainOutL[k], g.mainOutR[k]);
        break;
    case AuditionBus::Room:
        legSelect(g.roomL[k], g.roomR[k]);
        break;
    case AuditionBus::Phones:
        outL = g.phonesL[k];
        outR = g.phonesR[k];
        break;
    case AuditionBus::SubA:
        if (!g.subs.empty()) {
            legSelect(g.subOutL[0][k], g.subOutR[0][k]);
        } else {
            outL = 0.0f;
            outR = 0.0f;
        }
        break;
    case AuditionBus::SubB:
        if (g.subs.size() > 1) {
            legSelect(g.subOutL[1][k], g.subOutR[1][k]);
        } else {
            outL = 0.0f;
            outR = 0.0f;
        }
        break;
    case AuditionBus::Aux1:
    case AuditionBus::Aux2:
    case AuditionBus::Aux3:
    case AuditionBus::Aux4: {
        const size_t auxIdx =
            (target.bus == AuditionBus::Aux1)   ? 0
            : (target.bus == AuditionBus::Aux2) ? 1
            : (target.bus == AuditionBus::Aux3) ? 2
                                                : 3;
        if (auxIdx < g.auxes.size()) {
            outL = g.auxOut[auxIdx][k];
            outR = g.auxOut[auxIdx][k];
        } else {
            outL = 0.0f;
            outR = 0.0f;
        }
        break;
    }
    case AuditionBus::Fx:
        outL = g.fxOut[k];
        outR = g.fxOut[k];
        break;
    }
}

} // namespace

ConsoleEngine::ConsoleEngine() {
    outputGain_.reset(1.0f);
    playGain_.reset(0.0f);
    tailGain_.reset(1.f);
    clearingTails_ = false;
    auditionFade_.reset(1.0f);
    const uint32_t packed = packAudition(currentAudition_);
    desiredAudition_.store(packed, std::memory_order_relaxed);
    publishedAudition_.store(packed, std::memory_order_relaxed);
}

ConsoleEngine::~ConsoleEngine() = default;

void ConsoleEngine::prepare(std::shared_ptr<ConsoleGraph> graph, double sampleRate,
                            size_t maxBlockSize) {
    sampleRate_ = std::max(1000.0, sampleRate);
    maxBlockSize_ = std::max<size_t>(1, maxBlockSize);
    fadeSamples_ =
        static_cast<size_t>(std::max<long long>(1, std::llround(sampleRate_ * 0.005)));

    graphSlot_.reset(graph);
    uiGraphGen_.store(graphSlot_.currentGen(), std::memory_order_release);
    hasPendingParam_ = false;
    pendingParam_ = {};
    paramQueue_.clear();
    transportQueue_.clear();
    auditionDirty_.store(false, std::memory_order_relaxed);

    limiter_.prepare(sampleRate_, maxBlockSize_);
    testTone_.prepare(sampleRate_);
    outputGain_.reset(requestedOutputLinear_.load(std::memory_order_relaxed));

    playheadFrame_ = 0;
    playingActive_ = false;
    requestedPlaying_ = false;
    looping_ = false;
    loopIn_ = 0;
    loopOut_ = 0;
    pendingStopSeek_ = false;
    pendingStopFrame_ = 0;
    xfadeOldFrame_ = 0;
    xfadeTotal_ = 0;
    xfadeRemaining_ = 0;
    playGain_.reset(0.0f);
    auditionPrimed_ = false;

    if (graph) {
        currentAudition_ = reconcileAudition(currentAudition_, graph->spec);
        prevAudition_ = currentAudition_;
        auditionFade_.reset(1.0f);
        const uint32_t packed = packAudition(currentAudition_);
        desiredAudition_.store(packed, std::memory_order_relaxed);
        publishedAudition_.store(packed, std::memory_order_release);
    }
    prepared_.store(true, std::memory_order_release);
}

void ConsoleEngine::swapGraph(std::shared_ptr<ConsoleGraph> nextGraph) {
    if (!nextGraph) {
        return;
    }
    const uint64_t newGen = graphSlot_.publish(std::move(nextGraph));
    uiGraphGen_.store(newGen, std::memory_order_release);
}

void ConsoleEngine::setSessionSnapshot(std::shared_ptr<const AudioSessionSnapshot> snap) {
    std::lock_guard<std::mutex> lock(uiSnapshotMutex_);
    uiSession_ = std::move(snap);
    auto combined = std::make_shared<SessionPatchSnapshot>(SessionPatchSnapshot{uiSession_, uiPatch_});
    sessionPatchSlot_.publish(std::move(combined));
}

void ConsoleEngine::setPatchSnapshot(std::shared_ptr<const PatchSnapshot> snap) {
    std::lock_guard<std::mutex> lock(uiSnapshotMutex_);
    uiPatch_ = std::move(snap);
    auto combined = std::make_shared<SessionPatchSnapshot>(SessionPatchSnapshot{uiSession_, uiPatch_});
    sessionPatchSlot_.publish(std::move(combined));
}

void ConsoleEngine::setSessionAndPatch(std::shared_ptr<const AudioSessionSnapshot> session,
                                       std::shared_ptr<const PatchSnapshot> patch) {
    std::lock_guard<std::mutex> lock(uiSnapshotMutex_);
    uiSession_ = std::move(session);
    uiPatch_ = std::move(patch);
    auto combined = std::make_shared<SessionPatchSnapshot>(SessionPatchSnapshot{uiSession_, uiPatch_});
    sessionPatchSlot_.publish(std::move(combined));
}

void ConsoleEngine::setParam(uint32_t paramIndex, float value) noexcept {
    paramQueue_.push(ParamCmd{uiGraphGen_.load(std::memory_order_acquire), paramIndex, value});
}

void ConsoleEngine::setAudition(AuditionTarget target) noexcept {
    desiredAudition_.store(packAudition(target), std::memory_order_release);
    auditionDirty_.store(true, std::memory_order_release);
}

AuditionTarget ConsoleEngine::audition() const noexcept {
    return unpackAudition(publishedAudition_.load(std::memory_order_acquire));
}

void ConsoleEngine::setOutputGainDb(float db) noexcept {
    float linear = 0.0f;
    if (std::isfinite(db) && db > -96.0f) {
        const float clamped = std::min(db, 18.0f);
        linear = std::pow(10.0f, clamped / 20.0f);
    }
    requestedOutputLinear_.store(linear, std::memory_order_relaxed);
}

void ConsoleEngine::setLimiterEnabled(bool on) noexcept {
    limiter_.setEnabled(on);
}

void ConsoleEngine::setTestTone(bool on) noexcept {
    testTone_.setEnabled(on);
}

bool ConsoleEngine::testToneEnabled() const noexcept {
    return testTone_.enabled();
}

void ConsoleEngine::clearClip() noexcept {
    outputClipLatched_.store(false, std::memory_order_relaxed);
}

void ConsoleEngine::setTransport(bool playing, int64_t seekFrame, bool doSeek, bool looping,
                                 int64_t loopIn, int64_t loopOut) noexcept {
    transportQueue_.push(TransportCmd{playing, seekFrame, doSeek, looping, loopIn, loopOut});
}

void ConsoleEngine::reclaimRetired() {
    graphSlot_.reclaim();
    sessionPatchSlot_.reclaim();
}

TelemetryFrame ConsoleEngine::readTelemetry() const noexcept {
    std::lock_guard<std::mutex> lock(telemetryReadMutex_);
    const uint8_t cur = telemetryState_.load(std::memory_order_acquire);
    if ((cur & 0x04u) != 0u) {
        const uint8_t prev = telemetryState_.exchange(telemetryReadIdx_, std::memory_order_acq_rel);
        telemetryReadIdx_ = prev & 0x03u;
    }
    TelemetryFrame copy = telemetryBuffers_[telemetryReadIdx_];
    if ((cur & 0x04u) == 0u)
        copy.monitorPeaks = {}; // Rereading an idle frame is not another peak.
    copy.outputClipped = outputClipLatched_.load(std::memory_order_relaxed);
    return copy;
}

void ConsoleEngine::publishTelemetry() noexcept {
    auto& next = telemetryBuffers_[telemetryWriteIdx_];
    // Preserve brief transients between UI polls. The producer alone writes
    // buffers and the pending frame is immutable until the exchange below.
    const auto pending = telemetryState_.load(std::memory_order_acquire);
    if (pending & 0x04u) {
        const auto& last = telemetryBuffers_[pending & 0x03u];
        if (last.monitor == next.monitor)
            for (size_t i = 0; i < next.monitorPeaks.size(); ++i)
                next.monitorPeaks[i] = std::max(next.monitorPeaks[i], last.monitorPeaks[i]);
    }
    const uint8_t prev =
        telemetryState_.exchange(static_cast<uint8_t>(telemetryWriteIdx_ | 0x04u),
                                 std::memory_order_acq_rel);
    telemetryWriteIdx_ = prev & 0x03u;
}

void ConsoleEngine::drainCommands(ConsoleGraph* graph, uint64_t activeGraphGen,
                                  const AudioSessionSnapshot* session) noexcept {
    // 1. Drain parameter updates tagged with graph generation.
    if (graph != nullptr) {
        bool blockedFutureParam = false;
        if (hasPendingParam_) {
            if (pendingParam_.graphGen > activeGraphGen) {
                blockedFutureParam = true;
            } else {
                if (pendingParam_.graphGen == activeGraphGen) {
                    graph->applyParam(pendingParam_.index, pendingParam_.value, sampleRate_);
                }
                hasPendingParam_ = false;
            }
        }
        if (!blockedFutureParam) {
            ParamCmd cmd{};
            for (size_t i = 0; i < paramQueue_.capacity() && paramQueue_.pop(cmd); ++i) {
                if (cmd.graphGen < activeGraphGen) {
                    continue;
                }
                if (cmd.graphGen > activeGraphGen) {
                    pendingParam_ = cmd;
                    hasPendingParam_ = true;
                    break;
                }
                graph->applyParam(cmd.index, cmd.value, sampleRate_);
            }
        }
    }

    // 2. Drain audition target updates and reconcile against active topology.
    {
        AuditionTarget nextTarget = currentAudition_;
        const bool hadUpdate = auditionDirty_.exchange(false, std::memory_order_acq_rel);
        if (hadUpdate) {
            nextTarget = unpackAudition(desiredAudition_.load(std::memory_order_acquire));
        }
        if (graph != nullptr) {
            nextTarget = reconcileAudition(nextTarget, graph->spec);
        }
        if (!auditionPrimed_) {
            prevAudition_ = nextTarget;
            currentAudition_ = nextTarget;
            auditionFade_.reset(1.0f);
            auditionPrimed_ = true;
        } else if (hadUpdate || nextTarget != currentAudition_) {
            if (nextTarget != currentAudition_) {
                prevAudition_ = currentAudition_;
                currentAudition_ = nextTarget;
                auditionFade_.reset(0.0f);
                auditionFade_.setTarget(1.0f, sampleRate_, 5.0f);
            }
        }
        publishedAudition_.store(packAudition(currentAudition_), std::memory_order_release);
    }

    // 3. Drain transport commands.
    auto clampFrame = [session](int64_t f) noexcept {
        f = std::max<int64_t>(0, f);
        if (session != nullptr && session->durationFrames > 0) {
            f = std::min(f, session->durationFrames);
        }
        return f;
    };

    auto seekWithXfade = [&](int64_t target) noexcept {
        if (playingActive_) {
            if (target != playheadFrame_) {
                if (xfadeRemaining_ == 0) {
                    xfadeOldFrame_ = playheadFrame_;
                }
                xfadeTotal_ = fadeSamples_;
                xfadeRemaining_ = fadeSamples_;
                playheadFrame_ = target;
            }
        } else {
            playheadFrame_ = target;
            xfadeRemaining_ = 0;
        }
    };

    TransportCmd tcmd{};
    for (size_t i = 0; i < transportQueue_.capacity() && transportQueue_.pop(tcmd); ++i) {
        looping_ = tcmd.looping;
        loopIn_ = std::max<int64_t>(0, tcmd.loopIn);
        loopOut_ = std::max(loopIn_, tcmd.loopOut);
        const bool validLoop = looping_ && (loopOut_ > loopIn_);

        if (tcmd.playing) {
            clearingTails_ = false;
            tailGain_.setTarget(1.f, sampleRate_, 5.f);
            if (!requestedPlaying_) {
                if (tcmd.doSeek) {
                    seekWithXfade(clampFrame(tcmd.seekFrame));
                } else if (validLoop &&
                           (playheadFrame_ >= loopOut_ || playheadFrame_ < loopIn_)) {
                    seekWithXfade(loopIn_);
                } else if (session != nullptr && session->durationFrames > 0 &&
                           playheadFrame_ >= session->durationFrames) {
                    seekWithXfade(0);
                } else if (!playingActive_) {
                    xfadeRemaining_ = 0;
                }
                pendingStopSeek_ = false;
                if (!playingActive_) {
                    playGain_.reset(0.0f);
                }
                playGain_.setTarget(1.0f, sampleRate_, 5.0f);
                playingActive_ = true;
                requestedPlaying_ = true;
            } else {
                if (tcmd.doSeek) {
                    seekWithXfade(clampFrame(tcmd.seekFrame));
                }
                playGain_.setTarget(1.0f, sampleRate_, 5.0f);
                playingActive_ = true;
            }
        } else {
            if (tcmd.doSeek) {
                clearingTails_ = true;
                tailGain_.setTarget(0.f, sampleRate_, 5.f);
            }
            if (requestedPlaying_ || playingActive_) {
                playGain_.setTarget(0.0f, sampleRate_, 5.0f);
                if (tcmd.doSeek) {
                    pendingStopSeek_ = true;
                    pendingStopFrame_ = clampFrame(tcmd.seekFrame);
                }
            } else if (tcmd.doSeek) {
                playheadFrame_ = clampFrame(tcmd.seekFrame);
                xfadeRemaining_ = 0;
            }
            requestedPlaying_ = false;
        }
    }

    // 4. Sync final output gain target.
    const float outLin = requestedOutputLinear_.load(std::memory_order_relaxed);
    if (outputGain_.target() != outLin) {
        outputGain_.setTarget(outLin, sampleRate_, 10.0f);
    }
}

void ConsoleEngine::readTracksSubBlock(const AudioSessionSnapshot* session, size_t n,
                                       TelemetryFrame& telemetry) noexcept {
    if (session == nullptr) {
        activeTrackChanCount_ = 0;
        telemetry.sourceCount = 0;
        return;
    }

    size_t flatCount = 0;
    size_t srcIdx = 0;
    const size_t trackCount = std::min(session->tracks.size(), maxTrackChannels);
    for (size_t t = 0; t < trackCount; ++t) {
        const auto& tr = session->tracks[t];
        trackChanOffsets_[t] = static_cast<uint16_t>(flatCount);
        const size_t channels = std::min<size_t>(tr.channels, maxTrackChannels - flatCount);
        for (unsigned c = 0; c < channels; ++c) {
            if (srcIdx < TelemetryFrame::maxSources) {
                telemetry.sourceIds[srcIdx] = SourceId{tr.id, c};
                ++srcIdx;
            }
            std::fill_n(trackScratch_[flatCount].data(), n, 0.0f);
            ++flatCount;
        }
    }
    activeTrackChanCount_ = flatCount;
    telemetry.sourceCount = srcIdx;

    if (!playingActive_) {
        return;
    }

    auto stopAtEnd = [this, session] {
        playingActive_ = false;
        requestedPlaying_ = false;
        // The end of the session can arrive before a requested stop ramp finishes.
        playheadFrame_ = pendingStopSeek_ ? pendingStopFrame_
                                         : std::max<int64_t>(0, session->durationFrames);
        pendingStopSeek_ = false;
        xfadeRemaining_ = 0;
    };

    size_t pos = 0;
    while (pos < n) {
        if (!playingActive_) {
            break;
        }
        if (playGain_.target() == 0.0f && !playGain_.active() && playGain_.current() == 0.0f) {
            playingActive_ = false;
            if (pendingStopSeek_) {
                playheadFrame_ = pendingStopFrame_;
                pendingStopSeek_ = false;
            }
            break;
        }

        const bool validLoop = looping_ && (loopOut_ > loopIn_);
        if (validLoop && playheadFrame_ >= loopOut_) {
            const int64_t loopLen = loopOut_ - loopIn_;
            const size_t fadeLen = std::min(
                fadeSamples_, static_cast<size_t>(std::max<int64_t>(0, loopLen / 2)));
            if (fadeLen > 0) {
                xfadeOldFrame_ = playheadFrame_;
                xfadeTotal_ = fadeLen;
                xfadeRemaining_ = fadeLen;
            }
            playheadFrame_ = loopIn_;
        } else if (!validLoop &&
                   (session->durationFrames <= 0 || playheadFrame_ >= session->durationFrames)) {
            stopAtEnd();
            break;
        }

        size_t segLen = n - pos;
        if (validLoop) {
            segLen = std::min<size_t>(segLen, static_cast<size_t>(loopOut_ - playheadFrame_));
        } else if (session->durationFrames > 0) {
            segLen = std::min<size_t>(
                segLen, static_cast<size_t>(session->durationFrames - playheadFrame_));
        }
        if (xfadeRemaining_ > 0) {
            segLen = std::min(segLen, xfadeRemaining_);
        }
        if (segLen == 0) {
            break;
        }

        size_t effectiveSeg = segLen;
        if (playGain_.active()) {
            for (size_t k = 0; k < segLen; ++k) {
                playGainTemp_[k] = playGain_.next();
                if (playGain_.target() == 0.0f && playGain_.current() == 0.0f) {
                    effectiveSeg = k + 1;
                    break;
                }
            }
        } else {
            std::fill_n(playGainTemp_.data(), segLen, playGain_.current());
        }
        segLen = effectiveSeg;

        for (size_t t = 0; t < trackCount; ++t) {
            const auto& tr = session->tracks[t];
            if (!tr.active || tr.linearGain == 0.0f) {
                continue;
            }
            const size_t baseChan = trackChanOffsets_[t];
            for (unsigned c = 0; c < tr.channels; ++c) {
                const size_t flatIdx = baseChan + c;
                if (flatIdx >= maxTrackChannels) {
                    break;
                }
                float* dst = trackScratch_[flatIdx].data() + pos;
                // The full track buffer was cleared once at sub-block entry.
                mixTrackSegment(tr, c, playheadFrame_, dst, segLen, clipTemp_.data());
                if (xfadeRemaining_ > 0) {
                    std::fill_n(xfadeTemp_.data(), segLen, 0.f);
                    mixTrackSegment(tr, c, xfadeOldFrame_, xfadeTemp_.data(), segLen,
                                    clipTemp_.data());
                    for (size_t k = 0; k < segLen; ++k) {
                        const float alpha =
                            static_cast<float>(xfadeTotal_ - (xfadeRemaining_ - k)) /
                            static_cast<float>(xfadeTotal_);
                        dst[k] = xfadeTemp_[k] * (1.0f - alpha) + dst[k] * alpha;
                    }
                }
                float chanPeak = (flatIdx < TelemetryFrame::maxSources)
                                     ? telemetry.sourcePeaks[flatIdx]
                                     : 0.0f;
                for (size_t k = 0; k < segLen; ++k) {
                    const float s = dst[k] * playGainTemp_[k];
                    dst[k] = s;
                    chanPeak = std::max(chanPeak, std::abs(s));
                }
                if (flatIdx < TelemetryFrame::maxSources) {
                    telemetry.sourcePeaks[flatIdx] = chanPeak;
                }
            }
        }

        playheadFrame_ += static_cast<int64_t>(segLen);
        if (xfadeRemaining_ > 0) {
            xfadeOldFrame_ += static_cast<int64_t>(segLen);
            xfadeRemaining_ -= segLen;
        }
        pos += segLen;

        if (playGain_.target() == 0.0f && playGain_.current() == 0.0f) {
            playingActive_ = false;
            if (pendingStopSeek_) {
                playheadFrame_ = pendingStopFrame_;
                pendingStopSeek_ = false;
            }
            break;
        }

        if (validLoop && playheadFrame_ >= loopOut_) {
            const int64_t loopLen = loopOut_ - loopIn_;
            const size_t fadeLen = std::min(
                fadeSamples_, static_cast<size_t>(std::max<int64_t>(0, loopLen / 2)));
            if (fadeLen > 0) {
                xfadeOldFrame_ = playheadFrame_;
                xfadeTotal_ = fadeLen;
                xfadeRemaining_ = fadeLen;
            }
            playheadFrame_ = loopIn_;
        } else if (!validLoop &&
                   (session->durationFrames <= 0 || playheadFrame_ >= session->durationFrames)) {
            stopAtEnd();
            break;
        }
    }
}

void ConsoleEngine::processSubBlock(ConsoleGraph& g, const AudioSessionSnapshot* session,
                                    const PatchSnapshot* patch, float* outL, float* outR, size_t n,
                                    TelemetryFrame& telemetry) noexcept {
    readTracksSubBlock(session, n, telemetry);

    const size_t auxCount = std::min(g.auxes.size(), ConsoleGraph::maxAux);
    const size_t groupCount = std::min(g.subs.size(), ConsoleGraph::maxGroups);
    const size_t stripCount = g.strips.size();

    telemetry.stripCount = std::min(stripCount, TelemetryFrame::maxStrips);
    telemetry.auxCount = std::min(auxCount, TelemetryFrame::maxAux);
    telemetry.groupCount = std::min(groupCount, TelemetryFrame::maxGroups);

    // A solo crossfade can still contain the preceding source. Do not latch
    // that source's level for three seconds under the new monitor selection.
    const bool switching = g.masterState.pflMonitorMix.active() ||
        (g.anyPflActive
             ? std::any_of(g.stripStates.begin(), g.stripStates.end(),
                           [](const auto& strip) { return strip.pflGain.active(); })
             : g.masterState.aflMonitorMix.active() || g.masterState.mainAflGain.active() ||
                   g.fxReturnState.fxAflGain.active() || g.fxReturnState.retAflGain.active() ||
                   std::any_of(g.auxStates.begin(), g.auxStates.end(),
                               [](const auto& aux) { return aux.aflGain.active(); }) ||
                   std::any_of(g.subStates.begin(), g.subStates.end(),
                               [](const auto& sub) { return sub.aflGain.active(); }));

    for (size_t a = 0; a < auxCount; ++a) {
        std::fill_n(g.auxBus[a].data(), n, 0.0f);
    }
    for (size_t grp = 0; grp < groupCount; ++grp) {
        std::fill_n(g.subBusL[grp].data(), n, 0.0f);
        std::fill_n(g.subBusR[grp].data(), n, 0.0f);
    }
    std::fill_n(g.fxBus.data(), n, 0.0f);
    std::fill_n(g.mainBusL.data(), n, 0.0f);
    std::fill_n(g.mainBusR.data(), n, 0.0f);
    std::fill_n(g.pflBusL.data(), n, 0.0f);
    std::fill_n(g.pflBusR.data(), n, 0.0f);
    std::fill_n(g.aflBusL.data(), n, 0.0f);
    std::fill_n(g.aflBusR.data(), n, 0.0f);

    auto resolveFeedPtr = [&](const ResolvedFeed& feed) noexcept -> const float* {
        if (!feed.connected || session == nullptr || feed.trackIndex < 0 ||
            static_cast<size_t>(feed.trackIndex) >= session->tracks.size()) {
            return nullptr;
        }
        const auto& tr = session->tracks[static_cast<size_t>(feed.trackIndex)];
        if (!tr.active || feed.channel >= tr.channels ||
            static_cast<size_t>(feed.trackIndex) >= maxTrackChannels) {
            return nullptr;
        }
        const size_t flatIdx =
            static_cast<size_t>(trackChanOffsets_[static_cast<size_t>(feed.trackIndex)]) +
            feed.channel;
        return (flatIdx < activeTrackChanCount_ && flatIdx < maxTrackChannels)
                   ? trackScratch_[flatIdx].data()
                   : nullptr;
    };

    // 1. Channel strips.
    for (size_t i = 0; i < stripCount; ++i) {
        const auto& si = g.strips[i];
        auto& st = g.stripStates[i];
        const StripPatch* sp =
            (patch != nullptr && i < patch->strips.size()) ? &patch->strips[i] : nullptr;

        const ResolvedFeed xlrFeed = sp ? sp->xlr : ResolvedFeed{};
        const ResolvedFeed lineFeed = sp ? sp->line : ResolvedFeed{};
        const ResolvedFeed rightFeed = sp ? sp->right : ResolvedFeed{};

        const float* xlrPtr = resolveFeedPtr(xlrFeed);
        const float* linePtr = resolveFeedPtr(lineFeed);
        const float* rightPtr = resolveFeedPtr(rightFeed);
        const bool rightConnected = si.stereo && rightFeed.connected;
        if (!st.settled)
            refreshStrip(g, si, st, auxCount, groupCount, n);

        if (st.settled) {
            const bool isMic = (st.micMix.current() != 0.0f);
            const float padLin = st.padGain.current();
            const float phantomLin = st.phantomMix.current();
            const float pol = st.polaritySign.current();
            const float muteLin = st.muteGain.current();
            const float mainAss = st.mainAssign.current();
            const float pflLin = st.pflGain.current();

            // Check whether strip input is completely silent in settled state.
            bool hasAudio = false;
            if (isMic) {
                const bool phantomOk =
                    !xlrFeed.requiresPhantom || (xlrFeed.balancedXlr && phantomLin != 0.0f);
                hasAudio = (xlrPtr != nullptr) && phantomOk;
            } else {
                const bool lineOk = (linePtr != nullptr) && !lineFeed.requiresPhantom;
                const bool rightOk =
                    rightConnected && (rightPtr != nullptr) && !rightFeed.requiresPhantom;
                hasAudio = lineOk || rightOk;
            }

            if (!hasAudio) {
                st.channel.clearHistory();
                continue;
            }

            const float faderLin = muteLin * st.level.gain;
            const float fxGain = st.fx.gain;
            const bool stereoLine = si.stereo && !isMic;
            const float panPos = st.panLeft.position;
            const float panL = stereoLine ? std::clamp(2.0f - 2.0f * panPos, 0.0f, 1.0f)
                                          : st.panLeft.gain;
            const float panR = stereoLine ? std::clamp(2.0f * panPos, 0.0f, 1.0f) : st.panRight.gain;

            const float xlrScale = xlrFeed.sourceScale * st.mic.gain * padLin;
            const float lineGainMul = st.line.gain * padLin;
            const float lineScale =
                lineFeed.requiresPhantom ? 0.0f : (lineFeed.sourceScale * lineGainMul);
            const float rightScale =
                rightConnected
                    ? (rightFeed.requiresPhantom ? 0.0f : (rightFeed.sourceScale * lineGainMul))
                    : lineScale;

            float sigPeak = (i < TelemetryFrame::maxStrips) ? telemetry.stripSig[i] : 0.0f;
            for (size_t k = 0; k < n; ++k) {
                float preL = 0.0f;
                float preR = 0.0f;
                if (isMic) {
                    const float s = softClipAnalog(xlrPtr[k] * xlrScale);
                    preL = s;
                    preR = s;
                } else {
                    const float inL = (linePtr != nullptr) ? linePtr[k] * lineScale : 0.0f;
                    preL = softClipAnalog(inL);
                    if (rightConnected) {
                        const float inR = (rightPtr != nullptr) ? rightPtr[k] * rightScale : 0.0f;
                        preR = softClipAnalog(inR);
                    } else {
                        preR = preL;
                    }
                }

                sigPeak = std::max(sigPeak, std::max(std::abs(preL), std::abs(preR)));

                st.channel.process(preL, preR);
                preL *= pol;
                preR *= pol;

                if (pflLin > 0.0f) {
                    g.pflBusL[k] += preL * pflLin;
                    g.pflBusR[k] += preR * pflLin;
                }

                const float postL = preL * faderLin;
                const float postR = preR * faderLin;
                const float preMono = 0.5f * (preL + preR);
                const float postMono = 0.5f * (postL + postR);

                for (size_t a = 0; a < auxCount; ++a) {
                    const float send = st.aux[a].gain;
                    if (send > 0.0f) {
                        const bool isPre = si.auxFixedPre[a] || (st.auxPreMix[a].current() != 0.0f);
                        g.auxBus[a][k] += (isPre ? preMono : postMono) * send;
                    }
                }

                if (fxGain > 0.0f) {
                    g.fxBus[k] += postMono * fxGain;
                }

                const float mixL = stereoLine ? (postL * panL) : (postMono * panL);
                const float mixR = stereoLine ? (postR * panR) : (postMono * panR);

                if (mainAss > 0.0f) {
                    g.mainBusL[k] += mixL * mainAss;
                    g.mainBusR[k] += mixR * mainAss;
                }
                for (size_t grp = 0; grp < groupCount; ++grp) {
                    const float subAss = st.subAssign[grp].current();
                    if (subAss > 0.0f) {
                        g.subBusL[grp][k] += mixL * subAss;
                        g.subBusR[grp][k] += mixR * subAss;
                    }
                }
            }
            if (i < TelemetryFrame::maxStrips) {
                telemetry.stripSig[i] = sigPeak;
            }
        } else {
            // Sample-accurate ramping path.
            float sigPeak = (i < TelemetryFrame::maxStrips) ? telemetry.stripSig[i] : 0.0f;
            for (size_t k = 0; k < n; ++k) {
                const float gainPos = paramNext(g, si.gain, lab::lineGainUnityPos);
                const float levelPos = paramNext(g, si.level, 0.0f);
                const float panPos = paramNext(g, si.pan, 0.5f);
                const float fxPos = paramNext(g, si.fx, 0.0f);

                const float micMix = st.micMix.next();
                const float padLin = st.padGain.next();
                const float phantomLin = st.phantomMix.next();
                const float pol = st.polaritySign.next();
                const float muteLin = st.muteGain.next();
                const float mainAss = st.mainAssign.next();
                const float pflLin = st.pflGain.next();

                float preL = 0.0f;
                float preR = 0.0f;
                if (micMix > 0.0f) {
                    float m = 0.0f;
                    if (xlrPtr != nullptr) {
                        const float phantomGate =
                            xlrFeed.requiresPhantom
                                ? (xlrFeed.balancedXlr ? phantomLin : 0.0f)
                                : 1.0f;
                        const float xlrScale =
                            xlrFeed.sourceScale * st.mic.at(gainPos, micTaper) * padLin * phantomGate;
                        m = softClipAnalog(xlrPtr[k] * xlrScale);
                    }
                    preL += micMix * m;
                    preR += micMix * m;
                }
                if (micMix < 1.0f) {
                    const float lineGainMul = st.line.at(gainPos, lineTaper) * padLin;
                    const float lineScale =
                        lineFeed.requiresPhantom ? 0.0f : (lineFeed.sourceScale * lineGainMul);
                    const float inL = (linePtr != nullptr) ? linePtr[k] * lineScale : 0.0f;
                    const float lPre = softClipAnalog(inL);
                    float rPre = lPre;
                    if (rightConnected) {
                        const float rightScale =
                            rightFeed.requiresPhantom ? 0.0f : (rightFeed.sourceScale * lineGainMul);
                        const float inR = (rightPtr != nullptr) ? rightPtr[k] * rightScale : 0.0f;
                        rPre = softClipAnalog(inR);
                    }
                    const float lineWeight = 1.0f - micMix;
                    preL += lineWeight * lPre;
                    preR += lineWeight * rPre;
                }

                sigPeak = std::max(sigPeak, std::max(std::abs(preL), std::abs(preR)));

                st.channel.process(preL, preR);
                preL *= pol;
                preR *= pol;

                if (pflLin > 0.0f) {
                    g.pflBusL[k] += preL * pflLin;
                    g.pflBusR[k] += preR * pflLin;
                }

                const float faderLin = muteLin * st.level.at(levelPos, faderTaper);
                const float postL = preL * faderLin;
                const float postR = preR * faderLin;
                const float preMono = 0.5f * (preL + preR);
                const float postMono = 0.5f * (postL + postR);

                for (size_t a = 0; a < auxCount; ++a) {
                    const float send = st.aux[a].at(paramNext(g, si.aux[a], 0.0f), sendTaper);
                    const float preMix = si.auxFixedPre[a] ? 1.0f : st.auxPreMix[a].next();
                    const float tap = preMono * preMix + postMono * (1.0f - preMix);
                    g.auxBus[a][k] += tap * send;
                }

                g.fxBus[k] += postMono * st.fx.at(fxPos, sendTaper);

                float mixL = 0.0f;
                float mixR = 0.0f;
                if (si.stereo) {
                    const float balL = postL * std::clamp(2.0f - 2.0f * panPos, 0.0f, 1.0f);
                    const float balR = postR * std::clamp(2.0f * panPos, 0.0f, 1.0f);
                    if (micMix == 0.0f) {
                        mixL = balL;
                        mixR = balR;
                    } else {
                        const float panL = postMono * st.panLeft.at(panPos, panLeft);
                        const float panR = postMono * st.panRight.at(panPos, panRight);
                        mixL = balL + micMix * (panL - balL);
                        mixR = balR + micMix * (panR - balR);
                    }
                } else {
                    mixL = postMono * st.panLeft.at(panPos, panLeft);
                    mixR = postMono * st.panRight.at(panPos, panRight);
                }

                g.mainBusL[k] += mixL * mainAss;
                g.mainBusR[k] += mixR * mainAss;
                for (size_t grp = 0; grp < groupCount; ++grp) {
                    const float subAss = st.subAssign[grp].next();
                    g.subBusL[grp][k] += mixL * subAss;
                    g.subBusR[grp][k] += mixR * subAss;
                }
            }
            if (i < TelemetryFrame::maxStrips) {
                telemetry.stripSig[i] = sigPeak;
            }
        }
        if (i < TelemetryFrame::maxStrips)
            telemetry.reductionDb[i] = st.channel.reductionDb();
    }

    // 2. Dry FX master and independent stereo wet return. Never feed the return into fxBus.
    {
        const auto& fxr = g.fxReturn;
        auto& st = g.fxReturnState;
        float fxPeak = telemetry.fxSig;
        float retPeakL = telemetry.returnL;
        float retPeakR = telemetry.returnR;

        bool fxSettled = paramSettled(g, fxr.fxLevel) && paramSettled(g, fxr.retLevel) &&
                         !st.fxMuteGain.active() && !st.fxAflGain.active() &&
                         !st.retMuteGain.active() && !st.retAflGain.active() &&
                         !st.retMainAssign.active();
        for (size_t grp = 0; grp < groupCount && fxSettled; ++grp)
            if (st.retSubAssign[grp].active())
                fxSettled = false;
        for (size_t a = 0; a < auxCount && fxSettled; ++a)
            if (!paramSettled(g, fxr.retAux[a]))
                fxSettled = false;

        const auto audible = [](const LinearRamp& ramp) {
            return ramp.active() || ramp.current() > 0;
        };
        bool routed = audible(st.retMainAssign) || audible(st.retAflGain);
        for (size_t grp = 0; grp < groupCount; ++grp)
            routed |= audible(st.retSubAssign[grp]);
        for (size_t a = 0; a < auxCount; ++a)
            routed |= g.target(fxr.retAux[a]) > 0 || !paramSettled(g, fxr.retAux[a]);
        const bool enabled = routed && audible(st.retMuteGain) &&
                             (g.target(fxr.retLevel) > 0 || !paramSettled(g, fxr.retLevel));
        const int program = g.spec.program(g.target(fxr.select));
        const auto& effect = g.spec.effects[static_cast<size_t>(program)];
        const float knob = std::lerp(effect.low, effect.high, g.target(fxr.value, .5f));
        const float value = effect.acceptsTap() ? effect.delayMs(g.target(fxr.time, .375f)) : knob;
        const float repeats = effect.acceptsTap() ? knob * .01f : 0.f;
        if (program != st.program || value != st.parameter || repeats != st.repeats) {
            st.program = program;
            st.parameter = value;
            st.repeats = repeats;
            st.processor.setProgram(program, value, repeats);
        }
        if (!enabled && st.tailFrames) {
            st.processor.clear();
            st.tailFrames = 0;
        }
        // A quiet interval must span even the longest delay before declaring the tail silent.
        const auto hold = static_cast<size_t>(1.25 * g.sampleRate);
        const auto wet = [&](float send, float gain, float& left, float& right) {
            left = right = 0;
            if (!enabled || (st.tailFrames == 0 && send == 0))
                return;
            st.processor.process(send, left, right);
            if (send != 0 || std::max(std::abs(left), std::abs(right)) > 1.e-6f)
                st.tailFrames = hold;
            else if (--st.tailFrames == 0)
                st.processor.clear();
            left *= gain;
            right *= gain;
        };

        if (fxSettled) {
            const float fxGain =
                st.fxMuteGain.current() * sendTaper(paramSettledVal(g, fxr.fxLevel, sendUnity, n));
            const float fxAfl = st.fxAflGain.current();
            const float retGain =
                st.retMuteGain.current() * faderTaper(paramSettledVal(g, fxr.retLevel, unity, n));
            const float retAfl = st.retAflGain.current();
            const float retMain = st.retMainAssign.current();
            std::array<float, ConsoleGraph::maxGroups> retSubVal{};
            for (size_t grp = 0; grp < groupCount; ++grp)
                retSubVal[grp] = st.retSubAssign[grp].current();
            std::array<float, ConsoleGraph::maxAux> retAuxVal{};
            for (size_t a = 0; a < auxCount; ++a)
                retAuxVal[a] = sendTaper(paramSettledVal(g, fxr.retAux[a], 0.0f, n));

            for (size_t k = 0; k < n; ++k) {
                const float fxS = g.fxBus[k] * fxGain;
                g.fxOut[k] = fxS;
                fxPeak = std::max(fxPeak, std::abs(fxS));
                if (fxAfl > 0.0f) {
                    g.aflBusL[k] += fxS * fxAfl;
                    g.aflBusR[k] += fxS * fxAfl;
                }
                wet(fxS, retGain, g.retL[k], g.retR[k]);
                const float rL = g.retL[k], rR = g.retR[k];
                retPeakL = std::max(retPeakL, std::abs(rL));
                retPeakR = std::max(retPeakR, std::abs(rR));
                if (retAfl > 0.0f) {
                    g.aflBusL[k] += rL * retAfl;
                    g.aflBusR[k] += rR * retAfl;
                }
                if (retMain > 0.0f) {
                    g.mainBusL[k] += rL * retMain;
                    g.mainBusR[k] += rR * retMain;
                }
                for (size_t grp = 0; grp < groupCount; ++grp) {
                    if (retSubVal[grp] > 0.0f) {
                        g.subBusL[grp][k] += rL * retSubVal[grp];
                        g.subBusR[grp][k] += rR * retSubVal[grp];
                    }
                }
                for (size_t a = 0; a < auxCount; ++a) {
                    if (retAuxVal[a] > 0.0f) {
                        g.auxBus[a][k] += .5f * (rL + rR) * retAuxVal[a];
                    }
                }
            }
        } else {
            for (size_t k = 0; k < n; ++k) {
                const float fxGain =
                    st.fxMuteGain.next() * sendTaper(paramAt(g, fxr.fxLevel, sendUnity, 0));
                const float fxS = g.fxBus[k] * fxGain;
                g.fxOut[k] = fxS;
                fxPeak = std::max(fxPeak, std::abs(fxS));

                const float fxAfl = st.fxAflGain.next();
                if (fxAfl > 0.0f) {
                    g.aflBusL[k] += fxS * fxAfl;
                    g.aflBusR[k] += fxS * fxAfl;
                }

                const float retGain =
                    st.retMuteGain.next() * faderTaper(paramAt(g, fxr.retLevel, unity, 0));
                wet(fxS, retGain, g.retL[k], g.retR[k]);
                const float rL = g.retL[k], rR = g.retR[k];
                retPeakL = std::max(retPeakL, std::abs(rL));
                retPeakR = std::max(retPeakR, std::abs(rR));

                const float retAfl = st.retAflGain.next();
                if (retAfl > 0.0f) {
                    g.aflBusL[k] += rL * retAfl;
                    g.aflBusR[k] += rR * retAfl;
                }

                const float retMain = st.retMainAssign.next();
                if (retMain > 0.0f) {
                    g.mainBusL[k] += rL * retMain;
                    g.mainBusR[k] += rR * retMain;
                }
                for (size_t grp = 0; grp < groupCount; ++grp) {
                    const float retSub = st.retSubAssign[grp].next();
                    if (retSub > 0.0f) {
                        g.subBusL[grp][k] += rL * retSub;
                        g.subBusR[grp][k] += rR * retSub;
                    }
                }
                const float retMono = 0.5f * (rL + rR);
                for (size_t a = 0; a < auxCount; ++a) {
                    const float send = sendTaper(paramAt(g, fxr.retAux[a], 0.0f, 0));
                    g.auxBus[a][k] += retMono * send;
                }
            }
        }
        telemetry.fxSig = fxPeak;
        telemetry.returnL = retPeakL;
        telemetry.returnR = retPeakR;
    }

    // 3. Split Stereo Subgroups.
    for (size_t grp = 0; grp < groupCount; ++grp) {
        const auto& sbi = g.subs[grp];
        auto& st = g.subStates[grp];
        float peakL = telemetry.subL[grp];
        float peakR = telemetry.subR[grp];

        const bool subSettled = paramSettled(g, sbi.leftLevel) && paramSettled(g, sbi.rightLevel) &&
                                !st.muteGain.active() && !st.aflGain.active() &&
                                !st.mainAssign.active();
        if (subSettled) {
            const float muteLin = st.muteGain.current();
            const float lGain = muteLin * faderTaper(paramSettledVal(g, sbi.leftLevel, unity, n));
            const float rGain = muteLin * faderTaper(paramSettledVal(g, sbi.rightLevel, unity, n));
            const float subAfl = st.aflGain.current();
            const float subMain = st.mainAssign.current();
            for (size_t k = 0; k < n; ++k) {
                const float sL = g.subBusL[grp][k] * lGain;
                const float sR = g.subBusR[grp][k] * rGain;
                g.subOutL[grp][k] = sL;
                g.subOutR[grp][k] = sR;
                peakL = std::max(peakL, std::abs(sL));
                peakR = std::max(peakR, std::abs(sR));
                if (subAfl > 0.0f) {
                    g.aflBusL[k] += sL * subAfl;
                    g.aflBusR[k] += sR * subAfl;
                }
                if (subMain > 0.0f) {
                    g.mainBusL[k] += sL * subMain;
                    g.mainBusR[k] += sR * subMain;
                }
            }
        } else {
            for (size_t k = 0; k < n; ++k) {
                const float muteLin = st.muteGain.next();
                const float lGain = muteLin * faderTaper(paramAt(g, sbi.leftLevel, unity, 0));
                const float rGain = muteLin * faderTaper(paramAt(g, sbi.rightLevel, unity, 0));
                const float sL = g.subBusL[grp][k] * lGain;
                const float sR = g.subBusR[grp][k] * rGain;
                g.subOutL[grp][k] = sL;
                g.subOutR[grp][k] = sR;
                peakL = std::max(peakL, std::abs(sL));
                peakR = std::max(peakR, std::abs(sR));

                const float subAfl = st.aflGain.next();
                if (subAfl > 0.0f) {
                    g.aflBusL[k] += sL * subAfl;
                    g.aflBusR[k] += sR * subAfl;
                }
                const float subMain = st.mainAssign.next();
                if (subMain > 0.0f) {
                    g.mainBusL[k] += sL * subMain;
                    g.mainBusR[k] += sR * subMain;
                }
            }
        }
        telemetry.subL[grp] = peakL;
        telemetry.subR[grp] = peakR;
    }

    // Apply the stereo graphic equalizer before master level, mute and AFL.
    const bool onMain = g.target(g.master.route, 1.f) > .5f;
    const bool bypass = g.target(g.master.bypass) > .5f;
    for (size_t band = 0; band < g.master.graphic.size(); ++band) {
        const float gain = bypass ? 0.f : (g.target(g.master.graphic[band], .5f) - .5f) * 30.f;
        const float hz = static_cast<float>(g.spec.bands[band]);
        auto apply = [&](ToneBand& eq, float dbGain, auto& left, auto& right) {
            eq.configure(ToneBand::Shape::Bell, static_cast<float>(g.sampleRate), hz, dbGain,
                         std::numbers::sqrt2_v<float>);
            if (eq.active())
                for (size_t k = 0; k < n; ++k)
                    eq.process(left[k], right[k]);
        };
        apply(g.masterState.mainEq[band], onMain ? gain : 0.f, g.mainBusL, g.mainBusR);
        if (auxCount >= 2)
            apply(g.masterState.auxEq[band], onMain ? 0.f : gain, g.auxBus[0], g.auxBus[1]);
    }

    // 4. AUX Masters.
    for (size_t a = 0; a < auxCount; ++a) {
        const auto& ai = g.auxes[a];
        auto& st = g.auxStates[a];
        float peak = telemetry.auxSig[a];
        const bool auxSettled =
            paramSettled(g, ai.level) && !st.muteGain.active() && !st.aflGain.active();
        if (auxSettled) {
            const float auxGain =
                st.muteGain.current() * sendTaper(paramSettledVal(g, ai.level, sendUnity, n));
            const float afl = st.aflGain.current();
            for (size_t k = 0; k < n; ++k) {
                const float val = g.auxBus[a][k] * auxGain;
                g.auxOut[a][k] = val;
                peak = std::max(peak, std::abs(val));
                if (afl > 0.0f) {
                    g.aflBusL[k] += val * afl;
                    g.aflBusR[k] += val * afl;
                }
            }
        } else {
            for (size_t k = 0; k < n; ++k) {
                const float auxGain =
                    st.muteGain.next() * sendTaper(paramAt(g, ai.level, sendUnity, 0));
                const float val = g.auxBus[a][k] * auxGain;
                g.auxOut[a][k] = val;
                peak = std::max(peak, std::abs(val));

                const float afl = st.aflGain.next();
                if (afl > 0.0f) {
                    g.aflBusL[k] += val * afl;
                    g.aflBusR[k] += val * afl;
                }
            }
        }
        telemetry.auxSig[a] = peak;
    }

    // 5. MAIN L/R Master, Monitor Matrix (PFL > AFL > MAIN), Room & Phones, and Audition Mux.
    {
        const auto& m = g.master;
        auto& st = g.masterState;
        float mainPkL = telemetry.mainL;
        float mainPkR = telemetry.mainR;
        float monPkL = 0.f, monPkR = 0.f;
        float roomPkL = telemetry.roomL;
        float roomPkR = telemetry.roomR;
        float phonesPkL = telemetry.phonesL;
        float phonesPkR = telemetry.phonesR;

        const bool masterSettled =
            paramSettled(g, m.mainLevel) && paramSettled(g, m.room) && paramSettled(g, m.phones) &&
            !st.mainMuteGain.active() && !st.mainAflGain.active() && !st.aflMonitorMix.active() &&
            !st.pflMonitorMix.active() && !st.roomMonoMix.active() && !st.roomDimGain.active() &&
            !st.roomMuteGain.active() && !st.phonesMonoMix.active() && !auditionFade_.active() &&
            (outputGain_.current() == outputGain_.target());

        if (masterSettled) {
            const float mainGain =
                st.mainMuteGain.current() * faderTaper(paramSettledVal(g, m.mainLevel, unity, n));
            const float mainAfl = st.mainAflGain.current();
            const float aflMix = st.aflMonitorMix.current();
            const float pflMix = st.pflMonitorMix.current();
            const float rMono = st.roomMonoMix.current();
            const float rGain = monTaper(paramSettledVal(g, m.room, 0.48f, n)) *
                                st.roomDimGain.current() * st.roomMuteGain.current();
            const float pMono = st.phonesMonoMix.current();
            const float pGain = monTaper(paramSettledVal(g, m.phones, 0.4f, n));
            const float trim = outputGain_.target();

            for (size_t k = 0; k < n; ++k) {
                const float mL = g.mainBusL[k] * mainGain;
                const float mR = g.mainBusR[k] * mainGain;
                g.mainOutL[k] = mL;
                g.mainOutR[k] = mR;
                mainPkL = std::max(mainPkL, std::abs(mL));
                mainPkR = std::max(mainPkR, std::abs(mR));

                if (mainAfl > 0.0f) {
                    g.aflBusL[k] += mL * mainAfl;
                    g.aflBusR[k] += mR * mainAfl;
                }

                const float underL = mL + aflMix * (g.aflBusL[k] - mL);
                const float underR = mR + aflMix * (g.aflBusR[k] - mR);
                const float monL = underL + pflMix * (g.pflBusL[k] - underL);
                const float monR = underR + pflMix * (g.pflBusR[k] - underR);
                g.monL[k] = monL;
                g.monR[k] = monR;
                monPkL = std::max(monPkL, std::abs(monL));
                monPkR = std::max(monPkR, std::abs(monR));

                const float monMid = 0.5f * (monL + monR);
                const float rL = (monL + rMono * (monMid - monL)) * rGain;
                const float rR = (monR + rMono * (monMid - monR)) * rGain;
                g.roomL[k] = rL;
                g.roomR[k] = rR;
                roomPkL = std::max(roomPkL, std::abs(rL));
                roomPkR = std::max(roomPkR, std::abs(rR));

                const float pL = (monL + pMono * (monMid - monL)) * pGain;
                const float pR = (monR + pMono * (monMid - monR)) * pGain;
                g.phonesL[k] = pL;
                g.phonesR[k] = pR;
                phonesPkL = std::max(phonesPkL, std::abs(pL));
                phonesPkR = std::max(phonesPkR, std::abs(pR));

                float audL = 0.0f;
                float audR = 0.0f;
                selectAuditionSample(currentAudition_, g, k, audL, audR);
                outL[k] = audL * trim;
                outR[k] = audR * trim;
            }
        } else {
            for (size_t k = 0; k < n; ++k) {
                const float mainGain =
                    st.mainMuteGain.next() * faderTaper(paramAt(g, m.mainLevel, unity, 0));
                const float mL = g.mainBusL[k] * mainGain;
                const float mR = g.mainBusR[k] * mainGain;
                g.mainOutL[k] = mL;
                g.mainOutR[k] = mR;
                mainPkL = std::max(mainPkL, std::abs(mL));
                mainPkR = std::max(mainPkR, std::abs(mR));

                const float mainAfl = st.mainAflGain.next();
                if (mainAfl > 0.0f) {
                    g.aflBusL[k] += mL * mainAfl;
                    g.aflBusR[k] += mR * mainAfl;
                }

                const float aflMix = st.aflMonitorMix.next();
                const float pflMix = st.pflMonitorMix.next();
                const float underL = mL + aflMix * (g.aflBusL[k] - mL);
                const float underR = mR + aflMix * (g.aflBusR[k] - mR);
                const float monL = underL + pflMix * (g.pflBusL[k] - underL);
                const float monR = underR + pflMix * (g.pflBusR[k] - underR);
                g.monL[k] = monL;
                g.monR[k] = monR;
                monPkL = std::max(monPkL, std::abs(monL));
                monPkR = std::max(monPkR, std::abs(monR));

                const float monMid = 0.5f * (monL + monR);
                const float rMono = st.roomMonoMix.next();
                const float rGain = monTaper(paramAt(g, m.room, 0.48f, 0)) *
                                    st.roomDimGain.next() * st.roomMuteGain.next();
                const float rL = (monL + rMono * (monMid - monL)) * rGain;
                const float rR = (monR + rMono * (monMid - monR)) * rGain;
                g.roomL[k] = rL;
                g.roomR[k] = rR;
                roomPkL = std::max(roomPkL, std::abs(rL));
                roomPkR = std::max(roomPkR, std::abs(rR));

                const float pMono = st.phonesMonoMix.next();
                const float pGain = monTaper(paramAt(g, m.phones, 0.4f, 0));
                const float pL = (monL + pMono * (monMid - monL)) * pGain;
                const float pR = (monR + pMono * (monMid - monR)) * pGain;
                g.phonesL[k] = pL;
                g.phonesR[k] = pR;
                phonesPkL = std::max(phonesPkL, std::abs(pL));
                phonesPkR = std::max(phonesPkR, std::abs(pR));

                float audL = 0.0f;
                float audR = 0.0f;
                selectAuditionSample(currentAudition_, g, k, audL, audR);
                if (auditionFade_.active()) {
                    float prevL = 0.0f;
                    float prevR = 0.0f;
                    selectAuditionSample(prevAudition_, g, k, prevL, prevR);
                    const float t = auditionFade_.next();
                    audL = prevL + t * (audL - prevL);
                    audR = prevR + t * (audR - prevR);
                }

                const float trim = (outputGain_.current() == outputGain_.target())
                                       ? outputGain_.target()
                                       : outputGain_.next();
                outL[k] = audL * trim;
                outR[k] = audR * trim;
            }
        }

        telemetry.mainL = mainPkL;
        telemetry.mainR = mainPkR;
        telemetry.monitorL = std::max(telemetry.monitorL, monPkL);
        telemetry.monitorR = std::max(telemetry.monitorR, monPkR);
        if (!switching) {
            telemetry.monitorPeaks[0] = std::max(telemetry.monitorPeaks[0], monPkL);
            telemetry.monitorPeaks[1] = std::max(telemetry.monitorPeaks[1], monPkR);
        }
        telemetry.roomL = roomPkL;
        telemetry.roomR = roomPkR;
        telemetry.phonesL = phonesPkL;
        telemetry.phonesR = phonesPkR;
    }

    // Stop-and-rewind must also fade stored energy. Pausing or reaching the end
    // of a clip leaves reverb and echo tails free to decay naturally.
    if (tailGain_.active() || tailGain_.current() == 0.f) {
        for (size_t k = 0; k < n; ++k) {
            const float fade = tailGain_.next();
            outL[k] *= fade;
            outR[k] *= fade;
        }
        if (clearingTails_ && !tailGain_.active()) {
            g.fxReturnState.processor.clear();
            g.fxReturnState.tailFrames = 0;
            for (auto& strip : g.stripStates)
                strip.channel.clearHistory();
            for (auto& band : g.masterState.mainEq)
                band.clearHistory();
            for (auto& band : g.masterState.auxEq)
                band.clearHistory();
            clearingTails_ = false;
        }
    }

    // 6. Calibrated -18 dBFS Test Tone (straight to hardware output before safety limiter & meters).
    testTone_.addStereo(outL, outR, n);

    // 7. Safety Brickwall Limiter (-0.5 dBFS) + Honest Clip Latch + Sanitize/Clamp.
    if (limiter_.process(outL, outR, n)) {
        telemetry.limitingActive = true;
    }

    float peakL = telemetry.outPeakL;
    float peakR = telemetry.outPeakR;
    bool clipped = false;
    for (size_t k = 0; k < n; ++k) {
        float l = sanitizeSample(outL[k]);
        float r = sanitizeSample(outR[k]);
        if (std::abs(l) >= 1.0f || std::abs(r) >= 1.0f) {
            clipped = true;
        }
        l = std::clamp(l, -1.0f, 1.0f);
        r = std::clamp(r, -1.0f, 1.0f);
        outL[k] = l;
        outR[k] = r;
        peakL = std::max(peakL, std::abs(l));
        peakR = std::max(peakR, std::abs(r));
    }
    if (clipped) {
        outputClipLatched_.store(true, std::memory_order_relaxed);
    }
    telemetry.outPeakL = peakL;
    telemetry.outPeakR = peakR;
}

void ConsoleEngine::process(float* outL, float* outR, size_t frames) noexcept {
    if (outL == nullptr || outR == nullptr || frames == 0) {
        return;
    }

    DenormalGuard denormalGuard;

    const auto* graphEntry = graphSlot_.acquireForAudio();
    const auto* spEntry = sessionPatchSlot_.acquireForAudio();

    ConsoleGraph* graph = graphEntry ? graphEntry->raw : nullptr;
    const uint64_t activeGraphGen = graphEntry ? graphEntry->gen : 0;
    const SessionPatchSnapshot* spSnap = spEntry ? spEntry->raw : nullptr;
    const AudioSessionSnapshot* session = spSnap ? spSnap->session.get() : nullptr;
    const PatchSnapshot* patch = spSnap ? spSnap->patch.get() : nullptr;
    // Topology and patch edits publish independently. A stale strip index can
    // refer to a different input after the mono/stereo split changes.
    if (patch != nullptr && graph != nullptr && !patch->stripIds.empty() &&
        patch->stripIds != graph->stripIds) {
        patch = nullptr;
    }

    drainCommands(graph, activeGraphGen, session);

    if (graph == nullptr) {
        std::fill_n(outL, frames, 0.0f);
        std::fill_n(outR, frames, 0.0f);
        graphSlot_.releaseFromAudio(graphEntry);
        sessionPatchSlot_.releaseFromAudio(spEntry);
        return;
    }

    // The writer owns this slot until publication. Accumulate in place to
    // avoid copying the full meter and source arrays on every callback.
    auto& telemetry = telemetryBuffers_[telemetryWriteIdx_];
    telemetry = {};
    size_t offset = 0;
    while (offset < frames) {
        const size_t chunk = std::min<size_t>(ConsoleGraph::subBlockSize, frames - offset);
        processSubBlock(*graph, session, patch, outL + offset, outR + offset, chunk, telemetry);
        offset += chunk;
    }

    telemetry.pflActive = graph->anyPflActive || (graph->masterState.pflMonitorMix.current() > 0.0f);
    telemetry.aflActive = graph->anyAflActive || (graph->masterState.aflMonitorMix.current() > 0.0f);
    using Kind = MonitorSource::Kind;
    if (graph->anyPflActive) {
        for (size_t i = 0; i < graph->stripStates.size(); ++i)
            if (graph->stripStates[i].pflGain.target() > 0)
                telemetry.monitor.add(Kind::Channel, i);
    } else if (graph->anyAflActive) {
        for (size_t i = 0; i < graph->auxStates.size(); ++i)
            if (graph->auxStates[i].aflGain.target() > 0)
                telemetry.monitor.add(Kind::Aux, i);
        for (size_t i = 0; i < graph->subStates.size(); ++i)
            if (graph->subStates[i].aflGain.target() > 0)
                telemetry.monitor.add(Kind::Group, i);
        if (graph->fxReturnState.fxAflGain.target() > 0)
            telemetry.monitor.add(Kind::Fx);
        if (graph->fxReturnState.retAflGain.target() > 0)
            telemetry.monitor.add(Kind::Return);
        if (graph->masterState.mainAflGain.target() > 0)
            telemetry.monitor.add(Kind::Master);
    }
    telemetry.outputClipped = outputClipLatched_.load(std::memory_order_relaxed);
    telemetry.playheadFrame = playheadFrame_;
    telemetry.playing = playingActive_;

    publishTelemetry();

    graphSlot_.releaseFromAudio(graphEntry);
    sessionPatchSlot_.releaseFromAudio(spEntry);
}

} // namespace lab::dsp
