# AM2442 visual standard

**The target is a physical teaching console seen from above.** A student should recognize the signal path by row, tell a latched switch from a raised one, and read a fader against its own scale. Keep the slight relief, material variation and warm overhead light visible when zoomed in. At desk scale the repeated rows and activated controls should lead the eye.

![Approved full desk](reference/view1.png)

These are native application captures. Open each PNG at original size when comparing detail. The default values below describe the approved configuration. Read them from [layout.json](../studio/layout.json) and the [generated layout](../src/core/layout.cpp) in code. Retain the proportions through alternate configurations. For changes in a component's actual material, use the [render recipe](GUI_PROTOTYPE_PIPELINE.md).

## Surface, light and ink

| Feature | Standard |
|---|---|
| Surface | Finely textured graphite enamel `#39393c`, lighter fader bed `#515155`, dark rail `#242528`. Continuous grain across strip boundaries. Rounded light falloff at the top and bottom suggests a rolled enclosure. |
| Light | Soft upper-left key, subtle fill, restrained shadows falling to the lower right. Apply the vertical wash once in desk coordinates. With `overhead = 21` the offset is `round(21 × (0.68 − y / height))`. Keep it stationary under pan and zoom. |
| Edges | 15 mm walnut cheeks, longitudinal grain and dark seams. No ornamental frames around the XLR sockets. |
| Printing | Warm white `#f4f1e9` with Lato Regular. Nominal legend 2.84 mm, scale 2.24 mm. Draw live text, ticks and symbols at the current scale. Keep HPF and polarity strokes the same ink as other button legends in each state. |
| Identification | Original [ConsoleLab AM2442 lettering](../studio/AM2442.svg) across the master band. Width is 87% of the minimum of bay width minus 18 mm, 176 mm and six times band height. Preserve the orange accent and breathing room. |

