// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "track_colors.hpp"
#include <cstdlib>
#include <cstdio>
#include <limits>
#include <unordered_set>

namespace lab::ui {
using A = Action;
using Point = visage::Point;
using Mouse = visage::MouseEvent;
using Key = visage::KeyCode;
namespace {
constexpr unsigned white = 0xffffffff, graphite = 0xff242424;
constexpr float header = 262, loopTop = 98, rulerY = loopTop + 21, lanes = rulerY + 31;
constexpr float kOutUnityPos = 0.75f;
constexpr float kOutCurveExp = 2.2f;
#ifdef __APPLE__
constexpr float leftPad = 84;
#else
constexpr float leftPad = 0;
#endif
string clockText(double t) {
    int n = int(std::max(0., t));
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", n / 60, n % 60);
    return buf;
}
string utf8(const fs::path& p) {
    auto str = p.u8string();
    return string(str.begin(), str.end());
}
struct Theme {
    unsigned base, face, key, line, text, soft, hot, track, light, shade, cap, rim, foot;
};
constexpr unsigned green = 0xff70ef97, red = 0xffff7063;
Theme chromeColors(bool dark) {
    if (dark)
        return {0xff171819, 0xff262729, 0xff353739, 0xff45474a, 0xfff2f3f4, 0xffc1c3c5, 0xff45474a,
                0xff101113, 0xff343638, 0xff191a1c, 0xff47494c, 0xff76787a, 0xff141516};
    return {0xffd0d0d0, 0xffd6d6d6, 0xffcccccc, 0xff929292, 0xff101010, 0xff393939, 0xffb0b0b0,
            0xffc3c3c3, 0xffdedede, 0xffa8a8a8, 0xffeeeeee, 0xfffafafa, 0xff757575};
}
struct Draw {
    Canvas& c;
    Paint& p;
    Panel& panel;
    Theme t;
    bool hover(Rect r) const { return r.contains(panel.mouse.x, panel.mouse.y); }
    void fill(Rect r, unsigned color, float rad = 0) {
        if (r.w <= 0 || r.h <= 0)
            return;
        c.setColor(color);
        if (rad)
            c.roundedRectangle(r.x, r.y, r.w, r.h, rad);
        else
            c.rectangle(r.x, r.y, r.w, r.h);
    }
    void line(float x, float y, float x1, float y1, unsigned color, float weight = 1) {
        c.setColor(color);
        c.segment(x, y, x1, y1, weight, true);
    }
    void border(Rect r, unsigned color, float rad = 4) {
        c.setColor(color);
        c.roundedRectangleBorder(r.x, r.y, r.w, r.h, rad, 1.f);
    }
    void label(string s, Rect r, float size = 15, unsigned col = 0, bool left = false) {
        p.label(c, s, r.x + r.w / 2, r.y + r.h / 2, r.w, size, col ? col : t.text, false, left);
    }
    void title(string word, bool desk, float w) {
        gradient({0, 0, w, 34}, 0xff303031, 0xff1b1b1c);
        fill({0, 33, w, 1}, 0xff111111);
        if (desk) {
            for (int i = 0; i < 3; ++i)
                line(leftPad + 14 + 5.f * i, 23, leftPad + 18 + 5.f * i, 10, white, 2.6f);
            line(leftPad + 13, 16, leftPad + 29, 16, white, 1.4f);
        } else {
            for (int i = -3; i <= 3; ++i) {
                float r = float(2 + ((i + 4) * 5) % 8);
                line(leftPad + 23 + 3.f * i, 17 - r, leftPad + 23 + 3.f * i, 17 + r, white, 1.65f);
            }
        }
        label(word, {leftPad + 40, 0, 96, 34}, 17, white, true);
    }
    void gradient(Rect r, unsigned top, unsigned bottom, float radius = 0) {
        c.setColor(visage::Brush::vertical(visage::Color(top), visage::Color(bottom)));
        if (radius)
            c.roundedRectangle(r.x, r.y, r.w, r.h, radius);
        else
            c.rectangle(r.x, r.y, r.w, r.h);
    }
    // A shared, seamless alpha tile. Short streaks follow the brushing on the key tops.
    void grain(Rect r) {
        static const auto pixels = [] {
            std::array<unsigned char, 128 * 64 * 4> data{};
            unsigned seed = 1182;
            for (int i = 0; i < 128 * 64; i++) {
                seed = seed * 1664525u + 1013904223u;
                unsigned char shade = (seed >> 31) ? 255 : 0;
                data[4 * i] = data[4 * i + 1] = data[4 * i + 2] = shade;
                data[4 * i + 3] = static_cast<unsigned char>(seed >> 28);
            }
            return data;
        }();
        visage::Image tile(pixels.data(), int(pixels.size()), 128, 64);
        tile.raw = true;
        c.saveState();
        c.trimClampBounds(r.x, r.y, r.w, r.h);
        c.setColor(0xa0ffffff);
        for (float y = r.y; y < r.y + r.h; y += 64)
            for (float x = r.x; x < r.x + r.w; x += 256)
                c.sprite(tile, x, y, 256, 64);
        c.restoreState();
    }
    void plate(Rect r, float radius = 0) {
        gradient(r, t.light, t.shade, radius);
        grain({r.x + 2, r.y + 1, r.w - 4, r.h - 2});
        fill({r.x + radius, r.y, r.w - radius * 2, 1}, 0x66ffffff);
        fill({r.x + radius, r.y + r.h - 1, r.w - radius * 2, 1}, 0x90000000);
    }
    // Return the ink colour for the moulding, including its depressed state.
    unsigned key(Rect r, bool down, unsigned lamp = 0) {
        float x = r.x, y = r.y, w = r.w, h = r.h;
        fill({x, y + 1, w, h}, 0x70ffffff, 4);
        fill(r, 0xff090a0b, 4);
        gradient({x + 1, y + 1, w - 2, h - 2}, 0xff151617, 0xff505052, 3);
        float lift = down ? 3.f : 1.f;
        gradient({x + 1.5f, y + lift, w - 3, h - lift - 1.5f}, t.rim, t.foot, 3);
        Rect face{x + 3, y + lift + 1, w - 6, h - lift - (down ? 3.f : 5.f)};
        if (lamp)
            gradient(face, lamp == green ? 0xff229954 : 0xffbb302b, lamp, 2.5f);
        else if (down)
            gradient(face, t.foot, t.shade, 2.5f);
        else
            gradient(face, t.cap, t.key, 2.5f);
        grain(face);
        gradient({face.x, face.y + face.h * .57f, face.w, face.h * .43f}, 0x00ffffff,
                 down ? 0x15ffffff : 0x43ffffff, 2);
        if (hover(r))
            fill(face, 0x24ffffff, 2);
        border(face, down ? 0x47000000 : 0x49ffffff, 2);
        if (down)
            gradient({face.x, face.y, face.w, 4}, 0x70000000, 0x00000000, 1);
        return lamp ? 0xff101012 : t.text;
    }
    void button(Rect r, A a, string s, int i = -1, bool on = false, bool arrow = false) {
        panel.add(r, a, i);
        bool down = on || (panel.held.action == a && panel.held.index == i);
        unsigned ink = key(r, down, on ? (a == A::Mute ? red : 0xffffc866) : 0);
        float shift = down ? 1.f : -1.f;
        label(s, {r.x, r.y + shift, r.w - (arrow ? 14 : 0), r.h}, r.h < 27 ? 13.f : 15.f, ink);
        if (arrow) {
            float x = r.x + r.w - 14, y = r.y + r.h / 2 + shift;
            c.setColor(ink);
            c.triangle(x - 3.5f, y - 1.5f, x + 3.5f, y - 1.5f, x, y + 2.5f);
        }
    }
    void range(Rect r, double value) {
        float x = r.x + float(value) * r.w, y = std::round(r.y + r.h / 2);
        for (int i = 0; i <= 16; ++i) {
            float h = i % 4 ? 2.f : 4.f;
            fill({std::round(r.x + i * r.w / 16), y - 5 - h, 1, h}, t.soft);
        }
        fill({r.x - 2, y - 2, r.w + 4, 6}, 0x82ffffff, 3);
        fill({r.x - 2, y - 3, r.w + 4, 6}, 0xff0e0e0e, 3);
        fill({r.x, y, r.w, 2}, 0xff424343, 1);
        fill({x - 7, y - 9, 16, 22}, 0x55000000, 3);
        fill({x - 7, y - 10, 14, 21}, 0xff171717, 2);
        gradient({x - 6, y - 9, 12, 18}, 0xffefefef, 0xff878787, 1);
        gradient({x - 5, y - 7, 10, 14}, 0xff979797, 0xffededed, 1);
        fill({x - 1, y - 8, 2, 16}, 0xff151515);
    }
    void shadow(Rect r) {
        for (int i = 14; i >= 1; --i) {
            float d = float(i);
            fill({r.x - d, r.y - d + 5, r.w + 2 * d, r.h + 2 * d}, 0x0c000000, 8 + d);
        }
    }
    void counter(Rect r, double time, float size) {
        constexpr unsigned mask[]{0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
        auto ms = milliseconds(time);
        int seconds = int(ms / 1000);
        int digits[]{seconds / 36000 % 10, seconds / 3600 % 10, -1,
                     seconds / 600 % 6,    seconds / 60 % 10,   -1,
                     seconds / 10 % 6,     seconds % 10,        -2,
                     int(ms / 100 % 10),   int(ms / 10 % 10),   int(ms % 10)};
        float x = r.x + r.w * .5f - size * 5.97f, y = r.y + r.h * .5f;
        for (int digit : digits) {
            if (digit == -2) {
                c.setColor(0xff76d8ff);
                c.circle(x, y + size - 2, 2.3f);
                x += size * .53f;
                y += size * .28f;
                size *= .72f;
                continue;
            }
            if (digit < 0) {
                for (float k : {-.38f, .38f}) {
                    float cy = y + k * size;
                    c.setColor(0x41047eff);
                    c.circle(x - 1, cy - 2.5f, 5);
                    c.setColor(0xff76d8ff);
                    c.circle(x + .3f, cy - 1.2f, 2.4f);
                }
                x += .58f * size;
                continue;
            }
            auto segment = [&](int i, float x1, float y1, float x2, float y2) {
                auto stroke = [&](unsigned col, float weight) {
                    line(x + x1 * size, y + y1 * size, x + x2 * size, y + y2 * size, col, weight * size);
                };
                if (mask[digit] & (1u << i)) {
                    stroke(0x240066ff, .62f);
                    stroke(0x6c008aff, .34f);
                    stroke(0xff68ccff, .18f);
                } else
                    stroke(0xff10273c, .15f);
            };
            segment(0, .16f, -1, .84f, -1);
            segment(1, .98f, -.85f, .98f, -.15f);
            segment(2, .98f, .15f, .98f, .85f);
            segment(3, .16f, 1, .84f, 1);
            segment(4, .02f, .15f, .02f, .85f);
            segment(5, .02f, -.85f, .02f, -.15f);
            segment(6, .16f, 0, .84f, 0);
            x += 1.36f * size;
        }
    }
    // A single smoked face for both windows. All state comes from the same session.
    void display(Rect r, const Session& s, const string* status, double phase, bool limiterOn,
                 bool limActive) {
        fill({r.x, r.y + 1, r.w, r.h}, 0x80ffffff, 4);
        gradient(r, 0xff050506, 0xff505154, 4);
        Rect glass{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        gradient(glass, 0xff020912, 0xff0a1a28, 3);
        gradient({glass.x + 1, glass.y + 1, glass.w - 2, glass.h * .43f}, 0x1dc0d6ff, 0x05e3f4ff, 2);
        constexpr unsigned blue = 0xff83d6ff, dim = 0xff6796b1;
        float x = r.x, y = r.y + r.h / 2;
        auto divider = [&](float dx) { fill({x + dx, y - 19, 1, 38}, 0xff284054); };
        if (r.h < 38) {
            counter(r, s.cursor, 9);
            return;
        }
        // The mode lamps and time digits share the same piece of glass.
        float cx = x + 44, cy = y - 15;
        if (s.playing) {
            unsigned alpha = unsigned(160 + 94 * std::cos(phase * 6.283185307));
            c.setColor((alpha << 24) | 0x65cdff);
            c.triangle(cx - 4, cy - 5, cx - 4, cy + 5, cx + 5, cy);
        } else if (s.paused) {
            fill({cx - 4, cy - 5, 3, 10}, blue);
            fill({cx + 1, cy - 5, 3, 10}, blue);
        } else
            fill({cx - 4, cy - 4, 8, 8}, blue, 1);
        // LIM status pill in the top strip between playback icon and loop icon.
        Rect limPill{x + 58, cy - 6.5f, 29, 13};
        if (limActive) {
            fill({limPill.x - 2, limPill.y - 2, limPill.w + 4, limPill.h + 4}, 0x35ffaa2b, 5);
            fill(limPill, 0xff472c0a, 3);
            border(limPill, 0xffffb84d, 3);
            label("LIM", limPill, 10.5f, 0xffffb84d);
        } else if (limiterOn) {
            fill(limPill, 0xff0c2132, 3);
            border(limPill, 0xff2f556e, 3);
            label("LIM", limPill, 10.5f, 0xff477694);
        } else {
            fill(limPill, 0xff07131e, 3);
            border(limPill, 0xff152635, 3);
            label("LIM", limPill, 10.5f, 0xff1e3345);
        }
        cx = x + 102;
        c.setColor(s.cycling ? blue : 0xff31526a);
        c.roundedRectangleBorder(cx - 8, cy - 4, 16, 8, 4, 1.5f);
        c.triangle(cx, cy - 7, cx, cy - 1, cx + 5, cy - 4);
        c.triangle(cx, cy + 7, cx, cy + 1, cx - 5, cy + 4);
        counter({x, y - 6, 151, 27}, s.cursor, 10.8f);
        if (r.w < 285)
            return;
        divider(151);
        for (int i = 0; i < 2; ++i) {
            float top = y - 22 + 22 * i;
            label(i ? "OUT" : "IN", {x + 154, top, 31, 22}, 12, blue);
            counter({x + 185, top, 99, 22}, i ? s.loopOut : s.loopIn, 7.5f);
        }
        float next = 289;
        if ((!status && r.w >= 400) || r.w >= 580) {
            divider(next);
            label("TOTAL", {x + next, y - 22, 110, 18}, 12, dim);
            counter({x + next, y - 4, 110, 24}, s.duration(), 8);
            next += 110;
        }
        if (!status)
            return;
        divider(next);
        auto field = [&](Rect box, A action, string text) {
            panel.add(box, action);
            if (hover(box))
                fill(box, 0x282991de, 2);
            label(text, {box.x, box.y, box.w - 11, box.h}, 14, blue);
            float px = box.x + box.w - 10, py = box.y + box.h / 2;
            c.setColor(dim);
            c.triangle(px - 3, py - 1, px + 3, py - 1, px, py + 2);
        };
        field({x + next, y - 22, 76, 22}, A::Tempo, std::to_string(s.bpm) + " BPM");
        field({x + next, y, 76, 22}, A::Meter, std::to_string(s.beats) + "/4");
        next += 76;
        divider(next);
        float space = r.w - next - 5;
        field({x + next + 2, y - 22, space, 22}, A::Ruler, s.bars ? "Bars & Beats" : "Seconds");
        label(status->empty()
                  ? std::to_string(s.tracks.size()) + (s.tracks.size() == 1 ? " track" : " tracks")
                  : *status,
              {x + next + 4, y, space - 4, 22}, 12, dim);
    }
    void outputModule(Rect area, float outGainDb, const string& gainText, float peakL, float peakR,
                      bool clipped, Rect& outSliderRect) {
        panel.add(area, A::OutputMenu);
        fill({area.x, area.y + 1, area.w, area.h}, 0x80ffffff, 4);
        gradient(area, 0xff050506, 0xff505154, 4);
        Rect glass{area.x + 2, area.y + 2, area.w - 4, area.h - 4};
        gradient(glass, 0xff060a0f, 0xff111820, 3);
        gradient({glass.x + 1, glass.y + 1, glass.w - 2, 10}, 0x18c0d6ff, 0x03e3f4ff, 2);

        // Top row: OUT label, horizontal slider with 0 dB tick, live dB readout.
        label("OUT", {glass.x + 3, glass.y + 2, 26, 20}, 11, 0xff9ec2d8, true);
        unsigned readoutCol = outGainDb > 0.05f   ? 0xffffbf66
                              : outGainDb <= -95.9f ? 0xff708c9e
                                                    : 0xffcceaff;
        label(gainText, {glass.x + glass.w - 51, glass.y + 2, 48, 20}, 11.5f, readoutCol);

        float sx = glass.x + 32.f;
        float sw = std::max(28.f, glass.w - 86.f);
        outSliderRect = {sx - 4.f, glass.y + 1.f, sw + 8.f, 22.f};
        panel.add(outSliderRect, A::OutputVolume);

        float yMid = std::round(glass.y + 12.f);
        float unityX = std::round(sx + kOutUnityPos * sw);
        fill({unityX, yMid - 7.f, 1.f, 4.f}, 0xff9ecce6);
        fill({unityX, yMid + 4.f, 1.f, 3.f}, 0xff56798f);
        fill({sx, yMid - 1.5f, sw, 3.f}, 0xff030507, 1.5f);
        fill({sx, yMid + 1.5f, sw, 1.f}, 0x33ffffff);

        float norm = outGainDbToNorm(outGainDb);
        float kx = sx + norm * sw;
        if (kx > sx + 1.f)
            fill({sx, yMid - 1.f, kx - sx, 2.f}, outGainDb > 0.05f ? 0xffffb84d : 0xff58bfff, 1);

        fill({kx - 4.f, yMid - 6.f, 8.f, 12.f}, 0xff0b0c0e, 2);
        gradient({kx - 3.f, yMid - 5.f, 6.f, 10.f}, 0xfff0f2f4, 0xff8a8f95, 1.5f);
        fill({kx - .5f, yMid - 4.f, 1.f, 8.f}, 0xff1e2226);

        fill({glass.x + 4.f, glass.y + 24.f, glass.w - 8.f, 1.f}, 0xff1d2b38);

        // Bottom row: dBFS label, stereo L/R -60..0 dBFS segmented meter, clickable CLIP LED.
        label("dBFS", {glass.x + 3, glass.y + 26, 22, 19}, 8.5f, 0xff7091a8, true);
        label("L", {glass.x + 26, glass.y + 26, 8, 9}, 8.5f, 0xff8db3cc);
        label("R", {glass.x + 26, glass.y + 36, 8, 9}, 8.5f, 0xff8db3cc);

        Rect clipRect{glass.x + glass.w - 37.f, glass.y + 27.5f, 33.f, 16.5f};
        panel.add(clipRect, A::ClearClip);
        if (clipped) {
            fill({clipRect.x - 1.5f, clipRect.y - 1.5f, clipRect.w + 3.f, clipRect.h + 3.f},
                 0x48ff3b30, 4);
            gradient(clipRect, 0xffff5449, 0xffcc2219, 3);
            border(clipRect, 0xffff928a, 3);
            label("CLIP", clipRect, 9.5f, white);
        } else {
            fill(clipRect, 0xff1d1012, 3);
            border(clipRect, hover(clipRect) ? 0xff7d3a40 : 0xff3f2125, 3);
            label("CLIP", clipRect, 9.5f, 0xff7f464b);
        }

        float mx = glass.x + 36.f;
        float mw = std::max(40.f, clipRect.x - 5.f - mx);
        constexpr int segs = 20; // 3 dB per segment over [-60, 0] dBFS
        float step = mw / float(segs);
        float segW = std::max(1.5f, step - 1.f);
        auto peakToDb = [](float peak) {
            return peak > 1e-6f ? 20.f * std::log10(peak) : -120.f;
        };
        const float dbL = peakToDb(peakL);
        const float dbR = peakToDb(peakR);
        for (int ch = 0; ch < 2; ++ch) {
            float db = ch == 0 ? dbL : dbR;
            float ry = glass.y + (ch == 0 ? 28.f : 37.5f);
            for (int j = 0; j < segs; ++j) {
                float thresh = -60.f + float(j) * 3.f;
                bool lit = db >= thresh;
                unsigned col = j >= 19   ? (lit ? 0xffff3b30 : 0xff2b1111)
                               : j >= 16 ? (lit ? 0xffffb433 : 0xff2a1e0b)
                                         : (lit ? 0xff3ee36b : 0xff0d2415);
                fill({mx + float(j) * step, ry, segW, 6.5f}, col, .8f);
            }
        }
    }
    void playback(Session& s, float x, float y, float step, float keyHeight = 36) {
        Rect bank{x - 2, y - 2, step * 6 + 4, keyHeight + 4};
        fill({bank.x, bank.y + 1, bank.w, bank.h}, 0x99ffffff, 5);
        fill(bank, 0xff0a0a0a, 5);
        for (auto a : {A::Loop, A::Home, A::Play, A::Pause, A::Next, A::Stop}) {
            Rect r{x, y, step, keyHeight};
            x += step;
            panel.add(r, a);
            unsigned lamp = (a == A::Play && s.playing)                 ? green
                            : (a == A::Stop && !s.playing && !s.paused) ? red
                                                                        : 0;
            bool down = lamp || (a == A::Loop && s.cycling) || (a == A::Pause && s.paused) ||
                        panel.held.action == a;
            unsigned ink = key(r, down, lamp);
            float cx = r.x + r.w / 2, cy = y + keyHeight / 2 + (down ? 1.f : -1.f);
            c.setColor(ink);
            if (a == A::Play)
                c.triangle(cx - 5, cy - 8, cx - 5, cy + 8, cx + 8, cy);
            if (a == A::Pause) {
                c.rectangle(cx - 5, cy - 7, 3.5f, 14);
                c.rectangle(cx + 1.5f, cy - 7, 3.5f, 14);
            }
            if (a == A::Stop)
                c.roundedRectangle(cx - 6, cy - 6, 12, 12, 1);
            if (a == A::Home || a == A::Next) {
                float dir = a == A::Home ? -1.f : 1.f;
                c.triangle(cx - dir * 6, cy - 7, cx - dir * 6, cy + 7, cx + dir * 5, cy);
                c.rectangle(cx + dir * 6 - 1, cy - 7, 2, 14);
            }
            if (a == A::Loop) {
                c.roundedRectangleBorder(cx - 8, cy - 5, 16, 10, 5, 2);
                c.triangle(cx + 1, cy - 9, cx + 1, cy - 1, cx + 6, cy - 5);
                c.triangle(cx - 1, cy + 9, cx - 1, cy + 1, cx - 6, cy + 5);
                if (s.cycling)
                    fill({cx - 6, cy + (keyHeight < 30 ? 8 : 11), 12, 2}, 0xff69ceff, 1);
            }
        }
    }
};
struct Command {
    const char* text;
    const char* hint;
    A action;
    int i = -1;
};
const std::array<std::vector<Command>, 5> menus{
    {{{"Import audio files…", "Ctrl+I", A::Import}, {"Load example", "", A::Demo}, {"Exit", "", A::Exit}},
     {{"Console setup", "F2", A::Setup},
      {"Audio settings…", "", A::AudioSettings},
      {"Zero board…", "R", A::Reset}},
     {{"Full console", "1", A::Camera, 1},
      {"Four strips", "2", A::Camera, 2},
      {"Faders", "3", A::Camera, 3},
      {"Masters", "4", A::Camera, 4},
      {"Full workspace", "5", A::Camera, 5},
      {"Source Cloud", "6", A::Camera, 6},
      {"Tracks", "F3", A::Tracks},
      {"Dark mode", "", A::Theme},
      {"Dot grid", "", A::Grid},
      {"Readouts", "T", A::Values},
      {"Fullscreen", "F11", A::Fullscreen}},
     {{"Return to start", "Home", A::Home},
      {"Play / pause", "Space", A::Play},
      {"Stop", "K", A::Stop},
      {"Loop", "L", A::Loop}},
     {{"Keyboard shortcuts", "F1", A::Help}}}};
constexpr std::array<const char*, 5> titles{"File", "Edit", "View", "Transport", "Help"};
constexpr std::array<float, 6> edges{149, 193, 237, 289, 373, 421};
Rect menuRect(int i) {
    return {leftPad + edges[i], 0, edges[i + 1] - edges[i], 34};
}
} // namespace
float normToOutGainDb(float u) {
    u = clamp(u);
    if (u <= 0.f)
        return -96.f;
    if (u >= kOutUnityPos) {
        float db = ((u - kOutUnityPos) / (1.f - kOutUnityPos)) * 18.f;
        return db < 0.25f ? 0.f : std::round(db * 10.f) / 10.f;
    }
    float t = 1.f - u / kOutUnityPos;
    float db = -96.f * std::pow(t, kOutCurveExp);
    if (db > -0.25f)
        return 0.f;
    return db <= -95.95f ? -96.f : std::round(db * 10.f) / 10.f;
}
float outGainDbToNorm(float db) {
    if (!std::isfinite(db) || db <= -96.f)
        return 0.f;
    if (db >= 18.f)
        return 1.f;
    if (db >= 0.f)
        return std::clamp(kOutUnityPos + (1.f - kOutUnityPos) * (db / 18.f), kOutUnityPos, 1.f);
    return std::clamp(kOutUnityPos * (1.f - std::pow(-db / 96.f, 1.f / kOutCurveExp)), 0.f,
                      kOutUnityPos);
}
size_t sessionAudioBytes(const Session& s) {
    std::unordered_set<const audio::DecodedAudio*> seen;
    size_t total = 0;
    for (const auto& track : s.tracks) {
        for (const auto& clip : track.clips) {
            if (!clip.audio)
                continue;
            const auto* decoded = static_cast<const audio::DecodedAudio*>(clip.audio.get());
            if (seen.insert(decoded).second)
                total += decoded->memoryBytes();
        }
    }
    return total;
}
float Shell::barWidth(float windowWidth) const {
    float full = std::min(1040.f, std::max(418.f, windowWidth - 36.f));
    return std::lerp(full, 418.f, transportView.amount);
}
string Shell::outputGainLabel() const {
    if (outGainDb <= -95.95f)
        return "−∞ dB";
    if (std::abs(outGainDb) < 0.05f)
        return "0.0 dB";
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%+.1f dB", double(outGainDb));
    return buf;
}
void Shell::openOutputMenu(Point pos) {
    outputMenuPos = pos;
    outputMenuOpen = true;
    menu = -1;
}
void Shell::notifySessionChanged() const {
    if (onSessionChanged)
        onSessionChanged();
}
void Shell::notifyTransportChanged(bool doSeek) const {
    if (onTransportChanged)
        onTransportChanged(session.playing, session.cursor, doSeek);
}
Hit Panel::find(Point pt) const {
    for (auto i = zones.rbegin(); i != zones.rend(); ++i)
        if (i->box.contains(pt.x, pt.y))
            return *i;
    return {};
}
void Panel::add(Rect r, A a, int i, int clip) {
    zones.push_back({r, a, i, clip});
}
bool Shell::transport(A a) {
    switch (a) {
    case A::Home:
        session.cursor = 0;
        break;
    case A::Next:
        session.cursor = session.duration();
        session.playing = session.paused = false;
        break;
    case A::Play:
        if (!session.playing) {
            session.play();
            break;
        }
        [[fallthrough]];
    case A::Pause:
        session.paused = true;
        session.playing = false;
        break;
    case A::Stop:
        session.playing = session.paused = false;
        break;
    case A::Loop:
        session.cycling = !session.cycling;
        if (session.playing)
            session.play();
        break;
    default:
        return false;
    }
    if (a == A::Home || a == A::Play || a == A::Next)
        follow = true;
    return true;
}
bool Shell::overMenu(Point p) const {
    return p.x >= leftPad + edges.front() && p.x < leftPad + edges.back() && p.y < 34;
}
void Shell::move(Point pt) {
    panel.mouse = pt;
    if (menu >= 0)
        for (int i = 0; i < 5; ++i)
            if (menuRect(i).contains(pt.x, pt.y))
                menu = i;
}
void Shell::drag(float x) {
    if (seek && rail.w > 0) {
        follow = true;
        session.cursor = clamp((x - rail.x) / rail.w) * session.duration();
    }
    if (draggingOutput && outSliderRect.w > 8) {
        float trackX = outSliderRect.x + 4.f;
        float trackW = std::max(1.f, outSliderRect.w - 8.f);
        outGainDb = normToOutGainDb(clamp((x - trackX) / trackW));
    }
}
Hit Shell::click(Point pt) {
    Hit h = panel.held = panel.find(pt);
    if (h.action == A::Menu) {
        outputMenuOpen = false;
        menu = menu == h.index ? -1 : h.index;
        return h;
    }
    if (menu >= 0 && (h.action == A::None || pt.y < 34))
        h.action = A::Surface;
    menu = -1;
    if (outputMenuOpen) {
        const bool inOutputPop = outputMenuRect.contains(pt.x, pt.y);
        outputMenuOpen = false;
        if (!inOutputPop) {
            seek = false;
            draggingOutput = false;
            h.action = A::Surface;
            return h;
        }
        return h;
    }
    seek = h.action == A::Seek;
    draggingOutput = h.action == A::OutputVolume;
    drag(pt.x);
    return h;
}
void Shell::draw(Canvas& c, Paint& paint, float w, float h, bool showTracks, bool values) {
    panel.zones.clear();
    Draw d{c, paint, panel, chromeColors(dark)};
    d.title("ConsoleLab", true, w);
    d.fill({leftPad + 137, 8, 1, 18}, 0xff5c5c5c);
    panel.add({0, 0, w, 34}, A::Surface);
    for (int i = 0; i < 5; ++i) {
        Rect r = menuRect(i);
        panel.add(r, A::Menu, i);
        if (menu == i || d.hover(r))
            d.fill({r.x, 3, r.w, 28}, 0xff434343, 4);
        d.label(titles[i], r, 15, white);
    }
    if (w > 915 + leftPad)
        d.label(session.demo ? "Night Session" : "Multitrack session",
                {std::max(w / 2 - 93, leftPad + 428), 0, 186, 34}, 14, 0xffd2d2d2);
    float f = transportView.amount;
    float width = barWidth(w), height = std::lerp(64.f, 38.f, f);
    Rect bar{w - width - 18, h - height - 20, width, height};
    barRect = bar;
    panel.add(bar, A::Surface);
    float x = bar.x, y = bar.y, cy = y + height / 2;
    d.shadow(bar);
    d.fill({x - 1, y - 1, width + 2, height + 3}, 0xff0a0a0b, 9);
    d.gradient({x, y + 1, width, height + 1}, d.t.rim, d.t.foot, 8);
    d.plate({x + 1, y + 1, width - 2, height - 2}, 7);
    bool small = f > .08f;
    float inset = small ? 7.f : 10.f;
    float openW = small ? 36.f : (width >= 820.f ? 78.f : 36.f);
    float outW = small ? 0.f : (width >= 900.f ? 196.f : 182.f);
    float pitch = small ? 30.f : std::clamp(std::floor((width - 670.f) / 6.f), 27.f, 36.f);
    d.playback(session, x + inset, cy - (small ? 13 : 18), pitch, small ? 26.f : 36.f);
    float displayX = x + inset + pitch * 6 + (small ? 9 : 10);
    Rect collapse{x + width - 34, cy - 13, 26, 26};
    Rect open{collapse.x - 4 - openW, cy - (small ? 13 : 18), openW, small ? 26.f : 36.f};
    float screen = 126.f;
    if (!small) {
        outAreaRect = {open.x - 8 - outW, cy - 26, outW, 52.f};
        float avail = outAreaRect.x - 8 - displayX;
        screen = avail >= 454.f ? 404.f : avail >= 334.f ? 292.f : 154.f;
        rail = {displayX + screen + 10, cy - 16, outAreaRect.x - displayX - screen - 20, 32};
        if (rail.w >= 18.f) {
            d.range(rail, session.cursor / std::max(.001, session.duration()));
            panel.add({rail.x - 7, rail.y, rail.w + 14, rail.h}, A::Seek);
        } else {
            rail = {};
        }
        d.outputModule(outAreaRect, outGainDb, outputGainLabel(), outPeakL, outPeakR, clipped,
                       outSliderRect);
    } else {
        rail = {};
        outAreaRect = {};
        outSliderRect = {};
    }
    displayRect = {displayX, cy - (small ? 15 : 26), screen, small ? 30.f : 52.f};
    d.display(displayRect, session, nullptr, phase, limiterEnabled, isLimitingActive());
    panel.add(open, A::Tracks);
    auto ink = d.key(open, showTracks);
    float dy = cy + (showTracks ? 1 : -1);
    for (int i = 0; i < 3; ++i) {
        d.fill({open.x + 10, dy - 6 + i * 5.f, 3, 3}, ink);
        d.fill({open.x + 14, dy - 6 + i * 5.f, 11 - i * 2.f, 3}, ink);
    }
    if (openW > 50.f)
        d.label("Tracks", {open.x + 26, dy - 18, 49, 36}, 15, ink);
    panel.add(collapse, A::Collapse);
    if (d.hover(collapse))
        d.fill(collapse, d.t.hot, 4);
    float mid = collapse.x + 13, dir = transportView.minimized ? -1.f : 1.f;
    d.line(mid - 5, cy - dir * 2, mid, cy + dir * 3, d.t.text, 2);
    d.line(mid, cy + dir * 3, mid + 5, cy - dir * 2, d.t.text, 2);

    if (outputMenuOpen && !small) {
        float mw = 242.f, mh = 141.f;
        float mx = std::clamp(outputMenuPos.x - mw * .5f, 8.f, std::max(8.f, w - mw - 8.f));
        float my = std::max(40.f, bar.y - mh - 8.f);
        outputMenuRect = {mx, my, mw, mh};
        d.shadow(outputMenuRect);
        d.fill(outputMenuRect, graphite, 7);
        d.border(outputMenuRect, 0xff565656, 7);
        panel.add(outputMenuRect, A::Surface);
        float top = my + 5.f;
        auto entry = [&](A action, const string& text, bool activeDot = false) {
            Rect row{mx + 5.f, top, mw - 10.f, 31.f};
            panel.add(row, action);
            if (d.hover(row))
                d.fill(row, 0xff494949, 4);
            if (activeDot) {
                c.setColor(0xffffb84d);
                c.circle(row.x + 7.f, top + 11.5f, 7.f);
            }
            d.label(text, {row.x + 19.f, top, row.w - 24.f, 31.f}, 14.5f, white, true);
            top += 31.f;
        };
        entry(A::ToggleLimiter, "Safety Limiter (−0.5 dBFS)", limiterEnabled);
        entry(A::ClearClip, "Clear Clip Indicator");
        entry(A::ResetOutputVolume, "Reset Output Volume (0 dB)");
        d.fill({mx + 12.f, top + 3.f, mw - 24.f, 1.f}, 0xff505256);
        top += 7.f;
        entry(A::AudioSettings, "Audio Settings…");
    } else {
        outputMenuRect = {};
    }

    if (menu < 0)
        return;
    auto& items = menus[menu];
    Rect pop{menuRect(menu).x, 33, 240, 10 + float(items.size()) * 31};
    d.shadow(pop);
    d.fill(pop, graphite, 6);
    d.border(pop, 0xff565656, 6);
    panel.add(pop, A::Surface);
    float top = pop.y + 5;
    for (auto item : items) {
        Rect r{pop.x + 5, top, 230, 31};
        panel.add(r, item.action, item.i);
        if (d.hover(r))
            d.fill(r, 0xff494949, 4);
        bool enabled = (item.action == A::Theme && dark) || (item.action == A::Grid && grid) ||
                       (item.action == A::Values && values) || (item.action == A::Tracks && showTracks) ||
                       (item.action == A::Loop && session.cycling);
        if (enabled) {
            c.setColor(white);
            c.circle(r.x + 7, top + 13, 5);
        }
        d.label(item.text, {r.x + 19, top, 152, 31}, 15, white, true);
        d.label(item.hint, {r.x + 170, top, 56, 31}, 13, 0xffcacaca);
        top += 31;
    }
}
Tracks::Tracks(Shell& model, Paint& painter) : shell(model), paint(painter) {
    setWindowDecoration(visage::Window::Decoration::Client);
    setTitle("Tracks");
    setMinimumDimensions(760, 400);
    setAcceptsKeystrokes(true);
}
void Tracks::open() {
    if (!isShowing()) {
        show(visage::Dimension::widthPercent(6), visage::Dimension::heightPercent(16),
             visage::Dimension::widthPercent(64), visage::Dimension::heightPercent(60));
    }
    requestKeyboardFocus();
    redraw();
}
void Tracks::resetView() {
    editing = -1;
    scroll = heightScale = 0;
    offset = 0;
    zoom = 1;
    selected = -1;
    active = popup = {};
    shell.follow = true;
}
void Tracks::scale(double factor, float x) {
    auto& s = shell.session;
    double length = s.duration();
    double fraction = x >= header
                          ? clamp((x - header) / laneWidth)
                          : std::clamp((s.cursor - offset) * zoom / std::max(length, .00001), 0., 1.);
    double pivot = offset + fraction * length / zoom;
    zoom = std::clamp(zoom * factor, 1., 512.);
    offset = std::clamp(pivot - fraction * length / zoom, 0., length - length / zoom);
    shell.follow = zoom == 1;
}
void Tracks::resizeLanes(float factor, float y) {
    float pivot = std::clamp(y - lanes, 0.f, viewHeight);
    float row = (scroll + pivot) / laneHeight;
    heightScale = std::clamp(laneHeight * factor, 56.f, 320.f);
    laneHeight = heightScale;
    scroll = std::clamp(row * laneHeight - pivot, 0.f,
                        std::max(0.f, float(shell.session.tracks.size()) * laneHeight - viewHeight));
}
double Tracks::seconds(float x) const {
    return offset + clamp((x - header) / laneWidth) * shell.session.duration() / zoom;
}
void Tracks::draw(Canvas& c) {
    auto& s = shell.session;
    Draw d{c, paint, panel, chromeColors(shell.dark)};
    auto t = d.t;
    float w = float(width()), h = float(height());
    panel.zones.clear();
    c.batchInDrawOrder(true);
    d.fill({0, 0, w, h}, t.base);
    d.title("Tracks", false, w);
    d.label(s.demo ? "Night Session" : "Multitrack session", {w / 2 - 120, 0, 240, 34}, 14, 0xffcccccc);
    d.plate({0, 34, w, loopTop - 34});
    d.button({10, 48, 74, 36}, A::Import, "+ Import");
    float pitch = std::clamp(std::floor((w - 582) / 6), 28.f, 46.f);
    float displayWidth = std::min(w - 116 - 6 * pitch, 606.f);
    float displayX = w - displayWidth - 10;
    d.playback(s, displayX - 11 - 6 * pitch, 48, pitch);
    d.display({displayX, 40, displayWidth, 52}, s, &status, shell.phase, shell.limiterEnabled,
              shell.isLimitingActive());
    d.gradient({0, loopTop, w, lanes - loopTop}, t.face, t.shade);
    d.grain({0, loopTop, w, lanes - loopTop});
    d.fill({0, loopTop, w, 1}, t.line);
    d.label("Zoom", {12, loopTop, 41, lanes - loopTop}, 14, t.soft, true);
    d.button({58, loopTop + 12, 30, 27}, A::Zoom, "−", -1);
    d.button({88, loopTop + 12, 30, 27}, A::Zoom, "+", 1);
    d.button({124, loopTop + 12, 42, 27}, A::Fit, "Fit");
    if (selected >= 0)
        d.button({181, loopTop + 12, 69, 27}, A::Delete, "Remove");
    laneWidth = std::max(1.f, w - header - 12);
    int count = int(s.tracks.size());
    float bottom = h - 30;
    viewHeight = std::max(1.f, bottom - lanes);
    laneHeight = heightScale > 0 ? heightScale : std::clamp(viewHeight / std::max(1, count), 62.f, 104.f);
    float contentHeight = count * laneHeight;
    scroll = std::clamp(scroll, 0.f, std::max(0.f, contentHeight - viewHeight));
    int first = int(scroll / laneHeight);
    double length = std::max(.00001, s.duration()), span = length / zoom;
    if (shell.follow && (s.cursor < offset || s.cursor > offset + span))
        offset = std::min(s.cursor, length - span);
    offset = std::clamp(offset, 0., length - span);
    auto pixel = [&](double time) { return header + float((time - offset) / span) * laneWidth; };
    auto bound = [&](double time) { return std::clamp(pixel(time), header, header + laneWidth); };
    d.fill({header, lanes, w - header, viewHeight}, t.track);
    d.fill({header, loopTop, w - header, rulerY - loopTop}, 0xff191a1b);
    d.gradient({header, rulerY, w - header, lanes - rulerY}, t.light, t.shade);
    panel.add({header, loopTop, laneWidth, rulerY - loopTop}, A::Range);
    panel.add({header, rulerY, laneWidth, lanes - rulerY}, A::Timeline);
    panel.add({header, lanes, laneWidth, viewHeight}, A::Seek);
    double unit = s.bars ? s.bar() : 1.;
    double step = unit;
    while (step / span * laneWidth < 58)
        step *= 2;
    if (!s.bars && step >= 8) {
        for (double v : {5., 10., 15., 30., 60., 120., 300., 600., 1200., 3600.})
            if (v / span * laneWidth >= 66) {
                step = v;
                break;
            }
    }
    while (step / span * laneWidth > 160 && step > .001)
        step /= s.bars && step == unit ? s.beats : 2;
    for (double at = std::floor(offset / step) * step; at < offset + span; at += step) {
        int divisions = s.bars && step == unit ? s.beats : 4;
        for (int k = 0; k < divisions; ++k) {
            float x = std::round(pixel(at + k * step / divisions));
            if (x < header || x > w - 11)
                continue;
            float tick = k ? 4.f : 10.f;
            d.fill({x, lanes - tick, 1, tick}, t.soft);
            d.fill({x, lanes, 1, viewHeight}, k ? (shell.dark ? 0x0effffff : 0x12000000) : t.line);
            if (k || x > w - 48)
                continue;
            char mark[48];
            if (s.bars) {
                int bar = int(std::floor(at / unit + .000001));
                if (step >= unit)
                    std::snprintf(mark, sizeof(mark), "%d", bar + 1);
                else {
                    double beat = 1 + (at / unit - bar) * s.beats;
                    std::snprintf(mark, sizeof(mark), step >= unit / s.beats ? "%d | %.0f" : "%d | %.3f",
                                  bar + 1, beat);
                }
            } else if (step >= 1)
                std::snprintf(mark, sizeof(mark), "%s", clockText(at + .00001).c_str());
            else
                std::snprintf(mark, sizeof(mark), "%.3fs", at);
            d.label(mark, {x + 4, rulerY, 80, 18}, 13, t.text, true);
        }
    }
    bool soloed = std::any_of(s.tracks.begin(), s.tracks.end(), [](auto& tr) { return tr.solo; });
    c.saveState();
    c.trimClampBounds(0, lanes, w - 12, viewHeight);
    size_t firstLaneHit = panel.zones.size();
    for (int i = first; i < count; ++i) {
        auto& tr = s.tracks[i];
        float y = lanes + laneHeight * i - scroll;
        if (y >= bottom)
            break;
        float row = y + laneHeight * .26f, level = y + laneHeight * .73f;
        unsigned col = tr.color;
        bool quiet = tr.mute || (!tr.solo && soloed);
        d.plate({0, y, header, laneHeight});
        if (selected == i)
            d.fill({0, y, header, laneHeight}, shell.dark ? 0x24ffffff : 0x18000000);
        d.fill({0, y, w, 1}, shell.dark ? 0xff050505 : 0xff777777);
        d.fill({0, y + 1, 7, laneHeight - 2}, shell.dark ? light[col] : deep[col]);
        d.fill({7, y + 1, 1, laneHeight - 2}, 0x88ffffff);
        panel.add({0, y, header, laneHeight}, A::Surface, i);
        d.label(i < 9 ? "0" + std::to_string(i + 1) : std::to_string(i + 1), {12, row - 12, 22, 24}, 13,
                t.soft);
        Rect nameBox{37, row - 12, 141, 24};
        panel.add(nameBox, A::Name, i);
        if (editing == i) {
            d.fill(nameBox, selectAll ? 0xff315f96 : t.track, 3);
            d.border(nameBox, t.text, 3);
            auto visible = draft;
            if (!selectAll)
                visible.insert(caret, 1, U'|');
            d.label(visage::String::convertToUtf8(visible), {41, row - 12, 132, 24}, 17,
                    selectAll ? white : t.text, true);
        } else
            d.label(tr.name, {40, row - 12, 136, 24}, 17, t.text, true);
        d.button({183, row - 12, 32, 24}, A::Mute, "M", i, tr.mute);
        d.button({216, row - 12, 32, 24}, A::Solo, "S", i, tr.solo);
        Rect gain{24, level - 11, 146, 22};
        d.range(gain, (tr.gain + 36) / 48);
        panel.add({gain.x - 7, level - 13, gain.w + 14, 26}, A::Gain, i);
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%+.1f dB", double(tr.gain));
        d.label(buf, {182, level - 12, 66, 24}, 14, t.soft);
        for (int j = 0; j < int(tr.clips.size()); ++j) {
            auto& clip = tr.clips[j];
            float a = bound(clip.start), b = bound(clip.start + clip.length);
            if (b <= a)
                continue;
            Rect area{a, y + 4, b - a, laneHeight - 8};
            panel.add(area, A::Move, i, j);
            unsigned edge = quiet ? t.soft : shell.dark ? light[col] : deep[col];
            unsigned ink = quiet ? t.soft : shell.dark ? 0xfff2f5fa : darkInk[col];
            d.fill(area, quiet ? t.face : shell.dark ? deep[col] : light[col], 3);
            if (b - a < 3)
                continue;
            d.gradient(area, 0x1cffffff, 0x12000000, 3);
            d.fill({a + 1, area.y + 1, b - a - 2, 3}, edge, 1);
            int n = int(clip.traces.size());
            for (int k = 0; k < n; ++k) {
                float traceHeight = (area.h - 6) / n;
                float mid = area.y + 4 + (k + .5f) * traceHeight;
                d.fill({a + 1, mid, b - a - 2, 1}, shell.dark ? 0x38ffffff : 0x38000000);
                c.setColor(ink);
                double perPixel = span / (laneWidth * clip.length);
                double start = (offset - clip.start) / clip.length;
                for (float x = std::floor(a); x < b; x += 1) {
                    double from = start + (x - header) * perPixel;
                    Peak peak = clip.traces[k].range(from, from + perPixel);
                    float top = mid - peak.high * traceHeight * .49f;
                    float height = (peak.high - peak.low) * traceHeight * .49f;
                    c.rectangle(x, top, 1, std::max(1.f, height));
                }
            }
            d.border(area, selected == i ? t.text : edge, 3);
        }
    }
    c.restoreState();
    for (size_t i = firstLaneHit; i < panel.zones.size(); ++i) {
        auto& r = panel.zones[i].box;
        float edge = std::min(bottom, r.y + r.h);
        r.y = std::max(lanes, r.y);
        r.h = std::max(0.f, edge - r.y);
    }
    d.fill({header - 2, loopTop, 2, bottom - loopTop}, 0x78000000);
    // A locator strip above the scale. Both edges track the exact time,
    // even when one is outside the current view.
    float in = bound(s.loopIn), out = bound(s.loopOut);
    if (out > in) {
        Rect brace{in, loopTop + 2, out - in, 17};
        unsigned edge = s.cycling ? 0xff83d9ff : 0xffd2d5d8;
        d.gradient(brace, s.cycling ? 0xff91e1ff : 0xffd9dcdf, s.cycling ? 0xff2586cc : 0xff797e83, 2);
        d.fill({in, loopTop + 2, out - in, 1}, 0xb0ffffff);
        d.fill({in, loopTop + 18, out - in, 1}, 0x75000000);
        d.fill({in, rulerY, out - in, bottom - rulerY}, s.cycling ? 0x1659bdff : 0x07ffffff);
        panel.add(brace, A::Brace);
        if (out - in > 46)
            for (int j = -2; j <= 2; ++j) {
                float x = std::round((in + out) * .5f) + j * 3;
                d.fill({x, loopTop + 7, 1, 8}, 0x99000000);
                d.fill({x + 1, loopTop + 7, 1, 8}, 0x70ffffff);
            }
        for (int k : {0, 1}) {
            float x = pixel(k ? s.loopOut : s.loopIn);
            if (x < header || x > header + laneWidth)
                continue;
            float dir = k ? -1.f : 1.f;
            float extent = std::min(12.f, (out - in) * .5f);
            d.fill({x, rulerY - 2, 1, bottom - rulerY + 2}, s.cycling ? 0xad2586cc : 0x45000000);
            if (extent >= 5) {
                c.setColor(0xff19242e);
                c.triangle(x + dir * 2, loopTop + 4, x + dir * 2, loopTop + 17, x + dir * extent,
                           loopTop + 10.5f);
                d.fill({x, loopTop + 2, 1, 17}, edge);
            }
            Rect handle{k ? x - extent : x - 5, loopTop, extent + 5, 21};
            if (d.hover(handle))
                d.fill({k ? x - extent : x, loopTop + 2, extent, 17}, 0x60ffffff, 1);
            panel.add(handle, k ? A::End : A::Start);
        }
    }
    float head = std::round(pixel(s.cursor));
    if (head >= header && head <= w - 11) {
        d.fill({head - 1, lanes, 3, viewHeight}, 0x99ffffff);
        d.fill({head, lanes, 1, viewHeight}, 0xff101010);
        d.fill({head - 6, lanes - 11, 13, 6}, 0xff101010, 1);
        c.setColor(0xff101010);
        c.triangle(head - 6, lanes - 6, head + 7, lanes - 6, head + .5f, lanes + 2);
        d.fill({head - 4, lanes - 9, 9, 2}, 0xffeeeeee);
    }
    d.plate({0, bottom, w, 30});
    d.label("Drop WAV / FLAC / MP3 files here", {14, bottom, header - 22, 29}, 13, t.soft, true);
    if (zoom > 1) {
        d.fill({header, bottom + 9, laneWidth, 12}, 0xff101112, 4);
        float thumb = std::max(18.f, laneWidth / float(zoom));
        d.gradient(
            {header + float(offset / (length - span)) * (laneWidth - thumb), bottom + 10, thumb, 10},
            0xffdddddd, 0xff787878, 3);
        panel.add({header, bottom, laneWidth, 29}, A::Scroll);
    } else
        d.label(
            w > 810
                ? "Wheel on ruler   Zoom time       Ctrl / Cmd + wheel   Track height       Shift + "
                  "wheel   Scroll time"
                : "Ruler wheel   Zoom time     Ctrl / Cmd + wheel   Height     Shift + wheel   Scroll",
            {header + 12, bottom, laneWidth - 20, 29}, 13, t.soft, true);
    if (contentHeight > viewHeight) {
        d.fill({w - 11, lanes, 11, viewHeight}, t.track);
        d.fill({w - 9, lanes + viewHeight * scroll / contentHeight, 7,
                viewHeight * viewHeight / contentHeight},
               t.soft, 3);
        panel.add({w - 12, lanes, 12, viewHeight}, A::VerticalScroll);
    }
    if (popup.action == A::TrackMenu && size_t(selected) < s.tracks.size()) {
        panel.zones.clear();
        Rect pop{std::min(popup.box.x, w - 212), std::min(popup.box.y, h - 199), 204, 190};
        d.shadow(pop);
        d.fill(pop, graphite, 7);
        d.border(pop, 0xff57585a, 7);
        auto entry = [&](float top, A a, string title) {
            Rect row{pop.x + 5, pop.y + top, 194, 30};
            if (d.hover(row))
                d.fill(row, 0xff444648, 4);
            d.label(title, {row.x + 9, row.y, 172, 30}, 15, white, true);
            panel.add(row, a);
        };
        entry(5, A::Rename, "Rename");
        d.label("Track color", {pop.x + 14, pop.y + 36, 165, 22}, 13, 0xffcccccc, true);
        for (int j = 0; j < int(trackColors); ++j) {
            Rect sw{pop.x + 11 + (j % 8) * 23.f, pop.y + 63 + (j / 8) * 33.f, 20, 29};
            d.gradient(sw, light[j], deep[j], 3);
            if (d.hover(sw) || int(s.tracks[selected].color) == j)
                d.border(sw, white, 3);
            if (int(s.tracks[selected].color) == j) {
                d.line(sw.x + 5, sw.y + 15, sw.x + 9, sw.y + 19, white, 2);
                d.line(sw.x + 9, sw.y + 19, sw.x + 16, sw.y + 10, white, 2);
            }
            panel.add(sw, A::Color, j);
        }
        d.fill({pop.x + 9, pop.y + 143, 186, 1}, 0xff515153);
        entry(150, A::Delete, "Remove track");
    } else if (popup.action != A::None) {
        std::vector<string> opts;
        if (popup.action == A::Ruler)
            opts = {"Bars & Beats", "Seconds"};
        else if (popup.action == A::Meter)
            opts = {"2/4", "3/4", "4/4", "5/4", "6/4", "7/4"};
        else
            opts = {"− 1 BPM", "+ 1 BPM", "60",  "72",  "80",  "90", "96",
                    "100",     "110",     "120", "128", "140", "160"};
        int rows = std::max(1, std::min(int(opts.size()), int((h - 66) / 29)));
        float colWidth = 134.f;
        float top = std::min(popup.box.y + popup.box.h + 4, h - rows * 29 - 14);
        Rect pop{popup.box.x, top, colWidth * float((int(opts.size()) + rows - 1) / rows) + 8,
                 rows * 29.f + 8};
        pop.x = std::min(pop.x, w - pop.w - 8);
        d.shadow(pop);
        d.fill(pop, t.base, 6);
        d.border(pop, t.line, 6);
        panel.zones.clear();
        for (int i = 0; i < int(opts.size()); ++i) {
            Rect r{pop.x + 4 + colWidth * (i / rows), top + 4 + (i % rows) * 29.f, colWidth, 29};
            panel.add(r, A::Assign, i);
            if (d.hover(r))
                d.fill(r, t.hot, 4);
            d.label(opts[i], r, 14);
        }
    }
    if (files)
        drawBrowser(c);
    c.batchInDrawOrder(false);
}
void Tracks::rename(int i) {
    if (size_t(i) >= shell.session.tracks.size())
        return;
    selected = editing = i;
    draft = visage::String::convertToUtf32(shell.session.tracks[i].name);
    caret = draft.size();
    selectAll = true;
    scroll = std::max(
        0.f, std::min(i * laneHeight,
                      std::max(scroll, i * laneHeight + std::min(viewHeight, laneHeight) - viewHeight)));
    popup = active = panel.held = {};
    redraw();
}
void Tracks::finishRename(bool save) {
    auto& s = shell.session;
    if (save && size_t(editing) < s.tracks.size() &&
        draft.find_first_not_of(U" ") != std::u32string::npos) {
        s.tracks[editing].name = visage::String::convertToUtf8(draft);
        ++s.revision;
    }
    editing = -1;
    redraw();
}
void Tracks::textInput(const string& text) {
    if (editing < 0)
        return;
    for (char32_t ch : visage::String::convertToUtf32(text)) {
        if (ch < 32 || ch == 127)
            continue;
        if (selectAll) {
            draft.clear();
            caret = 0;
            selectAll = false;
        }
        if (draft.size() < 96)
            draft.insert(caret++, 1, ch);
    }
    redraw();
}
bool Tracks::editKey(const visage::KeyEvent& e) {
    auto k = e.keyCode();
    if (k == Key::Escape)
        finishRename(false);
    else if (k == Key::Return || k == Key::KPEnter)
        finishRename(true);
    else if (k == Key::Tab) {
        int next = editing + (e.isShiftDown() ? -1 : 1);
        finishRename(true);
        rename(next);
    } else if (k == Key::A && e.isMainModifier())
        selectAll = true;
    else if (k == Key::Backspace || k == Key::Delete) {
        if (selectAll) {
            draft.clear();
            caret = 0;
        } else if (k == Key::Backspace && caret)
            draft.erase(--caret, 1);
        else if (k == Key::Delete && caret < draft.size())
            draft.erase(caret, 1);
        selectAll = false;
    } else if (k == Key::Left || k == Key::Right || k == Key::Home || k == Key::End) {
        if (k == Key::Home || (selectAll && k == Key::Left))
            caret = 0;
        else if (k == Key::End || selectAll)
            caret = draft.size();
        else if (k == Key::Left && caret)
            --caret;
        else if (k == Key::Right && caret < draft.size())
            ++caret;
        selectAll = false;
    }
    redraw();
    return true;
}
void Tracks::mouseDown(const Mouse& e) {
    requestKeyboardFocus();
    auto hit = panel.find(e.position);
    auto& s = shell.session;
    int i = hit.index;
    if (editing >= 0)
        finishRename(true);
    if (e.shouldTriggerPopup()) {
        if (!files && popup.action == A::None && e.position.x < header && e.position.y >= lanes &&
            e.position.y < height() - 30) {
            int index = int((e.position.y - lanes + scroll) / laneHeight);
            if (size_t(index) < s.tracks.size()) {
                selected = index;
                popup = {{e.position.x, e.position.y, 0, 0}, A::TrackMenu};
            }
        } else
            popup = {};
        redraw();
        return;
    }
    if (!e.isLeftButton())
        return;
    if (popup.action == A::TrackMenu) {
        popup = {};
        if (hit.action == A::Rename)
            rename(selected);
        if (hit.action == A::Color && size_t(selected) < s.tracks.size()) {
            s.tracks[selected].color = unsigned(i);
            ++s.revision;
        }
        redraw();
        if (hit.action != A::Delete)
            return;
    }
    // A full-length loop has no travel. Drag inside it to make the first selection.
    if (hit.action == A::Brace && e.repeatClickCount() != 2 &&
        (e.isShiftDown() || (s.loopIn == 0 && s.loopOut >= s.duration())))
        hit.action = A::Range;
    active = panel.held = hit;
    if (files) {
        if (hit.action == A::Cancel)
            files = false;
        if (hit.action == A::Folder)
            browse(i < 0 ? (folder == folder.root_path() ? fs::path{} : folder.parent_path())
                         : entries.at(i));
        if (hit.action == A::Choose) {
            auto file = entries.at(i);
            if (e.repeatClickCount() == 2)
                loadWaves({file});
            else {
                auto it = std::find(chosen.begin(), chosen.end(), file);
                if (it == chosen.end())
                    chosen.push_back(file);
                else
                    chosen.erase(it);
            }
        }
        if (hit.action == A::Load && !chosen.empty())
            loadWaves(chosen);
        return;
    }
    if (popup.action != A::None) {
        if (hit.action == A::Assign) {
            if (popup.action == A::Ruler)
                s.bars = i == 0;
            if (popup.action == A::Meter)
                s.beats = i + 2;
            if (popup.action == A::Tempo) {
                constexpr int rates[]{60, 72, 80, 90, 96, 100, 110, 120, 128, 140, 160};
                s.bpm = i < 2 ? std::clamp(s.bpm + 2 * i - 1, 30, 300) : rates[i - 2];
            }
        }
        popup = active = {};
        return;
    }
    double prevCursor = s.cursor;
    if (shell.transport(hit.action)) {
        shell.notifyTransportChanged(hit.action == A::Home || hit.action == A::Next ||
                                     s.cursor != prevCursor);
        redraw();
        return;
    }
    if (size_t(i) < s.tracks.size()) {
        auto& tr = s.tracks[i];
        switch (hit.action) {
        case A::Mute:
            tr.mute = !tr.mute;
            shell.notifySessionChanged();
            break;
        case A::Solo:
            tr.solo = !tr.solo;
            shell.notifySessionChanged();
            break;
        case A::Gain:
            if (e.repeatClickCount() == 2) {
                tr.gain = 0;
                active = {};
                shell.notifySessionChanged();
            } else
                mouseDrag(e);
            break;
        case A::Move:
            if (size_t(hit.clip) >= tr.clips.size())
                return;
            selected = i;
            anchor = e.position.x;
            clipStart = tr.clips[hit.clip].start;
            if (e.repeatClickCount() == 2) {
                s.cursor = seconds(float(anchor));
                shell.notifyTransportChanged(true);
            }
            break;
        case A::Name:
            selected = i;
            if (e.repeatClickCount() == 2)
                rename(i);
            break;
        case A::Surface:
            selected = i;
            break;
        default:
            break;
        }
    }
    switch (hit.action) {
    case A::Ruler:
    case A::Meter:
    case A::Tempo:
        popup = hit;
        break;
    case A::Fit:
        scale(0);
        heightScale = scroll = 0;
        break;
    case A::Timeline:
        anchor = e.position.x;
        dragY = e.position.y;
        zoomDrag = false;
        break;
    case A::Start:
    case A::End:
        anchor = seconds(e.position.x) - (hit.action == A::Start ? s.loopIn : s.loopOut);
        break;
    case A::Brace:
        anchor = seconds(e.position.x) - s.loopIn;
        if (e.repeatClickCount() == 2) {
            double bracePrev = s.cursor;
            shell.transport(A::Loop);
            shell.notifyTransportChanged(s.cursor != bracePrev);
        }
        break;
    case A::Zoom:
        scale(i < 0 ? .5 : 2);
        break;
    case A::VerticalScroll:
    case A::Scroll:
    case A::Seek:
        mouseDrag(e);
        break;
    case A::Range:
        anchor = seconds(e.position.x);
        s.cursor = anchor;
        shell.notifyTransportChanged(true);
        break;
    case A::Import:
        browse(folder);
        break;
    case A::Delete:
        if (size_t(selected) < s.tracks.size()) {
            s.tracks.erase(s.tracks.begin() + selected);
            ++s.revision;
            selected = -1;
            s.setLoop(s.loopIn, s.loopOut);
            s.cursor = std::min(s.cursor, s.duration());
            scale(1);
            shell.loadedAudioBytes = sessionAudioBytes(s);
            shell.notifySessionChanged();
            shell.notifyTransportChanged(true);
        }
        break;
    default:
        break;
    }
    redraw();
}
void Tracks::mouseDrag(const Mouse& e) {
    auto& s = shell.session;
    float x = e.position.x;
    double at = seconds(x);
    if (active.action == A::Seek) {
        shell.follow = true;
        double prev = s.cursor;
        s.cursor = at;
        if (s.cursor != prev)
            shell.notifyTransportChanged(true);
    }
    if (active.action == A::Scroll) {
        float thumb = std::max(18.f, laneWidth / float(zoom));
        offset = clamp((x - header - thumb * .5f) / std::max(1.f, laneWidth - thumb)) *
                 (s.duration() - s.duration() / zoom);
        shell.follow = false;
    }
    if (active.action == A::VerticalScroll)
        scroll =
            (e.position.y - lanes) / viewHeight * float(s.tracks.size()) * laneHeight - viewHeight * .5f;
    if (active.action == A::Timeline) {
        float delta = dragY - e.position.y;
        if (std::abs(delta) > 1 || zoomDrag) {
            zoomDrag = true;
            scale(std::exp2(delta / 100.), float(anchor));
            dragY = e.position.y;
        }
    }
    if (active.action == A::Brace) {
        double len = s.loopOut - s.loopIn;
        double start = std::clamp(at - anchor, 0., std::max(0., s.duration() - len));
        s.setLoop(start, start + len);
        shell.notifyTransportChanged(false);
    }
    if (active.action == A::Range || active.action == A::Start || active.action == A::End) {
        if (active.action == A::Start)
            s.setLoop(std::min(at - anchor, s.loopOut - .05), s.loopOut);
        if (active.action == A::End)
            s.setLoop(s.loopIn, std::max(at - anchor, s.loopIn + .05));
        if (active.action == A::Range)
            s.setLoop(anchor, at);
        s.cycling = true;
        shell.notifyTransportChanged(false);
    }
    if (size_t(active.index) >= s.tracks.size())
        return;
    auto& tr = s.tracks[active.index];
    if (active.action == A::Gain) {
        float prevGain = tr.gain;
        tr.gain = std::round((clamp((x - active.box.x - 7) / (active.box.w - 14)) * 48 - 36) * 10) / 10;
        if (tr.gain != prevGain)
            shell.notifySessionChanged();
    }
    if (active.action == A::Move && size_t(active.clip) < tr.clips.size()) {
        auto& clip = tr.clips[active.clip];
        double prevStart = clip.start;
        double left =
            active.clip ? tr.clips[active.clip - 1].start + tr.clips[active.clip - 1].length : 0.;
        double right = size_t(active.clip + 1) < tr.clips.size()
                           ? tr.clips[active.clip + 1].start - clip.length
                           : s.duration() - clip.length;
        clip.start = std::clamp(clipStart + (x - anchor) * s.duration() / zoom / laneWidth, left,
                                std::max(left, right));
        if (clip.start != prevStart)
            shell.notifySessionChanged();
    }
    redraw();
}
bool Tracks::mouseWheel(const Mouse& e) {
    if (editing >= 0)
        finishRename(true);
    float ticks = std::clamp(e.wheel_delta_y, -6.f, 6.f);
    bool ruler = e.position.x >= header && e.position.y >= loopTop && e.position.y < lanes;
    if (files)
        fileTop = std::max(0, fileTop + (ticks < 0 ? 3 : -3));
    else if (popup.action != A::None || active.action != A::None)
        return true;
    else if ((e.isMainModifier() && e.isShiftDown()) ||
             (ruler && !e.isShiftDown() && !e.isMainModifier()))
        scale(std::pow(1.25, ticks), e.position.x);
    else if (e.isMainModifier())
        resizeLanes(std::pow(1.2f, ticks), e.position.y);
    else if (e.isShiftDown() || e.wheel_delta_x) {
        shell.follow = false;
        double length = shell.session.duration();
        offset = std::clamp(offset - double(ticks + e.wheel_delta_x) * length / zoom * .07, 0.,
                            length - length / zoom);
    } else
        scroll -= ticks * std::min(72.f, laneHeight);
    redraw();
    return true;
}
bool Tracks::keyPress(const visage::KeyEvent& e) {
    if (editing >= 0)
        return editKey(e);
    if (e.isRepeat())
        return true;
    Key k = e.keyCode();
    if (k == Key::Escape) {
        if (files)
            files = false;
        else if (popup.action != A::None)
            popup = {};
        else
            hide();
        return true;
    }
    if (files) {
        if (k == Key::Return && !chosen.empty())
            loadWaves(chosen);
        return true;
    }
    if (k == Key::E || k == Key::W) {
        if (e.isShiftDown())
            resizeLanes(k == Key::E ? 1.25f : .8f, lanes + viewHeight / 2);
        else
            scale(k == Key::E ? 2 : .5);
    } else if (k == Key::L && e.isShiftDown()) {
        double length = shell.session.duration();
        zoom =
            std::clamp(length / std::max(.00001, shell.session.loopOut - shell.session.loopIn), 1., 512.);
        offset = shell.session.loopIn;
        shell.follow = false;
    } else if (k == Key::Z && e.isAltDown())
        scale(0);
    else if (k == Key::I && e.isMainModifier())
        browse(folder);
    else if (k == Key::Space) {
        double prev = shell.session.cursor;
        shell.transport(A::Play);
        shell.notifyTransportChanged(shell.session.cursor != prev);
    } else if (k == Key::Home) {
        shell.transport(A::Home);
        shell.notifyTransportChanged(true);
    } else if (k == Key::L) {
        double prev = shell.session.cursor;
        shell.transport(A::Loop);
        shell.notifyTransportChanged(shell.session.cursor != prev);
    } else if (k == Key::K) {
        shell.transport(A::Stop);
        shell.notifyTransportChanged(false);
    } else if (k == Key::F3)
        hide();
    else
        return false;
    redraw();
    return true;
}
void Tracks::browse(fs::path dir) {
    if (job.valid())
        return;
    if (!files) {
        chosen.clear();
        if (dir.empty()) {
            dir = fs::current_path();
        }
    }
    files = true;
    entries.clear();
    fileTop = 0;
    folder = dir;
    std::error_code ec;
    if (dir.empty()) {
#ifdef _WIN32
        for (char letter = 'A'; letter <= 'Z'; ++letter) {
            fs::path root = string(1, letter) + ":/";
            if (fs::is_directory(root, ec))
                entries.push_back(root);
        }
        return;
#else
        folder = dir = "/";
#endif
    }
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
        auto path = it->path();
        auto name = utf8(path.filename());
        if (name.starts_with("."))
            continue;
        std::error_code ignored;
        if (it->is_directory(ignored) ||
            (audio::isSupportedAudioExtension(path) && it->is_regular_file(ignored)))
            entries.push_back(path);
    }
    std::sort(entries.begin(), entries.end());
}
void Tracks::drawBrowser(Canvas& c) {
    panel.zones.clear();
    Draw d{c, paint, panel, chromeColors(shell.dark)};
    auto t = d.t;
    d.fill({0, 34, float(width()), float(height() - 34)}, 0x79000000);
    float x = width() * .5f - 290, y = 54;
    int n = std::max(1, int((height() - 182) / 30));
    Rect modal{x, y, 580, 118 + n * 30.f};
    d.shadow(modal);
    d.fill(modal, t.base, 9);
    d.button({x + 14, y + 12, 58, 28}, A::Folder, "Up");
    d.label(folder.empty() ? "Volumes" : utf8(folder), {x + 84, y + 12, 478, 28}, 16, t.text, true);
    fileTop = std::clamp(fileTop, 0, std::max(0, int(entries.size()) - n));
    if (entries.empty())
        d.label("No audio files or folders here", {x, y + 60, 580, 30}, 15, t.soft);
    for (int i = fileTop; i < std::min(fileTop + n, int(entries.size())); i++) {
        Rect row{x + 12, y + 47 + (i - fileTop) * 30.f, 556, 29};
        auto& path = entries[i];
        std::error_code error;
        bool folderEntry = fs::is_directory(path, error);
        bool marked = std::find(chosen.begin(), chosen.end(), path) != chosen.end();
        if (d.hover(row) || marked)
            d.fill(row, t.hot, 4);
        panel.add(row, folderEntry ? A::Folder : A::Choose, i);
        d.label(folderEntry ? ">" : marked ? "✓" : "·", {row.x, row.y, 32, 29}, 17);
        d.label(utf8(path.has_filename() ? path.filename() : path), {row.x + 34, row.y, 506, 29}, 15,
                t.text, true);
    }
    float bottom = modal.y + modal.h - 47;
    d.label(std::to_string(chosen.size()) + " selected   /   WAV / FLAC / MP3",
            {x + 19, bottom, 305, 32}, 14, t.soft, true);
    d.button({x + 336, bottom, 98, 32}, A::Cancel, "Cancel");
    d.button({x + 444, bottom, 118, 32}, A::Load, "Import", 0, !chosen.empty());
}
void Tracks::dropFiles(const std::vector<string>& paths) {
    std::vector<fs::path> result;
    for (auto& path : paths)
        result.push_back(fs::path(std::u8string(path.begin(), path.end())));
    loadWaves(std::move(result));
}
void Tracks::loadWaves(std::vector<fs::path> paths) {
    if (editing >= 0)
        finishRename(true);
    if (job.valid() || paths.empty())
        return;
    files = false;
    status = "Decoding audio…";
    const unsigned targetRate = shell.audioSampleRate > 0 ? shell.audioSampleRate : 48000u;
    const size_t usedBytes = sessionAudioBytes(shell.session);
    shell.loadedAudioBytes = usedBytes;
    job = std::async(std::launch::async, [paths = std::move(paths), targetRate, usedBytes] {
        ImportResult result;
        size_t budgetUsed = usedBytes;
        for (const auto& path : paths) {
            try {
                auto decoded = audio::decodeAudioFile(path, targetRate, budgetUsed);
                if (decoded.audio)
                    budgetUsed += decoded.audio->memoryBytes();
                result.tracks.push_back(std::move(decoded.track));
            } catch (const std::exception& e) {
                ++result.failed;
                const string msg = e.what();
                if (msg.find("budget") != string::npos)
                    result.budgetExceeded = true;
                if (result.error.empty())
                    result.error = msg;
            }
        }
        return result;
    });
}
void Tracks::poll() {
    if (!job.valid() || job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    auto result = job.get();
    if (!result.tracks.empty()) {
        shell.session.append(std::move(result.tracks));
        resetView();
        shell.loadedAudioBytes = sessionAudioBytes(shell.session);
        shell.notifySessionChanged();
        shell.notifyTransportChanged(true);
    } else {
        shell.loadedAudioBytes = sessionAudioBytes(shell.session);
    }
    if (result.budgetExceeded && result.failed > 0)
        status = result.failed > 1 ? "Memory limit (" + std::to_string(result.failed) + " failed)"
                                   : "Memory limit";
    else if (result.failed > 0)
        status = result.failed == 1 && !result.error.empty()
                     ? (result.error.size() > 18 ? "Import failed" : result.error)
                     : std::to_string(result.failed) + " failed";
    else
        status.clear();
}
} // namespace lab::ui
