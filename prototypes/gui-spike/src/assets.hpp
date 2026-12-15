// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <visage_graphics/canvas.h>
#include <visage_graphics/font.h>
#include <visage_graphics/image.h>
#include <visage_graphics/shader.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace consolelab::spike {

struct PbrShaders {
  std::unique_ptr<visage::Shader> electrostaticChassis;
  std::unique_ptr<visage::Shader> walnutWood;
  std::unique_ptr<visage::Shader> reverbBrushedBlue;
  std::unique_ptr<visage::Shader> knobPbr;
  std::unique_ptr<visage::Shader> xlrPbr;
  std::unique_ptr<visage::Shader> trsPbr;
  std::unique_ptr<visage::Shader> faderPbr;
  std::unique_ptr<visage::Shader> ledPbr;
  std::unique_ptr<visage::Shader> switchPbr;

  void init();
};

// Decoded straight-RGBA8 Cycles sprite with automatic 2x2 box-filtered MIP pyramid
// Uploaded ONCE to GPU ImageAtlas (raw = true) -> ZERO CPU resizing during smooth zoom!
struct MipSprite {
  struct Level {
    std::vector<uint8_t> rgba;
    int w = 0;
    int h = 0;
    visage::Image image;
  };
  std::array<Level, 3> mips; // 0 = full res, 1 = half res, 2 = quarter res
  int numLevels = 0;

  bool valid() const { return numLevels > 0 && mips[0].w > 0; }

  // Select ideal MIP level for a single sprite (or single 8x8 atlas cell) rendered at targetPx
  const Level& selectForCellSize(float targetPx, int gridDiv = 1) const {
    if (numLevels >= 3) {
      const float cell2 = static_cast<float>(mips[2].w) / static_cast<float>(gridDiv);
      if (targetPx <= cell2 * 1.12f)
        return mips[2];
    }
    if (numLevels >= 2) {
      const float cell1 = static_cast<float>(mips[1].w) / static_cast<float>(gridDiv);
      if (targetPx <= cell1 * 1.12f)
        return mips[1];
    }
    return mips[0];
  }
};

enum class KnobStyle {
  Red = 0,
  Teal,
  Blue,
  Amber,
  Orange,
  Ivory,
  Silver,
  Count
};

enum class FaderStyle {
  White = 0,
  Amber,
  Gold,
  Red,
  Count
};

enum class LedColor {
  Green = 0,
  Red,
  Amber,
  Count
};

struct CyclesKit {
  std::array<MipSprite, static_cast<size_t>(KnobStyle::Count)> knobs64;
  std::array<MipSprite, static_cast<size_t>(FaderStyle::Count)> faders;
  std::array<MipSprite, static_cast<size_t>(LedColor::Count)> ledOff;
  std::array<MipSprite, static_cast<size_t>(LedColor::Count)> ledOn;

  MipSprite xlrFemale;
  MipSprite xlrMale;
  MipSprite trsJack;
  MipSprite switchUp;
  MipSprite switchDown;
  MipSprite switchRecUp;
  MipSprite switchRecLit;

  MipSprite panelGunmetal;
  MipSprite panelFaderSlate;
  MipSprite panelMasterPlate;
  MipSprite panelWalnut;
  MipSprite panelReverbCobalt;

  bool loaded = false;
};

class SpikeAssets {
public:
  bool load(const std::filesystem::path& exeDir);
  void setDpiScale(float scale);

  PbrShaders& shaders() { return shaders_; }
  const PbrShaders& shaders() const { return shaders_; }
  const CyclesKit& cycles() const { return cycles_; }

  const visage::Font& uiRegular(float sizePx);
  const visage::Font& uiSemibold(float sizePx);
  const visage::Font& mono(float sizePx);

private:
  PbrShaders shaders_;
  CyclesKit cycles_;
  float dpiScale_ = 1.0f;

  std::string regularFontPath_;
  std::string semiboldFontPath_;
  std::string monoFontPath_;

  std::unordered_map<int, visage::Font> regularCache_;
  std::unordered_map<int, visage::Font> semiboldCache_;
  std::unordered_map<int, visage::Font> monoCache_;
};

} // namespace consolelab::spike
