// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "platform/platform.hpp"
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
constexpr float header = 304, loopTop = 98, rulerY = loopTop + 21, lanes = rulerY + 31;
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
        if (lamp) {
            unsigned top = lamp == green        ? 0xff229954
                           : lamp == 0xff76d8ff ? 0xff236fa0
                                                : 0xffbb302b;
            gradient(face, top, lamp, 2.5f);
        } else if (down)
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
        unsigned lamp = 0;
        if (on)
            lamp = a == A::TrackOn                    ? green
                   : (a == A::Snap || a == A::Follow) ? 0xff76d8ff
                                                      : 0xffffc866;
        unsigned ink = key(r, down, lamp);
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
    // Continuous horizontal stereo loudness meter (no dBFS label; smooth green->amber->red fill).
    void continuousMeter(Rect r, float peakL, float peakR, bool clipped, const string* infoLine,
                         bool mini, Rect& outMeterRect) {
        outMeterRect = r;
        auto peakToNorm = [](float peak) {
            if (peak <= 1e-6f)
                return 0.f;
            const float db = 20.f * std::log10(peak);
            return clamp((db + 60.f) / 60.f);
        };
        static const visage::Brush kMeterBrush = visage::Brush::horizontal(
            visage::Gradient::fromSampleFunction(128, [](float t) {
                const visage::Color low(0xff149644);
                const visage::Color mid(0xff42eb70);
                const visage::Color warn(0xffffbe33);
                const visage::Color hot(0xffff3b30);
                if (t < 0.72f)
                    return low.interpolateWith(mid, t / 0.72f);
                if (t < 0.90f)
                    return mid.interpolateWith(warn, (t - 0.72f) / 0.18f);
                return warn.interpolateWith(hot, std::min(1.f, (t - 0.90f) / 0.08f));
            }));

        const float nL = peakToNorm(peakL);
        const float nR = peakToNorm(peakR);

        if (mini) {
            Rect clipRect{r.x + r.w - 13.f, r.y + (r.h - 14.f) * .5f, 11.f, 14.f};
            panel.add(clipRect, A::ClearClip);
            if (clipped) {
                fill({clipRect.x - 1.5f, clipRect.y - 1.5f, clipRect.w + 3.f, clipRect.h + 3.f},
                     0x48ff3b30, 3.f);
                gradient(clipRect, 0xffff5449, 0xffcc2219, 2.f);
                border(clipRect, 0xffff928a, 2.f);
            } else {
                fill(clipRect, 0xff1e1012, 2.f);
                border(clipRect, hover(clipRect) ? 0xff803b41 : 0xff402125, 2.f);
            }

            float mx = r.x + 2.f;
            float mw = std::max(24.f, clipRect.x - 4.f - mx);
            float barH = 5.f;
            float topY = r.y + (r.h - (barH * 2.f + 3.f)) * .5f;
            for (int ch = 0; ch < 2; ++ch) {
                float ry = topY + float(ch) * (barH + 3.f);
                float norm = ch == 0 ? nL : nR;
                fill({mx, ry, mw, barH}, 0xff061019, 1.5f);
                border({mx, ry, mw, barH}, 0xff172a3b, 1.5f);
                float fillW = norm * mw;
                if (fillW >= 1.f) {
                    c.saveState();
                    c.trimClampBounds(mx, ry, fillW, barH);
                    c.setColor(kMeterBrush);
                    c.roundedRectangle(mx, ry, mw, barH, 1.5f);
                    c.restoreState();
                    fill({mx, ry, fillW, 1.f}, 0x26ffffff);
                }
            }
            return;
        }

        // Full-size continuous stereo loudness meter + CLIP LED + info line below.
        label("L", {r.x + 2.f, r.y + 5.f, 9.f, 9.f}, 8.5f, 0xff82a9c4);
        label("R", {r.x + 2.f, r.y + 15.f, 9.f, 9.f}, 8.5f, 0xff82a9c4);

        Rect clipRect{r.x + r.w - 37.f, r.y + 6.f, 33.f, 17.f};
        panel.add(clipRect, A::ClearClip);
        if (clipped) {
            fill({clipRect.x - 1.5f, clipRect.y - 1.5f, clipRect.w + 3.f, clipRect.h + 3.f},
                 0x48ff3b30, 4.f);
            gradient(clipRect, 0xffff5449, 0xffcc2219, 3.f);
            border(clipRect, 0xffff928a, 3.f);
            label("CLIP", clipRect, 9.5f, white);
        } else {
            fill(clipRect, 0xff1d1012, 3.f);
            border(clipRect, hover(clipRect) ? 0xff7d3a40 : 0xff3f2125, 3.f);
            label("CLIP", clipRect, 9.5f, 0xff7f464b);
        }

        float mx = r.x + 13.f;
        float mw = std::max(44.f, clipRect.x - 6.f - mx);
        float barH = 7.f;
        for (int ch = 0; ch < 2; ++ch) {
            float ry = r.y + (ch == 0 ? 6.f : 16.f);
            float norm = ch == 0 ? nL : nR;
            fill({mx, ry, mw, barH}, 0xff061019, 2.f);
            border({mx, ry, mw, barH}, 0xff162939, 2.f);
            float fillW = norm * mw;
            if (fillW >= 1.f) {
                c.saveState();
                c.trimClampBounds(mx, ry, fillW, barH);
                c.setColor(kMeterBrush);
                c.roundedRectangle(mx, ry, mw, barH, 2.f);
                c.restoreState();
                fill({mx, ry + .5f, fillW, 1.5f}, 0x2bffffff);
            }
        }

        if (infoLine && !infoLine->empty()) {
            label(*infoLine, {r.x + 3.f, r.y + 27.f, r.w - 7.f, 18.f}, 10.5f, 0xff7ca9c8, true);
        }
    }
    // A single smoked face for both windows. In the desk transport bar, the right section
    // integrates the continuous stereo loudness meter and audio status line into the same glass.
    void display(Rect r, const Session& s, const string* status, double phase, bool limiterOn,
                 bool limActive, bool withMeter = false, float peakL = 0.f, float peakR = 0.f,
                 bool clipped = false, const string* audioInfo = nullptr,
                 Rect* meterOut = nullptr) {
        fill({r.x, r.y + 1, r.w, r.h}, 0x80ffffff, 4);
        gradient(r, 0xff050506, 0xff505154, 4);
        Rect glass{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        gradient(glass, 0xff020912, 0xff0a1a28, 3);
        gradient({glass.x + 1, glass.y + 1, glass.w - 2, glass.h * .43f}, 0x1dc0d6ff, 0x05e3f4ff, 2);
        constexpr unsigned blue = 0xff83d6ff, dim = 0xff6796b1;
        float x = r.x, y = r.y + r.h / 2;
        auto divider = [&](float dx) { fill({x + dx, y - 19, 1, 38}, 0xff284054); };
        if (r.h < 38) {
            if (withMeter && r.w >= 186.f) {
                float clockW = 112.f;
                counter({x + 2.f, r.y, clockW, r.h}, s.cursor, 8.2f);
                if (limActive) {
                    c.setColor(0xffffb84d);
                    c.circle(x + clockW - 5.f, r.y + 4.f, 4.f);
                }
                fill({x + clockW + 4.f, r.y + 5.f, 1.f, r.h - 10.f}, 0xff284054);
                Rect miniMeter{x + clockW + 7.f, r.y + 2.f, r.w - clockW - 10.f, r.h - 4.f};
                Rect tmp{};
                continuousMeter(miniMeter, peakL, peakR, clipped, nullptr, true,
                                meterOut ? *meterOut : tmp);
            } else {
                counter(r, s.cursor, 9);
            }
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

        if (withMeter) {
            float meterW = std::clamp(r.w * 0.35f, 186.f, 212.f);
            float timeAvail = r.w - meterW - 4.f;
            float next = 151.f;
            if (timeAvail >= 286.f) {
                divider(next);
                for (int i = 0; i < 2; ++i) {
                    float top = y - 22 + 22 * i;
                    label(i ? "OUT" : "IN", {x + 154, top, 31, 22}, 12, blue);
                    counter({x + 185, top, 99, 22}, i ? s.loopOut : s.loopIn, 7.5f);
                }
                next = 289.f;
            }
            if (timeAvail >= 396.f) {
                divider(next);
                label("TOTAL", {x + next, y - 22, 110, 18}, 12, dim);
                counter({x + next, y - 4, 110, 24}, s.duration(), 8);
                next += 110.f;
            }
            divider(next);
            Rect meterArea{x + next + 4.f, glass.y + 1.f, r.w - next - 7.f, glass.h - 2.f};
            Rect tmp{};
            continuousMeter(meterArea, peakL, peakR, clipped, audioInfo, false,
                            meterOut ? *meterOut : tmp);
            return;
        }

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
    void speakerButton(Rect r, bool popupOpen, float outGainDb) {
        panel.add(r, A::OutputPopup);
        const bool down = popupOpen || panel.held.action == A::OutputPopup;
        const unsigned lamp = popupOpen ? 0xffffc866 : 0;
        const unsigned ink = key(r, down, lamp);
        const float cx = r.x + r.w * .5f;
        const float cy = r.y + r.h * .5f + (down ? 1.f : -1.f);
        const float sc = r.h < 30.f ? 0.78f : 1.0f;
        const bool muted = outGainDb <= -95.95f;
        c.setColor(ink);
        // Speaker cabinet + cone.
        c.rectangle(cx - 7.5f * sc, cy - 2.6f * sc, 3.8f * sc, 5.2f * sc);
        c.triangle(cx - 4.2f * sc, cy - 2.6f * sc, cx - 4.2f * sc, cy + 2.6f * sc, cx + 1.2f * sc,
                   cy - 5.6f * sc);
        c.triangle(cx - 4.2f * sc, cy + 2.6f * sc, cx + 1.2f * sc, cy - 5.6f * sc, cx + 1.2f * sc,
                   cy + 5.6f * sc);
        if (muted) {
            line(cx + 3.2f * sc, cy - 3.2f * sc, cx + 8.f * sc, cy + 3.2f * sc, red, 1.8f);
            line(cx + 8.f * sc, cy - 3.2f * sc, cx + 3.2f * sc, cy + 3.2f * sc, red, 1.8f);
        } else {
            const unsigned waveCol = (outGainDb > 0.05f && !popupOpen) ? 0xffffa62b : ink;
            line(cx + 3.8f * sc, cy - 2.8f * sc, cx + 5.2f * sc, cy, waveCol, 1.5f);
            line(cx + 5.2f * sc, cy, cx + 3.8f * sc, cy + 2.8f * sc, waveCol, 1.5f);
            line(cx + 6.4f * sc, cy - 4.8f * sc, cx + 8.2f * sc, cy, waveCol, 1.5f);
            line(cx + 8.2f * sc, cy, cx + 6.4f * sc, cy + 4.8f * sc, waveCol, 1.5f);
        }
    }
    void outputPopover(Rect anchor, float winW, float outGainDb, const string& gainText,
                       bool limiterEnabled, bool clipped, Rect& outPopupRect, Rect& outSliderRect) {
        constexpr float mw = 258.f, mh = 198.f;
        float mx = std::clamp(anchor.x + anchor.w * .5f - mw * .5f, 8.f, std::max(8.f, winW - mw - 8.f));
        float my = std::max(40.f, anchor.y - mh - 10.f);
        outPopupRect = {mx, my, mw, mh};
        shadow(outPopupRect);
        fill(outPopupRect, 0xff222427, 8.f);
        border(outPopupRect, 0xff54585f, 8.f);
        panel.add(outPopupRect, A::Surface);

        // Header + gain readout.
        label("OUTPUT VOLUME", {mx + 12.f, my + 8.f, 134.f, 20.f}, 11.5f, 0xff9fb6c8, true);
        unsigned readoutCol = outGainDb > 0.05f     ? 0xffffbf66
                              : outGainDb <= -95.9f ? 0xff708c9e
                                                    : 0xffcceaff;
        label(gainText, {mx + mw - 76.f, my + 8.f, 64.f, 20.f}, 13.f, readoutCol);

        // Volume slider with calibrated 0 dB unity tick.
        float sx = mx + 14.f;
        float sw = mw - 28.f;
        outSliderRect = {sx - 4.f, my + 30.f, sw + 8.f, 26.f};
        panel.add(outSliderRect, A::OutputVolume);

        float yMid = std::round(my + 43.f);
        float unityX = std::round(sx + kOutUnityPos * sw);
        fill({unityX, yMid - 9.f, 1.f, 4.f}, 0xff9ecce6);
        fill({unityX, yMid + 5.f, 1.f, 4.f}, 0xff56798f);
        fill({sx, yMid - 2.f, sw, 4.f}, 0xff0c0e11, 2.f);
        fill({sx, yMid + 2.f, sw, 1.f}, 0x26ffffff);

        float norm = outGainDbToNorm(outGainDb);
        float kx = sx + norm * sw;
        if (kx > sx + 1.f)
            fill({sx, yMid - 1.5f, kx - sx, 3.f}, outGainDb > 0.05f ? 0xffffb84d : 0xff49b8ff, 1.5f);

        fill({kx - 5.f, yMid - 8.f, 10.f, 16.f}, 0xff0b0c0e, 2.5f);
        gradient({kx - 4.f, yMid - 7.f, 8.f, 14.f}, 0xfff0f2f4, 0xff8a8f95, 2.f);
        fill({kx - .5f, yMid - 5.f, 1.f, 10.f}, 0xff1e2226);

        fill({mx + 12.f, my + 62.f, mw - 24.f, 1.f}, 0xff3e4248);

        float top = my + 68.f;
        auto entry = [&](A action, const string& text, unsigned dotColor = 0) {
            Rect row{mx + 6.f, top, mw - 12.f, 30.f};
            panel.add(row, action);
            if (hover(row))
                fill(row, 0xff3e4248, 4.f);
            if (dotColor) {
                c.setColor(dotColor);
                c.circle(row.x + 7.f, top + 11.5f, 7.f);
            }
            label(text, {row.x + 20.f, top, row.w - 26.f, 30.f}, 14.f, white, true);
            top += 30.f;
        };
        entry(A::ToggleLimiter, "Safety Limiter (−0.5 dBFS)", limiterEnabled ? 0xffffb84d : 0);
        entry(A::ResetOutputVolume, "Reset Volume (0.0 dB)");
        entry(A::ClearClip, "Clear Clip Indicator", clipped ? 0xffff453a : 0);
        fill({mx + 12.f, top + 3.f, mw - 24.f, 1.f}, 0xff3e4248);
        top += 7.f;
        entry(A::AudioSettings, "Audio Settings…");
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
    float full = std::min(1020.f, std::max(560.f, windowWidth - 36.f));
    return std::lerp(full, 486.f, transportView.amount);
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
string Shell::audioInfoLine() const {
    char rateBuf[24];
    if (audioSampleRate % 1000u == 0)
        std::snprintf(rateBuf, sizeof(rateBuf), "%u kHz", audioSampleRate / 1000u);
    else
        std::snprintf(rateBuf, sizeof(rateBuf), "%.1f kHz", double(audioSampleRate) / 1000.0);
    string line = rateBuf;
    if (!audioDriverName.empty())
        line += " · " + audioDriverName;
    if (!auditionLabel.empty())
        line += " · " + auditionLabel;
    return line;
}
void Shell::openOutputPopup() {
    outputPopupOpen = true;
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
    if (draggingOutput && outSliderRect.w > 8) {
        float trackX = outSliderRect.x + 4.f;
        float trackW = std::max(1.f, outSliderRect.w - 8.f);
        outGainDb = normToOutGainDb(clamp((x - trackX) / trackW));
    }
}
Hit Shell::click(Point pt) {
    Hit h = panel.held = panel.find(pt);
    if (h.action == A::Menu) {
        outputPopupOpen = false;
        menu = menu == h.index ? -1 : h.index;
        return h;
    }
    if (menu >= 0 && (h.action == A::None || pt.y < 34))
        h.action = A::Surface;
    menu = -1;
    if (h.action == A::OutputPopup) {
        outputPopupOpen = !outputPopupOpen;
        draggingOutput = false;
        return h;
    }
    if (outputPopupOpen) {
        const bool inPopup = outputPopupRect.contains(pt.x, pt.y);
        if (!inPopup) {
            outputPopupOpen = false;
            draggingOutput = false;
            h.action = A::Surface;
            return h;
        }
        if (h.action == A::OutputVolume) {
            draggingOutput = true;
            drag(pt.x);
            return h;
        }
        if (h.action == A::AudioSettings)
            outputPopupOpen = false;
        draggingOutput = false;
        return h;
    }
    draggingOutput = false;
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
    float inset = small ? 7.f : 9.f;
    float collapseW = small ? 24.f : 26.f;
    float openW = small ? 30.f : (width >= 760.f ? 78.f : 36.f);
    float volW = small ? 26.f : 36.f;
    float pitch = small ? 28.f : std::clamp(std::floor((width - 540.f) / 6.f), 29.f, 35.f);
    d.playback(session, x + inset, cy - (small ? 13 : 18), pitch, small ? 26.f : 36.f);
    float displayX = x + inset + pitch * 6 + (small ? 7.f : 9.f);
    Rect collapse{x + width - collapseW - (small ? 6.f : 8.f), cy - 13, collapseW, 26};
    Rect open{collapse.x - (small ? 4.f : 5.f) - openW, cy - (small ? 13 : 18), openW,
              small ? 26.f : 36.f};
    outButtonRect = {open.x - (small ? 5.f : 6.f) - volW, cy - (small ? 13 : 18), volW,
                     small ? 26.f : 36.f};
    float screen = std::max(small ? 196.f : 320.f, outButtonRect.x - (small ? 6.f : 8.f) - displayX);
    displayRect = {displayX, cy - (small ? 15 : 26), screen, small ? 30.f : 52.f};
    const string info = audioInfoLine();
    d.display(displayRect, session, nullptr, phase, limiterEnabled, isLimitingActive(), true,
              outPeakL, outPeakR, clipped, &info, &meterRect);
    d.speakerButton(outButtonRect, outputPopupOpen, outGainDb);
    panel.add(open, A::Tracks);
    auto ink = d.key(open, showTracks);
    float dy = cy + (showTracks ? 1 : -1);
    for (int i = 0; i < 3; ++i) {
        d.fill({open.x + (small ? 7.f : 10.f), dy - 6 + i * 5.f, 3, 3}, ink);
        d.fill({open.x + (small ? 11.f : 14.f), dy - 6 + i * 5.f, 11 - i * 2.f, 3}, ink);
    }
    if (openW > 50.f)
        d.label("Tracks", {open.x + 26, dy - 18, 49, 36}, 15, ink);
    panel.add(collapse, A::Collapse);
    if (d.hover(collapse))
        d.fill(collapse, d.t.hot, 4);
    float mid = collapse.x + collapse.w * .5f, dir = transportView.minimized ? -1.f : 1.f;
    d.line(mid - 5, cy - dir * 2, mid, cy + dir * 3, d.t.text, 2);
    d.line(mid, cy + dir * 3, mid + 5, cy - dir * 2, d.t.text, 2);

    if (outputPopupOpen) {
        d.outputPopover(outButtonRect, w, outGainDb, outputGainLabel(), limiterEnabled, clipped,
                        outputPopupRect, outSliderRect);
    } else {
        outputPopupRect = {};
        outSliderRect = {};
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
Tracks::Tracks(Shell& model, Paint& painter, SourceRegistry& reg)
    : shell(model), paint(painter), registry(reg) {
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
std::vector<size_t> Tracks::selectedTrackIndices() const {
    std::vector<size_t> out;
    const size_t n = shell.session.tracks.size();
    for (int idx : selectedTracks)
        if (idx >= 0 && size_t(idx) < n)
            out.push_back(size_t(idx));
    if (out.empty() && selected >= 0 && size_t(selected) < n)
        out.push_back(size_t(selected));
    return out;
}
std::vector<TrackId> Tracks::selectedTrackIds() const {
    std::vector<TrackId> ids;
    for (size_t idx : selectedTrackIndices())
        ids.push_back(shell.session.tracks[idx].id);
    return ids;
}
void Tracks::openSourcePropertiesForSelected(visage::Point pos) {
    sourceTargets = registry.sourcesForTracks(selectedTrackIds());
    if (sourceTargets.empty())
        return;
    sourceAnchor = pos;
    sourceOverlay = SourceOverlay::Properties;
    draggingSourceLevel = false;
    popup = {};
}
void Tracks::deleteSelectedTracks() {
    auto& s = shell.session;
    auto indices = selectedTrackIndices();
    if (indices.empty())
        return;
    std::sort(indices.begin(), indices.end(), std::greater<size_t>());
    for (size_t idx : indices)
        if (idx < s.tracks.size())
            s.tracks.erase(s.tracks.begin() + static_cast<std::ptrdiff_t>(idx));
    ++s.revision;
    selected = selectionAnchor = -1;
    selectedTracks.clear();
    selectedClipTrack = selectedClipIdx = -1;
    s.setLoop(s.loopIn, s.loopOut);
    s.cursor = std::min(s.cursor, s.duration());
    scale(1);
    shell.loadedAudioBytes = sessionAudioBytes(s);
    shell.notifySessionChanged();
    shell.notifyTransportChanged(true);
}
void Tracks::resetView() {
    editing = -1;
    scroll = heightScale = 0;
    offset = 0;
    zoom = 1;
    selected = selectionAnchor = -1;
    selectedTracks.clear();
    selectedClipTrack = selectedClipIdx = -1;
    reordering = false;
    reorderFrom = reorderInsert = -1;
    sourceOverlay = SourceOverlay::None;
    sourceTargets.clear();
    draggingSourceLevel = false;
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
int Tracks::laneAtY(float y) const {
    const float bottom = float(height()) - 30.f;
    if (y < lanes || y >= bottom || laneHeight <= 0.f)
        return -1;
    const int idx = int((y - lanes + scroll) / laneHeight);
    if (idx < 0 || idx >= int(shell.session.tracks.size()))
        return -1;
    return idx;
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
    d.button({90, 48, 78, 36}, A::TracksMenu, "Tracks", -1, popup.action == A::TracksMenu, true);
    float pitch = std::clamp(std::floor((w - 664) / 6), 28.f, 44.f);
    float displayWidth = std::min(w - 196 - 6 * pitch, 560.f);
    float displayX = w - displayWidth - 10;
    d.playback(s, displayX - 11 - 6 * pitch, 48, pitch);
    d.display({displayX, 40, displayWidth, 52}, s, &status, shell.phase, shell.limiterEnabled,
              shell.isLimitingActive());
    d.gradient({0, loopTop, w, lanes - loopTop}, t.face, t.shade);
    d.grain({0, loopTop, w, lanes - loopTop});
    d.fill({0, loopTop, w, 1}, t.line);
    d.button({8, loopTop + 12, 26, 27}, A::Zoom, "−", -1);
    d.button({36, loopTop + 12, 26, 27}, A::Zoom, "+", 1);
    d.button({66, loopTop + 12, 36, 27}, A::Fit, "Fit");
    d.button({108, loopTop + 12, 46, 27}, A::Snap, "Snap", -1, snap);
    d.button({158, loopTop + 12, 52, 27}, A::Follow, "Follow", -1, shell.follow);
    const auto selIndices = selectedTrackIndices();
    if (!selIndices.empty()) {
        string rmLabel =
            selIndices.size() > 1 ? ("Remove " + std::to_string(selIndices.size())) : "Remove";
        d.button({216, loopTop + 12, 80, 27}, A::Delete, rmLabel);
    }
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
    const int gridDivisions = s.bars && step == unit ? s.beats : 4;
    gridStep = std::max(0.01, step / double(gridDivisions));
    for (double at = std::floor(offset / step) * step; at < offset + span; at += step) {
        int divisions = gridDivisions;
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
    c.saveState();
    c.trimClampBounds(0, lanes, w - 12, viewHeight);
    size_t firstLaneHit = panel.zones.size();
    auto trackPeak = [&](const Track& tr, unsigned ch) {
        if (!s.playing || !tr.on)
            return 0.f;
        if (!s.demo) {
            if (auto it = shell.sourceLevels.find(SourceId{tr.id, ch}); it != shell.sourceLevels.end())
                return it->second;
        }
        return s.peak(tr, ch);
    };
    for (int i = first; i < count; ++i) {
        auto& tr = s.tracks[i];
        float y = lanes + laneHeight * i - scroll;
        if (y >= bottom)
            break;
        float row = y + laneHeight * .28f, level = y + laneHeight * .74f;
        unsigned col = tr.color;
        bool quiet = !tr.on;
        bool isSelected = selectedTracks.contains(i) || selected == i;
        d.plate({0, y, header, laneHeight});
        if (isSelected)
            d.fill({0, y, header, laneHeight}, shell.dark ? 0x2a6cb6ff : 0x222068c8);
        d.fill({0, y, w, 1}, shell.dark ? 0xff050505 : 0xff777777);
        d.fill({0, y + 1, 7, laneHeight - 2}, shell.dark ? light[col] : deep[col]);
        d.fill({7, y + 1, isSelected ? 2.f : 1.f, laneHeight - 2},
               isSelected ? 0xff76d8ff : 0x88ffffff);
        panel.add({0, y, header, laneHeight}, A::Surface, i);
        d.label(i < 9 ? "0" + std::to_string(i + 1) : std::to_string(i + 1), {10, row - 12, 20, 24},
                12.5f, t.soft);
        const auto srcIt = registry.sources.find(SourceId{tr.id, 0});
        if (srcIt != registry.sources.end()) {
            const Icon ic = srcIt->second.illustration();
            const char* asset = sourceIconAsset(ic);
            if (asset && *asset) {
                paint.sprite(c, asset, 42.f, row, 0.50f);
            } else {
                const auto conn = srcIt->second.properties.connector;
                const char* sock = conn == Connector::Xlr  ? "sourceXlr"
                                   : conn == Connector::Ts ? "sourceTS"
                                                           : "sourceTRS";
                paint.sprite(c, sock, 42.f, row, 0.48f);
            }
        }
        Rect nameBox{56, row - 12, 134, 24};
        panel.add(nameBox, A::Name, i);
        if (editing == i) {
            d.fill(nameBox, selectAll ? 0xff315f96 : t.track, 3);
            d.border(nameBox, t.text, 3);
            auto visible = draft;
            if (!selectAll)
                visible.insert(caret, 1, U'|');
            d.label(visage::String::convertToUtf8(visible), {59, row - 12, 128, 24}, 15.5f,
                    selectAll ? white : t.text, true);
        } else
            d.label(tr.name, {58, row - 12, 130, 24}, 15.5f, quiet ? t.soft : t.text, true);
        // Connector + +48V badge pill (clickable shortcut to Source properties).
        Rect badge{193, row - 10, 55, 20};
        panel.add(badge, A::SourceBadge, i);
        if (srcIt != registry.sources.end()) {
            const auto& p = srcIt->second.properties;
            const bool ph = p.requiresPhantom;
            string pill = p.connector == Connector::Xlr  ? (ph ? "XLR 48" : "XLR")
                          : p.connector == Connector::Ts ? "TS"
                                                         : "TRS";
            if (!ph && tr.channels == 2)
                pill += " ST";
            d.fill(badge, ph ? 0xff3a2a14 : (d.hover(badge) ? 0xff363b42 : 0xff1d2024), 4);
            d.border(badge, ph ? 0xffe6a94e : (d.hover(badge) ? 0xff76d8ff : 0xff464c54), 4);
            d.label(pill, badge, 10.5f, ph ? 0xffffcb74 : 0xffd6dce2);
        }
        d.button({252, row - 12, 44, 24}, A::TrackOn, "ON", i, tr.on);
        Rect gain{18, level - 11, 138, 22};
        d.range(gain, (tr.gain + 36) / 48);
        panel.add({gain.x - 7, level - 13, gain.w + 14, 26}, A::Gain, i);
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%+.1f dB", double(tr.gain));
        d.label(buf, {162, level - 12, 56, 24}, 13, t.soft);
        // Live compact track activity meter bar.
        Rect meterBox{222, level - 6, 74, 12};
        d.fill(meterBox, 0xff0c0e10, 3);
        d.border(meterBox, 0xff3a3e44, 3);
        const unsigned chBars = std::min(tr.channels, 2u);
        for (unsigned ch = 0; ch < chBars; ++ch) {
            const float pk = trackPeak(tr, ch);
            const float dbv = pk > 1e-5f ? std::clamp(20.f * std::log10(pk), -48.f, 0.f) : -48.f;
            const float frac = std::clamp((dbv + 48.f) / 48.f, 0.f, 1.f);
            const float barH = chBars == 2 ? 3.5f : 7.f;
            const float barY = chBars == 2 ? (meterBox.y + 2.f + float(ch) * 4.5f) : (meterBox.y + 2.5f);
            const float fillW = (meterBox.w - 4.f) * frac;
            if (fillW > 0.5f) {
                const float gEnd = (meterBox.w - 4.f) * (36.f / 48.f); // -12 dB
                const float aEnd = (meterBox.w - 4.f) * (44.f / 48.f); // -4 dB
                const float gw = std::min(fillW, gEnd);
                if (gw > 0.f)
                    d.fill({meterBox.x + 2.f, barY, gw, barH}, 0xff4ce07a, 1);
                if (fillW > gEnd) {
                    const float aw = std::min(fillW, aEnd) - gEnd;
                    if (aw > 0.f)
                        d.fill({meterBox.x + 2.f + gEnd, barY, aw, barH}, 0xffffbe3b, 1);
                }
                if (fillW > aEnd) {
                    d.fill({meterBox.x + 2.f + aEnd, barY, fillW - aEnd, barH}, 0xffff4d40, 1);
                }
            }
        }
        for (int j = 0; j < int(tr.clips.size()); ++j) {
            auto& clip = tr.clips[j];
            float a = bound(clip.start), b = bound(clip.start + clip.length);
            if (b <= a)
                continue;
            Rect area{a, y + 4, b - a, laneHeight - 8};
            panel.add(area, A::Move, i, j);
            Rect leftHandle{a, area.y, 7.f, area.h};
            Rect rightHandle{b - 7.f, area.y, 7.f, area.h};
            if (b - a >= 18.f) {
                panel.add(leftHandle, A::TrimLeft, i, j);
                panel.add(rightHandle, A::TrimRight, i, j);
            }
            unsigned edge = quiet ? t.soft : shell.dark ? light[col] : deep[col];
            unsigned ink = quiet ? t.soft : shell.dark ? 0xfff2f5fa : darkInk[col];
            d.fill(area, quiet ? t.face : shell.dark ? deep[col] : light[col], 3);
            if (b - a < 3)
                continue;
            d.gradient(area, 0x1cffffff, 0x12000000, 3);
            d.fill({a + 1, area.y + 1, b - a - 2, 3}, edge, 1);
            int n = int(clip.traces.size());
            const double srcDur = clip.sourceDuration > 0.0 ? clip.sourceDuration : clip.length;
            for (int k = 0; k < n; ++k) {
                float traceHeight = (area.h - 6) / n;
                float mid = area.y + 4 + (k + .5f) * traceHeight;
                d.fill({a + 1, mid, b - a - 2, 1}, shell.dark ? 0x38ffffff : 0x38000000);
                if (srcDur <= 0.0)
                    continue;
                c.setColor(ink);
                double perPixel = span / (laneWidth * srcDur);
                double start = (offset - clip.start + clip.sourceOffset) / srcDur;
                for (float x = std::floor(a); x < b; x += 1) {
                    double from = start + (x - header) * perPixel;
                    Peak peak = clip.traces[k].range(from, from + perPixel);
                    float top = mid - peak.high * traceHeight * .49f;
                    float height = (peak.high - peak.low) * traceHeight * .49f;
                    c.rectangle(x, top, 1, std::max(1.f, height));
                }
            }
            if (b - a >= 18.f) {
                if (d.hover(leftHandle) ||
                    (active.action == A::TrimLeft && active.index == i && active.clip == j))
                    d.fill({a + 1, area.y + 2, 4.f, area.h - 4}, 0xb076d8ff, 1);
                if (d.hover(rightHandle) ||
                    (active.action == A::TrimRight && active.index == i && active.clip == j))
                    d.fill({b - 5, area.y + 2, 4.f, area.h - 4}, 0xb076d8ff, 1);
            }
            const bool clipSel = (selectedClipTrack == i && selectedClipIdx == j);
            d.border(area, clipSel ? 0xff76d8ff : (isSelected ? t.text : edge), 3);
        }
    }
    if (reordering && reorderInsert >= 0) {
        const float iy = std::clamp(lanes + float(reorderInsert) * laneHeight - scroll, lanes, bottom);
        d.fill({0, iy - 1.5f, w - 12, 3.f}, 0xff54d6ff);
        c.setColor(0xff54d6ff);
        c.circle(4.f, iy - 4.f, 8.f);
        c.circle(header - 6.f, iy - 4.f, 8.f);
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
    if (fileDragActive) {
        const double dropSec = fileDragX >= header ? std::max(0.0, seconds(fileDragX)) : 0.0;
        const float dropPx = std::clamp(pixel(dropSec), header, header + laneWidth);
        const int targetLane = laneAtY(fileDragY);
        c.saveState();
        c.trimClampBounds(header, lanes, laneWidth, viewHeight);
        if (targetLane >= 0) {
            const float ly = lanes + float(targetLane) * laneHeight - scroll;
            d.fill({header, ly, laneWidth, laneHeight}, 0x223cbfff);
            const float ghostW = std::clamp(laneWidth * 0.16f, 76.f, 180.f);
            Rect ghost{dropPx, ly + 4.f, std::min(ghostW, header + laneWidth - dropPx),
                       laneHeight - 8.f};
            if (ghost.w > 4.f) {
                d.fill(ghost, 0x4233baff, 3.f);
                d.border(ghost, 0xff62dcff, 3.f);
            }
        } else {
            const float ghostH = std::clamp(laneHeight - 8.f, 34.f, 64.f);
            const float rawY = lanes + float(count) * laneHeight - scroll + 4.f;
            const float ghostY = std::clamp(rawY, lanes + 4.f, std::max(lanes + 4.f, bottom - ghostH - 4.f));
            const float ghostW = std::clamp(laneWidth * 0.16f, 76.f, 180.f);
            Rect ghost{dropPx, ghostY, std::min(ghostW, header + laneWidth - dropPx), ghostH};
            if (ghost.w > 4.f) {
                d.fill(ghost, 0x3833baff, 3.f);
                d.border(ghost, 0xff62dcff, 3.f);
            }
        }
        c.restoreState();
        d.fill({dropPx - 1.f, rulerY, 2.f, bottom - rulerY}, 0xff54d6ff);
        c.setColor(0xff54d6ff);
        c.triangle(dropPx - 5.f, rulerY, dropPx + 5.f, rulerY, dropPx, rulerY + 8.f);
        char tsBuf[48];
        const auto ms = milliseconds(dropSec);
        const int sec = int(ms / 1000);
        std::snprintf(tsBuf, sizeof(tsBuf), "%02d:%02d.%03d · Drop %d %s", sec / 60, sec % 60,
                      int(ms % 1000), std::max(1, fileDragCount),
                      fileDragCount == 1 ? "file" : "files");
        const float badgeW = 166.f;
        const float bx = std::clamp(dropPx + 8.f, header + 6.f, std::max(header + 6.f, w - badgeW - 14.f));
        const float by = lanes + 8.f;
        d.fill({bx, by, badgeW, 24.f}, 0xe614212e, 4.f);
        d.border({bx, by, badgeW, 24.f}, 0xff54d6ff, 4.f);
        d.label(tsBuf, {bx + 4.f, by, badgeW - 8.f, 24.f}, 12.f, 0xffe6f7ff);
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
    if (sourceOverlay != SourceOverlay::None) {
        panel.zones.clear();
        drawSourcePropertiesPopup(c, paint, registry, sourceTargets,
                                  sourceOverlay == SourceOverlay::Icons, sourceAnchor, panel.mouse,
                                  w, h, sourceMenuRect, sourceLevelRect, sourceControls);
    } else if (popup.action == A::TracksMenu) {
        panel.zones.clear();
        Rect pop{std::min(popup.box.x, w - 238), popup.box.y + popup.box.h + 4, 230, 166};
        d.shadow(pop);
        d.fill(pop, graphite, 7);
        d.border(pop, 0xff57585a, 7);
        auto entry = [&](float top, A a, string title, string hint = "") {
            Rect row{pop.x + 5, pop.y + top, pop.w - 10, 30};
            if (d.hover(row))
                d.fill(row, 0xff444648, 4);
            d.label(title, {row.x + 9, row.y, hint.empty() ? row.w - 18 : row.w - 64, 30}, 14.5f,
                    white, true);
            if (!hint.empty())
                d.label(hint, {row.x + row.w - 58, row.y, 52, 30}, 12.5f, 0xffb8bcc2);
            panel.add(row, a);
        };
        entry(6, A::MacroAllOn, "All Tracks On");
        entry(37, A::MacroAllOff, "All Tracks Off");
        entry(68, A::MacroSelectedOn, "Selected On (Others Off)");
        entry(99, A::MacroSoloOn, "Solo On Primary", "Alt+ON");
        d.fill({pop.x + 9, pop.y + 131, pop.w - 18, 1}, 0xff515153);
        entry(133, A::MacroSelectAll, "Select All Tracks", "Ctrl+A");
    } else if (popup.action == A::ClipMenu && size_t(popup.index) < s.tracks.size() &&
               size_t(popup.clip) < s.tracks[popup.index].clips.size()) {
        panel.zones.clear();
        Rect pop{std::min(popup.box.x, w - 186), std::min(popup.box.y, h - 82), 178, 72};
        d.shadow(pop);
        d.fill(pop, graphite, 7);
        d.border(pop, 0xff57585a, 7);
        auto entry = [&](float top, A a, string title, unsigned col = white) {
            Rect row{pop.x + 5, pop.y + top, pop.w - 10, 30};
            if (d.hover(row))
                d.fill(row, 0xff444648, 4);
            d.label(title, {row.x + 9, row.y, row.w - 18, 30}, 14.5f, col, true);
            panel.add(row, a, popup.index, popup.clip);
        };
        entry(5, A::DuplicateClip, "Duplicate clip");
        entry(37, A::DeleteClip, "Delete clip", 0xffffb075);
    } else if (popup.action == A::TrackMenu && !selIndices.empty()) {
        panel.zones.clear();
        const bool multi = selIndices.size() > 1;
        const float popH = multi ? 222.f : 254.f;
        Rect pop{std::min(popup.box.x, w - 236), std::min(popup.box.y, h - popH - 8), 228, popH};
        d.shadow(pop);
        d.fill(pop, graphite, 7);
        d.border(pop, 0xff57585a, 7);
        auto entry = [&](float top, A a, string title, unsigned col = white) {
            Rect row{pop.x + 5, pop.y + top, pop.w - 10, 30};
            if (d.hover(row))
                d.fill(row, 0xff444648, 4);
            d.label(title, {row.x + 9, row.y, row.w - 18, 30}, 14.5f, col, true);
            panel.add(row, a);
        };
        float py = 5.f;
        entry(py, A::SourceProps,
              multi ? ("Source properties (" + std::to_string(selIndices.size()) + ")…")
                    : "Source properties…",
              0xff9ad8ff);
        py += 31.f;
        entry(py, A::MacroSelectedOn, multi ? "Solo On selected" : "Solo On");
        py += 31.f;
        if (!multi) {
            entry(py, A::Rename, "Rename");
            py += 31.f;
        }
        d.fill({pop.x + 9, pop.y + py + 2, pop.w - 18, 1}, 0xff515153);
        py += 6.f;
        d.label("Track color", {pop.x + 14, pop.y + py, 165, 22}, 13, 0xffcccccc, true);
        py += 25.f;
        const unsigned curColor = s.tracks[selIndices.front()].color;
        const bool allSameColor = std::all_of(selIndices.begin(), selIndices.end(), [&](size_t idx) {
            return s.tracks[idx].color == curColor;
        });
        for (int j = 0; j < int(trackColors); ++j) {
            Rect sw{pop.x + 14 + (j % 8) * 25.f, pop.y + py + (j / 8) * 33.f, 21, 29};
            d.gradient(sw, light[j], deep[j], 3);
            if (d.hover(sw) || (allSameColor && int(curColor) == j))
                d.border(sw, white, 3);
            if (allSameColor && int(curColor) == j) {
                d.line(sw.x + 5, sw.y + 15, sw.x + 9, sw.y + 19, white, 2);
                d.line(sw.x + 9, sw.y + 19, sw.x + 16, sw.y + 10, white, 2);
            }
            panel.add(sw, A::Color, j);
        }
        py += 74.f;
        d.fill({pop.x + 9, pop.y + py, pop.w - 18, 1}, 0xff515153);
        entry(py + 6.f, A::Delete,
              multi ? ("Remove " + std::to_string(selIndices.size()) + " tracks") : "Remove track",
              0xffffb075);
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
    c.batchInDrawOrder(false);
}
void Tracks::rename(int i) {
    if (size_t(i) >= shell.session.tracks.size())
        return;
    selected = selectionAnchor = editing = i;
    selectedTracks = {i};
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
        shell.notifySessionChanged();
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
    panel.mouse = e.position;
    auto hit = panel.find(e.position);
    auto& s = shell.session;
    int i = hit.index;
    if (editing >= 0)
        finishRename(true);
    if (sourceOverlay != SourceOverlay::None) {
        if (!e.isLeftButton() || !sourceMenuRect.contains(e.position.x, e.position.y)) {
            sourceOverlay = SourceOverlay::None;
            draggingSourceLevel = false;
            redraw();
            return;
        }
        for (const auto& ctrl : sourceControls) {
            if (!ctrl.box.contains(e.position.x, e.position.y))
                continue;
            if (ctrl.field == Stage::Field::Close) {
                sourceOverlay = SourceOverlay::None;
                draggingSourceLevel = false;
            } else if (ctrl.field == Stage::Field::Pick) {
                sourceOverlay = SourceOverlay::Icons;
            } else if (ctrl.field == Stage::Field::IconChoice) {
                applySourceProperty(registry, sourceTargets, ctrl.field, ctrl.value);
                sourceOverlay = SourceOverlay::Properties;
                shell.notifySessionChanged();
            } else if (ctrl.field == Stage::Field::Level) {
                draggingSourceLevel = true;
                const float dbu = -80.f + 104.f * clamp((e.position.x - sourceLevelRect.x) /
                                                        std::max(1.f, sourceLevelRect.w));
                applySourceLevel(registry, sourceTargets, dbu);
                shell.notifySessionChanged();
            } else {
                applySourceProperty(registry, sourceTargets, ctrl.field, ctrl.value);
                shell.notifySessionChanged();
            }
            redraw();
            return;
        }
        redraw();
        return;
    }
    if (e.shouldTriggerPopup()) {
        if (popup.action == A::None && e.position.x < header && e.position.y >= lanes &&
            e.position.y < height() - 30) {
            int index = int((e.position.y - lanes + scroll) / laneHeight);
            if (size_t(index) < s.tracks.size()) {
                if (!selectedTracks.contains(index)) {
                    selectedTracks = {index};
                    selectionAnchor = index;
                }
                selected = index;
                popup = {{e.position.x, e.position.y, 0, 0}, A::TrackMenu};
            }
        } else if (popup.action == A::None &&
                   (hit.action == A::Move || hit.action == A::TrimLeft || hit.action == A::TrimRight) &&
                   size_t(hit.index) < s.tracks.size() &&
                   size_t(hit.clip) < s.tracks[hit.index].clips.size()) {
            selected = selectionAnchor = hit.index;
            selectedTracks = {hit.index};
            selectedClipTrack = hit.index;
            selectedClipIdx = hit.clip;
            popup = {{e.position.x, e.position.y, 0, 0}, A::ClipMenu, hit.index, hit.clip};
        } else
            popup = {};
        redraw();
        return;
    }
    if (!e.isLeftButton())
        return;
    if (popup.action == A::TracksMenu) {
        popup = {};
        switch (hit.action) {
        case A::MacroAllOn:
            s.setAllOn(true);
            shell.notifySessionChanged();
            break;
        case A::MacroAllOff:
            s.setAllOn(false);
            shell.notifySessionChanged();
            break;
        case A::MacroSelectedOn: {
            auto sel = selectedTrackIndices();
            if (!sel.empty()) {
                s.soloOn(sel);
                shell.notifySessionChanged();
            }
            break;
        }
        case A::MacroSoloOn:
            if (size_t(selected) < s.tracks.size()) {
                s.soloOn({size_t(selected)});
                shell.notifySessionChanged();
            } else if (!s.tracks.empty()) {
                s.soloOn({0});
                shell.notifySessionChanged();
            }
            break;
        case A::MacroSelectAll:
            selectedTracks.clear();
            for (int k = 0; k < int(s.tracks.size()); ++k)
                selectedTracks.insert(k);
            if (!s.tracks.empty())
                selected = selectionAnchor = 0;
            break;
        default:
            break;
        }
        redraw();
        return;
    }
    if (popup.action == A::ClipMenu) {
        const int cTrack = hit.index;
        const int cIdx = hit.clip;
        popup = {};
        if (hit.action == A::DuplicateClip && size_t(cTrack) < s.tracks.size() &&
            s.duplicateClip(size_t(cTrack), size_t(cIdx))) {
            shell.notifySessionChanged();
        } else if (hit.action == A::DeleteClip && size_t(cTrack) < s.tracks.size() &&
                   s.deleteClip(size_t(cTrack), size_t(cIdx))) {
            selectedClipTrack = selectedClipIdx = -1;
            shell.notifySessionChanged();
            shell.notifyTransportChanged(false);
        }
        redraw();
        return;
    }
    if (popup.action == A::TrackMenu) {
        const Point menuPos = e.position;
        popup = {};
        if (hit.action == A::SourceProps) {
            openSourcePropertiesForSelected(menuPos);
        } else if (hit.action == A::MacroSelectedOn) {
            auto sel = selectedTrackIndices();
            if (!sel.empty()) {
                s.soloOn(sel);
                shell.notifySessionChanged();
            }
        } else if (hit.action == A::Rename) {
            rename(selected);
        } else if (hit.action == A::Color) {
            const auto sel = selectedTrackIndices();
            if (!sel.empty()) {
                for (size_t idx : sel)
                    s.tracks[idx].color = unsigned(i);
                ++s.revision;
                shell.notifySessionChanged();
            }
        } else if (hit.action == A::Delete) {
            deleteSelectedTracks();
        }
        redraw();
        return;
    }
    // A full-length loop has no travel. Drag inside it to make the first selection.
    if (hit.action == A::Brace && e.repeatClickCount() != 2 &&
        (e.isShiftDown() || (s.loopIn == 0 && s.loopOut >= s.duration())))
        hit.action = A::Range;
    active = panel.held = hit;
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
        redraw();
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
        case A::TrackOn:
            if (e.isAltDown())
                s.soloOn({size_t(i)});
            else
                tr.on = !tr.on;
            shell.notifySessionChanged();
            break;
        case A::SourceBadge:
            if (!selectedTracks.contains(i)) {
                selectedTracks = {i};
                selectionAnchor = i;
            }
            selected = i;
            openSourcePropertiesForSelected(e.position);
            active = {};
            break;
        case A::Gain:
            if (e.repeatClickCount() == 2) {
                tr.gain = 0;
                active = {};
                shell.notifySessionChanged();
            } else
                mouseDrag(e);
            break;
        case A::TrimLeft:
        case A::TrimRight:
            if (size_t(hit.clip) >= tr.clips.size())
                return;
            selected = selectionAnchor = i;
            selectedTracks = {i};
            selectedClipTrack = i;
            selectedClipIdx = hit.clip;
            anchor = e.position.x;
            break;
        case A::Move:
            if (size_t(hit.clip) >= tr.clips.size())
                return;
            selected = selectionAnchor = i;
            selectedTracks = {i};
            selectedClipTrack = i;
            selectedClipIdx = hit.clip;
            anchor = e.position.x;
            clipStart = tr.clips[hit.clip].start;
            if (e.repeatClickCount() == 2) {
                s.cursor = seconds(float(anchor));
                shell.notifyTransportChanged(true);
            }
            break;
        case A::Name:
        case A::Surface:
            selectedClipTrack = selectedClipIdx = -1;
            if (hit.action == A::Name && e.repeatClickCount() == 2 && !e.isMainModifier() &&
                !e.isShiftDown()) {
                rename(i);
                return;
            }
            if (e.isMainModifier()) {
                if (selectedTracks.contains(i)) {
                    selectedTracks.erase(i);
                    selected = selectedTracks.empty() ? -1 : *selectedTracks.begin();
                } else {
                    selectedTracks.insert(i);
                    selected = selectionAnchor = i;
                }
            } else if (e.isShiftDown() && selectionAnchor >= 0) {
                selectedTracks.clear();
                const int lo = std::min(selectionAnchor, i);
                const int hi = std::max(selectionAnchor, i);
                for (int k = lo; k <= hi; ++k)
                    selectedTracks.insert(k);
                selected = i;
            } else {
                selectedTracks = {i};
                selected = selectionAnchor = i;
                reorderFrom = i;
                reorderStartY = e.position.y;
                reordering = false;
                reorderInsert = -1;
            }
            break;
        default:
            break;
        }
    }
    switch (hit.action) {
    case A::TracksMenu:
    case A::Ruler:
    case A::Meter:
    case A::Tempo:
        popup = hit;
        break;
    case A::Snap:
        snap = !snap;
        break;
    case A::Follow:
        shell.follow = !shell.follow;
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
        importFromDialog();
        break;
    case A::Delete:
        deleteSelectedTracks();
        break;
    default:
        break;
    }
    redraw();
}
void Tracks::mouseDrag(const Mouse& e) {
    panel.mouse = e.position;
    if (draggingSourceLevel && sourceOverlay != SourceOverlay::None) {
        const float dbu = -80.f + 104.f * clamp((e.position.x - sourceLevelRect.x) /
                                                std::max(1.f, sourceLevelRect.w));
        applySourceLevel(registry, sourceTargets, dbu);
        shell.notifySessionChanged();
        redraw();
        return;
    }
    auto& s = shell.session;
    float x = e.position.x;
    double at = seconds(x);
    if ((active.action == A::Surface || active.action == A::Name) && reorderFrom >= 0 &&
        size_t(reorderFrom) < s.tracks.size()) {
        if (!reordering && std::abs(e.position.y - reorderStartY) >= 8.f)
            reordering = true;
        if (reordering) {
            reorderInsert = std::clamp(int(std::round((e.position.y - lanes + scroll) / laneHeight)), 0,
                                       int(s.tracks.size()));
            redraw();
            return;
        }
    }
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
    if (active.action == A::TrimLeft && size_t(active.clip) < tr.clips.size()) {
        double targetSec = at;
        if (snap && !e.isAltDown() && gridStep > 0.0)
            targetSec = std::round(targetSec / gridStep) * gridStep;
        if (s.trimClipLeft(size_t(active.index), size_t(active.clip), targetSec))
            shell.notifySessionChanged();
    }
    if (active.action == A::TrimRight && size_t(active.clip) < tr.clips.size()) {
        double targetSec = at;
        if (snap && !e.isAltDown() && gridStep > 0.0)
            targetSec = std::round(targetSec / gridStep) * gridStep;
        if (s.trimClipRight(size_t(active.index), size_t(active.clip), targetSec))
            shell.notifySessionChanged();
    }
    if (active.action == A::Move && size_t(active.clip) < tr.clips.size()) {
        auto& clip = tr.clips[active.clip];
        double prevStart = clip.start;
        double left =
            active.clip ? tr.clips[active.clip - 1].start + tr.clips[active.clip - 1].length : 0.;
        double right = size_t(active.clip + 1) < tr.clips.size()
                           ? tr.clips[active.clip + 1].start - clip.length
                           : std::max(s.duration(), clip.start + clip.length) - clip.length;
        double candidate = clipStart + (x - anchor) * s.duration() / zoom / laneWidth;
        if (snap && !e.isAltDown() && gridStep > 0.0)
            candidate = std::round(candidate / gridStep) * gridStep;
        clip.start = std::clamp(candidate, left, std::max(left, right));
        if (clip.start != prevStart)
            shell.notifySessionChanged();
    }
    redraw();
}
void Tracks::mouseUp(const Mouse& /*e*/) {
    draggingSourceLevel = false;
    if (reordering && reorderFrom >= 0 && reorderInsert >= 0) {
        int to = reorderInsert > reorderFrom ? reorderInsert - 1 : reorderInsert;
        if (shell.session.moveTrack(size_t(reorderFrom), size_t(to))) {
            selected = selectionAnchor = to;
            selectedTracks = {to};
            shell.notifySessionChanged();
        }
    }
    reordering = false;
    reorderFrom = reorderInsert = -1;
    if (active.action == Action::Timeline && !zoomDrag) {
        shell.session.cursor = seconds(float(anchor));
        shell.notifyTransportChanged(true);
    }
    active = panel.held = {};
    redraw();
}
bool Tracks::mouseWheel(const Mouse& e) {
    if (editing >= 0)
        finishRename(true);
    if (sourceOverlay != SourceOverlay::None)
        return true;
    float ticks = std::clamp(e.wheel_delta_y, -6.f, 6.f);
    bool ruler = e.position.x >= header && e.position.y >= loopTop && e.position.y < lanes;
    if (popup.action != A::None || active.action != A::None)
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
        if (sourceOverlay == SourceOverlay::Icons)
            sourceOverlay = SourceOverlay::Properties;
        else if (sourceOverlay != SourceOverlay::None)
            sourceOverlay = SourceOverlay::None;
        else if (popup.action != A::None)
            popup = {};
        else
            hide();
        redraw();
        return true;
    }
    if (sourceOverlay != SourceOverlay::None)
        return true;
    if (k == Key::A && e.isMainModifier()) {
        selectedTracks.clear();
        for (int idx = 0; idx < int(shell.session.tracks.size()); ++idx)
            selectedTracks.insert(idx);
        if (!shell.session.tracks.empty())
            selected = selectionAnchor = 0;
    } else if (k == Key::D && e.isMainModifier() && selectedClipTrack >= 0 && selectedClipIdx >= 0) {
        if (shell.session.duplicateClip(size_t(selectedClipTrack), size_t(selectedClipIdx)))
            shell.notifySessionChanged();
    } else if (k == Key::Delete || k == Key::Backspace) {
        if (selectedClipTrack >= 0 && selectedClipIdx >= 0 &&
            shell.session.deleteClip(size_t(selectedClipTrack), size_t(selectedClipIdx))) {
            selectedClipTrack = selectedClipIdx = -1;
            shell.notifySessionChanged();
            shell.notifyTransportChanged(false);
        } else if (!selectedTrackIndices().empty()) {
            deleteSelectedTracks();
        }
    } else if (k == Key::E || k == Key::W) {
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
        importFromDialog();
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
void Tracks::importFromDialog(void* ownerWindow) {
    if (job.valid())
        return;
    void* owner = ownerWindow ? ownerWindow : (window() ? window()->nativeHandle() : nullptr);
    auto picked = fileDialogFn ? fileDialogFn(owner) : platform::openAudioFilesDialog(owner);
    if (!picked.empty()) {
        loadWaves(std::move(picked), 0.0, -1);
    }
}
void Tracks::dragFilesEnter(const std::vector<string>& paths) {
    fileDragActive = !paths.empty();
    fileDragCount = int(paths.size());
    redraw();
}
void Tracks::dragFilesMove(float x, float y, const std::vector<string>& paths) {
    fileDragActive = !paths.empty();
    fileDragX = x;
    fileDragY = y;
    fileDragCount = int(paths.size());
    redraw();
}
void Tracks::dragFilesExit() {
    fileDragActive = false;
    fileDragCount = 0;
    redraw();
}
void Tracks::dropFiles(const std::vector<string>& paths) {
    dropFilesAt(header, float(height()), paths);
}
void Tracks::dropFilesAt(float x, float y, const std::vector<string>& paths) {
    fileDragActive = false;
    fileDragCount = 0;
    std::vector<fs::path> result;
    result.reserve(paths.size());
    for (const auto& path : paths)
        result.push_back(fs::path(std::u8string(path.begin(), path.end())));
    const double dropSec = x >= header ? std::max(0.0, seconds(x)) : 0.0;
    const int targetLane = laneAtY(y);
    loadWaves(std::move(result), dropSec, targetLane);
    redraw();
}
void Tracks::loadWaves(std::vector<fs::path> paths, double dropSeconds, int targetTrack) {
    if (editing >= 0)
        finishRename(true);
    if (job.valid() || paths.empty())
        return;
    status = "Decoding audio…";
    const unsigned targetRate = shell.audioSampleRate > 0 ? shell.audioSampleRate : 48000u;
    const size_t usedBytes = sessionAudioBytes(shell.session);
    shell.loadedAudioBytes = usedBytes;
    const double clampedDrop = std::max(0.0, dropSeconds);
    job = std::async(
        std::launch::async, [paths = std::move(paths), targetRate, usedBytes, clampedDrop, targetTrack] {
            ImportResult result;
            result.dropSeconds = clampedDrop;
            result.targetTrack = targetTrack;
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
        const bool wasDemo = shell.session.demo;
        shell.session.appendAt(std::move(result.tracks), result.dropSeconds, result.targetTrack);
        if (wasDemo)
            resetView();
        else
            scale(1);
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
