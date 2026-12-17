// crystal++ — Win32 platform helpers (dialogs, clipboard, paths, DPI).
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cx::platform {

struct FileFilter {
    std::wstring label;       // "Crystal structures (*.cif;*.xyz)"
    std::wstring pattern;     // "*.cif;*.xyz"
};

// Must be called once before any window is created.
void InitializeProcess();
void ShutdownProcess();

std::optional<std::wstring> OpenFileDialog(HWND owner, const std::vector<FileFilter>& filters,
                                           const std::wstring& title);
std::optional<std::wstring> SaveFileDialog(HWND owner, const std::vector<FileFilter>& filters,
                                           const std::wstring& title, const std::wstring& defaultName,
                                           const std::wstring& defaultExtension);
std::optional<std::wstring> PickFolderDialog(HWND owner, const std::wstring& title);

void CopyTextToClipboard(HWND owner, const std::wstring& text);
std::wstring PasteTextFromClipboard(HWND owner);

std::wstring ExecutablePath();
std::wstring ExecutableDirectory();
std::wstring FileName(const std::wstring& path);
std::wstring FileStem(const std::wstring& path);
std::wstring ExtensionLower(const std::wstring& path);
std::wstring JoinPath(const std::wstring& base, const std::wstring& relative);
bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);
std::vector<std::wstring> ListFiles(const std::wstring& directory, const std::wstring& extensionLower);

// Reads a UTF-8 text file, tolerating a BOM and CRLF endings.
bool ReadTextFileUtf8(const std::wstring& path, std::string& out, std::string* error);
bool WriteTextFileUtf8(const std::wstring& path, const std::string& text, std::string* error);

// Toggles a Windows "dark" attribute for the common file dialogs where possible.
void ApplyDialogTheme(HWND owner);

}  // namespace cx::platform
