# ConsoleLab AM2442 teaching desk

The simulator opens on a clean, empty desk and Source Cloud (0 tracks, 0 simulated live inputs, all faders and AUX/FX masters at `0 dB` unity, all routing switches off, controls neutral). Sessions save and load cleanly as `.clsession` files (excluding local system settings such as audio hardware and UI preferences) with a persistent **File → Open recent** menu and interactive **Missing Audio Files** relinking. Imported **WAV, FLAC, and MP3** stems play through a real-time C++20 audio engine (`miniaudio` plus optional native Windows **Steinberg GPLv3 ASIO** support) with full AM2442 routing, output jack auditioning, and unified transport metering. The built-in **Night Session** demo (available under **File → Load example**, with 5 tracks and 10 simulated live inputs) and simulated Live inputs remain envelope-only until audio files are imported. Imported audio runs through the built-in channel processors, graphic EQ and stereo effects. The previous GUI study in `prototypes/` is independent history.

See the [handoff](../HANDOFF.md) for the current build and test results. See [architecture](ARCHITECTURE.md), [definition and routing](CONSOLES.md), [visual standards](UI_UX_DESIGN.md) and the [Cycles workflow](GUI_PROTOTYPE_PIPELINE.md) for the implementation contract.

## Windows quick start

From this worktree run `.\run.cmd` in PowerShell. This uses Git, CMake 3.24 or newer, Ninja, and the x64 C++ toolchain with the Windows SDK. The first build fetches dependencies. Close the running binary before relinking. Use `.\run.cmd --build-only` to skip launching.

You can open `build/ConsoleLab.exe` directly. Keep `Lato-Regular.ttf` beside it and `studio/` in the parent directory or beside the executable. For a development build, leave the original studio folder in place. A startup failure writes `error.txt` in the binary directory.

| Gesture | Result |
|---|---|
| Drag up or down | Adjust a knob or move a fader. Shift slows the change. Double-click returns to its calibrated position. |
| Click a switch | Latch or release. Amber means active. MUTE and +48V use red. |
| Click tape, type, Enter | Name the input for the session (up to 2 lines × 12 characters; `Shift + Enter` inserts a second line). Escape cancels. |
| Wheel, middle drag, Space + drag or Ctrl + Space + drag | Zoom towards the pointer or pan across the surface. |
| 1 | [Fit the whole console](reference/fit-console.png) between the title bar and transport. This also centers the desk after panning. |
| 2 or 3 | Zoom around the pointer to 250% (75 logical pixels per strip) or 500% (150 pixels). |
| W, A, S, D | Move up, left, down or right at a constant screen speed. Diagonals use the same speed. |
| Hold Q or E | Zoom out or in around the pointer. Use **View → Smooth navigation** to turn easing off or on. |
| Drag between linked subgroup caps | The chain cursor with two arrows moves both faders by the same distance. The first end stop limits both. Shift slows the pair. Drag a single cap to change the offset. Double-click the chain to reset both faders to 0 dB, clearing the offset. |
| Backtick or 6 | Backtick fits all devices. Press 6 for the Source Cloud. The View menu also frames the console, selected strips, faders or masters. |
| F2 | Choose input count, stereo composition, aux count and simulated live inputs (0–64). Each pair replaces two mono inputs. Apply or cancel. |
| T, F5, F11 | Toggle engineering readouts, force a reload, or toggle fullscreen on Windows. Other platforms use maximize and resize. |
| R, Enter | Restore neutral controls, turn routing off, keep AUX/FX masters at unity, and lower all faders to −∞. Escape cancels. |
| Ctrl+N / Ctrl+O / Ctrl+S / Ctrl+Shift+S | New session, Open `.clsession`, Save, and Save As (prompts to save unsaved changes when dirty). |

## Sessions (`.clsession`)

