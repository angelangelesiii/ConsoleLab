// SPDX-License-Identifier: GPL-3.0-or-later
#include "studio_canvas.hpp"

#include "skeuo_draw.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace consolelab::spike {

namespace {

constexpr float kMm = SpikeState::kMm;
constexpr float kMinZoom = 0.24f;
constexpr float kMaxZoom = 3.20f;

// 5-Aux Solis M-24 CAD Millimeter Geometry (606.0 mm W x 552.0 mm D)
constexpr float kWoodW        = 17.5f;
constexpr float kMetalLeft    = 17.5f;
constexpr float kMetalRight   = 588.5f;
constexpr float kTopLipH      = 11.0f;
constexpr float kBotLipTop    = 531.0f;

constexpr float kStripStartX  = 22.0f;
constexpr float kStripW       = 25.18f;  // 17 identical-width strips = 428.06 mm (22.0 .. 450.06)
constexpr float kMasterX      = 453.0f;  // 6 equal 22.0 mm Master fader columns (453.0 .. 585.0)
constexpr float kMasterW      = 132.0f;
constexpr float kMasterColW   = 22.0f;

// Vertical CAD Y-coordinates (mm)
constexpr float kY_Xlr        = 24.5f;
constexpr float kY_Trs1       = 51.5f;
constexpr float kY_Trs2       = 73.5f;
constexpr float kY_ChBarTop   = 87.5f;
constexpr float kY_ChBarH     = 6.4f;

constexpr float kY_Gain       = 105.0f;
constexpr float kY_LowCut     = 120.2f;
constexpr float kY_ModeTop    = 131.0f;
constexpr float kY_ModeH      = 15.5f;
constexpr float kY_ModeSw     = 138.2f;

constexpr float kY_Comp       = 156.5f;
constexpr float kY_EqTop      = 167.0f;
constexpr float kY_EqBot      = 243.5f;
constexpr float kY_EqHigh     = 176.5f;
constexpr float kY_EqFreq     = 195.0f;
constexpr float kY_EqMidMono  = 213.5f;
constexpr float kY_EqMidSt    = 204.5f;
constexpr float kY_EqLow      = 232.0f;

// 4 Auxes + 1 FX Send = 5 Auxes Total!
constexpr float kY_Aux1       = 253.5f;
constexpr float kY_Aux2       = 272.0f;
constexpr float kY_Aux3       = 290.5f;
constexpr float kY_Aux4       = 309.0f;
constexpr float kY_Fx         = 327.5f;
constexpr float kY_Pan        = 349.0f;

constexpr float kY_FaderBay   = 360.0f;
constexpr float kY_RecSw      = 366.5f;
constexpr float kY_MuteRow    = 379.5f;
constexpr float kY_SlotTop    = 391.0f;
constexpr float kY_SlotH      = 113.0f;
constexpr float kY_MainSw     = 465.5f;
constexpr float kY_SubSw      = 482.0f;
constexpr float kY_PflSw      = 499.0f;
constexpr float kY_BotNum     = 519.5f;

// Authentic chunky full-scale cylindrical studio knobs (~64-66% of strip width!)
constexpr float kKnobMainD    = 15.6f;
constexpr float kKnobStripD   = 14.8f;
constexpr float kXlrD         = 20.6f;
constexpr float kTrsD         = 12.2f;

const std::array<const char*, 16> kFxPrograms = {
  "1 SMALL HALL",   "2 LARGE HALL",   "3 SMALL ROOM",  "4 LARGE ROOM",
  "5 PLATE",        "6 STUDIO",       "7 LIVE",        "8 SHORT DELAY",
  "9 DELAY",        "10 PING PONG",   "11 CHORUS",     "12 FLANGER",
  "13 DLY+S.HALL",  "14 DLY+L.HALL",  "15 CHR+S.HALL", "16 CHR+L.HALL",
};

const std::array<const char*, 6> kReverbPrograms = {
  "01 CONCERT HALL", "02 STUDIO PLATE", "03 WARM CHAMBER",
  "04 LARGE HALL",   "05 VOCAL ROOM",   "06 CATHEDRAL",
};

const std::array<uint32_t, 5> kCablePalette = {
  0xffd97724, 0xff2f6fd6, 0xff169c8e, 0xffc83842, 0xff7c54d4,
};

float mmToW(float mm) { return mm * kMm; }

} // namespace

StudioCanvasFrame::StudioCanvasFrame(SpikeState& state, SpikeAssets& assets)
    : state_(state), assets_(assets) {
  setAcceptsKeystrokes(true);
  rebuildLayout();
}

visage::Point StudioCanvasFrame::worldToScreen(float wx, float wy) const {
  return {
    width() * 0.5f + (wx - state_.camX) * state_.camZoom,
    height() * 0.5f + (wy - state_.camY) * state_.camZoom,
  };
}

visage::Point StudioCanvasFrame::screenToWorld(float sx, float sy) const {
  return {
    state_.camX + (sx - width() * 0.5f) / state_.camZoom,
    state_.camY + (sy - height() * 0.5f) / state_.camZoom,
  };
}

void StudioCanvasFrame::fitConsoleHorizontally() {
  if (width() <= 10.0f || height() <= 10.0f)
    return;
  const float availW = std::max(320.0f, width() - 48.0f);
  const float availH = std::max(240.0f, height() - 96.0f);
  const float fitZoom = std::clamp(
      std::min(availW / SpikeState::kConsoleW, availH / SpikeState::kConsoleH),
      kMinZoom, 1.35f);
  state_.targetZoom = fitZoom;
  state_.targetX = SpikeState::kConsoleW * 0.5f;
  state_.targetY = SpikeState::kConsoleH * 0.5f + 22.0f / std::max(fitZoom, 0.25f);
  state_.activePreset = 1;
  if (!state_.cameraInitialized) {
    state_.camX = state_.targetX;
    state_.camY = state_.targetY;
    state_.camZoom = state_.targetZoom;
    state_.cameraInitialized = true;
  }
}

void StudioCanvasFrame::applyCameraPreset(int presetIndex) {
  state_.activePreset = presetIndex;
  const float availW = std::max(320.0f, width() - 40.0f);
  const float availH = std::max(240.0f, height() - 74.0f);

  switch (presetIndex) {
    case 1:
      fitConsoleHorizontally();
      break;
    case 2: // Input Channels 1-8 close-up (knobs, 5-aux sends, ridged faders)
      state_.targetX = mmToW(126.0f);
      state_.targetY = mmToW(290.0f);
      state_.targetZoom = std::clamp(availH / mmToW(340.0f), 0.78f, 2.2f);
      break;
    case 3: // Master Section close-up (Male XLRs, 5 Aux Outs, GEQ, OLED, 5 Aux Masters, 6 Master Faders)
      state_.targetX = mmToW(514.0f);
      state_.targetY = mmToW(276.0f);
      state_.targetZoom = std::clamp(availH / mmToW(360.0f), 0.75f, 2.2f);
      break;
    case 4: { // Entire Desk + Outboard Reverb
      float totalW = SpikeState::kConsoleW;
      for (const auto& u : state_.outboard)
        totalW = std::max(totalW, u.worldX + u.worldW + 40.0f);
      state_.targetZoom = std::clamp(
          std::min(availW / (totalW + 40.0f), availH / (SpikeState::kConsoleH + 40.0f)),
          kMinZoom, 1.0f);
      state_.targetX = totalW * 0.5f;
      state_.targetY = SpikeState::kConsoleH * 0.5f + 14.0f / std::max(state_.targetZoom, 0.25f);
      break;
    }
    default:
      fitConsoleHorizontally();
      break;
  }
  redraw();
}

void StudioCanvasFrame::resized() {
  if (!state_.cameraInitialized)
    fitConsoleHorizontally();
}

void StudioCanvasFrame::stepAnimation(float dtSeconds) {
  const float dt = std::clamp(dtSeconds, 0.001f, 0.05f);
  const float alpha = 1.0f - std::exp(-13.5f * dt);
  bool changed = false;

  if (std::abs(state_.targetX - state_.camX) > 0.05f ||
      std::abs(state_.targetY - state_.camY) > 0.05f ||
      std::abs(state_.targetZoom - state_.camZoom) > 0.0004f) {
    state_.camX += (state_.targetX - state_.camX) * alpha;
    state_.camY += (state_.targetY - state_.camY) * alpha;
    state_.camZoom += (state_.targetZoom - state_.camZoom) * alpha;
    changed = true;
  }

  if (changed || state_.isPlaying)
    redraw();
}

