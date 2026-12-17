#include "gfx/UiRenderer.h"

#include "core/Text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>

namespace cx::gfx {

namespace {

#ifndef GL_UNPACK_ALIGNMENT
#define GL_UNPACK_ALIGNMENT 0x0CF5
#endif

Color MultiplyAlpha(const Color& color, float alpha) { return color.WithAlpha(color.a * alpha); }

}  // namespace

bool UiRenderer::Initialize(gl::Context* context, TextRenderer* text,
                            const std::filesystem::path& shaderDirectory, std::string* error) {
    context_ = context;
    text_ = text;
    shaders_.SetAssetDirectory(shaderDirectory);
    std::string shaderError;
    if (!shaders_.Load("ui", "ui.vert", "ui.frag", std::string(), &shaderError)) {
        if (error) *error = shaderError;
        error_ = shaderError;
        return false;
    }
    shader_ = shaders_.Get("ui");
    vertexBuffer_.Create();
    vertexArray_.Create();
    gl::api.BindVertexArray(vertexArray_.id());
    gl::api.BindBuffer(GL_ARRAY_BUFFER, vertexBuffer_.id());
    const GLsizei stride = sizeof(Vertex);
    gl::api.EnableVertexAttribArray(0);
    gl::api.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, position)));
    gl::api.EnableVertexAttribArray(1);
    gl::api.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, local)));
    gl::api.EnableVertexAttribArray(2);
    gl::api.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, uv)));
    gl::api.EnableVertexAttribArray(3);
    gl::api.VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, color)));
    gl::api.EnableVertexAttribArray(4);
    gl::api.VertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, color2)));
    gl::api.EnableVertexAttribArray(5);
    gl::api.VertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, border)));
    gl::api.EnableVertexAttribArray(6);
    gl::api.VertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, params)));
    gl::api.EnableVertexAttribArray(7);
    gl::api.VertexAttribPointer(7, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, params2)));
    gl::api.BindVertexArray(0);
    gl::api.BindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

void UiRenderer::Shutdown() {
    vertexBuffer_.Destroy();
    vertexArray_.Destroy();
    shader_ = nullptr;
    inFrame_ = false;
}

bool UiRenderer::ReloadShaders(std::string* error) {
    std::string reloadError;
    if (!shaders_.ReloadAll(&reloadError)) {
        if (error) *error = reloadError;
        return false;
    }
    shader_ = shaders_.Get("ui");
    return true;
}

void UiRenderer::Begin(int widthPixels, int heightPixels, float dpiScale, GLuint backdropTexture,
                       const Rect& backdropRectGl) {
    width_ = std::max(1, widthPixels);
    height_ = std::max(1, heightPixels);
    dpiScale_ = dpiScale > 0 ? dpiScale : 1.0f;
    backdropTexture_ = backdropTexture;
    backdropRectGl_ = backdropRectGl;
    vertices_.clear();
    batches_.clear();
    clipStack_.clear();
    currentClip_ = Rect(0, 0, static_cast<float>(width_), static_cast<float>(height_));
    pendingClip_ = currentClip_;
    pendingFirst_ = 0;
    globalOpacity_ = 1.0f;
    inFrame_ = true;
    drawCalls_ = 0;
    scissorActive_ = false;
}

void UiRenderer::EnsureBatch() {
    if (pendingFirst_ < static_cast<int>(vertices_.size())) {
        Batch batch;
        batch.first = pendingFirst_;
        batch.count = static_cast<int>(vertices_.size()) - pendingFirst_;
        batch.clip = pendingClip_;
        batches_.push_back(batch);
        pendingFirst_ = static_cast<int>(vertices_.size());
    }
}

void UiRenderer::FlushBatch() { EnsureBatch(); }

Rect UiRenderer::IntersectClip(const Rect& rect) const {
    const Rect base = clipStack_.empty() ? Rect(0, 0, static_cast<float>(width_), static_cast<float>(height_))
                                         : clipStack_.back();
    return Intersect(rect, base);
}

void UiRenderer::PushClip(const Rect& rect) {
    Rect clipped = IntersectClip(rect);
    clipStack_.push_back(clipped);
    EnsureBatch();
    pendingClip_ = clipped;
}

void UiRenderer::PopClip() {
    if (clipStack_.empty()) return;
    clipStack_.pop_back();
    EnsureBatch();
    pendingClip_ = clipStack_.empty()
                       ? Rect(0, 0, static_cast<float>(width_), static_cast<float>(height_))
                       : clipStack_.back();
}

