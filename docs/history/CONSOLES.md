> **Archived proposal.** Use the [current AM2442 guide](../CONSOLES.md) for implementation.

# ConsoleLab — Console Catalog, Signal Flow & Definition Schema

> The [interactive console guide](../STUDIO.md) describes the current implementation. The earlier design notes below are kept for historical context.

## 1. Clean-Room Naming Philosophy & Working Brand Catalog

To ensure ConsoleLab remains 100% free of third-party trademark, logo, or trade-dress conflicts, every console in ConsoleLab belongs to an **original fictional brand and model line** engineered cleanly from standard analog console topologies and audio engineering principles.

> **Working Names:** The brand and model names below are clean-room working names and can be customized freely during Phase 0/1 review.

| Brand & Series | Models | Target Role | Input Configurations | Aux / Bus Architecture | Status |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Solis Audio — M-Series** | `Solis M-12`, `Solis M-16`, `Solis M-24` *(Reference)*, `Solis M-32` | Flagship hybrid analog recording & live console for remote teaching | **12, 16, 24, or 32** input channels (mix of Mono Mic/Line + Stereo Line + Stereo Utility) | **4 Aux Sends (`AUX 1–4`, Pre/Post) + 1 FX Send = 5 Auxes total** on M-24/M-32 (configurable 2–4 Auxes + FX on M-12/M-16), **Sub 1–2** stereo group, **Main L/R** | **Phase 1–5 Target** |
| **Vektor Audio — C-Series** | `Vektor C-8`, `Vektor C-12` | Compact small-format entry mixer for foundational signal-flow lessons | **8 or 12** channels (compact rotary/fader layout, fixed 3-band EQ, 1–2 Aux sends) | **1–2 Aux/FX sends**, **Main L/R**, Phones/Ctrl Room | **Phase 6 Expansion** |

### Channel Allocation Across `Solis M-Series` Presets
How total input count scales across the configurable `Solis M-Series` models (with **4 Auxes + 1 FX = 5 Auxes total** standard on `Solis M-24` and `Solis M-32`):

| Model | Mono Mic/Line Strips (w/ 1-Knob Comp & Sweep Mid EQ) | Stereo Line Pairs (w/ Fixed-Mid EQ) | Stereo Utility Channel (Line / Aux-In / Bluetooth-style Demo Input) | Total Input Channels |
| :--- | :--- | :--- | :--- | :--- |
| **Solis M-12** | Ch 1–6 (6 mono) | Ch 7/8, 9/10 (2 stereo) | Ch 11/12 (1 stereo) | **12** |
| **Solis M-16** | Ch 1–8 (8 mono) | Ch 9/10, 11/12, 13/14 (3 stereo) | Ch 15/16 (1 stereo) | **16** |
| **Solis M-24** *(Flagship)* | Ch 1–12 (12 mono) | Ch 13/14, 15/16, 17/18, 19/20, 21/22 (5 stereo) | Ch 23/24 (1 stereo) | **24** |
| **Solis M-32** | Ch 1–20 (20 mono) | Ch 21/22, 23/24, 25/26, 27/28, 29/30 (5 stereo) | Ch 31/32 (1 stereo) | **32** |

---

## 2. Complete Signal Flow Blueprint (`Solis M-Series`)

Every switch, knob, and fader obeys real analog electrical and routing rules. No signal bypasses an unassigned bus or muted stage unless explicitly tapped pre-mute/pre-fader according to console schematics (such as PFL or Pre-Fader Aux).

```mermaid
flowchart LR
    subgraph Inputs["Input Patch & Mode Switch"]
        LIVE["LIVE Hardware In (XLR / TRS / Hi-Z)"]
        DAW["DAW Return (Software Bus / Interface)"]
        MTR["MTR Multitrack Player Track"]
        MODE["3-Way Input Mode Switch"]
        LIVE --> MODE
        DAW --> MODE
        MTR --> MODE
    end

    subgraph Strip["Channel Strip Signal Path"]
        PRE["Preamp Trim + Analog Noise & Soft Clip + Peak LED"]
        HPF["100 Hz Low-Cut HPF"]
        COMP["1-Knob Channel Compressor (Mono Strips)"]
        EQ["3-Band Analog EQ (Sweep Mid on Mono)"]
        PREFADER["Pre-Fader / Post-EQ Tap"]
        MUTE["MUTE Switch"]
        FADER["100mm Channel Fader"]
        PAN["PAN / Balance"]

        MODE --> PRE --> HPF --> COMP --> EQ --> PREFADER
        PREFADER --> MUTE --> FADER --> PAN
    end

    subgraph SendsAndSolo["Aux, FX & Solo Taps"]
        AUXPRE["Aux 1..N (When Set PRE)"]
        AUXPOST["Aux 1..N (When Set POST)"]
        FXSEND["FX Send (Post-Fader)"]
        PFL["PFL Solo Tap (Pre-Fader, Pre-Mute)"]

        PREFADER --> AUXPRE
        PREFADER --> PFL
        FADER --> AUXPOST
        FADER --> FXSEND
    end

    subgraph Buses["Analog Summing & Master Section"]
        SUBBUS["SUB 1-2 Stereo Group"]
        MAINBUS["MAIN L/R Summing Bus (Airwindows-Style Nonlinear Sum)"]
        GEQ["7-Band Master Graphic EQ (Main or Aux 1/2 Insert)"]
        CRMATRIX["Control Room & Phones Matrix (PFL Overrides Main/Sub)"]
        MAINFADER["Main 100mm Master Fader"]

        PAN -- "SUB Assign" --> SUBBUS
        PAN -- "MAIN Assign" --> MAINBUS
        SUBBUS -- "Sub-to-Main" --> MAINBUS
        MAINBUS --> GEQ --> MAINFADER
        PFL -. "Priority Solo" .-> CRMATRIX
        SUBBUS --> CRMATRIX
        MAINFADER --> CRMATRIX
    end

    subgraph OffBoard["Off-Board Output Protection (External to Desk)"]
        PROT["Optional Output Compressor + Brickwall Safety Limiter"]
        HWOUT["Routable Hardware Outputs"]
        MAINFADER --> PROT --> HWOUT
        CRMATRIX --> PROT
    end
```

