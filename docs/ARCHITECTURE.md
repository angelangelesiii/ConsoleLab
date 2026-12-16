# AM2442 application architecture

The root CMake project builds a C++20 console core and the optional Visage desktop application. The current teaching model runs without an audio device, audio callback or DSP graph. The real-time rules in [AGENTS.md](../AGENTS.md) apply to any future audio work.

## Workspace and timeline

The optional native Tracks window and the desk share a single session and playhead. The UI dispatches play, seek, loop and track edits. The core reads local WAV peak envelopes on a worker and computes illustrative source levels by strip before the existing gain stage. The first import replaces the example. Neither window owns audio buffers. No hardware audio callback is started.

## Follow one control from definition to pixels

1. [console.cpp](../src/core/console.cpp) reads the three [studio files](CONSOLES.md), validates them and defines control calibration. Keep a stable ID for each physical parameter across reloads. A channel number printed on a strip is presentation.
2. [layout.cpp](../src/core/layout.cpp) composes the selected templates in millimeters. Use the generated geometry for painting, hit tests and camera targets. Derive master origins and desk bounds from strip widths and row count. An additional send moves everything below it together.
3. [desk.cpp](../src/ui/desk.cpp) handles the viewport, pointer gestures, shortcuts, edit sessions, file changes, captures and native checks. Control changes enter the model by ID. Keep session-only state out of the shipped files.
4. [simulation.cpp](../src/core/simulation.cpp) computes signed illustrative levels and monitor snapshots. Meter readings reflect the selected bus. The view must never reconstruct a route or hold an audio buffer.
5. [paint.cpp](../src/ui/paint.cpp) loads the reusable kit and draws the surface, silkscreen, components, indicators and transient readouts. Animation follows elapsed time. Keep Visage integration behind `src/ui/` and operating-system calls under `src/platform/`.

For example, changing an AUX tap involves the send definition, the generated PRE control, the simulated tap and a routing test. Changing the shade of that knob involves a material, its exported PNG and a visual comparison. Neither change needs a widget per strip.

## Build and reload boundaries

- [CMakeLists.txt](../CMakeLists.txt) pins JSON 3.12.0 and Visage `c4b9f297693f1241c12312f4d3121c1c4b4017c5`. Keep the local sprite integration reproducible from a clean build. Never maintain changes solely in a downloaded dependency folder.
- Save the JSON or a referenced PNG to trigger validation after the edit settles. Preserve the camera, names and surviving parameters on successful reload. Keep the last working kit and show a diagnostic on failure. Verify both paths. Restart for changed fonts, logos and compiled code.
- Keep logic and geometry testable with `CONSOLE_UI=OFF`. [Desk checks](../tests/desk.cpp) exercise the model and layout. [Artwork checks](../tests/artwork.cmake) validate manifest fields and export headers. Only the native checks exercise texture decoding, input and GPU presentation.

See [Studio](STUDIO.md) for reproducible commands and [rendering](GUI_PROTOTYPE_PIPELINE.md) for the asset boundary. [Earlier proposals](history/ARCHITECTURE.md) are archived.
