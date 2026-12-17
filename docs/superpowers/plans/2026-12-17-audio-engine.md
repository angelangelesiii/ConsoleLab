# ConsoleLab AM2442 Real-Time Audio Engine Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a reliable, DAW-grade real-time C++20 audio engine for the AM2442 mixing console supporting imported WAV/FLAC/MP3 multitrack playback, full AM2442 console routing with true analog gain calibration (`0 dB VU = +4 dBu = -18 dBFS`), generalized `+48V` phantom power gating, interactive output-jack auditioning, transport bar dBFS output metering with toggleable `-0.5 dBFS` safety limiter, and an Audio Settings modal.

**Architecture:** Isolate a pure, zero-allocation, lock-free `console_dsp` static library (`src/dsp/`) compiled dynamically from `Spec` + `Layout`, fed by a `console_audio` library (`src/audio/`) built on single-header `miniaudio` `0.11.26` (providing cross-platform audio I/O, built-in `dr_wav`/`dr_flac`/`dr_mp3` decoders, and `ma_data_converter` resampling) using in-memory resampled PCM behind a stream-ready lock-free `TrackReader` interface. Wire `src/ui/` to push parameter/patch/transport/audition updates lock-free and consume real audio telemetry while preserving existing silent `simulate()` tests and bare hardware captures.

**Tech Stack:** C++20, CMake 3.24+, Ninja, `nlohmann/json` 3.12.0, `VitalAudio/visage`, `mackron/miniaudio` `0.11.26` (`MIT-0`, includes `dr_wav`/`dr_flac`/`dr_mp3` and resampler), CTest.

**Spec:** [docs/superpowers/specs/2026-12-17-audio-engine-design.md](../specs/2026-12-17-audio-engine-design.md)

## Global Constraints

- **Zero-Tolerance Real-Time Audio Rules (`AGENTS.md` §2):** Zero heap allocations, zero locks/mutexes/condition variables, zero file I/O or logging, zero `std::map` lookups inside audio callbacks; lock-free SPSC queues and atomics only; mandatory parameter smoothing (de-zippering) and short switch/seek/loop fades; FTZ/DAZ enabled at callback start; NaN/Inf sanitized before hardware output.
- **Data-Driven Topology (`AGENTS.md` §3):** Never hardcode channel counts (`22`/`24`) or aux counts (`4`) in `src/dsp/` or `src/audio/`; compile from `Spec` + `Layout` so all presets (`12/16/22/24/32` inputs, `2–4` auxes, arbitrary mono/stereo splits) work identically.
- **True Analog Calibration:** `0 dB VU = +4 dBu = -18 dBFS` (`0.1259` linear); analog rail ceiling `+22 dBu = 0 dBFS` (`1.0` linear); strip `SIG` red clip LED at `-3 dBFS` (`+19 dBu`, `0.71` linear); dual-scale `GAIN` (`MIC`: `0..+50 dB`, `LINE`: `-20..+30 dB` with `0 dB` unity at `0.40`); transport output meters in `dBFS` with actual clipping at `≥ 0 dBFS`; toggleable `-0.5 dBFS` (`0.94406`) brickwall safety limiter lighting `LIM` in the transport digital display when actively limiting.
- **Cross-Platform, Warnings & Licensing (`AGENTS.md` §§5–6):** Zero OS headers in `src/core/` or `src/dsp/`; UTF-8 & forward slashes; `/W4` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang) zero warnings; every authored `.hpp`/`.cpp` carries `// SPDX-License-Identifier: GPL-3.0-or-later`; `miniaudio` (`MIT-0`) recorded in `THIRD_PARTY_LICENSES.md` and copied to `build/notices/`.
- **Headless-First Testing:** `console_core`, `console_dsp`, `console_audio`, `check_desk`, `artwork`, and `check_audio_engine` must all build and pass with `-DCONSOLE_UI=OFF` without a GPU or audio hardware.

## Review Focus

1. **Mid-playback topology shrink (`F2` / hot-reload) while auditioning `AUX 4`:** Shrinking aux count from 4 to 2 mid-stream must atomically swap `ConsoleGraph` with zero audio-thread allocations, retire the old graph off-thread, and fall back `AuditionBus::Aux4` cleanly to `AuditionBus::Main` *(pinned in Task 1 & Task 3)*.
2. **Corrupt, truncated, zero-length, or over-budget audio files imported into Tracks:** `decodeAudioFile` / `decodeAudioMemory` must cleanly reject invalid data and enforce the memory budget cap without leaking, crashing, or disturbing active playback *(pinned in Task 4)*.
3. **Transport seek, tight loop wrap, and offset clips crossing block boundaries:** Seeking mid-playback, wrapping a short loop, or reading clips with `start > 0` / ending mid-block must stay sample-accurate, stay within buffer bounds, and apply 5 ms de-click fades *(pinned in Task 3 & Task 5)*.
4. **Sample-rate mismatch (`44.1 kHz` file on `48 kHz` device, or device switch `48 ↔ 96 kHz`) & unavailable audio hardware:** Clips must resample cleanly to active device rate, re-resample off-thread on rate changes, and `AudioEngine` must degrade gracefully without crashing when no hardware output is open *(pinned in Task 4 & Task 5)*.
5. **Silent `.right` plug breaking stereo L-to-R normalization & generalized `requiresPhantom` on non-mic sources (e.g. active DI):** A silent cable on `.right` must still disconnect L-to-R normalization in real PCM audio, and any source with `requiresPhantom == true` (regardless of `Signal` enum) must be strictly silent unless on balanced XLR + `MIC` + `+48V` ON *(pinned in Task 1 & Task 3)*.

---

### Task 1: Core Output Socket IDs, Audition Types, Generalized `+48V`, & Dual-Scale Gain Readout

**Files:**
- Modify: `src/core/console.hpp:59-146`
- Modify: `src/core/console.cpp:252-292`
- Modify: `src/core/layout.cpp:208-230`
- Modify: `src/core/stage.hpp:17-31`
- Modify: `src/core/stage.cpp:29-43,110-137`
- Modify: `src/core/session.hpp:27-31`
- Test: `tests/desk.cpp`

**Interfaces:**
- Produces:
  - `enum class lab::AuditionBus { None, Main, Room, Phones, SubA, SubB, Aux1, Aux2, Aux3, Aux4, Fx };`
  - `enum class lab::AuditionLegs { Stereo, LeftOnly, RightOnly };`
  - `struct lab::AuditionTarget { AuditionBus bus = AuditionBus::Main; AuditionLegs legs = AuditionLegs::Stereo; bool operator==(const AuditionTarget&) const = default; };`
  - `bool lab::isOutputSocket(const string& id);`
  - `bool lab::isStereoOutputSocket(const string& id);`
  - `bool lab::socketMatchesAudition(const string& socketId, AuditionTarget target);`
  - `AuditionTarget lab::auditionFromSocket(const string& socketId, bool singleLeg);`
  - `AuditionTarget lab::reconcileAudition(AuditionTarget target, const Spec& spec);`
  - `string lab::outputSocketLabel(const string& socketId);`
  - Output socket IDs emitted by `compose()`: `main.l`, `main.r`, `room.l`, `room.r`, `subA.l`, `subA.r`, `subB.l`, `subB.r`, `aux1.out`..`aux4.out`, `fx.out`, `phones.jack`.
  - `lab::Properties::requiresPhantom` (`bool`, default `false`; `true` on condenser preset `presets[1]`).
  - `lab::Clip::audio` (`std::shared_ptr<const void>` opaque audio payload attached by `console_audio`).
  - Mode-aware `readout()` for `ch*.gain`: `+0.0 dB .. +50.0 dB` when `.mic != 0`, `-20.0 dB .. +30.0 dB` when `.mic == 0`.

