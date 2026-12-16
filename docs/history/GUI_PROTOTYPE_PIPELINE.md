> **Archived proposal.** Use the [current AM2442 guide](../GUI_PROTOTYPE_PIPELINE.md) for implementation.

# ConsoleLab — GUI Prototype & Cycles 3D CAD Asset Pipeline

> The [interactive console guide](../STUDIO.md) describes the current implementation. The earlier design notes below are kept for historical context.

> **Status:** Archived look development (`prototypes/gui-spike/`, Zero DSP / Zero Audio Backend)
> **Target Console:** **Solis Audio M-24** (`606 mm × 552 mm`, 17 input strips, 4 Auxes + 1 FX = 5 Auxes total, 6 Master faders) + **Aurelia Audio R-200** 1U outboard reverb.

This document explains **exactly how the ConsoleLab GUI prototype was engineered**, why we pivoted away from pure 2D procedural shaders to a **Blender Cycles 3D CAD modular asset kit + GPU mipmapped atlas compositor**, how to reproduce every asset and build step locally, and what visual gaps remain to be refined before locking the final production UI.

---

## 1. Architectural Evolution: Why Procedural 2D Shaders Hit a Ceiling

During look-dev, we went through three distinct visual iterations:

1. **Iteration 1 (2D Canvas + Tiled Raster Textures):** Fast to scaffold, but screen-space PNG tiling showed visible seams and texture swimming on zoom, proportions were stretched, and vector circles lacked tactile hardware weight.
2. **Iteration 2 (Custom Direct3D 11 Procedural PBR Fragment Shaders):** Eliminated tiling seams and achieved exact CAD millimeter spacing, real optical LED bloom, and true-scale typography—**but 2D SDF Blinn-Phong shading hit an unmistakable realism ceiling.** Without real 3D geometry (knob barrel height, 24 vertical grip flutes, horizontal fader finger ridges, recessed metal switch pockets, multi-bounce cast shadows, and subtle camera elevation), controls still read as flat 2D graphics.
3. **Iteration 3 (Current — Blender Cycles 3D CAD Modular Asset Kit + GPU Mipmapped Atlas Compositing):** Matches how flagship pro-audio UIs achieve touchable 3D-in-2D realism while remaining lightweight and 100% data-driven across 12/16/24/32 channels:
   - Offline **Blender Cycles** (OptiX GPU raytracing, reproducible Python `bpy` CAD scripts) renders physical millimeter-accurate 3D hardware components once into transparent RGBA sprites with real multi-bounce `Shadow Catcher` alpha shadows.
   - Runtime **C++20 / Visage** composites those GPU-mipmapped sprites over matte-satin brushed metal surfaces alongside razor-sharp, resolution-independent **true-scale vector silkscreen typography and scales**.

---

## 2. Blender Cycles 3D CAD Asset Pipeline (`prototypes/gui-spike/tools/`)

All visual assets are generated reproducibly by open-source Python `bpy` scripts under `prototypes/gui-spike/tools/` using **Blender 5.3+ Cycles** (OptiX GPU acceleration on NVIDIA RTX hardware, with automatic CUDA/HIP/OneAPI/CPU + OpenImageDenoise fallback).

### 2.1 Camera Relief & Studio Lighting Rig
- **Physical Scale:** `1 Blender unit = 1 millimeter` converted cleanly to meters (`S = 0.001`), ensuring physically accurate bevel radii, shadow falloff, and component proportions.
- **Camera Angle (`~9°` Front-Overhead Orthographic Relief):** Pure `90°` straight top-down cameras hide knob barrel height, switch travel, and fader thickness. Tilting an orthographic camera **`9°` forward-down** reveals physical cylindrical depth, fluted grip ribs, and recessed switch pockets while preserving a strict distortion-free 2D alignment grid across 24–32 channels.
- **Matte-Satin Diffused Studio Lighting (Anti-Glare Calibration):**
  - Uses infinite-distance parallel **`SUN`** lights (`KeySun` upper-left `18°` angular softness, subtle cool `FillSun` right `35°`, gentle top `RimSun` `26°`) plus neutral cool-gray ambient world sky.
  - Because `SUN` rays are mathematically parallel across the entire scene, **all 64 cells in an `8×8` rotating knob atlas receive 100% identical lighting direction and cast shadow angle** with zero specular hotspot blowout.
  - Materials are calibrated for **matte-satin studio legibility** (`Roughness 0.44–0.56`, `Coat Weight = 0.0` on polymer/metal) so silkscreen legends remain readable and controls never look like shiny wet plastic.
