# ConsoleLab AM2442 teaching desk

The simulator opens directly on the hardware. It is silent and uses deterministic signal envelopes. The timeline previews imported waveform envelopes. There is no audible playback, recording or external audio routing. The previous GUI study in `prototypes/` is independent history.

See [architecture](ARCHITECTURE.md), [definition and routing](CONSOLES.md), [visual standards](UI_UX_DESIGN.md) and the [Cycles workflow](GUI_PROTOTYPE_PIPELINE.md) for the implementation contract.

## Windows quick start

From this worktree run `.\run.cmd` in PowerShell. This uses Git, CMake 3.24 or newer, Ninja, and the x64 C++ toolchain with the Windows SDK. The first build fetches dependencies. Close the running binary before relinking. Use `.\run.cmd --build-only` to skip launching.

You can open `build/ConsoleLab.exe` directly. Keep `Lato-Regular.ttf` beside it and `studio/` in the parent directory or beside the executable. For a development build, leave the original studio folder in place. A startup failure writes `error.txt` in the binary directory.

| Gesture | Result |
|---|---|
| Drag up or down | Adjust a knob or move a fader. Shift slows the change. Double-click returns to its calibrated position. |
| Click a switch | Latch or release. Amber means active. MUTE and +48V use red. |
| Click tape, type, Enter | Name the input for the session. Escape cancels. Limit 12 characters. |
| Wheel, middle drag or Space + drag | Zoom towards the pointer or pan across the surface. |
| 1, 2, 3, 4 | Full console, four inputs around the last selection, fader bank, master controls. Pan vertically to inspect the rest of a channel. |
| F2 | Choose input count, stereo composition and aux count. Each pair replaces two mono inputs. Apply or cancel. |
| T, F5, F11 | Toggle engineering readouts, force a reload, or toggle fullscreen on Windows. Other platforms use maximize and resize. |
| R, Enter | Restore neutral controls and lower all long faders. Escape cancels. |

## Workspace and Tracks

Press **F3** or **Tracks** to show or hide the separate arranger. Move it by its own title bar. The main title bar holds File, Edit, View, Transport and Help. View toggles dark mode and the dot grid. The shell defaults to light mode. Both themes preserve track identity by hue and number. The stationary transport sits above the workspace, inset from the bottom right.

- **Space** toggles playback of the silent timeline. Space + drag still pans the desk. **K** stops at the current position, **Home** returns to the start and **L** toggles looping. Use the lower-right seek slider or click the timeline ruler. Green play and red stop indicate the shared state.
- Try the five-track Night Session example first. Drop WAV files on either window or use **Ctrl+I** and select files to import. The first successful import replaces the example. Additional imports append tracks. Switch back with File → Load example. Edits live only in memory. Files are read locally and never modified.
- The reader supports uncompressed RIFF WAV with 8/16/24/32-bit PCM or 32-bit float. The worker extracts a peak overview across channels and discards the samples. The overview feeds the silent meter simulation while playing. No audio device is opened.
- Use the header dropdown to assign a strip, drag its source level, double-click for unity or use **M** and **S**. Destinations follow the current physical strip order. Tracks beyond the available inputs start unassigned. Mute wins over solo.
- Drag across the top ruler to set a range, then drag either handle. Use Bars & Beats or Seconds, the tempo and meter menus and the zoom buttons. Scroll vertically for more tracks, Ctrl + wheel to zoom and Shift + wheel to scroll through time. Move clips within the arrangement where space permits. Select a header or clip to reveal Remove for the selected track.
- **F1** shows shortcuts. Launch with `--preview` for both windows. Use `--workspace-shots build/workspace` for reproducible native workspace images and interaction checks. The hardware-only camera captures remain available for component review.

## Console definition

`studio/console.json` selects 12, 16, 22, 24 or 32 inputs. Each preset lists mono and stereo counts. The default has 16 standard mono strips with inserts followed by stereo-capable 17/18, 19/20 and 21/22, giving 19 physical strips. Every input has a −20 dB PAD ahead of gain, a 100Hz HPF, XLR-only +48V and MIC/LINE. The lit MIC button selects XLR and the raised button selects LINE. On pairs, MIC uses mono PAN and LINE uses stereo BAL. Inserts are normalled through with no external gear. Phantom and insert bypass illustrate switch state without changing level.

All line and main outputs sit in the top bay. Subgroup pairs sit above the AUX and FX jacks, MAIN sits over the control room pair, and the PHONES jack sits above its level knob in the MONITOR column. This column sits to the right of the send masters. CONTROL ROOM is above PHONES where space allows. Shorter layouts put the stations side by side while preserving jack clearance. The send rows retain level, MUTE and AFL controls.

