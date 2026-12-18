# Third-Party Licenses & Asset Manifest

## Interactive console build

The active build is defined by the root CMake project. The source, original Cycles meshes and materials in `tools/parts.py`, and their rendered outputs in `studio/art` are GPL-3.0-or-later. The hardware uses no imported models, reference photographs, logos or scanned panels. Blender and its Python API are offline production tools.

| Component | Use and attribution | License |
|---|---|---|
| [Visage](https://github.com/VitalAudio/visage/tree/c4b9f297693f1241c12312f4d3121c1c4b4017c5) | Vital Audio, LLC. Pinned runtime with local sprite sizing, clipping, ordered batch, and drag-drop coordinate support in `tools/sprite.patch`, `tools/order.patch`, and `tools/dragdrop.patch`. | MIT |
| [JSON for Modern C++](https://github.com/nlohmann/json/tree/v3.12.0) | Niels Lohmann, v3.12.0. Configuration parser. | MIT |
| [miniz](https://github.com/richgel999/miniz/tree/77d0dce8627735138c51770d1799a1ef48f2117d) | ZIP session archive reader and writer, v3.1.2. Copyright 2010–2014 Rich Geldreich and Tenacious Software LLC, 2013–2014 RAD Game Tools and Valve Software. | [MIT](https://github.com/richgel999/miniz/blob/77d0dce8627735138c51770d1799a1ef48f2117d/LICENSE) |
| [stb](https://github.com/nothings/stb) | Sean Barrett and contributors, shipped by Visage. Image decoding and atlas utilities. | MIT or public domain |
| [FreeType](https://freetype.org/) | Font rasterization, 2.14.1. Portions of this software are copyright © The FreeType Project. All rights reserved. | FreeType License |
| [Permanent Marker](https://github.com/google/fonts/tree/main/apache/permanentmarker) | Copyright 2010 Font Diner, Inc. Unmodified PermanentMarker-Regular.ttf for input labels. [License](docs/PermanentMarker-LICENSE.txt) | Apache-2.0 |
| [Shantell Sans](https://github.com/arrowtype/shantell-sans) | Copyright 2022 The Shantell Sans Project Authors. Fallback for non-Latin tape labels. Static instance of Google Fonts upright variable font made with fontTools at wght 600, INFM 50, BNCE 12, SPAC 0. [License](docs/Shantell-OFL.txt) | SIL OFL 1.1 |
| Lato Regular 1.104 | Unmodified font from Visage by tyPoland Lukasz Dziedzic. See [font notice](docs/Lato-OFL.txt). | SIL OFL 1.1 |
| Droid Sans Mono | Font embedded by Visage. | Apache-2.0 |
| [Twemoji Mozilla](https://github.com/mozilla/twemoji-colr/blob/master/LICENSE.md) | Linux font embedded by Visage, Mozilla Foundation and Twemoji contributors. Unmodified. | Apache-2.0 code and [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) artwork |
| Lucide and Feather | Cursor resources included by Visage. | ISC and MIT |
| [glslang](https://github.com/KhronosGroup/glslang/blob/vulkan-sdk-1.4.341.0/LICENSE.txt) and [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross/tree/vulkan-sdk-1.4.341.0) | Shader build tools, vulkan-sdk-1.4.341.0. | glslang per-file permissive notices and SPIRV-Cross Apache-2.0 |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers/tree/v1.4.341) | Conditional graphics headers v1.4.341. | Apache-2.0 or MIT |
| [miniaudio](https://github.com/mackron/miniaudio/tree/0.11.26) | David Reid, v0.11.26 (incl. bundled `dr_wav`, `dr_flac`, `dr_mp3` decoders and resampler). | MIT-0 or public domain |
| [Steinberg ASIO SDK](https://github.com/audiosdk/asio/tree/496a0765b8bb9c26f764f22f9a9712a937177db2) | Steinberg Media Technologies GmbH (`common/asiosys.h`, `common/asio.h`, `common/iasiodrv.h`, Windows `CONSOLE_ASIO=ON`). ASIO is a trademark and software of Steinberg Media Technologies GmbH. | GPL-3.0-or-later (dual-licensed GPLv3 / Steinberg proprietary) |

The development build copies notices into `build/notices`. Retain applicable notices and corresponding source when distributing. No third-party audio media is included in the interactive console.

Every external library, font, shader reference, or demo audio stem added to **ConsoleLab** must be compatible with **`GPL-3.0-or-later`** and recorded in the table above before merging.