- **Cycles `Shadow Catcher` Alpha Baking:** Every interactive sprite sits on a ground plane with `obj.is_shadow_catcher = True` and `scene.render.film_transparent = True`. Cycles bakes the **real multi-bounce ambient occlusion and soft directional cast shadow directly into the PNG alpha channel**, so shadows naturally darken both the brushed metal faceplate and underlying vector silkscreen ticks at runtime.

### 2.2 Single-Pass 64-Frame `256×256` Cylindrical Knob Atlases
To keep studio lighting physically anchored while knobs rotate (avoiding cheap rotating highlights):
- `render_cycles_kit.py` models a **cylindrical rotary pot** (`16.2 mm` stepped base flange, straight-sided `~4°` draft 24-flute vertical grip barrel `14.6 → 13.5 mm`, flat chamfered `12.0 mm` satin color cap, and bold inlaid pointer bar continuing down the front chamfer).
- All **64 rotation angles** (`270°` sweep from 7 o'clock to 5 o'clock) are placed in an **`8×8` orthographic grid** (`28.0 mm` cell pitch so shadows never bleed into neighbors) and rendered in **one single `2048×2048` RGBA Cycles pass** (~32 seconds per color on an RTX 3050 Ti).
- Generated atlases (`prototypes/gui-spike/assets/cycles/`):
  - `knob_red_64.png` (`GAIN`)
  - `knob_teal_64.png` (`COMP`)
  - `knob_blue_64.png` (`EQ`)
  - `knob_amber_64.png` (`AUX 1–4`)
  - `knob_orange_64.png` (`FX` / Aux 5)
  - `knob_ivory_64.png` (`PAN / BAL / Monitor`)
  - `knob_silver_64.png` (`Multi-Jog` & `Aurelia R-200`)

### 2.3 Ridged 100mm Faders, Jacks, Switches, LEDs & Panel Surfaces
Rendered in the same script with matching `9°` relief and `Shadow Catcher` alpha:
- **Ridged 100mm Concave Saddle Faders (`128×256` RGBA):** Sculpted `11.2 × 23.4 mm` concave finger dish with **5 machined horizontal grip ridges on both upper and lower finger slopes** + inlaid center calibration bar (`fader_white.png`, `fader_amber.png`, `fader_gold.png`, `fader_red.png`).
- **Hardware I/O (`256×256` RGBA):** 21mm die-cast Female Mic XLR (`xlr_female.png` with latch tab, screws, 3 sockets), Male 3-pin Output XLR (`xlr_male.png` with 3 protruding chrome pins), and satin-chrome 6-sided hex-nut 1/4" TRS jack (`trs_jack.png`).
- **Molded Tactile Switches (`128×128` RGBA):** Recessed black cutout bezel + raised/depressed polymer keycaps (`switch_up.png`, `switch_down.png`, `switch_rec_up.png`, `switch_rec_lit.png`).
- **Optical Epoxy Dome LEDs (`128×128` RGBA):** Recessed anodized collar + hemispherical translucent glass dome (`led_{green,red,amber}_{off,on}.png`), paired at runtime with soft radial GPU bloom halos when lit.
- **Matte-Satin Modular Surface Plates:** Bead-blasted brushed gunmetal (`panel_gunmetal.png`), cool slate fader bed (`panel_fader_slate.png`), satin titanium Master plate (`panel_master_plate.png`), beveled satin oiled walnut cheek (`panel_walnut.png`), and cobalt brushed aluminum (`panel_reverb_cobalt.png`).