- **Save & Open (`Ctrl+S` / `Ctrl+Shift+S` / `Ctrl+O` / `Ctrl+N`):** Saves all session-specific state to a schema-versioned `.clsession` JSON file — console topology (`inputs`, mono/stereo counts, `aux`) and simulated live input count, all console controls and 2-line scribble strips, audition target, Tracks arrangement (order, gains, ON states, colors, clip placements/trims/`sourceOffset`, relative + fallback absolute audio paths), Source Cloud properties/icons/hidden states/layout, patch cables, timeline tempo/meter/loop/playhead, and workspace camera position.
- **System settings excluded:** Audio driver/device/sample-rate/buffer/I-O pair/output volume/limiter, dark mode, dot grid, smooth navigation, readouts, fullscreen, transport mini mode, and Tracks view toggles (`Snap`, `Follow`, `Waveform Zoom`, scroll/zoom) are never saved in `.clsession` and remain untouched when loading sessions.
- **Recent Sessions & Unsaved Changes:** **File → Open recent ▸** remembers up to 10 recently opened or saved `.clsession` files in the standard OS user config folder (`%APPDATA%/ConsoleLab/recent_sessions.json` on Windows, `~/Library/Application Support/ConsoleLab/` on macOS, `~/.config/ConsoleLab/` on Linux). Edits mark the title bar with `*` and prompt **Save / Don't Save / Cancel** before `New`, `Open`, `Open recent`, `Load example`, or closing the window. Launching `ConsoleLab.exe <path.clsession>` opens the session directly.
- **Missing Audio Files:** If referenced WAV/FLAC/MP3 files moved or were deleted, opening the `.clsession` presents the **Missing Audio Files** modal with per-file **Locate…**, recursive **Search Folder…** auto-matching, **Load Offline** (preserving tracks, clip placement/trims, Source Cloud properties, and patch cables while marking missing clips visually offline), or **Cancel**.

### Portable sessions and file associations

The [File menu](reference/file-menu.png) offers three ways to share a lesson.

| Command | Result |
|---|---|
| **Save bundle / Collect audio…** | Choose a parent folder. ConsoleLab creates a new project folder named after the session, adds its `.clsession` file to **Open recent**, and copies the referenced stems into `Audio/`. Move the entire folder together. |
| **Export session archive…** | Pick a ZIP filename. The archive contains a root `.clsession` and the referenced audio, ready to send as one file. |
| **Import session archive…** | Choose the ZIP in a writable location. After any unsaved-changes prompt, ConsoleLab extracts a fresh folder beside it, opens the session and remembers the extracted file. Future saves update that copy. |

Collect and export include the edits visible when the command starts. Both preserve the current working file and its unsaved indicator. They copy each distinct source once, including the full original recording behind a trimmed or muted clip. Check the material before sharing. Track names, trims, routing and cues travel with the session. Local device settings and absolute media paths stay out of the package.

Relink missing or offline media before packaging. Same-named sources receive distinct filenames. Existing project folders stay intact, with subsequent copies numbered `(2)`, `(3)` and so on. The ZIP limits are 4,096 stems, 16 GiB of uncompressed audio and 16 MiB of session JSON. The normal playback memory budget still applies when loading. Use **Import session archive…** for ConsoleLab exports. Encrypted ZIPs, external file references and unrelated archive contents are rejected.

The orange mark identifies the app and `.clsession` documents. Ordinary ZIP files keep their existing handler.

- On Windows, run `.\tools\register-session.ps1` from the repository after building. Use `-ExecutablePath` to point at another build. Registration is per user and preserves an existing default. If you move the executable, run the command again.
- On macOS, open `build/ConsoleLab.app` or copy it to Applications. The app advertises the session type to Finder.
- On Linux, run `python3 tools/register-session-linux.py` from the repository in your desktop session. It uses `update-mime-database`, `update-desktop-database` and `xdg-mime`. An optional executable path selects a different build.

### If the audio interface disconnects

Playback pauses in both windows. Press Play to open **Audio Settings**, or open it from **Edit**. Choose a working device, even if you reconnected the same interface. You can explicitly choose **System Default** where available. Close the dialog and press Play when ready to resume. Changing the buffer, switching drivers or plugging the interface back in cannot start playback by itself.

In Audio Settings, press **Up** or **Down** to open and navigate the device list. Press **Enter** to select the highlighted output. **Escape** dismisses the list without opening a device. A second Escape closes the dialog.

## Source Cloud

There is one movable output per audio channel. Each colored playback tag carries a play triangle, track number and name. A stereo track creates separate L and R sources. A live tag has a white dot and a red background. New sessions start empty (0 playback tracks, 0 simulated live inputs); add live inputs in `F2` or load the Night Session example (`File → Load example`) for 5 demo tracks and 10 simulated live inputs. No audio input device is opened.