AUX 1 and 2 start post-fader and have individual PRE switches. AUX 3 and 4 are fixed pre-fader. PRE taps precede mute and fader. The fifth send is always post. Its master feeds a silent built-in effects model with a detented selector and a shared continuous VALUE control. The stereo return has its own fader, MUTE, independent MAIN, 1-2 and 3-4 assignments, AFL and post-return sends to each configured AUX. The post-fader wet signal enters assigned groups before their masters. Only MAIN starts assigned. AUX sends remain independent of assignments and cannot feed FX.

The slashed circle above each input's assignment stack reverses polarity on the whole strip, including both sides of a pair. The simulator sums signed envelopes before measuring magnitudes. Inverting a single isolated signal preserves its indicated level. Cancellation in a mix is illustrative because the prototype has no audio waveforms.

The channel and FX return switches marked 1-2 and 3-4 assign to SUB 1-2 and SUB 3-4. Odd faders control left and even faders control right. Each side has independent gain and a unity double-click reset. Each pair shares a painted legend, MUTE, MAIN assignment and stereo AFL. Both the group jacks and AFL follow the two faders even with the pair unassigned from MAIN.

The standard four-send master bay is 190 mm wide. The FX return and MAIN use independent `returnLane` and `mainLane` widths of 34 and 30 mm. Each 56 mm subgroup pair keeps its 2 mm cap gap. `groupGap` leaves 4 mm before each pair and `mainGap` leaves 6 mm before MAIN. The panel expands when the selected widths, output sockets or multi-column effects directory need more room.

MUTE, DIM and MONO stack to the left of CONTROL ROOM, in that order. All three switches use the same 11 × 7 mm housing. MUTE has a dedicated red illuminated cap. MUTE silences only the control room outputs after monitor selection, independent of DIM and MONO. The shared meters, phones and program mix remain active during MAIN, AFL and PFL monitoring. The single PHONES MONO sits to the left of PHONES at the knob center height. `monitorKeyOffset` sets the horizontal distance from each knob to its buttons (19 mm), and `monitorKeySpacing` sets the vertical distance between neighboring CONTROL ROOM buttons (11 mm). Leave at least 18 mm from the PHONES switch to the CONTROL ROOM knob when changing the knob spacing.

The subgroup list in the definition retains its internal identifiers. Order determines the printed numbers. Each group now has separate .left.level and .right.level control IDs. The subFaderGap layout setting is the edge clearance in millimeters between adjacent 12 mm caps. The AM2442 wordmark uses original vector lettering in studio/AM2442.svg.

Direct MAIN and both subgroup paths sum independently. The seven-band EQ feeds MAIN when the destination button is in and AUX 1/2 when out. Bypass disables its effect in either position. Phones, control room and the stereo meters follow summed input PFL first, then summed output AFL, then MAIN. AFL reflects output processing, level and mute. Listening never changes the program mix. CONTROL ROOM and PHONES each have their own MONO button. It feeds the average of the selected left and right signals to both sides. DIM reduces the control room by 20 dB. These controls follow monitor selection and leave the shared meter readings, routing and other output untouched.

The console definition and layout generate stable control IDs and millimeter geometry. The Visage wrapper dispatches parameter changes and renders snapshots. The headless simulation uses deterministic envelopes, with no real-time audio thread. LED and key brightness follow separate elapsed-time envelopes. Switch logic responds immediately.

The five MID FREQ marks are 100Hz, 300Hz, 1kHz, 3kHz and 8kHz. Each adjacent pair uses logarithmic interpolation across a quarter of the travel. Double-click returns to 1kHz. The red two-digit display centered above SELECT and VALUE indexes the printed directory in console definition order. The matte effects panel includes the directory, with up to ten programs per column. The default list is two columns of eight. Kessler-Vogt Labs is a fictional effects credit with original lettering. The controls have a warm cream finish. The PROGRAMS directory uses white lettering and rules on burnt orange enamel. The `fxShift` setting moves the processor controls to the left in millimeters. `fxPaint`, `fxAccent` and `programPaint` control the cream enamel, accent ink and directory background. Neither processor knob shows a temporary readout. The effect selector snaps to each program. Changing programs leaves VALUE in its physical position. The first TAP press flashes the amber lamp. Subsequent presses set its repeating beat over 30–300 BPM, averaging up to four nearby intervals. A gap longer than two seconds starts a fresh sequence on the next tap. The lamp illustrates tempo without changing the program number, VALUE or audio. Zeroing the board clears the clock.

AUX and FX send controls use a logarithmic taper from silence through the marked 0 dB position near two o’clock to +10 dB. The mark aligns with rotary frame 48. Masters start at unity. A red indicator under each gain knob mirrors that input’s +48V switch. A left socket marked L (mono) accepts the single line input on stereo strips. The graphic EQ route legend shows the low switch position for MAIN and the raised position for AUX 1/2.

To migrate an earlier definition, combine stereo utility and stereo line counts into a single pair count. The templates now use an insert flag in place of the old source options. Each send entry specifies a fixed pre-fader tap or a switchable post-fader default. Keep the FX row separate. The two-position GEQ destination is independent of bypass.

