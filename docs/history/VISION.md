> **Archived proposal.** Use the [current AM2442 guide](../VISION.md) for implementation.

# ConsoleLab — Vision & Product Charter

> The [interactive console guide](../STUDIO.md) describes the current implementation. The earlier design notes below are kept for historical context.

## 1. Why ConsoleLab Exists

Teaching how an analog mixing console actually works over a video call is frustrating for both teacher and student:

- **Overhead cameras fail in practice:** Classroom lighting glares off metallic faceplates, auto-focus hunts every time a hand reaches for a knob, and tiny silkscreen labels become unreadable compression blocks on Zoom, Meet, or OBS.
- **Physical access is unequal:** Remote students rarely own a 16- or 24-channel analog console at home, so they watch passively instead of building muscle memory around gain staging, aux routing, and troubleshooting.
- **Commercial DAW mixers hide analog habits:** Modern DAW software mixers abstract away preamp headroom, pre-fader vs. post-fader aux behavior, PFL vs. main monitor priority, mute-vs-assign routing, and analog summing saturation.

**ConsoleLab exists to replace the overhead camera and give every teacher and student a free, faithful, tactile virtual analog console on any Windows, macOS, or Linux computer.**

---

## 2. Who It Serves

1. **Remote Audio & Music Production Teachers (Primary Presenter):** Need an instantly legible, realistic analog desk they can share live over video calls, zoom effortlessly into individual channel strips or master buses, inject test tones, load multitrack exercises, and demonstrate mistakes and fixes in real time.
2. **Audio Engineering Students & Self-Learners (Primary Practitioner):** Need a responsive, safe sandbox on a regular laptop to practice proper gain staging, EQ shaping, monitor mixes, FX loops, PFL soloing, and signal-flow debugging without risking studio hardware or blowing out their speakers.
3. **Educators Worldwide (Open-Source Community):** Instructors at schools, community studios, and online courses who want to share repeatable `.consolelab` lab exercises, broken-routing troubleshooting drills, and new console models freely.

ConsoleLab is explicitly designed as a **learning and teaching laboratory**, not a commercial studio production DAW.

---

## 3. Core Product Pillars

### Pillar 1 — Realistic Orthographic Analog Desk
- A clean top-down orthographic console surface inspired by the tactile craft of modern pro-audio hardware emulations—brushed metal, matte chassis finish, beveled knobs with cast shadows, recessed fader slots, wood side cheeks, and backlit buttons.
- Crisp, vector-rendered silkscreen text and dB/Hz scale markings so every label stays legible on 1080p video streams whether viewing the full 24-channel desk or zoomed into one strip.

### Pillar 2 — Faithful Analog Signal Flow & Nuances
- Every knob, switch, fader, and jack behaves like real analog electronics and console routing:
  - Switchable input sources (`LIVE` hardware input / `DAW` USB-style return / `MTR` multitrack deck playback).
  - Preamp gain staging with realistic noise floor, soft analog saturation, and true clip/peak LED indicators.
  - High-pass filter (100 Hz low-cut), single-knob channel compressor, 3-band EQ with sweepable mid, configurable pre/post Aux/Monitor sends, FX send/return, Mute, PFL solo, Sub-group and Main bus assignment, and 100mm faders.
  - Non-linear analog bus summing and subtle inter-channel crosstalk rather than sterile digital addition.

### Pillar 3 — Off-Board Output Protection (Safe Listening)
- An optional, clearly separated **off-board Output Compressor & Brickwall Safety Limiter** sits *after* the console's physical Main/Monitor outputs and *before* the computer's audio interface/speakers.
- Students can deliberately overdrive the virtual console's preamp or main bus to hear authentic analog clipping and distortion **without** sending dangerous digital overs or feedback spikes to their headphones or classroom monitors.

### Pillar 4 — Built-In Multitrack Player & Routable I/O
- A **Separate Native OS Multitrack Window** (draggable onto a second monitor for classroom demos) lets teachers and students drop in multitrack audio stems (WAV/FLAC/MP3), inspect waveforms against a timeline ruler/grid, toggle per-track **Mute** and **Solo**, and route each track to any console channel (`MTR` or `DAW` mode)—strictly keeping focus on mixing by omitting Record Arm and Input Monitoring controls.
- Real hardware microphone/line inputs can also be patched into channels alongside multitrack stems, and console buses (`Main L/R`, `Sub 1-2`, `Aux 1..N`, `Phones/Control Room`) can be routed to available hardware outputs.

### Pillar 5 — Free-Space Studio Canvas & Patchable Outboard Gear
- The main workspace acts as a **motion-smoothed free-space studio canvas**: instructors can smoothly pan (middle-mouse drag) and zoom around the console and freely place 19-inch outboard rack units (such as a classic studio digital reverb, stereo compressor, or graphic EQ) right alongside the desk, visibly patching hanging 1/4" TRS cables from device to device during lessons.

### Pillar 5 — Built-In Teaching & Troubleshooting Aids
- **Built-In Test Oscillator:** Generate a 1 kHz sine wave, pink noise, or white noise at calibrated levels directly into any channel or bus for gain-staging and meter lessons.
- **"Zero the Board":** One-click normalization to reset every fader, pan, EQ, gain, and switch to a clean starting state before class.
- **Toggleable Signal-Flow Inspector:** An optional educational overlay that highlights active signal paths or answers *"Why am I not hearing Channel 4?"* (e.g., `MUTE engaged`, `MAIN assign off`, `Mode set to LIVE with no input`, or `Another channel PFL active`).
- **Portable Lesson Snapshots (`.consolelab`):** Teachers can save console state + track assignments as lightweight files so students can open ready-made exercises or "fix the broken board" quizzes.

### Pillar 6 — Configurable & Multi-Console Extensible
- Launch flagship series (**Solis Audio M-Series**) configurable across **12, 16, 24, and 32 inputs** and **configurable aux counts**, driven by declarative console definitions so future compact beginner desks (e.g., **Vektor Audio C-Series**) plug into the same core engine cleanly.

---

## 4. Explicit Non-Goals (v1)

To keep ConsoleLab ultra-lean, fast, and focused on analog console mastery, v1 will **not** include:
- Full commercial DAW features (MIDI sequencing, piano roll, notation, video timeline, or beat-slicing/time-stretching).
- Third-party plugin hosting (VST3, AU, CLAP, or LV2).
- Heavy offline-style SPICE circuit netlist simulation that cannot run smoothly on 24–32 channels in real time on a student laptop.
- User accounts, cloud storage, telemetry, crash-reporting phone-homes, or proprietary DRM.

---

## 5. Explicit Anti-Goals (Failure Modes to Prevent)

ConsoleLab fails its mission even if the code compiles whenever any of these happen:
- **Illegible over screen-share:** Tiny low-contrast labels or blurry raster textures that become unreadable on Zoom/Meet.
- **Laptop lag or audio glitches:** High CPU/GPU demand that causes crackling audio or stuttering faders when a teacher runs Zoom/OBS alongside ConsoleLab.
- **Dishonest "digital shortcuts":** Skipping PFL priority logic, ignoring pre/post aux tap points, or letting muted/unassigned channels leak or behave inconsistently with analog desk schematics.
- **Brand/trademark entanglement:** Using real manufacturer names, logos, or copied panel art that puts the open-source project at legal risk.
