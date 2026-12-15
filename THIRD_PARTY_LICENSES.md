# Third-Party Licenses & Asset Manifest

Every external library, font, shader reference, or demo audio stem included in **ConsoleLab** must be compatible with **`GPL-3.0-or-later`** and recorded here before merging.

> **Current Phase Note:** ConsoleLab is in **Phase 0 / GUI Look-Dev Prototype** (`prototypes/gui-spike/`). Dependencies marked *Used in GUI Prototype* are fetched via CMake `FetchContent` during prototype builds; DSP/audio dependencies are planned for Phase 1+.

---

## 1. Software Dependencies

| Dependency | Purpose | License | Status | Upstream Source |
| :--- | :--- | :--- | :--- | :--- |
| **Visage** | Cross-platform GPU-accelerated 2D & shader UI library (D3D11 / Metal / Vulkan) | `MIT` | Used in GUI Prototype (`FetchContent`) | `github.com/VitalAudio/visage` |
| **stb_image** | Single-header PNG decoder (used at startup for Cycles sprite MIP pyramids; bundled in Visage third-party) | `MIT` / Public Domain | Used in GUI Prototype | `github.com/nothings/stb` |
| **Blender** *(Offline Asset Tool)* | Offline Cycles 3D CAD rendering of modular console hardware sprites (`prototypes/gui-spike/tools/*.py`); not linked into runtime binaries | `GPL-3.0-or-later` | Build/Asset Tool Only | `blender.org` |
| **miniaudio** | Cross-platform audio playback/capture backend (WASAPI, CoreAudio, ALSA, PulseAudio, JACK) | `MIT-0` / Public Domain | Planned — Not Yet Vendored | `github.com/mackron/miniaudio` |
| **chowdsp_wdf** | Real-time Wave Digital Filter C++ library for nonlinear analog circuit modeling | `BSD-3-Clause` | Planned — Not Yet Vendored | `github.com/Chowdhury-DSP/chowdsp_wdf` |
| **dr_libs** (`dr_wav`, `dr_flac`, `dr_mp3`) | Single-header audio file decoders for multitrack stem streaming | `MIT-0` / Public Domain | Planned — Not Yet Vendored | `github.com/mackron/dr_libs` |
| **Steinberg ASIO SDK** *(Optional)* | Optional Windows ultra-low-latency ASIO driver support (subject to Steinberg trademark guidelines) | `GPL-3.0` (Dual-Licensed Oct 2025) | Optional Future Extension — Not Vendored | `steinberg.net` / `github.com/steinbergmedia` |

*(DSP architectural inspiration for console summing draws on open-source MIT-licensed work by Airwindows; any directly adapted code must be explicitly credited and recorded here when introduced.)*

---

## 2. Fonts

| Font | Usage | License | Status | Source |
| :--- | :--- | :--- | :--- | :--- |
| **Lato** / **Droid Sans Mono** | Cross-platform fallback silkscreen & monospace fonts (copied from Visage during prototype build; Windows prefers native Segoe UI / Consolas at runtime) | `SIL OFL 1.1` / `Apache-2.0` | Used in GUI Prototype | Bundled via `VitalAudio/visage` |

---

## 3. Demo Audio Stems & Visual Assets

| Asset | Usage | License | Status | Attribution |
| :--- | :--- | :--- | :--- | :--- |
| *(TBD in Phase 5)* | Bundled sample multitrack teaching stems | Must be `CC0` or `CC-BY-4.0` (no `NC` clauses) | Planned | — |
