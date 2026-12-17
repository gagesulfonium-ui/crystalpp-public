// crystal++ — Windows entry point and command-line handling.
#include "app/App.h"
#include "core/Text.h"
#include "platform/Win32.h"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dbghelp.lib")

#include <dbghelp.h>
#include <fstream>

namespace {

LONG WINAPI CrystalCrashHandler(EXCEPTION_POINTERS* info) {
    wchar_t exePathW[MAX_PATH * 4] = {};
    const DWORD exeLen = GetModuleFileNameW(nullptr, exePathW, static_cast<DWORD>(std::size(exePathW)));
    std::filesystem::path crashPath =
        exeLen > 0 ? (std::filesystem::path(exePathW).parent_path() / L"crystal++-crash.txt")
                   : std::filesystem::path(L"crystal++-crash.txt");
    std::ofstream out(crashPath, std::ios::app);
    const uintptr_t moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (info && info->ExceptionRecord) {
        const uintptr_t fault = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
        out << "exception code=0x" << std::hex << info->ExceptionRecord->ExceptionCode << std::dec
            << " address=0x" << std::hex << fault << " module=0x" << moduleBase;
        if (fault >= moduleBase) out << " offset=0x" << (fault - moduleBase);
        out << std::dec << "\n";
    } else {
        out << "exception (no exception record)\n";
    }
    const HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    char exePath[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    std::string searchPath(exePath);
    const size_t slash = searchPath.find_last_of("\\/");
    if (slash != std::string::npos) searchPath.resize(slash);
    const bool symReady = SymInitialize(process, searchPath.c_str(), FALSE) != FALSE;
    if (symReady) {
        SymLoadModuleEx(process, nullptr, exePath, nullptr,
                        reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr)), 0, nullptr, 0);
    }
    void* frames[48] = {};
    const USHORT count = CaptureStackBackTrace(0, 48, frames, nullptr);
    for (USHORT i = 0; i < count; ++i) {
        DWORD64 displacement = 0;
        char symbolBuffer[sizeof(SYMBOL_INFO) + 256] = {};
        SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(symbolBuffer);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 255;
        const DWORD64 address = reinterpret_cast<DWORD64>(frames[i]);
        if (static_cast<uintptr_t>(address) >= moduleBase) {
            out << "  off=0x" << std::hex << (static_cast<uintptr_t>(address) - moduleBase) << std::dec;
        } else {
            out << "  addr=0x" << std::hex << address << std::dec;
        }
        if (symReady && SymFromAddr(process, address, &displacement, symbol)) {
            out << "  #" << i << " " << symbol->Name << " +0x" << std::hex << displacement << std::dec;
        } else {
            out << "  #" << i << " 0x" << std::hex << address << std::dec;
        }
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
        DWORD lineDisplacement = 0;
        if (symReady && SymGetLineFromAddr64(process, address, &lineDisplacement, &line)) {
            out << " (" << line.FileName << ":" << line.LineNumber << ")";
        }
        out << "\n";
    }
    if (symReady) SymCleanup(process);
    out << "\n";
    return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace

namespace {

void EnableConsoleForCli() {
    // Redirected standard handles (pipes, files) must be preserved: reopening
    // CONOUT$ would silently discard them for a /SUBSYSTEM:WINDOWS binary.
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out != nullptr && out != INVALID_HANDLE_VALUE) return;
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) AllocConsole();
    FILE* stream = nullptr;
    freopen_s(&stream, "CONOUT$", "w", stdout);
    freopen_s(&stream, "CONOUT$", "w", stderr);
    freopen_s(&stream, "CONIN$", "r", stdin);
}

