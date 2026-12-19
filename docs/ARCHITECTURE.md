# AM2442 application architecture

The root CMake project builds a C++20 console core (`console_core`), a lock-free real-time DSP engine (`console_dsp`), a `miniaudio` + optional Windows Steinberg GPLv3 ASIO audio I/O & multitrack decoder library (`console_audio`), and the optional Visage desktop application (`ConsoleLab`). All real-time rules in [AGENTS.md](../AGENTS.md) are enforced on the audio callback thread and verified by headless zero-allocation tests (`tests/audio_engine.cpp`). OS-specific COM STA initialization (`ComStaGuard`), native OS file pickers, and Windows ASIO COM/registry access live strictly under `src/platform/<os>/`. The deterministic silent envelope simulator (`src/core/simulation.cpp`) remains intact for the Night Session demo and headless hardware capture modes (`--capture`, `--verify`, `--workspace-shots`).

## Workspace and timeline

The optional native Tracks window and the desk share a single session and playhead. The UI dispatches play, seek, loop and track edits. Imported audio files (`WAV`, `FLAC`, `MP3`) decode on a background worker into peak envelopes and immutable playback PCM buffers managed by `console_audio`. The first import replaces the example. Neither UI window processes DSP directly. In interactive mode `AudioEngine` drives the lock-free real-time audio callback, while the Night Session demo and headless verification modes use the deterministic silent simulator.

Each clip keeps signed peak bins for one independent trace per source channel. The reader targets one bin per millisecond, capped at 500,000 bins per trace, one million across channels and at the frame count. It reduces complete groups of eight recursively on the import worker. The view queries each visible pixel interval with coarse blocks in the middle and finer bins at either edge. The meter simulation uses absolute extrema at the playhead. Waveforms remain illustrative below bin resolution. Changing zoom never reopens a source file.

## Audio thread and resampling

Each strip caches the gain at the last exact smoothed position of each preamp, fader, send and pan control. An edit marks only its own strip for refresh. While a ramp is active the engine still advances it sample by sample. Once settled, the strip can reuse the same gains across callbacks. Patches, source levels, filter histories and routing remain live. The engine clears each track buffer once per sub-block, clears the old side of a crossfade separately and writes meter data directly into the producer-owned slot of the triple buffer.

The compiled graph owns independent filter history for each signal leg and preallocates the effects delay lines. Controls address the compiled indices. The callback interpolates filter changes, applies compression before channel EQ and publishes gain reduction and listen selections with the meter snapshot. The interface reads that snapshot without inspecting audio buffers. The dry FX output and the wet stereo return are independent. The silent demo remains illustrative.

The meter snapshot carries the selected solo channels or buses and two peak levels accumulated across unread callbacks. Source changes discard earlier peaks and the peak detector skips solo crossfades. Live bars still use the latest callback. The silent demo supplies the same pair of peaks from its simulated levels.

The display tracks a deadline per side. An equal or higher LED restarts the three-second hold. Each marker then drops one LED every 30 ms until it reaches the live bar or goes dark. A change in the monitored mix clears both markers, even when the number of soloed channels stays the same.

The callback processes at most one queue capacity of each command type per block. It skips nonfinite clip contributions and checks the ordered strip IDs on a patch against the active graph. During a layout transition, mismatched inputs stay silent until the matching patch arrives. Retired snapshots are reclaimed on the control thread.

Each distinct source shares one conversion at the active rate across all clips. The conversion cache has a 2 GiB aggregate PCM budget, separate from the source decode budget. Changing sample rate drops old cache entries. Live snapshots retain their readers until safe reclamation, so this is not a process memory limit. An edit made during conversion is picked up after the current worker finishes. Failed conversions stay silent and report an error.

## Source identity and coordinates

Each spawned device has a session-scoped ID and an independent display name. Use `nextDeviceIdentity` with the occupied device list. It tests both the type-based ID and the numbered name against existing devices, including custom names. Use `renameDevice` to change only the display name. The AM2442 is currently the only spawnable hardware family. Its existing `boardId` and `boardName` fields survive a session, bundle or archive round trip. Source Cloud channels retain their separate source identifiers.

