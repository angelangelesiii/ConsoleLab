// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets.hpp"
#include "spike_state.hpp"

#include <visage_ui/frame.h>

#include <functional>
#include <string>
#include <vector>

namespace consolelab::spike {

class TitleBarFrame : public visage::Frame {
public:
  struct Callbacks {
    std::function<void(int preset)> onZoomPreset;
    std::function<void()> onZeroBoard;
    std::function<void(OutboardKind)> onAddOutboard;
    std::function<void()> onToggleMultitrack;
    std::function<void()> onRequestQuit;
    std::function<void()> onRedrawAll;
  };

  TitleBarFrame(SpikeState& state, SpikeAssets& assets, Callbacks callbacks);

  void draw(visage::Canvas& canvas) override;
  void resized() override;
  visage::HitTestResult hitTest(const visage::Point& position) const override;

  void mouseMove(const visage::MouseEvent& e) override;
  void mouseExit(const visage::MouseEvent& e) override;
  void mouseDown(const visage::MouseEvent& e) override;

private:
  struct BarButton {
    int id = 0;
    std::string text;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    bool pill = false;
    bool active = false;
    uint32_t accent = 0xff38bdf8;
  };

  void rebuildButtons();
  int hitTestButton(const visage::Point& p) const;
  void showMenuForId(int id, float anchorX);

  SpikeState& state_;
  SpikeAssets& assets_;
  Callbacks callbacks_;
  std::vector<BarButton> buttons_;
  int hoveredId_ = -1;
};

} // namespace consolelab::spike
