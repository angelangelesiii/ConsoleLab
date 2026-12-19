// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "core/console.hpp"
#include "core/stage.hpp"
#include "dsp/rt_primitives.hpp"
#include "dsp/channel.hpp"
#include "dsp/stereo_fx.hpp"

namespace lab::dsp {

// Linear ramp helper for click-free discrete switches and transport transitions.
class LinearRamp {
  public:
    void reset(float value) noexcept {
        current_ = value;
        target_ = value;
        step_ = 0.0f;
    }

    void setTarget(float target, double sampleRate, float timeMs) noexcept {
        if (!std::isfinite(target)) {
            target = 0.0f;
        }
        if (target == target_ && current_ == target_) {
            return;
        }
        if (target == target_ && step_ > 0.0f) {
            return;
        }
        target_ = target;
        if (current_ == target_) {
            step_ = 0.0f;
            return;
        }
        const float samples =
            static_cast<float>(std::max(1.0, sampleRate) * (static_cast<double>(timeMs) * 0.001));
        if (samples <= 1.0f) {
            current_ = target_;
            step_ = 0.0f;
            return;
        }
        step_ = std::abs(target_ - current_) / samples;
        if (step_ <= 0.0f) {
            current_ = target_;
        }
    }

    float next() noexcept {
        if (current_ < target_) {
            current_ = std::min(target_, current_ + step_);
        } else if (current_ > target_) {
            current_ = std::max(target_, current_ - step_);
        }
        return current_;
    }

    void skip(size_t n) noexcept {
        if (n == 0 || current_ == target_) {
            return;
        }
        const float delta = step_ * static_cast<float>(n);
        if (current_ < target_) {
            current_ = std::min(target_, current_ + delta);
        } else {
            current_ = std::max(target_, current_ - delta);
        }
    }

    float current() const noexcept { return current_; }
    float target() const noexcept { return target_; }
    bool active() const noexcept { return current_ != target_; }

  private:
    float current_ = 0.0f;
    float target_ = 0.0f;
    float step_ = 0.0f;
};

struct TrackReader {
    virtual ~TrackReader() = default;
    virtual size_t read(unsigned channel, int64_t frame, float* dst, size_t count) const noexcept = 0;
    virtual int64_t totalFrames() const noexcept = 0;
    virtual unsigned channels() const noexcept = 0;
};

struct AudioClipRef {
    int64_t startFrame = 0;
    int64_t lengthFrames = 0;
    std::shared_ptr<const TrackReader> reader;
    int64_t sourceOffsetFrame = 0;
};

struct AudioTrackRef {
    TrackId id = 0;
    float linearGain = 1.f;
    bool active = true;
    unsigned channels = 1;
    std::vector<AudioClipRef> clips;
};

struct AudioSessionSnapshot {
    std::vector<AudioTrackRef> tracks;
    int64_t durationFrames = 0;
    double sampleRate = 48000.0;
};

struct ResolvedFeed {
    int trackIndex = -1;
    unsigned channel = 0;
    float sourceScale = 1.f;
    bool requiresPhantom = false;
    bool balancedXlr = false;
    bool connected = false;
};

struct StripPatch {
    ResolvedFeed xlr, line, right;
};

struct PatchSnapshot {
    std::vector<StripPatch> strips;
    // IDs from the layout that defines the order of strips above.
    std::vector<std::string> stripIds;
};

struct StripIndices {
    bool stereo = false;
    int cut = -1, comp = -1, low = -1, mid = -1, freq = -1, high = -1;
    int gain = -1;
    int pad = -1;
    int mic = -1;
    int phantom = -1;
    int polarity = -1;
    int mute = -1;
    int level = -1;
    int pan = -1;
    int pfl = -1;
    int fx = -1;
    int main = -1;
    std::array<int, 2> sub{-1, -1};
    std::array<int, 4> aux{-1, -1, -1, -1};
    std::array<int, 4> auxPre{-1, -1, -1, -1};
    std::array<bool, 4> auxFixedPre{false, false, false, false};
};

struct AuxIndices {
    int level = -1;
    int mute = -1;
    int afl = -1;
};

struct SubIndices {
    int leftLevel = -1;
    int rightLevel = -1;
    int mute = -1;
    int main = -1;
    int afl = -1;
};

struct FxReturnIndices {
    int select = -1, value = -1, time = -1;
    int fxLevel = -1;
    int fxMute = -1;
    int fxAfl = -1;
    int retLevel = -1;
    int retMute = -1;
    int retMain = -1;
    int retAfl = -1;
    std::array<int, 2> retSub{-1, -1};
    std::array<int, 4> retAux{-1, -1, -1, -1};
};

struct MasterIndices {
    int bypass = -1, route = -1;
    std::vector<int> graphic;
    int mainLevel = -1;
    int mainMute = -1;
    int mainAfl = -1;
    int room = -1;
    int roomMute = -1;
    int roomDim = -1;
    int roomMono = -1;
    int phones = -1;
    int phonesMono = -1;
};

enum class ParamRole : uint8_t {
    Continuous,
    // Keep the strip roles together for per-strip invalidation in applyParam.
    StripContinuous,
    StripMic,
    StripPad,
    StripPhantom,
    StripPolarity,
    StripMute,
    StripMain,
    StripSub,
    StripPfl,
    StripAuxPre,
    AuxMute,
    AuxAfl,
    SubMute,
    SubMain,
    SubAfl,
    FxMute,
    FxAfl,
    RetMute,
    RetMain,
    RetSub,
    RetAfl,
    MainMute,
    MainAfl,
    RoomMute,
    RoomDim,
    RoomMono,
    PhonesMono
};

struct ParamBinding {
    ParamRole role = ParamRole::Continuous;
    uint16_t owner = 0;
    uint8_t sub = 0;
};

struct StripState {
    bool settled = false;
    // Each control has its own conversion. Cache the exact smoothed position,
    // never a target or a value that depends on patching, routing or switches.
    struct Taper {
        float position = -1.f;
        float gain = 0.f;