void StudioCanvasFrame::rebuildLayout() {
  controls_.clear();
  state_.jacks.clear();
  outboardRects_.clear();

  auto addKnob = [&](const std::string& id, const std::string& label, float mmX, float mmY,
                     float mmD, float* target, float defVal) {
    const float w = mmToW(mmD);
    controls_.push_back({ id, label, ControlKind::Knob,
                          mmToW(mmX) - w * 0.5f, mmToW(mmY) - w * 0.5f, w, w,
                          target, nullptr, nullptr, defVal, 0, -1 });
  };
  auto addBtn = [&](const std::string& id, const std::string& label, float mmX, float mmY,
                    float mmW, float mmH, bool* target) {
    controls_.push_back({ id, label, ControlKind::Button,
                          mmToW(mmX), mmToW(mmY), mmToW(mmW), mmToW(mmH),
                          nullptr, target, nullptr, 0.0f, 0, -1 });
  };
  auto addFader = [&](const std::string& id, const std::string& label, float slotMmX, float slotMmY,
                      float slotMmH, float* target, float defVal) {
    controls_.push_back({ id, label, ControlKind::Fader,
                          mmToW(slotMmX - 6.0f), mmToW(slotMmY - 4.0f),
                          mmToW(12.0f), mmToW(slotMmH + 8.0f),
                          target, nullptr, nullptr, defVal, 0, -1 });
  };

  // --- 17 Identical-Width Input Strips (1..12, 13/14..19/20, 21/22) ---
  for (size_t i = 0; i < state_.strips.size(); ++i) {
    auto& s = state_.strips[i];
    const float sx = kStripStartX + static_cast<float>(i) * kStripW;
    const float cx = sx + kStripW * 0.5f;
    const std::string pfx = "ch" + std::to_string(i + 1) + "_";

    if (s.kind == StripKind::MonoMicLine) {
      state_.jacks.push_back({ "console:" + pfx + "mic", "console", "CH " + s.label + " MIC XLR",
                               mmToW(cx), mmToW(kY_Xlr), false, true });
      state_.jacks.push_back({ "console:" + pfx + "line", "console", "CH " + s.label + " LINE",
                               mmToW(cx), mmToW(kY_Trs1), false, false });
      if (i < 2) {
        state_.jacks.push_back({ "console:" + pfx + "ins", "console", "CH " + s.label + " INSERT",
                                 mmToW(cx), mmToW(kY_Trs2), false, false });
      }
    }
    else if (s.kind == StripKind::StereoLine) {
      const std::string idBase = (i == 15) ? "ch19" : ("st" + std::to_string(i + 1));
      state_.jacks.push_back({ "console:" + idBase + "_mic", "console", "CH " + s.label + " MIC XLR",
                               mmToW(cx), mmToW(kY_Xlr), false, true });
      state_.jacks.push_back({ "console:" + idBase + "_l", "console", "CH " + s.label + " L/MONO",
                               mmToW(cx), mmToW(kY_Trs1), false, false });
      state_.jacks.push_back({ "console:" + idBase + "_r", "console", "CH " + s.label + " R",
                               mmToW(cx), mmToW(kY_Trs2), false, false });
    }
    else {
      state_.jacks.push_back({ "console:ch21_l", "console", "CH 21/22 RCA L", mmToW(cx), mmToW(25.0f), false, false });
      state_.jacks.push_back({ "console:ch21_r", "console", "CH 21/22 RCA R", mmToW(cx), mmToW(38.0f), false, false });
      state_.jacks.push_back({ "console:ch21_st", "console", "CH 21/22 STEREO IN", mmToW(cx), mmToW(61.5f), false, false });
    }

    if (s.kind != StripKind::StereoUtility) {
      addKnob(pfx + "gain", "CH " + s.label + " GAIN", cx, kY_Gain, kKnobMainD, &s.gain, 0.35f);
      addBtn(pfx + "hpf", "CH " + s.label + " LOW CUT 100Hz",
             cx - 7.8f, kY_LowCut - 2.2f, 5.2f, 4.4f, &s.lowCut100);
      if (i < 2) {
        addBtn(pfx + "inst", "CH " + s.label + " INST Hi-Z",
               cx + 2.6f, kY_LowCut - 2.2f, 5.2f, 4.4f, &s.instHiZ);
      }
    }

    controls_.push_back({ pfx + "mode", "CH " + s.label + " INPUT MODE", ControlKind::ModeCycle,
                          mmToW(cx - 8.5f), mmToW(kY_ModeTop + 2.0f), mmToW(17.0f), mmToW(11.5f),
                          nullptr, nullptr, &s.mode, 0.0f, 0, -1 });

    if (s.kind == StripKind::MonoMicLine) {
      addKnob(pfx + "comp", "CH " + s.label + " COMP", cx, kY_Comp, kKnobStripD, &s.comp, 0.0f);
      addKnob(pfx + "eq_hi", "CH " + s.label + " EQ HIGH", cx, kY_EqHigh, kKnobStripD, &s.eqHigh, 0.5f);
      addKnob(pfx + "eq_frq", "CH " + s.label + " EQ FREQ", cx, kY_EqFreq, kKnobStripD, &s.eqMidFreq, 0.5f);
      addKnob(pfx + "eq_mid", "CH " + s.label + " EQ MID", cx, kY_EqMidMono, kKnobStripD, &s.eqMidGain, 0.5f);
      addKnob(pfx + "eq_lo", "CH " + s.label + " EQ LOW", cx, kY_EqLow, kKnobStripD, &s.eqLow, 0.5f);
    }
    else if (s.kind == StripKind::StereoLine) {
      addKnob(pfx + "eq_hi", "CH " + s.label + " EQ HIGH", cx, kY_EqHigh, kKnobStripD, &s.eqHigh, 0.5f);
      addKnob(pfx + "eq_mid", "CH " + s.label + " EQ MID", cx, kY_EqMidSt, kKnobStripD, &s.eqMidGain, 0.5f);
      addKnob(pfx + "eq_lo", "CH " + s.label + " EQ LOW", cx, kY_EqLow, kKnobStripD, &s.eqLow, 0.5f);
    }
    else {
      addBtn("util_on", "CH 21/22 AUX ON", cx - 3.2f, 198.0f, 6.4f, 5.4f, &state_.utilOn);
      addBtn("util_pair", "CH 21/22 LINK", cx - 3.2f, 224.0f, 6.4f, 5.4f, &state_.utilPair);
    }

    // 5 AUX / FX SENDS + PAN (ALL 17 strips!)
    addKnob(pfx + "aux1", "CH " + s.label + " AUX 1", cx, kY_Aux1, kKnobStripD, &s.mon1, 0.0f);
    addKnob(pfx + "aux2", "CH " + s.label + " AUX 2", cx, kY_Aux2, kKnobStripD, &s.mon2, 0.0f);
    addKnob(pfx + "aux3", "CH " + s.label + " AUX 3", cx, kY_Aux3, kKnobStripD, &s.aux3, 0.0f);
    addKnob(pfx + "aux4", "CH " + s.label + " AUX 4", cx, kY_Aux4, kKnobStripD, &s.aux4, 0.0f);
    addKnob(pfx + "fx",   "CH " + s.label + " FX (AUX 5)", cx, kY_Fx, kKnobStripD, &s.fxSend, 0.0f);
    addKnob(pfx + "pan",  "CH " + s.label + (s.kind == StripKind::MonoMicLine ? " PAN" : " BAL"),
            cx, kY_Pan, kKnobMainD, &s.pan, 0.5f);

    // 100mm Fader & Side Routing Bay
    addBtn(pfx + "rec",  "CH " + s.label + " REC",  cx - 4.6f, kY_RecSw - 2.5f, 9.2f, 5.0f, &s.recArm);
    addBtn(pfx + "mute", "CH " + s.label + " MUTE", sx + 16.3f, kY_MuteRow - 2.3f, 5.4f, 4.6f, &s.mute);
    addFader(pfx + "fader", "CH " + s.label + " FADER", sx + 8.6f, kY_SlotTop, kY_SlotH, &s.fader, 0.74f);
    addBtn(pfx + "main", "CH " + s.label + " MAIN", sx + 16.5f, kY_MainSw - 2.3f, 5.4f, 4.6f, &s.mainAssign);
    addBtn(pfx + "sub",  "CH " + s.label + " SUB",  sx + 16.5f, kY_SubSw - 2.3f, 5.4f, 4.6f, &s.subAssign);
    addBtn(pfx + "pfl",  "CH " + s.label + " PFL",  sx + 16.5f, kY_PflSw - 2.3f, 5.4f, 4.6f, &s.pfl);
  }

  // --- Master Section I/O Jacks (SUB L/R, FOOTSW, 2x MAIN XLR, 5x AUX OUT TRS, CR L/R, PHONES) ---
  state_.jacks.push_back({ "console:sub_l", "console", "SUB OUT L", mmToW(465.5f), mmToW(32.0f), true, false });
  state_.jacks.push_back({ "console:sub_r", "console", "SUB OUT R", mmToW(465.5f), mmToW(54.0f), true, false });
  state_.jacks.push_back({ "console:footsw", "console", "FOOTSWITCH", mmToW(465.5f), mmToW(76.0f), false, false });

  state_.jacks.push_back({ "console:main_l", "console", "MAIN OUT L XLR", mmToW(510.0f), mmToW(26.5f), true, true });
  state_.jacks.push_back({ "console:main_r", "console", "MAIN OUT R XLR", mmToW(554.0f), mmToW(26.5f), true, true });

  // 5 Aux Outputs (AUX 1..4 + FX SEND)
  state_.jacks.push_back({ "console:mon1_out", "console", "AUX 1 OUT", mmToW(490.0f), mmToW(54.0f), true, false });
  state_.jacks.push_back({ "console:mon2_out", "console", "AUX 2 OUT", mmToW(511.0f), mmToW(54.0f), true, false });
  state_.jacks.push_back({ "console:aux3_out", "console", "AUX 3 OUT", mmToW(532.0f), mmToW(54.0f), true, false });
  state_.jacks.push_back({ "console:aux4_out", "console", "AUX 4 OUT", mmToW(553.0f), mmToW(54.0f), true, false });
  state_.jacks.push_back({ "console:fx_send",  "console", "FX (AUX 5) OUT", mmToW(574.0f), mmToW(54.0f), true, false });

  state_.jacks.push_back({ "console:cr_l",   "console", "CONTROL ROOM L", mmToW(502.0f), mmToW(76.0f), true, false });
  state_.jacks.push_back({ "console:cr_r",   "console", "CONTROL ROOM R", mmToW(534.0f), mmToW(76.0f), true, false });
  state_.jacks.push_back({ "console:phones", "console", "PHONES OUT",     mmToW(568.0f), mmToW(76.0f), true, false });

  // 7-Band Master Stereo Graphic EQ + Phantom + Ext Limiter
  const char* geqNames[7] = { "125Hz", "250Hz", "500Hz", "1kHz", "2kHz", "4kHz", "8kHz" };
  for (int b = 0; b < 7; ++b) {
    const float bx = 466.0f + static_cast<float>(b) * 11.2f;
    controls_.push_back({ "geq_" + std::to_string(b), std::string("MASTER GEQ ") + geqNames[b],
                          ControlKind::GeqSlider, mmToW(bx - 4.0f), mmToW(103.0f),
                          mmToW(8.0f), mmToW(36.0f),
                          &state_.geqBands[b], nullptr, nullptr, 0.5f, 0, -1 });
  }
  addBtn("geq_dest",   "GEQ AUX / MAIN",       486.0f, 146.5f, 6.2f, 4.6f, &state_.geqToMon);
  addBtn("geq_in",     "GEQ IN / BYPASS",      526.0f, 146.5f, 6.2f, 4.6f, &state_.geqOn);
  addBtn("phantom_48", "PHANTOM +48V",         568.0f, 102.0f, 6.4f, 5.2f, &state_.phantom48v);
  addBtn("ext_lim",    "OUTPUT SAFETY LIMITER", 554.0f, 122.0f, 26.0f, 29.0f, &state_.safetyLimiterOn);

  // Recessed OLED Transport / Jog Controls
  controls_.push_back({ "fx_jog", "MULTI JOG (NEXT FX)", ControlKind::ActionBtn,
                        mmToW(468.0f), mmToW(222.0f), mmToW(16.0f), mmToW(16.0f),
                        nullptr, nullptr, nullptr, 0.0f, 2, -1 });
  controls_.push_back({ "oled_stop", "CONSOLE STOP", ControlKind::ActionBtn,
                        mmToW(502.0f), mmToW(230.0f), mmToW(16.0f), mmToW(9.0f),
                        nullptr, nullptr, nullptr, 0.0f, 5, -1 });
  controls_.push_back({ "oled_play", "CONSOLE PLAY/PAUSE", ControlKind::ActionBtn,
                        mmToW(522.0f), mmToW(230.0f), mmToW(16.0f), mmToW(9.0f),
                        nullptr, nullptr, nullptr, 0.0f, 6, -1 });

  // 5 Row-Aligned Master Aux / FX Knobs (EXACT Y alignment with Channel AUX 1..4 & FX!)
  addKnob("m_aux1_kn", "AUX 1 MASTER", 466.0f, kY_Aux1, kKnobStripD, &state_.fxToMon1,   0.70f);
  addKnob("m_aux2_kn", "AUX 2 MASTER", 466.0f, kY_Aux2, kKnobStripD, &state_.fxToMon2,   0.70f);
  addKnob("m_aux3_kn", "AUX 3 MASTER", 466.0f, kY_Aux3, kKnobStripD, &state_.aux3Master, 0.68f);
  addKnob("m_aux4_kn", "AUX 4 MASTER", 466.0f, kY_Aux4, kKnobStripD, &state_.aux4Master, 0.65f);
  addKnob("fx_lvl",    "FX RETURN",    466.0f, kY_Fx,   kKnobStripD, &state_.fxReturn,   0.68f);

  addBtn("fx_mute", "FX MUTE", 483.5f, 268.0f, 5.6f, 4.6f, &state_.fxMute);
  controls_.push_back({ "fx_sel", "FX PROGRAM SELECT", ControlKind::ActionBtn,
                        mmToW(483.5f), mmToW(292.0f), mmToW(5.6f), mmToW(4.6f),
                        nullptr, nullptr, nullptr, 0.0f, 2, -1 });

  // Master Monitor Knobs (EXACT Y alignment with PAN row y = 349.0 mm!)
  addKnob("m_afl",    "AFL/PFL MASTER", 502.0f, kY_Pan, kKnobMainD, &state_.aflPflMaster, 0.72f);
  addKnob("m_cr",     "CONTROL ROOM",   534.0f, kY_Pan, kKnobMainD, &state_.crLevel,      0.65f);
  addKnob("m_phones", "PHONES LEVEL",   566.0f, kY_Pan, kKnobMainD, &state_.phonesLevel,  0.55f);

  // 6 Aligned 100mm Master Ridged Faders: SUB, AUX 1, AUX 2, AUX 3, AUX 4, MAIN
  struct MF { const char* id; const char* lbl; const char* mid; float* fv; bool* mv; const char* rid; bool* rv; float ry; };
  const MF mfs[6] = {
    { "sub_fader",  "SUB MASTER FADER",   "sub_mute",  &state_.subFader,  &state_.subMute,  "sub_main",   &state_.subToMain, kY_MainSw },
    { "mon1_fader", "AUX 1 MASTER FADER", "mon1_mute", &state_.mon1Fader, &state_.mon1Mute, "mon1_afl",   &state_.mon1Afl,   kY_PflSw  },
    { "mon2_fader", "AUX 2 MASTER FADER", "mon2_mute", &state_.mon2Fader, &state_.mon2Mute, "mon2_afl",   &state_.mon2Afl,   kY_PflSw  },
    { "aux3_fader", "AUX 3 MASTER FADER", "aux3_mute", &state_.aux3Fader, &state_.aux3Mute, "aux3_afl",   &state_.aux3Afl,   kY_PflSw  },
    { "aux4_fader", "AUX 4 MASTER FADER", "aux4_mute", &state_.aux4Fader, &state_.aux4Mute, "aux4_afl",   &state_.aux4Afl,   kY_PflSw  },
    { "main_fader", "MAIN MASTER FADER",  "main_mute", &state_.mainFader, &state_.mainMute, "main_pcbus", &state_.mainPcBus, kY_RecSw  },
  };
  for (int m = 0; m < 6; ++m) {
    const float mx = kMasterX + static_cast<float>(m) * kMasterColW;
    addBtn(mfs[m].mid, std::string(mfs[m].lbl) + " MUTE", mx + 14.5f, kY_MuteRow - 2.3f, 5.2f, 4.4f, mfs[m].mv);
    addFader(mfs[m].id, mfs[m].lbl, mx + 7.8f, kY_SlotTop, kY_SlotH, mfs[m].fv, 0.74f);
    addBtn(mfs[m].rid, std::string(mfs[m].lbl) + " ROUTE", mx + 14.5f, mfs[m].ry - 2.3f, 5.2f, 4.4f, mfs[m].rv);
  }

  // --- Outboard 1U Rack Units ---
  for (int idx = 0; idx < static_cast<int>(state_.outboard.size()); ++idx) {
    auto& u = state_.outboard[idx];
    outboardRects_.push_back({ idx, u.worldX, u.worldY, u.worldW, u.worldH });

    const float jackY = u.worldY + mmToW(11.0f);
    state_.jacks.push_back({ u.id + ":in_l", u.id, u.model + " IN L", u.worldX + mmToW(232.0f), jackY, false, false });
    state_.jacks.push_back({ u.id + ":in_r", u.id, u.model + " IN R", u.worldX + mmToW(264.0f), jackY, false, false });
    state_.jacks.push_back({ u.id + ":out_l", u.id, u.model + " OUT L", u.worldX + mmToW(324.0f), jackY, true, false });
    state_.jacks.push_back({ u.id + ":out_r", u.id, u.model + " OUT R", u.worldX + mmToW(356.0f), jackY, true, false });

    const float knobY = u.worldY + mmToW(56.0f);
    const float knobD = mmToW(20.0f);
    float* targets[5] = { &u.knob1, &u.knob2, &u.knob3, &u.knob4, &u.knob5 };
    const char* names[5] = { "INPUT", "PRE-DLY", "DECAY", "DAMP", "MIX" };
    for (int k = 0; k < 5; ++k) {
      const float kx = u.worldX + mmToW(196.0f + static_cast<float>(k) * 38.0f);
      controls_.push_back({ u.id + "_k" + std::to_string(k), u.model + " " + names[k],
                            ControlKind::Knob, kx - knobD * 0.5f, knobY - knobD * 0.5f, knobD, knobD,
                            targets[k], nullptr, nullptr, 0.5f, 0, idx });
    }
    controls_.push_back({ u.id + "_byp", u.model + " BYPASS", ControlKind::Button,
                          u.worldX + mmToW(144.0f), u.worldY + mmToW(62.0f), mmToW(24.0f), mmToW(12.0f),
                          nullptr, &u.bypass, nullptr, 0.0f, 0, idx });
    controls_.push_back({ u.id + "_prog", u.model + " PROGRAM", ControlKind::ActionBtn,
                          u.worldX + mmToW(112.0f), u.worldY + mmToW(62.0f), mmToW(24.0f), mmToW(12.0f),
                          nullptr, nullptr, nullptr, 0.0f, 10 + idx, idx });
  }
}

