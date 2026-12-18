# Reproduce the AM2442 component kit

[tools/parts.py](../tools/parts.py) is the source scene. It builds original meshes, shaders, camera and lights in an empty Blender session. There is no manual scene setup, imported model, screenshot tracing or post-render painting. The application loads [the final components](../studio/art/) through [assets.json](../studio/assets.json). See [the visual standard](UI_UX_DESIGN.md) for the intended result and material colors.

## Rehearse one change safely

Use Blender 5.3 with Cycles (verified with 5.3.1), CMake 3.24+ and the repository root as the working directory. Put `blender` on PATH or substitute its executable. Start with a clean art directory in Git. Check existing changes before overwriting any part.

The exporter derives its output from **the script's location**. The separator `--` passes the remaining arguments to Python. Selectors are case-sensitive. Omitting names regenerates the entire kit. A misspelled selector can produce no file even with a successful exit. Confirm the new file and its size.

```sh
cmake -E make_directory build-lookdev/tools
cmake -E copy tools/parts.py build-lookdev/tools/parts.py
blender -b --factory-startup --python-exit-code 1 -P build-lookdev/tools/parts.py -- --draft gain smallMuteLit
```

Inspect `build-lookdev/studio/art/gain.png` and `smallMuteLit.png`. A draft sheet is 1024 × 1024. A draft key is 128 × 128. Change only the source generator in `tools/` and repeat the copy before each preview. Keep drafts outside the live kit. For an isolated final comparison repeat the last command without `--draft`. On the foundation host a fresh final `smallMuteLit` differed in four pixels by one level from the original 256 × 256 image. Expect minor device variation.

## Export to the live kit

Run only the applicable final command. The first example regenerates the standard unlit housing, amber cap and red small MUTE variant. The second illustrates a rotary and socket change.

```sh
blender -b --factory-startup --python-exit-code 1 -P tools/parts.py -- key lit smallMuteLit
blender -b --factory-startup --python-exit-code 1 -P tools/parts.py -- freq xlr trs
blender -b --factory-startup --python-exit-code 1 -P tools/parts.py -- sourceXlr sourceTRS sourceTS plugXlr plugJack grip
blender -b --factory-startup --python-exit-code 1 -P tools/parts.py -- iconDynamic iconCondenser iconRibbon iconElectric iconBass iconAcoustic iconDrums iconKeys
cmake -P tests/artwork.cmake
git status --short -- studio/art studio/assets.json tools/parts.py
```

For a deliberate full rebuild run `blender -b --factory-startup --python-exit-code 1 -P tools/parts.py`. The exporter stages each PNG as `*.tmp.png` beside its destination and replaces the final file on completion. One file is replaced at a time. Avoid simultaneous renders of the same selector. Wait for all affected exports before reviewing the kit. Never commit temporary images or the preview folder.

The watcher polls about every 250 ms and waits roughly 320 ms after the latest change. Use **F5** to reload explicitly. If nothing changes, check selector spelling, the destination, the diagnostic and the loaded studio path. A `studio/` beside the executable takes precedence over its parent's `studio/`. Keep development builds one directory below the project root. Restart after changing bundled fonts or SVGs.

## Scene and material recipe

- One Blender unit represents 1 mm. Factory reset to an empty scene. Cycles, transparent film, square RGBA PNG, 100% resolution, three bounces. Draft uses 6 samples, final uses 96. The script tries OPTIX, CUDA, HIP, METAL and ONEAPI in order, then CPU. Record Blender version and device when investigating a difference.
- Orthographic camera at radius 500, tilted 8° about X toward the hardware. A 420-unit shadow catcher grounds each part. The camera sees relief while the layout remains planar. Single-part placement compensates the projected Y dimension by `1 / cos(tilt)`. Walnut, tape and enamel use a straight overhead camera.
- World RGB is `(0.32, 0.33, 0.35)`. Keep the three suns fixed across all frames. The script tracks local Z to each vector with Y up.

| Purpose | Vector | Energy | Angular size |
|---|---|---|---|
| Key | (−0.52, 0.69, 1.25) | 2.72 | 27° |
| Fill | (0.75, −0.10, 1) | 0.65 | 54° |
| Rim | (−0.22, 1, 0.37) | 1.45 | 27° |

