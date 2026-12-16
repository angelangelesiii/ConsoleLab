> **Archived proposal.** Use the [current AM2442 guide](../UI_UX_DESIGN.md) for implementation.

# ConsoleLab — UI/UX & Skeuomorphic Rendering Design

> The [interactive console guide](../STUDIO.md) describes the current implementation. The earlier design notes below are kept for historical context.

## 1. Visual Direction: Tactile Realism Built for Clarity

ConsoleLab bridges two worlds that rarely meet cleanly: the **warm, physical authority of classic pro-audio hardware emulations** (inspired by Arturia, Softube, and Universal Audio) and the **instant readability required by remote teachers over compressed video calls**.

- **Orthographic Perspective with Subtle 8–10° Front-Overhead 3D Relief:** The desk remains aligned to a strict 2D grid for clean 12/16/24/32-channel scaling and crisp panning/zooming, while every physical knob, fader, switch, and jack is raytraced in 3D CAD with ~9° front-overhead relief so physical height, beveled walls, knurled skirts, and softbox cast shadows read as genuinely touchable 3D hardware.
- **Materials & Studio Softbox HDRI Lighting:** Calibrated studio softbox lighting casts multi-bounce raytraced ambient occlusion and soft directional shadows across a **cool studio gunmetal & brushed anodized aluminum chassis** (with subtle dark-slate fader bed and machined master contrast framing) flanked by **subtle oiled walnut wood side cheeks**.
- **Functional Teaching Knob & Fader Color Palette (Chunky ~17.5mm Full-Scale Proportions):**
  - **Preamp Gain:** Crimson Red
  - **1-Knob Compressor:** Emerald / Studio Teal
  - **3-Band EQ:** Sky / Powder Blue
  - **Aux / Monitor Sends (`MON 1`, `MON 2`, `FX`):** Warm Amber / Tangerine Orange
  - **Pan / Balance & Master Monitor:** Crisp Ivory White w/ dark pointer
  - **100mm Sculpted Saddle Faders:** Matte White (`Channels` & `SUB`), Tangerine Orange (`MON 1`, `MON 2`), Crimson Red (`MAIN`)
- **True-Scale Vector Silkscreen Typography:** All channel numbers, dB fader scales, frequency ticks, and switch legends use crisp geometric sans-serif vector typography locked strictly 1:1 to physical millimeter dimensions (zero font clamping or resizing during zoom).

---

## 2. Raytraced Modular Asset Kit + GPU Compositing Pipeline (`Blender Cycles` + `Visage`)

To achieve flagship commercial pro-audio photorealism while staying lightweight and 100% data-driven across 12/16/24/32 channels, ConsoleLab uses a **5-layer GPU compositing pipeline** powered by **reproducible Blender Cycles 3D CAD Python scripts** and **GPU-mipmapped sprite atlases** rendered on `Visage` (Direct3D 11 on Windows, Metal on macOS, Vulkan on Linux):

| Layer | Rendering Technique | Purpose |
| :--- | :--- | :--- |
| **1. Chassis & Side Cheeks** | Cycles-raytraced brushed anodized gunmetal plates, machined strip seams, and beveled oiled walnut wood cheeks | Genuine photographic metallic grain, micro-anisotropy, subtle panel bevels, and natural wood depth |
| **2. Recessed Wells & Hardware I/O** | Cycles-raytraced 256px Neutrik-style Female/Male XLR sockets, chrome hex-nut TRS jacks, RCA jacks, and matte felt fader slots | True recessed depth, metal threads, screw slots, and contact ambient occlusion |
| **3. Silkscreen Legends & Scales** | Resolution-independent true-scale vector paths & GPU font atlas | Channel strip dividers, dB scales (`+10` to `-∞`), Hz markings, and switch labels locked 1:1 to physical panel millimeters |
| **4. Interactive Raytraced Controls** | 64-frame 256px Cycles-raytraced knob rotation atlases + Cycles-raytraced 100mm saddle fader caps & UP/DOWN molded switches | Physically fixed HDRI softbox lighting & cast shadows while knurl flutes and engraved pointer grooves rotate smoothly in true 3D |
| **5. Emissive Indicators & Overlays** | Cycles-calibrated optical epoxy dome LEDs (`OFF` glossy lens / `ON` white-hot die + soft bloom halo) + stereo LED bar meters | Physically realistic backlit LEDs, metering, and optional Teaching Signal-Flow highlights |

---

## 3. Remote-Teaching Camera, Pan/Zoom & Interaction Ergonomics

Because an instructor may be demonstrating on a 15-inch laptop over Zoom/Meet while managing 24+ strips:

### Smooth Motion-Smoothed Free-Space Canvas & Camera Bookmarks
- **Launch Framing:** Fits the entire `Solis M-24` horizontally on launch so teachers and students see the full desk immediately.
- **Motion-Smoothed Pan & Zoom:** Mouse wheel zooms smoothly toward the cursor; **middle-mouse drag** (plus `Space` + left-drag fallback) pans with critically-damped inertial smoothing so camera movement over Zoom/OBS is buttery and never janky.
- **Free-Space Outboard Rack & Interactive Patch Cables:** Users can position 19-inch outboard hardware (e.g., **Aurelia Audio R-200** reverb on the right) anywhere on the studio table and drag realistic catenary TRS cables between console jacks and outboard top-edge patch strips.
- **One-Click Camera Bookmarks (`1`–`4` hotkeys):**
  - `1` **Full Desk:** Fits the entire console + master section in view.
  - `2` **Channel Detail:** Zooms comfortably onto a strip's Preamp, HPF, 1-Knob Comp, and 3-Band EQ.
  - `3` **Aux & Routing:** Frames the Aux/FX sends, Mute, PFL, Sub/Main assigns, and 100mm faders.
  - `4` **Master & Outboard:** Focuses on the Master GEQ, Control Room matrix, Main/Aux meters, Main fader, and right-side outboard reverb.
