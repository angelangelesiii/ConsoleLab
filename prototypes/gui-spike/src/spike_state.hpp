// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace consolelab::spike {

enum class StripKind {
  MonoMicLine,
  StereoLine,
  StereoUtility,
};

enum class InputMode {
  Live = 0,
  Daw = 1,
  Mtr = 2,
};

struct ChannelStripState {
  int index = 0;
  std::string label;
  StripKind kind = StripKind::MonoMicLine;
  InputMode mode = InputMode::Mtr;

  float gain = 0.42f;
  bool lowCut100 = false;
  bool instHiZ = false;
  float comp = 0.0f;
  float eqHigh = 0.5f;
  float eqMidGain = 0.5f;
  float eqMidFreq = 0.5f;
  float eqLow = 0.5f;

  float mon1 = 0.0f;
  bool mon1Pre = true;
  float mon2 = 0.0f;
  bool mon2Pre = true;
  float aux3 = 0.0f;
  bool aux3Pre = true;
  float aux4 = 0.0f;
  bool aux4Pre = false;
  float fxSend = 0.0f;
  float pan = 0.5f;

  bool recArm = false;
  bool mute = false;
  bool mainAssign = true;
  bool subAssign = false;
  bool pfl = false;
  float fader = 0.74f; // ~0 dB unity

  float meterPeak = 0.0f;
  bool peakClip = false;
};

enum class OutboardKind {
  ReverbR200 = 0,
  SafetyLimiter = 1,
  DualGeq31 = 2,
  StereoBusComp = 3,
};

struct OutboardUnit {
  std::string id;
  std::string brand;
  std::string model;
  OutboardKind kind = OutboardKind::ReverbR200;

  float worldX = 0.0f;
  float worldY = 0.0f;
  float worldW = 1176.0f; // 420 mm * 2.8
  float worldH = 268.8f;  // 96 mm * 2.8 (1U/2U pro rack proportions)

  int programIdx = 3;
  float knob1 = 0.58f;
  float knob2 = 0.42f;
  float knob3 = 0.64f;
  float knob4 = 0.28f;
  float knob5 = 0.75f;
  bool bypass = false;
  float meterL = 0.0f;
  float meterR = 0.0f;
};

struct PatchJack {
  std::string id;
  std::string deviceId;
  std::string label;
  float worldX = 0.0f;
  float worldY = 0.0f;
  bool isOutput = false;
  bool isXlr = false;
};

struct PatchCable {
  std::string fromJackId;
  std::string toJackId;
  uint32_t colorArgb = 0xffe07a2c;
};

struct MultitrackTrack {
  std::string name;
  std::string channelTarget;
  uint32_t colorArgb = 0xff4c9aff;
  bool muted = false;
  bool soloed = false;
  float clipStartSec = 0.0f;
  float clipEndSec = 32.0f;
  uint32_t waveSeed = 1;
};

struct SpikeState {
  // Physical millimeter scale for 5-Aux Solis M-24 (606 mm W x 552 mm D)
  static constexpr float kMm = 2.8f;
  static constexpr float kConsoleMmW = 606.0f;
  static constexpr float kConsoleMmH = 552.0f;
  static constexpr float kConsoleW = kConsoleMmW * kMm;
  static constexpr float kConsoleH = kConsoleMmH * kMm;

  // Camera state
  float camX = kConsoleW * 0.5f;
  float camY = kConsoleH * 0.5f;
  float camZoom = 0.58f;
  float targetX = kConsoleW * 0.5f;
  float targetY = kConsoleH * 0.5f;
  float targetZoom = 0.58f;
  bool cameraInitialized = false;
  int activePreset = 1;

  // Console config (4 Auxes + 1 FX = 5 Auxes total on M-24 / M-32)
  int channelCountOption = 24;
  int auxCountOption = 5;
  bool teachingAids = false;

  // Strips (12 mono + 4 stereo + 1 utility = 17 strips)
  std::vector<ChannelStripState> strips;