Rect UiRenderer::ClipRect() const { return pendingClip_; }

void UiRenderer::EmitQuad(const Rect& rect, const Color& top, const Color& bottom, const Color& border,
                          float radius, float borderWidth, float softness, int mode, int gradientMode,
                          float opacity, Vec2 uv0, Vec2 uv1, Vec2 sdfHalfSize) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    if (!rect.Intersects(pendingClip_)) return;
    const Vec2 center = rect.Center();
    const float hw = rect.w * 0.5f;
    const float hh = rect.h * 0.5f;
    const float sdfHw = sdfHalfSize.x >= 0.0f ? sdfHalfSize.x : hw;
    const float sdfHh = sdfHalfSize.y >= 0.0f ? sdfHalfSize.y : hh;
    const Vec4 color(top.r, top.g, top.b, top.a);
    const Vec4 color2(bottom.r, bottom.g, bottom.b, bottom.a);
    const Vec4 borderColor(border.r, border.g, border.b, border.a);
    const Vec4 params(sdfHw, sdfHh, radius, borderWidth);
    const Vec4 params2(softness, static_cast<float>(mode), static_cast<float>(gradientMode), opacity);
    const float lx[6] = {-hw, hw, -hw, -hw, hw, hw};
    const float ly[6] = {-hh, -hh, hh, hh, hh, -hh};
    const float u[6] = {uv0.x, uv1.x, uv0.x, uv0.x, uv1.x, uv1.x};
    const float v[6] = {uv0.y, uv0.y, uv1.y, uv1.y, uv1.y, uv0.y};
    for (int i = 0; i < 6; ++i) {
        Vertex vertex;
        vertex.position = Vec2(center.x + lx[i], center.y + ly[i]);
        vertex.local = Vec2(lx[i], ly[i]);
        vertex.uv = Vec2(u[i], v[i]);
        vertex.color = color;
        vertex.color2 = color2;
        vertex.border = borderColor;
        vertex.params = params;
        vertex.params2 = params2;
        vertices_.push_back(vertex);
    }
}

void UiRenderer::EmitRotatedQuad(const Vec2& a, const Vec2& b, const Vec2& c, const Vec2& d, const Color& color) {
    const Vec2 corners[4] = {a, b, c, d};
    const int order[6] = {0, 1, 2, 0, 2, 3};
    const Vec4 flat(color.r, color.g, color.b, color.a);
    for (int i = 0; i < 6; ++i) {
        const Vec2& p = corners[order[i]];
        Vertex vertex;
        vertex.position = p;
        vertex.local = Vec2(0, 0);
        vertex.uv = Vec2(0, 0);
        vertex.color = flat;
        vertex.color2 = flat;
        vertex.border = flat;
        vertex.params = Vec4(0, 0, 0, 0);
        vertex.params2 = Vec4(0, 4, 0, 1);
        vertices_.push_back(vertex);
    }
}

