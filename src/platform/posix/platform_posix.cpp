// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/platform.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>

namespace lab::platform {

ComStaGuard::ComStaGuard() = default;
ComStaGuard::~ComStaGuard() = default;

namespace {

std::vector<std::filesystem::path> runPickerCommand(const char* cmd, char delim) {
    std::vector<std::filesystem::path> out;
    FILE* pipe = popen(cmd, "r");
    if (!pipe) {
        return out;
    }
    std::string buf;
    char chunk[512];
    while (std::fgets(chunk, sizeof(chunk), pipe) != nullptr) {
        buf += chunk;
    }
    const int rc = pclose(pipe);
    if (rc != 0) {
        return {};
    }
    size_t start = 0;
    while (start < buf.size()) {
        size_t end = buf.find(delim, start);
        if (end == std::string::npos) {
            end = buf.size();
        }
        std::string item = buf.substr(start, end - start);
        while (!item.empty() && (item.back() == '\n' || item.back() == '\r')) {
            item.pop_back();
        }
        if (!item.empty()) {
            out.emplace_back(std::move(item));
        }
        start = end + 1;
    }
    return out;
}

std::optional<std::filesystem::path> firstOrNull(std::vector<std::filesystem::path> paths) {
    if (paths.empty())
        return std::nullopt;
    return std::move(paths.front());
}

} // namespace

std::filesystem::path userConfigDirectory() {
#if defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / "Library" / "Application Support" / "ConsoleLab";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg)
        return std::filesystem::path(xdg) / "ConsoleLab";
    if (const char* home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / ".config" / "ConsoleLab";
#endif
    return std::filesystem::current_path() / ".consolelab";
}

std::vector<std::filesystem::path> openAudioFilesDialog(void* /*ownerWindow*/) {
#if defined(__APPLE__)
    return runPickerCommand(
        "osascript -e 'set fs to choose file with prompt \"Import Audio Files\" "
        "of type {\"wav\",\"flac\",\"mp3\"} with multiple selections allowed' "
        "-e 'set out to \"\"' "
        "-e 'repeat with f in fs' "
        "-e 'set out to out & POSIX path of f & linefeed' "
        "-e 'end repeat' "
        "-e 'return out' 2>/dev/null",
        '\n');
#else
    auto files = runPickerCommand(
        "zenity --file-selection --multiple --separator='\n' "
        "--title='Import Audio Files' "
        "--file-filter='Audio Files | *.wav *.flac *.mp3 *.WAV *.FLAC *.MP3' 2>/dev/null",
        '\n');
    if (!files.empty()) {
        return files;
    }
    return runPickerCommand(
        "kdialog --getopenfilename --multiple --separate-output . "
        "'Audio Files (*.wav *.flac *.mp3)' 2>/dev/null",
        '\n');
#endif
}

std::optional<std::filesystem::path> openSingleAudioFileDialog(
    const std::string& /*suggestedFilename*/, void* /*ownerWindow*/) {
#if defined(__APPLE__)
    return firstOrNull(runPickerCommand(
        "osascript -e 'POSIX path of (choose file with prompt \"Locate Audio File\" "
        "of type {\"wav\",\"flac\",\"mp3\"})' 2>/dev/null",
        '\n'));
#else
    auto files = runPickerCommand(
        "zenity --file-selection --title='Locate Audio File' "
        "--file-filter='Audio Files | *.wav *.flac *.mp3 *.WAV *.FLAC *.MP3' 2>/dev/null",
        '\n');
    if (!files.empty())
        return std::move(files.front());
    return firstOrNull(runPickerCommand(
        "kdialog --getopenfilename . 'Audio Files (*.wav *.flac *.mp3)' 2>/dev/null", '\n'));
#endif
}

std::optional<std::filesystem::path> openFolderDialog(void* /*ownerWindow*/) {
#if defined(__APPLE__)
    return firstOrNull(runPickerCommand(
        "osascript -e 'POSIX path of (choose folder with prompt "
        "\"Select Folder to Search for Audio Files\")' 2>/dev/null",
        '\n'));
#else
    auto dirs = runPickerCommand(
        "zenity --file-selection --directory "
        "--title='Select Folder to Search for Audio Files' 2>/dev/null",
        '\n');
    if (!dirs.empty())
        return std::move(dirs.front());
    return firstOrNull(runPickerCommand("kdialog --getexistingdirectory . 2>/dev/null", '\n'));
#endif
}

std::optional<std::filesystem::path> openSessionFileDialog(void* /*ownerWindow*/) {
#if defined(__APPLE__)
    return firstOrNull(runPickerCommand(
        "osascript -e 'POSIX path of (choose file with prompt \"Open ConsoleLab Session\" "
        "of type {\"clsession\"})' 2>/dev/null",
        '\n'));
#else
    auto files = runPickerCommand(
        "zenity --file-selection --title='Open ConsoleLab Session' "
        "--file-filter='ConsoleLab Sessions | *.clsession' "
        "--file-filter='All Files | *' 2>/dev/null",
        '\n');
    if (!files.empty())
        return std::move(files.front());
    return firstOrNull(runPickerCommand(
        "kdialog --getopenfilename . 'ConsoleLab Sessions (*.clsession)' 2>/dev/null", '\n'));
#endif
}

std::optional<std::filesystem::path> saveSessionFileDialog(
    const std::filesystem::path& /*defaultName*/, void* /*ownerWindow*/) {
#if defined(__APPLE__)
    auto res = firstOrNull(runPickerCommand(
        "osascript -e 'POSIX path of (choose file name with prompt \"Save ConsoleLab Session\" "
        "default name \"Untitled.clsession\")' 2>/dev/null",
        '\n'));
#else
    auto files = runPickerCommand(
        "zenity --file-selection --save --confirm-overwrite "
        "--title='Save ConsoleLab Session' --filename='Untitled.clsession' "
        "--file-filter='ConsoleLab Sessions | *.clsession' 2>/dev/null",
        '\n');
    std::optional<std::filesystem::path> res =
        !files.empty()
            ? std::optional<std::filesystem::path>(std::move(files.front()))
            : firstOrNull(runPickerCommand(
                  "kdialog --getsavefilename Untitled.clsession "
                  "'ConsoleLab Sessions (*.clsession)' 2>/dev/null",
                  '\n'));
#endif
    if (res && !res->has_extension())
        res->replace_extension(".clsession");
    return res;
}

} // namespace lab::platform
