// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <optional>
#include <string>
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
#if defined(_WIN32)
    bool initialized_ = false;
#endif
};

// Returns the standard per-user application config directory
// (%APPDATA%/ConsoleLab on Windows, ~/Library/Application Support/ConsoleLab on macOS,
// $XDG_CONFIG_HOME/ConsoleLab or ~/.config/ConsoleLab on Linux).
std::filesystem::path userConfigDirectory();

// Opens the native OS multi-file picker filtered to supported audio files
// (.wav, .flac, .mp3). Returns an empty vector if cancelled or unavailable.
std::vector<std::filesystem::path> openAudioFilesDialog(void* ownerWindow = nullptr);

// Opens the native OS single-file picker for locating a missing audio file.
std::optional<std::filesystem::path> openSingleAudioFileDialog(
    const std::string& suggestedFilename = {}, void* ownerWindow = nullptr);

// Opens the native OS folder picker (e.g., to search for missing audio files).
// An empty title keeps the standard missing-audio search prompt.
std::optional<std::filesystem::path> openFolderDialog(
    void* ownerWindow = nullptr, const std::string& title = {});

// Opens the native OS file picker for opening a .clsession file.
std::optional<std::filesystem::path> openSessionFileDialog(void* ownerWindow = nullptr);

// Opens the native OS save dialog for saving a .clsession file.
std::optional<std::filesystem::path> saveSessionFileDialog(
    const std::filesystem::path& defaultName = {}, void* ownerWindow = nullptr);

// Opens/saves a portable session archive (.zip).
std::optional<std::filesystem::path> openSessionArchiveDialog(void* ownerWindow = nullptr);
std::optional<std::filesystem::path> saveSessionArchiveDialog(
    const std::filesystem::path& defaultName = {}, void* ownerWindow = nullptr);

// Converts process arguments to UTF-8. Windows reads the original UTF-16 command line;
// POSIX copies the arguments supplied by the C runtime.
std::vector<std::string> commandLineArguments(int argc, char** argv);

// Returns the directory containing the running executable, falling back to argv0.
std::filesystem::path executableDirectory(const char* argv0);

} // namespace lab::platform
