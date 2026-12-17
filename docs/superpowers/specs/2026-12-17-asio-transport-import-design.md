# ConsoleLab AM2442 — ASIO, Audio Settings, Unified Transport & Studio One-Style Import Design

**Date:** 2026-12-17  
**Branch:** `feat/audio-engine`  
**Status:** Ready for Confirmation & TDD Implementation

---

## 1. Audio Settings Dialog & Real Windows ASIO Support

### Single-Column Audio Settings Layout (Matching Attached Reference)
- **Audio Driver** dropdown: `WASAPI` / `ASIO` on Windows (`CoreAudio` on macOS; `ALSA` / `PulseAudio` on Linux).
- **Audio Device** dropdown: enumerated playback devices for the selected driver (e.g. `Yamaha Steinberg USB ASIO`, `System Default`, etc.).
- **Output channels** scrollable checklist: stereo hardware output pairs (e.g. `DM3 1 + 2`, `DM3 3 + 4`, `DM3 5 + 6`), selecting which stereo hardware pair receives ConsoleLab's stereo output (stored cleanly in `AudioSettingsState` for future multi-bus routing, save/load, and presets).
- **Input channels** scrollable checklist: detected hardware input channels (`DM3 1`, `DM3 2`, …), checkable and persisted in `AudioSettingsState` ready for future live capture.
- **Buffer size** dropdown: `64`, `128`, `256`, `512`, `1024` samples showing calculated latency (e.g. `128 samples (2.7 ms)`), respecting active ASIO driver min/max/granularity constraints.
- **Sample rate** dropdown: driver-supported rates (`44100 Hz`, `48000 Hz`, `88200 Hz`, `96000 Hz`), setting the project/engine sample rate and seamlessly re-resampling loaded tracks off-thread.
- **Show Control Panel** button: invokes the active ASIO driver's native control panel (`ASIOControlPanel()`), enabled when an ASIO driver is active.
- **Test Audio** row: speaker icon + `Play` / `Stop` button generating a clean, click-free `-18 dBFS` (`0 dB VU`) 1 kHz sine tone (10 ms fade-in/out) straight to the selected hardware output pair.
- **Safety Limiter (`-0.5 dBFS`)** toggle + compact live status/underrun line (`Running · 0 underruns` + `Reset`) tucked cleanly underneath, with primary **`OK`** button at bottom-right.

### Native Windows ASIO Backend (`src/audio/asio_backend.cpp`)
- Fetches Steinberg's **GPLv3-licensed ASIO SDK** (`github.com/audiosdk/asio`, pinned commit `496a0765b8bb9c26f764f22f9a9712a937177db2`, enabled on Windows via `-DCONSOLE_ASIO=ON`), documented in `THIRD_PARTY_LICENSES.md` and `build/notices/ASIO-SDK.txt` following Steinberg's ASIO trademark guidelines.
- Implements `AsioBackend : public AudioBackend` alongside `MiniaudioBackend`, orchestrated through a unified `MultiDriverBackend` (switching drivers live without recreating `AudioEngine`):
  - Zero heap allocations, zero locks inside ASIO `bufferSwitch` / `bufferSwitchTimeInfo`.
  - Supports `ASIOSTInt32LSB`, `ASIOSTInt24LSB`, `ASIOSTInt16LSB`, and `ASIOSTFloat32LSB` sample formats.
  - Routes ConsoleLab's stereo output to the selected stereo output pair (`outputPairIndex * 2`, `outputPairIndex * 2 + 1`), zeroing unused outputs.
  - Supports `setSampleRate`, `openControlPanel()`, and dynamic output/input channel enumeration.
- **Windows COM STA Ordering (`src/platform/windows/`):** Call `OleInitialize(nullptr)` on the main UI thread right at startup before `AudioEngine` initializes, ensuring OLE drag-and-drop (`RegisterDragDrop`), native `IFileOpenDialog`, and COM-based ASIO drivers all coexist cleanly without `RPC_E_CHANGED_MODE`.

---

## 2. Unified Transport Bar Redesign (`src/ui/workspace.cpp`)

