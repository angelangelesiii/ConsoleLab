# Contributing to ConsoleLab

Welcome! **ConsoleLab** is a free, open-source educational analog console simulator built for audio teachers and students worldwide. Contributions from **C++ / GPU graphics developers**, **DSP engineers**, **audio instructors**, **UI/industrial designers**, and **testers** across Windows, macOS, and Linux are warmly welcomed.

---

## Before You Start

1. Read [AGENTS.md](AGENTS.md) — it contains the mandatory engineering, real-time audio safety, clean-room, and cross-platform rules for both human contributors and AI coding agents.
2. Read [docs/VISION.md](docs/VISION.md) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) to understand what ConsoleLab is (and intentionally is *not*).
3. Check [docs/ROADMAP.md](docs/ROADMAP.md) to see what phase the project is currently in.

---

## Ways to Contribute

- **Audio Educators & Students:** Review console signal-flow behavior in [docs/CONSOLES.md](docs/CONSOLES.md), suggest classroom teaching scenarios, report unintuitive controls, or donate `CC0` / `CC-BY-4.0` practice multitrack stems.
- **DSP & Audio Engineers:** Implement or refine WDF circuit stages, analog summing behavior, meter ballistics, and headless routing truth-table tests.
- **Graphics & UI Engineers:** Help craft crisp `Visage` shaders, dynamic shadows, orthographic pan/zoom ergonomics, and legible video-call typography.
- **Cross-Platform Testers:** Test audio device behavior (WASAPI, CoreAudio, PipeWire, JACK) and GPU rendering across everyday Windows, macOS, and Linux laptops.

---

## Pull Request & Compliance Checklist

Before opening a PR, verify:

- [ ] **Real-Time Safety:** Zero heap allocations, locks, or I/O inside any audio callback path.
- [ ] **Cross-Platform Hygiene:** No unguarded OS-specific headers in `src/core/`, `src/dsp/`, or generic `src/ui/`.
- [ ] **Clean-Room Check:** Zero real hardware brand names, model names, logos, or copied manuals/schematics anywhere in code, UI labels, presets, or docs.
- [ ] **License Compliance:** All new code uses `SPDX-License-Identifier: GPL-3.0-or-later`; any new third-party dependency, font, or asset is GPLv3-compatible and logged in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
- [ ] **Tests & Docs:** Headless unit tests pass cleanly, compiler warnings are zero, and relevant `docs/` files are updated if behavior or schemas changed.
