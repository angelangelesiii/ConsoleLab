// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets.hpp"
#include "spike_state.hpp"

#include <visage_ui/frame.h>

#include <functional>
#include <string>
#include <vector>

namespace consolelab::spike {

class StudioCanvasFrame : public visage::Frame {
public:
  StudioCanvasFrame(SpikeState& state, SpikeAssets& assets);

  void fitConsoleHorizontally();
  void applyCameraPreset(int presetIndex);
  void stepAnimation(float dtSeconds);

  void draw(visage::Canvas& canvas) override;
  void resized() override;

  void mouseDown(const visage::MouseEvent& e) override;
  void mouseDrag(const visage::MouseEvent& e) override;
  void mouseUp(const visage::MouseEvent& e) override;
  void mouseMove(const visage::MouseEvent& e) override;
  void mouseExit(const visage::MouseEvent& e) override;
  bool mouseWheel(const visage::MouseEvent& e) override;
  bool keyPress(const visage::KeyEvent& e) override;
  bool keyRelease(const visage::KeyEvent& e) override;

private:
  enum class ControlKind {
    Knob,
    Fader,
    Button,
    ModeCycle,
    GeqSlider,
    ActionBtn,
  };

  struct WorldControl {
    std::string id;
    std::string label;
    ControlKind kind = ControlKind::Knob;
    float wx = 0.0f;
    float wy = 0.0f;
    float ww = 0.0f;
    float wh = 0.0f;
    float* floatTarget = nullptr;
    bool* boolTarget = nullptr;
    InputMode* modeTarget = nullptr;
    float defaultValue = 0.5f;
    int actionCode = 0; // 1=fxProgPrev, 2=fxProgNext, 3=crSourceCycle, 4..=outboard prog
    int outboardIdx = -1;
  };

  struct WorldRect {
    int outboardIndex = -1;
    float wx = 0.0f;
    float wy = 0.0f;
    float ww = 0.0f;
    float wh = 0.0f;
  };

  visage::Point worldToScreen(float wx, float wy) const;
  visage::Point screenToWorld(float sx, float sy) const;

  void rebuildLayout();
  void drawSolisConsole(visage::Canvas& canvas);
  void drawOutboardUnit(visage::Canvas& canvas, const OutboardUnit& unit, int unitIdx);
  void drawTeachingOverlay(visage::Canvas& canvas);
  void drawTooltipPill(visage::Canvas& canvas);

  int hitTestControl(float wx, float wy) const;
  int hitTestJack(float wx, float wy) const;
  int hitTestOutboard(float wx, float wy) const;
  std::string formatControlValue(const WorldControl& ctrl) const;

  SpikeState& state_;
  SpikeAssets& assets_;

  std::vector<WorldControl> controls_;
  std::vector<WorldRect> outboardRects_;

  // Interaction state
  bool panning_ = false;
  bool spaceHeld_ = false;
  visage::Point lastDragScreen_;

  int activeControlIdx_ = -1;
  float dragStartValue_ = 0.0f;
  visage::Point dragStartScreen_;

  int draggingOutboardIdx_ = -1;
  float outboardGrabOffsetX_ = 0.0f;
  float outboardGrabOffsetY_ = 0.0f;

  int hoveredControlIdx_ = -1;
  int hoveredJackIdx_ = -1;
};

} // namespace consolelab::spike
