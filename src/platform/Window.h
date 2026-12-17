// crystal++ — native Win32 window shell with a custom-drawn title area.
//
// The window keeps WS_CAPTION/WS_THICKFRAME so Windows still provides resize,
// snap, shadow, rounded corners and DPI transitions; the non-client area is
// collapsed in WM_NCCALCSIZE so all visible chrome is drawn by the app.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace cx::platform {

class WindowHost {
public:
    virtual ~WindowHost() = default;
    virtual void OnWindowResize(int width, int height) = 0;
    virtual void OnWindowDpiChanged(float scale) = 0;
    virtual void OnWindowRenderRequest() = 0;
    virtual void OnWindowMouseMove(float x, float y) = 0;
    virtual void OnWindowMouseLeave() = 0;
    virtual void OnWindowMouseButton(int button, bool down, float x, float y) = 0;
    virtual void OnWindowMouseWheel(float x, float y, float delta, bool horizontal) = 0;
    virtual void OnWindowKey(int vk, bool down, bool repeat) = 0;
    virtual void OnWindowChar(wchar_t ch) = 0;
    virtual void OnWindowFilesDropped(const std::vector<std::wstring>& files) = 0;
    virtual void OnWindowActivate(bool active) = 0;
    virtual void OnWindowCloseRequest() = 0;
};

struct WindowCreateInfo {
    std::wstring title = L"crystal++";
    int width = 1440;   // logical pixels
    int height = 900;
    int minWidth = 1080;
    int minHeight = 680;
    bool visible = true;
    bool centerOnScreen = true;
};

class Window {
public:
    Window() = default;
    ~Window();

    bool Create(WindowHost* host, HINSTANCE instance, const WindowCreateInfo& info);
    void Destroy();

    HWND hwnd() const { return hwnd_; }
    HINSTANCE instance() const { return instance_; }

    int ClientWidth() const { return clientWidth_; }
    int ClientHeight() const { return clientHeight_; }
    float DpiScale() const { return dpiScale_; }
    UINT Dpi() const { return dpi_; }

    void Show(int showCommand);
    void Hide();
    void SetTitle(const std::wstring& title);
    void SetCursor(HCURSOR cursor);
    void CaptureMouse(bool capture);
    void ToggleMaximize();
    void Maximize();
    void Restore();
    void Minimize();
    bool IsMaximized() const;
    bool IsMinimized() const;
    bool IsActive() const { return active_; }
    void Close();
    void Invalidate();
    void ApplyDarkFrame(bool dark);
    void ApplyRoundedCorners(bool rounded);

    // Set if a screen reader or accessibility tool wants notifications.
    void SetWindowTitleSuffix(const std::wstring& suffix);

    // Processes all pending messages; false means the app should quit.
    bool PumpMessages();

    // Starts a native move/size loop for a custom title bar drag.
    void StartSystemMove();
    void StartSystemResize(int hitTestCode);

    bool QuitRequested() const { return quitRequested_; }

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    void UpdateClientSize();
    void UpdateDpi(UINT dpi);
    int HitTestBorder(int x, int y) const;

    WindowHost* host_ = nullptr;
    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    float dpiScale_ = 1.0f;
    int clientWidth_ = 0;
    int clientHeight_ = 0;
    int logicalMinWidth_ = 1080;
    int logicalMinHeight_ = 680;
    int minWidth_ = 0;
    int minHeight_ = 0;
    HCURSOR cursor_ = nullptr;
    bool active_ = false;
    bool quitRequested_ = false;
    bool trackingLeave_ = false;
    unsigned int buttonsDownMask_ = 0;
    std::wstring title_;
    std::wstring titleSuffix_;
};

// Modifier state helpers shared by the app.
struct Modifiers {
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
};
Modifiers CurrentModifiers();

}  // namespace cx::platform
