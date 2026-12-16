> **Archived proposal.** Use the [current AM2442 guide](../ARCHITECTURE.md) for implementation.

# ConsoleLab — System Architecture & Technical Foundation

> The [interactive console guide](../STUDIO.md) describes the current implementation. The earlier design notes below are kept for historical context.

## 1. Research Findings & Stack Selection Rationale

Before committing to a technology stack, we evaluated open-source DAWs, analog circuit DSP libraries, cross-platform audio I/O layers, and GPU skeuomorphic UI frameworks against ConsoleLab's specific constraints: **free and open source**, **ultra-lean footprint**, **cross-platform (Windows, macOS, Linux)**, **60 FPS skeuomorphic realism**, and **stable real-time audio on student laptops**.

### Prior Art Studied
- **DAW Audio Engines (`Ardour`, `Zrythm`, `Tracktion Engine`):** All battle-tested DAWs enforce a strict separation between the UI thread and the real-time audio callback—banning heap allocations, mutexes, and disk I/O on the audio thread, passing control updates through lock-free ring buffers, and compiling signal routing into a Directed Acyclic Graph (DAG).
- **Analog Circuit & Console Modeling (`ChowDSP WDF`, `Airwindows`):**
  - Pure SPICE nodal solvers across 24–32 channels are too heavy for everyday laptops.
  - **`chowdsp_wdf`** (BSD-3-Clause) proves Wave Digital Filters run efficiently in real time for discrete nonlinear stages (preamps, filter topologies, compressors, limiters).
  - **`Airwindows`** (MIT) demonstrates that algebraic encode/decode summing topologies replicate the electrical interaction, depth, and saturation of analog summing buses at negligible CPU cost.
- **High-Craft Audio UI (`Vital` / `Visage`, `VCV Rack`):**
  - Traditional raster PNG filmstrips bloat installers and blur on 4K or zoomed-in views.
  - **`VitalAudio/visage`** (MIT) is a native C++ GPU-accelerated UI library (Direct3D 11 on Windows, Metal on macOS, Vulkan on Linux) built specifically for shader-driven audio UIs with batched draw calls, Bézier/SVG rendering, and dynamic drop shadows/lighting.
- **Ecosystem Licensing Realities:**
  - **JUCE 8** shifted open-source licensing to **AGPLv3**, and **Tracktion Engine** is **GPLv3**—while adding substantial framework weight we do not need when we are not hosting third-party plugins.
  - **Steinberg (Oct 2025):** Released the VST3 SDK under MIT and dual-licensed the **ASIO SDK** under **GPLv3** (alongside proprietary).

### Evaluated Architectural Approaches

| Approach | Core Stack | Strengths | Trade-offs | Verdict |
| :--- | :--- | :--- | :--- | :--- |
| **A. Lean C++20 + Visage + miniaudio** | **C++20**, **CMake**, **Visage** (MIT), **miniaudio** (MIT-0), **ChowDSP WDF** (BSD-3), **Airwindows-style** summing, **dr_libs** (MIT-0) | Ultra-lean binaries & RAM; native D3D11/Metal/Vulkan GPU shaders; richest open-source C++ analog DSP ecosystem; native `GPL-3.0-or-later` alignment with optional GPLv3 ASIO support. | Requires strict C++ real-time discipline & sanitizers in CI; Visage is newer (2025), so we isolate it behind a thin `src/ui/` wrapper. | **Selected** |
| **B. Pure Rust + wgpu** | **Rust**, **cpal** + **rtrb**, **wgpu**, custom skeuomorphic renderer | Compile-time thread/memory safety; smooth Cargo builds; native PipeWire support in `cpal`. | Thinner analog circuit DSP ecosystem (must port WDF/nonlinear models manually); building a full shader-driven skeuomorphic UI toolkit directly on `wgpu` adds major upfront graphics work. | Runner-up |
| **C. C++20 + JUCE 8 / Tracktion Engine** | **C++20**, **JUCE 8**, **Tracktion Engine** | Fastest off-the-shelf arranger and audio plumbing. | Heavy runtime footprint; pulls in large unused DAW/plugin machinery; JUCE's default 2D software renderer struggles with dense 32-channel skeuomorphic desks without custom GPU work anyway. | Rejected |

---

## 2. Layered Modular Architecture

ConsoleLab is structured as five strictly decoupled layers so the DSP engine can be compiled, fuzzed, and tested headlessly without any GPU window or audio hardware attached.

```mermaid
flowchart TB
    UI["src/ui/ - Visage Wrapper, Orthographic Desk, Arranger, Patchbay, Teaching Aids"]
    CORE["src/core/ - Console Definition Loader, Parameter Registry, Lesson Snapshots"]
    DSP["src/dsp/ - Channel Strips, WDF Nonlinearities, Summing Buses, Safety Limiter, Meters"]
    AUDIO["src/audio/ - AudioBackend (miniaudio / optional ASIO), Disk Streamer (dr_libs), Transport"]
    PLAT["src/platform/ - OS Shims (File Dialogs, DPI, App Paths)"]
    TESTS["tests/ - Headless DSP, Routing Truth Tables, Zero-Alloc & Schema Tests"]

    UI --> CORE
    UI --> AUDIO
    UI -. "Lock-Free SPSC Queues & Atomics" .-> DSP
    CORE --> DSP
    AUDIO --> DSP
    UI --> PLAT
    CORE --> PLAT
    TESTS --> CORE
    TESTS --> DSP
    TESTS --> AUDIO
```

### Directory Responsibilities