- Drag the cloud header to move the collection. Drag the grip tab or either wooden cheek to move the desk. Hold Ctrl + Space and drag with the hand to pan the whole workspace. Middle drag and Space + drag still work. A tap of Space alone controls playback.
- Drag a label or connector to move it. Drag a rectangle from blank cloud space to select several sources. Shift or Ctrl/Cmd toggles membership. Drag the selection as a group. Resize from the right edge, bottom edge or lower-right corner. The cloud preserves manually placed sources and stops at their bounds.
- **Arrange** restores automatic reflow on resize. Number puts equal track and input numbers together. Type separates playback from live inputs. Name uses the parent name to keep stereo partners together. Moving any source returns to manual placement. Adding a source uses a vacant position or expands the cloud.
- Right-click a connector (or right-click any member of a multi-selection in the Source Cloud) to batch-edit a preset or change signal type, output connector, balance, microphone type, **`+48V phantom power`** requirement (`Off` / `Required` — works for condensers as well as future devices such as active DI boxes), icon, **linked Track color** (for playback sources, updating the linked Track in Tracks immediately; omitted for Live sources), nominal output, or **Hide & disable** sources. Hidden sources disconnect automatically, stay silent in DSP, and can be restored individually or all at once from the **`Hidden (N)`** drawer in the Source Cloud header. Select Mic to expose Dynamic and Condenser (toggling Condenser/Dynamic updates `+48V` automatically, and `+48V` can also be overridden independently). The slider and step keys cover −80 to +24 dBu in 1 dB increments and scale real audio input levels accordingly.
- Playback starts as balanced line on TRS. Live starts as a dynamic mic on XLR. Choosing TS selects unbalanced operation and choosing TRS selects balanced operation. The source settings and positions last for this session. Right-click a source and choose **Icon** to open the [illustration picker](reference/icon-picker.png). Each source has its own visual override. Automatic uses the microphone type or a hint from the original track name. An unknown line source keeps the connector alone. A manual choice never changes the connector, mic type, sensitivity or level.

The five lenses measure activity at the source before any cable, phantom power or console switch. The bottom three are green at −48, −24 and −12 dBFS. The next is amber at −6 and the top is red at 0. A lit source beside a dark console channel can mean the path is incomplete. Track gain, **ON** state and transport affect playback sources. Live inputs run independently.

The demonstration has five tracks and six outputs. [Keys](reference/tracks-loop.png) has two separate envelopes with one set of track controls. Patch Keys L and Keys R into the L and R line inputs on a stereo strip and select LINE.

### Console options

Click the [lower-right tab](reference/options.png) (`OPTIONS`) to change only the selected desk. **Inherit source names** copies patched source names onto each channel's 2-line scribble strip, wrapping onto two lines or intelligently abbreviating long names (like FOH Sharpie tape), merging matched stereo pairs (`Keys L` + `Keys R` → `Keys`), stacking distinct L/R sources onto two lines, and leaving unpatched strips untouched. **Reset board** lowers faders and bus masters and resets controls while keeping connections. **Clear all connections** removes cables while preserving the mix. Both ask for confirmation. Neither edits tracks, tape names or source properties.

[Set levels](reference/levels.png) applies 0 dB or −∞ immediately. The fader commands cover input channels, the FX return, subgroup sides and MAIN. GEQ sliders are separate. AUX send commands include the FX return’s AUX sends. AUX masters use the rotary unity mark. FX sends are separate from AUX. The other shortcuts center pan and balance, flatten channel and graphic EQ gains, or clear listen switches. Escape returns from the submenu.

### Patching

Start unpatched. Click a connector and then an input, or start at the jack. A playback source needs a playing track. For an immediate signal, click a red live connector then an XLR input with MIC selected. For a condenser, enable that strip’s +48V in the simulator. When using a playback TRS source, plug it into LINE and release MIC. A channel can have both wired. The switch selects one feed. An empty right jack duplicates L on a stereo strip.

Each output drives one jack and each jack accepts one lead. The dialog asks before replacing a connection or using a mismatched connector or signal. Click either end of a connected cable to move that end. Click empty workspace to disconnect or press Escape to put it back. Inserts and output jacks have no matching devices in this exercise.

Hover over a lead to illuminate its path and both plugs. The bottom-left status bar fades after activity. **T** hides optional readouts. Confirmation dialogs stay interactive.

### Output Auditioning & Transport Output