### Detailed Stage Behavior

#### A. Mono Channel Strips
1. **3-Way Input Mode (`LIVE` / `DAW` / `MTR`):** Explicitly teaches hybrid console workflows—switching between physical/interface live inputs, DAW return stems, or multitrack deck playback. Selecting `LIVE` with nothing patched produces only realistic analog preamp self-noise.
2. **Preamp Trim & Analog Front-End:** Adjusts gain (e.g., `0 dB to +50 dB` mic range / `-10 dB to +40 dB` line pad). Models thermal noise floor, harmonic warmth as levels approach headroom, soft saturation, and a Peak LED illuminating ~3 dB before hard analog clip.
3. **Hi-Z Switch (Channels 1–2):** Simulates high-impedance instrument pickup loading/gain calibration for direct electric guitar/bass lessons.
4. **100 Hz High-Pass Filter (`LOW CUT`):** 12 dB/oct or 18 dB/oct Butterworth/WDF filter removing rumble and proximity mud.
5. **1-Knob Analog Compressor (Mono Channels):** Single control simultaneously scaling threshold/ratio/makeup to teach fast dynamic control with an amber Gain Reduction (GR) LED.
6. **3-Band Semi-Parametric EQ:**
   - **High Shelf:** `12 kHz` (`±15 dB`)
   - **Mid Bell:** `100 Hz – 8 kHz` sweepable frequency + `±15 dB` gain
   - **Low Shelf:** `80 Hz` (`±15 dB`)
7. **Configurable Aux / Monitor Sends (`AUX 1..N`) & `FX` Send:**
   - Configurable `2`, `3`, or `4` Aux sends per console session, each with a `PRE / POST` switch (or per-pair/global selector matching the console spec) so students learn why stage monitors use `PRE` while reverb sends use `POST`.
   - Dedicated `FX` send (post-fader) feeding a clean built-in educational stereo reverb/delay engine returning to the `FX Return` strip.
8. **Routing, Solo & Fader:**
   - `MUTE` silences Main, Sub, and Post-Fader Aux/FX sends while preserving `PFL` and `PRE` Aux behavior (critical real-world console nuance!).
   - `PFL` routes pre-fader mono signal to the Control Room / Phones monitor matrix and solo meter without affecting the Main L/R output.
   - `PAN` follows realistic `-3 dB` / `-4.5 dB` constant-power analog pan law.
   - `MAIN` and `SUB 1-2` assign switches route post-fader/post-pan signal to the summing buses.
   - `100mm Fader` spans `-∞` to `+10 dB` with an authentic logarithmic audio taper and `0 dB` unity detent.

#### B. Stereo Line & Stereo Utility Strips
- Dual balanced L/R summing or true stereo processing (`Trim`, `3-Band Fixed-Mid EQ` centered at `2.5 kHz`, `Aux 1..N`, `FX`, `BAL`, `MUTE`, `PFL`, `SUB/MAIN` assign, `100mm Fader`).
- **Stereo Utility Channel (last pair):** Simplified strip simulating RCA / 3.5mm playback return (`Trim`, `Aux/FX`, `Mute`, `PFL`, `Main` assign, `Fader`)—ideal for playing reference tracks during class.