The camera eases screen translation and zoom together. WASD advances at 620 logical pixels per second and Q/E at 1.25 octaves per second. These rates are time based. View → Smooth navigation switches between easing and direct movement. This presentation setting stays outside the session.

The FX graph maps the momentary TAP switch to the independent `fx.time` timing parameter. The knob maps to feedback on the four tap-capable delays. Timing changes crossfade two fixed delay reads over 20 ms. Feedback changes use per-sample smoothing. An older session with a selected tap delay and no timing field recovers its original delay time from the saved knob position. The knob stays in place, so the number of repeats can change.

The session assigns a monotonically increasing track ID on import, independent of row number. The source registry uses the ID and zero-based channel to identify each output. Track ID zero is reserved for simulated live channels. The reader retains channel count independently of the waveform trace count. Update the session revision on import, rename, color change and removal. A registry refresh preserves electrical settings for matching IDs. Loading the example resets the registry.

The workspace layout stores the desk origin and cloud bounds in world millimeters. Each source has a position relative to the cloud. Apply the same inverse camera and origin offsets to drawing and hit tests. Header, context menus and player stay in screen coordinates. Each patch resolves source and strip identities at simulation time. Moving a connector cannot change the signal.

Keep the cloud at least 2 mm from the painted console, its grip and lower tabs, and the cable gutter at the rear rail. The collision envelope follows the workspace's millimeter geometry, including the tab extensions drawn by `paint.cpp`. For patched inputs, derive the gutter lane from the same socket center and `0.179` lane scale used in `ui/patch.cpp`; the routed curve reaches `back - 14`, where `back = desk.y - 36 - lane`. Add the cable's outer 6.6 mm stroke radius and 1.6 mm shadow offset to that boundary. Reserve the outer cheek turn on both sides so moving a source across the desk cannot change the keepout underneath it. Use swept rectangle motion for both desk and cloud drags: stop at first contact, then allow movement along the edge. Bound cloud resizing against the same obstacles. Re-run the clearance check after layout growth, arrangement, source movement, patch changes and session restore so old saved coordinates are repaired before display.

Transport view state only animates the player size. Both windows read the same clock, with millisecond formatting and a one-second playback lamp cycle.

## Output loss and recovery

Each output stream has a lock-free loss flag. A stop or reroute notification, a hardware error, or a callback gap longer than one second or eight periods (whichever is greater) latches silence. A late callback cannot clear it. Intentional teardown disarms detection first. A normal driver reset has its own request path.

The control thread polls loss before handling a reset. The shared transport pauses at the last rendered frame, the test tone stops and the audio clock remains frozen. Only an explicit device choice may reopen the output, including System Default. A failed choice stays offline. On success the engine resets its fades, limiter and pending commands, then waits for Play. The silent example continues to use its independent clock.

## Portable sessions

The UI captures a version 2 `.clsession` snapshot including the console name. Version 1 opens with the numbered default and activates its stored processing settings. Channel EQ values remain normalized in sessions. Existing non-flat positions load unchanged and map to the revised ±18 dB calibration. A background job resolves source files, maps each distinct stem to one portable name under `Audio/`, and writes a separate folder or ZIP. Both outputs use relative paths only. No samples, filesystem operations or compression enter the audio callback. Collect and export leave the open document and its saved fingerprint alone.

Archive import uses miniz to read one root session and its referenced stems into a fresh sibling folder. Only regular files with portable paths are accepted. A failed job removes its own incomplete output. A successful import goes through the normal session loader, decoder and Recent Sessions list. The ZIP remains an independent handoff copy.

## Follow one control from definition to pixels