- **Audition any output jack:** The console feeds a single stereo hardware output (`MAIN L/R` by default, indicated by a cyan pulse that fades almost completely between bright peaks around the active jack(s)). **`Ctrl+Click`** (or `Cmd+Click` on macOS) any output jack (`MAIN`, `SUB 1-2`, `SUB 3-4`, `C / ROOM`, `AUX 1–4`, `FX`, `PHONES`) to listen to it (click again to stop auditioning). On stereo pairs (`MAIN`, `SUB 1-2`, `SUB 3-4`, `C / ROOM`), **`Ctrl+Double-Click`** listens to just the clicked leg in dual-mono (centered in both speakers). Mono jacks (`AUX 1–4`, `FX`) play dual-mono; `PHONES` is always stereo. **Right-click** any output jack for the **Output Audition** context menu.
- **Control Room & Phones:** Audition `C / ROOM` or `PHONES` to hear `PFL > AFL > MAIN` solo priority, `C / ROOM` `MUTE`/`DIM`/`MONO`, and `PHONES` `MONO` while `MAIN L/R` remains uninterrupted.
- **Unified Transport Display & Output Volume Popover:** The transport bar combines its digital clock, `IN`/`OUT`/`TOTAL`, a **continuous (non-segmented) stereo loudness meter** (with no `dBFS` label, sticky red **`CLIP`** LED on top, and **`LIM`** limiter badge stacked directly underneath), and a compact status line directly underneath (`<Sample Rate> · <Driver>`, e.g. `48 kHz · ASIO`) inside a single smoked-glass panel. The track seeker is removed from the transport bar (seek directly on the Tracks timeline). A dedicated **Speaker button** beside the display opens a floating **Output Volume popover** (`-∞` to `+18 dB`, double-click resets to `0.0 dB`, Safety Limiter toggle, Clear Clip, and `Audio Settings…`). Collapsing the transport to mini mode retains the **continuous stereo loudness meter at a smaller size** with stacked mini `CLIP`/`LIM` badges alongside the clock and Speaker button.
- **Audio Settings & Windows ASIO:** Open **Edit → Audio settings…** (or from the Output Volume popover) for the single-column Audio Settings modal: select **Audio Driver** (`WASAPI` / `ASIO` on Windows; `CoreAudio` on macOS; `ALSA` on Linux), **Audio Device**, stereo **Output channels** pair, **Input channels**, **Buffer size** (showing calculated ms latency), **Sample rate** (`44.1 / 48 / 88.2 / 96 kHz`), **Show Control Panel** (ASIO), **Test Audio** (`Play` / `Stop` calibrated `-18 dBFS` 1 kHz tone), and **Safety Limiter** (`-0.5 dBFS`).

## Workspace and Tracks

Press **F3** or **Tracks** to open the separate arranger or bring its window forward. Use its close control to dismiss it. Move it by its own title bar. The main title bar holds File, Edit, View, Transport and Help. View toggles dark mode and the dot grid. The shell defaults to light mode. Both themes preserve track identity by hue and number. The stationary transport sits above the workspace, inset from the bottom right.

