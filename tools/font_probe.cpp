// crystal++ — font metric probe (development tool).
#include <windows.h>
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>
#include <cstdint>
#include <cstdio>

#pragma comment(lib, "gdiplus.lib")

int wmain() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
    const wchar_t* families[] = {L"Segoe UI Variable Text", L"Segoe UI Variable Display", L"Segoe UI",
                                 L"Segoe UI Semibold", L"Segoe UI Light", L"Microsoft YaHei UI",
                                 L"Cascadia Mono", L"Consolas", L"Segoe Fluent Icons", L"Segoe MDL2 Assets"};
    for (const wchar_t* name : families) {
        Gdiplus::FontFamily family(name);
        const bool available = family.IsAvailable();
        const Gdiplus::FontStyle style = Gdiplus::FontStyleRegular;
        int em = 0;
        if (available) em = static_cast<int>(family.GetEmHeight(style));
        const int ascent = available ? static_cast<int>(family.GetCellAscent(style)) : 0;
        const int descent = available ? static_cast<int>(family.GetCellDescent(style)) : 0;
        const int line = available ? static_cast<int>(family.GetLineSpacing(style)) : 0;
        Gdiplus::Font font(&family, 16.0f, style, Gdiplus::UnitPixel);
        const Gdiplus::Status fontStatus = font.GetLastStatus();
        Gdiplus::Bitmap bmp(40, 40, PixelFormat32bppARGB);
        Gdiplus::Graphics g(&bmp);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        if (fontStatus == Gdiplus::Ok) {
            Gdiplus::SolidBrush brush(Gdiplus::Color(255, 255, 255, 255));
            Gdiplus::StringFormat format(Gdiplus::StringFormatFlagsNoClip);
            g.DrawString(L"Ag", 2, &font, Gdiplus::PointF(2, 2), &format, &brush);
        }
        Gdiplus::BitmapData data{};
        Gdiplus::Rect rect(0, 0, 40, 40);
        int ink = 0;
        int maxAlpha = 0;
        if (bmp.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) == Gdiplus::Ok) {
            for (int y = 0; y < 40; ++y) {
                const uint8_t* row = static_cast<const uint8_t*>(data.Scan0) + y * data.Stride;
                for (int x = 0; x < 40; ++x) {
                    const int a = row[x * 4 + 3];
                    if (a > 8) ++ink;
                    if (a > maxAlpha) maxAlpha = a;
                }
            }
            bmp.UnlockBits(&data);
        }
        std::printf("%-28ls available=%d em=%d ascent=%d descent=%d line=%d fontStatus=%d ink=%d maxA=%d\n", name,
                    available ? 1 : 0, em, ascent, descent, line, static_cast<int>(fontStatus), ink, maxAlpha);
    }
    Gdiplus::GdiplusShutdown(token);
    return 0;
}
