// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets.hpp"

#include <visage_graphics/canvas.h>

#include <cstdint>
#include <string>

namespace consolelab::spike::skeuo {

void drawStudioBackdrop(visage::Canvas& canvas, float w, float h, float camX, float camY, float zoom);

// Cycles-raytraced matte-satin brushed gunmetal / slate / titanium / walnut / cobalt surfaces
void drawCyclesPanelSurface(visage::Canvas& canvas, const MipSprite& sprite,
                            float x, float y, float w, float h, uint32_t tint = 0xffffffff);

void drawWalnutWoodCheek(visage::Canvas& canvas, SpikeAssets& assets,
                         float x, float y, float w, float h, float zoom);

void drawReverbFaceplate(visage::Canvas& canvas, SpikeAssets& assets,
                         float x, float y, float w, float h, float zoom,
                         uint32_t baseColor = 0xffffffff);

// True-scale world-locked silkscreen typography (100% locked to panel mm, zero zoom ballooning!)
void drawSilkscreenText(visage::Canvas& canvas, SpikeAssets& assets,
                        const std::string& text, float x, float y, float w, float h,
                        float fontPx, uint32_t argb,
                        visage::Font::Justification justify = visage::Font::kCenter,
                        bool semibold = true, bool mono = false);

// Cycles-raytraced 256px Female / Male XLRs & Satin Chrome Hex-Nut TRS Jacks
void drawXlrSocket(visage::Canvas& canvas, SpikeAssets& assets,
                   float cx, float cy, float diameter,
                   bool isMale, bool hovered, bool patched);

void drawTrsSocket(visage::Canvas& canvas, SpikeAssets& assets,
                   float cx, float cy, float diameter, bool hovered, bool patched);

void drawRcaSocket(visage::Canvas& canvas, float cx, float cy, float diameter,
                   bool isRed, bool hovered, bool patched);

void drawScrewHead(visage::Canvas& canvas, float cx, float cy, float diameter);

// Cycles-raytraced optical glass/epoxy dome LED + physical colored bloom halo when lit
void drawCyclesLed(visage::Canvas& canvas, SpikeAssets& assets,
                   float cx, float cy, float lensDiameterPx,
                   LedColor color, float litIntensity01);

// Cycles-raytraced molded pushbutton (UP / DOWN + wide backlit REC switch)
void drawHardwareSwitch(visage::Canvas& canvas, SpikeAssets& assets,
                        float x, float y, float w, float h,
                        bool pressed, bool isWideRec, bool hovered);

// Cycles-raytraced 64-frame 256px cylindrical rotary knob + crisp vector radial scale ticks
void drawCyclesKnob(visage::Canvas& canvas, SpikeAssets& assets,
                    float cx, float cy, float diameter, float normalizedVal,
                    KnobStyle style, bool bipolarTicks = false, bool hovered = false);

void drawSlideModeSwitch(visage::Canvas& canvas, float x, float y, float w, float h,
                         int modeIndex, bool hovered = false);

// Cycles-raytraced ridged 100mm concave saddle fader + crisp silkscreen dB ladder
void drawStudioFader(visage::Canvas& canvas, SpikeAssets& assets,
                     float slotCenterX, float slotTopY, float slotH,
                     float pxPerMm, float normalizedVal,
                     FaderStyle style, bool drawDbNumbers, bool hovered = false);

// Physically glowing stereo LED bar meter
void drawLedBarMeter(visage::Canvas& canvas, float x, float y, float w, float h,
                     float level01, int numSegments = 12, bool horizontal = false);

void drawPatchCable(visage::Canvas& canvas, float x1, float y1, float x2, float y2,
                    uint32_t colorArgb, float zoom, bool hovered = false);

} // namespace consolelab::spike::skeuo
