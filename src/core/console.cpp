// SPDX-License-Identifier: GPL-3.0-or-later
#include "console.hpp"
#include "channel_eq.hpp"
#include <fstream>
#include <set>
#include <stdexcept>
#include <cstdio>

namespace lab {
namespace {
void require(bool ok, const string& reason) {
    if (!ok)
        throw std::runtime_error(reason);
}
Json load(const fs::path& p) {
    std::ifstream in(p);
    require(in.good(), "Cannot read " + p.filename().string());
    return Json::parse(in);
}
int integer(const Json& v) {
    require(v.is_number_integer() && v >= 0 && v <= 99999, "Invalid whole number");
    return v.get<int>();
}
struct OutputSocketMeta {
    const char* id;
    AuditionBus bus;
    AuditionLegs leg;
    bool stereoPair;
    const char* label;
};
constexpr std::array<OutputSocketMeta, 14> outputSockets{{
    {"main.l", AuditionBus::Main, AuditionLegs::LeftOnly, true, "MAIN L"},
    {"main.r", AuditionBus::Main, AuditionLegs::RightOnly, true, "MAIN R"},
    {"room.l", AuditionBus::Room, AuditionLegs::LeftOnly, true, "C/ROOM L"},
    {"room.r", AuditionBus::Room, AuditionLegs::RightOnly, true, "C/ROOM R"},
    {"subA.l", AuditionBus::SubA, AuditionLegs::LeftOnly, true, "SUB 1 L"},
    {"subA.r", AuditionBus::SubA, AuditionLegs::RightOnly, true, "SUB 2 R"},
    {"subB.l", AuditionBus::SubB, AuditionLegs::LeftOnly, true, "SUB 3 L"},
    {"subB.r", AuditionBus::SubB, AuditionLegs::RightOnly, true, "SUB 4 R"},
    {"aux1.out", AuditionBus::Aux1, AuditionLegs::Stereo, false, "AUX 1"},
    {"aux2.out", AuditionBus::Aux2, AuditionLegs::Stereo, false, "AUX 2"},
    {"aux3.out", AuditionBus::Aux3, AuditionLegs::Stereo, false, "AUX 3"},
    {"aux4.out", AuditionBus::Aux4, AuditionLegs::Stereo, false, "AUX 4"},
    {"fx.out", AuditionBus::Fx, AuditionLegs::Stereo, false, "FX"},
    {"phones.jack", AuditionBus::Phones, AuditionLegs::Stereo, false, "PHONES"},
}};
const OutputSocketMeta* findOutputSocket(const string& id) {
    for (const auto& entry : outputSockets)
        if (id == entry.id)
            return &entry;
    return nullptr;
}
} // namespace
void Spec::validate() const {
    require(minAux >= 2 && maxAux <= 4 && aux >= minAux && aux <= maxAux, "Invalid aux count");
    auto check = [](int inputs, Counts c) {
        require(inputs >= 12 && inputs <= 32 && c[0] >= 0 && c[1] >= 0 && c[0] + 2 * c[1] == inputs,
                "Strip counts must match input count");
    };
    for (int n : {12, 16, 22, 24, 32})
        require(presets.contains(n), "Missing input preset");
    require(presets.size() == 5 && presets.contains(inputs), "Unknown input count");
    for (auto [n, c] : presets)
        check(n, c);
    check(inputs, counts);
    require(groups.size() == 2 && groups[0] != groups[1], "Two distinct stereo groups required");
    for (auto& g : groups)
        require(g.size() == 1 && g[0] >= 'A' && g[0] <= 'Z', "Invalid group");
    require(bands.size() == 7 && bands.front() > 0 && bands.back() <= 20000 &&
                std::is_sorted(bands.begin(), bands.end()) &&
                std::adjacent_find(bands.begin(), bands.end()) == bands.end(),
            "Invalid GEQ");
    require(int(sends.size()) >= maxAux &&
                std::all_of(sends.begin(), sends.end(),
                            [](auto& tap) { return tap == "pre" || tap == "switch"; }),
            "Invalid sends");
    require(midHz.size() == 5 && midHz.front() > 0 && midHz.back() <= 20000 &&
                std::is_sorted(midHz.begin(), midHz.end()) &&
                std::adjacent_find(midHz.begin(), midHz.end()) == midHz.end(),
            "Invalid sweep");
    require(effects.size() >= 2 && effects.size() <= 32, "Invalid program count");
    for (auto& p : effects)
        require(!p.name.empty() && p.name.size() <= 18 && !p.parameter.empty() && p.low >= 0 &&
                    p.high > p.low && p.high <= 10000 &&
                    ((p.tapMinMs == 0 && p.tapMaxMs == 0) ||
                     (p.tapMinMs > 0 && p.tapMinMs < p.tapMaxMs && p.tapMaxMs <= 1000 &&
                      p.unit == "%" && p.high <= 75)) &&
                    (p.unit == "s" || p.unit == "ms" || p.unit == "Hz" || p.unit == "%"),
                "Invalid effect");
    for (auto name : {"mono_mic_line", "stereo_line"}) {
        const auto& t = types.at(name);
        auto e = t.at("eq");
        require((e == "fixed" || e == "sweep" || e == "none") && t.at("compressor").is_boolean() &&
                    t.at("insert").get<bool>() == (string(name) == "mono_mic_line"),
                "Invalid strip features");
    }
}
Kit readKit(const fs::path& root) {
    Kit k{};
    auto& s = k.spec;
    auto c = load(root / "console.json");
    s.inputs = integer(c.at("inputs"));
    s.aux = integer(c.at("aux"));
    s.minAux = integer(c.at("auxRange").at(0));
    s.maxAux = integer(c.at("auxRange").at(1));
    s.groups = c.at("subgroups").get<std::vector<string>>();
    s.types = c.at("templates");
    s.sends = c.at("sends").get<std::vector<string>>();
    for (auto& hz : c.at("midHz"))
        s.midHz.push_back(integer(hz));
    for (auto& p : c.at("effects")) {
        require(p.size() == 5 || p.size() == 7, "Invalid effect fields");
        Program effect{p.at(0), p.at(1), p.at(2), p.at(3), p.at(4)};
        if (p.size() == 7) {
            effect.tapMinMs = p.at(5);
            effect.tapMaxMs = p.at(6);
        }
        s.effects.push_back(std::move(effect));
    }
    for (auto& hz : c.at("graphicHz"))
        s.bands.push_back(integer(hz));
    for (auto& [key, val] : c.at("presets").items()) {
        int n = std::stoi(key);
        require(num(n) == key && val.size() == 2, "Preset format");
        s.presets[n] = {integer(val.at(0)), integer(val.at(1))};
    }
    s.counts = s.presets.at(s.inputs);
    s.validate();
    auto l = load(root / "layout.json");
    auto value = [&](string name, float low, float high) {
        float v = l.at(name).get<float>();
        require(v >= low && v <= high, "Invalid " + name);
        return v;
    };
    auto color = [&](string name) {
        auto hex = l.at(name).get<string>();
        require(hex.size() == 6 && hex.find_first_not_of("0123456789abcdefABCDEF") == string::npos,
                "Invalid color");
        return 0xff000000u | static_cast<unsigned>(std::stoul(hex, nullptr, 16));
    };
    k.theme = {value("pitch", 32, 46),
               value("row", 21, 30),
               value("knob", 13, 17),
               value("jacks", 80, 92),
               value("throw", 100, 140),
               value("panToMute", 22, 35),
               value("tapeHeight", 8, 32),
               value("channelKnobX", .49f, .55f),
               value("faderX", .38f, .43f),
               value("routeX", .79f, .82f),
               value("legend", 2, 3.2f),
               value("scale", 1.6f, 2.6f),
               value("overhead", 0, 36),
               color("labels"),
               color("panel"),
               color("bed"),
               color("rail"),
               {},
               value("midGap", 4, 9),
               value("fxGap", 4, 12),
               value("wood", 10, 22),
               value("masterWidth", 165, 245),
               value("groupGap", 4, 16),
               value("mainGap", 6, 18),
               value("ledRise", 1, 150),
               value("ledFall", 1, 200),
               value("keyRise", 1, 150),
               value("keyFall", 1, 200),
               value("compToHigh", 24, 36),
               value("lowToSend", 26, 40),
               value("monitorSpacing", 36, 46),
               value("phonesClearance", 28, 36),
               value("fxSpacing", 28, 40),
               value("subFaderGap", 1, 5),
               value("returnLane", 34, 46),
               value("mainLane", 30, 46),
               value("monitorKeyOffset", 18, 22),
               value("monitorKeySpacing", 10, 13),
               value("fxShift", 4, 10),
               value("tapeOverhang", 2, 5),
               color("tapeTint"),
               color("fxPaint"),
               color("fxAccent"),
               color("programPaint")};
    require(k.theme.monitorSpacing - k.theme.monitorKeyOffset >= 18.f,
            "PHONES MONO too close to CONTROL ROOM");
    auto assets = load(root / "assets.json");
    for (auto& [name, entry] : assets.items()) {
        auto bytes = entry.at("file").get<string>();
        auto file = fs::path(std::u8string(bytes.begin(), bytes.end()));
        require(!file.has_root_path() && std::find(file.begin(), file.end(), "..") == file.end(),
                "Invalid art path");
        Asset a{root / file, integer(entry.at("frames")), entry.at("width"), entry.at("x"),
                entry.at("y")};
        require((a.frames == 64 || a.frames == 1) && a.width >= (name == "enamel" ? 24 : 5) &&
                    a.width <= 128 && std::abs(a.x) <= 10 && std::abs(a.y) <= 10,
                "Invalid image dimensions");
        k.art.emplace(name, a);
    }
    for (auto id :
         {"iconDynamic",  "iconCondenser", "iconRibbon", "iconElectric", "iconBass",   "iconAcoustic",
          "iconDrums",    "iconKeys",      "grip",       "plugJack",     "plugXlr",    "sourceXlr",
          "sourceTS",     "sourceTRS",     "xlr",        "trs",          "out",        "lit",
          "key",          "off",           "amber",      "green",        "clip",       "enamel",
          "screw",        "walnut",        "redLed",     "phantomOn",    "phantomOff", "muteLit",
          "smallMuteLit", "slider",        "prekey",     "prelit",       "widekey",    "widelit",
          "meterOff",     "meterGreen",    "meterAmber", "meterRed",     "tape"})
        require(k.art.at(id).frames == 1, "Expected static art");
    for (auto id : {"gain", "comp", "pan", "freq", "eq", "aux", "fx", "channelFader", "subFader",
                    "forest", "fxFader", "masterFader"}) {
        auto name = l.at(id).get<string>();
        require(k.art.at(name).frames == (string(id).ends_with("Fader") ? 1 : 64),
                "Wrong frame count for " + name);
        k.theme.skins[id] = name;
    }
    return k;
}
Values Layout::defaults(bool zero) const {
    Values v{{"fx.time", .375f}};
    for (const auto& it : items)
        if (it.active())
            require(v.emplace(it.id, zero ? it.reset : it.initial).second, "Duplicate control " + it.id);
    return v;
}
Layout::FaderPair Layout::linkAt(float x, float y, const Values& controls, float zoom) const {
    for (const auto& pair : linkedFaders) {
        const auto& a = items[pair.left];
        const auto& b = items[pair.right];
        const float center = (a.box.x + a.box.w + b.box.x) * .5f;
        // Add a small screen-space margin to the gap while preserving individual cap grabs.
        const float gap = (b.box.x - a.box.x - a.box.w) * .5f;
        const float half = std::min(std::max(3.f / zoom, gap) + .75f / zoom, a.box.w * .36f);
        if (std::abs(x - center) > half)
            continue;
        const float topA = a.box.y + a.box.h * (1 - controls.at(a.id));
        const float topB = b.box.y + b.box.h * (1 - controls.at(b.id));
        if (y >= std::min(topA, topB) - 11.5f && y <= std::max(topA, topB) + 11.5f)
            return pair;
    }
    return {};
}
int Layout::hit(float x, float y) const {
    for (int i = int(items.size()) - 1; i >= 0; --i) {
        if (!items[i].active())
            continue;
        Rect touch = items[i].box;
        // A cap at either end still extends beyond its calibrated track.
        float over = items[i].type == Part::Fader    ? 11.5f
                     : items[i].type == Part::Slider ? geqCapHeight / 2
                                                     : 0;
        touch.y -= over;
        touch.h += 2 * over;
        if (touch.contains(x, y))
            return i;
    }
    return -1;
}
void restore(Values& fresh, const Values& old) {
    for (auto& [id, v] : fresh)
        if (old.contains(id))
            v = old.at(id);
}
void Camera::frame(Rect r, float width, float height) {
    x = r.x + r.w / 2;
    y = r.y + r.h / 2;
    if (r.w > 0.f && r.h > 0.f && width > 0.f && height > 0.f)
        z = std::min(width / r.w, height / r.h);
}
void Camera::zoom(float dx, float dy, float factor) {
    if (!std::isfinite(factor) || factor <= 0.f || z <= 0.f)
        return;
    float old = z;
    z = std::clamp(z * factor, .15f, 17.f);
    x += dx * (1 / old - 1 / z);
    y += dy * (1 / old - 1 / z);
}
float db(float v) {
    for (size_t i = 1; i < marks.size(); ++i)
        if (v >= positions[i])
            return std::lerp(marks[i], marks[i - 1],
                             (v - positions[i]) / (positions[i - 1] - positions[i]));
    return marks.back();
}
float approach(float brightness, float target, float elapsedMs, float riseMs, float fallMs) {
    // Traverse 90 percent of the remaining optical change in the specified time.
    if (brightness == target)
        return target;
    if (!std::isfinite(elapsedMs) || elapsedMs <= 0.f)
        return brightness;
    const float tau = target > brightness ? riseMs : fallMs;
    if (!std::isfinite(tau) || tau <= 0.f)
        return target;
    float delta = (brightness - target) * std::exp(-2.302585f * elapsedMs / tau);
    return std::abs(delta) < .002f ? target : target + delta;
}
float Spec::frequency(float v) const {
    if (midHz.size() < 5)
        return midHz.empty() ? 1000.f : float(midHz.front());
    float x = (std::isfinite(v) ? clamp(v) : 0.f) * 4.f;
    int i = std::clamp(int(x), 0, 3);
    return midHz[i] * std::pow(float(midHz[i + 1]) / midHz[i], x - i);
}
string frequencyLabel(float hz) {
    int rounded = int(std::round(hz));
    if (rounded < 1000)
        return num(rounded) + "Hz";
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.3gkHz", rounded / 1000.0);
    return buf;
}
string Spec::parameter(float selection, float value) const {
    auto& effect = effects[program(selection)];
    char buf[32];
    std::snprintf(buf, sizeof buf, effect.unit == "ms" || effect.unit == "%" ? "%.0f" : "%.2f",
                  double(std::lerp(effect.low, effect.high, value)));
    return effect.parameter + "  " + buf + " " + effect.unit;
}
string readout(const Item& it, float v, const Spec& spec, const Values& state) {
    auto unit = [](float n, const char* format) {
        char buf[48];
        std::snprintf(buf, sizeof buf, format, double(n));
        return string(buf);
    };
    const string& id = it.id;
    if (id == "fx.select")
        return spec.effects.empty() ? string{} : spec.effects[spec.program(v)].name;
    if (id == "fx.value") {
        auto itSel = state.find("fx.select");
        return spec.effects.empty() ? string{}
                                    : spec.parameter(itSel == state.end() ? 0.f : itSel->second, v);
    }
    if (id.ends_with(".pad"))
        return v ? padLegend() : "OFF";
    if (id == "room.dim")
        return v ? "−20 dB" : "OFF";
    if (id.ends_with(".polarity"))
        return v ? "INVERTED" : "NORMAL";
    if (id == "geq.main")
        return v ? "MAIN" : "AUX 1/2";
    if (id.ends_with(".mic"))
        return v ? "MIC" : "LINE";
    if (it.type == Part::Button)
        return v > .5f ? "ON" : "OFF";
    if (it.type == Part::Fader)
        return v == 0 ? "-∞ dB" : unit(db(v), "%+.1f dB");
    if (id.ends_with(".pan"))
        return std::abs(v - .5f) < .005f ? "CENTER"
                                         : unit(std::abs(v - .5f) * 200, v < .5f ? "L %.0f" : "R %.0f");
    if (id.ends_with(".gain")) {
        auto itMic = state.find(id.substr(0, id.find('.')) + ".mic");
        bool mic = itMic == state.end() || itMic->second != 0.f;
        float dbVal = preampGainDb(v, mic);
        if (std::abs(dbVal) < .05f)
            dbVal = 0.f;
        return unit(dbVal, "%+.1f dB");
    }
    if (id.ends_with(".freq"))
        return frequencyLabel(spec.frequency(v));
    if (it.isSend())
        return v == 0 ? "-∞ dB" : unit(20 * std::log10(sendGain(v)), "%+.1f dB");
    if (it.skin == "eq")
        return unit(channelEq::gainDb(v), "%+.1f dB");
    if (it.type == Part::Slider)
        return unit((v - .5f) * 30, "%+.1f dB");
    if (it.skin == "comp")
        return unit(v * 100, "%.0f%%");
    return v == 0 ? "-∞ dB" : unit(10 + 30 * std::log10(v), "%+.1f dB");
}
bool isOutputSocket(const string& id) {
    return findOutputSocket(id) != nullptr;
}
bool isStereoOutputSocket(const string& id) {
    const auto* m = findOutputSocket(id);
    return m != nullptr && m->stereoPair;
}
bool socketMatchesAudition(const string& socketId, AuditionTarget target) {
    if (target.bus == AuditionBus::None)
        return false;
    const auto* m = findOutputSocket(socketId);
    if (!m || m->bus != target.bus)
        return false;
    return target.legs == AuditionLegs::Stereo || m->leg == target.legs;
}
AuditionTarget auditionFromSocket(const string& socketId, bool singleLeg) {
    const auto* m = findOutputSocket(socketId);
    if (!m)
        return {AuditionBus::None, AuditionLegs::Stereo};
    return {m->bus, (m->stereoPair && singleLeg) ? m->leg : AuditionLegs::Stereo};
}
AuditionTarget reconcileAudition(AuditionTarget target, const Spec& spec) {
    switch (target.bus) {
    case AuditionBus::None:
        return {AuditionBus::None, AuditionLegs::Stereo};
    case AuditionBus::Main:
    case AuditionBus::Room:
        return target;
    case AuditionBus::Phones:
    case AuditionBus::Fx:
        return {target.bus, AuditionLegs::Stereo};
    case AuditionBus::SubA:
        return spec.groups.size() >= 1 ? target
                                       : AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo};
    case AuditionBus::SubB:
        return spec.groups.size() >= 2 ? target
                                       : AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo};
    case AuditionBus::Aux1:
    case AuditionBus::Aux2:
    case AuditionBus::Aux3:
    case AuditionBus::Aux4: {
        int auxNum = target.bus == AuditionBus::Aux1 ? 1
                   : target.bus == AuditionBus::Aux2 ? 2
                   : target.bus == AuditionBus::Aux3 ? 3
                                                     : 4;
        return auxNum <= spec.aux ? AuditionTarget{target.bus, AuditionLegs::Stereo}
                                  : AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo};
    }
    }
    return {AuditionBus::Main, AuditionLegs::Stereo};
}
string outputSocketLabel(const string& socketId) {
    const auto* m = findOutputSocket(socketId);
    return m ? string(m->label) : string{};
}
} // namespace lab
