// crystal++ — UI/text renderer probe (development tool).
#include "gfx/GL.h"
#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "platform/Png.h"

#include <windows.h>
#include <objbase.h>
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>

#include <cstdio>
#include <filesystem>
#include <vector>

#pragma comment(lib, "gdiplus.lib")

namespace {

LRESULT CALLBACK ProbeProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

}  // namespace

// Run from the repository root to load assets/shaders.
int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::wstring output = argc > 1 ? argv[1] : L"ui_probe.png";
    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ProbeProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"CrystalPPUiProbe";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, L"CrystalPPUiProbe", L"probe", WS_POPUP, 0, 0, 640, 480, nullptr, nullptr,
                                wc.hInstance, nullptr);
    cx::gl::Context context;
    std::string error;
    if (!cx::gl::CreateContext(hwnd, 1, false, context, &error)) {
        std::printf("context failed: %s\n", error.c_str());
        return 1;
    }
    cx::gfx::TextRenderer text;
    if (!text.Initialize(&error)) {
        std::printf("text init failed: %s\n", error.c_str());
        return 2;
    }
    cx::gfx::UiRenderer ui;
    if (!ui.Initialize(&context, &text, L"assets/shaders", &error)) {
        std::printf("ui init failed: %s\n", error.c_str());
        return 3;
    }

    const int width = 1000;
    const int height = 520;
    cx::gl::Framebuffer fbo;
    if (!fbo.CreateSimple(width, height, GL_RGBA8, false)) {
        std::printf("fbo failed\n");
        return 4;
    }
    fbo.Bind();
    glViewport(0, 0, width, height);
    glClearColor(0.04f, 0.05f, 0.07f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    ui.Begin(width, height, 1.0f, 0, cx::Rect(0, 0, 1, 1));
    ui.FillRect(cx::Rect(20, 20, 520, 90), cx::Color(0.1f, 0.15f, 0.2f, 1.0f));
    ui.Text("crystal++ Sans 16px", 30, 50, 16.0f, cx::gfx::FontFace::Sans, cx::Color(1, 1, 1, 1));
    ui.Text("crystal++ Medium 22px", 30, 88, 22.0f, cx::gfx::FontFace::Medium, cx::Color(0.4f, 1, 0.8f, 1));
    ui.Text("crystal++ Mono 14px", 30, 118, 14.0f, cx::gfx::FontFace::Mono, cx::Color(1, 0.9f, 0.6f, 1));
    ui.Text("结构 晶胞 测量 crystal", 30, 150, 18.0f, cx::gfx::FontFace::Sans, cx::Color(0.8f, 0.9f, 1, 1));
    ui.Text("0123456789 ABCDEFGHIJKLM", 30, 190, 26.0f, cx::gfx::FontFace::Sans, cx::Color(1, 1, 1, 1));
    ui.Text("The quick brown fox jumps over the lazy dog", 30, 235, 15.0f, cx::gfx::FontFace::Sans,
            cx::Color(0.85f, 0.9f, 1, 1));
    ui.Text("B8", 30, 400, 90.0f, cx::gfx::FontFace::Sans, cx::Color(1, 1, 1, 1));
    ui.Text("abcdefghijklmnop", 240, 400, 12.0f, cx::gfx::FontFace::Sans, cx::Color(1, 1, 1, 1));
    ui.Text("abcdefghijklmnop", 240, 380, 15.0f, cx::gfx::FontFace::Sans, cx::Color(1, 1, 1, 1));
    ui.FillRoundRectBorder(cx::Rect(30, 265, 300, 50), 10.0f, cx::Color(0.08f, 0.11f, 0.15f, 1),
                           cx::Color(0.06f, 0.09f, 0.12f, 1), cx::Color(1, 1, 1, 0.1f), 1.0f);
    ui.TextRect("Button label", cx::Rect(30, 265, 300, 50), 14.0f, cx::gfx::FontFace::Sans,
                cx::Color(0.9f, 0.95f, 1, 1), cx::gfx::TextAlign::Center, cx::gfx::TextVAlign::Middle);
    ui.Text("图标 ", 360, 300, 15.0f, cx::gfx::FontFace::Sans, cx::Color(1, 1, 1, 1));
    ui.IconAt("\uE8A9", 420, 300, 18.0f, cx::Color(0.4f, 1, 0.8f, 1));
    ui.IconAt("\uE711", 460, 300, 18.0f, cx::Color(1, 0.5f, 0.5f, 1));
    ui.DebugAtlasQuad(cx::Rect(20, 430, 640, 96), cx::Vec2(0, 0), cx::Vec2(640.0f / 4096.0f, 96.0f / 4096.0f));
    ui.FillRect(cx::Rect(700, 240, 190, 350), cx::Color(1, 1, 1, 1));
    ui.DebugAtlasQuad(cx::Rect(700, 240, 190, 350), cx::Vec2(0.0f, 0.0f), cx::Vec2(19.0f / 4096.0f, 35.0f / 4096.0f));
    ui.End();

    std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
    cx::gl::api.ReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    if (!cx::platform::SavePng(output, width, height, rgba.data(), &error)) {
        std::printf("save failed: %s\n", error.c_str());
    } else {
        std::printf("wrote %ls\n", output.c_str());
    }
    std::printf("glyphs=%d atlasFill=%.3f\n", text.GlyphCount(), text.AtlasFill());
    text.SaveDebugAtlas(L"atlas_cpu.bmp", 640, 96);
    // Dump the GPU atlas region 0..512 x 0..128 to a PNG for inspection.
    if (true) {
        const int aw = 512;
        const int ah = 128;
        std::vector<uint8_t> atlasBytes(static_cast<size_t>(aw) * ah);
        glBindTexture(GL_TEXTURE_2D, text.AtlasTexture());
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        cx::gl::api.GetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_UNSIGNED_BYTE, atlasBytes.data());
        size_t nonZero = 0;
        int maxByte = 0;
        for (uint8_t b : atlasBytes) { if (b > 0) ++nonZero; if (b > maxByte) maxByte = b; }
        std::printf("atlas readback: nonzero=%zu max=%d first=%d,%d,%d\n", nonZero, maxByte,
                    atlasBytes[0], atlasBytes[1], atlasBytes[2]);
        std::vector<uint8_t> rgbaOut(static_cast<size_t>(aw) * ah * 4, 255);
        for (size_t i = 0; i < atlasBytes.size(); ++i) {
            rgbaOut[i * 4 + 0] = atlasBytes[i];
            rgbaOut[i * 4 + 1] = atlasBytes[i];
            rgbaOut[i * 4 + 2] = atlasBytes[i];
            rgbaOut[i * 4 + 3] = 255;
        }
        std::string atlasError;
        if (!cx::platform::SavePng(L"atlas.png", aw, ah, rgbaOut.data(), &atlasError)) {
            std::printf("atlas save failed: %s\n", atlasError.c_str());
        }
    }
    ui.Shutdown();
    text.Shutdown();
    cx::gl::DestroyContext(context);
    CoUninitialize();
    Gdiplus::GdiplusShutdown(gdiToken);
    return 0;
}
