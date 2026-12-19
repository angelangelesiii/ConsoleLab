# AM2442 definition and routing contract

Use [the live definition](../studio/console.json) as the source of values, [the loader](../src/core/console.cpp) for validation and [Studio](STUDIO.md) for classroom behavior. [Historical schemas](history/CONSOLES.md) do not describe accepted input.

## Three files, three responsibilities

| File | Owns | When extending |
|---|---|---|
| `studio/console.json` | Input presets, templates, buses, frequencies and effects | Update validation, generation, routing and headless cases together |
| `studio/layout.json` | Millimeters, relative column locations, colors, asset choices and response times | Update layout parsing, bounds, hit tests and [visual standards](UI_UX_DESIGN.md) |
| `studio/assets.json` | Per-part relative PNG path, frames, field and offsets | Keep the [export recipe](GUI_PROTOTYPE_PIPELINE.md), renderer and artwork check consistent |

All three must load as a compatible set. Use UTF-8 and forward slashes. Test changes with the shipping files first, then F2 overrides. F2 edits and handwritten names stay in the session.

## Generating a desk

The audio path follows trim, switchable 100 Hz high-pass, optional compressor, EQ and polarity before the PFL and PRE taps. Channel EQ bands span ±18 dB with 0 dB at normalized position `.5`. The low and high shelves center at 120 Hz and 12 kHz. Preserve normalized session values, including non-flat positions, so controls recall at the same position under the revised gain calibration. The high shelf uses slope 0.75 for a gradual transition around 5 kHz. The mid bell widens on boosts and narrows on cuts. From Q 0.95 at center it reaches 0.80 at +18 dB or 2.75 at −18 dB. It uses the five sweep anchors or a fixed 2.5 kHz center. Stereo channels share control values and maintain independent histories. Each graphic band holds its width across gain changes. The selected master pair receives graphic EQ before its level and AFL taps.

The post-fader FX bus feeds a dry output and the processor in parallel. Only the processed stereo signal enters the return. Return sends to mono buses sum the legs at half gain each. The return cannot feed its own FX send.

- `inputs` selects a preset keyed by the input count as a string. Each value is `[mono, stereoPairs]`. Require `mono + 2 × stereoPairs = inputs`. The physical strip count is `mono + stereoPairs`. Number mono inputs first and continue with consecutive pairs.
- The factory presets are 12 → [6,3], 16 → [8,4], 22 → [16,3], 24 → [12,6] and 32 → [20,6]. The default has 19 physical input strips. Inputs 13–16 remain standard mono. Treat all three pairs identically through 21/22.
- `templates.mono_mic_line` uses sweep EQ, compression and insert. `templates.stereo_line` uses fixed-mid EQ without compressor or insert. Each pair switches between mono MIC with PAN and stereo LINE with BAL. Preserve empty processing space so the lower rows align.
- `auxRange` spans 2–4. `aux` selects the active prefix of `sends`. The first two entries are `switch` and start post. The remaining entries are `pre`. The dedicated FX bus follows the last AUX. Generate master and return controls from the same count.
- Subgroup IDs A and B remain stable inside the model. Their order yields SUB 1-2 and SUB 3-4. Each has independent `.left.level` and `.right.level` plus shared MUTE, MAIN and AFL. Inputs and return can independently assign to MAIN, 1-2 and 3-4.
- `midHz` contains five anchors. `graphicHz` defines the seven GEQ labels. The 2–32 `effects` entries are `[name, parameter, unit, minimum, maximum]`. One-based order drives the detents, two-digit display and printed directory. Keep names readable in the generated columns. VALUE stays at its physical position when SELECT moves. A tap-capable delay appends two fields `[tap minimum ms, tap maximum ms]` to its five standard fields. Its knob controls feedback in percent (maximum 75), and the independent `fx.time` session value is in seconds. Programs with only five fields ignore TAP. The momentary switch itself never drives an audio parameter.

## Physical input model

Generate `.xlr` and `.line` ports per strip, plus `.right` for stereo, and stable output socket IDs (`main.l`, `main.r`, `room.l`, `room.r`, `subA.l`, `subA.r`, `subB.l`, `subB.r`, `aux1.out`..`aux4.out`, `fx.out`, `phones.jack`). The left LINE jack normalizes to the right until a right plug is present (even if silent). A mono insert is outside this patch map. The switch gates MIC versus LINE before trim, PAD, PFL and subsequent processing.

The real-time audio engine uses true analog voltage calibration: **`0 dB VU` (`+4 dBu` nominal) = `-18 dBFS`**, with `+18 dB` headroom to the **`+22 dBu` (`0 dBFS`)** analog clip rail and strip `SIG` red clip lighting at **`-3 dBFS` (`+19 dBu`)**. The shared `GAIN` knob is dual-scale (`0.0` to `+50.0 dB` in `MIC` mode; `-20.0` to `+30.0 dB` in `LINE` mode, with `0.0 dB` unity at `0.40`). Sources with `requiresPhantom == true` (default on condenser mics, available on any source for active DI boxes or custom gear) output exact silence unless patched to a balanced `XLR` input with `MIC` selected and that strip's `+48V` switch ON. For the silent envelope demo (`simulate()`), the legacy deterministic envelope scaling remains active alongside live demo envelopes.

The **Hold peaks (3 sec)** switch uses the stable control ID `meter.hold`. Its default and reset values are both off. Sessions store this switch with the other controls. The [held LEDs](reference/peak-hold.png) and their independent timers are transient. Peak hold uses the existing `meterDb` thresholds and has no audio parameter or routing effect.

## Routing invariants to test

| Exercise | Expected result |
|---|---|
| Lower or mute an input with PRE and POST active | PRE and PFL remain audible in the simulated monitor path. POST, FX and normal program sends fall silent. |
| Invert one isolated channel | Signed contribution flips and its magnitude stays constant. Mixed paths can cancel. |
| Assign directly and through a subgroup feeding MAIN | Contributions add. Moving the odd group fader affects left, the even one affects right. Group AFL and output remain available with MAIN released. |
| Route FX return to a subgroup | The wet signal enters before group level, after return mute and fader. Return sends can feed AUX, never FX. Only MAIN starts assigned on the return. |
| Switch the GEQ | In selects MAIN, out selects AUX 1/2. Bypass works in both positions. |
| Select several AFLs then several PFLs | Sum each listen bus. PFL takes priority, then AFL, then MAIN. Program routing stays intact. |
| Activate CONTROL ROOM MUTE, DIM or MONO | Apply locally after monitor selection. PHONES has independent MONO. Shared meters continue to indicate the selected source. |

Run every input preset with two, three and four AUX rows. Include custom compositions, both ends of the tape and invalid reloads. See [verification](STUDIO.md#verification).
