# ConsoleLab handoff

Updated 2026-12-17 · Audio Engine baseline on branch `feat/audio-engine` (branched from `test_audio_engine` @ `bd5e888`)

## Start here

Continue on **`feat/audio-engine`** (or merge into `main` once satisfied). Run `git status -sb` and `git worktree list` before editing.

The AM2442 is a native C++20 mixing console simulator with a **lock-free, real-time audio engine** (`miniaudio` `0.11.26` + optional **Windows Steinberg GPLv3 ASIO** driver support via `CONSOLE_ASIO=ON`) for imported multitrack **WAV, FLAC, and MP3** playback. Imported stems appear in the Source Cloud, patch via virtual cables into the desk, and flow through full AM2442 analog routing (`0 dB VU = +4 dBu = -18 dBFS`, `+22 dBu = 0 dBFS` rail, dual-scale `MIC` `0..+72 dB` / `LINE` `-20..+52 dB` gain, analog VU master meter `+15..-48 dB VU`, generalized `+48V` phantom gating, pre/post AUX, dry FX send/return, split stereo Subgroups, MAIN, `PFL > AFL > MAIN` monitor priority, and Control Room/Phones). Channel EQ, 7-band GEQ, 100 Hz HPF, 1-knob compressor, and the 16 FX algorithms are clean pass-throughs for now. The Night Session demo and simulated Live 1–10 inputs remain envelope-only on the silent fallback path until audio files are imported.

Read [repository rules](AGENTS.md), [Studio guide](docs/STUDIO.md), [Architecture](docs/ARCHITECTURE.md), the [Audio Engine Design Spec](docs/superpowers/specs/2026-12-17-audio-engine-design.md), and the [ASIO, Transport & Import Design Spec](docs/superpowers/specs/2026-12-17-asio-transport-import-design.md). Native reference captures live in [docs/reference/](docs/reference/).

## Run and verify

On Windows with Git, CMake 3.24+, Ninja and the x64 Visual Studio C++ toolchain, run from the worktree root:

```powershell
.\run.cmd --build-only
ctest --test-dir build --output-on-failure
.\build\ConsoleLab.exe
```

Headless core + DSP + audio tests (no GPU, window, or audio hardware required):

```powershell
cmake -S . -B build-core -G Ninja -DCONSOLE_UI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --parallel 4
ctest --test-dir build-core --output-on-failure
```

Native UI checks & captures (uses fresh output folders, never opens an OS audio device):

```powershell
Start-Process ./build/ConsoleLab.exe -ArgumentList '--workspace-shots','build/workspace' -Wait
Get-Content build/workspace/workspace-checks.txt
Start-Process ./build/ConsoleLab.exe -ArgumentList '--capture','build/shots' -Wait
Start-Process ./build/ConsoleLab.exe -ArgumentList '--verify','build/perf' -Wait
Get-Content build/perf/checks.txt
```

## Quick classroom & audio check

1. Open **Tracks (`F3`)** and drag-and-drop **WAV / FLAC / MP3** files from Explorer directly onto the timeline (Studio One-style live vertical drop guide, ghost clip, and exact timestamp placement), or click **+ Import** / press **`Ctrl+I`** (`File → Import audio files…`) to open the native OS multi-file picker. Patch a stem from the Source Cloud into a channel `LINE` jack (with `MIC` released) and press **Space** to hear real-time playback through `MAIN L/R` (pulsing cyan glow by default).
2. **`Ctrl+Click`** any output jack (`MAIN`, `SUB 1-2`, `SUB 3-4`, `C/ROOM`, `AUX 1–4`, `FX`, `PHONES`) to audition it; **`Ctrl+Double-Click`** any stereo output jack to audition just that side (dual-mono); **right-click** any output jack for the **Output Audition** menu.
3. Audition **`C / ROOM`** or **`PHONES`** and press a strip's **`PFL`** or bus **`AFL`** to verify solo priority (`PFL > AFL > MAIN`) while `MAIN L/R` stays uninterrupted.
4. Right-click single or multi-selected sources (in either **Source Cloud** or **Tracks**) to batch-edit **`Source properties…`** (`+48V phantom power`, presets `-50 dBu` Dynamic Mic / `-36 dBu` Condenser / `-20 dBu` Instrument / `-8 dBu` or `+4 dBu` Line, connector, icon, nominal dBu). Verify `+48V` gating on XLR + `MIC`, dual-scale `GAIN` (`MIC` `0..+72 dB`, `LINE` `-20..+52 dB`), and analog VU master meter (`+15..-48 dB VU`, `0 dB VU = -18 dBFS`, `+15` red).
5. In **Tracks (`F3`)**, test **`ON`** (`Alt+Click` = **Solo On**), **`Tracks ▾`** macro menu (`All Tracks On`, `All Tracks Off`, `Selected On (Others Off)`, `Solo On Primary`, `Select All`), **`Snap`** / **`Follow`** toggles, Source Cloud icons + connector/`48V` badges + live track meters, vertical drag-to-reorder (preserving cables and properties), multi-select (`Click`/`Ctrl+Click`/`Shift+Click`/`Ctrl+A`), and non-destructive clip trim/move/duplicate/delete.
6. Click the lower-right **`OPTIONS`** tab on the console board and choose **`Inherit source names`** to copy patched source names onto 2-line (`2 × 12 char`) scribble strips with smart FOH Sharpie abbreviation and stereo-pair merging.
7. Inspect the unified **Transport Bar** smoked-glass display (clock, `LIM`, continuous stereo `dBFS` loudness meter without `dBFS` text, sticky `CLIP` LED, and `Sample Rate · Driver · Auditioned Output` underneath; mini mode retains a half-size continuous meter). Click the **Speaker button** (or right-click the meter) to open the **Output Volume popover** (`-∞..+18 dB`, double-click `0.0 dB`, Safety Limiter toggle, Clear Clip, `Audio Settings…`).
8. Open **Edit → Audio settings…** for the single-column **Audio Settings** modal: switch **Audio Driver** (`WASAPI` / `ASIO` on Windows), **Audio Device**, **Output channels** (stereo hardware pair), **Input channels**, **Buffer size** (with ms latency), **Sample rate** (`44.1 / 48 / 88.2 / 96 kHz`), **Show Control Panel** (ASIO), and **Test Audio** (`Play` / `Stop` calibrated `-18 dBFS` 1 kHz tone).

