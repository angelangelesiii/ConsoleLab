# ConsoleLab AM2442

A free educational mixing desk for teaching gain structure, sends, routing and monitoring over a screen share. Move the physical controls and follow the simulated meters. The current application is silent and uses deterministic signal envelopes. The title bar contains the menus. A floating transport controls a detachable, color-coded WAV timeline.

![AM2442 full console, captured in the application](docs/reference/view1.png)

## Run on Windows

Install Git, CMake 3.24+, Ninja and Visual Studio C++ Build Tools with the x64 Windows SDK. From the repository root in PowerShell run `.\run.cmd`. The first build downloads dependencies. The final artwork is checked in, so Blender is optional.

Drag vertically, hold Shift for precision and double-click to reset. Zoom at the pointer with the wheel and pan with middle drag or Space + drag. Press **1** for the full desk, **2** for four strips, **3** for faders and **4** for masters. **5** fits the desk and Source Cloud. **6** focuses the cloud. The desk starts unpatched. Click a red live source, then a MIC jack, to see the simulated signal. Right-click a source to edit its properties or choose its icon. Watch the five LEDs for activity before connecting. Use OPTIONS below the console to set groups of levels, reset the mix or remove cables. Drag the top grip to move the desk or use Ctrl + Space and drag to pan. **F2** changes the desk for this session. **F3** toggles Tracks. **Space** runs the silent playhead. **F5** reloads the studio files. See [workspace and import controls](docs/STUDIO.md#workspace-and-tracks).

## Maintain the foundation

| Task | Start here |
|---|---|
| Operate, configure, build, take screenshots or run checks | [Studio guide](docs/STUDIO.md) |
| Understand routing and generated geometry | [Console definition](docs/CONSOLES.md) · [Architecture](docs/ARCHITECTURE.md) |
| Match the approved finish and physical scale | [Visual standards and native references](docs/UI_UX_DESIGN.md) |
| Model and export a component | [Blender Cycles recipe](docs/GUI_PROTOTYPE_PIPELINE.md) |
| Change the project | [Agent instructions](AGENTS.md) · [Contributing](CONTRIBUTING.md) |

The active application lives in `src/` with live data in `studio/`. Earlier experiments under `prototypes/` and [archived notes](docs/history/) are historical. The root build uses the independent AM2442 implementation.

ConsoleLab is licensed under GPL-3.0-or-later. See the [third-party inventory](THIRD_PARTY_LICENSES.md) for dependency and font notices.
