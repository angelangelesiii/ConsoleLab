// SPDX-License-Identifier: GPL-3.0-or-later
#include "paint.hpp"
#include "core/stage.hpp"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <visage_graphics/third_party/stb/stb_image.h>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <unordered_map>
namespace lab {
namespace {
struct TickDirection {
    float x, y;
};

TickDirection tickDirection(float radians) {
    return {std::sin(radians), -std::cos(radians)};
}

std::array<TickDirection, 32> tickDirections(int count, bool send) {
    std::array<TickDirection, 32> directions{};
    for (int j = 0; j <= count; ++j) {
        const float fraction = send && j == 8 ? sendUnity : float(j) / count;
        directions[j] = tickDirection((fraction - .5f) * 1.5f * std::numbers::pi_v<float>);
    }
    return directions;
}

// Canvas owns each packed brush until it clears this region. Reuse the solid
// brushes during one desk draw, where the canvas origin and scale stay fixed.
class SolidColors {
  public:
    explicit SolidColors(Canvas& canvas) : canvas_(canvas) {}
    void set(unsigned color) {
        auto [it, inserted] = colors_.try_emplace(color);
        auto& entry = it->second;
        auto& state = *canvas_.state();
        if (inserted) {
            canvas_.setColor(color);
            entry = {state.set_brush, state.brush};
        } else if (state.brush != entry.packed) {
            state.set_brush = entry.brush;
            state.brush = entry.packed;
        }
    }

  private:
    struct Entry {
        visage::Brush brush;
        const visage::PackedBrush* packed = nullptr;
    };
    Canvas& canvas_;
    std::unordered_map<unsigned, Entry> colors_;
};

void drawSprite(Canvas& c, const Sheet& sheet, float x, float y, float scale, int frame) {
    const auto& a = sheet.asset;
    const float w = a.width * scale;
    const auto& levels = sheet.cells.at(frame);
    size_t m = 0;
    while (m + 1 < levels.size() && levels[m].size > 1.62f * c.dpiScale() * w)
        ++m;
    const auto& tile = levels[m];
    visage::Image src(tile.rgba.data(), int(tile.rgba.size()), tile.size, tile.size);
    src.raw = true;
    c.sprite(src, x + a.x * scale - w * .5f, y + a.y * scale - w * .5f, w, w);
}
} // namespace

Tile Tile::smaller() const {
    int d = size / 2;
    Tile small{d, std::vector<unsigned char>(d * d * 4)};
    for (int j = 0; j < d; j++)
        for (int i = 0; i < d; i++) {
            int sum[4] = {};
            for (int y = 0; y < 2; y++)
                for (int x = 0; x < 2; x++) {
                    auto p = &rgba[((j * 2 + y) * size + i * 2 + x) * 4];
                    for (int k = 0; k < 3; k++)
                        sum[k] += p[k] * p[3];
                    sum[3] += p[3];
                }
            auto out = &small.rgba[(j * d + i) * 4];
            for (int k = 0; k < 3; k++)
                out[k] = static_cast<unsigned char>(sum[k] / std::max(1, sum[3]));
            out[3] = static_cast<unsigned char>((sum[3] + 2) / 4);
        }
    return small;
}
Sheet::Sheet(const Asset& a) : asset(a), stamp(fs::last_write_time(a.path)) {
    std::ifstream in(a.path, std::ios::binary);
    std::vector<unsigned char> file((std::istreambuf_iterator<char>(in)), {});
    int w = 0, h = 0, n = 0;
    int cols = a.frames == 1 ? 1 : 8;
    if (file.empty() || !stbi_info_from_memory(file.data(), int(file.size()), &w, &h, &n) || w != h ||
        w > 2048 || (w / cols != 256 && w / cols != 128 && w / cols != 512) || w % cols)
        throw std::runtime_error("Invalid texture: " + a.path.filename().string());
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(file.data(), int(file.size()), &w, &h, &n, 4), stbi_image_free);
    if (!pixels)
        throw std::runtime_error("Cannot decode " + a.path.filename().string());
    int d = w / cols;
    for (int i = 0; i < a.frames; i++) {
        auto& levels = cells.emplace_back();
        Tile tile{d, std::vector<unsigned char>(d * d * 4)};
        for (int y = 0; y < d; y++) {
            auto src = pixels.get() + ((i / cols * d + y) * w + i % cols * d) * 4;
            std::copy_n(src, d * 4, tile.rgba.data() + y * d * 4);
        }
        const bool surface = a.path.stem() == "enamel";
        // The alpha of the Cycles catcher is independent from the opaque moulding.
        // Feather only the residual spill, to prevent clipped shadows at cell edges.
        for (int y = 0; y < d; y++)
            for (int x = 0; x < d; x++) {
                auto px = tile.rgba.data() + (y * d + x) * 4;
                if (surface) {
                    int grain = int(px[0]) - 184;
                    px[0] = px[1] = px[2] = grain > 0 ? 255 : 0;
                    px[3] =
                        static_cast<unsigned char>(std::min(128, std::abs(grain) * (grain > 0 ? 2 : 6)));
                } else if (px[3] < 240 && a.path.stem() != "tape") {
                    float edge = clamp(float(std::min({x, y, d - x - 1, d - y - 1})) / (d * .14f));
                    float strength = a.frames == 64 ? .39f : .56f;
                    px[3] = static_cast<unsigned char>(
                        px[3] * edge * std::lerp(strength, 1.f, clamp((px[3] - 180.f) / 60)));
                }
            }
        levels.push_back(std::move(tile));
        while (levels.back().size > 32)
            levels.push_back(levels.back().smaller());
    }
}
void Paint::load(const Kit& k, bool force) {
    decltype(images) next;
    for (auto& [id, a] : k.art) {
        auto old = images.find(id);
        if (!force && old != images.end() && old->second->asset.path == a.path &&
            old->second->asset.frames == a.frames && old->second->stamp == fs::last_write_time(a.path))
            next[id] = old->second;
        else
            next[id] = std::make_shared<Sheet>(a);
    }
    // Keep raw pixel buffers alive until Visage has retired the previous frame.
    for (auto& [id, sheet] : images)
        if (!next.contains(id) || next.at(id) != sheet)
            retired.push_back(sheet);
    images.swap(next);
    legendZoom = -1.f;
}
visage::Font& Paint::fontAt(int size, bool tape, bool fallback) {
    auto& cache = !tape ? fonts : fallback ? fallbackHand : hand;
    auto& data = !tape ? font : fallback ? fallbackMarker : marker;
    auto it = cache.find(size);
    if (it == cache.end()) {
        if (cache.size() >= 96)
            cache.clear();
        it = cache.try_emplace(size, float(size), data.data(), int(data.size())).first;
    }
    return it->second;
}