void StudioCanvasFrame::draw(visage::Canvas& canvas) {
  skeuo::drawStudioBackdrop(canvas, width(), height(), state_.camX, state_.camY, state_.camZoom);

  drawSolisConsole(canvas);
  for (int idx = 0; idx < static_cast<int>(state_.outboard.size()); ++idx)
    drawOutboardUnit(canvas, state_.outboard[idx], idx);

  for (const auto& cable : state_.cables) {
    const PatchJack* a = state_.findJack(cable.fromJackId);
    const PatchJack* b = state_.findJack(cable.toJackId);
    if (!a || !b)
      continue;
    const auto p1 = worldToScreen(a->worldX, a->worldY);
    const auto p2 = worldToScreen(b->worldX, b->worldY);
    skeuo::drawPatchCable(canvas, p1.x, p1.y, p2.x, p2.y, cable.colorArgb, state_.camZoom, false);
  }

  if (state_.draggingCable) {
    if (const PatchJack* start = state_.findJack(state_.dragStartJackId)) {
      const auto p1 = worldToScreen(start->worldX, start->worldY);
      const auto p2 = worldToScreen(state_.dragCursorWorldX, state_.dragCursorWorldY);
      skeuo::drawPatchCable(canvas, p1.x, p1.y, p2.x, p2.y, 0xff38bdf8, state_.camZoom, true);
    }
  }

  if (state_.teachingAids)
    drawTeachingOverlay(canvas);

  drawTooltipPill(canvas);
}

