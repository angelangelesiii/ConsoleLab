# ConsoleLab AM2442 Real-Time Audio Engine Design

**Date:** 2026-12-17  
**Branch:** `feat/audio-engine` (branched from `test_audio_engine` @ `bd5e888`)  
**Status:** Approved (Ready for Implementation Plan)

---

## 1. Intent & Why

ConsoleLab AM2442 currently has a working, tested visual desk, Source Cloud, manual cable patchbay, and detachable Tracks arranger, but runs as a silent envelope simulator. To make ConsoleLab a real teaching instrument that behaves like a DAW wrapped around a physical analog mixing console, we are building a reliable, high-performance real-time audio engine.

The **mixing console is the center of everything**: imported multitrack stems appear in the Source Cloud, patch into physical channel inputs via virtual cables, flow through every real console route (preamps, sends, subgroups, FX bus, main bus, and solo/monitor matrices), and exit through selectable console output jacks to the user's stereo speakers/headphones.

Reliability and glitch-free real-time performance come first. EQ, dynamics/compression, and multi-FX DSP algorithms are intentionally deferred so the core routing engine, gain staging, multitrack transport, and hardware I/O are rock-solid before adding color and tone-shaping stages.

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
- **DAW-grade reliability & performance:** Zero audio glitches, clicks, dropouts, or heap allocations on the audio callback thread across Windows, macOS, and Linux, even on student laptops running 22–32 channel desks at 48 kHz / 256 samples.
- **Complete, honest AM2442 console routing:** Every routing switch, send, bus, pan/bal, mute, polarity flip, subgroup fader, and PFL/AFL monitor priority path works identically to the hardware specification in `docs/CONSOLES.md`.
- **Realistic electrical input behavior:** Generalized `+48V` phantom power requirement property (`requiresPhantom`) on sources, realistic dBu calibration across source types (`Dynamic Mic`, `Condenser Mic`, `Balanced/Unbalanced Line`, `Instrument`), and honest preamp gain/PAD/MIC-LINE headroom.
- **Imported multitrack playback:** Load and play real `WAV`, `FLAC`, and `MP3` audio stems from Tracks with sample-accurate play/pause/stop/seek/loop, clip positioning, and track gain/mute/solo.
- **Interactive output jack auditioning:** Single stereo hardware output fed by whichever console output jack(s) the user auditions via `Ctrl+Click`, `Ctrl+Double-Click`, or right-click context menu, with a slow pulsating visual glow on active output jack(s).
- **Transport bar final output & safety:** Final stereo output trim, compact stereo dBFS meter, honest clip indicator, and a toggleable `-0.5 dBFS` brickwall safety limiter with a `LIM` indicator in the transport digital display.
- **Audio Settings:** Automatic OS default output at startup plus an Audio Settings UI for output device selection, buffer size (`128 / 256 / 512 / 1024`), safety limiter toggle, and sample-rate / dropout telemetry.
- **Headless-first testability:** The entire DSP engine, routing truth tables, dBu/phantom physics, auditioning matrix, limiter, and zero-allocation checks compile and pass with `CONSOLE_UI=OFF` and no audio hardware attached.

### Non-Goals (Explicitly Deferred for Later Milestones)
- Channel 3-band EQ, 100 Hz HPF, 7-band Master GEQ, and 1-knob channel compressor (controls remain active on the UI and in snapshots; DSP stages are clean pass-throughs for now).
- The 16 Kessler-Vogt built-in FX DSP algorithms (the FX Send → FX Master → FX Return path runs as clean dry pass-through to verify routing/gain/mutes/AFL/assignments).
- Audible synthesis for the built-in "Night Session" demo tracks or live hardware microphone capture for "Live 1–10" (imported audio files are the audible source in this milestone; Night Session and simulated Live inputs remain silent on the audio path).
- Multi-output hardware routing (more than one stereo hardware output pair), recording/bounce-to-disk, or outboard rack DSP units.
- Preamp analog noise floor or tape/console crosstalk modeling (clean linear preamp + smooth soft-clip headroom protection only for now).

### Anti-Goals (Failure Modes to Prevent)
- Any audio click/zipper noise when dragging knobs/faders, toggling mutes/assignments, seeking, or wrapping loop boundaries.
- Any lock, mutex, `std::map` lookup, heap allocation, or disk read inside the real-time audio callback.
- Dishonest monitoring shortcuts (e.g., PFL/AFL interrupting `MAIN L/R` outputs, or a muted channel silencing pre-fader AUX or PFL).
- False clipping indicators (lighting CLIP when the limiter prevented clipping) or silent failures when switching audio devices or sample rates.
- Breaking existing AM2442 visual standards, layout millimeter geometry, or `check_desk` / `artwork` / `--workspace-shots` / `--verify` baselines.

---

## 3. Hard Constraints

1. **Real-Time Audio Thread Zero-Tolerance Rules (`AGENTS.md` Section 2):**
   - Zero heap allocations (`new`/`delete`/`malloc`/`free`, resizing vectors, `std::string`, allocating `std::function`) on the audio thread.
   - Zero mutexes, spinlocks, condition variables, file I/O, or logging on the audio thread.
   - Lock-free communication only (SPSC ring buffers and `std::atomic` values/snapshot pointers).
   - Mandatory parameter smoothing (de-zippering) on all continuous controls and short ramp/crossfade on mute/switch/seek/loop transitions.
   - FTZ/DAZ enabled at callback start; NaN/Inf sanitized before hardware output.