#### C. Master, Summing & Top-Right Clean Layout
- **Top Jack Bay:** Includes the physical top-edge XLR / 1/4" TRS input jack bay and master `FX SEND` / `MON` output jacks for visible patch-cable routing.
- **Clean Top-Right Master Area:** Replaces physical hardware SD-recorder controls with a crisp **OLED FX/Status display**, **7-Band Master Graphic EQ**, and large stereo **Main / PFL LED meters** (and per-channel strips omit `REC` arm buttons, matching the dedicated Multitrack Window workflow).
- **Analog Bus Summing:** Main L/R, Sub 1–2, Aux 1..N, and FX buses apply gentle resistive summing nonlinearities, saturation headroom, and optional subtle inter-channel crosstalk rather than sterile floating-point addition.
- **7-Band Master Graphic EQ:** Assignable across `MAIN L/R` or `AUX 1/2` (or bypassed), teaching room ringing control and feedback notch lessons.
- **Control Room & Phones Matrix:** Source selectors (`MAIN`, `SUB`, `AUX`) plus automatic **PFL Priority Override**—whenever any channel `PFL` is active, Control Room/Phones switch to solo monitoring and display the PFL level on the main meters (with a clear `PFL ACTIVE` indicator), while Main XLR outputs continue uninterrupted.
- **Off-Board Protection Stage:** Sits clearly **outside** the console surface in the signal chain. Provides an optional gentle Output Compressor + Brickwall Safety Limiter (defaulting to a safe `-1.0 dBFS` ceiling) so students cannot damage speakers or ears while experimenting with console clipping.

---

## 3. Clean-Room Outboard Rack Catalog & Free-Space Patching

Alongside the mixing console, ConsoleLab's free-space studio canvas supports draggable 19-inch outboard rack hardware connected via interactive TRS patch cables:

| Brand & Model | Format | Role | Faceplate & Patch Strip | Status |
| :--- | :--- | :--- | :--- | :--- |
| **Aurelia Audio — R-200** | 19-inch Rack Processor | Studio Digital Reverb / Multi-FX unit | Classic deep studio blue brushed-anodized faceplate, rack ears, recessed glowing LED program display (`P04 LARGE HALL`), rotary Input/Mix/Decay/Pre-Delay/Output knobs, illuminated buttons, and an **integrated top-edge 1/4" TRS patch strip (`IN L`, `IN R`, `OUT L`, `OUT R`)** | **GUI Spike + Phase 4 Target** |
| **Future Outboard Units** | 1U / 2U Rack Units | Off-Board Safety Limiter, Dual 31-Band Graphic EQ, Stereo Bus Compressor | Top-edge TRS patch strips for live device-to-device cabling | **Planned Expansion** |

---

## 4. Declarative Console Definition Schema (Draft v0.1)

Consoles are defined declaratively so `src/core/` can instantiate `Solis M-12/16/24/32` (with configurable Aux counts) or future consoles like `Vektor C-8` without hardcoding strips in C++.

```json
{
  "schemaVersion": "0.1.0",
  "consoleId": "solis-m24",
  "brand": "Solis Audio",
  "model": "M-24",
  "category": "hybrid-analog-console",
  "configurableOptions": {
    "supportedChannelCounts": [12, 16, 24, 32],
    "defaultChannelCount": 24,
    "supportedAuxCounts": [2, 3, 4],
    "defaultAuxCount": 2
  },
  "analogCalibration": {
    "nominalDbu": 4.0,
    "headroomDb": 18.0,
    "preampSelfNoiseDbfs": -88.0,
    "summingTopology": "resistive-encode-decode-v1",
    "crosstalkDb": -78.0,
    "panLawDb": -3.0
  },
  "buses": [
    { "id": "main", "type": "stereo", "hasGraphicEqSlot": true, "hasMasterFader": true },
    { "id": "sub12", "type": "stereo", "routableToMain": true },
    { "id": "aux", "type": "mono_array", "countFromOption": "auxCount", "supportsPrePost": true },
    { "id": "fx", "type": "mono_to_stereo_fx", "internalProcessor": "hall-plate-delay" }
  ],
  "stripGroups": [
    {
      "groupId": "mono-inputs",
      "template": "solis_mono_strip_v1",
      "count": 12,
      "features": {
        "hasHiZOnIndices": [0, 1],
        "hasInsertOnIndices": [0, 1],
        "hpfHz": 100.0,
        "oneKnobComp": true,
        "eqType": "3band-sweep-mid"
      }
    },
    {
      "groupId": "stereo-inputs",
      "template": "solis_stereo_strip_v1",
      "count": 5,
      "features": {
        "hpfHz": 100.0,
        "oneKnobComp": false,
        "eqType": "3band-fixed-mid-2500hz"
      }
    },
    {
      "groupId": "utility-stereo",
      "template": "solis_utility_stereo_v1",
      "count": 1
    }
  ],
  "layout": {
    "chassisMaterial": "charcoal-powdercoat",
    "sideCheeks": "walnut-matte",
    "stripPitchMm": 24.0,
    "faderThrowMm": 100.0,
    "masterSectionWidthMm": 144.0
  }
}
```