Use `finish()` and Principled BSDF. It converts each input component with `(byte / 255)^2.2` and controls roughness, metallic response, emission and grain. Normal grain uses Noise scale 115 and Bump strength 0.16, distance 0.024. Preserve the order of scene settings even when rendering just one part. Meter lenses, slider and screw precede the rotary look. Rotaries use AgX Medium High Contrast without denoising. Caps and subsequent parts return to look None with denoising enabled. Enamel turns denoising off.

### Geometry that defines the look

- **Grips.** Revolve the profile in `knob()` at 192 samples per ring. Vary the radius with twelve scallops that diminish toward the slightly dished crown. Use roughness 0.37. The contrasting rounded pointer is a raised 1.08 × 4.58 × 0.53 solid. Rotate grip and pointer together. A flat rotated photograph would rotate the shadows and highlights as well.
- **Fader caps.** Build the physical saddle and overlapping calibration bar together. Use roughness 0.43, a dark line on ivory and a light line on colored caps. Use the dedicated narrow `slider` geometry inside GEQ wells.
- **Source Cloud.** Reuse the male contact geometry with a separate 34 mm mounting flange. The TS and TRS outputs use a 6.35 mm bore, a chrome lip, a hex nut and a dark or light insulating collar. Add TS and TRS legends at runtime. Use the same lighting, mip selection and millimeter scale as the hardware.
- **Connectors.** Use the ring profiles, recesses, cutouts and separate contacts in `jack()`. Scale TRS by 6.35 / 8 for the bore. Model XLR parts directly in millimeters. The black polymer shell is 21.8 mm across inside a 22 mm cutout. Fastener centers lie at (+9.9, -9.9) and (-9.9, +9.9) mm. Both connectors have 25.42 mm square clearance including the screw seats. Retain the 38 mm render field. Mating centers are (-4.05, 0), (4.05, 0) and (0, -3.95) mm in model space. The input uses 2.5 mm bores, a 15.47 mm molded insert and a recessed spring. The output uses 2.38 mm pin shafts and a cup extending from +2.7 to -10.7 mm with an opening in the shadow catcher. These nominal dimensions were checked against public 3D models. Shoulder profiles, spring shape, screw heads and finishes are original visual approximations. Review native views 9 and 16 for clearance.
- **Keys and optics.** Render the housing and recessed cap geometry for both states with the same origin. Keep changing legends and symbols in the application. Use distinct red MUTE and phantom materials. Round indicators and rectangular meter lenses have independent off and emissive variants. Review the light spill over graphite, not on a checkerboard alone.
- **Surface tiles.** Use the procedural wood shader in `walnut()`. Enamel uses a neutral `#bdbdbd` source with roughness 0.62, noise scale 245 and bump strength 0.82, distance 0.18. Its luminance supplies relief to the runtime paint. Tape uses seeded randomness (2442), 384 edge subdivisions, paper grain and 0.1 mm thickness. Keep the middle free of torn edges for horizontal repetition.

## Export and registration table

The app and session icons are shell artwork. Run `python tools/icons/generate.py` with Python 3.9+ to extract the four original vector rails from `studio/AM2442.svg`. This regenerates `studio/consolelab.svg` for the title bar and Linux desktop, plus the multi-size Windows ICO and macOS ICNS in `tools/icons/`. Verify with `cmake -P tests/artwork.cmake` and inspect the [native File menu](reference/file-menu.png).

A field is the square millimeter extent of **one frame**, including the transparent margins. The manifest stores `file`, `frames`, `width`, `x` and `y`. Offsets below are in millimeters. All final PNGs are 8-bit RGBA. Single parts use one frame. Only the first row uses 64. Use exact selector spelling.

