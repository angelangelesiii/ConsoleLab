# ConsoleLab — Native GUI Look-Dev Prototype (`prototypes/gui-spike`)

> **Status:** Active Phase 0 Visual & Interaction Look-Dev Prototype (Zero DSP / Zero Audio Backend)

This native C++20 / `Visage` (Direct3D 11 on Windows) prototype validates the **Blender Cycles 3D CAD modular asset kit**, GPU-mipmapped atlas compositing, true-scale silkscreen typography, smooth inertial pan/zoom, **5-Aux Solis Audio M-24** console layout, draggable **Aurelia Audio R-200** outboard patching, floating transport HUD, and multi-window DAW layout.

For a complete technical breakdown of how the Cycles 3D CAD pipeline, GPU atlas renderer, and millimeter layout were built—and the next visual polish backlog—see [docs/GUI_PROTOTYPE_PIPELINE.md](../../docs/GUI_PROTOTYPE_PIPELINE.md).

---

## Implemented Features

- **Blender Cycles 3D CAD Modular Asset Kit (`tools/render_cycles_kit.py` → `assets/cycles/`):**
  - 7 × 64-frame `256×256` (`2048×2048` `8×8` atlas) rotating cylindrical matte-satin studio knobs with real Cycles `Shadow Catcher` alpha shadows.
  - 4 ridged 100mm concave saddle fader caps (`White`, `Amber`, `Gold`, `Red`).
  - 21mm Female/Male XLRs, satin-chrome hex-nut TRS jacks, molded UP/DOWN & backlit REC switches, optical epoxy dome LEDs, and matte-satin brushed gunmetal / slate / titanium / satin oiled walnut / cobalt panels.
- **GPU-Native Mipmapped Atlas Compositing (`cmake/visage_subrect.patch`, `src/assets.cpp`):**
  - Decodes Cycles PNGs once at startup into premultiplied-alpha-aware MIP pyramids (`256px` / `128px` / `64px`) uploaded directly to GPU `ImageAtlas` (`raw = true`) with zero CPU resizing during smooth zoom.
- **5-Aux Solis Audio M-24 (`606 mm × 552 mm`):**
  - 17 equal-width input strips (`1–12`, `13/14–19/20`, `21/22`), **4 Auxes + 1 FX = 5 Auxes total**, 5 Aux Output TRS jacks, dual Male Main Output XLRs, 7-band Master GEQ, `+48V`, `EXT. LIMITER`, recessed matrix LCD + glowing 12-segment stereo meter, 5 row-aligned Master Aux/FX knobs, 16-program FX list, and 6 aligned 100mm Master faders (`SUB`, `AUX 1–4`, `MAIN`).
- **Native Chrome & Multi-Window DAW Layout:**
  - `32 px` native Windows 11 merged title/menu bar (`src/title_bar.cpp`).
  - Compact `508 × 40 px` repositionable floating transport HUD (`src/transport_hud.cpp`).
  - Separate native OS pop-out Multitrack window (`src/multitrack_window.cpp`, strictly no Record Arm or Input Monitoring).

---

## Build & Run (Windows / MSVC + Ninja)

> Apply `cmake/visage_subrect.patch` to the fetched `visage` source tree once after initial configure (see [docs/GUI_PROTOTYPE_PIPELINE.md](../../docs/GUI_PROTOTYPE_PIPELINE.md)).

```powershell
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" && cmake -S prototypes/gui-spike -B prototypes/gui-spike/build-ninja -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_DEFAULT_CMP0141=NEW -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded'
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" && cmake --build prototypes/gui-spike/build-ninja --config Release'
.\prototypes\gui-spike\build-ninja\consolelab_gui_spike.exe
```