- [ ] **Step 1: Add failing assertions to `tests/desk.cpp`**

Add a helper `checkAudioCoreContracts(const Spec& spec, const Layout& board)` invoked from `main()` asserting:
- All expected output socket IDs exist in `board.items` with `Part::Socket`: `main.l`, `main.r`, `room.l`, `room.r`, `subA.l`, `subA.r`, `subB.l`, `subB.r`, `aux1.out`..`aux<N>.out`, `fx.out`, `phones.jack`.
- `PatchBay::connect` still rejects every output socket ID (including `main.l`, `subA.l`, `aux1.out`, `fx.out`, `room.l`, `phones.jack`).
- `auditionFromSocket("main.l", false) == AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo}`, `auditionFromSocket("main.l", true) == AuditionTarget{AuditionBus::Main, AuditionLegs::LeftOnly}`, `auditionFromSocket("subB.r", true) == AuditionTarget{AuditionBus::SubB, AuditionLegs::RightOnly}`, `auditionFromSocket("phones.jack", true) == AuditionTarget{AuditionBus::Phones, AuditionLegs::Stereo}`, `auditionFromSocket("aux2.out", false) == AuditionTarget{AuditionBus::Aux2, AuditionLegs::Stereo}`.
- `socketMatchesAudition("main.l", {Main, Stereo})` and `socketMatchesAudition("main.r", {Main, Stereo})` are both `true`; `socketMatchesAudition("main.r", {Main, LeftOnly})` is `false`.
- `reconcileAudition({AuditionBus::Aux4, AuditionLegs::Stereo}, specWith2Aux) == AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo}`.
- Generalized `requiresPhantom`: a source with `Signal::Instrument`, `Connector::Xlr`, `balanced = true`, `condenser = false`, `requiresPhantom = true` produces `0` feed when `ch1.phantom == 0` and `> 0` feed when `ch1.phantom == 1` (and `0` when `balanced == false` or `mic == 0`).
- `presets[1].requiresPhantom == true` and all other presets have `requiresPhantom == false`.
- Mode-aware gain readout: `readout(gainItem, 0.4f, spec, stateWithMic0) == "+0.0 dB"`, `readout(gainItem, 0.0f, spec, stateWithMic0) == "-20.0 dB"`, `readout(gainItem, 0.4f, spec, stateWithMic1) == "+20.0 dB"`.

- [ ] **Step 2: Run headless build to verify failure**

Run:
```powershell
cmake -S . -B build-core -DCONSOLE_UI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --config Release
```
Expected: Compile FAIL (missing `AuditionBus`, `requiresPhantom`, etc.).

- [ ] **Step 3: Implement output socket IDs, audition helpers, `requiresPhantom`, `Clip::audio`, and dual-scale gain readout**

- In `src/core/console.hpp` and `src/core/console.cpp`: define `AuditionBus`, `AuditionLegs`, `AuditionTarget` and the six helper functions (`isOutputSocket`, `isStereoOutputSocket`, `socketMatchesAudition`, `auditionFromSocket`, `reconcileAudition`, `outputSocketLabel`). Update `readout()` for `id.ends_with(".gain")` to look up `id.substr(0, id.find('.')) + ".mic"` in `state` (defaulting to `1.f` if absent) and display `50 * v` when mic else `50 * v - 20`.
- In `src/core/layout.cpp`: extend `port(label, cx, cy, xlr, id)` to pass `"sub" + s.groups[i] + (side ? ".r" : ".l")`, `i == s.aux ? "fx.out" : auxName(i) + ".out"`, `i ? "main.r" : "main.l"`, and `i ? "room.r" : "room.l"`.
- In `src/core/stage.hpp` and `src/core/stage.cpp`: add `bool requiresPhantom = false;` to `Properties`, set it `true` in `presets[1]`, update `mismatch()` and `PatchBay::feeds()` to gate on `p.requiresPhantom` (requires `mic && p.balanced && p.connector == Connector::Xlr && phantom`).
- In `src/core/session.hpp`: add `#include <memory>` and `std::shared_ptr<const void> audio;` to `Clip`.

- [ ] **Step 4: Build and run headless tests**

Run:
```powershell
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```
Expected: Both `desk` and `artwork` PASS with zero compiler warnings.

- [ ] **Step 5: Commit**

```powershell
git add src/core/ tests/desk.cpp
git commit -m "feat(core): add output socket IDs, audition helpers, requiresPhantom, and dual-scale gain readout"
```

---

### Task 2: Build Integration (`miniaudio` `0.11.26`), Real-Time Primitives & Brickwall Safety Limiter

**Files:**
- Modify: `CMakeLists.txt`
- Modify: `THIRD_PARTY_LICENSES.md`
- Create: `src/dsp/rt_primitives.hpp`
- Create: `src/dsp/limiter.hpp`
- Create: `src/dsp/limiter.cpp`
- Create: `tests/audio_engine.cpp`

**Interfaces:**
- Produces:
  - CMake targets `console_dsp` (links `console_core`), `console_audio` (placeholder/added in Task 4), `check_audio_engine` CTest target (built under `BUILD_TESTING` even with `CONSOLE_UI=OFF`).
  - `template <typename T, size_t Capacity> class lab::dsp::SpscQueue` (`push(const T&) noexcept`, `pop(T&) noexcept`, `clear() noexcept`; `Capacity` power-of-two, `std::atomic<size_t>` acquire/release).
  - `struct lab::dsp::SmoothParam` (`reset(float value) noexcept`, `setTarget(float value, float sampleRate, float timeMs) noexcept`, `next() noexcept`, `skip(size_t n) noexcept`, `current() const noexcept`).
  - `struct lab::dsp::DenormalGuard` (RAII enabling FTZ/DAZ on x86 via `_mm_getcsr`/`_mm_setcsr` or ARM64 FPCR, restoring on scope exit).
  - `inline float lab::dsp::sanitizeSample(float x) noexcept` (returns `0.f` on non-finite, clamps `[-16.f, 16.f]`).
  - `inline float lab::dsp::softClipAnalog(float x) noexcept` (exact linear `x` for `|x| <= 0.71f`, smooth `C1`-continuous `tanh` saturation from `0.71f` asymptotically approaching `1.0f`: `sign * (0.71f + 0.29f * std::tanh((|x| - 0.71f) / 0.29f))`).
  - `class lab::dsp::BrickwallLimiter`:
    - `void prepare(double sampleRate, size_t maxBlockSize);` (allocates fixed `2 ms` lookahead ring buffer off audio thread)
    - `void reset() noexcept;`
    - `void setEnabled(bool enabled) noexcept;`
    - `bool enabled() const noexcept;`
    - `bool process(float* left, float* right, size_t frames) noexcept;` (returns `true` if limiter actively attenuated signal `> 0.1 dB` during this block; ceiling `-0.5 dBFS` = `0.94406088f`; zero heap allocations).