- **Remove track seeker (`rail`)** completely from the transport bar.
- **Single combined smoked-glass digital display:**
  - Left: play/pause/stop glyph + `LIM` badge + loop glyph + 7-segment elapsed clock (`00:00:00.000`).
  - Middle: `IN` / `OUT` loop times + `TOTAL` duration (hides `TOTAL` cleanly on narrow widths).
  - Right (unified inside the same smoked-glass panel):
    - **Continuous (non-segmented) stereo loudness meter** (smooth horizontal green → amber → red gradient fill for L and R, **no `dBFS` text label**, plus crisp sticky red `CLIP` indicator at the right edge — click to clear).
    - Directly below the meter: compact info line **`Sample Rate · Driver · Auditioned Output`** (e.g., `48 kHz · ASIO · MAIN L/R`, adapting gracefully at narrow widths).
- **Output Volume Popup Button (replacing inline slider):**
  - Sleek tactile speaker/volume button beside the combined display.
  - Clicking toggles a floating **Output Volume popover** above the button with the output fader (`-∞` to `+18 dB`, double-click resets to `0.0 dB`), current dB readout, **Safety Limiter (`-0.5 dBFS`)** toggle, **Clear Clip**, and **Audio Settings…** shortcut. (Right-clicking the meter or volume button also opens the quick output menu.)
- **Mini/Compact Transport:**
  - Retains the **continuous stereo loudness meter at half size** (with mini clip indicator) inside the compact smoked-glass display alongside elapsed time, transport keys, speaker/volume button, Tracks icon, and expand chevron.

---

## 3. Improved Importing into Tracks (Studio One-Style Drag-and-Drop + Native OS Dialog)

- **Explorer Drag-and-Drop ONLY inside Tracks (`Desk::receivesDragDropFiles() == false`):**
  - Add a minimal, reproducible Visage patch `tools/dragdrop.patch` (applied by `tools/patch-visage.cmake`, recorded in `THIRD_PARTY_LICENSES.md`) passing live logical `(x, y)` coordinates through `dragFilesMove(x, y, paths)` and `dropFiles(x, y, paths)`.
  - While dragging `.wav`/`.flac`/`.mp3` files from Windows Explorer over the **Tracks** timeline, display a live Studio One-style **vertical timeline guide + ghost clip bar + timestamp readout** at `dropSeconds = max(0.0, seconds(x))` (and highlight target lane or new-track insertion zone below).
  - Dropping places the imported clip(s) starting at the exact dropped time (`clip.start = dropSeconds`), expanding session duration automatically as needed.
- **Native OS Multi-File Import Dialog (`src/platform/`):**
  - `File → Import audio files…` (`Ctrl+I`) opens the native OS file picker via `lab::platform::openAudioFilesDialog(void* ownerWindow)`:
    - Windows (`src/platform/windows/file_dialog.cpp`): modern COM `IFileOpenDialog` with multi-select (`FOS_ALLOWMULTISELECT`) and `"Audio Files (*.wav;*.flac;*.mp3)"` filter.
    - Cross-platform fallback (`src/platform/posix/file_dialog.cpp`) for macOS/Linux builds.

---

## 4. Strict Test-Driven Development (TDD) Coverage

Every piece will follow strict **RED → GREEN → REFACTOR** before moving on:
1. **DSP & Engine tests (`tests/audio_engine.cpp`):** `TestToneGenerator` (`-18 dBFS` 1 kHz tone with smooth fade-in/out, zero RT allocations), `MultiDriverBackend` driver switching & fallback, `AudioSettingsState` channel-pair routing & sample-rate persistence, ASIO sample format conversion (`Int32LSB` / `Int24LSB` / `Int16LSB` / `Float32LSB`) & stereo output pair routing.
2. **Session / Studio One drop placement tests (`tests/desk.cpp`):** `Session::appendAt(tracks, startSeconds)` placing clips at exact dropped timestamps, expanding `Session::duration()`, replacing Night Session demo cleanly while preserving drop offset, and supporting multi-file drops.
3. **Native UI & Visual checks (`--workspace-shots` & `--verify`):** Unified transport display (continuous meter, no `dBFS` mark, no seeker, sample rate + driver + audition line), half-size mini-transport meter, Output Volume popover toggle/drag/reset, single-column Audio Settings modal, and live Tracks drop-preview overlay — plus fresh full-screen and zoomed-in screenshots uploaded to Google Drive.
