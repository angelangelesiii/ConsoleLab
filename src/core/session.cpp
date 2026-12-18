// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.hpp"
#include <bit>
#include <fstream>
#include <cstdint>

namespace lab {
namespace {
constexpr size_t fanout = 8;
}
void Envelope::build() {
    overview.clear();
    for (auto& bin : bins) {
        if (bin.low > bin.high)
            bin = {0, 0, 0};
        else {
            const float peakAbs = std::max(-bin.low, bin.high);
            if (bin.rms <= 0.f)
                bin.rms = peakAbs * 0.55f;
            else
                bin.rms = std::min(bin.rms, peakAbs);
        }
    }
    while ((overview.empty() ? bins : overview.back()).size() >= fanout) {
        const auto& src = overview.empty() ? bins : overview.back();
        std::vector<Peak> next(src.size() / fanout);
        for (size_t i = 0; i < next.size(); ++i) {
            float sumSq = 0.f;
            for (size_t k = 0; k < fanout; ++k) {
                const auto& child = src[i * fanout + k];
                next[i].low = std::min(next[i].low, child.low);
                next[i].high = std::max(next[i].high, child.high);
                sumSq += child.rms * child.rms;
            }
            next[i].rms = std::sqrt(sumSq / float(fanout));
        }
        overview.push_back(std::move(next));
    }
}
// Fold complete blocks only. At either edge use finer bins so a transient
// cannot leak across a cut. Both arguments are fractions of the clip.
Peak Envelope::range(double from, double to) const {
    double count = double(bins.size());
    size_t a = size_t(std::clamp(from, 0., 1.) * count);
    size_t b = size_t(std::ceil(std::clamp(to, 0., 1.) * count));
    if (a >= b || from >= to)
        return {0, 0, 0};
    if (a + 1 == b)
        return bins[a];
    Peak peak;
    double sumSq = 0.0;
    double weightSum = 0.0;
    double blockWeight = 1.0;
    auto accum = [&](const Peak& p) {
        peak.low = std::min(peak.low, p.low);
        peak.high = std::max(peak.high, p.high);
        sumSq += double(p.rms) * double(p.rms) * blockWeight;
        weightSum += blockWeight;
    };
    for (size_t level = 0; a < b; ++level) {
        const auto& data = level ? overview[level - 1] : bins;
        while (a < b && (a % fanout || level == overview.size()))
            accum(data[a++]);
        while (a < b && b % fanout)
            accum(data[--b]);
        a /= fanout;
        b /= fanout;
        blockWeight *= double(fanout);
    }
    peak.rms = weightSum > 0.0 ? float(std::sqrt(sumSq / weightSum)) : 0.f;
    const float peakAbs = std::max(-peak.low, peak.high);
    peak.rms = std::min(peak.rms, peakAbs);
    return peak;
}
float Clip::at(double seconds, unsigned channel) const {
    if (offline)
        return 0;
    double local = seconds - start;
    if (local < 0 || local >= length)
        return 0;
    if (channel >= traces.size() || traces[channel].bins.empty())
        return 0;
    const auto& bins = traces[channel].bins;
    const double srcDur = sourceDuration > 0.0 ? sourceDuration : length;
    if (srcDur <= 0.0)
        return 0;
    const double frac = std::clamp((local + sourceOffset) / srcDur, 0.0, 1.0);
    auto peak = bins[std::min(bins.size() - 1, size_t(frac * double(bins.size())))];
    return std::max(-peak.low, peak.high);
}
double Session::duration() const {
    double end = 0;
    for (auto& t : tracks)
        for (auto& clip : t.clips)
            end = std::max(end, clip.start + clip.length);
    return end;
}
void Session::play() {
    paused = false;
    if (cycling && (cursor >= loopOut || cursor < loopIn))
        cursor = loopIn;
    if (cursor >= duration())
        cursor = 0;
    playing = duration() > 0;
}
void Session::advance(double delta) {
    if (!playing)
        return;
    cursor += std::max(0., delta);
    if (cycling && loopOut > loopIn && cursor >= loopOut)
        cursor = loopIn + std::fmod(cursor - loopIn, loopOut - loopIn);
    if (cursor >= duration()) {
        cursor = duration();
        playing = false;
    }
}
void Session::setLoop(double a, double b) {
    double end = duration();
    double gap = std::min(end, .05);
    loopIn = std::clamp(std::min(a, b), 0., end - gap);
    loopOut = std::min(end, std::max({a, b, loopIn + gap}));
}
void Session::append(std::vector<Track> added) {
    appendAt(std::move(added), 0.0, -1);
}
void Session::appendAt(std::vector<Track> added, double startSeconds, int targetTrackIndex) {
    if (added.empty())
        return;
    const double offset = std::isfinite(startSeconds) ? std::max(0.0, startSeconds) : 0.0;
    if (demo) {
        tracks.clear();
        demo = false;
        cursor = 0;
        cycling = playing = paused = false;
        targetTrackIndex = -1;
    }
    if (targetTrackIndex >= 0 && targetTrackIndex < int(tracks.size()) && added.size() == 1 &&
        added[0].channels == tracks[targetTrackIndex].channels && !added[0].clips.empty()) {
        auto& target = tracks[targetTrackIndex];
        bool overlaps = false;
        for (const auto& incoming : added[0].clips) {
            const double a0 = incoming.start + offset;
            const double a1 = a0 + incoming.length;
            for (const auto& existing : target.clips) {
                const double b0 = existing.start;
                const double b1 = b0 + existing.length;
                if (a0 < b1 - 1e-6 && b0 < a1 - 1e-6) {
                    overlaps = true;
                    break;
                }
            }
            if (overlaps)
                break;
        }
        if (!overlaps) {
            ++revision;
            for (auto& clip : added[0].clips) {
                clip.start += offset;
                target.clips.push_back(std::move(clip));
            }
            std::sort(target.clips.begin(), target.clips.end(),
                      [](const Clip& a, const Clip& b) { return a.start < b.start; });
            return;
        }
    }
    bool empty = tracks.empty();
    ++revision;
    for (auto& t : added) {
        t.id = nextId++;
        t.color = unsigned(tracks.size() % trackColors);
        for (auto& clip : t.clips)
            clip.start += offset;
        tracks.push_back(std::move(t));
    }
    if (empty)
        setLoop(0, duration());
}
bool Session::moveTrack(size_t from, size_t to) {
    if (from >= tracks.size() || to >= tracks.size() || from == to)
        return false;
    Track item = std::move(tracks[from]);
    tracks.erase(tracks.begin() + static_cast<std::ptrdiff_t>(from));
    tracks.insert(tracks.begin() + static_cast<std::ptrdiff_t>(to), std::move(item));
    ++revision;
    return true;
}
bool Session::setTrackColor(TrackId id, unsigned color) {
    if (id == 0)
        return false;
    for (auto& t : tracks) {
        if (t.id == id) {
            t.color = color % trackColors;
            ++revision;
            return true;
        }
    }
    return false;
}
bool Session::canMoveClipToTrack(size_t fromTrack, size_t clipIdx, size_t toTrack,
                                 double newStart) const {
    if (fromTrack >= tracks.size() || toTrack >= tracks.size() ||
        clipIdx >= tracks[fromTrack].clips.size() || !std::isfinite(newStart) || newStart < 0.0)
        return false;
    const auto& srcTrack = tracks[fromTrack];
    const auto& dstTrack = tracks[toTrack];
    if (srcTrack.channels != dstTrack.channels)
        return false;
    const double a0 = newStart;
    const double a1 = a0 + srcTrack.clips[clipIdx].length;
    for (size_t i = 0; i < dstTrack.clips.size(); ++i) {
        if (fromTrack == toTrack && i == clipIdx)
            continue;
        const double b0 = dstTrack.clips[i].start;
        const double b1 = b0 + dstTrack.clips[i].length;
        if (a0 < b1 - 1e-6 && b0 < a1 - 1e-6)
            return false;
    }
    return true;
}
bool Session::moveClipToTrack(size_t fromTrack, size_t clipIdx, size_t toTrack, double newStart) {
    if (!canMoveClipToTrack(fromTrack, clipIdx, toTrack, newStart))
        return false;
    Clip moved = std::move(tracks[fromTrack].clips[clipIdx]);
    tracks[fromTrack].clips.erase(tracks[fromTrack].clips.begin() +
                                  static_cast<std::ptrdiff_t>(clipIdx));
    moved.start = std::max(0.0, newStart);
    auto& dstClips = tracks[toTrack].clips;
    dstClips.push_back(std::move(moved));
    std::sort(dstClips.begin(), dstClips.end(),
              [](const Clip& a, const Clip& b) { return a.start < b.start; });
    return true;
}
void Session::setAllOn(bool on) {
    for (auto& t : tracks)
        t.on = on;
}
void Session::soloOn(const std::vector<size_t>& indices) {
    for (auto& t : tracks)
        t.on = false;
    for (size_t idx : indices)
        if (idx < tracks.size())
            tracks[idx].on = true;
}
void Session::setSelectedOn(const std::vector<size_t>& indices, bool on) {
    for (size_t idx : indices)
        if (idx < tracks.size())
            tracks[idx].on = on;
}
bool Session::trimClipLeft(size_t trackIdx, size_t clipIdx, double newStart) {
    if (trackIdx >= tracks.size() || clipIdx >= tracks[trackIdx].clips.size() || !std::isfinite(newStart))
        return false;
    auto& clips = tracks[trackIdx].clips;
    auto& clip = clips[clipIdx];
    const double srcDur = clip.sourceDuration > 0.0 ? clip.sourceDuration : (clip.sourceOffset + clip.length);
    if (srcDur <= 0.0)
        return false;
    if (clip.sourceDuration <= 0.0)
        clip.sourceDuration = srcDur;
    const double end = clip.start + clip.length;
    const double minLen = std::min(0.05, srcDur);
    const double prevEnd = clipIdx > 0 ? clips[clipIdx - 1].start + clips[clipIdx - 1].length : 0.0;
    const double minStart = std::max({0.0, clip.start - clip.sourceOffset, prevEnd});
    const double maxStart = std::max(minStart, end - minLen);
    const double clamped = std::clamp(newStart, minStart, maxStart);
    const double delta = clamped - clip.start;
    if (std::abs(delta) < 1e-9)
        return false;
    clip.start = clamped;
    clip.sourceOffset = std::clamp(clip.sourceOffset + delta, 0.0, std::max(0.0, srcDur - minLen));
    clip.length = std::max(minLen, end - clamped);
    return true;
}
bool Session::trimClipRight(size_t trackIdx, size_t clipIdx, double newEnd) {
    if (trackIdx >= tracks.size() || clipIdx >= tracks[trackIdx].clips.size() || !std::isfinite(newEnd))
        return false;
    auto& clips = tracks[trackIdx].clips;
    auto& clip = clips[clipIdx];
    const double srcDur = clip.sourceDuration > 0.0 ? clip.sourceDuration : (clip.sourceOffset + clip.length);
    if (srcDur <= 0.0)
        return false;
    if (clip.sourceDuration <= 0.0)
        clip.sourceDuration = srcDur;
    const double minLen = std::min(0.05, srcDur);
    const double minEnd = clip.start + minLen;
    double maxEnd = clip.start + std::max(minLen, srcDur - clip.sourceOffset);
    if (clipIdx + 1 < clips.size())
        maxEnd = std::min(maxEnd, clips[clipIdx + 1].start);
    const double clamped = std::clamp(newEnd, minEnd, std::max(minEnd, maxEnd));
    const double newLen = clamped - clip.start;
    if (std::abs(newLen - clip.length) < 1e-9)
        return false;
    clip.length = newLen;
    const double end = duration();
    if (end > 0.0) {
        cursor = std::min(cursor, end);
        if (loopOut > end || loopIn >= end)
            setLoop(std::min(loopIn, end), std::min(loopOut, end));
    }
    return true;
}
bool Session::duplicateClip(size_t trackIdx, size_t clipIdx) {
    if (trackIdx >= tracks.size() || clipIdx >= tracks[trackIdx].clips.size())
        return false;
    auto& clips = tracks[trackIdx].clips;
    Clip copy = clips[clipIdx];
    double candidate = copy.start + copy.length;
    if (clipIdx + 1 < clips.size() && candidate + copy.length > clips[clipIdx + 1].start + 1e-6)
        candidate = clips.back().start + clips.back().length;
    copy.start = candidate;
    clips.push_back(std::move(copy));
    std::sort(clips.begin(), clips.end(),
              [](const Clip& a, const Clip& b) { return a.start < b.start; });
    return true;
}
bool Session::deleteClip(size_t trackIdx, size_t clipIdx) {
    if (trackIdx >= tracks.size() || clipIdx >= tracks[trackIdx].clips.size())
        return false;
    auto& clips = tracks[trackIdx].clips;
    clips.erase(clips.begin() + static_cast<std::ptrdiff_t>(clipIdx));
    const double end = duration();
    if (end <= 0.0) {
        cursor = loopIn = loopOut = 0.0;
        playing = paused = false;
    } else {
        cursor = std::min(cursor, end);
        if (loopOut > end || loopIn >= end)
            setLoop(std::min(loopIn, end), std::min(loopOut, end));
    }
    return true;
}
float Session::peak(const Track& track, unsigned channel) const {
    if (!playing || !track.on)
        return 0;
    float a = 0;
    for (const auto& clip : track.clips)
        a += clip.at(cursor, channel);
    return a * std::pow(10.f, track.gain / 20);
}
Session Session::example() {
    Session s;
    unsigned seed = 2442;
    auto add = [&](string name, float gain, std::initializer_list<std::pair<double, double>> ranges) {
        int n = int(s.tracks.size());
        Track track;
        track.name = std::move(name);
        track.gain = gain;
        track.on = true;
        bool keys = track.name == "Keys";
        track.channels = keys ? 2u : 1u;
        for (auto [start, length] : ranges) {
            Clip clip;
            clip.start = start;
            clip.length = length;
            clip.sourceDuration = length;
            auto& trace = clip.traces.emplace_back();
            constexpr int resolution = 600;
            trace.bins.reserve(size_t(length * resolution));
            auto noise = [&]() {
                seed = seed * 1664525u + 1013904223u;
                return float(seed >> 16) / 65535.f;
            };
            // Deterministic envelopes with independent attacks, rests and phrase lengths.
            float accent = 1;
            for (int i = 0; i < int(length * resolution); ++i) {
                float t = float(i) / resolution;
                float beat = t / .625f;
                float note = beat - std::floor(beat);
                float bar = std::fmod(beat, 4.f);
                float phrase = .5f + .25f * std::sin(.87f * t + float(n)) + .25f * std::sin(2.93f * t);
                float strength = .65f + .16f * std::sin(std::floor(beat) * 5.4f) +
                                 .15f * std::cos(std::floor(beat) * 1.87f);
                float env = 0;
                switch (n) {
                case 0:
                    env = (int(beat) % 2 ? .58f : .79f) * std::exp(-note * 12) +
                          (.12f + .19f * phrase) * std::exp(-std::fmod(note, .5f) * 21) + .025f;
                    if (bar > 3 && int(beat / 4) % 4 == 3)
                        env += .54f * std::exp(-std::fmod(note, .25f) * 14);
                    env *= .65f + .45f * strength;
                    break;
                case 1:
                    env = strength * (.15f + .78f * std::exp(-note * 2.3f)) * (bar > 3.72f ? .04f : 1.f);
                    break;
                case 2:
                    env = (.18f + .59f * phrase) * (.26f + .74f * std::exp(-std::fmod(note, .5f) * 5));
                    if (bar > 2.8f && phrase < .55f)
                        env *= .1f;
                    break;
                case 3:
                    env = (.2f + .52f * phrase) * (.89f - .27f * std::cos(bar * 1.57f));
                    break;
                default:
                    env = std::pow(std::max(0.f, std::sin(t * 2.25f + 1.4f * std::sin(t * 1.37f)) + .14f),
                                   .55f) *
                          (.22f + .56f * std::abs(std::sin(7.f * t + .8f * std::sin(t * 3)))) *
                          (.55f + .45f * phrase);
                }
                if (i % 42 == 0)
                    accent = .62f + .5f * noise();
                env = std::min(env * accent, 1.f);
                const float lo = -env * (.32f + .56f * noise());
                const float hi = env * (.37f + .63f * noise());
                const float rms = env * (.26f + .22f * phrase);
                trace.bins.push_back({lo, hi, std::min(rms, std::max(-lo, hi))});
            }
            if (keys) {
                // A shared phrase with independent left and right emphasis. Keep the
                // original random sequence for the other demonstration tracks.
                Envelope right;
                right.bins.reserve(trace.bins.size());
                for (size_t i = 0; i < trace.bins.size(); ++i) {
                    float t = float(i) / resolution;
                    auto& p = trace.bins[i];
                    float balance = .36f * std::sin(t * 2.13f) + .13f * std::cos(t * 4.68f);
                    right.bins.push_back({p.low * (.88f + balance), p.high * (.91f + balance),
                                          p.rms * (.90f + balance)});
                    p.low *= .92f - balance;
                    p.high *= .9f - balance;
                    p.rms *= .91f - balance;
                }
                trace.build();
                right.build();
                clip.traces.push_back(std::move(right));
            } else
                trace.build();
            track.clips.push_back(std::move(clip));
        }
        track.id = s.nextId++;
        track.color = unsigned(n) % trackColors;
        s.tracks.push_back(std::move(track));
    };
    add("Drums", 0, {{0, 120}});
    add("Bass", -2.4f, {{0, 56}, {68, 52}});
    add("Guitar", -1.8f, {{1, 23}, {30, 41}, {82, 36}});
    add("Keys", 1.6f, {{10, 65}, {85, 35}});
    add("Vocal", -3, {{2, 21}, {32, 27}, {64, 26}, {94, 24}});
    return s;
}
Session Session::empty() {
    Session s;
    s.demo = false;
    s.cursor = 0;
    s.loopIn = 0;
    s.loopOut = 0;
    s.playing = s.paused = s.cycling = false;
    s.bars = true;
    s.bpm = 96;
    s.beats = 4;
    return s;
}

namespace {
unsigned le(const unsigned char* b, unsigned count) {
    unsigned v = 0;
    for (unsigned i = 0; i < count; ++i)
        v |= unsigned(b[i]) << (8 * i);
    return v;
}
} // namespace
// Read RIFF in bounded chunks on a worker. Retain only signed peak envelopes.
Track readWave(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    auto name = file.stem().u8string();
    Track t = scanWave(in, fs::file_size(file), string(name.begin(), name.end()));
    for (auto& clip : t.clips)
        clip.sourcePath = file;
    return t;
}
Track scanWave(std::istream& in, uint64_t fileBytes, string name) {
    in.exceptions(std::ios::badbit | std::ios::failbit);
    unsigned char h[40]{};
    auto read = [&](unsigned n) { in.read(reinterpret_cast<char*>(h), n); };
    auto tag = [&](int i) { return string(reinterpret_cast<const char*>(h + i), 4); };
    read(12);
    if (tag(0) != "RIFF" || tag(8) != "WAVE")
        throw std::runtime_error("Expected RIFF WAVE");
    uint64_t end = std::min<uint64_t>(fileBytes, uint64_t(le(h + 4, 4)) + 8);
    unsigned encoding = 0, channels = 0, rate = 0, stride = 0, bits = 0, size = 0;
    uint64_t data = 0;
    for (uint64_t off = 12; off + 8 <= end;) {
        in.seekg(std::streamoff(off));
        read(8);
        unsigned n = le(h + 4, 4);
        off += 8;
        if (off + n > end)
            throw std::runtime_error("Incomplete WAV chunk");
        if (tag(0) == "fmt " && n >= 16) {
            read(std::min(n, 40u));
            encoding = le(h, 2);
            channels = le(h + 2, 2);
            rate = le(h + 4, 4);
            stride = le(h + 12, 2);
            bits = le(h + 14, 2);
            if (encoding == 0xfffe && n >= 40)
                encoding = le(h + 24, 2);
        } else if (tag(0) == "data") {
            data = off;
            size = n;
        }
        off += uint64_t(n) + (n & 1);
    }
    bool pcm = encoding == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    if ((!pcm && !(encoding == 3 && bits == 32)) || !channels || channels > 64 || !rate ||
        rate > 768000 || !stride || stride != channels * (bits / 8) || !size || size % stride)
        throw std::runtime_error("Unsupported WAV format");
    Track track;
    track.name = std::move(name);
    track.channels = channels;
    Clip clip;
    clip.length = double(size / stride) / rate;
    clip.sourceOffset = 0.0;
    clip.sourceDuration = clip.length;
    size_t count =
        std::min<size_t>(size / stride, size_t(std::clamp(std::ceil(clip.length * 2000), 1., 600000.)));
    count = std::min<size_t>(count, 1200000 / channels);
    clip.traces.resize(channels);
    std::vector<std::vector<double>> sumSq(channels, std::vector<double>(count, 0.0));
    std::vector<std::vector<uint32_t>> hits(channels, std::vector<uint32_t>(count, 0u));
    for (auto& trace : clip.traces)
        trace.bins.resize(count);
    in.seekg(std::streamoff(data));
    std::array<unsigned char, 65536> buf;
    unsigned block = unsigned(buf.size()) / stride * stride;
    for (unsigned pos = 0; pos < size;) {
        unsigned bytes = std::min(block, size - pos);
        in.read(reinterpret_cast<char*>(buf.data()), bytes);
        for (unsigned j = 0; j < bytes; j += stride) {
            size_t index = (uint64_t(pos) + uint64_t(j)) * count / size;
            for (unsigned k = 0; k < stride; k += bits / 8) {
                unsigned raw = le(buf.data() + j + k, bits / 8);
                float x = encoding == 3 ? std::bit_cast<float>(raw)
                          : bits == 8 ? (float(raw) - 128) / 128
                                      : float(std::bit_cast<int32_t>(raw << (32 - bits))) / 2147483648.f;
                if (std::isfinite(x)) {
                    const size_t ch = k / (bits / 8);
                    auto& trace = clip.traces[ch];
                    x = std::clamp(x, -1.f, 1.f);
                    trace.bins[index].low = std::min(trace.bins[index].low, x);
                    trace.bins[index].high = std::max(trace.bins[index].high, x);
                    sumSq[ch][index] += double(x) * double(x);
                    hits[ch][index] += 1u;
                }
            }
        }
        pos += bytes;
    }
    for (unsigned ch = 0; ch < channels; ++ch) {
        auto& trace = clip.traces[ch];
        for (size_t idx = 0; idx < count; ++idx) {
            if (hits[ch][idx] > 0)
                trace.bins[idx].rms = float(std::sqrt(sumSq[ch][idx] / double(hits[ch][idx])));
        }
        trace.build();
    }
    track.clips.push_back(std::move(clip));
    return track;
}
} // namespace lab
