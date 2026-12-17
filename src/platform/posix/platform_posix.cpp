// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/platform.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace lab::platform {

ComStaGuard::ComStaGuard() = default;
ComStaGuard::~ComStaGuard() = default;

namespace {

struct PickerRun {
    std::vector<std::filesystem::path> files;
    bool commandMissing = false;
};

PickerRun runPickerCommand(const char* cmd, char delim) {
    PickerRun result;
    FILE* pipe = popen(cmd, "r");
    if (!pipe) {
        result.commandMissing = true;
        return result;
    }
    std::string buf;
    char chunk[512];
    while (std::fgets(chunk, sizeof(chunk), pipe) != nullptr) {
        buf += chunk;
    }
    const int rc = pclose(pipe);
    if (rc != 0) {
        if (WIFEXITED(rc) && WEXITSTATUS(rc) == 127) {
            result.commandMissing = true;
        }
        return result;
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
            result.files.emplace_back(std::move(item));
        }
        start = end + 1;
    }
    return result;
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
               '\n')
        .files;
#else
    auto zenity = runPickerCommand(
        "zenity --file-selection --multiple --separator='\n' "
        "--title='Import Audio Files' "
        "--file-filter='Audio Files | *.wav *.flac *.mp3 *.WAV *.FLAC *.MP3' 2>/dev/null",
        '\n');
    if (!zenity.commandMissing) {
        return zenity.files;
    }
    return runPickerCommand(
               "kdialog --getopenfilename --multiple --separate-output . "
               "'Audio Files (*.wav *.flac *.mp3)' 2>/dev/null",
               '\n')
        .files;
#endif
}

std::optional<std::filesystem::path> openSingleAudioFileDialog(
    const std::string& /*suggestedFilename*/, void* /*ownerWindow*/) {
#if defined(__APPLE__)
    return firstOrNull(
        runPickerCommand(
            "osascript -e 'POSIX path of (choose file with prompt \"Locate Audio File\" "
            "of type {\"wav\",\"flac\",\"mp3\"})' 2>/dev/null",
            '\n')
            .files);
#else
    auto zenity = runPickerCommand(
        "zenity --file-selection --title='Locate Audio File' "
        "--file-filter='Audio Files | *.wav *.flac *.mp3 *.WAV *.FLAC *.MP3' 2>/dev/null",
        '\n');
    if (!zenity.commandMissing)
        return firstOrNull(std::move(zenity.files));
    return firstOrNull(
        runPickerCommand(
            "kdialog --getopenfilename . 'Audio Files (*.wav *.flac *.mp3)' 2>/dev/null", '\n')
            .files);
#endif
}

std::optional<std::filesystem::path> openFolderDialog(void* /*ownerWindow*/) {
#if defined(__APPLE__)
    return firstOrNull(
        runPickerCommand(
            "osascript -e 'POSIX path of (choose folder with prompt "
            "\"Select Folder to Search for Audio Files\")' 2>/dev/null",
            '\n')
            .files);
#else
    auto zenity = runPickerCommand(
        "zenity --file-selection --directory "
        "--title='Select Folder to Search for Audio Files' 2>/dev/null",
        '\n');
    if (!zenity.commandMissing)
        return firstOrNull(std::move(zenity.files));
    return firstOrNull(
        runPickerCommand("kdialog --getexistingdirectory . 2>/dev/null", '\n').files);
#endif
}

std::optional<std::filesystem::path> openSessionFileDialog(void* /*ownerWindow*/) {
#if defined(__APPLE__)
    return firstOrNull(
        runPickerCommand(
            "osascript -e 'POSIX path of (choose file with prompt \"Open ConsoleLab Session\" "
            "of type {\"clsession\"})' 2>/dev/null",
            '\n')
            .files);
#else
    auto zenity = runPickerCommand(
        "zenity --file-selection --title='Open ConsoleLab Session' "
        "--file-filter='ConsoleLab Sessions | *.clsession' "
        "--file-filter='All Files | *' 2>/dev/null",
        '\n');
    if (!zenity.commandMissing)
        return firstOrNull(std::move(zenity.files));
    return firstOrNull(
        runPickerCommand(
            "kdialog --getopenfilename . 'ConsoleLab Sessions (*.clsession)' 2>/dev/null", '\n')
            .files);
#endif
}

std::optional<std::filesystem::path> saveSessionFileDialog(
    const std::filesystem::path& /*defaultName*/, void* /*ownerWindow*/) {
#if defined(__APPLE__)
    auto res = firstOrNull(
        runPickerCommand(
            "osascript -e 'POSIX path of (choose file name with prompt \"Save ConsoleLab Session\" "
            "default name \"Untitled.clsession\")' 2>/dev/null",
            '\n')
            .files);
#else
    auto zenity = runPickerCommand(
        "zenity --file-selection --save --confirm-overwrite "
        "--title='Save ConsoleLab Session' --filename='Untitled.clsession' "
        "--file-filter='ConsoleLab Sessions | *.clsession' 2>/dev/null",
        '\n');
    std::optional<std::filesystem::path> res =
        !zenity.commandMissing
            ? firstOrNull(std::move(zenity.files))
            : firstOrNull(
                  runPickerCommand(
                      "kdialog --getsavefilename Untitled.clsession "
                      "'ConsoleLab Sessions (*.clsession)' 2>/dev/null",
                      '\n')
                      .files);
#endif
    if (res && !res->has_extension())
        res->replace_extension(".clsession");
    return res;
}

std::filesystem::path executableDirectory(const char* argv0) {
#if defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size > 0) {
        std::string buf(size, '\0');
        if (_NSGetExecutablePath(buf.data(), &size) == 0) {
            std::error_code ec;
            auto canon = std::filesystem::weakly_canonical(buf.c_str(), ec);
            if (!ec) {
                return canon.parent_path();
            }
        }
    }
#elif defined(__linux__)
    std::error_code ec;
    auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec && !exe.empty()) {
        return exe.parent_path();
    }
#endif
    return argv0 ? std::filesystem::absolute(argv0).parent_path() : std::filesystem::current_path();
}

} // namespace lab::platform