2. **Data-Driven Topology (`AGENTS.md` Section 3):** Never hardcode 22/24 channels or 4 auxes in `src/dsp/` or `src/audio/`. Compile the DSP routing graph dynamically from `Spec` + `Layout` so all presets (`12 / 16 / 22 / 24 / 32` inputs, `2–4` auxes, arbitrary mono/stereo splits via `F2`) work identically.
3. **Cross-Platform & Clean-Room Licensing (`AGENTS.md` Sections 5–6):**
   - Portable C++20 across Windows, macOS, Linux; zero warnings (`/W4`, `-Wall -Wextra -Wpedantic`).
   - All new third-party dependencies (`miniaudio`, `dr_libs`) are `MIT-0` / Public Domain, compatible with `GPL-3.0-or-later`, pinned by commit/version in `CMakeLists.txt`, and documented in `THIRD_PARTY_LICENSES.md` and `build/notices/` in the same change.
   - Every ConsoleLab source/header carries `// SPDX-License-Identifier: GPL-3.0-or-later`.

---

## 4. Approaches Considered

All approaches share `miniaudio` (`src/audio/`), `dr_libs` (`dr_wav`/`dr_flac`/`dr_mp3`), and a flat, lock-free compiled `src/dsp/` console engine. They differ in how multitrack audio feeds the real-time callback:

1. **Approach 1 — In-Memory Resampled PCM Buffers:** Decode imported stems into contiguous `float` buffers in RAM (resampled to device sample rate off-thread) and publish immutable snapshots to the audio thread. Maximum reliability and instant zero-glitch scrubbing/looping, at the cost of higher RAM on very long sessions (~1.1 GB for 24 mono 4-minute 48 kHz stems).
2. **Approach 2 — Full Disk-Streaming Ring Buffers Now:** Run a background disk-reader thread feeding per-track SPSC ring buffers (`1–2 s` ahead). Very low RAM for multi-hour recordings, but introduces significant seek/loop/clip-drag race complexity and disk-stall dropout risks while first proving the core engine.
3. **Approach 3 — In-Memory PCM Now behind a Stream-Ready `TrackReader` Interface *(Selected)*:** Implement Approach 1's decoded in-memory playback now behind a small, lock-free `TrackReader` boundary (`read(channel, frame, dst, count)`) with an explicit memory budget guard. This delivers rock-solid DAW-like reliability and instant scrubbing/looping immediately while keeping a clean seam to plug disk streaming underneath later without touching DSP, routing, or transport.

---

## 5. Detailed Design

### 5.1 Module Layout & Dependency Boundaries

```
src/
  core/    # Existing Spec, Layout, Session, SourceRegistry, PatchBay, silent simulate()
           # Extended with: generalized Properties::requiresPhantom, output socket IDs
  dsp/     # NEW — Pure, headless, zero-alloc C++20 real-time console engine (no OS/audio I/O, no Visage)
           #   - SpscQueue<T, N>, SmoothValue, DenormalGuard
           #   - ConsoleGraph (immutable compiled topology + param index map)
           #   - ConsoleEngine (processes sub-blocks, full AM2442 routing, audition mux,
           #                    final output trim, brickwall limiter, meter/clip/lim telemetry)
           #   - BrickwallLimiter (lookahead/true-peak transparent -0.5 dBFS limiter)
  audio/   # NEW — Audio I/O + multitrack decoding/playback (no Visage)
           #   - AudioBackend interface + MiniaudioBackend (WASAPI/CoreAudio/ALSA/Pulse/JACK)
           #   - AudioDecoder (dr_wav, dr_flac, dr_mp3 + linear/sinc resampling to device rate)
           #   - TrackAudio / TrackReader (immutable PCM buffers + stream-ready read interface)
           #   - AudioEngine (owns backend, transport clock, session/patch/graph snapshot swaps,
           #                  bridges UI commands <-> real-time callback)
  ui/      # Existing Visage app, extended with:
           #   - Output jack Ctrl+Click / Ctrl+Double-Click / right-click "Audition" menu + glow
           #   - Transport bar final output trim + stereo dBFS meter + sticky Clip LED + "LIM" lamp
           #   - Top-bar Audio Settings modal (device, buffer size, limiter toggle, rate/xruns)
           #   - Wiring Desk/Tracks/Stage state mutations -> AudioEngine and consuming live meters
tests/
  desk.cpp         # Existing headless tests (all preserved + extended for output socket IDs & requiresPhantom)
  audio_engine.cpp # NEW — Headless C++20 DSP & routing test suite (CONSOLE_UI=OFF, no audio hardware)
```

**Dependency acquisition (`CMakeLists.txt`):**
- Fetch pinned versions of **`miniaudio`** and **`dr_libs`** via `FetchContent` (with hash/commit pinning matching `nlohmann/json` and `visage`) and copy their licenses into `build/notices/` while updating `THIRD_PARTY_LICENSES.md`.
- `console_dsp` library links only `console_core` (100% headless, zero OS audio dependencies).
- `console_audio` library links `console_dsp` + `miniaudio` + `dr_libs` (compiles cleanly with `CONSOLE_UI=OFF` so headless audio/decoder tests run in CI without GPU/Visage).
- `ConsoleLab` executable links `console_audio` + `visage`.

