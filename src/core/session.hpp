// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "console.hpp"
#include <cstdint>
#include <iosfwd>
#include <memory>

namespace lab {
inline int64_t milliseconds(double time) {
    return int64_t(std::floor(std::max(0., time) * 1000. + 1e-7));
}
using TrackId = uint64_t;
constexpr unsigned trackColors = 16;
// Offline envelopes only. Stereo retains two independent traces.
struct Peak {
    float low = 1, high = -1, rms = 0;
    void merge(Peak p) {
        low = std::min(low, p.low);
        high = std::max(high, p.high);
        rms = std::max(rms, p.rms);
    }
};
struct Envelope {
    std::vector<Peak> bins;
    std::vector<std::vector<Peak>> overview;
    void build();
    Peak range(double from, double to) const;
};
struct Clip {
    double start = 0, length = 0;
    double sourceOffset = 0, sourceDuration = 0;
    fs::path sourcePath;
    bool offline = false;
    std::vector<Envelope> traces;
    std::shared_ptr<const void> audio;
    float at(double seconds, unsigned channel = 0) const;
};
struct Track {
    string name;
    float gain = 0;
    bool on = true;
    std::vector<Clip> clips;
    TrackId id = 0;
    unsigned color = 0;
    unsigned channels = 1;
};

struct Session {
    std::vector<Track> tracks;
    TrackId nextId = 1;
    uint64_t revision = 1;
    double cursor = 0, loopIn = 20, loopOut = 50;
    bool playing = false, paused = false, cycling = false, bars = true, demo = true;
    int bpm = 96, beats = 4;
    double duration() const;
    double bar() const { return 60.0 * beats / bpm; }
    void play();
    void advance(double delta);
    void setLoop(double a, double b);
    void append(std::vector<Track> added);
    void appendAt(std::vector<Track> added, double startSeconds, int targetTrackIndex = -1);
    bool moveTrack(size_t from, size_t to);
    bool setTrackColor(TrackId id, unsigned color);
    bool canMoveClipToTrack(size_t fromTrack, size_t clipIdx, size_t toTrack, double newStart) const;
    bool moveClipToTrack(size_t fromTrack, size_t clipIdx, size_t toTrack, double newStart);
    void setAllOn(bool on);
    void soloOn(const std::vector<size_t>& indices);
    void setSelectedOn(const std::vector<size_t>& indices, bool on);
    bool trimClipLeft(size_t trackIdx, size_t clipIdx, double newStart);
    bool trimClipRight(size_t trackIdx, size_t clipIdx, double newEnd);
    bool duplicateClip(size_t trackIdx, size_t clipIdx);
    bool deleteClip(size_t trackIdx, size_t clipIdx);
    float peak(const Track&, unsigned channel) const;
    static Session empty();
    static Session example();
};
Track scanWave(std::istream& input, uint64_t fileBytes, string name);
Track readWave(const fs::path& file);
} // namespace lab
