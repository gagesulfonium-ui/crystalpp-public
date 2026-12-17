// crystal++ — glyph atlas rasterized through GDI+ and uploaded as an R8
// texture, so every label in the app stays crisp at any DPI.
#pragma once

#include "core/Math.h"
#include "gfx/GL.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cx::gfx {

enum class FontFace {
    Sans = 0,
    Medium = 1,
    Display = 2,
    Mono = 3,
    Icons = 4,
    Cjk = 5,
};

struct Glyph {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    float width = 0, height = 0;
    float offsetX = 0, offsetY = 0;  // relative to the pen position on the baseline
    float advance = 0;
};

class TextRenderer {
public:
    bool Initialize(std::string* error);
    void Shutdown();

    GLuint AtlasTexture() const { return atlasTexture_; }
    int AtlasSize() const { return kAtlasSize; }

    const Glyph* GetGlyph(FontFace face, float pixelSize, char32_t codepoint);
    FontFace ResolveFace(FontFace requested, char32_t codepoint) const;

    float Measure(std::string_view utf8, float pixelSize, FontFace face);
    float MeasurePartial(std::string_view utf8, size_t length, float pixelSize, FontFace face);
    float LineHeight(float pixelSize, FontFace face);
    float Ascent(float pixelSize, FontFace face);
    float Advance(char32_t codepoint, float pixelSize, FontFace face);

    // Development helper: writes the CPU glyph atlas region to a BMP file.
    bool SaveDebugAtlas(const std::wstring& path, int width, int height) const;
    // Atlas occupancy diagnostics for the performance panel.
    int GlyphCount() const { return static_cast<int>(glyphs_.size()); }
    float AtlasFill() const { return static_cast<float>(y_) / static_cast<float>(kAtlasSize); }

private:
    static constexpr int kAtlasSize = 4096;

    struct FontKey {
        int face = 0;
        int px = 0;
        bool operator==(const FontKey& other) const {
            return face == other.face && px == other.px;
        }
    };
    struct FontKeyHash {
        size_t operator()(const FontKey& k) const noexcept {
            return (static_cast<size_t>(static_cast<uint32_t>(k.face)) * 1315423911ULL) ^
                   static_cast<size_t>(static_cast<uint32_t>(k.px));
        }
    };
    struct GlyphKey {
        int face = 0;
        int px = 0;
        char32_t codepoint = 0;
        bool operator==(const GlyphKey& other) const {
            return face == other.face && px == other.px && codepoint == other.codepoint;
        }
    };
    struct GlyphKeyHash {
        size_t operator()(const GlyphKey& k) const noexcept {
            uint64_t h = (static_cast<uint64_t>(static_cast<uint32_t>(k.face)) << 48) ^
                         (static_cast<uint64_t>(static_cast<uint32_t>(k.px)) << 32) ^
                         static_cast<uint64_t>(k.codepoint);
            h ^= h >> 33;
            h *= 0xff51afd7ed558ccdULL;
            h ^= h >> 33;
            return static_cast<size_t>(h);
        }
    };
    struct FontMetrics {
        void* font = nullptr;  // Gdiplus::Font*
        float ascent = 0.0f;
        float descent = 0.0f;
        float lineHeight = 0.0f;
        float hhWidth = 0.0f;
    };

    const FontMetrics& Metrics(FontFace face, int px);
    bool RasterizeGlyph(FontFace face, int px, char32_t codepoint, Glyph& glyph);
    bool AllocateCell(int width, int height, int& x, int& y);
    void UploadRegion(int x, int y, int width, int height);

    gl::Texture2D atlas_;
    GLuint atlasTexture_ = 0;
    int x_ = 0;
    int y_ = 0;
    int rowHeight_ = 0;
    std::vector<uint8_t> pixels_;
    std::unordered_map<FontKey, FontMetrics, FontKeyHash> fonts_;
    std::unordered_map<GlyphKey, Glyph, GlyphKeyHash> glyphs_;
    void* measureBitmap_ = nullptr;    // Gdiplus::Bitmap*
    void* measureGraphics_ = nullptr;  // Gdiplus::Graphics*
    bool initialized_ = false;
    std::string fallbackWarnings_;
};

}  // namespace cx::gfx