void StudioCanvasFrame::drawSolisConsole(visage::Canvas& canvas) {
  const float z = state_.camZoom;
  const float ppm = kMm * z;
  auto pt = [&](float mmX, float mmY) { return worldToScreen(mmToW(mmX), mmToW(mmY)); };
  auto txt = [&](const std::string& str, float mmX, float mmY, float mmW, float mmH,
                 float fontMm, uint32_t col,
                 visage::Font::Justification j = visage::Font::kCenter,
                 bool semi = true, bool mono = false) {
    const auto p = pt(mmX, mmY);
    skeuo::drawSilkscreenText(canvas, assets_, str, p.x, p.y, mmW * ppm, mmH * ppm,
                              fontMm * ppm, col, j, semi, mono);
  };

  const auto cTL = pt(0.0f, 0.0f);
  const float fullH = SpikeState::kConsoleMmH * ppm;
  const float woodW = kWoodW * ppm;

  // 1. Main Matte-Satin Brushed Gunmetal Chassis + Tabletop Shadow
  const auto mTL = pt(kMetalLeft, 0.0f);
  const float mW = (kMetalRight - kMetalLeft) * ppm;
  canvas.setColor(0xc2020305);
  canvas.roundedRectangleShadow(cTL.x + 8.0f * z, cTL.y + 14.0f * z,
                                SpikeState::kConsoleMmW * ppm, fullH,
                                std::max(3.0f, 5.0f * z), std::max(14.0f, 28.0f * z));

  skeuo::drawCyclesPanelSurface(canvas, assets_.cycles().panelGunmetal, mTL.x, mTL.y, mW, fullH, 0xff8e949d);

  // Subtle dark chassis frame top & bottom wrist bevels
  canvas.setBrush(visage::Brush::vertical(
      visage::Color::fromARGB(0xff23272e),
      visage::Color::fromARGB(0xff14171c)));
  canvas.rectangle(mTL.x, mTL.y, mW, kTopLipH * ppm);
  canvas.setColor(0x1effffff);
  canvas.segment(mTL.x, mTL.y + 1.0f, mTL.x + mW, mTL.y + 1.0f, std::max(0.8f, 0.5f * ppm), false);

  const auto botLip = pt(kMetalLeft, kBotLipTop);
  canvas.setBrush(visage::Brush::vertical(
      visage::Color::fromARGB(0xff15181e),
      visage::Color::fromARGB(0xff0c0e12)));
  canvas.rectangle(botLip.x, botLip.y, mW, (SpikeState::kConsoleMmH - kBotLipTop) * ppm);
  canvas.setColor(0x16ffffff);
  canvas.segment(botLip.x, botLip.y + 0.5f, botLip.x + mW, botLip.y + 0.5f, 0.8f, false);

  // 2. Refined Satin Oiled Walnut Side Cheeks (flush left & right)
  skeuo::drawWalnutWoodCheek(canvas, assets_, cTL.x, cTL.y, woodW, fullH, z);
  const auto rWood = pt(kMetalRight, 0.0f);
  skeuo::drawWalnutWoodCheek(canvas, assets_, rWood.x, rWood.y, woodW, fullH, z);

  // 3. Matte-Satin Functional Surface Plates across Input Strips (brushed metal hierarchy)
  const float stripsTotalW = 17.0f * kStripW;
  // Upper Jack Bay (slightly lighter matte anodized aluminum)
  {
    const auto p = pt(kStripStartX, kTopLipH);
    skeuo::drawCyclesPanelSurface(canvas, assets_.cycles().panelGunmetal,
                                  p.x, p.y, stripsTotalW * ppm, (kY_ChBarTop - kTopLipH) * ppm, 0xffa6aeb8);
  }
  // MODE Slide Switch Satin Brushed Aluminum Band
  {
    const auto p = pt(kStripStartX, kY_ModeTop);
    canvas.setBrush(visage::Brush::vertical(
        visage::Color::fromARGB(0xffcfd5dd),
        visage::Color::fromARGB(0xffbfc6d0)));
    canvas.rectangle(p.x, p.y, stripsTotalW * ppm, kY_ModeH * ppm);
  }
  // Fader Bay Cool Matte Slate-Gunmetal Bed
  {
    const auto p = pt(kStripStartX, kY_FaderBay);
    skeuo::drawCyclesPanelSurface(canvas, assets_.cycles().panelFaderSlate,
                                  p.x, p.y, stripsTotalW * ppm, (kBotLipTop - 1.0f - kY_FaderBay) * ppm, 0xffa8b4c2);
  }

  // EQ Continuous Rounded Hairline Border framing Strips 1..19/20
  {
    const auto eqTL = pt(kStripStartX + 0.8f, kY_EqTop);
    canvas.setColor(0xffcfc39d);
    canvas.roundedRectangleBorder(eqTL.x, eqTL.y, (16.0f * kStripW - 1.6f) * ppm,
                                  (kY_EqBot - kY_EqTop) * ppm,
                                  std::max(1.5f, 2.5f * ppm), std::max(0.8f, 0.6f * ppm));
  }

  // Clean horizontal section dividers below AUX & PAN
  {
    const auto auxLine = pt(kStripStartX, 244.2f);
    const auto panLine = pt(kStripStartX, 337.2f);
    canvas.setColor(0x55d8dfe8);
    canvas.segment(auxLine.x, auxLine.y, auxLine.x + stripsTotalW * ppm, auxLine.y, std::max(0.6f, 0.35f * ppm), false);
    canvas.segment(panLine.x, panLine.y, panLine.x + stripsTotalW * ppm, panLine.y, std::max(0.6f, 0.35f * ppm), false);
  }

  // Model Wordmark across Stereo Strips 13/14..19/20
  {
    txt("SOLIS M-24", kStripStartX + 12.0f * kStripW + 2.0f, 148.5f, 4.0f * kStripW - 4.0f, 10.5f,
        7.6f, 0xfff1f5f9, visage::Font::kRight, true, false);
    txt("ANALOG MIXING CONSOLE  |  4 AUX + FX", kStripStartX + 12.0f * kStripW + 2.0f, 159.2f,
        4.0f * kStripW - 4.0f, 5.0f, 2.25f, 0xff9aa4b2, visage::Font::kRight, true, false);
  }

  auto isCtrlHov = [&](const std::string& id) {
    return hoveredControlIdx_ >= 0 &&
           hoveredControlIdx_ < static_cast<int>(controls_.size()) &&
           controls_[hoveredControlIdx_].id == id;
  };
  auto isJackHov = [&](const std::string& id) {
    return hoveredJackIdx_ >= 0 &&
           hoveredJackIdx_ < static_cast<int>(state_.jacks.size()) &&
           state_.jacks[hoveredJackIdx_].id == id;
  };
  auto isJackPatched = [&](const std::string& id) {
    for (const auto& c : state_.cables) {
      if (c.fromJackId == id || c.toJackId == id)
        return true;
    }
    return false;
  };

  // 4. Draw All 17 Input Strips (Cycles 3D Sprites + Crisp True-Scale Vector Silkscreen!)
  for (size_t i = 0; i < state_.strips.size(); ++i) {
    const auto& s = state_.strips[i];
    const float sx = kStripStartX + static_cast<float>(i) * kStripW;
    const float cx = sx + kStripW * 0.5f;
    const std::string pfx = "ch" + std::to_string(i + 1) + "_";

    // Machined dark strip groove + crisp subtle highlight edge between channels
    if (i > 0) {
      const auto dTop = pt(sx, 12.0f);
      const auto dBot = pt(sx, 529.0f);
      canvas.setColor(0x990b0d11);
      canvas.segment(dTop.x, dTop.y, dBot.x, dBot.y, std::max(0.8f, 0.48f * ppm), false);
      canvas.setColor(0x30dce4f0);
      canvas.segment(dTop.x + 0.8f, dTop.y, dBot.x + 0.8f, dBot.y, std::max(0.5f, 0.25f * ppm), false);
    }

    // --- Jack Bay ---
    if (s.kind == StripKind::MonoMicLine) {
      const auto xlrP = pt(cx, kY_Xlr);
      const std::string micId = "console:" + pfx + "mic";
      skeuo::drawXlrSocket(canvas, assets_, xlrP.x, xlrP.y, kXlrD * ppm, false,
                           isJackHov(micId), isJackPatched(micId));
      txt("MIC", sx, 36.4f, kStripW, 3.6f, 1.9f, 0xffdbe2ec);

      const auto trs1P = pt(cx, kY_Trs1);
      const std::string lineId = "console:" + pfx + "line";
      skeuo::drawTrsSocket(canvas, assets_, trs1P.x, trs1P.y, kTrsD * ppm,
                           isJackHov(lineId), isJackPatched(lineId));
      txt(i < 2 ? "LINE/INST" : "LINE", sx, 58.6f, kStripW, 3.2f, 1.75f, 0xffdbe2ec);
      txt("(BAL)", sx, 61.2f, kStripW, 3.0f, 1.55f, 0xff9aa4b2);

      if (i < 2) {
        const auto trs2P = pt(cx, kY_Trs2);
        const std::string insId = "console:" + pfx + "ins";
        skeuo::drawTrsSocket(canvas, assets_, trs2P.x, trs2P.y, kTrsD * ppm,
                             isJackHov(insId), isJackPatched(insId));
        txt("INSERT", sx, 81.0f, kStripW, 3.2f, 1.75f, 0xffdbe2ec);
      }
    }
    else if (s.kind == StripKind::StereoLine) {
      const std::string idBase = (i == 15) ? "ch19" : ("st" + std::to_string(i + 1));
      const auto xlrP = pt(cx, kY_Xlr);
      skeuo::drawXlrSocket(canvas, assets_, xlrP.x, xlrP.y, kXlrD * ppm, false,
                           isJackHov("console:" + idBase + "_mic"),
                           isJackPatched("console:" + idBase + "_mic"));
      txt("MIC", sx, 36.4f, kStripW, 3.6f, 1.9f, 0xffdbe2ec);

      const auto trs1P = pt(cx, kY_Trs1);
      skeuo::drawTrsSocket(canvas, assets_, trs1P.x, trs1P.y, kTrsD * ppm,
                           isJackHov("console:" + idBase + "_l"),
                           isJackPatched("console:" + idBase + "_l"));
      txt("L/MONO", sx, 58.6f, kStripW, 3.2f, 1.7f, 0xffdbe2ec);
      txt("(BAL)", sx, 61.2f, kStripW, 3.0f, 1.55f, 0xff9aa4b2);

      const auto trs2P = pt(cx, kY_Trs2);
      skeuo::drawTrsSocket(canvas, assets_, trs2P.x, trs2P.y, kTrsD * ppm,
                           isJackHov("console:" + idBase + "_r"),
                           isJackPatched("console:" + idBase + "_r"));
      txt("R", sx, 80.5f, kStripW, 3.0f, 1.75f, 0xffdbe2ec);
      txt("(BAL)", sx, 83.0f, kStripW, 3.0f, 1.55f, 0xff9aa4b2);
    }
    else {
      const auto rcaL = pt(cx, 25.0f);
      const auto rcaR = pt(cx, 38.0f);
      const auto mini = pt(cx, 61.5f);
      skeuo::drawRcaSocket(canvas, rcaL.x, rcaL.y, 8.8f * ppm, false,
                           isJackHov("console:ch21_l"), isJackPatched("console:ch21_l"));
      skeuo::drawRcaSocket(canvas, rcaR.x, rcaR.y, 8.8f * ppm, true,
                           isJackHov("console:ch21_r"), isJackPatched("console:ch21_r"));
      txt("L", sx + 1.0f, 23.0f, 5.0f, 4.0f, 1.9f, 0xffdbe2ec, visage::Font::kLeft);
      txt("R", sx + 1.0f, 36.0f, 5.0f, 4.0f, 1.9f, 0xffdbe2ec, visage::Font::kLeft);
      txt("-10dBV", sx, 44.2f, kStripW, 3.2f, 1.6f, 0xff9aa4b2);
      skeuo::drawTrsSocket(canvas, assets_, mini.x, mini.y, 9.2f * ppm,
                           isJackHov("console:ch21_st"), isJackPatched("console:ch21_st"));
      txt("STEREO", sx, 68.5f, kStripW, 3.2f, 1.7f, 0xffdbe2ec);
    }

    // --- Channel Number Off-White Header Bar ---
    {
      const auto barP = pt(sx + 1.3f, kY_ChBarTop);
      canvas.setColor(0xffdce1e8);
      canvas.roundedRectangle(barP.x, barP.y, (kStripW - 2.6f) * ppm, kY_ChBarH * ppm, std::max(0.8f, 0.7f * ppm));
      txt(s.label, sx, kY_ChBarTop + 0.3f, kStripW, kY_ChBarH - 0.4f, 3.6f, 0xff14181e);
    }

    // --- GAIN + SIG LED + LOW CUT / INST ---
    if (s.kind != StripKind::StereoUtility) {
      txt("GAIN", sx + 1.2f, 95.2f, 12.0f, 3.0f, 1.8f, 0xffe2e8f0, visage::Font::kLeft);
      const auto sigLedP = pt(sx + 21.0f, 97.6f);
      const float sigLit = s.peakClip ? 1.0f : (s.meterPeak > 0.14f ? std::clamp(s.meterPeak * 1.15f, 0.25f, 0.95f) : 0.0f);
      skeuo::drawCyclesLed(canvas, assets_, sigLedP.x, sigLedP.y, 2.5f * ppm,
                           s.peakClip ? LedColor::Red : LedColor::Green, sigLit);

      const auto gainP = pt(cx, kY_Gain);
      skeuo::drawCyclesKnob(canvas, assets_, gainP.x, gainP.y, kKnobMainD * ppm,
                            s.gain, KnobStyle::Red, false, isCtrlHov(pfx + "gain"));

      const auto lcP = pt(cx - 7.8f, kY_LowCut - 2.2f);
      skeuo::drawHardwareSwitch(canvas, assets_, lcP.x, lcP.y, 5.2f * ppm, 4.4f * ppm,
                                s.lowCut100, false, isCtrlHov(pfx + "hpf"));
      txt("LOW CUT", sx + 0.8f, 123.8f, 13.5f, 2.8f, 1.55f, 0xffdbe2ec, visage::Font::kLeft);
      txt("100Hz",   sx + 0.8f, 126.3f, 13.5f, 2.8f, 1.45f, 0xff94a3b8, visage::Font::kLeft);

      if (i < 2) {
        const auto instP = pt(cx + 2.6f, kY_LowCut - 2.2f);
        skeuo::drawHardwareSwitch(canvas, assets_, instP.x, instP.y, 5.2f * ppm, 4.4f * ppm,
                                  s.instHiZ, false, isCtrlHov(pfx + "inst"));
        txt("INST", cx + 1.4f, 123.8f, 9.5f, 2.8f, 1.55f, 0xffdbe2ec, visage::Font::kCenter);
      }
    }

    // --- MODE Slide Switch Band ---
    txt("MODE", sx, kY_ModeTop + 0.8f, kStripW, 3.0f, 1.65f, 0xff1a2028);
    {
      const auto swP = pt(cx - 3.9f, kY_ModeSw - 1.7f);
      skeuo::drawSlideModeSwitch(canvas, swP.x, swP.y, 7.8f * ppm, 3.4f * ppm,
                                 static_cast<int>(s.mode), isCtrlHov(pfx + "mode"));
      txt("LIVE", sx + 1.1f, kY_ModeSw - 1.4f, 7.2f, 3.0f, 1.45f,
          s.mode == InputMode::Live ? 0xff0d1117 : 0xff4b5563, visage::Font::kLeft);
      txt("MTR", sx + kStripW - 8.3f, kY_ModeSw - 1.4f, 7.2f, 3.0f, 1.45f,
          s.mode == InputMode::Mtr ? 0xff0d1117 : 0xff4b5563, visage::Font::kRight);
      txt("PC", sx, kY_ModeSw + 2.5f, kStripW, 3.0f, 1.5f,
          s.mode == InputMode::Daw ? 0xff0d1117 : 0xff4b5563);
    }

    // --- COMP (Mono 1..12) ---
    if (s.kind == StripKind::MonoMicLine) {
      txt("COMP", sx + 1.2f, 147.6f, 13.0f, 3.0f, 1.75f, 0xffe2e8f0, visage::Font::kLeft);
      const auto cmpLedP = pt(sx + 21.0f, 149.8f);
      const float cmpAct = (s.comp > 0.12f && s.meterPeak > 0.28f) ? std::clamp(s.comp * s.meterPeak * 1.4f, 0.25f, 1.0f) : 0.0f;
      skeuo::drawCyclesLed(canvas, assets_, cmpLedP.x, cmpLedP.y, 2.3f * ppm, LedColor::Green, cmpAct);

      const auto cmpP = pt(cx, kY_Comp);
      skeuo::drawCyclesKnob(canvas, assets_, cmpP.x, cmpP.y, kKnobStripD * ppm,
                            s.comp, KnobStyle::Teal, false, isCtrlHov(pfx + "comp"));
    }

    // --- EQ Section OR Ch 21/22 Utility Module ---
    if (s.kind == StripKind::MonoMicLine) {
      txt("EQ",    sx + 1.4f,  167.8f, 8.0f,  2.8f, 1.7f,  0xffe2e8f0, visage::Font::kLeft);
      txt("10kHz", sx + 13.0f, 167.8f, 11.0f, 2.8f, 1.5f,  0xff9aa4b2, visage::Font::kRight);
      skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_EqHigh).x, pt(cx, kY_EqHigh).y, kKnobStripD * ppm,
                            s.eqHigh, KnobStyle::Blue, true, isCtrlHov(pfx + "eq_hi"));

      txt("FREQ", sx + 1.4f, 186.3f, 12.0f, 2.8f, 1.6f, 0xff9aa4b2, visage::Font::kLeft);
      skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_EqFreq).x, pt(cx, kY_EqFreq).y, kKnobStripD * ppm,
                            s.eqMidFreq, KnobStyle::Blue, false, isCtrlHov(pfx + "eq_frq"));

      txt("MID", sx + 1.4f, 204.8f, 12.0f, 2.8f, 1.65f, 0xffe2e8f0, visage::Font::kLeft);
      skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_EqMidMono).x, pt(cx, kY_EqMidMono).y, kKnobStripD * ppm,
                            s.eqMidGain, KnobStyle::Blue, true, isCtrlHov(pfx + "eq_mid"));

      txt("80Hz", sx + 13.0f, 223.6f, 11.0f, 2.8f, 1.5f, 0xff9aa4b2, visage::Font::kRight);
      skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_EqLow).x, pt(cx, kY_EqLow).y, kKnobStripD * ppm,
                            s.eqLow, KnobStyle::Blue, true, isCtrlHov(pfx + "eq_lo"));
    }
    else if (s.kind == StripKind::StereoLine) {
      txt("EQ",    sx + 1.4f,  167.8f, 8.0f,  2.8f, 1.7f, 0xffe2e8f0, visage::Font::kLeft);
      txt("10kHz", sx + 13.0f, 167.8f, 11.0f, 2.8f, 1.5f, 0xff9aa4b2, visage::Font::kRight);
      skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_EqHigh).x, pt(cx, kY_EqHigh).y, kKnobStripD * ppm,
                            s.eqHigh, KnobStyle::Blue, true, isCtrlHov(pfx + "eq_hi"));

      txt("2.5kHz", sx + 11.0f, 195.8f, 13.0f, 2.8f, 1.5f, 0xff9aa4b2, visage::Font::kRight);
      skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_EqMidSt).x, pt(cx, kY_EqMidSt).y, kKnobStripD * ppm,
                            s.eqMidGain, KnobStyle::Blue, true, isCtrlHov(pfx + "eq_mid"));

      txt("80Hz", sx + 13.0f, 223.6f, 11.0f, 2.8f, 1.5f, 0xff9aa4b2, visage::Font::kRight);
      skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_EqLow).x, pt(cx, kY_EqLow).y, kKnobStripD * ppm,
                            s.eqLow, KnobStyle::Blue, true, isCtrlHov(pfx + "eq_lo"));
    }
    else {
      const auto uTL = pt(sx + 1.4f, kY_EqTop);
      canvas.setBrush(visage::Brush::vertical(
          visage::Color::fromARGB(0xff1466b8),
          visage::Color::fromARGB(0xff0d4785)));
      canvas.roundedRectangle(uTL.x, uTL.y, (kStripW - 2.8f) * ppm, (kY_EqBot - kY_EqTop) * ppm,
                              std::max(1.2f, 1.8f * ppm));
      txt("AUX IN",    sx, 173.0f, kStripW, 4.0f, 2.4f, 0xffffffff);
      txt("ON / MUTE", sx, 190.5f, kStripW, 3.2f, 1.65f, 0xffe0f2fe);
      const auto uOnP = pt(cx - 3.2f, 198.0f);
      skeuo::drawHardwareSwitch(canvas, assets_, uOnP.x, uOnP.y, 6.4f * ppm, 5.4f * ppm,
                                state_.utilOn, false, isCtrlHov("util_on"));

      const auto lPod = pt(sx + 3.0f, 212.0f);
      canvas.setColor(0xff18222e);
      canvas.roundedRectangle(lPod.x, lPod.y, (kStripW - 6.0f) * ppm, 27.5f * ppm, std::max(1.0f, 1.4f * ppm));
      const auto uLed = pt(cx, 217.5f);
      skeuo::drawCyclesLed(canvas, assets_, uLed.x, uLed.y, 2.4f * ppm, LedColor::Green, state_.utilOn ? 0.9f : 0.0f);
      const auto uPrP = pt(cx - 3.2f, 224.0f);
      skeuo::drawHardwareSwitch(canvas, assets_, uPrP.x, uPrP.y, 6.4f * ppm, 5.4f * ppm,
                                state_.utilPair, false, isCtrlHov("util_pair"));
      txt("LINK", sx, 232.0f, kStripW, 3.2f, 1.7f, 0xffdbeafe);
    }

    // --- 5 AUX / FX SENDS (AUX 1, AUX 2, AUX 3, AUX 4, FX — ALL 17 Strips!) ---
    txt("AUX",   sx + 1.2f,  244.8f, 9.0f,  2.8f, 1.65f, 0xffe2e8f0, visage::Font::kLeft);
    txt("AUX 1", sx + 11.0f, 244.8f, 13.0f, 2.8f, 1.6f,  0xfff5c07a, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_Aux1).x, pt(cx, kY_Aux1).y, kKnobStripD * ppm,
                          s.mon1, KnobStyle::Amber, false, isCtrlHov(pfx + "aux1"));

    txt("AUX 2", sx + 11.0f, 263.3f, 13.0f, 2.8f, 1.6f, 0xfff5c07a, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_Aux2).x, pt(cx, kY_Aux2).y, kKnobStripD * ppm,
                          s.mon2, KnobStyle::Amber, false, isCtrlHov(pfx + "aux2"));

    txt("AUX 3", sx + 11.0f, 281.8f, 13.0f, 2.8f, 1.6f, 0xfff5c07a, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_Aux3).x, pt(cx, kY_Aux3).y, kKnobStripD * ppm,
                          s.aux3, KnobStyle::Amber, false, isCtrlHov(pfx + "aux3"));

    txt("AUX 4", sx + 11.0f, 300.3f, 13.0f, 2.8f, 1.6f, 0xfff5c07a, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_Aux4).x, pt(cx, kY_Aux4).y, kKnobStripD * ppm,
                          s.aux4, KnobStyle::Amber, false, isCtrlHov(pfx + "aux4"));

    txt("FX", sx + 15.0f, 318.8f, 9.0f, 2.8f, 1.65f, 0xfffdba74, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_Fx).x, pt(cx, kY_Fx).y, kKnobStripD * ppm,
                          s.fxSend, KnobStyle::Orange, false, isCtrlHov(pfx + "fx"));

    // --- PAN / BAL ---
    txt(s.kind == StripKind::MonoMicLine ? "PAN" : "BAL", sx + 1.2f, 338.4f, 11.0f, 2.8f, 1.7f, 0xffe2e8f0, visage::Font::kLeft);
    skeuo::drawCyclesKnob(canvas, assets_, pt(cx, kY_Pan).x, pt(cx, kY_Pan).y, kKnobMainD * ppm,
                          s.pan, KnobStyle::Ivory, true, isCtrlHov(pfx + "pan"));

    // --- 100mm Ridged Fader & Side Routing Bay ---
    const auto recP = pt(cx - 4.6f, kY_RecSw - 2.5f);
    skeuo::drawHardwareSwitch(canvas, assets_, recP.x, recP.y, 9.2f * ppm, 5.0f * ppm,
                              s.recArm, true, isCtrlHov(pfx + "rec"));
    txt("REC", sx, 372.5f, kStripW, 3.0f, 1.75f, 0xffdbe2ec);

    const auto muteLedP = pt(sx + 6.6f, kY_MuteRow);
    skeuo::drawCyclesLed(canvas, assets_, muteLedP.x, muteLedP.y, 2.5f * ppm, LedColor::Amber, s.mute ? 1.0f : 0.0f);
    const auto muteP = pt(sx + 16.3f, kY_MuteRow - 2.3f);
    skeuo::drawHardwareSwitch(canvas, assets_, muteP.x, muteP.y, 5.4f * ppm, 4.6f * ppm,
                              s.mute, false, isCtrlHov(pfx + "mute"));
    txt("MUTE", sx + 12.0f, 384.8f, 12.5f, 3.0f, 1.65f, 0xffdbe2ec);

    const auto slotTopP = pt(sx + 8.6f, kY_SlotTop);
    skeuo::drawStudioFader(canvas, assets_, slotTopP.x, slotTopP.y, kY_SlotH * ppm, ppm,
                           s.fader, FaderStyle::White, true, isCtrlHov(pfx + "fader"));

    const auto mainSwP = pt(sx + 16.5f, kY_MainSw - 2.3f);
    skeuo::drawHardwareSwitch(canvas, assets_, mainSwP.x, mainSwP.y, 5.4f * ppm, 4.6f * ppm,
                              s.mainAssign, false, isCtrlHov(pfx + "main"));
    txt("MAIN", sx + 13.4f, 470.8f, 11.4f, 3.0f, 1.65f, s.mainAssign ? 0xffffffff : 0xffaeb8c4);

    const auto subSwP = pt(sx + 16.5f, kY_SubSw - 2.3f);
    skeuo::drawHardwareSwitch(canvas, assets_, subSwP.x, subSwP.y, 5.4f * ppm, 4.6f * ppm,
                              s.subAssign, false, isCtrlHov(pfx + "sub"));
    txt("SUB", sx + 13.4f, 487.3f, 11.4f, 3.0f, 1.65f, s.subAssign ? 0xffffffff : 0xffaeb8c4);

    const auto pflSwP = pt(sx + 16.5f, kY_PflSw - 2.3f);
    skeuo::drawHardwareSwitch(canvas, assets_, pflSwP.x, pflSwP.y, 5.4f * ppm, 4.6f * ppm,
                              s.pfl, false, isCtrlHov(pfx + "pfl"));
    txt("PFL", sx + 13.4f, 504.3f, 11.4f, 3.0f, 1.65f, s.pfl ? 0xfffbbf24 : 0xffaeb8c4);

    if (i % 3 == 0) {
      const auto scP = pt(sx + 19.2f, 511.5f);
      skeuo::drawScrewHead(canvas, scP.x, scP.y, 3.2f * ppm);
    }

    txt(s.label, sx, kY_BotNum - 2.2f, kStripW, 5.5f, 3.8f, 0xffedf2f8);
  }

  // =========================================================================
  // 5. MASTER SECTION (x = 453.0 .. 585.0 mm, 132.0 mm Wide, 5-Aux + 6 Master Faders!)
  // =========================================================================
  {
    const auto mp = pt(kMasterX, kTopLipH + 1.0f);
    const float mh = (kBotLipTop - 2.0f - (kTopLipH + 1.0f)) * ppm;
    skeuo::drawCyclesPanelSurface(canvas, assets_.cycles().panelMasterPlate, mp.x, mp.y, kMasterW * ppm, mh, 0xffa4adb8);
    canvas.setColor(0x30ffffff);
    canvas.roundedRectangleBorder(mp.x, mp.y, kMasterW * ppm, mh, std::max(1.2f, 1.8f * ppm), std::max(0.7f, 0.45f * ppm));
  }

  // --- 5A. Master Top I/O Bay (SUB L/R, 2x Male MAIN XLR, 5x AUX OUT TRS, CR L/R, PHONES) ---
  {
    const auto vDiv = pt(478.0f, 12.0f);
    canvas.setColor(0x50cfd6e0);
    canvas.segment(vDiv.x, vDiv.y, vDiv.x, pt(478.0f, 94.5f).y, std::max(0.6f, 0.35f * ppm), false);
    const auto hAux = pt(478.0f, 41.5f);
    canvas.segment(hAux.x, hAux.y, pt(585.0f, 41.5f).x, hAux.y, std::max(0.6f, 0.35f * ppm), false);

    const auto crBg = pt(479.0f, 66.2f);
    canvas.setColor(0xff191e25);
    canvas.roundedRectangle(crBg.x, crBg.y, 105.0f * ppm, 22.0f * ppm, std::max(1.0f, 1.2f * ppm));

    txt("SUB",    453.0f, 14.2f, 25.0f, 3.0f, 1.8f,  0xffe2e8f0);
    txt("OUTPUT", 453.0f, 17.0f, 25.0f, 3.0f, 1.65f, 0xffb8c2d0);
    txt("L", 454.0f, 30.2f, 4.5f, 3.2f, 1.8f, 0xffe2e8f0, visage::Font::kLeft);
    txt("R", 454.0f, 52.2f, 4.5f, 3.2f, 1.8f, 0xffe2e8f0, visage::Font::kLeft);

    skeuo::drawTrsSocket(canvas, assets_, pt(465.5f, 32.0f).x, pt(465.5f, 32.0f).y, kTrsD * ppm, isJackHov("console:sub_l"), isJackPatched("console:sub_l"));
    skeuo::drawTrsSocket(canvas, assets_, pt(465.5f, 54.0f).x, pt(465.5f, 54.0f).y, kTrsD * ppm, isJackHov("console:sub_r"), isJackPatched("console:sub_r"));
    skeuo::drawTrsSocket(canvas, assets_, pt(465.5f, 76.0f).x, pt(465.5f, 76.0f).y, kTrsD * ppm, isJackHov("console:footsw"), isJackPatched("console:footsw"));
    txt("FOOTSWITCH", 453.0f, 83.2f, 25.0f, 3.0f, 1.65f, 0xffdbe2ec);

    // 2x Male 3-Pin MAIN OUTPUT XLRs
    txt("MAIN OUTPUT (BAL)", 479.0f, 13.0f, 105.0f, 3.2f, 1.85f, 0xffedf2f8);
    txt("L", 491.0f, 24.5f, 6.0f, 3.6f, 2.0f, 0xffedf2f8);
    txt("R", 568.0f, 24.5f, 6.0f, 3.6f, 2.0f, 0xffedf2f8);
    skeuo::drawXlrSocket(canvas, assets_, pt(510.0f, 26.5f).x, pt(510.0f, 26.5f).y, 20.4f * ppm, true, isJackHov("console:main_l"), isJackPatched("console:main_l"));
    skeuo::drawXlrSocket(canvas, assets_, pt(554.0f, 26.5f).x, pt(554.0f, 26.5f).y, 20.4f * ppm, true, isJackHov("console:main_r"), isJackPatched("console:main_r"));

    // 5x AUX OUTPUT TRS Jacks (AUX 1, AUX 2, AUX 3, AUX 4, FX)
    txt("AUX OUTPUTS (1-4 + FX)", 479.0f, 42.6f, 105.0f, 3.0f, 1.75f, 0xffe2e8f0);
    struct AuxOutDef { const char* id; const char* lbl; float mx; };
    const AuxOutDef aOuts[5] = {
      { "console:mon1_out", "AUX 1", 490.0f },
      { "console:mon2_out", "AUX 2", 511.0f },
      { "console:aux3_out", "AUX 3", 532.0f },
      { "console:aux4_out", "AUX 4", 553.0f },
      { "console:fx_send",  "FX",    574.0f },
    };
    for (const auto& ao : aOuts) {
      const auto p = pt(ao.mx, 54.0f);
      skeuo::drawTrsSocket(canvas, assets_, p.x, p.y, 11.4f * ppm, isJackHov(ao.id), isJackPatched(ao.id));
      txt(ao.lbl, ao.mx - 10.0f, 60.8f, 20.0f, 3.0f, 1.6f, 0xffdbe2ec);
    }

    // CONTROL ROOM L/R + PHONES
    skeuo::drawTrsSocket(canvas, assets_, pt(502.0f, 76.0f).x, pt(502.0f, 76.0f).y, kTrsD * ppm, isJackHov("console:cr_l"), isJackPatched("console:cr_l"));
    skeuo::drawTrsSocket(canvas, assets_, pt(534.0f, 76.0f).x, pt(534.0f, 76.0f).y, kTrsD * ppm, isJackHov("console:cr_r"), isJackPatched("console:cr_r"));
    skeuo::drawTrsSocket(canvas, assets_, pt(568.0f, 76.0f).x, pt(568.0f, 76.0f).y, kTrsD * ppm, isJackHov("console:phones"), isJackPatched("console:phones"));
    txt("L   CONTROL ROOM   R", 488.0f, 83.2f, 60.0f, 3.0f, 1.65f, 0xffdbe2ec);
    txt("PHONES", 554.0f, 83.2f, 28.0f, 3.0f, 1.65f, 0xffdbe2ec);
  }

  // --- 5B. 7-Band Stereo GEQ + +48V Phantom + Ext Limiter (y = 95.5 .. 154.0 mm) ---
  {
    const auto hTop = pt(kMasterX, 94.5f);
    canvas.setColor(0x50cfd6e0);
    canvas.segment(hTop.x, hTop.y, pt(kMasterX + kMasterW, 94.5f).x, hTop.y, std::max(0.6f, 0.35f * ppm), false);
    const auto vRight = pt(546.0f, 94.5f);
    canvas.segment(vRight.x, vRight.y, vRight.x, pt(546.0f, 155.0f).y, std::max(0.6f, 0.35f * ppm), false);

    txt("STEREO GRAPHIC EQ", 455.0f, 96.4f, 89.0f, 3.4f, 2.0f, 0xffedf2f8);

    const auto zL = pt(461.0f, 121.0f);
    const auto zR = pt(538.0f, 121.0f);
    canvas.setColor(0x66e2e8f0);
    canvas.segment(zL.x, zL.y, zR.x, zR.y, std::max(0.6f, 0.35f * ppm), false);

    const char* freqs[7] = { "125", "250", "500", "1k", "2k", "4k", "8k" };
    for (int b = 0; b < 7; ++b) {
      const float bx = 466.0f + static_cast<float>(b) * 11.2f;
      const auto tTop = pt(bx, 104.5f);
      const float tH = 33.0f * ppm;
      const float tW = std::max(1.4f, 1.9f * ppm);
      canvas.setColor(0xff080a0e);
      canvas.roundedRectangle(tTop.x - tW * 0.5f, tTop.y, tW, tH, 0.8f);

      const float knobY = 104.5f + (1.0f - state_.geqBands[b]) * 33.0f;
      const auto kp = pt(bx, knobY);
      const float kw = 5.2f * ppm;
      const float kh = 3.4f * ppm;
      const bool hov = isCtrlHov("geq_" + std::to_string(b));
      canvas.setColor(hov ? 0xff38bdf8 : 0xff16191f);
      canvas.roundedRectangle(kp.x - kw * 0.5f, kp.y - kh * 0.5f, kw, kh, 0.9f);
      canvas.setColor(0xffe2e8f0);
      canvas.segment(kp.x - kw * 0.38f, kp.y, kp.x + kw * 0.38f, kp.y, std::max(0.7f, 0.5f * ppm), false);

      txt(freqs[b], bx - 5.4f, 139.2f, 10.8f, 3.2f, 1.75f, 0xffdbe2ec);
    }

    const auto gDestP = pt(486.0f, 146.5f);
    skeuo::drawHardwareSwitch(canvas, assets_, gDestP.x, gDestP.y, 6.2f * ppm, 4.6f * ppm,
                              state_.geqToMon, false, isCtrlHov("geq_dest"));
    txt("AUX 1/2",  460.0f, 145.4f, 24.0f, 2.8f, 1.6f, state_.geqToMon ? 0xffffffff : 0xff9aa4b2, visage::Font::kRight);
    txt("MAIN MIX", 460.0f, 148.2f, 24.0f, 2.8f, 1.6f, !state_.geqToMon ? 0xffffffff : 0xff9aa4b2, visage::Font::kRight);

    const auto gInP = pt(526.0f, 146.5f);
    skeuo::drawHardwareSwitch(canvas, assets_, gInP.x, gInP.y, 6.2f * ppm, 4.6f * ppm,
                              state_.geqOn, false, isCtrlHov("geq_in"));
    txt("EQ IN",  504.0f, 145.4f, 20.0f, 2.8f, 1.6f, state_.geqOn ? 0xffffffff : 0xff9aa4b2, visage::Font::kRight);
    txt("BYPASS", 504.0f, 148.2f, 20.0f, 2.8f, 1.6f, !state_.geqOn ? 0xffffffff : 0xff9aa4b2, visage::Font::kRight);

    // +48V Phantom Power + Cycles Red Optical LED
    const auto pLed = pt(559.0f, 104.5f);
    skeuo::drawCyclesLed(canvas, assets_, pLed.x, pLed.y, 2.7f * ppm, LedColor::Red, state_.phantom48v ? 1.0f : 0.0f);
    const auto pSw = pt(568.0f, 102.0f);
    skeuo::drawHardwareSwitch(canvas, assets_, pSw.x, pSw.y, 6.4f * ppm, 5.2f * ppm,
                              state_.phantom48v, false, isCtrlHov("phantom_48"));
    txt("PHANTOM +48V", 547.0f, 110.2f, 37.0f, 3.0f, 1.75f, 0xfff87171);

    // Off-Board Safety Limiter Module
    const auto limBox = pt(552.0f, 119.5f);
    canvas.setColor(0xff14181e);
    canvas.roundedRectangle(limBox.x, limBox.y, 29.0f * ppm, 32.0f * ppm, std::max(1.2f, 1.6f * ppm));
    canvas.setColor(isCtrlHov("ext_lim") ? 0x6638bdf8 : 0x26ffffff);
    canvas.roundedRectangleBorder(limBox.x, limBox.y, 29.0f * ppm, 32.0f * ppm, std::max(1.2f, 1.6f * ppm), 0.8f);
    const auto lLed = pt(566.5f, 128.0f);
    skeuo::drawCyclesLed(canvas, assets_, lLed.x, lLed.y, 2.8f * ppm, LedColor::Green, state_.safetyLimiterOn ? 1.0f : 0.0f);
    txt("EXT. LIMITER", 552.0f, 134.8f, 29.0f, 3.2f, 1.85f, 0xffe2e8f0);
    txt(state_.safetyLimiterOn ? "ACTIVE -1dB" : "BYPASSED", 552.0f, 141.5f, 29.0f, 3.2f, 1.75f,
        state_.safetyLimiterOn ? 0xff4ade80 : 0xff64748b);
  }

  // --- 5C. Recessed Studio Black OLED Display + 12-Seg Stereo LED Meter + Jog Bezel ---
  {
    const auto bz = pt(kMasterX + 0.5f, 156.0f);
    canvas.setBrush(visage::Brush::vertical(
        visage::Color::fromARGB(0xff151920),
        visage::Color::fromARGB(0xff0c0f14)));
    canvas.roundedRectangle(bz.x, bz.y, (kMasterW - 1.0f) * ppm, 88.0f * ppm, std::max(1.5f, 2.2f * ppm));
    canvas.setColor(0x28ffffff);
    canvas.roundedRectangleBorder(bz.x, bz.y, (kMasterW - 1.0f) * ppm, 88.0f * ppm, std::max(1.5f, 2.2f * ppm), 0.9f);

    txt("SOLIS AUDIO", 468.0f, 158.2f, 76.0f, 4.5f, 3.4f, 0xffedf2f8);

    const auto usbLed = pt(461.0f, 178.0f);
    skeuo::drawCyclesLed(canvas, assets_, usbLed.x, usbLed.y, 2.4f * ppm, LedColor::Green, 0.85f);
    txt("USB", 455.0f, 181.5f, 12.0f, 2.8f, 1.55f, 0xff94a3b8);

    bool anyPfl = state_.mon1Afl || state_.mon2Afl || state_.aux3Afl || state_.aux4Afl;
    for (const auto& s : state_.strips) anyPfl = anyPfl || s.pfl;
    const auto pflLed = pt(461.0f, 195.0f);
    skeuo::drawCyclesLed(canvas, assets_, pflLed.x, pflLed.y, 2.4f * ppm, LedColor::Red, anyPfl ? 1.0f : 0.0f);
    txt("PFL/", 455.0f, 198.2f, 12.0f, 2.6f, 1.5f, 0xff94a3b8);
    txt("AFL",  455.0f, 200.6f, 12.0f, 2.6f, 1.5f, 0xff94a3b8);

    // Backlit Matrix LCD Screen
    const auto lcd = pt(470.0f, 167.5f);
    canvas.setBrush(visage::Brush::vertical(
        visage::Color::fromARGB(0xffa4d3e8),
        visage::Color::fromARGB(0xff80bbd6)));
    canvas.roundedRectangle(lcd.x, lcd.y, 74.0f * ppm, 33.0f * ppm, std::max(1.0f, 1.4f * ppm));
    canvas.setColor(0xff0b131c);
    canvas.roundedRectangleBorder(lcd.x, lcd.y, 74.0f * ppm, 33.0f * ppm, std::max(1.0f, 1.4f * ppm), 1.0f);

    canvas.setColor(0xff13293b);
    canvas.rectangle(lcd.x + 1.8f * ppm, lcd.y + 1.6f * ppm, 70.4f * ppm, 5.2f * ppm);
    txt("SOLIS M-24  |  48kHz  24-BIT", 472.0f, 169.2f, 70.0f, 4.4f, 2.25f, 0xffd2f0ff, visage::Font::kCenter, true, true);

    char tbuf[32]{};
    const int mins = static_cast<int>(state_.playheadSec) / 60;
    const int secs = static_cast<int>(state_.playheadSec) % 60;
    const int frm  = static_cast<int>(std::fmod(state_.playheadSec * 30.0, 30.0));
    std::snprintf(tbuf, sizeof(tbuf), "%02d:%02d:%02d", mins, secs, frm);
    txt(tbuf, 472.0f, 177.2f, 70.0f, 9.5f, 6.4f, 0xff0d1d2b, visage::Font::kCenter, true, true);
    txt(kFxPrograms[state_.fxProgramIdx % 16], 472.0f, 188.0f, 70.0f, 4.5f, 2.3f, 0xff112536, visage::Font::kCenter, true, true);

    const char* sk[4] = { "MTR", "DFX", "AUX", "EQ" };
    for (int k = 0; k < 4; ++k) {
      const float sxk = 472.0f + static_cast<float>(k) * 17.8f;
      const auto cell = pt(sxk, 194.2f);
      canvas.setColor(0xff13293b);
      canvas.roundedRectangle(cell.x, cell.y, 16.2f * ppm, 4.6f * ppm, 0.7f);
      txt(sk[k], sxk, 194.6f, 16.2f, 3.8f, 1.95f, 0xffbfe8fc, visage::Font::kCenter, true, true);
      const auto bKey = pt(sxk, 205.0f);
      canvas.setColor(0xff232831);
      canvas.roundedRectangle(bKey.x, bKey.y, 16.2f * ppm, 4.2f * ppm, 0.8f);
      canvas.setColor(0x28ffffff);
      canvas.roundedRectangleBorder(bKey.x, bKey.y, 16.2f * ppm, 4.2f * ppm, 0.8f, 0.6f);
    }

    // 12-Segment Glowing Stereo LED Meter
    txt("MAIN", 549.0f, 158.6f, 31.0f, 3.2f, 1.95f, 0xffe2e8f0);
    const auto mL = pt(551.0f, 165.0f);
    const auto mR = pt(570.0f, 165.0f);
    skeuo::drawLedBarMeter(canvas, mL.x, mL.y, 7.2f * ppm, 46.0f * ppm, state_.mainMeterL, 12, false);
    skeuo::drawLedBarMeter(canvas, mR.x, mR.y, 7.2f * ppm, 46.0f * ppm, state_.mainMeterR, 12, false);
    const char* mDb[6] = { "OL", "+6", "0", "-6", "-15", "-30" };
    for (int d = 0; d < 6; ++d) {
      txt(mDb[d], 558.5f, 165.5f + static_cast<float>(d) * 7.8f, 11.2f, 3.2f, 1.6f,
          d == 0 ? 0xfff87171 : 0xff94a3b8, visage::Font::kCenter, true, true);
    }
    txt("L", 551.0f, 212.0f, 7.2f, 3.0f, 1.8f, 0xffcbd5e1);
    txt("R", 570.0f, 212.0f, 7.2f, 3.0f, 1.8f, 0xffcbd5e1);

    // Multi-Jog Encoder (Cycles Silver Knob!) + Hardware Transport Micro-Keys
    txt("MULTI JOG", 464.0f, 215.5f, 24.0f, 2.8f, 1.6f, 0xff94a3b8);
    const auto jogP = pt(476.0f, 229.5f);
    skeuo::drawCyclesKnob(canvas, assets_, jogP.x, jogP.y, 15.0f * ppm,
                          static_cast<float>(state_.fxProgramIdx) / 15.0f,
                          KnobStyle::Silver, false, isCtrlHov("fx_jog"));

    txt("MENU", 502.0f, 217.5f, 16.0f, 2.8f, 1.6f, 0xff94a3b8);
    const auto menuKey = pt(502.0f, 221.0f);
    canvas.setColor(0xff2a303a);
    canvas.roundedRectangle(menuKey.x, menuKey.y, 15.0f * ppm, 4.6f * ppm, 0.9f);

    const auto stopKey = pt(502.0f, 230.0f);
    skeuo::drawHardwareSwitch(canvas, assets_, stopKey.x, stopKey.y, 15.5f * ppm, 8.6f * ppm,
                              !state_.isPlaying, true, isCtrlHov("oled_stop"));
    canvas.setColor(0xff14181f);
    canvas.roundedRectangle(stopKey.x + 5.8f * ppm, stopKey.y + 2.5f * ppm, 3.8f * ppm, 3.6f * ppm, 0.5f);

    const auto playKey = pt(522.0f, 230.0f);
    skeuo::drawHardwareSwitch(canvas, assets_, playKey.x, playKey.y, 15.5f * ppm, 8.6f * ppm,
                              false, true, isCtrlHov("oled_play"));
    canvas.setColor(state_.isPlaying ? 0xff16a34a : 0xff14181f);
    canvas.triangleRight(playKey.x + 6.2f * ppm, playKey.y + 2.4f * ppm, 2.0f * ppm);
  }

  // --- 5D. 5 Row-Aligned Master Aux/FX Knobs + Digital Effect Processor + Monitor Knobs ---
  {
    txt("AUX",   454.0f, 244.8f, 10.0f, 2.8f, 1.65f, 0xffe2e8f0, visage::Font::kLeft);
    txt("AUX 1", 466.0f, 244.8f, 13.0f, 2.8f, 1.6f,  0xfff5c07a, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(466.0f, kY_Aux1).x, pt(466.0f, kY_Aux1).y, kKnobStripD * ppm,
                          state_.fxToMon1, KnobStyle::Amber, false, isCtrlHov("m_aux1_kn"));

    txt("AUX 2", 466.0f, 263.3f, 13.0f, 2.8f, 1.6f, 0xfff5c07a, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(466.0f, kY_Aux2).x, pt(466.0f, kY_Aux2).y, kKnobStripD * ppm,
                          state_.fxToMon2, KnobStyle::Amber, false, isCtrlHov("m_aux2_kn"));

    txt("AUX 3", 466.0f, 281.8f, 13.0f, 2.8f, 1.6f, 0xfff5c07a, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(466.0f, kY_Aux3).x, pt(466.0f, kY_Aux3).y, kKnobStripD * ppm,
                          state_.aux3Master, KnobStyle::Amber, false, isCtrlHov("m_aux3_kn"));

    txt("AUX 4", 466.0f, 300.3f, 13.0f, 2.8f, 1.6f, 0xfff5c07a, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(466.0f, kY_Aux4).x, pt(466.0f, kY_Aux4).y, kKnobStripD * ppm,
                          state_.aux4Master, KnobStyle::Amber, false, isCtrlHov("m_aux4_kn"));

    txt("FX RTN", 463.0f, 318.8f, 16.0f, 2.8f, 1.6f, 0xfffdba74, visage::Font::kRight);
    skeuo::drawCyclesKnob(canvas, assets_, pt(466.0f, kY_Fx).x, pt(466.0f, kY_Fx).y, kKnobStripD * ppm,
                          state_.fxReturn, KnobStyle::Orange, false, isCtrlHov("fx_lvl"));

    // Digital Effect Processor 16-Program Table
    const auto fxHdr = pt(495.0f, 247.0f);
    canvas.setColor(0xff14181e);
    canvas.roundedRectangle(fxHdr.x, fxHdr.y, 86.0f * ppm, 5.2f * ppm, 1.0f);
    txt("DIGITAL EFFECT PROCESSOR", 495.0f, 247.5f, 86.0f, 4.2f, 2.0f, 0xffedf2f8);

    const auto fxMLed = pt(486.3f, 263.5f);
    skeuo::drawCyclesLed(canvas, assets_, fxMLed.x, fxMLed.y, 2.3f * ppm, LedColor::Red, state_.fxMute ? 1.0f : 0.0f);
    const auto fxMSw = pt(483.5f, 268.0f);
    skeuo::drawHardwareSwitch(canvas, assets_, fxMSw.x, fxMSw.y, 5.6f * ppm, 4.6f * ppm,
                              state_.fxMute, false, isCtrlHov("fx_mute"));
    txt("MUTE", 480.5f, 273.5f, 11.6f, 2.8f, 1.55f, 0xffdbe2ec);

    const auto fxSSw = pt(483.5f, 292.0f);
    skeuo::drawHardwareSwitch(canvas, assets_, fxSSw.x, fxSSw.y, 5.6f * ppm, 4.6f * ppm,
                              false, false, isCtrlHov("fx_sel"));
    txt("SELECT", 480.5f, 297.5f, 11.6f, 2.8f, 1.55f, 0xffdbe2ec);

    for (int p = 0; p < 16; ++p) {
      const int col = p / 8;
      const int row = p % 8;
      const float px = 497.0f + static_cast<float>(col) * 43.0f;
      const float py = 256.0f + static_cast<float>(row) * 9.5f;
      const bool active = (p == (state_.fxProgramIdx % 16));
      if (active) {
        const auto hl = pt(px - 1.2f, py - 0.6f);
        canvas.setColor(0x44f59e0b);
        canvas.roundedRectangle(hl.x, hl.y, 41.5f * ppm, 6.2f * ppm, 0.8f);
      }
      txt(kFxPrograms[p], px, py, 40.5f, 5.0f, 2.15f, active ? 0xfffef08a : 0xffdbe2ec,
          visage::Font::kLeft, active, false);
    }

    // Master Monitor Section Dark Strip aligned 1:1 to Channel PAN Row (clean breathing room above ticks!)
    const auto monBg = pt(481.0f, 336.2f);
    canvas.setColor(0xff171b22);
    canvas.roundedRectangle(monBg.x, monBg.y, 102.5f * ppm, 23.0f * ppm, std::max(1.0f, 1.2f * ppm));

    txt("AFL/PFL",  488.0f, 336.8f, 28.0f, 2.8f, 1.65f, 0xffdbe2ec);
    txt("CTRL RM",  520.0f, 336.8f, 28.0f, 2.8f, 1.65f, 0xffdbe2ec);
    txt("PHONES",   552.0f, 336.8f, 28.0f, 2.8f, 1.65f, 0xffdbe2ec);

    skeuo::drawCyclesKnob(canvas, assets_, pt(502.0f, kY_Pan + 1.0f).x, pt(502.0f, kY_Pan + 1.0f).y, 14.6f * ppm,
                          state_.aflPflMaster, KnobStyle::Ivory, false, isCtrlHov("m_afl"));
    skeuo::drawCyclesKnob(canvas, assets_, pt(534.0f, kY_Pan + 1.0f).x, pt(534.0f, kY_Pan + 1.0f).y, 14.6f * ppm,
                          state_.crLevel, KnobStyle::Ivory, false, isCtrlHov("m_cr"));
    skeuo::drawCyclesKnob(canvas, assets_, pt(566.0f, kY_Pan + 1.0f).x, pt(566.0f, kY_Pan + 1.0f).y, 14.6f * ppm,
                          state_.phonesLevel, KnobStyle::Ivory, false, isCtrlHov("m_phones"));
  }

  // --- 5E. Master 6-Column 100mm Ridged Fader Bay (SUB, AUX 1, AUX 2, AUX 3, AUX 4, MAIN) ---
  {
    const auto mfDiv = pt(kMasterX, kY_FaderBay);
    canvas.setColor(0x55d8dfe8);
    canvas.segment(mfDiv.x, mfDiv.y, pt(kMasterX + kMasterW, kY_FaderBay).x, mfDiv.y, std::max(0.6f, 0.35f * ppm), false);

    struct MasterStripSpec {
      const char* name;
      const char* faderId;
      const char* muteId;
      const char* routeId;
      const char* routeLbl;
      float routeY;
      float faderVal;
      bool muteVal;
      bool routeVal;
      FaderStyle style;
    };
    const MasterStripSpec specs[6] = {
      { "SUB",   "sub_fader",  "sub_mute",  "sub_main",   "MAIN", kY_MainSw, state_.subFader,  state_.subMute,  state_.subToMain, FaderStyle::White },
      { "AUX 1", "mon1_fader", "mon1_mute", "mon1_afl",   "AFL",  kY_PflSw,  state_.mon1Fader, state_.mon1Mute, state_.mon1Afl,   FaderStyle::Amber },
      { "AUX 2", "mon2_fader", "mon2_mute", "mon2_afl",   "AFL",  kY_PflSw,  state_.mon2Fader, state_.mon2Mute, state_.mon2Afl,   FaderStyle::Amber },
      { "AUX 3", "aux3_fader", "aux3_mute", "aux3_afl",   "AFL",  kY_PflSw,  state_.aux3Fader, state_.aux3Mute, state_.aux3Afl,   FaderStyle::Gold  },
      { "AUX 4", "aux4_fader", "aux4_mute", "aux4_afl",   "AFL",  kY_PflSw,  state_.aux4Fader, state_.aux4Mute, state_.aux4Afl,   FaderStyle::Gold  },
      { "MAIN",  "main_fader", "main_mute", "main_pcbus", "PC",   kY_RecSw,  state_.mainFader, state_.mainMute, state_.mainPcBus, FaderStyle::Red   },
    };

    for (int m = 0; m < 6; ++m) {
      const float mx = kMasterX + static_cast<float>(m) * kMasterColW;
      if (m > 0) {
        const auto dT = pt(mx, kY_FaderBay);
        const auto dB = pt(mx, 529.0f);
        canvas.setColor(0x880b0d11);
        canvas.segment(dT.x, dT.y, dB.x, dB.y, std::max(0.7f, 0.4f * ppm), false);
      }

      const auto mlP = pt(mx + 5.8f, kY_MuteRow);
      skeuo::drawCyclesLed(canvas, assets_, mlP.x, mlP.y, 2.3f * ppm, LedColor::Amber, specs[m].muteVal ? 1.0f : 0.0f);
      const auto msP = pt(mx + 14.5f, kY_MuteRow - 2.3f);
      skeuo::drawHardwareSwitch(canvas, assets_, msP.x, msP.y, 5.2f * ppm, 4.4f * ppm,
                                specs[m].muteVal, false, isCtrlHov(specs[m].muteId));
      txt("MUTE", mx + 10.6f, 384.8f, 11.4f, 3.0f, 1.55f, 0xffdbe2ec);

      const auto slotP = pt(mx + 7.8f, kY_SlotTop);
      skeuo::drawStudioFader(canvas, assets_, slotP.x, slotP.y, kY_SlotH * ppm, ppm,
                             specs[m].faderVal, specs[m].style, false, isCtrlHov(specs[m].faderId));

      const auto rSw = pt(mx + 14.5f, specs[m].routeY - 2.3f);
      skeuo::drawHardwareSwitch(canvas, assets_, rSw.x, rSw.y, 5.2f * ppm, 4.4f * ppm,
                                specs[m].routeVal, false, isCtrlHov(specs[m].routeId));
      txt(specs[m].routeLbl, mx + 11.4f, specs[m].routeY + 3.0f, 10.6f, 3.0f, 1.55f,
          specs[m].routeVal ? 0xfffef08a : 0xffaeb8c4);

      txt(specs[m].name, mx, kY_BotNum - 2.2f, kMasterColW, 5.5f, 3.2f,
          m == 5 ? 0xfffca5a5 : 0xffedf2f8);
    }
  }
}