void UiRenderer::End() {
    if (!inFrame_) return;
    EnsureBatch();
    inFrame_ = false;
    if (vertices_.empty() || batches_.empty() || !shader_ || !shader_->valid()) return;
    if (!context_) return;



    vertexBuffer_.Upload(vertices_.data(), vertices_.size() * sizeof(Vertex), GL_DYNAMIC_DRAW);
    shader_->Bind();
    shader_->Set("uViewport", Vec2(static_cast<float>(width_), static_cast<float>(height_)));
    shader_->Set("uAtlas", 0);
    shader_->Set("uBackdrop", 1);
    shader_->Set("uBackdropRect", Vec4(backdropRectGl_.x, backdropRectGl_.y, std::max(1.0f, backdropRectGl_.w),
                                      std::max(1.0f, backdropRectGl_.h)));
    gl::api.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, text_ ? text_->AtlasTexture() : 0);
    gl::api.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, backdropTexture_);

    // The scene pass may have left a viewport limited to the 3D region; the UI
    // always covers the whole client area.
    glViewport(0, 0, width_, height_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
    glEnable(GL_BLEND);
    // Preserve destination alpha = 1.0 so scrims, drop shadows and translucent
    // overlays never punch transparent holes into the backbuffer or saved PNGs.
    if (gl::api.BlendFuncSeparate) {
        gl::api.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    glEnable(GL_SCISSOR_TEST);
    gl::api.BindVertexArray(vertexArray_.id());

    for (const Batch& batch : batches_) {
        if (batch.count <= 0) continue;
        const Rect& clip = batch.clip;
        if (clip.Empty()) continue;
        const int x0 = static_cast<int>(std::floor(clip.x));
        const int y0 = static_cast<int>(std::floor(clip.y));
        const int x1 = static_cast<int>(std::ceil(clip.Right()));
        const int y1 = static_cast<int>(std::ceil(clip.Bottom()));
        const int w = std::max(0, x1 - x0);
        const int h = std::max(0, y1 - y0);
        glScissor(x0, height_ - y1, w, h);
        gl::api.DrawArrays(GL_TRIANGLES, batch.first, batch.count);
        ++drawCalls_;
    }

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    gl::api.BindVertexArray(0);
    gl::api.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// ---------------------------------------------------------------------- shapes
void UiRenderer::FillRect(const Rect& rect, const Color& color) {
    EmitQuad(rect, color, color, color, 0.0f, 0.0f, 0.0f, 0, 0, globalOpacity_);
}

void UiRenderer::FillRoundRect(const Rect& rect, float radius, const Color& color) {
    EmitQuad(rect, color, color, color, radius, 0.0f, 0.0f, 0, 0, globalOpacity_);
}

void UiRenderer::FillRoundRectGradient(const Rect& rect, float radius, const Color& top, const Color& bottom) {
    EmitQuad(rect, top, bottom, bottom, radius, 0.0f, 0.0f, 0, 1, globalOpacity_);
}

void UiRenderer::FillRoundRectBorder(const Rect& rect, float radius, const Color& top, const Color& bottom,
                                     const Color& border, float borderWidth) {
    EmitQuad(rect, top, bottom, border, radius, borderWidth, 0.0f, 0, 1, globalOpacity_);
}

void UiRenderer::StrokeRoundRect(const Rect& rect, float radius, const Color& color, float width) {
    EmitQuad(rect, color.WithAlpha(0.0f), color.WithAlpha(0.0f), color, radius, width, 0.0f, 0, 0, globalOpacity_);
}

void UiRenderer::Shadow(const Rect& rect, float radius, float softness, const Color& color) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    const float spread = std::max(0.5f, softness);
    EmitQuad(rect.Expanded(spread), color.WithAlpha(0.0f), color.WithAlpha(0.0f), color, radius, 0.0f, spread,
             2, 0, globalOpacity_, {0, 0}, {1, 1}, Vec2(rect.w * 0.5f, rect.h * 0.5f));
}

void UiRenderer::Glow(const Rect& rect, float radius, float softness, const Color& color) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    const float spread = std::max(0.5f, softness);
    EmitQuad(rect.Expanded(spread), color.WithAlpha(0.0f), color.WithAlpha(0.0f), color, radius, 0.0f, spread,
             2, 0, globalOpacity_, {0, 0}, {1, 1}, Vec2(rect.w * 0.5f, rect.h * 0.5f));
}

void UiRenderer::GlassPanel(const Rect& rect, float radius, const Color& tint, float blurPixels) {
    EmitQuad(rect, tint, tint, tint, radius, 1.0f, blurPixels, 3, 0, globalOpacity_);
}

void UiRenderer::Line(const Vec2& a, const Vec2& b, float width, const Color& color) {
    const Vec2 delta = b - a;
    const float length = std::sqrt(delta.x * delta.x + delta.y * delta.y);
    if (length < 1e-4f) return;
    const Vec2 normal(-delta.y / length * width * 0.5f, delta.x / length * width * 0.5f);
    EmitRotatedQuad(a - normal, a + normal, b + normal, b - normal, color);
}

void UiRenderer::Circle(const Vec2& center, float radius, const Color& color) {
    FillRoundRect(Rect(center.x - radius, center.y - radius, radius * 2.0f, radius * 2.0f), radius, color);
}

void UiRenderer::DebugAtlasQuad(const Rect& rect, const Vec2& uv0, const Vec2& uv1) {
    EmitQuad(rect, Color(1, 1, 1, 1), Color(1, 1, 1, 1), Color(0, 0, 0, 0), 0.0f, 0.0f, 0.0f, 5, 0,
             globalOpacity_, uv0, uv1);
}

