// SPDX-License-Identifier: GPL-3.0-or-later
#include "transport_hud.hpp"

#include "skeuo_draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace consolelab::spike {

namespace {
constexpr int kBtnGrip       = 1;
constexpr int kBtnRewind     = 2;
constexpr int kBtnPlay       = 3;
constexpr int kBtnStop       = 4;
constexpr int kBtnLoop       = 5;
constexpr int kBtnReadout    = 6;
constexpr int kBtnLimiter    = 7;
constexpr int kBtnMultitrack = 8;
} // namespace

TransportHudFrame::TransportHudFrame(SpikeState& state, SpikeAssets& assets,
                                     std::function<void()> onToggleMultitrack,
                                     std::function<void()> onStateChanged)
    : state_(state),
      assets_(assets),
      onToggleMultitrack_(std::move(onToggleMultitrack)),
      onStateChanged_(std::move(onStateChanged)) {
  // Compact precision pro-DAW floating transport strip (508 x 40 px)
  buttons_ = {
    { kBtnGrip,        2.0f, 4.0f, 16.0f, 32.0f },
    { kBtnRewind,     22.0f, 7.0f, 28.0f, 26.0f },
    { kBtnPlay,       50.0f, 7.0f, 30.0f, 26.0f },
    { kBtnStop,       80.0f, 7.0f, 28.0f, 26.0f },
    { kBtnLoop,      108.0f, 7.0f, 28.0f, 26.0f },
    { kBtnReadout,   146.0f, 6.0f, 102.0f, 28.0f },
    // Compact glowing stereo output meter: x = 256..328
    { kBtnLimiter,   338.0f, 7.0f, 70.0f, 26.0f },
    { kBtnMultitrack, 414.0f, 7.0f, 86.0f, 26.0f },
  };
}

void TransportHudFrame::repositionToAnchor(float parentW, float parentH) {
  if (parentW <= 10.0f || parentH <= 10.0f)
    return;
  if (state_.hudX < 0.0f || state_.hudY < 0.0f) {
    state_.hudX = std::max(12.0f, parentW - kHudW - 14.0f);
    state_.hudY = std::max(40.0f, parentH - kHudH - 12.0f);
  }
  state_.hudX = std::clamp(state_.hudX, 8.0f, std::max(8.0f, parentW - kHudW - 8.0f));
  state_.hudY = std::clamp(state_.hudY, 38.0f, std::max(38.0f, parentH - kHudH - 8.0f));
  setBounds(state_.hudX, state_.hudY, kHudW, kHudH);
}

int TransportHudFrame::hitTestBtn(const visage::Point& p) const {
  for (const auto& b : buttons_) {
    if (p.x >= b.x && p.x <= b.x + b.w && p.y >= b.y && p.y <= b.y + b.h)
      return b.id;
  }
  return -1;
}

std::string TransportHudFrame::formatReadout() const {
  char buf[32]{};
  if (state_.showBarsBeats) {
    const double totalBeats = state_.playheadSec * 2.0;
    const int bar = static_cast<int>(totalBeats / 4.0) + 1;
    const int beat = static_cast<int>(std::fmod(totalBeats, 4.0)) + 1;
    const int tick = static_cast<int>(std::fmod(totalBeats * 100.0, 100.0));
    std::snprintf(buf, sizeof(buf), "%03d.%d.%02d", bar, beat, tick);
  }
  else {
    const int mins = static_cast<int>(state_.playheadSec) / 60;
    const int secs = static_cast<int>(state_.playheadSec) % 60;
    const int cs = static_cast<int>(std::fmod(state_.playheadSec * 100.0, 100.0));
    std::snprintf(buf, sizeof(buf), "%02d:%02d.%02d", mins, secs, cs);
  }
  return buf;
}

