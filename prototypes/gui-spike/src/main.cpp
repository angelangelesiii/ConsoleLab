// SPDX-License-Identifier: GPL-3.0-or-later
#include "assets.hpp"
#include "multitrack_window.hpp"
#include "spike_state.hpp"
#include "studio_canvas.hpp"
#include "title_bar.hpp"
#include "transport_hud.hpp"

#include <visage/app.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

using namespace visage::dimension;

namespace consolelab::spike {

class ConsoleLabSpikeApp : public visage::ApplicationWindow, public visage::EventTimer {
public:
  ConsoleLabSpikeApp(const std::filesystem::path& exeDir, std::string screenshotDir)
      : screenshotDir_(std::move(screenshotDir)) {
    state_.initDemoSession();
    assets_.load(exeDir);

    setWindowDecoration(visage::Window::Decoration::Client);
    setTitle("ConsoleLab — Solis M-24");

    multitrackWindow_ = std::make_unique<MultitrackWindow>(
        state_, assets_, [this] { redrawAllViews(); });

    multitrackWindow_->onShow() += [this] {
      state_.multitrackOpen = true;
      if (transportHud_) transportHud_->redraw();
    };
    multitrackWindow_->onHide() += [this] {
      state_.multitrackOpen = false;
      if (transportHud_) transportHud_->redraw();
    };

    TitleBarFrame::Callbacks titleCallbacks;
    titleCallbacks.onZoomPreset = [this](int p) {
      if (canvas_) canvas_->applyCameraPreset(p);
      if (titleBar_) titleBar_->redraw();
    };
    titleCallbacks.onZeroBoard = [this] {
      state_.zeroBoard();
      redrawAllViews();
    };
    titleCallbacks.onAddOutboard = [this](OutboardKind kind) {
      state_.addOutboardUnit(kind);
      if (canvas_) canvas_->redraw();
    };
    titleCallbacks.onToggleMultitrack = [this] { toggleMultitrackWindow(); };
    titleCallbacks.onRequestQuit = [this] { close(); };
    titleCallbacks.onRedrawAll = [this] { redrawAllViews(); };

    titleBar_ = std::make_unique<TitleBarFrame>(state_, assets_, std::move(titleCallbacks));
    canvas_ = std::make_unique<StudioCanvasFrame>(state_, assets_);
    transportHud_ = std::make_unique<TransportHudFrame>(
        state_, assets_,
        [this] { toggleMultitrackWindow(); },
        [this] { redrawAllViews(); });

    addChild(canvas_.get());
    addChild(titleBar_.get());
    addChild(transportHud_.get());
    transportHud_->setOnTop(true);

    onHide() += [this] {
      if (multitrackWindow_ && multitrackWindow_->isShowing())
        multitrackWindow_->hide();
    };

    lastTick_ = std::chrono::steady_clock::now();
    startTimer(16);
  }

  ~ConsoleLabSpikeApp() override {
    stopTimer();
    if (multitrackWindow_ && multitrackWindow_->isShowing())
      multitrackWindow_->hide();
  }

  void dpiChanged() override {
    assets_.setDpiScale(dpiScale());
    redrawAllViews();
  }

  void resized() override {
    assets_.setDpiScale(dpiScale());
    constexpr float kTitleH = 32.0f;
    if (titleBar_)
      titleBar_->setBounds(0.0f, 0.0f, width(), kTitleH);
    if (canvas_)
      canvas_->setBounds(0.0f, kTitleH, width(), std::max(100.0f, height() - kTitleH));
    if (transportHud_)
      transportHud_->repositionToAnchor(width(), height());
  }

  void timerCallback() override {
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::chrono::duration<float>(now - lastTick_).count();
    lastTick_ = now;

    if (canvas_)
      canvas_->stepAnimation(dt);

    updateDemoPlaybackAndMeters(dt);

    if (titleBar_)
      titleBar_->redraw();

    if (!screenshotDir_.empty()) {
      stepScreenshotCapture();
    }
  }

private:
  void snapCameraToTarget() {
    state_.camX = state_.targetX;
    state_.camY = state_.targetY;
    state_.camZoom = state_.targetZoom;
  }

  void stepScreenshotCapture() {
    ++screenshotTick_;
    std::filesystem::create_directories(screenshotDir_);

    if (screenshotTick_ == 8) {
      if (canvas_) canvas_->applyCameraPreset(1);
      snapCameraToTarget();
      redrawAllViews();
    }
    else if (screenshotTick_ == 12) {
      takeScreenshot().save(screenshotDir_ + "/shot_full_desk.png");
      if (canvas_) canvas_->applyCameraPreset(2);
      snapCameraToTarget();
      redrawAllViews();
    }
    else if (screenshotTick_ == 16) {
      takeScreenshot().save(screenshotDir_ + "/shot_channel_closeup.png");
      if (canvas_) canvas_->applyCameraPreset(3);
      snapCameraToTarget();
      redrawAllViews();
    }
    else if (screenshotTick_ == 20) {
      takeScreenshot().save(screenshotDir_ + "/shot_master_closeup.png");
      if (canvas_) canvas_->applyCameraPreset(4);
      snapCameraToTarget();
      redrawAllViews();
    }
    else if (screenshotTick_ == 24) {
      takeScreenshot().save(screenshotDir_ + "/shot_master_outboard.png");
      close();
    }
  }

