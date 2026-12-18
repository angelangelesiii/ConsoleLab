# AGENTS.md — Repository Rules for AI Agents & Contributors

This document defines the non-negotiable engineering, architectural, licensing, and clean-room rules for **ConsoleLab**. Every AI coding agent and human contributor must follow these rules before writing or modifying any file in this repository.

---

## Start here for the AM2442 foundation

Start with the [current handoff](HANDOFF.md) and update it when handing off a milestone. Read [Studio](docs/STUDIO.md) and [the current architecture](docs/ARCHITECTURE.md) before changing the desk. For topology and controls read [the definition contract](docs/CONSOLES.md). Before any visual or asset change, read the [visual standard](docs/UI_UX_DESIGN.md) and [Cycles recipe](docs/GUI_PROTOTYPE_PIPELINE.md). Inspect the relevant [native reference PNGs](docs/reference/) at full resolution. Treat `docs/history/` and `prototypes/` as historical context only. Never import their assets, build targets, schemas or layout into the active application.

- Preserve the approved AM2442 unless the user requests a design change. The workspace opens on the Source Cloud and physical desk, with 16 mono strips and three stereo pairs, four AUX rows, one built-in FX unit, two split stereo subgroups and MAIN. Keep the silent simulation explicit. Preserve the shared silent transport, integrated title menus and detachable Tracks window described in [Studio](docs/STUDIO.md#workspace-and-tracks). Keep shell controls separate from hardware geometry. Do not infer recording or outboard hardware.
- Keep topology in `studio/console.json`, geometry and color in `studio/layout.json`, and export registration in `studio/assets.json`. Use the same millimeter geometry for paint and hits. Retain stable control IDs. Do not fix one camera view with a screen-space offset.
- Model in `tools/parts.py`. Render drafts in an isolated folder. Ship only final, original components and retain the recipe alongside the result. Never retouch a PNG as the source, bake a whole desk into the runtime or use screenshots as textures.
- Run the [verification commands](docs/STUDIO.md#verification). Check `desk` and `artwork` headlessly. For UI changes compare affected native captures with the references at full-desk and close-up scales, run the interaction checks, and report timing and any unverified platforms. Show actual screenshots for visual work. Preserve the approved references during comparison.
- When intentionally revising a standard, update the source, tests, affected guides and relevant reference captures together. Explain what changed and why. Never refresh a baseline solely to make a regression pass.

## 1. Mission & Non-Negotiables

ConsoleLab is a **free, open-source educational analog mixing console simulator** built for remote audio teachers and students. Every technical decision must serve four priorities in order:

1. **Audio Stability & Signal Honesty:** No clicks, dropouts, crashes, or hidden digital shortcuts that contradict how a real analog console routes and sums audio.
2. **Legibility & Tactile Realism:** Photorealistic orthographic skeuomorphism with crisp, readable labels over video calls (Zoom/OBS/Meet) at any zoom level.
3. **Lightweight Performance:** Smooth 60 FPS UI and low CPU/RAM usage on everyday Windows, macOS, and Linux student laptops (including integrated GPUs while screen-sharing).
4. **Lean, Maintainable Code:** Simple, direct C++20 without speculative abstractions, bloat, or framework lock-in.

---

## 2. Hard Real-Time Audio Thread Rules ("Zero-Tolerance Rules")

The real-time audio callback runs on an OS high-priority thread under strict millisecond deadlines. **Violating any rule below is an immediate rejection:**

1. **Zero Heap Allocations:** Never call `new`, `delete`, `malloc`, `free`, `std::vector::push_back` (that could reallocate), `std::string` construction, or `std::function` captures that allocate on the audio thread. Pre-allocate all buffers, DSP states, and scratch memory during initialization or off-thread preparation.
2. **Zero Blocking or Locks:** Never acquire `std::mutex`, `std::shared_mutex`, condition variables, or spinlocks on the audio thread. Never perform file I/O, network calls, `std::cout`/`printf`, or system logging inside the audio callback.
3. **Lock-Free Communication Only:**
   - UI → DSP parameter changes and transport commands must pass through lock-free Single-Producer Single-Consumer (SPSC) ring buffers or `std::atomic` values.
   - DSP → UI meter levels, clip flags, and playhead positions must pass through lock-free SPSC queues or atomics.
   - Console topology changes (switching models or channel/aux counts) must build an immutable graph/state snapshot on a non-audio thread, swap it via an atomic pointer/generation slot, and reclaim the old graph off the audio thread.
4. **Mandatory De-Zippering (Parameter Smoothing):** Continuous controls (Preamp Trim, 1-Knob Comp, EQ Gain/Freq, Aux/FX Sends, Pan, Channel/Master Faders) must use sample-accurate or block-smoothed interpolation in DSP so rapid mouse drags never cause zipper noise or clicks.
5. **Denormal & NaN/Inf Protection:**
   - Enable CPU Flush-To-Zero (FTZ) / Denormals-Are-Zero (DAZ) at the start of audio processing callbacks (and guard IIR filter states against subnormal decay spikes).
   - Clamp/sanitize `NaN` and `Inf` samples before sending audio to hardware outputs.

---

## 3. Data-Driven Console Discipline

ConsoleLab supports configurable input counts (12, 16, 22, 24, 32), configurable aux counts, and multiple console families.

- **Never Hardcode Topology:** Do not hardcode `24` channels, `2` auxes, or fixed strip pixel offsets inside `dsp/` or `ui/` widgets.
- **Schema-Driven Generation:** Both the compiled DSP routing graph and the orthographic UI surface must be generated from validated Console Definition specs (see [docs/CONSOLES.md](docs/CONSOLES.md)).
- **Uniform Strip & Bus Templates:** Channel strip types (`mono_mic_line`, `stereo_line`) and buses (`main`, `sub`, `aux`, `fx`, `pfl`) must be composed from reusable, parameterized building blocks rather than copy-pasted per-channel code.

---

## 4. UI & Skeuomorphic Rendering Rules

- **Strict DSP / UI Separation:** The UI never owns audio buffers, DSP filter state, or routing math. The UI only dispatches control changes and renders snapshots/meters.
- **Raytraced Modular Asset Kit + Crisp Vector Silkscreen:** Use our reproducible Blender Cycles 3D CAD pipeline (`tools/` Python `bpy` scripts) to generate compact, mipmapped modular sprite atlases (256px 64-frame raytraced knob strips, jacks, fader caps, switches, optical LEDs, graphite enamel & walnut surface panels) composited cleanly on the GPU alongside resolution-independent vector silkscreen text and scales (see [docs/UI_UX_DESIGN.md](docs/UI_UX_DESIGN.md)). Keep asset atlases modular and data-driven so 12/16/22/24/32-channel consoles reuse the same shared component kit without duplicating full-desk bitmaps.
- **Video-Call Readability:** Typography and silkscreen markings must maintain high contrast and clean kerning across 100% full-desk views and zoomed-in strip views on 1080p compressed streams.
- **Thin Internal UI Wrapper:** Keep direct `Visage` calls isolated behind our internal `src/ui/` abstractions so core panels, console layouts, and teaching overlays remain decoupled from third-party API churn.

---

## 5. Cross-Platform Rules (Windows / macOS / Linux)

Although initial local development happens on Windows, **every commit must remain portable across Windows, macOS, and Linux**:

1. **Isolate Platform Code:** Zero `<windows.h>`, Win32, Cocoa/AppKit, or X11/Wayland headers inside `src/core/`, `src/dsp/`, or generic `src/ui/`. Place OS-specific shims exclusively under `src/platform/<os>/`.
2. **File Paths & Encodings:** Use UTF-8 for all strings and `std::filesystem::path` with forward slashes in config/lesson files. Respect LF line endings (`.gitattributes`).
3. **Zero-Warning Builds:** Configure CMake with strict warnings (`/W4` on MSVC, `-Wall -Wextra -Wpedantic` on GCC/Clang). Fix compiler warnings rather than suppressing them globally.
4. **No Local-Only Paths:** Never hardcode drive letters (`C:\`, `D:\`) or user home paths in code, tests, or presets.

---

## 6. Open-Source, Trademark & Clean-Room Hygiene

ConsoleLab is public, open-source software (`GPL-3.0-or-later`). Legal and clean-room discipline is mandatory from day one:

1. **Strict Clean-Room Naming:** Never use real-world hardware manufacturer names, trademarked model names, product logos, or trade dress in code identifiers, UI labels, presets, JSON keys, assets, or documentation examples (e.g., use original working brands such as **Solis Audio M-Series** and **Vektor Audio C-Series**).
2. **No Copied Assets or Schematics:** Never commit scanned manuals, copyrighted service schematics, official product photos, traced front-panel vectors, or third-party proprietary icons.
3. **License Compatibility Gate:** Every third-party library, shader snippet, font, texture, or audio stem added to the repo must be compatible with `GPL-3.0-or-later` (e.g., MIT, BSD-2/3, Apache-2.0, MIT-0, Unlicense, SIL OFL for fonts, CC0/CC-BY for stems) and **must be recorded in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)** in the same PR.
4. **No Proprietary SDKs in Git:** Never commit closed-source SDKs (including proprietary ASIO headers or closed plugin SDKs). If optional Windows ASIO support is added later, only use Steinberg's GPLv3-licensed ASIO SDK cleanly documented in `THIRD_PARTY_LICENSES.md` and follow Steinberg trademark guidelines.
5. **No Secrets or Telemetry:** Never add analytics, telemetry, license checks, network phone-home code, API keys, or user tracking.

---

## 7. Engineering & Verification Workflow

1. **Documentation-First Changes:** If a change alters DSP topology, Console Definition schemas, threading boundaries, or licensing, update the corresponding document under `docs/` in the same change.
2. **Headless-First Testing:**
   - Every DSP processor, analog summing rule, routing truth-table edge case (`MUTE`, `PFL`, `Pre/Post Aux`, `Sub/Main` assign, `AFL`, monitor priority), and Console Definition validator must have deterministic unit tests under `tests/`.
   - All core and DSP tests must run headlessly in CI without requiring an audio device or GPU window.
3. **Source License Headers:** Once implementation begins, every ConsoleLab `.hpp`/`.cpp` file must carry:
   ```cpp
   // SPDX-License-Identifier: GPL-3.0-or-later
   ```
4. **Reject Over-Engineering:** Prefer clear data structures, flat ownership, and small single-purpose functions over deep inheritance hierarchies or premature plugin ecosystems.
5. **Mandatory Undo/Redo Coverage:** Every reversible user action in ConsoleLab (console/outboard controls, switches, scribble strips, batch options, virtual cable patching, track/clip edits, Source Cloud properties/colors/hide/layout, and workspace device add/remove/move) **must** support Undo and Redo once the Undo/Redo history system is in place, and all new features must keep state mutations cleanly isolated behind property/command boundaries so they plug in directly. Continuous drags (knobs, faders, sliders, clip moves) must coalesce into a single undo entry on mouse release. Transient actions (transport play/pause/seek, live audition target selection, audio hardware driver settings, viewport camera pan/zoom, and visual selection highlights) are excluded from the undo stack.
6. **Cross-Platform CI Gate:** Interpret a request to “check Linux and macOS compatibility” as running the [GitHub Actions CI workflow](.github/workflows/ci.yml) on the current branch or PR and waiting for its Windows, macOS, and Linux jobs to finish. A code review, a Windows-only local build, or a queued/in-progress run does not satisfy the request. Before handing off or merging a code, CMake, or build-system change, confirm all three jobs pass. The matrix must build the Release GUI (`CONSOLE_UI=ON`) and run headless CTest on each OS. If a GUI dependency genuinely prevents a platform build, keep that OS in the matrix, document the reason in the workflow, and use an explicit `CONSOLE_UI=OFF` headless fallback while still running CTest. Report any platform that remains unverified instead of treating it as passed.
