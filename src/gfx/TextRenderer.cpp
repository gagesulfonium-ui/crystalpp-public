#include "gfx/TextRenderer.h"

#include "core/Text.h"

#include <windows.h>
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace cx::gfx {

namespace {

const wchar_t* FaceName(FontFace face) {
    switch (face) {
        case FontFace::Sans: return L"Segoe UI Variable Text";
        case FontFace::Medium: return L"Segoe UI Semibold";
        case FontFace::Display: return L"Segoe UI Variable Display";
        case FontFace::Mono: return L"Cascadia Mono";
        case FontFace::Icons: return L"Segoe Fluent Icons";
        case FontFace::Cjk: return L"Microsoft YaHei UI";
    }
    return L"Segoe UI";
}

const wchar_t* FaceFallback(FontFace face) {
    switch (face) {
        case FontFace::Sans:
        case FontFace::Medium:
        case FontFace::Display: return L"Segoe UI";
        case FontFace::Mono: return L"Consolas";
        case FontFace::Icons: return L"Segoe MDL2 Assets";
        case FontFace::Cjk: return L"Microsoft YaHei";
    }
    return L"Segoe UI";
}

Gdiplus::FontStyle FaceStyle(FontFace face) {
    switch (face) {
        case FontFace::Medium: return Gdiplus::FontStyleBold;
        default: return Gdiplus::FontStyleRegular;
    }
}

std::wstring CodepointToWide(char32_t codepoint) {
    std::wstring out;
    if (codepoint <= 0xFFFF) {
        out.push_back(static_cast<wchar_t>(codepoint));
    } else {
        const char32_t v = codepoint - 0x10000;
        out.push_back(static_cast<wchar_t>(0xD800 + (v >> 10)));
        out.push_back(static_cast<wchar_t>(0xDC00 + (v & 0x3FF)));
    }
    return out;
}

void ConfigureTypographicFormat(Gdiplus::StringFormat& format) {
    format.SetFormatFlags(format.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces |
                          Gdiplus::StringFormatFlagsNoClip);
    format.SetAlignment(Gdiplus::StringAlignmentNear);
    format.SetLineAlignment(Gdiplus::StringAlignmentNear);
}

}  // namespace

bool TextRenderer::Initialize(std::string* error) {
    if (initialized_) return true;
    pixels_.assign(static_cast<size_t>(kAtlasSize) * kAtlasSize, 0);
    atlas_.Create(kAtlasSize, kAtlasSize, GL_R8, GL_RED, GL_UNSIGNED_BYTE, pixels_.data(), true, false);
    if (!atlas_.id()) {
        if (error) *error = "cannot create the glyph atlas texture";
        return false;
    }
    auto* bmp = new Gdiplus::Bitmap(4, 4, PixelFormat32bppARGB);
    auto* gfx = new Gdiplus::Graphics(bmp);
    gfx->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    measureBitmap_ = bmp;
    measureGraphics_ = gfx;
    fonts_.reserve(32);
    glyphs_.reserve(512);
    atlasTexture_ = atlas_.id();
    initialized_ = true;
    return true;
}

void TextRenderer::Shutdown() {
    for (auto& [key, metrics] : fonts_) {
        if (metrics.font) delete static_cast<Gdiplus::Font*>(metrics.font);
        metrics.font = nullptr;
    }
    fonts_.clear();
    glyphs_.clear();
    if (measureGraphics_) {
        delete static_cast<Gdiplus::Graphics*>(measureGraphics_);
        measureGraphics_ = nullptr;
    }
    if (measureBitmap_) {
        delete static_cast<Gdiplus::Bitmap*>(measureBitmap_);
        measureBitmap_ = nullptr;
    }
    atlas_.Destroy();
    atlasTexture_ = 0;
    pixels_.clear();
    x_ = y_ = rowHeight_ = 0;
    initialized_ = false;
}

const TextRenderer::FontMetrics& TextRenderer::Metrics(FontFace face, int px) {
    const FontKey key{static_cast<int>(face), px};
    auto it = fonts_.find(key);
    if (it != fonts_.end()) return it->second;

    FontMetrics metrics;
    const auto available = [](const wchar_t* name) {
        Gdiplus::FontFamily family(name);
        return family.IsAvailable();
    };
    const wchar_t* chosen = FaceName(face);
    if (!available(chosen)) chosen = FaceFallback(face);
    if (!available(chosen)) chosen = L"Segoe UI";
    Gdiplus::FontFamily family(chosen);
    const Gdiplus::FontStyle style = FaceStyle(face);
    auto* font = new Gdiplus::Font(&family, static_cast<Gdiplus::REAL>(px), style, Gdiplus::UnitPixel);
    if (font->GetLastStatus() != Gdiplus::Ok) {
        delete font;
        Gdiplus::FontFamily fallback(L"Segoe UI");
        font = new Gdiplus::Font(&fallback, static_cast<Gdiplus::REAL>(px), style, Gdiplus::UnitPixel);
    }
    const int emHeight = std::max(1, static_cast<int>(family.GetEmHeight(style)));
    const int cellAscent = static_cast<int>(family.GetCellAscent(style));
    const int cellDescent = static_cast<int>(family.GetCellDescent(style));
    const int lineSpacing = static_cast<int>(family.GetLineSpacing(style));
    const float scale = static_cast<float>(px) / static_cast<float>(emHeight);
    metrics.font = font;
    metrics.ascent = std::ceil(cellAscent * scale);
    metrics.descent = std::ceil(cellDescent * scale);
    metrics.lineHeight = std::ceil(lineSpacing * scale);
    if (measureGraphics_ && face != FontFace::Icons) {
        auto* measureGfx = static_cast<Gdiplus::Graphics*>(measureGraphics_);
        Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
        ConfigureTypographicFormat(format);
        Gdiplus::RectF hhBounds;
        measureGfx->MeasureString(L"HH", 2, font, Gdiplus::PointF(0, 0), &format, &hhBounds);
        metrics.hhWidth = hhBounds.Width;
    }
    auto [inserted, _] = fonts_.emplace(key, metrics);
    return inserted->second;
}

bool TextRenderer::AllocateCell(int width, int height, int& x, int& y) {
    if (width <= 0 || height <= 0 || width > kAtlasSize || height > kAtlasSize) return false;
    if (x_ + width > kAtlasSize) {
        x_ = 0;
        y_ += rowHeight_ + 1;
        rowHeight_ = 0;
    }
    if (y_ + height > kAtlasSize) {
        // Reset the atlas; glyph cache is rebuilt on demand.
        std::fill(pixels_.begin(), pixels_.end(), static_cast<uint8_t>(0));
        glyphs_.clear();
        x_ = y_ = rowHeight_ = 0;
        if (!initialized_) return false;
        atlas_.Update(0, 0, kAtlasSize, kAtlasSize, GL_RED, GL_UNSIGNED_BYTE, pixels_.data());
    }
    x = x_;
    y = y_;
    x_ += width + 1;
    rowHeight_ = std::max(rowHeight_, height);
    return true;
}

void TextRenderer::UploadRegion(int x, int y, int width, int height) {
    if (!atlas_.id() || width <= 0 || height <= 0) return;
    // Rows are padded to 4 bytes and uploaded with the default unpack
    // alignment so drivers that ignore a per-upload alignment hint still read
    // the glyph cells correctly.
    const int rowBytes = (width + 3) & ~3;
    std::vector<uint8_t> region(static_cast<size_t>(rowBytes) * height, 0);
    for (int row = 0; row < height; ++row) {
        const uint8_t* source = pixels_.data() + static_cast<size_t>(y + row) * kAtlasSize + x;
        std::memcpy(region.data() + static_cast<size_t>(row) * rowBytes, source, static_cast<size_t>(width));
    }
    gl::api.BindTexture(GL_TEXTURE_2D, atlas_.id());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    gl::api.TexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, GL_RED, GL_UNSIGNED_BYTE, region.data());
    gl::api.BindTexture(GL_TEXTURE_2D, 0);
}

