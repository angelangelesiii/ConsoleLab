# ConsoleLab Roadmap

Updated 2026-12-18 · **Milestone 3 implemented.** Next is **Milestone 4**, multi-console architecture. Hosted compatibility testing and hardware checks are deferred until installer readiness.

See [HANDOFF.md](../HANDOFF.md) for current build and verification numbers, [STUDIO.md](STUDIO.md) for the current feature set, [ARCHITECTURE.md](ARCHITECTURE.md) for system boundaries, and [AGENTS.md](../AGENTS.md) for engineering, real-time audio, and clean-room rules. The [original phase plan](history/ROADMAP.md) is archived for historical context only.

---

## Milestone 1 — File & Session Saving

Enable fast iteration, classroom handoff, and reproducible teaching rigs by persisting complete workspace sessions to disk.

- **Basic session file (`.clsession`) *(Done)*:** Versioned JSON format saving tracks, clip placements/trims (`sourceOffset`/`length`), track ON states/gains/colors/order, Source Cloud properties/icons/hidden states/positions, patch cables, console topology/controls/scribble strips, audition target, workspace camera, and musical timeline state (strictly excluding system/audio/theme preferences). Stores relative and fallback absolute paths to imported audio files, with an interactive **Missing Audio Files** relink/offline modal, persistent **File → Open recent** menu, dirty-state `*` tracking & `Save / Don't Save / Cancel` prompts (including OS window close), CLI `.clsession` launch, and a clean empty default startup board (0 tracks, 0 live, unity faders & AUX/FX masters, all routing OFF).
- **Portable project bundle (Done)** — [Save bundle / Collect audio](STUDIO.md#portable-sessions-and-file-associations) creates a self-contained folder with a relative-path session and one copy of each referenced stem.
- **Zipped session archive (Done)** — Export packs the session and its audio into a single ZIP. Import extracts and opens a fresh working copy without overwriting earlier imports.
- **Reusable property/state serialization *(Foundation Done)*:** Schema-versioned, forward-compatible serialization built directly on core data structs (`SessionDocument`, `Session`, `SourceRegistry`, `PatchBay`, `Layout`/`Values`) to support future device presets and multi-console workspaces.

---

## Milestone 2 — Audio Engine & Foundation Optimization and Hardening

Audit, profile, test, and harden the existing foundation before layering heavier DSP, multiple consoles, and outboard gear. Stability, low-latency reliability, and responsive UX are top priorities.

- **Real-time audio hardening:** Audit every lock-free handoff, sample-rate switch, ASIO/WASAPI driver switch, device disconnect/recovery, resampler memory budget, buffer-size transition, and click-free de-zippering path under stress/soak tests.
- **DSP & UI performance profiling:** Profile and optimize hot loops across both the real-time audio callback and GPU rendering — bringing the 32-strip stress layout up toward smooth 60 FPS during active metering, dragging, and 1080p screen sharing on everyday student laptops with integrated GPUs.
- **UX & interaction polish:** Review keyboard navigation, hit targets, visual feedback, error diagnostics, and waveform/transport responsiveness across light/dark themes and minimum window sizes.
- **Installer readiness (deferred)** — Run the manual Windows, macOS and Linux workflow and the [hardware checklist](STUDIO.md#hardware-checklist-for-installer-readiness) when preparing an installer.

---

## Milestone 3 — Built-In AM2442 Console DSP (EQ, Compression & FX)

Imported audio now runs through [the built-in processors](STUDIO.md#teaching-with-the-built-in-processors). The upper-right audition display follows the selected output, device name and monitor source. Device names persist in sessions and portable copies.

- **Input channel dynamics & filters:**
  - **100 Hz High-Pass Filter (HPF):** Switchable analog-modeled slope per channel strip.
  - **1-Knob Compressor:** Smooth RMS/peak detector with musical soft-knee gain reduction, automatic makeup gain, and live amber **GR** LED telemetry.
  - **3-Band Semi-Parametric EQ:** Continuous ±18 dB controls on mono and stereo strips. LOW and HIGH use broad boosts peaking at 40 Hz and 15 kHz and gradual shelving cuts. MID widens on boost and narrows on cut, with a 100 Hz–8 kHz sweep on mono strips and a fixed 2.5 kHz center on stereo pairs.
- **Master 7-Band Stereo Graphic EQ:** Constant-Q 7-band stereo GEQ (`63 Hz–8 kHz`, `±15 dB`) respecting `BYPASS` and `ROUTE` (`MAIN` vs `AUX 1/2`).
- **Built-in Kessler-Vogt Stereo FX Unit (all 16 programs):** Distinct, lightweight, zero-allocation DSP algorithms covering all 16 directory slots (FDN/Schroeder hall/room/plate/chamber reverbs, stereo/tape/slapback/bounce delays, chorus, flanger, and echo-plate combos), driven by `SELECT`, `VALUE`, and `TAP` tempo.
- **CPU-conscious automatic bypass:** Automatically bypass flat EQ bands, zeroed compressors, bypassed GEQ, and unpatched/muted FX returns so idle stages cost near-zero CPU on student laptops.

---

## Milestone 4 — Multi-Console Architecture & 3+ Active Mixers

Use the [device identity rules](ARCHITECTURE.md#source-identity-and-coordinates) for every new device, including outboard processors. Pass the full session device list when allocating or renaming. Keep the hidden ID stable across renames, show a unique numbered default in the audition display and use the cream lower-left tab for all mixing consoles. Extend the Source Cloud clearance check to every device footprint and its cable bundle.

Move **View → Smooth navigation** into the dedicated settings dialog when that dialog is added.

Refactor console instantiation, ownership, DSP graph composition, and UI layout so ConsoleLab is no longer single-desk and can reuse its core machinery across multiple mixer families.

- **Reusable console engine & UI kit:** Separate generic console strip/bus building blocks from AM2442-specific definitions so at least **2 additional mixing console models** (distinct form factors, strip layouts, and routing topologies) can be authored cleanly from data definitions and shared Cycles/vector components.
- **Multi-mixer workspace (`3+` active mixers):** Support hosting **at least 3 active mixing consoles simultaneously** in one workspace (e.g., FOH console + Monitor console + submixer) with stable per-device instance IDs, independent controls/scribble strips, and clean performance budgeting.
- **Deferred detailed design:** Multi-device inter-mixer routing, cycle/feedback protection, and multi-mixer auditioning behavior will be designed in a dedicated spec when entering Milestone 4.

---

## Milestone 5 — Outboard Gear, 19" Racks, DI Boxes & Splitters

Introduce standalone and 19" rack-mounted outboard processors and stage utility boxes that patch directly into mixers and sources via virtual cabling (including channel TRS insert send/return loops). All models follow strict clean-room naming and original industrial design (`AGENTS.md` §6).

### Planned Outboard Catalog

| Device | Category | Functional Scope |
|---|---|---|
| **Kessler-Vogt Stereo Reverb & Delay** *(model name TBD)* | 19" Rack FX | Premium studio dual-engine stereo reverb and delay processor with dedicated parameter controls and metering. |
| **AAFx DD22** | 19" 1U Rack Dynamics | Dual-channel compressor / limiter / noise gate with independent or stereo-linked operation, gain reduction meters, and sidechain/insert friendliness. |
| **AAFx EQ312** | 19" 2U Rack EQ | Dual-channel 31-band constant-Q graphic equalizer with selectable boost/cut range, HPF/LPF trim, bypass, and output level meters. |
| **Cranial A-DI 500** | Stage Box (Active DI) | Active `+48V` phantom-powered direct box: Hi-Z `1/4"` input + `1/4"` thru → balanced mic-level XLR output (gating properly on console `+48V` phantom power), pad, and polarity/ground-lift switches. |
| **Cranial P-DI 500** | Stage Box (Passive DI) | Passive transformer direct box (no `+48V` required): Hi-Z `1/4"` input + `1/4"` thru → balanced mic-level XLR output, pad, and ground-lift switch. |
| **Everest 16-102** | 19" Rack Splitter | 16-channel passive 1-to-2 signal splitter (`16` inputs → `16` direct outputs + `16` transformer-isolated split outputs), enabling FOH + Monitor dual-console exercises. |
| **Everest 102** | Stage Box Splitter | Compact single-channel passive 1-to-2 signal splitter box (`1` input → direct out + isolated split out). |

### Key UX Requirement (Details to be Designed in Milestone 5)

- **Always-accessible ports:** Outboard device ports must be clearly visible for virtual cabling — either exposed directly above each unit or via a flip-around rear-panel view option (similar to rack-flip workflows). Detailed rack enclosure layout, front/rear flip UX, and TRS insert Y-cable patching will be designed when entering Milestone 5.

---

## Milestone 6 — Universal Undo / Redo

Implement a rock-solid, memory-bounded Undo/Redo command history across the entire application (`Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z`, plus Edit menu entries showing the action description).

- **Mandatory Coverage Rule (also codified in [AGENTS.md](../AGENTS.md)):** Every reversible user action in ConsoleLab **must** support Undo and Redo. No new feature or control may ship without wiring its reversible state mutations into the Undo/Redo stack.
- **Covered action categories:**
  - Console & outboard continuous controls (faders, knobs, GEQ sliders — coalesced so a full drag gesture creates **one** undo step on release) and discrete switches (mutes, assigns, PFL/AFL, PAD, `+48V`, polarity, MIC/LINE, bypass/route).
  - Channel scribble strip edits and `Inherit source names` / console-wide `Set levels` / `Reset board` / `Clear all connections` macros.
  - Virtual cable patching, repatching, and disconnecting.
  - Track Player edits (import/remove tracks, reorder tracks, rename, color, ON/Solo-On/macros, track gain, clip move/cross-track move/trim/duplicate/delete).
  - Source Cloud edits (source properties, batch edits, icons, linked track colors, hide/disable & restore, arrange & manual position drags).
  - Workspace device management (adding, removing, moving, or reconfiguring mixers and outboard units).
- **Explicit non-undoable exclusions:** Transient playback/monitoring state (Play/Pause/Stop/Seek, live Audition target switching, audio hardware driver/device settings, viewport camera pan/zoom, and visual-only selection/hover highlights).

---

## Milestone 7 — Alpha Release

Prepare ConsoleLab's first public **Alpha** release for audio teachers and students.

- **Distribution:** Signed/clean **Windows x64 installer + portable `.zip`** first (with macOS and Linux builds validated via CI and real-hardware testing as follow-up or stretch).
- **Bundled teaching content** — Curated, ready-to-open `.clsession` / archived sample sessions demonstrating gain staging, `+48V` phantom power, AUX monitor mixes, subgroup routing, and outboard patching (using strictly license-verified CC0/CC-BY or original audio stems).
- **Quality & performance gate:**
  - Zero real-time audio-thread allocations, stable low-latency playback across WASAPI and ASIO without clicks/dropouts.
  - Smooth `>= 60 FPS` UI on the default workspace and clean legibility at 1080p over video calls.
  - Full clean-room, trademark, and `GPL-3.0-or-later` / `THIRD_PARTY_LICENSES.md` audit passed.
- **Release artifacts:** Public GitHub Alpha release tag, changelog, quick-start teacher guide, and known-limitations notes.

---

## Future UX Ideas (Unscheduled)

- Reserve the left edge of the workspace for a vertical toolbar with annotation and drawing tools, a device picker and navigation controls.
- Add an **optional teaching visualizer** that students can toggle on or off. When enabled, it switches automatically to the EQ or compressor they’re adjusting.
  - **EQ** overlays the filter curves on a live frequency spectrum so students can see which frequencies they’re boosting or cutting.
  - **Compressor** shows input and output levels alongside the compression curve so students can see how changes in input level affect the output.