void TransportHudFrame::draw(visage::Canvas& canvas) {
  // Precision machined obsidian studio bar (Logic / Pro Tools / UAD Luna aesthetic)
  canvas.setColor(0xc8000205);
  canvas.roundedRectangleShadow(2.0f, 4.0f, width() - 4.0f, height() - 3.0f, 5.5f, 12.0f);

  canvas.setBrush(visage::Brush::vertical(
      visage::Color::fromARGB(0xf61e2127),
      visage::Color::fromARGB(0xf614161b)));
  canvas.roundedRectangle(0.0f, 0.0f, width(), height(), 5.5f);
  canvas.setColor(0x22ffffff);
  canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), 5.5f, 1.0f);
  // Crisp anodized top catchlight
  canvas.setColor(0x18ffffff);
  canvas.segment(6.0f, 1.0f, width() - 6.0f, 1.0f, 1.0f, false);

  // Subtle recessed micro-knurl drag handle on far left
  const uint32_t gripCol = (hoveredId_ == kBtnGrip || draggingHud_) ? 0xffcbd5e1 : 0xff4c5360;
  canvas.setColor(gripCol);
  for (int row = 0; row < 4; ++row) {
    canvas.circle(7.5f, 11.5f + static_cast<float>(row) * 5.0f, 1.7f);
    canvas.circle(12.0f, 11.5f + static_cast<float>(row) * 5.0f, 1.7f);
  }

  // Unified recessed segmented transport switch well (22..136)
  canvas.setColor(0xff0d0f13);
  canvas.roundedRectangle(21.0f, 6.0f, 116.0f, 28.0f, 4.0f);
  canvas.setColor(0x16ffffff);
  canvas.roundedRectangleBorder(21.0f, 6.0f, 116.0f, 28.0f, 4.0f, 0.8f);

  auto drawSegmentBg = [&](const HudBtn& b, bool hov, bool active, uint32_t tint, bool first, bool last) {
    const float rad = (first || last) ? 3.2f : 0.5f;
    if (active) {
      const visage::Color c = visage::Color::fromARGB(tint);
      canvas.setBrush(visage::Brush::vertical(
          visage::Color::fromARGB(0xff232730).interpolateWith(c, 0.22f),
          visage::Color::fromARGB(0xff15181f).interpolateWith(c, 0.14f)));
      canvas.roundedRectangle(b.x, b.y, b.w, b.h, rad);
      // Thin crisp bottom LED indicator line inside segment
      canvas.setColor(c);
      canvas.roundedRectangle(b.x + 5.0f, b.y + b.h - 2.2f, b.w - 10.0f, 1.6f, 0.8f);
    }
    else if (hov) {
      canvas.setBrush(visage::Brush::vertical(
          visage::Color::fromARGB(0xff2c313b),
          visage::Color::fromARGB(0xff20242c)));
      canvas.roundedRectangle(b.x, b.y, b.w, b.h, rad);
    }
    else {
      canvas.setBrush(visage::Brush::vertical(
          visage::Color::fromARGB(0xff23272f),
          visage::Color::fromARGB(0xff191c22)));
      canvas.roundedRectangle(b.x, b.y, b.w, b.h, rad);
    }
    if (!first) {
      canvas.setColor(0x55000000);
      canvas.segment(b.x, b.y + 1.0f, b.x, b.y + b.h - 1.0f, 1.0f, false);
    }
  };

  // 1. Return-to-Zero (|<)
  {
    const auto& b = buttons_[1];
    const bool hov = (hoveredId_ == kBtnRewind);
    drawSegmentBg(b, hov, false, 0xff38bdf8, true, false);
    const float cx = b.x + b.w * 0.5f;
    const float cy = b.y + b.h * 0.5f;
    canvas.setColor(hov ? 0xffffffff : 0xffbcc4d0);
    canvas.rectangle(cx - 5.2f, cy - 4.5f, 1.8f, 9.0f);
    canvas.triangleLeft(cx - 2.2f, cy - 4.4f, 4.4f);
  }

  // 2. Play / Pause
  {
    const auto& b = buttons_[2];
    const bool hov = (hoveredId_ == kBtnPlay);
    drawSegmentBg(b, hov, state_.isPlaying, 0xff22c55e, false, false);
    const float cx = b.x + b.w * 0.5f;
    const float cy = b.y + b.h * 0.5f - (state_.isPlaying ? 0.5f : 0.0f);
    if (state_.isPlaying) {
      canvas.setColor(0xff4ade80);
      canvas.roundedRectangle(cx - 4.2f, cy - 4.6f, 2.8f, 9.2f, 0.7f);
      canvas.roundedRectangle(cx + 1.4f, cy - 4.6f, 2.8f, 9.2f, 0.7f);
    }
    else {
      canvas.setColor(hov ? 0xffffffff : 0xffd0d7e2);
      canvas.triangleRight(cx - 3.0f, cy - 4.8f, 4.8f);
    }
  }

  // 3. Stop
  {
    const auto& b = buttons_[3];
    const bool hov = (hoveredId_ == kBtnStop);
    drawSegmentBg(b, hov, false, 0xffef4444, false, false);
    const float cx = b.x + b.w * 0.5f;
    const float cy = b.y + b.h * 0.5f;
    canvas.setColor(hov ? 0xffffffff : 0xffbcc4d0);
    canvas.roundedRectangle(cx - 4.2f, cy - 4.2f, 8.4f, 8.4f, 1.0f);
  }

  // 4. Loop (crisp balanced cycle arrows)
  {
    const auto& b = buttons_[4];
    const bool hov = (hoveredId_ == kBtnLoop);
    drawSegmentBg(b, hov, state_.isLooping, 0xfff59e0b, false, true);
    const float cx = b.x + b.w * 0.5f;
    const float cy = b.y + b.h * 0.5f - (state_.isLooping ? 0.5f : 0.0f);
    canvas.setColor(state_.isLooping ? 0xfffbbf24 : (hov ? 0xffffffff : 0xffaeb6c4));
    // Clean upper and lower cycle rails with centered micro-arrowheads
    canvas.segment(cx - 4.8f, cy - 2.6f, cx + 2.6f, cy - 2.6f, 1.4f, true);
    canvas.segment(cx - 4.8f, cy - 2.6f, cx - 4.8f, cy - 0.3f, 1.4f, true);
    canvas.triangleRight(cx + 2.0f, cy - 4.7f, 2.1f);

    canvas.segment(cx - 2.6f, cy + 2.6f, cx + 4.8f, cy + 2.6f, 1.4f, true);
    canvas.segment(cx + 4.8f, cy + 0.3f, cx + 4.8f, cy + 2.6f, 1.4f, true);
    canvas.triangleLeft(cx - 4.1f, cy + 0.5f, 2.1f);
  }

  // 5. Recessed Obsidian Timecode Display (click to toggle MIN:SEC / BAR.BEAT)
  {
    const auto& b = buttons_[5];
    canvas.setColor(0xff090b0f);
    canvas.roundedRectangle(b.x, b.y, b.w, b.h, 3.8f);
    canvas.setColor(hoveredId_ == kBtnReadout ? 0x4438bdf8 : 0x1cffffff);
    canvas.roundedRectangleBorder(b.x, b.y, b.w, b.h, 3.8f, 0.9f);
    canvas.setColor(0xffe6f4ff);
    canvas.text(formatReadout(), assets_.mono(12.2f), visage::Font::kCenter,
                b.x, b.y + 0.5f, b.w, 17.5f);
    canvas.setColor(0xff5e6878);
    canvas.text(state_.showBarsBeats ? "BARS . BEATS" : "MIN : SEC", assets_.uiSemibold(6.8f),
                visage::Font::kCenter, b.x, b.y + 17.5f, b.w, 9.0f);
  }

  // 6. Compact Glowing Stereo Output Meter
  canvas.setColor(0xff6b7485);
  canvas.text("L", assets_.mono(7.5f), visage::Font::kLeft, 255.0f, 9.5f, 8.0f, 8.0f);
  canvas.text("R", assets_.mono(7.5f), visage::Font::kLeft, 255.0f, 20.5f, 8.0f, 8.0f);
  skeuo::drawLedBarMeter(canvas, 264.0f, 10.5f, 64.0f, 7.5f, state_.mainMeterL, 12, true);
  skeuo::drawLedBarMeter(canvas, 264.0f, 21.0f, 64.0f, 7.5f, state_.mainMeterR, 12, true);

  canvas.setColor(0x1cffffff);
  canvas.segment(333.0f, 8.0f, 333.0f, 32.0f, 1.0f, false);

  // 7. Precision Off-Board Safety Limiter Toggle with real PBR LED
  {
    const auto& b = buttons_[6];
    const bool hov = (hoveredId_ == kBtnLimiter);
    canvas.setBrush(visage::Brush::vertical(
        visage::Color::fromARGB(hov ? 0xff2b303a : 0xff22262e),
        visage::Color::fromARGB(0xff171a20)));
    canvas.roundedRectangle(b.x, b.y, b.w, b.h, 3.8f);
    canvas.setColor(state_.safetyLimiterOn ? 0x3822c55e : 0x1cffffff);
    canvas.roundedRectangleBorder(b.x, b.y, b.w, b.h, 3.8f, 0.9f);

    skeuo::drawCyclesLed(canvas, assets_, b.x + 12.0f, b.y + b.h * 0.5f, 6.8f,
                         LedColor::Green, state_.safetyLimiterOn ? 1.0f : 0.0f);
    canvas.setColor(state_.safetyLimiterOn ? 0xffe2f8ea : 0xff9aa3b2);
    canvas.text("Limiter", assets_.uiSemibold(10.5f), visage::Font::kLeft,
                b.x + 22.0f, b.y, b.w - 24.0f, b.h);
  }

  // 8. Multitrack Pop-Out Window Toggle
  {
    const auto& b = buttons_[7];
    const bool hov = (hoveredId_ == kBtnMultitrack);
    canvas.setBrush(visage::Brush::vertical(
        visage::Color::fromARGB(state_.multitrackOpen ? 0xff1c344a : (hov ? 0xff2b303a : 0xff22262e)),
        visage::Color::fromARGB(state_.multitrackOpen ? 0xff132436 : 0xff171a20)));
    canvas.roundedRectangle(b.x, b.y, b.w, b.h, 3.8f);
    canvas.setColor(state_.multitrackOpen ? 0x6638bdf8 : 0x1cffffff);
    canvas.roundedRectangleBorder(b.x, b.y, b.w, b.h, 3.8f, 0.9f);

    const uint32_t ico = state_.multitrackOpen ? 0xff7dd3fc : (hov ? 0xffffffff : 0xffaeb7c4);
    canvas.setColor(ico);
    canvas.roundedRectangle(b.x + 9.0f, b.y + 8.0f, 10.0f, 2.0f, 0.8f);
    canvas.roundedRectangle(b.x + 9.0f, b.y + 12.0f, 7.5f, 2.0f, 0.8f);
    canvas.roundedRectangle(b.x + 9.0f, b.y + 16.0f, 11.0f, 2.0f, 0.8f);

    canvas.setColor(state_.multitrackOpen ? 0xffe0f2fe : 0xffd8dfe8);
    canvas.text("Tracks", assets_.uiSemibold(10.5f), visage::Font::kLeft,
                b.x + 25.0f, b.y, b.w - 27.0f, b.h);
  }
}