1. [console.cpp](../src/core/console.cpp) reads the three [studio files](CONSOLES.md), validates them and defines control calibration. Keep a stable ID for each physical parameter across reloads. A channel number printed on a strip is presentation.
2. [layout.cpp](../src/core/layout.cpp) composes the selected templates in millimeters. Use the generated geometry for painting, hit tests and camera targets. Derive master origins and desk bounds from strip widths and row count. An additional send moves everything below it together.
3. [desk.cpp](../src/ui/desk.cpp) handles the viewport, pointer gestures, shortcuts, edit sessions, file changes, captures and native checks. Control changes enter the model by ID. Keep session-only state out of the shipped files.
4. [simulation.cpp](../src/core/simulation.cpp) computes signed illustrative levels and monitor snapshots. Meter readings reflect the selected bus. The view must never reconstruct a route or hold an audio buffer.
5. [paint.cpp](../src/ui/paint.cpp) loads the reusable kit and draws the surface, silkscreen, components, indicators and transient readouts. Animation follows elapsed time. Keep Visage integration behind `src/ui/` and operating-system calls under `src/platform/`.

For example, changing an AUX tap involves the send definition, the generated PRE control, the simulated tap and a routing test. Changing the shade of that knob involves a material, its exported PNG and a visual comparison. Neither change needs a widget per strip.

## Build and reload boundaries

- [CMakeLists.txt](../CMakeLists.txt) pins JSON 3.12.0, `miniaudio` 0.11.26 (`MIT-0`, including bundled `dr_wav`/`dr_flac`/`dr_mp3` decoders and resampler), Steinberg GPLv3 ASIO SDK headers (`496a0765`, Windows `CONSOLE_ASIO=ON`), and Visage `c4b9f297693f1241c12312f4d3121c1c4b4017c5` (with reproducible patches `tools/sprite.patch`, `tools/order.patch`, and `tools/dragdrop.patch`). Keep local patches reproducible from a clean build. Never maintain changes solely in a downloaded dependency folder.
- Save the JSON or a referenced PNG to trigger validation after the edit settles. Preserve the camera, names and surviving parameters on successful reload. Keep the last working kit and show a diagnostic on failure. Verify both paths. Restart for changed fonts, logos and compiled code.
- Keep core, DSP, and audio logic testable with `CONSOLE_UI=OFF`. [Desk checks](../tests/desk.cpp) exercise the model and layout; [Audio engine checks](../tests/audio_engine.cpp) verify zero-alloc DSP, routing truth tables, true analog `0 VU = -18 dBFS` calibration, generalized `+48V`, brickwall limiting, decoding/resampling, and mock-backend orchestration; [Artwork checks](../tests/artwork.cmake) validate manifest fields and export headers. Only the native checks exercise texture decoding, input and GPU presentation.

See [Studio](STUDIO.md) for reproducible commands and [rendering](GUI_PROTOTYPE_PIPELINE.md) for the asset boundary. [Earlier proposals](history/ARCHITECTURE.md) are archived.

## Manual input patching

Workspace sources and physical sockets form a one-to-one patch map, initially empty.
Source identity is track ID and channel, or live index. Socket identity is the generated
strip ID and input role. Reconcile both sides on imports, removals and desk changes.
The session supplies independent silent channel envelopes. The patch model applies
nominal level, simulated phantom requirements, MIC/LINE selection and L/mono
normalization before the existing strip processing. A right plug breaks normalization
even when silent. The hardware-only art preview retains its synthetic test signals, and headless capture/verification runs never open an OS audio device.

## Source activity and identity

The session produces a normalized envelope per source channel. Capture it once per
simulation step in a SourceLevels snapshot, after track ON state and gain (and non-destructive
clip `sourceOffset` trimming) but before patches, nominal dBu, phantom, MIC/LINE and input trim.
Both the five-lens activity meters and the patch bay read that same snapshot. Live activity is
deterministic and independent of transport. Track reordering mutates only track list order while
preserving stable `TrackId`s, Source Cloud properties, and patched cables. The illustrated icon
is presentation metadata on the stable source ID. It has no electrical effect. The demo Keys
track uses two deterministic envelopes under one track ID. Both follow one clip timeline.