void StudioCanvasFrame::drawOutboardUnit(visage::Canvas& canvas, const OutboardUnit& unit, int unitIdx) {
  const float z = state_.camZoom;
  const float ppm = kMm * z;
  const auto tl = worldToScreen(unit.worldX, unit.worldY);
  const float uw = unit.worldW * z;
  const float uh = unit.worldH * z;

  auto utxt = [&](const std::string& str, float mmX, float mmY, float mmW, float mmH,
                  float fontMm, uint32_t col,
                  visage::Font::Justification j = visage::Font::kCenter,
                  bool semi = true, bool mono = false) {
    skeuo::drawSilkscreenText(canvas, assets_, str, tl.x + mmX * ppm, tl.y + mmY * ppm,
                              mmW * ppm, mmH * ppm, fontMm * ppm, col, j, semi, mono);
  };

  uint32_t tint = 0xffffffff;
  if (unit.kind != OutboardKind::ReverbR200) tint = 0xff808690;

  skeuo::drawReverbFaceplate(canvas, assets_, tl.x, tl.y, uw, uh, z, tint);

  const float earW = 20.0f * ppm;
  canvas.setColor(0x46000000);
  canvas.rectangle(tl.x, tl.y, earW, uh);
  canvas.rectangle(tl.x + uw - earW, tl.y, earW, uh);
  canvas.setColor(0xff0b0d12);
  for (float ex : { tl.x + 10.0f * ppm, tl.x + uw - 10.0f * ppm }) {
    for (float ey : { tl.y + 18.0f * ppm, tl.y + uh - 18.0f * ppm })
      canvas.roundedRectangle(ex - 4.8f * ppm, ey - 2.6f * ppm, 9.6f * ppm, 5.2f * ppm, 2.4f * ppm);
  }

  canvas.setColor(0x52000000);
  canvas.rectangle(tl.x + earW, tl.y, uw - earW * 2.0f, 22.0f * ppm);
  canvas.setColor(0x28ffffff);
  canvas.segment(tl.x + earW, tl.y + 22.0f * ppm, tl.x + uw - earW, tl.y + 22.0f * ppm, 0.9f, false);

  utxt(unit.brand, 26.0f, 3.5f, 150.0f, 6.0f, 4.2f, 0xfff1f5f9, visage::Font::kLeft);
  utxt(unit.model, 26.0f, 11.2f, 180.0f, 5.0f, 3.1f, 0xff93c5fd, visage::Font::kLeft);

  auto isJackHov = [&](const std::string& id) {
    return hoveredJackIdx_ >= 0 &&
           hoveredJackIdx_ < static_cast<int>(state_.jacks.size()) &&
           state_.jacks[hoveredJackIdx_].id == id;
  };
  auto isJackPatched = [&](const std::string& id) {
    for (const auto& c : state_.cables) {
      if (c.fromJackId == id || c.toJackId == id)
        return true;
    }
    return false;
  };

  struct JackDef { const char* suf; const char* lbl; float mmX; };
  const JackDef rJacks[4] = {
    { ":in_l",  "IN L",  232.0f },
    { ":in_r",  "IN R",  264.0f },
    { ":out_l", "OUT L", 324.0f },
    { ":out_r", "OUT R", 356.0f },
  };
  for (const auto& rj : rJacks) {
    const std::string jid = unit.id + rj.suf;
    skeuo::drawTrsSocket(canvas, assets_, tl.x + rj.mmX * ppm, tl.y + 11.0f * ppm,
                         12.5f * ppm, isJackHov(jid), isJackPatched(jid));
    utxt(rj.lbl, rj.mmX - 12.0f, 17.8f, 24.0f, 3.6f, 2.2f, 0xffdbeafe);
  }

  canvas.setColor(0xff060c14);
  canvas.roundedRectangle(tl.x + 28.0f * ppm, tl.y + 32.0f * ppm, 140.0f * ppm, 24.0f * ppm, 2.5f * ppm);
  canvas.setColor(0x4038bdf8);
  canvas.roundedRectangleBorder(tl.x + 28.0f * ppm, tl.y + 32.0f * ppm, 140.0f * ppm, 24.0f * ppm, 2.5f * ppm, 0.9f);
  utxt(kReverbPrograms[unit.programIdx % 6], 33.0f, 35.5f, 130.0f, 9.0f, 5.4f, 0xff67e8f9, visage::Font::kLeft, true, true);
  utxt(unit.bypass ? "BYPASSED" : "48kHz  24-BIT  STEREO", 33.0f, 46.8f, 130.0f, 6.0f, 3.0f,
       unit.bypass ? 0xfff87171 : 0xff38bdf8, visage::Font::kLeft, true, true);

  skeuo::drawLedBarMeter(canvas, tl.x + 28.0f * ppm, tl.y + 62.0f * ppm, 76.0f * ppm, 6.5f * ppm, unit.meterL, 12, true);
  skeuo::drawLedBarMeter(canvas, tl.x + 28.0f * ppm, tl.y + 71.0f * ppm, 76.0f * ppm, 6.5f * ppm, unit.meterR, 12, true);

  auto isCtrlHov = [&](const std::string& id) {
    return hoveredControlIdx_ >= 0 &&
           hoveredControlIdx_ < static_cast<int>(controls_.size()) &&
           controls_[hoveredControlIdx_].id == id;
  };
  skeuo::drawHardwareSwitch(canvas, assets_, tl.x + 112.0f * ppm, tl.y + 62.0f * ppm,
                            24.0f * ppm, 12.0f * ppm, false, true, isCtrlHov(unit.id + "_prog"));
  utxt("PROG", 112.0f, 75.5f, 24.0f, 4.0f, 2.3f, 0xffdbeafe);

  skeuo::drawHardwareSwitch(canvas, assets_, tl.x + 144.0f * ppm, tl.y + 62.0f * ppm,
                            24.0f * ppm, 12.0f * ppm, unit.bypass, true, isCtrlHov(unit.id + "_byp"));
  utxt("BYPASS", 144.0f, 75.5f, 24.0f, 4.0f, 2.3f, 0xffdbeafe);

  const float vals[5] = { unit.knob1, unit.knob2, unit.knob3, unit.knob4, unit.knob5 };
  const char* lbls[5] = { "INPUT", "PRE-DLY", "DECAY", "DAMP", "MIX" };
  for (int k = 0; k < 5; ++k) {
    const float kx = 196.0f + static_cast<float>(k) * 38.0f;
    utxt(lbls[k], kx - 16.0f, 34.0f, 32.0f, 4.5f, 2.6f, 0xffdbeafe);
    skeuo::drawCyclesKnob(canvas, assets_, tl.x + kx * ppm, tl.y + 56.0f * ppm, 20.0f * ppm,
                          vals[k], KnobStyle::Silver, false,
                          isCtrlHov(unit.id + "_k" + std::to_string(k)));
  }

  if (draggingOutboardIdx_ == unitIdx) {
    canvas.setColor(0x9938bdf8);
    canvas.roundedRectangleBorder(tl.x, tl.y, uw, uh, 3.0f, 2.0f);
  }
}