- [ ] **Step 1: Write failing tests in `tests/audio_engine.cpp` & wire `CMakeLists.txt` + `THIRD_PARTY_LICENSES.md`**

In `CMakeLists.txt`:
- Add `FetchContent_Declare(miniaudio GIT_REPOSITORY https://github.com/mackron/miniaudio.git GIT_TAG 0.11.26)` + `FetchContent_MakeAvailable(miniaudio)` (populate source dir only via `FetchContent_Populate` or `INTERFACE` library exposing `${miniaudio_SOURCE_DIR}` since `miniaudio` is single-header).
- Copy `${miniaudio_SOURCE_DIR}/LICENSE` to `${CMAKE_BINARY_DIR}/notices/miniaudio.txt` when `CONSOLE_UI` is ON (and document `miniaudio` `0.11.26` incl. bundled `dr_wav`/`dr_flac`/`dr_mp3` as `MIT-0 / Public Domain` in `THIRD_PARTY_LICENSES.md`).
- Add `add_library(console_dsp src/dsp/limiter.cpp)` linking `PUBLIC console_core`, with `strict(console_dsp)`.
- Under `if(BUILD_TESTING)`: add `check_audio_engine` from `tests/audio_engine.cpp` linking `console_dsp` and `add_test(NAME audio_engine COMMAND check_audio_engine "${CMAKE_CURRENT_SOURCE_DIR}/studio")`.

In `tests/audio_engine.cpp`, write tests (using a global `operator new` counting guard `ScopedNoAlloc` that throws/fails if any allocation happens while armed):
- `testSpscQueue`: push/pop ordering, full/empty boundaries, wrap-around across 10,000 items.
- `testSmoothParam`: converges within 1% after `5 * timeMs`, monotonic, zero NaN.
- `testSoftClipAnalog`: exact identity for `|x| <= 0.71f`, monotonic and strictly `< 1.0f` for `x = 10.0f`, symmetric for negative inputs, `sanitizeSample(NAN) == 0.f` and `sanitizeSample(INFINITY) == 0.f`.
- `testBrickwallLimiter`:
  - Prepared at `48000 Hz`, `256` frames.
  - Arm `ScopedNoAlloc` around `process()` calls.
  - Enabled + `-12 dBFS` sine → `process()` returns `false` (not limiting) and output matches delayed input within `1e-4f`.
  - Enabled + `+6 dBFS` (`2.0f`) sine → after lookahead settling, every sample satisfies `|s| <= 0.945f` (`-0.5 dBFS`) and `process()` returns `true` (`isLimiting`).
  - Disabled + `+6 dBFS` sine → passes through unchanged (`> 1.0f`) and `process()` returns `false`.

- [ ] **Step 2: Run headless build to verify failure**

Run:
```powershell
cmake -S . -B build-core -DCONSOLE_UI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --config Release
```
Expected: FAIL because `src/dsp/rt_primitives.hpp`, `limiter.hpp`, `limiter.cpp` do not exist yet.

- [ ] **Step 3: Implement `src/dsp/rt_primitives.hpp`, `src/dsp/limiter.hpp`, and `src/dsp/limiter.cpp`**

- Implement `SpscQueue`, `SmoothParam`, `DenormalGuard`, `sanitizeSample`, and `softClipAnalog` in `src/dsp/rt_primitives.hpp` (using `<atomic>`, `<cmath>`, `<cstddef>`, `<immintrin.h>` guarded by `#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)`).
- Implement `BrickwallLimiter` in `src/dsp/limiter.hpp` / `src/dsp/limiter.cpp`:
  - `2.0 ms` lookahead circular delay line (L and R) pre-allocated in `prepare()`.
  - Stereo-linked sliding peak detector (or fast attack matching lookahead window + smooth `~60 ms` exponential release) scaling delayed L/R samples to keep output `≤ 0.94406088f` (`-0.5 dBFS`).
  - Bypass fade (`5 ms` smooth wet/dry or gain release) when toggled ON/OFF so toggling mid-signal never clicks.

- [ ] **Step 4: Build and run tests**