bool TextRenderer::RasterizeGlyph(FontFace face, int px, char32_t codepoint, Glyph& glyph) {
    const FontMetrics& metrics = Metrics(face, px);
    auto* font = static_cast<Gdiplus::Font*>(metrics.font);
    if (!font || !measureGraphics_) return false;
    const std::wstring wide = CodepointToWide(codepoint);
    if (wide.empty()) return false;

    auto* measureGfx = static_cast<Gdiplus::Graphics*>(measureGraphics_);
    Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
    ConfigureTypographicFormat(format);

    Gdiplus::RectF bounds;
    measureGfx->MeasureString(wide.c_str(), static_cast<INT>(wide.size()), font, Gdiplus::PointF(0, 0),
                              &format, &bounds);
    float advance = bounds.Width;
    if (face != FontFace::Icons && metrics.hhWidth > 0.0f) {
        std::wstring probe;
        probe.reserve(wide.size() + 2);
        probe.push_back(L'H');
        probe.append(wide);
        probe.push_back(L'H');
        Gdiplus::RectF probeBounds;
        measureGfx->MeasureString(probe.c_str(), static_cast<INT>(probe.size()), font, Gdiplus::PointF(0, 0),
                                  &format, &probeBounds);
        const float exactAdvance = probeBounds.Width - metrics.hhWidth;
        if (exactAdvance > 0.5f) advance = exactAdvance;
    }
    if (advance <= 0.0f) {
        advance = (codepoint == U' ') ? static_cast<float>(px) * 0.28f : static_cast<float>(px) * 0.5f;
    }

    constexpr int pad = 4;
    const float inkSpan = std::max(advance, bounds.Width);
    const int cellWidth = std::max(1, static_cast<int>(std::ceil(inkSpan)) + pad * 2 + 2);
    const int cellHeight =
        std::max(1, static_cast<int>(std::ceil(metrics.ascent + metrics.descent + px * 0.35f)) + pad * 2);

    int cellX = 0;
    int cellY = 0;
    if (!AllocateCell(cellWidth, cellHeight, cellX, cellY)) return false;

    if (codepoint != U' ' && codepoint != U'\t') {
        Gdiplus::Bitmap bitmap(cellWidth, cellHeight, PixelFormat32bppARGB);
        {
            Gdiplus::Graphics graphics(&bitmap);
            graphics.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
            graphics.SetTextRenderingHint(face == FontFace::Icons
                                              ? Gdiplus::TextRenderingHintAntiAlias
                                              : Gdiplus::TextRenderingHintAntiAliasGridFit);
            graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
            Gdiplus::SolidBrush brush(Gdiplus::Color(255, 255, 255, 255));
            graphics.DrawString(wide.c_str(), static_cast<INT>(wide.size()), font,
                                Gdiplus::PointF(static_cast<Gdiplus::REAL>(pad),
                                                static_cast<Gdiplus::REAL>(pad)),
                                &format, &brush);
        }

        Gdiplus::BitmapData data{};
        Gdiplus::Rect rect(0, 0, cellWidth, cellHeight);
        if (bitmap.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok) {
            return false;
        }
        for (int row = 0; row < cellHeight; ++row) {
            const uint8_t* source = static_cast<const uint8_t*>(data.Scan0) + static_cast<size_t>(row) * data.Stride;
            uint8_t* target = pixels_.data() + static_cast<size_t>(cellY + row) * kAtlasSize + cellX;
            for (int column = 0; column < cellWidth; ++column) {
                target[column] = source[column * 4 + 3];  // alpha channel
            }
        }
        bitmap.UnlockBits(&data);
        UploadRegion(cellX, cellY, cellWidth, cellHeight);
    }

    glyph.u0 = static_cast<float>(cellX) / static_cast<float>(kAtlasSize);
    glyph.v0 = static_cast<float>(cellY) / static_cast<float>(kAtlasSize);
    glyph.u1 = static_cast<float>(cellX + cellWidth) / static_cast<float>(kAtlasSize);
    glyph.v1 = static_cast<float>(cellY + cellHeight) / static_cast<float>(kAtlasSize);
    glyph.width = static_cast<float>(cellWidth);
    glyph.height = static_cast<float>(cellHeight);
    // The cell is drawn starting at (pad, pad) in the cell; the layout origin
    // (pen, baseline) sits at (pad, pad + ascent).
    glyph.offsetX = -static_cast<float>(pad);
    glyph.offsetY = -static_cast<float>(pad) - metrics.ascent;
    glyph.advance = advance;
    return true;
}