void StudioCanvasFrame::drawTeachingOverlay(visage::Canvas& canvas) {
  const float ppm = kMm * state_.camZoom;
  auto drawCallout = [&](float mmX, float mmY, float mmW, float mmH, const char* title, uint32_t col) {
    const auto p = worldToScreen(mmToW(mmX), mmToW(mmY));
    const visage::Color c = visage::Color::fromARGB(col);
    canvas.setColor(c.withAlpha(0.14f));
    canvas.roundedRectangle(p.x, p.y, mmW * ppm, mmH * ppm, 4.0f);
    canvas.setColor(c.withAlpha(0.85f));
    canvas.roundedRectangleBorder(p.x, p.y, mmW * ppm, mmH * ppm, 4.0f, 1.5f);
    skeuo::drawSilkscreenText(canvas, assets_, title, p.x + 4.0f, p.y + 3.0f,
                              (mmW - 4.0f) * ppm, 12.0f * ppm, 4.6f * ppm,
                              col, visage::Font::kLeft, true, false);
  };

  drawCallout(22.0f,  94.0f, 428.0f,  72.0f, "1. PREAMP, HPF, MODE & COMP", 0xfff87171);
  drawCallout(22.0f, 166.5f, 403.0f,  77.5f, "2. 3-BAND SEMI-PARAMETRIC EQ", 0xff60a5fa);
  drawCallout(22.0f, 244.0f, 428.0f,  93.0f, "3. 5 AUX SENDS (AUX 1-4 + FX)", 0xfffbbf24);
  drawCallout(22.0f, 360.0f, 428.0f, 168.0f, "4. 100mm CHANNEL FADERS & ROUTING", 0xff4ade80);
  drawCallout(453.0f, 95.0f, 132.0f, 433.0f, "5. MASTER GEQ, OLED & 6 BUS FADERS", 0xffc084fc);
}

