# ConsoleLab handoff

Updated 2026-12-17 · Application baseline `c6fcaa3` on `main`

## Start here

Continue on **main**. Run `git status -sb` and `git worktree list` before editing. The AM2442 worktree is the one on `main`. The separate `exp/minimax-gui-take` checkout contains an earlier experiment. Keep its files independent.

The AM2442 is a native C++20 teaching simulator. All meters and waveforms are illustrative. There is no hardware capture, audible playback, recording or real-time audio callback. Current patches, source properties and console edits last for the session.

Read [repository rules](AGENTS.md) and the [Studio guide](docs/STUDIO.md). The [workspace](docs/reference/workspace.png), [patched desk](docs/reference/patch.png) and [stereo arrangement](docs/reference/tracks-loop.png) are native reference captures.

## Run and verify

On Windows with Git, CMake 3.24+, Ninja and the x64 Visual Studio C++ toolchain, run from the worktree root.

```powershell
.\run.cmd --build-only
ctest --test-dir build --output-on-failure
.\build\ConsoleLab.exe
```

The launcher uses `build/`. The retained local preview is `build-foundation/ConsoleLab.exe`, with its font alongside it. Both use the repository's `studio/` folder. Close the corresponding executable before relinking. A new checkout needs the initial dependency download. Blender is only needed to regenerate assets.

Run [native interaction checks and captures](docs/STUDIO.md#verification) for UI changes. Use a fresh output folder. Compare images with [the visual standard](docs/UI_UX_DESIGN.md) and share actual screenshots in chat. Only replace approved references when the design intentionally changes.

## Quick classroom check

1. Press **5** to frame everything. Expect an unpatched desk, six playback connectors from five demo tracks, and ten simulated live inputs. Activity on the source LEDs can coexist with silent console meters.
2. Click Live 1 and then channel 1 MIC. Change gain and mute. Try moving either cable end and press Escape to restore it. A mismatched or occupied destination requires confirmation.
3. Press **F3**. Seek to 42 seconds and play. Patch Keys L and R to the two LINE jacks on 17/18 with MIC released. Both sides share track controls and have independent envelopes.
4. Right-click a source to choose an [icon](docs/reference/icon-picker.png). The choice must leave its signal and connector unchanged. Drag the dotted tab to move the desk. Ctrl + Space and drag pans the workspace.
5. Open [OPTIONS](docs/reference/options.png) below the desk. [Set levels](docs/reference/levels.png) applies immediately. Reset keeps cables. Clear all connections keeps control positions. Confirm each separately.

## Where to change things

| Area | Entry points |
|---|---|
| Physical layout and routing | [Console definition](docs/CONSOLES.md), `src/core/layout.cpp`, `src/core/simulation.cpp` |
| Tracks, envelopes and source activity | `src/core/session.cpp`, `src/core/stage.cpp`, [architecture](docs/ARCHITECTURE.md) |
| Workspace, options and cables | `src/ui/desk.cpp`, `src/ui/stage.cpp`, `src/ui/patch.cpp` |
| Transport and detachable Tracks window | `src/ui/workspace.cpp` |
| Rendering and art exports | `src/ui/paint.cpp`, `tools/parts.py`, [Cycles recipe](docs/GUI_PROTOTYPE_PIPELINE.md) |

## Last verification and open work

Windows passed both headless tests, 78 workspace checks and 37 hardware checks. At 1080p the windowless workspace with 11 leads averaged about 87 FPS. The default desk measured about 70 FPS for metering and dragging. The 32-mono-strip stress case fell to 51 FPS for metering and 47 FPS for dragging. These are local measurements without screen sharing.

The main performance gap is sustained 60 FPS on the largest desk. Screen sharing, integrated GPUs, macOS and Linux still need verification. Real audio and splitter devices are separate future work. See the [roadmap](docs/ROADMAP.md).

Update this file with the current baseline, verification results and remaining gaps when handing off a milestone. Keep generated previews, build trees and logs out of Git. Keep the final component kit, generator, tests and approved documentation captures together.
