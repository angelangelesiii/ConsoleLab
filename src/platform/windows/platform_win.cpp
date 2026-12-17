// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/platform.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <ole2.h>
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
