// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.hpp"
#include <bit>
#include <fstream>
#include <cstdint>

namespace lab {
float Clip::at(double seconds) const {
    double local = seconds - start;
    if (local < 0 || local >= length || peaks.empty())
        return 0;
    return peaks[std::min(peaks.size() - 1, size_t(local / length * double(peaks.size())))];
}
double Session::duration() const {
    double end = 0;
    for (auto& t : tracks)
        for (auto& clip : t.clips)
            end = std::max(end, clip.start + clip.length);
    return end;
}
void Session::play() {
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
void Session::append(std::vector<Track> added, int inputs) {
    if (added.empty())
        return;
    if (demo) {
        tracks.clear();
        demo = false;
        cursor = 0;
        cycling = playing = false;
    }
    bool empty = tracks.empty();
    for (auto& t : added) {
        t.input = int(tracks.size()) < inputs ? int(tracks.size()) : -1;
        tracks.push_back(std::move(t));
    }
    if (empty)
        setLoop(0, duration());
}
std::vector<float> Session::levels(size_t inputs) const {
    std::vector<float> result(inputs);
    if (!playing)
        return result;
    bool soloed = std::any_of(tracks.begin(), tracks.end(), [](auto& t) { return t.solo; });
    for (auto& t : tracks) {
        if (t.mute || (soloed && !t.solo) || size_t(t.input) >= inputs)
            continue;
        for (auto& clip : t.clips)
            result[t.input] += .18f * clip.at(cursor) * std::pow(10.f, t.gain / 20);
    }
    return result;
}
Session Session::example() {
    Session s;
    unsigned seed = 2442;
    auto add = [&](string name, float gain, std::initializer_list<std::pair<double, double>> ranges) {
        int n = int(s.tracks.size());
        Track track{std::move(name), n, gain, false, false, {}};
        for (auto [start, length] : ranges) {
            Clip clip{start, length, {}};
            for (int i = 0; i < int(length * 100); ++i) {
                seed = seed * 1664525u + 1013904223u;
                float t = i / 100.f;
                float noise = float(seed >> 16) / 65535.f;
                float note = std::fmod(t, n == 1 ? 1.25f : .625f);
                float phrase = .52f + .29f * std::sin(t * (1.71f + .3f * n)) + .15f * std::cos(t * 5.2f);
                float env = n == 0   ? .19f + .81f * std::exp(-note * 18)
                            : n == 1 ? .17f + .76f * std::exp(-note * 2)
                            : n == 3 ? .48f + .18f * std::sin(t * 1.2f)
                                     : std::max(.04f, phrase);
                clip.peaks.push_back(env * (.2f + .8f * noise));
            }
            track.clips.push_back(std::move(clip));
        }
        s.tracks.push_back(std::move(track));
    };
    add("Drums", 0, {{0, 120}});
    add("Bass", -2.4f, {{0, 56}, {68, 52}});
    add("Guitar", -1.8f, {{1, 23}, {30, 41}, {82, 36}});
    add("Keys", 1.6f, {{10, 65}, {85, 35}});
    add("Vocal", -3, {{2, 21}, {32, 27}, {64, 26}, {94, 24}});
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
// Read RIFF in bounded chunks on a worker. Only a downsampled magnitude envelope survives.
Track readWave(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    auto name = file.stem().u8string();
    return scanWave(in, fs::file_size(file), string(name.begin(), name.end()));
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
    Clip clip;
    clip.length = double(size / stride) / rate;
    clip.peaks.resize(size_t(std::min(500000., std::ceil(clip.length * 120))));
    in.seekg(std::streamoff(data));
    std::array<unsigned char, 65536> buf;
    unsigned block = unsigned(buf.size()) / stride * stride;
    for (unsigned pos = 0; pos < size;) {
        unsigned bytes = std::min(block, size - pos);
        in.read(reinterpret_cast<char*>(buf.data()), bytes);
        for (unsigned j = 0; j < bytes; j += stride) {
            float& peak = clip.peaks[uint64_t(pos + j) * clip.peaks.size() / size];
            for (unsigned k = 0; k < stride; k += bits / 8) {
                unsigned raw = le(buf.data() + j + k, bits / 8);
                float x = encoding == 3 ? std::bit_cast<float>(raw)
                          : bits == 8 ? (float(raw) - 128) / 128
                                      : float(std::bit_cast<int32_t>(raw << (32 - bits))) / 2147483648.f;
                if (std::isfinite(x))
                    peak = std::max(peak, std::min(1.f, std::abs(x)));
            }
        }
        pos += bytes;
    }
    track.clips.push_back(std::move(clip));
    return track;
}
} // namespace lab