void Paint::label(Canvas& c, const string& str, float x, float y, float w, float size, unsigned color,
                  bool tape, bool alignLeft, bool fit) {
    if (size < 2.3f || w <= 0)
        return;
    int key = std::max(3, int(std::round(size)));
    const bool measure = fit || tape || (alignLeft && key > 3 && str.size() >= 8);
    const auto text = measure ? visage::String::convertToUtf32(str) : std::u32string{};
    const bool fallback =
        tape && std::any_of(text.begin(), text.end(), [](char32_t ch) { return ch > 0x024f; });
    if (measure) {
        // Fit the actual marker strokes, including wide letters, to the writing area.
        const float length = fontAt(key, tape, fallback).withDpiScale(c.dpiScale()).stringWidth(text);
        if (length > w)
            key = std::max(3, int(key * w / length));
    }
    c.setColor(color);
    c.text(str, fontAt(key, tape, fallback), alignLeft ? visage::Font::kLeft : visage::Font::kCenter,
           x - w * .5f, y - key, w, float(2 * key));
}
void Paint::sprite(Canvas& c, const string& id, float x, float y, float scale, int frame, unsigned tint) {
    c.setColor(tint);
    drawSprite(c, *images.at(id), x, y, scale, frame);
}
void Paint::glass(Canvas& c, Rect r, float scale, float radius) {
    c.setColor(visage::Brush::vertical(visage::Color(0xac47494d), visage::Color(0x88323338)));
    c.roundedRectangle(r.x, r.y, r.w, r.h, radius * scale);
    c.setColor(0x628d939a);
    c.roundedRectangleBorder(r.x, r.y, r.w, r.h, radius * scale, 1.2f * scale);
}
void Paint::drawAuditionOverlay(Canvas& c, float width, float height, const string& deviceName,
                                const string& portName, const string& source, AuditionTarget target) {
    if (width < 280 || height < 150)
        return;

    const bool compact = width < 1200.f || height < 620.f;
    const bool active = target.bus != AuditionBus::None;
    const bool phones = target.bus == AuditionBus::Phones;
    const bool stereo = target.bus == AuditionBus::Main || target.bus == AuditionBus::Room ||
                        phones || target.bus == AuditionBus::SubA || target.bus == AuditionBus::SubB;
    const bool pair = stereo && !phones && target.legs == AuditionLegs::Stereo;
    const float right = width - (compact ? 10.f : 18.f);
    const float spacing = compact ? 31.f : 38.f;
    const float textRight = active ? right - spacing * (pair ? 2.f : 1.f) - 9.f : right;
    const float top = compact ? 48.f : 52.f;
    const float line = compact ? 14.f : 16.f;

    // Shadow the glyphs themselves so the workspace stays visible between lines.
    auto text = [&](string value, float edge, float y, float limit, int size, unsigned color,
                    bool centered = false) {
        auto& face = fontAt(size, false, false);
        auto measure = [&](const string& str) {
            return face.withDpiScale(c.dpiScale()).stringWidth(visage::String::convertToUtf32(str));
        };
        float w = measure(value);
        if (w > limit) {
            // Keep long UTF-8 device names legible at the same type size.
            size_t end = 0;
            while (end < value.size()) {
                auto next = end + 1;
                while (next < value.size() && (static_cast<unsigned char>(value[next]) & 0xc0) == 0x80)
                    ++next;
                if (measure(value.substr(0, next) + "…") > limit)
                    break;
                end = next;
            }
            value = value.substr(0, end) + "…";
            w = measure(value);
        }
        const float x = std::round(edge - (centered ? w * .5f : w));
        auto draw = [&](float dx, float dy, unsigned ink) {
            c.setColor(ink);
            c.text(value, face, visage::Font::kLeft, x + dx, y - size + dy,
                   w + 4.f, float(2 * size));
        };
        draw(0, 2, 0xad000000);
        draw(-1, 0, 0xab000000);
        draw(1, 0, 0xab000000);
        draw(0, -1, 0x99000000);
        draw(0, 1, 0xe0000000);
        draw(0, 0, color);
    };
    const float limit = compact ? 137.f : 192.f;
    text(active ? "AUDITIONING" : "AUDITION OFF", textRight, top, limit, 10,
         active ? 0xff86eaff : 0xffc1cad0);
    text(active ? portName : "No output selected", textRight, top + line, limit,
         compact ? 13 : 16, 0xfffcfaf5);
    text(deviceName, textRight, top + line * 2, limit, compact ? 11 : 12, 0xffd4dce2);
    if (!active)
        return;
    text("Source · " + source, textRight, top + line * 3, limit, 11, 0xffffdbac);

    const bool xlr = target.bus == AuditionBus::Main;
    const string art = xlr ? "out" : "trs";
    const float scale = (xlr ? 1.34f : 2.08f) * (compact ? .81f : 1.f);
    const float jackY = top + line * 2;
    auto jack = [&](float x, const string& leg) {
        const float legWidth = leg == "STEREO" ? spacing * 1.42f : spacing;
        text(leg, x, top + 6, legWidth, 10, 0xffd4dce2, true);
        sprite(c, art, x, jackY + 1.5f, scale * 1.13f, 0, 0xab000000);
        sprite(c, art, x, jackY, scale);
    };
    if (pair) {
        jack(right - spacing * 1.5f, "L");
        jack(right - spacing * .5f, "R");
    } else {
        const string leg = target.legs == AuditionLegs::RightOnly ? "R" : "L";
        jack(right - spacing * .5f, phones ? "STEREO" : stereo ? leg : "MONO");
    }
}