Run:
```powershell
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```
Expected: `desk`, `artwork`, and `audio_engine` all PASS with zero warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt THIRD_PARTY_LICENSES.md src/dsp/ tests/audio_engine.cpp
git commit -m "feat(dsp): add miniaudio FetchContent, RT primitives, and -0.5 dBFS brickwall limiter"
```

---

### Task 3: Compiled `ConsoleGraph` & Core Real-Time `ConsoleEngine` DSP Routing

**Files:**
- Modify: `CMakeLists.txt` (add `console_graph.cpp` and `console_engine.cpp` to `console_dsp`)
- Create: `src/dsp/console_graph.hpp`
- Create: `src/dsp/console_graph.cpp`
- Create: `src/dsp/console_engine.hpp`
- Create: `src/dsp/console_engine.cpp`
- Test: `tests/audio_engine.cpp`

**Interfaces:**
- Consumes: `lab::Spec`, `lab::Layout`, `lab::Values`, `lab::AuditionTarget`, `lab::SourceId`, `lab::Properties`, `lab::dsp::SpscQueue`, `SmoothParam`, `DenormalGuard`, `softClipAnalog`, `BrickwallLimiter`.
- Produces:
  - `struct lab::dsp::TrackReader { virtual ~TrackReader() = default; virtual size_t read(unsigned channel, int64_t frame, float* dst, size_t count) const noexcept = 0; virtual int64_t totalFrames() const noexcept = 0; virtual unsigned channels() const noexcept = 0; };`
  - `struct lab::dsp::AudioClipRef { int64_t startFrame = 0; int64_t lengthFrames = 0; std::shared_ptr<const TrackReader> reader; };`
  - `struct lab::dsp::AudioTrackRef { TrackId id = 0; float linearGain = 1.f; bool active = true; unsigned channels = 1; std::vector<AudioClipRef> clips; };`
  - `struct lab::dsp::AudioSessionSnapshot { std::vector<AudioTrackRef> tracks; int64_t durationFrames = 0; double sampleRate = 48000.0; };`
  - `struct lab::dsp::ResolvedFeed { int trackIndex = -1; unsigned channel = 0; float sourceScale = 1.f; bool requiresPhantom = false; bool balancedXlr = false; bool connected = false; };`
  - `struct lab::dsp::StripPatch { ResolvedFeed xlr, line, right; };`
  - `struct lab::dsp::PatchSnapshot { std::vector<StripPatch> strips; };`
  - `struct lab::dsp::ConsoleGraph` compiled via `std::shared_ptr<ConsoleGraph> compileGraph(const Spec& spec, const Layout& layout, const Values& initial, double sampleRate, size_t maxBlockSize);` with `int findParam(const string& id) const;` and pre-indexed strip/aux/sub/fx/return/main/room/phones param indices.
  - `struct lab::dsp::AudioTelemetry`:
    - `std::vector<std::pair<SourceId, float>> sourcePeaks;` (fixed capacity pre-allocated off-thread or indexed via snapshot) — to keep audio thread 100% allocation-free, store fixed-size arrays in a double-buffered `TelemetryFrame`: `static constexpr size_t maxSources = 128, maxStrips = 32, maxAux = 4, maxGroups = 2;` with `sourceIds[maxSources]`, `sourcePeaks[maxSources]`, `sourceCount`, `stripSig[maxStrips]`, `auxSig[maxAux]`, `subL[maxGroups]`, `subR[maxGroups]`, `fxSig`, `returnL`, `returnR`, `mainL`, `mainR`, `monitorL`, `monitorR`, `roomL`, `roomR`, `phonesL`, `phonesR`, `pflActive`, `aflActive`, `outPeakL`, `outPeakR`, `limitingActive`, `outputClipped`, `playheadFrame`, `playing`.
  - `class lab::dsp::ConsoleEngine`:
    - `void prepare(std::shared_ptr<ConsoleGraph> graph, double sampleRate, size_t maxBlockSize);`
    - `void swapGraph(std::shared_ptr<ConsoleGraph> nextGraph);` (atomic swap; old graph pushed to retired queue reclaimed via `reclaimRetired()` on UI thread)
    - `void setSessionSnapshot(std::shared_ptr<const AudioSessionSnapshot> snap);`
    - `void setPatchSnapshot(std::shared_ptr<const PatchSnapshot> snap);`
    - `void setParam(uint32_t paramIndex, float value) noexcept;` (SPSC push)
    - `void setAudition(AuditionTarget target) noexcept;`
    - `void setOutputGainDb(float db) noexcept;` (`-inf` when `<= -96.f`, up to `+18.f` dB, default `0.f`)
    - `void setLimiterEnabled(bool on) noexcept;`
    - `void clearClip() noexcept;`
    - `void setTransport(bool playing, int64_t seekFrame, bool doSeek, bool looping, int64_t loopIn, int64_t loopOut) noexcept;` (via SPSC command)
    - `void process(float* outL, float* outR, size_t frames) noexcept;` (strictly zero-alloc, lock-free, sub-block 64 samples, updates lock-free telemetry)
    - `TelemetryFrame readTelemetry() const noexcept;`
    - `void reclaimRetired();` (called on UI thread to free swapped-out snapshots/graphs)

- [ ] **Step 1: Add comprehensive headless DSP & routing tests to `tests/audio_engine.cpp`**

Using an in-memory `SineReader : TrackReader` (deterministic sine/constant/impulse frames), write tests covering every spec requirement and Review Focus items 1, 3, and 5:
- `testZeroAllocProcess`: arm `ScopedNoAlloc` across 20 consecutive 256-sample `process()` calls with active playback, parameter pushes, audition switches, and loop wraps.
- `testAnalogGainStagingAndPhantom`:
  - `+4 dBu` into `LINE` at `gain = 0.40` (`0 dB`), fader `unity`, `MAIN` `unity` → exact `1.0x` (`0 dB` shift; `-18 dBFS` input stays `-18 dBFS` out).
  - `+4 dBu` into `LINE` at `gain = 0.0` (`-20 dB`) → `-20 dB` attenuation (`0.1x`).
  - `-36 dBu` Condenser (`requiresPhantom = true`) into `MIC`: strictly `0.0f` with `phantom = 0`; with `phantom = 1` and `gain = 0.80` (`+40 dB`), reaches `0 dB` unity (`-18 dBFS` in → `-18 dBFS` out).
  - Non-mic Active DI (`Signal::Instrument`, `Connector::Xlr`, `balanced = true`, `requiresPhantom = true`) strictly `0.0f` until `phantom = 1` & `mic = 1`; `0.0f` if `balanced = false` or `mic = 0`.
  - `-50 dBu` Dynamic Mic into `LINE` at max `gain = 1.0` (`+30 dB`) is `-24 dB` below unity; into `MIC` at `gain = 1.0` (`+50 dB`) is `-4 dB` below unity.
  - `+4 dBu` into `MIC` at `gain = 0.40` (`+20 dB`) on `-18 dBFS` stem hits `+2 dBFS` pre-clip and soft-saturates cleanly below `1.0f`; engaging `PAD` (`-20 dB`) restores clean `-18 dBFS`.
- `testFullRoutingTruthTable`:
  - Pre/Post AUX sends under channel mute & fader `0` (PRE aux & PFL stay live; POST aux, FX, MAIN, SUB fall silent).
  - Polarity flip (`ch2.polarity = 1`) on two identical sine feeds produces exact sample cancellation (`peak < 1e-5f`) on `MAIN`, `SUB 1-2`, `AUX 3`, and `FX`.
  - Stereo strip `ch17/18` in LINE mode: L normalizes to R when `.right` unpatched; patching a silent track into `.right` breaks normalization (`R == 0`, `L > 0`).
  - Split stereo `subA` independent left/right faders, mute, MAIN assign, and `subA.afl` active even when `subA.main == 0`.
  - Dry FX path (`ch1.fx → fx.level → return.level → return.main / return.subA / return.aux3`) passes clean audio with zero feedback into `fxBus`.
  - `PFL > AFL > MAIN` priority on `C/ROOM` and `PHONES`; `MAIN L/R` output is completely untouched when `PFL` or `AFL` is active.
  - `room.mute`, `room.dim` (`-20 dB`), `room.mono`, and independent `phones.mono`.
- `testOutputAuditioningAndLimiterClipping`:
  - Auditioning `Main/Stereo`, `Main/LeftOnly` (dual-mono L=R), `SubA/RightOnly` (dual-mono), `Aux1/Stereo` (dual-mono), `Room/Stereo` (hears PFL), `Phones/Stereo` (hears PFL + `phones.mono`), `None` (exact silence).
  - Limiter ON + summed `+6 dBFS` signal → output `≤ 0.945f`, `limitingActive == true`, `outputClipped == false`.
  - Limiter OFF + summed `+6 dBFS` signal → output hard-clamped at `1.0f`, `limitingActive == false`, `outputClipped == true`; `clearClip()` resets it.
  - Transport output gain `+18 dB` boosts `-18 dBFS` stem cleanly to `~0 dBFS`.
- `testDezipperingAndLoopWrapSmoothness`:
  - Mid-sine mute toggle, rapid fader jump `0 → 1`, and tight loop wrap (`start > 0` clip, `loopIn` → `loopOut`) all produce bounded max sample-to-sample step (no harsh click discontinuity).
- `testTopologyHotSwapAnd32ChPerf`:
  - Compile 32-mono / 4-aux graph, process while swapping to 12-input / 2-aux graph (while auditioning `Aux4`, confirming fallback to `Main`), reclaim retired graphs off-thread, and verify 32-strip 256-sample block processes well under `20%` of `5.33 ms` (`< 1.06 ms` average in Release).

- [ ] **Step 2: Build to verify tests fail**

Run:
```powershell
cmake --build build-core --config Release
```
Expected: Compile FAIL (missing `console_graph.hpp`, `console_engine.hpp`).

- [ ] **Step 3: Implement `src/dsp/console_graph.hpp/.cpp` and `src/dsp/console_engine.hpp/.cpp`**

- `compileGraph()` walks `Layout::items` and `Layout::strips` in exact definition order so every preset (`12/16/22/24/32`, `2–4` aux) maps cleanly to flat arrays with zero string lookups on the audio thread.
- `ConsoleEngine::process()` enables `DenormalGuard`, drains SPSC parameter/transport queues, atomically loads current graph/session/patch pointers (using a lock-free double-slot / generation or hazard-free active slot swapped only when audio callback snapshots it — specifically, a small lock-free slot where UI pushes into an SPSC `SwapQueue` of `shared_ptr` holders and audio pops to become active, pushing replaced `shared_ptr`s into an SPSC `RetireQueue` of raw pointers / pre-allocated slot indices so the audio thread NEVER calls `delete` or decrements a `shared_ptr` refcount to zero!).
  - **CRITICAL RT DETAIL:** Never let the audio thread drop the last `std::shared_ptr` reference (which calls `delete`!). Instead, pass raw pointers owned by a UI-side `std::deque<std::shared_ptr<...>>` pinned until the audio thread advances an `std::atomic<uint64_t> activeGeneration` past the replaced snapshot's generation — 100% wait-free, zero `shared_ptr` atomic refcount or destructor on the audio thread!
- Process in 64-sample sub-blocks implementing all 8 stages in Spec §5.4, apply 5 ms de-click crossfades on transport start/stop/seek/loop-wrap, run `BrickwallLimiter`, latch `outputClipped` only on actual `≥ 1.0f` post-limiter samples, sanitize/clamp `[-1.f, 1.f]`, and publish `TelemetryFrame` via lock-free seqlock / double-buffer.

- [ ] **Step 4: Build and run headless tests**

Run:
```powershell
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```
Expected: `desk`, `artwork`, and `audio_engine` all PASS (including zero-alloc and 32-channel perf check).

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt src/dsp/ tests/audio_engine.cpp
git commit -m "feat(dsp): implement lock-free ConsoleGraph and full AM2442 ConsoleEngine"
```

