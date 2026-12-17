# ConsoleLab AM2442

A free educational mixing desk for teaching gain structure, sends, routing and monitoring over a screen share. Move the physical controls and follow the simulated meters. The current application is silent and uses deterministic signal envelopes. The title bar contains the menus. A floating transport controls a detachable, color-coded WAV timeline.

![ConsoleLab workspace with source meters, the AM2442 desk and transport](docs/reference/workspace.png)

## Run on Windows

Install Git, CMake 3.24+, Ninja and Visual Studio C++ Build Tools with the x64 Windows SDK. From the repository root in PowerShell run `.\run.cmd`. The first build downloads dependencies. The final artwork is checked in, so Blender is optional.

## Try the desk

The desk opens unpatched. Click a red live connector, then a channel MIC jack. The five LEDs show activity at the source. Console meters follow the patch and the selected input.

- **5** frames the workspace. **6** focuses the Source Cloud. **1–4** show the desk, four strips, faders and masters.
- **F3** opens Tracks. Press **Space** to start the silent playhead. Try patching Keys L and R to the stereo LINE inputs on 17/18.
- Drag the top grip to move the desk. Hold **Ctrl + Space** and drag to pan. The wheel zooms at the pointer.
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