- Use the chevron at the right end of the player to collapse or expand it. Compact mode keeps the millisecond clock, half-size continuous loudness meter, speaker volume button, transport keys, and Tracks icon. The play symbol blinks while running. IN, OUT and TOTAL share a vertical column when space permits. Long readouts wrap in the lower-left area beside the transport. The loop symbol lights when the loop is enabled.
- Track headers display each track's Source Cloud icon, connector/`+48V` badge (click to open **Source properties…**), illuminated **`ON`** button (green when active; **`Alt + Click`** = **Solo On**, turning only that track ON and all others OFF), gain fader (double-click resets to `0.0 dB`), and a live track activity meter bar (split L/R on stereo tracks). Use the top **`Tracks ▾`** macro menu for **All Tracks On**, **All Tracks Off**, **Selected On (Others Off)**, **Solo On Primary**, and **Select All Tracks** (`Ctrl + A`), plus **`Snap`**, **`Follow`**, and the pop-out vertical **Waveform Zoom** slider (`0%` bottom → `300%` top, double-click resets to `0%`) in the sub-toolbar.
- Select multiple tracks with `Click`, `Ctrl/Cmd + Click`, `Shift + Click`, or `Ctrl + A`. Drag any track header vertically to reorder tracks (including into the open bottom space below the last track) while preserving stable `TrackId`s, patch cables, and Source Cloud properties. Right-click a track header (single or multi-selected) to batch-edit **`Source properties…`** (updating all selected tracks and both sides of stereo tracks in one operation), **Solo On**, **Rename**, choose one of 16 colors across the selection, or remove the selected track(s). Double-click a track name for inline editing (`Enter` saves, `Escape` cancels, `Tab` / `Shift + Tab` steps rows).
- Clips render high-detail dual-layer **Peak + RMS** waveforms with header title strips, and support dragging freely past the previous end of the arrangement into open right arranger headroom (with optional grid **Snap**; hold `Alt` to bypass snap), dragging clips across compatible tracks with live lane/ghost-clip drop previews, non-destructive left/right edge trimming, and right-clicking (or `Ctrl + D` / `Delete`) to duplicate or delete clips. Tracks has no console routing controls; only patched sources feed channel inputs.
- **Space** toggles playback of the timeline. Space + drag still pans the desk. **K** stops at the current position, **Home** returns to the start and **L** toggles looping. Click the Tracks timeline ruler or lanes to seek. Green play and red stop indicate the shared state.
- Try the five-track Night Session example first (silent envelope preview). Drag-and-drop **WAV, FLAC, or MP3** files from Explorer directly onto the **Tracks** window to position them at the exact timeline timestamp (live vertical cyan drop line, ghost clip preview, and timestamp badge), or use **Ctrl+I** (`File → Import audio files…` / `+ Import`) to open the native OS multi-file picker. The first successful import replaces the example and switches the desk to live real-time audio playback. Additional imports append tracks (or drop onto an open non-overlapping lane). Switch back with File → Load example. Files are read locally and never modified.
- The decoder supports uncompressed WAV (8/16/24/32-bit PCM, 32/64-bit float), FLAC, and MP3 via `miniaudio`, automatically resampling to the active audio device's sample rate on a background worker while generating signed peak overview bins for waveform rendering. Stereo and multichannel files retain independent channels and waveform traces.
- Click the numbered ruler to seek. Drag vertically there or roll the wheel over it to zoom around the pointer. Over tracks, use the wheel to scroll, **Shift + wheel** to pan in time, **Ctrl + wheel** to resize lanes and **Ctrl + Shift + wheel** for horizontal zoom. On Mac use Command in place of Ctrl. **E / W** zoom in and out, **Shift + E / W** adjust lane height, **Alt + Z** shows the full duration and **Fit** resets both axes.
- Drag an empty part of the lane above the ruler to make a loop. Drag an end to resize it or the center to slide it. **Shift + drag** inside a loop replaces it. Dragging inside a full-length loop also draws a new range. Double-click the center or press **L** to toggle playback looping. **Shift + L** zooms to the range. The loop turns blue when enabled. The shared display stacks IN over OUT beside the elapsed clock. At narrow widths TOTAL hides first.
- Click the blue timebase, tempo and meter fields inside the Tracks display to open their menus. The same display shows playback state, loop state, track count and import status. Move clips within the arrangement where space permits. Select a header or clip to reveal Remove for the selected track.
- Press **Up** or **Down** to select an adjacent track and scroll it into view. Hold **Shift** to extend the selection. With one track selected, **Enter** starts renaming and **Escape** cancels. A clip’s trim handles are available only at its actual edges, even when zoomed in.
- **F1** shows shortcuts. Launch with `--preview` for both windows. Use `--workspace-shots build/workspace` for 1080p native workspace images and interaction checks. Use `--workspace-4k build/workspace` for 3840 × 2160 images of both themes and separate 1080p Tracks views. The hardware-only camera captures remain available for component review.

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

The five MID FREQ marks are 100Hz, 300Hz, 1kHz, 3kHz and 8kHz. Each adjacent pair uses logarithmic interpolation across a quarter of the travel. Double-click returns to 1kHz. The red two-digit display centered above SELECT and VALUE indexes the printed directory in console definition order. The matte effects panel includes the directory, with up to ten programs per column. The default list is two columns of eight. Kessler-Vogt Labs is a fictional effects credit with original lettering. The controls have a warm cream finish. The PROGRAMS directory uses white lettering and rules on burnt orange enamel. The `fxShift` setting moves the processor controls to the left in millimeters. `fxPaint`, `fxAccent` and `programPaint` control the cream enamel, accent ink and directory background. Neither processor knob shows a temporary readout. The effect selector snaps to each program. Changing programs leaves VALUE in its physical position.

### Stereo effects manual

Click the circled **?** in the effects bay to open the guide. The highlighted program shows the current VALUE setting and, when available, the delay in milliseconds. Click outside, use × or press Escape to close it.

Select Tape Echo, Stereo Delay, Bounce or Echo Plate and [TAP](reference/tap-beat.png) immediately starts blinking at the current repeat interval. The button and amber lamp go dark between beats. The first tap restarts the pulse. Tap again to set the time between repeats. Nearby intervals are averaged over up to four beats, from 30 to 300 BPM. A gap over two seconds begins a new sequence. Beats beyond a program’s maximum use half the interval or a shorter subdivision. The initial delay is 375 ms. The session saves this time independently of the physical knob position. Zero board clears the tap history. Slapback and other very short echoes use VALUE for precise timing.