FontFace TextRenderer::ResolveFace(FontFace requested, char32_t codepoint) const {
    if (requested == FontFace::Icons) return requested;
    if (IsCjkCodePoint(codepoint)) return FontFace::Cjk;
    return requested;
}

const Glyph* TextRenderer::GetGlyph(FontFace face, float pixelSize, char32_t codepoint) {
    if (!initialized_) return nullptr;
    const int px = std::max(6, static_cast<int>(std::lround(pixelSize)));
    const FontFace resolved = ResolveFace(face, codepoint);
    const GlyphKey key{static_cast<int>(resolved), px, codepoint};
    auto it = glyphs_.find(key);
    if (it != glyphs_.end()) return &it->second;
    Glyph glyph;
    if (!RasterizeGlyph(resolved, px, codepoint, glyph)) return nullptr;
    auto [inserted, _] = glyphs_.emplace(key, glyph);
    return &inserted->second;
}

float TextRenderer::MeasurePartial(std::string_view utf8, size_t length, float pixelSize, FontFace face) {
    float width = 0.0f;
    float lineWidth = 0.0f;
    size_t index = 0;
    const size_t limit = std::min(length, utf8.size());
    while (index < limit) {
        const char32_t codepoint = DecodeUtf8(utf8.substr(0, limit), index);
        if (codepoint == U'\n') {
            width = std::max(width, lineWidth);
            lineWidth = 0.0f;
            continue;
        }
        if (const Glyph* glyph = GetGlyph(face, pixelSize, codepoint)) lineWidth += glyph->advance;
    }
    return std::max(width, lineWidth);
}

