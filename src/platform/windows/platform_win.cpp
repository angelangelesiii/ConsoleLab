// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/platform.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <knownfolders.h>
#include <objbase.h>
#include <ole2.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace lab::platform {
namespace {

template <typename T>
struct ComPtr {
    T* ptr = nullptr;
    ~ComPtr() {
        if (ptr) {
            ptr->Release();
        }
    }
    ComPtr() = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    T* operator->() const { return ptr; }
    T** put() { return &ptr; }
    explicit operator bool() const { return ptr != nullptr; }
};

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty())
        return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    if (needed <= 0)
        return {};
    std::wstring out(size_t(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), needed);
    return out;
}

std::optional<std::filesystem::path> readSingleResult(IFileDialog* dialog) {
    ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(item.put())) || !item)
        return std::nullopt;
    PWSTR pathStr = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &pathStr)) || pathStr == nullptr)
        return std::nullopt;
    std::filesystem::path out(pathStr);
    CoTaskMemFree(pathStr);
    return out;
}

} // namespace

ComStaGuard::ComStaGuard() {
    const HRESULT hr = OleInitialize(nullptr);
    initialized_ = (hr == S_OK || hr == S_FALSE);
}

ComStaGuard::~ComStaGuard() {
    if (initialized_) {
        OleUninitialize();
    }
}

std::filesystem::path userConfigDirectory() {
    PWSTR roaming = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &roaming)) &&
        roaming != nullptr) {
        std::filesystem::path dir(roaming);
        CoTaskMemFree(roaming);
        return dir / "ConsoleLab";
    }
    if (roaming)
        CoTaskMemFree(roaming);
    return std::filesystem::current_path() / ".consolelab";
}

std::vector<std::filesystem::path> openAudioFilesDialog(void* ownerWindow) {
    std::vector<std::filesystem::path> results;
    ComStaGuard com;

    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.put())))) {
        return results;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST |
                           FOS_FORCEFILESYSTEM);
    }

    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"Audio Files (*.wav; *.flac; *.mp3)", L"*.wav;*.flac;*.mp3"},
        {L"WAV Audio (*.wav)", L"*.wav"},
        {L"FLAC Audio (*.flac)", L"*.flac"},
        {L"MP3 Audio (*.mp3)", L"*.mp3"},
        {L"All Files (*.*)", L"*.*"},
    };
    dialog->SetFileTypes(static_cast<UINT>(sizeof(kFilters) / sizeof(kFilters[0])), kFilters);
    dialog->SetFileTypeIndex(1);
    dialog->SetTitle(L"Import Audio Files");

    const HWND owner = static_cast<HWND>(ownerWindow);
    if (FAILED(dialog->Show(owner))) {
        return results;
    }

    ComPtr<IShellItemArray> items;
    if (FAILED(dialog->GetResults(items.put()))) {
        return results;
    }

    DWORD count = 0;
    if (FAILED(items->GetCount(&count))) {
        return results;
    }

    results.reserve(count);
    for (DWORD i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        if (FAILED(items->GetItemAt(i, item.put()))) {
            continue;
        }
        PWSTR pathStr = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &pathStr)) && pathStr != nullptr) {
            results.emplace_back(pathStr);
            CoTaskMemFree(pathStr);
        }
    }
    return results;
}

std::optional<std::filesystem::path> openSingleAudioFileDialog(const std::string& suggestedFilename,
                                                               void* ownerWindow) {
    ComStaGuard com;
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.put())))) {
        return std::nullopt;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }

    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"Audio Files (*.wav; *.flac; *.mp3)", L"*.wav;*.flac;*.mp3"},
        {L"All Files (*.*)", L"*.*"},
    };
    dialog->SetFileTypes(static_cast<UINT>(sizeof(kFilters) / sizeof(kFilters[0])), kFilters);
    dialog->SetFileTypeIndex(1);
    const std::wstring title = suggestedFilename.empty()
                                   ? L"Locate Audio File"
                                   : (L"Locate: " + utf8ToWide(suggestedFilename));
    dialog->SetTitle(title.c_str());

    if (FAILED(dialog->Show(static_cast<HWND>(ownerWindow))))
        return std::nullopt;
    return readSingleResult(dialog.ptr);
}

std::optional<std::filesystem::path> openFolderDialog(void* ownerWindow) {
    ComStaGuard com;
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.put())))) {
        return std::nullopt;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }
    dialog->SetTitle(L"Select Folder to Search for Audio Files");

    if (FAILED(dialog->Show(static_cast<HWND>(ownerWindow))))
        return std::nullopt;
    return readSingleResult(dialog.ptr);
}

std::optional<std::filesystem::path> openSessionFileDialog(void* ownerWindow) {
    ComStaGuard com;
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.put())))) {
        return std::nullopt;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }

    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"ConsoleLab Sessions (*.clsession)", L"*.clsession"},
        {L"All Files (*.*)", L"*.*"},
    };
    dialog->SetFileTypes(static_cast<UINT>(sizeof(kFilters) / sizeof(kFilters[0])), kFilters);
    dialog->SetFileTypeIndex(1);
    dialog->SetTitle(L"Open ConsoleLab Session");

    if (FAILED(dialog->Show(static_cast<HWND>(ownerWindow))))
        return std::nullopt;
    return readSingleResult(dialog.ptr);
}

std::optional<std::filesystem::path> saveSessionFileDialog(const std::filesystem::path& defaultName,
                                                           void* ownerWindow) {
    ComStaGuard com;
    ComPtr<IFileSaveDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.put())))) {
        return std::nullopt;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }

    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"ConsoleLab Session (*.clsession)", L"*.clsession"},
        {L"All Files (*.*)", L"*.*"},
    };
    dialog->SetFileTypes(static_cast<UINT>(sizeof(kFilters) / sizeof(kFilters[0])), kFilters);
    dialog->SetFileTypeIndex(1);
    dialog->SetDefaultExtension(L"clsession");
    dialog->SetTitle(L"Save ConsoleLab Session");

    if (!defaultName.empty()) {
        std::filesystem::path fname = defaultName.filename();
        if (fname.extension() != ".clsession")
            fname.replace_extension(".clsession");
        dialog->SetFileName(fname.wstring().c_str());
    } else {
        dialog->SetFileName(L"Untitled.clsession");
    }

    if (FAILED(dialog->Show(static_cast<HWND>(ownerWindow))))
        return std::nullopt;

    auto res = readSingleResult(dialog.ptr);
    if (res && !res->has_extension())
        res->replace_extension(".clsession");
    return res;
}

std::filesystem::path executableDirectory(const char* argv0) {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) {
            break;
        }
        if (len < buf.size() - 1) {
            buf.resize(len);
            return std::filesystem::path(buf).parent_path();
        }
        if (buf.size() >= 32768) {
            break;
        }
        buf.resize(buf.size() * 2, L'\0');
    }
    return argv0 ? std::filesystem::absolute(argv0).parent_path() : std::filesystem::current_path();
}

} // namespace lab::platform
