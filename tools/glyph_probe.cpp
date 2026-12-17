// crystal++ — glyph rasterization probe (development tool).
#include <windows.h>
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>

#pragma comment(lib, "gdiplus.lib")

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("probe start argc=%d\n", argc);
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
    std::printf("gdiplus ok\n");
    const wchar_t* familyName = argc > 1 ? argv[1] : L"Segoe UI";
    const int px = argc > 2 ? _wtoi(argv[2]) : 16;
    const wchar_t* text = argc > 3 ? argv[3] : L"crystal++";

    std::printf("family=%ls\n", familyName);
    Gdiplus::FontFamily family(familyName);
    std::printf("family construct status=%d available=%d\n", static_cast<int>(family.GetLastStatus()), family.IsAvailable() ? 1 : 0);
    const Gdiplus::FontStyle style = Gdiplus::FontStyleRegular;
    const int emHeight = static_cast<int>(family.GetEmHeight(style));
    const float scale = static_cast<float>(px) / static_cast<float>(emHeight);
    const float ascent = std::ceil(family.GetCellAscent(style) * scale);
    const float descent = std::ceil(family.GetCellDescent(style) * scale);
    Gdiplus::Font font(&family, static_cast<Gdiplus::REAL>(px), style, Gdiplus::UnitPixel);
    std::printf("family=%ls px=%d em=%d ascent=%.1f descent=%.1f fontStatus=%d\n", familyName, px, emHeight,
                ascent, descent, static_cast<int>(font.GetLastStatus()));

    constexpr int pad = 3;
    Gdiplus::Bitmap measureBitmap(2, 2, PixelFormat32bppARGB);
    Gdiplus::Graphics measureGraphics(&measureBitmap);
    Gdiplus::StringFormat format(Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoClip);
    format.SetAlignment(Gdiplus::StringAlignmentNear);
    format.SetLineAlignment(Gdiplus::StringAlignmentNear);
    Gdiplus::RectF bounds;
    measureGraphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    measureGraphics.MeasureString(text, static_cast<INT>(wcslen(text)), &font, Gdiplus::PointF(0, 0), &format,
                                  &bounds);
    std::printf("bounds=(%.2f, %.2f, %.2f, %.2f)\n", bounds.X, bounds.Y, bounds.Width, bounds.Height);
    const float advance = bounds.Width;
    const int cellWidth = std::max(1, static_cast<int>(std::ceil(advance)) + pad * 2);
    const int cellHeight =
        std::max(1, static_cast<int>(std::ceil(ascent + descent + px * 0.35f)) + pad * 2);
    std::printf("advance=%.2f cell=%dx%d\n", advance, cellWidth, cellHeight);

    Gdiplus::Bitmap bitmap(cellWidth, cellHeight, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics graphics(&bitmap);
        graphics.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
        Gdiplus::SolidBrush brush(Gdiplus::Color(255, 255, 255, 255));
        graphics.DrawString(text, static_cast<INT>(wcslen(text)), &font, Gdiplus::PointF(pad, pad), &format,
                            &brush);
    }
    Gdiplus::BitmapData data{};
    Gdiplus::Rect rect(0, 0, cellWidth, cellHeight);
    if (bitmap.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok) {
        std::printf("LockBits failed\n");
        return 1;
    }
    std::printf("stride=%d\n", static_cast<int>(data.Stride));
    // ASCII art: '#' for strong alpha, '+' mid, '.' faint.
    for (int y = 0; y < cellHeight; ++y) {
        const uint8_t* row = static_cast<const uint8_t*>(data.Scan0) + y * data.Stride;
        std::string line;
        for (int x = 0; x < cellWidth; ++x) {
            const int a = row[x * 4 + 3];
            line.push_back(a > 180 ? '#' : (a > 60 ? '+' : (a > 8 ? '.' : ' ')));
        }
        std::printf("|%s|\n", line.c_str());
    }
    bitmap.UnlockBits(&data);
    Gdiplus::GdiplusShutdown(token);
    return 0;
}