        float at(float value, auto convert) noexcept {
            if (value != position) {
                position = value;
                gain = convert(value);
            }
            return gain;
        }
    };
    Taper mic, line, level, fx, panLeft, panRight;
    std::array<Taper, std::tuple_size_v<decltype(StripIndices::aux)>> aux{};
    Channel channel;
    LinearRamp micMix;
    LinearRamp padGain;
    LinearRamp phantomMix;
    LinearRamp polaritySign;
    LinearRamp muteGain;
    LinearRamp mainAssign;
    std::array<LinearRamp, 2> subAssign{};
    LinearRamp pflGain;
    std::array<LinearRamp, 4> auxPreMix{};
};

struct AuxState {
    LinearRamp muteGain;
    LinearRamp aflGain;
};

struct SubState {
    LinearRamp muteGain;
    LinearRamp mainAssign;
    LinearRamp aflGain;
};

struct FxReturnState {
    StereoFx processor;
    size_t tailFrames = 0;
    int program = -1;
    float parameter = -1.f;
    float repeats = -1.f;
    LinearRamp fxMuteGain;
    LinearRamp fxAflGain;
    LinearRamp retMuteGain;
    LinearRamp retMainAssign;
    std::array<LinearRamp, 2> retSubAssign{};
    LinearRamp retAflGain;
};

struct MasterState {
    // Independent histories let one route fade out while the other fades in.
    std::vector<ToneBand> mainEq, auxEq;
    LinearRamp mainMuteGain;
    LinearRamp mainAflGain;
    LinearRamp roomMuteGain;
    LinearRamp roomDimGain;
    LinearRamp roomMonoMix;
    LinearRamp phonesMonoMix;
    LinearRamp pflMonitorMix;
    LinearRamp aflMonitorMix;
};

struct ConsoleGraph {
    static constexpr size_t subBlockSize = 64;
    static constexpr size_t maxAux = 4;
    static constexpr size_t maxGroups = 2;

    Spec spec{};
    double sampleRate = 48000.0;
    size_t maxBlockSize = 256;

    std::vector<float> initialValues;
    std::vector<std::string> paramIds;
    std::unordered_map<std::string, uint32_t> idToIndex;

    std::vector<SmoothParam> paramSmoothers;
    std::vector<float> paramTargets;
    std::vector<ParamBinding> paramBindings;

    std::vector<StripIndices> strips;
    std::vector<std::string> stripIds;
    std::vector<StripState> stripStates;
    std::vector<AuxIndices> auxes;
    std::vector<AuxState> auxStates;
    std::vector<SubIndices> subs;
    std::vector<SubState> subStates;
    FxReturnIndices fxReturn{};
    FxReturnState fxReturnState{};
    MasterIndices master{};
    MasterState masterState{};

    bool anyPflActive = false;
    bool anyAflActive = false;

    // Pre-allocated sub-block scratch buffers (64-sample cache-resident workspace).
    std::array<std::array<float, subBlockSize>, maxAux> auxBus{};
    std::array<std::array<float, subBlockSize>, maxAux> auxOut{};
    std::array<std::array<float, subBlockSize>, maxGroups> subBusL{};
    std::array<std::array<float, subBlockSize>, maxGroups> subBusR{};
    std::array<std::array<float, subBlockSize>, maxGroups> subOutL{};
    std::array<std::array<float, subBlockSize>, maxGroups> subOutR{};
    std::array<float, subBlockSize> fxBus{};
    std::array<float, subBlockSize> fxOut{};
    std::array<float, subBlockSize> retL{};
    std::array<float, subBlockSize> retR{};
    std::array<float, subBlockSize> mainBusL{};
    std::array<float, subBlockSize> mainBusR{};
    std::array<float, subBlockSize> mainOutL{};
    std::array<float, subBlockSize> mainOutR{};
    std::array<float, subBlockSize> pflBusL{};
    std::array<float, subBlockSize> pflBusR{};
    std::array<float, subBlockSize> aflBusL{};
    std::array<float, subBlockSize> aflBusR{};
    std::array<float, subBlockSize> monL{};
    std::array<float, subBlockSize> monR{};
    std::array<float, subBlockSize> roomL{};
    std::array<float, subBlockSize> roomR{};
    std::array<float, subBlockSize> phonesL{};
    std::array<float, subBlockSize> phonesR{};

    int findParam(const std::string& id) const;
    float target(int index, float fallback = 0.f) const noexcept {
        return index < 0 ? fallback : paramTargets[static_cast<size_t>(index)];
    }
    void applyParam(uint32_t index, float value, double activeSampleRate) noexcept;
    void refreshListenPriorities(double activeSampleRate) noexcept;
};

std::shared_ptr<ConsoleGraph> compileGraph(const Spec& spec, const Layout& layout,
                                           const Values& initial, double sampleRate,
                                           size_t maxBlockSize);

} // namespace lab::dsp