float TextRenderer::Measure(std::string_view utf8, float pixelSize, FontFace face) {
    return MeasurePartial(utf8, utf8.size(), pixelSize, face);
}

float TextRenderer::Advance(char32_t codepoint, float pixelSize, FontFace face) {
    if (const Glyph* glyph = GetGlyph(face, pixelSize, codepoint)) return glyph->advance;
    return 0.0f;
}

float TextRenderer::LineHeight(float pixelSize, FontFace face) {
    const int px = std::max(6, static_cast<int>(std::lround(pixelSize)));
    return Metrics(face, px).lineHeight;
}

bool TextRenderer::SaveDebugAtlas(const std::wstring& path, int width, int height) const {
    if (pixels_.empty() || width <= 0 || height <= 0) return false;
    width = std::min(width, kAtlasSize);
    height = std::min(height, kAtlasSize);
    const int rowBytes = (width * 3 + 3) & ~3;
    const int dataSize = rowBytes * height;
    std::vector<uint8_t> file(static_cast<size_t>(dataSize) + 54, 0);
    file[0] = 'B';
    file[1] = 'M';
    const uint32_t fileSize = static_cast<uint32_t>(file.size());
    std::memcpy(file.data() + 2, &fileSize, 4);
    const uint32_t offset = 54;
    std::memcpy(file.data() + 10, &offset, 4);
    const uint32_t headerSize = 40;
    std::memcpy(file.data() + 14, &headerSize, 4);
    const int32_t w = width;
    const int32_t h = height;
    std::memcpy(file.data() + 18, &w, 4);
    std::memcpy(file.data() + 22, &h, 4);
    const uint16_t planes = 1;
    std::memcpy(file.data() + 26, &planes, 2);
    const uint16_t bpp = 24;
    std::memcpy(file.data() + 28, &bpp, 2);
    const uint32_t imageSize = static_cast<uint32_t>(dataSize);
    std::memcpy(file.data() + 34, &imageSize, 4);
    for (int row = 0; row < height; ++row) {
        const uint8_t* source = pixels_.data() + static_cast<size_t>(height - 1 - row) * kAtlasSize;
        uint8_t* target = file.data() + 54 + static_cast<size_t>(row) * rowBytes;
        for (int x = 0; x < width; ++x) {
            const uint8_t value = source[x];
            target[x * 3 + 0] = value;
            target[x * 3 + 1] = value;
            target[x * 3 + 2] = value;
        }
    }
    std::FILE* handle = nullptr;
    if (_wfopen_s(&handle, path.c_str(), L"wb") != 0) return false;
    if (!handle) return false;
    std::fwrite(file.data(), 1, file.size(), handle);
    std::fclose(handle);
    return true;
}

float TextRenderer::Ascent(float pixelSize, FontFace face) {
    const int px = std::max(6, static_cast<int>(std::lround(pixelSize)));
    return Metrics(face, px).ascent;
}

}  // namespace cx::gfx
