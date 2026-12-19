# ConsoleLab handoff

Updated 2026-12-19 · Milestone 3 implemented · Next up is Milestone 4, reusable multi-console architecture.

Work directly on `main`. During development, keep compatibility checks manual. A disconnected output pauses the desk and Tracks at their shared playhead. Press Play to choose a device in Audio Settings, then press Play again to resume. See [device recovery](docs/STUDIO.md#if-the-audio-interface-disconnects) and [audio thread boundaries](docs/ARCHITECTURE.md#audio-thread-and-resampling).

[Portable sessions](docs/STUDIO.md#portable-sessions-and-file-associations) are in the [File menu](docs/reference/file-menu.png). Collect Audio saves a separate folder. Export produces a single ZIP and Import opens a new editable copy beside it. These operations preserve the original media. The title bar, app and `.clsession` icons use the orange rails from the desk. Windows and Linux registration helpers are opt-in. The macOS build now produces `ConsoleLab.app`.

## Start here

Run `git status -sb` and `git worktree list` before editing.

The AM2442 is a native C++20 mixing console simulator with a **lock-free, real-time audio engine** (`miniaudio` `0.11.26` + optional **Windows Steinberg GPLv3 ASIO** driver support via `CONSOLE_ASIO=ON`) for imported multitrack **WAV, FLAC, and MP3** playback, plus schema-versioned **`.clsession` session saving/loading**, a persistent **File → Open recent** menu, **Missing Audio Files** relink/offline recovery, and a **clean empty default startup board** (0 tracks, 0 simulated live inputs, all faders & AUX/FX masters at `0 dB` unity, all routing switches OFF). Imported stems appear in the Source Cloud, patch via virtual cables into the desk, and flow through full AM2442 analog routing (`0 dB VU = +4 dBu = -18 dBFS`, `+22 dBu = 0 dBFS` rail, dual-scale `MIC` `0..+72 dB` / `LINE` `-20..+52 dB` gain, analog VU master meter `+15..-48 dB VU`, generalized `+48V` phantom gating, pre/post AUX, dry FX send and stereo wet return, split stereo Subgroups, MAIN, `PFL > AFL > MAIN` monitor priority, and Control Room/Phones). Imported audio runs through the [channel processors, graphic EQ and 16 stereo effects](docs/STUDIO.md#teaching-with-the-built-in-processors). The Night Session demo is available via **File → Load example** (5 envelope-only tracks + 10 simulated live inputs).

The upper-right audition display shows the console name, output, jack images and monitor source. Click the lower-left name tab or use **Options → Rename console**. Session version 2 carries the name through saves, bundles and ZIP archives. Opening a version 1 session activates its saved processing and shows a one-time local notice. Save a separate copy for continued use of the original in older builds.

The [channel EQ plots](docs/eq/README.md) show broad LOW and HIGH boosts peaking at 40 Hz and 15 kHz. The cuts have a gradual shelving response. The gain range stays at ±18 dB and saved positions remain unchanged. The mid bell broadens on boost and narrows on cut. Graphic EQ stays at ±15 dB. TAP blinks on selection at the active repeat time.

The [Hold peaks (3 sec) switch](docs/reference/peak-hold.png) below the meter saves with the lesson and defaults off. The two markers follow the shared meter independently. See [meter timing](docs/ARCHITECTURE.md#audio-thread-and-resampling).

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

## Navigation and effects

Use backtick to fit the workspace, 1 to center and fit the console, 2 and 3 for pointer-centered zoom (75 and 150 logical pixels per strip), WASD to pan and Q/E for continuous zoom. **View → Smooth navigation** toggles easing. Drag between the two caps of a subgroup to move them together. Double-click the chain to reset both to 0 dB. The cream tab identifies the current desk. Both the tab and channel tape show an I-beam on hover. New device families should use the [shared naming and identity rules](docs/ARCHITECTURE.md#source-identity-and-coordinates).

The [effects manual](docs/STUDIO.md#stereo-effects-manual) describes VALUE and TAP for each program. Tape Echo, Stereo Delay, Bounce and Echo Plate use independent timing and feedback. Slapback stays knob-timed. Older delay sessions restore the saved time, while their knob positions now control repeats.

## Quick classroom & audio check

1. Open **Tracks (`F3`)** and drag-and-drop **WAV / FLAC / MP3** files from Explorer directly onto the timeline (Studio One-style live vertical drop guide, ghost clip, and exact timestamp placement), or click **+ Import** / press **`Ctrl+I`** (`File → Import audio files…`) to open the native OS multi-file picker. Patch a stem from the Source Cloud into a channel `LINE` jack (with `MIC` released), assign the strip to **MAIN** and press **Space** to hear real-time playback through `MAIN L/R` (pulsing cyan glow by default).
2. **`Ctrl+Click`** any output jack (`MAIN`, `SUB 1-2`, `SUB 3-4`, `C/ROOM`, `AUX 1–4`, `FX`, `PHONES`) to audition it; **`Ctrl+Double-Click`** any stereo output jack to audition just that side (dual-mono); **right-click** any output jack for the **Output Audition** menu.
3. Audition **`C / ROOM`** or **`PHONES`** and press a strip's **`PFL`** or bus **`AFL`** to verify solo priority (`PFL > AFL > MAIN`) while `MAIN L/R` stays uninterrupted.
4. Right-click single or multi-selected sources (in either **Source Cloud** or **Tracks**) to batch-edit **`Source properties…`** (`+48V phantom power`, presets `-50 dBu` Dynamic Mic / `-36 dBu` Condenser / `-20 dBu` Instrument / `-8 dBu` or `+4 dBu` Line, connector, icon, nominal dBu). Verify `+48V` gating on XLR + `MIC`, dual-scale `GAIN` (`MIC` `0..+72 dB`, `LINE` `-20..+52 dB`), and analog VU master meter (`+15..-48 dB VU`, `0 dB VU = -18 dBFS`, `+15` red).
5. In **Tracks (`F3`)**, test **`ON`** (`Alt+Click` = **Solo On**), **`Tracks ▾`** macro menu (`All Tracks On`, `All Tracks Off`, `Selected On (Others Off)`, `Solo On Primary`, `Select All`), **`Snap`** / **`Follow`** toggles, Source Cloud icons + connector/`48V` badges + live track meters, vertical drag-to-reorder (preserving cables and properties), multi-select (`Click`/`Ctrl+Click`/`Shift+Click`/`Ctrl+A`), and non-destructive clip trim/move/duplicate/delete.
6. Click the lower-right **`OPTIONS`** tab on the console board and choose **`Inherit source names`** to copy patched source names onto 2-line (`2 × 12 char`) scribble strips with smart FOH Sharpie abbreviation and stereo-pair merging.
7. Inspect the unified **Transport Bar** smoked-glass display (clock, `LIM`, continuous stereo `dBFS` loudness meter without `dBFS` text, sticky `CLIP` LED, and `Sample Rate · Driver` underneath). Mini mode retains a smaller continuous meter. Click the **Speaker button** (or right-click the meter) to open the **Output Volume popover** (`-∞..+18 dB`, double-click `0.0 dB`, Safety Limiter toggle, Clear Clip, `Audio Settings…`).
8. Open **Edit → Audio settings…** for the single-column **Audio Settings** modal: switch **Audio Driver** (`WASAPI` / `ASIO` on Windows), **Audio Device**, **Output channels** (stereo hardware pair), **Input channels**, **Buffer size** (with ms latency), **Sample rate** (`44.1 / 48 / 88.2 / 96 kHz`), **Show Control Panel** (ASIO), and **Test Audio** (`Play` / `Stop` calibrated `-18 dBFS` 1 kHz tone).

## Where to change things

| Area | Entry points |
|---|---|
| Physical layout, audition helpers & calibration | [Console definition](docs/CONSOLES.md), `src/core/console.cpp`, `src/core/layout.cpp`, `src/core/stage.cpp` |
| `.clsession` serialization, media relinking & Recent Sessions | `src/core/session_file.hpp`, `src/core/session_file.cpp`, `src/core/session.hpp`, `src/core/session.cpp` |
| Collect Audio and ZIP export/import | `src/core/session_package.cpp`, `src/ui/desk.cpp`, `tests/session_package.cpp` |
| App and document icons, file associations | `tools/icons/generate.py`, `tools/register-session.ps1`, `tools/register-session-linux.py`, `src/platform/macos/` |
| Lock-free real-time DSP engine & limiter | `src/dsp/rt_primitives.hpp`, `src/dsp/limiter.cpp`, `src/dsp/console_graph.cpp`, `src/dsp/console_engine.cpp` |
| Channel EQ, compressor, graphic EQ and stereo effects | `src/dsp/channel.cpp`, `src/dsp/stereo_fx.cpp`, `tests/channel.cpp`, `tests/stereo_fx.cpp` |
| Audio I/O, ASIO, WAV/FLAC/MP3 decode & orchestration | `src/audio/audio_decoder.cpp`, `src/audio/miniaudio_backend.cpp`, `src/audio/asio_backend.cpp`, `src/audio/asio_formats.hpp`, `src/audio/audio_engine.cpp` |
| OS platform shims (Windows ASIO, COM STA, native file picker) | `src/platform/platform.hpp`, `src/platform/windows/asio_backend_win.cpp`, `src/platform/windows/platform_win.cpp`, `src/platform/posix/platform_posix.cpp` |
| Workspace, auditioning, Audio Settings modal & cables | `src/ui/desk.cpp`, `src/ui/stage.cpp`, `src/ui/patch.cpp`, `src/ui/paint.cpp` |
| Unified transport meter/popover & Studio One Tracks drop | `src/ui/workspace.cpp`, `tools/dragdrop.patch` |
| Headless & DSP tests | `tests/desk.cpp`, `tests/audio_engine.cpp`, `tests/audio_stress.cpp`, `tests/session_package.cpp`, `tests/artwork.cmake` |

## Last verification and open work

- **Windows x64, MSVC 2022, Release.** The build was warning-free. All seven CTests passed. Over 5,120 callbacks, configured-buffer active p95 used 11.88% of the deadline at 44.1 kHz/128, 12.62% at 48 kHz/256, 23.12% at 88.2 kHz/512 and 25.20% at 96 kHz/1024. The neutral 48 kHz/256 case used 5.02%.
- **Short-callback optimization.** Five alternating pairs of Release runs compared the same stress workload before and after caching settled strip gains and eliminating redundant buffer work. At 96 kHz the median mixed-size p99 fell from 104.64% to 63.36% of the deadline. Median one-frame p99 fell from 122.88% to 85.44%, and multi-frame p99 from 29.98% to 27.33%. One-frame p99 still exceeded the 10.42 µs deadline in two of five optimized runs. Recheck with hardware before release. A separate comparison render with extra control changes matched byte for byte across 1,364,807 stereo frames.
- **249 workspace checks and 43 native desk checks passed.** Tracks reached 222.6 FPS and the workspace with 11 cables reached 103.3 FPS. Cases cover anchored zoom, constant-speed panning, paired faders, the effects guide, independent TAP timing, recent-session flyout travel, device naming and cloud clearance. Window focus across physical desktops still needs a manual check.
- **Windowless 1080p benchmark.** The stock desk averaged 89.9 FPS metering, 156.1 FPS zooming and 83.5 FPS dragging. The 32-mono desk averaged 76.9, 130.5 and 70.4 FPS respectively. Its drag p95 CPU submission was 14.62 ms. A previous run during other activity dipped below 60 FPS.
- **Visual review.** Captured 31 hardware views, peak hold, the 4K desk and workspace, and the 720 × 520 layout. Checked the [full console at 1920 × 1032](docs/reference/fit-console.png), [EQ curves](docs/reference/view12.png), [lit status](docs/reference/view11.png), [PHONES](docs/reference/audition-phones.png), [link cursor](docs/reference/linked-faders.png), [effects guide](docs/reference/fx-help.png) and [narrow readout](docs/reference/small-readout.png).
- **Listening review.** Rendered all 16 programs offline. Auditioned the new Chorus and Flanger with synthesized speech, percussion and a sustained chord. Check real stems and physical audio output before release.
- **Deferred until installer readiness.** All three hosted jobs, physical disconnects and driver switches, integrated graphics during live screen sharing, and Finder and Linux desktop launches remain unverified. Use the [hardware checklist](docs/STUDIO.md#hardware-checklist-for-installer-readiness).
- **At installer readiness**, run the [CI workflow](.github/workflows/ci.yml) on the current branch or PR and wait for the Windows, macOS and Linux jobs to finish. Each job builds the Release GUI and runs the headless CTests. See [Studio verification](docs/STUDIO.md#cross-platform-build-gate) for the procedure.
- **Open work** is tracked in the [roadmap](docs/ROADMAP.md).
  - **M4:** Reusable multi-console architecture (`2+` additional mixer families, `3+` active mixers in workspace).
  - **M5:** Outboard 19" racks & stage boxes (Kessler-Vogt rack FX, AAFx DD22, AAFx EQ312, Cranial A-DI 500, Cranial P-DI 500, Everest 16-102, Everest 102).
  - **M6:** Universal Undo/Redo across every reversible user action.
  - **M7:** Public Alpha release (Windows x64 installer + portable zip, sample teaching sessions, clean-room/license audit).
