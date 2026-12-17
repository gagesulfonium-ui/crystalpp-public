#include "platform/Window.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

// windowsx.h defines IsMaximized/IsMinimized as macros; they collide with the
// Window member functions of the same name.
#ifdef IsMaximized
#undef IsMaximized
#endif
#ifdef IsMinimized
#undef IsMinimized
#endif

#include <algorithm>
#include <string>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")

namespace cx::platform {

namespace {

constexpr wchar_t kWindowClass[] = L"CrystalPPWindowClass";
constexpr int kResizeBorder = 6;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMWCP_DONOTROUND
#define DWMWCP_DONOTROUND 1
#endif

bool g_classRegistered = false;

}  // namespace

Window::~Window() { Destroy(); }

bool Window::Create(WindowHost* host, HINSTANCE instance, const WindowCreateInfo& info) {
    host_ = host;
    instance_ = instance;
    title_ = info.title;

    if (!g_classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS | CS_OWNDC;
        wc.lpfnWndProc = &Window::StaticWndProc;
        wc.hInstance = instance;
        wc.hCursor = nullptr;
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kWindowClass;
        HICON icon = reinterpret_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON, 0, 0,
                                                       LR_DEFAULTSIZE | LR_SHARED));
        if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
        HICON iconSm = reinterpret_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                                         GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                                         LR_SHARED));
        wc.hIcon = icon;
        wc.hIconSm = iconSm ? iconSm : icon;
        if (!RegisterClassExW(&wc)) return false;
        g_classRegistered = true;
    }

    UINT systemDpi = 96;
    auto getDpiForSystem = reinterpret_cast<UINT(WINAPI*)()>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem"));
    if (getDpiForSystem) systemDpi = getDpiForSystem();
    dpi_ = systemDpi ? systemDpi : 96;
    dpiScale_ = dpi_ / 96.0f;
    logicalMinWidth_ = std::max(320, info.minWidth);
    logicalMinHeight_ = std::max(240, info.minHeight);
    minWidth_ = static_cast<int>(logicalMinWidth_ * dpiScale_);
    minHeight_ = static_cast<int>(logicalMinHeight_ * dpiScale_);
    const float initialScale = dpiScale_;

    RECT workArea{0, 0, 1920, 1080};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int width = std::min(static_cast<int>(info.width * initialScale),
                               static_cast<int>((workArea.right - workArea.left) * 0.96f));
    const int height = std::min(static_cast<int>(info.height * initialScale),
                                static_cast<int>((workArea.bottom - workArea.top) * 0.96f));
    int x = workArea.left + ((workArea.right - workArea.left) - width) / 2;
    int y = workArea.top + ((workArea.bottom - workArea.top) - height) / 2;
    if (!info.centerOnScreen) {
        x = CW_USEDEFAULT;
        y = CW_USEDEFAULT;
    }

    hwnd_ = CreateWindowExW(0, kWindowClass, title_.c_str(), WS_OVERLAPPEDWINDOW, x, y, width, height, nullptr,
                            nullptr, instance, this);
    if (!hwnd_) return false;

    auto getDpiForWindow = reinterpret_cast<UINT(WINAPI*)(HWND)>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    UpdateDpi(getDpiForWindow ? getDpiForWindow(hwnd_) : systemDpi);

    UpdateClientSize();
    ApplyDarkFrame(true);
    ApplyRoundedCorners(true);
    DragAcceptFiles(hwnd_, TRUE);

    if (info.visible) {
        ShowWindow(hwnd_, SW_SHOW);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
    }
    return true;
}

