// SPDX-License-Identifier: GPL-3.0-or-later
#include "assets.hpp"

#include "embedded/spike_shaders.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#include <stb/stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace consolelab::spike {

namespace {

std::filesystem::path resolveAssetRoot(const std::filesystem::path& exeDir) {
  std::vector<std::filesystem::path> candidates = {
    exeDir / "assets",
    std::filesystem::current_path() / "assets",
    std::filesystem::current_path() / "prototypes" / "gui-spike" / "assets",
  };
  for (const auto& candidate : candidates) {
    if (std::filesystem::exists(candidate / "cycles") ||
        std::filesystem::exists(candidate / "fonts"))
      return candidate;
  }
  return exeDir / "assets";
}

int fontBucket(float sizePx) {
  return std::clamp(static_cast<int>(std::lround(sizePx * 4.0f)), 10, 480);
}

// High-quality premultiplied-alpha-aware 2x2 box downsample (prevents dark fringes on soft Cycles shadows!)
void downsample2x(const MipSprite::Level& src, MipSprite::Level& dst) {
  dst.w = std::max(1, src.w / 2);
  dst.h = std::max(1, src.h / 2);
  dst.rgba.resize(static_cast<size_t>(dst.w) * static_cast<size_t>(dst.h) * 4u);

  for (int y = 0; y < dst.h; ++y) {
    const int sy0 = std::min(src.h - 1, y * 2);
    const int sy1 = std::min(src.h - 1, y * 2 + 1);
    for (int x = 0; x < dst.w; ++x) {
      const int sx0 = std::min(src.w - 1, x * 2);
      const int sx1 = std::min(src.w - 1, x * 2 + 1);

      const uint8_t* p00 = &src.rgba[(static_cast<size_t>(sy0) * src.w + sx0) * 4u];
      const uint8_t* p10 = &src.rgba[(static_cast<size_t>(sy0) * src.w + sx1) * 4u];
      const uint8_t* p01 = &src.rgba[(static_cast<size_t>(sy1) * src.w + sx0) * 4u];
      const uint8_t* p11 = &src.rgba[(static_cast<size_t>(sy1) * src.w + sx1) * 4u];

      float aSum = 0.0f;
      float rSum = 0.0f, gSum = 0.0f, bSum = 0.0f;
      for (const uint8_t* p : { p00, p10, p01, p11 }) {
        const float a = static_cast<float>(p[3]);
        aSum += a;
        rSum += static_cast<float>(p[0]) * a;
        gSum += static_cast<float>(p[1]) * a;
        bSum += static_cast<float>(p[2]) * a;
      }

      uint8_t* out = &dst.rgba[(static_cast<size_t>(y) * dst.w + x) * 4u];
      const float avgA = aSum * 0.25f;
      out[3] = static_cast<uint8_t>(std::clamp(std::lround(avgA), 0l, 255l));
      if (aSum > 0.5f) {
        out[0] = static_cast<uint8_t>(std::clamp(std::lround(rSum / aSum), 0l, 255l));
        out[1] = static_cast<uint8_t>(std::clamp(std::lround(gSum / aSum), 0l, 255l));
        out[2] = static_cast<uint8_t>(std::clamp(std::lround(bSum / aSum), 0l, 255l));
      }
      else {
        out[0] = out[1] = out[2] = 0;
      }
    }
  }

  dst.image = visage::Image(dst.rgba.data(), static_cast<int>(dst.rgba.size()), dst.w, dst.h);
  dst.image.raw = true;
}

bool loadMipSprite(const std::filesystem::path& path, MipSprite& out, int maxLevels = 3) {
  int w = 0, h = 0, ch = 0;
  unsigned char* pixels = stbi_load(path.string().c_str(), &w, &h, &ch, 4);
  if (!pixels || w <= 0 || h <= 0) {
    if (pixels) stbi_image_free(pixels);
    return false;
  }

  auto& l0 = out.mips[0];
  l0.w = w;
  l0.h = h;
  l0.rgba.assign(pixels, pixels + static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
  stbi_image_free(pixels);

  l0.image = visage::Image(l0.rgba.data(), static_cast<int>(l0.rgba.size()), l0.w, l0.h);
  l0.image.raw = true;
  out.numLevels = 1;

  for (int lvl = 1; lvl < std::min(3, maxLevels); ++lvl) {
    if (out.mips[lvl - 1].w < 64 || out.mips[lvl - 1].h < 64)
      break;
    downsample2x(out.mips[lvl - 1], out.mips[lvl]);
    out.numLevels = lvl + 1;
  }
  return true;
}

} // namespace

void PbrShaders::init() {
  if (electrostaticChassis)
    return;
  using namespace ::spike::shaders;
  electrostaticChassis = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_electrostatic_chassis, visage::BlendMode::Alpha);
  walnutWood = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_walnut_wood, visage::BlendMode::Alpha);
  reverbBrushedBlue = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_reverb_brushed_blue, visage::BlendMode::Alpha);
  knobPbr = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_knob_pbr, visage::BlendMode::Alpha);
  xlrPbr = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_xlr_pbr, visage::BlendMode::Alpha);
  trsPbr = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_trs_pbr, visage::BlendMode::Alpha);
  faderPbr = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_fader_pbr, visage::BlendMode::Alpha);
  ledPbr = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_led_pbr, visage::BlendMode::Alpha);
  switchPbr = std::make_unique<visage::Shader>(
      vs_pbr_quad, fs_switch_pbr, visage::BlendMode::Alpha);
}