| Module | Responsibility | Forbidden Dependencies |
| :--- | :--- | :--- |
| `src/core/` | Parses & validates declarative Console Definition JSON specs; manages canonical parameter IDs, ranges, detents, and `.consolelab` lesson snapshot serialization. | No `Visage`, no `miniaudio`, no OS window/audio APIs. |
| `src/dsp/` | Deterministic, real-time-safe audio processing: preamp saturation & noise floor, HPF, 1-knob comp, 3-band EQ, aux/FX sends, analog bus summing & crosstalk, 7-band GEQ, off-board output protection comp/limiter, test generator, and meter ballistics. | No heap allocation in `process()`, no disk I/O, no UI, no locks. |
| `src/audio/` | `AudioBackend` interface + `miniaudio` implementation (WASAPI/CoreAudio/ALSA/Pulse/JACK) and optional Windows ASIO extension seam; background disk-streaming multitrack reader (`dr_wav`, `dr_flac`, `dr_mp3`); sample-accurate transport/loop engine. | No `Visage` or UI widgets. |
| `src/ui/` | Thin internal wrapper over `Visage` (D3D11/Metal/Vulkan); pan/zoom orthographic console renderer; skeuomorphic shaders & vector silkscreen engine; transport bar, collapsible arranger, I/O patchbay modal, and teaching overlays. | No direct access to raw DSP filter states or audio buffers. |
| `src/platform/` | Minimal OS-specific helpers for native open/save dialogs, high-DPI queries, and standard user config directories. | Kept strictly out of `core/` and `dsp/`. |
| `tests/` | Headless unit & integration suites verifying routing semantics (`MUTE`, `PFL`, `Pre/Post Aux`, `Sub/Main`), analog summing tolerances, zero-allocation audio callbacks, and schema validation. | Must pass without GPU or audio hardware. |

---

## 3. Threading & Real-Time Dataflow Model

ConsoleLab runs three primary execution contexts with **zero shared locks on the audio path**:

```mermaid
flowchart LR
    subgraph UIThread["UI / Main Thread (60+ FPS)"]
        UIRender["Visage GPU Renderer & Input Handler"]
        CmdEmit["Control & Transport Events"]
    end

    subgraph DiskThread["Background Disk Thread"]
        Decoder["dr_libs Multitrack Reader & Pre-Buffer"]
    end

    subgraph AudioThread["Real-Time Audio Callback Thread"]
        ParamDrain["Drain Lock-Free Parameter Queue"]
        GraphSwap["Check Atomic Graph Slot"]
        MtrRead["Read Pre-Buffered Track Audio"]
        DSPProc["Process Strips, Buses & Off-Board Limiter"]
        MeterPush["Push Peak/RMS/GR Snapshots"]
    end

    CmdEmit -- "SPSC Ring Buffer" --> ParamDrain
    Decoder -- "Per-Track Lock-Free Audio Ring Buffers" --> MtrRead
    UIRender -- "Seek / Load / Loop Requests" --> Decoder
    MeterPush -- "SPSC Meter Queue / Atomics" --> UIRender
```

### Real-Time Safety Guarantees
1. **Control & Parameter Flow:** Turning a knob on the UI pushes a compact `{paramId, normalizedValue}` event into a lock-free SPSC queue. The audio thread drains pending events at the start of each buffer and feeds per-parameter exponential/linear smoothers (`de-zippering`).
2. **Disk Streaming:** Multitrack WAV/FLAC/MP3 stems are never read in the audio callback. A dedicated background thread decodes ahead into pre-allocated per-track SPSC ring buffers (`1–2 seconds` of float PCM). On seek or loop wrap, the disk thread refills the jump buffer cleanly with short crossfades to avoid clicks.
3. **Immutable Console Reconfiguration:** Switching console size (e.g., `Solis M-16` → `Solis M-24`) or changing aux counts constructs the new `CompiledConsoleGraph` and pre-allocates its buffers on a non-audio thread, atomically swaps the active pointer at a safe block boundary, and retires the old graph for off-thread destruction.
4. **Thread-Pool Scaling (Optional Future Optimization):** Because independent channel strips have no inter-channel dependencies prior to summing, strip blocks can run sequentially on one core for small consoles or fan out across a fixed, pre-warmed audio worker pool when running 32 channels at tiny buffer sizes.

---

## 4. Performance Targets (Student Laptop Baseline)

To guarantee ConsoleLab remains comfortable for teachers screen-sharing over Zoom/OBS/Meet and students on modest hardware:

- **Reference Baseline Machine:** Mid-range 4-core/8-thread CPU (e.g., Intel i5 / Ryzen 5 laptop), integrated GPU, 8 GB RAM, 1080p display.
- **Target Audio Load:** `< 20%` single-core equivalent CPU running a **24-channel `Solis M-24`** at `48 kHz`, `256-sample` buffer (`~5.3 ms` callback), with multitrack playback active.
- **Target UI Frame Rate:** Solid `60 FPS` (matching display refresh) with partial/dirty-region updates when controls are idle, keeping GPU/CPU power draw low so laptop fans don't roar into the teacher's mic.
- **Target Footprint:** Lean installer (`< 30 MB` before optional demo audio stems) and low idle RAM (`< 150 MB` excluding loaded multitrack ring buffers).

---

## 5. Cross-Platform Build & CI Pipeline

- **Build System:** **CMake 3.24+** with **`CMakePresets.json`** defining uniform `debug`, `release`, `asan-ubsan`, and `tests-only` presets.
- **Compiler Matrix:**
  - **Windows:** MSVC (Visual Studio 2022) and/or Clang-CL (primary local dev environment).
  - **macOS:** Apple Clang (Universal or arm64 + x86_64).
  - **Linux:** GCC 12+ and Clang 16+ (X11 / Wayland + ALSA / PipeWire / JACK dev headers).
- **Automated CI (GitHub Actions):** Every pull request must compile cleanly with warnings-as-errors and pass the entire headless `tests/` suite across Windows, macOS, and Linux before merging.