void UiRenderer::Triangle(const Vec2& a, const Vec2& b, const Vec2& c, const Color& color) {
    const Vec2 corners[3] = {a, b, c};
    const Vec4 flat(color.r, color.g, color.b, color.a);
    for (int i = 0; i < 3; ++i) {
        Vertex vertex;
        vertex.position = corners[i];
        vertex.local = Vec2(0, 0);
        vertex.uv = Vec2(0, 0);
        vertex.color = flat;
        vertex.color2 = flat;
        vertex.border = flat;
        vertex.params = Vec4(0, 0, 0, 0);
        vertex.params2 = Vec4(0, 4, 0, 1);
        vertices_.push_back(vertex);
    }
}

// ---------------------------------------------------------------------- text
void UiRenderer::EmitGlyph(const Glyph& glyph, char32_t codepoint, float x, float baselineY,
                           const Color& color) {
    if (codepoint == U' ' || codepoint == U'\t') return;
    const float snappedX = std::round(x);
    const float snappedY = std::round(baselineY);
    const Rect rect(snappedX + glyph.offsetX, snappedY + glyph.offsetY, glyph.width, glyph.height);
    if (!rect.Intersects(pendingClip_)) return;

    EmitQuad(rect, color, color, color, 0.0f, 0.0f, 0.0f, 1, 0, globalOpacity_, Vec2(glyph.u0, glyph.v0),
             Vec2(glyph.u1, glyph.v1));
}

void UiRenderer::Text(std::string_view utf8, float x, float baselineY, float pixelSize, FontFace face,
                      const Color& color) {
    if (!text_) return;
    size_t index = 0;
    float pen = std::round(x);
    float baseline = std::round(baselineY);
    const float lineHeight = text_->LineHeight(pixelSize, face);
    while (index < utf8.size()) {
        const char32_t codepoint = DecodeUtf8(utf8, index);
        if (codepoint == U'\n') {
            pen = std::round(x);
            baseline = std::round(baseline + lineHeight);
            continue;
        }
        if (codepoint == U'\r') continue;
        const Glyph* glyph = text_->GetGlyph(face, pixelSize, codepoint);
        if (!glyph) continue;
        EmitGlyph(*glyph, codepoint, pen, baseline, color);
        pen += glyph->advance;
    }
}

void UiRenderer::IconAt(const char* iconUtf8, float x, float baselineY, float pixelSize, const Color& color) {
    Text(iconUtf8, x, baselineY, pixelSize, FontFace::Icons, color);
}

void UiRenderer::Icon(const char* iconUtf8, const Rect& rect, float pixelSize, const Color& color,
                      TextAlign align) {
    if (!text_ || !iconUtf8) return;
    const float width = text_->Measure(iconUtf8, pixelSize, FontFace::Icons);
    float x = rect.x;
    if (align == TextAlign::Center) x = rect.x + (rect.w - width) * 0.5f;
    else if (align == TextAlign::Right) x = rect.Right() - width;
    const float baseline = rect.y + (rect.h + text_->Ascent(pixelSize, FontFace::Icons)) * 0.5f - 0.5f;
    Text(iconUtf8, x, baseline, pixelSize, FontFace::Icons, color);
}

float UiRenderer::Measure(std::string_view utf8, float pixelSize, FontFace face) {
    return text_ ? text_->Measure(utf8, pixelSize, face) : 0.0f;
}

float UiRenderer::LineHeight(float pixelSize, FontFace face) {
    return text_ ? text_->LineHeight(pixelSize, face) : pixelSize;
}

float UiRenderer::Ascent(float pixelSize, FontFace face) {
    return text_ ? text_->Ascent(pixelSize, face) : pixelSize * 0.8f;
}