void Window::Destroy() {
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void Window::Show(int showCommand) {
    if (hwnd_) ShowWindow(hwnd_, showCommand);
}

void Window::Hide() {
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

void Window::SetTitle(const std::wstring& title) {
    title_ = title;
    if (hwnd_) SetWindowTextW(hwnd_, (title + titleSuffix_).c_str());
}

void Window::SetWindowTitleSuffix(const std::wstring& suffix) {
    titleSuffix_ = suffix;
    if (hwnd_) SetWindowTextW(hwnd_, (title_ + titleSuffix_).c_str());
}

void Window::SetCursor(HCURSOR cursor) {
    if (cursor_ == cursor) return;
    cursor_ = cursor;
    if (hwnd_ && trackingLeave_) {
        POINT pt{};
        if (GetCursorPos(&pt) && ScreenToClient(hwnd_, &pt) && HitTestBorder(pt.x, pt.y) == HTCLIENT) {
            ::SetCursor(cursor_ ? cursor_ : LoadCursorW(nullptr, IDC_ARROW));
        }
    }
}

void Window::CaptureMouse(bool capture) {
    if (!hwnd_) return;
    if (capture) {
        SetCapture(hwnd_);
    } else if (GetCapture() == hwnd_) {
        ReleaseCapture();
    }
}

void Window::ToggleMaximize() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
}

void Window::Maximize() {
    if (hwnd_) ShowWindow(hwnd_, SW_MAXIMIZE);
}

void Window::Restore() {
    if (hwnd_) ShowWindow(hwnd_, SW_RESTORE);
}

void Window::Minimize() {
    if (hwnd_) ShowWindow(hwnd_, SW_MINIMIZE);
}

bool Window::IsMaximized() const { return hwnd_ && IsZoomed(hwnd_); }

bool Window::IsMinimized() const { return hwnd_ && IsIconic(hwnd_); }


void Window::Close() {
    if (hwnd_) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

void Window::Invalidate() {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Window::ApplyDarkFrame(bool dark) {
    if (!hwnd_) return;
    BOOL value = dark ? TRUE : FALSE;
    HRESULT hr = DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &value, sizeof(value));
    if (FAILED(hr)) {
        // Older builds used attribute 19 for the same setting.
        DwmSetWindowAttribute(hwnd_, 19, &value, sizeof(value));
    }
}

void Window::ApplyRoundedCorners(bool rounded) {
    if (!hwnd_) return;
    int preference = rounded ? DWMWCP_ROUND : DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &preference, sizeof(preference));
}

bool Window::PumpMessages() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            quitRequested_ = true;
            return false;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return !quitRequested_;
}

void Window::StartSystemMove() {
    if (!hwnd_) return;
    ReleaseCapture();
    SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
}

void Window::StartSystemResize(int hitTestCode) {
    if (!hwnd_) return;
    ReleaseCapture();
    SendMessageW(hwnd_, WM_NCLBUTTONDOWN, static_cast<WPARAM>(hitTestCode), 0);
}

void Window::UpdateClientSize() {
    RECT rect{};
    if (hwnd_ && GetClientRect(hwnd_, &rect)) {
        clientWidth_ = std::max(1, static_cast<int>(rect.right - rect.left));
        clientHeight_ = std::max(1, static_cast<int>(rect.bottom - rect.top));
    }
}

void Window::UpdateDpi(UINT dpi) {
    dpi_ = dpi ? dpi : 96;
    dpiScale_ = dpi_ / 96.0f;
    minWidth_ = static_cast<int>(logicalMinWidth_ * dpiScale_);
    minHeight_ = static_cast<int>(logicalMinHeight_ * dpiScale_);
}

int Window::HitTestBorder(int x, int y) const {
    if (!hwnd_ || IsZoomed(hwnd_)) return HTCLIENT;
    const int border = std::max(4, static_cast<int>(kResizeBorder * dpiScale_));
    const int width = clientWidth_;
    const int height = clientHeight_;
    const bool left = x < border;
    const bool right = x >= width - border;
    const bool top = y < border;
    const bool bottom = y >= height - border;
    if (top && left) return HTTOPLEFT;
    if (top && right) return HTTOPRIGHT;
    if (bottom && left) return HTBOTTOMLEFT;
    if (bottom && right) return HTBOTTOMRIGHT;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
    if (top) return HTTOP;
    if (bottom) return HTBOTTOM;
    return HTCLIENT;
}

LRESULT CALLBACK Window::StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    Window* self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<Window*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->hwnd_ = hwnd;
    }
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->HandleMessage(hwnd, message, wParam, lParam);
}