---

### 5.2 Generalized `+48V` Phantom Property & Realistic Input Level Calibration

#### Generalized `+48V` Property (`src/core/stage.hpp`, `src/core/stage.cpp`, `src/ui/stage.cpp`)
- Add `bool requiresPhantom = false;` to `lab::Properties`.
- Preset defaults in `presets`:
  - Dynamic Mic: `Signal::Microphone`, `Connector::Xlr`, `balanced = true`, `condenser = false`, `requiresPhantom = false`, `dbu = -50.f`
  - Condenser Mic: `Signal::Microphone`, `Connector::Xlr`, `balanced = true`, `condenser = true`, `requiresPhantom = true`, `dbu = -36.f`
  - Balanced Line: `Signal::Line`, `Connector::Trs`, `balanced = true`, `condenser = false`, `requiresPhantom = false`, `dbu = +4.f`
  - Unbalanced Line: `Signal::Line`, `Connector::Ts`, `balanced = false`, `condenser = false`, `requiresPhantom = false`, `dbu = -8.f`
  - Instrument: `Signal::Instrument`, `Connector::Ts`, `balanced = false`, `condenser = false`, `requiresPhantom = false`, `dbu = -20.f`
- Selecting Condenser in the source properties popup sets `requiresPhantom = true` (and Dynamic sets `requiresPhantom = false`), and the source properties popup also exposes a dedicated **`+48V Required` (`Yes` / `No`)** toggle so any source (such as an active DI box or custom signal) can require phantom power independently of mic type.
- **Electrical gating rule (used by both `PatchBay::feeds()` and `ConsoleEngine`):**
  A source with `requiresPhantom == true` produces **exact silence (`0.0f`)** unless ALL four hold:
  1. Patched to the strip's `.xlr` socket,
  2. Strip's `MIC/LINE` switch is in `MIC` mode (`mic == true`),
  3. Source wiring is balanced XLR (`p.balanced && p.connector == Connector::Xlr`),
  4. Strip's `+48V` switch is ON (`phantom == true`).
- Update `mismatch()` messages in `src/core/stage.cpp` to reference `p.requiresPhantom` rather than hardcoding `p.condenser` only.

#### Realistic Source Level Calibration & Preamp Gain Staging
- **True analog voltage calibration (`0 dB VU = +4 dBu = -18 dBFS`, settled):**
  - The entire console uses one consistent physical voltage scale:
    - **`0 dB VU` (`+4 dBu` nominal operating level)** = **`-18 dBFS`** (`0.1259` linear) — right at the `-18` green mark on the AM2442's 12-segment desk meter.
    - **Analog headroom:** **`+18 dB`** above `0 VU`, placing the analog op-amp clip rail at **`+22 dBu` = `0 dBFS`** (`1.0` linear).
    - **Strip `SIG` LED calibration:** Green signal presence lights above `0.008` (`~ -42 dBFS` / `-20 dBu`), and red **CLIP** lights at **`-3 dBFS` (`+19 dBu`, `0.71` linear)** — 3 dB below the `+22 dBu` analog rail, matching `src/ui/paint.cpp:226` natively with zero special-casing.
  - **Preamp saturation:** Clean linear below `-3 dBFS` (`+19 dBu`, `0.71` linear); smooth analog `tanh` soft-saturation from `+19 dBu` (`0.71`) approaching the `+22 dBu` (`1.0` / `0 dBFS`) rail so overdriven preamps distort authentically (and stay distorted even when the channel fader is pulled down). Multiple channels summing onto buses (or pushing faders up to `+10 dB`) can still exceed `0 dBFS`, exercising the `-0.5 dBFS` Safety Limiter (`LIM`) or true digital `CLIP` when the limiter is bypassed.