void UiRenderer::TextRect(std::string_view utf8, const Rect& rect, float pixelSize, FontFace face,
                          const Color& color, TextAlign align, TextVAlign valign, bool ellipsis) {
    if (!text_ || utf8.empty()) return;
    std::string_view draw = utf8;
    std::string trimmed;
    float width = text_->Measure(draw, pixelSize, face);
    if (ellipsis && width > rect.w && rect.w > 4.0f) {
        constexpr std::string_view ellipsisText = "\xE2\x80\xA6";
        const float ellipsisWidth = text_->Measure(ellipsisText, pixelSize, face);
        const float budget = std::max(0.0f, rect.w - ellipsisWidth);
        size_t index = 0;
        size_t lastGood = 0;
        float acc = 0.0f;
        while (index < draw.size()) {
            const size_t start = index;
            const char32_t cp = DecodeUtf8(draw, index);
            if (cp == U'\r') continue;
            if (cp == U'\n') break;
            const Glyph* glyph = text_->GetGlyph(face, pixelSize, cp);
            const float adv = glyph ? glyph->advance : 0.0f;
            if (acc + adv > budget) {
                lastGood = start;
                break;
            }
            acc += adv;
            lastGood = index;
        }
        trimmed.reserve(lastGood + ellipsisText.size());
        trimmed.append(draw.substr(0, lastGood));
        trimmed.append(ellipsisText);
        draw = trimmed;
        width = acc + ellipsisWidth;
    }
    float x = rect.x;
    if (align == TextAlign::Center) x = rect.x + (rect.w - width) * 0.5f;
    else if (align == TextAlign::Right) x = rect.Right() - width;
    const float ascent = text_->Ascent(pixelSize, face);
    const float lineHeight = text_->LineHeight(pixelSize, face);
    float baseline = rect.y + ascent;
    if (valign == TextVAlign::Middle) baseline = rect.y + (rect.h + ascent) * 0.5f - lineHeight * 0.06f;
    else if (valign == TextVAlign::Bottom) baseline = rect.Bottom() - (lineHeight - ascent) * 0.35f;
    Text(draw, x, baseline, pixelSize, face, color);
}

void UiRenderer::TextWrapped(std::string_view utf8, const Rect& rect, float pixelSize, FontFace face,
                             const Color& color, float lineSpacing, int maxLines) {
    if (!text_ || utf8.empty() || rect.w <= 1.0f) return;
    if (lineSpacing <= 0.0f) lineSpacing = 1.22f;
    const std::vector<std::string> lines = WrapText(utf8, pixelSize, face, rect.w);
    const float lineHeight = text_->LineHeight(pixelSize, face) * lineSpacing;
    const float ascent = text_->Ascent(pixelSize, face);
    float baseline = rect.y + ascent;
    const size_t limit =
        maxLines > 0 ? std::min(lines.size(), static_cast<size_t>(maxLines)) : lines.size();
    for (size_t i = 0; i < limit; ++i) {
        if (!lines[i].empty()) Text(lines[i], rect.x, baseline, pixelSize, face, color);
        baseline += lineHeight;
    }
}

std::vector<std::string> UiRenderer::WrapText(std::string_view utf8, float pixelSize, FontFace face,
                                              float maxWidth) {
    std::vector<std::string> lines;
    if (!text_ || utf8.empty()) return lines;
    const float effectiveWidth = std::max(1.0f, maxWidth);
    std::string line;
    float lineWidth = 0.0f;
    size_t index = 0;
    while (index < utf8.size()) {
        const size_t start = index;
        const char32_t codepoint = DecodeUtf8(utf8, index);
        if (codepoint == U'\r') continue;
        if (codepoint == U'\n') {
            lines.push_back(line);
            line.clear();
            lineWidth = 0.0f;
            continue;
        }
        const Glyph* glyph = text_->GetGlyph(face, pixelSize, codepoint);
        if (!glyph) continue;
        if (lineWidth + glyph->advance > effectiveWidth && !line.empty()) {
            size_t breakIndex = line.size();
            if (!IsCjkCodePoint(codepoint)) {
                const size_t lastSpace = line.find_last_of(' ');
                if (lastSpace != std::string::npos && lastSpace > 0) breakIndex = lastSpace;
            }
            std::string remainder = line.substr(breakIndex);
            while (!remainder.empty() && remainder.front() == ' ') remainder.erase(remainder.begin());
            line.resize(breakIndex);
            lines.push_back(line);
            line = std::move(remainder);
            lineWidth = line.empty() ? 0.0f : text_->Measure(line, pixelSize, face);
            if (line.empty() && codepoint == U' ') continue;
        }
        line.append(utf8.substr(start, index - start));
        lineWidth += glyph->advance;
    }
    if (!line.empty()) lines.push_back(std::move(line));
    return lines;
}

float UiRenderer::MeasureWrappedHeight(std::string_view utf8, float pixelSize, FontFace face, float maxWidth,
                                       float lineSpacing, int maxLines) {
    if (!text_ || utf8.empty()) return 0.0f;
    if (lineSpacing <= 0.0f) lineSpacing = 1.22f;
    const std::vector<std::string> lines = WrapText(utf8, pixelSize, face, maxWidth);
    if (lines.empty()) return 0.0f;
    const size_t count =
        maxLines > 0 ? std::min(lines.size(), static_cast<size_t>(maxLines)) : lines.size();
    return static_cast<float>(count) * text_->LineHeight(pixelSize, face) * lineSpacing;
}

}  // namespace cx::gfx
