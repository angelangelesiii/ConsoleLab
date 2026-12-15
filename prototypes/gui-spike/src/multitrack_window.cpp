// SPDX-License-Identifier: GPL-3.0-or-later
#include "multitrack_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace consolelab::spike {

MultitrackWindow::MultitrackWindow(SpikeState& state, SpikeAssets& assets,
                                   std::function<void()> onStateChanged)
    : state_(state), assets_(assets), onStateChanged_(std::move(onStateChanged)) {
  setTitle("ConsoleLab — Multitrack");
}

float MultitrackWindow::timelineWidth() const {
  return std::max(200.0f, width() - kHeaderW);
}

float MultitrackWindow::secToX(double sec) const {
  const float pxPerSec = (timelineWidth() / static_cast<float>(state_.sessionLengthSec)) *
                         state_.multitrackZoom;
  return kHeaderW + static_cast<float>(sec) * pxPerSec;
}

double MultitrackWindow::xToSec(float x) const {
  const float pxPerSec = (timelineWidth() / static_cast<float>(state_.sessionLengthSec)) *
                         state_.multitrackZoom;
  return std::clamp(static_cast<double>((x - kHeaderW) / std::max(1.0f, pxPerSec)),
                    0.0, state_.sessionLengthSec);
}

std::string MultitrackWindow::formatTimecode() const {
  char buf[32]{};
  if (state_.showBarsBeats) {
    const double beats = state_.playheadSec * 2.0;
    const int bar = static_cast<int>(beats / 4.0) + 1;
    const int beat = static_cast<int>(std::fmod(beats, 4.0)) + 1;
    const int cs = static_cast<int>(std::fmod(beats * 100.0, 100.0));
    std::snprintf(buf, sizeof(buf), "BAR %03d.%d.%02d", bar, beat, cs);
  }
  else {
    const int mins = static_cast<int>(state_.playheadSec) / 60;
    const int secs = static_cast<int>(state_.playheadSec) % 60;
    const int cs = static_cast<int>(std::fmod(state_.playheadSec * 100.0, 100.0));
    std::snprintf(buf, sizeof(buf), "%02d:%02d.%02d", mins, secs, cs);
  }
  return buf;
}

