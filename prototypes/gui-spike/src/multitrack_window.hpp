// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets.hpp"
#include "spike_state.hpp"

#include <visage/app.h>

#include <functional>

namespace consolelab::spike {

class MultitrackWindow : public visage::ApplicationWindow {
public:
  MultitrackWindow(SpikeState& state, SpikeAssets& assets, std::function<void()> onStateChanged);

  void draw(visage::Canvas& canvas) override;
  void mouseDown(const visage::MouseEvent& e) override;
  void mouseDrag(const visage::MouseEvent& e) override;
  void mouseUp(const visage::MouseEvent& e) override;
  void mouseMove(const visage::MouseEvent& e) override;
  bool mouseWheel(const visage::MouseEvent& e) override;

private:
  static constexpr float kTopBarH = 42.0f;
  static constexpr float kRulerH = 30.0f;
  static constexpr float kHeaderW = 248.0f;
  static constexpr float kTrackH = 56.0f;

  float timelineWidth() const;
  float secToX(double sec) const;
  double xToSec(float x) const;
  std::string formatTimecode() const;

  SpikeState& state_;
  SpikeAssets& assets_;
  std::function<void()> onStateChanged_;
  bool draggingPlayhead_ = false;
};

} // namespace consolelab::spike
