// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "console.hpp"
#include <cstdint>
#include <iosfwd>

namespace lab {
// An offline peak overview, never a playback buffer.
struct Clip {
    double start = 0, length = 0;
    std::vector<float> peaks;
    float at(double seconds) const;
};
struct Track {
    string name;
    int input = -1;
    float gain = 0;
    bool mute = false, solo = false;
    std::vector<Clip> clips;
};

struct Session {
    std::vector<Track> tracks;
    double cursor = 0, loopIn = 20, loopOut = 50;
    bool playing = false, cycling = false, bars = true, demo = true;
    int bpm = 96, beats = 4;
    double duration() const;
    double bar() const { return 60.0 * beats / bpm; }
    void play();
    void advance(double delta);
    void setLoop(double a, double b);
    void append(std::vector<Track> added, int inputs);
    std::vector<float> levels(size_t inputs) const;
    static Session example();
};
Track scanWave(std::istream& input, uint64_t fileBytes, string name);
Track readWave(const fs::path& file);
} // namespace lab