LRESULT Window::HandleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_NCCALCSIZE: {
            if (wParam == TRUE) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                if (IsZoomed(hwnd)) {
                    const int borderX = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi_) +
                                        GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi_);
                    const int borderY = GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi_) +
                                        GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi_);
                    params->rgrc[0].left += borderX;
                    params->rgrc[0].right -= borderX;
                    params->rgrc[0].top += borderY;
                    params->rgrc[0].bottom -= borderY;
                }
                return 0;
            }
            break;
        }
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &pt);
            return HitTestBorder(pt.x, pt.y);
        }
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = minWidth_;
            info->ptMinTrackSize.y = minHeight_;
            return 0;
        }
        case WM_SIZE: {
            const UINT type = static_cast<UINT>(wParam);
            if (type != SIZE_MINIMIZED) UpdateClientSize();
            if (host_) host_->OnWindowResize(clientWidth_, clientHeight_);
            return 0;
        }
        case WM_DPICHANGED: {
            UpdateDpi(HIWORD(wParam));
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested) {
                SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                             suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            UpdateClientSize();
            if (host_) host_->OnWindowDpiChanged(dpiScale_);
            if (host_) host_->OnWindowResize(clientWidth_, clientHeight_);
            return 0;
        }
        case WM_PAINT: {
            ValidateRect(hwnd, nullptr);
            if (host_) host_->OnWindowRenderRequest();
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SYSCOMMAND: {
            if ((wParam & 0xFFF0) == SC_KEYMENU) return 0;  // swallow Alt menu loop
            break;
        }
        case WM_SYSKEYDOWN: {
            if (wParam == VK_F4) {
                if (host_) host_->OnWindowCloseRequest();
                return 0;
            }
            if (wParam == VK_SPACE) break;  // allow system window menu
            if (host_) host_->OnWindowKey(static_cast<int>(wParam), true, (lParam & (1 << 30)) != 0);
            return 0;
        }
        case WM_SYSKEYUP: {
            if (host_) host_->OnWindowKey(static_cast<int>(wParam), false, false);
            return 0;
        }
        case WM_KEYDOWN: {
            if (host_) host_->OnWindowKey(static_cast<int>(wParam), true, (lParam & (1 << 30)) != 0);
            return 0;
        }
        case WM_KEYUP: {
            if (host_) host_->OnWindowKey(static_cast<int>(wParam), false, false);
            return 0;
        }
        case WM_CHAR: {
            const wchar_t ch = static_cast<wchar_t>(wParam);
            if (host_ && (ch >= 32 || ch == 8 || ch == 9 || ch == 13)) host_->OnWindowChar(ch);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!trackingLeave_) {
                TRACKMOUSEEVENT track{};
                track.cbSize = sizeof(track);
                track.dwFlags = TME_LEAVE;
                track.hwndTrack = hwnd;
                TrackMouseEvent(&track);
                trackingLeave_ = true;
            }
            if (host_) host_->OnWindowMouseMove(static_cast<float>(GET_X_LPARAM(lParam)),
                                                static_cast<float>(GET_Y_LPARAM(lParam)));
            return 0;
        }
        case WM_MOUSELEAVE: {
            trackingLeave_ = false;
            if (host_) host_->OnWindowMouseLeave();
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDBLCLK: {
            const int button = (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK)
                                   ? 0
                                   : ((message == WM_RBUTTONDOWN || message == WM_RBUTTONDBLCLK) ? 1 : 2);
            buttonsDownMask_ |= (1u << button);
            SetCapture(hwnd);
            if (host_) host_->OnWindowMouseButton(button, true, static_cast<float>(GET_X_LPARAM(lParam)),
                                                 static_cast<float>(GET_Y_LPARAM(lParam)));
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP: {
            const int button = message == WM_LBUTTONUP ? 0 : (message == WM_RBUTTONUP ? 1 : 2);
            buttonsDownMask_ &= ~(1u << button);
            if (buttonsDownMask_ == 0 && GetCapture() == hwnd) ReleaseCapture();
            if (host_) host_->OnWindowMouseButton(button, false, static_cast<float>(GET_X_LPARAM(lParam)),
                                                 static_cast<float>(GET_Y_LPARAM(lParam)));
            return 0;
        }
        case WM_CAPTURECHANGED: {
            if (buttonsDownMask_ != 0 && host_) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                const unsigned int mask = buttonsDownMask_;
                buttonsDownMask_ = 0;
                for (int b = 0; b < 3; ++b) {
                    if (mask & (1u << b)) {
                        host_->OnWindowMouseButton(b, false, static_cast<float>(pt.x), static_cast<float>(pt.y));
                    }
                }
            }
            return 0;
        }
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &pt);
            const float delta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / static_cast<float>(WHEEL_DELTA);
            if (host_) {
                host_->OnWindowMouseWheel(static_cast<float>(pt.x), static_cast<float>(pt.y), delta,
                                          message == WM_MOUSEHWHEEL);
            }
            return 0;
        }
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                ::SetCursor(cursor_ ? cursor_ : LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }
            break;
        }
        case WM_DROPFILES: {
            auto drop = reinterpret_cast<HDROP>(wParam);
            std::vector<std::wstring> files;
            const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                const UINT length = DragQueryFileW(drop, i, nullptr, 0);
                if (length == 0) continue;
                std::wstring path(length + 1, L'\0');
                const UINT written = DragQueryFileW(drop, i, path.data(), length + 1);
                if (written > 0) {
                    path.resize(written);
                    files.push_back(std::move(path));
                }
            }
            DragFinish(drop);
            if (host_ && !files.empty()) host_->OnWindowFilesDropped(files);
            return 0;
        }
        case WM_ACTIVATE: {
            active_ = LOWORD(wParam) != WA_INACTIVE;
            if (host_) host_->OnWindowActivate(active_);
            if (active_) InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_CLOSE: {
            if (host_) {
                host_->OnWindowCloseRequest();
                return 0;
            }
            break;
        }
        case WM_DESTROY: {
            hwnd_ = nullptr;
            PostQuitMessage(0);
            return 0;
        }
        case WM_DWMCOMPOSITIONCHANGED: {
            ApplyDarkFrame(true);
            ApplyRoundedCorners(true);
            break;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

Modifiers CurrentModifiers() {
    Modifiers mods;
    mods.ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    mods.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    mods.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    return mods;
}

}  // namespace cx::platform

