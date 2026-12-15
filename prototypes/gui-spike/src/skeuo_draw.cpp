// SPDX-License-Identifier: GPL-3.0-or-later
#include "skeuo_draw.hpp"

#include <algorithm>
#include <cmath>

namespace consolelab::spike::skeuo {

namespace {
constexpr float kKnobStartRad = 2.35619449f;  // 7 o'clock
constexpr float kKnobSweepRad = 4.71238898f;  // 270 deg travel
} // namespace

void drawStudioBackdrop(visage::Canvas& canvas, float w, float h, float camX, float camY, float zoom) {
  canvas.setBrush(visage::Brush::vertical(
      visage::Color::fromARGB(0xff13161b),
      visage::Color::fromARGB(0xff0b0d11)));
  canvas.fill(0.0f, 0.0f, w, h);

  canvas.setBrush(visage::Brush::radial(
      visage::Color(0.06f, 0.40f, 0.46f, 0.56f),
      visage::Color(0.0f, 0.05f, 0.06f, 0.08f),
      visage::Point(w * 0.48f, h * 0.24f), std::max(w, h) * 0.85f));
  canvas.fill(0.0f, 0.0f, w, h);

  const float spacing = 80.0f * zoom;
  if (spacing >= 18.0f) {
    const float originX = w * 0.5f - camX * zoom;
    const float originY = h * 0.5f - camY * zoom;
    float startX = std::fmod(originX, spacing);
    if (startX < 0.0f) startX += spacing;
    float startY = std::fmod(originY, spacing);
    if (startY < 0.0f) startY += spacing;

    canvas.setColor(0x11ffffff);
    for (float gy = startY; gy < h; gy += spacing) {
      for (float gx = startX; gx < w; gx += spacing)
        canvas.circle(gx - 0.8f, gy - 0.8f, 1.6f);
    }
  }
}

void drawCyclesPanelSurface(visage::Canvas& canvas, const MipSprite& sprite,
                            float x, float y, float w, float h, uint32_t tint) {
  if (!sprite.valid()) {
    canvas.setColor(tint);
    canvas.rectangle(x, y, w, h);
    return;
  }
  const auto& lvl = sprite.mips[0];
  canvas.setColor(tint);
  canvas.imageSubRect(lvl.image, x, y, w, h, 0.01f, 0.01f, 0.99f, 0.99f);
}

void drawWalnutWoodCheek(visage::Canvas& canvas, SpikeAssets& assets,
                         float x, float y, float w, float h, float zoom) {
  canvas.setColor(0xb0020305);
  canvas.roundedRectangleShadow(x + 4.0f * zoom, y + 9.0f * zoom, w, h,
                                std::max(1.5f, 3.5f * zoom), std::max(8.0f, 18.0f * zoom));

  if (assets.cycles().panelWalnut.valid()) {
    const auto& lvl = assets.cycles().panelWalnut.mips[0];
    canvas.setColor(0xffffffff);
    canvas.imageSubRect(lvl.image, x, y, w, h, 0.02f, 0.02f, 0.98f, 0.98f);
  }
  else {
    canvas.setColor(0xffffffff);
    canvas.shader(assets.shaders().walnutWood.get(), x, y, w, h);
  }
}

void drawReverbFaceplate(visage::Canvas& canvas, SpikeAssets& assets,
                         float x, float y, float w, float h, float zoom,
                         uint32_t baseColor) {
  canvas.setColor(0xb0020305);
  canvas.roundedRectangleShadow(x + 5.0f * zoom, y + 10.0f * zoom, w, h,
                                std::max(2.0f, 4.0f * zoom), std::max(10.0f, 20.0f * zoom));

  if (assets.cycles().panelReverbCobalt.valid()) {
    const auto& lvl = assets.cycles().panelReverbCobalt.mips[0];
    canvas.setColor(baseColor);
    canvas.imageSubRect(lvl.image, x, y, w, h, 0.01f, 0.01f, 0.99f, 0.99f);
  }
  else {
    canvas.setColor(baseColor);
    canvas.shader(assets.shaders().reverbBrushedBlue.get(), x, y, w, h);
  }
}

void drawSilkscreenText(visage::Canvas& canvas, SpikeAssets& assets,
                        const std::string& text, float x, float y, float w, float h,
                        float fontPx, uint32_t argb,
                        visage::Font::Justification justify,
                        bool semibold, bool mono) {
  // True physical screen-print behavior: strictly world-locked, NEVER balloons when zooming out!
  if (text.empty() || fontPx < 1.8f)
    return;
  const float fade = std::clamp((fontPx - 1.8f) / 1.1f, 0.0f, 1.0f);
  const visage::Color base = visage::Color::fromARGB(argb);
  canvas.setColor(base.withAlpha(base.alpha() * fade));
  const visage::Font& font = mono ? assets.mono(fontPx)
                                  : (semibold ? assets.uiSemibold(fontPx) : assets.uiRegular(fontPx));
  canvas.text(text, font, justify, x, y, w, h);
}

void drawXlrSocket(visage::Canvas& canvas, SpikeAssets& assets,
                   float cx, float cy, float diameter,
                   bool isMale, bool hovered, bool patched) {
  const auto& spr = isMale ? assets.cycles().xlrMale : assets.cycles().xlrFemale;
  if (spr.valid()) {
    // Viewport in render_cycles_kit.py is 26.0mm around 21.0mm physical XLR flange (ratio 1.238)
    const float quad = diameter * (26.0f / 21.0f);
    const auto& lvl = spr.selectForCellSize(quad);
    canvas.setColor(0xffffffff);
    canvas.imageSubRect(lvl.image, cx - quad * 0.5f, cy - quad * 0.5f, quad, quad);
    if (hovered || patched) {
      canvas.setColor(hovered ? 0xcc38bdf8 : 0xaaef9c24);
      canvas.ring(cx - diameter * 0.52f, cy - diameter * 0.52f, diameter * 1.04f,
                  std::max(1.2f, diameter * 0.055f));
    }
    return;
  }

  uint32_t argb = hovered ? (isMale ? 0xe038bdf8 : 0x9038bdf8)
                : (patched ? (isMale ? 0xd8f59e0b : 0x88f59e0b)
                           : (isMale ? 0x38ffffff : 0x04000000));
  canvas.setColor(argb);
  canvas.shader(assets.shaders().xlrPbr.get(),
                cx - diameter * 0.5f, cy - diameter * 0.5f, diameter, diameter);
}

void drawTrsSocket(visage::Canvas& canvas, SpikeAssets& assets,
                   float cx, float cy, float diameter, bool hovered, bool patched) {
  const auto& spr = assets.cycles().trsJack;
  if (spr.valid()) {
    // Viewport is 18.5mm around 12.6mm hex nut (ratio 1.468)
    const float quad = diameter * (18.5f / 12.6f);
    const auto& lvl = spr.selectForCellSize(quad);
    canvas.setColor(0xffffffff);
    canvas.imageSubRect(lvl.image, cx - quad * 0.5f, cy - quad * 0.5f, quad, quad);
    if (hovered || patched) {
      canvas.setColor(hovered ? 0xcc38bdf8 : 0xaa22c55e);
      canvas.ring(cx - diameter * 0.54f, cy - diameter * 0.54f, diameter * 1.08f,
                  std::max(1.1f, diameter * 0.07f));
    }
    return;
  }

  const uint32_t accent = hovered ? 0xff38bdf8 : (patched ? 0xcc22c55e : 0x00000000);
  canvas.setColor(accent);
  canvas.shader(assets.shaders().trsPbr.get(),
                cx - diameter * 0.5f, cy - diameter * 0.5f, diameter, diameter);
}

void drawRcaSocket(visage::Canvas& canvas, float cx, float cy, float diameter,
                   bool isRed, bool hovered, bool patched) {
  const float r = diameter * 0.5f;
  canvas.setColor(0x88000000);
  canvas.circle(cx - r + 0.8f, cy - r + 1.0f, diameter);
  canvas.setColor(hovered ? 0xff38bdf8 : (patched ? 0xff22c55e : 0xff8e96a2));
  canvas.circle(cx - r, cy - r, diameter);
  canvas.setColor(isRed ? 0xffc83036 : 0xffdde2e8);
  canvas.circle(cx - r * 0.78f, cy - r * 0.78f, diameter * 0.78f);
  canvas.setColor(0xffadb6c2);
  canvas.circle(cx - r * 0.54f, cy - r * 0.54f, diameter * 0.54f);
  canvas.setColor(0xff090b0e);
  canvas.circle(cx - r * 0.34f, cy - r * 0.34f, diameter * 0.34f);
}

void drawScrewHead(visage::Canvas& canvas, float cx, float cy, float diameter) {
  if (diameter < 2.2f)
    return;
  const float r = diameter * 0.5f;
  canvas.setColor(0xff0d1014);
  canvas.circle(cx - r * 1.15f, cy - r * 1.15f, diameter * 1.15f);
  canvas.setBrush(visage::Brush::vertical(
      visage::Color::fromARGB(0xff4a515c),
      visage::Color::fromARGB(0xff1e2228)));
  canvas.circle(cx - r, cy - r, diameter);
  canvas.setColor(0xff090b0e);
  const float arm = r * 0.58f;
  const float stroke = std::max(0.7f, diameter * 0.16f);
  canvas.segment(cx - arm, cy, cx + arm, cy, stroke, false);
  canvas.segment(cx, cy - arm, cx, cy + arm, stroke, false);
}

void drawCyclesLed(visage::Canvas& canvas, SpikeAssets& assets,
                   float cx, float cy, float lensDiameterPx,
                   LedColor color, float litIntensity01) {
  const float clamped = std::clamp(litIntensity01, 0.0f, 1.0f);
  const bool lit = (clamped >= 0.12f);
  const size_t cIdx = static_cast<size_t>(color);

  // Real physical colored optical bloom spilling softly onto the brushed gunmetal behind the bezel!
  if (lit) {
    const uint32_t bloomRgb = (color == LedColor::Green) ? 0x0024e866u
                            : (color == LedColor::Red ? 0x00ff2c2cu : 0x00ffa41cu);
    const float haloR = std::max(4.5f, lensDiameterPx * 1.85f);
    const visage::Color glowC = visage::Color::fromARGB(0xff000000u | bloomRgb);
    canvas.setBrush(visage::Brush::radial(
        glowC.withAlpha(0.46f * clamped),
        glowC.withAlpha(0.0f),
        visage::Point(cx, cy), haloR));
    canvas.circle(cx - haloR, cy - haloR, haloR * 2.0f);
  }

  const auto& spr = lit ? assets.cycles().ledOn[cIdx] : assets.cycles().ledOff[cIdx];
  if (spr.valid()) {
    // Render viewport is 2.3x lens diameter (includes anodized bezel + Cycles shadow catcher)
    const float quad = std::max(5.0f, lensDiameterPx * 2.3f);
    const auto& lvl = spr.selectForCellSize(quad);
    canvas.setColor(0xffffffff);
    canvas.imageSubRect(lvl.image, cx - quad * 0.5f, cy - quad * 0.5f, quad, quad);
    return;
  }

  const uint32_t fallbackRgb = (color == LedColor::Green) ? 0xff24e866u
                             : (color == LedColor::Red ? 0xffff2c2cu : 0xffffa620u);
  const float alphaEnc = lit ? (0.30f + 0.70f * clamped) : 0.12f;
  const uint32_t alphaByte = static_cast<uint32_t>(std::clamp(alphaEnc * 255.0f, 1.0f, 255.0f)) << 24u;
  const float quad = std::max(5.0f, lensDiameterPx * 2.65f);
  canvas.setColor(alphaByte | (fallbackRgb & 0x00ffffffu));
  canvas.shader(assets.shaders().ledPbr.get(), cx - quad * 0.5f, cy - quad * 0.5f, quad, quad);
}

void drawHardwareSwitch(visage::Canvas& canvas, SpikeAssets& assets,
                        float x, float y, float w, float h,
                        bool pressed, bool isWideRec, bool hovered) {
  const auto& spr = isWideRec
      ? (pressed ? assets.cycles().switchRecLit : assets.cycles().switchRecUp)
      : (pressed ? assets.cycles().switchDown   : assets.cycles().switchUp);

  if (spr.valid()) {
    // Warm red backlight halo around lit REC switch
    if (isWideRec && pressed) {
      const float cx = x + w * 0.5f;
      const float cy = y + h * 0.5f;
      const float hr = std::max(w, h) * 1.15f;
      canvas.setBrush(visage::Brush::radial(
          visage::Color::fromARGB(0x4cff2820),
          visage::Color::fromARGB(0x00ff2820),
          visage::Point(cx, cy), hr));
      canvas.circle(cx - hr, cy - hr, hr * 2.0f);
    }

    // Viewport in render_cycles_kit.py is max(w, h) * 1.95 square around physical switch
    const float quad = std::max(w, h) * 1.95f;
    const float cx = x + w * 0.5f;
    const float cy = y + h * 0.5f;
    const auto& lvl = spr.selectForCellSize(quad);
    canvas.setColor(hovered ? 0xffffffff : 0xf4ffffff);
    canvas.imageSubRect(lvl.image, cx - quad * 0.5f, cy - quad * 0.5f, quad, quad);
    if (hovered) {
      canvas.setColor(0x6638bdf8);
      canvas.roundedRectangleBorder(x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, 1.5f, 0.9f);
    }
    return;
  }

  const uint32_t rgb = (isWideRec && pressed) ? 0xffee3838u : 0xffcfd5dcu;
  const float a = pressed ? (isWideRec ? 0.36f : 0.64f) : 0.96f;
  canvas.setColor(visage::Color::fromARGB(rgb).withAlpha(a));
  canvas.shader(assets.shaders().switchPbr.get(), x, y, w, h);
}

void drawCyclesKnob(visage::Canvas& canvas, SpikeAssets& assets,
                    float cx, float cy, float diameter, float normalizedVal,
                    KnobStyle style, bool bipolarTicks, bool hovered) {
  const float clamped = std::clamp(normalizedVal, 0.0f, 1.0f);
  const float r = diameter * 0.5f;

  // 1. Crisp vector radial silkscreen scale ticks printed directly onto the gunmetal panel
  //    (drawn BEFORE the Cycles knob so the real Cycles shadow softly falls OVER the ticks!)
  if (diameter > 8.0f) {
    constexpr int kTicks = 11;
    const float innerR = r * 0.92f;
    const float outerR = r * 1.14f;
    const float stroke = std::max(0.55f, diameter * 0.026f);
    for (int i = 0; i < kTicks; ++i) {
      const float t = static_cast<float>(i) / static_cast<float>(kTicks - 1);
      const float a = kKnobStartRad + t * kKnobSweepRad;
      const float ca = std::cos(a);
      const float sa = std::sin(a);
      const bool major = (i == 0 || i == kTicks - 1 || (bipolarTicks && i == 5));
      canvas.setColor(major ? 0xffe2e8f0 : 0x99cbd5e1);
      canvas.segment(cx + ca * innerR, cy + sa * innerR,
                     cx + ca * (major ? outerR * 1.06f : outerR),
                     cy + sa * (major ? outerR * 1.06f : outerR),
                     major ? stroke * 1.35f : stroke, true);
    }
  }

  // 2. Real 64-frame 256px Blender Cycles Cylindrical Studio Knob + Shadow Catcher Alpha!
  const auto& atlas = assets.cycles().knobs64[static_cast<size_t>(style)];
  if (atlas.valid()) {
    // Cell viewport is 28.0mm around 16.2mm physical knob flange (ratio 1.7284)
    const float quad = diameter * (28.0f / 16.2f);
    const auto& lvl = atlas.selectForCellSize(quad, 8);
    const int frame = std::clamp(static_cast<int>(std::lround(clamped * 63.0f)), 0, 63);
    const int row = frame / 8;
    const int col = frame % 8;

    // Half-texel inset prevents any bilinear bleed between neighboring 8x8 atlas cells
    const float padU = 0.75f / static_cast<float>(lvl.w);
    const float padV = 0.75f / static_cast<float>(lvl.h);
    const float u0 = static_cast<float>(col) * 0.125f + padU;
    const float v0 = static_cast<float>(row) * 0.125f + padV;
    const float u1 = static_cast<float>(col + 1) * 0.125f - padU;
    const float v1 = static_cast<float>(row + 1) * 0.125f - padV;

    canvas.setColor(0xffffffff);
    canvas.imageSubRect(lvl.image, cx - quad * 0.5f, cy - quad * 0.5f, quad, quad, u0, v0, u1, v1);

    if (hovered) {
      canvas.setColor(0x9938bdf8);
      canvas.ring(cx - r * 1.04f, cy - r * 1.04f, r * 2.08f, std::max(1.0f, diameter * 0.055f));
    }
    return;
  }

  // Fallback if Cycles assets absent
  canvas.setColor(0xffc83036);
  canvas.shader(assets.shaders().knobPbr.get(), cx - r, cy - r, diameter, diameter);
}

void drawSlideModeSwitch(visage::Canvas& canvas, float x, float y, float w, float h,
                         int modeIndex, bool hovered) {
  const float r = std::max(0.9f, h * 0.22f);
  canvas.setColor(0xff0b0d11);
  canvas.roundedRectangle(x, y, w, h, r);
  canvas.setColor(hovered ? 0x8838bdf8 : 0x44000000);
  canvas.roundedRectangleBorder(x, y, w, h, r, 0.8f);

  const float thumbW = w * 0.34f;
  const float pad = std::max(0.8f, h * 0.14f);
  const float travel = std::max(0.0f, w - thumbW - pad * 2.0f);
  const float thumbX = x + pad + travel * (static_cast<float>(std::clamp(modeIndex, 0, 2)) * 0.5f);
  const float thumbH = std::max(1.5f, h - pad * 2.0f);

  canvas.setBrush(visage::Brush::vertical(
      visage::Color::fromARGB(0xff464d58),
      visage::Color::fromARGB(0xff1b1f26)));
  canvas.roundedRectangle(thumbX, y + pad, thumbW, thumbH, std::max(0.6f, r * 0.65f));

  canvas.setColor(0x88cbd5e1);
  canvas.segment(thumbX + thumbW * 0.5f, y + pad + 0.6f,
                 thumbX + thumbW * 0.5f, y + pad + thumbH - 0.6f,
                 std::max(0.6f, w * 0.04f), false);
}

void drawStudioFader(visage::Canvas& canvas, SpikeAssets& assets,
                     float slotCenterX, float slotTopY, float slotH,
                     float pxPerMm, float normalizedVal,
                     FaderStyle style, bool drawDbNumbers, bool hovered) {
  const float clamped = std::clamp(normalizedVal, 0.0f, 1.0f);
  const float slotW = std::max(1.6f, 2.2f * pxPerMm);

  // Crisp white silkscreen dB ladder flanking the 100mm slot
  struct DbTick { float frac; const char* txt; bool major; bool unity; };
  const DbTick ticks[] = {
    { 0.00f, "10", true,  false },
    { 0.07f, "",   false, false },
    { 0.14f, "5",  true,  false },
    { 0.20f, "",   false, false },
    { 0.26f, "0",  true,  true  },
    { 0.33f, "",   false, false },
    { 0.40f, "5",  true,  false },
    { 0.47f, "",   false, false },
    { 0.54f, "10", true,  false },
    { 0.62f, "",   false, false },
    { 0.70f, "20", true,  false },
    { 0.79f, "30", true,  false },
    { 0.87f, "40", true,  false },
    { 0.94f, "60", false, false },
    { 1.00f, "oo", true,  false },
  };

  const float innerGap = 1.9f * pxPerMm;
  for (const auto& t : ticks) {
    const float ty = slotTopY + t.frac * slotH;
    const float lenL = (t.unity ? 3.8f : (t.major ? 2.8f : 1.7f)) * pxPerMm;
    const float lenR = (t.unity ? 3.2f : (t.major ? 2.3f : 1.5f)) * pxPerMm;
    const float stroke = std::max(0.55f, (t.unity ? 0.56f : (t.major ? 0.36f : 0.26f)) * pxPerMm);
    canvas.setColor(t.unity ? 0xffffffff : (t.major ? 0xd0e2e8f0 : 0x70cbd5e1));
    canvas.segment(slotCenterX - innerGap - lenL, ty, slotCenterX - innerGap, ty, stroke, false);
    canvas.segment(slotCenterX + innerGap, ty, slotCenterX + innerGap + lenR, ty, stroke, false);

    if (drawDbNumbers && t.txt[0] != '\0') {
      const float fs = 1.75f * pxPerMm;
      drawSilkscreenText(canvas, assets, t.txt,
                         slotCenterX + innerGap + lenR + 0.6f * pxPerMm,
                         ty - fs * 0.60f,
                         5.5f * pxPerMm, fs * 1.25f,
                         fs, t.unity ? 0xffffffff : 0xffcbd5e1,
                         visage::Font::kLeft, t.unity, false);
    }
  }

  // Deep recessed matte-black dust-shield felt fader slot + subtle beveled metal edge
  canvas.setColor(0xff050608);
  canvas.roundedRectangle(slotCenterX - slotW * 0.5f, slotTopY - 1.6f * pxPerMm,
                          slotW, slotH + 3.2f * pxPerMm, std::max(0.8f, 0.8f * pxPerMm));
  canvas.setColor(0x22ffffff);
  canvas.segment(slotCenterX + slotW * 0.5f + 0.4f, slotTopY,
                 slotCenterX + slotW * 0.5f + 0.4f, slotTopY + slotH, 0.65f, false);

  // Real Cycles-Raytraced Ridged 100mm Studio Saddle Fader Cap!
  const float capCenterY = slotTopY + (1.0f - clamped) * slotH;
  const auto& spr = assets.cycles().faders[static_cast<size_t>(style)];
  if (spr.valid()) {
    // Viewport in render_cycles_kit.py is 19.0 mm W x 38.0 mm H around 11.2 x 23.4 mm ridged cap
    const float qw = 19.0f * pxPerMm;
    const float qh = 38.0f * pxPerMm;
    const auto& lvl = spr.selectForCellSize(qh);
    canvas.setColor(0xffffffff);
    canvas.imageSubRect(lvl.image, slotCenterX - qw * 0.5f, capCenterY - qh * 0.5f, qw, qh);

    if (hovered) {
      const float bw = 11.8f * pxPerMm;
      const float bh = 24.0f * pxPerMm;
      canvas.setColor(0x8838bdf8);
      canvas.roundedRectangleBorder(slotCenterX - bw * 0.5f, capCenterY - bh * 0.5f,
                                    bw, bh, std::max(1.5f, 1.5f * pxPerMm), 1.0f);
    }
    return;
  }

  const float capW = 11.2f * pxPerMm;
  const float capH = 23.4f * pxPerMm;
  canvas.setColor(0xffeceef0);
  canvas.shader(assets.shaders().faderPbr.get(),
                slotCenterX - capW * 0.5f, capCenterY - capH * 0.5f, capW, capH);
}

void drawLedBarMeter(visage::Canvas& canvas, float x, float y, float w, float h,
                     float level01, int numSegments, bool horizontal) {
  const float clamped = std::clamp(level01, 0.0f, 1.0f);
  canvas.setColor(0xff07090d);
  canvas.roundedRectangle(x, y, w, h, 1.6f);

  const float pad = std::max(1.0f, std::min(w, h) * 0.14f);
  const float gap = std::max(1.0f, (horizontal ? w : h) / static_cast<float>(numSegments) * 0.24f);

  for (int i = 0; i < numSegments; ++i) {
    const float frac = static_cast<float>(i + 1) / static_cast<float>(numSegments);
    const bool lit = clamped >= (frac - 0.045f);

    float sx = 0.0f, sy = 0.0f, sw = 0.0f, sh = 0.0f;
    if (!horizontal) {
      sh = (h - pad * 2.0f - gap * static_cast<float>(numSegments - 1)) /
           static_cast<float>(numSegments);
      sw = std::max(1.5f, w - pad * 2.0f);
      sx = x + pad;
      sy = y + h - pad - static_cast<float>(i + 1) * sh - static_cast<float>(i) * gap;
    }
    else {
      sw = (w - pad * 2.0f - gap * static_cast<float>(numSegments - 1)) /
           static_cast<float>(numSegments);
      sh = std::max(1.5f, h - pad * 2.0f);
      sx = x + pad + static_cast<float>(i) * (sw + gap);
      sy = y + pad;
    }

    uint32_t onCol = 0xff22e564;
    uint32_t hotCol = 0xffc8ffda;
    uint32_t offCol = 0xff122318;
    if (i >= numSegments - 2) {
      onCol = 0xffff3838; hotCol = 0xffffd6d6; offCol = 0xff2b1114;
    }
    else if (i >= numSegments - 5) {
      onCol = 0xfffbbf24; hotCol = 0xfffff2c2; offCol = 0xff29210e;
    }

    if (lit) {
      const visage::Color glow = visage::Color::fromARGB(onCol).withAlpha(0.30f);
      canvas.setColor(glow);
      canvas.roundedRectangleShadow(sx - 0.8f, sy - 0.8f, sw + 1.6f, sh + 1.6f,
                                    1.2f, std::max(2.2f, std::min(sw, sh) * 1.3f));
      canvas.setColor(onCol);
      canvas.roundedRectangle(sx, sy, sw, std::max(1.2f, sh), 0.7f);
      canvas.setColor(visage::Color::fromARGB(hotCol).withAlpha(0.50f));
      canvas.roundedRectangle(sx + sw * 0.20f, sy + sh * 0.22f,
                              sw * 0.60f, std::max(0.6f, sh * 0.56f), 0.5f);
    }
    else {
      canvas.setColor(offCol);
      canvas.roundedRectangle(sx, sy, sw, std::max(1.2f, sh), 0.7f);
    }
  }
}

void drawPatchCable(visage::Canvas& canvas, float x1, float y1, float x2, float y2,
                    uint32_t colorArgb, float zoom, bool hovered) {
  const float dx = x2 - x1;
  const float dy = y2 - y1;
  const float dist = std::sqrt(dx * dx + dy * dy);
  const float sag = std::clamp(dist * 0.14f + 20.0f * zoom, 16.0f * zoom, 145.0f * zoom);
  const float ctrlX = (x1 + x2) * 0.5f;
  const float ctrlY = std::max(y1, y2) + sag;
  const float thickness = std::max(2.2f, 5.8f * zoom);

  canvas.setColor(0x6e020306);
  canvas.quadratic(x1 + 4.5f * zoom, y1 + 10.0f * zoom,
                   ctrlX + 8.0f * zoom, ctrlY + 14.0f * zoom,
                   x2 + 4.5f * zoom, y2 + 10.0f * zoom, thickness * 1.42f);

  const visage::Color cableCol = visage::Color::fromARGB(colorArgb);
  canvas.setColor(hovered ? cableCol.withAlpha(1.0f) : cableCol.withAlpha(0.95f));
  canvas.quadratic(x1, y1, ctrlX, ctrlY, x2, y2, thickness);

  canvas.setColor(0x30ffffff);
  canvas.quadratic(x1, y1 - thickness * 0.22f,
                   ctrlX, ctrlY - thickness * 0.22f,
                   x2, y2 - thickness * 0.22f, std::max(0.8f, thickness * 0.22f));

  const float plugR = std::max(4.5f, 8.0f * zoom);
  for (const auto& pt : { std::pair<float, float>{ x1, y1 }, std::pair<float, float>{ x2, y2 } }) {
    canvas.setColor(0xaa000000);
    canvas.circle(pt.first - plugR + 1.8f, pt.second - plugR + 2.2f, plugR * 2.0f);
    canvas.setColor(0xff1b1f26);
    canvas.circle(pt.first - plugR, pt.second - plugR, plugR * 2.0f);
    canvas.setColor(colorArgb);
    canvas.ring(pt.first - plugR * 0.72f, pt.second - plugR * 0.72f,
                plugR * 1.44f, std::max(1.4f, 2.0f * zoom));
    canvas.setColor(0xffcbd5e1);
    canvas.circle(pt.first - plugR * 0.34f, pt.second - plugR * 0.34f, plugR * 0.68f);
  }
}

} // namespace consolelab::spike::skeuo