void PrintUsage() {
    std::printf(
        CRYSTALPP_VERSION_STRING " — premium crystallography studio\n"
        "\n"
        "Usage: CrystalPP.exe [options] [file.cif|file.xyz|file.vesta]\n"
        "\n"
        "  --screenshot <path.png>   render an offscreen image and exit\n"
        "  --shot-ui                 include the interface in the screenshot\n"
        "  --size <WxH>              screenshot size (default 1920x1080)\n"
        "  --scene <file>            structure to load for the screenshot/benchmark\n"
        "  --supercell <NxNxN>       supercell to build (for example 2x2x2)\n"
        "  --boundary on|off         show atoms that own bonds crossing the cell\n"
        "  --polyhedra on|off        build coordination polyhedra\n"
        "  --style ball|fill|poly    display style\n"
        "  --quality 0..3            quality preset (performance/balanced/high/ultra)\n"
        "  --bg 0..4                 background preset (0=obsidian,1=white,2=sapphire,3=gallery,4=parchment)\n"
        "  --transparent             transparent PNG export mode\n"
        "  --tab <name>              initial panel tab\n"
        "  --library                 open the crystal library at start\n"
        "  --demo-measure            create a sample distance measurement\n"
        "  --bench                   benchmark the renderer and exit\n"
        "  --script <file>           run an interaction QA script in the window\n"
        "  --script-out <dir>        directory for script screenshots/states\n"
        "  --capture-window <png>    run the window and save a screenshot of it\n"
        "  --capture-delay <sec>     delay before the window screenshot (default 2.5)\n"
        "  --frames <N>              benchmark frame count (default 120)\n"
        "  --verbose                 extra console output\n"
        "  --version                 print the version\n"
        "  --help                    show this help\n");
}

bool ParseWideInt(const std::wstring& text, int& out) {
    if (text.empty()) return false;
    wchar_t* end = nullptr;
    errno = 0;
    const long v = wcstol(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != L'\0') return false;
    if (v < std::numeric_limits<int>::min() || v > std::numeric_limits<int>::max()) return false;
    out = static_cast<int>(v);
    return true;
}