void MultitrackWindow::draw(visage::Canvas& canvas) {
  canvas.setColor(0xff13161c);
  canvas.fill(0.0f, 0.0f, width(), height());

  // 1. Top DAW Toolbar
  canvas.setColor(0xff1b1f27);
  canvas.fill(0.0f, 0.0f, width(), kTopBarH);
  canvas.setColor(0xff2c3340);
  canvas.fill(0.0f, kTopBarH - 1.0f, width(), 1.0f);

  canvas.setColor(0xffe2e8f0);
  canvas.text("Multitrack Arranger", assets_.uiSemibold(12.5f), visage::Font::kLeft,
              14.0f, 0.0f, 165.0f, kTopBarH);

  canvas.setColor(state_.isPlaying ? 0x2a22c55e : 0xff252b36);
  canvas.roundedRectangle(188.0f, 8.0f, 58.0f, 26.0f, 5.0f);
  canvas.setColor(state_.isPlaying ? 0xff4ade80 : 0xffe2e8f0);
  canvas.text(state_.isPlaying ? "Pause" : "Play", assets_.uiSemibold(11.5f), visage::Font::kCenter,
              188.0f, 8.0f, 58.0f, 26.0f);

  canvas.setColor(state_.isLooping ? 0x2af59e0b : 0xff252b36);
  canvas.roundedRectangle(252.0f, 8.0f, 54.0f, 26.0f, 5.0f);
  canvas.setColor(state_.isLooping ? 0xfffbbf24 : 0xffcbd5e1);
  canvas.text("Loop", assets_.uiSemibold(11.5f), visage::Font::kCenter, 252.0f, 8.0f, 54.0f, 26.0f);

  canvas.setColor(0xff0a0d12);
  canvas.roundedRectangle(318.0f, 7.0f, 124.0f, 28.0f, 5.0f);
  canvas.setColor(0x28ffffff);
  canvas.roundedRectangleBorder(318.0f, 7.0f, 124.0f, 28.0f, 5.0f, 1.0f);
  canvas.setColor(0xffe2f1ff);
  canvas.text(formatTimecode(), assets_.mono(13.0f), visage::Font::kCenter, 318.0f, 7.0f, 124.0f, 28.0f);

  const char* gridLabels[] = { "Grid: 1/1", "Grid: 1/4", "Grid: 1/8" };
  canvas.setColor(0xff232934);
  canvas.roundedRectangle(454.0f, 8.0f, 84.0f, 26.0f, 5.0f);
  canvas.setColor(0xffcbd5e1);
  canvas.text(gridLabels[state_.gridSnapIndex % 3], assets_.uiRegular(11.5f), visage::Font::kCenter,
              454.0f, 8.0f, 84.0f, 26.0f);

  // 2. Track Header Corner + Timeline Ruler
  const float rulerY = kTopBarH;
  canvas.setColor(0xff181c23);
  canvas.fill(0.0f, rulerY, kHeaderW, kRulerH);
  canvas.setColor(0xff8c96a6);
  canvas.text("TRACKS", assets_.uiSemibold(10.5f), visage::Font::kLeft,
              14.0f, rulerY, kHeaderW - 20.0f, kRulerH);

  canvas.setColor(0xff141820);
  canvas.fill(kHeaderW, rulerY, timelineWidth(), kRulerH);

  if (state_.isLooping) {
    const float lx1 = secToX(state_.loopStartSec);
    const float lx2 = secToX(state_.loopEndSec);
    canvas.setColor(0x28f59e0b);
    canvas.fill(lx1, rulerY, std::max(2.0f, lx2 - lx1), kRulerH);
    canvas.setColor(0xfff59e0b);
    canvas.fill(lx1, rulerY, std::max(2.0f, lx2 - lx1), 2.5f);
  }

  const double stepSec = (state_.gridSnapIndex == 0) ? 2.0 : (state_.gridSnapIndex == 1 ? 0.5 : 0.25);
  const float tracksTop = rulerY + kRulerH;
  const float tracksAreaH = std::max(120.0f, height() - tracksTop);

  for (double t = 0.0; t <= state_.sessionLengthSec + 0.01; t += stepSec) {
    const float gx = secToX(t);
    if (gx < kHeaderW || gx > width())
      continue;
    const bool isBar = std::fmod(t + 0.001, 2.0) < 0.02;
    canvas.setColor(isBar ? 0xff475569 : 0xff222834);
    canvas.segment(gx, isBar ? rulerY + 6.0f : rulerY + 18.0f, gx, rulerY + kRulerH, 1.0f, false);

    canvas.setColor(isBar ? 0x3064748b : 0x14475569);
    canvas.segment(gx, tracksTop, gx, tracksTop + tracksAreaH, 1.0f, false);

    if (isBar) {
      const int barNum = static_cast<int>(std::lround(t / 2.0)) + 1;
      char lbl[24]{};
      std::snprintf(lbl, sizeof(lbl), "%d  (%ds)", barNum, static_cast<int>(std::lround(t)));
      canvas.setColor(0xffcbd5e1);
      canvas.text(lbl, assets_.mono(10.0f), visage::Font::kLeft, gx + 4.0f, rulerY + 3.0f, 70.0f, 14.0f);
    }
  }

  canvas.setColor(0xff2c3340);
  canvas.fill(0.0f, tracksTop - 1.0f, width(), 1.0f);

  // 3. Track Headers (Mute, Solo, Console Patch ONLY — no Record Arm / Input Monitor)
  bool anySolo = false;
  for (const auto& tr : state_.tracks) {
    if (tr.soloed) { anySolo = true; break; }
  }

  for (size_t i = 0; i < state_.tracks.size(); ++i) {
    const auto& tr = state_.tracks[i];
    const float ty = tracksTop + static_cast<float>(i) * kTrackH;
    if (ty > height())
      break;

    canvas.setColor(i % 2 == 0 ? 0xff191d25 : 0xff161a21);
    canvas.fill(0.0f, ty, kHeaderW, kTrackH);

    canvas.setColor(tr.colorArgb);
    canvas.fill(0.0f, ty + 1.0f, 5.0f, kTrackH - 2.0f);

    canvas.setColor(0xfff1f5f9);
    canvas.text(tr.name, assets_.uiSemibold(12.0f), visage::Font::kLeft,
                14.0f, ty + 8.0f, 140.0f, 18.0f);

    canvas.setColor(0xff222834);
    canvas.roundedRectangle(14.0f, ty + 30.0f, 80.0f, 18.0f, 4.0f);
    canvas.setColor(0xff93c5fd);
    canvas.text(tr.channelTarget, assets_.mono(10.0f), visage::Font::kCenter,
                14.0f, ty + 30.0f, 80.0f, 18.0f);

    const float mX = 180.0f;
    const float sX = 212.0f;
    const float btnY = ty + 16.0f;
    canvas.setColor(tr.muted ? 0xffdc2626 : 0xff262d3a);
    canvas.roundedRectangle(mX, btnY, 26.0f, 24.0f, 4.0f);
    canvas.setColor(tr.muted ? 0xffffffff : 0xffd1d5db);
    canvas.text("M", assets_.uiSemibold(11.0f), visage::Font::kCenter, mX, btnY, 26.0f, 24.0f);

    canvas.setColor(tr.soloed ? 0xffeab308 : 0xff262d3a);
    canvas.roundedRectangle(sX, btnY, 26.0f, 24.0f, 4.0f);
    canvas.setColor(tr.soloed ? 0xff090d11 : 0xffd1d5db);
    canvas.text("S", assets_.uiSemibold(11.0f), visage::Font::kCenter, sX, btnY, 26.0f, 24.0f);

    canvas.setColor(i % 2 == 0 ? 0xff12151b : 0xff101318);
    canvas.fill(kHeaderW, ty, timelineWidth(), kTrackH);

    const float cx1 = std::max(kHeaderW, secToX(tr.clipStartSec));
    const float cx2 = std::min(width(), secToX(tr.clipEndSec));
    if (cx2 > cx1 + 4.0f) {
      const bool audible = !tr.muted && (!anySolo || tr.soloed);
      const visage::Color baseCol = visage::Color::fromARGB(tr.colorArgb);
      canvas.setColor(baseCol.withAlpha(audible ? 0.24f : 0.08f));
      canvas.roundedRectangle(cx1, ty + 6.0f, cx2 - cx1, kTrackH - 12.0f, 4.0f);
      canvas.setColor(baseCol.withAlpha(audible ? 0.80f : 0.28f));
      canvas.roundedRectangleBorder(cx1, ty + 6.0f, cx2 - cx1, kTrackH - 12.0f, 4.0f, 1.0f);

      const float midY = ty + kTrackH * 0.5f;
      const float maxAmp = (kTrackH - 22.0f) * 0.5f;
      canvas.setColor(baseCol.withAlpha(audible ? 0.85f : 0.25f));
      for (float wx = cx1 + 4.0f; wx < cx2 - 3.0f; wx += 4.0f) {
        const float t = (wx - cx1) * 0.08f + static_cast<float>(tr.waveSeed) * 1.7f;
        const float env = 0.35f + 0.65f * std::abs(std::sin(t * 0.37f) * std::cos(t * 0.83f + 0.4f));
        const float h = std::max(2.0f, env * maxAmp);
        canvas.segment(wx, midY - h, wx, midY + h, 1.8f, false);
      }
    }

    canvas.setColor(0xff232833);
    canvas.fill(0.0f, ty + kTrackH - 1.0f, width(), 1.0f);
  }

  canvas.setColor(0xff303846);
  canvas.fill(kHeaderW - 1.0f, rulerY, 2.0f, height() - rulerY);

  const float phX = secToX(state_.playheadSec);
  if (phX >= kHeaderW && phX <= width()) {
    canvas.setColor(0xfff8fafc);
    canvas.segment(phX, rulerY, phX, height(), 1.6f, false);
    canvas.setColor(0xff38bdf8);
    canvas.triangleDown(phX - 6.0f, rulerY, 6.0f);
  }
}

