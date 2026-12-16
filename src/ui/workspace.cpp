// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include <cstdlib>
#include <cstdio>
#include <limits>

namespace lab::ui {
using A = Action;
using Point = visage::Point;
using Mouse = visage::MouseEvent;
using Key = visage::KeyCode;
namespace {
constexpr unsigned white = 0xffffffff, graphite = 0xff242424;
constexpr float header = 262, rulerY = 92, lanes = 130;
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
    unsigned base, face, key, line, text, soft, hot, track;
};
Theme chromeColors(bool dark) {
    if (dark)
        return {0xff1e1e1e, 0xff292929, 0xff353535, 0xff4d4d4d,
                0xfff4f4f4, 0xffbdbdbd, 0xff494949, 0xff151515};
    return {0xffeeeeee, 0xffe6e6e6, 0xfff8f8f8, 0xffbcbcbc,
            0xff181818, 0xff525252, 0xffd4d4d4, 0xffdedede};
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
        fill({0, 0, w, 34}, graphite);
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
    void button(Rect r, A a, string s, int i = -1, bool on = false, bool arrow = false) {
        panel.add(r, a, i);
        fill(r, on ? t.text : hover(r) ? t.hot : t.key, 5);
        if (!on)
            border(r, t.line, 5);
        unsigned ink = on ? t.base : t.text;
        label(s, {r.x, r.y, r.w - (arrow ? 14 : 0), r.h}, r.h < 26 ? 13.f : 15.f, ink);
        if (arrow) {
            float x = r.x + r.w - 13, y = r.y + r.h / 2;
            line(x - 3, y - 1, x, y + 2, ink, 1.4f);
            line(x, y + 2, x + 3, y - 1, ink, 1.4f);
        }
    }
    void range(Rect r, double value) {
        float x = r.x + float(value) * r.w, y = r.y + r.h / 2;
        fill({r.x, y - 2, r.w, 4}, t.line, 2);
        fill({r.x, y - 2, x - r.x, 4}, t.text, 2);
        c.setColor(t.text);
        c.circle(x - 6, y - 6, 12);
        c.setColor(t.key);
        c.circle(x - 4.5f, y - 4.5f, 9);
    }
    void shadow(Rect r) {
        for (int i = 10; i >= 1; --i) {
            float d = float(i);
            fill({r.x - d, r.y - d + 3, r.w + 2 * d, r.h + 2 * d}, 0x0b000000, 8 + d);
        }
    }
    void playback(Session& s, float x, float y, float step) {
        int n = 0;
        for (auto a : {A::Home, A::Stop, A::Play, A::Loop}) {
            Rect r{x + step * n++, y, step - 4, 32};
            panel.add(r, a);
            unsigned on = (a == A::Play && s.playing)    ? 0xff118343
                          : (a == A::Stop && !s.playing) ? 0xffcf302b
                          : (a == A::Loop && s.cycling)  ? t.text
                                                         : 0u;
            if (on || hover(r))
                fill(r, on ? on : t.hot, 5);
            unsigned ink = on ? (a == A::Loop ? t.base : white) : t.text;
            float cx = r.x + r.w / 2, cy = y + 16;
            c.setColor(ink);
            if (a == A::Play)
                c.triangle(cx - 5, cy - 8, cx - 5, cy + 8, cx + 8, cy);
            if (a == A::Stop)
                c.roundedRectangle(cx - 6, cy - 6, 12, 12, 1);
            if (a == A::Home) {
                c.triangle(cx + 6, cy - 7, cx + 6, cy + 7, cx - 5, cy);
                c.rectangle(cx - 7, cy - 7, 2, 14);
            }
            if (a == A::Loop) {
                c.roundedRectangleBorder(cx - 9, cy - 5, 18, 10, 4, 1.6f);
                c.triangle(cx + 1, cy - 9, cx + 1, cy - 1, cx + 6, cy - 5);
                c.triangle(cx - 1, cy + 9, cx - 1, cy + 1, cx - 6, cy + 5);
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
    {{{"Import WAV files…", "Ctrl+I", A::Import}, {"Load example", "", A::Demo}, {"Exit", "", A::Exit}},
     {{"Console setup", "F2", A::Setup}, {"Zero board…", "R", A::Reset}},
     {{"Full console", "1", A::Camera, 1},
      {"Four strips", "2", A::Camera, 2},
      {"Faders", "3", A::Camera, 3},
      {"Masters", "4", A::Camera, 4},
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
    case A::Play:
        if (session.playing)
            session.playing = false;
        else
            session.play();
        break;
    case A::Stop:
        session.playing = false;
        break;
    case A::Loop:
        session.cycling = !session.cycling;
        if (session.playing)
            session.play();
        break;
    default:
        return false;
    }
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
    if (seek)
        session.cursor = clamp((x - rail.x) / rail.w) * session.duration();
}
Hit Shell::click(Point pt) {
    Hit h = panel.find(pt);
    if (h.action == A::Menu) {
        menu = menu == h.index ? -1 : h.index;
        return h;
    }
    if (menu >= 0 && (h.action == A::None || pt.y < 34))
        h.action = A::Surface;
    menu = -1;
    seek = h.action == A::Seek;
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
    Rect bar{w - 588, h - 71, 566, 50};
    panel.add(bar, A::Surface);
    d.shadow(bar);
    d.fill(bar, d.t.base, 9);
    d.border(bar, dark ? 0xff767676 : white, 9);
    float x = bar.x, y = bar.y;
    d.playback(session, x + 10, y + 9, 40);
    d.fill({x + 176, y + 12, 1, 26}, d.t.line);
    d.label(clockText(session.cursor), {x + 184, y, 58, 50}, 18);
    d.label("/ " + clockText(session.duration()), {x + 242, y, 58, 50}, 14, d.t.soft);
    rail = {x + 316, y + 9, 134, 32};
    d.range(rail, session.cursor / std::max(.001, session.duration()));
    panel.add({rail.x - 6, rail.y, rail.w + 12, rail.h}, A::Seek);
    Rect open{x + 469, y + 9, 87, 32};
    panel.add(open, A::Tracks);
    d.fill(open, d.hover(open) ? d.t.soft : d.t.text, 5);
    for (int i = 0; i < 3; i++)
        d.fill({x + 481, y + 19 + i * 5.f, 14, 2}, d.t.base, 1);
    d.label("Tracks", {x + 499, y, 55, 50}, 15, d.t.base);
    if (showTracks)
        d.fill({x + 483, y + 44, 59, 2}, d.t.text, 1);
    if (menu < 0)
        return;
    auto& items = menus[menu];
    Rect pop{menuRect(menu).x, 33, 224, 10 + float(items.size()) * 31};
    d.shadow(pop);
    d.fill(pop, graphite, 6);
    d.border(pop, 0xff565656, 6);
    panel.add(pop, A::Surface);
    float top = pop.y + 5;
    for (auto item : items) {
        Rect r{pop.x + 5, top, 214, 31};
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
        d.label(item.text, {r.x + 19, top, 138, 31}, 15, white, true);
        d.label(item.hint, {r.x + 154, top, 56, 31}, 13, 0xffcacaca);
        top += 31;
    }
}
Tracks::Tracks(Shell& model, Paint& painter, const Layout& layout)
    : shell(model), paint(painter), board(layout) {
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
    first = 0;
    offset = 0;
    zoom = 1;
    selected = -1;
    active = popup = {};
}
void Tracks::scale(double factor) {
    auto& s = shell.session;
    double span = s.duration() / zoom;
    double pivot = std::clamp(s.cursor, offset, offset + span);
    double fraction = (pivot - offset) / std::max(span, .00001);
    zoom = std::clamp(zoom * factor, 1., 64.);
    offset = std::clamp(pivot - fraction * s.duration() / zoom, 0., s.duration() * (1 - 1 / zoom));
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
    d.fill({0, 34, w, 54}, t.face);
    d.button({14, 45, 93, 31}, A::Import, "+  Import");
    d.button({117, 45, 133, 31}, A::Ruler, s.bars ? "Bars & Beats" : "Seconds", -1, false, true);
    d.button({262, 45, 96, 31}, A::Tempo, std::to_string(s.bpm) + " BPM", -1, false, true);
    d.button({367, 45, 65, 31}, A::Meter, std::to_string(s.beats) + "/4", -1, false, true);
    d.playback(s, w - 273, 45, 42);
    d.fill({w - 95, 48, 1, 26}, t.line);
    d.label(clockText(s.cursor), {w - 92, 44, 83, 33}, 22);
    d.fill({0, 88, w, 42}, t.face);
    d.fill({0, 88, w, 1}, t.line);
    d.button({14, 96, 28, 26}, A::Zoom, "−", -1);
    d.button({48, 96, 28, 26}, A::Zoom, "+", 1);
    d.label(std::to_string(s.tracks.size()) + " tracks", {90, 89, 110, 40}, 14, t.soft, true);
    if (selected >= 0)
        d.button({183, 96, 66, 26}, A::Delete, "Remove");
    constexpr unsigned light[]{0xffa9c9f5, 0xff93d5c6, 0xfff7c58d, 0xffd0b9ef, 0xffeeb1b8, 0xffb8d397};
    constexpr unsigned deep[]{0xff43679f, 0xff236a60, 0xff96532a, 0xff705390, 0xff984858, 0xff536e34};
    laneWidth = std::max(1.f, w - header - 12);
    int visible = std::max(1, int((h - lanes - 30) / 63));
    int count = int(s.tracks.size());
    laneHeight = std::clamp((h - lanes - 30) / std::max(1, std::min(count, visible)), 63.f, 94.f);
    first = std::clamp(first, 0, std::max(0, count - visible));
    double length = std::max(.00001, s.duration()), span = length / zoom;
    if (s.playing && (s.cursor < offset || s.cursor > offset + span))
        offset = std::min(s.cursor, length - span);
    offset = std::clamp(offset, 0., length - span);
    auto pixel = [&](double time) { return header + float((time - offset) / span) * laneWidth; };
    auto bound = [&](double time) { return std::clamp(pixel(time), header, header + laneWidth); };
    float bottom = h - 30;
    d.fill({header, lanes, w - header, bottom - lanes}, t.track);
    panel.add({header, 89, laneWidth, 23}, A::Range);
    panel.add({header, 112, laneWidth, bottom - 112}, A::Seek);
    double unit = s.bars ? s.bar() : 1.;
    double step = unit;
    while (step / span * laneWidth < 56)
        step *= 2;
    if (!s.bars && step >= 8) {
        for (double v : {5., 10., 15., 30., 60., 120., 300., 600., 1200., 3600.})
            if (v / span * laneWidth >= 66) {
                step = v;
                break;
            }
    }
    for (double at = std::floor(offset / step) * step; at < offset + span; at += step) {
        for (int k = 0; k < 4; k++) {
            float x = pixel(at + k * step / 4);
            if (x < header || x > w - 11)
                continue;
            d.fill({x, k ? 123.f : 116.f, 1, bottom - (k ? 123.f : 116.f)}, k ? 0x14000000 : t.line);
            if (!k && x < w - 32)
                d.label(s.bars ? std::to_string(1 + int(std::round(at / unit))) : clockText(at),
                        {x + 4, 92, 59, 22}, 13, t.text, true);
        }
    }
    for (int i = first; i < std::min(count, first + visible); ++i) {
        auto& tr = s.tracks[i];
        float y = lanes + (i - first) * laneHeight;
        float row = y + laneHeight * .29f, level = y + laneHeight * .72f;
        int col = i % 6;
        bool quiet = tr.mute || (!tr.solo && std::any_of(s.tracks.begin(), s.tracks.end(),
                                                         [](const auto& track) { return track.solo; }));
        d.fill({0, y, header, laneHeight}, selected == i ? t.hot : t.base);
        d.fill({0, y, w, 1}, t.line);
        d.fill({6, y + 3, 5, laneHeight - 6}, shell.dark ? light[col] : deep[col], 2);
        panel.add({0, y, header, laneHeight}, A::Surface, i);
        d.label(tr.name, {20, row - 12, 132, 24}, 17, t.text, true);
        string channel =
            size_t(tr.input) < board.strips.size() ? "CH " + board.strips[tr.input].number : "Off";
        d.button({161, row - 11, 87, 22}, A::Route, channel, i, false, true);
        Rect gain{24, level - 11, 86, 22};
        d.range(gain, (tr.gain + 36) / 48);
        panel.add({18, level - 13, 98, 26}, A::Gain, i);
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%+.1f dB", double(tr.gain));
        d.label(buf, {116, level - 12, 64, 24}, 13, t.soft);
        d.button({185, level - 11, 28, 22}, A::Mute, "M", i, tr.mute);
        d.button({220, level - 11, 28, 22}, A::Solo, "S", i, tr.solo);
        for (int j = 0; j < int(tr.clips.size()); ++j) {
            auto& clip = tr.clips[j];
            float a = bound(clip.start), b = bound(clip.start + clip.length);
            if (b <= a)
                continue;
            Rect area{a, y + 7, b - a, laneHeight - 14};
            panel.add(area, A::Move, i, j);
            d.fill(area, quiet ? t.hot : shell.dark ? deep[col] : light[col], 4);
            d.border(area, selected == i ? t.text : shell.dark ? light[col] : deep[col]);
            c.setColor(quiet ? t.soft : shell.dark ? 0xfff5f5f5 : 0xff171717);
            float mid = y + laneHeight / 2;
            for (float x = a + 1; x < b - 1; x += 1.5f) {
                float peak = clip.at(seconds(x));
                float amplitude = std::max(.6f, (area.h / 2 - 2) * peak);
                c.rectangle(x, mid - amplitude, 1.6f, amplitude * 2);
            }
        }
    }
    d.fill({header, 89, 1, bottom - 89}, t.line);
    float in = bound(s.loopIn), out = bound(s.loopOut);
    if (out > in) {
        d.fill({in, 111, out - in, 18}, shell.dark ? 0x25ffffff : 0x16000000);
        d.fill({in, 115, out - in, 2}, t.text);
        for (int k : {0, 1}) {
            float x = pixel(k ? s.loopOut : s.loopIn);
            if (x < header || x > w - 10)
                continue;
            d.fill({x - 5, 110, 10, 12}, t.text, 2);
            d.fill({x - 3, 112, 6, 8}, t.base, 1);
            panel.add({x - 9, 106, 18, 23}, k ? A::End : A::Start);
        }
    }
    float head = pixel(s.cursor);
    if (head >= header && head <= w - 11) {
        d.fill({head - 1, 129, 2, bottom - 129}, t.text);
        c.setColor(t.text);
        c.triangle(head - 6, 122, head + 6, 122, head, 132);
    }
    d.fill({0, bottom, w, 30}, t.face);
    d.fill({0, bottom, w, 1}, t.line);
    d.label(status.empty() ? "Silent preview" : status, {14, bottom, header - 22, 29}, 13, t.soft, true);
    if (zoom > 1) {
        d.fill({header, bottom + 10, laneWidth, 9}, t.line, 4);
        d.fill({header + float(offset / length) * laneWidth, bottom + 10, laneWidth / float(zoom), 9},
               t.soft, 4);
        panel.add({header, bottom, laneWidth, 29}, A::Scroll);
    } else
        d.label("Drag WAVs here    /    Drag above ruler to set loop",
                {header + 12, bottom, laneWidth - 20, 29}, 13, t.soft, true);
    if (count > visible) {
        d.fill({w - 8, lanes, 6, bottom - lanes}, t.line, 3);
        d.fill({w - 8, lanes + (bottom - lanes) * first / count, 6, (bottom - lanes) * visible / count},
               t.soft, 3);
    }
    if (popup.action != A::None) {
        std::vector<string> opts;
        if (popup.action == A::Route) {
            opts.push_back("Off");
            for (auto& strip : board.strips)
                opts.push_back("CH " + strip.number);
        } else if (popup.action == A::Ruler)
            opts = {"Bars & Beats", "Seconds"};
        else if (popup.action == A::Meter)
            opts = {"2/4", "3/4", "4/4", "5/4", "6/4", "7/4"};
        else
            opts = {"− 1 BPM", "+ 1 BPM", "60",  "72",  "80",  "90", "96",
                    "100",     "110",     "120", "128", "140", "160"};
        int rows = std::max(1, std::min(int(opts.size()), int((h - 66) / 29)));
        float colWidth = popup.action == A::Route ? 94.f : 134.f;
        float top = std::min(popup.box.y + popup.box.h + 4, h - rows * 29 - 14);
        Rect pop{popup.box.x, top, colWidth * float((int(opts.size()) + rows - 1) / rows) + 8,
                 rows * 29.f + 8};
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
void Tracks::mouseDown(const Mouse& e) {
    requestKeyboardFocus();
    if (!e.isLeftButton())
        return;
    auto hit = panel.find(e.position);
    auto& s = shell.session;
    int i = hit.index;
    active = hit;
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
            if (popup.action == A::Route && size_t(popup.index) < s.tracks.size())
                s.tracks[popup.index].input = i - 1;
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
    if (shell.transport(hit.action))
        return;
    if (size_t(i) < s.tracks.size()) {
        auto& tr = s.tracks[i];
        switch (hit.action) {
        case A::Mute:
            tr.mute = !tr.mute;
            break;
        case A::Solo:
            tr.solo = !tr.solo;
            break;
        case A::Gain:
            if (e.repeatClickCount() == 2) {
                tr.gain = 0;
                active = {};
            } else
                mouseDrag(e);
            break;
        case A::Move:
            if (size_t(hit.clip) >= tr.clips.size())
                return;
            selected = i;
            anchor = e.position.x;
            clipStart = tr.clips[hit.clip].start;
            if (e.repeatClickCount() == 2)
                s.cursor = seconds(float(anchor));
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
    case A::Route:
        popup = hit;
        break;
    case A::Zoom:
        scale(i < 0 ? .5 : 2);
        break;
    case A::Scroll:
    case A::Seek:
        mouseDrag(e);
        break;
    case A::Range:
        anchor = seconds(e.position.x);
        s.cursor = anchor;
        break;
    case A::Import:
        browse(folder);
        break;
    case A::Delete:
        if (size_t(selected) < s.tracks.size()) {
            s.tracks.erase(s.tracks.begin() + selected);
            selected = -1;
            s.setLoop(s.loopIn, s.loopOut);
            s.cursor = std::min(s.cursor, s.duration());
            scale(1);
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
    if (active.action == A::Seek)
        s.cursor = at;
    if (active.action == A::Scroll)
        offset = std::clamp(((x - header) / laneWidth - .5 / zoom) * s.duration(), 0.,
                            s.duration() * (1 - 1 / zoom));
    if (active.action == A::Range || active.action == A::Start || active.action == A::End) {
        if (active.action == A::Start)
            s.setLoop(std::min(at, s.loopOut - .05), s.loopOut);
        if (active.action == A::End)
            s.setLoop(s.loopIn, std::max(at, s.loopIn + .05));
        if (active.action == A::Range)
            s.setLoop(anchor, at);
        s.cycling = true;
    }
    if (size_t(active.index) >= s.tracks.size())
        return;
    auto& tr = s.tracks[active.index];
    if (active.action == A::Gain)
        tr.gain = std::round((clamp((x - 24) / 86) * 48 - 36) * 10) / 10;
    if (active.action == A::Move && size_t(active.clip) < tr.clips.size()) {
        auto& clip = tr.clips[active.clip];
        double left =
            active.clip ? tr.clips[active.clip - 1].start + tr.clips[active.clip - 1].length : 0.;
        double right = size_t(active.clip + 1) < tr.clips.size()
                           ? tr.clips[active.clip + 1].start - clip.length
                           : s.duration() - clip.length;
        clip.start = std::clamp(clipStart + (x - anchor) * s.duration() / zoom / laneWidth, left,
                                std::max(left, right));
    }
    redraw();
}
bool Tracks::mouseWheel(const Mouse& e) {
    if (files)
        fileTop = std::max(0, fileTop + (e.wheel_delta_y < 0 ? 3 : -3));
    else if (e.isMainModifier())
        scale(e.wheel_delta_y > 0 ? 1.25 : .8);
    else if (e.isShiftDown() || e.wheel_delta_x) {
        offset -= double(e.wheel_delta_y + e.wheel_delta_x) * shell.session.duration() / zoom * .07;
    } else
        first = std::max(0, first + (e.wheel_delta_y < 0 ? 1 : -1));
    redraw();
    return true;
}
bool Tracks::keyPress(const visage::KeyEvent& e) {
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
    if (k == Key::I && e.isMainModifier())
        browse(folder);
    else if (k == Key::Space)
        shell.transport(A::Play);
    else if (k == Key::Home)
        shell.transport(A::Home);
    else if (k == Key::L)
        shell.transport(A::Loop);
    else if (k == Key::K)
        shell.transport(A::Stop);
    else if (k == Key::F3)
        hide();
    else
        return false;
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
        auto ext = utf8(path.extension());
        for (auto& ch : ext)
            if (ch >= 'A' && ch <= 'Z')
                ch = char(ch + 32);
        if (it->is_directory(ignored) || (ext == ".wav" && it->is_regular_file(ignored)))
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
        d.label("No WAV files or folders here", {x, y + 60, 580, 30}, 15, t.soft);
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
    d.label(std::to_string(chosen.size()) + " selected   /   WAV files", {x + 19, bottom, 280, 32}, 14,
            t.soft, true);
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
    if (job.valid() || paths.empty())
        return;
    files = false;
    status = "Reading waveforms…";
    job = std::async(std::launch::async, [paths = std::move(paths)] {
        ImportResult result;
        for (auto& path : paths) {
            try {
                result.tracks.push_back(readWave(path));
            } catch (const std::exception&) {
                ++result.failed;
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
        shell.session.append(std::move(result.tracks), int(board.strips.size()));
        resetView();
    }
    status = result.failed ? std::to_string(result.failed) + " unsupported or unreadable" : "";
}
} // namespace lab::ui