## Materials and iteration

The shared L/R meter has twelve lenses per side at 0, −2, −4, −6, −9, −12, −18, −24, −30, −36, −48 and −60 dB. PFL and AFL indicators identify the monitored mix. Regenerate its Cycles components with the part names `meterOff`, `meterGreen`, `meterAmber` and `meterRed`.

The GEQ tab base measures 4.2 × 9.6 mm inside a 6.2 mm opening. The well extends 6 mm past the calibrated stops for cap clearance. LED attack and release default to 17 and 33 ms to cover 90% of a change. Key lighting uses 25 and 45 ms. The four settings are editable in the layout file. One masking tape strip spans the inputs. The renderer repeats only the center of a Cycles paper tile, leaving a distinct torn edge at each end. Regenerate with the `tape` part selector. `tapeHeight` sets its height and `tapeTint` adjusts its color. The paper extends beyond both outer inputs by `tapeOverhang` (3.5 mm), including the extra writing area. Click an end to name the nearest strip. Each input keeps its own name. The output legends are printed directly on the panel. Permanent Marker provides the broad felt-tip lettering, with Shantell Sans for extended scripts. Both fonts are documented in the dependency inventory.

`studio/layout.json` controls millimeter dimensions, normalized column positions, lettering, six-digit RGB inks, overhead lighting and interchangeable sprite names. The desk uses a common physical scale, independent of the monitor pixel pitch. Defaults include 36 mm spacing, a 15.3 mm knob skirt, a 6.35 mm phone socket bore, round XLR housings, 12 × 23 mm caps, 21 mm tape and 120 mm travel. The live layout sets center distances in mm with `compToHigh` (26), `lowToSend` (30), `fxSpacing` (32), `monitorSpacing` (42) and `phonesClearance` (32). Set `throw` to 100 for the shorter layout. Tick positions, readouts and the taper use the same normalized calibration table. The bottom stop is silent.

`studio/assets.json` gives each asset a relative file, frame count, square field width and center offsets in millimeters. The field includes shadow padding. A rotary sheet is an 8 × 8 grid with frame 32 at center. Cycles rotates the actual grip and pointer through 270 degrees under fixed lighting. PNGs decode once per change. The renderer computes alpha-weighted mip levels at load time, selects a level for display density and samples it on the GPU via the small Visage sprite patch. The panel and gradient remain fixed to the desk when panning.

Save any of the three JSON files or a referenced PNG. The watcher polls every 250 ms and waits about 320 ms after the latest edit. Valid changes preserve the camera, named tape and surviving control IDs. Invalid edits leave the last working version visible and display a diagnostic. F2 and tape edits are session-only. An explicit on-disk topology change replaces the session layout.

Use the [isolated draft and final export commands](GUI_PROTOTYPE_PIPELINE.md) from the repository root. The exporter targets a studio folder relative to the script. Running a draft in the source tree replaces final artwork.

## Verification

The `desk` test covers model behavior and generated layout. The `artwork` test checks the manifest and PNG headers. Run it independently with `cmake -P tests/artwork.cmake`. A native capture is still required to review decoded pixels and optical alignment.

For headless tests with no GPU, window or audio device, use a C++20 toolchain and run

```sh
cmake -S . -B build-core -DCONSOLE_UI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```

From a built Windows worktree, run these checks with the shipping definitions and a GPU available.

```powershell
ctest --test-dir build --output-on-failure
Start-Process ./build/ConsoleLab.exe -ArgumentList '--capture','build/shots' -Wait
Start-Process ./build/ConsoleLab.exe -ArgumentList '--capture-4k','build/shots' -Wait
Start-Process ./build/ConsoleLab.exe -ArgumentList '--verify','build/perf' -Wait
Get-Content build/perf/checks.txt
```

The `--capture-4k` option saves a 4096 × 3168 full desk as `ConsoleLab-AM2442-4K.png`. Views 9 and 16 cover the spring-retained MIC and main output sockets. The first four numbered PNGs correspond to the camera keys at a fixed simulation time. Views 10 and 19 show the PAD and polarity controls. Views 20 and 21 compare the control room and phones switches. Views 25 and 26 show both ends of the tape. Views 27 and 28 show the effects unit and monitor bay. Views 29 and 31 compare the pressed and raised control room mute. Views 22–24 show the AM2442 branding, paired output faders and input assignments. Views 6 and 12–14 show the send masters, EQ, processor and return assignments. Views 11 and 17 compare PFL and MAIN metering. View 18 shows the shortest AUX configuration. Compare [reference views](UI_UX_DESIGN.md#review-the-result) before accepting visual changes. The timing loop measures windowless 1920 × 1080 throughput including a final readback. CPU submission percentiles exclude that readback. Monitor synchronization and screen-sharing overhead are outside the test.