bool SpikeAssets::load(const std::filesystem::path& exeDir) {
  shaders_.init();
  const auto root = resolveAssetRoot(exeDir);
  const auto fontDir = root / "fonts";
  const auto cyclesDir = root / "cycles";

  // Load Blender Cycles Modular 3D CAD Kit (with MIP chains for zero-shimmer 60-144 FPS zoom!)
  if (std::filesystem::exists(cyclesDir)) {
    bool ok = true;
    ok &= loadMipSprite(cyclesDir / "knob_red_64.png",    cycles_.knobs64[static_cast<size_t>(KnobStyle::Red)],    3);
    ok &= loadMipSprite(cyclesDir / "knob_teal_64.png",   cycles_.knobs64[static_cast<size_t>(KnobStyle::Teal)],   3);
    ok &= loadMipSprite(cyclesDir / "knob_blue_64.png",   cycles_.knobs64[static_cast<size_t>(KnobStyle::Blue)],   3);
    ok &= loadMipSprite(cyclesDir / "knob_amber_64.png",  cycles_.knobs64[static_cast<size_t>(KnobStyle::Amber)],  3);
    ok &= loadMipSprite(cyclesDir / "knob_orange_64.png", cycles_.knobs64[static_cast<size_t>(KnobStyle::Orange)], 3);
    ok &= loadMipSprite(cyclesDir / "knob_ivory_64.png",  cycles_.knobs64[static_cast<size_t>(KnobStyle::Ivory)],  3);
    ok &= loadMipSprite(cyclesDir / "knob_silver_64.png", cycles_.knobs64[static_cast<size_t>(KnobStyle::Silver)], 3);

    ok &= loadMipSprite(cyclesDir / "fader_white.png", cycles_.faders[static_cast<size_t>(FaderStyle::White)], 2);
    ok &= loadMipSprite(cyclesDir / "fader_amber.png", cycles_.faders[static_cast<size_t>(FaderStyle::Amber)], 2);
    ok &= loadMipSprite(cyclesDir / "fader_gold.png",  cycles_.faders[static_cast<size_t>(FaderStyle::Gold)],  2);
    ok &= loadMipSprite(cyclesDir / "fader_red.png",   cycles_.faders[static_cast<size_t>(FaderStyle::Red)],   2);

    ok &= loadMipSprite(cyclesDir / "led_green_off.png", cycles_.ledOff[static_cast<size_t>(LedColor::Green)], 2);
    ok &= loadMipSprite(cyclesDir / "led_green_on.png",  cycles_.ledOn[static_cast<size_t>(LedColor::Green)],  2);
    ok &= loadMipSprite(cyclesDir / "led_red_off.png",   cycles_.ledOff[static_cast<size_t>(LedColor::Red)],   2);
    ok &= loadMipSprite(cyclesDir / "led_red_on.png",    cycles_.ledOn[static_cast<size_t>(LedColor::Red)],    2);
    ok &= loadMipSprite(cyclesDir / "led_amber_off.png", cycles_.ledOff[static_cast<size_t>(LedColor::Amber)], 2);
    ok &= loadMipSprite(cyclesDir / "led_amber_on.png",  cycles_.ledOn[static_cast<size_t>(LedColor::Amber)],  2);

    ok &= loadMipSprite(cyclesDir / "xlr_female.png",     cycles_.xlrFemale,    2);
    ok &= loadMipSprite(cyclesDir / "xlr_male.png",       cycles_.xlrMale,      2);
    ok &= loadMipSprite(cyclesDir / "trs_jack.png",       cycles_.trsJack,      2);
    ok &= loadMipSprite(cyclesDir / "switch_up.png",      cycles_.switchUp,     2);
    ok &= loadMipSprite(cyclesDir / "switch_down.png",    cycles_.switchDown,   2);
    ok &= loadMipSprite(cyclesDir / "switch_rec_up.png",  cycles_.switchRecUp,  2);
    ok &= loadMipSprite(cyclesDir / "switch_rec_lit.png", cycles_.switchRecLit, 2);

    loadMipSprite(cyclesDir / "panel_gunmetal.png",      cycles_.panelGunmetal,     1);
    loadMipSprite(cyclesDir / "panel_fader_slate.png",   cycles_.panelFaderSlate,   1);
    loadMipSprite(cyclesDir / "panel_master_plate.png",  cycles_.panelMasterPlate,  1);
    loadMipSprite(cyclesDir / "panel_walnut.png",        cycles_.panelWalnut,       1);
    loadMipSprite(cyclesDir / "panel_reverb_cobalt.png", cycles_.panelReverbCobalt, 1);

    cycles_.loaded = ok;
  }

  if (std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf"))
    regularFontPath_ = "C:/Windows/Fonts/segoeui.ttf";
  else if (std::filesystem::exists(fontDir / "Lato-Regular.ttf"))
    regularFontPath_ = (fontDir / "Lato-Regular.ttf").string();

  if (std::filesystem::exists("C:/Windows/Fonts/seguisb.ttf"))
    semiboldFontPath_ = "C:/Windows/Fonts/seguisb.ttf";
  else
    semiboldFontPath_ = regularFontPath_;

  if (std::filesystem::exists("C:/Windows/Fonts/consola.ttf"))
    monoFontPath_ = "C:/Windows/Fonts/consola.ttf";
  else if (std::filesystem::exists(fontDir / "DroidSansMono.ttf"))
    monoFontPath_ = (fontDir / "DroidSansMono.ttf").string();
  else
    monoFontPath_ = regularFontPath_;

  return !regularFontPath_.empty();
}

void SpikeAssets::setDpiScale(float scale) {
  const float clamped = std::clamp(scale, 1.0f, 3.0f);
  if (std::abs(clamped - dpiScale_) > 0.01f) {
    dpiScale_ = clamped;
    regularCache_.clear();
    semiboldCache_.clear();
    monoCache_.clear();
  }
}

const visage::Font& SpikeAssets::uiRegular(float sizePx) {
  const int bucket = fontBucket(sizePx);
  auto it = regularCache_.find(bucket);
  if (it != regularCache_.end())
    return it->second;
  if (regularCache_.size() > 160)
    regularCache_.clear();
  auto [inserted, _] = regularCache_.emplace(
      bucket, visage::Font(static_cast<float>(bucket) * 0.25f, regularFontPath_, dpiScale_));
  return inserted->second;
}

const visage::Font& SpikeAssets::uiSemibold(float sizePx) {
  const int bucket = fontBucket(sizePx);
  auto it = semiboldCache_.find(bucket);
  if (it != semiboldCache_.end())
    return it->second;
  if (semiboldCache_.size() > 160)
    semiboldCache_.clear();
  auto [inserted, _] = semiboldCache_.emplace(
      bucket, visage::Font(static_cast<float>(bucket) * 0.25f, semiboldFontPath_, dpiScale_));
  return inserted->second;
}

const visage::Font& SpikeAssets::mono(float sizePx) {
  const int bucket = fontBucket(sizePx);
  auto it = monoCache_.find(bucket);
  if (it != monoCache_.end())
    return it->second;
  if (monoCache_.size() > 160)
    monoCache_.clear();
  auto [inserted, _] = monoCache_.emplace(
      bucket, visage::Font(static_cast<float>(bucket) * 0.25f, monoFontPath_, dpiScale_));
  return inserted->second;
}

} // namespace consolelab::spike
