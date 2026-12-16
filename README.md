# ConsoleLab

## ConsoleLab AM2442 interactive teaching prototype

Run `.\run.cmd` on Windows. The console opens with 22 simulated inputs on 17 strips. Drag controls, press **2** to inspect a bank or **F2** to configure the desk. All signal activity is silent.

See the [current build, controls, architecture and rendering guide](docs/STUDIO.md) and [dependency notices](THIRD_PARTY_LICENSES.md). The earlier planning material below is retained as history.

---


> **Project Status:** **Phase 0 — Foundation & Planning**  
> Architecture, console specifications, licensing, and engineering rules are being established prior to implementation.

**ConsoleLab** is a free, open-source, cross-platform (Windows, macOS, Linux) analog mixing console simulator built primarily as a **remote teaching and learning laboratory** for audio educators and students.

Remote audio instructors often struggle to teach real mixing console operation over video calls using overhead cameras—fighting glare, constant camera adjustments, and illegible panel markings—while students rarely have a multi-channel hardware desk at home. ConsoleLab puts an authentic, orthographic, physically-inspired analog mixer directly on screen, backed by a lightweight multitrack DAW player, real-time audio I/O routing, and faithful analog circuit and bus behavior.

---

## Core Capabilities (Planned)

- **Orthographic Photorealistic Analog Consoles:** Tactile skeuomorphic GPU-rendered surfaces with crisp, resolution-independent vector silkscreen markings and legends that stay readable even over compressed video calls.
- **Faithful Analog Signal Flow:** Every knob, switch, and fader behaves like real hardware—input source selection (`LIVE` / `DAW` / `MTR`), preamp gain & headroom/clipping, realistic noise floor, 100 Hz low-cut HPF, 1-knob compressor, 3-band EQ with sweepable mid, pre/post Aux sends, FX send/return, Mute, PFL solo, Sub/Main routing, analog summing, and subtle bus crosstalk.
- **Configurable Console Sizes & Models:** Starts with the **Solis Audio M-Series** (`M-12`, `M-16`, `M-24`, `M-32`) with configurable input counts and aux sends, plus an extensible data-driven console architecture for compact beginner desks (e.g., **Vektor Audio C-Series**).
- **DAW-Style Multitrack Player & I/O Routing:** Basic arranger window to load multitrack audio stems, set loop regions, route tracks or live hardware inputs to any channel, and route console buses to hardware outputs.
- **Off-Board Output Protection:** Optional external output compressor and brickwall safety limiter outside the board to protect student speakers, headphones, and ears during learning exercises.
- **Teaching & Lab Utilities:** Built-in 1 kHz / pink noise test oscillator, instant "Zero the Board" reset, optional signal-flow troubleshooting aids, and portable `.consolelab` lesson snapshots.
- **Lightweight & Cross-Platform:** Built in lean C++20 with native GPU rendering (`Visage`) and cross-platform audio (`miniaudio`), tuned to run smoothly on everyday Windows, macOS, and Linux student laptops.

---

## Documentation Map

| Document | Purpose |
| :--- | :--- |
| [AGENTS.md](AGENTS.md) | Mandatory engineering, real-time audio, clean-room, and UI rules for AI agents and contributors |
| [docs/VISION.md](docs/VISION.md) | Educational mission, target users, core pillars, non-goals, and anti-goals |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Technical stack rationale, layered C++20 architecture, threading model, and CI strategy |
| [docs/CONSOLES.md](docs/CONSOLES.md) | Original clean-room console catalog, signal-flow diagrams, and declarative Console Definition schema |
| [docs/UI_UX_DESIGN.md](docs/UI_UX_DESIGN.md) | Raytraced modular asset kit, pan/zoom ergonomics, and workspace layout |
| [docs/GUI_PROTOTYPE_PIPELINE.md](docs/GUI_PROTOTYPE_PIPELINE.md) | How the Cycles 3D CAD asset pipeline & Visage GPU mipmapped prototype were built, plus visual refinement backlog |
| [docs/LEGAL_AND_LICENSING.md](docs/LEGAL_AND_LICENSING.md) | GPLv3 rationale, dependency policy, trademark/clean-room rules, and asset guidelines |
| [docs/ROADMAP.md](docs/ROADMAP.md) | Phased milestone plan from Phase 0 foundations through v1.0 and beyond |
| [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) | Inventory of planned and vendored third-party libraries, fonts, and demo stems |
| [CONTRIBUTING.md](CONTRIBUTING.md) | How developers, educators, DSP engineers, and designers can contribute |

---

## License

ConsoleLab source code is licensed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)** to ensure this educational tool remains free and open for teachers and students everywhere.

> **Pre-Release Note:** Before the first public release or tagged push, drop the canonical verbatim FSF GPLv3 text from `https://www.gnu.org/licenses/gpl-3.0.txt` into a root `LICENSE` file. See [docs/LEGAL_AND_LICENSING.md](docs/LEGAL_AND_LICENSING.md) for full details on dependencies and trademark hygiene.
