// SPDX-License-Identifier: GPL-3.0-or-later
#include "console.hpp"

namespace lab {
namespace {
// Deterministic envelope model for silent demonstrations, never samples or audio.
struct Stereo {
    float l = 0, r = 0;
    Stereo scaled(float factor) const { return {l * factor, r * factor}; }
    float peak() const { return std::max(std::abs(l), std::abs(r)); }
    Stereo mono() const {
        const float sum = (l + r) * .5f;
        return {sum, sum};
    }
    void add(Stereo b) {
        l += b.l;
        r += b.r;
    }
};
float amp(float decibels) {
    return std::pow(10.f, decibels / 20.f);
}
float taper(float v) {
    return v == 0 ? 0 : amp(db(v));
}
float monitorGain(float v) {
    return 3.162278f * v * std::sqrt(v);
}
} // namespace

float sendGain(float position) {
    // A linear zero at the bottom and exponential rise to +10 dB at full travel.
    static const float slope = (.5f + std::log10(sendUnity)) / (1 - sendUnity);
    return (position / sendUnity) * std::pow(10.f, slope * (position - sendUnity));
}

string MonitorSource::label(const Layout& layout) const {
    if (kind == Kind::Channel) {
        if (count > 1)
            return "PFL · " + std::to_string(count) + " channels";
        return index < layout.strips.size() ? "PFL · CH " + layout.strips[index].number : "PFL";
    }
    if (count > 1)
        return "AFL · " + std::to_string(count) + " buses";
    switch (kind) {
    case Kind::Aux: return "AFL · AUX " + std::to_string(index + 1);
    case Kind::Group: return "AFL · SUB " + std::to_string(index * 2 + 1) + "-" + std::to_string(index * 2 + 2);
    case Kind::Fx: return "AFL · FX";
    case Kind::Return: return "AFL · FX RETURN";
    case Kind::Master: return "AFL · MAIN";
    default: return "MAIN";
    }
}

float TapTempo::tappedTime(const Program& program, float previous) const {
    if (period <= 0 || !program.acceptsTap())
        return previous;
    return program.delayMs(float(period)) * .001f;
}

void TapTempo::restart(double seconds) {
    *this = {};
    start = seconds;
}

float TapTempo::lamp(const Spec& spec, const Values& controls, double seconds) const {
    const auto sel = controls.find("fx.select");
    if (sel == controls.end())
        return 0;
    const auto& program = spec.effects[spec.program(sel->second)];
    if (!program.acceptsTap())
        return 0;
    // Follow the actual repeat interval, including the program's subdivisions.
    const auto time = controls.find("fx.time");
    const double beat = program.delayMs(time == controls.end() ? .375f : time->second) * .001;
    const double elapsed = seconds - (last >= 0 ? last : start);
    return elapsed >= 0 && std::fmod(elapsed + 1e-6, beat) < std::min(.085, beat * .45) ? 1.f : 0.f;
}

void TapTempo::tap(double seconds) {
    double dt = seconds - last;
    if (last < 0) {
        last = seconds;
        return;
    }
    if (dt < .2 - 1e-6)
        return;
    last = seconds;
    if (dt > 2 || (period && std::abs(dt - period) > .2 * period)) {
        count = next = 0;
        period = 0;
    }
    if (dt > 2)
        return;
    intervals[next] = dt;
    next = (next + 1) % int(intervals.size());
    count = std::min(count + 1, int(intervals.size()));
    period = 0;
    for (int i = 0; i < count; ++i)
        period += intervals[i] / count;
}

int meterSegments(float level) {
    static const auto thresholds = [] {
        std::array<float, meterDb.size()> result{};
        std::transform(meterDb.rbegin(), meterDb.rend(), result.begin(),
                       [](int value) { return amp(float(value) + vuReferenceDbfs); });
        return result;
    }();
    return int(std::upper_bound(thresholds.begin(), thresholds.end(), level) - thresholds.begin());
}
void MeterHold::update(bool enabled, const Snapshot& meters, double seconds) {
    if (!enabled || source_ != meters.monitor) {
        peaks_ = {};
        source_ = meters.monitor;
    }
    if (!enabled)
        return;
    constexpr double step = .03; // A full-scale fall takes about a third of a second.
    for (size_t side = 0; side < peaks_.size(); ++side) {
        auto& peak = peaks_[side];
        const int incoming = meterSegments(meters.monitorPeaks[side]);
        // Catch up after slow frames, bounded by the number of LEDs.
        while (peak.segment && seconds >= peak.dropAt) {
            --peak.segment;
            peak.dropAt += step;
        }
        if (incoming && incoming >= peak.segment)
            peak = {incoming, seconds + 3.0};
    }
}

Snapshot simulate(const Spec& s, const Layout& layout, const Values& v, double time,
                  const TapTempo& tempo, const std::vector<Feed>& sources) {
    Snapshot out;
    auto& lamp = out.lamps;
    lamp["fx.beat"] = tempo.lamp(s, v, time);
    std::map<string, Stereo> buses;
    auto read = [&](const string& key, float fallback = 0.f) {
        auto it = v.find(key);
        return it == v.end() ? fallback : it->second;
    };
    auto assign = [&](const string& id, Stereo signal) {
        if (read(id + ".main"))
            buses["main"].add(signal);
        for (const auto& g : s.groups)
            if (read(id + ".sub" + g))
                buses["sub" + g].add(signal);
    };
    int index = 0;
    Stereo solo;
    float fx = 0;
    for (auto& channel : layout.strips) {
        const auto& id = channel.id;
        auto get = [&](const string& param, float fallback = 0.f) {
            return read(id + "." + param, fallback);
        };
        const float n = float(++index);
        const float phase = float(time) * (1.7f + .217f * n) + n * 1.89f;
        const bool stereo = channel.stereo && !get("mic");
        Stereo input{};
        if (sources.empty()) {
            float a = .052f + .044f * std::sin(phase);
            input = {a, stereo ? a * (.75f + .24f * std::cos(phase)) : a};
        } else if (size_t(index) <= sources.size()) {
            const auto& feed = sources[index - 1];
            input = {feed.left, feed.right};
        }
        float trim = amp(get("gain") * micGainMaxDb - 36.f - (get("pad") ? padReductionDb : 0.f));
        if (!get("mic"))
            trim *= .9f;
        float raw = input.peak() * trim;
        lamp[id + ".sig"] = raw;
        float comp = get("comp");
        float reduction = comp * std::max(0.f, 20 * std::log10(.0001f + raw) + 32);
        lamp[id + ".gr"] = reduction / 12;
        float tone = (get("low", .5f) - .5f) * 8 +
                     (get("mid", .5f) - .5f) * (5 + std::log2(s.frequency(get("freq", .5f)) / 250.f)) +
                     (get("hi", .5f) - .5f) * 6 - 2 * get("cut");
        Stereo pre =
            input.scaled(trim * amp(tone - reduction + comp * 4) * (get("polarity") ? -1.f : 1.f));
        if (get("pfl")) {
            out.listening = true;
            out.monitor.add(MonitorSource::Kind::Channel, size_t(index - 1));
            solo.add(pre);
        }
        Stereo post = pre.scaled(get("mute") ? 0.f : taper(get("level")));
        for (int i = 0; i < s.aux; ++i) {
            auto key = auxName(i);
            Stereo tap = (s.sends[i] == "pre" || get(key + ".pre")) ? pre : post;
            float mono = (tap.l + tap.r) * .5f * sendGain(get(key));
            buses[key].add({mono, mono});
        }
        fx += sendGain(get("fx")) * (post.l + post.r) * .5f;
        float pan = get("pan");
        Stereo mix =
            stereo ? Stereo{post.l * clamp(2 - 2 * pan), post.r * clamp(2 * pan)}
                   : Stereo{post.l * std::cos(pan * 1.57079633f), post.r * std::sin(pan * 1.57079633f)};
        assign(id, mix);
    }
    Stereo after;
    auto measure = [&](const string& id, Stereo signal) {
        lamp[id + ".l"] = std::abs(signal.l);
        lamp[id + ".r"] = std::abs(signal.r);
    };
    auto listen = [&](const string& id, Stereo signal, MonitorSource::Kind kind, size_t position = 0) {
        lamp[id + ".sig"] = signal.peak();
        measure(id, signal);
        if (read(id + ".afl")) {
            out.afl = true;
            out.monitor.add(kind, position);
            after.add(signal);
        }
    };
    auto level = [&](const string& id, bool rotary = false) {
        float pos = read(id + ".level");
        return read(id + ".mute") ? 0.f : (rotary ? sendGain(pos) : taper(pos));
    };
    fx *= level("fx", true);
    listen("fx", {fx, fx}, MonitorSource::Kind::Fx);
    // Illustrate a stereo wet return without any audio buffers or feedback to the FX bus.
    float preset = float(s.program(read("fx.select")));
    float value = read("fx.value");
    float wet = fx * (.18f + .42f * value) * (.88f + .12f * std::cos(preset));
    Stereo ret = Stereo{wet, wet * (.87f + .12f * std::sin(preset + value))}.scaled(level("return"));
    listen("return", ret, MonitorSource::Kind::Return);
    assign("return", ret);
    for (int a = 0; a < s.aux; ++a) {
        string id = auxName(a);
        float amount = (ret.l + ret.r) * .5f * sendGain(read("return." + id));
        buses[id].add({amount, amount});
    }
    for (size_t group = 0; group < s.groups.size(); ++group) {
        string id = "sub" + s.groups[group];
        Stereo sub = buses[id];
        if (read(id + ".mute"))
            sub = {};
        else {
            sub.l *= taper(read(id + ".left.level"));
            sub.r *= taper(read(id + ".right.level"));
        }
        listen(id, sub, MonitorSource::Kind::Group, group);
        if (read(id + ".main"))
            buses["main"].add(sub);
    }
    float equalizer = 1;
    if (!read("bypass")) {
        float sum = 0;
        for (int i = 0; i < int(s.bands.size()); ++i)
            sum += read("geq" + num(i)) - .5f;
        equalizer = amp(30 * sum / float(s.bands.size()));
    }
    bool onMain = read("geq.main") != 0;
    for (int a = 0; a < s.aux; ++a) {
        string id = auxName(a);
        float filter = !onMain && a < 2 ? equalizer : 1;
        listen(id, buses[id].scaled(level(id, true) * filter), MonitorSource::Kind::Aux, size_t(a));
    }
    auto main = buses["main"].scaled(level("main") * (onMain ? equalizer : 1.f));
    listen("main", main, MonitorSource::Kind::Master);
    Stereo monitor = out.listening ? solo : out.afl ? after : main;
    lamp["L"] = std::abs(monitor.l);
    lamp["R"] = std::abs(monitor.r);
    out.monitorPeaks = {lamp["L"], lamp["R"]};
    auto output = [&](const string& id, float attenuation) {
        auto feed = read(id + ".mono") ? monitor.mono() : monitor;
        feed = feed.scaled(monitorGain(read(id)) * attenuation);
        measure(id, feed);
        lamp[id] = feed.peak();
    };
    const float roomGain = read("room.dim") ? amp(-20) : 1.f;
    output("room", read("room.mute") ? 0.f : roomGain);
    output("phones", 1.f);
    return out;
}
} // namespace lab
