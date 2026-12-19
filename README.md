# ConsoleLab AM2442

A free educational mixing desk for teaching gain structure, sends, routing and monitoring over a screen share. Move the physical controls and follow the meters. Imported WAV, FLAC and MP3 stems play through a lock-free real-time audio engine and the AM2442 routing graph. Audio I/O uses miniaudio (WASAPI on Windows, CoreAudio on macOS, and ALSA, PulseAudio or JACK on Linux); optional ASIO support is Windows-only. The built-in Night Session demo and simulated live inputs use deterministic signal envelopes. The title bar contains the menus. A floating transport controls a detachable, color-coded timeline.

![ConsoleLab workspace with source meters, the AM2442 desk and transport](docs/reference/workspace.png)

## Share a lesson

Use [the channel EQ, compressor and 16 effects](docs/STUDIO.md#teaching-with-the-built-in-processors) with imported audio. The upper-right display follows the auditioned output and solo source. Click the console name below the desk to rename it. Older sessions open with their stored processing active and can sound different.

Use **File → Save** for a working `.clsession` that links to your audio. To move the project, choose **File → Save bundle / Collect audio…** and copy the whole new folder. For a single file to send to students, choose **File → Export session archive…**. Students choose **File → Import session archive…** to unpack the ZIP beside the archive and open the lesson.

See [portable sessions and file associations](docs/STUDIO.md#portable-sessions-and-file-associations) for details.

## Build and run

The first build downloads the pinned CMake dependencies. The final artwork is checked in, so Blender is optional.

### Windows

Install Git, CMake 3.24+, Ninja and Visual Studio C++ Build Tools with the x64 Windows SDK. From the repository root in PowerShell run:

```powershell
.\run.cmd --build-only
ctest --test-dir build --output-on-failure
.\build\ConsoleLab.exe
```

The default Windows build includes optional ASIO support. Run `.\tools\register-session.ps1` once after building to associate `.clsession` with this executable for your Windows account.

### macOS

Install Xcode Command Line Tools and Homebrew, then install CMake and Ninja:

```sh
brew install cmake ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCONSOLE_UI=ON -DCONSOLE_ASIO=OFF
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
open build/ConsoleLab.app
```

The app bundle includes the studio assets, document icon and Finder support. Audio uses CoreAudio.

### Linux (Ubuntu/Debian)

Install the compiler, CMake, Ninja, X11/OpenGL development files for Visage, and audio development files for miniaudio:

```sh
sudo apt-get update
sudo apt-get install build-essential cmake ninja-build git pkg-config \
  libx11-dev libx11-xcb-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
  libxkbcommon-dev libwayland-dev libwayland-bin wayland-protocols \
  libxcb-present-dev libgl1-mesa-dev libglu1-mesa-dev libvulkan-dev libfontconfig1-dev \
  libasound2-dev libpulse-dev libjack-jackd2-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCONSOLE_UI=ON -DCONSOLE_ASIO=OFF
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
./build/ConsoleLab
```

Run `python3 tools/register-session-linux.py` for an optional per-user desktop launcher and session file association.

### Headless core tests

These commands build the core, DSP and audio tests without the Visage GUI, a GPU window or an audio device:

```sh
cmake -S . -B build-core -G Ninja -DCMAKE_BUILD_TYPE=Release -DCONSOLE_UI=OFF -DCONSOLE_ASIO=OFF
cmake --build build-core --parallel 2
ctest --test-dir build-core --output-on-failure
```

## Try the desk

The desk opens empty and unpatched. Choose **File → Load example**, click a red live connector, then a channel MIC jack. The five LEDs show activity at the source. Console meters follow the patch and the selected input.

- **Backtick** fits all devices. **1** centers and fits the full console. **2** and **3** zoom at the pointer to 75 and 150 logical pixels per strip. **6** focuses the Source Cloud. The **View** menu frames the desk, strips, faders or masters.
- Hold **WASD** to pan or **Q/E** to zoom out or in. **View → Smooth navigation** toggles easing.
- **F3** opens Tracks. Press **Space** to start playback. Import WAV, FLAC or MP3 files to hear real-time audio through the console; the built-in demo remains envelope-only. Try patching Keys L and R to the stereo LINE inputs on 17/18.
- Drag the top grip to move the desk. Hold **Ctrl + Space** and drag to pan. The wheel zooms at the pointer.
- Drag between a subgroup’s two faders to move both together. Double-click the chain to reset both to 0 dB. Click the circled **?** for the [effects guide](docs/STUDIO.md#stereo-effects-manual). On the four tap-enabled delays, **TAP** sets the timing and **VALUE** controls feedback.
- Right-click a source to choose its icon or edit its properties. **OPTIONS** below the desk sets levels, resets the board or removes cables.

See [Studio](docs/STUDIO.md) for fine adjustments, setup, WAV import and shortcuts.

## Maintain the foundation

| Task | Start here |
|---|---|
| Resume work on main and review known limitations | [Current handoff](HANDOFF.md) |
| Operate, configure, build, take screenshots or run checks | [Studio guide](docs/STUDIO.md) |
| Understand routing and generated geometry | [Console definition](docs/CONSOLES.md) · [Architecture](docs/ARCHITECTURE.md) |
| Match the approved finish and physical scale | [Visual standards and native references](docs/UI_UX_DESIGN.md) |
| Model and export a component | [Blender Cycles recipe](docs/GUI_PROTOTYPE_PIPELINE.md) |
| Change the project | [Agent instructions](AGENTS.md) · [Contributing](CONTRIBUTING.md) |

The active application lives in `src/` with live data in `studio/`. Earlier experiments under `prototypes/` and [archived notes](docs/history/) are historical. The root build uses the independent AM2442 implementation.

ConsoleLab is licensed under GPL-3.0-or-later. See the [third-party inventory](THIRD_PARTY_LICENSES.md) for dependency and font notices.
