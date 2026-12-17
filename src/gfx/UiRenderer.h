// crystal++ — GPU user-interface renderer: rounded rectangles, gradients,
// borders, soft shadows, glass blur and text, in one batched pipeline.
#pragma once

#include "core/Math.h"
#include "gfx/GL.h"
#include "gfx/Shader.h"
#include "gfx/TextRenderer.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gfx {

enum class TextAlign { Left, Center, Right };
enum class TextVAlign { Top, Middle, Bottom };

struct PanelStyle {
    Color fillTop{0.07f, 0.09f, 0.12f, 0.96f};
    Color fillBottom{0.05f, 0.07f, 0.09f, 0.96f};
    Color borderColor{1, 1, 1, 0.08f};
    float borderWidth = 1.0f;
    float radius = 12.0f;
    float opacity = 1.0f;
};

class UiRenderer {
public:
    bool Initialize(gl::Context* context, TextRenderer* text, const std::filesystem::path& shaderDirectory,
                    std::string* error);
    void Shutdown();
    bool ReloadShaders(std::string* error);

    void Begin(int widthPixels, int heightPixels, float dpiScale, GLuint backdropTexture,
               const Rect& backdropRectGl);
    void End();

    void PushClip(const Rect& rect);
    void PopClip();
    Rect ClipRect() const;
    void SetGlobalOpacity(float opacity) { globalOpacity_ = Clamp(opacity, 0.0f, 1.0f); }
    float GlobalOpacity() const { return globalOpacity_; }
    float DpiScale() const { return dpiScale_; }
    int Width() const { return width_; }
    int Height() const { return height_; }

    void FillRect(const Rect& rect, const Color& color);
    void FillRoundRect(const Rect& rect, float radius, const Color& color);
    void FillRoundRectGradient(const Rect& rect, float radius, const Color& top, const Color& bottom);
    void FillRoundRectBorder(const Rect& rect, float radius, const Color& top, const Color& bottom,
                             const Color& border, float borderWidth);
    void StrokeRoundRect(const Rect& rect, float radius, const Color& color, float width);
    void Shadow(const Rect& rect, float radius, float softness, const Color& color);
    void Glow(const Rect& rect, float radius, float softness, const Color& color);
    void GlassPanel(const Rect& rect, float radius, const Color& tint, float blurPixels);
    void Line(const Vec2& a, const Vec2& b, float width, const Color& color);
    void Circle(const Vec2& center, float radius, const Color& color);
    void Triangle(const Vec2& a, const Vec2& b, const Vec2& c, const Color& color);
    // Development helper: draws the glyph atlas with explicit UVs.
    void DebugAtlasQuad(const Rect& rect, const Vec2& uv0, const Vec2& uv1);

    void Text(std::string_view utf8, float x, float baselineY, float pixelSize, FontFace face,
              const Color& color);
    void TextRect(std::string_view utf8, const Rect& rect, float pixelSize, FontFace face, const Color& color,
                  TextAlign align = TextAlign::Left, TextVAlign valign = TextVAlign::Middle,
                  bool ellipsis = true);
    void TextWrapped(std::string_view utf8, const Rect& rect, float pixelSize, FontFace face,
                     const Color& color, float lineSpacing = 1.22f, int maxLines = 0);
    void Icon(const char* iconUtf8, const Rect& rect, float pixelSize, const Color& color,
              TextAlign align = TextAlign::Center);
    void IconAt(const char* iconUtf8, float x, float baselineY, float pixelSize, const Color& color);

    float Measure(std::string_view utf8, float pixelSize, FontFace face);
    float LineHeight(float pixelSize, FontFace face);
    float Ascent(float pixelSize, FontFace face);
    std::vector<std::string> WrapText(std::string_view utf8, float pixelSize, FontFace face,
                                      float maxWidth);
    float MeasureWrappedHeight(std::string_view utf8, float pixelSize, FontFace face, float maxWidth,
                               float lineSpacing = 1.22f, int maxLines = 0);

    TextRenderer* TextAtlas() { return text_; }
    const TextRenderer* TextAtlas() const { return text_; }
    int DrawCallCount() const { return drawCalls_; }

private:
    struct Vertex {
        Vec2 position;
        Vec2 local;
        Vec2 uv;
        Vec4 color;
        Vec4 color2;
        Vec4 border;
        Vec4 params;
        Vec4 params2;
    };

    struct Batch {
        int first = 0;
        int count = 0;
        Rect clip;
    };

    void FlushBatch();
    void EmitQuad(const Rect& rect, const Color& top, const Color& bottom, const Color& border, float radius,
                  float borderWidth, float softness, int mode, int gradientMode, float opacity,
                  Vec2 uv0 = {0, 0}, Vec2 uv1 = {1, 1}, Vec2 sdfHalfSize = {-1.0f, -1.0f});
    void EmitRotatedQuad(const Vec2& a, const Vec2& b, const Vec2& c, const Vec2& d, const Color& color);
    void EmitGlyph(const Glyph& glyph, char32_t codepoint, float x, float baselineY, const Color& color);
    void EnsureBatch();
    Rect IntersectClip(const Rect& rect) const;

    gl::Context* context_ = nullptr;
    ShaderLibrary shaders_;
    TextRenderer* text_ = nullptr;
    Shader* shader_ = nullptr;
    gl::Buffer vertexBuffer_;
    gl::VertexArray vertexArray_;
    std::vector<Vertex> vertices_;
    std::vector<Batch> batches_;
    std::vector<Rect> clipStack_;
    Rect currentClip_;
    Rect pendingClip_;
    int pendingFirst_ = 0;
    int width_ = 1;
    int height_ = 1;
    float dpiScale_ = 1.0f;
    float globalOpacity_ = 1.0f;
    GLuint backdropTexture_ = 0;
    Rect backdropRectGl_{0, 0, 1, 1};
    bool inFrame_ = false;
    bool scissorActive_ = false;
    int drawCalls_ = 0;
    std::string error_;
};

}  // namespace cx::gfx
