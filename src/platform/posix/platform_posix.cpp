// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/platform.hpp"
#include <algorithm>
#include <cctype>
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

std::string shellQuote(const std::string& argument) {
    std::string quoted = "'";
    for (const char ch : argument) {
        if (ch == '\'')
            quoted += "'\\''";
        else
            quoted += ch;
    }
    quoted += '\'';
    return quoted;
}

#if defined(__APPLE__)
std::string appleScriptStringLiteral(const std::string& value) {
    std::string escaped = "\"";
    for (const char ch : value) {
        if (ch == '\\' || ch == '"')
            escaped += '\\';
        if (ch == '\n' || ch == '\r')
            escaped += ' ';
        else
            escaped += ch;
    }
    escaped += '"';
    return escaped;
}
#endif

bool hasExtensionCaseInsensitive(const std::filesystem::path& path, const std::string& expected) {
    std::string actual = path.extension().string();
    std::string normalizedExpected = expected;
    const auto lower = [](std::string& value) {
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    };
    lower(actual);
    lower(normalizedExpected);
    return actual == normalizedExpected;
}

std::optional<std::filesystem::path> openTypedFileDialog(const std::string& title,
                                                         const std::string& extension,
                                                         const std::string& filterName,
                                                         bool includeAllFiles) {
#if defined(__APPLE__)
    (void)filterName;
    (void)includeAllFiles;
    const std::string script = "POSIX path of (choose file with prompt " + appleScriptStringLiteral(title) +
                               " of type {" + appleScriptStringLiteral(extension) + "})";
    const std::string command = "osascript -e " + shellQuote(script) + " 2>/dev/null";
#else
    const std::string fileFilter = filterName + " | *." + extension;
    std::string command = "zenity --file-selection --title=" + shellQuote(title) +
                          " --file-filter=" + shellQuote(fileFilter);
    if (includeAllFiles)
        command += " --file-filter='All Files | *'";
    command += " 2>/dev/null";
#endif
    auto picker = runPickerCommand(command.c_str(), '\n');
#if !defined(__APPLE__)
    if (picker.commandMissing) {
        const std::string filter = filterName + " (*." + extension + ")";
        const std::string fallback = "kdialog --getopenfilename . " + shellQuote(filter) +
                                     " " + shellQuote(title) + " 2>/dev/null";
        picker = runPickerCommand(fallback.c_str(), '\n');
    }
#endif
    auto result = firstOrNull(std::move(picker.files));
    if (result && !includeAllFiles && !hasExtensionCaseInsensitive(*result, "." + extension))
        return std::nullopt;
    return result;
}

std::optional<std::filesystem::path> saveTypedFileDialog(const std::string& title,
                                                         const std::string& extension,
                                                         const std::string& filterName,
                                                         const std::filesystem::path& defaultName,
                                                         bool includeAllFiles) {
    std::filesystem::path suggestedName = defaultName.empty() ? std::filesystem::path("Untitled")
                                                              : defaultName.filename();
    if (suggestedName.extension() != ("." + extension))
        suggestedName.replace_extension("." + extension);
    const std::string suggested = suggestedName.string();
#if defined(__APPLE__)
    (void)filterName;
    (void)includeAllFiles;
    const std::string script = "POSIX path of (choose file name with prompt " + appleScriptStringLiteral(title) +
                               " default name " + appleScriptStringLiteral(suggested) + ")";
    const std::string command = "osascript -e " + shellQuote(script) + " 2>/dev/null";
#else
    const std::string filter = filterName + " (*." + extension + ")";
    std::string command = "zenity --file-selection --save --confirm-overwrite --title=" +
                          shellQuote(title) + " --filename=" + shellQuote(suggested) +
                          " --file-filter=" + shellQuote(filter);
    if (includeAllFiles)
        command += " --file-filter='All Files | *'";
    command += " 2>/dev/null";
#endif
    auto picker = runPickerCommand(command.c_str(), '\n');
#if !defined(__APPLE__)
    if (picker.commandMissing) {
        const std::string fallback = "kdialog --getsavefilename " + shellQuote(suggested) + " " +
                                     shellQuote(filter) + " " + shellQuote(title) + " 2>/dev/null";
        picker = runPickerCommand(fallback.c_str(), '\n');
    }
#endif
    auto result = firstOrNull(std::move(picker.files));
    if (result && !result->has_extension()) {
        auto extended = *result;
        extended.replace_extension("." + extension);
        std::error_code ec;
        if (std::filesystem::exists(extended, ec) || ec)
            return std::nullopt;
        result = std::move(extended);
    }
    if (result && !includeAllFiles && !hasExtensionCaseInsensitive(*result, "." + extension))
        return std::nullopt;
    return result;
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

std::optional<std::filesystem::path> openFolderDialog(void* /*ownerWindow*/, const std::string& title) {
    const std::string prompt = title.empty() ? "Select Folder to Search for Audio Files" : title;
#if defined(__APPLE__)
    const std::string script = "POSIX path of (choose folder with prompt " + appleScriptStringLiteral(prompt) + ")";
    const std::string command = "osascript -e " + shellQuote(script) + " 2>/dev/null";
    return firstOrNull(runPickerCommand(command.c_str(), '\n').files);
#else
    const std::string command = "zenity --file-selection --directory --title=" + shellQuote(prompt) +
                                " 2>/dev/null";
    auto zenity = runPickerCommand(command.c_str(), '\n');
    if (!zenity.commandMissing)
        return firstOrNull(std::move(zenity.files));
    const std::string fallback = "kdialog --getexistingdirectory . " + shellQuote(prompt) + " 2>/dev/null";
    return firstOrNull(runPickerCommand(fallback.c_str(), '\n').files);
#endif
}

std::optional<std::filesystem::path> openSessionFileDialog(void* /*ownerWindow*/) {
    return openTypedFileDialog("Open ConsoleLab Session", "clsession", "ConsoleLab Sessions", true);
}

std::optional<std::filesystem::path> saveSessionFileDialog(
    const std::filesystem::path& defaultName, void* /*ownerWindow*/) {
    return saveTypedFileDialog("Save ConsoleLab Session", "clsession", "ConsoleLab Sessions", defaultName, true);
}

std::optional<std::filesystem::path> openSessionArchiveDialog(void* /*ownerWindow*/) {
    return openTypedFileDialog("Import ConsoleLab Session Archive", "zip", "ConsoleLab Session Archives", false);
}

std::optional<std::filesystem::path> saveSessionArchiveDialog(
    const std::filesystem::path& defaultName, void* /*ownerWindow*/) {
    return saveTypedFileDialog("Export ConsoleLab Session Archive", "zip", "ConsoleLab Session Archive",
                               defaultName, false);
}

std::vector<std::string> commandLineArguments(int argc, char** argv) {
    std::vector<std::string> result;
    if (argc > 0 && argv != nullptr) {
        result.reserve(static_cast<size_t>(argc));
        for (int i = 0; i < argc; ++i)
            result.emplace_back(argv[i] ? argv[i] : "");
    }
    return result;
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
