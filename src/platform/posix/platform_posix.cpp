// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/platform.hpp"
#include <cstdio>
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

} // namespace lab::platform