void StudioCanvasFrame::drawTooltipPill(visage::Canvas& canvas) {
  if (!state_.showTooltip || state_.activeTooltip.empty())
    return;
  const float tw = std::clamp(static_cast<float>(state_.activeTooltip.size()) * 7.2f + 22.0f, 96.0f, 310.0f);
  const float th = 24.0f;
  const float tx = std::clamp(state_.tooltipScreenX + 14.0f, 10.0f, width() - tw - 10.0f);
  const float ty = std::clamp(state_.tooltipScreenY - 32.0f, 8.0f, height() - th - 10.0f);

  canvas.setColor(0xee0f1217);
  canvas.roundedRectangle(tx, ty, tw, th, 5.0f);
  canvas.setColor(0x40ffffff);
  canvas.roundedRectangleBorder(tx, ty, tw, th, 5.0f, 1.0f);
  canvas.setColor(0xffe2e8f0);
  canvas.text(state_.activeTooltip, assets_.uiSemibold(11.0f), visage::Font::kCenter, tx, ty, tw, th);
}

int StudioCanvasFrame::hitTestControl(float wx, float wy) const {
  for (int i = static_cast<int>(controls_.size()) - 1; i >= 0; --i) {
    const auto& c = controls_[i];
    if (wx >= c.wx && wx <= c.wx + c.ww && wy >= c.wy && wy <= c.wy + c.wh)
      return i;
  }
  return -1;
}

