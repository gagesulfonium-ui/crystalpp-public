// crystal++ — immediate-mode widget layer on top of the GPU UI renderer.
#pragma once

#include "app/Theme.h"
#include "core/Math.h"
#include "gfx/UiRenderer.h"

#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cx::app {

enum class CursorKind { Arrow, Hand, ResizeHorizontal, Crosshair, Text, Move };

enum class ButtonKind { Primary, Secondary, Ghost, Danger, Subtle };

struct ButtonOptions {
    ButtonKind kind = ButtonKind::Secondary;
    const char* icon = nullptr;
    bool enabled = true;
    bool active = false;
    std::string tooltip;
    bool small = false;
};

struct UiInput {
    Vec2 mouse{0, 0};
    Vec2 delta{0, 0};
    bool down[3] = {false, false, false};
    bool pressed[3] = {false, false, false};
    bool released[3] = {false, false, false};
    float wheel = 0.0f;
    float horizontalWheel = 0.0f;
    float dt = 1.0f / 60.0f;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    bool doubleClick = false;
    std::vector<int> keysPressed;
    std::vector<wchar_t> chars;
};

class Ui {
public:
    void Begin(gfx::UiRenderer* renderer, const UiInput& input, float dpiScale, float timeSeconds);
    void End();

    float Scale(float value) const { return value * dpiScale_; }
    float DpiScale() const { return dpiScale_; }
    float Time() const { return time_; }
    const UiInput& Input() const { return input_; }
    gfx::UiRenderer* Renderer() { return renderer_; }

    bool MouseIn(const Rect& rect) const { return !inputBlocked_ && rect.Contains(input_.mouse); }
    void SetInputBlocked(bool blocked);
    void ClearFocus() { focusedId_.clear(); }
    bool InputBlocked() const { return inputBlocked_; }
    bool AnyHover() const { return hoveredAny_; }
    bool AnyActive() const { return !activeId_.empty() || !focusedId_.empty(); }
    bool WantCaptureMouse() const { return hoveredAny_ || !activeId_.empty() || !focusedId_.empty(); }
    bool TextInputFocused() const { return !focusedId_.empty(); }
    CursorKind Cursor() const { return cursor_; }
    void SetCursor(CursorKind kind) { cursor_ = kind; }

    float Anim(const std::string& id, float target, float speed = 16.0f);
    float AnimKey(std::string_view id, uint32_t salt, float target, float speed = 16.0f);
    Color AnimColor(const std::string& id, const Color& target, float speed = 16.0f);

    // Basic widgets.
    bool Button(const std::string& id, const Rect& rect, const std::string& label,
                const ButtonOptions& options = {});
    bool IconButton(const std::string& id, const Rect& rect, const char* icon, const std::string& tooltip = {},
                    bool active = false, bool enabled = true);
    bool Toggle(const std::string& id, const Rect& rect, const std::string& label, bool& value,
                const std::string& tooltip = {});
    bool Slider(const std::string& id, const Rect& rect, const std::string& label, float& value, float min,
                float max, const std::string& valueText, const std::string& tooltip = {});
    int Segmented(const std::string& id, const Rect& rect, const std::vector<std::string>& items, int index,
                  bool enabled = true);
    bool Stepper(const std::string& id, const Rect& rect, const std::string& label, int& value, int min,
                 int max);
    void Section(const Rect& rect, const std::string& title, const char* icon = nullptr);
    bool GroupHeader(const std::string& id, const Rect& rect, const std::string& title, bool& open,
                     const char* icon = nullptr);
    void Label(const Rect& rect, const std::string& text, const Color& color, float size,
               gfx::TextAlign align = gfx::TextAlign::Left, gfx::TextVAlign valign = gfx::TextVAlign::Middle);
    void ValueRow(const Rect& rect, const std::string& label, const std::string& value,
                  const char* icon = nullptr, const Color& valueColor = theme::kText);
    bool ListRow(const std::string& id, const Rect& rect, const std::string& title, const std::string& subtitle,
                 bool selected, const Color& accent, const char* icon = nullptr, bool chevron = false);
    bool Swatch(const std::string& id, const Rect& rect, const Color& color, bool selected,
                const std::string& tooltip = {});
    bool TextField(const std::string& id, const Rect& rect, std::string& text, const std::string& placeholder,
                   bool* focusedOut = nullptr);
    void ProgressRing(const Rect& rect, float progress, const Color& color, const Color& track);
    void Sparkline(const Rect& rect, const std::vector<float>& values, const Color& color, float minValue,
                   float maxValue);
    void Sparkline(const Rect& rect, const std::deque<float>& values, const Color& color, float minValue,
                   float maxValue);
    float ScrollArea(const std::string& id, const Rect& rect, float contentHeight, float& scrollOffset);
    void Tooltip(const std::string& id, const Rect& rect, const std::string& text);
    void DrawTooltip();

    // Text helpers (delegate to the renderer with the current clip).
    void Text(std::string_view utf8, float x, float baseline, float size, gfx::FontFace face, const Color& color);
    void TextRect(std::string_view utf8, const Rect& rect, float size, gfx::FontFace face, const Color& color,
                  gfx::TextAlign align = gfx::TextAlign::Left,
                  gfx::TextVAlign valign = gfx::TextVAlign::Middle);
    float Measure(std::string_view utf8, float size, gfx::FontFace face = gfx::FontFace::Sans);
    float Ascent(float size, gfx::FontFace face = gfx::FontFace::Sans);

    bool KeyPressed(int vk) const;
    bool ConsumedClick() const { return consumedClick_; }

    // Ad-hoc chrome controls (title bar, rail, viewport pills) use the same
    // press/release semantics as widgets. Returns true on a completed click.
    bool HitTest(const std::string& id, const Rect& rect, bool interactive = true);
    void RecordRect(const std::string& id, const Rect& rect) { frameRects_[id] = rect; }
    bool RectFor(const std::string& id, Rect& out) const;
    const std::unordered_map<std::string, Rect>& DebugRects() const { return lastRects_; }

private:
    bool BeginWidget(const std::string& id, const Rect& rect, bool interactive = true);
    void EndWidget(const std::string& id, const Rect& rect, bool hovered);
    void PlaceTooltip(const Rect& anchor, const std::string& text);
    float Ascent_(float font);

    struct ScrollState {
        float offset = 0.0f;
        float target = 0.0f;
    };
    struct TooltipState {
        std::string text;
        Rect anchor;
        bool shown = false;
        float timer = 0.0f;
    };

    gfx::UiRenderer* renderer_ = nullptr;
    UiInput input_;
    float dpiScale_ = 1.0f;
    float time_ = 0.0f;
    std::string hotId_;
    std::string activeId_;
    std::string focusedId_;
    bool inputBlocked_ = false;
    std::string tooltipId_;
    bool hoveredAny_ = false;
    bool consumedClick_ = false;
    CursorKind cursor_ = CursorKind::Arrow;
    std::unordered_map<std::string, Rect> frameRects_;
    std::unordered_map<std::string, Rect> lastRects_;
    std::unordered_map<std::string, float> animations_;
    std::unordered_map<uint64_t, float> animKeys_;
    std::unordered_map<std::string, Color> colorAnimations_;
    std::unordered_map<std::string, ScrollState> scrollStates_;
    TooltipState tooltip_;
    size_t caret_ = 0;
    float caretBlink_ = 0.0f;
    std::string pressedId_;
    Vec2 pressOrigin_{0, 0};
    float pressValue_ = 0.0f;
};

}  // namespace cx::app
