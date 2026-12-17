# ConsoleLab handoff

Updated 2026-12-17 · Audio Engine baseline on branch `feat/audio-engine` (branched from `test_audio_engine` @ `bd5e888`)

## Start here

Continue on **`feat/audio-engine`** (or merge into `main` once satisfied). Run `git status -sb` and `git worktree list` before editing.

The AM2442 is a native C++20 mixing console simulator with a **lock-free, real-time audio engine** (`miniaudio` `0.11.26`) for imported multitrack **WAV, FLAC, and MP3** playback. Imported stems appear in the Source Cloud, patch via virtual cables into the desk, and flow through full AM2442 analog routing (`0 dB VU = +4 dBu = -18 dBFS`, `+22 dBu = 0 dBFS` rail, dual-scale `MIC`/`LINE` gain, generalized `+48V` phantom gating, pre/post AUX, dry FX send/return, split stereo Subgroups, MAIN, `PFL > AFL > MAIN` monitor priority, and Control Room/Phones). Channel EQ, 7-band GEQ, 100 Hz HPF, 1-knob compressor, and the 16 FX algorithms are clean pass-throughs for now. The Night Session demo and simulated Live 1–10 inputs remain envelope-only on the silent fallback path until audio files are imported.

Read [repository rules](AGENTS.md), [Studio guide](docs/STUDIO.md), [Architecture](docs/ARCHITECTURE.md), and the [Audio Engine Design Spec](docs/superpowers/specs/2026-12-17-audio-engine-design.md). Native reference captures live in [docs/reference/](docs/reference/).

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

1. Open **Tracks (`F3`)** and drop or import **WAV / FLAC / MP3** stems (`Ctrl+I`). Patch a stem from the Source Cloud into a channel `LINE` jack (with `MIC` released) and press **Space** to hear real-time playback through `MAIN L/R` (pulsing cyan glow by default).
2. **`Ctrl+Click`** any output jack (`MAIN`, `SUB 1-2`, `SUB 3-4`, `C/ROOM`, `AUX 1–4`, `FX`, `PHONES`) to audition it; **`Ctrl+Double-Click`** any stereo output jack to audition just that side (dual-mono); **right-click** any output jack for the **Output Audition** menu.
3. Audition **`C / ROOM`** or **`PHONES`** and press a strip's **`PFL`** or bus **`AFL`** to verify solo priority (`PFL > AFL > MAIN`) while `MAIN L/R` stays uninterrupted.
4. Right-click a source to toggle **`+48V phantom power`** (`Required`) or switch presets (`-50 dBu` Dynamic Mic, `-36 dBu` Condenser, `-20 dBu` Instrument, `-8 dBu` / `+4 dBu` Line) and verify `+48V` gating on XLR + `MIC` and dual-scale `GAIN` (`MIC` `0..+50 dB`, `LINE` `-20..+30 dB`).
5. Adjust the **Transport Bar `OUT`** slider (`-∞..+18 dB`, double-click `0 dB`), watch the stereo **`dBFS`** meter and **`LIM`** indicator in the digital display, and right-click the output block (or open **Edit → Audio settings…**) to toggle the `-0.5 dBFS` Safety Limiter, clear `CLIP`, switch output devices, or change buffer size (`128/256/512/1024`).

## Where to change things

| Area | Entry points |
|---|---|
| Physical layout, audition helpers & calibration | [Console definition](docs/CONSOLES.md), `src/core/console.cpp`, `src/core/layout.cpp`, `src/core/stage.cpp` |
| Lock-free real-time DSP engine & limiter | `src/dsp/rt_primitives.hpp`, `src/dsp/limiter.cpp`, `src/dsp/console_graph.cpp`, `src/dsp/console_engine.cpp` |
| Audio I/O, WAV/FLAC/MP3 decode & orchestration | `src/audio/audio_decoder.cpp`, `src/audio/miniaudio_backend.cpp`, `src/audio/audio_engine.cpp` |
| Workspace, auditioning, options & cables | `src/ui/desk.cpp`, `src/ui/stage.cpp`, `src/ui/patch.cpp`, `src/ui/paint.cpp` |
| Transport dBFS/LIM output & Tracks window | `src/ui/workspace.cpp` |
| Headless & DSP tests | `tests/desk.cpp`, `tests/audio_engine.cpp`, `tests/artwork.cmake` |

## Last verification and open work

- **Windows x64 MSVC 2022 (`/W4`, 0 warnings):**
  - `build-core` (`CONSOLE_UI=OFF`): **3/3 CTests PASS** (`desk`, `artwork`, `audio_engine`), zero audio-thread allocations (`ScopedNoAlloc`), 32-strip / 4-aux / 48 kHz / 256-sample average DSP block time **`~0.24 ms`** (`~4.5%` of the `5.33 ms` callback budget).
  - `build` (`CONSOLE_UI=ON`): **3/3 CTests PASS**, **`--workspace-shots` 134/134 PASS** (`~85 FPS` workspace, `~328 FPS` tracks), **`--verify` 37/37 PASS** (`67.7 FPS` meter / `69.9 FPS` drag on default 22-in desk; `58.4 FPS` meter / `54.0 FPS` drag on 32-mono stress case), **`--capture` 31/31 bare hardware views clean** (audition glow suppressed when `workspace == false`).
- **Open / Future work:**
  - Channel 3-band EQ, 100 Hz HPF, 7-band Master GEQ, 1-knob compressor, and 16 Kessler-Vogt FX DSP algorithms.
  - Project save/load (`.consolelab`), device presets, undo/redo, live hardware mic capture, and optional disk streaming behind `TrackReader`.
  - macOS (`CoreAudio`), Linux (`ALSA`/`PulseAudio`/`PipeWire`), integrated GPUs, and screen-sharing verification.
