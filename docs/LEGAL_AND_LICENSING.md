# ConsoleLab — Legal, Licensing & Clean-Room Policy

> The [interactive console guide](STUDIO.md) describes the current implementation. The earlier design notes below are kept for historical context.

## 1. Project License: `GNU GPL-3.0-or-later`

ConsoleLab is dedicated as a **free, open-source educational tool** for teachers and students worldwide. Choosing the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)** protects that mission in three ways:

1. **Guaranteed Freedom Forever:** Anyone can download, use, study, modify, and share ConsoleLab for classrooms, schools, and self-study at zero cost—and improvements distributed by others must remain open source under the same terms.
2. **Ecosystem Compatibility:** `GPL-3.0-or-later` is cleanly compatible with permissive dependencies (`MIT`, `MIT-0`, `BSD-2-Clause`, `BSD-3-Clause`, `Apache-2.0`, `ISC`, `zlib`) **and** with Steinberg's October 2025 **GPLv3** license option for the **ASIO SDK**, should optional Windows ASIO support be compiled in later.
3. **Zero Framework Licensing Conflicts:** Avoids proprietary SDK terms or commercial dual-licensing uncertainty.

### Canonical `LICENSE` File & SPDX Headers
- **Before first public release or tagged push:** Download the verbatim GNU GPLv3 license text directly from the Free Software Foundation (`https://www.gnu.org/licenses/gpl-3.0.txt`) and save it unaltered as `LICENSE` at the repository root. *(Never write or summarize a `LICENSE` file from memory.)*
- **Source File Headers:** Every ConsoleLab-authored `.hpp`, `.cpp`, `.glsl`/shader, and build/test script must include:
  ```cpp
  // SPDX-License-Identifier: GPL-3.0-or-later
  ```

---

## 2. Third-Party Dependency Policy

Every third-party library, shader, font, icon, or audio file added to this repository must pass license compatibility review and be logged in [../THIRD_PARTY_LICENSES.md](../THIRD_PARTY_LICENSES.md) **in the same commit or pull request**.

| Category | Allowed Licenses | Prohibited Licenses |
| :--- | :--- | :--- |
| **Source Libraries** | `MIT`, `MIT-0`, `BSD-2/3-Clause`, `Apache-2.0`, `ISC`, `zlib`, `Unlicense`, `Public Domain`, `LGPL-2.1/3.0`, `GPL-3.0` | Proprietary / closed-source SDKs, non-commercial-only licenses, `GPL-2.0-only` (incompatible with GPLv3), `WTFPL` (avoid for clarity) |
| **Fonts** | `SIL Open Font License (OFL-1.1)`, `Apache-2.0`, `Ubuntu Font License` (verify GPLv3 compatibility per font) | Commercial/desktop-only fonts (`Arial`, `Helvetica`, `Roboto` if unverified bundle, proprietary hardware fonts) |
| **Textures & Visual Assets** | Original project-authored assets, `CC0`, `CC-BY-4.0` (with attribution in `THIRD_PARTY_LICENSES.md`) | Scraped web images, copyrighted gear photos, `CC-BY-NC` (non-commercial clauses conflict with GPL distribution!) |
| **Bundled Practice Audio Stems** | Original stems donated by contributors (`CC0` / `CC-BY-4.0`), generated test signals | Commercial songs, copyrighted sample packs, `CC-BY-NC` or `CC-BY-ND` stems |

> **Important Note on Creative Commons `NC` (`CC-BY-NC`):** Never bundle `NC` (Non-Commercial) assets in the repository or installers, as GPLv3 does not permit adding "non-commercial only" restrictions to distributed works.

---

## 3. Clean-Room Hardware, Trademark & Trade-Dress Policy

ConsoleLab teaches **universal analog console engineering concepts**, not branded product replicas. To protect the open-source project and its contributors:

1. **No Real Brand or Model Names:** Never name consoles, presets, internal structs, or files after commercial audio hardware brands or models. Use original working names (e.g., **Solis Audio M-Series**, **Vektor Audio C-Series**).
2. **No Copied Panel Art or Manuals:** Never trace, scan, or embed manufacturer front-panel artwork, schematics, logos, or manual text. Design original orthographic layouts and silkscreen typography from first principles.
3. **Steinberg ASIO Trademark Compliance:** Even when using Steinberg's GPLv3-licensed ASIO SDK, **"ASIO" remains a registered trademark of Steinberg Media Technologies GmbH**. Any UI label, documentation, or logo usage mentioning ASIO must strictly follow Steinberg's published trademark guidelines and must never embed "ASIO" into ConsoleLab's product name.

---

## 4. Privacy & Classroom Safety

- ConsoleLab must never contain analytics, telemetry, automatic crash-uploaders, adware, or outbound network calls in the core app.
- Lesson files (`.consolelab`) are plain, human-inspectable JSON/archives containing no executable scripts or macros.