| Program | Sound | VALUE | TAP |
| --- | --- | --- | --- |
| 01 Chamber | Compact, smooth reflections | Decay 0.2–3 s | — |
| 02 Concert Hall | Spacious, lingering ambience | Decay 1–8 s | — |
| 03 Studio Plate | Even, dense vocal tail | Decay 0.3–5 s | — |
| 04 Drum Room | Short, punchy reflections | Decay 0.1–1.8 s | — |
| 05 Bright Hall | Lively upper frequencies | Decay 1–6 s | — |
| 06 Spring | Resonant splash | Decay 0.25–3 s | — |
| 07 Dark Plate | Soft high frequencies | Decay 0.2–4 s | — |
| 08 Gated Room | Abruptly shortened room | Gate 30–500 ms | — |
| 09 Slapback | One fast repeat | Time 40–180 ms | — |
| 10 Tape Echo | Repeats darken as they fade | Feedback 0–72% | 80–900 ms |
| 11 Stereo Delay | Offset left and right echoes | Feedback 0–72% | 50–1000 ms |
| 12 Bounce | Repeats alternate between speakers | Feedback 0–72% | 100–800 ms |
| 13 Chorus | Two gently moving voices per side | Rate 0.1–1.4 Hz | — |
| 14 Flanger | Short, sweeping comb filter | Rate 0.1–0.85 Hz | — |
| 15 Chorus Hall | Subtle modulation before a hall | Depth 0–100% | — |
| 16 Echo Plate | Echo feeding a smooth plate | Feedback 0–72% | 80–700 ms |

Feedback controls how much echo goes back into the delay. At zero, Bounce plays just its first repeat. Raise feedback to hear it alternate. To hear the flanger’s moving notches, mix the wet FX RETURN with the original channel. FX OUT carries the dry send.

AUX and FX send controls use a logarithmic taper from silence through the marked 0 dB position near two o’clock to +10 dB. The mark aligns with rotary frame 48. Masters start at unity. A red indicator under each gain knob mirrors that input’s +48V switch. A left socket marked L (mono) accepts the single line input on stereo strips. The graphic EQ route legend shows the low switch position for MAIN and the raised position for AUX 1/2.

To migrate an earlier definition, combine stereo utility and stereo line counts into a single pair count. The templates now use an insert flag in place of the old source options. Each send entry specifies a fixed pre-fader tap or a switchable post-fader default. Keep the FX row separate. The two-position GEQ destination is independent of bypass.

## Materials and iteration

The shared L/R meter has twelve lenses per side calibrated to **true analog VU** (`0 dB VU = -18 dBFS`): **+15** (red peak, −3 dBFS), **+10, +6, +3** (amber), and **0, −3, −6, −12, −18, −24, −36, −48** (green). PFL and AFL indicators identify the monitored mix. Regenerate its Cycles components with the part names `meterOff`, `meterGreen`, `meterAmber` and `meterRed`.

Press the blank button beside [**Hold peaks (3 sec)**](reference/peak-hold.png) below the PFL/AFL lights. It lights amber. Each live bar keeps moving while a single LED marks that side’s peak. A hit at the same LED or higher restarts that side’s three seconds. Then the marker falls quickly toward the live level.

Switching the meter source or releasing the button clears both markers. Sessions remember the switch position and start with fresh meters. New sessions and older files without the switch start with peak hold off.

The GEQ tab base measures 4.2 × 9.6 mm inside a 6.2 mm opening. The well extends 6 mm past the calibrated stops for cap clearance. LED attack and release default to 17 and 33 ms to cover 90% of a change. Key lighting uses 25 and 45 ms. The four settings are editable in the layout file. One masking tape strip spans the inputs. The renderer repeats only the center of a Cycles paper tile, leaving a distinct torn edge at each end. Regenerate with the `tape` part selector. `tapeHeight` sets its height and `tapeTint` adjusts its color. The paper extends beyond both outer inputs by `tapeOverhang` (3.5 mm), including the extra writing area. Click an end to name the nearest strip. Each input keeps its own name. The output legends are printed directly on the panel. Permanent Marker provides the broad felt-tip lettering, with Shantell Sans for extended scripts. Both fonts are documented in the dependency inventory.