| Selectors | Final PNG side in pixels | Field | Offset (x, y) |
|---|---:|---:|---|
| `gain comp eq freq aux forest fx pan` | 2048 | 30 | 1.2, 1.98 |
| `ivory blue orange red gold` | 256 | 36 | 0, 0.85 |
| `slider` | 256 | 15 | 0, 0.42 |
| `xlr out` | 512 | 38 | 0, 0 |
| `trs` | 512 | 22 | 0, 0 |
| `iconDynamic iconCondenser iconRibbon iconElectric iconBass iconAcoustic iconDrums iconKeys` | 256 | 48 | 0, 0 |
| `plugJack grip` | 256 | 24 | 0, 0 |
| `plugXlr` | 256 | 32 | 0, 0 |
| `sourceXlr` | 512 | 42 | 0, 0 |
| `sourceTS sourceTRS` | 512 | 32 | 0, 0 |
| `key lit prekey prelit widekey widelit` | 256 | 21 | 0, 0 |
| `muteLit smallMuteLit phantomOff phantomOn` | 256 | 21 | 0, 0 |
| `off amber green clip redLed` | 256 | 11 | 0, 0 |
| `meterOff meterGreen meterAmber meterRed` | 256 | 17 | 0, 0 |
| `screw` | 256 | 10 | 0, 0 |
| `walnut enamel` | 512 | 64 | 0, 0 |
| `tape` | 512 | 32 | 0, 0 |

Use `art/<selector>.png` except for `aux`, which writes `art/aux-knob.png` because the bare stem is reserved on Windows. Gold remains an available cap. The approved desk uses orange for FX return. Draft cells are 128 px except enamel, which always renders at 512 px. The header check cannot detect low samples in a full-size tile.

### Rotary alignment

The atlas is an 8 × 8 row-major grid from top left, 256 pixels per final frame. Frame `i` has rotation `(32 − i) × 135° / (32 if i < 32 else 31)` in Blender. Frames 0, 32 and 63 are the two stops and exact noon, in that order. The unequal halves are intentional. The generator offsets the assembly −1.2 mm in X and +1 mm in projected Y within the field. The manifest registers the apparent control center including relief. If geometry changes, check all three positions plus the send unity mark at frame 48. Never trim transparent pixels or center the PNG by its bounding box.

## Composition and review

1. [paint.cpp](../src/ui/paint.cpp) decodes and separates each cell before building reduced levels. It feathers translucent catcher pixels near the outer 14% of the cell with baseline strength 0.39 for grips and 0.56 for other parts. Opaque surfaces retain their shape. Tape bypasses the catcher adjustment.
2. Enamel uses the red channel minus 184. Positive values become light with alpha scaled by 2, negatives become dark with alpha scaled by 6, capped at 128. Apply grain in desk coordinates over the overhead wash. Maintain continuous illumination across module boundaries.
3. Build alpha-weighted levels by halving each cell down to 32 px at load time. Choose the level using projected size, zoom and display density with the existing 1.62 factor. Sample on the GPU. Preserve [sprite sizing and clipping](../tools/sprite.patch) and [batch order](../tools/order.patch). Avoid per-frame CPU resizing and atlas bleed.
4. Composite panel finishes and section rules, calibrated legends, hardware and optical feedback in their intended order. Use Lato Regular for the faceplate, Permanent Marker and the Shantell Sans fallback for tape. Keep the two original SVG marks separate. Keep application-only details—EQ response marks, PFL/AFL annunciators, audition pulses, the FX help affordance, workspace tabs, themes and transport displays—in runtime vectors; do not bake them into Cycles atlases or surface textures. Record every external asset in [the licensing inventory](../THIRD_PARTY_LICENSES.md).
5. Run [headless and native verification](STUDIO.md#verification). The [artwork check](../tests/artwork.cmake) covers every registered export path, grid count, field, offset, PNG dimensions and RGBA header. It cannot validate lighting, decoded content or frame order. Follow [the visual review](UI_UX_DESIGN.md#review-the-result). For new parts update the generator, manifest, selector use, export checks and this table together. Commit the generator and final PNGs with the change.

### Source miniatures

Use the small instrument models in `instrument()` with the standard Cycles lights, shadow plane and transparent field. Keep the guitar neck clear of the foreground plug, angle microphones toward the upper left, and use a different body, string hardware and headstock for bass. Check both the picker and the stacked connector at workspace scale. The source meters reuse the existing four lens renders and elapsed-time optical response.
