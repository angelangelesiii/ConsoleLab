// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <vector>

namespace lab::platform {

// Initializes single-threaded COM/OLE (STA) on Windows so native OLE drag-and-drop,
// IFileOpenDialog, and COM-based ASIO drivers coexist cleanly on the UI thread.
// No-op on non-Windows platforms.
class ComStaGuard {
  public:
    ComStaGuard();
    ~ComStaGuard();

    ComStaGuard(const ComStaGuard&) = delete;
    ComStaGuard& operator=(const ComStaGuard&) = delete;

  private:
    bool initialized_ = false;
};

// Opens the native OS multi-file picker filtered to supported audio files
// (.wav, .flac, .mp3). Returns an empty vector if cancelled or unavailable.
std::vector<std::filesystem::path> openAudioFilesDialog(void* ownerWindow = nullptr);

// Returns the directory containing the running executable, falling back to argv0.
std::filesystem::path executableDirectory(const char* argv0);

} // namespace lab::platform
