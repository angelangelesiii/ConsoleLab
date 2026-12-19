// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/console_graph.hpp"
#include <algorithm>
#include <cmath>

namespace lab::dsp {
namespace {

constexpr float kContinuousSmoothMs = 10.0f;
constexpr float kSwitchRampMs = 5.0f;
constexpr float kDimLinear = 0.1f; // -20 dB

float padLinearGain() noexcept {
    return std::pow(10.0f, -static_cast<float>(padReductionDb) / 20.0f);
}

float boolTarget(float v) noexcept {
    return (v != 0.0f) ? 1.0f : 0.0f;
}

} // namespace

int ConsoleGraph::findParam(const std::string& id) const {
    const auto it = idToIndex.find(id);
    return (it != idToIndex.end()) ? static_cast<int>(it->second) : -1;
}

void ConsoleGraph::refreshListenPriorities(double activeSampleRate) noexcept {
    bool pfl = false;
    for (const auto& s : stripStates) {
        if (s.pflGain.target() != 0.0f) {
            pfl = true;
            break;
        }
    }
    bool afl = (fxReturnState.fxAflGain.target() != 0.0f) ||
               (fxReturnState.retAflGain.target() != 0.0f) ||
               (masterState.mainAflGain.target() != 0.0f);
    if (!afl) {
        for (const auto& a : auxStates) {
            if (a.aflGain.target() != 0.0f) {
                afl = true;
                break;
            }
        }
    }
    if (!afl) {
        for (const auto& s : subStates) {
            if (s.aflGain.target() != 0.0f) {
                afl = true;
                break;
            }
        }
    }
    anyPflActive = pfl;
    anyAflActive = afl;
    masterState.pflMonitorMix.setTarget(pfl ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
    masterState.aflMonitorMix.setTarget(afl ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
}

void ConsoleGraph::applyParam(uint32_t index, float value, double activeSampleRate) noexcept {
    if (index >= paramSmoothers.size()) {
        return;
    }
    const float clamped = std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
    if (paramTargets[index] == clamped) {
        return;
    }
    paramTargets[index] = clamped;

    const ParamBinding b = paramBindings[index];
    if (b.role >= ParamRole::StripContinuous && b.role <= ParamRole::StripAuxPre)
        stripStates[b.owner].settled = false;
    const bool on = (clamped != 0.0f);
    switch (b.role) {
    case ParamRole::Continuous:
    case ParamRole::StripContinuous:
        paramSmoothers[index].setTarget(clamped, activeSampleRate, kContinuousSmoothMs);
        break;
    case ParamRole::StripMic:
        stripStates[b.owner].micMix.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::StripPad:
        stripStates[b.owner].padGain.setTarget(on ? padLinearGain() : 1.0f, activeSampleRate,
                                               kSwitchRampMs);
        break;
    case ParamRole::StripPhantom:
        stripStates[b.owner].phantomMix.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::StripPolarity:
        stripStates[b.owner].polaritySign.setTarget(on ? -1.0f : 1.0f, activeSampleRate,
                                                    kSwitchRampMs);
        break;
    case ParamRole::StripMute:
        stripStates[b.owner].muteGain.setTarget(on ? 0.0f : 1.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::StripMain:
        stripStates[b.owner].mainAssign.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::StripSub:
        stripStates[b.owner].subAssign[b.sub].setTarget(on ? 1.0f : 0.0f, activeSampleRate,
                                                        kSwitchRampMs);
        break;
    case ParamRole::StripPfl:
        stripStates[b.owner].pflGain.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        refreshListenPriorities(activeSampleRate);
        break;
    case ParamRole::StripAuxPre:
        stripStates[b.owner].auxPreMix[b.sub].setTarget(on ? 1.0f : 0.0f, activeSampleRate,
                                                        kSwitchRampMs);
        break;
    case ParamRole::AuxMute:
        auxStates[b.owner].muteGain.setTarget(on ? 0.0f : 1.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::AuxAfl:
        auxStates[b.owner].aflGain.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        refreshListenPriorities(activeSampleRate);
        break;
    case ParamRole::SubMute:
        subStates[b.owner].muteGain.setTarget(on ? 0.0f : 1.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::SubMain:
        subStates[b.owner].mainAssign.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::SubAfl:
        subStates[b.owner].aflGain.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        refreshListenPriorities(activeSampleRate);
        break;
    case ParamRole::FxMute:
        fxReturnState.fxMuteGain.setTarget(on ? 0.0f : 1.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::FxAfl:
        fxReturnState.fxAflGain.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        refreshListenPriorities(activeSampleRate);
        break;
    case ParamRole::RetMute:
        fxReturnState.retMuteGain.setTarget(on ? 0.0f : 1.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::RetMain:
        fxReturnState.retMainAssign.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::RetSub:
        fxReturnState.retSubAssign[b.sub].setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::RetAfl:
        fxReturnState.retAflGain.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        refreshListenPriorities(activeSampleRate);
        break;
    case ParamRole::MainMute:
        masterState.mainMuteGain.setTarget(on ? 0.0f : 1.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::MainAfl:
        masterState.mainAflGain.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        refreshListenPriorities(activeSampleRate);
        break;
    case ParamRole::RoomMute:
        masterState.roomMuteGain.setTarget(on ? 0.0f : 1.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::RoomDim:
        masterState.roomDimGain.setTarget(on ? kDimLinear : 1.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::RoomMono:
        masterState.roomMonoMix.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        break;
    case ParamRole::PhonesMono:
        masterState.phonesMonoMix.setTarget(on ? 1.0f : 0.0f, activeSampleRate, kSwitchRampMs);
        break;
    }
}

std::shared_ptr<ConsoleGraph> compileGraph(const Spec& spec, const Layout& layout,
                                           const Values& initial, double sampleRate,
                                           size_t maxBlockSize) {
    spec.validate();
    auto g = std::make_shared<ConsoleGraph>();
    g->spec = spec;
    g->sampleRate = std::max(1000.0, sampleRate);
    g->maxBlockSize = std::max<size_t>(1, maxBlockSize);

    for (const auto& item : layout.items) {
        if (!item.active() || item.id == "meter.hold") {
            continue;
        }
        // The momentary switch never reaches audio. Its independent timing control does.
        const bool tap = item.id == "fx.tap";
        const string id = tap ? "fx.time" : item.id;
        const uint32_t idx = static_cast<uint32_t>(g->paramIds.size());
        g->idToIndex.emplace(id, idx);
        g->paramIds.push_back(id);
        const auto it = initial.find(id);
        const float rawVal = (it != initial.end()) ? it->second : (tap ? .375f : item.initial);
        const float val = std::isfinite(rawVal) ? std::clamp(rawVal, 0.0f, 1.0f) : 0.0f;
        g->initialValues.push_back(val);
    }

    const size_t paramCount = g->initialValues.size();
    g->paramSmoothers.resize(paramCount);
    g->paramTargets = g->initialValues;
    g->paramBindings.resize(paramCount);
    for (size_t i = 0; i < paramCount; ++i) {
        g->paramSmoothers[i].reset(g->initialValues[i]);
    }

    auto bind = [&](int idx, ParamRole role, uint16_t owner = 0, uint8_t sub = 0) {
        if (idx >= 0 && static_cast<size_t>(idx) < paramCount) {
            g->paramBindings[static_cast<size_t>(idx)] = ParamBinding{role, owner, sub};
        }
    };

    auto valOr = [&](int idx, float fallback) noexcept {
        return (idx >= 0 && static_cast<size_t>(idx) < paramCount)
                   ? g->initialValues[static_cast<size_t>(idx)]
                   : fallback;
    };

    const size_t auxCount = std::min(static_cast<size_t>(spec.aux), ConsoleGraph::maxAux);
    const size_t groupCount = std::min(spec.groups.size(), ConsoleGraph::maxGroups);

    g->strips.resize(layout.strips.size());
    g->stripIds.reserve(layout.strips.size());
    g->stripStates.resize(layout.strips.size());
    for (size_t i = 0; i < layout.strips.size(); ++i) {
        const auto& strip = layout.strips[i];
        const std::string& id = strip.id;
        g->stripIds.push_back(id);
        auto& si = g->strips[i];
        auto& st = g->stripStates[i];
        const uint16_t owner = static_cast<uint16_t>(i);

        si.stereo = strip.stereo;
        st.channel.prepare(static_cast<float>(g->sampleRate), si.stereo);
        si.cut = g->findParam(id + ".cut");
        si.comp = g->findParam(id + ".comp");
        si.low = g->findParam(id + ".low");
        si.mid = g->findParam(id + ".mid");
        si.freq = g->findParam(id + ".freq");
        si.high = g->findParam(id + ".hi");
        si.gain = g->findParam(id + ".gain");
        si.pad = g->findParam(id + ".pad");
        si.mic = g->findParam(id + ".mic");
        si.phantom = g->findParam(id + ".phantom");
        si.polarity = g->findParam(id + ".polarity");
        si.mute = g->findParam(id + ".mute");
        si.level = g->findParam(id + ".level");
        si.pan = g->findParam(id + ".pan");
        si.pfl = g->findParam(id + ".pfl");
        si.fx = g->findParam(id + ".fx");
        si.main = g->findParam(id + ".main");

        for (int index : {si.gain, si.level, si.pan, si.fx, si.cut, si.comp, si.low, si.mid, si.freq, si.high})
            bind(index, ParamRole::StripContinuous, owner);
        bind(si.mic, ParamRole::StripMic, owner);
        bind(si.pad, ParamRole::StripPad, owner);
        bind(si.phantom, ParamRole::StripPhantom, owner);
        bind(si.polarity, ParamRole::StripPolarity, owner);
        bind(si.mute, ParamRole::StripMute, owner);
        bind(si.main, ParamRole::StripMain, owner);
        bind(si.pfl, ParamRole::StripPfl, owner);

        st.micMix.reset(boolTarget(valOr(si.mic, si.stereo ? 0.0f : 1.0f)));
        st.padGain.reset(valOr(si.pad, 0.0f) != 0.0f ? padLinearGain() : 1.0f);
        st.phantomMix.reset(boolTarget(valOr(si.phantom, 0.0f)));
        st.polaritySign.reset(valOr(si.polarity, 0.0f) != 0.0f ? -1.0f : 1.0f);
        st.muteGain.reset(valOr(si.mute, 0.0f) != 0.0f ? 0.0f : 1.0f);
        st.mainAssign.reset(boolTarget(valOr(si.main, 0.0f)));
        st.pflGain.reset(boolTarget(valOr(si.pfl, 0.0f)));

        for (size_t grp = 0; grp < groupCount; ++grp) {
            si.sub[grp] = g->findParam(id + ".sub" + spec.groups[grp]);
            bind(si.sub[grp], ParamRole::StripSub, owner, static_cast<uint8_t>(grp));
            st.subAssign[grp].reset(boolTarget(valOr(si.sub[grp], 0.0f)));
        }

        for (size_t a = 0; a < auxCount; ++a) {
            const std::string sendId = id + "." + auxName(static_cast<int>(a));
            si.aux[a] = g->findParam(sendId);
            bind(si.aux[a], ParamRole::StripContinuous, owner);
            si.auxFixedPre[a] = (a < spec.sends.size() && spec.sends[a] == "pre");
            if (si.auxFixedPre[a]) {
                si.auxPre[a] = -1;
                st.auxPreMix[a].reset(1.0f);
            } else {
                si.auxPre[a] = g->findParam(sendId + ".pre");
                bind(si.auxPre[a], ParamRole::StripAuxPre, owner, static_cast<uint8_t>(a));
                st.auxPreMix[a].reset(boolTarget(valOr(si.auxPre[a], 0.0f)));
            }
        }
    }

    g->auxes.resize(auxCount);
    g->auxStates.resize(auxCount);
    for (size_t a = 0; a < auxCount; ++a) {
        const std::string aid = auxName(static_cast<int>(a));
        auto& ai = g->auxes[a];
        auto& st = g->auxStates[a];
        const uint16_t owner = static_cast<uint16_t>(a);

        ai.level = g->findParam(aid + ".level");
        ai.mute = g->findParam(aid + ".mute");
        ai.afl = g->findParam(aid + ".afl");

        bind(ai.mute, ParamRole::AuxMute, owner);
        bind(ai.afl, ParamRole::AuxAfl, owner);

        st.muteGain.reset(valOr(ai.mute, 0.0f) != 0.0f ? 0.0f : 1.0f);
        st.aflGain.reset(boolTarget(valOr(ai.afl, 0.0f)));
    }

    g->subs.resize(groupCount);
    g->subStates.resize(groupCount);
    for (size_t grp = 0; grp < groupCount; ++grp) {
        const std::string sid = "sub" + spec.groups[grp];
        auto& sbi = g->subs[grp];
        auto& st = g->subStates[grp];
        const uint16_t owner = static_cast<uint16_t>(grp);

        sbi.leftLevel = g->findParam(sid + ".left.level");
        sbi.rightLevel = g->findParam(sid + ".right.level");
        sbi.mute = g->findParam(sid + ".mute");
        sbi.main = g->findParam(sid + ".main");
        sbi.afl = g->findParam(sid + ".afl");

        bind(sbi.mute, ParamRole::SubMute, owner);
        bind(sbi.main, ParamRole::SubMain, owner);
        bind(sbi.afl, ParamRole::SubAfl, owner);

        st.muteGain.reset(valOr(sbi.mute, 0.0f) != 0.0f ? 0.0f : 1.0f);
        st.mainAssign.reset(boolTarget(valOr(sbi.main, 0.0f)));
        st.aflGain.reset(boolTarget(valOr(sbi.afl, 0.0f)));
    }

    {
        auto& fxr = g->fxReturn;
        auto& st = g->fxReturnState;
        st.processor.prepare(g->sampleRate);
        fxr.fxLevel = g->findParam("fx.level");
        fxr.select = g->findParam("fx.select");
        fxr.value = g->findParam("fx.value");
        fxr.time = g->findParam("fx.time");
        fxr.fxMute = g->findParam("fx.mute");
        fxr.fxAfl = g->findParam("fx.afl");
        fxr.retLevel = g->findParam("return.level");
        fxr.retMute = g->findParam("return.mute");
        fxr.retMain = g->findParam("return.main");
        fxr.retAfl = g->findParam("return.afl");

        bind(fxr.fxMute, ParamRole::FxMute);
        bind(fxr.fxAfl, ParamRole::FxAfl);
        bind(fxr.retMute, ParamRole::RetMute);
        bind(fxr.retMain, ParamRole::RetMain);
        bind(fxr.retAfl, ParamRole::RetAfl);

        st.fxMuteGain.reset(valOr(fxr.fxMute, 0.0f) != 0.0f ? 0.0f : 1.0f);
        st.fxAflGain.reset(boolTarget(valOr(fxr.fxAfl, 0.0f)));
        st.retMuteGain.reset(valOr(fxr.retMute, 0.0f) != 0.0f ? 0.0f : 1.0f);
        st.retMainAssign.reset(boolTarget(valOr(fxr.retMain, 0.0f)));
        st.retAflGain.reset(boolTarget(valOr(fxr.retAfl, 0.0f)));

        for (size_t grp = 0; grp < groupCount; ++grp) {
            fxr.retSub[grp] = g->findParam("return.sub" + spec.groups[grp]);
            bind(fxr.retSub[grp], ParamRole::RetSub, 0, static_cast<uint8_t>(grp));
            st.retSubAssign[grp].reset(boolTarget(valOr(fxr.retSub[grp], 0.0f)));
        }
        for (size_t a = 0; a < auxCount; ++a) {
            fxr.retAux[a] = g->findParam("return." + auxName(static_cast<int>(a)));
        }
    }

    {
        auto& m = g->master;
        auto& st = g->masterState;
        m.mainLevel = g->findParam("main.level");
        m.bypass = g->findParam("bypass");
        m.route = g->findParam("geq.main");
        st.mainEq.resize(spec.bands.size());
        st.auxEq.resize(spec.bands.size());
        for (size_t band = 0; band < spec.bands.size(); ++band)
            m.graphic.push_back(g->findParam("geq" + std::to_string(band)));
        m.mainMute = g->findParam("main.mute");
        m.mainAfl = g->findParam("main.afl");
        m.room = g->findParam("room");
        m.roomMute = g->findParam("room.mute");
        m.roomDim = g->findParam("room.dim");
        m.roomMono = g->findParam("room.mono");
        m.phones = g->findParam("phones");
        m.phonesMono = g->findParam("phones.mono");

        bind(m.mainMute, ParamRole::MainMute);
        bind(m.mainAfl, ParamRole::MainAfl);
        bind(m.roomMute, ParamRole::RoomMute);
        bind(m.roomDim, ParamRole::RoomDim);
        bind(m.roomMono, ParamRole::RoomMono);
        bind(m.phonesMono, ParamRole::PhonesMono);

        st.mainMuteGain.reset(valOr(m.mainMute, 0.0f) != 0.0f ? 0.0f : 1.0f);
        st.mainAflGain.reset(boolTarget(valOr(m.mainAfl, 0.0f)));
        st.roomMuteGain.reset(valOr(m.roomMute, 0.0f) != 0.0f ? 0.0f : 1.0f);
        st.roomDimGain.reset(valOr(m.roomDim, 0.0f) != 0.0f ? kDimLinear : 1.0f);
        st.roomMonoMix.reset(boolTarget(valOr(m.roomMono, 0.0f)));
        st.phonesMonoMix.reset(boolTarget(valOr(m.phonesMono, 0.0f)));

        g->refreshListenPriorities(g->sampleRate);
        st.pflMonitorMix.reset(g->anyPflActive ? 1.0f : 0.0f);
        st.aflMonitorMix.reset(g->anyAflActive ? 1.0f : 0.0f);
    }

    return g;
}

} // namespace lab::dsp