---

### Task 4: Multitrack Audio Decoder (`WAV`/`FLAC`/`MP3`), Resampler & `TrackReader`

**Files:**
- Modify: `CMakeLists.txt` (add `console_audio` library with `miniaudio_impl.cpp` and `audio_decoder.cpp`; link `check_audio_engine` against `console_audio`)
- Create: `src/audio/miniaudio_impl.cpp`
- Create: `src/audio/audio_decoder.hpp`
- Create: `src/audio/audio_decoder.cpp`
- Test: `tests/audio_engine.cpp`

**Interfaces:**
- Consumes: `lab::Track`, `lab::Clip`, `lab::Envelope`, `lab::dsp::TrackReader`, `miniaudio.h`.
- Produces:
  - `struct lab::audio::DecodedAudio : lab::dsp::TrackReader`:
    - Stores `fs::path sourcePath;`, `unsigned nativeSampleRate;`, `unsigned targetSampleRate;`, `unsigned channelCount;`, `int64_t frameCount;`, `std::vector<std::vector<float>> pcm;` (de-interleaved float channels at `targetSampleRate`), `size_t memoryBytes() const noexcept;`.
    - `read(unsigned channel, int64_t frame, float* dst, size_t count) const noexcept override` (bounds-clamped, zero-fills out-of-range frames, zero allocations).
  - `struct lab::audio::DecodeResult { Track track; std::shared_ptr<const DecodedAudio> audio; };`
  - `DecodeResult lab::audio::decodeAudioFile(const fs::path& file, unsigned targetSampleRate, size_t currentUsedBytes = 0, size_t maxBudgetBytes = 2ull * 1024 * 1024 * 1024);`
  - `DecodeResult lab::audio::decodeAudioMemory(const void* data, size_t bytes, string name, unsigned targetSampleRate, size_t currentUsedBytes = 0, size_t maxBudgetBytes = 2ull * 1024 * 1024 * 1024);`
  - `std::shared_ptr<const DecodedAudio> lab::audio::resampleDecodedAudio(const DecodedAudio& src, unsigned newSampleRate);`
  - `bool lab::audio::isSupportedAudioExtension(const fs::path& path);` (`.wav`, `.flac`, `.mp3` case-insensitive).

- [ ] **Step 1: Add decoder, resampler, and error-handling tests to `tests/audio_engine.cpp`**

Cover Review Focus items 2 and 4:
- `testDecodeWavAndResample`: generate an in-memory 44.1 kHz stereo 16-bit PCM WAV (with known 1 kHz sine on L, 500 Hz sine on R), call `decodeAudioMemory(..., 48000)` → verify `track.channels == 2`, `track.clips[0].traces.size() == 2` (valid waveform peak envelopes), `audio->targetSampleRate == 48000`, `audio->totalFrames()` matches `round(nativeFrames * 48000 / 44100)`, L and R channels are independent, and `resampleDecodedAudio(*audio, 96000)` doubles frame count accurately.
- `testDecodeErrorAndBudget`: truncated WAV bytes, random garbage bytes, zero-length buffer, and a tiny `maxBudgetBytes` (e.g., `64` bytes) each throw `std::runtime_error` cleanly with no leaks.
- `testSupportedExtensions`: `.wav`, `.WAV`, `.flac`, `.mp3` return `true`; `.txt`, `.png` return `false`.

- [ ] **Step 2: Build to verify failure**

Run:
```powershell
cmake --build build-core --config Release
```
Expected: Compile FAIL (missing `audio_decoder.hpp`).

- [ ] **Step 3: Implement `src/audio/miniaudio_impl.cpp` and `src/audio/audio_decoder.hpp/.cpp`**

- `src/audio/miniaudio_impl.cpp`: define `MINIAUDIO_IMPLEMENTATION` and `#include <miniaudio.h>` with localized compiler pragma solely around the third-party header so project code stays `/W4` / `-Wall -Wextra -Wpedantic` clean.
- `src/audio/audio_decoder.cpp`:
  - Use `ma_decoder_init_file_w` (Windows UTF-16 from `fs::path::wstring()`) / `ma_decoder_init_file` (POSIX UTF-8) and `ma_decoder_init_memory` with `ma_decoder_config_init(ma_format_f32, 0 /* preserve native channels */, targetSampleRate)` so `miniaudio` transparently decodes WAV, FLAC, and MP3 and resamples with its anti-aliased LPF resampler.
  - Check total memory against `maxBudgetBytes` before allocating final channel buffers (and fail cleanly if exceeded).
  - De-interleave into `DecodedAudio::pcm`, build `Clip::traces` (`Envelope` peak bins at 1 ms resolution capped identically to `scanWave`), and attach `clip.audio = decoded;` on the returned `Track`.
  - Implement `resampleDecodedAudio()` using `ma_data_converter` (`ma_format_f32` → `ma_format_f32`, `src.targetSampleRate` → `newSampleRate`, `src.channelCount` channels).