`studio/layout.json` controls millimeter dimensions, normalized column positions, lettering, six-digit RGB inks, overhead lighting and interchangeable sprite names. The desk uses a common physical scale, independent of the monitor pixel pitch. Defaults include 36 mm spacing, a 15.3 mm knob skirt, a 6.35 mm phone socket bore, round XLR housings, 12 × 23 mm caps, 21 mm tape and 120 mm travel. The live layout sets center distances in mm with `compToHigh` (26), `lowToSend` (30), `fxSpacing` (32), `monitorSpacing` (42) and `phonesClearance` (32). Set `throw` to 100 for the shorter layout. Tick positions, readouts and the taper use the same normalized calibration table. The bottom stop is silent.

`studio/assets.json` gives each asset a relative file, frame count, square field width and center offsets in millimeters. The field includes shadow padding. A rotary sheet is an 8 × 8 grid with frame 32 at center. Cycles rotates the actual grip and pointer through 270 degrees under fixed lighting. PNGs decode once per change. The renderer computes alpha-weighted mip levels at load time, selects a level for display density and samples it on the GPU via the small Visage sprite patch. The panel and gradient remain fixed to the desk when panning.

Save any of the three JSON files or a referenced PNG. The watcher polls every 250 ms and waits about 320 ms after the latest edit. Valid changes preserve the camera, named tape and surviving control IDs. Invalid edits leave the last working version visible and display a diagnostic. F2 and tape edits are session-only. An explicit on-disk topology change replaces the session layout.

Use the [isolated draft and final export commands](GUI_PROTOTYPE_PIPELINE.md) from the repository root. The exporter targets a studio folder relative to the script. Running a draft in the source tree replaces final artwork.

## Teaching with the built-in processors

Use the [eight measured EQ plots](eq/README.md) to compare cuts and boosts, sweep the mids and show how a low shelf interacts with the high-pass filter.

1. Import a stem and patch it into LINE. Release MIC, assign the strip to MAIN and play the transport. Select C/ROOM L/R and press the strip’s PFL to hear processing before the fader. The compact upper-right display identifies the device, physical output and signal. PFL wins over AFL, then MAIN resumes. Selected mono legs show one jack. Paired stereo outputs show both jacks. PHONES shows one jack marked STEREO.
2. Compare the 100 Hz high-pass filter (12 dB per octave) with LOW. Boosts peak at 40 Hz on LOW and 15 kHz on HIGH. Listen for the change in the low mids and upper mids, then try a cut. Both cuts taper gradually toward the ends of the spectrum. The controls sweep continuously through ±18 dB. Earlier sessions keep the saved knob positions, so listen again before reusing a mix. Turn COMP clockwise on a mono strip to lower the threshold, increase the ratio and add makeup gain. The amber GR light follows actual reduction. EQ follows compression. Mid boosts widen gradually and deeper cuts narrow around the chosen frequency. Stereo mids stay at 2.5 kHz.
3. Try a boost on the seven-band graphic EQ and switch ROUTE between MAIN and AUX 1/2. BYPASS works in either position. Each band keeps its width as gain changes.
4. Raise the strip FX send and assign FX RETURN to MAIN. Listen to the dry FX output separately from the stereo wet return. Compare the eight reverb programs, four delays, Chorus, Flanger, Chorus Hall and Echo Plate. The FX return cannot feed its own send. Pause lets tails decay. Stop and rewind fades them out.
5. Click the tab below the left edge of the board or choose **Options → Rename console**. Type a name and press Enter. Escape cancels. Clearing the field restores **Mixing Console 1**. The display follows the name and sessions, collected bundles and ZIP archives carry it.

Version 2 saves the console identity and display name. Opening a version 1 session activates all stored processing. ConsoleLab shows a one-time local notice because the mix may sound different. Save a separate copy to keep an original for an older build.

## Verification

The `desk` test covers model behavior and generated layout. The `session_package` test checks moved bundles, ZIP round trips without the source files, collisions, missing media and invalid archives. The `artwork` test checks the manifest, PNG headers and app icon resources. Run it independently with `cmake -P tests/artwork.cmake`. A native capture is still required to review decoded pixels and optical alignment.

The `audio_engine` test uses simulated devices for loss, reselection and playback, and checks the shared conversion budget. The `audio_stress` test exercises snapshot changes, control smoothing, sample rates and different block sizes. It checks for invalid output and heap activity and reports callback timings. Use `ctest --test-dir build-core -R audio_stress -V` to see them.

For headless tests with no GPU, window or audio device, use a C++20 toolchain and run

```sh
cmake -S . -B build-core -DCONSOLE_UI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```