bool ParseSize(const std::wstring& text, int& width, int& height) {
    const size_t x = text.find_first_of(L"xX");
    if (x == std::wstring::npos) return false;
    if (!ParseWideInt(text.substr(0, x), width) || !ParseWideInt(text.substr(x + 1), height)) return false;
    return width > 0 && height > 0 && width <= 16384 && height <= 16384;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    SetUnhandledExceptionFilter(CrystalCrashHandler);
    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);

    cx::app::AppOptions options;
    bool showHelp = false;
    bool showVersion = false;
    std::vector<std::wstring> files;
    if (arguments) {
        for (int i = 1; i < argumentCount; ++i) {
            const std::wstring argument = arguments[i];
            if (argument == L"--help" || argument == L"-h" || argument == L"/?") {
                showHelp = true;
            } else if (argument == L"--version") {
                showVersion = true;
            } else if (argument == L"--verbose") {
                options.verbose = true;
            } else if (argument == L"--shot-ui") {
                options.screenshotWithUi = true;
            } else if (argument == L"--bench") {
                options.benchmark = true;
            } else if (argument == L"--screenshot" && i + 1 < argumentCount) {
                options.screenshotMode = true;
                options.screenshotPath = arguments[++i];
            } else if (argument == L"--scene" && i + 1 < argumentCount) {
                options.scenePath = arguments[++i];
            } else if (argument == L"--size" && i + 1 < argumentCount) {
                int width = 1920;
                int height = 1080;
                if (ParseSize(arguments[++i], width, height)) {
                    options.screenshotWidth = width;
                    options.screenshotHeight = height;
                }
            } else if (argument == L"--polyhedra" && i + 1 < argumentCount) {
                options.polyhedraOverride = std::wstring(arguments[++i]) == L"on" ? 1 : 0;
            } else if (argument == L"--boundary" && i + 1 < argumentCount) {
                options.boundaryOverride = std::wstring(arguments[++i]) == L"on" ? 1 : 0;
            } else if (argument == L"--demo-measure") {
                options.demoMeasure = true;
            } else if (argument == L"--supercell" && i + 1 < argumentCount) {
                int sx = 1, sy = 1, sz = 1;
                std::wstring value = arguments[++i];
                for (wchar_t& ch : value) {
                    if (ch == L'X') ch = L'x';
                }
                if (swscanf_s(value.c_str(), L"%dx%dx%d", &sx, &sy, &sz) >= 1) {
                    options.supercellSpecified = true;
                    options.supercellX = std::clamp(sx, 1, 16);
                    options.supercellY = std::clamp(sy, 1, 16);
                    options.supercellZ = std::clamp(sz, 1, 16);
                }
            } else if (argument == L"--style" && i + 1 < argumentCount) {
                const std::wstring style = arguments[++i];
                if (style == L"ball") options.styleOverride = 0;
                else if (style == L"fill") options.styleOverride = 1;
                else if (style == L"poly") options.styleOverride = 2;
            } else if (argument == L"--quality" && i + 1 < argumentCount) {
                int q = 0;
                if (ParseWideInt(arguments[++i], q)) {
                    options.qualityOverride = std::clamp(q, 0, 3);
                }
            } else if (argument == L"--bg" && i + 1 < argumentCount) {
                int bg = 0;
                if (ParseWideInt(arguments[++i], bg)) {
                    options.bgPresetOverride = std::clamp(bg, 0, 4);
                }
            } else if (argument == L"--transparent") {
                options.transparentExportOverride = true;
            } else if (argument == L"--tab" && i + 1 < argumentCount) {
                const std::wstring tab = arguments[++i];
                if (tab == L"structure") options.initialTab = 0;
                else if (tab == L"atoms" || tab == L"appearance") options.initialTab = 1;
                else if (tab == L"bonds") options.initialTab = 2;
                else if (tab == L"cell") options.initialTab = 3;
                else if (tab == L"polyhedra") options.initialTab = 4;
                else if (tab == L"analysis" || tab == L"measure") options.initialTab = 5;
                else if (tab == L"render") options.initialTab = 6;
                else if (tab == L"performance") options.initialTab = 7;
                else if (tab == L"settings") options.initialTab = 8;
            } else if (argument == L"--library") {
                options.openLibraryAtStart = true;
            } else if (argument == L"--script" && i + 1 < argumentCount) {
                options.scriptPath = arguments[++i];
            } else if (argument == L"--script-out" && i + 1 < argumentCount) {
                options.scriptOutDir = arguments[++i];
            } else if (argument == L"--capture-window" && i + 1 < argumentCount) {
                options.windowShotPath = arguments[++i];
            } else if (argument == L"--capture-delay" && i + 1 < argumentCount) {
                options.windowShotDelay = _wtof(arguments[++i]);
            } else if (argument == L"--frames" && i + 1 < argumentCount) {
                options.benchmarkFrames = _wtoi(arguments[++i]);
            } else if (!argument.empty() && argument[0] != L'-') {
                files.push_back(argument);
            }
        }
        LocalFree(arguments);
    }
    if (options.scenePath.empty() && !files.empty()) options.scenePath = files.front();
    const bool cliMode = options.screenshotMode || options.benchmark || options.verbose || showHelp ||
                         showVersion;
    if (cliMode) EnableConsoleForCli();
    if (showHelp) {
        PrintUsage();
        return 0;
    }
    if (showVersion) {
        std::printf("%s\n", CRYSTALPP_VERSION_STRING);
        return 0;
    }

    cx::platform::InitializeProcess();
    Gdiplus::GdiplusStartupInput gdiplusInput;
    ULONG_PTR gdiplusToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusInput, nullptr) != Gdiplus::Ok) {
        if (cliMode) std::fprintf(stderr, "GDI+ initialization failed\n");
        cx::platform::ShutdownProcess();
        return 1;
    }

    int result = 1;
    {
        cx::app::App app;
        result = app.Run(instance, options);
    }

    Gdiplus::GdiplusShutdown(gdiplusToken);
    cx::platform::ShutdownProcess();
    return result;
}