void TransportHudFrame::mouseMove(const visage::MouseEvent& e) {
  const int next = hitTestBtn(e.position);
  if (next != hoveredId_) {
    hoveredId_ = next;
    if (next == kBtnGrip) setCursorStyle(visage::MouseCursor::Drag);
    else if (next >= 0) setCursorStyle(visage::MouseCursor::Pointing);
    else setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
  }
}

void TransportHudFrame::mouseExit(const visage::MouseEvent&) {
  hoveredId_ = -1;
  setCursorStyle(visage::MouseCursor::Arrow);
  redraw();
}

void TransportHudFrame::mouseDown(const visage::MouseEvent& e) {
  if (!e.isLeftButton())
    return;
  const int id = hitTestBtn(e.position);
  if (id == kBtnGrip || id < 0) {
    draggingHud_ = true;
    dragStartWindow_ = e.window_position;
    startHudX_ = x();
    startHudY_ = y();
    setCursorStyle(visage::MouseCursor::Dragging);
    return;
  }

  switch (id) {
    case kBtnRewind:     state_.playheadSec = 0.0; break;
    case kBtnPlay:       state_.isPlaying = !state_.isPlaying; break;
    case kBtnStop:       state_.isPlaying = false; state_.playheadSec = 0.0; break;
    case kBtnLoop:       state_.isLooping = !state_.isLooping; break;
    case kBtnReadout:    state_.showBarsBeats = !state_.showBarsBeats; break;
    case kBtnLimiter:    state_.safetyLimiterOn = !state_.safetyLimiterOn; break;
    case kBtnMultitrack: if (onToggleMultitrack_) onToggleMultitrack_(); break;
    default: break;
  }
  if (onStateChanged_) onStateChanged_();
  redraw();
}

void TransportHudFrame::mouseDrag(const visage::MouseEvent& e) {
  if (!draggingHud_ || !parent())
    return;
  const float dx = e.window_position.x - dragStartWindow_.x;
  const float dy = e.window_position.y - dragStartWindow_.y;
  state_.hudX = std::clamp(startHudX_ + dx, 8.0f, std::max(8.0f, parent()->width() - width() - 8.0f));
  state_.hudY = std::clamp(startHudY_ + dy, 38.0f, std::max(38.0f, parent()->height() - height() - 8.0f));
  setTopLeft(state_.hudX, state_.hudY);
  redraw();
}

void TransportHudFrame::mouseUp(const visage::MouseEvent&) {
  if (draggingHud_) {
    draggingHud_ = false;
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
  }
}

} // namespace consolelab::spike
