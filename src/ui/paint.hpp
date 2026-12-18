// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/console.hpp"
#include <visage/app.h>
#include <memory>

namespace lab {
using Canvas = visage::Canvas;
struct Tile {
    int size;
    std::vector<unsigned char> rgba;
    Tile smaller() const;
};
struct Sheet {
    Asset asset;
    fs::file_time_type stamp;
    std::vector<std::vector<Tile>> cells;
    explicit Sheet(const Asset& a);
};
struct Paint {
    bool workspace = false, grid = true;
    AuditionTarget audition{AuditionBus::Main, AuditionLegs::Stereo};
    std::map<string, std::shared_ptr<Sheet>, std::less<>> images;
    std::vector<std::shared_ptr<Sheet>> retired;
    std::vector<unsigned char> font, marker, fallbackMarker;
    std::map<int, visage::Font> fonts, hand, fallbackHand;
    std::map<int, std::array<std::map<string, visage::Text, std::less<>>, 2>> legendText;
    float legendZoom = -1.f;
    visage::Svg wordmark, fxBrand, appIcon;
    std::vector<float> itemGlow, peakGlow;
    std::array<std::array<float, 12>, 2> meterGlow{};
    MeterHold meterHold;
    std::array<float, 2> listenGlow{};
    size_t cachedItemCount = 0;
    double lastLight = -1;
    struct Legend {
        string str;
        float x, y, w, size;
        unsigned color;
        bool alignLeft;
    };
    struct SpriteCmd {
        const Sheet* sheet;
        float x, y, scale;
        int frame;
        unsigned tint;
    };
    struct ButtonMark {
        float x, y;
        bool polarity;
    };
    struct AuditionGlow {
        float x, y;
        bool xlr;
    };
    std::vector<ButtonMark> marksScratch;
    std::vector<AuditionGlow> glowsScratch;
    std::vector<Legend> lettersScratch;
    std::vector<SpriteCmd> spritesScratch;
    std::map<string, string> names;
    string editing, draft;
    void load(const Kit&, bool force);
    float labelWidth(Canvas& c, const std::u32string& text, int size) {
        return fontAt(size, false, false).withDpiScale(c.dpiScale()).stringWidth(text);
    }
    static void glass(Canvas&, Rect, float scale, float radius);
    void label(Canvas&, const string&, float x, float y, float w, float fs, unsigned color,
               bool tape = false, bool alignLeft = false, bool fit = false);
    void sprite(Canvas&, const string&, float x, float y, float scale, int frame = 0,
                unsigned tint = 0xffffffff);
    void drawAuditionOverlay(Canvas&, float width, float height, const string& deviceName,
                             const string& portName, const string& source, AuditionTarget target);
    void draw(Canvas&, float width, float height, const Camera&, const Kit&, const Layout&, const Values&,
              const Snapshot&, double time);

  private:
    visage::Font& fontAt(int size, bool tape, bool fallback);
};
} // namespace lab
