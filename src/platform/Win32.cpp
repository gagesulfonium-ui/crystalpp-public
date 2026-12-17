#include "platform/Win32.h"

#include "core/Text.h"

#include <shobjidl.h>
#include <shlwapi.h>

#include <cwctype>
#include <filesystem>
#include <fstream>
#include <system_error>

#pragma comment(lib, "shlwapi.lib")

namespace cx::platform {

namespace {

int g_comInitCount = 0;

bool SetDialogFilters(IFileDialog* dialog, const std::vector<FileFilter>& filters) {
    if (!dialog || filters.empty()) return true;
    std::vector<COMDLG_FILTERSPEC> specs;
    specs.reserve(filters.size());
    for (const auto& filter : filters) specs.push_back({filter.label.c_str(), filter.pattern.c_str()});
    return SUCCEEDED(dialog->SetFileTypes(static_cast<UINT>(specs.size()), specs.data()));
}

std::optional<std::wstring> ShellItemPath(IShellItem* item) {
    if (!item) return std::nullopt;
    PWSTR path = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path) return std::nullopt;
    std::wstring result(path);
    CoTaskMemFree(path);
    return result;
}

}  // namespace

void InitializeProcess() {
    const DPI_AWARENESS_CONTEXT context = DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2;
    if (!SetProcessDpiAwarenessContext(context)) {
        SetProcessDPIAware();
    }
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(hr)) ++g_comInitCount;
}

void ShutdownProcess() {
    if (g_comInitCount > 0) {
        --g_comInitCount;
        CoUninitialize();
    }
}

std::optional<std::wstring> OpenFileDialog(HWND owner, const std::vector<FileFilter>& filters,
                                           const std::wstring& title) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return std::nullopt;
    }
    std::optional<std::wstring> result;
    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }
    if (!title.empty()) dialog->SetTitle(title.c_str());
    SetDialogFilters(dialog, filters);
    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            result = ShellItemPath(item);
            item->Release();
        }
    }
    dialog->Release();
    return result;
}

std::optional<std::wstring> SaveFileDialog(HWND owner, const std::vector<FileFilter>& filters,
                                           const std::wstring& title, const std::wstring& defaultName,
                                           const std::wstring& defaultExtension) {
    IFileSaveDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return std::nullopt;
    }
    std::optional<std::wstring> result;
    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST);
    }
    if (!title.empty()) dialog->SetTitle(title.c_str());
    if (!defaultName.empty()) dialog->SetFileName(defaultName.c_str());
    if (!defaultExtension.empty()) dialog->SetDefaultExtension(defaultExtension.c_str());
    SetDialogFilters(dialog, filters);
    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            result = ShellItemPath(item);
            item->Release();
        }
    }
    dialog->Release();
    return result;
}

std::optional<std::wstring> PickFolderDialog(HWND owner, const std::wstring& title) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return std::nullopt;
    }
    std::optional<std::wstring> result;
    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    }
    if (!title.empty()) dialog->SetTitle(title.c_str());
    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            result = ShellItemPath(item);
            item->Release();
        }
    }
    dialog->Release();
    return result;
}

void CopyTextToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory) {
        void* target = GlobalLock(memory);
        if (target) {
            memcpy(target, text.c_str(), bytes);
            GlobalUnlock(memory);
            if (!SetClipboardData(CF_UNICODETEXT, memory)) {
                GlobalFree(memory);
            }
        } else {
            GlobalFree(memory);
        }
    }
    CloseClipboard();
}

std::wstring PasteTextFromClipboard(HWND owner) {
    std::wstring result;
    if (!OpenClipboard(owner)) return result;
    if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
        const size_t maxChars = GlobalSize(handle) / sizeof(wchar_t);
        const auto* text = static_cast<const wchar_t*>(GlobalLock(handle));
        if (text && maxChars > 0) {
            const size_t len = wcsnlen(text, maxChars);
            result.assign(text, len);
            GlobalUnlock(handle);
        } else if (text) {
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    return result;
}

std::wstring ExecutablePath() {
    wchar_t buffer[MAX_PATH * 4];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    return std::wstring(buffer, length);
}

std::wstring ExecutableDirectory() {
    std::filesystem::path path(ExecutablePath());
    return path.parent_path().wstring();
}

std::wstring FileName(const std::wstring& path) { return std::filesystem::path(path).filename().wstring(); }

std::wstring FileStem(const std::wstring& path) { return std::filesystem::path(path).stem().wstring(); }

std::wstring ExtensionLower(const std::wstring& path) {
    std::wstring ext = std::filesystem::path(path).extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(towlower(ch));
    return ext;
}

std::wstring JoinPath(const std::wstring& base, const std::wstring& relative) {
    return (std::filesystem::path(base) / relative).wstring();
}

bool FileExists(const std::wstring& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

bool DirectoryExists(const std::wstring& path) {
    std::error_code error;
    return std::filesystem::is_directory(path, error);
}

std::vector<std::wstring> ListFiles(const std::wstring& directory, const std::wstring& extensionLower) {
    std::vector<std::wstring> files;
    std::error_code error;
    std::filesystem::directory_iterator it(directory, error);
    const std::filesystem::directory_iterator end;
    while (!error && it != end) {
        std::error_code fileError;
        if (it->is_regular_file(fileError) && !fileError) {
            std::wstring ext = it->path().extension().wstring();
            for (auto& ch : ext) ch = static_cast<wchar_t>(towlower(ch));
            if (extensionLower.empty() || ext == extensionLower) files.push_back(it->path().wstring());
        }
        it.increment(error);
    }
    return files;
}

bool ReadTextFileUtf8(const std::wstring& path, std::string& out, std::string* error) {
    std::ifstream stream(std::filesystem::path(path), std::ios::binary);
    if (!stream) {
        if (error) *error = "cannot open file";
        return false;
    }
    std::string data((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB && static_cast<unsigned char>(data[2]) == 0xBF) {
        data.erase(0, 3);
    }
    out = std::move(data);
    return true;
}

bool WriteTextFileUtf8(const std::wstring& path, const std::string& text, std::string* error) {
    std::ofstream stream(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!stream) {
        if (error) *error = "cannot create file";
        return false;
    }
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!stream.good()) {
        if (error) *error = "write failed";
        return false;
    }
    return true;
}

void ApplyDialogTheme(HWND) {
    // The common item dialog follows the system theme; no per-dialog override is
    // available through the public API.
}

}  // namespace cx::platform