- **True analog dual-scale `GAIN` knob (`MIC` vs `LINE`, settled):**
  - Matching a real analog desk's shared MIC/LINE preamp (where the LINE jack feeds a `-20 dB` resistive pad ahead of the same preamp):
    - **Source electrical offset:** Relative to the `+4 dBu` DAC/line reference, `sourceOffsetDb = p.dbu - 4.0f`.
      - `+4 dBu` Balanced Line (default playback): `0 dB` offset (a raw `-18 dBFS` stem enters at `+4 dBu` / `0 VU`; a loud mastered `-1 dBFS` track enters hot at `+21 dBu`, lighting red clip until trimmed down with LINE gain — just like plugging a full-volume laptop into a real analog console).
      - `-8 dBu` Unbalanced Line: `-12 dB`.
      - `-20 dBu` Instrument: `-24 dB`.
      - `-36 dBu` Condenser Mic (`+48V` required): `-40 dB`.
      - `-50 dBu` Dynamic Mic: `-54 dB`.
    - **`MIC` mode (`mic == true`):** `GAIN` spans **`0.0` to `+50.0 dB`** (`gain * 50.0f`).
      `totalDb = (p.dbu - 4.0f) + (gain * 50.0f) - (pad ? 20.0f : 0.0f)`
      - `-50 dBu` Dynamic Mic: reaches `0 dBu` (`-22 dBFS`) at max `+50 dB` gain (just like driving an SM58/SM7B on a real 50 dB mixer preamp; peaks hit green/amber `0 VU`).
      - `-36 dBu` Condenser Mic (`+48V` ON): reaches `+4 dBu` (`0 VU`) at `+40 dB` gain (`gain = 0.80`).
      - `+4 dBu` Balanced Line plugged into `MIC`: at factory default gain (`+20 dB`), enters at `+24 dBu` → immediately overdrives the preamp into soft-clip distortion and lights red `SIG` clip; engaging `PAD` (`-20 dB`) brings it right back down to `+4 dBu` (`0 VU`).
    - **`LINE` mode (`mic == false`):** `GAIN` spans **`-20.0` to `+30.0 dB`** (`gain * 50.0f - 20.0f`), placing **`0.0 dB` LINE unity at `gain = 0.40`** (right where `layout.cpp`'s factory defaults `0.37–0.53` sit, and allowing attenuation of hot line inputs down to `-20 dB`).
      `totalDb = (p.dbu - 4.0f) + (gain * 50.0f - 20.0f) - (pad ? 20.0f : 0.0f)`
      - `+4 dBu` Balanced Line into `LINE`: `0 dB` unity at `gain = 0.40`, trimmable down to `-20 dB` (`gain = 0.0`) and boostable to `+30 dB` (`gain = 1.0`).
      - `-8 dBu` Unbalanced Line into `LINE`: boost `+12 dB` to reach `+4 dBu` (`0 VU`).
      - `-20 dBu` Instrument into `LINE`: boost `+24 dB` to reach `+4 dBu` (`0 VU`).
      - `-50 dBu` Dynamic Mic into `LINE`: even at max `+30 dB` LINE gain only reaches `-20 dBu` (`24 dB` below `0 VU` — too quiet, demonstrating why mics require the XLR mic preamp).
  - **`readout()` mode-awareness (`src/core/console.cpp`):** Just like `BAL`/`PAN` adapts to `.mic`, `ch*.gain` readout displays `+0.0 dB .. +50.0 dB` in `MIC` mode and `-20.0 dB .. +30.0 dB` in `LINE` mode. Existing `layout.cpp` startup knob positions remain untouched.

---

### 5.3 Multitrack Decoding, Resampling & `TrackReader` (`src/audio/`)

- **Supported formats:** `WAV` (`dr_wav`: 8/16/24/32 PCM, 32f/64f), `FLAC` (`dr_flac`), and `MP3` (`dr_mp3`). Update the file browser and drop handler in `src/ui/workspace.cpp` to accept `.wav`, `.flac`, and `.mp3` (case-insensitive) and update the menu label from `"Import WAV files…"` to `"Import audio files…"`.
- **Background decode worker:**
  - Decodes imported audio files off the UI/audio thread on `Tracks::loadWaves()`.
  - Produces **both**:
    1. Existing `Envelope` peak overview bins per channel (for Tracks waveform rendering — identical visual behavior).
    2. An immutable `std::shared_ptr<DecodedAudio>` storing de-interleaved `float` PCM channels (`std::vector<std::vector<float>>`), original file path & native sample rate, and resampled PCM at the active device sample rate.
  - **Memory budget guard:** Enforce a configurable safety cap (builder call: e.g., `2 GB` total decoded PCM across loaded tracks) with a clear user-facing notice if exceeded, rather than crashing on OOM.
- **Stream-ready `TrackReader` boundary:**
  - The audio callback never touches `std::vector` resizing or `Session` directly.
  - Instead, each `AudioSessionSnapshot` holds pre-resolved clips referencing immutable `TrackReader` handles whose `read(unsigned channel, int64_t framePos, float* dst, size_t count)` method is strictly `noexcept`, allocation-free, and lock-free.
  - Today `TrackReader` reads directly from the in-memory resampled `DecodedAudio` buffer (zero disk latency, instant scrubbing/looping). Future disk streaming implements the same `read()` contract.
- **Sample-rate changes:** If the user switches to an output device with a different sample rate, a background job re-resamples loaded `DecodedAudio` buffers off-thread and atomically publishes a fresh `AudioSessionSnapshot`.
- **Sample-accurate Transport & De-Clicking:**
  - The audio thread owns the authoritative playhead in frames (`std::atomic<int64_t> playheadFrame`) and playing/paused/looping state (updated via lock-free transport commands from UI: `Play`, `Pause`, `Stop`, `Seek(seconds)`, `SetLoop(in, out, enabled)`).
  - On **play, pause, stop, seek, or loop wrap**, apply a short `5 ms` linear fade-out/fade-in (or crossfade across loop wrap) so there are **never** boundary clicks.
  - UI reads the atomic playhead frame (`frame / sampleRate`) in `Desk::tick()` to keep the transport clock, Tracks playhead, and auto-scroll synchronized with the actual audio heard. When no real audio tracks are loaded (e.g., Night Session demo), the existing wall-clock `Session::advance()` fallback keeps the silent demo timeline working seamlessly.

---

### 5.4 Real-Time DSP Console Engine (`src/dsp/`)

#### Compiled Immutable Graph & Lock-Free Updates
- **`ConsoleGraph`** is compiled from `Spec` + `Layout` off the audio thread:
  - Assigns each active control ID a dense integer `ParamIndex` (`0..N-1`) and pre-indexes per-strip, per-aux, per-subgroup, FX, return, GEQ, main, room, and phones parameter indices.
  - Pre-allocates all scratch buffers (`maxBlockSize`, processed in fixed internal sub-blocks of `64` samples for cache locality and consistent smoother step rates).
  - Topology changes (`F2`, hot-reload) build a new `ConsoleGraph` off-thread, seed its parameter values from current state, and publish it via an atomic slot/generation swap. Old graphs are retired to a lock-free/UI-drained trash list and destroyed off the audio thread.
- **UI → Audio communication:**
  - **Control changes:** Lock-free SPSC ring buffer of `{ uint32_t paramIndex; float value; }` (drained at start of each audio callback).
  - **Patch / Source-property / Session changes:** Immutable `PatchSnapshot` (array of per-strip resolved input descriptors: `{ trackIndex, channelIndex, gainScale, phantomBlocked, connected }` for `.xlr`, `.line`, `.right`) and `AudioSessionSnapshot` (track mute/solo/gain + clip start/length/reader pointers), rebuilt on the UI thread whenever tracks/cables/source properties change and swapped atomically into the audio thread.
  - **Audition selection, Final Output Volume, Safety Limiter toggle, Clip Reset:** Atomic fields / SPSC commands.
- **Parameter Smoothing (De-Zippering):**
  - Every continuous gain, fader, send, pan/bal, monitor knob, and final output volume uses a per-parameter smoother (`~10 ms` one-pole/linear ramp), and mute/assign/polarity/MIC-LINE switches use a fast `~5 ms` de-click ramp so toggling switches mid-signal never clicks.

#### Complete AM2442 Audio Signal Flow (Matching `docs/CONSOLES.md`)
Processed per sub-block (`64` samples) with FTZ/DAZ enabled:

1. **Source Reading & Source Cloud Metering:**
   - For each active imported track channel (`SourceId`), read the current sub-block from `TrackReader` applying track `gain` (`10^(gain/20)`), track `mute`, and track `solo` (mute wins over solo, matching `Session::peak()`).
   - Measure per-source peak magnitude into the telemetry snapshot so Source Cloud 5-lens LEDs reflect real pre-patch audio activity.
2. **Channel Strips (`0 .. strips.size()-1`):**
   - **Input Selection & Normalization:**
     - Select `.xlr` if `mic == true`, else `.line` (and on stereo strips with `mic == false`: if `.right` is patched, read `.right`, else normalize `R = L`; even a silent `.right` plug breaks normalization).
     - Apply `+48V` gating (`requiresPhantom` check) and realistic dBu offset + `GAIN` (`0..+50 dB`) + `PAD` (`-20 dB`).
     - Soft-clip headroom stage (`linear` up to `+12 dBFS`, smooth `tanh` ceiling at `+18 dBFS`).
     - Measure post-preamp peak → strip `SIG` LED (plus preamp clip flag if exceeding threshold).
   - **Deferred Stages (Clean Pass-Through):**
     - `100 Hz HPF`, `1-Knob Compressor` (`GR = 0`), `3-Band EQ` pass audio cleanly untouched in this milestone.
   - **Polarity:** Multiply by `-1.0f` when `.polarity` is active (reverses both legs on a stereo strip; real phase cancellation works audibly when summing!).
   - **Pre-Fader / Pre-Mute Tap (`preL, preR`):**
     - If `.pfl` is ON: add `(preL, preR)` to summed `PFL` stereo bus and mark `pflActive = true`.
     - For each AUX `a = 0 .. aux-1`: if `sends[a] == "pre"` or `ch.auxN.pre == 1`, add `0.5 * (preL + preR) * sendGain(ch.auxN)` to `auxBus[a]`.
   - **Mute & Fader (`postL, postR`):**
     - Multiply `(preL, preR)` by smoothed `mute ? 0 : taper(level)`.
     - For each AUX `a = 0 .. aux-1`: if post-fader (`sends[a] == "switch"` and `!ch.auxN.pre`), add `0.5 * (postL + postR) * sendGain(ch.auxN)` to `auxBus[a]`.
     - **FX Send (always post-fader):** Add `0.5 * (postL + postR) * sendGain(ch.fx)` to `fxBus`.
   - **Pan / Balance:**
     - Stereo strip in LINE mode (`strip.stereo && !mic`): balance law `L * clamp(2 - 2*pan)`, `R * clamp(2*pan)`.
     - Mono strip or stereo strip in MIC mode: constant-power pan law `cos(pan * pi/2)` / `sin(pan * pi/2)` applied to mono signal.
   - **Bus Assignment:**
     - If `.main` ON: add to `mainBus`.
     - For each subgroup `g` (`subA`, `subB`): if `.sub<g>` ON: add to `subBus[g]`.
3. **FX Bus & FX Return (Option B — Clean Dry Pass-Through):**
   - Apply smoothed `fx.mute ? 0 : sendGain(fx.level)` to `fxBus`.
   - If `fx.afl` ON: add `(fxBus, fxBus)` to `aflBus`.
   - Clean dry pass-through into stereo FX Return (`retL = retR = fxBus`), scaled by smoothed `return.mute ? 0 : taper(return.level)`.
   - If `return.afl` ON: add `(retL, retR)` to `aflBus`.
   - Route `(retL, retR)` to `mainBus` if `return.main`, and to `subBus[g]` if `return.sub<g>` (entering *before* subgroup faders/mutes).
   - For each AUX `a = 0 .. aux-1`: add `0.5 * (retL + retR) * sendGain(return.auxN)` to `auxBus[a]` (never feeds FX back).
4. **Subgroups (`subA` = SUB 1-2, `subB` = SUB 3-4):**
   - Apply shared `sub.mute` and independent smoothed `taper(sub.left.level)` on L and `taper(sub.right.level)` on R.
   - If `sub.afl` ON: add `(subL, subR)` to `aflBus` (even when unassigned from MAIN).
   - If `sub.main` ON: add `(subL, subR)` to `mainBus`.
5. **AUX Masters (`aux1 .. auxN`):**
   - Apply smoothed `auxN.mute ? 0 : sendGain(auxN.level)`.
   - If `auxN.afl` ON: add `(auxN, auxN)` to `aflBus`.
6. **MAIN L/R Master (7-Band GEQ is Pass-Through for Now):**
   - Apply smoothed `main.mute ? 0 : taper(main.level)` to `mainBus`.
   - If `main.afl` ON: add `(mainL, mainR)` to `aflBus`.
7. **Monitor Matrix (`PFL > AFL > MAIN`):**
   - `monitor = pflActive ? pflBus : aflActive ? aflBus : mainBus`.
   - Feed shared desk stereo L/R meter peaks (`L`, `R`) + `PFL`/`AFL` indicators from `monitor` (unaffected by room/phones local controls).
   - **Control Room (`roomL, roomR`):** start from `monitor`, apply `room.mono` (`(L+R)/2` to both), `room.dim` (`-20 dB`), `room.mute` (`0`), and smoothed `monitorGain(room)`.
   - **Phones (`phonesL, phonesR`):** start from `monitor`, apply `phones.mono`, and smoothed `monitorGain(phones)`.
8. **Output Audition Multiplexer → Final Output Trim → Safety Limiter → Hardware Stereo Output:**
   - Select stereo audition feed `(audL, audR)` based on active `AuditionTarget` (see Section 5.5).
   - Apply smoothed **Transport Bar Final Output Volume** (`0.0..1.0` mapped `-∞` to `+18 dB`, default unity `0 dB`).
   - **Safety Limiter (when enabled):** Transparent brickwall limiter with `-0.5 dBFS` ceiling (`~0.944` linear) and short lookahead (`~1.5–2 ms`, fixed pre-allocated ring buffer, zero allocation). Reports `limitingActive` flag whenever gain reduction exceeds a tiny threshold (e.g. `> 0.1 dB`) so the transport display lights **`LIM`**.
   - **Final Output Metering & Actual Clip Detection:**
     - Measure final output stereo peak levels `(outPeakL, outPeakR)` in linear / dBFS for the transport bar meter.
     - **Honest Clip Detection:** Latch `outputClipped = true` only if the final signal actually reaches or exceeds `1.0f` (`≥ 0 dBFS`) (e.g., when limiter is OFF and signal clips, or if an extreme transient still reaches `≥ 0 dBFS`). Sanitize NaN/Inf and hard-clamp `[-1.0f, +1.0f]` as final safety guard to the OS audio buffer.

---

### 5.5 Output Jack Auditioning & Visual Feedback

#### Stable Output Socket IDs (`src/core/layout.cpp`)
Assign explicit, stable IDs to every output socket in `compose()` (currently only `phones.jack` has an ID):
- `main.l`, `main.r` (MAIN L / MAIN R XLR outputs)
- `room.l`, `room.r` (C / ROOM L / C / ROOM R TRS outputs)
- `subA.l`, `subA.r` (SUB 1 L / SUB 2 R TRS outputs)
- `subB.l`, `subB.r` (SUB 3 L / SUB 4 R TRS outputs)
- `aux1.out` .. `aux4.out` (AUX 1..N TRS outputs)
- `fx.out` (FX TRS output)
- `phones.jack` (existing stereo PHONES TRS output)

*(Note: verify `PatchBay::validInput()` in `src/core/stage.cpp` continues to reject all output sockets because it requires `input.starts_with("ch")` — existing test `Reject output` continues to pass.)*

#### Audition Target & Gestures
```cpp
enum class AuditionBus { None, Main, Room, Phones, SubA, SubB, Aux1, Aux2, Aux3, Aux4, Fx };
enum class AuditionLegs { Stereo, LeftOnly, RightOnly }; // LeftOnly/RightOnly play dual-mono (L=R)
struct AuditionTarget { AuditionBus bus = AuditionBus::Main; AuditionLegs legs = AuditionLegs::Stereo; };
```
- **Startup default:** `{ AuditionBus::Main, AuditionLegs::Stereo }` (`MAIN L` and `MAIN R` both glowing).
- **`Ctrl+Click` on an output jack** (Cmd+Click on macOS via `isMainModifier()`):
  - Stereo output jack (`MAIN L/R`, `C/ROOM L/R`, `SUB 1-2`, `SUB 3-4`): selects that stereo pair (`Stereo`). If that exact stereo pair is already active, toggles audition OFF (`None`).
  - `PHONES` jack: selects stereo `Phones` (or toggles OFF if already active).
  - Mono jack (`AUX 1..4`, `FX`): selects that mono bus, played **dual-mono** (centered in both speakers), or toggles OFF if already active.
- **`Ctrl+Double-Click` on a stereo output jack** (`MAIN L/R`, `C/ROOM L/R`, `SUB 1-2`, `SUB 3-4`):
  - Selects **only the clicked leg** (`LeftOnly` or `RightOnly`), played **dual-mono** (centered equally in both L and R speakers).
  - Not applicable to `PHONES` (single stereo jack) or mono `AUX`/`FX` jacks.
- **Right-click context menu on any output jack:**
  - Stereo pair jack (e.g. right-clicking `MAIN L`):
    - `Audition MAIN L/R (Stereo)`
    - `Audition MAIN L (Mono)`
    - `Audition MAIN R (Mono)`
    - `Stop Auditioning` (shown/enabled when auditioning is active)
  - `PHONES` or mono jack (`AUX 1`, `FX`):
    - `Audition PHONES` / `Audition AUX 1`
    - `Stop Auditioning`
- **Slow Pulsating Glow (`src/ui/paint.cpp`):**
  - Render a smooth, slow sinusoidal glowing ring (`~0.5–0.7 Hz` breathing cycle, e.g., warm cyan/amber halo matching the desk aesthetic, computed in millimeter socket coordinates) around whichever output socket(s) are currently auditioned:
    - Both jacks glow for stereo pairs (`MAIN L` + `MAIN R`, `SUB 1 L` + `SUB 2 R`, etc.).
    - Only the single clicked jack glows when `LeftOnly` or `RightOnly` is active.
    - `phones.jack` glows when `Phones` is auditioned; mono jack glows for `AUX`/`FX`.
- **Reconciliation on topology change (`F2`):** If the user reduces AUX count from 4 to 2 while auditioning `AUX 4`, fall back cleanly to `MAIN L/R`.

---

### 5.6 Transport Bar Final Output, dBFS Meter, Clip LED & `LIM` Indicator

In `src/ui/workspace.cpp` (`Shell::draw` and `Draw::display`):
- **Digital Display (`Draw::display`):**
  - Add a crisp **`LIM`** indicator inside the smoked-glass status bar (alongside play/loop indicators).
  - When the safety limiter is enabled and actively reducing gain (`limitingActive`, with a brief ~150 ms visual hold so fast transient catches remain readable), **`LIM`** lights up brightly (amber/gold glow). When enabled & idle, it stays softly dimmed; when bypassed/OFF, it is dark/unlit.
- **Transport Bar Final Output Module (in full transport bar; compact meter/clip preserved cleanly when space permits):**
  - **Final Output Volume slider/knob:** Controls post-audition speaker output level (`-∞` to `+18 dB`, double-click resets to `0.0 dB` unity; default `0.0 dB`) so monitoring single `-18 dBFS` (`0 VU`) raw stems stays comfortable without touching console gain staging.
  - **Compact Stereo dBFS Meter (`L` / `R`):** Smooth ballistics bar meter calibrated from `-60 dBFS` to `0 dBFS` (green `< -12 dBFS`, amber `-12..-3 dBFS`, red `> -3 dBFS`).
  - **Sticky Red Clip Indicator (`CLIP`):** Lights red only when actual output clipping occurs (`≥ 0 dBFS`). Stays latched until the user clicks the clip LED (or clicks "Clear Clip" in the right-click menu).
  - **Right-click Context Menu on the Transport Output / Meter area:**
    - `Safety Limiter (-0.5 dBFS)` — checkmark toggle ON/OFF
    - `Clear Clip Indicator`
    - `Reset Output Volume (0 dB)`
    - `Audio Settings…` — opens the Audio Settings dialog directly.

---

### 5.7 Audio Settings UI (`src/ui/desk.cpp` / `src/ui/workspace.cpp`)

- Accessible via top title bar (**Edit → Audio Settings…** or a dedicated **Audio** menu entry — builder call on exact menu placement, also reachable from the transport output right-click menu).
- Uses the same clean dark modal style as `F2` Console Setup (`Desk::overlays`):
  - **Output Device picker:** Lists enumerated playback devices from `miniaudio` (with `"System Default"` at top + active device name). Switching device cleanly restarts the stream with short fade-out/in, preserving playhead and console state.
  - **Buffer Size selector:** `128`, `256` (default), `512`, `1024` samples.
  - **Safety Limiter (`-0.5 dBFS`) toggle:** ON (default) / OFF — synced with the transport bar right-click toggle.
  - **Live Status Readout:** Active sample rate (e.g., `48000 Hz`), effective latency (ms), stream state (`Running` / `Stopped` / error message), and audio callback underrun (xrun) counter with reset.
- **Device resilience:** If opening the preferred device fails or a USB interface disconnects, display a non-blocking status flash and allow one-click fallback/reconnect to System Default without crashing or hanging the UI.

---

### 5.8 Metering & Backward Compatibility with Silent Tests / Captures

- **When real imported audio tracks are active (`!session.demo`):**
  - The audio engine publishes a lock-free `AudioTelemetry` snapshot every block containing:
    - Per-source peaks (`SourceLevels`) → drives Source Cloud 5-lens LEDs.
    - Per-strip `sig` (and clip), bus `sig/l/r`, shared monitor `L/R`, `listening` (PFL), `afl`, `room`, `phones` peaks → populates `Snapshot` for `Paint::draw()`.
    - Final output `dBFS` peaks (`L/R`), `limitingActive`, `outputClipped`, `playheadFrame`, `xrunCount`.
  - Visual LED attack/release smoothing in `Paint::draw()` continues to work identically on top of these real peaks.
- **When in Night Session demo mode (`session.demo == true`) or headless/capture modes (`--capture`, `--capture-4k`, `--verify`, `--workspace-shots`):**
  - Existing deterministic `simulate()` remains untouched and continues to drive visual demos, artwork captures, and all existing assertions in `tests/desk.cpp` without opening an audio device during automated headless capture runs.
- **Visual Reference Baselines & Phone Review Captures (settled call):**
  - Hardware-only `--capture` / `--capture-4k` (`workspace == false`) suppresses the workspace output-jack audition glow so bare hardware art references remain pure and unchanged.
  - Intentional workspace UI additions (transport bar output volume + dBFS meter + `CLIP` + `LIM`, `+48V Required` in Source Properties, active `MAIN L/R` audition glow, `"Import audio files…"` menu text) will be treated as intentional standard revisions per `AGENTS.md`: update affected workspace checks and `docs/reference/` captures together and document what changed.
  - Upload full-screen and zoomed-in native verification screenshots to the user's Google Drive folder **[ConsoleLab Screenshots](https://drive.google.com/drive/folders/1k7IqTJbtf1GyQcQCYdKFI6XGwAjnub0k)** (ID: `1k7IqTJbtf1GyQcQCYdKFI6XGwAjnub0k`) for mobile review.

---

### 5.9 Verification Strategy

1. **New Headless Audio/DSP Test Suite (`tests/audio_engine.cpp`, runs under `CONSOLE_UI=OFF`):**
   - **Zero-allocation check:** Custom global `operator new` guard active during `ConsoleEngine::process()` confirming zero heap allocations per audio callback.
   - **Routing truth table (real PCM sine/impulse blocks):** Verify every invariant in `docs/CONSOLES.md`:
     - Pre/Post AUX sends under channel mute & fader down.
     - Polarity flip (`180°`) produces exact sample cancellation when summing two identical channels.
     - Stereo L-to-R normalization and silent right-plug breaking normalization.
     - Split stereo Subgroup left/right independent faders, mute, MAIN assign, and AFL independent of MAIN.
     - Clean dry FX Send → FX Master → FX Return → MAIN / SUB / AUX without feedback into FX.
     - `PFL > AFL > MAIN` priority matrix; `PFL`/`AFL` never alter `MAIN L/R` output.
     - `C/ROOM` `MUTE`, `DIM` (`-20 dB`), `MONO`, and independent `PHONES MONO`.
   - **Generalized `+48V` & Realistic dBu Calibration:**
     - Source with `requiresPhantom = true` is strictly silent unless patched to balanced XLR + MIC + `+48V` ON (tested for both condenser mic and non-mic custom device like active DI).
     - Verify exact gain offsets for `-50 dBu` Dynamic Mic, `-36 dBu` Condenser, `-20 dBu` Instrument, `-8 dBu` Unbalanced Line, `+4 dBu` Balanced Line into MIC vs LINE, and `-20 dB` PAD.
   - **Output Auditioning Matrix:** Stereo pairs, `LeftOnly`/`RightOnly` dual-mono, mono `AUX`/`FX` dual-mono, `PHONES` stereo, `None` silence, and fallback when AUX count shrinks.
   - **Brickwall Limiter & Honest Clipping:**
     - Limiter ON + hot `+6 dB` sine → output stays `≤ -0.5 dBFS`, `limitingActive == true`, `outputClipped == false`.
     - Limiter OFF + hot `+6 dB` sine → output hits `0 dBFS`, `limitingActive == false`, `outputClipped == true`.
   - **De-zippering & Loop-wrap smoothness:** Verify rapid fader/mute changes and loop wraps have bounded max sample-to-sample delta (no step clicks).
   - **Decoder & Resampler:** Verify WAV/FLAC/MP3 decoding (in-memory generated test buffers) and sample-rate conversion accuracy.
   - **Topology hot-swap & 32-channel performance benchmark:** Verify switching `12 ↔ 32` strips / `2 ↔ 4` auxes mid-stream without glitches, and measure CPU time for a 32-strip / 4-aux / 48 kHz / 256-sample block (target `< 20%` single-core budget).
2. **Existing Verification Preserved:**
   - `check_desk` and `artwork` tests pass with zero regressions (updated only to cover new output socket IDs and `requiresPhantom`).
   - Native `--workspace-shots`, `--verify`, and manual real-time playback testing with real multitrack WAV/FLAC/MP3 stems.

---

## 6. Left to the Builder

The following implementation details are intentionally left to the engineering plan and builder:
- Exact SPSC ring buffer capacities, sub-block size (`64` vs `128`), and smoothing time constants (`5–15 ms` range).
- Choice of resampler algorithm (e.g., `miniaudio`'s built-in `ma_resampler` linear/sinc resampler vs. custom cubic/sinc) — using `miniaudio`'s built-in `ma_resampler` avoids adding extra dependencies.
- Exact lookahead length (`1.5–2 ms`) and release curve of the `-0.5 dBFS` brickwall limiter.
- Exact visual styling/pixel dimensions of the transport bar final output module, `LIM` glyph, Audio Settings modal, and pulsating jack glow ring within the existing AM2442 visual language.
- Exact menu placement of `"Audio Settings…"` in the top title bar (`Edit` menu vs. dedicated `Audio` menu).
