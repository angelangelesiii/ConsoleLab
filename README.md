# ConsoleLab

**Learn analog mixing by patching a working desk.** ConsoleLab is a free, open-source desktop simulator for audio students and teachers. Load your own multitrack recording, connect the sources to the console and listen at different points in the signal path. The patch cables, meters and monitor selection stay visible during a screen share.

[Build and run](#build-and-run) · [First mix](#first-mix) · [Studio guide](docs/STUDIO.md) · [Roadmap](docs/ROADMAP.md)

![ConsoleLab workspace showing the Source Cloud, AM2442 mixing console and floating transport](docs/reference/workspace.png)

**Development status** · Pre-alpha, build from source. Milestone 3 brings channel processing and stereo effects to the AM2442. The workspace currently hosts one console. [Multiple consoles](docs/ROADMAP.md) are next. Windows is the current local development platform. Hosted Windows, macOS and Linux checks are deferred until installer preparation.

## First mix

The desk starts empty and unpatched. For audible playback, bring a **WAV, FLAC or MP3** file. For a silent routing exercise, choose **File → Load example** and patch a red source to a MIC input. Night Session and simulated live inputs drive meters only. ConsoleLab does not capture live audio or record.

1. Open **Edit → Audio settings…**, select a stereo output and start with the output volume low.
2. Choose **File → Import audio files…** and select a mono track. Click its connector in the Source Cloud, then the **LINE** jack on channel 1. For a stereo file, patch L and R to the two LINE jacks on 17/18.
3. Release **MIC** to select LINE, switch **MAIN** on for the strip and leave **MUTE** off. The channel and MAIN faders start at 0 dB. Press **Space** to play.
4. Try a pre-fader listen. **Ctrl-click** a **C / ROOM** output (**Cmd-click** on macOS), press the strip’s **PFL** switch and pull the channel fader down. You should still hear the track. Release PFL to hear the lowered mix. The upper-right display identifies the output and the signal you’re hearing.

| [Patching sources](docs/STUDIO.md#patching) | [Arranging a lesson](docs/STUDIO.md#workspace-and-tracks) |
| --- | --- |
| ![Color-coded cables connecting sources to console inputs](docs/reference/patch.png) | ![Detachable Tracks timeline with color-coded audio clips](docs/reference/tracks-dark.png) |
| Follow a cable from the source to its input. Right-click an output jack to audition it. | Press **F3** to open Tracks, move or trim clips and loop a passage for comparison. |

## What you can teach

- **Routing and monitoring.** The AM2442 starts with 16 mono strips, three stereo pairs, four AUX sends and two stereo subgroups. Compare pre- and post-fader sends or listen to a bus with AFL without changing the main mix. Press **F2** to configure 12, 16, 22, 24 or 32 inputs.
- **Gain and tone.** Compare the 100 Hz high-pass filter with a cut on the LOW knob, watch the mono compressor’s gain-reduction light and sweep the mids. The ±18 dB channel EQ makes broad mid boosts and progressively narrower cuts. Explore [eight measured response plots](docs/eq/README.md) or route the seven-band graphic EQ to MAIN or AUX 1/2.
- **Effects and returns.** Raise a channel’s FX send, assign the stereo return to MAIN and compare the dry send with the wet return. The circled **?** explains [all 16 programs](docs/STUDIO.md#stereo-effects-manual). On the four tap-enabled programs, **TAP** sets repeat timing independently of **VALUE**.

## Share a lesson

| Goal | File menu | What to keep |
| --- | --- | --- |
| Continue on this computer | **Save** | The `.clsession` file and the original audio it references |
| Move to another computer | **Save bundle / Collect audio…** | The entire new folder, including `Audio/` |
| Send a lesson to students | **Export session archive…** | One ZIP. Students choose **Import session archive…** to unpack and open it. |

If a stem moves, relink it in **Missing Audio Files**. Version 1 sessions open with saved processing active, so listen through an older mix before teaching with it. See [portable sessions and file associations](docs/STUDIO.md#portable-sessions-and-file-associations).

## Build and run

Start with Git, CMake 3.24 or newer, Ninja and a C++20 compiler. The first build downloads pinned dependencies. The repository includes the rendered artwork, so you can build without Blender.

```sh
git clone https://github.com/angelangelesiii/ConsoleLab.git
cd ConsoleLab
```

### Windows

Install Visual Studio C++ Build Tools with the x64 Windows SDK. Run the following in PowerShell from the repository root.

```powershell
.\run.cmd --build-only
ctest --test-dir build --output-on-failure
.\build\ConsoleLab.exe
```

The default Windows build includes optional ASIO support. Run `.\tools\register-session.ps1` once after building to associate `.clsession` with this executable for your Windows account.

### macOS

Install Xcode Command Line Tools and Homebrew. Use Homebrew for CMake and Ninja.

```sh
brew install cmake ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCONSOLE_UI=ON -DCONSOLE_ASIO=OFF
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
open build/ConsoleLab.app
```

The app bundle includes the studio assets, document icon and Finder support. Audio uses CoreAudio.

### Linux (Ubuntu/Debian)

The following packages provide the build tools, graphics headers for Visage and audio headers for miniaudio.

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

The core, DSP and audio tests run without the Visage GUI, a GPU window or an audio device.

```sh
cmake -S . -B build-core -G Ninja -DCMAKE_BUILD_TYPE=Release -DCONSOLE_UI=OFF -DCONSOLE_ASIO=OFF
cmake --build build-core --parallel 2
ctest --test-dir build-core --output-on-failure
```

## Workspace shortcuts

| Control | Action |
| --- | --- |
| **Backtick** · **1** · **6** | Fit all devices, frame the console or focus the Source Cloud |
| **2** · **3** | Zoom at the pointer to 75 or 150 logical pixels per strip |
| **WASD** · **Ctrl + Space** and drag | Pan the workspace |
| **Q / E** · mouse wheel | Zoom out or in. Toggle easing under **View → Smooth navigation**. |
| **F3** · **Space** | Open Tracks or toggle playback |
| Drag between subgroup faders | Move both together. Double-click the chain to reset both to 0 dB. |

The [Studio guide](docs/STUDIO.md) covers fine adjustments, source properties, console naming, audio setup and device recovery.

## Contributing

| Task | Start here |
|---|---|
| Resume work on main and review known limitations | [Current handoff](HANDOFF.md) |
| Operate, configure, build, take screenshots or run checks | [Studio guide](docs/STUDIO.md) |
| Understand routing and generated geometry | [Console definition](docs/CONSOLES.md) · [Architecture](docs/ARCHITECTURE.md) |
| Match the approved finish and physical scale | [Visual standards and native references](docs/UI_UX_DESIGN.md) |
| Model and export a component | [Blender Cycles recipe](docs/GUI_PROTOTYPE_PIPELINE.md) |
| Change the project | [Agent instructions](AGENTS.md) · [Contributing](CONTRIBUTING.md) |

The active application lives in `src/` with live data in `studio/`. Earlier experiments under `prototypes/` and [archived notes](docs/history/) are historical. The root build uses the independent AM2442 implementation.

## License

ConsoleLab is licensed under [GPL-3.0-or-later](https://www.gnu.org/licenses/gpl-3.0.html). See the [third-party inventory](THIRD_PARTY_LICENSES.md) for dependency and font notices.
