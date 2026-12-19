// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace lab {
using std::string;
using Json = nlohmann::json;
namespace fs = std::filesystem;
using Values = std::map<string, float>;
using Counts = std::array<int, 2>;
struct Program {
    string name, parameter, unit;
    float low, high;
    float tapMinMs = 0, tapMaxMs = 0;
    bool acceptsTap() const { return tapMaxMs > 0; }
    float delayMs(float seconds) const {
        float ms = seconds * 1000.f;
        if (!acceptsTap())
            return 0;
        while (ms > tapMaxMs && ms * .5f >= tapMinMs)
            ms *= .5f;
        return std::clamp(ms, tapMinMs, tapMaxMs);
    }
};
struct Spec {
    int inputs{}, aux{}, minAux{}, maxAux{};
    Counts counts{};
    std::map<int, Counts> presets;
    std::vector<string> groups;
    std::vector<int> bands;
    Json types;
    std::vector<string> sends;
    std::vector<int> midHz;
    std::vector<Program> effects;
    int program(float v) const {
        if (effects.size() <= 1)
            return 0;
        const float c = std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0.f;
        return std::clamp(int(std::round(c * float(effects.size() - 1))), 0, int(effects.size()) - 1);
    }
    float snap(float v) const {
        return effects.size() <= 1 ? 0.f : program(v) / float(effects.size() - 1);
    }
    float frequency(float v) const;
    string parameter(float selection, float value) const;
    void validate() const;
};
struct Theme {
    float pitch, row, knob, jacks, travel, panToMute, tapeHeight, knobX, faderX, routeX, legend, scale,
        wash;
    unsigned labels, panel, bed, rail;
    std::map<string, string> skins;
    float midGap, fxGap, wood, masterWidth, groupGap, mainGap, ledRise, ledFall, keyRise, keyFall;
    float compToHigh, lowToSend, monitorSpacing, phonesClearance, fxSpacing, subFaderGap;
    float returnLane, mainLane, monitorKeyOffset, monitorKeySpacing, fxShift, tapeOverhang;
    unsigned tapeTint, fxPaint, fxAccent, programPaint;
};
struct Asset {
    fs::path path;
    int frames;
    float width, x, y;
};
struct Kit {
    Spec spec;
    Theme theme;
    std::map<string, Asset> art;
};
Kit readKit(const fs::path& root);
enum class Part { Pot, Button, Fader, Slider, Tape, Socket, Lamp, Display, Meter, Text, Line, Symbol };
struct Rect {
    float x, y, w, h;
    bool contains(float a, float b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
struct Item {
    Part type;
    Rect box;
    string id, label, skin;
    float initial = 0, reset = 0;
    bool active() const { return type <= Part::Slider; }
    bool isSend() const {
        return type == Part::Pot &&
               (skin == "aux" || skin == "forest" || (skin == "fx" && id != "fx.select"));
    }
};
struct Strip {
    string id, number;
    bool stereo;
};
struct Layout {
    float w{}, h{}, master{}, bed{}, pitch{}, firstSend{};
    Rect tape, processor, directory, monitor;
    Rect fxHelp{};
    std::vector<float> columns;
    std::vector<Item> items;
    struct FaderPair { int left = -1, right = -1; };
    std::vector<FaderPair> linkedFaders;
    FaderPair linkAt(float x, float y, const Values& controls, float zoom) const;
    std::vector<Strip> strips;
    Values defaults(bool zero = false) const;
    int hit(float x, float y) const;
};
Layout compose(const Spec&, const Theme&);
void restore(Values& fresh, const Values& previous);
struct MonitorSource {
    enum class Kind { Main, Channel, Aux, Group, Fx, Return, Master };
    Kind kind = Kind::Main;
    size_t index = 0, count = 0;
    // Equal counts and the same last solo can still describe different mixes.
    std::uint64_t members = 0;
    bool operator==(const MonitorSource&) const = default;
    void add(Kind source, size_t position = 0) noexcept {
        if (kind == Kind::Channel && source != Kind::Channel)
            return;
        if (source == Kind::Channel && kind != source) {
            count = 0;
            members = 0;
        }
        // PFL uses strip indices. AFL gives each bus kind its own byte.
        const auto bit = source == Kind::Channel ? position : size_t(source) * 8 + position;
        members |= std::uint64_t{1} << bit;
        kind = source;
        index = position;
        ++count;
    }
    string label(const Layout& layout) const;
};
struct Snapshot {
    Values lamps;
    bool listening = false, afl = false;
    MonitorSource monitor;
    std::array<float, 2> monitorPeaks{};
};
class MeterHold {
  public:
    void update(bool enabled, const Snapshot& meters, double seconds);
    int segment(size_t side) const { return peaks_[side].segment; }

  private:
    struct Peak {
        int segment = 0; // One-based from the bottom. Zero means no marker.
        double dropAt = 0;
    };
    std::array<Peak, 2> peaks_{};
    MonitorSource source_;
};
class TapTempo {
  public:
    void restart(double seconds);
    void tap(double seconds);
    float tappedTime(const Program& program, float previous) const;
    float lamp(const Spec&, const Values&, double seconds) const;

  private:
    double start = 0, last = -1, period = 0;
    std::array<double, 4> intervals{};
    int count = 0, next = 0;
};
struct Feed {
    float left = 0, right = 0;
};
Snapshot simulate(const Spec&, const Layout&, const Values&, double time, const TapTempo& tempo = {},
                  const std::vector<Feed>& sources = {});
// Frame 32 is noon. The clockwise half of the rotary sheet contains 31 steps.
inline constexpr float sendUnity = .5f + 16.f / 62.f;
float sendGain(float position);
inline constexpr float micGainMaxDb = 72.f;
inline constexpr float lineGainOffsetDb = -20.f;
inline constexpr float lineGainUnityPos = -lineGainOffsetDb / micGainMaxDb;
inline constexpr float vuReferenceDbfs = -18.f;
inline float preampGainDb(float normPos, bool isMic) noexcept {
    const float v = std::clamp(normPos, 0.f, 1.f);
    return isMic ? (micGainMaxDb * v) : (micGainMaxDb * v + lineGainOffsetDb);
}
inline constexpr std::array<int, 12> meterDb{15, 10, 6, 3, 0, -3, -6, -12, -18, -24, -36, -48};
int meterSegments(float level);
inline constexpr float faderCapWidth = 12.f;
inline constexpr char boardName[] = "ConsoleLab AM2442";
inline constexpr float geqCapWidth = 4.2f, geqCapHeight = 9.6f, geqSlotWidth = 6.2f, geqOverhang = 6.f;
constexpr float unity = .76f;
float db(float v);
string readout(const Item&, float, const Spec&, const Values&);
string frequencyLabel(float);
float approach(float brightness, float target, float elapsedMs, float riseMs, float fallMs);
inline string num(int i) {
    return std::to_string(i);
}
inline constexpr int padReductionDb = 20;
inline string padLegend() {
    return "−" + num(padReductionDb) + " dB";
}
inline string groupPair(int index) {
    return num(2 * index + 1) + "-" + num(2 * index + 2);
}
inline string auxName(int a) {
    return "aux" + num(a + 1);
}
inline float clamp(float v) {
    return std::clamp(v, 0.f, 1.f);
}
inline constexpr std::array<float, 12> marks{10, 6, 3, 0, -3, -6, -10, -15, -20, -30, -40, -100};
inline constexpr std::array<float, 12> positions{1,    .91f, .835f, unity, .685f, .61f,
                                                 .52f, .43f, .34f,  .23f,  .13f,  0};
struct Camera {
    float x = 0, y = 0, z = 1;
    void frame(Rect r, float width, float height);
    void zoom(float dx, float dy, float factor);
};
enum class AuditionBus { None, Main, Room, Phones, SubA, SubB, Aux1, Aux2, Aux3, Aux4, Fx };
enum class AuditionLegs { Stereo, LeftOnly, RightOnly };
struct AuditionTarget {
    AuditionBus bus = AuditionBus::Main;
    AuditionLegs legs = AuditionLegs::Stereo;
    bool operator==(const AuditionTarget&) const = default;
};
bool isOutputSocket(const string& id);
bool isStereoOutputSocket(const string& id);
bool socketMatchesAudition(const string& socketId, AuditionTarget target);
AuditionTarget auditionFromSocket(const string& socketId, bool singleLeg);
AuditionTarget reconcileAudition(AuditionTarget target, const Spec& spec);
string outputSocketLabel(const string& socketId);
} // namespace lab