- **Teaching Visibility Toggles:**
  - **High-Contrast Legend Boost:** Slightly enlarges/brightens key legends and numeric tooltips for low-bandwidth screen-sharing.
  - **Live Parameter Readout Pill:** Optional floating readout near the cursor showing exact values while dragging (e.g., `Ch 3 Mid Freq: 1.25 kHz | +3.5 dB`), toggleable off for "blind ear-training" exercises.

### Tactile Control Mechanics
- **Rotary Knobs:** Vertical mouse drag (natural DAW standard); hold `Shift` for fine precision adjustment; double-click snaps cleanly to calibrated center/detent (`0 dB` EQ, center `PAN`, `0 dB` unity fader, `-∞` Aux send).
- **100mm Faders:** Smooth vertical drag with slight visual/numeric snap around `0 dB` unity; mouse wheel over a hovered fader nudges in fine increments.
- **Latching Pushbuttons:** Distinct pressed-in depth shift + illuminated status glow (`MUTE` = amber/red warning, `PFL` = bright yellow, `MAIN` / `SUB` = crisp green/white).

---

## 4. Workspace Layout

The interface maximizes vertical screen space for the orthographic mixer by merging menus into a **modern ~44px rich studio title bar**, keeping transport in a **repositionable always-on-top Floating Transport HUD** (bottom-right default), and opening the **Multitrack Window as a separate native OS window** (draggable to a second monitor).

```text
+---------------------------------------------------------------------------------------------------+
| [CL] [File Edit View Console Audio Help] | [Solis M-24|2 Aux] [1 2 3 4] [+Outboard] [Aid] [*] [_][o][X] |
+---------------------------------------------------------------------------------------------------+
|  (Motion-Smoothed Pannable & Zoomable Free-Space Studio Canvas)                                   |
|                                                                                                   |
|  +---------------------------------------------------------------+   +-------------------------+  |
|  | [XLR / TRS Top Jack Bay + FX/MON Outs]                        |   | [IN L/R][OUT L/R] Patch |  |
|  | Ch 1..12 | Ch 13/14..19/20 | 21/22 | OLED FX | 7-GEQ | Meters |===| Aurelia R-200 Reverb    |  |
|  | (Red Gain, Amber Comp, Blue EQ, Amber Aux, Orange FX, Faders) |   | (Brushed Blue Rack Unit)|  |
|  +---------------------------------------------------------------+   +-------------------------+  |
|                                                                                                   |
|                                               +-------------------------------------------------+ |
|                                               | :: |< > [] O | 00:42.18 | [||] [LIM ON] [MTRK]  | |
|                                               +-------------------------------------------------+ |
+---------------------------------------------------------------------------------------------------+

Separate Pop-Out Native OS Window (Toggled by [Multitrack] on Floating Transport HUD):
+---------------------------------------------------------------------------------------------------+
| [Multitrack]  00:42.18  |  Grid: 1/4  |  Zoom                                            [_][o][X]|
+--------------------+------------------------------------------------------------------------------+
| Track Headers      |  0:00       0:10       0:20       0:30       0:40       0:50       (Ruler)   |
|--------------------+------------------------------------------------------------------------------|
| [|] Kick  [M][S] ->Ch1   |=======[|||||||||||]==========================================|         |
| [|] Snare [M][S] ->Ch2   |=======[|||||||||||]==========================================|         |
| [|] Bass  [M][S] ->Ch3   |=========[||||||||||||||||||||]===============================|         |
+--------------------+------------------------------------------------------------------------------+
```

### Key Floating & Secondary Components
1. **Merged Rich Studio Title/Menu Bar (~44px):** Combines application menu bar (`File | Edit | View | Console | Audio | Help`), Console picker, Zoom presets `1–4`, `+ Add Outboard` button, `Teaching Aids` toggle, `Audio Status` LED, and window controls to maximize mixer height.
2. **Always-On-Top Floating Transport HUD (Bottom-Right Default):** Repositionable via left drag grip; houses `[|<]`, `[Play/Pause]`, `[Stop]`, `[Loop]`, clickable Timecode/Bars-Beats readout, mini stereo output meter, **Off-Board Safety Limiter** toggle (`ON -1.0 dB`), and the **`Multitrack`** window toggle.
3. **Separate Native OS Multitrack Window:** Multi-monitor pop-out window featuring Ruler, Grid, Time display, draggable Playhead, waveform tracks, and Track Headers with Color, Name, **`M` (Mute)**, **`S` (Solo)**, and **Console Channel Routing badge** (`-> CH 1`). Strictly **no Record Arm** and **no Input Monitoring**.
4. **Audio I/O & Routing Patchbay Modal:** Select audio driver/device (WASAPI/CoreAudio/PipeWire/JACK/optional ASIO), buffer size & sample rate, map live physical mic/line inputs to console channels, and assign hardware outputs to `Main L/R`, `Control Room`, `Sub 1–2`, or `Aux 1..N`.
