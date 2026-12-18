// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/platform.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <windows.h>
#include <knownfolders.h>
#include <objbase.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <cwctype>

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

std::string wideToUtf8(const wchar_t* s) {
    if (s == nullptr || *s == L'\0')
        return {};
    const int length = lstrlenW(s);
    int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, length, nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
        needed = WideCharToMultiByte(CP_UTF8, 0, s, length, nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
        return {};
    std::string out(static_cast<size_t>(needed), '\0');
    if (WideCharToMultiByte(CP_UTF8, 0, s, length, out.data(), needed, nullptr, nullptr) <= 0)
        return {};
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

std::optional<std::filesystem::path> openFileDialog(const wchar_t* title,
                                                    const COMDLG_FILTERSPEC* filters,
                                                    UINT filterCount, void* ownerWindow,
                                                    bool strictFileTypes = false) {
    ComStaGuard com;
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.put())))) {
        return std::nullopt;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        options |= FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM;
        if (strictFileTypes)
            options |= FOS_STRICTFILETYPES;
        dialog->SetOptions(options);
    }
    dialog->SetFileTypes(filterCount, filters);
    dialog->SetFileTypeIndex(1);
    dialog->SetTitle(title);

    if (FAILED(dialog->Show(static_cast<HWND>(ownerWindow))))
        return std::nullopt;
    return readSingleResult(dialog.ptr);
}

std::optional<std::filesystem::path> saveFileDialog(const std::filesystem::path& defaultName,
                                                    const wchar_t* title,
                                                    const COMDLG_FILTERSPEC* filters,
                                                    UINT filterCount,
                                                    const wchar_t* extensionWithDot,
                                                    const wchar_t* fallbackName,
                                                    void* ownerWindow,
                                                    bool strictFileTypes = false) {
    ComStaGuard com;
    ComPtr<IFileSaveDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.put())))) {
        return std::nullopt;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        options |= FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM;
        if (strictFileTypes)
            options |= FOS_STRICTFILETYPES;
        dialog->SetOptions(options);
    }
    dialog->SetFileTypes(filterCount, filters);
    dialog->SetFileTypeIndex(1);
    dialog->SetDefaultExtension(extensionWithDot + 1);
    dialog->SetTitle(title);

    if (!defaultName.empty()) {
        std::filesystem::path fname = defaultName.filename();
        if (fname.extension() != extensionWithDot)
            fname.replace_extension(extensionWithDot);
        dialog->SetFileName(fname.c_str());
    } else {
        dialog->SetFileName(fallbackName);
    }

    if (FAILED(dialog->Show(static_cast<HWND>(ownerWindow))))
        return std::nullopt;

    auto result = readSingleResult(dialog.ptr);
    if (result && !result->has_extension())
        result->replace_extension(extensionWithDot);
    return result;
}

bool hasExtensionCaseInsensitive(const std::filesystem::path& path, const wchar_t* extension) {
    std::wstring actual = path.extension().wstring();
    std::wstring expected(extension);
    std::transform(actual.begin(), actual.end(), actual.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    std::transform(expected.begin(), expected.end(), expected.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return actual == expected;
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

std::optional<std::filesystem::path> openFolderDialog(void* ownerWindow, const std::string& title) {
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
    const std::wstring wideTitle = title.empty() ? L"Select Folder to Search for Audio Files" : utf8ToWide(title);
    dialog->SetTitle(wideTitle.empty() ? L"Select Folder to Search for Audio Files" : wideTitle.c_str());

    if (FAILED(dialog->Show(static_cast<HWND>(ownerWindow))))
        return std::nullopt;
    return readSingleResult(dialog.ptr);
}

std::optional<std::filesystem::path> openSessionFileDialog(void* ownerWindow) {
    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"ConsoleLab Sessions (*.clsession)", L"*.clsession"},
        {L"All Files (*.*)", L"*.*"},
    };
    return openFileDialog(L"Open ConsoleLab Session", kFilters,
                          static_cast<UINT>(sizeof(kFilters) / sizeof(kFilters[0])), ownerWindow);
}

std::optional<std::filesystem::path> saveSessionFileDialog(const std::filesystem::path& defaultName,
                                                           void* ownerWindow) {
    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"ConsoleLab Session (*.clsession)", L"*.clsession"},
        {L"All Files (*.*)", L"*.*"},
    };
    return saveFileDialog(defaultName, L"Save ConsoleLab Session", kFilters,
                          static_cast<UINT>(sizeof(kFilters) / sizeof(kFilters[0])),
                          L".clsession", L"Untitled.clsession", ownerWindow);
}

std::optional<std::filesystem::path> openSessionArchiveDialog(void* ownerWindow) {
    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"ConsoleLab Session Archives (*.zip)", L"*.zip"},
    };
    auto result = openFileDialog(L"Import ConsoleLab Session Archive", kFilters,
                                 static_cast<UINT>(sizeof(kFilters) / sizeof(kFilters[0])), ownerWindow, true);
    if (result && !hasExtensionCaseInsensitive(*result, L".zip"))
        return std::nullopt;
    return result;
}

std::optional<std::filesystem::path> saveSessionArchiveDialog(const std::filesystem::path& defaultName,
                                                              void* ownerWindow) {
    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"ConsoleLab Session Archive (*.zip)", L"*.zip"},
    };
    auto result = saveFileDialog(defaultName, L"Export ConsoleLab Session Archive", kFilters,
                                 static_cast<UINT>(sizeof(kFilters) / sizeof(kFilters[0])),
                                 L".zip", L"Untitled.zip", ownerWindow, true);
    if (result && !hasExtensionCaseInsensitive(*result, L".zip"))
        return std::nullopt;
    return result;
}

std::vector<std::string> commandLineArguments(int argc, char** argv) {
    int wideArgc = 0;
    LPWSTR* wideArgv = CommandLineToArgvW(GetCommandLineW(), &wideArgc);
    if (wideArgv != nullptr) {
        std::vector<std::string> result;
        result.reserve(static_cast<size_t>(wideArgc));
        for (int i = 0; i < wideArgc; ++i)
            result.push_back(wideToUtf8(wideArgv[i]));
        LocalFree(wideArgv);
        return result;
    }

    std::vector<std::string> fallback;
    if (argc > 0 && argv != nullptr) {
        fallback.reserve(static_cast<size_t>(argc));
        for (int i = 0; i < argc; ++i)
            fallback.emplace_back(argv[i] ? argv[i] : "");
    }
    return fallback;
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
