// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "session_file.hpp"

namespace lab {

// Worker-thread operations. Neither the source document nor its audio is modified.
// Each unpacked project has its own folder. Return the new .clsession path.
fs::path saveSessionBundle(const SessionDocument& doc, const fs::path& sourceSession,
                           const fs::path& destinationFolder);
void exportSessionArchive(const SessionDocument& doc, const fs::path& sourceSession,
                          const fs::path& archive);
fs::path importSessionArchive(const fs::path& archive);

} // namespace lab