### 2.4 Re-Generating the Cycles Asset Kit
```powershell
$env:OPTIX_CACHE_PATH = "$env:TEMP\consolelab_optix_cache"
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" `
  --background `
  --python "prototypes/gui-spike/tools/render_cycles_kit.py" `
  -- "prototypes/gui-spike/assets/cycles"
```
*(Optional Stage-1 full-strip macro proof script: `prototypes/gui-spike/tools/render_hero_proof.py`.)*

---

## 3. Runtime GPU Compositing & Zero-Stutter Zoom (`Visage` + C++20)

### 3.1 Why Stock `Canvas::image` Needed a Sub-Rect Extension
In stock `Visage`, `Canvas::image(data, size, x, y, w, h)` keys its internal `ImageAtlas` by `(data, size, w, h)` and runs `stbi_load_from_memory` + `stbir_resize_uint8_srgb` on the CPU whenever `(w, h)` changes—causing repacks and frame drops during smooth mouse-wheel zooming.

To achieve locked **60–144 FPS smooth zoom** with our Cycles sprite atlases:
1. **Minimal Visage Sub-Rect Patch (`prototypes/gui-spike/cmake/visage_subrect.patch`):** Adds `uv_x, uv_y, uv_w, uv_h` to `ImageWrapper` (`shapes.h`) and `Canvas::imageSubRect(image, x, y, w, h, u0, v0, u1, v1)` (`canvas.h`). This decouples the GPU destination quad size `(w, h)` from the native atlas texture dimensions and allows zero-copy UV slicing of `8×8` 64-frame knob atlases.
2. **Startup Decode + Premultiplied-Alpha-Aware MIP Pyramid (`src/assets.cpp`):**
   - Decodes each Cycles PNG **once at startup** via `stb_image.h` into straight RGBA8 (`image.raw = true`, matching Visage's `fs_tinted_texture.sc`).
   - Builds a 3-level box-filtered MIP chain (`256px` / `128px` / `64px` per knob cell) using alpha-weighted averaging so dark fringes never appear around soft Cycles shadows.
   - `MipSprite::selectForCellSize()` selects the right MIP level for the current zoom factor, and `drawCyclesKnob()` applies a `0.75 / texSize` half-texel UV inset to eliminate bilinear neighbor bleed between cells.

### 3.2 True-Scale World-Locked Silkscreen Typography
Early iterations clamped font sizes to a `7.0 px` minimum floor, causing labels to visually balloon and shift relative to buttons when zooming out.
- `assets.cpp` now caches `Segoe UI` / `Segoe UI Semibold` / `Consolas` (with bundled `Lato` / `DroidSansMono` fallback) at **`0.25 px` continuous granularity from `2.5 px` to `120 px`**.
- Every silkscreen label in `studio_canvas.cpp` is authored strictly in **millimeters** and rendered at `fontMm * pxPerMm` with zero minimum floor clamp (smoothly fading below `1.8 px`). Text stays 100% glued to the metal faceplate at every zoom level.

### 3.3 Unified Millimeter CAD Layout (`606 mm × 552 mm`, 5-Aux Solis M-24)
All hit-testing rects, patch jacks, and draw calls derive from one millimeter coordinate table in `src/studio_canvas.cpp` (`kMm = 2.8f`):
- **17 equal-width (`25.18 mm`) input strips:** `1–12` (Mono Mic/Line w/ Comp & 4-knob sweep-mid EQ), `13/14–19/20` (Stereo Line w/ 3-knob EQ), `21/22` (RCA/3.5mm + Utility module).
- **5 Auxiliary Sends per strip:** `AUX 1`, `AUX 2`, `AUX 3`, `AUX 4` (Amber) + `FX` / Aux 5 (Orange).
- **100mm Ridged Fader Bay:** Left-shifted `113 mm` slot with white silkscreen dB ladder (`+10` to `-∞`), `REC` and `MUTE` (+ LED) above, and `MAIN` / `SUB` / `PFL` molded switches stacked cleanly down the right column beside the lower fader travel.
- **Master Section (`132 mm` wide):** `SUB L/R` & `FOOTSWITCH`, dual Male 3-pin `MAIN OUTPUT` XLRs, 5 `AUX OUTPUT` TRS jacks (`AUX 1–4`, `FX`), `CONTROL ROOM L/R` & `PHONES`, 7-band Stereo GEQ, `+48V PHANTOM`, `EXT. LIMITER`, recessed ice-blue matrix LCD + glowing 12-segment stereo meter + Multi-Jog, 5 row-aligned Master Aux/FX knobs, 16-program Digital Effect Processor table, 3 `PAN`-aligned Monitor knobs, and **6 aligned 100mm Master ridged faders** (`SUB`, `AUX 1`, `AUX 2`, `AUX 3`, `AUX 4`, `MAIN`).
- **Native Chrome & Multi-Window Layout:**
  - `src/title_bar.cpp`: `32 px` native Windows 11 merged title/menu bar (`Decoration::Client`).
  - `src/transport_hud.cpp`: Compact `508 × 40 px` repositionable floating transport bar with segmented transport switches, obsidian timecode display, glowing stereo micro-meter, Cycles optical Limiter LED, and `Tracks` launcher.
  - `src/multitrack_window.cpp`: Separate native OS pop-out Multitrack timeline window (Ruler, Grid, Playhead, 8 waveform tracks, `M`/`S`/`-> CH #` routing—no Record Arm or Input Monitoring).