  void toggleMultitrackWindow() {
    if (!multitrackWindow_)
      return;
    if (multitrackWindow_->isShowing()) {
      multitrackWindow_->hide();
    }
    else {
      multitrackWindow_->show(120_px, 140_px, 1120_px, 560_px);
    }
  }

  void redrawAllViews() {
    if (canvas_) canvas_->redraw();
    if (titleBar_) titleBar_->redraw();
    if (transportHud_) transportHud_->redraw();
    if (multitrackWindow_ && multitrackWindow_->isShowing())
      multitrackWindow_->redraw();
  }

  void updateDemoPlaybackAndMeters(float dt) {
    const float clampedDt = std::clamp(dt, 0.001f, 0.05f);
    if (state_.isPlaying) {
      state_.playheadSec += static_cast<double>(clampedDt);
      if (state_.isLooping && state_.playheadSec >= state_.loopEndSec)
        state_.playheadSec = state_.loopStartSec;
      else if (state_.playheadSec >= state_.sessionLengthSec)
        state_.playheadSec = 0.0;
    }

    const float t = static_cast<float>(state_.playheadSec);
    float sumL = 0.0f;
    float sumR = 0.0f;
    int activeChannels = 0;

    for (size_t i = 0; i < state_.strips.size(); ++i) {
      auto& s = state_.strips[i];
      float target = 0.0f;
      if (state_.isPlaying) {
        const float wave = 0.5f + 0.5f * std::sin(t * (4.5f + 0.9f * static_cast<float>(i % 5)) +
                                                  static_cast<float>(i) * 1.1f);
        const float drive = (s.mode == InputMode::Mtr || s.mode == InputMode::Daw) ? 0.78f : 0.12f;
        target = std::clamp(drive * (0.35f + 0.65f * wave) * (0.4f + s.gain), 0.0f, 1.0f);
      }
      s.meterPeak += (target - s.meterPeak) * std::clamp(clampedDt * 14.0f, 0.0f, 1.0f);
      s.peakClip = (s.meterPeak > 0.94f);

      if (!s.mute && s.mainAssign) {
        const float postFader = s.meterPeak * s.fader;
        sumL += postFader * (1.0f - std::max(0.0f, s.pan - 0.5f) * 1.4f);
        sumR += postFader * (1.0f - std::max(0.0f, 0.5f - s.pan) * 1.4f);
        ++activeChannels;
      }
    }

    const float norm = activeChannels > 0 ? (1.0f / std::sqrt(static_cast<float>(activeChannels))) : 0.0f;
    float targetL = state_.mainMute ? 0.0f : (sumL * norm * state_.mainFader * 1.15f);
    float targetR = state_.mainMute ? 0.0f : (sumR * norm * state_.mainFader * 1.15f);
    if (state_.safetyLimiterOn) {
      targetL = std::min(targetL, 0.91f);
      targetR = std::min(targetR, 0.91f);
    }

    state_.mainMeterL += (std::clamp(targetL, 0.0f, 1.0f) - state_.mainMeterL) * 0.25f;
    state_.mainMeterR += (std::clamp(targetR, 0.0f, 1.0f) - state_.mainMeterR) * 0.25f;

    for (auto& u : state_.outboard) {
      const float uTarget = (state_.isPlaying && !u.bypass) ? (state_.mainMeterL * u.knob1 * 1.1f) : 0.0f;
      u.meterL += (std::clamp(uTarget, 0.0f, 1.0f) - u.meterL) * 0.22f;
      u.meterR += (std::clamp(uTarget * 0.95f, 0.0f, 1.0f) - u.meterR) * 0.22f;
    }

    if (state_.isPlaying) {
      if (canvas_) canvas_->redraw();
      if (transportHud_) transportHud_->redraw();
      if (multitrackWindow_ && multitrackWindow_->isShowing())
        multitrackWindow_->redraw();
    }
  }

  SpikeState state_;
  SpikeAssets assets_;
  std::string screenshotDir_;
  int screenshotTick_ = 0;
  std::unique_ptr<TitleBarFrame> titleBar_;
  std::unique_ptr<StudioCanvasFrame> canvas_;
  std::unique_ptr<TransportHudFrame> transportHud_;
  std::unique_ptr<MultitrackWindow> multitrackWindow_;
  std::chrono::steady_clock::time_point lastTick_;
};

} // namespace consolelab::spike

static int runConsoleLabSpike(const std::filesystem::path& exeDir, const std::string& screenshotDir) {
  consolelab::spike::ConsoleLabSpikeApp app(exeDir, screenshotDir);
  app.show(1600_px, 960_px);
  app.runEventLoop();
  return 0;
}

#ifdef _WIN32
int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
  wchar_t buf[MAX_PATH]{};
  GetModuleFileNameW(nullptr, buf, MAX_PATH);
  std::string screenshotDir;

  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv) {
    for (int i = 1; i + 1 < argc; ++i) {
      if (std::wstring(argv[i]) == L"--screenshot") {
        std::filesystem::path p(argv[i + 1]);
        screenshotDir = p.string();
      }
    }
    LocalFree(argv);
  }

  return runConsoleLabSpike(std::filesystem::path(buf).parent_path(), screenshotDir);
}
#else
int main(int argc, char** argv) {
  std::filesystem::path exeDir = argv && argv[0]
                                     ? std::filesystem::path(argv[0]).parent_path()
                                     : std::filesystem::current_path();
  std::string screenshotDir;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--screenshot")
      screenshotDir = argv[i + 1];
  }
  return runConsoleLabSpike(exeDir, screenshotDir);
}
#endif