On macOS and Linux, CTest skips the native audio-device enumeration probe so the suite can run without an audio service or hardware. The DSP, decoder and audio-engine tests still run through `NullAudioBackend`.

### Cross-platform build gate

The [GitHub Actions CI workflow](../.github/workflows/ci.yml) runs manually. Pushes and pull requests leave it idle. When preparing an installer, open **Actions → CI → Run workflow**, select the revision to validate and confirm the Windows, macOS and Linux jobs all pass. Each job builds the Release GUI (`CONSOLE_UI=ON`), runs headless CTest and uploads the executable as an artifact. Until then, record local development results separately and leave hosted compatibility unverified.

When asked to “check Linux and macOS compatibility,” use this hosted workflow on the current branch or PR and wait for all three matrix jobs to complete. A queued run, static review, or Windows-only build does not count as that check.

#### Hardware checklist for installer readiness

Repeat on Windows (WASAPI and ASIO), macOS (Core Audio), and Linux (ALSA and PipeWire). Record the build, OS, device, driver, buffer, sample rate and observed errors for each run.

1. Start at a low monitoring level. Play a patched stem and loop a passage. Confirm the desk and Tracks agree on position. Change buffer size and sample rate, switch drivers where available and check for clicks, stalled playback, memory growth or a wrong output pair.
2. Disconnect the playing endpoint. Confirm silence, a held cursor in both windows and an offline message. Reconnect without selecting it. Check that neither the interface nor the computer speakers start playing. Repeat during Test Audio.
3. Try a missing endpoint, then explicitly select a working endpoint. Confirm the tone stays off and only Play resumes the stem. Repeat with System Default where available. Some ASIO drivers can conceal device loss while still delivering callbacks.
4. On a laptop with integrated graphics, share a 1080p window during metering and fader moves on the 32-mono layout. Record live frame times and audio underruns separately from the windowless benchmark.

If a platform's GUI build is genuinely blocked by a dependency, keep that platform in the matrix and use an explicit `CONSOLE_UI=OFF` headless build and CTest fallback. Comment on the exact dependency limitation in the workflow and report the platform as headless-only. Do not remove the platform check or describe it as a full GUI build.

The current Ubuntu GUI build may print `-Wmaybe-uninitialized` diagnostics from the pinned upstream glslang sources under `build/_deps/glslang-src`. ConsoleLab targets use `-Wall -Wextra -Wpedantic`; keep project-source warnings fixed and do not suppress dependency warnings globally. Recheck this note if the dependency revision or diagnostics change.

From a built Windows worktree, run these checks with the shipping definitions and a GPU available.

```powershell
ctest --test-dir build --output-on-failure
Start-Process ./build/ConsoleLab.exe -ArgumentList '--workspace-shots','build/workspace' -Wait
Get-Content build/workspace/workspace-checks.txt
Start-Process ./build/ConsoleLab.exe -ArgumentList '--capture','build/shots' -Wait
Start-Process ./build/ConsoleLab.exe -ArgumentList '--capture-4k','build/shots' -Wait
Start-Process ./build/ConsoleLab.exe -ArgumentList '--verify','build/perf' -Wait
Get-Content build/perf/checks.txt
```

The workspace checks capture `patch.png`, `trace.png`, `side.png` and `confirm.png` using test-only connections. Review `instruments.png` and `icon-picker.png` for the source artwork. Check `options.png`, `levels.png` and `small-options.png` for the console actions and minimum window size. The normal workspace always opens unpatched.

The `--capture-4k` option saves a 4096 × 3168 full desk as `ConsoleLab-AM2442-4K.png`. Views 9 and 16 cover the spring-retained MIC and main output sockets. The first four numbered PNGs correspond to the first four View menu presets at a fixed simulation time. Views 10 and 19 show the PAD and polarity controls. Views 20 and 21 compare the control room and phones switches. Views 25 and 26 show both ends of the tape. Views 27 and 28 show the effects unit and monitor bay. Views 29 and 31 compare the pressed and raised control room mute. Views 22–24 show the AM2442 branding, paired output faders and input assignments. Views 6 and 12–14 show the send masters, EQ, processor and return assignments. Views 11 and 17 compare PFL and MAIN metering. View 18 shows the shortest AUX configuration. Compare [reference views](UI_UX_DESIGN.md#review-the-result) before accepting visual changes. The timing loop measures windowless 1920 × 1080 throughput including a final readback. CPU submission percentiles exclude that readback. Monitor synchronization and screen-sharing overhead are outside the test.