void Paint::draw(Canvas& c, float width, float height, const Camera& cam, const Kit& kit, const Layout& l,
                 const Values& state, const Snapshot& s, double time) {
    if (!retired.empty()) {
        c.imageAtlas()->clearStaleImages();
        retired.clear();
    }
    const Theme& t = kit.theme;
    float dt = (time < 0 || lastLight < 0) ? 9999.f : std::max(0.f, float((time - lastLight) * 1000));
    lastLight = time;
    if (cachedItemCount != l.items.size()) {
        cachedItemCount = l.items.size();
        itemGlow.assign(cachedItemCount, -1.f);
        peakGlow.assign(cachedItemCount, -1.f);
        for (auto& sideArr : meterGlow)
            sideArr.fill(-1.f);
        listenGlow.fill(-1.f);
    }
    auto stepGlow = [&](float& slot, float target, bool key = false) {
        if (slot < 0.f)
            slot = target;
        else
            slot = approach(slot, target, dt, key ? t.keyRise : t.ledRise,
                            key ? t.keyFall : t.ledFall);
        return slot;
    };
    auto readState = [&](const string& id) {
        auto it = state.find(id);
        return it == state.end() ? 0.f : it->second;
    };
    // Track the peaks even when the meter is outside the current camera view.
    meterHold.update(readState("meter.hold") > .5f, s, std::max(0., time));
    auto alpha = [](unsigned rgb, float a) {
        return (rgb & 0xffffffu) | (unsigned(clamp(a) * 255 + .5f) << 24);
    };
    const float pulse = time < 0 ? 1.f : .5f + .5f * std::sin(float(time) * 2.35f);
    const float z = cam.z, p = l.pitch;
    if (legendZoom != z) {
        legendText.clear();
        legendZoom = z;
    }
    float left = cam.x - width / (2 * z), top = cam.y - height / (2 * z);
    float right = left + width / z, bottom = top + height / z;
    static const string panLegend = "PAN";
    static const auto faderMarks = [] {
        std::array<string, marks.size()> labels;
        for (size_t i = 0; i + 1 < marks.size(); ++i)
            labels[i] = (marks[i] > 0 ? "+" : "") + num(int(marks[i]));
        labels.back() = "−∞";
        return labels;
    }();
    static const auto meterMarks = [] {
        std::array<string, meterDb.size()> labels;
        for (size_t i = 0; i < meterDb.size(); ++i)
            labels[i] = (meterDb[i] > 0 ? "+" : "") + num(meterDb[i]);
        return labels;
    }();
    std::array<string, 5> frequencies;
    for (size_t i = 0; i < frequencies.size(); ++i)
        frequencies[i] = frequencyLabel(float(kit.spec.midHz[i]));
    SolidColors solids(c);
    auto rect = [&](float x, float y, float w, float h, unsigned col, float radius = 0) {
        solids.set(col);
        if (radius > 0)
            c.roundedRectangle((x - left) * z, (y - top) * z, w * z, h * z, radius * z);
        else
            c.rectangle((x - left) * z, (y - top) * z, w * z, h * z);
    };
    // Submit common materials together. Reuse persistent scratch buffers across frames.
    constexpr unsigned buttonInk = 0xff100e0a;
    auto& marksToPrint = marksScratch;
    auto& auditionGlows = glowsScratch;
    auto& letters = lettersScratch;
    auto& sprites = spritesScratch;
    marksToPrint.clear();
    auditionGlows.clear();
    letters.clear();
    sprites.clear();
    auto ink = [&](string str, float x, float y, float w, float size, unsigned col = 0,
                   bool alignLeft = false) {
        letters.push_back({std::move(str), x, y, w, size, col ? col : t.labels, alignLeft});
    };
    auto image = [&](const string& id, float x, float y, float scale = 1, int frame = 0,
                     unsigned tint = 0xffffffff) {
        sprites.push_back({images.at(id).get(), x, y, scale, frame, tint});
    };
    auto sheetSprite = [&](const Sheet& sheet, float x, float y, float scale, int frame,
                           unsigned color) {
        solids.set(color);
        drawSprite(c, sheet, (x - left) * z, (y - top) * z, z * scale, frame);
    };
    auto sprite = [&](const string& id, float x, float y, float scale, int frame, unsigned color) {
        sheetSprite(*images.at(id), x, y, scale, frame, color);
    };
    // One shared, smoothly decaying optical halo. Tint on the GPU per emitter.
    auto halo = [&](float x, float y, float diameter, unsigned color) {
        static const auto mask = []() {
            std::array<unsigned char, 64 * 64 * 4> pixels{};
            for (int row = 0; row < 64; row++)
                for (int col = 0; col < 64; col++) {
                    float dx = (col - 31.5f) / 32, dy = (row - 31.5f) / 32;
                    auto offset = (row * 64 + col) * 4;
                    pixels[offset] = pixels[offset + 1] = pixels[offset + 2] = 255;
                    pixels[offset + 3] =
                        static_cast<unsigned char>(255 * std::exp(-6 * (dx * dx + dy * dy)));
                }
            return pixels;
        }();
        visage::Image src(mask.data(), int(mask.size()), 64, 64);
        src.raw = true;
        solids.set(color);
        c.sprite(src, (x - left - diameter / 2) * z, (y - top - diameter / 2) * z, diameter * z,
                 diameter * z);
    };
    auto light = [&](size_t idx, const string& id, float x, float y, float d) {
        auto it = s.lamps.find(id);
        float a = it != s.lamps.end() ? it->second : readState(id);
        bool red = id.ends_with(".mute") || id.ends_with(".phantom");
        bool amber = id.ends_with(".gr") || id == "fx.beat";
        float power = stepGlow(itemGlow[idx], red || id == "fx.beat" ? a : clamp((a - .008f) * 55));
        float hot = red || amber ? 0.f : stepGlow(peakGlow[idx], a > .71f ? 1.f : 0.f);
        unsigned rgb = red || hot > .45f ? 0xff2110 : amber ? 0xffa329 : 0x67ff58;
        if (power > .01f) {
            halo(x, y, d * 4.45f, alpha(rgb, power * (red ? .58f : .39f)));
        }
        float scale = d / 7.6f;
        if (power < .999f)
            image("off", x, y, scale);
        if (power > .001f) {
            image(red ? "redLed" : amber ? "amber" : "green", x, y, scale, 0, alpha(0xffffff, power));
            if (hot > .001f)
                image("clip", x, y, scale, 0, alpha(0xffffff, power * hot));
        }
    };
    if (workspace) {
        c.setColor(visage::Brush::vertical(visage::Color(0xff232324), visage::Color(0xff0d0d0e)));
        c.fill(0, 0, width, height);
        if (grid) {
            // A shared transparent dot tile keeps the canvas independent of desk zoom.
            static const auto dots = [] {
                std::array<unsigned char, 256 * 256 * 4> pixels{};
                for (int y = 15; y < 255; y += 32)
                    for (int x = 15; x < 255; x += 32)
                        for (int k : {0, 1, 256, 257}) {
                            int i = ((y * 256 + x) + k) * 4;
                            pixels[i] = pixels[i + 1] = pixels[i + 2] = 255;
                            pixels[i + 3] = k == 0 ? 34 : 14;
                        }
                return pixels;
            }();
            visage::Image texture(dots.data(), int(dots.size()), 256, 256);
            texture.raw = true;
            solids.set(0xffffffff);
            for (float y = 0; y < height; y += 256)
                for (float x = 0; x < width; x += 256)
                    c.sprite(texture, x, y, 256.f, 256.f);
        }
        auto grip = WorkspaceLayout::grabTab(l.w), opts = WorkspaceLayout::optionsTab(l.w, l.h);
        auto tab = [&](Rect b, float dy) {
            glass(c, {(b.x - left) * z, (b.y + dy - top) * z, b.w * z, (b.h + 8) * z}, z, 6);
        };
        tab(grip, 0);
        tab(opts, -8);
        for (int j = -1; j <= 1; ++j)
            for (int i = -7; i <= 7; ++i) {
                float x = (l.w * .5f + i * 4.6f - left - 1.25f) * z,
                      y = (grip.y + 9 + j * 4.3f - top - 1.25f) * z;
                solids.set(0xb0000000);
                c.circle(x + .3f * z, y + .65f * z, 2.65f * z);
                c.setColor(visage::Brush::vertical(visage::Color(0xffdae0e5), visage::Color(0xff555b61)));
                c.circle(x, y, 2.5f * z);
            }
        const float optsCenterX = opts.x + opts.w * .5f;
        label(c, "OPTIONS", (optsCenterX - 6 - left) * z, (opts.y + 10.6f - top) * z, 69 * z,
              12 * z, 0xffe1e6ec);
        float arrowX = (optsCenterX + 30 - left) * z, arrowY = (opts.y + 11 - top) * z;
        solids.set(0xffd3d8df);
        c.triangle(arrowX - 4 * z, arrowY + 2 * z, arrowX + 4 * z, arrowY + 2 * z, arrowX,
                   arrowY - 2 * z);
        for (float spread : {16.f, 11.f, 6.5f, 2.8f}) {
            float sp = spread / z;
            rect(-t.wood - 2 - sp, -9 - sp + 4 / z, l.w + 2 * t.wood + 4 + 2 * sp,
                 l.h + 20 + 2 * sp, 0x18000000, 3 + sp);
        }
    } else {
        solids.set(0xff18191b);
        c.fill(0, 0, width, height);
    }
    float side = t.wood;
    rect(-side - 2, -10, l.w + 2 * side + 4, l.h + 21, 0xff101011, 3);
    rect(-1, -9, l.w + 2, l.h + 18, t.rail, 2);
    // Use different samples of the same raytraced timber along both rails.
    for (int i : {0, 1}) {
        float bx = i ? l.w + 1 : -side - 1;
        auto& tile = images.at("walnut")->cells[0][0];
        visage::Image wood(tile.rgba.data(), int(tile.rgba.size()), tile.size, tile.size);
        wood.raw = true;
        c.saveState();
        c.trimClampBounds((bx - left) * z, (-top - 9) * z, side * z, (l.h + 18) * z);
        solids.set(0xffffffff);
        c.sprite(wood, (bx - left - side * (i ? 4.f : 1.f)) * z, (-9 - top) * z, side * 7 * z,
                 (l.h + 18) * z);
        c.restoreState();
        rect(bx, -9, side, 1, 0x65ffdfac);
        rect(bx, -9, .62f, l.h + 17, 0x50ffe2a4);
        rect(bx + side - 1, -9, 1, l.h + 18, 0x690e0501);
        rect(bx, l.h + 7, side, 2, 0x6f251208);
    }
    auto lip = [&](float y, float h, unsigned start, unsigned stop) {
        c.setColor(visage::Brush::vertical(start, stop));
        c.rectangle(-left * z, (y - top) * z, l.w * z, h * z);
    };
    lip(-9, 6, 0xff141415, 0xff67676a);
    lip(-3, 3, 0xff67676a, t.panel);
    lip(l.h, 2, t.bed, 0xff636265);
    lip(l.h + 2, 7, 0xff636265, 0xff121214);
    // A single broad overhead source fixed in the physical plane of the desk.
    auto surface = [&](float x, float y, float w, float h, unsigned color) {
        auto shade = [&](float yy) {
            int offset = int(std::round(t.wash * (.68f - yy / l.h)));
            unsigned rgb = 0xff000000;
            for (int ch : {0, 8, 16})
                rgb |= unsigned(std::clamp(int((color >> ch) & 255) + offset, 0, 255)) << ch;
            return rgb;
        };
        c.setColor(visage::Brush::vertical(shade(y), shade(y + h)));
        c.rectangle((x - left) * z, (y - top) * z, w * z, h * z);
    };
    surface(0, 0, l.w, l.bed, t.panel);
    surface(0, l.bed, l.w, l.h - l.bed, t.bed);
    rect(l.master, 0, l.w - l.master, l.bed, 0x12000000);
    const auto& panel = l.processor;
    constexpr unsigned fxInk = 0xff10171d;
    // The processor is painted on the same enamel, beneath the continuous grain.
    const auto& directory = l.directory;
    const float controlsWidth = directory.x - panel.x;
    surface(panel.x, panel.y, controlsWidth, panel.h, t.fxPaint);
    rect(panel.x, panel.y, controlsWidth, .85f, t.fxAccent);
    rect(panel.x, panel.y + panel.h - .85f, controlsWidth, .85f, t.fxAccent);
    surface(directory.x, directory.y, directory.w, directory.h, t.programPaint);
    // One world-locked surface, continuous across every module.
    c.saveState();
    c.trimClampBounds(-left * z, -top * z, l.w * z, l.h * z);
    const float tile = kit.art.at("enamel").width;
    for (float y = std::floor(std::max(top, 0.f) / tile) * tile; y < std::min(l.h, bottom); y += tile)
        for (float x = std::floor(std::max(left, 0.f) / tile) * tile; x < std::min(l.w, right); x += tile)
            sprite("enamel", x + tile / 2, y + tile / 2, 1, 0, 0x98ffffff);
    c.restoreState();
    rect(0, 0, l.w, .48f, 0x74ffffff);
    rect(0, l.bed - .36f, l.w, .36f, 0xbc070808);
    rect(0, l.bed, l.w, .21f, 0x57ffffff);
    for (float x : l.columns) {
        if (x >= l.master)
            continue; // Output faders share one unbroken faceplate.
        rect(x - .17f, 0, .33f, l.h, 0xbe07090c);
        rect(x + .18f, 0, .22f, l.h, 0x46ffffff);
    }
    rect(l.master - .45f, 0, .9f, l.h, 0xff16171b);
    for (float x : l.columns) {
        if (x + 3.2f >= left - 3 && x + 3.2f <= right + 3)
            image("screw", x + 3.2f, l.h - 5, .55f);
    }
    for (float x : {3.2f, l.w - 3.2f})
        if (x >= left - 3 && x <= right + 3)
            image("screw", x, 3.7f, .55f);
    // The console's planes are already ordered. Avoid per-shape overlap searches.
    c.batchInDrawOrder(true);
    // Clip the center of the Cycles paper tile between the two unique torn ends.
    // All joins are in desk coordinates, independent of channel pitch or camera.
    const auto& paper = l.tape;
    if (left < paper.x + paper.w + 2 && right > paper.x - 2 && top < paper.y + paper.h + 2 &&
        bottom > paper.y - 1) {
        const float scale = paper.h / 21.f;
        const float d = kit.art.at("tape").width * scale;
        const float cy = paper.y + paper.h / 2;
        auto piece = [&](float from, float to, float center) {
            if (to <= left || from >= right)
                return;
            c.saveState();
            c.trimClampBounds((from - left) * z, (cy - d / 2 - top) * z, (to - from) * z, d * z);
            sprite("tape", center, cy, scale, 0, t.tapeTint);
            c.restoreState();
        };
        const float edge = d * .25f, step = d * .5f;
        // Allow for the 2 mm of clear backing beyond each tear in the 32 mm tile.
        const float begin = paper.x - 2 * scale, end = paper.x + paper.w + 2 * scale;
        piece(begin, begin + edge, begin + d / 2);
        for (float start = begin + edge; start < end - edge; start += step)
            piece(start, std::min(start + step, end - edge), start + step / 2);
        piece(end - edge, end, end - d / 2);
    }
    // Draw the tick rings as one pass underneath all potentiometers.
    static const auto standardTicks = tickDirections(10, false);
    static const auto frequencyTicks = tickDirections(8, false);
    static const auto sendTicks = tickDirections(10, true);
    const int selectorCount = int(kit.spec.effects.size()) - 1;
    const auto selectorTicks = tickDirections(selectorCount, false);
    unsigned tickInk = t.labels;
    solids.set(tickInk);
    for (const auto& it : l.items) {
        if (it.type != Part::Pot)
            continue;
        auto [a, b, w, h] = it.box;
        if (a > right + 3 || a + w < left - 3 || b > bottom + 3 || b + h < top - 3)
            continue;
        float x = a + w * .5f, y = b + h * .5f, r = w * .5f;
        const unsigned color = panel.contains(x, y) ? fxInk : t.labels;
        if (color != tickInk) {
            tickInk = color;
            solids.set(tickInk);
        }
        const bool selector = it.id == "fx.select", frequency = it.skin == "freq";
        const int count = selector ? selectorCount : frequency ? 8 : 10;
        const bool send = it.isSend();
        const auto& directions = selector        ? selectorTicks
                                 : frequency     ? frequencyTicks
                                 : send          ? sendTicks
                                                 : standardTicks;
        for (int j = 0; j <= count; ++j) {
            const bool zero = send && j == 8;
            const bool major = zero || (!send && j * 2 == count);
            if (w * z < 24.f && count == 10 && j != 0 && j != 2 && j != 5 && j != 8 && j != 10)
                continue;
            const auto [dx, dy] = directions[j];
            float from = r + .25f, to = r + (major ? 2.2f : 1.56f);
            c.segment((x - left + dx * from) * z, (y - top + dy * from) * z, (x - left + dx * to) * z,
                      (y - top + dy * to) * z, std::max(.66f, (major ? .45f : .28f) * z), false);
            if (zero)
                ink("0", x + dx * (r + 4.1f), y + dy * (r + 4.1f), 4, t.legend);
        }
    }
    for (size_t itemIdx = 0; itemIdx < l.items.size(); ++itemIdx) {
        const auto& it = l.items[itemIdx];
        auto [a, b, w, h] = it.box;
        if (a > right + 18 || a + w < left - 18 || b > bottom + 18 || b + h < top - 18)
            continue;
        float x = a + w * .5f, y = b + h * .5f;
        float v = it.active() ? readState(it.id) : 0;
        switch (it.type) {
        case Part::Tape: {
            bool writing = it.id == editing;
            if (writing)
                rect(a + 2, b + h - .95f, w - 4, .38f, t.fxAccent);
            string name = writing ? draft + "|" : (names.contains(it.id) ? names.at(it.id) : "");
            if (auto nl = name.find('\n'); nl != string::npos) {
                const string line1 = name.substr(0, nl);
                const string line2 = name.substr(nl + 1);
                const float fs = std::min(h * .41f, 7.6f);
                ink(line1, x, y - h * .21f, w - 4.5f, fs, 0xff222127);
                ink(line2, x, y + h * .22f, w - 4.5f, fs, 0xff222127);
            } else {
                ink(name, x, y, w - 5.f, std::min(h * .68f, 11.4f), 0xff222127);
            }
            break;
        }
        case Part::Text:
            ink(it.label, x, y, w, h,
                directory.contains(x, y) ? 0xffffffff
                : it.skin == "fxInk"     ? fxInk
                                         : t.labels,
                it.skin == "program");
            break;
        case Part::Line:
            rect(a, b, std::max(.75f / z, w), std::max(.75f / z, h),
                 directory.contains(x, y) ? 0xdfffffff
                 : it.skin == "accent"    ? t.fxAccent
                                          : 0xb5e9e6da);
            break;
        case Part::Symbol: {
            if (it.id == "wordmark" || it.id == "fx.brand") {
                auto& mark = it.id == "wordmark" ? wordmark : fxBrand;
                mark.setDimensions(std::max(1, int(std::round(w * z))),
                                   std::max(1, int(std::round(h * z))), 1.f);
                c.svg(mark, (a - left) * z, (b - top) * z);
            } else if (it.id == "fx.help") {
                solids.set(0xff161719);
                c.circle((a - left) * z, (b - top) * z, w * z);
                solids.set(0xffc2c4c2);
                c.circle((a + .45f - left) * z, (b + .45f - top) * z, (w - .9f) * z);
                ink("?", x, y - .12f, w - 1, 7.8f, 0xff101113);
            } else if (it.id == "headphones") {
                // A vector headband and padded earcups, independent of the font.
                solids.set(t.labels);
                for (int j = 0; j < 16; ++j) {
                    const float step = std::numbers::pi_v<float> / 16.f;
                    const float u = j * step, v2 = u + step;
                    c.segment((x + 3.9f * std::cos(u) - left) * z, (y - 3.9f * std::sin(u) - top) * z,
                              (x + 3.9f * std::cos(v2) - left) * z, (y - 3.9f * std::sin(v2) - top) * z,
                              .85f * z, true);
                }
                for (int ear : {-1, 1}) {
                    rect(x + ear * 3.9f - .43f, y - .1f, .86f, 2.95f, t.labels, .3f);
                    rect(x + ear * 2.65f - .88f, y + .05f, 1.76f, 3.85f, t.labels, .55f);
                }
            } else if (it.id == "eq.highShelf" || it.id == "eq.lowShelf" || it.id == "eq.midBell") {
                const float x0 = a + .45f, x1 = a + w - .45f;
                const float centerY = b + h * .53f;
                const float lineWidth = std::max(.66f, .24f * z);
                auto segment = [&](float x1mm, float y1mm, float x2mm, float y2mm) {
                    c.segment((x1mm - left) * z, (y1mm - top) * z, (x2mm - left) * z,
                              (y2mm - top) * z, lineWidth, true);
                };
                if (it.id == "eq.highShelf") {
                    solids.set(0x88f4f1e9);
                    segment(x0, centerY, x1, centerY);
                    solids.set(t.labels);
                    const float yHigh = b + h * .2f;
                    segment(x0, centerY, a + w * .34f, centerY);
                    segment(a + w * .34f, centerY, a + w * .47f, b + h * .42f);
                    segment(a + w * .47f, b + h * .42f, a + w * .59f, yHigh);
                    segment(a + w * .59f, yHigh, x1, yHigh);
                } else if (it.id == "eq.lowShelf") {
                    solids.set(0x88f4f1e9);
                    segment(x0, centerY, x1, centerY);
                    solids.set(t.labels);
                    const float yHigh = b + h * .2f;
                    segment(x0, yHigh, a + w * .4f, yHigh);
                    segment(a + w * .4f, yHigh, a + w * .53f, b + h * .42f);
                    segment(a + w * .53f, b + h * .42f, a + w * .65f, centerY);
                    segment(a + w * .65f, centerY, x1, centerY);
                } else {
                    const float base = b + h * .87f;
                    const float peak = b + h * .12f;
                    solids.set(0x88f4f1e9);
                    segment(x0, base, x1, base);
                    // A broad bell sits beside a narrow bell to show the mid band's
                    // proportional-Q response as its gain moves away from zero.
                    solids.set(t.labels);
                    segment(a + w * .05f, base, a + w * .13f, b + h * .69f);
                    segment(a + w * .13f, b + h * .69f, a + w * .22f, b + h * .42f);
                    segment(a + w * .22f, b + h * .42f, a + w * .29f, peak);
                    segment(a + w * .29f, peak, a + w * .36f, b + h * .42f);
                    segment(a + w * .36f, b + h * .42f, a + w * .44f, b + h * .69f);
                    segment(a + w * .44f, b + h * .69f, a + w * .51f, base);
                    segment(a + w * .49f, base, a + w * .59f, b + h * .71f);
                    segment(a + w * .59f, b + h * .71f, a + w * .66f, b + h * .35f);
                    segment(a + w * .66f, b + h * .35f, a + w * .71f, peak);
                    segment(a + w * .71f, peak, a + w * .76f, b + h * .35f);
                    segment(a + w * .76f, b + h * .35f, a + w * .83f, b + h * .71f);
                    segment(a + w * .83f, b + h * .71f, a + w * .95f, base);
                }
            } else {
                // Side profiles of the cap seated in the bezel and standing above it.
                bool in = it.id == "switch.in";
                const float base = y + 1.35f, cap = base - (in ? 1.35f : 4.f);
                rect(a, base, w, .62f, t.labels);
                for (float end : {a, a + w - .62f})
                    rect(end, base - 1.45f, .62f, 1.62f, t.labels);
                rect(x - 2.2f, cap, 4.4f, .65f, t.labels);
                if (in)
                    rect(x - 2.2f, cap, 4.4f, 1.5f, t.labels);
                else
                    for (float end : {x - 2.2f, x + 1.55f})
                        rect(end, cap, .65f, base - cap, t.labels);
            }
            break;
        }
        case Part::Socket:
            image(it.skin, x, y, 1);
            if (workspace && socketMatchesAudition(it.id, audition)) {
                const bool xlr = it.skin == "out";
                halo(x, y, xlr ? 59.f : 43.f, alpha(0x19c6ff, .012f + .96f * pulse));
                auditionGlows.push_back({x, y, xlr});
            }
            break;
        case Part::Lamp:
            light(itemIdx, it.id, x, y, w);
            break;
        case Part::Pot: {
            float r = w * .5f;
            const bool aux = it.skin == "aux";
            bool master = x > l.master;
            const char* low = "−∞";
            const char* high = "+10";
            if (it.skin == "eq") {
                low = "−15";
                high = "+15";
            }
            if (it.id.ends_with(".freq")) {
                low = "100";
                high = "8k";
            }
            if (it.id.ends_with(".pan")) {
                low = "L";
                high = "R";
            }
            if (it.skin == "gain") {
                low = "0";
                high = "+72";
            }
            if (it.skin == "comp") {
                low = "0";
                high = "10";
            }
            const string& title = it.label == "BAL" &&
                                          readState(it.id.substr(0, it.id.find('.')) + ".mic") != 0.f
                                      ? panLegend
                                      : it.label;
            bool eq = it.skin == "freq" || it.skin == "eq";
            if (eq && !master) {
                const float start = a + r - p * t.knobX + 1.25f;
                const float space = x - start - 6.2f;
                ink(title, start + space * .5f, y - 8.65f, space, t.legend, 0, true);
            }
            if (it.skin == "freq") {
                static const auto directions = [] {
                    std::array<TickDirection, 5> values;
                    for (int j = 0; j < 5; ++j)
                        values[j] = tickDirection((j - 2) * .375f * std::numbers::pi_v<float>);
                    return values;
                }();
                for (size_t j = 0; j < directions.size(); ++j) {
                    const auto [dx, dy] = directions[j];
                    ink(frequencies[j], x + dx * 13.5f, y + dy * 12, 10, t.scale);
                }
            } else if (it.id == "fx.select" || it.id == "fx.value" || it.id == "room" ||
                       it.id == "phones") {
                ink(title, x, y + 13.3f, 33, t.legend, panel.contains(x, y) ? fxInk : t.labels);
            } else {
                if (!master && !eq)
                    ink(title, x - .339f * p, y - 8.65f, 11.5f, t.legend);
                if (z * t.scale >= 3.5f) {
                    ink(low, x - r - 1.8f, y + 7.35f, 7.3f, t.scale);
                    if (aux || it.skin == "forest")
                        ink(high, x + r + 4.36f, y + 1.25f, 6.8f, t.scale);
                    else
                        ink(high, x + r + 1.85f, y + 7.35f, 7.3f, t.scale);
                }
            }
            image(t.skins.at(it.skin), x, y, w / 15.3f,
                  int((v <= .5f ? v * 64 : 32 + (v - .5f) * 62) + .5f));
            break;
        }
        case Part::Button: {
            if (it.id.ends_with(".pfl") || it.id.ends_with(".afl")) {
                rect(a - .65f, b - .85f, w + 1.3f, h + 1.7f, 0xff1d1e22, .98f);
                rect(a - .58f, b + h + .55f, w + 1.16f, .23f, 0x70ffffff);
            }
            bool phantom = it.id.ends_with(".phantom"), mute = it.id.ends_with(".mute");
            unsigned hue = phantom || mute ? 0xff2310 : 0xffab25;
            float glow = stepGlow(itemGlow[itemIdx], v, true);
            if (glow > .001f) {
                rect(a - .85f, b - .9f, w + 1.7f, h + 1.8f, alpha(hue, .095f * glow), 1.85f);
                rect(a - .4f, b - .45f, w + .8f, h + .9f, alpha(hue, .24f * glow), 1.3f);
            }
            if (glow < .999f)
                image(phantom ? "phantomOff" : it.skin + "key", x, y);
            if (glow > .001f)
                image(phantom ? "phantomOn"
                      : mute  ? (it.skin == "wide" ? "muteLit" : "smallMuteLit")
                              : it.skin + "lit",
                      x, y, 1, 0, alpha(0xffffff, glow));
            const float face = y - (v ? .08f : .4f);
            const bool polarity = it.id.ends_with(".polarity");
            if (polarity || it.id.ends_with(".cut"))
                marksToPrint.push_back({x, face, polarity});
            else if (!it.label.empty()) {
                const bool compactLabel = it.label == "MONO" || (mute && it.skin.empty());
                const float fit = compactLabel ? w * .221f : w * 1.33f / float(it.label.size());
                const float fs = std::min(t.legend * 1.08f, fit);
                ink(it.label, x, face, w * .98f, fs, phantom && !v ? 0xfffff0e0 : buttonInk);
            }
            break;
        }
        case Part::Fader: {
            const bool mirror = it.id.ends_with(".right.level");
            for (size_t i = 0; i < marks.size(); i++) {
                float ty = b + (1 - positions[i]) * h;
                bool zero = positions[i] == unity;
                float tick = zero ? 4.5f : 3.65f;
                rect(x + (mirror ? 1.7f : -1.7f - tick), ty - .16f, tick, zero ? .54f : .29f, t.labels);
                ink(faderMarks[i], x + (mirror ? 9.2f : -9.2f), ty, 6.85f, t.scale * 1.13f);
            }
            rect(x - 1.47f, b - 1.18f, 2.94f, h + 2.76f, 0x68eae9df, 1.47f);
            rect(x - 1.46f, b - 1.52f, 2.92f, h + 2.92f, 0xff0a0908, 1.46f);
            rect(x - .84f, b - 1, .95f, h + 2, 0xff161514, .45f);
            rect(x + .9f, b + .12f, .22f, h - .24f, 0x80454746, .11f);
            rect(x - 1.74f, b + .12f, .23f, h - .24f, 0x91000000, .115f);
            image(t.skins.at(it.skin), x, b + h * (1 - v));
            break;
        }
        case Part::Slider: {
            rect(x - 3.45f, b - 5.75f, 6.9f, h + 11.9f, 0xff797779, 1.2f);
            rect(x - geqSlotWidth / 2, b - geqOverhang, geqSlotWidth, h + 2 * geqOverhang - .3f,
                 0xff0b0c0d, 1);
            rect(x - .7f, b - 4, 1.4f, h + 8, 0xff1a1b1d, .4f);
            for (int j = 0; j <= 6; j++)
                rect(x - 4.5f, b + h * j / 6, 1.27f, j == 3 ? .63f : .23f, t.labels);
            image("slider", x, b + h * (1 - v));
            break;
        }
        case Part::Display: {
            rect(a - .5f, b - .4f, w + 1, h + 1, 0xff616162, 1.3f);
            rect(a, b, w, h, 0xff08080a, 1.1f);
            c.setColor(visage::Brush::vertical(0xff341d21, 0xff120a0e));
            c.roundedRectangle((a + .95f - left) * z, (b + .9f - top) * z, (w - 1.9f) * z, (h - 1.8f) * z,
                               .6f * z);
            // Segment order runs clockwise from the top, then across the middle.
            constexpr unsigned masks[]{0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
            constexpr float bars[][4] = {{-1.72f, -4, 1.72f, -4},     {2.2f, -3.45f, 2.2f, -.55f},
                                         {2.2f, .55f, 2.2f, 3.45f},   {-1.72f, 4, 1.72f, 4},
                                         {-2.2f, .55f, -2.2f, 3.45f}, {-2.2f, -3.45f, -2.2f, -.55f},
                                         {-1.72f, 0, 1.72f, 0}};
            int program = kit.spec.program(readState("fx.select")) + 1;
            const float scale = std::min(w / 22, h / 14);
            for (int i : {0, 1}) {
                unsigned mask = masks[i ? program % 10 : program / 10];
                float cx = x + (i ? 3.7f : -3.7f) * scale;
                halo(cx, y, 15 * scale, 0x30ff1b0c);
                for (int j = 0; j < 7; ++j) {
                    auto [x1, y1, x2, y2] = bars[j];
                    auto stroke = [&](float thickness, unsigned color) {
                        solids.set(color);
                        c.segment((cx + (x1 - y1 * .07f) * scale - left) * z, (y + y1 * scale - top) * z,
                                  (cx + (x2 - y2 * .07f) * scale - left) * z, (y + y2 * scale - top) * z,
                                  thickness * scale * z, true);
                    };
                    if (mask & (1u << j)) {
                        stroke(1.65f, 0x49ff1510);
                        stroke(.95f, 0xffff3020);
                        stroke(.42f, 0xffff8260);
                    } else
                        stroke(.84f, 0xff412225);
                }
            }
            break;
        }
        case Part::Meter: {
            auto glass = [&](float inset, unsigned upper, unsigned lower) {
                c.setColor(visage::Brush::vertical(upper, lower));
                c.roundedRectangle((a + inset - left) * z, (b + inset - top) * z, (w - 2 * inset) * z,
                                   (h - 2 * inset) * z, 1.9f * z);
            };
            glass(0, 0xff131416, 0xff78797a);
            glass(.45f, 0xff07080a, 0xff121316);
            glass(1.6f, 0xff292d30, 0xff101214);
            rect(a + 2.4f, b + 1.85f, w - 4.8f, .19f, 0x49e7f4ff);
            ink("dB", x, b + 6.6f, 12, 3.05f);
            constexpr float offset = 14.5f;
            for (int sideIndex : {-1, 1}) {
                const string id = sideIndex < 0 ? "L" : "R";
                const size_t sIdx = sideIndex < 0 ? 0u : 1u;
                const float cx = x + offset * sideIndex;
                ink(id, cx, b + 6.6f, 10, 4);
                rect(cx - 7.46f, b + 10.4f, 14.92f, 68.4f, 0xff060709, .85f);
                const auto lampIt = s.lamps.find(id);
                const float lampVal = lampIt != s.lamps.end() ? lampIt->second : 0.f;
                const int dark = int(meterDb.size()) - meterSegments(lampVal);
                for (int j = 0; j < int(meterDb.size()); ++j) {
                    const float yy = b + 13.8f + j * 5.58f;
                    if (sideIndex < 0)
                        ink(meterMarks[j], x, yy, 12, 3.3f);
                    const float live = stepGlow(meterGlow[sIdx][size_t(j)], j >= dark ? 1.f : 0.f);
                    const bool held = meterHold.segment(sIdx) == int(meterDb.size()) - j;
                    const float glow = held ? 1.f : live;
                    const bool red = meterDb[j] >= 15, amber = meterDb[j] >= 3;
                    if (glow < .999f)
                        sprite("meterOff", cx, yy, 1, 0, 0xffffffff);
                    if (glow > .001f) {
                        unsigned col = red ? 0xff2613 : amber ? 0xffa212 : 0x48f854;
                        sprite(red     ? "meterRed"
                               : amber ? "meterAmber"
                                       : "meterGreen",
                               cx, yy, 1, 0, alpha(0xffffff, glow));
                        for (float dx : {-3.6f, 0.f, 3.6f})
                            halo(cx + dx, yy, 13.f, alpha(col, .34f * glow));
                    }
                }
            }
            const auto mixColor = [](unsigned from, unsigned to, float amount) {
                auto channel = [amount](unsigned a, unsigned b) {
                    return unsigned(std::lerp(float(a), float(b), amount) + .5f);
                };
                return 0xff000000u | (channel((from >> 16) & 0xff, (to >> 16) & 0xff) << 16) |
                       (channel((from >> 8) & 0xff, (to >> 8) & 0xff) << 8) |
                       channel(from & 0xff, to & 0xff);
            };
            for (int i : {0, 1}) {
                bool active = i ? !s.listening && s.afl : s.listening;
                float center = x + (i ? 1 : -1) * w * .232f;
                float glow = stepGlow(listenGlow[size_t(i)], active ? 1.f : 0.f);
                const float statusW = w * .42f, statusX = center - statusW * .5f;
                const float statusY = b + h - 13.f;
                if (glow > .001f)
                    halo(center, statusY + 4.f, statusW * 1.12f, alpha(0xffa344, .2f * glow));
                rect(statusX, statusY, statusW, 8, 0xff07080a, .84f);
                rect(statusX + .5f, statusY + .5f, statusW - 1, 7, 0xff27282a, .52f);
                rect(statusX + .5f, statusY + .5f, statusW - 1, 7,
                     alpha(0xff9a3d16, .28f * glow), .52f);
                const unsigned edge = mixColor(0xff505255, 0xffffa947, glow);
                rect(statusX + .75f, statusY + .4f, statusW - 1.5f, .32f, edge, .16f);
                rect(statusX + .75f, statusY + 7.25f, statusW - 1.5f, .32f, edge, .16f);
                rect(statusX + .45f, statusY + 1.f, .32f, 6.f, edge, .16f);
                rect(statusX + statusW - .77f, statusY + 1.f, .32f, 6.f, edge, .16f);
                ink(i ? "AFL ACTIVE" : "PFL ACTIVE", center, b + h - 9, w * .405f, 3.7f,
                    mixColor(0xff999a99, 0xffffc56e, glow));
            }
            break;
        }
        }
    }
    const auto* redLed = images.at("redLed").get();
    for (const auto& i : sprites) {
        sheetSprite(*i.sheet, i.x, i.y, i.scale, i.frame, i.tint);
        if (i.sheet == redLed)
            halo(i.x, i.y - .16f, 7.f * i.scale, alpha(0xffebbc, .86f * (i.tint >> 24) / 255));
    }
    for (const auto& g : auditionGlows) {
        const float cx = (g.x - left) * z, cy = (g.y - top) * z;
        const float outerD = (g.xlr ? 25.6f : 16.8f) * z;
        const float innerD = (g.xlr ? 21.2f : 12.6f) * z;
        solids.set(alpha(0x38cbff, .012f + .78f * pulse));
        c.ring(cx - outerD * .5f, cy - outerD * .5f, outerD,
               std::max(2.8f, (g.xlr ? 3.9f : 3.4f) * z));
        solids.set(alpha(0xc4f5ff, .018f + .98f * pulse));
        c.ring(cx - innerD * .5f, cy - innerD * .5f, innerD,
               std::max(1.3f, (g.xlr ? 1.1f : 1.f) * z));
    }
    // Match the label ink, stem width and moving face of neighboring switches.
    solids.set(buttonInk);
    const float stroke = std::max(.62f, .103f * t.legend * z);
    for (const auto& mark : marksToPrint) {
        const float x = (mark.x - left) * z, y = (mark.y - top) * z;
        if (mark.polarity) {
            c.ring(x - 1.72f * z, y - 1.72f * z, 3.44f * z, stroke);
            c.segment(x - 1.62f * z, y + 1.85f * z, x + 1.62f * z, y - 1.85f * z, stroke, true);
        } else {
            c.segment(x - 2.85f * z, y + 1.31f * z, x - 1.25f * z, y - 1.2f * z, stroke, true);
            c.segment(x - 1.25f * z, y - 1.2f * z, x + 2.85f * z, y - 1.2f * z, stroke, true);
        }
    }
    // Legends occupy disjoint locations. Group by face and size for glyph submission.
    std::sort(letters.begin(), letters.end(), [](const Legend& a, const Legend& b) {
        if ((a.color == 0xff222127) != (b.color == 0xff222127))
            return a.color == 0xff222127;
        return a.size < b.size;
    });
    for (const auto& i : letters) {
        const float w = i.w * z, size = i.size * z;
        if (i.str.empty() || size < 2.3f || w <= 0)
            continue;
        const float x = (i.x - left) * z, y = (i.y - top) * z;
        const int key = std::max(3, int(std::round(size)));
        const bool tape = i.color == 0xff222127;
        if (tape || (i.alignLeft && key > 3 && i.str.size() >= 8)) {
            label(c, i.str, x, y, w, size, i.color, tape, i.alignLeft);
            continue;
        }
        auto& runs = legendText[key][i.alignLeft];
        auto text = runs.find(i.str);
        if (text == runs.end())
            text = runs.try_emplace(i.str, visage::String(i.str), fontAt(key, false, false),
                                    i.alignLeft ? visage::Font::kLeft : visage::Font::kCenter).first;
        solids.set(i.color);
        c.text(&text->second, x - w * .5f, y - key, w, float(2 * key));
    }
    c.batchInDrawOrder(false);
}
} // namespace lab