## Where to change things

| Area | Entry points |
|---|---|
| Physical layout, audition helpers & calibration | [Console definition](docs/CONSOLES.md), `src/core/console.cpp`, `src/core/layout.cpp`, `src/core/stage.cpp` |
| Lock-free real-time DSP engine & limiter | `src/dsp/rt_primitives.hpp`, `src/dsp/limiter.cpp`, `src/dsp/console_graph.cpp`, `src/dsp/console_engine.cpp` |
| Audio I/O, ASIO, WAV/FLAC/MP3 decode & orchestration | `src/audio/audio_decoder.cpp`, `src/audio/miniaudio_backend.cpp`, `src/audio/asio_backend.cpp`, `src/audio/asio_formats.hpp`, `src/audio/audio_engine.cpp` |
| OS platform shims (Windows ASIO, COM STA, native file picker) | `src/platform/platform.hpp`, `src/platform/windows/asio_backend_win.cpp`, `src/platform/windows/platform_win.cpp`, `src/platform/posix/platform_posix.cpp` |
| Workspace, auditioning, Audio Settings modal & cables | `src/ui/desk.cpp`, `src/ui/stage.cpp`, `src/ui/patch.cpp`, `src/ui/paint.cpp` |
| Unified transport meter/popover & Studio One Tracks drop | `src/ui/workspace.cpp`, `tools/dragdrop.patch` |
| Headless & DSP tests | `tests/desk.cpp`, `tests/audio_engine.cpp`, `tests/artwork.cmake` |

## Last verification and open work

- **Windows x64 MSVC 2022 (`/W4`, 0 warnings):**
  - `build-core` (`CONSOLE_UI=OFF`): **3/3 CTests PASS** (`desk`, `artwork`, `audio_engine`), zero audio-thread allocations (`ScopedNoAlloc`), 32-strip / 4-aux / 48 kHz / 256-sample average DSP block time **`~0.24–0.36 ms`**.
  - `build` (`CONSOLE_UI=ON`): **3/3 CTests PASS**, **`--workspace-shots` 177/177 PASS** (`~83.4 FPS` workspace with 11 cables, `~194.4 FPS` tracks with dual-layer Peak+RMS waveforms & vertical waveform zoom), **`--verify` 37/37 PASS** (`67.8 FPS` meter / `70.9 FPS` drag on default 22-in desk; `59.5 FPS` meter / `54.0 FPS` drag on 32-mono stress case), **`--capture` 31/31 bare hardware views clean** (audition glow suppressed when `workspace == false`).
- **Open / Future work (see [docs/ROADMAP.md](docs/ROADMAP.md) for the full 7-milestone roadmap):**
  - **M1:** `.consolelab` session saving, portable audio bundles, and one-click `.zip` session export/import.
  - **M2:** Audio engine & UI/GPU optimization and hardening (`>=60 FPS` on 32-strip stress case, soak tests, cross-platform validation).
  - **M3:** Built-in AM2442 DSP (100 Hz HPF, 3-band EQ, 7-band GEQ, 1-knob compressor w/ GR LED, all 16 Kessler-Vogt FX algorithms).
  - **M4:** Reusable multi-console architecture (`2+` additional mixer families, `3+` active mixers in workspace).
  - **M5:** Outboard 19" racks & stage boxes (Kessler-Vogt rack FX, AAFx DD22, AAFx EQ312, Cranial A-DI 500, Cranial P-DI 500, Everest 16-102, Everest 102).
  - **M6:** Universal Undo/Redo across every reversible user action.
  - **M7:** Public Alpha release (Windows x64 installer + portable zip, sample teaching sessions, clean-room/license audit).
