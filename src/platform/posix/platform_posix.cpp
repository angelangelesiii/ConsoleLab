// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/platform.hpp"
#include <cstdio>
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

} // namespace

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