Keep all components orthographic. The slight camera elevation in the offline renders reveals the edges of the hardware. Do not introduce perspective convergence, a separate light per channel, broad dark halos, screen-space gradients or floating digital panels; the soft cyan audition glow is the deliberate exception. Keep the physical hardware free of recording controls, cables and outboard units. The application layer has a single 34-unit charcoal title bar and an inset, fixed transport. The neutral dot grid and gradient belong to the canvas. Use a light Tracks surface by default, with a dark alternative under View. Reserve color for clip identity and transport state, and always provide an icon or label. Both windows share the same timeline. See [Studio](STUDIO.md#workspace-and-tracks).

## Physical grid and color language

One design unit is one millimeter. The viewport determines pixels per millimeter. Scale every component, its lettering and its hit area together. The PNG field includes transparent padding and shadow. Never use it as the diameter of a control.

| Part | Construction and spacing |
|---|---|
| Input bank | 36 mm pitch, 22 mm base row, 81 mm jack region. Every strip knob is centered at half pitch. Use the same lower row origins across mono and stereo templates. |
| Connectors | Round 21.8 mm black polymer XLR shell with diagonal screws. The MIC input has a recessed spring, molded numbering and dark contact wells. Keep the output pins visible against a deep cup without an external release tab. TRS bore 6.35 mm. Mono has an insert. Stereo has XLR and L (mono) / R. Keep output jacks in the upper bay except PHONES. |
| Preamp | PAD above GAIN with −20 dB alongside. Put the +48V lamp below GAIN. Compact MIC with MIC/LINE below, red per-channel +48V, HPF symbol with 100Hz below and mono insert bypass. Leave space for the fingers around the grip. |
| Processing | 15.3 mm scalloped skirts with fully colored sides and raised pointers. COMP to HIGH 26 mm. Group MID FREQ and MID with 5 mm extra separation from the outer bands. Place MID FREQ upper left of its own control. Each channel EQ band spans ±18 dB. Label the fixed HIGH and LOW shelves `12kHz` and `120Hz` (see [`channel_eq.hpp`](../src/core/channel_eq.hpp)). Use 5.8 × 3.6 mm symbols. The shelf marks have a short stem and two flat-tipped branches opening toward the frequency range being adjusted. Draw a broad bell above a narrower, inverted bell at the same frequency. Align the symbol with the shelves between MID FREQ and MID, clear of the 8 kHz legend, or between HIGH and MID on fixed-mid stereo strips. The two widths illustrate proportional Q. Stronger boosts and cuts narrow around the center. These marks do not change control centers or hit areas. LOW to AUX 1 is 30 mm. |
| Sends | Position PRE lower right at 85.7% pitch and 39% of a row below the send center. Keep AUX 3–4 fixed PRE. Align return sends and master controls with their input rows. Give FX 6 mm extra separation from PAN/BAL. PAN to MUTE is 26.25 mm. |
| Keys | Standard 11 × 7 mm, PRE 8.1 × 5.8 mm, wide 15.3 × 9.35 mm. Provide distinct recesses and enough space between adjacent hit areas. |

![Preamp and both switch states](reference/view10.png)
![Aligned rotary axes, distinct MID FREQ and offset PRE](reference/view12.png)

Use these material inputs in the generator. Lighting, roughness, color management and the final composition change the displayed colors.

| Rotary use | Selector | Base | Fader use | Selector | Base |
|---|---|---|---|---|---|
| GAIN | `gain` | `#9e252d` | Input | `ivory` | `#eee0c0` |
| COMP | `comp` | `#227677` | FX return | `orange` | `#ce632b` |
| EQ gain | `eq` | `#31516e` | Subgroups | `blue` | `#426a91` |
| MID FREQ | `freq` | `#527992` | MAIN | `red` | `#b9372f` |
| AUX 1–2 | `aux` | `#56694e` | | | |
| AUX 3–4 | `forest` | `#377158` | | | |
| FX | `fx` | `#c4551b` | | | |
| PAN / BAL and light grips | `pan` | `#e4d9c7` | | | |

The light grip takes a dark pointer. All other grips take light pointers. The five MID FREQ marks are **100Hz, 300Hz, 1kHz, 3kHz, 8kHz** in equal angular steps with logarithmic interpolation between marks. AUX and FX level scales reach silence, 0 dB at frame 48 toward two o’clock, then +10 dB. Use the model calibration for pointers, marks, reset points and readouts.

## Tape and fader bed

![Continuous masking tape and input legends](reference/view25.png)

- Place one 21 mm textured masking tape strip below MUTE, above the input faders. Extend it 3.5 mm beyond the outer inputs at both ends. Show a torn edge only at each outside end. Repeat the center paper, never the tears. Tint `#fffcf6`.
- Use Permanent Marker for the felt-tip names, with Shantell Sans fallback. Fit real glyph bounds inside the writing area. Test both ends and wide names at the 12-character limit. Each strip remains editable separately.
- Keep the FX return, groups and MAIN on printed legends. Leave their fader lanes open without vertical divider lines.
- Use felt-lined slots and sculpted 12 × 23 mm caps. The thin horizontal index crosses the scale at the actual level. Fader axis is at 40.8% pitch, assignment column at 80.3%. Separate polarity above the assignments and put recessed PFL below a rule and gap.
- Default travel is 120 mm. At 100 mm the same normalized calibration applies. Read [the shared table](../src/core/console.hpp) from bottom to top.

| dB | −∞ | −40 | −30 | −20 | −15 | −10 | −6 | −3 | 0 | +3 | +6 | +10 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Travel | 0% | 13% | 23% | 34% | 43% | 52% | 61% | 68.5% | 76% | 83.5% | 91% | 100% |

![Output bank showing the printed legends and paired faders](reference/view23.png)

The nominal 190 mm master bay comprises FX RETURN (34), gap (4), SUB 1-2 (56), gap (4), SUB 3-4 (56), gap (6) and MAIN (30). Each subgroup has two independent caps with a 2 mm edge gap. Keep the shared MUTE, MAIN and AFL obvious. Allow the bay to grow for a larger directory or connector layout. AUX masters are rotaries.

## Effects and monitoring

![Cream processor with burnt orange program directory](reference/view27.png)

Keep the processor and its directory in one painted band. Use warm cream enamel `#cbb687`, dark lettering and orange accents `#d35f1e`. The PROGRAMS field is burnt orange `#bd4c0d` with white rules, heading, numbers and names. Use the original [Kessler-Vogt Labs credit](../studio/kessler-vogt.svg). Preserve the painted section rules.

Center the recessed two-digit red seven-segment program display over SELECT and VALUE. Use 32 mm knob spacing and shift the controls 7 mm left as a group. On a tap-enabled program, the TAP key and its amber lamp blink from the moment of selection. Both go dark between beats and stay dark on other programs. SELECT snaps, VALUE stays put and neither gets a floating readout. Generate the directory from the program list, filling down columns with at most ten entries each. Verify the default 01–16 in two columns of eight.

Keep a small, muted gray circular `?` at the upper-left of the processor panel, with a dark glyph. It opens the effects guide and reads as an application help affordance, not another analog control.

The MONITOR column sits alongside the send masters. Use a stack where it fits and side-by-side stations for shorter configurations. Default knob spacing is 42 mm. Center the PHONES jack 32 mm above its knob, identified by a headphone symbol. Put each switch column 19 mm left of the knob. Stack CONTROL ROOM MUTE, DIM and MONO with 11 mm centers. All three use the **same 11 × 7 mm housing**. PHONES has MONO only.

![Control room mute, dim and mono at matching size](reference/view29.png)

## Light and motion

- Raised neutral caps have visible sidewalls. A latched key sits lower and glows amber internally. Preserve readable ink and restrained spill. MUTE glows red with a brighter separate lamp. Phantom is red even when raised and gains light when active. Do not tint an idle texture as a substitute for the pressed geometry.
- Use elapsed-time envelopes reaching 90% of the change in 17 ms up / 33 ms down for indicators, 25 / 45 ms for key lighting. Switch logic changes immediately. Do not count frames.
- Use a beveled smoked meter window with two columns of twelve individually visible rectangular lenses. Keep green signal, amber warning, red peak, a bright core and subdued diffusion. Print +15, +10, +6, +3, 0, −3, −6, −12, −18, −24, −36, −48 dB between columns to match `meterDb` in `src/core/console.hpp`. Under the meter, show `PFL ACTIVE` and `AFL ACTIVE` as separate annunciators: keep a dark face, amber internally lit text and fine border, plus a subtle amber light leak behind. Fade the light smoothly and never invert the text against a bright fill. Keep metering shared.
- Below the PFL/AFL annunciators, place the blank 11 × 7 mm illuminated latching key with stable ID `meter.hold` and print **Hold peaks (3 sec)** beside it. It holds one LED per L/R side at that side's peak rung, using the same color as the rung, while the live meter continues moving. An equal or higher live rung restarts the independent three-second hold for that side. On expiry, the held LED steps down quickly. Turning the key off or changing the monitored mix clears both held LEDs. See the [peak hold reference](reference/peak-hold.png).
- Keep the seven GEQ tabs narrow, 4.2 × 9.6 mm inside a 6.2 mm slot with 6 mm extension beyond each stop. Show the pushed-in position for MAIN and raised for AUX 1/2.

## Workspace surfaces

The [title bar and File menu](reference/file-menu.png) use the four orange rails beside the desk wordmark to identify the app. The same mark appears on the executable and session documents. Keep the rail colors, gaps and shear from `studio/AM2442.svg`. The separate Tracks title retains its waveform. Earlier workspace references show the previous white app symbol.

Keep the application controls independent of the millimeter hardware and its Cycles assets. The shell draws its materials in the native UI wrapper. Use the same key shapes and seven-segment time displays in both windows. Review the [full desk](reference/workspace.png), [active loop](reference/tracks-loop.png) and [dark alternative](reference/tracks-dark.png) with the native workspace capture command.

- The canvas fades from #232324 to #0d0d0e. Space the subtle dots 32 units apart in screen space. The desk and title bar remain the same when switching themes.
- Light plates are brushed neutral gray. Dark plates use flat, matte gunmetal fills without the repeating brush/grain texture; retain narrow edge shading and raised-key relief. Align each bank of keys in a shared black recess. Presses lower the face and symbol together. The glass play-state triangle blinks blue while playing, pause is steady blue, and stop remains red. The Tracks opener is momentary: it opens or raises the Tracks window without a latched pressed state.
- Draw the [Source Cloud](reference/sources.png) as a translucent container above the console. Layer an original [instrument miniature](reference/instruments.png) behind the jack and keep the five activity lenses exposed on its right. Preserve the cable gutter and a compact tag below. Use the track palette for playback and red for simulated live inputs. A triangle or dot also identifies the origin. Compare the [source settings](reference/properties.png) and [track menu](reference/track-menu.png) at native size.
- Keep the [compact transport](reference/mini.png) at 464 × 38 layout units, anchored at the same lower-right corner as the expanded 64-unit player. In both sizes, reserve the width of the clock, badges and controls before sizing the output bars; target 64% of the remaining bar span, 20% shorter than the former 80% target, while preserving a legible minimum. The expanded player shows sample rate and driver below the meter, or recovery guidance when offline. Omit hidden control hits when collapsed. Use three fractional digits for milliseconds and illuminated symbols for loop and playback.
- Draw the clock and counters in blue seven-segment strokes with a dim unlit pattern, restrained glow and smoked-glass reflection. Keep the large clock beside three stacked IN, OUT and TOTAL counters when space permits, with blue field labels and a restrained glow. Use a slowly blinking blue play-state triangle, a steady pause glyph and a lit loop marker. The Tracks display also holds tempo, meter, timebase and track or import status. Keep ruler labels printed for readability. The red hardware program display is a separate component.
- Keep the silver locator strip above the numbered scale. Use blue for the active range, inward-facing triangular grips, fine edge guides and a ribbed middle. The playhead has a pointed tip and a contrasting outline. Clip color identifies a track. Put mute and solo beside the name with the level fader underneath. Keep routing out of the Tracks window. Use a signed waveform around a visible zero line, separate stereo lanes and a neutral surface for muted material.

## Review the result

1. Run [native captures and checks](STUDIO.md#verification) against the stock configuration before and after. Compare the same numbered views at 1920 × 1080, then inspect the 4K desk and a compressed screen share. Check the densest composition and shortest AUX configuration as well.
2. Compare [1](reference/view1.png) for silhouette and hierarchy, [10](reference/view10.png) for relief and ink, [12](reference/view12.png) for row alignment, [25](reference/view25.png) for paper, [23](reference/view23.png) for fader registration, [27](reference/view27.png) for the directory and [29](reference/view29.png) for monitor sizes. Inspect [9](reference/view9.png) for the recessed spring, molded insert and screw clearances and [16](reference/view16.png) for the recessed output pins and alignment with the legends. Check generated views 11/17, 18, 26, 28 and 31 for meters, compact layout, right tear and released switches.
3. Check travel endpoints, unity, pointer centering, clickable edges, PFL separation, lit/unlit contrast, transparent borders and font legibility. Watch panning and zooming for crawling grain, dark mip fringes or neighboring atlas cells. Record meter, zoom and drag throughput against the 60 FPS target.
4. Compare decoded pixels if uncertain. The initial clean Windows rebuild matched the original full view exactly. Some details differed by one 8-bit level. GPU and renderer variation is possible. Investigate coherent changes to edges, shadows, text or alignment even if a global average is small.
5. For an intentional redesign, retain before/after evidence and replace only affected reference PNGs with full native captures. Lossless recompression is fine after checking equal dimensions and identical decoded pixels. Keep reference images in documentation only. Never crop, sharpen, recolor or stage a mockup as the baseline.

### Moving and patching the workspace

Keep the [audition display](reference/audition-pfl.png) just below the title bar at the upper right. Use a dark shadow around the text and rendered jacks, leaving the workspace visible between them. Show the output, device and source even for MAIN. Show two jacks for stereo L/R pairs, one for a single leg or mono output, and one PHONES jack with `STEREO` above it. When listening to the control room or phones, the source follows the monitor mix. Give selected sockets a cyan rim and softly fading halo that pulses slowly from nearly invisible to a bright peak. Pulse the halo and both rim layers together without strobing; fixed-time captures use the peak. Keep the same information in small windows. Menus draw above it.

The lower-left name tab uses the same desk transform and 11 mm front-rail protrusion as the lower-right OPTIONS tab. [Rename console](reference/options.png) opens the same editor as clicking the name. Keep the hit area aligned while zooming. Paint the semitransparent cream face once with black text, clipping the upper corners flush to the case. Keep the exposed corners rounded. Strengthen the cream on hover or while editing. Use the I-beam cursor on both the name tab and editable channel tape.

Use the existing plate and millimeter coordinates for the dotted grab handle and both hit regions. Keep the raised dots on walnut. Draw the 18 mm handle above the rear rail and the 22 mm OPTIONS tab below the front rail after the grid and before the desk shadow. The visible rectangles drive hit tests and framing. Dynamic and condenser glyphs have distinct silhouettes. Avoid covering the tag text.

Compare the native [patched inputs](reference/patch.png), [traced lead](reference/trace.png) and [side layout](reference/side.png). Route insulated leads around the cheeks and into the back rail. Use rounded sampled curves with nested opaque jacket tones, a soft offset shadow, a colored collar and a seated Cycles plug. Use the same path for hover detection. Raise the highlighted lead and illuminate its ends. Keep transient readouts in the lower left and clear the transport at narrow widths. Avoid floating labels at the pointer.