---

## 4. Building & Visual Verification Workflow (Windows / MSVC + Ninja)

```powershell
# 1. Configure (Ninja + MSVC x64 + Embedded /Z7 debug info)
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" && cmake -S prototypes/gui-spike -B prototypes/gui-spike/build-ninja -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_DEFAULT_CMP0141=NEW -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded'

# 2. Build (zero-warning /W4)
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" && cmake --build prototypes/gui-spike/build-ninja --config Release'

# 3. Run interactively
.\prototypes\gui-spike\build-ninja\consolelab_gui_spike.exe

# 4. Deterministic visual verification screenshots (4 camera presets)
.\prototypes\gui-spike\build-ninja\consolelab_gui_spike.exe --screenshot .\screenshots
```

---

## 5. Honest Assessment & Next Visual Polish Backlog

While switching to the Blender Cycles 3D CAD pipeline closed a huge realism gap compared to pure 2D shaders, this is still a **look-dev milestone** rather than final art direction. Key areas to elevate in the next visual pass:

1. **Higher-Craft Faceplate & Recessed Module Depth:** Today the brushed gunmetal/slate panels are flat tiled textures with 2D vector borders. Baking subtle **3D beveled chassis sub-panels, recessed OLED glass bevels with subtle reflection, recessed fader slot cavities, and physical screw bosses** in Cycles will give the whole board unified physical depth instead of sprites sitting on flat fills.
2. **Knob & Fader Proportion/Detail Polish:** Further refine knob skirt knurling contrast, add subtle engraved index lines on the skirt rim, sharpen fader cap bevels & dB scale typography kerning, and replace the remaining flat vector parts (7-band GEQ sliders, `MODE` slide switch, RCA jacks, stereo meter bezel) with dedicated Cycles-rendered modular sprites.
3. **Cohesive Pro-Audio Chrome (Transport HUD & Multitrack Window):** Upgrade the floating transport bar and multitrack timeline headers with subtle machined surface depth, crisp custom vector iconography, and tighter visual continuity with the console hardware.
4. **Data-Driven Console Definition Loader (Phase 1+):** Move the hardcoded `Solis M-24` millimeter table in `studio_canvas.cpp` into declarative JSON Console Definitions so `M-12`, `M-16`, `M-24`, `M-32`, and `Vektor C-Series` generate dynamically from the same Cycles modular kit.
