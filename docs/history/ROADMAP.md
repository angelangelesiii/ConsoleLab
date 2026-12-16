> **Archived proposal.** Use the [current AM2442 guide](../ROADMAP.md) for implementation.

# ConsoleLab — Development Roadmap

> The [interactive console guide](../STUDIO.md) describes the current implementation. The earlier design notes below are kept for historical context.

ConsoleLab is built incrementally from the inside out: **deterministic DSP and routing first**, **real-time audio streaming second**, **GPU skeuomorphic UI third**, and **teaching polish last**. Every phase has clear verification gates before moving forward.

---

## Phase 0 — Foundations & Planning *(Current)*
**Goal:** Establish vision, architecture, clean-room console specs, legal/licensing policy, AI/contributor rules, and an interactive look-dev GUI spike before writing production engine code.
- **Deliverables:** `README.md`, `AGENTS.md`, `CONTRIBUTING.md`, `THIRD_PARTY_LICENSES.md`, `docs/*.md`, and look-dev spike under `prototypes/gui-spike/` (validating the merged title bar, motion-smoothed free-space canvas, `Solis M-24`, `Aurelia R-200` outboard reverb with patch cables, floating transport HUD, and pop-out Multitrack Window).
- **Done When:** User approves the foundation docs, visual look-dev prototype, working console brand/model names, and `GPL-3.0-or-later` licensing choice.

---

## Phase 1 — Build Scaffold, CI & Headless DSP Core
**Goal:** Build a rock-solid, hardware-independent `Solis M-Series` audio engine and Console Definition loader.
- **Deliverables:**
  - `CMakeLists.txt` + `CMakePresets.json` (Windows/macOS/Linux) + GitHub Actions CI matrix (including ASan/UBSan).
  - Canonical `LICENSE` file (`GPL-3.0-or-later`) added at repo root.
  - `src/core/`: Console Definition JSON parser/validator supporting configurable channel counts (`12/16/24/32`) and aux counts (`2/3/4`).
  - `src/dsp/`: Preamp trim + analog saturation/noise, 100 Hz HPF, 1-knob compressor, 3-band EQ (sweep mid & fixed mid), Pre/Post Aux sends, FX send + internal educational reverb/delay, Mute/PFL/Sub/Main routing, Airwindows-style nonlinear summing, 7-band master GEQ, Control Room/PFL priority matrix, built-in test oscillator, and off-board Output Compressor + Brickwall Safety Limiter.
  - `tests/`: Comprehensive headless unit tests & routing truth-table tests.
- **Done When:** CI compiles cleanly with zero warnings on Windows, macOS, and Linux, and all headless DSP/routing/zero-allocation tests pass.

---

## Phase 2 — Real-Time Audio I/O & Multitrack Streaming Engine
**Goal:** Connect the headless console engine to real audio hardware and lock-free multitrack disk playback.
- **Deliverables:**
  - `src/audio/`: `AudioBackend` abstraction + `miniaudio` implementation (WASAPI, CoreAudio, ALSA/Pulse/JACK), device/sample-rate/buffer selection, live input/output channel mapping.
  - Background disk-streaming multitrack player (`dr_wav`, `dr_flac`, `dr_mp3`) with per-track SPSC ring buffers, sample-accurate Play/Stop/Seek/Loop transport, and `LIVE / DAW / MTR` mode switching.
  - CLI headless soak test rendering a 24-track session through `Solis M-24` with zero dropouts or ring-buffer underruns.
- **Done When:** Real-time audio I/O and 24-track streaming run stably at `48 kHz / 256 samples` with `< 20%` CPU on a baseline laptop.

---

## Phase 3 — Orthographic Skeuomorphic GPU UI (`Visage`)
**Goal:** Deliver the tactile, photorealistic, video-call-legible console surface.
- **Deliverables:**
  - Thin `src/ui/` wrapper over `Visage` (Direct3D 11 / Metal / Vulkan).
  - Data-driven orthographic console renderer generating `Solis M-12 / M-16 / M-24 / M-32` layouts with dynamic Aux count.
  - Custom GPU shaders for chassis textures, walnut side cheeks, directional knob/fader shadows, backlit buttons (`MUTE`, `PFL`, `MAIN`, `SUB`), Peak/GR LEDs, multi-segment meters, and crisp vector silkscreen legends.
  - Smooth pan/zoom, `1`–`4` camera view bookmarks, `Shift` fine control, double-click detents, and live parameter readout toggle.
- **Done When:** A teacher can operate a full `Solis M-24` live at 60 FPS with crisp readable text over a 1080p screen-share.

---

## Phase 4 — Multitrack Window, I/O Patchbay & Outboard Rack DSP
**Goal:** Complete the daily-driver DAW-like workflow, pop-out Multitrack Window, and functional outboard patching around the console.
- **Deliverables:**
  - Separate native OS Multitrack Window (load/remove WAV/FLAC/MP3 stems, ruler/grid/time, A/B loop bar, Mute/Solo, per-track console channel assignment — no record arm or input monitoring).
  - Audio I/O & Routing Patchbay modal (driver/device picker, live hardware input patching, bus-to-hardware output routing).
  - Functional outboard rack DSP (**Aurelia R-200** reverb + Off-Board Safety Limiter) wired to visual patch cables on the free-space canvas.
  - Portable `.consolelab` lesson snapshot save/load (console knobs/switches + outboard cables + track routing).
- **Done When:** Teachers can load a multitrack session, patch live mic inputs and outboard reverb via cables, protect outputs, save a `.consolelab` lesson file, and reopen it identically on Windows, macOS, and Linux.

---

## Phase 5 — Teaching Aids, Polish & `v1.0` Release
**Goal:** Add classroom superpowers and ship cross-platform packages.
- **Deliverables:**
  - Built-in Test Oscillator panel (`1 kHz` sine, pink noise, white noise, calibrated level).
  - "Zero the Board" confirmation action + optional toggleable Signal-Flow Inspector / troubleshooting helper.
  - High-Contrast Legend Boost mode for low-bitrate video calls.
  - Optional bundled `CC0` practice multitrack mini-session + signed/packaged releases for Windows, macOS, and Linux.
- **Done When:** Remote instructors and students successfully run full lessons end-to-end across all three OS platforms.

---

## Phase 6 — Multi-Console Expansion (`Vektor C-Series` & Community Specs)
**Goal:** Prove and celebrate the data-driven console engine beyond the flagship series.
- **Deliverables:**
  - Add compact small-format beginner console family (**Vektor Audio `C-8` / `C-12`**).
  - Document Console Definition authoring guide so educators worldwide can contribute new console layouts and topologies.