int StudioCanvasFrame::hitTestJack(float wx, float wy) const {
  const float rSq = mmToW(11.5f) * mmToW(11.5f);
  for (int i = static_cast<int>(state_.jacks.size()) - 1; i >= 0; --i) {
    const float dx = wx - state_.jacks[i].worldX;
    const float dy = wy - state_.jacks[i].worldY;
    if (dx * dx + dy * dy <= rSq)
      return i;
  }
  return -1;
}

int StudioCanvasFrame::hitTestOutboard(float wx, float wy) const {
  for (int i = static_cast<int>(outboardRects_.size()) - 1; i >= 0; --i) {
    const auto& r = outboardRects_[i];
    if (wx >= r.wx && wx <= r.wx + r.ww && wy >= r.wy && wy <= r.wy + r.wh)
      return r.outboardIndex;
  }
  return -1;
}

std::string StudioCanvasFrame::formatControlValue(const WorldControl& ctrl) const {
  char buf[96]{};
  if (ctrl.kind == ControlKind::Fader && ctrl.floatTarget) {
    const float v = *ctrl.floatTarget;
    if (v <= 0.01f) std::snprintf(buf, sizeof(buf), "%s: -inf dB", ctrl.label.c_str());
    else {
      const float db = (v - 0.74f) * 38.5f;
      std::snprintf(buf, sizeof(buf), "%s: %+.1f dB", ctrl.label.c_str(), db);
    }
    return buf;
  }
  if ((ctrl.kind == ControlKind::Knob || ctrl.kind == ControlKind::GeqSlider) && ctrl.floatTarget) {
    std::snprintf(buf, sizeof(buf), "%s: %d%%", ctrl.label.c_str(),
                  static_cast<int>(std::lround(*ctrl.floatTarget * 100.0f)));
    return buf;
  }
  if (ctrl.kind == ControlKind::Button && ctrl.boolTarget) {
    std::snprintf(buf, sizeof(buf), "%s: %s", ctrl.label.c_str(), *ctrl.boolTarget ? "ON" : "OFF");
    return buf;
  }
  if (ctrl.kind == ControlKind::ModeCycle && ctrl.modeTarget) {
    const char* m = (*ctrl.modeTarget == InputMode::Live) ? "LIVE"
                  : (*ctrl.modeTarget == InputMode::Daw ? "PC" : "MTR");
    std::snprintf(buf, sizeof(buf), "%s: %s", ctrl.label.c_str(), m);
    return buf;
  }
  return ctrl.label;
}

void StudioCanvasFrame::mouseDown(const visage::MouseEvent& e) {
  const auto wp = screenToWorld(e.position.x, e.position.y);

  if (e.isMiddleButton() || (e.isLeftButton() && spaceHeld_)) {
    panning_ = true;
    lastDragScreen_ = e.position;
    setCursorStyle(visage::MouseCursor::Dragging);
    return;
  }

  const int jIdx = hitTestJack(wp.x, wp.y);
  if (jIdx >= 0) {
    const std::string jid = state_.jacks[jIdx].id;
    if (e.isRightButton()) {
      auto it = std::remove_if(state_.cables.begin(), state_.cables.end(), [&](const PatchCable& c) {
        return c.fromJackId == jid || c.toJackId == jid;
      });
      state_.cables.erase(it, state_.cables.end());
      redraw();
      return;
    }
    if (e.isLeftButton()) {
      state_.draggingCable = true;
      state_.dragStartJackId = jid;
      state_.dragCursorWorldX = wp.x;
      state_.dragCursorWorldY = wp.y;
      setCursorStyle(visage::MouseCursor::Crosshair);
      redraw();
      return;
    }
  }

  const int cIdx = hitTestControl(wp.x, wp.y);
  if (cIdx >= 0 && e.isLeftButton()) {
    auto& ctrl = controls_[cIdx];
    if (e.repeat_click_count >= 2 && ctrl.floatTarget) {
      *ctrl.floatTarget = ctrl.defaultValue;
      state_.activeTooltip = formatControlValue(ctrl);
      state_.tooltipScreenX = e.position.x;
      state_.tooltipScreenY = e.position.y;
      state_.showTooltip = true;
      redraw();
      return;
    }
    if (ctrl.kind == ControlKind::Button && ctrl.boolTarget) {
      *ctrl.boolTarget = !(*ctrl.boolTarget);
      state_.activeTooltip = formatControlValue(ctrl);
      state_.tooltipScreenX = e.position.x;
      state_.tooltipScreenY = e.position.y;
      state_.showTooltip = true;
      redraw();
      return;
    }
    if (ctrl.kind == ControlKind::ModeCycle && ctrl.modeTarget) {
      const int next = (static_cast<int>(*ctrl.modeTarget) + 1) % 3;
      *ctrl.modeTarget = static_cast<InputMode>(next);
      state_.activeTooltip = formatControlValue(ctrl);
      state_.tooltipScreenX = e.position.x;
      state_.tooltipScreenY = e.position.y;
      state_.showTooltip = true;
      redraw();
      return;
    }
    if (ctrl.kind == ControlKind::ActionBtn) {
      if (ctrl.actionCode == 2) state_.fxProgramIdx = (state_.fxProgramIdx + 1) % 16;
      else if (ctrl.actionCode == 5) { state_.isPlaying = false; state_.playheadSec = 0.0; }
      else if (ctrl.actionCode == 6) { state_.isPlaying = !state_.isPlaying; }
      else if (ctrl.actionCode >= 10) {
        const int uIdx = ctrl.actionCode - 10;
        if (uIdx >= 0 && uIdx < static_cast<int>(state_.outboard.size()))
          state_.outboard[uIdx].programIdx = (state_.outboard[uIdx].programIdx + 1) % 6;
      }
      redraw();
      return;
    }
    if (ctrl.floatTarget) {
      activeControlIdx_ = cIdx;
      dragStartValue_ = *ctrl.floatTarget;
      dragStartScreen_ = e.position;
      state_.activeTooltip = formatControlValue(ctrl);
      state_.tooltipScreenX = e.position.x;
      state_.tooltipScreenY = e.position.y;
      state_.showTooltip = true;
      setCursorStyle(visage::MouseCursor::VerticalResize);
      redraw();
      return;
    }
  }

  const int obIdx = hitTestOutboard(wp.x, wp.y);
  if (obIdx >= 0 && e.isLeftButton()) {
    draggingOutboardIdx_ = obIdx;
    outboardGrabOffsetX_ = wp.x - state_.outboard[obIdx].worldX;
    outboardGrabOffsetY_ = wp.y - state_.outboard[obIdx].worldY;
    setCursorStyle(visage::MouseCursor::Dragging);
    redraw();
    return;
  }

  if (e.isLeftButton()) {
    panning_ = true;
    lastDragScreen_ = e.position;
    setCursorStyle(visage::MouseCursor::Dragging);
  }
}

void StudioCanvasFrame::mouseDrag(const visage::MouseEvent& e) {
  if (panning_) {
    const float dx = (e.position.x - lastDragScreen_.x) / state_.camZoom;
    const float dy = (e.position.y - lastDragScreen_.y) / state_.camZoom;
    state_.targetX -= dx;
    state_.targetY -= dy;
    state_.camX -= dx * 0.72f;
    state_.camY -= dy * 0.72f;
    lastDragScreen_ = e.position;
    redraw();
    return;
  }

  if (state_.draggingCable) {
    const auto wp = screenToWorld(e.position.x, e.position.y);
    state_.dragCursorWorldX = wp.x;
    state_.dragCursorWorldY = wp.y;
    hoveredJackIdx_ = hitTestJack(wp.x, wp.y);
    redraw();
    return;
  }

  if (activeControlIdx_ >= 0 && activeControlIdx_ < static_cast<int>(controls_.size())) {
    auto& ctrl = controls_[activeControlIdx_];
    if (ctrl.floatTarget) {
      const float dy = dragStartScreen_.y - e.position.y;
      const float sens = e.isShiftDown() ? 0.0018f : 0.0055f;
      *ctrl.floatTarget = std::clamp(dragStartValue_ + dy * sens, 0.0f, 1.0f);
      state_.activeTooltip = formatControlValue(ctrl);
      state_.tooltipScreenX = e.position.x;
      state_.tooltipScreenY = e.position.y;
      state_.showTooltip = true;
      redraw();
    }
    return;
  }

  if (draggingOutboardIdx_ >= 0 && draggingOutboardIdx_ < static_cast<int>(state_.outboard.size())) {
    const auto wp = screenToWorld(e.position.x, e.position.y);
    state_.outboard[draggingOutboardIdx_].worldX = wp.x - outboardGrabOffsetX_;
    state_.outboard[draggingOutboardIdx_].worldY = wp.y - outboardGrabOffsetY_;
    rebuildLayout();
    redraw();
  }
}

void StudioCanvasFrame::mouseUp(const visage::MouseEvent& e) {
  if (state_.draggingCable) {
    const auto wp = screenToWorld(e.position.x, e.position.y);
    const int endIdx = hitTestJack(wp.x, wp.y);
    if (endIdx >= 0 && state_.jacks[endIdx].id != state_.dragStartJackId) {
      const uint32_t col = kCablePalette[state_.cables.size() % kCablePalette.size()];
      state_.cables.push_back({ state_.dragStartJackId, state_.jacks[endIdx].id, col });
    }
    state_.draggingCable = false;
    state_.dragStartJackId.clear();
  }
  panning_ = false;
  activeControlIdx_ = -1;
  draggingOutboardIdx_ = -1;
  state_.showTooltip = false;
  setCursorStyle(spaceHeld_ ? visage::MouseCursor::Drag : visage::MouseCursor::Arrow);
  redraw();
}

void StudioCanvasFrame::mouseMove(const visage::MouseEvent& e) {
  const auto wp = screenToWorld(e.position.x, e.position.y);
  const int nextJack = hitTestJack(wp.x, wp.y);
  const int nextCtrl = (nextJack >= 0) ? -1 : hitTestControl(wp.x, wp.y);

  if (nextJack != hoveredJackIdx_ || nextCtrl != hoveredControlIdx_) {
    hoveredJackIdx_ = nextJack;
    hoveredControlIdx_ = nextCtrl;
    if (hoveredJackIdx_ >= 0) {
      state_.activeTooltip = state_.jacks[hoveredJackIdx_].label + " (Drag to patch / Right-click unplug)";
      state_.showTooltip = true;
      setCursorStyle(visage::MouseCursor::Crosshair);
    }
    else if (hoveredControlIdx_ >= 0) {
      state_.activeTooltip = formatControlValue(controls_[hoveredControlIdx_]);
      state_.showTooltip = true;
      setCursorStyle(visage::MouseCursor::Pointing);
    }
    else {
      state_.showTooltip = false;
      setCursorStyle(spaceHeld_ ? visage::MouseCursor::Drag : visage::MouseCursor::Arrow);
    }
    redraw();
  }
  if (state_.showTooltip) {
    state_.tooltipScreenX = e.position.x;
    state_.tooltipScreenY = e.position.y;
  }
}

void StudioCanvasFrame::mouseExit(const visage::MouseEvent&) {
  hoveredControlIdx_ = -1;
  hoveredJackIdx_ = -1;
  state_.showTooltip = false;
  redraw();
}

bool StudioCanvasFrame::mouseWheel(const visage::MouseEvent& e) {
  const float delta = e.wheel_delta_y;
  if (std::abs(delta) < 0.0001f)
    return false;
  const auto worldBefore = screenToWorld(e.position.x, e.position.y);
  const float factor = std::pow(1.13f, delta);
  const float nextZoom = std::clamp(state_.targetZoom * factor, kMinZoom, kMaxZoom);
  state_.targetZoom = nextZoom;
  state_.targetX = worldBefore.x - (e.position.x - width() * 0.5f) / nextZoom;
  state_.targetY = worldBefore.y - (e.position.y - height() * 0.5f) / nextZoom;
  redraw();
  return true;
}

bool StudioCanvasFrame::keyPress(const visage::KeyEvent& e) {
  if (e.keyCode() == visage::KeyCode::Space) {
    spaceHeld_ = true;
    setCursorStyle(visage::MouseCursor::Drag);
    return true;
  }
  if (e.keyCode() == visage::KeyCode::Number1) { applyCameraPreset(1); return true; }
  if (e.keyCode() == visage::KeyCode::Number2) { applyCameraPreset(2); return true; }
  if (e.keyCode() == visage::KeyCode::Number3) { applyCameraPreset(3); return true; }
  if (e.keyCode() == visage::KeyCode::Number4) { applyCameraPreset(4); return true; }
  return false;
}

bool StudioCanvasFrame::keyRelease(const visage::KeyEvent& e) {
  if (e.keyCode() == visage::KeyCode::Space) {
    spaceHeld_ = false;
    if (!panning_)
      setCursorStyle(visage::MouseCursor::Arrow);
    return true;
  }
  return false;
}

} // namespace consolelab::spike
