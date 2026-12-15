// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets.hpp"
#include "spike_state.hpp"

#include <visage_ui/frame.h>

#include <functional>
#include <string>
#include <vector>

namespace consolelab::spike {

class TransportHudFrame : public visage::Frame {
public:
  static constexpr float kHudW = 508.0f;
  static constexpr float kHudH = 40.0f;

  TransportHudFrame(SpikeState& state, SpikeAssets& assets,
                    std::function<void()> onToggleMultitrack,
                    std::function<void()> onStateChanged);

  void repositionToAnchor(float parentW, float parentH);

  void draw(visage::Canvas& canvas) override;
  void mouseMove(const visage::MouseEvent& e) override;
  void mouseExit(const visage::MouseEvent& e) override;
  void mouseDown(const visage::MouseEvent& e) override;
  void mouseDrag(const visage::MouseEvent& e) override;
  void mouseUp(const visage::MouseEvent& e) override;

private:
  struct HudBtn {
    int id = 0;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
  };

  int hitTestBtn(const visage::Point& p) const;
  std::string formatReadout() const;

  SpikeState& state_;
  SpikeAssets& assets_;
  std::function<void()> onToggleMultitrack_;
  std::function<void()> onStateChanged_;
  std::vector<HudBtn> buttons_;

  bool draggingHud_ = false;
  visage::Point dragStartWindow_;
  float startHudX_ = 0.0f;
  float startHudY_ = 0.0f;
  int hoveredId_ = -1;
};

} // namespace consolelab::spike
