# Contributing to ConsoleLab

Welcome! **ConsoleLab** is a free, open-source educational analog console simulator built for audio teachers and students worldwide. Contributions from **C++ / GPU graphics developers**, **DSP engineers**, **audio instructors**, **UI/industrial designers**, and **testers** across Windows, macOS, and Linux are warmly welcomed.

---

## Before you start

Read [AGENTS.md](AGENTS.md), [Studio](docs/STUDIO.md) and [Architecture](docs/ARCHITECTURE.md). The root CMake build is the AM2442 foundation. Keep the historical experiments independent.

- For controls and simulation, follow the [routing exercises](docs/CONSOLES.md). Add deterministic tests for changed behavior.
- For industrial design, compare the [approved native views](docs/UI_UX_DESIGN.md) before editing. Use the [Cycles workflow](docs/GUI_PROTOTYPE_PIPELINE.md) to regenerate only affected components.
- Run [verification](docs/STUDIO.md#verification). Include the tested configuration, commands, results and remaining gaps. For visual changes show before and after captures from the same camera, including a full desk, plus meter, zoom and drag timings.

## Pull Request & Compliance Checklist

Before opening a PR, verify:

- [ ] **Real-Time Safety:** Zero heap allocations, locks, or I/O inside any audio callback path.
- [ ] **Cross-Platform Hygiene:** No unguarded OS-specific headers in `src/core/`, `src/dsp/`, or generic `src/ui/`.
- [ ] **Clean-Room Check:** Zero real hardware brand names, model names, logos, or copied manuals/schematics anywhere in code, UI labels, presets, or docs.
- [ ] **License Compliance:** All new code uses `SPDX-License-Identifier: GPL-3.0-or-later`; any new third-party dependency, font, or asset is GPLv3-compatible and logged in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
- [ ] **Tests & Docs:** Headless unit tests pass cleanly, compiler warnings are zero, and relevant `docs/` files are updated if behavior or schemas changed.