- [ ] **Step 4: Build and run headless tests**

Run:
```powershell
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```
Expected: All 3 CTest targets (`desk`, `artwork`, `audio_engine`) PASS with zero warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt src/audio/ tests/audio_engine.cpp
git commit -m "feat(audio): add miniaudio WAV/FLAC/MP3 decoder, resampler, and TrackReader"
```

---

### Task 5: `AudioBackend` (`MiniaudioBackend`) & `AudioEngine` Orchestrator

**Files:**
- Modify: `CMakeLists.txt` (add `miniaudio_backend.cpp` and `audio_engine.cpp` to `console_audio`)
- Create: `src/audio/audio_backend.hpp`
- Create: `src/audio/miniaudio_backend.cpp`
- Create: `src/audio/audio_engine.hpp`
- Create: `src/audio/audio_engine.cpp`
- Test: `tests/audio_engine.cpp`

**Interfaces:**
- Consumes: `lab::dsp::ConsoleEngine`, `ConsoleGraph`, `AudioSessionSnapshot`, `PatchSnapshot`, `TelemetryFrame`, `lab::audio::DecodedAudio`, `resampleDecodedAudio`, `lab::Session`, `lab::SourceRegistry`, `lab::PatchBay`.
- Produces:
  - `struct lab::audio::AudioDeviceInfo { string id; string name; bool isDefault = false; };`
  - `struct lab::audio::AudioStatus { bool running = false; string deviceName; unsigned sampleRate = 48000; unsigned bufferSize = 256; uint64_t xrunCount = 0; string error; };`
  - `class lab::audio::AudioBackend` (abstract interface: `enumerateOutputDevices()`, `start(deviceId, bufferSize, callback)`, `stop()`, `status()`, `resetXruns()`).
  - `class lab::audio::MiniaudioBackend : public AudioBackend` (real `miniaudio` playback device, auto-selects OS default when `deviceId` is empty, supports `128 / 256 / 512 / 1024` buffer sizes, interleaves stereo callback output, counts callback underruns/time overruns).
  - `class lab::audio::AudioEngine`:
    - Constructed with an `std::unique_ptr<AudioBackend>` (defaults to `MiniaudioBackend`; tests inject a deterministic `NullAudioBackend` that pumps blocks synchronously without touching OS audio hardware!).
    - `bool start(const Spec&, const Layout&, const Values&, const string& deviceId = "", unsigned bufferSize = 256);`
    - `void stop();`
    - `bool reconfigureDevice(const string& deviceId, unsigned bufferSize);` (switches device/buffer, triggers background re-resample if sample rate changed, falls back cleanly on error)
    - `std::vector<AudioDeviceInfo> outputDevices() const;`
    - `AudioStatus status() const;`
    - `void resetXruns();`
    - `void syncTopology(const Spec&, const Layout&, const Values&);`
    - `void setControl(const string& id, float value);` (looks up `ParamIndex` on UI thread, pushes lock-free to `ConsoleEngine`)
    - `void syncAllControls(const Values&);`
    - `void syncSessionAndPatch(const Session&, const SourceRegistry&, const PatchBay&, const Layout&);`
    - `void sendTransport(bool playing, double seekSeconds, bool doSeek, bool looping, double loopIn, double loopOut);`
    - `void setAudition(AuditionTarget target);`
    - `AuditionTarget audition() const;`
    - `void setOutputGainDb(float db);`
    - `float outputGainDb() const;`
    - `void setLimiterEnabled(bool on);`
    - `bool limiterEnabled() const;`
    - `void clearClip();`
    - `dsp::TelemetryFrame pollTelemetry();` (also reclaims retired graphs/snapshots and applies completed background re-resample jobs)
    - `Snapshot toUiSnapshot(const Spec&, const Layout&, const TapTempo&, double time) const;` & `SourceLevels toSourceLevels() const;` (bridges `TelemetryFrame` cleanly into existing `Paint::draw()` and `Stage::updateLamps()`).

- [ ] **Step 1: Add `AudioEngine` orchestrator tests with `NullAudioBackend` to `tests/audio_engine.cpp`**

Cover Review Focus items 3 and 4:
- `testAudioEngineLifecycleAndPlayback`: inject a mock `NullAudioBackend` (`48000 Hz`, `256` frames) into `AudioEngine`, load a decoded `Track`, patch `Track 1 -> ch1.line` (`ch1.mic = 0`, `ch1.gain = 0.40`, `ch1.level = unity`, `main.level = unity`), call `sendTransport(true, ...)`, pump 10 audio callbacks, verify non-zero audio output, playhead advances by `2560 / 48000.0` seconds, and `toUiSnapshot()` / `toSourceLevels()` report real peaks.
- `testAudioEngineSampleRateSwitch`: reconfigure mock backend from `48000 Hz` to `96000 Hz`, poll until background re-resample completes, verify playback continues cleanly at `96000 Hz` without crashing.
- `testAudioEngineDeviceOpenFailureFallback`: mock backend fails to open `"missing-device"` and succeeds on default `""` → verify `reconfigureDevice` reports error/falls back cleanly without crashing and `status().running` reflects actual state.

- [ ] **Step 2: Build to verify failure**

Run:
```powershell
cmake --build build-core --config Release
```
Expected: Compile FAIL (missing `audio_backend.hpp`, `audio_engine.hpp`).

- [ ] **Step 3: Implement `audio_backend.hpp`, `miniaudio_backend.cpp`, `audio_engine.hpp`, and `audio_engine.cpp`**

- `MiniaudioBackend`: enumerate playback devices via `ma_context_get_devices`, open stereo `ma_format_f32` device with `periodSizeInFrames = bufferSize` and `sampleRate = 0` (native OS device rate), invoke user callback on `dataCallback`, track timing overruns via steady clock if callback duration exceeds buffer period, clean shutdown in destructor.
- `AudioEngine`: map `Session` + `SourceRegistry` + `PatchBay` into `AudioSessionSnapshot` and `PatchSnapshot` (applying `requiresPhantom` and `dbu` offsets cleanly), manage background `std::async` re-resample on sample-rate change, and map `TelemetryFrame` into `Snapshot` / `SourceLevels` for UI consumption.

- [ ] **Step 4: Build and run headless tests**

Run:
```powershell
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```
Expected: All 3 CTest targets (`desk`, `artwork`, `audio_engine`) PASS with zero warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt src/audio/ tests/audio_engine.cpp
git commit -m "feat(audio): implement MiniaudioBackend and lock-free AudioEngine orchestrator"
```

---

### Task 6: Output Jack Auditioning UI (`Ctrl+Click`, `Ctrl+Double-Click`, Context Menu, Pulsating Glow) & `+48V Required` Source Property

**Files:**
- Modify: `src/ui/stage.hpp`
- Modify: `src/ui/stage.cpp`
- Modify: `src/ui/paint.hpp`
- Modify: `src/ui/paint.cpp`
- Modify: `src/ui/desk.cpp`

