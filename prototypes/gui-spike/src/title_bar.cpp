// SPDX-License-Identifier: GPL-3.0-or-later
#include "title_bar.hpp"

#include <visage_ui/popup_menu.h>

#include <cmath>
#include <cstdio>

namespace consolelab::spike {

namespace {
constexpr int kMenuFile = 1;
constexpr int kMenuEdit = 2;
constexpr int kMenuView = 3;
constexpr int kMenuConsole = 4;
constexpr int kMenuOutboard = 5;
constexpr int kMenuAudio = 6;
constexpr int kMenuHelp = 7;
} // namespace

TitleBarFrame::TitleBarFrame(SpikeState& state, SpikeAssets& assets, Callbacks callbacks)
    : state_(state), assets_(assets), callbacks_(std::move(callbacks)) {
  rebuildButtons();
}

void TitleBarFrame::resized() {
  rebuildButtons();
}

void TitleBarFrame::rebuildButtons() {
  buttons_.clear();

  // Native Windows 11 32px merged title/menu bar
  const float topY = 4.0f;
  const float btnH = 24.0f;
  float x = 34.0f;

  auto addMenu = [&](int id, const std::string& label, float w) {
    buttons_.push_back({ id, label, x, topY, w, btnH, false, false, 0 });
    x += w + 2.0f;
  };

  addMenu(kMenuFile, "File", 34.0f);
  addMenu(kMenuEdit, "Edit", 34.0f);
  addMenu(kMenuView, "View", 38.0f);
  addMenu(kMenuConsole, "Console", 56.0f);
  addMenu(kMenuOutboard, "Outboard", 64.0f);
  addMenu(kMenuAudio, "Audio", 44.0f);
  addMenu(kMenuHelp, "Help", 38.0f);
}

int TitleBarFrame::hitTestButton(const visage::Point& p) const {
  for (const auto& b : buttons_) {
    if (p.x >= b.x && p.x <= b.x + b.w && p.y >= b.y && p.y <= b.y + b.h)
      return b.id;
  }
  return -1;
}

visage::HitTestResult TitleBarFrame::hitTest(const visage::Point& position) const {
  if (hitTestButton(position) >= 0)
    return visage::HitTestResult::Client;
  return visage::HitTestResult::TitleBar;
}

void TitleBarFrame::draw(visage::Canvas& canvas) {
  rebuildButtons();

  // Clean native Win11 dark titlebar surface (zero garish gradients or AI-slop badges)
  canvas.setColor(0xff1b1d21);
  canvas.fill(0.0f, 0.0f, width(), height());

  // Subtle 1px bottom divider hairline
  canvas.setColor(0xff292d34);
  canvas.fill(0.0f, height() - 1.0f, width(), 1.0f);

  // Subtle monochrome app mark (3 tiny mixer faders icon)
  canvas.setColor(0xff8e96a4);
  canvas.rectangle(12.0f, 10.0f, 2.0f, 12.0f);
  canvas.rectangle(17.0f, 10.0f, 2.0f, 12.0f);
  canvas.rectangle(22.0f, 10.0f, 2.0f, 12.0f);
  canvas.setColor(0xffd8dee9);
  canvas.rectangle(11.0f, 12.5f, 4.0f, 2.5f);
  canvas.rectangle(16.0f, 17.5f, 4.0f, 2.5f);
  canvas.rectangle(21.0f, 14.0f, 4.0f, 2.5f);

  // Native menu items (clean flat text, translucent Win11 hover plate)
  const auto& menuFont = assets_.uiRegular(12.0f);
  for (const auto& b : buttons_) {
    const bool hov = (b.id == hoveredId_);
    if (hov) {
      canvas.setColor(0x18ffffff);
      canvas.roundedRectangle(b.x, b.y, b.w, b.h, 4.0f);
    }
    canvas.setColor(hov ? 0xfff5f7fa : 0xffcfd5df);
    canvas.text(b.text, menuFont, visage::Font::kCenter, b.x, b.y, b.w, b.h);
  }

  // Quiet centered native document title
  const std::string titleStr = "ConsoleLab  —  Solis M-" + std::to_string(state_.channelCountOption) +
                               " (4 Aux + FX)";
  if (width() > 760.0f) {
    canvas.setColor(0xff868e9c);
    canvas.text(titleStr, assets_.uiRegular(11.5f), visage::Font::kCenter,
                width() * 0.5f - 150.0f, 0.0f, 300.0f, height());
  }

  // Subtle zoom percentage on right (before 142px reserved for native Min/Max/Close)
  if (width() > 620.0f) {
    const int zoomPct = static_cast<int>(std::lround(state_.camZoom * 100.0f));
    canvas.setColor(0xff6e7684);
    canvas.text(std::to_string(zoomPct) + "%", assets_.mono(10.5f), visage::Font::kRight,
                width() - 208.0f, 0.0f, 52.0f, height());
  }
}

void TitleBarFrame::mouseMove(const visage::MouseEvent& e) {
  const int next = hitTestButton(e.position);
  if (next != hoveredId_) {
    hoveredId_ = next;
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
  }
}

void TitleBarFrame::mouseExit(const visage::MouseEvent&) {
  if (hoveredId_ != -1) {
    hoveredId_ = -1;
    redraw();
  }
}

void TitleBarFrame::mouseDown(const visage::MouseEvent& e) {
  if (!e.isLeftButton())
    return;
  const int id = hitTestButton(e.position);
  if (id < 0)
    return;

  for (const auto& b : buttons_) {
    if (b.id == id) {
      showMenuForId(id, b.x);
      break;
    }
  }
}

void TitleBarFrame::showMenuForId(int id, float anchorX) {
  visage::PopupMenu menu;
  const auto font = assets_.uiRegular(12.5f);

  if (id == kMenuFile) {
    menu.addOption(1, "New / Zero Board").withFont(font);
    menu.addOption(2, "Load Demo Mix Preset").withFont(font);
    menu.addBreak();
    menu.addOption(3, "Open .consolelab Lesson... (Phase 4)").enable(false).withFont(font);
    menu.addOption(4, "Save .consolelab Lesson... (Phase 4)").enable(false).withFont(font);
    menu.addBreak();
    menu.addOption(9, "Exit").withFont(font);
    menu.onSelection() += [this](int sel) {
      if (sel == 1 && callbacks_.onZeroBoard) callbacks_.onZeroBoard();
      else if (sel == 2) {
        state_.initDemoSession();
        if (callbacks_.onRedrawAll) callbacks_.onRedrawAll();
      }
      else if (sel == 9 && callbacks_.onRequestQuit) callbacks_.onRequestQuit();
    };
  }
  else if (id == kMenuEdit) {
    menu.addOption(1, "Zero All Channel Strips").withFont(font);
    menu.addOption(2, "Clear All Patch Cables").withFont(font);
    menu.onSelection() += [this](int sel) {
      if (sel == 1 && callbacks_.onZeroBoard) callbacks_.onZeroBoard();
      else if (sel == 2) {
        state_.cables.clear();
        if (callbacks_.onRedrawAll) callbacks_.onRedrawAll();
      }
    };
  }
  else if (id == kMenuView) {
    menu.addOption(1, "Fit Full Console (1)").select(state_.activePreset == 1).withFont(font);
    menu.addOption(2, "Input Channels Close-Up (2)").select(state_.activePreset == 2).withFont(font);
    menu.addOption(3, "Master & Outboard Reverb (3)").select(state_.activePreset == 3).withFont(font);
    menu.addOption(4, "Entire Studio Desk (4)").select(state_.activePreset == 4).withFont(font);
    menu.addBreak();
    menu.addOption(5, "Multitrack Window").select(state_.multitrackOpen).withFont(font);
    menu.addOption(6, "Teaching Signal-Flow Overlay").select(state_.teachingAids).withFont(font);
    menu.onSelection() += [this](int sel) {
      if (sel >= 1 && sel <= 4 && callbacks_.onZoomPreset) callbacks_.onZoomPreset(sel);
      else if (sel == 5 && callbacks_.onToggleMultitrack) callbacks_.onToggleMultitrack();
      else if (sel == 6) {
        state_.teachingAids = !state_.teachingAids;
        if (callbacks_.onRedrawAll) callbacks_.onRedrawAll();
      }
    };
  }
  else if (id == kMenuConsole) {
    menu.addOption(12, "Solis Audio M-12 (12 Ch)").select(state_.channelCountOption == 12).withFont(font);
    menu.addOption(16, "Solis Audio M-16 (16 Ch)").select(state_.channelCountOption == 16).withFont(font);
    menu.addOption(24, "Solis Audio M-24 (24 Ch)").select(state_.channelCountOption == 24).withFont(font);
    menu.addOption(32, "Solis Audio M-32 (32 Ch)").select(state_.channelCountOption == 32).withFont(font);
    menu.addBreak();
    menu.addOption(103, "2 Aux + FX (3 Total)").select(state_.auxCountOption == 3).withFont(font);
    menu.addOption(104, "3 Aux + FX (4 Total)").select(state_.auxCountOption == 4).withFont(font);
    menu.addOption(105, "4 Aux + FX (5 Total)").select(state_.auxCountOption == 5).withFont(font);
    menu.onSelection() += [this](int sel) {
      if (sel <= 32) state_.channelCountOption = sel;
      else state_.auxCountOption = sel - 100;
      if (callbacks_.onRedrawAll) callbacks_.onRedrawAll();
    };
  }
  else if (id == kMenuOutboard) {
    menu.addOption(1, "Add Aurelia R-200 Digital Reverb").withFont(font);
    menu.addOption(2, "Add Solis SL-1 Output Limiter").withFont(font);
    menu.addOption(3, "Add Vektor EQ-231 Dual 31-Band GEQ").withFont(font);
    menu.addOption(4, "Add Solis SC-2 Stereo Bus Compressor").withFont(font);
    menu.onSelection() += [this](int sel) {
      if (!callbacks_.onAddOutboard) return;
      if (sel == 1) callbacks_.onAddOutboard(OutboardKind::ReverbR200);
      else if (sel == 2) callbacks_.onAddOutboard(OutboardKind::SafetyLimiter);
      else if (sel == 3) callbacks_.onAddOutboard(OutboardKind::DualGeq31);
      else if (sel == 4) callbacks_.onAddOutboard(OutboardKind::StereoBusComp);
    };
  }
  else if (id == kMenuAudio) {
    menu.addOption(1, "GUI Look-Dev Mode (Zero DSP)").enable(false).withFont(font);
    menu.addOption(2, "Off-Board Output Safety Limiter (-1.0 dBFS)").select(state_.safetyLimiterOn).withFont(font);
    menu.onSelection() += [this](int sel) {
      if (sel == 2) {
        state_.safetyLimiterOn = !state_.safetyLimiterOn;
        if (callbacks_.onRedrawAll) callbacks_.onRedrawAll();
      }
    };
  }
  else if (id == kMenuHelp) {
    menu.addOption(1, "Middle-Drag / Space+Drag: Smooth Inertial Pan").enable(false).withFont(font);
    menu.addOption(2, "Mouse Wheel: Cursor Zoom  |  Keys 1-4: Views").enable(false).withFont(font);
    menu.addOption(3, "Drag Jack -> Jack: Patch Cable  |  Right-Click Jack: Unplug").enable(false).withFont(font);
  }

  menu.show(this, { anchorX, height() });
}

} // namespace consolelab::spike
