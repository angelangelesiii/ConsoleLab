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

- `inputs` selects a preset keyed by the input count as a string. Each value is `[mono, stereoPairs]`. Require `mono + 2 × stereoPairs = inputs`. The physical strip count is `mono + stereoPairs`. Number mono inputs first and continue with consecutive pairs.
- The factory presets are 12 → [6,3], 16 → [8,4], 22 → [16,3], 24 → [12,6] and 32 → [20,6]. The default has 19 physical input strips. Inputs 13–16 remain standard mono. Treat all three pairs identically through 21/22.
- `templates.mono_mic_line` uses sweep EQ, compression and insert. `templates.stereo_line` uses fixed-mid EQ without compressor or insert. Each pair switches between mono MIC with PAN and stereo LINE with BAL. Preserve empty processing space so the lower rows align.
- `auxRange` spans 2–4. `aux` selects the active prefix of `sends`. The first two entries are `switch` and start post. The remaining entries are `pre`. The dedicated FX bus follows the last AUX. Generate master and return controls from the same count.
- Subgroup IDs A and B remain stable inside the model. Their order yields SUB 1-2 and SUB 3-4. Each has independent `.left.level` and `.right.level` plus shared MUTE, MAIN and AFL. Inputs and return can independently assign to MAIN, 1-2 and 3-4.
- `midHz` contains five anchors. `graphicHz` defines the seven GEQ labels. The 2–32 `effects` entries are `[name, parameter, unit, minimum, maximum]`. One-based order drives the detents, two-digit display and printed directory. Keep names readable in the generated columns. VALUE stays at its physical position when SELECT moves.

## Physical input model

Generate `.xlr` and `.line` ports per strip, plus `.right` for stereo. The left LINE jack normalizes to the right until a right plug is present. A mono insert is outside this patch map. The switch gates MIC versus LINE before trim, PAD, PFL and subsequent processing.

For this silent exercise the envelope multiplier is 0.18 at the nominal reference (−50 dBu MIC, +4 dBu LINE). Multiply by 10 raised to the level difference divided by 20. Simulated condensers require a balanced XLR feed with that channel’s phantom switch on. Live meters use deterministic envelopes independent of the transport. The simulator does not model real input impedance, current or hardware protection.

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