**Interfaces:**
- Consumes: `lab::AuditionTarget`, `isOutputSocket()`, `isStereoOutputSocket()`, `socketMatchesAudition()`, `auditionFromSocket()`, `outputSocketLabel()`, `Properties::requiresPhantom`.
- Produces:
  - `Paint::audition` (`AuditionTarget`, default `{Main, Stereo}`): when `Paint::workspace == true` (suppressed in bare hardware `--capture`), `Paint::draw()` renders a slow sinusoidal pulsating glow ring (`~0.6 Hz` breathing cycle) around every `Part::Socket` matching `socketMatchesAudition(it.id, audition)`.
  - `Stage::outputPort(Location world, const Layout&)` hit-testing output sockets in millimeter desk coordinates.
  - `Stage::Popup::Audition` right-click context menu on output jacks:
    - Stereo pair jacks (`MAIN`, `C/ROOM`, `SUB 1-2`, `SUB 3-4`): `"Audition <Pair> (Stereo)"`, `"Audition <Left> (Mono)"`, `"Audition <Right> (Mono)"`, `"Stop Auditioning"`.
    - `PHONES` and mono jacks (`AUX 1..4`, `FX`): `"Audition <Name>"`, `"Stop Auditioning"`.
  - `Desk::mouseDown()` / `Desk::mouseDoubleClick()` handling:
    - `Ctrl+Click` (or `Cmd+Click` on macOS) on an output jack: activates stereo pair / `PHONES` / mono bus (or toggles OFF if that exact target is already active).
    - `Ctrl+Double-Click` on a stereo output jack: activates `LeftOnly` or `RightOnly` (not applicable to `PHONES` or mono jacks).
    - Right-click on an output jack: opens `Stage::Popup::Audition`.
    - Hovering an output jack shows status tip (e.g., `"MAIN L  /  Ctrl+Click to audition  /  Right-click for options"`).
  - Source Properties popup (`Stage::Popup::Properties`) updated with a **`+48V Required` (`Yes` / `No`)** toggle (expanding menu height cleanly by one row) and syncing Condenser/Dynamic preset clicks with `requiresPhantom`.

- [ ] **Step 1: Add `Paint::audition` pulsating glow and `Stage` output-jack menu + `+48V Required` toggle**

- Update `src/ui/paint.hpp` and `src/ui/paint.cpp`: add `AuditionTarget audition;` on `Paint`; inside `case Part::Socket:` when `workspace && socketMatchesAudition(it.id, audition)`, draw a layered soft pulsating halo/ring (`pulse = 0.5f + 0.5f * std::sin(time * 3.8f)`, fixed at `0.85f` when `time < 0`) around the socket bore in world millimeter scale so it stays crisp at every zoom level and never runs in bare `--capture` (`workspace == false`).
- Update `src/ui/stage.hpp` and `src/ui/stage.cpp`:
  - Add `Field::Phantom` and `Field::AuditionChoice` + `Popup::Audition` + `string auditionSocket;` + `std::optional<AuditionTarget> auditionCommand;`.
  - Add `+48V Required` row (`Yes` / `No`) to `Stage::drawMenu` for `Popup::Properties`; when toggling `Field::Mic` (Dynamic/Condenser), update `prop.requiresPhantom = prop.condenser;`; when toggling `Field::Phantom`, update `prop.requiresPhantom = (v != 0)`.
  - Implement `Stage::outputPort(Location world, const Layout&)` and `Popup::Audition` rendering & click handling.
- Update `src/ui/desk.cpp`:
  - Wire `Ctrl+Click`, `Ctrl+Double-Click` (via `e.repeat_click_count >= 2` or `mouseDoubleClick`), and right-click on output sockets to update `audition` (with `flash(...)` status feedback, e.g., `"Auditioning MAIN L/R"` / `"Auditioning MAIN L (Mono)"` / `"Auditioning off"`).
  - Pass current `audition` into `paint.audition` each frame and reconcile via `reconcileAudition()` in `Desk::apply()`.
  - Update `Desk::review()` (`--workspace-shots`) to exercise output-jack `Ctrl+Click`, `Ctrl+Double-Click`, right-click Audition menu, and `+48V Required` toggle cleanly.

- [ ] **Step 2: Build full Windows UI target and run headless tests**

Run:
```powershell
.\run.cmd --build-only
ctest --test-dir build --output-on-failure
```
Expected: `ConsoleLab.exe` builds with zero warnings and `desk`, `artwork`, `audio_engine` PASS.

- [ ] **Step 3: Commit**

```powershell
git add src/ui/
git commit -m "feat(ui): add output jack auditioning, pulsating glow, context menu, and +48V source toggle"
```

---

### Task 7: Transport Bar Final Output, dBFS Meter, Clip LED, `LIM` Indicator, Audio Settings Modal & Live Audio Integration

**Files:**
- Modify: `CMakeLists.txt` (link `ConsoleLab` against `console_audio`)
- Modify: `src/ui/workspace.hpp`
- Modify: `src/ui/workspace.cpp`
- Modify: `src/ui/desk.cpp`

**Interfaces:**
- Consumes: `lab::audio::AudioEngine`, `lab::audio::decodeAudioFile`, `lab::audio::isSupportedAudioExtension`, `lab::dsp::TelemetryFrame`.
- Produces:
  - Transport Bar (`Shell::draw` & `Draw::display` in `src/ui/workspace.cpp`):
    - **`LIM` indicator** inside the smoked-glass digital display: dark when limiter OFF, softly dim when ON & idle, brightly glowing amber when `limitingActive` (with `~150 ms` visual hold).
    - **Final Output module** in the transport bar:
      - Compact stereo **dBFS peak meter** (`-60..0 dBFS`, green/amber/red bars, smooth visual decay).
      - Sticky red **`CLIP` LED** (lights only when `outputClipped == true`, click to clear).
      - **Final Output Volume slider** (`-∞` to `+18 dB`, double-click resets to `0.0 dB` unity; drag adjusts smoothly with readout tip).
      - Right-click context menu on the output/meter area: `Safety Limiter (-0.5 dBFS)` toggle, `Clear Clip Indicator`, `Reset Output Volume (0 dB)`, `Audio Settings…`.
  - Top menu bar: `"Import audio files…"` (WAV, FLAC, MP3) in `File` menu + `"Audio settings…"` in `Edit` menu (action `Action::AudioSettings`).
  - **Audio Settings modal** (`Desk::audioSettings` overlay in `src/ui/desk.cpp`):
    - Output device picker (`System Default` + enumerated devices), buffer size buttons (`128 / 256 / 512 / 1024`), Safety Limiter ON/OFF button, live sample rate / latency ms / stream state / xrun counter + `Reset Xruns` + `Refresh Devices` + `Close`.
  - **Live `AudioEngine` wiring in `Desk`:**
    - Starts `AudioEngine` ONLY in interactive `app.begin()` (never opens an audio device during `--capture`, `--capture-4k`, `--verify`, or `--workspace-shots`).
    - Every control edit (`adjust`, `setGroup`, `Reset board`), patch change, source property edit, session/track edit (import, mute, solo, gain, clip drag, delete, load example), topology change (`F2`, hot-reload), transport action (`Play`, `Pause`, `Stop`, `Home`, `Next`, `Loop`, seek), audition switch, output volume drag, limiter toggle, and clip clear forwards cleanly to `AudioEngine`.
    - When `!shell.session.demo` and `audioEngine` is running: `Desk::tick()` syncs `shell.session.cursor` and `shell.session.playing` from `TelemetryFrame`, and `Desk::draw()` populates `Snapshot` and `SourceLevels` from `audioEngine.toUiSnapshot(...)` / `toSourceLevels()` instead of silent `simulate()`.
    - `Tracks::loadWaves()` decodes `.wav`, `.flac`, `.mp3` via `audio::decodeAudioFile(path, activeSampleRate, currentMemoryBytes)` on the background worker thread and surfaces decode/budget failures cleanly in `Tracks::status`.