  // Master section
  std::array<float, 7> geqBands { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
  bool geqOn = true;
  bool geqToMon = false;
  bool phantom48v = true;
  int fxProgramIdx = 3;
  bool fxMute = false;
  float fxToMon1 = 0.28f;
  float fxToMon2 = 0.22f;
  float aux3Master = 0.68f;
  float aux4Master = 0.65f;
  float fxReturn = 0.68f;
  float aflPflMaster = 0.72f;
  float crLevel = 0.65f;
  float phonesLevel = 0.55f;
  bool mainPcBus = false;
  bool utilOn = true;
  bool utilPair = false;
  int crSource = 0; // 0 = MAIN, 1 = SUB, 2 = AUX

  // Bottom 6 aligned 100mm Master Faders: SUB, AUX 1, AUX 2, AUX 3, AUX 4, MAIN
  float subFader = 0.74f;
  float mon1Fader = 0.72f;
  float mon2Fader = 0.68f;
  float aux3Fader = 0.66f;
  float aux4Fader = 0.64f;
  float mainFader = 0.74f;
  bool subMute = false;
  bool subToMain = true;
  bool mon1Mute = false;
  bool mon1Afl = false;
  bool mon2Mute = false;
  bool mon2Afl = false;
  bool aux3Mute = false;
  bool aux3Afl = false;
  bool aux4Mute = false;
  bool aux4Afl = false;
  bool mainMute = false;

  float mainMeterL = 0.0f;
  float mainMeterR = 0.0f;

  // Outboard units on free-space studio canvas
  std::vector<OutboardUnit> outboard;
  int nextOutboardSerial = 2;

  // Dynamic jack registry & cables
  std::vector<PatchJack> jacks;
  std::vector<PatchCable> cables;

  bool draggingCable = false;
  std::string dragStartJackId;
  float dragCursorWorldX = 0.0f;
  float dragCursorWorldY = 0.0f;

  // Live hover/drag readout
  std::string activeTooltip;
  float tooltipScreenX = 0.0f;
  float tooltipScreenY = 0.0f;
  bool showTooltip = false;

  // Floating Transport HUD & Demo Playback
  bool isPlaying = true;
  bool isLooping = true;
  double playheadSec = 6.2;
  double loopStartSec = 4.0;
  double loopEndSec = 28.0;
  double sessionLengthSec = 40.0;
  bool showBarsBeats = false;
  bool safetyLimiterOn = true;
  bool multitrackOpen = false;

  float hudX = -1.0f;
  float hudY = -1.0f;

  // Multitrack window timeline state
  std::vector<MultitrackTrack> tracks;
  int gridSnapIndex = 1;
  float multitrackZoom = 1.0f;

  void initDemoSession() {
    strips.clear();
    for (int i = 0; i < 12; ++i) {
      ChannelStripState s;
      s.index = i;
      s.label = std::to_string(i + 1);
      s.kind = StripKind::MonoMicLine;
      s.mode = (i < 8) ? InputMode::Mtr : InputMode::Live;
      s.gain = 0.38f + 0.025f * static_cast<float>(i % 4);
      s.lowCut100 = (i == 1 || i >= 4);
      s.comp = (i < 4) ? 0.36f : 0.18f;
      s.eqHigh = 0.54f;
      s.eqMidGain = (i == 0) ? 0.44f : 0.52f;
      s.eqMidFreq = 0.44f + 0.05f * static_cast<float>(i % 5);
      s.eqLow = (i == 0 || i == 3) ? 0.58f : 0.5f;
      s.mon1 = (i < 6) ? 0.42f : 0.14f;
      s.mon2 = (i == 6) ? 0.55f : 0.12f;
      s.aux3 = (i % 3 == 0) ? 0.36f : 0.08f;
      s.aux4 = (i == 1 || i == 4) ? 0.44f : 0.05f;
      s.fxSend = (i == 1 || i == 6) ? 0.48f : 0.12f;
      s.pan = (i == 2) ? 0.35f : (i == 4 ? 0.65f : 0.5f);
      s.fader = 0.70f + 0.02f * static_cast<float>((i + 1) % 3);
      strips.push_back(s);
    }

    const char* stereoLabels[] = { "13/14", "15/16", "17/18", "19/20" };
    for (int i = 0; i < 4; ++i) {
      ChannelStripState s;
      s.index = 12 + i;
      s.label = stereoLabels[i];
      s.kind = StripKind::StereoLine;
      s.mode = (i == 3) ? InputMode::Live : InputMode::Mtr;
      s.gain = 0.42f;
      s.fxSend = (i < 2) ? 0.24f : 0.0f;
      s.fader = (i == 3) ? 0.74f : 0.68f;
      strips.push_back(s);
    }

    {
      ChannelStripState util;
      util.index = 16;
      util.label = "21/22";
      util.kind = StripKind::StereoUtility;
      util.mode = InputMode::Daw;
      util.gain = 0.45f;
      util.fader = 0.62f;
      strips.push_back(util);
    }

    geqBands = { 0.53f, 0.48f, 0.50f, 0.54f, 0.51f, 0.56f, 0.52f };

    outboard.clear();
    OutboardUnit r200;
    r200.id = "r200_1";
    r200.brand = "AURELIA AUDIO";
    r200.model = "R-200 DIGITAL REVERB";
    r200.kind = OutboardKind::ReverbR200;
    r200.worldX = (kConsoleMmW + 30.0f) * kMm;
    r200.worldY = 14.0f * kMm;
    r200.worldW = 416.0f * kMm;
    r200.worldH = 92.0f * kMm;
    r200.programIdx = 3;
    r200.knob1 = 0.60f;
    r200.knob2 = 0.48f;
    r200.knob3 = 0.65f;
    r200.knob4 = 0.28f;
    r200.knob5 = 0.74f;
    outboard.push_back(r200);

    cables = {
      { "console:fx_send", "r200_1:in_l", 0xffd97724 },
      { "r200_1:out_l", "console:ch19_l", 0xff2f6fd6 },
      { "r200_1:out_r", "console:ch19_r", 0xff169c8e },
    };

    tracks = {
      { "Kick Drum", "-> CH 1", 0xffe05252, false, false, 0.0f, 36.0f, 101 },
      { "Snare Top", "-> CH 2", 0xffe88c38, false, false, 0.0f, 36.0f, 202 },
      { "Overheads L/R", "-> CH 13/14", 0xffd9b44a, false, false, 0.5f, 35.5f, 303 },
      { "Bass DI", "-> CH 4", 0xff4aa876, false, false, 1.0f, 36.0f, 404 },
      { "Elec Guitar L/R", "-> CH 15/16", 0xff4287f5, false, false, 2.0f, 33.0f, 505 },
      { "Vintage Keys", "-> CH 17/18", 0xff8b62e8, false, false, 4.0f, 36.0f, 606 },
      { "Lead Vocal", "-> CH 7", 0xffec5c9b, false, false, 3.2f, 34.0f, 707 },
      { "Backing Vox", "-> CH 8", 0xff3abec9, true, false, 8.0f, 32.0f, 808 },
    };
  }

  void zeroBoard() {
    for (auto& s : strips) {
      s.gain = 0.25f;
      s.lowCut100 = false;
      s.comp = 0.0f;
      s.eqHigh = 0.5f;
      s.eqMidGain = 0.5f;
      s.eqMidFreq = 0.5f;
      s.eqLow = 0.5f;
      s.mon1 = 0.0f;
      s.mon1Pre = true;
      s.mon2 = 0.0f;
      s.mon2Pre = true;
      s.aux3 = 0.0f;
      s.aux4 = 0.0f;
      s.fxSend = 0.0f;
      s.pan = 0.5f;
      s.mute = false;
      s.mainAssign = true;
      s.subAssign = false;
      s.pfl = false;
      s.fader = 0.0f;
    }
    geqBands = { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
    geqOn = false;
    fxToMon1 = 0.0f;
    fxToMon2 = 0.0f;
    fxReturn = 0.0f;
    subFader = 0.74f;
    mon1Fader = 0.74f;
    mon2Fader = 0.74f;
    mainFader = 0.74f;
    subMute = false;
    mon1Mute = false;
    mon2Mute = false;
    mainMute = false;
  }

  void addOutboardUnit(OutboardKind kind) {
    OutboardUnit unit;
    const int idx = nextOutboardSerial++;
    const float offsetMmY = 76.0f + static_cast<float>(outboard.size()) * 118.0f;
    unit.worldX = (kConsoleMmW + 34.0f) * kMm;
    unit.worldY = offsetMmY * kMm;
    unit.worldW = 416.0f * kMm;
    unit.worldH = 92.0f * kMm;
    unit.kind = kind;

    switch (kind) {
      case OutboardKind::ReverbR200:
        unit.id = "r200_" + std::to_string(idx);
        unit.brand = "AURELIA AUDIO";
        unit.model = "R-200 DIGITAL REVERB";
        unit.programIdx = 3;
        break;
      case OutboardKind::SafetyLimiter:
        unit.id = "lim_" + std::to_string(idx);
        unit.brand = "SOLIS PROTECTION";
        unit.model = "SL-1 OUTPUT LIMITER";
        unit.knob1 = 0.55f;
        unit.knob2 = 0.40f;
        unit.knob5 = 0.85f;
        break;
      case OutboardKind::DualGeq31:
        unit.id = "geq_" + std::to_string(idx);
        unit.brand = "VEKTOR AUDIO";
        unit.model = "EQ-231 GRAPHIC EQ";
        break;
      case OutboardKind::StereoBusComp:
        unit.id = "comp_" + std::to_string(idx);
        unit.brand = "SOLIS AUDIO";
        unit.model = "SC-2 BUS COMPRESSOR";
        break;
    }
    outboard.push_back(std::move(unit));
  }

  const PatchJack* findJack(const std::string& id) const {
    for (const auto& j : jacks) {
      if (j.id == id)
        return &j;
    }
    return nullptr;
  }
};

} // namespace consolelab::spike