void MultitrackWindow::mouseDown(const visage::MouseEvent& e) {
  if (!e.isLeftButton())
    return;

  if (e.position.y < kTopBarH) {
    if (e.position.x >= 188.0f && e.position.x <= 246.0f) state_.isPlaying = !state_.isPlaying;
    else if (e.position.x >= 252.0f && e.position.x <= 306.0f) state_.isLooping = !state_.isLooping;
    else if (e.position.x >= 318.0f && e.position.x <= 442.0f) state_.showBarsBeats = !state_.showBarsBeats;
    else if (e.position.x >= 454.0f && e.position.x <= 538.0f) state_.gridSnapIndex = (state_.gridSnapIndex + 1) % 3;
    if (onStateChanged_) onStateChanged_();
    redraw();
    return;
  }

  if (e.position.y >= kTopBarH && e.position.y < kTopBarH + kRulerH && e.position.x >= kHeaderW) {
    draggingPlayhead_ = true;
    state_.playheadSec = xToSec(e.position.x);
    if (onStateChanged_) onStateChanged_();
    redraw();
    return;
  }

  const float tracksTop = kTopBarH + kRulerH;
  if (e.position.x < kHeaderW && e.position.y >= tracksTop) {
    const int idx = static_cast<int>((e.position.y - tracksTop) / kTrackH);
    if (idx >= 0 && idx < static_cast<int>(state_.tracks.size())) {
      const float localY = (e.position.y - tracksTop) - static_cast<float>(idx) * kTrackH;
      if (localY >= 14.0f && localY <= 42.0f) {
        if (e.position.x >= 180.0f && e.position.x <= 206.0f)
          state_.tracks[idx].muted = !state_.tracks[idx].muted;
        else if (e.position.x >= 212.0f && e.position.x <= 238.0f)
          state_.tracks[idx].soloed = !state_.tracks[idx].soloed;
        if (onStateChanged_) onStateChanged_();
        redraw();
      }
    }
    return;
  }

  if (e.position.x >= kHeaderW && e.position.y >= tracksTop) {
    draggingPlayhead_ = true;
    state_.playheadSec = xToSec(e.position.x);
    if (onStateChanged_) onStateChanged_();
    redraw();
  }
}

void MultitrackWindow::mouseDrag(const visage::MouseEvent& e) {
  if (draggingPlayhead_) {
    state_.playheadSec = xToSec(e.position.x);
    if (onStateChanged_) onStateChanged_();
    redraw();
  }
}

void MultitrackWindow::mouseUp(const visage::MouseEvent&) {
  draggingPlayhead_ = false;
}

void MultitrackWindow::mouseMove(const visage::MouseEvent& e) {
  if (e.position.y >= kTopBarH && e.position.y < kTopBarH + kRulerH && e.position.x >= kHeaderW)
    setCursorStyle(visage::MouseCursor::IBeam);
  else
    setCursorStyle(visage::MouseCursor::Arrow);
}

bool MultitrackWindow::mouseWheel(const visage::MouseEvent& e) {
  if (std::abs(e.wheel_delta_y) > 0.001f) {
    state_.multitrackZoom = std::clamp(state_.multitrackZoom * std::pow(1.12f, e.wheel_delta_y), 0.8f, 3.0f);
    redraw();
    return true;
  }
  return false;
}

} // namespace consolelab::spike