- [ ] **Step 1: Update `CMakeLists.txt`, `src/ui/workspace.hpp`, and `src/ui/workspace.cpp`**

- Link `ConsoleLab` against `console_audio` (transitively pulls `console_dsp` and `console_core`).
- Add `Action::AudioSettings`, `Action::OutputVolume`, `Action::ClearClip`, `Action::ToggleLimiter`, `Action::ResetOutputVolume`, `Action::OutputMenu`.
- Add output metering/limiter fields to `ui::Shell`: `float outGainDb = 0.f;`, `float outMeterL = 0.f, outMeterR = 0.f;`, `bool limiterEnabled = true, limiting = false, clipped = false;`, `double limHoldUntil = 0;`, `bool outputMenuOpen = false;`, `visage::Point outputMenuPos{};`.
- Render `LIM` inside `Draw::display()`, expand full transport bar layout cleanly (e.g. `maxWidth` adjusted smoothly with responsive fallback on narrow widths) to house the compact stereo dBFS meter, sticky `CLIP` LED, and Final Output volume slider, plus the right-click output context menu.
- Update `Tracks::browse()` and `Tracks::loadWaves()` to accept `.wav`, `.flac`, `.mp3` via `audio::isSupportedAudioExtension()` and `audio::decodeAudioFile()`.

- [ ] **Step 2: Wire `AudioEngine` and Audio Settings modal in `src/ui/desk.cpp`**

- Add `audio::AudioEngine audioEngine;` member on `Desk`.
- Start `audioEngine.start(kit.spec, board, controls)` in `Desk::begin()`, and cleanly `audioEngine.stop()` in `~Desk()`.
- Wire all control/patch/session/transport/audition/output/limiter hooks and live telemetry consumption when `!shell.session.demo`.
- Implement the `Audio Settings` modal in `Desk::overlays()` / `mouseDown()` / `keyPress()` with device list, buffer size selector, safety limiter toggle, live sample rate & latency & xrun readout, and error recovery.
- Extend `Desk::review()` (`--workspace-shots`) to also capture zoomed-in views of the transport output/dBFS/`LIM` area, Audio Settings modal, active glowing `MAIN L/R` output jacks, output right-click Audition menu, and `+48V Required` Source Properties menu.

- [ ] **Step 3: Build and run all headless & native checks**

Run:
```powershell
.\run.cmd --build-only
ctest --test-dir build --output-on-failure
Start-Process ./build/ConsoleLab.exe -ArgumentList '--workspace-shots','build/workspace-check' -Wait
Get-Content build/workspace-check/workspace-checks.txt
Start-Process ./build/ConsoleLab.exe -ArgumentList '--verify','build/perf-check' -Wait
Get-Content build/perf-check/checks.txt
```
Expected: All CTests (`desk`, `artwork`, `audio_engine`) pass, all workspace checks pass, all hardware checks pass, zero warnings.

- [ ] **Step 4: Commit**

```powershell
git add CMakeLists.txt src/ui/
git commit -m "feat(ui): wire real-time AudioEngine, transport dBFS/LIM output controls, and Audio Settings"
```

---

### Task 8: Verification, Documentation Updates, Reference Captures & Google Drive Phone Screenshots

**Files:**
- Modify: `docs/STUDIO.md`
- Modify: `docs/ARCHITECTURE.md`
- Modify: `docs/CONSOLES.md`
- Modify: `HANDOFF.md`
- Modify: affected workspace reference PNGs in `docs/reference/` (only those intentionally changed by the new UI)

**Interfaces:**
- Consumes: built `build/ConsoleLab.exe`, Google Drive folder `1k7IqTJbtf1GyQcQCYdKFI6XGwAjnub0k`.
- Produces: updated docs reflecting the real-time audio engine, refreshed intentional workspace reference PNGs, full-screen + zoomed-in screenshots uploaded to Google Drive for mobile review.

- [ ] **Step 1: Run full verification suite (headless core + UI build + workspace shots + hardware verify + 4K capture)**

Run:
```powershell
cmake -S . -B build-core -DCONSOLE_UI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
.\run.cmd --build-only
ctest --test-dir build --output-on-failure
Start-Process ./build/ConsoleLab.exe -ArgumentList '--workspace-shots','build/workspace-final' -Wait
Get-Content build/workspace-final/workspace-checks.txt
Start-Process ./build/ConsoleLab.exe -ArgumentList '--capture','build/shots-final' -Wait
Start-Process ./build/ConsoleLab.exe -ArgumentList '--verify','build/perf-final' -Wait
Get-Content build/perf-final/checks.txt
```
Expected: 100% pass across headless core, audio engine, artwork, workspace checks, and hardware checks; visually inspect key captures with `read_file`.

- [ ] **Step 2: Update documentation & intentionally changed workspace reference captures**

- Update `docs/STUDIO.md`, `docs/ARCHITECTURE.md`, `docs/CONSOLES.md`, and `HANDOFF.md` to document the real-time audio engine (`miniaudio`), true analog `0 dB VU = -18 dBFS` / dual-scale `MIC`/`LINE` gain calibration, generalized `+48V` `requiresPhantom` property, output jack auditioning (`Ctrl+Click`, `Ctrl+Double-Click`, right-click Audition, pulsating glow), transport bar dBFS output meter / Clip / `LIM` safety limiter, and Audio Settings.
- Refresh only intentionally updated workspace captures in `docs/reference/` after visual inspection (keeping bare hardware captures untouched).

- [ ] **Step 3: Upload full-screen & zoomed-in screenshots to Google Drive (`ConsoleLab Screenshots`)**

Upload curated full-screen (`workspace.png`, `dark-desk.png`, `tracks-loop.png`, `audio-settings.png`) and zoomed-in close-ups (active glowing `MAIN L/R` output jacks + right-click Audition menu, transport bar dBFS meter + `CLIP` + `LIM` display, `+48V Required` Source Properties popup) via `gdrive mutate upload <file> --parent 1k7IqTJbtf1GyQcQCYdKFI6XGwAjnub0k` and share direct links with the user.

- [ ] **Step 4: Commit docs & reference updates**

```powershell
git add docs/ HANDOFF.md
git commit -m "docs: update AM2442 guides, handoff, and workspace references for real-time audio engine"
```
